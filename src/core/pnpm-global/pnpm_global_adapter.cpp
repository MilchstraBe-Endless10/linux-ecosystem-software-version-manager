#include "pnpm_global_adapter.hpp"

#include "cli_path.hpp"

#include "core_model.hpp"
#include "process_path.hpp"

#include "version_id.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ecosystem::inventory::pnpm_global {
namespace {

const QStringList pnpmListArguments{
    QStringLiteral("list"),
    QStringLiteral("--global"),
    QStringLiteral("--json")
};

const QStringList pnpmRootArguments{
    QStringLiteral("root"),
    QStringLiteral("--global")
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

ProcessResult run_process(const QString &program, const QStringList &arguments,
                          int timeout_ms, int max_output_bytes,
                          const QString &extra_path_entry = {})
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
    if (!extra_path_entry.isEmpty()) {
        const QString old_path = environment.value(QStringLiteral("PATH"));
        QStringList entries = old_path.split(QDir::listSeparator(), Qt::SkipEmptyParts);
        const auto normalized = [](const QString &path) {
            const QFileInfo info(path);
            const QString canonical = info.canonicalFilePath();
            return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
        };
        const QString normalized_extra = normalized(extra_path_entry);
        const bool already_present = std::any_of(entries.cbegin(), entries.cend(),
            [&](const QString &entry) { return normalized(entry) == normalized_extra; });
        if (!already_present) {
            environment.insert(QStringLiteral("PATH"), old_path.isEmpty()
                ? extra_path_entry
                : old_path + QDir::listSeparator() + extra_path_entry);
        }
    }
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
        result.std_err = QStringLiteral("pnpm process crashed");
    return result;
}

QString global_bin_directory_from_pnpm_error(const QString &error)
{
    const QString prefix = QStringLiteral("The configured global bin directory \"");
    const QString suffix = QStringLiteral("\" is not in PATH");
    const qsizetype start = error.indexOf(prefix);
    if (start < 0)
        return {};

    const qsizetype path_start = start + prefix.size();
    const qsizetype path_end = error.indexOf(suffix, path_start);
    if (path_end <= path_start)
        return {};

    const QString path = error.mid(path_start, path_end - path_start).trimmed();
    if (!QDir::isAbsolutePath(path) || path.contains(QDir::listSeparator()))
        return {};

    const QFileInfo info(path);
    if (!info.isDir() || !info.isExecutable())
        return {};
    return QDir::cleanPath(path);
}

ProcessResult run_pnpm_query(const QStringList &arguments, int timeout_ms,
                             int max_output_bytes)
{
    ProcessResult result = run_process(QStringLiteral("pnpm"), arguments,
                                       timeout_ms, max_output_bytes);
    if (!result.started || result.timed_out || result.output_truncated || result.exit_code == 0)
        return result;

    const QString global_bin_directory = global_bin_directory_from_pnpm_error(result.std_err);
    if (global_bin_directory.isEmpty())
        return result;

    const QString current_path = QProcessEnvironment::systemEnvironment()
                                     .value(QStringLiteral("PATH"));
    const QStringList entries = current_path.split(QDir::listSeparator(), Qt::SkipEmptyParts);
    const auto normalized = [](const QString &path) {
        const QFileInfo info(path);
        const QString canonical = info.canonicalFilePath();
        return QDir::cleanPath(canonical.isEmpty() ? info.absoluteFilePath() : canonical);
    };
    const QString normalized_global = normalized(global_bin_directory);
    const bool already_present = std::any_of(entries.cbegin(), entries.cend(),
        [&](const QString &entry) { return normalized(entry) == normalized_global; });
    if (already_present)
        return result;

    // pnpm list/root are read-only. Retry once with pnpm's own configured
    // global-bin directory added only to this child process environment.
    return run_process(QStringLiteral("pnpm"), arguments, timeout_ms,
                       max_output_bytes, global_bin_directory);
}

QJsonObject dependencies_from_document(const QJsonDocument &document)
{
    if (document.isObject()) {
        const QJsonObject root = document.object();
        const QJsonValue dependencies = root.value(QStringLiteral("dependencies"));
        if (dependencies.isObject()) {
            return dependencies.toObject();
        }
        return {};
    }
    if (document.isArray()) {
        QJsonObject aggregated;
        const QJsonArray array = document.array();
        for (const QJsonValue &value : array) {
            if (value.isObject()) {
                const QJsonObject object = value.toObject();
                const QJsonValue dependencies = object.value(QStringLiteral("dependencies"));
                if (dependencies.isObject()) {
                    const QJsonObject depObj = dependencies.toObject();
                    for (auto it = depObj.begin(); it != depObj.end(); ++it) {
                        aggregated.insert(it.key(), it.value());
                    }
                }
            }
        }
        return aggregated;
    }
    return {};
}

bool dependencies_field_present(const QJsonDocument &document)
{
    if (document.isObject()) {
        return document.object().contains(QStringLiteral("dependencies"));
    }
    if (document.isArray()) {
        for (const QJsonValue &value : document.array()) {
            if (value.isObject() && value.toObject().contains(QStringLiteral("dependencies"))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

ProcessResult PnpmGlobalAdapter::run_pnpm_list(int timeout_ms, int max_output_bytes)
{
    return run_pnpm_query(pnpmListArguments, timeout_ms, max_output_bytes);
}

ProcessResult PnpmGlobalAdapter::run_pnpm_root(int timeout_ms, int max_output_bytes)
{
    return run_pnpm_query(pnpmRootArguments, timeout_ms, max_output_bytes);
}

PnpmGlobalAdapter::PnpmGlobalAdapter(ProcessRunner runner, int timeout_ms, int max_output_bytes)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &, const QStringList &arguments, int timeout, int outputLimit) {
              if (!arguments.isEmpty() && arguments.front() == QStringLiteral("root"))
                  return run_pnpm_root(timeout, outputLimit);
              return run_pnpm_list(timeout, outputLimit);
          })),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024))
{
}

