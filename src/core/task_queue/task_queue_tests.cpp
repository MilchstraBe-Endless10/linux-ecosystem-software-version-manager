#include "task_queue.hpp"

#include <QJsonArray>
#include <QJsonObject>

#include <cstdio>
#include <string>

using namespace ecosystem::core::task_queue;

namespace {

int failures = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            ++failures;                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,       \
                         #condition);                                          \
        }                                                                      \
    } while (false)

#define CHECK_EQ(actual, expected)                                             \
    do {                                                                       \
        const auto actualValue = (actual);                                     \
        const auto expectedValue = (expected);                                 \
        if (!(actualValue == expectedValue)) {                                 \
            ++failures;                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, \
                         #actual, #expected);                                  \
        }                                                                      \
    } while (false)

const std::string kAt = "2026-12-29T10:00:00Z";

EnqueueRequest request(TaskKind kind, const std::string &title,
                       const std::string &target, const std::string &resource,
                       bool automatic = false)
{
    EnqueueRequest value;
    value.kind = kind;
    value.title = title;
    value.target = target;
    value.resource = resource;
    value.automatic = automatic;
    value.detail = "fixture command";
    value.created_at_utc = kAt;
    return value;
}

void testRetryBudget()
{
    RetryBudget budget;
    CHECK_EQ(budget.read_only_extra, 3);
    CHECK_EQ(budget.download_extra, 2);
    std::string error;
    CHECK(validate_retry_budget(budget, &error));
    CHECK(error.empty());

    CHECK_EQ(max_attempts_for_kind(TaskKind::read_only_check, budget), 4);
    CHECK_EQ(max_attempts_for_kind(TaskKind::trusted_download, budget), 3);
    CHECK_EQ(max_attempts_for_kind(TaskKind::install_write, budget), 1);
    CHECK_EQ(max_attempts_for_kind(TaskKind::delegated_external, budget), 1);
    CHECK_EQ(retry_extra_for_kind(TaskKind::read_only_check, budget), 3);
    CHECK_EQ(retry_extra_for_kind(TaskKind::trusted_download, budget), 2);
    CHECK_EQ(retry_extra_for_kind(TaskKind::install_write, budget), 0);

    RetryBudget tooMany = budget;
    tooMany.read_only_extra = 6;
    CHECK(!validate_retry_budget(tooMany, &error));
    CHECK(!error.empty());
    tooMany.read_only_extra = -1;
    CHECK(!validate_retry_budget(tooMany, &error));
    RetryBudget tooManyDownloads = budget;
    tooManyDownloads.download_extra = 4;
    CHECK(!validate_retry_budget(tooManyDownloads, &error));
    tooManyDownloads.download_extra = -1;
    CHECK(!validate_retry_budget(tooManyDownloads, &error));

    TaskQueue queue;
    RetryBudget custom;
    custom.read_only_extra = 1;
    custom.download_extra = 0;
    CHECK(queue.set_retry_budget(custom, &error));
    CHECK_EQ(queue.retry_budget().read_only_extra, 1);
    CHECK(!queue.set_retry_budget(tooMany, &error));
    CHECK_EQ(queue.retry_budget().read_only_extra, 1);
    CHECK_EQ(queue.retry_budget().download_extra, 0);

    // New tasks use the updated budget; existing tasks keep their own budget.
    const auto first = queue.enqueue(request(TaskKind::read_only_check, "first", "pkg-a",
                                             "source:a"));
    CHECK(first.accepted);
    CHECK_EQ(queue.find(first.task_id)->max_attempts, 2);
    custom.read_only_extra = 3;
    CHECK(queue.set_retry_budget(custom, &error));
    const auto second = queue.enqueue(request(TaskKind::read_only_check, "second", "pkg-b",
                                              "source:b"));
    CHECK_EQ(queue.find(second.task_id)->max_attempts, 4);
    CHECK_EQ(queue.find(first.task_id)->max_attempts, 2);

    CHECK(!queue.set_max_concurrent_read_only(0, &error));
    CHECK(!queue.set_max_concurrent_read_only(9, &error));
    CHECK(queue.set_max_concurrent_read_only(3, &error));
    CHECK_EQ(queue.max_concurrent_read_only(), 3);

    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 1, "scope-a") >= 30, true);
    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 1, "scope-a") <= 37, true);
    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 2, "scope-a") >= 60, true);
    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 2, "scope-a") <= 75, true);
    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 3, "scope-a") >= 120, true);
    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 3, "scope-a") <= 150, true);
    CHECK_EQ(retry_backoff_seconds(TaskKind::read_only_check, 0, "scope-a"), 0);
    CHECK(retry_backoff_seconds(TaskKind::trusted_download, 1, "scope-a") >= 15);
    CHECK(retry_backoff_seconds(TaskKind::trusted_download, 1, "scope-a") <= 18);
}

