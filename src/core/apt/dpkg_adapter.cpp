#include "dpkg_adapter.hpp"

#include "core_model.hpp"
#include "process_path.hpp"
#include "version_id.hpp"

#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ecosystem::inventory::dpkg {
namespace {

const QStringList dpkgQueryArguments{
    QStringLiteral("-W"),
    QStringLiteral(R"(-f=${binary:Package}\t${Architecture}\t${Version}\t${db:Status-Abbrev}\n)")
};

std::string trim(const std::string &value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> split_fields(const std::string &line)
{
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const auto separator = line.find('\t', start);
        fields.push_back(trim(line.substr(start, separator == std::string::npos
                                                    ? std::string::npos
                                                    : separator - start)));
        if (separator == std::string::npos)
            break;
        start = separator + 1;
    }
    return fields;
}

bool is_empty_line(const std::string &line)
{
    return trim(line).empty();
}

bool is_installed_status(const std::string &status)
{
    // dpkg status abbreviation: desired + status + error, e.g. "ii ".
    // Installed when the status (second char) is 'i'.
    if (status.size() < 2)
        return false;
    return status[1] == 'i';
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
    process.setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LANGUAGE"), QStringLiteral("C"));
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

    QByteArray output;
    bool outputLimitReached = false;
    const auto drainOutput = [&] {
        const QByteArray chunk = process.readAllStandardOutput();
        const qsizetype remaining = max_output_bytes - output.size();
        if (chunk.size() > remaining) {
            if (remaining > 0)
                output.append(chunk.constData(), remaining);
            outputLimitReached = true;
        } else {
            output.append(chunk);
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
    result.std_out = QString::fromUtf8(output);
    if (process.exitStatus() == QProcess::CrashExit)
        result.std_err = QStringLiteral("dpkg-query process crashed");
    else if (result.exit_code != 0)
        result.std_err = result.std_out;
    return result;
}

} // namespace

ProcessResult run_dpkg_query(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("dpkg-query"), dpkgQueryArguments,
                       timeout_ms, max_output_bytes);
}

ParseResult parse_dpkg_query_output(const QString &output)
{
    ParseResult result;
    std::istringstream stream(output.toStdString());
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
    }
    while (!lines.empty() && is_empty_line(lines.back()))
        lines.pop_back();

    bool anyNonEmpty = false;
    for (const auto &l : lines)
        if (!is_empty_line(l)) { anyNonEmpty = true; break; }
    if (!anyNonEmpty) {
        result.ok = true;
        return result;
    }

    constexpr std::size_t expectedFields = 4;
    for (const auto &rawLine : lines) {
        if (is_empty_line(rawLine))
            continue;
        const auto fields = split_fields(rawLine);
        if (fields.size() != expectedFields) {
            result.error = "row field count mismatch: " + std::to_string(fields.size());
            result.packages.clear();
            return result;
        }

        DpkgPackageRecord record;
        record.name = fields[0];
        record.architecture = fields[1];
        record.version = fields[2];
        record.status = fields[3];

        if (record.name.empty() || record.version.empty() || record.architecture.empty()) {
            result.error = "row has an empty required field";
            result.packages.clear();
            return result;
        }
        if (!is_installed_status(record.status)) {
            continue;
        }

        result.packages.push_back(std::move(record));
    }

    result.ok = true;
    return result;
}

DpkgInventoryAdapter::DpkgInventoryAdapter(ProcessRunner runner, int timeout_ms,
                                          int max_output_bytes)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &, const QStringList &, int timeout, int outputLimit) {
              return run_dpkg_query(timeout, outputLimit);
          })),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024))
{
}

std::string DpkgInventoryAdapter::source_id() const
{
    return "dpkg-query";
}

ecosystem::core::ScanSnapshot DpkgInventoryAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    const ProcessResult process = runner_(QStringLiteral("dpkg-query"), dpkgQueryArguments,
                                          timeout_ms_, max_output_bytes_);
    const auto addError = [&](ecosystem::core::SourceOperation operation,
                              ecosystem::core::SourceErrorCode code,
                              const std::string &message, bool retryable) {
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back({result.source_id, operation, code, message, retryable});
    };

    if (process.executable_missing) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::manager_unavailable,
                 "dpkg-query CLI not found on PATH", false);
        return result;
    }
    if (!process.started) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::unavailable,
                 "dpkg-query did not start: " + process.std_err.toStdString(), true);
        return result;
    }
    if (process.timed_out) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::unavailable,
                 "dpkg-query timed out", true);
        return result;
    }
    if (process.output_truncated) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::malformed_data,
                 "dpkg-query output exceeded the configured byte limit", false);
        return result;
    }
    if (process.exit_code != 0) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::unavailable,
                 "dpkg-query failed: " + process.std_err.toStdString(), true);
        return result;
    }

    const ParseResult parsed = parse_dpkg_query_output(process.std_out);
    if (!parsed.ok) {
        addError(ecosystem::core::SourceOperation::parse,
                 ecosystem::core::SourceErrorCode::malformed_data,
                 "dpkg-query output parse failed: " + parsed.error, false);
        return result;
    }

    std::unordered_set<std::string> seen;
    for (const auto &record : parsed.packages) {
        ecosystem::core::InstanceIdentity identity;
        identity.manager = "dpkg";
        identity.scope = "system";
        identity.install_root = "/";
        identity.package_id = record.name;
        identity.architecture = record.architecture;
        identity.qualifier = "";
        identity.origin = "local";

        const auto id = ecosystem::core::make_install_instance_id(identity);
        if (!id.id) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::invalid_identity,
                     "dpkg row produced an invalid installation identity", false);
            continue;
        }
        if (!seen.insert(id.id->value).second) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::duplicate_identity,
                     "duplicate dpkg installation identity: " + id.id->value, false);
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = record.name;
        instance.instance_id = *id.id;
        instance.version.descriptor.manager = "dpkg";
        instance.version.descriptor.raw = record.version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::unknown;
        instance.identity = identity;
        result.instances.push_back(std::move(instance));
    }

    return result;
}

ecosystem::core::ScanSnapshot DpkgInventoryAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::dpkg
