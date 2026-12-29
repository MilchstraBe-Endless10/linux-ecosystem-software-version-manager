#include "task_queue.hpp"

#include <QJsonArray>
#include <QJsonValue>

#include <algorithm>
#include <cctype>
#include <limits>

namespace ecosystem::core::task_queue {
namespace {

constexpr std::size_t kMaxAuditEntries = 200;
constexpr std::size_t kMaxTasks = 200;

int reason_priority(const std::string &reason)
{
    if (reason == "resource_conflict" || reason == "write_conflict")
        return 4;
    if (reason == "concurrency_limit")
        return 3;
    if (reason == "retry_not_due")
        return 2;
    if (reason == "revalidation_required")
        return 1;
    return 0;
}

bool is_active_state(TaskState state)
{
    return state == TaskState::queued || state == TaskState::running
        || state == TaskState::verifying || state == TaskState::waiting_retry
        || state == TaskState::blocked;
}

bool is_terminal_state(TaskState state)
{
    return state == TaskState::succeeded || state == TaskState::failed
        || state == TaskState::cancelled || state == TaskState::state_unknown;
}

std::string trimmed(const std::string &value)
{
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin])) != 0)
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0)
        --end;
    return value.substr(begin, end - begin);
}

} // namespace

const char *task_kind_name(TaskKind kind) noexcept
{
    switch (kind) {
    case TaskKind::read_only_check: return "read_only_check";
    case TaskKind::trusted_download: return "trusted_download";
    case TaskKind::install_write: return "install_write";
    case TaskKind::delegated_external: return "delegated_external";
    }
    return "read_only_check";
}

const char *task_state_name(TaskState state) noexcept
{
    switch (state) {
    case TaskState::queued: return "queued";
    case TaskState::running: return "running";
    case TaskState::verifying: return "verifying";
    case TaskState::waiting_retry: return "waiting_retry";
    case TaskState::succeeded: return "succeeded";
    case TaskState::failed: return "failed";
    case TaskState::cancelled: return "cancelled";
    case TaskState::blocked: return "blocked";
    case TaskState::state_unknown: return "state_unknown";
    }
    return "blocked";
}

bool parse_task_kind(const std::string &name, TaskKind *kind)
{
    if (name == "read_only_check") {
        if (kind) *kind = TaskKind::read_only_check;
        return true;
    }
    if (name == "trusted_download") {
        if (kind) *kind = TaskKind::trusted_download;
        return true;
    }
    if (name == "install_write") {
        if (kind) *kind = TaskKind::install_write;
        return true;
    }
    if (name == "delegated_external") {
        if (kind) *kind = TaskKind::delegated_external;
        return true;
    }
    return false;
}

bool parse_task_state(const std::string &name, TaskState *state)
{
    static const struct {
        const char *name;
        TaskState state;
    } values[] = {
        {"queued", TaskState::queued},
        {"running", TaskState::running},
        {"verifying", TaskState::verifying},
        {"waiting_retry", TaskState::waiting_retry},
        {"succeeded", TaskState::succeeded},
        {"failed", TaskState::failed},
        {"cancelled", TaskState::cancelled},
        {"blocked", TaskState::blocked},
        {"state_unknown", TaskState::state_unknown},
    };
    for (const auto &entry : values) {
        if (name == entry.name) {
            if (state) *state = entry.state;
            return true;
        }
    }
    return false;
}

bool is_write_kind(TaskKind kind) noexcept
{
    return kind == TaskKind::install_write || kind == TaskKind::delegated_external;
}

bool validate_retry_budget(const RetryBudget &budget, std::string *error)
{
    if (budget.read_only_extra < 0 || budget.read_only_extra > RetryBudget::kMaxReadOnlyExtra) {
        if (error)
            *error = "只读查询额外重试次数必须在 0 到 5 之间；不允许无界重试。";
        return false;
    }
    if (budget.download_extra < 0 || budget.download_extra > RetryBudget::kMaxDownloadExtra) {
        if (error)
            *error = "可信下载额外重试次数必须在 0 到 3 之间；不允许无界重试。";
        return false;
    }
    if (error)
        error->clear();
    return true;
}

int retry_extra_for_kind(TaskKind kind, const RetryBudget &budget) noexcept
{
    if (kind == TaskKind::read_only_check)
        return budget.read_only_extra;
    if (kind == TaskKind::trusted_download)
        return budget.download_extra;
    return 0;
}