void testEnqueueAndDedupe()
{
    TaskQueue queue;
    EnqueueRequest invalid = request(TaskKind::install_write, "", "target", "res");
    CHECK(!queue.enqueue(invalid).accepted);
    invalid = request(TaskKind::install_write, "title", "", "res");
    CHECK(!queue.enqueue(invalid).accepted);
    invalid = request(TaskKind::install_write, "title", "target", "");
    CHECK(!queue.enqueue(invalid).accepted);

    const auto first = queue.enqueue(request(TaskKind::install_write, "npm pkg", "npm:pkg",
                                             "agent-cli:npm:pkg"));
    CHECK(first.accepted);
    CHECK(!first.reused);
    CHECK(!first.task_id.empty());
    const Task *task = queue.find(first.task_id);
    CHECK(task != nullptr);
    CHECK(task->write);
    CHECK(task->state == TaskState::queued);
    CHECK_EQ(task->attempts, 0);
    CHECK_EQ(task->max_attempts, 1);

    const auto duplicate = queue.enqueue(request(TaskKind::install_write, "npm pkg again",
                                                 "npm:pkg", "agent-cli:npm:pkg"));
    CHECK(duplicate.accepted);
    CHECK(duplicate.reused);
    CHECK_EQ(duplicate.task_id, first.task_id);
    CHECK_EQ(queue.tasks().size(), static_cast<std::size_t>(1));

    const auto otherResource = queue.enqueue(request(TaskKind::install_write, "npm pkg 2",
                                                     "npm:pkg", "agent-cli:pnpm:pkg"));
    CHECK(otherResource.accepted);
    CHECK(!otherResource.reused);
    CHECK(otherResource.task_id != first.task_id);

    // A read-only task with the same target is a different kind and is not merged.
    const auto readOnly = queue.enqueue(request(TaskKind::read_only_check, "check pkg",
                                                "npm:pkg", "agent-cli:npm:pkg"));
    CHECK(readOnly.accepted);
    CHECK(!readOnly.reused);
    CHECK(!queue.find(readOnly.task_id)->write);

    // After a task becomes terminal a new request creates a new task.
    const auto cancelled = queue.cancel(first.task_id, false, kAt);
    CHECK(cancelled.cancelled);
    const auto again = queue.enqueue(request(TaskKind::install_write, "npm pkg retry",
                                             "npm:pkg", "agent-cli:npm:pkg"));
    CHECK(again.accepted);
    CHECK(!again.reused);
    CHECK(again.task_id != first.task_id);
}

