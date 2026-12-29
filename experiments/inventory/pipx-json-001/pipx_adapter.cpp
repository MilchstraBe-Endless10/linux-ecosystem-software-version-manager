#include "pipx_adapter.hpp"

#include "core_model.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <string>
#include <utility>

namespace ecosystem::inventory::pipx {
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

std::string join_path(const std::string &home, const std::string &key)
{
    std::string h = trimmed(home);
    while (!h.empty() && h.back() == '/') {
        h.pop_back();
    }
    if (h.empty()) {
        return key;
    }
    return h + "/" + key;
}

void add_error(ecosystem::core::ScanSnapshot &result, const std::string &source_id,
               ecosystem::core::SourceOperation operation,
               ecosystem::core::SourceErrorCode code, std::string message)
{
    ecosystem::core::SourceError error;
    error.source_id = source_id;
    error.operation = operation;
    error.code = code;
    error.message = std::move(message);
    error.retryable = false;
    result.state = ecosystem::core::SnapshotState::partial;
    result.errors.push_back(std::move(error));
}

} // namespace

PipxAdapter::PipxAdapter(std::string json_text)
    : json_text_(std::move(json_text))
{
}

PipxAdapter::PipxAdapter(std::string json_text, std::string pipx_home)
    : json_text_(std::move(json_text)), pipx_home_(std::move(pipx_home))
{
}

std::string PipxAdapter::source_id() const
{
    return "pipx";
}

ecosystem::core::ScanSnapshot PipxAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    const std::string sid = source_id();

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(json_text_.data(), static_cast<int>(json_text_.size())), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        add_error(result, sid, ecosystem::core::SourceOperation::parse,
                  ecosystem::core::SourceErrorCode::malformed_data,
                  "pipx installed snapshot must be a JSON object");
        return result;
    }

    const QJsonObject root = document.object();

    const std::string pipx_spec_version = string_field(root, QStringLiteral("pipx_spec_version"));
    if (pipx_spec_version != "0.1") {
        add_error(result, sid, ecosystem::core::SourceOperation::parse,
                  ecosystem::core::SourceErrorCode::malformed_data,
                  "unsupported or missing pipx_spec_version (expected \"0.1\")");
        return result;
    }

    const QJsonValue venvs_value = root.value(QStringLiteral("venvs"));
    if (!venvs_value.isObject()) {
        add_error(result, sid, ecosystem::core::SourceOperation::parse,
                  ecosystem::core::SourceErrorCode::malformed_data,
                  "pipx installed snapshot 'venvs' field must be an object");
        return result;
    }

    const QJsonObject venvs = venvs_value.toObject();
    const std::string home = trimmed(pipx_home_);

    for (auto it = venvs.begin(); it != venvs.end(); ++it) {
        const std::string venv_key = it.key().toStdString();
        const QJsonValue entry_value = it.value();
        if (venv_key.empty()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx venv key must be non-empty");
            continue;
        }
        if (!entry_value.isObject()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::malformed_data,
                      "pipx venv entry for '" + venv_key + "' must be an object");
            continue;
        }

        const QJsonObject entry = entry_value.toObject();
        const QJsonValue metadata_value = entry.value(QStringLiteral("metadata"));
        if (!metadata_value.isObject()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::malformed_data,
                      "pipx venv entry for '" + venv_key + "' is missing metadata");
            continue;
        }
        const QJsonObject metadata = metadata_value.toObject();

        const std::string metadata_version =
            string_field(metadata, QStringLiteral("pipx_metadata_version"));
        if (metadata_version != "0.12") {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::malformed_data,
                      "unsupported or missing pipx_metadata_version for venv '" + venv_key + "' (expected \"0.12\")");
            continue;
        }

        const QJsonValue environment_value = metadata.value(QStringLiteral("environment"));
        if (environment_value.isUndefined()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx metadata for venv '" + venv_key +
                          "' is missing environment");
            continue;
        }
        if (environment_value.isNull()) {
            // documented: environment may be null
        } else if (environment_value.isString()) {
            const std::string environment_name = environment_value.toString().toStdString();
            if (environment_name != venv_key) {
                add_error(result, sid, ecosystem::core::SourceOperation::parse,
                          ecosystem::core::SourceErrorCode::invalid_identity,
                          "pipx metadata environment '" + environment_name +
                              "' does not match venv key '" + venv_key + "'");
                continue;
            }
        } else {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx metadata environment for venv '" + venv_key +
                          "' must be null or a string");
            continue;
        }

        const QJsonValue main_package_value = metadata.value(QStringLiteral("main_package"));
        if (!main_package_value.isObject()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::malformed_data,
                      "pipx venv entry for '" + venv_key + "' is missing main_package");
            continue;
        }
        const QJsonObject main_package = main_package_value.toObject();

        const std::string package_name = string_field(main_package, QStringLiteral("package"));
        const std::string package_version = string_field(main_package, QStringLiteral("package_version"));

        if (package_name.empty()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx main_package for venv '" + venv_key + "' is missing the canonical package name");
            continue;
        }
        if (package_version.empty()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx main_package for venv '" + venv_key + "' is missing package_version");
            continue;
        }
        if (home.empty()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx adapter requires an explicit pipx home/root");
            continue;
        }

        const std::string install_root = join_path(home, venv_key);

        ecosystem::core::InstanceIdentity identity;
        identity.manager = "pipx";
        identity.scope = "user";
        identity.install_root = install_root;
        identity.package_id = package_name;
        identity.channel = "";
        identity.qualifier = "";
        identity.architecture = "";
        identity.branch = "";
        identity.origin = "";

        const auto identity_result = ecosystem::core::make_install_instance_id(identity);
        if (!identity_result.id) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx record for venv '" + venv_key + "' produced invalid identity");
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = package_name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor.manager = "pipx";
        instance.version.descriptor.raw = package_version;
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

ecosystem::core::ScanSnapshot PipxAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::pipx