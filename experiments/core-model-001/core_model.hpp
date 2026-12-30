#pragma once

#include "version_id.hpp"

#include <cstdint>
#include <optional>
#include <string>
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
    candidate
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

enum class SourceOperation {
    discover_instances,
    discover_candidates,
    parse,
    reconcile
};

enum class SourceErrorCode {
    unavailable,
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

struct InstalledInstance {
    SoftwareId software_id;
    InstallInstanceId instance_id;
    InstalledVersion version;
    TrustSource trust_source = TrustSource::unknown;
    UpdateRisk risk = UpdateRisk::unknown;
    std::string icon_name; // opaque icon identifier; empty when absent
};

struct UpdateCandidate {
    SoftwareId software_id;
    InstallInstanceId instance_id;
    InstalledVersion version;
    TrustSource trust_source = TrustSource::unknown;
    UpdateRisk risk = UpdateRisk::unknown;
};

struct SnapshotInputs {
    std::string source_id;
    std::string capture_id;
    std::uint64_t generation = 0;
    SnapshotState state = SnapshotState::complete;
    std::vector<InstalledInstance> instances;
    std::vector<UpdateCandidate> candidates;
    std::vector<SourceError> errors;
};

struct ScanSnapshot {
    std::string source_id;
    std::string capture_id;
    std::uint64_t generation = 0;
    SnapshotState state = SnapshotState::complete;
    std::vector<InstalledInstance> instances;
    std::vector<UpdateCandidate> candidates;
    std::vector<SourceError> errors;
};

class SourceAdapter {
public:
    virtual ~SourceAdapter() = default;
    virtual std::string source_id() const = 0;
    virtual ScanSnapshot discover_instances(const SnapshotInputs &snapshot_inputs) const = 0;
    virtual ScanSnapshot discover_candidates(const SnapshotInputs &snapshot_inputs) const = 0;
};

struct CoreRecord {
    InstalledInstance installed;
    std::optional<UpdateCandidate> candidate;
    UpdateStatus update_status = UpdateStatus::unknown;
    VersionRelation version_relation = VersionRelation::unknown;
};

struct CoreSnapshot {
    SnapshotState state = SnapshotState::complete;
    std::vector<CoreRecord> records;
    std::vector<SourceError> errors;
};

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
};

std::vector<SoftwareRowDto> to_software_row_dtos(const CoreSnapshot &snapshot);

} // namespace ecosystem::core
