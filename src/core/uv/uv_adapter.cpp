#include "uv_adapter.hpp"

#include "cli_path.hpp"

#include <QDir>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ecosystem::inventory::uv {
namespace {

const QStringList uvToolListArguments{
    QStringLiteral("tool"),
    QStringLiteral("list"),
    QStringLiteral("--show-paths"),
    QStringLiteral("--show-version-specifiers"),
    QStringLiteral("--color"),
    QStringLiteral("never")
};

const QStringList uvToolOutdatedArguments{
    QStringLiteral("tool"), QStringLiteral("list"),
    QStringLiteral("--outdated"), QStringLiteral("--show-version-specifiers"),
    QStringLiteral("--no-config"), QStringLiteral("--no-cache"),
    QStringLiteral("--system-certs"), QStringLiteral("--color"), QStringLiteral("never")
};

std::string trim(const std::string &value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool starts_with(const std::string &value, const std::string &prefix)
{
    return value.rfind(prefix, 0) == 0;
}

ProcessResult run_process(const QString &program, const QStringList &arguments,
                          int timeout_ms, int max_output_bytes,
                          QProcessEnvironment environment = QProcessEnvironment::systemEnvironment())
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
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LANGUAGE"), QStringLiteral("C"));
    process.setProcessEnvironment(environment);

    QElapsedTimer timer;
    timer.start();
    process.start();
    if (!process.waitForStarted(std::min(timeout_ms, 5000))) {
        result.std_err = process.errorString();
        return result;
    }
    result.started = true;

    QByteArray output;
    QByteArray errorOutput;
    bool outputLimitReached = false;
    const auto appendBounded = [&](QByteArray &destination, const QByteArray &chunk) {
        if (outputLimitReached || chunk.isEmpty())
            return;
        const qsizetype used = output.size() + errorOutput.size();
        const qsizetype remaining = max_output_bytes - used;
        if (remaining <= 0) {
            outputLimitReached = true;
            return;
        }
        if (chunk.size() > remaining) {
            destination.append(chunk.constData(), remaining);
            outputLimitReached = true;
        } else {
            destination.append(chunk);
        }
    };
    const auto drainOutput = [&] {
        appendBounded(output, process.readAllStandardOutput());
        appendBounded(errorOutput, process.readAllStandardError());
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
    if (outputLimitReached)
        result.output_truncated = true;
    process.waitForFinished(1000);
    if (process.state() == QProcess::NotRunning
        && process.exitStatus() == QProcess::NormalExit)
        result.exit_code = process.exitCode();
    result.std_out = QString::fromUtf8(output);
    result.std_err = QString::fromUtf8(errorOutput);
    if (process.exitStatus() == QProcess::CrashExit) {
        if (result.std_err.isEmpty())
            result.std_err = QStringLiteral("uv process crashed");
        else
            result.std_err = QStringLiteral("uv process crashed: ") + result.std_err;
    } else if (result.exit_code != 0 && result.std_err.isEmpty()) {
        result.std_err = result.std_out;
    }
    return result;
}

bool safeToolName(const QString &name)
{
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")
        || name.startsWith(QLatin1Char('-')))
        return false;
    for (const QChar character : name) {
        if (!character.isLetterOrNumber() && character != QLatin1Char('-')
            && character != QLatin1Char('_') && character != QLatin1Char('.'))
            return false;
    }
    return true;
}

bool prepareIsolatedToolDirectory(const QString &toolName, const QString &installDir,
                                  const QString &temporaryRoot, QString &toolDirectory,
                                  QString &error)
{
    namespace fs = std::filesystem;
    if (!safeToolName(toolName)) {
        error = QStringLiteral("selected uv tool name is invalid");
        return false;
    }

    std::error_code ec;
    const fs::path source = fs::canonical(installDir.toStdString(), ec);
    if (ec || !fs::is_directory(source)
        || QString::fromStdString(source.filename().string()) != toolName) {
        error = QStringLiteral("selected uv tool installation path does not match its exact name");
        return false;
    }
    for (const char *required : {"bin", "lib", "pyvenv.cfg", "uv-receipt.toml"}) {
        if (!fs::exists(source / required)) {
            error = QStringLiteral("selected uv tool installation is incomplete");
            return false;
        }
    }

    const QString toolsRoot = QDir(temporaryRoot).filePath(QStringLiteral("tools"));
    toolDirectory = QDir(toolsRoot).filePath(toolName);
    if (!QDir().mkpath(toolDirectory)) {
        error = QStringLiteral("could not create isolated uv tool directory");
        return false;
    }
    const fs::path destination(toolDirectory.toStdString());
    for (const char *directory : {"bin", "lib"}) {
        fs::create_directory_symlink(source / directory, destination / directory, ec);
        if (ec) {
            error = QStringLiteral("could not isolate selected uv tool files");
            return false;
        }
    }
    const fs::path lib64 = source / "lib64";
    if (fs::exists(lib64) || fs::is_symlink(lib64)) {
        if (fs::is_symlink(lib64))
            fs::create_symlink(fs::read_symlink(lib64, ec), destination / "lib64", ec);
        else
            fs::create_directory_symlink(lib64, destination / "lib64", ec);
        if (ec) {
            error = QStringLiteral("could not isolate selected uv tool library link");
            return false;
        }
    }
    for (const char *metadata : {"pyvenv.cfg", "uv-receipt.toml"}) {
        if (!QFile::copy(QString::fromStdString((source / metadata).string()),
                         QDir(toolDirectory).filePath(QString::fromLatin1(metadata)))) {
            error = QStringLiteral("could not copy selected uv tool metadata");
            return false;
        }
    }
    return true;
}

QProcessEnvironment isolatedIndexEnvironment(const QString &temporaryRoot)
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    const QStringList keys = environment.keys();
    for (const QString &key : keys) {
        const QString lower = key.toLower();
        if (lower.startsWith(QStringLiteral("uv_"))
            || lower.startsWith(QStringLiteral("pip_"))
            || lower == QStringLiteral("http_proxy")
            || lower == QStringLiteral("https_proxy")
            || lower == QStringLiteral("all_proxy")
            || lower == QStringLiteral("no_proxy")
            || lower == QStringLiteral("ssl_cert_file")
            || lower == QStringLiteral("ssl_cert_dir")
            || lower == QStringLiteral("curl_ca_bundle")
            || lower == QStringLiteral("requests_ca_bundle"))
            environment.remove(key);
    }
    environment.insert(QStringLiteral("UV_TOOL_DIR"),
                       QDir(temporaryRoot).filePath(QStringLiteral("tools")));
    environment.insert(QStringLiteral("UV_CACHE_DIR"),
                       QDir(temporaryRoot).filePath(QStringLiteral("cache")));
    environment.insert(QStringLiteral("UV_DEFAULT_INDEX"),
                       QStringLiteral("https://pypi.org/simple"));
    environment.insert(QStringLiteral("UV_KEYRING_PROVIDER"), QStringLiteral("disabled"));
    return environment;
}

