#include "notification_digest.hpp"

#include <cstdio>
#include <string>

using namespace ecosystem::core::notify;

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

bool contains(const std::string &text, const char *needle)
{
    return text.find(needle) != std::string::npos;
}

DigestEvent update_event(const std::string &eventId, const std::string &instanceId,
                         const std::string &name, const std::string &occurred,
                         bool resolved, bool read)
{
    DigestEvent event;
    event.event_id = eventId;
    event.event_type = "update_available";
    event.source_category = "system";
    event.instance_id = instanceId;
    event.software_id = "pkg-" + instanceId;
    event.software_name = name;
    event.related_run_id = "run-1";
    event.occurred_at_utc = occurred;
    event.resolved_at_utc = resolved ? "2026-12-29T08:30:00.000Z" : "";
    event.outcome = resolved ? "resolved" : "pending";
    event.pending = !resolved;
    event.resolved = resolved;
    event.read = read;
    return event;
}

DigestEvent system_event(const std::string &eventId, const std::string &type,
                         const std::string &runId, const std::string &outcome,
                         const std::string &occurred, bool resolved,
                         const std::string &resolvedAt)
{
    DigestEvent event;
    event.event_id = eventId;
    event.event_type = type;
    event.source_category = "system";
    event.software_name = "完整系统升级事务";
    event.related_run_id = runId;
    event.occurred_at_utc = occurred;
    event.resolved_at_utc = resolvedAt;
    event.outcome = outcome;
    event.pending = !resolved;
    event.resolved = resolved;
    return event;
}

DigestEvent source_event(const std::string &eventId, const std::string &type,
                         const std::string &sourceName, const std::string &occurred)
{
    DigestEvent event;
    event.event_id = eventId;
    event.event_type = type;
    event.source_category = "system";
    event.source_name = sourceName;
    event.occurred_at_utc = occurred;
    event.outcome = "failed";
    event.pending = true;
    return event;
}

void testPeriodNamesAndDefaults()
{
    CHECK_EQ(std::string(digest_period_name(DigestPeriod::daily)), std::string("daily"));
    CHECK_EQ(std::string(digest_period_name(DigestPeriod::weekly)), std::string("weekly"));
    CHECK_EQ(std::string(digest_period_label(DigestPeriod::daily)), std::string("每日"));
    CHECK_EQ(std::string(digest_period_label(DigestPeriod::weekly)), std::string("每周"));
    DigestPeriod period = DigestPeriod::weekly;
    CHECK(parse_digest_period("daily", &period));
    CHECK(period == DigestPeriod::daily);
    CHECK(parse_digest_period("weekly", &period));
    CHECK(period == DigestPeriod::weekly);
    CHECK(!parse_digest_period("monthly", &period));
    CHECK(!parse_digest_period("daily", nullptr));

    const DigestSettings defaults;
    CHECK(!defaults.enabled);
    CHECK(defaults.period == DigestPeriod::daily);
    CHECK_EQ(defaults.minute_of_day, 9 * 60);
    CHECK_EQ(defaults.weekday_mask, 1);
    CHECK(defaults.time_zone_id.empty());
    CHECK(defaults.last_generated_at_utc.empty());

    std::string error;
    CHECK(validate_digest_settings(defaults, &error));
    CHECK(error.empty());
    CHECK_EQ(format_digest_schedule_label(defaults), std::string("每日 09:00"));
    DigestSettings weekly;
    weekly.period = DigestPeriod::weekly;
    weekly.weekday_mask = 1 << 1;
    weekly.minute_of_day = 7 * 60 + 30;
    CHECK_EQ(format_digest_schedule_label(weekly), std::string("每周二 07:30"));
    weekly.weekday_mask = (1 << 0) | (1 << 4);
    CHECK_EQ(format_digest_schedule_label(weekly), std::string("每周一、周五 07:30"));
}