void testDispatchRules()
{
    TaskQueue queue;
    std::string error;
    const auto first = queue.enqueue(request(TaskKind::read_only_check, "check a", "a", "source:a"));
    const auto second = queue.enqueue(request(TaskKind::read_only_check, "check b", "b", "source:b"));
    const auto third = queue.enqueue(request(TaskKind::read_only_check, "check c", "c", "source:c"));
    CHECK_EQ(queue.max_concurrent_read_only(), 2);

    auto decision = queue.next_dispatchable(1000);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, first.task_id);
    CHECK(queue.mark_running(first.task_id, 1000, kAt, &error));
    CHECK_EQ(queue.find(first.task_id)->attempts, 1);
    CHECK(queue.find(first.task_id)->state == TaskState::running);

    decision = queue.next_dispatchable(1000);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, second.task_id);
    CHECK(queue.mark_running(second.task_id, 1000, kAt, &error));

    decision = queue.next_dispatchable(1000);
    CHECK(!decision.dispatchable);
    CHECK_EQ(decision.wait_reason, std::string("concurrency_limit"));

    CHECK(!queue.mark_running(third.task_id, 1000, kAt, &error));
    CHECK_EQ(error, std::string("concurrency_limit"));

    // Completing one read frees a concurrency slot; the queued task starts next.
    CHECK(queue.complete(first.task_id, true, false, false, 0, 1010, {}, kAt).ok);
    decision = queue.next_dispatchable(1010);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, third.task_id);
    CHECK(queue.mark_running(third.task_id, 1010, kAt, &error));
    const auto extra = queue.enqueue(request(TaskKind::read_only_check, "check d", "d",
                                             "source:d"));
    CHECK(!queue.mark_running(extra.task_id, 1010, kAt, &error));
    CHECK_EQ(error, std::string("concurrency_limit"));

    // Same resource as a running task is blocked even below the concurrency limit.
    TaskQueue conflicts;
    const auto runningRead = conflicts.enqueue(request(TaskKind::read_only_check, "read shared",
                                                       "t1", "source:shared"));
    const auto conflictingRead = conflicts.enqueue(request(TaskKind::read_only_check,
                                                           "read shared 2", "t2",
                                                           "source:shared"));
    CHECK(conflicts.mark_running(runningRead.task_id, 1000, kAt, &error));
    decision = conflicts.next_dispatchable(1000);
    CHECK(!decision.dispatchable);
    CHECK_EQ(decision.wait_reason, std::string("resource_conflict"));
    CHECK(!conflicts.mark_running(conflictingRead.task_id, 1000, kAt, &error));
    CHECK_EQ(error, std::string("resource_conflict"));

    // Write tasks are serialized globally and conflict with running reads on the same resource.
    TaskQueue writes;
    const auto writeA = writes.enqueue(request(TaskKind::install_write, "write a", "pkg-a",
                                               "agent-cli:npm:pkg-a"));
    const auto writeB = writes.enqueue(request(TaskKind::install_write, "write b", "pkg-b",
                                               "agent-cli:npm:pkg-b"));
    const auto readA = writes.enqueue(request(TaskKind::read_only_check, "read a", "pkg-a",
                                              "agent-cli:npm:pkg-a"));
    const auto readOther = writes.enqueue(request(TaskKind::read_only_check, "read other",
                                                  "pkg-c", "source:c"));
    CHECK(writes.mark_running(writeA.task_id, 1000, kAt, &error));
    CHECK(writes.has_running_write());
    decision = writes.next_dispatchable(1000);
    // A read-only task on a different resource may still run while a write is active.
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, readOther.task_id);
    CHECK(writes.mark_running(readOther.task_id, 1000, kAt, &error));
    CHECK(!writes.mark_running(writeB.task_id, 1000, kAt, &error));
    CHECK_EQ(error, std::string("write_conflict"));
    CHECK(!writes.mark_running(readA.task_id, 1000, kAt, &error));
    CHECK_EQ(error, std::string("resource_conflict"));

    // Verifying (post-command rescan) no longer blocks the next write.
    CHECK(writes.mark_verifying(writeA.task_id, kAt, {}, &error));
    CHECK(writes.find(writeA.task_id)->state == TaskState::verifying);
    CHECK(!writes.has_running_write());
    CHECK(writes.mark_running(writeB.task_id, 1010, kAt, &error));
    CHECK(writes.find(writeB.task_id)->state == TaskState::running);

    // Manual tasks are considered before automatic tasks.
    TaskQueue priority;
    const auto automatic = priority.enqueue(request(TaskKind::read_only_check, "auto", "a",
                                                    "source:a", true));
    const auto manual = priority.enqueue(request(TaskKind::read_only_check, "manual", "b",
                                                 "source:b", false));
    decision = priority.next_dispatchable(1000);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, manual.task_id);
    CHECK(priority.mark_running(manual.task_id, 1000, kAt, &error));
    decision = priority.next_dispatchable(1000);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, automatic.task_id);
}