ProcessResult run_outdated_isolated(const QString &toolName, const QString &installDir,
                                    int timeout_ms, int max_output_bytes,
                                    const CandidateProcessRunner &runner)
{
    ProcessResult result;
    QTemporaryDir temporaryDirectory;
    if (!temporaryDirectory.isValid()) {
        result.std_err = QStringLiteral("could not create temporary uv query directory");
        return result;
    }
    QString toolDirectory;
    QString error;
    if (!prepareIsolatedToolDirectory(toolName, installDir,
                                      temporaryDirectory.path(), toolDirectory, error)) {
        result.std_err = error;
        return result;
    }
    const QProcessEnvironment environment = isolatedIndexEnvironment(temporaryDirectory.path());
    if (runner)
        return runner(QStringLiteral("uv"), uvToolOutdatedArguments, environment,
                      timeout_ms, max_output_bytes);
    return run_process(QStringLiteral("uv"), uvToolOutdatedArguments,
                       timeout_ms, max_output_bytes, environment);
}

} // namespace

ProcessResult run_uv_tool_list(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("uv"), uvToolListArguments,
                       timeout_ms, max_output_bytes);
}

ProcessResult run_uv_tool_list_outdated(const QString &tool_name,
                                        const QString &install_dir,
                                        int timeout_ms,
                                        int max_output_bytes)
{
    return run_outdated_isolated(tool_name, install_dir, timeout_ms,
                                 max_output_bytes, {});
}