int max_attempts_for_kind(TaskKind kind, const RetryBudget &budget) noexcept
{
    return 1 + retry_extra_for_kind(kind, budget);
}

std::int64_t retry_backoff_seconds(TaskKind kind, int attempts_used,
                                   const std::string &resource) noexcept
{
    if (attempts_used < 1)
        return 0;
    const bool readOnly = kind == TaskKind::read_only_check;
    const std::int64_t baseSeconds = readOnly ? 30 : 15;
    const std::int64_t maximumSeconds = readOnly ? 300 : 180;
    const int exponent = std::min(attempts_used - 1, 20);
    std::int64_t delay = baseSeconds * (std::int64_t{1} << exponent);
    delay = std::min(delay, maximumSeconds);
    std::uint64_t hash = 1469598103934665603ull;
    for (const unsigned char value : resource) {
        hash ^= value;
        hash *= 1099511628211ull;
    }
    hash ^= static_cast<std::uint64_t>(attempts_used);
    hash *= 1099511628211ull;
    const std::int64_t jitterRange = delay / 4;
    const std::int64_t jitter = jitterRange > 0
        ? static_cast<std::int64_t>(hash % static_cast<std::uint64_t>(jitterRange + 1))
        : 0;
    return delay + jitter;
}

TaskQueue::TaskQueue() = default;

void TaskQueue::append_audit(const std::string &at_utc, const std::string &action,
                             const std::string &task_id, const std::string &detail)
{
    audit_.push_back({at_utc, action, task_id, detail});
    if (audit_.size() > kMaxAuditEntries) {
        audit_.erase(audit_.begin(),
                     audit_.begin() + static_cast<std::ptrdiff_t>(audit_.size() - kMaxAuditEntries));
    }
}

Task *TaskQueue::find_mutable(const std::string &task_id)
{
    const auto found = std::find_if(tasks_.begin(), tasks_.end(),
        [&task_id](const Task &task) { return task.task_id == task_id; });
    return found == tasks_.end() ? nullptr : &(*found);
}

const Task *TaskQueue::find(const std::string &task_id) const
{
    const auto found = std::find_if(tasks_.cbegin(), tasks_.cend(),
        [&task_id](const Task &task) { return task.task_id == task_id; });
    return found == tasks_.cend() ? nullptr : &(*found);
}

int TaskQueue::count(TaskState state) const
{
    return static_cast<int>(std::count_if(tasks_.cbegin(), tasks_.cend(),
        [state](const Task &task) { return task.state == state; }));
}

bool TaskQueue::has_running_write() const
{
    return std::any_of(tasks_.cbegin(), tasks_.cend(), [](const Task &task) {
        return task.state == TaskState::running && task.write;
    });
}

bool TaskQueue::has_active_task_for(const std::string &resource, const std::string &target,
                                    TaskKind kind) const
{
    return std::any_of(tasks_.cbegin(), tasks_.cend(),
        [&](const Task &task) {
            return is_active_state(task.state) && task.kind == kind
                && task.resource == resource && task.target == target;
        });
}

std::string TaskQueue::next_task_id()
{
    while (true) {
        const std::string candidate = "task-" + std::to_string(next_id_++);
        if (find(candidate) == nullptr)
            return candidate;
    }
}

void TaskQueue::set_paused(bool paused, const std::string &at_utc)
{
    if (paused_ == paused)
        return;
    paused_ = paused;
    if (paused_) {
        append_audit(at_utc, "queue_paused", {},
                     "暂停新的任务派发与待派发重试；正在执行的任务与必须完成的验证继续。");
        return;
    }
    int marked = 0;
    for (Task &task : tasks_) {
        if (task.state == TaskState::queued || task.state == TaskState::waiting_retry) {
            task.requires_revalidation = true;
            task.updated_at_utc = at_utc;
            ++marked;
        }
    }
    append_audit(at_utc, "queue_resumed", {},
                 "恢复派发；" + std::to_string(marked)
                     + " 项已排队任务须重新核验后才可启动。");
}

bool TaskQueue::set_retry_budget(const RetryBudget &budget, std::string *error)
{
    if (!validate_retry_budget(budget, error))
        return false;
    retry_budget_ = budget;
    append_audit({}, "retry_budget_updated", {},
                 "只读查询额外 " + std::to_string(budget.read_only_extra)
                     + " 次；可信下载额外 " + std::to_string(budget.download_extra)
                     + " 次；安装写入自动重试 0 次。");
    return true;
}

