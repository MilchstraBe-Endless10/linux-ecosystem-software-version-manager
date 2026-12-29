#include "pipx_adapter.hpp"

#include "cli_path.hpp"

#include "core_model.hpp"
#include "process_path.hpp"

#include "version_id.hpp"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QDir>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ecosystem::inventory::pipx {
namespace {

const QStringList pipxListArguments{
    QStringLiteral("list"),
    QStringLiteral("--json")
};

const QStringList pipxListOutdatedArguments{
    QStringLiteral("list"),
    QStringLiteral("--outdated"),
    QStringLiteral("--output"),
    QStringLiteral("json")
};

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

bool ascii_alphanumeric(unsigned char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
        || (ch >= '0' && ch <= '9');
}

bool valid_injected_package_name(const std::string &value)
{
    if (value.empty() || value.size() > 255
        || !ascii_alphanumeric(static_cast<unsigned char>(value.front()))
        || !ascii_alphanumeric(static_cast<unsigned char>(value.back()))) {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return ascii_alphanumeric(ch) || ch == '-' || ch == '_' || ch == '.';
    });
}

bool valid_injected_package_version(const std::string &value)
{
    return !value.empty() && value.size() <= 256
        && std::none_of(value.begin(), value.end(), [](unsigned char ch) {
            return ch < 0x20 || ch == 0x7f;
        });
}