ParseResult parse_uv_tool_list_output(const QString &output)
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
    while (!lines.empty() && trim(lines.back()).empty())
        lines.pop_back();

    // Empty inventory: no rows, not an error.
    bool anyNonEmpty = false;
    for (const auto &l : lines)
        if (!trim(l).empty()) { anyNonEmpty = true; break; }
    if (!anyNonEmpty) {
        result.ok = true;
        return result;
    }

    UvToolRow *current = nullptr;
    std::vector<UvToolRow> rows;
    for (const auto &rawLine : lines) {
        const std::string line = trim(rawLine);
        if (line.empty()) {
            current = nullptr;
            continue;
        }
        if (starts_with(line, "- ")) {
            if (current == nullptr) {
                result.error = "uv entrypoint line without a tool header";
                result.rows.clear();
                return result;
            }
            current->executables.push_back(trim(line.substr(2)));
            continue;
        }

        // Finalize previous by pushing (already in rows? we push on header). We manage rows directly.
        // Parse new header.
        // First token = name
        const auto spacePos = line.find(' ');
        std::string name = (spacePos == std::string::npos) ? line : line.substr(0, spacePos);
        name = trim(name);
        if (name.empty()) {
            result.error = "uv tool header is missing a name";
            result.rows.clear();
            return result;
        }

        std::string rest = (spacePos == std::string::npos) ? std::string{} : trim(line.substr(spacePos));
        if (rest.empty() || rest.front() != 'v') {
            result.error = "uv tool header is missing a version: " + line;
            result.rows.clear();
            return result;
        }
        std::string afterVersion = trim(rest.substr(1));
        // version ends at first space followed by '[' or '(' or at '['/'('
        std::size_t versionEnd = afterVersion.size();
        for (std::size_t i = 0; i < afterVersion.size(); ++i) {
            if ((afterVersion[i] == '[' || afterVersion[i] == '(')) {
                versionEnd = i;
                break;
            }
            if (afterVersion[i] == ' ' && i + 1 < afterVersion.size()
                && (afterVersion[i + 1] == '[' || afterVersion[i + 1] == '(')) {
                versionEnd = i;
                break;
            }
        }
        std::string version = trim(afterVersion.substr(0, versionEnd));
        std::string remainder = trim(afterVersion.substr(versionEnd));
        if (version.empty()) {
            result.error = "uv tool header has an empty version: " + line;
            result.rows.clear();
            return result;
        }

        std::string installDir;
        // Find last parenthesized group in remainder.
        const auto openPos = remainder.find('(');
        const auto closePos = remainder.rfind(')');
        if (openPos != std::string::npos && closePos != std::string::npos && closePos > openPos) {
            installDir = trim(remainder.substr(openPos + 1, closePos - openPos - 1));
        }

        UvToolRow row;
        row.name = name;
        row.version = version;
        row.install_dir = installDir;
        const auto readBracketValue = [&](const std::string &label) {
            const std::string marker = "[" + label;
            const auto markerPos = remainder.find(marker);
            if (markerPos == std::string::npos)
                return std::string{};
            const auto valueStart = markerPos + marker.size();
            const auto close = remainder.find(']', valueStart);
            return close == std::string::npos
                ? std::string{} : trim(remainder.substr(valueStart, close - valueStart));
        };
        row.version_specifier = readBracketValue("required: ");
        row.latest_version = readBracketValue("latest: ");
        rows.push_back(std::move(row));
        current = &rows.back();
    }

    result.rows = std::move(rows);
    result.ok = true;
    return result;
}

UvAdapter::UvAdapter(ProcessRunner runner, int timeout_ms, int max_output_bytes,
                     QStringList candidate_tools, CandidateProcessRunner candidate_runner)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &, const QStringList &, int timeout, int outputLimit) {
              return run_uv_tool_list(timeout, outputLimit);
          })),
      candidate_runner_(std::move(candidate_runner)),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024)),
      candidate_tools_(std::move(candidate_tools))
{
}

std::string UvAdapter::source_id() const
{
    return "uv-cli";
}