void testRetryBudgetLifecycle()
{
    TaskQueue queue;
    std::string error;
    const auto check = queue.enqueue(request(TaskKind::read_only_check, "check", "pkg",
                                             "source:registry"));
    CHECK_EQ(queue.find(check.task_id)->max_attempts, 4);

    CHECK(queue.mark_running(check.task_id, 1000, kAt, &error));
    auto completed = queue.complete(check.task_id, false, true, false, 0, 1000,
                                    "temporary network error", kAt);
    CHECK(completed.ok);
    CHECK(completed.state == TaskState::waiting_retry);
    CHECK_EQ(completed.reason, std::string("retry_scheduled"));
    const Task *task = queue.find(check.task_id);
    CHECK(task->next_attempt_known);
    CHECK(task->next_attempt_epoch_seconds >= 1030);
    CHECK(task->next_attempt_epoch_seconds <= 1037);
    CHECK_EQ(task->attempts, 1);
    CHECK_EQ(task->last_error, std::string("temporary network error"));

    // Not due yet: skipped without consuming attempts.
    auto decision = queue.next_dispatchable(1020);
    CHECK(!decision.dispatchable);
    CHECK_EQ(decision.wait_reason, std::string("retry_not_due"));
    CHECK(!queue.mark_running(check.task_id, 1020, kAt, &error));
    CHECK_EQ(error, std::string("retry_not_due"));

    // Due at the recorded time.
    decision = queue.next_dispatchable(task->next_attempt_epoch_seconds);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, check.task_id);
    const std::int64_t secondStart = task->next_attempt_epoch_seconds;
    CHECK(queue.mark_running(check.task_id, secondStart, kAt, &error));
    CHECK_EQ(queue.find(check.task_id)->attempts, 2);
    CHECK(queue.find(check.task_id)->state == TaskState::running);
    completed = queue.complete(check.task_id, false, true, false, 0, secondStart,
                               "still failing", kAt);
    CHECK(completed.state == TaskState::waiting_retry);

    const std::int64_t thirdStart = queue.find(check.task_id)->next_attempt_epoch_seconds;
    CHECK(queue.mark_running(check.task_id, thirdStart, kAt, &error));
    completed = queue.complete(check.task_id, false, true, false, 0, thirdStart,
                               "still failing", kAt);
    CHECK(completed.state == TaskState::waiting_retry);
    CHECK_EQ(queue.find(check.task_id)->attempts, 3);

    const std::int64_t fourthStart = queue.find(check.task_id)->next_attempt_epoch_seconds;
    CHECK(queue.mark_running(check.task_id, fourthStart, kAt, &error));
    CHECK_EQ(queue.find(check.task_id)->attempts, 4);
    completed = queue.complete(check.task_id, false, true, false, 0, fourthStart,
                               "still failing", kAt);
    CHECK(completed.state == TaskState::failed);
    CHECK_EQ(completed.reason, std::string("retry_budget_exhausted"));
    CHECK(queue.find(check.task_id)->detail.find("重试预算耗尽") != std::string::npos);
    CHECK_EQ(queue.find(check.task_id)->max_attempts, 4);

    // Retry-After is honored even when budget remains.
    TaskQueue limited;
    const auto limitedTask = limited.enqueue(request(TaskKind::read_only_check, "limited",
                                                     "pkg", "source:github"));
    CHECK(limited.mark_running(limitedTask.task_id, 1000, kAt, &error));
    completed = limited.complete(limitedTask.task_id, false, true, true, 5000, 1000,
                                 "rate limited", kAt);
    CHECK(completed.state == TaskState::waiting_retry);
    CHECK_EQ(limited.find(limitedTask.task_id)->next_attempt_epoch_seconds,
             static_cast<std::int64_t>(5000));
    CHECK(!limited.next_dispatchable(4999).dispatchable);
    CHECK(limited.next_dispatchable(5000).dispatchable);

    // Non-retryable failures are terminal immediately.
    const auto fatal = limited.enqueue(request(TaskKind::read_only_check, "fatal", "pkg2",
                                               "source:github2"));
    CHECK(limited.mark_running(fatal.task_id, 1000, kAt, &error));
    completed = limited.complete(fatal.task_id, false, false, false, 0, 1000,
                                 "signature invalid", kAt);
    CHECK(completed.state == TaskState::failed);
    CHECK_EQ(completed.reason, std::string("not_retryable"));

    // Trusted downloads get at most 2 extra attempts (3 total).
    TaskQueue downloads;
    const auto download = downloads.enqueue(request(TaskKind::trusted_download, "download",
                                                    "artifact", "download:artifact"));
    CHECK_EQ(downloads.find(download.task_id)->max_attempts, 3);
    std::int64_t now = 1000;
    CHECK(downloads.mark_running(download.task_id, now, kAt, &error));
    completed = downloads.complete(download.task_id, false, true, false, 0, now, "interrupted", kAt);
    CHECK(completed.state == TaskState::waiting_retry);
    now = downloads.find(download.task_id)->next_attempt_epoch_seconds;
    CHECK(downloads.mark_running(download.task_id, now, kAt, &error));
    completed = downloads.complete(download.task_id, false, true, false, 0, now, "interrupted", kAt);
    CHECK(completed.state == TaskState::waiting_retry);
    now = downloads.find(download.task_id)->next_attempt_epoch_seconds;
    CHECK(downloads.mark_running(download.task_id, now, kAt, &error));
    completed = downloads.complete(download.task_id, false, true, false, 0, now, "interrupted", kAt);
    CHECK(completed.state == TaskState::failed);
    CHECK_EQ(completed.reason, std::string("retry_budget_exhausted"));
    CHECK_EQ(downloads.find(download.task_id)->attempts, 3);

    // Install writes never retry automatically, even when the error is marked retryable.
    TaskQueue writes;
    const auto write = writes.enqueue(request(TaskKind::install_write, "install", "pkg",
                                              "agent-cli:npm:pkg"));
    CHECK(writes.mark_running(write.task_id, 1000, kAt, &error));
    completed = writes.complete(write.task_id, false, true, false, 0, 1000,
                                "exit code 1", kAt);
    CHECK(completed.state == TaskState::failed);
    CHECK_EQ(completed.reason, std::string("install_no_auto_retry"));
    CHECK_EQ(writes.find(write.task_id)->attempts, 1);
    CHECK_EQ(writes.find(write.task_id)->max_attempts, 1);
    CHECK(writes.find(write.task_id)->detail.find("不自动重试") != std::string::npos);
}