std::string normalized_injected_package_name(const std::string &value)
{
    std::string normalized;
    normalized.reserve(value.size());
    bool separator = false;
    for (unsigned char ch : value) {
        if (ch == '-' || ch == '_' || ch == '.') {
            if (!separator)
                normalized.push_back('-');
            separator = true;
        } else {
            const unsigned char lower = ch >= 'A' && ch <= 'Z'
                ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
            normalized.push_back(static_cast<char>(lower));
            separator = false;
        }
    }
    return normalized;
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

ProcessResult run_process(const QString &program, const QStringList &arguments,
                          int timeout_ms, int max_output_bytes)
{
    ProcessResult result;
    if (timeout_ms <= 0 || max_output_bytes <= 0) {
        result.std_err = QStringLiteral("timeout and output limit must be positive");
        return result;
    }

    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);

    if (QStandardPaths::findExecutable(program).isEmpty()
        && !ecosystem::core::program_path_entry_exists(program, environment.value(QStringLiteral("PATH")))) {
        result.executable_missing = true;
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    process.start();
    if (!process.waitForStarted(std::min(timeout_ms, 5000))) {
        result.std_err = process.errorString();
        return result;
    }
    result.started = true;

    QByteArray stdout_output;
    QByteArray stderr_output;
    bool outputLimitReached = false;
    const auto drainOutput = [&] {
        const QByteArray stdout_chunk = process.readAllStandardOutput();
        const QByteArray stderr_chunk = process.readAllStandardError();

        qsizetype remaining = max_output_bytes - stdout_output.size() - stderr_output.size();
        if (remaining < 0)
            remaining = 0;

        if (stdout_chunk.size() > remaining) {
            if (remaining > 0)
                stdout_output.append(stdout_chunk.constData(), remaining);
            outputLimitReached = true;
            remaining = 0;
        } else {
            stdout_output.append(stdout_chunk);
            remaining -= stdout_chunk.size();
        }

        if (stderr_chunk.size() > remaining) {
            if (remaining > 0)
                stderr_output.append(stderr_chunk.constData(), remaining);
            if (!stderr_chunk.isEmpty())
                outputLimitReached = true;
        } else {
            stderr_output.append(stderr_chunk);
        }
    };

    while (process.state() != QProcess::NotRunning) {
        drainOutput();
        if (outputLimitReached) {
            process.kill();
            process.waitForFinished(1000);
            drainOutput();
            result.output_truncated = true;
            break;
        }

        const int remainingMs = timeout_ms - static_cast<int>(timer.elapsed());
        if (remainingMs <= 0) {
            process.kill();
            process.waitForFinished(1000);
            drainOutput();
            result.timed_out = true;
            break;
        }
        process.waitForReadyRead(std::min(remainingMs, 50));
    }
    drainOutput();

    result.exit_code = process.exitCode();
    result.std_out = QString::fromUtf8(stdout_output);
    result.std_err = QString::fromUtf8(stderr_output);
    if (process.exitStatus() == QProcess::CrashExit && result.std_err.isEmpty())
        result.std_err = QStringLiteral("pipx process crashed");
    return result;
}

ParseResult parse_pipx_list_output_impl(const QString &output, const std::string &pipx_home)
{
    ParseResult result;
    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(
        output.toUtf8(), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = "pipx list JSON output must be an object";
        return result;
    }

    const QJsonObject root = document.object();

    const std::string pipx_spec_version = string_field(root, QStringLiteral("pipx_spec_version"));
    if (pipx_spec_version != "0.1") {
        result.error = "unsupported or missing pipx_spec_version (expected \"0.1\")";
        return result;
    }

    const QJsonValue venvs_value = root.value(QStringLiteral("venvs"));
    if (!venvs_value.isObject()) {
        result.error = "pipx list output 'venvs' field must be an object";
        return result;
    }

    const QJsonObject venvs = venvs_value.toObject();
    const std::string home = trimmed(pipx_home);

    for (auto it = venvs.begin(); it != venvs.end(); ++it) {
        const std::string venv_key = it.key().toStdString();
        const QJsonValue entry_value = it.value();
        if (venv_key.empty()) {
            result.error = "pipx venv key must be non-empty";
            result.rows.clear();
            return result;
        }
        if (!entry_value.isObject()) {
            result.error = "pipx venv entry for '" + venv_key + "' must be an object";
            result.rows.clear();
            return result;
        }

        const QJsonObject entry = entry_value.toObject();
        const QJsonValue metadata_value = entry.value(QStringLiteral("metadata"));
        if (!metadata_value.isObject()) {
            result.error = "pipx venv entry for '" + venv_key + "' is missing metadata";
            result.rows.clear();
            return result;
        }
        const QJsonObject metadata = metadata_value.toObject();

        const std::string metadata_version =
            string_field(metadata, QStringLiteral("pipx_metadata_version"));
        if (metadata_version != "0.12") {
            result.error = "unsupported or missing pipx_metadata_version for venv '" + venv_key + "' (expected \"0.12\")";
            result.rows.clear();
            return result;
        }

        const QJsonValue environment_value = metadata.value(QStringLiteral("environment"));
        if (environment_value.isUndefined()) {
            result.error = "pipx metadata for venv '" + venv_key + "' is missing environment";
            result.rows.clear();
            return result;
        }
        if (environment_value.isNull()) {
            // documented: environment may be null
        } else if (environment_value.isString()) {
            const std::string environment_name = environment_value.toString().toStdString();
            if (environment_name != venv_key) {
                result.error = "pipx metadata environment '" + environment_name +
                              "' does not match venv key '" + venv_key + "'";
                result.rows.clear();
                return result;
            }
        } else {
            result.error = "pipx metadata environment for venv '" + venv_key + "' must be null or a string";
            result.rows.clear();
            return result;
        }

        const QJsonValue main_package_value = metadata.value(QStringLiteral("main_package"));
        if (!main_package_value.isObject()) {
            result.error = "pipx venv entry for '" + venv_key + "' is missing main_package";
            result.rows.clear();
            return result;
        }
        const QJsonObject main_package = main_package_value.toObject();

        const std::string package_name = string_field(main_package, QStringLiteral("package"));
        const std::string package_version = string_field(main_package, QStringLiteral("package_version"));

        if (package_name.empty()) {
            result.error = "pipx main_package for venv '" + venv_key + "' is missing the canonical package name";
            result.rows.clear();
            return result;
        }
        if (package_version.empty()) {
            result.error = "pipx main_package for venv '" + venv_key + "' is missing package_version";
            result.rows.clear();
            return result;
        }
        // package_or_url and pip_args are intentionally ignored: they may contain credentials.

        if (home.empty()) {
            result.error = "pipx adapter requires an explicit pipx home/root";
            result.rows.clear();
            return result;
        }

        PipxRow row;
        row.venv_key = venv_key;
        row.package_name = package_name;
        row.package_version = package_version;
        row.injected_packages.source = "pipx list --json metadata.injected_packages";
        row.injected_packages.detail =
            "pipx metadata did not include the injected_packages field";
        const QJsonValue injected_packages_value =
            metadata.value(QStringLiteral("injected_packages"));
        if (!injected_packages_value.isUndefined()) {
            if (!injected_packages_value.isObject()) {
                row.injected_packages.detail =
                    "pipx injected_packages metadata has an unsupported format";
                row.injected_package_metadata_error =
                    "pipx metadata injected_packages field has an unsupported format";
            } else {
                const QJsonObject injected_packages = injected_packages_value.toObject();
                std::vector<ecosystem::core::PipxInjectedPackageRecord> packages;
                std::vector<std::string> normalized_names;
                bool inventory_valid = true;
                for (auto package_it = injected_packages.begin();
                     package_it != injected_packages.end(); ++package_it) {
                    const std::string injected_name = package_it.key().toStdString();
                    if (!valid_injected_package_name(injected_name)
                        || !package_it.value().isObject()) {
                        inventory_valid = false;
                        break;
                    }
                    const std::string normalized_name =
                        normalized_injected_package_name(injected_name);
                    if (std::find(normalized_names.begin(), normalized_names.end(),
                                  normalized_name) != normalized_names.end()) {
                        inventory_valid = false;
                        break;
                    }
                    normalized_names.push_back(normalized_name);

                    const QJsonObject package_metadata = package_it.value().toObject();
                    const QJsonValue package_name_value =
                        package_metadata.value(QStringLiteral("package"));
                    if (package_name_value.isUndefined()
                        || (!package_name_value.isNull()
                            && (!package_name_value.isString()
                                || !valid_injected_package_name(
                                    package_name_value.toString().toStdString())))) {
                        inventory_valid = false;
                        break;
                    }
                    const QJsonValue package_version_value =
                        package_metadata.value(QStringLiteral("package_version"));
                    if (!package_version_value.isString()) {
                        inventory_valid = false;
                        break;
                    }
                    const std::string injected_version =
                        trimmed(package_version_value.toString().toStdString());
                    if (!valid_injected_package_version(injected_version)) {
                        inventory_valid = false;
                        break;
                    }
                    packages.push_back({injected_name, injected_version});
                }

                if (inventory_valid) {
                    row.injected_packages.state =
                        ecosystem::core::PipxInjectedPackageInventoryState::complete;
                    row.injected_packages.packages = std::move(packages);
                    row.injected_packages.detail =
                        "complete injected package inventory from pipx metadata";
                } else {
                    row.injected_packages.detail =
                        "pipx injected_packages metadata is malformed; inventory is unknown";
                    row.injected_package_metadata_error =
                        "pipx metadata injected_packages entries are malformed";
                }
            }
        }
        const QJsonValue python_version_value = entry.value(QStringLiteral("python_version"));
        row.python_version = python_version_value.isString() ? python_version_value.toString().toStdString() : std::string{};
        const QJsonValue appsValue = main_package.value(QStringLiteral("apps"));
        if (!appsValue.isUndefined()) {
            if (!appsValue.isArray()) {
                result.error = "pipx apps metadata for venv '" + venv_key + "' must be an array";
                result.rows.clear();
                return result;
            }
            row.executable_metadata_observed = true;
            for (const QJsonValue &appValue : appsValue.toArray()) {
                const QString command = appValue.toString().trimmed();
                if (!appValue.isString() || !ecosystem::core::is_valid_cli_command_name(command)) {
                    result.error = "pipx apps metadata for venv '" + venv_key + "' contains an invalid command";
                    result.rows.clear();
                    return result;
                }
                row.executable_commands.push_back(command.toStdString());
            }
        }
        result.rows.push_back(std::move(row));
    }

    result.ok = true;
    return result;
}

} // namespace

