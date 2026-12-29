#include "update_check_policy.hpp"

#include <cstdlib>
#include <iostream>
#include <utility>

namespace {

int checks = 0;

void expect(bool condition, const char *message)
{
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

using namespace ecosystem::core;

CheckScheduleDecision decide(const CheckPolicyConfig &config,
                             const CheckPolicySubject &subject,
                             const CheckScheduleRuntime &runtime,
                             CheckTrigger trigger,
                             std::int64_t now,
                             bool sourceAvailable = true,
                             bool authorizationRequired = false,
                             bool authorizationAvailable = true,
                             bool backgroundEnabled = false,
                             CalendarClockContext calendarClock = {})
{
    return decide_check_schedule(config, subject, runtime,
        {now, trigger, sourceAvailable, authorizationRequired,
         authorizationAvailable, backgroundEnabled, {}, std::move(calendarClock)});
}

} // namespace

int main()
{
    const CheckPolicySubject system{"system", "source-a", "instance-a"};
    const CheckPolicySubject cli{"cli", "source-a", "instance-a"};
    CheckPolicyConfig config;
    auto effective = resolve_check_policy(config, system);
    expect(effective.interval_seconds == 24 * 60 * 60
               && effective.inherited_from == "factory",
           "system default is 24 hours");
    effective = resolve_check_policy(config, cli);
    expect(effective.interval_seconds == 72 * 60 * 60
               && effective.inherited_from == "factory",
           "non-system default is 72 hours");

    const WeeklyCheckSchedule weekly{1u << 1, 10 * 60, "UTC", 1000};
    config.categories["system"] = {true, 0, weekly};
    effective = resolve_check_policy(config, system);
    expect(effective.weekly_schedule && effective.inherited_from == "category"
               && effective.weekly_schedule->weekday_mask == (1u << 1),
           "weekly schedule inherits through the existing category scope");
    const CalendarClockContext calendarClock{
        true, "2026-11-10", "UTC", 2, 10 * 60, true, 10000};
    CheckScheduleRuntime calendarRuntime;
    calendarRuntime.instance_id = "instance-a";
    calendarRuntime.source_key = "source-a";
    auto calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        calendarClock);
    expect(calendarDecision.state == CheckDecisionState::allowed && calendarDecision.due,
           "weekly schedule becomes due only in its selected local minute");
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10001);
    expect(calendarDecision.state == CheckDecisionState::calendar_time_unknown
               && !calendarDecision.due,
           "missing local timezone context fails closed for calendar rules");
    CalendarClockContext changedZone = calendarClock;
    changedZone.time_zone_id = "America/New_York";
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        changedZone);
    expect(calendarDecision.state == CheckDecisionState::allowed
               && calendarDecision.due,
           "weekly plans follow the current system timezone after a zone change");
    CalendarClockContext missedOccurrence = calendarClock;
    missedOccurrence.local_date = "2026-11-11";
    missedOccurrence.iso_weekday = 3;
    missedOccurrence.minute_of_day = 11 * 60;
    missedOccurrence.scheduled_local_time_unique = true;
    missedOccurrence.scheduled_occurrence_epoch_seconds = 9000;
    missedOccurrence.recovery_catch_up = true;
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        missedOccurrence);
    expect(calendarDecision.state == CheckDecisionState::allowed && calendarDecision.due,
           "one missed weekly occurrence can be merged into a foreground recovery check");
    CheckScheduleRuntime checkedAfterMissedOccurrence = calendarRuntime;
    checkedAfterMissedOccurrence.has_last_attempt = true;
    checkedAfterMissedOccurrence.last_attempt_epoch_seconds = 9500;
    calendarDecision = decide(config, system, checkedAfterMissedOccurrence,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        missedOccurrence);
    expect(calendarDecision.state == CheckDecisionState::calendar_occurrence_consumed
               && !calendarDecision.due,
           "a later query already covering the missed occurrence prevents duplicate catch-up");
    CalendarClockContext wrongMinute = calendarClock;
    wrongMinute.minute_of_day = 10 * 60 + 1;
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10061, true, false, true, false,
        wrongMinute);
    expect(calendarDecision.state == CheckDecisionState::calendar_not_due
               && !calendarDecision.due,
           "recovery catch-up requires an explicit resolved prior occurrence");
    CheckScheduleRuntime consumedCalendar = calendarRuntime;
    consumedCalendar.last_calendar_occurrence_epoch_seconds = 10000;
    calendarDecision = decide(config, system, consumedCalendar,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        calendarClock);
    expect(calendarDecision.state == CheckDecisionState::calendar_occurrence_consumed
               && !calendarDecision.due,
           "a persisted occurrence cannot be dispatched again after polling or restart");
    CheckScheduleRuntime laterCalendar = calendarRuntime;
    laterCalendar.last_calendar_occurrence_epoch_seconds = 11000;
    calendarDecision = decide(config, system, laterCalendar,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        calendarClock);
    expect(calendarDecision.state == CheckDecisionState::calendar_time_unknown
               && !calendarDecision.due,
           "clock rollback before a prior calendar occurrence is fail-closed");
    CheckSourceRuntime calendarCoolDown;
    calendarCoolDown.has_last_request = true;
    calendarCoolDown.last_request_epoch_seconds = 9900;
    calendarCoolDown.minimum_interval_known = true;
    calendarCoolDown.minimum_interval_seconds = 500;
    calendarDecision = decide_check_schedule(config, system, calendarRuntime,
        {10001, CheckTrigger::periodic_foreground, true, false, true, false,
         calendarCoolDown, calendarClock});
    expect(calendarDecision.state == CheckDecisionState::source_minimum_interval
               && calendarDecision.due,
           "a due weekly occurrence remains blocked by the existing source minimum interval");
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10001, true, true, false, false,
        calendarClock);
    expect(calendarDecision.state == CheckDecisionState::authorization_required
               && calendarDecision.due,
           "a due weekly occurrence still requires precise source authorization");
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::manual, 10001, true, true, true);
    expect(calendarDecision.state == CheckDecisionState::allowed && calendarDecision.due,
           "manual checks keep their existing schedule bypass without calendar context");
    WeeklyCheckSchedule savedAtCurrentOccurrence = weekly;
    savedAtCurrentOccurrence.saved_at_epoch_seconds = 10000;
    config.categories["system"] = {true, 0, savedAtCurrentOccurrence};
    calendarDecision = decide(config, system, calendarRuntime,
        CheckTrigger::periodic_foreground, 10001, true, false, true, false,
        calendarClock);
    expect(calendarDecision.state == CheckDecisionState::calendar_not_due
               && !calendarDecision.due,
           "saving a rule at its current minute cannot immediately replay that occurrence");
    config.categories.erase("system");

    config.global = CheckPolicyValue{true, 10 * 60};
    config.categories["system"] = {true, 8 * 60 * 60};
    config.sources["source-a"] = {true, 3 * 60 * 60};
    config.instances["instance-a"] = {true, 60 * 60};
    effective = resolve_check_policy(config, system);
    expect(effective.interval_seconds == 60 * 60
               && effective.inherited_from == "instance",
           "instance override has highest priority");
    config.instances.erase("instance-a");
    effective = resolve_check_policy(config, system);
    expect(effective.interval_seconds == 3 * 60 * 60
               && effective.inherited_from == "source",
           "source override takes priority over category and global");
    config.sources.erase("source-a");
    effective = resolve_check_policy(config, system);
    expect(effective.interval_seconds == 8 * 60 * 60
               && effective.inherited_from == "category",
           "category override takes priority over global");
    config.categories.erase("system");
    effective = resolve_check_policy(config, system);
    expect(effective.interval_seconds == 10 * 60
               && effective.inherited_from == "global",
           "global override takes priority over factory");

    config.instances["instance-a"] = {true, 3600};
    CheckScheduleRuntime runtime{"instance-a", "source-a", 1000, 0, true, false, "run-a"};
    auto decision = decide(config, system, runtime,
                           CheckTrigger::periodic_foreground, 4599);
    expect(decision.state == CheckDecisionState::not_due && !decision.due,
           "a check is not due one second before the interval boundary");
    decision = decide(config, system, runtime,
                      CheckTrigger::periodic_foreground, 4600);
    expect(decision.state == CheckDecisionState::allowed && decision.due,
           "a check becomes due exactly at the interval boundary");
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000);
    expect(decision.state == CheckDecisionState::allowed && decision.due,
           "missing prior attempt makes the first scheduled check due");

    config.temporarily_paused = true;
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000);
    expect(decision.state == CheckDecisionState::temporarily_paused,
           "temporary pause blocks scheduled checks");
    decision = decide(config, system, {}, CheckTrigger::manual, 1000);
    expect(decision.state == CheckDecisionState::allowed,
           "manual checks bypass schedule pause");
    config.instances["instance-a"] = {false, 0};
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000);
    expect(decision.state == CheckDecisionState::temporarily_paused,
           "temporary pause is distinct from a never rule");
    config.temporarily_paused = false;
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000);
    expect(decision.state == CheckDecisionState::disabled_by_policy,
           "never disables only automatic checks");
    decision = decide(config, system, {}, CheckTrigger::manual, 1000);
    expect(decision.state == CheckDecisionState::allowed,
           "manual checks remain available under a never rule");

    decision = decide(config, system, {}, CheckTrigger::manual, 1000,
                      true, true, false);
    expect(decision.state == CheckDecisionState::authorization_required,
           "manual intent still requires source authorization");
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000,
                      true, true, false);
    expect(decision.state == CheckDecisionState::disabled_by_policy,
           "never rule prevents authorization from enabling periodic checks");
    config.instances.erase("instance-a");
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000,
                      true, true, false);
    expect(decision.state == CheckDecisionState::authorization_required,
           "due check waits for authorization instead of querying");
    decision = decide(config, system, {}, CheckTrigger::periodic_background, 1000,
                      true, false, true, false);
    expect(decision.state == CheckDecisionState::background_disabled,
           "C2 background checks remain fail-closed when disabled");
    decision = decide(config, system, {}, CheckTrigger::periodic_background, 1000,
                      true, false, true, true);
    expect(decision.state == CheckDecisionState::allowed,
           "background decision can run only when explicitly enabled");
    decision = decide(config, system, {}, CheckTrigger::periodic_foreground, 1000,
                      false);
    expect(decision.state == CheckDecisionState::source_unavailable,
           "unavailable source blocks scheduled query");

    config.temporarily_paused = false;
    config.instances.erase("instance-a");
    config.sources.erase("source-a");
    config.categories.erase("system");
    config.global.reset();
    CheckSourceRuntime sourceRuntime;
    sourceRuntime.has_last_request = true;
    sourceRuntime.last_request_epoch_seconds = 2000;
    sourceRuntime.minimum_interval_known = true;
    sourceRuntime.minimum_interval_seconds = 3600;
    auto sourceDecision = decide_check_schedule(config, system, {},
        {1000 + 0, CheckTrigger::periodic_foreground, true, false, true, false,
         sourceRuntime});
    expect(sourceDecision.state == CheckDecisionState::clock_or_state_unknown,
           "a future source request timestamp fails closed");
    sourceRuntime.last_request_epoch_seconds = 2000;
    sourceDecision = decide_check_schedule(config, system, {},
        {5000, CheckTrigger::periodic_foreground, true, false, true, false,
         sourceRuntime});
    expect(sourceDecision.state == CheckDecisionState::source_minimum_interval
               && sourceDecision.next_allowed_time_known
               && sourceDecision.next_allowed_epoch_seconds == 5600,
           "source-declared minimum interval blocks an already-due periodic check");
    const CheckPolicySubject sameSourceOtherInstance{"system", "source-a", "instance-b"};
    sourceDecision = decide_check_schedule(config, sameSourceOtherInstance, {},
        {5000, CheckTrigger::manual, true, false, true, false, sourceRuntime});
    expect(sourceDecision.state == CheckDecisionState::source_minimum_interval,
           "manual checks and sibling instances cannot bypass a shared source minimum interval");
    sourceDecision = decide_check_schedule(config,
        CheckPolicySubject{"system", "source-b", "instance-c"}, {},
        {5000, CheckTrigger::manual, true, false, true, false, {}});
    expect(sourceDecision.state == CheckDecisionState::allowed,
           "a restriction for one source does not block an unrelated source");
    sourceRuntime.minimum_interval_known = false;
    sourceRuntime.minimum_interval_seconds = 0;
    sourceRuntime.rate_limit_active = true;
    sourceRuntime.rate_limit_unknown = true;
    sourceDecision = decide_check_schedule(config, system, {},
        {5000, CheckTrigger::manual, true, false, true, false, sourceRuntime});
    expect(sourceDecision.state == CheckDecisionState::source_rate_limit_unknown,
           "manual checks remain blocked when a source explicitly limited access without a recovery time");

    expect(read_only_query_max_attempts() == 4
               && read_only_retry_backoff_seconds("registry-a", 1) >= 30
               && read_only_retry_backoff_seconds("registry-a", 1) <= 37
               && read_only_retry_backoff_seconds("registry-a", 2) >= 60
               && read_only_retry_backoff_seconds("registry-a", 2) <= 75
               && read_only_retry_backoff_seconds("registry-a", 3) >= 120
               && read_only_retry_backoff_seconds("registry-a", 3) <= 150,
           "D-057 permits four total attempts with bounded 30/60/120-second source-stable backoff");
    const auto retry = [&](int attempts, bool retryable, bool cancelled,
                           bool identityMatches, bool authorized,
                           const CheckSourceRuntime &source, std::int64_t now = 1000) {
        return decide_read_only_retry({attempts, retryable, cancelled, identityMatches,
                                       authorized, now, source}, "registry-a");
    };
    expect(retry(1, true, false, true, true, {}).state == ReadOnlyRetryState::allowed,
           "a temporary read-only failure can schedule one bounded retry after the first request");
    expect(retry(4, true, false, true, true, {}).state == ReadOnlyRetryState::budget_exhausted,
           "the initial request counts toward the four-attempt budget");
    expect(retry(1, true, true, true, true, {}).state == ReadOnlyRetryState::cancelled
               && retry(1, true, false, true, false, {}).state
                   == ReadOnlyRetryState::authorization_required
               && retry(1, true, false, false, true, {}).state
                   == ReadOnlyRetryState::identity_mismatch,
           "cancellation, revoked authorization, and identity mismatch stop retries");
    CheckSourceRuntime retryRateLimit;
    retryRateLimit.rate_limit_active = true;
    retryRateLimit.rate_limit_unknown = true;
    expect(retry(1, true, false, true, true, retryRateLimit).state
               == ReadOnlyRetryState::source_rate_limit_unknown,
           "an explicit rate limit without a trusted recovery time stops retries");
    CheckSourceRuntime retryMinimum;
    retryMinimum.has_last_request = true;
    retryMinimum.last_request_epoch_seconds = 900;
    retryMinimum.minimum_interval_known = true;
    retryMinimum.minimum_interval_seconds = 600;
    const auto minimumRetry = retry(1, true, false, true, true, retryMinimum, 1000);
    expect(minimumRetry.state == ReadOnlyRetryState::source_minimum_interval
               && minimumRetry.retry_time_known
               && minimumRetry.retry_at_epoch_seconds >= 1500,
           "retry backoff is extended to honor the source's declared minimum interval");

    runtime = {"different-instance", "source-a", 1000, 0, true, false, "old-run"};
    decision = decide(config, system, runtime,
                      CheckTrigger::periodic_foreground, 9000);
    expect(decision.state == CheckDecisionState::identity_mismatch,
           "runtime from a different installation instance is not reused");
    runtime = {"instance-a", "source-a", 1001, 0, true, false, "future-run"};
    decision = decide(config, system, runtime,
                      CheckTrigger::periodic_foreground, 1000);
    expect(decision.state == CheckDecisionState::clock_or_state_unknown,
           "future last-attempt time does not trigger a retry");

    InstalledInstance installed;
    installed.identity.manager = "pacman";
    expect(check_category_for(installed) == "system",
           "system manager maps to system category");
    installed.identity.manager = "flatpak";
    expect(check_category_for(installed) == "flatpak",
           "Flatpak manager maps to independent app category");
    installed.identity.manager = "npm";
    installed.executable_commands.push_back({"example", "/usr/bin/example", "bin"});
    expect(check_category_for(installed) == "cli",
           "CLI category requires manager-provided executable evidence");
    installed.executable_commands.clear();
    expect(check_category_for(installed) == "uncategorized",
           "name or manager alone does not assert CLI category");

    std::cout << "update_check_policy_tests: " << checks << " checks passed\n";
}
