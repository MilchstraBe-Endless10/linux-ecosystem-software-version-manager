#include "flatpak_adapter.hpp"

#include "core_model.hpp"
#include "version_id.hpp"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <utility>

namespace ecosystem::inventory::flatpak_readonly {
namespace {

bool empty_after_trim(const std::string &value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return true;
    const auto last = value.find_last_not_of(" \t\r\n");
    return first > last;
}

} // namespace

FlatpakMockAdapter::FlatpakMockAdapter(FlatpakFixture fixture)
    : fixture_(std::move(fixture)) {}

std::string FlatpakMockAdapter::source_id() const
{
    return "flatpak-mock";
}

std::optional<std::string> FlatpakMockAdapter::icon_for(const std::string &app_id) const
{
    // Exact-key lookup only. Conflicting (distinct) icon associations for the
    // same app_id are ambiguous and fail closed (nullopt) regardless of input
    // order. Identical duplicate associations are preserved (not ambiguous).
    std::optional<std::string> resolved;
    bool ambiguous = false;
    for (const auto &association : fixture_.icons) {
        if (association.app_id != app_id) {
            continue;
        }
        if (!resolved.has_value()) {
            resolved = association.icon_name;
        } else if (*resolved != association.icon_name) {
            ambiguous = true;
            break;
        }
    }
    if (ambiguous || !resolved.has_value()) {
        return std::nullopt;
    }
    return resolved;
}

ecosystem::core::ScanSnapshot FlatpakMockAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    std::unordered_set<std::string> seen_for_duplicate;

    for (const auto &ref : fixture_.installed_refs) {
        // Required identity fields. Missing origin or any required field is an
        // explicit error; no fabricated installed row is produced.
        const bool valid_scope = ref.scope == "user" || ref.scope == "system";
        if (empty_after_trim(ref.app_id) || !valid_scope ||
            empty_after_trim(ref.install_root) || empty_after_trim(ref.architecture) ||
            empty_after_trim(ref.branch) || empty_after_trim(ref.origin)) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                    ecosystem::core::SourceOperation::parse,
                                    ecosystem::core::SourceErrorCode::invalid_identity,
                                    "flatpak ref has invalid identity (requires app_id, user/system scope, install_root, architecture, branch, and origin)",
                                    false});
            continue;
        }

        ecosystem::core::InstanceIdentity identity;
        identity.manager = "flatpak";
        identity.scope = ref.scope;
        identity.install_root = ref.install_root;
        identity.package_id = ref.app_id;
        identity.channel = "";
        identity.qualifier = "";
        identity.architecture = ref.architecture;
        identity.branch = ref.branch;
        identity.origin = ref.origin;

        const auto id_result = ecosystem::core::make_install_instance_id(identity);
        if (!id_result.id) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                    ecosystem::core::SourceOperation::parse,
                                    ecosystem::core::SourceErrorCode::invalid_identity,
                                    "flatpak ref produced invalid installation identity",
                                    false});
            continue;
        }

        const std::string instance_key = id_result.id->value;
        if (!seen_for_duplicate.insert(instance_key).second) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                    ecosystem::core::SourceOperation::parse,
                                    ecosystem::core::SourceErrorCode::duplicate_identity,
                                    "duplicate flatpak fixture identity: " + instance_key,
                                    false});
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = ref.app_id;
        instance.instance_id = *id_result.id;
        instance.version.descriptor.manager = "flatpak";
        instance.version.descriptor.raw = ref.version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::unknown;
        if (const auto icon = icon_for(ref.app_id)) {
            instance.icon_name = *icon;
        }

        result.instances.push_back(std::move(instance));
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

ecosystem::core::ScanSnapshot FlatpakMockAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    // Read-only mock: no candidate discovery. Update availability stays unknown
    // unless an explicit candidate is supplied through SnapshotInputs elsewhere.
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::flatpak_readonly
