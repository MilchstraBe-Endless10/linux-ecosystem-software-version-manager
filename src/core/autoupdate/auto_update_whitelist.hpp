#pragma once

#include <string>
#include <vector>

namespace ecosystem::core::autoupdate {

// B3 optional advanced auto-update whitelist (PRD D-010, D-011, D-018, §12.3,
// §12.4). Default disabled. A whitelist entry binds an exact installed
// instance + managing adapter + installation scope + package + verified source
// identity. It never authorizes system packages, full system upgrades, AUR
// builds, admin-required changes, runtime tools, pinned/project-scoped items
// or source changes. Pure and deterministic: callers perform execution.
enum class VersionPolicy {
    patch,
    minor
};

enum class WhitelistDecision {
    eligible,
    disabled,
    rule_not_matched,
    paused,
    blocked_high_risk,
    waiting_manual_authorization,
    manager_conflict,
    source_unreachable
};

const char *version_policy_name(VersionPolicy policy) noexcept;
const char *version_policy_label(VersionPolicy policy) noexcept;
bool parse_version_policy(const std::string &name, VersionPolicy *policy) noexcept;

const char *decision_name(WhitelistDecision decision) noexcept;
const char *decision_label(WhitelistDecision decision) noexcept;

struct WhitelistEntry {
    std::string entry_id;
    std::string instance_id;
    std::string manager;
    std::string scope;
    std::string package_id;
    std::string display_name;
    std::string source_id;
    std::string source_identity_id;
    VersionPolicy version_policy = VersionPolicy::minor;
    bool paused = false;
    std::string added_at_utc;
    std::string last_attempt_at_utc;
    std::string last_result; // "", succeeded, failed, verification_mismatch, partial, skipped
    std::string last_detail;
};

struct WhitelistSettings {
    bool enabled = false;
    std::vector<WhitelistEntry> entries;
};

struct CandidateFacts {
    std::string instance_id;
    std::string manager;
    std::string package_id;
    std::string display_name;
    std::string scope;
    std::string source_id;
    std::string source_identity_id;
    std::string installed_version;
    std::string candidate_version;
    bool source_verified = false;
    bool source_changed = false;
    bool source_unreachable = false;
    bool pinned = false;
    bool project_scoped = false;
    bool requires_admin = false;
    bool system_package = false;
    bool full_system_upgrade = false;
    bool requires_manual_review = false;
    bool manager_conflict = false;
    bool identity_unknown = false;
    bool download_asset_unknown = false;
    bool dependency_lock_change = false;
    bool runtime_tool = false;
};

struct Evaluation {
    WhitelistDecision decision = WhitelistDecision::disabled;
    std::string label;
    std::string reason;
    std::string entry_id;
};

bool validate_settings(const WhitelistSettings &settings,
                       std::string *error = nullptr);
std::string settings_to_json(const WhitelistSettings &settings);
bool settings_from_json(const std::string &json, WhitelistSettings *settings,
                        std::string *error = nullptr);

std::string make_entry_id(const std::string &manager, const std::string &scope,
                          const std::string &instance_id,
                          const std::string &package_id);
bool find_entry(const WhitelistSettings &settings, const std::string &entry_id,
                WhitelistEntry *entry = nullptr);

bool can_add_whitelist_entry(const CandidateFacts &candidate,
                             std::string *error = nullptr);
Evaluation evaluate_candidate(const WhitelistSettings &settings,
                              const CandidateFacts &candidate);
bool upsert_entry(WhitelistSettings *settings, const CandidateFacts &candidate,
                  VersionPolicy policy, const std::string &now_utc,
                  WhitelistEntry *entry = nullptr, std::string *error = nullptr);
bool set_entry_paused(WhitelistSettings *settings, const std::string &entry_id,
                      bool paused, std::string *error = nullptr);
bool set_entry_version_policy(WhitelistSettings *settings,
                              const std::string &entry_id,
                              VersionPolicy policy, std::string *error = nullptr);
bool remove_entry(WhitelistSettings *settings, const std::string &entry_id,
                  std::string *error = nullptr);
bool record_entry_result(WhitelistSettings *settings, const std::string &entry_id,
                         const std::string &result, const std::string &detail,
                         const std::string &now_utc, std::string *error = nullptr);

} // namespace ecosystem::core::autoupdate
