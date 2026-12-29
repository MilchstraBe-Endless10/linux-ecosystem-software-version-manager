#pragma once

#include <string>
#include <vector>

namespace ecosystem::core::recovery {

// Read-only failure diagnosis for FR-17. The module classifies a failed,
// interrupted or unverified task and produces the four required blocks
// (known facts, uncertainties, available actions, potential impact). It never
// executes, retries or rolls back anything; every action is guidance with the
// mandatory fields (confirmed fact, basis, impact scope, risk, changes system,
// requires admin) and is never presented as an executable recovery button.
enum class FailureKind {
    none,
    read_only_check_failed,
    download_failed,
    lock_conflict,
    signature_verification_failed,
    interrupted_state_unknown,
    verification_mismatch,
    post_update_runtime_issue,
    reboot_required,
    write_failed,
    unknown
};

const char *failure_kind_name(FailureKind kind) noexcept;
const char *failure_kind_label(FailureKind kind) noexcept;

struct DiagnosticInput {
    std::string task_id;
    std::string manager;
    std::string target;
    std::string title;
    std::string state;
    std::string failure_stage;
    std::string error_detail;
    std::string created_at_utc;
    std::string updated_at_utc;
    std::string installed_version;
    std::string target_version;
    bool write_attempted = false;
    bool exit_code_zero = false;
    bool version_verified = false;
    bool path_mismatch = false;
    bool requires_reboot = false;
    bool runtime_issue_after_update = false;
    bool lock_conflict = false;
    std::string lock_holder;
    bool signature_or_checksum_failed = false;
    bool download_incomplete = false;
    bool rescan_completed = false;
    std::string recovery_level;
    std::string recovery_detail;
    bool snapshot_observed = false;
    bool recovery_path_verified = false;
    std::vector<std::string> recovery_points;
    std::vector<std::string> log_lines;
    std::vector<std::string> extra_facts;
    std::string generated_at_utc;
};

struct DiagnosticAction {
    std::string title;
    std::string confirmed_fact;
    std::string diagnostic_basis;
    std::string impact_scope;
    std::string risk_level;
    bool changes_system = false;
    bool requires_admin = false;
    bool executable = false;
    std::string guidance;
};

struct DiagnosticReport {
    FailureKind kind = FailureKind::none;
    std::string kind_label;
    std::string task_id;
    std::string manager;
    std::string target;
    std::string title;
    std::string state_label;
    std::string failure_stage_label;
    std::string error_detail;
    std::string created_at_utc;
    std::string updated_at_utc;
    std::string installed_version;
    std::string target_version;
    std::vector<std::string> known_facts;
    std::vector<std::string> uncertainties;
    std::vector<DiagnosticAction> actions;
    std::vector<std::string> potential_impacts;
    std::vector<std::string> log_lines;
    std::string recovery_level;
    std::string recovery_detail;
    bool read_only = true;
    bool auto_rollback = false;
    bool has_executable_recovery = false;
    std::string generated_at_utc;
};

FailureKind classify_failure(const DiagnosticInput &input) noexcept;
DiagnosticReport build_diagnostic_report(const DiagnosticInput &input);
bool validate_diagnostic_report(const DiagnosticReport &report, std::string *error);

std::string sanitize_diagnostic_line(const std::string &line);
std::string redact_sensitive_text(const std::string &text);

} // namespace ecosystem::core::recovery
