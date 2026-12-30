#include "../model/readonly_query_proxy.hpp"
#include "mise_adapter.hpp"

#include "core_model.hpp"
#include "version_id.hpp"

#include <QElapsedTimer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>

#include <algorithm>
#include <cerrno>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ecosystem::inventory::mise {
namespace {

const QStringList miseListArguments{
    QStringLiteral("ls"),
    QStringLiteral("--json"),
    QStringLiteral("--installed")
};

std::string string_field(const QJsonObject &object, const QString &field)
{
    const QJsonValue value = object.value(field);
    return value.isString() ? value.toString().toStdString() : std::string{};
}

std::string source_label(const QJsonValue &value)
{
    if (value.isString())
        return value.toString().toStdString();
    if (!value.isObject())
        return {};
    QStringList parts;
    const QJsonObject object = value.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (it.value().isString() && !it.value().toString().isEmpty())
            parts.push_back(it.key() + QLatin1Char('=') + it.value().toString());
    }
    return parts.join(QLatin1Char(',')).toStdString();
}

using ecosystem::core::ManagerToolBackendEvidence;
using ecosystem::core::ManagerToolBackendState;

const char *unsafe_tool_name_reason(const QString &toolName)
{
    if (toolName.contains(QLatin1Char('/')) || toolName.contains(QLatin1Char('\\')))
        return "mise 工具名包含路径分隔符。";
    if (toolName.contains(QLatin1String("..")))
        return "mise 工具名包含禁止的 ..。";
    if (std::any_of(toolName.begin(), toolName.end(), [](QChar ch) {
            return ch.category() == QChar::Other_Control;
        }))
        return "mise 工具名包含控制字符。";
    if (toolName.startsWith(QLatin1Char(':')))
        return "mise 工具名的后端前缀为空（空前缀）。";
    static const QRegularExpression toolNamePattern(QStringLiteral(
        R"(\A(?=.{1,128}\z)[A-Za-z0-9][A-Za-z0-9._-]*(?::[A-Za-z0-9][A-Za-z0-9._-]*)?\z)"));
    if (!toolNamePattern.match(toolName).hasMatch())
        return "mise 工具名为空、过长或包含不支持的字符。";
    return nullptr;
}

