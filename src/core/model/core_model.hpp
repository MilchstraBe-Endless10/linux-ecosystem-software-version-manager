#pragma once

#include "version_id.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ecosystem::core {

struct SoftwareId {
    std::string value;
};

struct InstallInstanceId {
    std::string value;
};

struct InstanceIdentity {
    std::string manager;
    std::string scope;
    std::string install_root;
    std::string package_id;
    std::string channel;
    std::string qualifier;
    std::string architecture;
    std::string branch;
    std::string origin;
};

struct IdentityResult {
    std::optional<InstallInstanceId> id;
    std::string error;
};

IdentityResult make_install_instance_id(const InstanceIdentity &identity);

struct InstalledVersion {
    version_id_001::VersionDescriptor descriptor;
    std::string version_specifier; // manager requirement used for the installed tool, when known
};

enum class ExecutableMetadataState {
    unknown,
    observed,
    unavailable
};

struct ExecutableCommandEvidence {
    std::string command;
    std::string path; // absolute path when the manager provides one
    std::string source; // exact manager metadata field used
};

struct RuntimeAssociationEvidence {
    std::string runtime_name;
    std::string runtime_version;
    std::string source; // exact manager metadata field used
    std::string runtime_ref; // exact manager-provided ref when available
};

enum class PipxInjectedPackageInventoryState {
    unknown,
    complete
};

struct PipxInjectedPackageRecord {
    std::string package_name;
    std::string package_version;
};

struct PipxInjectedPackageInventoryEvidence {
    PipxInjectedPackageInventoryState state = PipxInjectedPackageInventoryState::unknown;
    std::vector<PipxInjectedPackageRecord> packages;
    std::string source;
    std::string detail;
};

struct CandidateImpactEvidence {
    std::string download_size; // manager-provided display value for this candidate ref
    std::string download_size_source;
    std::string runtime_ref; // runtime declared by the candidate app metadata
    std::string runtime_source;
    std::string permission_declaration_summary; // package metadata only; not effective permissions
    std::string permission_declaration_source;
};

enum class InstallSourceEvidenceState {
    unknown,
    manager_metadata_observed,
    user_confirmed
};

struct HistoricalInstallSourceEvidence {
    InstallSourceEvidenceState state = InstallSourceEvidenceState::unknown;
    std::string source_name;
    std::string source_uri;
    std::string channel;
};

enum class UpdateExecutionAuthorization {
    not_granted,
    granted
};

enum class QueryAuthorizationState {
    not_granted,
    authorized,
    invalidated
};

struct SourceQueryAuthorization {
    std::string source_id;
    std::string instance_id;
    std::string package_id;
    std::string source_uri;
    std::string channel;
    std::string operation;
    std::string source_fingerprint;
};

struct QueryAuthorizationResult {
    InstallInstanceId instance_id;
    QueryAuthorizationState state = QueryAuthorizationState::not_granted;
    std::string operation;
    std::string detail;
};

enum class UpdateSourceEvidenceBasis {
    unknown,
    install_metadata,
    current_manager_configuration,
    current_manager_query,
    user_confirmed
};

enum class TrustSource {
    unknown,
    official,
    vendor,
    community,
    local
};

enum class UpdateRisk {
    unknown,
    low,
    medium,
    high,
    critical
};

enum class UpdateStatus {
    unknown,
    candidate,
    no_candidate,
    observed_revision_matches,
    up_to_date,
    unavailable
};

enum class UpdateCheckStatus {
    no_candidate,
    observed_revision_matches,
    up_to_date,
    unavailable,
    cancelled
};

enum class UpdateCheckReason {
    unspecified,
    foreign_package_outside_sync_databases,
    cancelled,
    not_authorized,
    not_attempted,
    failed,
    source_stale
};

enum class MetadataFreshness {
    unknown,
    fresh,
    stale
};

enum class VersionRelation {
    unknown,
    less,
    equal,
    greater,
    incomparable
};

enum class SnapshotState {
    complete,
    partial
};

class ScanCancellationToken {
public:
    void cancel() noexcept { requested_.store(true, std::memory_order_relaxed); }
    bool is_cancelled() const noexcept { return requested_.load(std::memory_order_relaxed); }

private:
    std::atomic_bool requested_{false};
};

enum class SourceOperation {
    discover_instances,
    discover_candidates,
    parse,
    reconcile
};

enum class SourceErrorCode {
    unavailable,
    manager_unavailable,
    malformed_data,
    invalid_identity,
    duplicate_identity,
    unmatched_candidate,
    inconsistent_snapshot,
    other
};

struct SourceError {
    std::string source_id;
    SourceOperation operation = SourceOperation::parse;
    SourceErrorCode code = SourceErrorCode::other;
    std::string message;
    bool retryable = false;
};

enum class ManagerToolBackendState {
    unknown,
    verified,
    absent,
    unreadable,
    malformed,
    mismatched
};

struct ManagerToolBackendEvidence {
    ManagerToolBackendState state = ManagerToolBackendState::unknown;
    std::string detail;
};