void testSettingsValidationAndSerialization()
{
    DigestSettings settings;
    settings.enabled = true;
    settings.period = DigestPeriod::weekly;
    settings.minute_of_day = 8 * 60 + 15;
    settings.weekday_mask = 1 << 2;
    settings.time_zone_id = "Asia/Shanghai";
    settings.last_generated_at_utc = "2026-12-29T00:00:00.000Z";
    settings.last_digest_title = "每周更新摘要 · 2026-12-29";
    settings.last_digest_body = "待处理更新实例：0 个";
    settings.last_digest_had_content = true;

    std::string error;
    CHECK(validate_digest_settings(settings, &error));

    const std::string json = digest_settings_to_json(settings);
    DigestSettings parsed;
    CHECK(digest_settings_from_json(json, &parsed, &error));
    CHECK(parsed.enabled);
    CHECK(parsed.period == DigestPeriod::weekly);
    CHECK_EQ(parsed.minute_of_day, 8 * 60 + 15);
    CHECK_EQ(parsed.weekday_mask, 4);
    CHECK_EQ(parsed.time_zone_id, std::string("Asia/Shanghai"));
    CHECK_EQ(parsed.last_generated_at_utc, std::string("2026-12-29T00:00:00.000Z"));
    CHECK_EQ(parsed.last_digest_title, std::string("每周更新摘要 · 2026-12-29"));
    CHECK_EQ(parsed.last_digest_body, std::string("待处理更新实例：0 个"));
    CHECK(parsed.last_digest_had_content);

    DigestSettings invalid = settings;
    invalid.minute_of_day = 24 * 60;
    CHECK(!validate_digest_settings(invalid, &error));
    CHECK(contains(error, "00:00"));
    invalid = settings;
    invalid.weekday_mask = 0;
    CHECK(!validate_digest_settings(invalid, &error));
    invalid = settings;
    invalid.weekday_mask = 128;
    CHECK(!validate_digest_settings(invalid, &error));
    invalid = settings;
    invalid.time_zone_id = "Mars/Olympus";
    CHECK(!validate_digest_settings(invalid, &error));
    invalid = settings;
    invalid.last_generated_at_utc = "not-a-time";
    CHECK(!validate_digest_settings(invalid, &error));
    invalid = settings;
    invalid.last_digest_body = std::string(9000, 'x');
    CHECK(!validate_digest_settings(invalid, &error));

    const auto expect_rejected = [&](const std::string &badJson) {
        DigestSettings output;
        output.enabled = true;
        output.minute_of_day = 123;
        std::string parseError;
        const bool ok = digest_settings_from_json(badJson, &output, &parseError);
        CHECK(!ok);
        CHECK(!output.enabled);
        CHECK_EQ(output.minute_of_day, 9 * 60);
        CHECK(!parseError.empty());
    };
    expect_rejected("");
    expect_rejected("[]");
    expect_rejected("{");
    expect_rejected(R"({"schemaVersion":2,"enabled":true,"period":"daily","minuteOfDay":540})");
    expect_rejected(R"({"schemaVersion":1,"enabled":"yes","period":"daily","minuteOfDay":540})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"period":"monthly","minuteOfDay":540})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"period":"daily","minuteOfDay":1440})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"period":"daily","minuteOfDay":540,"weekdayMask":0})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"period":"daily","minuteOfDay":540,"timeZoneId":"Invalid/Zone"})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"period":"daily","minuteOfDay":540,"lastGeneratedAtUtc":"bad"})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"period":"daily","minuteOfDay":540.5})");
    expect_rejected(std::string(70 * 1024, ' '));
}