ManagerToolBackendEvidence read_tool_backend(const QDir &toolDirectory, const QString &toolName,
                                             std::string &backend)
{
    using State = ManagerToolBackendState;
    QString miseDirectoryName = toolName;
    miseDirectoryName.replace(QLatin1Char(':'), QLatin1Char('-'));
    if (toolDirectory.dirName() != toolName && toolDirectory.dirName() != miseDirectoryName)
        return {State::mismatched, "工具目录名与 mise 工具名不符。"};
    const QByteArray path = QFile::encodeName(toolDirectory.filePath(QStringLiteral(".mise.backend.toml")));
    const int descriptor = ::open(path.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0) {
        if (errno == ENOENT)
            return {State::absent, "工具目录下没有 .mise.backend.toml。"};
        if (errno == ELOOP)
            return {State::unreadable, "后端收据是符号链接。"};
        return {State::unreadable, "无法打开后端收据。"};
    }
    QFile file;
    if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(descriptor);
        return {State::unreadable, "无法读取后端收据。"};
    }
    constexpr int maxBytes = 1024;
    struct stat status{};
    if (::fstat(descriptor, &status) != 0)
        return {State::unreadable, "无法核实后端收据的文件类型。"};
    if (!S_ISREG(status.st_mode))
        return {State::unreadable, "后端收据不是普通文件。"};
    if (status.st_size <= 0 || status.st_size > maxBytes)
        return {State::malformed, "后端收据为空或超过大小限制。"};
    const QByteArray content = file.read(maxBytes + 1);
    if (file.error() != QFileDevice::NoError)
        return {State::unreadable, "读取后端收据失败。"};
    if (content.isEmpty() || content.size() > maxBytes)
        return {State::malformed, "后端收据为空或超过大小限制。"};

    // Project the three root fields of mise's line-oriented tool-level receipt.
    static const QRegularExpression assignment(QStringLiteral(
        R"(\A([A-Za-z0-9_.-]+|"[^"]+"|'[^']+')[ \t]*=[ \t]*([^# \t].*)\z)"));
    static const QRegularExpression table(QStringLiteral(
        R"(\A(?:\[[^\[\]]+\]|\[\[[^\[\]]+\]\])[ \t]*(?:#.*)?\z)"));
    static const QRegularExpression stringValue(QStringLiteral(
        R"re(\A(?:"([^"]*)"|'([^']*)')[ \t]*(?:#.*)?\z)re"));
    static const QRegularExpression fullCoordinate(QStringLiteral(
        R"(\A[a-z][a-z0-9_-]{0,23}:[@A-Za-z0-9][@A-Za-z0-9._/-]{0,159}\z)"));
    static const QRegularExpression booleanValue(QStringLiteral(R"(\A(?:true|false)[ \t]*(?:#.*)?\z)"));

    QString shortName;
    QString full;
    bool hasExplicitBackend = false;
    bool rootTable = true;
    for (const auto &rawLine : QString::fromUtf8(content).split(QLatin1Char('\n'))) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (table.match(line).hasMatch()) {
            rootTable = false;
            continue;
        }
        const auto field = assignment.match(line);
        if (!field.hasMatch())
            return {State::malformed, "后端收据包含无效的键值行。"};
        if (!rootTable)
            continue;

        QString key = field.captured(1);
        if (key.startsWith(QLatin1Char('"')) || key.startsWith(QLatin1Char('\'')))
            key = key.mid(1, key.size() - 2);
        const QString value = field.captured(2);
        if (key == QLatin1String("explicit_backend")) {
            if (hasExplicitBackend)
                return {State::malformed, "后端收据重复 explicit_backend 字段。"};
            if (!booleanValue.match(value).hasMatch())
                return {State::malformed, "后端收据的 explicit_backend 字段不是布尔值。"};
            hasExplicitBackend = true;
        } else if (key == QLatin1String("short") || key == QLatin1String("full")) {
            const bool isShort = key == QLatin1String("short");
            QString &destination = isShort ? shortName : full;
            if (!destination.isNull())
                return {State::malformed, "后端收据重复 " + key.toStdString() + " 字段。"};
            const auto quoted = stringValue.match(value);
            if (!quoted.hasMatch())
                return {State::malformed, "后端收据的 " + key.toStdString() + " 字段不是字符串。"};
            destination = quoted.captured(quoted.hasCaptured(1) ? 1 : 2);
            if (isShort ? unsafe_tool_name_reason(destination) != nullptr
                        : !fullCoordinate.match(destination).hasMatch())
                return {State::malformed, "后端收据的 " + key.toStdString() + " 字段格式不符。"};
        }
    }
    if (shortName.isNull())
        return {State::malformed, "后端收据缺少 short 字段。"};
    if (full.isNull())
        return {State::malformed, "后端收据缺少 full 字段。"};
    if (!hasExplicitBackend)
        return {State::malformed, "后端收据缺少 explicit_backend 字段。"};
    if (shortName != toolName)
        return {State::mismatched, "后端收据的 short 字段与工具名不符。"};
    backend = full.toStdString();
    return {State::verified, "已读取工具目录的 .mise.backend.toml，并核对 short 字段。"};
}

std::string normalized_backend_coordinate(const std::string &backend)
{
    const QString coordinate = QString::fromStdString(backend);
    const QString name = coordinate.section(QLatin1Char(':'), 0, 0);
    const QString project = coordinate.section(QLatin1Char(':'), 1);
    if (name.isEmpty() || project.isEmpty())
        return {};
    const QStringList parts = project.split(QLatin1Char('/'));
    for (const auto &part : parts) {
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String(".."))
            return {};
    }
    if (name == QLatin1String("aqua")) {
        static const QRegularExpression repository(QStringLiteral(
            "\\A[A-Za-z0-9][A-Za-z0-9-]*/[A-Za-z0-9._-]+\\z"));
        if (!repository.match(project).hasMatch())
            return {};
        return "aqua:" + project.toLower().toStdString();
    }
    return backend;
}

void collect_upstream_identity(ecosystem::core::InstalledInstance &instance)
{
    using ecosystem::core::UpstreamIdentityState;
    if (instance.manager_tool_backend_evidence.state != ManagerToolBackendState::verified) {
        instance.upstream_identity_basis = "缺少可用于映射上游项目的后端收据。";
        return;
    }
    const auto coordinate = normalized_backend_coordinate(instance.manager_tool_backend);
    if (coordinate.empty()) {
        instance.upstream_identity_state = UpstreamIdentityState::ambiguous;
        instance.upstream_identity_basis = "后端坐标格式无法确定单一项目。";
    } else if (coordinate == "aqua:openai/codex" || coordinate == "aqua:anthropics/claude-code") {
        instance.upstream_identity_state = UpstreamIdentityState::verified;
        instance.upstream_identity = "github:" + coordinate.substr(5);
        instance.upstream_identity_basis = "已核对的 mise 后端收据与内置上游项目映射。";
    } else {
        instance.upstream_identity_state = UpstreamIdentityState::mapping_missing;
        instance.upstream_identity_basis = "此后端坐标没有内置上游项目映射。";
    }
}

void collect_local_tool_evidence(const MiseRow &row, ecosystem::core::InstalledInstance &instance)
{
    using ecosystem::core::ExecutableMetadataState;
    static const QRegularExpression commandName(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._-]{0,127}\\z"));
    const QString toolName = QString::fromStdString(row.tool_name);
    const QString installPath = QString::fromStdString(row.install_path);
    if (const char *reason = unsafe_tool_name_reason(toolName)) {
        instance.manager_tool_backend_evidence.detail = reason;
        return;
    }
    if (!QDir::isAbsolutePath(installPath)) {
        instance.manager_tool_backend_evidence.detail = "缺少可核对的绝对安装路径。";
        return;
    }

    const QFileInfo rootInfo(installPath);
    const QString root = rootInfo.canonicalFilePath();
    if (root.isEmpty() || root == QLatin1String("/") || !rootInfo.isDir()) {
        instance.manager_tool_backend_evidence.detail = "无法核实本机安装目录。";
        return;
    }

    instance.manager_tool_backend_evidence = read_tool_backend(QFileInfo(root).absoluteDir(),
                                                               toolName, instance.manager_tool_backend);
    if (!commandName.match(toolName).hasMatch()) {
        instance.executable_metadata_detail = "mise 工具名无法用于同名可执行文件探测。";
        return;
    }
    QString commandPath;
    QString commandTarget;
    const QStringList relativePaths{toolName, QStringLiteral("bin/") + toolName};
    for (const QString &relativePath : relativePaths) {
        const QFileInfo executable(QDir(root).filePath(relativePath));
        if (!executable.isFile() || !executable.isExecutable())
            continue;
        const QString target = executable.canonicalFilePath();
        if (!target.startsWith(root + QLatin1Char('/')))
            continue;
        if (!commandTarget.isEmpty() && commandTarget != target) {
            instance.executable_metadata_detail =
                "安装根内存在多个同名命令，无法判定哪个代表该实例。";
            return;
        }
        if (commandPath.isEmpty()) {
            commandPath = executable.absoluteFilePath();
            commandTarget = target;
        }
    }
    if (commandPath.isEmpty()) {
        instance.executable_metadata_detail = "在安装根和 bin 目录未核实同名可执行文件。";
        return;
    }
    instance.executable_commands.push_back({row.tool_name, commandPath.toStdString(),
                                             "mise ls install_path + 本机可执行文件"});
    instance.executable_metadata_state = ExecutableMetadataState::observed;
    instance.executable_metadata_detail = "已核对安装根内的同名可执行文件，未运行命令。";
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
    // Installed tools are local evidence. Resolving "latest" in mise config
    // must not turn an inventory scan into a remote version check.
    if (arguments == miseListArguments)
        environment.insert(QStringLiteral("MISE_OFFLINE"), QStringLiteral("1"));
    if (program == QStringLiteral("mise") && arguments.value(0) == QStringLiteral("outdated")
        && !ecosystem::core::apply_query_proxy(environment)) {
        result.std_err = QStringLiteral("invalid local query proxy setting");
        return result;
    }
    process.setProcessEnvironment(environment);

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
        result.std_err = QStringLiteral("mise process crashed");
    return result;
}

ParseResult parse_mise_ls_output_impl(const QString &output)
{
    ParseResult result;
    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(output.toUtf8(), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = "mise ls JSON output must be an object keyed by tool name";
        return result;
    }

    const QJsonObject root = document.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const std::string tool_name = it.key().toStdString();
        if (tool_name.empty()) {
            result.error = "mise tool name must be non-empty";
            result.rows.clear();
            return result;
        }

        const QJsonValue versions_value = it.value();
        if (!versions_value.isArray()) {
            result.error = "mise versions for '" + tool_name + "' must be an array";
            result.rows.clear();
            return result;
        }
        const QJsonArray versions = versions_value.toArray();

        for (const QJsonValue &entry_value : versions) {
            if (!entry_value.isObject()) {
                result.error = "mise version entry for '" + tool_name + "' must be an object";
                result.rows.clear();
                return result;
            }
            const QJsonObject entry = entry_value.toObject();

            // --installed means all entries should be installed; still honor
            // the explicit field when present.
            const QJsonValue installed_value = entry.value(QStringLiteral("installed"));
            if (!installed_value.isUndefined() && !installed_value.isBool()) {
                result.error = "mise installed flag for '" + tool_name + "' must be a boolean";
                result.rows.clear();
                return result;
            }
            if (installed_value.isBool() && !installed_value.toBool()) {
                continue;
            }

            const std::string version = string_field(entry, QStringLiteral("version"));
            if (version.empty()) {
                result.error = "mise version entry for '" + tool_name + "' is missing version";
                result.rows.clear();
                return result;
            }

            const std::string install_path = string_field(entry, QStringLiteral("install_path"));
            if (install_path.empty()) {
                result.error = "mise version entry for '" + tool_name + "' is missing install_path";
                result.rows.clear();
                return result;
            }

            MiseRow row;
            row.tool_name = tool_name;
            row.version = version;
            row.install_path = install_path;
            row.installed = true;
            if (installed_value.isBool())
                row.installed = installed_value.toBool();

            const std::string requested = string_field(entry, QStringLiteral("requested_version"));
            if (!requested.empty())
                row.requested_version = requested;

            // source may be a string or an object; only save when a clear string.
            row.source = source_label(entry.value(QStringLiteral("source")));
            const QJsonObject configuration = entry.value(QStringLiteral("source")).toObject();
            const QString configurationPath = configuration.value(QStringLiteral("path")).toString();
            if (configuration.value(QStringLiteral("type")).toString() == QLatin1String("mise.toml")
                && QDir::isAbsolutePath(configurationPath)
                && configurationPath.endsWith(QLatin1String(".toml"))
                && std::none_of(configurationPath.begin(), configurationPath.end(),
                                [](QChar character) { return character.category() == QChar::Other_Control; })) {
                row.configuration_path = configurationPath.toStdString();
            }

            result.rows.push_back(std::move(row));
        }
    }

    result.ok = true;
    return result;
}

} // namespace

