#pragma once

#include <string>
#include <vector>

namespace ecosystem::core::notify {

// Optional daily/weekly update digest (PRD §12.14.2 / §12.11.16).
// Default disabled. The digest is a read-only aggregation of notification
// history: it never executes updates, never triggers background checks, and
// never enables C2 scheduled checks. Counts keep the three PRD metrics
// separate: pending update instances, full system-update transactions and
// operation failures, plus source issues and unread events.
enum class DigestPeriod {
    daily,
    weekly
};

const char *digest_period_name(DigestPeriod period) noexcept;
const char *digest_period_label(DigestPeriod period) noexcept;
bool parse_digest_period(const std::string &name, DigestPeriod *period) noexcept;

struct DigestSettings {
    bool enabled = false;
    DigestPeriod period = DigestPeriod::daily;
    int minute_of_day = 9 * 60;
    // Bit 0 = Monday .. bit 6 = Sunday. Used for weekly digests.
    int weekday_mask = 1;
    // Empty means the system local time zone.
    std::string time_zone_id;
    std::string last_generated_at_utc;
    std::string last_digest_title;
    std::string last_digest_body;
    bool last_digest_had_content = false;
};

bool validate_digest_settings(const DigestSettings &settings,
                              std::string *error = nullptr);
std::string digest_settings_to_json(const DigestSettings &settings);
bool digest_settings_from_json(const std::string &json,
                               DigestSettings *settings,
                               std::string *error = nullptr);

struct DigestEvent {
    std::string event_id;
    std::string event_type;
    std::string source_category;
    std::string instance_id;
    std::string software_id;
    std::string software_name;
    std::string source_name;
    std::string related_run_id;
    std::string occurred_at_utc;
    std::string resolved_at_utc;
    std::string outcome;
    bool read = false;
    bool pending = false;
    bool resolved = false;
};

struct DigestCounts {
    int pending_update_instances = 0;
    int system_update_transactions = 0;
    int operation_failures = 0;
    int source_issues = 0;
    int unread_events = 0;
    int resolved_in_window = 0;
    int events_in_window = 0;
};

struct DigestResult {
    bool has_content = false;
    bool due = false;
    DigestPeriod period = DigestPeriod::daily;
    DigestCounts counts;
    std::string title;
    std::string body;
    std::vector<std::string> lines;
    std::string window_start_utc;
    std::string generated_at_utc;
    std::string time_zone_id;
    std::string detail;
};

bool digest_due(const DigestSettings &settings, const std::string &now_utc,
                std::string *detail = nullptr,
                const std::string &time_zone_override = {});
DigestResult build_digest(const DigestSettings &settings,
                          const std::vector<DigestEvent> &events,
                          const std::string &now_utc,
                          const std::string &time_zone_override = {});
bool mark_digest_generated(DigestSettings *settings, const DigestResult &result,
                           const std::string &now_utc);
std::string format_digest_schedule_label(const DigestSettings &settings,
                                         const std::string &now_utc = {},
                                         const std::string &time_zone_override = {});

} // namespace ecosystem::core::notify
