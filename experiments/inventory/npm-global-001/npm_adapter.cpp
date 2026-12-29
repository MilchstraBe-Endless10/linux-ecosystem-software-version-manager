#include "npm_adapter.hpp"

#include "core_model.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <string>
#include <utility>

namespace ecosystem::inventory::npm_global {
namespace {

std::string string_field(const QJsonObject &object, const QString &field)
{
    const QJsonValue value = object.value(field);
    return value.isString() ? value.toString().toStdString() : std::string{};
}

std::string trimmed(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

} // namespace

NpmGlobalAdapter::NpmGlobalAdapter(std::string json_text)
    : json_text_(std::move(json_text))
{
}

NpmGlobalAdapter::NpmGlobalAdapter(std::string json_text, std::string global_prefix)
    : json_text_(std::move(json_text)), global_prefix_(std::move(global_prefix))
{
}

std::string NpmGlobalAdapter::source_id() const
{
    return "npm-global";
}

ecosystem::core::ScanSnapshot NpmGlobalAdapter::discover_instances(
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
        error.message = "npm ls JSON output must be an object";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonObject root = document.object();

    std::string prefix = trimmed(global_prefix_);
    const QString path_field = QStringLiteral("path");
    if (prefix.empty() && root.contains(path_field) && root.value(path_field).isString()) {
        const std::string root_path = trimmed(root.value(path_field).toString().toStdString());
        if (!root_path.empty()) {
            prefix = root_path;
        }
    }
    const QJsonValue dependencies_value = root.value(QStringLiteral("dependencies"));
    if (dependencies_value.isUndefined() || dependencies_value.isNull()) {
        return result;
    }
    if (!dependencies_value.isObject()) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "npm ls 'dependencies' field must be an object";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonObject dependencies = dependencies_value.toObject();
    for (auto it = dependencies.begin(); it != dependencies.end(); ++it) {
        const std::string package_name = it.key().toStdString();
        const QJsonValue record_value = it.value();
        if (!record_value.isObject()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "npm ls record for '" + package_name + "' must be an object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        const QJsonObject record = record_value.toObject();
        const std::string version = string_field(record, QStringLiteral("version"));
        if (package_name.empty() || version.empty()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "npm global record requires package name and version";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        if (prefix.empty()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "npm global record requires a global prefix or root path";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        // Identity contains only stable installation facts. Version, resolved,
        // extraneous, overridden, patched and other npm metadata are deliberately
        // excluded; they are selectors or descriptive metadata, not identity.
        ecosystem::core::InstanceIdentity identity;
        identity.manager = "npm";
        identity.scope = "unknown";
        identity.install_root = prefix;
        identity.package_id = package_name;
        identity.channel = "";
        identity.qualifier = "";
        identity.architecture = "";
        identity.branch = "";
        identity.origin = "";

        const auto identity_result = ecosystem::core::make_install_instance_id(identity);
        if (!identity_result.id) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "npm global record for '" + package_name + "' produced invalid identity";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = package_name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor.manager = "npm";
        instance.version.descriptor.raw = version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::unknown;
        result.instances.push_back(std::move(instance));
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

ecosystem::core::ScanSnapshot NpmGlobalAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::npm_global