void testDigestDueDailyAndWeekly()
{
    DigestSettings settings;
    std::string detail;
    CHECK(!digest_due(settings, "2026-12-29T09:00:00Z", &detail));
    CHECK(contains(detail, "关闭"));

    settings.enabled = true;
    settings.period = DigestPeriod::daily;
    settings.minute_of_day = 9 * 60;
    settings.time_zone_id = "UTC";
    CHECK(!digest_due(settings, "2026-12-29T08:59:59Z", &detail));
    CHECK(contains(detail, "尚未"));
    CHECK(digest_due(settings, "2026-12-29T09:00:00Z", &detail));
    CHECK(contains(detail, "每日"));
    settings.last_generated_at_utc = "2026-12-29T09:05:00Z";
    CHECK(!digest_due(settings, "2026-12-29T10:00:00Z", &detail));
    CHECK(contains(detail, "今日"));
    CHECK(digest_due(settings, "2026-12-30T09:00:00Z", &detail));
    settings.last_generated_at_utc = "2026-12-29T08:00:00Z";
    CHECK(!digest_due(settings, "2026-12-29T09:00:00Z", &detail));
    CHECK(digest_due(settings, "2026-12-30T09:00:00Z", &detail));

    settings.time_zone_id = "Asia/Shanghai";
    settings.last_generated_at_utc.clear();
    CHECK(!digest_due(settings, "2026-12-29T00:59:00Z", &detail));
    CHECK(digest_due(settings, "2026-12-29T01:00:00Z", &detail));
    CHECK(!digest_due(settings, "2026-12-29T16:30:00Z", &detail));
    settings.last_generated_at_utc = "2026-12-29T01:05:00Z";
    CHECK(!digest_due(settings, "2026-12-29T15:59:00Z", &detail));
    CHECK(digest_due(settings, "2026-12-30T01:00:00Z", &detail));
    CHECK(digest_due(settings, "2026-12-30T09:00:00Z", &detail, "UTC"));

    settings.period = DigestPeriod::weekly;
    settings.time_zone_id = "UTC";
    settings.weekday_mask = 1 << 1; // Tuesday
    settings.minute_of_day = 9 * 60;
    settings.last_generated_at_utc.clear();
    CHECK(!digest_due(settings, "2026-12-28T09:00:00Z", &detail)); // Monday
    CHECK(contains(detail, "不在"));
    CHECK(digest_due(settings, "2026-12-29T09:00:00Z", &detail)); // Tuesday
    settings.last_generated_at_utc = "2026-12-29T09:01:00Z";
    CHECK(!digest_due(settings, "2026-12-29T12:00:00Z", &detail));
    CHECK(contains(detail, "本周"));
    CHECK(digest_due(settings, "2027-01-05T09:00:00Z", &detail));
    settings.weekday_mask = 1 << 0; // Monday
    settings.last_generated_at_utc = "2026-12-28T09:00:00Z";
    CHECK(!digest_due(settings, "2026-12-29T09:00:00Z", &detail));
    settings.time_zone_id = "Not/AZone";
    CHECK(!digest_due(settings, "2026-12-29T09:00:00Z", &detail));
    CHECK(contains(detail, "时区"));
    CHECK(!digest_due(settings, "bad-now", &detail));
}

void testBuildDigestSeparatesCounts()
{
    DigestSettings settings;
    settings.enabled = true;
    settings.period = DigestPeriod::daily;
    settings.minute_of_day = 9 * 60;
    settings.time_zone_id = "UTC";
    settings.last_generated_at_utc = "2026-12-28T09:00:00Z";

    std::vector<DigestEvent> events;
    events.push_back(update_event("evt-1", "inst-a", "pkg-a", "2026-12-29T08:00:00Z", false, false));
    events.push_back(update_event("evt-2", "inst-a", "pkg-a", "2026-12-29T08:05:00Z", false, true));
    events.push_back(update_event("evt-3", "inst-b", "pkg-b", "2026-11-01T08:00:00Z", false, true));
    events.push_back(update_event("evt-4", "inst-c", "pkg-c", "2026-12-29T07:00:00Z", true, true));
    events.push_back(system_event("evt-5", "system_update_failed", "run-1", "failed",
                                  "2026-12-29T08:10:00Z", false, ""));
    events.push_back(system_event("evt-6", "system_update_completed", "run-1", "completed",
                                  "2026-12-29T08:20:00Z", true, "2026-12-29T08:25:00Z"));
    events.push_back(system_event("evt-7", "system_update_unknown", "run-2", "unknown",
                                  "2026-12-29T08:15:00Z", false, ""));
    events.push_back(source_event("evt-8", "source_unavailable", "pacman", "2026-12-29T08:30:00Z"));
    events.push_back(source_event("evt-9", "source_check_failed", "npm-global", "2026-12-01T08:00:00Z"));
    events.push_back(system_event("evt-10", "system_update_failed", "run-3", "failed",
                                  "2026-12-29T08:40:00Z", false, ""));

    const DigestResult result = build_digest(settings, events, "2026-12-29T09:00:00Z");
    CHECK(result.has_content);
    CHECK(result.due);
    CHECK(result.period == DigestPeriod::daily);
    CHECK_EQ(result.window_start_utc, std::string("2026-12-28T09:00:00.000Z"));
    CHECK_EQ(result.generated_at_utc, std::string("2026-12-29T09:00:00.000Z"));
    CHECK_EQ(result.counts.pending_update_instances, 2);
    CHECK_EQ(result.counts.system_update_transactions, 3);
    CHECK_EQ(result.counts.operation_failures, 2);
    CHECK_EQ(result.counts.source_issues, 2);
    CHECK_EQ(result.counts.events_in_window, 8);
    CHECK_EQ(result.counts.unread_events, 6);
    CHECK_EQ(result.counts.resolved_in_window, 2);
    CHECK(contains(result.title, "每日更新摘要 · 2026-12-29"));
    CHECK(contains(result.body, "待处理更新实例：2 个"));
    CHECK(contains(result.body, "完整系统升级事务：3 个"));
    CHECK(contains(result.body, "操作失败：2 项"));
    CHECK(contains(result.body, "来源异常：2 项"));
    CHECK(contains(result.body, "未读通知：6 条"));
    CHECK(contains(result.body, "统计窗口（最近 24 小时）"));
    CHECK(contains(result.body, "统计口径：待处理更新实例按实例去重"));
    CHECK(contains(result.body, "只读汇总：不执行更新、不触发后台检查"));
    CHECK(contains(result.body, "待处理更新："));
    CHECK(contains(result.body, "操作失败："));
    CHECK(contains(result.body, "来源异常："));
    CHECK(!result.lines.empty());

    DigestSettings weekly = settings;
    weekly.period = DigestPeriod::weekly;
    weekly.weekday_mask = 1 << 1;
    weekly.last_generated_at_utc = "2026-12-20T09:00:00Z";
    const DigestResult weeklyResult = build_digest(weekly, events, "2026-12-29T09:00:00Z");
    CHECK(weeklyResult.has_content);
    CHECK(weeklyResult.due);
    CHECK_EQ(weeklyResult.window_start_utc, std::string("2026-12-22T09:00:00.000Z"));
    CHECK_EQ(weeklyResult.counts.events_in_window, 8);
    CHECK(contains(weeklyResult.title, "每周更新摘要 · 2026-12-29"));
    CHECK(contains(weeklyResult.body, "统计窗口（最近 168 小时）"));
}