bool TaskQueue::set_max_concurrent_read_only(int value, std::string *error)
{
    if (value < 1 || value > 8) {
        if (error)
            *error = "只读并发上限必须在 1 到 8 之间。";
        return false;
    }
    max_concurrent_read_only_ = value;
    append_audit({}, "read_only_concurrency_updated", {},
                 "只读并发上限设为 " + std::to_string(value) + "。");
    return true;
}

EnqueueResult TaskQueue::enqueue(const EnqueueRequest &request)
{
    EnqueueResult result;
    const std::string title = trimmed(request.title);
    const std::string target = trimmed(request.target);
    const std::string resource = trimmed(request.resource);
    if (title.empty() || target.empty() || resource.empty()) {
        result.reason = "invalid_request";
        return result;
    }
    if (tasks_.size() >= kMaxTasks) {
        result.reason = "queue_full";
        return result;
    }
    if (has_active_task_for(resource, target, request.kind)) {
        const auto existing = std::find_if(tasks_.cbegin(), tasks_.cend(),
            [&](const Task &task) {
                return is_active_state(task.state) && task.kind == request.kind
                    && task.resource == resource && task.target == target;
            });
        result.accepted = true;
        result.reused = true;
        result.task_id = existing->task_id;
        result.reason = "reused_active_task";
        return result;
    }
    Task task;
    task.task_id = next_task_id();
    task.kind = request.kind;
    task.state = TaskState::queued;
    task.title = title;
    task.target = target;
    task.resource = resource;
    task.write = is_write_kind(request.kind);
    task.cancel_safe_when_running = request.cancel_safe_when_running && !task.write;
    task.automatic = request.automatic;
    task.retry_extra_allowed = retry_extra_for_kind(task.kind, retry_budget_);
    task.max_attempts = max_attempts_for_kind(task.kind, retry_budget_);
    task.detail = request.detail;
    task.created_at_utc = request.created_at_utc;
    task.updated_at_utc = request.created_at_utc;
    tasks_.push_back(task);
    append_audit(request.created_at_utc, "enqueued", task.task_id,
                 task.title + (task.automatic ? "（自动任务）" : "（用户主动任务）"));
    result.accepted = true;
    result.task_id = task.task_id;
    return result;
}

bool TaskQueue::conflicts_with_running(const Task &task) const
{
    for (const Task &running : tasks_) {
        if (running.state != TaskState::running)
            continue;
        if (!running.resource.empty() && running.resource == task.resource)
            return true;
        if (task.write && running.write)
            return true;
    }
    return false;
}

DispatchDecision TaskQueue::next_dispatchable(std::int64_t now_epoch_seconds) const
{
    DispatchDecision decision;
    bool hasPending = false;
    for (const Task &task : tasks_) {
        if (task.state == TaskState::queued || task.state == TaskState::waiting_retry
            || task.state == TaskState::blocked) {
            hasPending = true;
            break;
        }
    }
    if (!hasPending) {
        decision.wait_reason = "none";
        decision.detail = paused_ ? "队列已暂停派发；当前没有待派发任务。" : "当前没有待派发任务。";
        return decision;
    }
    if (paused_) {
        decision.wait_reason = "queue_paused";
        decision.detail = "统一任务队列已暂停派发；已排队任务和待重试不会启动，正在执行的任务不受影响。";
        return decision;
    }
    const int runningReadOnly = static_cast<int>(std::count_if(tasks_.cbegin(), tasks_.cend(),
        [](const Task &task) {
            return task.state == TaskState::running && !task.write;
        }));
    std::string waitReason;
    std::string waitDetail;
    const auto noteWait = [&](const std::string &reason, const std::string &detail) {
        if (waitReason.empty() || reason_priority(reason) > reason_priority(waitReason)) {
            waitReason = reason;
            waitDetail = detail;
        }
    };
    for (const bool automaticPass : {false, true}) {
        for (const Task &task : tasks_) {
            if (task.automatic != automaticPass)
                continue;
            if (task.state != TaskState::queued && task.state != TaskState::waiting_retry)
                continue;
            if (task.state == TaskState::waiting_retry && task.next_attempt_known
                && task.next_attempt_epoch_seconds > now_epoch_seconds) {
                noteWait("retry_not_due",
                         "等待重试最早允许时间；预算未用尽也不会提前派发。");
                continue;
            }
            if (task.requires_revalidation) {
                noteWait("revalidation_required",
                         "队列恢复后须先重新核验任务身份、目标与授权，再派发。");
                continue;
            }
            if (conflicts_with_running(task)) {
                noteWait(task.write ? "write_conflict" : "resource_conflict",
                         task.write ? "已有安装写入任务正在执行；写入任务保守串行。"
                                    : "该任务所需资源正被运行中的任务占用。");
                continue;
            }
            if (!task.write && runningReadOnly >= max_concurrent_read_only_) {
                noteWait("concurrency_limit",
                         "只读并发已达上限 " + std::to_string(max_concurrent_read_only_) + "。");
                continue;
            }
            decision.dispatchable = true;
            decision.task_id = task.task_id;
            decision.wait_reason.clear();
            decision.detail = "可派发";
            return decision;
        }
    }
    decision.dispatchable = false;
    decision.wait_reason = waitReason.empty() ? "none" : waitReason;
    decision.detail = waitDetail.empty() ? "当前没有可派发任务。" : waitDetail;
    return decision;
}