enum class UpstreamIdentityState {
    unknown,
    verified,
    mapping_missing,
    ambiguous
};

struct InstalledInstance {
    SoftwareId software_id;
    InstallInstanceId instance_id;
    InstalledVersion version;
    TrustSource trust_source = TrustSource::unknown;
    UpdateRisk risk = UpdateRisk::unknown;
    std::string icon_name; // opaque icon identifier; empty when absent
    InstanceIdentity identity; // preserve source identity fields for UI details
    std::string source_revision; // immutable installed source revision, e.g. Flatpak commit
    std::string source_uri; // sanitized install artifact/repository URI; not necessarily part of identity
    HistoricalInstallSourceEvidence historical_source;
    ExecutableMetadataState executable_metadata_state = ExecutableMetadataState::unknown;
    std::vector<ExecutableCommandEvidence> executable_commands;
    std::string executable_metadata_detail;
    RuntimeAssociationEvidence runtime_association;
    PipxInjectedPackageInventoryEvidence pipx_injected_packages;
    std::string manager_configuration_path; // observed config, independent of artifact provenance
    std::string manager_tool_backend; // mise tool-level record, shared across versions
    ManagerToolBackendEvidence manager_tool_backend_evidence;
    UpstreamIdentityState upstream_identity_state = UpstreamIdentityState::unknown;
    std::string upstream_identity; // normalized project coordinate, e.g. github:owner/repo
    std::string upstream_identity_basis;
};

struct UpdateSourceEvidence {
    std::string source_name; // exact remote, registry or repository label when known
    std::string source_uri; // sanitized endpoint; empty when not available
    std::string channel; // exact branch, dist-tag or repository channel when known
    std::string checked_at_utc; // when this query ran, not the metadata publication time
    std::string metadata_revision; // source-specific immutable revision, ETag or commit
    MetadataFreshness freshness = MetadataFreshness::unknown;
    std::optional<bool> metadata_cached; // empty when the source cannot prove cache use
    std::string remote_ref; // exact source ref, e.g. Flatpak app/id/arch/branch
    std::string installation_scope;
    std::string installation_root;
    UpdateSourceEvidenceBasis basis = UpdateSourceEvidenceBasis::unknown;
    std::string configuration_key; // manager setting used for current-configuration evidence
    // A manager/source supplied poll floor. Zero means no declaration is available;
    // a negative value is invalid and must fail closed in scheduling.
    std::int64_t minimum_check_interval_seconds = 0;
    // Stable scope for server rate limits, independent of installation instance/scope.
    std::string rate_limit_scope;
};

struct UpdateCandidate {
    SoftwareId software_id;
    InstallInstanceId instance_id;
    InstalledVersion version;
    TrustSource trust_source = TrustSource::unknown;
    UpdateRisk risk = UpdateRisk::unknown;
    UpdateSourceEvidence source_evidence;
    CandidateImpactEvidence impact_evidence;
    // pipx may report an explicit pin state for a specific outdated entry.
    // Missing or malformed values remain unknown and are never inferred.
    std::optional<bool> pipx_pinned;
    std::string pipx_pin_evidence_source;
};

// A completed check with no candidate must distinguish an inconclusive empty
// result from a source-confirmed up-to-date result.
struct UpdateCheckResult {
    InstallInstanceId instance_id;
    UpdateCheckStatus status = UpdateCheckStatus::unavailable;
    UpdateSourceEvidence source_evidence;
    UpdateCheckReason reason = UpdateCheckReason::unspecified;
    std::string detail;
    bool request_attempted = true;
    bool retryable = false; // adapter classified this failure as temporary
    bool rate_limited = false; // explicit status/header/quota signal only
    bool rate_limit_time_known = false;
    std::int64_t rate_limit_until_epoch_seconds = 0;
    std::string rate_limit_scope;

    UpdateCheckResult() = default;
    UpdateCheckResult(InstallInstanceId id, UpdateCheckStatus checkStatus,
                      UpdateSourceEvidence evidence,
                      UpdateCheckReason checkReason = UpdateCheckReason::unspecified,
                      std::string checkDetail = {})
        : instance_id(std::move(id)), status(checkStatus),
          source_evidence(std::move(evidence)), reason(checkReason),
          detail(std::move(checkDetail))
    {
    }
};

struct SnapshotInputs {
    std::string source_id;
    std::string capture_id;
    std::uint64_t generation = 0;
    SnapshotState state = SnapshotState::complete;
    std::vector<InstalledInstance> instances;
    std::vector<UpdateCandidate> candidates;
    std::vector<SourceError> errors;
    std::vector<SourceQueryAuthorization> query_authorizations;
    std::shared_ptr<ScanCancellationToken> cancellation_token;
};

// Risk evidence for an installed instance's own source, resolved by a source
// adapter during an update check (for example the pacman sync repository that
// serves an installed package). Kept apart from UpdateCandidate::risk because
// no update is implied.
struct InstalledRiskAssessment {
    InstallInstanceId instance_id;
    UpdateRisk risk = UpdateRisk::unknown;
    std::string source_repository;
};