void testEmptyDigestAndInvalidInputs()
{
    DigestSettings settings;
    settings.enabled = true;
    settings.time_zone_id = "UTC";
    const DigestResult empty = build_digest(settings, {}, "2026-12-29T09:00:00Z");
    CHECK(!empty.has_content);
    CHECK(empty.due);
    CHECK_EQ(empty.counts.pending_update_instances, 0);
    CHECK_EQ(empty.counts.system_update_transactions, 0);
    CHECK_EQ(empty.counts.operation_failures, 0);
    CHECK_EQ(empty.counts.source_issues, 0);
    CHECK(contains(empty.body, "本周期没有新的通知变化。"));

    DigestSettings invalidZone = settings;
    invalidZone.time_zone_id = "Bad/Zone";
    const DigestResult badZone = build_digest(invalidZone, {}, "2026-12-29T09:00:00Z");
    CHECK(!badZone.has_content);
    CHECK(contains(badZone.detail, "时区"));

    const DigestResult badNow = build_digest(settings, {}, "not-a-time");
    CHECK(!badNow.has_content);
    CHECK(contains(badNow.detail, "当前时间"));
}

void testMarkGeneratedAndDueTransition()
{
    DigestSettings settings;
    settings.enabled = true;
    settings.period = DigestPeriod::daily;
    settings.minute_of_day = 9 * 60;
    settings.time_zone_id = "UTC";
    const DigestResult result = build_digest(settings, {}, "2026-12-29T09:00:00Z");
    CHECK(result.due);
    CHECK(mark_digest_generated(&settings, result, "2026-12-29T09:00:00Z"));
    CHECK_EQ(settings.last_generated_at_utc, std::string("2026-12-29T09:00:00.000Z"));
    CHECK_EQ(settings.last_digest_title, result.title);
    CHECK_EQ(settings.last_digest_body, result.body);
    CHECK(!settings.last_digest_had_content);
    std::string detail;
    CHECK(!digest_due(settings, "2026-12-29T10:00:00Z", &detail));
    CHECK(digest_due(settings, "2026-12-30T09:00:00Z", &detail));
    CHECK(!mark_digest_generated(&settings, result, "bad-now"));
    CHECK_EQ(settings.last_generated_at_utc, std::string("2026-12-29T09:00:00.000Z"));
    CHECK(!mark_digest_generated(nullptr, result, "2026-12-29T09:00:00Z"));
}

} // namespace

int main()
{
    testPeriodNamesAndDefaults();
    testSettingsValidationAndSerialization();
    testDigestDueDailyAndWeekly();
    testBuildDigestSeparatesCounts();
    testEmptyDigestAndInvalidInputs();
    testMarkGeneratedAndDueTransition();
    if (failures == 0)
        std::printf("notification_digest_tests: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