bool TaskQueue::mark_running(const std::string &task_id, std::int64_t now_epoch_seconds,
                             const std::string &at_utc, std::string *error)
{
    const auto fail = [error](const std::string &reason) {
        if (error) *error = reason;
        return false;
    };
    Task *task = find_mutable(task_id);
    if (!task)
        return fail("task_not_found");
    if (task->state != TaskState::queued && task->state != TaskState::waiting_retry)
        return fail("invalid_state");
    if (paused_)
        return fail("queue_paused");
    if (task->requires_revalidation)
        return fail("revalidation_required");
    if (task->state == TaskState::waiting_retry && task->next_attempt_known
        && task->next_attempt_epoch_seconds > now_epoch_seconds)
        return fail("retry_not_due");
    if (conflicts_with_running(*task))
        return fail(task->write ? "write_conflict" : "resource_conflict");
    if (!task->write) {
        const int runningReadOnly = static_cast<int>(std::count_if(
            tasks_.cbegin(), tasks_.cend(), [](const Task &candidate) {
                return candidate.state == TaskState::running && !candidate.write;
            }));
        if (runningReadOnly >= max_concurrent_read_only_)
            return fail("concurrency_limit");
    }
    task->attempts += 1;
    task->state = TaskState::running;
    task->requires_revalidation = false;
    task->next_attempt_known = false;
    task->next_attempt_epoch_seconds = 0;
    task->updated_at_utc = at_utc;
    task->detail = "正在执行第 " + std::to_string(task->attempts) + "/"
        + std::to_string(task->max_attempts) + " 次尝试";
    append_audit(at_utc, "started", task->task_id, task->detail);
    if (error) error->clear();
    return true;
}

bool TaskQueue::mark_verifying(const std::string &task_id, const std::string &at_utc,
                               const std::string &detail, std::string *error)
{
    Task *task = find_mutable(task_id);
    if (!task) {
        if (error) *error = "task_not_found";
        return false;
    }
    if (task->state != TaskState::running) {
        if (error) *error = "invalid_state";
        return false;
    }
    task->state = TaskState::verifying;
    task->detail = detail.empty() ? "命令已完成，等待重新扫描核验真实版本" : detail;
    task->updated_at_utc = at_utc;
    append_audit(at_utc, "verifying", task->task_id, task->detail);
    if (error) error->clear();
    return true;
}

