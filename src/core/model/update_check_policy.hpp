#pragma once

#include "core_model.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace ecosystem::core {

struct WeeklyCheckSchedule {
    // ISO weekdays: Monday is bit 0, Sunday is bit 6.
    std::uint8_t weekday_mask = 0;
    std::uint16_t minute_of_day = 0;
    // Zone in effect when saved; runtime scheduling follows the current system zone.
    std::string time_zone_id;
    std::int64_t saved_at_epoch_seconds = 0;
};

struct CheckPolicyValue {
    bool automatic_checks_enabled = true;
    std::int64_t interval_seconds = 0;
    std::optional<WeeklyCheckSchedule> weekly_schedule;
};

struct CheckPolicyConfig {
    bool temporarily_paused = false;
    std::optional<CheckPolicyValue> global;
    std::map<std::string, CheckPolicyValue> categories;
    std::map<std::string, CheckPolicyValue> sources;
    std::map<std::string, CheckPolicyValue> instances;
};

struct CheckPolicySubject {
    std::string category_id;
    std::string source_key;
    std::string instance_id;
};

struct EffectiveCheckPolicy {
    bool automatic_checks_enabled = true;
    std::int64_t interval_seconds = 0;
    std::string inherited_from;
    std::optional<WeeklyCheckSchedule> weekly_schedule;
};

enum class CheckTrigger {
    manual,
    periodic_foreground,
    periodic_background,
    retry_read_only
};

enum class CheckDecisionState {
    allowed,
    not_due,
    temporarily_paused,
    disabled_by_policy,
    authorization_required,
    source_unavailable,
    background_disabled,
    clock_or_state_unknown,
    identity_mismatch,
    source_minimum_interval,
    source_rate_limited,
    source_rate_limit_unknown,
    retry_not_before,
    retry_budget_exhausted,
    calendar_not_due,
    calendar_time_unknown,
    calendar_occurrence_consumed
};

struct CheckScheduleRuntime {
    std::string instance_id;
    std::string source_key;
    std::int64_t last_attempt_epoch_seconds = 0;
    std::int64_t last_success_epoch_seconds = 0;
    bool has_last_attempt = false;
    bool has_last_success = false;
    std::string last_run_id;
    std::string last_outcome;
    int read_only_attempts_used = 0;
    std::int64_t retry_at_epoch_seconds = 0;
    bool retry_pending = false;
    std::string retry_plan_id;
    std::string retry_failure;
    std::int64_t last_calendar_occurrence_epoch_seconds = 0;
};

struct CalendarClockContext {
    bool available = false;
    std::string local_date;
    std::string time_zone_id;
    int iso_weekday = 0;
    int minute_of_day = -1;
    bool scheduled_local_time_unique = false;
    std::int64_t scheduled_occurrence_epoch_seconds = 0;
    bool recovery_catch_up = false;
};

struct CheckSourceRuntime {
    std::int64_t last_request_epoch_seconds = 0;
    bool has_last_request = false;
    std::int64_t minimum_interval_seconds = 0;
    bool minimum_interval_known = false;
    std::int64_t rate_limit_until_epoch_seconds = 0;
    bool rate_limit_time_known = false;
    bool rate_limit_active = false;
    bool rate_limit_unknown = false;
    std::string last_run_id;
    std::string last_outcome;
};

struct CheckScheduleInputs {
    std::int64_t now_utc_epoch_seconds = 0;
    CheckTrigger trigger = CheckTrigger::periodic_foreground;
    bool source_available = true;
    bool authorization_required = false;
    bool authorization_available = true;
    bool background_checks_enabled = false;
    CheckSourceRuntime source_runtime;
    CalendarClockContext calendar_clock;
};

struct CheckScheduleDecision {
    CheckDecisionState state = CheckDecisionState::clock_or_state_unknown;
    EffectiveCheckPolicy effective_policy;
    bool due = false;
    std::int64_t next_allowed_epoch_seconds = 0;
    bool next_allowed_time_known = false;
};

enum class ReadOnlyRetryState {
    allowed,
    not_retryable,
    budget_exhausted,
    cancelled,
    authorization_required,
    identity_mismatch,
    source_minimum_interval,
    source_rate_limited,
    source_rate_limit_unknown
};

struct ReadOnlyRetryInputs {
    int attempts_used = 0; // total attempts already dispatched, including the first
    bool retryable = false;
    bool cancelled = false;
    bool identity_matches = true;
    bool authorization_available = true;
    std::int64_t now_utc_epoch_seconds = 0;
    CheckSourceRuntime source_runtime;
};

struct ReadOnlyRetryDecision {
    ReadOnlyRetryState state = ReadOnlyRetryState::not_retryable;
    std::int64_t retry_at_epoch_seconds = 0;
    bool retry_time_known = false;
};

std::int64_t factory_check_interval_seconds(const std::string &category_id) noexcept;
EffectiveCheckPolicy resolve_check_policy(const CheckPolicyConfig &config,
                                          const CheckPolicySubject &subject);
CheckScheduleDecision decide_check_schedule(const CheckPolicyConfig &config,
                                            const CheckPolicySubject &subject,
                                            const CheckScheduleRuntime &runtime,
                                            const CheckScheduleInputs &inputs);
ReadOnlyRetryDecision decide_read_only_retry(const ReadOnlyRetryInputs &inputs,
                                              const std::string &rate_limit_scope);
int read_only_query_max_attempts() noexcept;
std::int64_t read_only_retry_backoff_seconds(const std::string &rate_limit_scope,
                                            int attempts_used) noexcept;
std::string check_category_for(const InstalledInstance &instance);
const char *check_decision_state_name(CheckDecisionState state) noexcept;

} // namespace ecosystem::core