ParseResult parse_pipx_list_output(const QString &output, const std::string &pipx_home)
{
    return parse_pipx_list_output_impl(output, pipx_home);
}

ProcessResult run_pipx_list(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("pipx"), pipxListArguments, timeout_ms, max_output_bytes);
}

std::string resolve_pipx_home(const std::string &home_dir, bool legacy_pipx_exists)
{
    const QString env_value = qEnvironmentVariable("PIPX_HOME");
    const std::string trimmed_value = trimmed(env_value.toStdString());
    if (!trimmed_value.empty()) {
        return trimmed_value;
    }
    const std::string legacy_path = home_dir + "/.local/pipx";
    if (legacy_pipx_exists) {
        return legacy_path;
    }
    return home_dir + "/.local/share/pipx";
}

std::string resolve_pipx_home()
{
    const std::string home = QDir::homePath().toStdString();
    const bool legacy_exists = QDir(QString::fromStdString(home + "/.local/pipx")).exists();
    return resolve_pipx_home(home, legacy_exists);
}

PipxAdapter::PipxAdapter(ProcessRunner runner, int timeout_ms, int max_output_bytes)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &program, const QStringList &arguments, int timeout, int outputLimit) {
              return run_process(program, arguments, timeout, outputLimit);
          })),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024)),
      fixture_mode_(false)
{
}