void testPauseResumeAndRevalidation()
{
    TaskQueue queue;
    std::string error;
    const auto first = queue.enqueue(request(TaskKind::install_write, "install a", "pkg-a",
                                             "agent-cli:npm:pkg-a"));
    const auto second = queue.enqueue(request(TaskKind::read_only_check, "check b", "pkg-b",
                                              "source:b"));
    const auto third = queue.enqueue(request(TaskKind::install_write, "install c", "pkg-c",
                                             "agent-cli:npm:pkg-c"));
    CHECK(queue.mark_running(first.task_id, 1000, kAt, &error));

    queue.set_paused(true, kAt);
    CHECK(queue.paused());
    CHECK_EQ(queue.find(first.task_id)->state, TaskState::running);
    auto decision = queue.next_dispatchable(1000);
    CHECK(!decision.dispatchable);
    CHECK_EQ(decision.wait_reason, std::string("queue_paused"));
    CHECK(!queue.mark_running(second.task_id, 1000, kAt, &error));
    CHECK_EQ(error, std::string("queue_paused"));

    // The already running task continues and completes while the queue is paused.
    CHECK(queue.complete(first.task_id, true, false, false, 0, 1010, {}, kAt).ok);
    CHECK(queue.find(first.task_id)->state == TaskState::succeeded);

    // Manual enqueue while paused is accepted but not dispatched.
    const auto manual = queue.enqueue(request(TaskKind::install_write, "install manual",
                                              "pkg-d", "agent-cli:npm:pkg-d"));
    CHECK(manual.accepted);
    CHECK(queue.find(manual.task_id)->state == TaskState::queued);
    CHECK(!queue.next_dispatchable(1020).dispatchable);

    queue.set_paused(false, kAt);
    CHECK(!queue.paused());
    CHECK(queue.find(second.task_id)->requires_revalidation);
    CHECK(queue.find(third.task_id)->requires_revalidation);
    CHECK(queue.find(manual.task_id)->requires_revalidation);
    decision = queue.next_dispatchable(1030);
    CHECK(!decision.dispatchable);
    CHECK_EQ(decision.wait_reason, std::string("revalidation_required"));
    CHECK(!queue.mark_running(second.task_id, 1030, kAt, &error));
    CHECK_EQ(error, std::string("revalidation_required"));

    // Revalidating as invalid cancels the task; valid tasks become dispatchable again.
    CHECK(queue.revalidate(second.task_id, false, kAt, "候选版本已变化"));
    CHECK(queue.find(second.task_id)->state == TaskState::cancelled);
    CHECK(!queue.find(second.task_id)->requires_revalidation);
    CHECK(queue.revalidate(third.task_id, true, kAt, "恢复派发前核验：仍匹配"));
    CHECK(!queue.find(third.task_id)->requires_revalidation);
    CHECK(queue.revalidate(manual.task_id, true, kAt, ""));
    decision = queue.next_dispatchable(1030);
    CHECK(decision.dispatchable);
    CHECK_EQ(decision.task_id, third.task_id);
    CHECK(queue.mark_running(third.task_id, 1030, kAt, &error));
    CHECK(queue.find(third.task_id)->state == TaskState::running);

    // Revalidating a task that does not require it is rejected.
    CHECK(!queue.revalidate(third.task_id, true, kAt, ""));
}