ParseResult parse_mise_ls_output(const QString &output)
{
    return parse_mise_ls_output_impl(output);
}

ProcessResult run_mise_ls(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("mise"), miseListArguments, timeout_ms, max_output_bytes);
}

MiseAdapter::MiseAdapter(ProcessRunner runner, int timeout_ms, int max_output_bytes,
                         QStringList candidate_tools)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &program, const QStringList &arguments,
             int timeout, int outputLimit) {
              return run_process(program, arguments, timeout, outputLimit);
          })),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024)),
      candidate_tools_(std::move(candidate_tools)),
      fixture_mode_(false)
{
    candidate_tools_.removeDuplicates();
}

MiseAdapter::MiseAdapter(std::string json_text)
    : json_text_(std::move(json_text)), fixture_mode_(true)
{
}

std::string MiseAdapter::source_id() const
{
    return "mise";
}

std::optional<ecosystem::core::SourceQueryAuthorization> make_mise_query_authorization(
    const ecosystem::core::InstalledInstance &instance)
{
    const auto &identity = instance.identity;
    if (identity.manager != "mise" || instance.instance_id.value.empty()
        || identity.package_id.empty() || identity.origin.empty() || identity.channel.empty())
        return std::nullopt;

    // The complete native source label identifies the configuration to be echoed
    // by mise. The path is optional when mise reports the source as a string.
    return ecosystem::core::SourceQueryAuthorization{
        "mise", instance.instance_id.value, identity.package_id,
        instance.manager_configuration_path, identity.channel, "mise.outdated.global",
        identity.origin
    };
}