CompleteResult TaskQueue::complete(const std::string &task_id, bool succeeded, bool retryable,
                                   bool retry_after_known,
                                   std::int64_t retry_after_epoch_seconds,
                                   std::int64_t now_epoch_seconds,
                                   const std::string &error_detail,
                                   const std::string &at_utc)
{
    CompleteResult result;
    Task *task = find_mutable(task_id);
    if (!task) {
        result.reason = "task_not_found";
        result.detail = "未找到任务。";
        return result;
    }
    if (task->state != TaskState::running && task->state != TaskState::verifying) {
        result.reason = "invalid_state";
        result.detail = "只有执行中或验证中的任务才能完成。";
        return result;
    }
    task->updated_at_utc = at_utc;
    if (succeeded) {
        task->state = TaskState::succeeded;
        task->next_attempt_known = false;
        task->next_attempt_epoch_seconds = 0;
        task->last_error.clear();
        task->detail = "已完成";
        append_audit(at_utc, "succeeded", task->task_id, task->detail);
        result.ok = true;
        result.state = task->state;
        result.reason = "succeeded";
        result.detail = task->detail;
        return result;
    }
    const std::string failure = error_detail.empty() ? "未知错误" : error_detail;
    task->last_error = failure;
    if (task->write) {
        task->state = TaskState::failed;
        task->next_attempt_known = false;
        task->next_attempt_epoch_seconds = 0;
        task->detail = "安装写入不自动重试：" + failure;
        append_audit(at_utc, "failed", task->task_id, task->detail);
        result.ok = true;
        result.state = task->state;
        result.reason = "install_no_auto_retry";
        result.detail = task->detail;
        return result;
    }
    if (!retryable) {
        task->state = TaskState::failed;
        task->next_attempt_known = false;
        task->next_attempt_epoch_seconds = 0;
        task->detail = "不可自动重试：" + failure;
        append_audit(at_utc, "failed", task->task_id, task->detail);
        result.ok = true;
        result.state = task->state;
        result.reason = "not_retryable";
        result.detail = task->detail;
        return result;
    }
    if (task->attempts >= task->max_attempts) {
        task->state = TaskState::failed;
        task->next_attempt_known = false;
        task->next_attempt_epoch_seconds = 0;
        task->detail = "重试预算耗尽（已尝试 " + std::to_string(task->attempts) + "/"
            + std::to_string(task->max_attempts) + " 次）：" + failure;
        append_audit(at_utc, "retry_budget_exhausted", task->task_id, task->detail);
        result.ok = true;
        result.state = task->state;
        result.reason = "retry_budget_exhausted";
        result.detail = task->detail;
        return result;
    }
    std::int64_t nextAttempt = 0;
    if (retry_after_known) {
        nextAttempt = std::max(now_epoch_seconds, retry_after_epoch_seconds);
    } else {
        const std::int64_t delay = retry_backoff_seconds(task->kind, task->attempts,
                                                         task->resource);
        if (delay <= 0
            || now_epoch_seconds > std::numeric_limits<std::int64_t>::max() - delay) {
            task->state = TaskState::failed;
            task->next_attempt_known = false;
            task->detail = "重试退避时间无法计算；按预算耗尽处理：" + failure;
            append_audit(at_utc, "retry_budget_exhausted", task->task_id, task->detail);
            result.ok = true;
            result.state = task->state;
            result.reason = "retry_budget_exhausted";
            result.detail = task->detail;
            return result;
        }
        nextAttempt = now_epoch_seconds + delay;
    }
    task->state = TaskState::waiting_retry;
    task->next_attempt_known = true;
    task->next_attempt_epoch_seconds = nextAttempt;
    task->detail = "等待第 " + std::to_string(task->attempts + 1) + "/"
        + std::to_string(task->max_attempts) + " 次尝试；最早允许时间已记录。";
    append_audit(at_utc, "retry_scheduled", task->task_id, task->detail + " " + failure);
    result.ok = true;
    result.state = task->state;
    result.reason = "retry_scheduled";
    result.detail = task->detail;
    return result;
}

bool TaskQueue::record_verification(const std::string &task_id, bool verified,
                                    const std::string &detail, const std::string &at_utc)
{
    Task *task = find_mutable(task_id);
    if (!task)
        return false;
    if (task->state != TaskState::verifying && task->state != TaskState::succeeded)
        return false;
    task->updated_at_utc = at_utc;
    if (verified) {
        task->state = TaskState::succeeded;
        task->detail = detail.empty() ? "重新扫描已核验" : detail;
        append_audit(at_utc, "verified", task->task_id, task->detail);
        return true;
    }
    task->state = TaskState::failed;
    task->last_error = detail.empty() ? "重新扫描核验未通过" : detail;
    task->detail = detail.empty() ? "重新扫描核验未通过" : detail;
    append_audit(at_utc, "verification_failed", task->task_id, task->detail);
    return true;
}

bool TaskQueue::mark_state_unknown(const std::string &task_id, const std::string &detail,
                                   const std::string &at_utc)
{
    Task *task = find_mutable(task_id);
    if (!task || is_terminal_state(task->state))
        return false;
    task->state = TaskState::state_unknown;
    task->next_attempt_known = false;
    task->next_attempt_epoch_seconds = 0;
    task->detail = detail.empty() ? "状态待核实；不会自动重试。" : detail;
    task->updated_at_utc = at_utc;
    append_audit(at_utc, "state_unknown", task->task_id, task->detail);
    return true;
}

