#include "update_check_policy.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace ecosystem::core {
namespace {

constexpr std::int64_t kSecondsPerHour = 60 * 60;

const CheckPolicyValue *find_rule(const std::map<std::string, CheckPolicyValue> &rules,
                                  const std::string &key)
{
    if (key.empty())
        return nullptr;
    const auto found = rules.find(key);
    return found == rules.end() ? nullptr : &found->second;
}

EffectiveCheckPolicy from_rule(const CheckPolicyValue &rule, const char *level)
{
    return {rule.automatic_checks_enabled, rule.interval_seconds, level,
            rule.weekly_schedule};
}

bool valid_iso_date(const std::string &value)
{
    if (value.size() != 10 || value[4] != '-' || value[7] != '-')
        return false;
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (index == 4 || index == 7)
            continue;
        if (value[index] < '0' || value[index] > '9')
            return false;
    }
    return true;
}

} // namespace

std::int64_t factory_check_interval_seconds(const std::string &category_id) noexcept
{
    return (category_id == "system" ? 24 : 72) * kSecondsPerHour;
}

EffectiveCheckPolicy resolve_check_policy(const CheckPolicyConfig &config,
                                          const CheckPolicySubject &subject)
{
    if (const auto *rule = find_rule(config.instances, subject.instance_id))
        return from_rule(*rule, "instance");
    if (const auto *rule = find_rule(config.sources, subject.source_key))
        return from_rule(*rule, "source");
    if (const auto *rule = find_rule(config.categories, subject.category_id))
        return from_rule(*rule, "category");
    if (config.global)
        return from_rule(*config.global, "global");
    return {true, factory_check_interval_seconds(subject.category_id), "factory", std::nullopt};
}