PipxAdapter::PipxAdapter(std::string json_text)
    : json_text_(std::move(json_text)), fixture_mode_(true)
{
}

PipxAdapter::PipxAdapter(std::string json_text, std::string pipx_home)
    : json_text_(std::move(json_text)), pipx_home_(std::move(pipx_home)), fixture_mode_(true)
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

    std::string json_text;
    std::string home;

    if (fixture_mode_) {
        json_text = json_text_;
        home = pipx_home_;
    } else {
        const ProcessResult process = runner_(QStringLiteral("pipx"), pipxListArguments,
                                             timeout_ms_, max_output_bytes_);
        const auto addProcessError = [&](ecosystem::core::SourceOperation operation,
                                         ecosystem::core::SourceErrorCode code,
                                         const std::string &message, bool retryable) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id, operation, code, message, retryable});
        };

        if (process.executable_missing) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::manager_unavailable,
                            "pipx CLI not found on PATH", false);
            return result;
        }
        if (!process.started) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::unavailable,
                            "pipx list did not start", true);
            return result;
        }
        if (process.timed_out) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::unavailable,
                            "pipx list timed out", true);
            return result;
        }
        if (process.output_truncated) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::malformed_data,
                            "pipx list output exceeded the configured byte limit", false);
            return result;
        }

        json_text = process.std_out.toStdString();
        if (process.exit_code != 0) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                    ecosystem::core::SourceOperation::discover_instances,
                                    ecosystem::core::SourceErrorCode::unavailable,
                                    "pipx list exited with code " + std::to_string(process.exit_code),
                                    true});
        }

        home = pipx_home_.empty() ? resolve_pipx_home() : pipx_home_;
    }

    const ParseResult parsed = parse_pipx_list_output(QString::fromStdString(json_text), home);
    if (!parsed.ok) {
        add_error(result, sid, ecosystem::core::SourceOperation::parse,
                  ecosystem::core::SourceErrorCode::malformed_data,
                  "pipx list parse failed: " + parsed.error);
        return result;
    }

    std::vector<std::string> seen;
    for (const auto &row : parsed.rows) {
        ecosystem::core::InstanceIdentity identity;
        identity.manager = "pipx";
        identity.scope = "user";
        identity.install_root = join_path(home, row.venv_key);
        identity.package_id = row.package_name;
        identity.channel = "";
        identity.qualifier = row.venv_key;
        identity.architecture = "";
        identity.branch = "";
        identity.origin = "";

        const auto identity_result = ecosystem::core::make_install_instance_id(identity);
        if (!identity_result.id) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "pipx record for venv '" + row.venv_key + "' produced invalid identity");
            continue;
        }

        bool duplicate = false;
        for (const auto &value : seen) {
            if (value == identity_result.id->value) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::duplicate_identity,
                      "duplicate pipx installation identity: " + identity_result.id->value);
            continue;
        }
        seen.push_back(identity_result.id->value);

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = row.package_name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor.manager = "pipx";
        instance.version.descriptor.raw = row.package_version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::unknown;
        instance.identity = identity;
        instance.executable_metadata_state = row.executable_metadata_observed
            ? ecosystem::core::ExecutableMetadataState::observed
            : ecosystem::core::ExecutableMetadataState::unknown;
        instance.executable_metadata_detail = row.executable_metadata_observed
            ? "command names from pipx metadata apps"
            : "pipx metadata did not include exposed command names";
        instance.pipx_injected_packages = row.injected_packages;
        if (!row.injected_package_metadata_error.empty()) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::malformed_data,
                      row.injected_package_metadata_error);
        }
        if (!row.python_version.empty()) {
            instance.runtime_association = {
                "Python", row.python_version, "pipx venv metadata python_version", {}};
        }
        for (const std::string &command : row.executable_commands) {
            instance.executable_commands.push_back({command, {}, "pipx metadata apps"});
        }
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
    result.cancellation_token = snapshot_inputs.cancellation_token;

    const std::string sid = source_id();
    std::vector<const ecosystem::core::InstalledInstance *> instances;
    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager == sid)
            instances.push_back(&instance);
    }
    if (instances.empty())
        return result;

    const std::string checkedAt = QDateTime::currentDateTimeUtc()
        .toString(Qt::ISODateWithMs).toStdString();
    ecosystem::core::UpdateSourceEvidence evidence;
    evidence.source_name = "pipx configured package index (effective URL not exposed)";
    evidence.channel = "pipx outdated check";
    evidence.checked_at_utc = checkedAt;
    // pipx delegates to each venv's configured pip/uv backend and does not
    // expose the effective index URL or cache provenance in its JSON result.
    evidence.freshness = ecosystem::core::MetadataFreshness::unknown;

    const auto addError = [&](ecosystem::core::SourceErrorCode code,
                              const std::string &message, bool retryable) {
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back({sid,
                                ecosystem::core::SourceOperation::discover_candidates,
                                code, message, retryable});
    };
    const auto cancellationRequested = [&] {
        return result.cancellation_token && result.cancellation_token->is_cancelled();
    };
    const auto markCancelled = [&] {
        result.cancelled = true;
        result.state = ecosystem::core::SnapshotState::partial;
        for (const auto *instance : instances) {
            ecosystem::core::UpdateCheckResult check{instance->instance_id,
                ecosystem::core::UpdateCheckStatus::cancelled, evidence};
            check.reason = ecosystem::core::UpdateCheckReason::cancelled;
            check.detail = "检查已取消，未发起 pipx 更新查询";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
        }
    };
    std::vector<bool> unavailable(instances.size(), false);
    std::vector<bool> hasCandidate(instances.size(), false);
    std::vector<bool> skipped(instances.size(), false);
    bool globalFailure = false;

    const auto markAllUnavailable = [&] {
        for (std::size_t i = 0; i < unavailable.size(); ++i)
            unavailable[i] = true;
    };
    const auto appendUnavailableChecks = [&] {
        for (std::size_t i = 0; i < instances.size(); ++i) {
            if (unavailable[i] && !hasCandidate[i]) {
                auto perInstanceEvidence = evidence;
                result.update_checks.push_back({instances[i]->instance_id,
                    ecosystem::core::UpdateCheckStatus::unavailable,
                    std::move(perInstanceEvidence)});
            }
        }
    };

    for (std::size_t i = 0; i < instances.size(); ++i) {
        if (instances[i]->instance_id.value.empty()
            || instances[i]->identity.qualifier.empty()
            || instances[i]->identity.package_id.empty()) {
            unavailable[i] = true;
            addError(ecosystem::core::SourceErrorCode::invalid_identity,
                     "pipx candidate check received an incomplete installed identity", false);
        }
    }

    if (cancellationRequested()) {
        markCancelled();
        return result;
    }
    const ProcessResult process = runner_(QStringLiteral("pipx"),
        pipxListOutdatedArguments, timeout_ms_, max_output_bytes_);
    if (cancellationRequested()) {
        result.cancelled = true;
        result.state = ecosystem::core::SnapshotState::partial;
    }
    if (!process.started || process.timed_out || process.output_truncated) {
        const bool truncated = process.output_truncated;
        addError(truncated ? ecosystem::core::SourceErrorCode::malformed_data
                           : ecosystem::core::SourceErrorCode::unavailable,
                 !process.started ? "pipx outdated check could not be started"
                    : process.timed_out ? "pipx outdated check timed out"
                    : "pipx outdated check output exceeded the configured byte limit",
                 !truncated);
        markAllUnavailable();
        appendUnavailableChecks();
        return result;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        process.std_out.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        const bool commandFailed = process.exit_code != 0;
        addError(commandFailed ? ecosystem::core::SourceErrorCode::unavailable
                               : ecosystem::core::SourceErrorCode::malformed_data,
                 commandFailed ? "pipx outdated check failed before returning a JSON result"
                               : "pipx outdated check returned malformed JSON",
                 commandFailed);
        markAllUnavailable();
        appendUnavailableChecks();
        return result;
    }

    const QJsonObject root = document.object();
    const QJsonValue schemaVersion = root.value(QStringLiteral("pipx_result_version"));
    const QJsonValue commandValue = root.value(QStringLiteral("command"));
    const QJsonValue statusValue = root.value(QStringLiteral("status"));
    const QJsonValue exitCodeValue = root.value(QStringLiteral("exit_code"));
    const QJsonValue dataValue = root.value(QStringLiteral("data"));
    const QJsonValue errorsValue = root.value(QStringLiteral("errors"));
    if (!schemaVersion.isString() || schemaVersion.toString() != QStringLiteral("1")
        || !commandValue.isArray() || commandValue.toArray().isEmpty()
        || commandValue.toArray().at(0).toString() != QStringLiteral("list")
        || !statusValue.isString()
        || (statusValue.toString() != QStringLiteral("success")
            && statusValue.toString() != QStringLiteral("partial")
            && statusValue.toString() != QStringLiteral("error"))
        || !exitCodeValue.isDouble() || exitCodeValue.toInt(-1) < 0
        || !dataValue.isObject() || !errorsValue.isArray()) {
        addError(ecosystem::core::SourceErrorCode::malformed_data,
                 "pipx outdated check returned an unsupported JSON envelope", false);
        markAllUnavailable();
        appendUnavailableChecks();
        return result;
    }

    const QJsonObject data = dataValue.toObject();
    const QJsonValue checkedValue = data.value(QStringLiteral("packages_checked"));
    const QJsonValue packagesValue = data.value(QStringLiteral("packages"));
    const QJsonValue skippedValue = data.value(QStringLiteral("skipped"));
    const int packagesChecked = checkedValue.toInt(-1);
    if (!checkedValue.isDouble() || packagesChecked < 0
        || !packagesValue.isArray() || !skippedValue.isArray()
        || exitCodeValue.toInt() != process.exit_code) {
        addError(ecosystem::core::SourceErrorCode::malformed_data,
                 "pipx outdated check returned incomplete or inconsistent data", false);
        markAllUnavailable();
        appendUnavailableChecks();
        return result;
    }

    const auto findInstance = [&](const QString &environment) -> std::size_t {
        for (std::size_t i = 0; i < instances.size(); ++i) {
            if (QString::fromStdString(instances[i]->identity.qualifier) == environment)
                return i;
        }
        return instances.size();
    };
    const auto markEnvironment = [&](const QString &environment) {
        const std::size_t index = findInstance(environment);
        if (index == instances.size()) {
            globalFailure = true;
            return;
        }
        unavailable[index] = true;
    };

    const QJsonArray errors = errorsValue.toArray();
    for (const QJsonValue &errorValue : errors) {
        if (!errorValue.isObject()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an invalid error entry", false);
            continue;
        }
        const QJsonValue environmentValue = errorValue.toObject().value(QStringLiteral("environment"));
        if (environmentValue.isString() && !environmentValue.toString().isEmpty())
            markEnvironment(environmentValue.toString());
        else
            globalFailure = true;
    }
    if (statusValue.toString() == QStringLiteral("error"))
        globalFailure = true;
    if (process.exit_code != 0 && errors.isEmpty())
        globalFailure = true;
    if (statusValue.toString() == QStringLiteral("partial") && errors.isEmpty())
        globalFailure = true;
    if (globalFailure || !errors.isEmpty())
        addError(ecosystem::core::SourceErrorCode::unavailable,
                 "pipx outdated check reported one or more incomplete environments", true);

    for (const QJsonValue &skippedValueEntry : skippedValue.toArray()) {
        if (!skippedValueEntry.isObject()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an invalid skipped entry", false);
            continue;
        }
        const QJsonObject skippedEntry = skippedValueEntry.toObject();
        const QJsonValue environmentValue = skippedEntry.value(QStringLiteral("environment"));
        if (!environmentValue.isString()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an unidentified skipped entry", false);
            continue;
        }
        const std::size_t index = findInstance(environmentValue.toString());
        if (index == instances.size()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an unknown environment", false);
            continue;
        }
        const QJsonValue packageValue = skippedEntry.value(QStringLiteral("package"));
        if (!packageValue.isString()
            || QString::compare(packageValue.toString(),
                QString::fromStdString(instances[index]->software_id.value),
                Qt::CaseInsensitive) != 0) {
            unavailable[index] = true;
            addError(ecosystem::core::SourceErrorCode::inconsistent_snapshot,
                     "pipx outdated check could not match a skipped package to its installation", false);
        } else {
            skipped[index] = true;
            unavailable[index] = true;
            addError(ecosystem::core::SourceErrorCode::unavailable,
                     "pipx skipped one or more package indexes during the update check", false);
        }
    }

    for (const QJsonValue &packageValue : packagesValue.toArray()) {
        if (!packageValue.isObject()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an invalid package entry", false);
            continue;
        }
        const QJsonObject package = packageValue.toObject();
        const QJsonValue environmentValue = package.value(QStringLiteral("environment"));
        const QJsonValue nameValue = package.value(QStringLiteral("package"));
        const QJsonValue installedVersionValue = package.value(QStringLiteral("version"));
        const QJsonValue latestVersionValue = package.value(QStringLiteral("latest_version"));
        const QJsonValue injectedValue = package.value(QStringLiteral("injected"));
        const QJsonValue pinnedValue = package.value(QStringLiteral("pinned"));
        if (!environmentValue.isString() || !nameValue.isString()
            || !installedVersionValue.isString() || !latestVersionValue.isString()
            || !injectedValue.isBool()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an incomplete package entry", false);
            continue;
        }
        const std::size_t index = findInstance(environmentValue.toString());
        if (index == instances.size()) {
            globalFailure = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated check returned an unknown environment", false);
            continue;
        }
        const auto &instance = *instances[index];
        if (injectedValue.toBool()
            || QString::compare(nameValue.toString(),
                QString::fromStdString(instance.software_id.value),
                Qt::CaseInsensitive) != 0
            || installedVersionValue.toString().toStdString()
                != instance.version.descriptor.raw) {
            unavailable[index] = true;
            addError(ecosystem::core::SourceErrorCode::inconsistent_snapshot,
                     "pipx outdated result did not match the installed package snapshot", false);
            continue;
        }
        const std::string latestVersion = latestVersionValue.toString().trimmed().toStdString();
        if (latestVersion.empty() || hasCandidate[index]) {
            unavailable[index] = true;
            addError(ecosystem::core::SourceErrorCode::malformed_data,
                     "pipx outdated result contained an empty or duplicate candidate", false);
            continue;
        }

        ecosystem::core::UpdateCandidate candidate;
        candidate.software_id = instance.software_id;
        candidate.instance_id = instance.instance_id;
        candidate.version.descriptor.manager = sid;
        candidate.version.descriptor.raw = latestVersion;
        // pipx's backend has already decided that this release is newer.
        // Keep PEP 440 text opaque because the shared comparator currently
        // implements SemVer only; do not infer ordering from the version text.
        candidate.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        candidate.trust_source = ecosystem::core::TrustSource::unknown;
        candidate.risk = ecosystem::core::UpdateRisk::unknown;
        candidate.source_evidence = evidence;
        if (pinnedValue.isBool()) {
            candidate.pipx_pinned = pinnedValue.toBool();
            candidate.pipx_pin_evidence_source =
                "pipx outdated JSON packages[].pinned";
        }
        result.candidates.push_back(std::move(candidate));
        hasCandidate[index] = true;
    }

    int skippedCount = 0;
    int knownUncheckableCount = 0;
    for (std::size_t i = 0; i < instances.size(); ++i) {
        skippedCount += skipped[i] ? 1 : 0;
        knownUncheckableCount += unavailable[i] && !hasCandidate[i] && !skipped[i] ? 1 : 0;
    }
    const int maximumExpectedChecked = static_cast<int>(instances.size()) - skippedCount;
    const int minimumExpectedChecked = maximumExpectedChecked - knownUncheckableCount;
    if (packagesChecked < minimumExpectedChecked || packagesChecked > maximumExpectedChecked) {
        globalFailure = true;
        addError(ecosystem::core::SourceErrorCode::inconsistent_snapshot,
                 "pipx outdated check count did not match the installed instance snapshot", false);
    }

    for (std::size_t i = 0; i < instances.size(); ++i) {
        if (hasCandidate[i])
            continue;
        auto perInstanceEvidence = evidence;
        if (unavailable[i] || globalFailure
            || packagesChecked < minimumExpectedChecked
            || packagesChecked > maximumExpectedChecked) {
            result.update_checks.push_back({instances[i]->instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable,
                std::move(perInstanceEvidence)});
        } else {
            result.update_checks.push_back({instances[i]->instance_id,
                ecosystem::core::UpdateCheckStatus::up_to_date,
                std::move(perInstanceEvidence)});
        }
    }

    if (globalFailure || !errors.isEmpty() || !result.errors.empty())
        result.state = ecosystem::core::SnapshotState::partial;
    return result;
}

} // namespace ecosystem::inventory::pipx