CancelResult TaskQueue::cancel(const std::string &task_id, bool safe_cancel_confirmed,
                               const std::string &at_utc)
{
    CancelResult result;
    Task *task = find_mutable(task_id);
    if (!task) {
        result.reason = "unknown_task";
        result.detail = "未找到该任务。";
        return result;
    }
    if (task->state == TaskState::queued || task->state == TaskState::waiting_retry
        || task->state == TaskState::blocked) {
        task->state = TaskState::cancelled;
        task->next_attempt_known = false;
        task->next_attempt_epoch_seconds = 0;
        task->detail = "已取消（尚未派发；保留审计记录）";
        task->updated_at_utc = at_utc;
        append_audit(at_utc, "cancelled", task->task_id, task->detail);
        result.cancelled = true;
        result.reason = "cancelled_queued";
        result.detail = "已取消排队任务；未启动任何写入。";
        return result;
    }
    if (task->state == TaskState::running || task->state == TaskState::verifying) {
        if (task->write) {
            result.reason = "not_safe_to_cancel";
            result.detail = "安装写入/验证阶段不能安全取消；不会强杀进程或回滚已写入更改。";
            return result;
        }
        if (!task->cancel_safe_when_running) {
            result.reason = "cancel_not_supported";
            result.detail = "该任务不支持安全取消；等待其原始生命周期结束。";
            return result;
        }
        if (!safe_cancel_confirmed) {
            result.reason = "safe_cancel_not_confirmed";
            result.detail = "尚未确认底层任务已停止；未标记为已取消。";
            return result;
        }
        task->state = TaskState::cancelled;
        task->detail = "运行中的只读任务已确认安全取消";
        task->updated_at_utc = at_utc;
        append_audit(at_utc, "cancelled_running", task->task_id, task->detail);
        result.cancelled = true;
        result.reason = "cancelled_running";
        result.detail = "已确认停止并标记取消。";
        return result;
    }
    result.reason = "not_cancellable";
    result.detail = task->state == TaskState::state_unknown
        ? "状态待核实；需先核实真实状态，不能当作已取消。"
        : "任务已结束，不能取消。";
    return result;
}

bool TaskQueue::revalidate(const std::string &task_id, bool still_valid,
                           const std::string &at_utc, const std::string &detail)
{
    Task *task = find_mutable(task_id);
    if (!task || !task->requires_revalidation)
        return false;
    if (task->state != TaskState::queued && task->state != TaskState::waiting_retry)
        return false;
    task->requires_revalidation = false;
    task->updated_at_utc = at_utc;
    if (still_valid) {
        task->detail = detail.empty() ? "恢复派发前已重新核验" : detail;
        append_audit(at_utc, "revalidated", task->task_id, task->detail);
        return true;
    }
    task->state = TaskState::cancelled;
    task->next_attempt_known = false;
    task->next_attempt_epoch_seconds = 0;
    task->detail = detail.empty()
        ? "恢复派发前核验失败：任务已取消，需要重新发起。"
        : detail;
    append_audit(at_utc, "revalidation_failed", task->task_id, task->detail);
    return true;
}