CheckScheduleDecision decide_check_schedule(const CheckPolicyConfig &config,
                                            const CheckPolicySubject &subject,
                                            const CheckScheduleRuntime &runtime,
                                            const CheckScheduleInputs &inputs)
{
    CheckScheduleDecision result;
    result.effective_policy = resolve_check_policy(config, subject);
    const bool manual = inputs.trigger == CheckTrigger::manual;
    const bool background = inputs.trigger == CheckTrigger::periodic_background;
    const bool retry = inputs.trigger == CheckTrigger::retry_read_only;

    if (background && !inputs.background_checks_enabled) {
        result.state = CheckDecisionState::background_disabled;
        return result;
    }
    if (!manual && config.temporarily_paused) {
        result.state = CheckDecisionState::temporarily_paused;
        return result;
    }
    if (!manual && !result.effective_policy.automatic_checks_enabled) {
        result.state = CheckDecisionState::disabled_by_policy;
        return result;
    }

    if (retry) {
        if (!runtime.retry_pending) {
            result.state = CheckDecisionState::retry_not_before;
            return result;
        }
        if (runtime.read_only_attempts_used >= read_only_query_max_attempts()) {
            result.state = CheckDecisionState::retry_budget_exhausted;
            return result;
        }
        if (runtime.retry_at_epoch_seconds < 0) {
            result.state = CheckDecisionState::clock_or_state_unknown;
            return result;
        }
        if (runtime.retry_at_epoch_seconds > inputs.now_utc_epoch_seconds) {
            result.state = CheckDecisionState::retry_not_before;
            result.next_allowed_epoch_seconds = runtime.retry_at_epoch_seconds;
            result.next_allowed_time_known = true;
            return result;
        }
        result.due = true;
    } else if (!manual) {
        if (runtime.instance_id != subject.instance_id
            || runtime.source_key != subject.source_key) {
            if (runtime.has_last_attempt || runtime.has_last_success) {
                result.state = CheckDecisionState::identity_mismatch;
                return result;
            }
        }
        if (result.effective_policy.weekly_schedule) {
            const WeeklyCheckSchedule &schedule = *result.effective_policy.weekly_schedule;
            const CalendarClockContext &clock = inputs.calendar_clock;
            if (schedule.weekday_mask == 0 || schedule.weekday_mask > 0x7f
                || schedule.minute_of_day >= 24 * 60
                || schedule.time_zone_id.empty() || schedule.saved_at_epoch_seconds < 0
                || !clock.available || !valid_iso_date(clock.local_date)
                || clock.time_zone_id.empty() || clock.iso_weekday < 1
                || clock.iso_weekday > 7 || clock.minute_of_day < 0
                || clock.minute_of_day >= 24 * 60) {
                result.state = CheckDecisionState::calendar_time_unknown;
                return result;
            }
            const std::uint8_t weekdayBit = static_cast<std::uint8_t>(
                1u << static_cast<unsigned>(clock.iso_weekday - 1));
            const bool currentOccurrence = (schedule.weekday_mask & weekdayBit) != 0
                && clock.minute_of_day == schedule.minute_of_day;
            if (!clock.recovery_catch_up && !currentOccurrence) {
                result.state = CheckDecisionState::calendar_not_due;
                return result;
            }
            if (!clock.scheduled_local_time_unique
                || clock.scheduled_occurrence_epoch_seconds <= 0) {
                result.state = CheckDecisionState::calendar_time_unknown;
                return result;
            }
            if (clock.scheduled_occurrence_epoch_seconds
                <= schedule.saved_at_epoch_seconds) {
                result.state = CheckDecisionState::calendar_not_due;
                return result;
            }
            if (clock.recovery_catch_up) {
                if (clock.scheduled_occurrence_epoch_seconds
                    >= inputs.now_utc_epoch_seconds) {
                    result.state = CheckDecisionState::calendar_time_unknown;
                    return result;
                }
                if (runtime.has_last_attempt
                    && runtime.last_attempt_epoch_seconds
                        >= clock.scheduled_occurrence_epoch_seconds) {
                    result.state = CheckDecisionState::calendar_occurrence_consumed;
                    return result;
                }
            }
            if (runtime.last_calendar_occurrence_epoch_seconds > 0) {
                if (clock.scheduled_occurrence_epoch_seconds
                    == runtime.last_calendar_occurrence_epoch_seconds) {
                    result.state = CheckDecisionState::calendar_occurrence_consumed;
                    return result;
                }
                if (clock.scheduled_occurrence_epoch_seconds
                    < runtime.last_calendar_occurrence_epoch_seconds) {
                    result.state = CheckDecisionState::calendar_time_unknown;
                    return result;
                }
            }
            result.due = true;
        } else if (runtime.has_last_attempt) {
            if (runtime.last_attempt_epoch_seconds > inputs.now_utc_epoch_seconds
                || result.effective_policy.interval_seconds <= 0) {
                result.state = CheckDecisionState::clock_or_state_unknown;
                return result;
            }
            const auto elapsed = inputs.now_utc_epoch_seconds
                - runtime.last_attempt_epoch_seconds;
            if (elapsed < result.effective_policy.interval_seconds) {
                result.state = CheckDecisionState::not_due;
                return result;
            }
        } else if (result.effective_policy.interval_seconds <= 0) {
            result.state = CheckDecisionState::clock_or_state_unknown;
            return result;
        }
        if (!result.effective_policy.weekly_schedule)
            result.due = true;
    } else {
        result.due = true;
    }

    if (!inputs.source_available) {
        result.state = CheckDecisionState::source_unavailable;
        return result;
    }

    const CheckSourceRuntime &source = inputs.source_runtime;
    if (source.minimum_interval_seconds < 0
        || source.last_request_epoch_seconds < 0
        || source.rate_limit_until_epoch_seconds < 0) {
        result.state = CheckDecisionState::clock_or_state_unknown;
        return result;
    }
    if (source.has_last_request
        && source.last_request_epoch_seconds > inputs.now_utc_epoch_seconds) {
        result.state = CheckDecisionState::clock_or_state_unknown;
        return result;
    }
    if (source.rate_limit_unknown
        || (source.rate_limit_active && !source.rate_limit_time_known)) {
        result.state = CheckDecisionState::source_rate_limit_unknown;
        return result;
    }
    if (source.rate_limit_active && source.rate_limit_time_known
        && source.rate_limit_until_epoch_seconds > inputs.now_utc_epoch_seconds) {
        result.state = CheckDecisionState::source_rate_limited;
        result.next_allowed_epoch_seconds = source.rate_limit_until_epoch_seconds;
        result.next_allowed_time_known = true;
        return result;
    }
    if (source.minimum_interval_known && source.minimum_interval_seconds > 0
        && source.has_last_request) {
        if (source.last_request_epoch_seconds
            > std::numeric_limits<std::int64_t>::max() - source.minimum_interval_seconds) {
            result.state = CheckDecisionState::clock_or_state_unknown;
            return result;
        }
        const std::int64_t nextAllowed = source.last_request_epoch_seconds
            + source.minimum_interval_seconds;
        if (nextAllowed > inputs.now_utc_epoch_seconds) {
            result.state = CheckDecisionState::source_minimum_interval;
            result.next_allowed_epoch_seconds = nextAllowed;
            result.next_allowed_time_known = true;
            return result;
        }
    }

    if (inputs.authorization_required && !inputs.authorization_available) {
        result.state = CheckDecisionState::authorization_required;
        return result;
    }
    result.state = CheckDecisionState::allowed;
    return result;
}

