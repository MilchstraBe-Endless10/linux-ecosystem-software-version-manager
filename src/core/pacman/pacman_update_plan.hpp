#pragma once

#include "core_model.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ecosystem::inventory::pacman {

enum class SystemUpdatePlanState {
    no_instances,
    not_checked,
    candidate_preview,
    no_candidates,
    partial
};

struct SystemUpdatePlan {
    SystemUpdatePlanState state = SystemUpdatePlanState::no_instances;
    std::size_t installed_count = 0;
    std::size_t checked_count = 0;
    std::size_t foreign_count = 0;
    std::size_t unavailable_count = 0;
    std::size_t cancelled_count = 0;
    std::size_t incomplete_count = 0;
    std::size_t source_error_count = 0;
    std::vector<ecosystem::core::CoreRecord> candidate_records;
};

enum class PreflightCheckStatus { passed, blocked, unknown };

enum class SystemUpdateRoute { unknown, omarchy_standard, pacman_full_system };

enum class SystemUpdateRecoveryLevel { A, B, C, D, E, unknown };

struct SystemUpdateRecoveryAssessment {
    SystemUpdateRecoveryLevel level = SystemUpdateRecoveryLevel::unknown;
    std::vector<std::string> recovery_points;
    std::string detail;
};

struct SystemUpdatePreflightCheck {
    std::string id;
    PreflightCheckStatus status = PreflightCheckStatus::unknown;
    std::string detail;
};

struct SystemUpdatePreflightFacts {
    std::optional<bool> pacman_executable_available;
    std::optional<bool> database_lock_present;
    std::string database_lock_path;
    std::string database_lock_error;
    std::optional<bool> pacman_process_present;
    std::optional<std::uint64_t> root_available_bytes;
    std::optional<bool> omarchy_route_available;
    bool pure_arch_route_identified = false;
    SystemUpdateRoute update_route = SystemUpdateRoute::unknown;
    std::string update_route_program;
    std::string update_route_detail;
    std::optional<bool> omarchy_channel_consistent;
    std::string omarchy_channel_detail;
    std::optional<std::uint64_t> omarchy_minimum_free_bytes;
    std::string disk_space_policy_detail;
    std::optional<bool> omarchy_lock_held;
    std::string omarchy_lock_path;
    std::string omarchy_lock_error;
    std::optional<bool> root_snapshot_observed;
    std::string recovery_detail;
    std::vector<std::string> recovery_points;
    // A snapshot listing is not proof of a usable recovery path. This is set
    // only when the required restore path has been independently verified.
    std::optional<bool> recovery_path_verified;
    std::optional<bool> manager_rollback_available;
    std::string manager_rollback_detail;
    std::optional<bool> installation_log_available;
    std::optional<bool> package_cache_available;
    std::string recovery_artifact_detail;
    // E is emitted only when a complete recovery-method inventory explicitly
    // excludes snapshots, manager rollback, logs, and package caches.
    std::optional<bool> recovery_inventory_complete;
    std::optional<bool> task_authorization_available;
    std::string task_authorization_detail;
    std::optional<bool> privileged_executor_available;
    std::string privileged_executor_detail;
    std::optional<bool> interactive_stages_known;
    bool interactive_stages_present = false;
    std::string interactive_stages_detail;
};

struct SystemUpdatePreflight {
    std::size_t blocked_count = 0;
    std::size_t unknown_count = 0;
    bool execution_available = false;
    SystemUpdateRoute update_route = SystemUpdateRoute::unknown;
    std::string update_route_program;
    SystemUpdateRecoveryAssessment recovery;
    std::vector<SystemUpdatePreflightCheck> checks;
};

enum class SystemUpdateConfirmationDecision { confirm, reject, cancel };
enum class SystemUpdateConfirmationState { confirmed, rejected, cancelled, blocked, stale };

struct SystemUpdateConfirmationIdentity {
    bool scan_running = false;
    std::string expected_run_id;
    std::string current_run_id;
    std::string expected_plan_fingerprint;
    std::string current_plan_fingerprint;
    std::string expected_preflight_id;
    std::string current_preflight_id;
};

struct SystemUpdateConfirmation {
    SystemUpdateConfirmationState state = SystemUpdateConfirmationState::blocked;
    bool execution_authorized = false;
    std::string detail;
};

// Groups observed pacman candidates into the one supported system transaction.
// Candidate rows are informational; this function never constructs an install command.
SystemUpdatePlan plan_system_update(const ecosystem::core::CoreSnapshot &snapshot);
// Stable transaction identity. Query timestamps remain evidence, but do not
// make the same candidate set hash differently when the Broker rechecks it.
std::string system_update_plan_fingerprint(
    const ecosystem::core::CoreSnapshot &snapshot, std::string_view run_id);

// Reports only checks that can be supported by the current plan and injected local facts.
// Unknown execution prerequisites remain visible and this function never grants execution.
SystemUpdatePreflight assess_system_update_preflight(
    const SystemUpdatePlan &plan, const SystemUpdatePreflightFacts &facts);

// Assigns only the strongest recovery level supported by observed evidence.
// Missing or partial inventory remains unknown; it is never treated as level E.
SystemUpdateRecoveryAssessment assess_system_update_recovery(
    const SystemUpdatePreflightFacts &facts);

// Confirms only the exact complete plan and latest ready preflight identified by the caller.
// This records an authorization decision; it never starts an update operation.
SystemUpdateConfirmation decide_system_update_confirmation(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateConfirmationIdentity &identity,
    SystemUpdateConfirmationDecision decision);

} // namespace ecosystem::inventory::pacman