QJsonObject TaskQueue::to_json() const
{
    QJsonArray tasks;
    for (const Task &task : tasks_) {
        tasks.push_back(QJsonObject{
            {QStringLiteral("taskId"), QString::fromStdString(task.task_id)},
            {QStringLiteral("kind"), QString::fromLatin1(task_kind_name(task.kind))},
            {QStringLiteral("state"), QString::fromLatin1(task_state_name(task.state))},
            {QStringLiteral("title"), QString::fromStdString(task.title)},
            {QStringLiteral("target"), QString::fromStdString(task.target)},
            {QStringLiteral("resource"), QString::fromStdString(task.resource)},
            {QStringLiteral("write"), task.write},
            {QStringLiteral("cancelSafeWhenRunning"), task.cancel_safe_when_running},
            {QStringLiteral("automatic"), task.automatic},
            {QStringLiteral("requiresRevalidation"), task.requires_revalidation},
            {QStringLiteral("attempts"), task.attempts},
            {QStringLiteral("maxAttempts"), task.max_attempts},
            {QStringLiteral("retryExtraAllowed"), task.retry_extra_allowed},
            {QStringLiteral("nextAttemptKnown"), task.next_attempt_known},
            {QStringLiteral("nextAttemptEpochSeconds"),
             static_cast<double>(task.next_attempt_epoch_seconds)},
            {QStringLiteral("lastError"), QString::fromStdString(task.last_error)},
            {QStringLiteral("detail"), QString::fromStdString(task.detail)},
            {QStringLiteral("createdAtUtc"), QString::fromStdString(task.created_at_utc)},
            {QStringLiteral("updatedAtUtc"), QString::fromStdString(task.updated_at_utc)}});
    }
    QJsonArray audit;
    for (const AuditEntry &entry : audit_) {
        audit.push_back(QJsonObject{
            {QStringLiteral("atUtc"), QString::fromStdString(entry.at_utc)},
            {QStringLiteral("action"), QString::fromStdString(entry.action)},
            {QStringLiteral("taskId"), QString::fromStdString(entry.task_id)},
            {QStringLiteral("detail"), QString::fromStdString(entry.detail)}});
    }
    return QJsonObject{
        {QStringLiteral("schema_version"), 1},
        {QStringLiteral("paused"), paused_},
        {QStringLiteral("retryBudget"),
         QJsonObject{
             {QStringLiteral("readOnlyExtra"), retry_budget_.read_only_extra},
             {QStringLiteral("downloadExtra"), retry_budget_.download_extra},
             {QStringLiteral("installExtra"), 0}}},
        {QStringLiteral("maxConcurrentReadOnly"), max_concurrent_read_only_},
        {QStringLiteral("tasks"), tasks},
        {QStringLiteral("audit"), audit}};
}

