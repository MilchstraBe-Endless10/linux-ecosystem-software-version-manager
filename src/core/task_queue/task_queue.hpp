#pragma once

#include <QJsonObject>
#include <QString>

#include <cstdint>
#include <string>
#include <vector>

namespace ecosystem::core::task_queue {

// Unified task queue model for the GUI-owned software tasks. The module is
// pure and deterministic: callers supply timestamps and perform all real
// execution; this module only decides what may be dispatched, when a failed
// read-only or download task may retry within the confirmed R2-N1 budget, and
// how pause/cancel/revalidation are recorded.
enum class TaskKind {
    read_only_check,
    trusted_download,
    install_write,
    delegated_external
};

enum class TaskState {
    queued,
    running,
    verifying,
    waiting_retry,
    succeeded,
    failed,
    cancelled,
    blocked,
    state_unknown
};

struct RetryBudget {
    // R2-N1 factory budget (D-055): read-only queries may retry 3 extra times
    // (4 total attempts); trusted downloads may retry 2 extra times (3 total
    // attempts); install writes never retry automatically (1 attempt).
    int read_only_extra = 3;
    int download_extra = 2;

    static constexpr int kMaxReadOnlyExtra = 5;
    static constexpr int kMaxDownloadExtra = 3;
};

bool validate_retry_budget(const RetryBudget &budget, std::string *error);

struct Task {
    std::string task_id;
    TaskKind kind = TaskKind::read_only_check;
    TaskState state = TaskState::queued;
    std::string title;
    std::string target;
    std::string resource;
    bool write = false;
    bool cancel_safe_when_running = false;
    bool automatic = false;
    bool requires_revalidation = false;
    int attempts = 0;
    int max_attempts = 1;
    int retry_extra_allowed = 0;
    bool next_attempt_known = false;
    std::int64_t next_attempt_epoch_seconds = 0;
    std::string last_error;
    std::string detail;
    std::string created_at_utc;
    std::string updated_at_utc;
};

struct EnqueueRequest {
    TaskKind kind = TaskKind::read_only_check;
    std::string title;
    std::string target;
    std::string resource;
    bool cancel_safe_when_running = false;
    bool automatic = false;
    std::string detail;
    std::string created_at_utc;
};

struct EnqueueResult {
    bool accepted = false;
    bool reused = false;
    std::string task_id;
    std::string reason;
};

struct DispatchDecision {
    bool dispatchable = false;
    std::string task_id;
    std::string wait_reason;
    std::string detail;
};

struct CancelResult {
    bool cancelled = false;
    std::string reason;
    std::string detail;
};

struct CompleteResult {
    bool ok = false;
    TaskState state = TaskState::failed;
    std::string reason;
    std::string detail;
};

struct AuditEntry {
    std::string at_utc;
    std::string action;
    std::string task_id;
    std::string detail;
};

class TaskQueue {
public:
    TaskQueue();

    bool paused() const { return paused_; }
    void set_paused(bool paused, const std::string &at_utc);

    const RetryBudget &retry_budget() const { return retry_budget_; }
    bool set_retry_budget(const RetryBudget &budget, std::string *error);
    int max_concurrent_read_only() const { return max_concurrent_read_only_; }
    bool set_max_concurrent_read_only(int value, std::string *error);

    EnqueueResult enqueue(const EnqueueRequest &request);

    // Returns the next task that may start now. Tasks that are not due, need
    // revalidation, conflict with a running write, or exceed the read-only
    // concurrency limit are skipped; the returned wait_reason explains why
    // nothing could be dispatched.
    DispatchDecision next_dispatchable(std::int64_t now_epoch_seconds) const;

    // Moves a queued/waiting_retry task to running and increments attempts.
    bool mark_running(const std::string &task_id, std::int64_t now_epoch_seconds,
                      const std::string &at_utc, std::string *error);

    // A successful write command is not complete until a rescan verifies it.
    bool mark_verifying(const std::string &task_id, const std::string &at_utc,
                        const std::string &detail, std::string *error);

    // Completes a running/verifying task. A retryable failure of a non-write
    // task enters waiting_retry while attempts remain within its R2-N1 budget;
    // write tasks and exhausted budgets become failed with an explicit reason.
    CompleteResult complete(const std::string &task_id, bool succeeded, bool retryable,
                            bool retry_after_known,
                            std::int64_t retry_after_epoch_seconds,
                            std::int64_t now_epoch_seconds,
                            const std::string &error_detail, const std::string &at_utc);

    // Records the outcome of the post-install rescan for a verifying task.
    bool record_verification(const std::string &task_id, bool verified,
                             const std::string &detail, const std::string &at_utc);

    // Marks a task as state_unknown (e.g. crash recovery); never auto-retried.
    bool mark_state_unknown(const std::string &task_id, const std::string &detail,
                            const std::string &at_utc);

    // Cancels a task only where cancellation is truthful: queued/waiting_retry
    // tasks are removed; running read-only tasks only when the caller confirms
    // safe cancellation; running/verifying writes are refused.
    CancelResult cancel(const std::string &task_id, bool safe_cancel_confirmed,
                        const std::string &at_utc);

    // Resolves requires_revalidation after the queue resumes. When the task is
    // no longer valid it is cancelled with an audit entry.
    bool revalidate(const std::string &task_id, bool still_valid,
                    const std::string &at_utc, const std::string &detail);

    const std::vector<Task> &tasks() const { return tasks_; }
    const std::vector<AuditEntry> &audit() const { return audit_; }
    const Task *find(const std::string &task_id) const;
    int count(TaskState state) const;
    bool has_running_write() const;
    bool has_active_task_for(const std::string &resource, const std::string &target,
                             TaskKind kind) const;

    QJsonObject to_json() const;
    static bool from_json(const QJsonObject &object, TaskQueue *queue,
                          std::string *error);

private:
    void append_audit(const std::string &at_utc, const std::string &action,
                      const std::string &task_id, const std::string &detail);
    Task *find_mutable(const std::string &task_id);
    bool conflicts_with_running(const Task &task) const;
    std::string next_task_id();

    bool paused_ = false;
    RetryBudget retry_budget_;
    int max_concurrent_read_only_ = 2;
    std::uint64_t next_id_ = 1;
    std::vector<Task> tasks_;
    std::vector<AuditEntry> audit_;
};

const char *task_kind_name(TaskKind kind) noexcept;
const char *task_state_name(TaskState state) noexcept;
bool parse_task_kind(const std::string &name, TaskKind *kind);
bool parse_task_state(const std::string &name, TaskState *state);
bool is_write_kind(TaskKind kind) noexcept;
int retry_extra_for_kind(TaskKind kind, const RetryBudget &budget) noexcept;
int max_attempts_for_kind(TaskKind kind, const RetryBudget &budget) noexcept;
std::int64_t retry_backoff_seconds(TaskKind kind, int attempts_used,
                                   const std::string &resource) noexcept;

} // namespace ecosystem::core::task_queue