std::string mise_rate_limit_scope(const ecosystem::core::InstalledInstance &instance)
{
    if (instance.manager_tool_backend_evidence.state == ManagerToolBackendState::verified) {
        const auto coordinate = normalized_backend_coordinate(instance.manager_tool_backend);
        if (!coordinate.empty())
            return "mise:" + coordinate;
    }
    return "mise:tool-backends";
}

ecosystem::core::ScanSnapshot MiseAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    const std::string sid = source_id();

    std::string json_text;

    if (fixture_mode_) {
        json_text = json_text_;
    } else {
        const ProcessResult process = runner_(QStringLiteral("mise"), miseListArguments,
                                              timeout_ms_, max_output_bytes_);
        const auto addProcessError = [&](ecosystem::core::SourceOperation operation,
                                         ecosystem::core::SourceErrorCode code,
                                         const std::string &message, bool retryable) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id, operation, code, message, retryable});
        };

        if (!process.started) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::unavailable,
                            "mise ls did not start", true);
            return result;
        }
        if (process.timed_out) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::unavailable,
                            "mise ls timed out", true);
            return result;
        }
        if (process.output_truncated) {
            addProcessError(ecosystem::core::SourceOperation::discover_instances,
                            ecosystem::core::SourceErrorCode::malformed_data,
                            "mise ls output exceeded the configured byte limit", false);
            return result;
        }

        json_text = process.std_out.toStdString();
        if (process.exit_code != 0) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                     ecosystem::core::SourceOperation::discover_instances,
                                     ecosystem::core::SourceErrorCode::unavailable,
                                     "mise ls exited with code " + std::to_string(process.exit_code),
                                     true});
        }
    }

    const ParseResult parsed = parse_mise_ls_output(QString::fromStdString(json_text));
    if (!parsed.ok) {
        add_error(result, sid, ecosystem::core::SourceOperation::parse,
                  ecosystem::core::SourceErrorCode::malformed_data,
                  "mise ls parse failed: " + parsed.error);
        return result;
    }

    // `mise ls --installed` reports the configured source and requested version
    // only on the active row of each tool. Older installed versions of the same
    // tool belong to that same configuration, so inherit it from the row that
    // carries it instead of leaving their identity incomplete.
    std::unordered_map<std::string, const MiseRow *> toolConfiguration;
    for (const auto &row : parsed.rows) {
        if (!row.installed || row.requested_version.empty() || row.source.empty())
            continue;
        toolConfiguration.emplace(row.tool_name, &row);
    }

    std::unordered_set<std::string> seen;
    seen.reserve(parsed.rows.size());
    for (const auto &row : parsed.rows) {
        if (!row.installed)
            continue;

        const auto configuration = toolConfiguration.find(row.tool_name);
        const MiseRow *toolRow = configuration == toolConfiguration.end()
            ? nullptr : configuration->second;
        ecosystem::core::InstanceIdentity identity;
        identity.manager = "mise";
        identity.scope = "unknown";
        identity.install_root = row.install_path;
        identity.package_id = row.tool_name;
        identity.channel = !row.requested_version.empty()
            ? row.requested_version
            : (toolRow ? toolRow->requested_version : std::string{});
        identity.qualifier = row.version;
        identity.architecture = "";
        identity.branch = "";
        identity.origin = !row.source.empty()
            ? row.source
            : (toolRow ? toolRow->source : std::string{});

        const auto identity_result = ecosystem::core::make_install_instance_id(identity);
        if (!identity_result.id) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::invalid_identity,
                      "mise record for tool '" + row.tool_name + "' produced invalid identity");
            continue;
        }

        if (!seen.insert(identity_result.id->value).second) {
            add_error(result, sid, ecosystem::core::SourceOperation::parse,
                      ecosystem::core::SourceErrorCode::duplicate_identity,
                      "duplicate mise installation identity: " + identity_result.id->value);
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = row.tool_name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor.manager = "mise";
        instance.version.descriptor.raw = row.version;
        instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = ecosystem::core::UpdateRisk::medium;
        instance.identity = identity;
        instance.manager_configuration_path = !row.configuration_path.empty()
            ? row.configuration_path
            : (toolRow ? toolRow->configuration_path : std::string{});
        collect_local_tool_evidence(row, instance);
        collect_upstream_identity(instance);
        result.instances.push_back(std::move(instance));
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

ecosystem::core::ScanSnapshot MiseAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.cancellation_token = snapshot_inputs.cancellation_token;

    using namespace ecosystem::core;
    std::vector<const InstalledInstance *> mise_instances;
    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager == "mise")
            mise_instances.push_back(&instance);
    }
    const auto addError = [&](SourceErrorCode code, const std::string &message,
                              bool retryable = false) {
        result.state = SnapshotState::partial;
        result.errors.push_back({result.source_id, SourceOperation::discover_candidates,
                                 code, message, retryable});
    };
    const auto cancelled = [&] {
        return result.cancellation_token && result.cancellation_token->is_cancelled();
    };
    const auto evidenceFor = [](const InstalledInstance &instance, bool attempted) {
        UpdateSourceEvidence evidence;
        evidence.channel = instance.identity.channel;
        evidence.installation_scope = instance.identity.scope;
        evidence.installation_root = instance.identity.install_root;
        evidence.configuration_key = instance.identity.origin;
        evidence.rate_limit_scope = mise_rate_limit_scope(instance);
        if (!instance.identity.origin.empty()) {
            evidence.source_name = "mise configured tool source";
            evidence.basis = UpdateSourceEvidenceBasis::current_manager_configuration;
        }
        if (attempted) {
            evidence.checked_at_utc = QDateTime::currentDateTimeUtc()
                .toString(Qt::ISODateWithMs).toStdString();
            evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
        }
        return evidence;
    };
    const auto recordCheck = [&](const InstalledInstance &instance, UpdateCheckStatus status,
                                 UpdateCheckReason reason, const std::string &detail,
                                 UpdateSourceEvidence evidence, bool attempted) {
        UpdateCheckResult check{instance.instance_id, status, std::move(evidence), reason, detail};
        check.request_attempted = attempted;
        result.update_checks.push_back(std::move(check));
        if (status == UpdateCheckStatus::unavailable || status == UpdateCheckStatus::cancelled)
            result.state = SnapshotState::partial;
    };

    for (const QString &tool : candidate_tools_) {
        if (tool.isEmpty() || tool.startsWith(QLatin1Char('-'))) {
            addError(SourceErrorCode::invalid_identity,
                     "mise tool selection is empty or begins with an option prefix");
            continue;
        }
        const auto matches = std::count_if(mise_instances.begin(), mise_instances.end(),
            [&](const auto *instance) { return instance->identity.package_id == tool.toStdString(); });
        if (matches == 0)
            addError(SourceErrorCode::invalid_identity,
                     "selected mise tool is not installed: " + tool.toStdString());
    }

    // mise outdated --global <tool> reports the active version of a tool.
    // Query each tool once and attribute the result to every installed version
    // of that tool: the active version is compared against current, older
    // installed versions against latest.
    struct ToolQuery {
        bool attempted = false;
        bool failed = false;
        bool emptyResult = false;
        SourceErrorCode failureCode = SourceErrorCode::unavailable;
        UpdateCheckReason failureReason = UpdateCheckReason::failed;
        bool retryable = false;
        std::string failureDetail;
        std::string current;
        std::string latest;
        std::string requested;
        std::string source;
        std::string configurationPath;
        std::string releaseUrl;
    };
    std::unordered_map<std::string, ToolQuery> toolQueries;
    std::unordered_set<std::string> reportedErrors;
    const auto reportError = [&](SourceErrorCode code, const std::string &message,
                                 bool retryable) {
        if (!reportedErrors.insert(message).second)
            return;
        addError(code, message, retryable);
    };

    for (const auto *instance : mise_instances) {
        const auto &identity = instance->identity;
        const QString tool = QString::fromStdString(identity.package_id);
        const auto expected = make_mise_query_authorization(*instance);
        QueryAuthorizationResult authorization{instance->instance_id,
            QueryAuthorizationState::not_granted, "mise.outdated.global",
            "mise instance has no read-only query authorization"};
        const SourceQueryAuthorization *grant = nullptr;
        bool duplicateGrant = false;
        for (const auto &submitted : snapshot_inputs.query_authorizations) {
            if (submitted.instance_id != instance->instance_id.value)
                continue;
            duplicateGrant = grant != nullptr;
            grant = &submitted;
        }
        if (grant) {
            if (!duplicateGrant && expected && grant->source_id == expected->source_id
                && grant->package_id == expected->package_id
                && grant->source_uri == expected->source_uri && grant->channel == expected->channel
                && grant->operation == expected->operation
                && grant->source_fingerprint == expected->source_fingerprint) {
                authorization.state = QueryAuthorizationState::authorized;
                authorization.detail = "mise authorization matches this instance and configuration";
            } else {
                authorization.state = QueryAuthorizationState::invalidated;
                authorization.detail = "mise query authorization does not match uniquely";
            }
        }
        result.query_authorizations.push_back(authorization);

        const auto gate = [&](UpdateCheckStatus status, UpdateCheckReason reason,
                              const std::string &detail) {
            recordCheck(*instance, status, reason, detail, evidenceFor(*instance, false), false);
        };
        const bool selected = !tool.isEmpty() && !tool.startsWith(QLatin1Char('-'))
            && candidate_tools_.contains(tool);
        if (!selected) {
            gate(UpdateCheckStatus::unavailable, UpdateCheckReason::not_attempted,
                 "mise tool was not selected");
            continue;
        }
        if (cancelled()) {
            gate(UpdateCheckStatus::cancelled, UpdateCheckReason::cancelled,
                 "mise query was cancelled before launch");
            continue;
        }
        if (snapshot_inputs.state != SnapshotState::complete) {
            gate(UpdateCheckStatus::unavailable, UpdateCheckReason::not_attempted,
                 "mise inventory is incomplete; cannot confirm unique tool attribution");
            continue;
        }
        if (identity.origin.empty() || identity.channel.empty()) {
            const std::string message = identity.origin.empty()
                ? "mise tool has no explicit configuration source"
                : "mise tool has no requested version";
            reportError(SourceErrorCode::invalid_identity, message, false);
            gate(UpdateCheckStatus::unavailable, UpdateCheckReason::not_attempted, message);
            continue;
        }
        if (authorization.state != QueryAuthorizationState::authorized) {
            gate(UpdateCheckStatus::unavailable, UpdateCheckReason::not_authorized,
                 authorization.detail);
            continue;
        }

        auto queryIt = toolQueries.find(identity.package_id);
        if (queryIt == toolQueries.end()) {
            ToolQuery query;
            const ProcessResult process = runner_(QStringLiteral("mise"),
                {QStringLiteral("outdated"), QStringLiteral("--global"), tool,
                 QStringLiteral("--json")}, timeout_ms_, max_output_bytes_);
            query.attempted = process.started;
            const auto failQuery = [&](SourceErrorCode code, const std::string &message,
                                       bool retryable) {
                query.failed = true;
                query.failureCode = code;
                query.failureDetail = message;
                query.retryable = retryable;
                reportError(code, message, retryable);
            };
            if (!process.started || process.timed_out || process.output_truncated
                || process.exit_code != 0) {
                const std::string message = !process.started ? "mise outdated did not start"
                    : process.timed_out ? "mise outdated timed out"
                    : process.output_truncated ? "mise outdated output exceeded the configured byte limit"
                    : "mise outdated exited with code " + std::to_string(process.exit_code);
                failQuery(process.output_truncated ? SourceErrorCode::malformed_data
                                                   : SourceErrorCode::unavailable,
                          message, !process.output_truncated);
            } else {
                const QByteArray json = process.std_out.toUtf8();
                QJsonParseError parseError;
                const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
                if (!document.isObject()) {
                    // QJsonDocument only accepts arrays and objects as top-level documents.
                    const auto wrapped = parseError.error == QJsonParseError::NoError
                        ? QJsonArray{} : QJsonDocument::fromJson("[" + json + "]").array();
                    const bool validRoot = parseError.error == QJsonParseError::NoError
                        || wrapped.size() == 1;
                    failQuery(SourceErrorCode::malformed_data, validRoot
                        ? "mise outdated JSON root must be an object"
                        : "mise outdated returned invalid JSON", false);
                } else {
                    const QJsonObject object = document.object();
                    const QJsonValue toolValue = object.value(tool);
                    if (object.isEmpty()) {
                        query.emptyResult = true;
                    } else if (!toolValue.isObject()) {
                        failQuery(SourceErrorCode::malformed_data,
                                  toolValue.isUndefined() ? "mise outdated returned only other tools"
                                  : toolValue.isNull() ? "mise outdated returned explicit null for the selected tool"
                                  : "mise outdated selected tool entry must be an object", false);
                    } else {
                        const QJsonObject entry = toolValue.toObject();
                        query.current = string_field(entry, QStringLiteral("current"));
                        query.latest = string_field(entry, QStringLiteral("latest"));
                        query.requested = string_field(entry, QStringLiteral("requested"));
                        const auto sourceValue = entry.value(QStringLiteral("source"));
                        query.source = source_label(sourceValue);
                        query.configurationPath = string_field(sourceValue.toObject(),
                                                               QStringLiteral("path"));
                        query.releaseUrl = string_field(entry, QStringLiteral("release_url"));
                        if (query.current.empty() || query.latest.empty()
                            || query.requested.empty() || query.source.empty()) {
                            failQuery(SourceErrorCode::malformed_data,
                                      "mise outdated result is missing required fields", false);
                        }
                    }
                }
            }
            queryIt = toolQueries.emplace(identity.package_id, std::move(query)).first;
        }
        const ToolQuery &query = queryIt->second;
        const auto evidence = evidenceFor(*instance, query.attempted);
        const auto failInstance = [&](SourceErrorCode code, const std::string &message,
                                      UpdateCheckReason reason, bool retryable) {
            reportError(code, message, retryable);
            recordCheck(*instance, UpdateCheckStatus::unavailable, reason, message,
                        evidence, query.attempted);
            result.update_checks.back().retryable = retryable;
        };
        if (query.failed) {
            recordCheck(*instance, UpdateCheckStatus::unavailable, query.failureReason,
                        query.failureDetail, evidence, query.attempted);
            result.update_checks.back().retryable = query.retryable;
            continue;
        }
        if (query.emptyResult) {
            recordCheck(*instance, UpdateCheckStatus::no_candidate, UpdateCheckReason::unspecified,
                        "mise outdated omitted the selected tool in an empty result", evidence, true);
            continue;
        }
        const bool sameSource = query.source == identity.origin
            && (instance->manager_configuration_path.empty()
                || instance->manager_configuration_path == query.configurationPath);
        if (!sameSource || query.requested != identity.channel) {
            const std::string message = !sameSource
                ? "mise outdated configuration source changed"
                : "mise outdated requested version changed";
            failInstance(SourceErrorCode::inconsistent_snapshot, message,
                         UpdateCheckReason::source_stale, false);
            continue;
        }
        const bool currentInstalled = std::any_of(mise_instances.begin(), mise_instances.end(),
            [&](const auto *other) {
                return other->identity.package_id == identity.package_id
                    && other->version.descriptor.raw == query.current;
            });
        if (!currentInstalled) {
            failInstance(SourceErrorCode::inconsistent_snapshot,
                         "mise outdated installed version changed",
                         UpdateCheckReason::source_stale, false);
            continue;
        }
        if (query.latest == instance->version.descriptor.raw) {
            recordCheck(*instance, UpdateCheckStatus::no_candidate, UpdateCheckReason::unspecified,
                        "mise outdated latest equals current", evidence, true);
            continue;
        }

        UpdateCandidate candidate;
        candidate.software_id = instance->software_id;
        candidate.instance_id = instance->instance_id;
        candidate.version.descriptor.manager = "mise";
        candidate.version.descriptor.raw = query.latest;
        candidate.version.descriptor.scheme = version_id_001::VersionScheme::unknown;
        candidate.risk = UpdateRisk::medium;
        candidate.source_evidence = evidence;
        candidate.source_evidence.source_uri = query.releaseUrl;
        candidate.source_evidence.metadata_revision = query.latest;
        result.candidates.push_back(std::move(candidate));
    }

    if (cancelled()) {
        result.cancelled = true;
        result.state = SnapshotState::partial;
    }
    return result;
}

} // namespace ecosystem::inventory::mise