void testCancelSemantics()
{
    TaskQueue queue;
    std::string error;
    const auto queued = queue.enqueue(request(TaskKind::install_write, "queued install",
                                              "pkg-q", "agent-cli:npm:pkg-q"));
    auto result = queue.cancel(queued.task_id, false, kAt);
    CHECK(result.cancelled);
    CHECK_EQ(result.reason, std::string("cancelled_queued"));
    CHECK(queue.find(queued.task_id)->state == TaskState::cancelled);

    const auto waiting = queue.enqueue(request(TaskKind::read_only_check, "retrying",
                                               "pkg-r", "source:r"));
    CHECK(queue.mark_running(waiting.task_id, 1000, kAt, &error));
    CHECK(queue.complete(waiting.task_id, false, true, false, 0, 1000, "timeout", kAt).state
          == TaskState::waiting_retry);
    result = queue.cancel(waiting.task_id, false, kAt);
    CHECK(result.cancelled);
    CHECK_EQ(result.reason, std::string("cancelled_queued"));
    CHECK(queue.find(waiting.task_id)->state == TaskState::cancelled);
    CHECK(!queue.find(waiting.task_id)->next_attempt_known);

    // Running install write cannot be cancelled.
    const auto write = queue.enqueue(request(TaskKind::install_write, "running install",
                                             "pkg-w", "agent-cli:npm:pkg-w"));
    CHECK(queue.mark_running(write.task_id, 1000, kAt, &error));
    result = queue.cancel(write.task_id, true, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("not_safe_to_cancel"));
    CHECK(queue.find(write.task_id)->state == TaskState::running);

    // Verifying write cannot be cancelled either.
    CHECK(queue.mark_verifying(write.task_id, kAt, {}, &error));
    result = queue.cancel(write.task_id, true, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("not_safe_to_cancel"));
    CHECK(queue.find(write.task_id)->state == TaskState::verifying);

    // Running read-only task requires explicit support and confirmation.
    const auto readOnly = queue.enqueue(request(TaskKind::read_only_check, "running read",
                                                "pkg-ro", "source:ro"));
    CHECK(queue.mark_running(readOnly.task_id, 1000, kAt, &error));
    result = queue.cancel(readOnly.task_id, true, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("cancel_not_supported"));
    CHECK(queue.find(readOnly.task_id)->state == TaskState::running);

    EnqueueRequest safeRequest = request(TaskKind::read_only_check, "cancelable read",
                                         "pkg-ro2", "source:ro2");
    safeRequest.cancel_safe_when_running = true;
    const auto cancelable = queue.enqueue(safeRequest);
    CHECK(queue.mark_running(cancelable.task_id, 1000, kAt, &error));
    result = queue.cancel(cancelable.task_id, false, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("safe_cancel_not_confirmed"));
    CHECK(queue.find(cancelable.task_id)->state == TaskState::running);
    result = queue.cancel(cancelable.task_id, true, kAt);
    CHECK(result.cancelled);
    CHECK_EQ(result.reason, std::string("cancelled_running"));
    CHECK(queue.find(cancelable.task_id)->state == TaskState::cancelled);

    // Write tasks never become "cancel safe when running".
    EnqueueRequest writeSafe = request(TaskKind::install_write, "write safe", "pkg-w2",
                                       "agent-cli:npm:pkg-w2");
    writeSafe.cancel_safe_when_running = true;
    const auto writeSafeTask = queue.enqueue(writeSafe);
    CHECK(!queue.find(writeSafeTask.task_id)->cancel_safe_when_running);

    // Terminal tasks cannot be cancelled; unknown task is reported.
    const auto done = queue.enqueue(request(TaskKind::read_only_check, "done", "pkg-d",
                                            "source:d"));
    CHECK(queue.mark_running(done.task_id, 1000, kAt, &error));
    CHECK(queue.complete(done.task_id, true, false, false, 0, 1000, {}, kAt).ok);
    result = queue.cancel(done.task_id, false, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("not_cancellable"));
    result = queue.cancel("task-missing", false, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("unknown_task"));
}

