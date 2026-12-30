#include "mise_adapter.hpp"

#include "core_model.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <string>
#include <utility>

namespace ecosystem::inventory::mise_json {
namespace {

std::string string_field(const QJsonObject &object, const QString &field)
{
    const QJsonValue value = object.value(field);
    return value.isString() ? value.toString().toStdString() : std::string{};
}

} // namespace

MiseJsonAdapter::MiseJsonAdapter(std::string json_text, std::string outdated_json_text)
    : json_text_(std::move(json_text)),
      outdated_json_text_(std::move(outdated_json_text))
{
}

std::string MiseJsonAdapter::source_id() const
{
    return "mise-json";
}

ecosystem::core::ScanSnapshot MiseJsonAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(json_text_.data(), static_cast<int>(json_text_.size())), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "mise JSON output must be an object keyed by tool name";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonObject root = document.object();
    for (auto tool_it = root.begin(); tool_it != root.end(); ++tool_it) {
        const std::string tool_name = tool_it.key().toStdString();
        const QJsonValue versions_value = tool_it.value();
        if (!versions_value.isArray()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "mise JSON entry for '" + tool_name + "' must be an array";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        const QJsonArray versions = versions_value.toArray();
        for (const QJsonValue &version_value : versions) {
            if (!version_value.isObject()) {
                ecosystem::core::SourceError error;
                error.source_id = source_id();
                error.operation = ecosystem::core::SourceOperation::parse;
                error.code = ecosystem::core::SourceErrorCode::malformed_data;
                error.message = "mise version record for '" + tool_name + "' must be an object";
                error.retryable = false;
                result.state = ecosystem::core::SnapshotState::partial;
                result.errors.push_back(std::move(error));
                continue;
            }

            const QJsonObject record = version_value.toObject();
            const bool installed = record.value("installed").toBool(false);
            if (!installed) {
                continue;
            }

            const std::string version = string_field(record, "version");
            const std::string install_path = string_field(record, "install_path");
            if (version.empty() || install_path.empty()) {
                ecosystem::core::SourceError error;
                error.source_id = source_id();
                error.operation = ecosystem::core::SourceOperation::parse;
                error.code = ecosystem::core::SourceErrorCode::invalid_identity;
                error.message = "installed mise record for '" + tool_name +
                                "' requires version and install_path";
                error.retryable = false;
                result.state = ecosystem::core::SnapshotState::partial;
                result.errors.push_back(std::move(error));
                continue;
            }

            // Identity is deliberately limited to stable installation facts.
            // mise's requested_version and source/sources describe configuration
            // selection, not the installation instance, so they are excluded.
            // Core has no provenance/active fields; that capability gap is retained
            // and not encoded into identity or origin.
            ecosystem::core::InstanceIdentity identity;
            identity.manager = "mise";
            identity.scope = "unknown";
            identity.install_root = install_path;
            identity.package_id = tool_name;
            identity.channel = "";
            identity.qualifier = "";
            identity.architecture = "";
            identity.branch = "";
            identity.origin = "mise";

            const auto identity_result = ecosystem::core::make_install_instance_id(identity);
            if (!identity_result.id) {
                ecosystem::core::SourceError error;
                error.source_id = source_id();
                error.operation = ecosystem::core::SourceOperation::parse;
                error.code = ecosystem::core::SourceErrorCode::invalid_identity;
                error.message = "mise record for '" + tool_name + "' produced invalid identity";
                error.retryable = false;
                result.state = ecosystem::core::SnapshotState::partial;
                result.errors.push_back(std::move(error));
                continue;
            }

            ecosystem::core::InstalledInstance instance;
            instance.software_id.value = tool_name;
            instance.instance_id = *identity_result.id;
            instance.version.descriptor.manager = "mise";
            instance.version.descriptor.raw = version;
            instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
            instance.trust_source = ecosystem::core::TrustSource::local;
            instance.risk = ecosystem::core::UpdateRisk::unknown;
            result.instances.push_back(std::move(instance));
        }
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

ecosystem::core::ScanSnapshot MiseJsonAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    if (outdated_json_text_.empty()) {
        return result;
    }

    // Reuse the installed parser so malformed records cannot be silently
    // skipped and then mistaken for a unique candidate-to-instance mapping.
    const auto installed_snapshot = discover_instances(snapshot_inputs);
    if (!installed_snapshot.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors = installed_snapshot.errors;
        return result;
    }
    const auto &installed_instances = installed_snapshot.instances;

    // Parse outdated JSON.
    QJsonParseError outdated_parse_error;
    const QJsonDocument outdated_document = QJsonDocument::fromJson(
        QByteArray(outdated_json_text_.data(),
                   static_cast<int>(outdated_json_text_.size())),
        &outdated_parse_error);
    if (outdated_parse_error.error != QJsonParseError::NoError ||
        !outdated_document.isObject()) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "mise outdated JSON output must be an object keyed by tool name";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonObject outdated_root = outdated_document.object();
    for (auto tool_it = outdated_root.begin(); tool_it != outdated_root.end();
         ++tool_it) {
        const std::string tool_name = tool_it.key().toStdString();
        const QJsonValue entry_value = tool_it.value();
        if (!entry_value.isObject()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "mise outdated record for '" + tool_name +
                            "' must be an object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        const QJsonObject entry = entry_value.toObject();
        const std::string current = string_field(entry, "current");
        const std::string latest = string_field(entry, "latest");
        if (current.empty() || latest.empty()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "mise outdated record for '" + tool_name +
                            "' requires current and latest";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        // Match by exact tool name and exact current version. Only emit when
        // the mapping to an installed instance is unique.
        std::vector<ecosystem::core::InstalledInstance> matches;
        for (const auto &instance : installed_instances) {
            if (instance.software_id.value == tool_name &&
                instance.version.descriptor.raw == current) {
                matches.push_back(instance);
            }
        }
        if (matches.size() != 1) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::discover_candidates;
            error.code = ecosystem::core::SourceErrorCode::unmatched_candidate;
            error.message = "mise outdated current version for '" + tool_name +
                            "' does not map to exactly one installed instance";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        ecosystem::core::UpdateCandidate candidate;
        candidate.software_id.value = tool_name;
        candidate.instance_id = matches.front().instance_id;
        candidate.version.descriptor.manager = "mise";
        candidate.version.descriptor.raw = latest;
        candidate.version.descriptor.scheme =
            version_id_001::VersionScheme::opaque;
        candidate.trust_source = ecosystem::core::TrustSource::local;
        candidate.risk = ecosystem::core::UpdateRisk::unknown;
        result.candidates.push_back(std::move(candidate));
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

} // namespace ecosystem::inventory::mise_json