int read_only_query_max_attempts() noexcept
{
    // D-057: first request plus at most three additional attempts.
    return 4;
}

std::int64_t read_only_retry_backoff_seconds(const std::string &rate_limit_scope,
                                            int attempts_used) noexcept
{
    if (attempts_used < 1 || attempts_used >= read_only_query_max_attempts())
        return 0;

    // Technical default: 30s, 60s, then 120s, with stable per-scope jitter up
    // to 25%. Stable jitter avoids synchronized retries without making a
    // persisted retry time change after restart.
    constexpr std::int64_t kBaseSeconds = 30;
    constexpr std::int64_t kMaximumSeconds = 5 * 60;
    const int exponent = std::min(attempts_used - 1, 20);
    std::int64_t delay = kBaseSeconds * (std::int64_t{1} << exponent);
    delay = std::min(delay, kMaximumSeconds);

    std::uint64_t hash = 1469598103934665603ull;
    for (const unsigned char value : rate_limit_scope) {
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

ReadOnlyRetryDecision decide_read_only_retry(const ReadOnlyRetryInputs &inputs,
                                              const std::string &rate_limit_scope)
{
    ReadOnlyRetryDecision result;
    if (inputs.cancelled) {
        result.state = ReadOnlyRetryState::cancelled;
        return result;
    }
    if (!inputs.identity_matches || rate_limit_scope.empty()) {
        result.state = ReadOnlyRetryState::identity_mismatch;
        return result;
    }
    if (!inputs.authorization_available) {
        result.state = ReadOnlyRetryState::authorization_required;
        return result;
    }
    if (inputs.source_runtime.rate_limit_unknown
        || (inputs.source_runtime.rate_limit_active
            && !inputs.source_runtime.rate_limit_time_known)) {
        result.state = ReadOnlyRetryState::source_rate_limit_unknown;
        return result;
    }
    if (inputs.attempts_used >= read_only_query_max_attempts()) {
        result.state = ReadOnlyRetryState::budget_exhausted;
        return result;
    }
    if (inputs.attempts_used < 1) {
        result.state = ReadOnlyRetryState::not_retryable;
        return result;
    }
    if (!inputs.retryable) {
        result.state = ReadOnlyRetryState::not_retryable;
        return result;
    }
    if (inputs.now_utc_epoch_seconds < 0
        || (inputs.source_runtime.has_last_request
            && inputs.source_runtime.last_request_epoch_seconds
                > inputs.now_utc_epoch_seconds)) {
        result.state = ReadOnlyRetryState::identity_mismatch;
        return result;
    }
    if (inputs.source_runtime.minimum_interval_seconds < 0) {
        result.state = ReadOnlyRetryState::source_rate_limit_unknown;
        return result;
    }

    const std::int64_t delay = read_only_retry_backoff_seconds(rate_limit_scope,
                                                               inputs.attempts_used);
    if (delay <= 0 || inputs.now_utc_epoch_seconds
            > std::numeric_limits<std::int64_t>::max() - delay) {
        result.state = ReadOnlyRetryState::budget_exhausted;
        return result;
    }
    result.retry_at_epoch_seconds = inputs.now_utc_epoch_seconds + delay;
    if (inputs.source_runtime.minimum_interval_known
        && inputs.source_runtime.minimum_interval_seconds > 0
        && inputs.source_runtime.has_last_request) {
        const std::int64_t lastRequest = inputs.source_runtime.last_request_epoch_seconds;
        const std::int64_t minimumInterval = inputs.source_runtime.minimum_interval_seconds;
        if (lastRequest > std::numeric_limits<std::int64_t>::max() - minimumInterval) {
            result.state = ReadOnlyRetryState::source_rate_limit_unknown;
            result.retry_time_known = false;
            return result;
        }
        const std::int64_t minimumAllowed = lastRequest + minimumInterval;
        if (minimumAllowed > result.retry_at_epoch_seconds)
            result.retry_at_epoch_seconds = minimumAllowed;
        if (minimumAllowed > inputs.now_utc_epoch_seconds)
            result.state = ReadOnlyRetryState::source_minimum_interval;
    }
    if (inputs.source_runtime.rate_limit_active
        && inputs.source_runtime.rate_limit_time_known) {
        if (inputs.source_runtime.rate_limit_until_epoch_seconds > result.retry_at_epoch_seconds)
            result.retry_at_epoch_seconds = inputs.source_runtime.rate_limit_until_epoch_seconds;
        if (inputs.source_runtime.rate_limit_until_epoch_seconds
            > inputs.now_utc_epoch_seconds)
            result.state = ReadOnlyRetryState::source_rate_limited;
        else if (result.state != ReadOnlyRetryState::source_minimum_interval)
            result.state = ReadOnlyRetryState::allowed;
    } else if (result.state != ReadOnlyRetryState::source_minimum_interval) {
        result.state = ReadOnlyRetryState::allowed;
    }
    result.retry_time_known = true;
    return result;
}

std::string check_category_for(const InstalledInstance &instance)
{
    const std::string &manager = instance.identity.manager;
    if (manager == "pacman" || manager == "dpkg" || manager == "rpm")
        return "system";
    if (manager == "flatpak")
        return "flatpak";
    if (manager == "appimage")
        return "appimage";
    if (manager == "manual")
        return "manual";
    if (!instance.executable_commands.empty())
        return "cli";
    return "uncategorized";
}

const char *check_decision_state_name(CheckDecisionState state) noexcept
{
    switch (state) {
    case CheckDecisionState::allowed: return "allowed";
    case CheckDecisionState::not_due: return "not_due";
    case CheckDecisionState::temporarily_paused: return "temporarily_paused";
    case CheckDecisionState::disabled_by_policy: return "disabled_by_policy";
    case CheckDecisionState::authorization_required: return "authorization_required";
    case CheckDecisionState::source_unavailable: return "source_unavailable";
    case CheckDecisionState::background_disabled: return "background_disabled";
    case CheckDecisionState::clock_or_state_unknown: return "clock_or_state_unknown";
    case CheckDecisionState::identity_mismatch: return "identity_mismatch";
    case CheckDecisionState::source_minimum_interval: return "source_minimum_interval";
    case CheckDecisionState::source_rate_limited: return "source_rate_limited";
    case CheckDecisionState::source_rate_limit_unknown: return "source_rate_limit_unknown";
    case CheckDecisionState::retry_not_before: return "retry_not_before";
    case CheckDecisionState::retry_budget_exhausted: return "retry_budget_exhausted";
    case CheckDecisionState::calendar_not_due: return "calendar_not_due";
    case CheckDecisionState::calendar_time_unknown: return "calendar_time_unknown";
    case CheckDecisionState::calendar_occurrence_consumed: return "calendar_occurrence_consumed";
    }
    return "clock_or_state_unknown";
}

} // namespace ecosystem::core