void testVerificationAndUnknownState()
{
    TaskQueue queue;
    std::string error;
    const auto write = queue.enqueue(request(TaskKind::install_write, "install", "pkg",
                                             "agent-cli:npm:pkg"));
    CHECK(queue.mark_running(write.task_id, 1000, kAt, &error));
    CHECK(queue.mark_verifying(write.task_id, kAt, "等待重新扫描核验", &error));
    CHECK(queue.find(write.task_id)->state == TaskState::verifying);
    CHECK(queue.record_verification(write.task_id, true, "已更新并核验：1.0 → 2.0", kAt));
    CHECK(queue.find(write.task_id)->state == TaskState::succeeded);
    CHECK(queue.find(write.task_id)->detail.find("已更新并核验") != std::string::npos);

    const auto failedVerify = queue.enqueue(request(TaskKind::install_write, "install 2",
                                                    "pkg2", "agent-cli:npm:pkg2"));
    CHECK(queue.mark_running(failedVerify.task_id, 1000, kAt, &error));
    CHECK(queue.mark_verifying(failedVerify.task_id, kAt, {}, &error));
    CHECK(queue.record_verification(failedVerify.task_id, false,
                                    "重新扫描仍显示版本 1.0", kAt));
    CHECK(queue.find(failedVerify.task_id)->state == TaskState::failed);
    CHECK(queue.find(failedVerify.task_id)->detail.find("重新扫描仍显示版本") != std::string::npos);

    const auto unknown = queue.enqueue(request(TaskKind::install_write, "install 3", "pkg3",
                                               "agent-cli:npm:pkg3"));
    CHECK(queue.mark_running(unknown.task_id, 1000, kAt, &error));
    CHECK(queue.mark_state_unknown(unknown.task_id, "进程状态无法确认", kAt));
    CHECK(queue.find(unknown.task_id)->state == TaskState::state_unknown);
    auto result = queue.cancel(unknown.task_id, true, kAt);
    CHECK(!result.cancelled);
    CHECK_EQ(result.reason, std::string("not_cancellable"));
    CHECK(!queue.mark_state_unknown(unknown.task_id, "again", kAt));
}

