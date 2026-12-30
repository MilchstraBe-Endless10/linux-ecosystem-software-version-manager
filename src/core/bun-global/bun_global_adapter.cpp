#include "bun_global_adapter.hpp"

#include "cli_path.hpp"

#include "core_model.hpp"
#include "process_path.hpp"

#include "version_id.hpp"

#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QRegularExpression>

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ecosystem::inventory::bun_global {
namespace {

const QStringList bunPmLsArguments{
    QStringLiteral("pm"),
    QStringLiteral("ls"),
    QStringLiteral("--global")
};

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
        result.std_err = QStringLiteral("bun process crashed");
    return result;
}

// Returns true if line is a dependency row; fills name/version.
bool parse_dependency_row(const std::string &line, std::string &name, std::string &version)
{
    const auto at = line.rfind('@');
    if (at == std::string::npos || at + 1 >= line.size()) {
        return false;
    }
    std::string before = trimmed(line.substr(0, at));
    version = trimmed(line.substr(at + 1));
    if (version.empty() || version.find(' ') != std::string::npos) {
        return false;
    }
    std::size_t i = 0;
    while (i < before.size()) {
        unsigned char c = static_cast<unsigned char>(before[i]);
        if (c == '@' || std::isalnum(c)) break;
        ++i;
    }
    name = trimmed(before.substr(i));
    if (name.empty() || name.find(' ') != std::string::npos) {
        return false;
    }
    return true;
}

} // namespace

ProcessResult BunGlobalAdapter::run_bun_pm_ls(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("bun"), bunPmLsArguments, timeout_ms, max_output_bytes);
}

BunGlobalAdapter::BunGlobalAdapter(ProcessRunner runner, int timeout_ms, int max_output_bytes)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &, const QStringList &, int timeout, int outputLimit) {
              return run_bun_pm_ls(timeout, outputLimit);
          })),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024))
{
}

BunGlobalAdapter::BunGlobalAdapter(std::string output_text)
    : output_text_(std::move(output_text)), fixture_mode_(true)
{
}

std::string BunGlobalAdapter::source_id() const
{
    return "bun-global";
}

ecosystem::core::ScanSnapshot BunGlobalAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    std::string output_text;
    if (fixture_mode_) {
        output_text = output_text_;
    } else {
        const ProcessResult ls_process = runner_(QStringLiteral("bun"), bunPmLsArguments,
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
                     "bun CLI not found on PATH", false);
            return result;
        }
        if (!ls_process.started) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "bun pm ls did not start: " + ls_process.std_err.toStdString(), true);
            return result;
        }
        if (ls_process.timed_out) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "bun pm ls timed out", true);
            return result;
        }
        if (ls_process.output_truncated) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "bun pm ls output exceeded the configured byte limit", false);
            return result;
        }
        if (ls_process.exit_code != 0) {
            // A fresh Bun install has no global package.json yet; `bun pm ls --global`
            // then exits non-zero with "No package.json was found for directory ...".
            // That is an empty global inventory, not a source failure.
            if (ls_process.std_err.contains(
                    QLatin1String("No package.json was found for directory")))
                return result;
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "bun pm ls exited with code " + std::to_string(ls_process.exit_code),
                     true);
            if (ls_process.std_out.trimmed().isEmpty())
                return result;
        }
        output_text = ls_process.std_out.toStdString();
    }

    // Split into lines.
    std::vector<std::string> lines;
    {
        std::istringstream iss(output_text);
        std::string line;
        while (std::getline(iss, line)) {
            lines.push_back(line);
        }
    }

    // Find header line: first non-empty line matching "<root> (N installed)".
    std::string root;
    int announced_count = -1;
    std::size_t header_index = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string t = trimmed(lines[i]);
        if (t.empty()) continue;
        // Bun prints the global root/count summary before the dependency tree.
        header_index = i;
        break;
    }

    const auto addHeaderError = [&](ecosystem::core::SourceErrorCode code,
                                    const std::string &message) {
        ecosystem::core::SourceError error;
        error.source_id = result.source_id;
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = code;
        error.message = message;
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
    };

    if (header_index >= lines.size()) {
        addHeaderError(ecosystem::core::SourceErrorCode::malformed_data,
                       "bun pm ls output is missing the root/count header");
        return result;
    }

    const std::string header = trimmed(lines[header_index]);
    const QRegularExpression headerExpression(
        QStringLiteral("^(.+) \\(([0-9]+) installed\\)$"));
    const QRegularExpressionMatch headerMatch = headerExpression.match(QString::fromStdString(header));
    if (!headerMatch.hasMatch()) {
        addHeaderError(ecosystem::core::SourceErrorCode::malformed_data,
                       "bun pm ls header must match '<root> (N installed)'");
        return result;
    }

    root = headerMatch.captured(1).trimmed().toStdString();
    bool countOk = false;
    announced_count = headerMatch.captured(2).toInt(&countOk);
    if (!countOk) {
        addHeaderError(ecosystem::core::SourceErrorCode::malformed_data,
                       "bun pm ls header count is invalid");
        return result;
    }
    if (root.empty()) {
        addHeaderError(ecosystem::core::SourceErrorCode::invalid_identity,
                       "bun pm ls header is missing the global root");
        return result;
    }

    // Parse dependency rows after header.
    std::vector<std::pair<std::string, std::string>> rows; // name, version
    std::vector<std::string> seen_names;
    int parsed_count = 0;
    for (std::size_t i = header_index + 1; i < lines.size(); ++i) {
        const std::string t = trimmed(lines[i]);
        if (t.empty()) continue;
        std::string name, version;
        if (!parse_dependency_row(lines[i], name, version)) {
            ecosystem::core::SourceError error;
            error.source_id = result.source_id;
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "bun pm ls has an unknown or malformed dependency row: " + t;
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }
        // duplicate identity check
        bool dup = false;
        for (const auto &seen : seen_names) {
            if (seen == name) { dup = true; break; }
        }
        if (dup) {
            ecosystem::core::SourceError error;
            error.source_id = result.source_id;
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::duplicate_identity;
            error.message = "duplicate bun global package identity: " + name;
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }
        seen_names.push_back(name);
        rows.emplace_back(name, version);
        ++parsed_count;
    }

    if (announced_count != parsed_count) {
        ecosystem::core::SourceError error;
        error.source_id = result.source_id;
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::inconsistent_snapshot;
        error.message = "bun pm ls announced " + std::to_string(announced_count) +
                       " installed packages but parsed " + std::to_string(parsed_count);
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
    }

    // Build instances for retained safe rows.
    for (const auto &row : rows) {
        const std::string &name = row.first;
        const std::string &version = row.second;

        ecosystem::core::InstanceIdentity identity;
        identity.manager = "bun";
        identity.scope = "unknown";
        identity.install_root = root;
        identity.package_id = name;
        identity.channel = "";
        identity.qualifier = "";
        identity.architecture = "";
        identity.branch = "";
        identity.origin = "";

        const auto identity_result = ecosystem::core::make_install_instance_id(identity);
        if (!identity_result.id) {
            ecosystem::core::SourceError error;
            error.source_id = result.source_id;
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "bun global record for '" + name + "' produced invalid identity";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor.manager = "bun";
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

ecosystem::core::ScanSnapshot BunGlobalAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::bun_global