struct ScanSnapshot {
    std::string source_id;
    std::string capture_id;
    std::uint64_t generation = 0;
    SnapshotState state = SnapshotState::complete;
    std::vector<InstalledInstance> instances;
    std::vector<UpdateCandidate> candidates;
    std::vector<SourceError> errors;
    std::vector<UpdateCheckResult> update_checks;
    std::vector<QueryAuthorizationResult> query_authorizations;
    std::vector<InstalledRiskAssessment> installed_risks;
    std::shared_ptr<ScanCancellationToken> cancellation_token;
    bool cancelled = false;
};

class SourceAdapter {
public:
    virtual ~SourceAdapter() = default;
    virtual std::string source_id() const = 0;
    virtual ScanSnapshot discover_instances(const SnapshotInputs &snapshot_inputs) const = 0;
    virtual ScanSnapshot discover_candidates(const SnapshotInputs &snapshot_inputs) const = 0;
};

enum class SourceBindingState {
    bound,
    query_required,
    invalid_identity,
    unsupported_manager
};

struct UpdateSourceBinding {
    std::string manager;
    std::string adapter_id;
    std::string source_name;
    std::string source_uri;
    std::string channel;
};

struct SourceBindingResult {
    SourceBindingState state = SourceBindingState::unsupported_manager;
    std::optional<UpdateSourceBinding> binding;
    std::string reason;
};

// The registry maps installed instances to their manager adapter and only
// binds a channel when the installed identity contains exact source evidence.
std::string_view source_adapter_id(std::string_view manager) noexcept;
SourceBindingResult resolve_update_source(const InstanceIdentity &identity);

struct CoreRecord {
    InstalledInstance installed;
    std::optional<UpdateCandidate> candidate;
    UpdateStatus update_status = UpdateStatus::unknown;
    VersionRelation version_relation = VersionRelation::unknown;
    UpdateSourceEvidence update_source;
    UpdateExecutionAuthorization execution_authorization = UpdateExecutionAuthorization::not_granted;
    UpdateCheckReason update_check_reason = UpdateCheckReason::unspecified;
    std::string update_check_detail;
    std::optional<UpdateCheckResult> update_check_result;
    std::optional<QueryAuthorizationResult> query_authorization;
};

struct CoreSnapshot {
    SnapshotState state = SnapshotState::complete;
    std::vector<CoreRecord> records;
    std::vector<SourceError> errors;
};

enum class NotificationEventType {
    update_available,
    source_unavailable,
    source_check_failed,
    system_update_failed,
    system_update_completed,
    system_update_unknown
};

enum class NotificationEventOutcome {
    pending,
    failed,
    completed,
    unknown,
    resolved
};

struct NotificationEvent {
    std::string event_id;
    NotificationEventType type = NotificationEventType::update_available;
    NotificationEventOutcome outcome = NotificationEventOutcome::pending;
    bool pending = true;
    std::string source_category; // system, agent, cli, application, or unknown
    std::string source_id; // stable adapter/source identity; preserved for legacy rule scope
    std::string query_source_identity_id; // exact verified update-query source, opaque and optional
    std::string source_name;
    std::string instance_id;
    std::string software_id;
    std::string software_name;
    std::string current_version;
    std::string candidate_version;
    std::string related_run_id;
    std::string occurred_at_utc;
    std::string summary;
};

struct NotificationReconciliation {
    std::vector<NotificationEvent> events;
    std::vector<std::string> confirmed_instance_ids;
    std::vector<std::string> confirmed_source_ids;
};

// Build user-visible notification facts only from reconciled Core evidence.
// Raw source diagnostics and client-facing display text are never copied into
// the notification history.
NotificationReconciliation make_notification_reconciliation(
    const CoreSnapshot &snapshot, std::string related_run_id,
    std::string occurred_at_utc);
NotificationEvent make_system_update_notification_event(
    NotificationEventType type, std::string related_run_id,
    std::string occurred_at_utc);

CoreSnapshot reconcile_snapshots(const ScanSnapshot &installed,
                                 const ScanSnapshot &candidates);

struct SoftwareRowDto {
    std::string software_id;
    std::string instance_id;
    std::string installed_version;
    std::string candidate_version;
    UpdateStatus update_status = UpdateStatus::unknown;
    VersionRelation version_relation = VersionRelation::unknown;
    TrustSource candidate_trust = TrustSource::unknown;
    UpdateRisk candidate_risk = UpdateRisk::unknown;
    std::string icon_name; // opaque icon identifier; empty when absent
    std::string installed_source_revision;
    std::string installed_source_uri;
    HistoricalInstallSourceEvidence historical_source;
    UpdateExecutionAuthorization execution_authorization = UpdateExecutionAuthorization::not_granted;
    UpdateSourceEvidence update_source;
    UpdateCheckReason update_check_reason = UpdateCheckReason::unspecified;
    std::string update_check_detail;
};

std::vector<SoftwareRowDto> to_software_row_dtos(const CoreSnapshot &snapshot);

} // namespace ecosystem::core