void testPersistenceRoundTrip()
{
    TaskQueue queue;
    std::string error;
    const auto queued = queue.enqueue(request(TaskKind::install_write, "queued install",
                                              "pkg-q", "agent-cli:npm:pkg-q"));
    const auto running = queue.enqueue(request(TaskKind::install_write, "running install",
                                               "pkg-r", "agent-cli:npm:pkg-r"));
    const auto retrying = queue.enqueue(request(TaskKind::read_only_check, "retry check",
                                                "pkg-t", "source:t"));
    const auto succeeded = queue.enqueue(request(TaskKind::read_only_check, "done check",
                                                 "pkg-s", "source:s"));
    const auto cancelled = queue.enqueue(request(TaskKind::read_only_check, "cancelled check",
                                                 "pkg-c", "source:c"));
    CHECK(queue.mark_running(running.task_id, 1000, kAt, &error));
    CHECK(queue.mark_running(retrying.task_id, 1000, kAt, &error));
    CHECK(queue.complete(retrying.task_id, false, true, false, 0, 1000, "timeout", kAt).state
          == TaskState::waiting_retry);
    CHECK(queue.mark_running(succeeded.task_id, 1000, kAt, &error));
    CHECK(queue.complete(succeeded.task_id, true, false, false, 0, 1000, {}, kAt).ok);
    CHECK(queue.cancel(cancelled.task_id, false, kAt).cancelled);
    queue.set_paused(true, kAt);

    const QJsonObject json = queue.to_json();
    CHECK_EQ(json.value("schema_version").toInt(), 1);
    CHECK(json.value("paused").toBool());
    CHECK_EQ(json.value("retryBudget").toObject().value("readOnlyExtra").toInt(), 3);
    CHECK_EQ(json.value("retryBudget").toObject().value("downloadExtra").toInt(), 2);
    CHECK_EQ(json.value("tasks").toArray().size(), 5);

    TaskQueue restored;
    CHECK(TaskQueue::from_json(json, &restored, &error));
    CHECK(error.empty());
    CHECK(restored.paused());
    CHECK_EQ(restored.tasks().size(), static_cast<std::size_t>(5));
    CHECK_EQ(restored.retry_budget().read_only_extra, 3);
    CHECK_EQ(restored.retry_budget().download_extra, 2);
    CHECK_EQ(restored.max_concurrent_read_only(), 2);

    // Crash recovery: running -> state_unknown; queued/waiting_retry -> cancelled; terminal kept.
    CHECK(restored.find(queued.task_id)->state == TaskState::cancelled);
    CHECK(restored.find(running.task_id)->state == TaskState::state_unknown);
    CHECK(restored.find(running.task_id)->detail.find("状态待核实") != std::string::npos);
    CHECK(restored.find(retrying.task_id)->state == TaskState::cancelled);
    CHECK(restored.find(succeeded.task_id)->state == TaskState::succeeded);
    CHECK(restored.find(cancelled.task_id)->state == TaskState::cancelled);
    CHECK_EQ(restored.find(retrying.task_id)->attempts, 1);
    bool hasRecoveryAudit = false;
    bool hasInvalidatedAudit = false;
    for (const AuditEntry &entry : restored.audit()) {
        if (entry.action == "recovered_state_unknown")
            hasRecoveryAudit = true;
        if (entry.action == "persisted_unstarted_invalidated")
            hasInvalidatedAudit = true;
    }
    CHECK(hasRecoveryAudit);
    CHECK(hasInvalidatedAudit);

    // New tasks after restore never reuse an existing persisted id.
    restored.set_paused(false, kAt);
    const auto fresh = restored.enqueue(request(TaskKind::read_only_check, "fresh", "pkg-f",
                                                "source:f"));
    CHECK(fresh.accepted);
    CHECK(restored.find(fresh.task_id) != nullptr);
    for (const Task &existing : queue.tasks())
        CHECK(fresh.task_id != existing.task_id);

    // Invalid payloads fail closed and leave the output queue untouched.
    TaskQueue untouched;
    error.clear();
    CHECK(!TaskQueue::from_json(QJsonObject{{"schema_version", 2}}, &untouched, &error));
    CHECK(!error.empty());
    QJsonObject badBudget = json;
    badBudget.insert("retryBudget",
                     QJsonObject{{"readOnlyExtra", 99}, {"downloadExtra", 2}});
    error.clear();
    CHECK(!TaskQueue::from_json(badBudget, &untouched, &error));
    CHECK(!error.empty());
    QJsonObject badTask = json;
    QJsonArray tasks = badTask.value("tasks").toArray();
    QJsonObject firstTask = tasks.at(0).toObject();
    firstTask.insert("kind", "unknown_kind");
    tasks.replace(0, firstTask);
    badTask.insert("tasks", tasks);
    error.clear();
    CHECK(!TaskQueue::from_json(badTask, &untouched, &error));
    CHECK(!error.empty());
    CHECK_EQ(untouched.tasks().size(), static_cast<std::size_t>(0));
    error.clear();
    CHECK(!TaskQueue::from_json(QJsonObject{{"schema_version", 1},
                                            {"tasks", QJsonArray{1, 2}}},
                                &untouched, &error));
    CHECK(!error.empty());
}

void testAuditCap()
{
    TaskQueue queue;
    for (int index = 0; index < 180; ++index) {
        const auto task = queue.enqueue(request(TaskKind::read_only_check,
                                                "task " + std::to_string(index),
                                                "pkg-" + std::to_string(index),
                                                "source:" + std::to_string(index)));
        CHECK(task.accepted);
    }
    CHECK_EQ(queue.audit().size(), static_cast<std::size_t>(180));
    for (int index = 0; index < 30; ++index) {
        queue.set_paused(true, kAt);
        queue.set_paused(false, kAt);
    }
    CHECK_EQ(queue.audit().size(), static_cast<std::size_t>(200));
    CHECK_EQ(queue.audit().back().action, std::string("queue_resumed"));
}

} // namespace

int main()
{
    testRetryBudget();
    testEnqueueAndDedupe();
    testDispatchRules();
    testRetryBudgetLifecycle();
    testPauseResumeAndRevalidation();
    testCancelSemantics();
    testVerificationAndUnknownState();
    testPersistenceRoundTrip();
    testAuditCap();
    if (failures != 0) {
        std::fprintf(stderr, "task_queue_tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("task_queue_tests: all checks passed\n");
    return 0;
}