ecosystem::core::ScanSnapshot UvAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    const ProcessResult process = runner_(QStringLiteral("uv"), uvToolListArguments,
                                          timeout_ms_, max_output_bytes_);
    const auto addError = [&](ecosystem::core::SourceOperation operation,
                              ecosystem::core::SourceErrorCode code,
                              const std::string &message, bool retryable) {
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back({result.source_id, operation, code, message, retryable});
    };

    if (!process.started) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::unavailable,
                 "uv CLI did not start: " + process.std_err.toStdString(), true);
        return result;
    }
    if (process.timed_out) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::unavailable,
                 "uv CLI timed out", true);
        return result;
    }
    if (process.output_truncated) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::malformed_data,
                 "uv CLI output exceeded the configured byte limit", false);
        return result;
    }
    if (process.exit_code != 0) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::unavailable,
                 "uv CLI failed: " + process.std_err.toStdString(), true);
        return result;
    }

    const ParseResult parsed = parse_uv_tool_list_output(process.std_out);
    if (!parsed.ok) {
        addError(ecosystem::core::SourceOperation::parse,
                 ecosystem::core::SourceErrorCode::malformed_data,
                 "uv output parse failed: " + parsed.error, false);
        return result;
    }

    std::unordered_set<std::string> seen;
    for (const auto &row : parsed.rows) {
        ecosystem::core::InstanceIdentity identity;
        identity.manager = "uv";
        identity.scope = "user";
        std::string installRoot = row.install_dir;
        if (installRoot.empty()) {
            if (!row.executables.empty())
                installRoot = row.executables.front();
            else
                installRoot = row.name;
        }
        identity.install_root = installRoot;
        identity.package_id = row.name;
        identity.origin = "https://pypi.org/simple";
        identity.channel = "latest";

        const auto id = ecosystem::core::make_install_instance_id(identity);
        if (!id.id) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::invalid_identity,
                     "uv row produced an invalid installation identity", false);
            continue;
        }
        if (!seen.insert(id.id->value).second) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::duplicate_identity,
                     "duplicate uv installation identity: " + id.id->value, false);
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = row.name;
        instance.instance_id = *id.id;
        instance.version.descriptor.manager = "uv";
        instance.version.descriptor.raw = row.version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.version.version_specifier = row.version_specifier;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::low;
        instance.identity = identity;
        instance.executable_metadata_state = ecosystem::core::ExecutableMetadataState::observed;
        instance.executable_metadata_detail = "entrypoints from uv tool list --show-paths";
        for (const std::string &entry : row.executables) {
            const QString value = QString::fromStdString(entry).trimmed();
            if (QDir::isAbsolutePath(value)) {
                const QString command = QFileInfo(value).fileName();
                if (ecosystem::core::is_valid_cli_command_name(command)) {
                    instance.executable_commands.push_back(
                        {command.toStdString(), value.toStdString(), "uv tool list --show-paths"});
                } else {
                    instance.executable_metadata_state = ecosystem::core::ExecutableMetadataState::unavailable;
                    instance.executable_metadata_detail = "uv entrypoint path has an invalid command name";
                }
            } else if (ecosystem::core::is_valid_cli_command_name(value)) {
                instance.executable_commands.push_back(
                    {value.toStdString(), {}, "uv tool list --show-paths"});
            } else {
                instance.executable_metadata_state = ecosystem::core::ExecutableMetadataState::unavailable;
                instance.executable_metadata_detail = "uv output contains an invalid entrypoint";
            }
        }
        result.instances.push_back(std::move(instance));
    }
    return result;
}