PnpmGlobalAdapter::PnpmGlobalAdapter(std::string json_text)
    : json_text_(std::move(json_text)), fixture_mode_(true)
{
}

PnpmGlobalAdapter::PnpmGlobalAdapter(std::string json_text, std::string global_prefix)
    : json_text_(std::move(json_text)), global_prefix_(std::move(global_prefix)), fixture_mode_(true)
{
}

std::string PnpmGlobalAdapter::source_id() const
{
    return "pnpm-global";
}

ecosystem::core::ScanSnapshot PnpmGlobalAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    std::string json_text;
    std::string forced_prefix;

    if (fixture_mode_) {
        json_text = json_text_;
        forced_prefix = global_prefix_;
    } else {
        const ProcessResult ls_process = runner_(QStringLiteral("pnpm"), pnpmListArguments,
                                                timeout_ms_, max_output_bytes_);
        const auto addError = [&](ecosystem::core::SourceOperation operation,
                                  ecosystem::core::SourceErrorCode code,
                                  const std::string &message, bool retryable) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id, operation, code, message, retryable});
        };

        if (ls_process.executable_missing) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::manager_unavailable,
                     "pnpm CLI not found on PATH", false);
            return result;
        }
        if (!ls_process.started) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "pnpm list did not start: " + ls_process.std_err.toStdString(), true);
            return result;
        }
        if (ls_process.timed_out) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "pnpm list timed out", true);
            return result;
        }
        if (ls_process.output_truncated) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "pnpm list output exceeded the configured byte limit", false);
            return result;
        }

        json_text = ls_process.std_out.toStdString();
        const bool nonzero_exit = ls_process.exit_code != 0;
        if (nonzero_exit) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                    ecosystem::core::SourceOperation::discover_instances,
                                    ecosystem::core::SourceErrorCode::unavailable,
                                    "pnpm list exited with code " + std::to_string(ls_process.exit_code),
                                    true});
            if (trimmed(json_text).empty())
                return result;
        }

        QJsonParseError probe_error;
        const QJsonDocument probe = QJsonDocument::fromJson(
            QByteArray(json_text.data(), static_cast<int>(json_text.size())), &probe_error);
        if (probe_error.error != QJsonParseError::NoError || (!probe.isObject() && !probe.isArray())) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "pnpm list JSON output must be an object or array", false);
            return result;
        }

        if (!dependencies_field_present(probe)) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "pnpm list output is missing the dependencies object", false);
            return result;
        }

        const ProcessResult root_process = runner_(QStringLiteral("pnpm"), pnpmRootArguments,
                                                 timeout_ms_, max_output_bytes_);
        if (root_process.executable_missing) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::manager_unavailable,
                     "pnpm CLI not found on PATH", false);
            return result;
        }
        if (!root_process.started) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "pnpm root --global did not start: " + root_process.std_err.toStdString(), true);
            return result;
        }
        if (root_process.timed_out) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "pnpm root --global timed out", true);
            return result;
        }
        if (root_process.output_truncated) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "pnpm root --global output exceeded the configured byte limit", false);
            return result;
        }
        if (root_process.exit_code != 0) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "pnpm root --global exited with code " + std::to_string(root_process.exit_code),
                     true);
            return result;
        }
        forced_prefix = trimmed(root_process.std_out.toStdString());
    }

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(json_text.data(), static_cast<int>(json_text.size())), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || (!document.isObject() && !document.isArray())) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "pnpm list JSON output must be an object or array";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonValue dependencies_value = document.isObject()
        ? document.object().value(QStringLiteral("dependencies"))
        : QJsonValue();
    // For array root, dependencies_from_document handles extraction; validate presence below.
    QJsonObject dependencies;
    if (document.isObject()) {
        const QJsonValue dep = document.object().value(QStringLiteral("dependencies"));
        if (dep.isUndefined() || dep.isNull()) {
            // missing
        } else if (!dep.isObject()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "pnpm list 'dependencies' field must be an object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            return result;
        } else {
            dependencies = dep.toObject();
        }
        if (dep.isUndefined() || dep.isNull()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "pnpm list output is missing the dependencies object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            return result;
        }
    } else {
        dependencies = dependencies_from_document(document);
        if (!dependencies_field_present(document)) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "pnpm list output is missing the dependencies object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            return result;
        }
        // if dependencies object empty? okay
        // If present but not object, dependencies_from_document returns empty; but invalid? We'll check by re-evaluating.
    }

    if (document.isArray()) {
        QJsonObject aggregated;
        bool found = false;
        bool invalid = false;
        for (const QJsonValue &value : document.array()) {
            if (!value.isObject()) continue;
            const QJsonObject object = value.toObject();
            if (!object.contains(QStringLiteral("dependencies"))) continue;
            found = true;
            const QJsonValue dep = object.value(QStringLiteral("dependencies"));
            if (dep.isNull() || dep.isUndefined()) {
                // treat missing: no contribution
            } else if (!dep.isObject()) {
                invalid = true;
            } else {
                const QJsonObject depObj = dep.toObject();
                for (auto it = depObj.begin(); it != depObj.end(); ++it) {
                    aggregated.insert(it.key(), it.value());
                }
            }
        }
        if (!found) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "pnpm list output is missing the dependencies object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            return result;
        }
        if (invalid) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "pnpm list 'dependencies' field must be an object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            return result;
        }
        dependencies = aggregated;
    }

    std::string prefix = trimmed(forced_prefix);

    for (auto it = dependencies.begin(); it != dependencies.end(); ++it) {
        const std::string package_name = it.key().toStdString();
        const QJsonValue record_value = it.value();
        if (!record_value.isObject()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "pnpm list record for '" + package_name + "' must be an object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        const QJsonObject record = record_value.toObject();
        // The dependency object key is the installed alias/name used by pnpm.
        const std::string alias = package_name;
        // Resolve the actual package name when the record provides one.
        std::string resolved_name = string_field(record, QStringLiteral("name"));
        if (resolved_name.empty()) {
            resolved_name = alias;
        }
        const std::string version = string_field(record, QStringLiteral("version"));
        if (alias.empty() || resolved_name.empty() || version.empty()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "pnpm global record requires package name and version";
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
            error.message = "pnpm root --global did not report an installation root";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        ecosystem::core::InstanceIdentity identity;
        identity.manager = "pnpm";
        identity.scope = "unknown";
        identity.install_root = prefix;
        identity.package_id = alias;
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
            error.message = "pnpm global record for '" + resolved_name + "' produced invalid identity";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = resolved_name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor.manager = "pnpm";
        instance.version.descriptor.raw = version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::unknown;
        instance.identity = identity;
        const ecosystem::core::NodeExecutableMetadata executableMetadata =
            ecosystem::core::read_node_executable_metadata(
                QString::fromStdString(identity.install_root),
                QString::fromStdString(identity.package_id));
        instance.executable_metadata_state = executableMetadata.state;
        instance.executable_metadata_detail = executableMetadata.detail.toStdString();
        instance.executable_commands = executableMetadata.commands;
        result.instances.push_back(std::move(instance));
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

ecosystem::core::ScanSnapshot PnpmGlobalAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::pnpm_global
