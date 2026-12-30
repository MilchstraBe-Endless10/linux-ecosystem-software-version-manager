#include "pacman_core_snapshot_adapter.hpp"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ecosystem::inventory::pacman {

namespace {

void add_error(ecosystem::core::ScanSnapshot &result,
               ecosystem::core::SourceOperation operation,
               ecosystem::core::SourceErrorCode code,
               std::string message,
               bool retryable)
{
    ecosystem::core::SourceError error;
    error.source_id = result.source_id;
    error.operation = operation;
    error.code = code;
    error.message = std::move(message);
    error.retryable = retryable;
    result.errors.push_back(std::move(error));
    result.state = ecosystem::core::SnapshotState::partial;
}

} // namespace

ecosystem::core::ScanSnapshot to_scan_snapshot(
    const PacmanScanResult &scan_result,
    const ecosystem::core::SnapshotInputs &snapshot_inputs)
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = snapshot_inputs.source_id;
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.candidates.clear();

    if (!scan_result.available) {
        const std::string message = scan_result.errors.empty()
            ? "pacman local database is unavailable"
            : scan_result.errors.front();
        add_error(result, ecosystem::core::SourceOperation::discover_instances,
                  ecosystem::core::SourceErrorCode::unavailable, message, true);
    }

    std::set<std::string> seen_instance_ids;
    for (const auto &record : scan_result.packages) {
        if (record.instance_id.empty()) {
            add_error(result, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pacman package has no stable instance identity", false);
            continue;
        }
        if (record.name.empty()) {
            add_error(result, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pacman package has no software ID", false);
            continue;
        }
        if (!seen_instance_ids.insert(record.instance_id).second) {
            add_error(result, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::duplicate_identity,
                      "duplicate pacman installation identity: " + record.instance_id, false);
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = record.name;
        instance.instance_id.value = record.instance_id;
        instance.version.descriptor.manager = "pacman";
        instance.version.descriptor.raw = record.version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::unknown;
        instance.icon_name.clear();

        instance.identity = record.identity;

        result.instances.push_back(std::move(instance));
    }

    if (scan_result.available) {
        for (const auto &message : scan_result.errors) {
            add_error(result, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::malformed_data, message, false);
        }
    }

    if (result.errors.empty()) {
        result.state = scan_result.available
            ? ecosystem::core::SnapshotState::complete
            : ecosystem::core::SnapshotState::partial;
    }

    return result;
}

} // namespace ecosystem::inventory::pacman