ecosystem::core::ScanSnapshot UvAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.cancellation_token = snapshot_inputs.cancellation_token;

    using namespace ecosystem::core;
    const auto addError = [&](SourceErrorCode code, const std::string &message,
                              bool retryable = false) {
        result.state = SnapshotState::partial;
        result.errors.push_back({result.source_id, SourceOperation::discover_candidates,
                                 code, message, retryable});
    };
    const auto cancelled = [&] {
        return result.cancellation_token && result.cancellation_token->is_cancelled();
    };
    if (candidate_tools_.isEmpty()) {
        addError(SourceErrorCode::invalid_identity,
                 "uv update checks require at least one installed tool selection");
        return result;
    }

    std::size_t uvInstanceCount = 0;
    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager == "uv")
            ++uvInstanceCount;
    }

    for (const QString &toolName : candidate_tools_) {
    std::vector<const InstalledInstance *> matches;
    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager != "uv")
            continue;
        if (QString::fromStdString(instance.identity.package_id) == toolName)
            matches.push_back(&instance);
    }
    if (matches.size() != 1) {
        addError(matches.empty() ? SourceErrorCode::invalid_identity
                                 : SourceErrorCode::duplicate_identity,
                 matches.empty() ? "selected uv tool is not installed"
                                 : "selected uv tool has multiple installed instances");
        for (const auto *instance : matches) {
            UpdateCheckResult check{instance->instance_id,
                                    UpdateCheckStatus::unavailable, {}};
            check.detail = "uv tool selection is ambiguous; no index query was sent";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
        }
        continue;
    }
    const InstalledInstance &instance = *matches.front();
    if (uvInstanceCount > 1)
        result.state = SnapshotState::partial;
    UpdateSourceEvidence evidence;
    evidence.source_name = "PyPI";
    evidence.source_uri = "https://pypi.org/simple";
    evidence.channel = "latest";
    evidence.checked_at_utc = QDateTime::currentDateTimeUtc()
        .toString(Qt::ISODateWithMs).toStdString();
    evidence.freshness = MetadataFreshness::unknown;
    evidence.metadata_cached = false;
    evidence.installation_scope = instance.identity.scope;
    evidence.installation_root = instance.identity.install_root;
    evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
    evidence.configuration_key = "UV_DEFAULT_INDEX";

    const auto markUnavailable = [&](const std::string &message, bool attempted) {
        UpdateCheckResult check{instance.instance_id, UpdateCheckStatus::unavailable, evidence};
        check.detail = message;
        check.request_attempted = attempted;
        result.update_checks.push_back(std::move(check));
    };
    if (cancelled()) {
        UpdateCheckResult check{instance.instance_id, UpdateCheckStatus::cancelled, evidence};
        check.reason = UpdateCheckReason::cancelled;
        check.detail = "uv 检查已取消，未发起索引请求";
        check.request_attempted = false;
        result.update_checks.push_back(std::move(check));
        result.cancelled = true;
        result.state = SnapshotState::partial;
        continue;
    }
    if (instance.version.version_specifier.size() > 0) {
        UpdateCheckResult check{instance.instance_id, UpdateCheckStatus::unavailable, evidence};
        check.reason = UpdateCheckReason::not_attempted;
        check.detail = "安装需求包含版本约束；本次未发起索引请求。";
        check.request_attempted = false;
        result.update_checks.push_back(std::move(check));
        continue;
    }
    if (instance.identity.install_root.empty()
        || instance.version.descriptor.raw.empty()
        || instance.identity.package_id.empty()) {
        addError(SourceErrorCode::invalid_identity,
                 "selected uv tool has an incomplete installed identity");
        markUnavailable("安装实例身份不完整，未发起索引请求。", false);
        continue;
    }

    const ProcessResult process = run_outdated_isolated(
        toolName, QString::fromStdString(instance.identity.install_root),
        timeout_ms_, max_output_bytes_, candidate_runner_);
    if (!process.started || process.timed_out || process.output_truncated
        || process.exit_code != 0) {
        const bool attempted = process.started;
        const std::string detail = !process.started
            ? "uv 查询没有启动或实例无法隔离"
            : process.timed_out ? "uv 候选查询超时"
            : process.output_truncated ? "uv 候选查询输出超过限制"
            : "uv tool list --outdated 失败";
        addError(process.output_truncated ? SourceErrorCode::malformed_data
                                          : SourceErrorCode::unavailable,
                 detail, !process.output_truncated);
        markUnavailable(detail, attempted);
        continue;
    }

    const ParseResult parsed = parse_uv_tool_list_output(process.std_out);
    if (!parsed.ok || parsed.rows.size() > 1
        || (!parsed.rows.empty() && parsed.rows.front().name != toolName)) {
        const std::string detail = "uv outdated output does not match the selected tool";
        addError(SourceErrorCode::inconsistent_snapshot, detail);
        markUnavailable(detail, true);
        continue;
    }
    if (parsed.rows.empty()) {
        UpdateCheckResult check{instance.instance_id, UpdateCheckStatus::no_candidate, evidence};
        check.detail = "PyPI query completed; uv reported no newer candidate for this installation";
        check.request_attempted = true;
        result.update_checks.push_back(std::move(check));
        if (uvInstanceCount > 1)
            result.state = SnapshotState::partial;
        continue;
    }

    const UvToolRow &row = parsed.rows.front();
    if (row.version != instance.version.descriptor.raw || row.latest_version.empty()) {
        const std::string detail = "uv outdated result does not match the selected installed version or lacks a candidate version";
        addError(SourceErrorCode::inconsistent_snapshot, detail);
        markUnavailable(detail, true);
        continue;
    }
    UpdateCandidate candidate;
    candidate.software_id = instance.software_id;
    candidate.instance_id = instance.instance_id;
    candidate.version.descriptor.manager = "uv";
    candidate.version.descriptor.raw = row.latest_version;
    candidate.version.descriptor.scheme = version_id_001::VersionScheme::pep440;
    candidate.trust_source = TrustSource::unknown;
    candidate.risk = UpdateRisk::low;
    candidate.source_evidence = evidence;
    result.candidates.push_back(std::move(candidate));
    if (uvInstanceCount > 1)
        result.state = SnapshotState::partial;
    }

    return result;
}

} // namespace ecosystem::inventory::uv