bool TaskQueue::from_json(const QJsonObject &object, TaskQueue *queue, std::string *error)
{
    const auto fail = [error](const std::string &reason) {
        if (error) *error = reason;
        return false;
    };
    if (!queue)
        return fail("null_queue");
    if (object.value(QStringLiteral("schema_version")).toInt() != 1)
        return fail("unsupported_schema_version");
    TaskQueue loaded;
    loaded.paused_ = object.value(QStringLiteral("paused")).toBool(false);
    const QJsonObject budget = object.value(QStringLiteral("retryBudget")).toObject();
    RetryBudget retryBudget;
    retryBudget.read_only_extra = budget.value(QStringLiteral("readOnlyExtra")).toInt(3);
    retryBudget.download_extra = budget.value(QStringLiteral("downloadExtra")).toInt(2);
    std::string budgetError;
    if (!validate_retry_budget(retryBudget, &budgetError))
        return fail("invalid_retry_budget");
    loaded.retry_budget_ = retryBudget;
    const int maxConcurrent = object.value(QStringLiteral("maxConcurrentReadOnly")).toInt(2);
    if (maxConcurrent < 1 || maxConcurrent > 8)
        return fail("invalid_read_only_concurrency");
    loaded.max_concurrent_read_only_ = maxConcurrent;

    const QJsonArray tasks = object.value(QStringLiteral("tasks")).toArray();
    if (tasks.size() > static_cast<int>(kMaxTasks))
        return fail("too_many_tasks");
    std::uint64_t highestId = 0;
    for (const QJsonValue &value : tasks) {
        if (!value.isObject())
            return fail("invalid_task");
        const QJsonObject entry = value.toObject();
        Task task;
        task.task_id = entry.value(QStringLiteral("taskId")).toString().toStdString();
        if (task.task_id.empty() || loaded.find(task.task_id) != nullptr)
            return fail("invalid_or_duplicate_task_id");
        if (!parse_task_kind(entry.value(QStringLiteral("kind")).toString().toStdString(),
                             &task.kind))
            return fail("invalid_task_kind");
        if (!parse_task_state(entry.value(QStringLiteral("state")).toString().toStdString(),
                              &task.state))
            return fail("invalid_task_state");
        task.title = entry.value(QStringLiteral("title")).toString().toStdString();
        task.target = entry.value(QStringLiteral("target")).toString().toStdString();
        task.resource = entry.value(QStringLiteral("resource")).toString().toStdString();
        task.write = entry.value(QStringLiteral("write")).toBool(is_write_kind(task.kind));
        if (task.write != is_write_kind(task.kind))
            return fail("task_write_flag_mismatch");
        task.cancel_safe_when_running =
            entry.value(QStringLiteral("cancelSafeWhenRunning")).toBool(false) && !task.write;
        task.automatic = entry.value(QStringLiteral("automatic")).toBool(false);
        task.requires_revalidation =
            entry.value(QStringLiteral("requiresRevalidation")).toBool(false);
        task.attempts = entry.value(QStringLiteral("attempts")).toInt(0);
        task.max_attempts = entry.value(QStringLiteral("maxAttempts")).toInt(1);
        task.retry_extra_allowed =
            entry.value(QStringLiteral("retryExtraAllowed")).toInt(0);
        if (task.attempts < 0 || task.attempts > 100 || task.max_attempts < 1
            || task.max_attempts > 100 || task.retry_extra_allowed < 0
            || task.retry_extra_allowed > 10)
            return fail("invalid_task_attempts");
        task.next_attempt_known =
            entry.value(QStringLiteral("nextAttemptKnown")).toBool(false);
        const double nextEpoch =
            entry.value(QStringLiteral("nextAttemptEpochSeconds")).toDouble(0.0);
        if (nextEpoch < 0.0 || nextEpoch > 1.0e15)
            return fail("invalid_next_attempt");
        task.next_attempt_epoch_seconds = static_cast<std::int64_t>(nextEpoch);
        task.last_error = entry.value(QStringLiteral("lastError")).toString().toStdString();
        task.detail = entry.value(QStringLiteral("detail")).toString().toStdString();
        task.created_at_utc =
            entry.value(QStringLiteral("createdAtUtc")).toString().toStdString();
        task.updated_at_utc =
            entry.value(QStringLiteral("updatedAtUtc")).toString().toStdString();
        if (task.task_id.rfind("task-", 0) == 0) {
            const std::string suffix = task.task_id.substr(5);
            if (!suffix.empty()
                && std::all_of(suffix.begin(), suffix.end(),
                               [](unsigned char c) { return std::isdigit(c) != 0; })) {
                highestId = std::max(highestId, static_cast<std::uint64_t>(std::stoull(suffix)));
            }
        }
        loaded.tasks_.push_back(std::move(task));
    }
    loaded.next_id_ = highestId + 1;

    const QJsonArray audit = object.value(QStringLiteral("audit")).toArray();
    for (const QJsonValue &value : audit) {
        if (!value.isObject())
            continue;
        const QJsonObject entry = value.toObject();
        loaded.audit_.push_back({
            entry.value(QStringLiteral("atUtc")).toString().toStdString(),
            entry.value(QStringLiteral("action")).toString().toStdString(),
            entry.value(QStringLiteral("taskId")).toString().toStdString(),
            entry.value(QStringLiteral("detail")).toString().toStdString()});
    }
    if (loaded.audit_.size() > kMaxAuditEntries) {
        loaded.audit_.erase(loaded.audit_.begin(),
            loaded.audit_.begin() + static_cast<std::ptrdiff_t>(
                loaded.audit_.size() - kMaxAuditEntries));
    }

    // Crash/restart recovery: an in-flight task cannot be assumed running or
    // successful, and an unstarted task is not silently resumed without the
    // user's explicit intent (D-060/G2). Both are recorded in the audit trail.
    for (Task &task : loaded.tasks_) {
        if (task.state == TaskState::running || task.state == TaskState::verifying) {
            task.state = TaskState::state_unknown;
            task.next_attempt_known = false;
            task.next_attempt_epoch_seconds = 0;
            task.detail = "上次会话结束时任务仍在执行或验证；重启后状态待核实，不会自动重试。";
            loaded.append_audit(task.updated_at_utc, "recovered_state_unknown",
                                task.task_id, task.detail);
        } else if (task.state == TaskState::queued || task.state == TaskState::waiting_retry
                   || task.state == TaskState::blocked) {
            task.state = TaskState::cancelled;
            task.requires_revalidation = false;
            task.next_attempt_known = false;
            task.next_attempt_epoch_seconds = 0;
            task.detail = "上次会话结束时尚未派发；应用重启后不自动恢复，需要重新发起。";
            loaded.append_audit(task.updated_at_utc, "persisted_unstarted_invalidated",
                                task.task_id, task.detail);
        }
    }
    *queue = std::move(loaded);
    if (error)
        error->clear();
    return true;
}

} // namespace ecosystem::core::task_queue
