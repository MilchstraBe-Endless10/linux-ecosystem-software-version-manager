#pragma once

#include "pacman_update_execution.hpp"

#include <string>
#include <vector>

namespace ecosystem::inventory::pacman {

enum class SystemUpdateVerificationState {
    not_started,
    verifying,
    verified_complete,
    verified_with_identity_transitions,
    partially_verified,
    not_verified,
    execution_failed,
    execution_cancelled,
    unknown,
    cancelled,
    stale
};

enum class SystemUpdatePackageVerificationState {
    not_checked,
    verified,
    identity_transition_verified,
    unchanged,
    version_mismatch,
    missing,
    identity_mismatch,
    ambiguous
};

enum class SystemUpdateComponentChangeState {
    changed,
    unchanged,
    unknown
};

enum class SystemUpdateManualInterventionState {
    not_required,
    required,
    unknown
};

struct SystemUpdateTransactionRecord {
    std::string package_id;
    std::string previous_version;
    std::string new_version;
};

struct SystemUpdateVerificationRequest {
    SystemUpdatePlan plan;
    SystemUpdateRecoveryAssessment recovery;
    SystemUpdateExecutionState execution_state = SystemUpdateExecutionState::not_started;
    std::string run_id;
    std::string plan_fingerprint;
    std::string preflight_id;
    std::string execution_id;
    std::string previous_capture_id;
    // Upgrade records read from the pacman transaction log for the transaction
    // being verified; used only as evidence for identity transitions.
    std::vector<SystemUpdateTransactionRecord> transaction_records;
};

struct SystemUpdatePackageVerification {
    SystemUpdatePackageVerificationState state =
        SystemUpdatePackageVerificationState::version_mismatch;
    SystemUpdateComponentChangeState change_state =
        SystemUpdateComponentChangeState::unknown;
    std::string instance_id;
    std::string package_id;
    std::string previous_version;
    std::string expected_version;
    std::string actual_version;
    std::string previous_architecture;
    std::string actual_architecture;
    std::string identity_transition_detail;
};

struct SystemUpdateVerificationResult {
    SystemUpdateVerificationState state = SystemUpdateVerificationState::not_started;
    SystemUpdateExecutionState execution_state = SystemUpdateExecutionState::not_started;
    SystemUpdateRecoveryAssessment recovery;
    std::string run_id;
    std::string plan_fingerprint;
    std::string preflight_id;
    std::string execution_id;
    std::string verification_run_id;
    std::string verification_capture_id;
    std::size_t candidate_count = 0;
    std::size_t verified_count = 0;
    std::size_t identity_transition_verified_count = 0;
    std::size_t changed_count = 0;
    std::size_t unchanged_count = 0;
    std::size_t unknown_change_count = 0;
    SystemUpdateManualInterventionState manual_intervention_state =
        SystemUpdateManualInterventionState::unknown;
    std::string manual_intervention_detail;
    std::vector<SystemUpdatePackageVerification> packages;
    std::string detail;
};

SystemUpdateVerificationResult verify_system_update_after_scan(
    const SystemUpdateVerificationRequest &request,
    const ecosystem::core::ScanSnapshot &installed_snapshot,
    const std::string &verification_run_id);

} // namespace ecosystem::inventory::pacman
