#include "manager_version_probe.hpp"

#include <QByteArray>
#include <QElapsedTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <utility>

namespace ecosystem::core {
namespace {

constexpr int kManagerVersionTimeoutMs = 2500;
constexpr int kStartTimeoutMs = 1000;
constexpr qsizetype kMaximumOutputBytes = 8192;

struct ManagerCommandEntry {
    std::string_view manager;
    std::string_view program;
};

constexpr std::array<ManagerCommandEntry, 10> kManagerCommands{{
    {"pacman", "pacman"},
    {"flatpak", "flatpak"},
    {"npm", "npm"},
    {"pipx", "pipx"},
    {"uv", "uv"},
    {"pnpm", "pnpm"},
    {"bun", "bun"},
    {"mise", "mise"},
    {"rpm", "rpm"},
    {"dpkg", "dpkg"}
}};

QString version_pattern(std::string_view manager)
{
    static const QString token =
        QStringLiteral("([0-9]+(?:\\.[0-9]+){1,3}(?:[-+~][0-9A-Za-z.+~_-]*)?)");
    const QString prefix = QStringLiteral("(?im)^\\s*");
    const QString suffix = QStringLiteral("(?:\\s|$)");

    if (manager == "pacman")
        return QStringLiteral("(?im)Pacman\\s+v") + token;
    if (manager == "flatpak")
        return prefix + QStringLiteral("Flatpak\\s+") + token;
    if (manager == "uv")
        return prefix + QStringLiteral("uv\\s+") + token;
    if (manager == "mise")
        return prefix + QStringLiteral("(?:mise\\s+)?") + token + suffix;
    if (manager == "rpm")
        return prefix + QStringLiteral("RPM\\s+version\\s+") + token;
    if (manager == "dpkg")
        return QStringLiteral("(?im)package management program version\\s+") + token;

    // npm, pipx, pnpm and Bun print the manager version as a bare token.
    return prefix + QStringLiteral("v?") + token + suffix;
}

std::optional<QString> parse_manager_version(std::string_view manager,
                                             const std::string &output)
{
    if (output.empty() || output.size() > static_cast<std::size_t>(kMaximumOutputBytes))
        return std::nullopt;
    const QString text = QString::fromUtf8(output.data(),
        static_cast<qsizetype>(output.size()));
    const QRegularExpression expression(version_pattern(manager));
    const auto match = expression.match(text);
    if (!match.hasMatch())
        return std::nullopt;
    const QString version = match.captured(1).trimmed();
    return version.isEmpty() ? std::nullopt : std::optional<QString>(version);
}

ManagerVersionProcessResult run_fixed_version_command(
    const ManagerVersionCommandSpec &command, int timeoutMs,
    const std::shared_ptr<ScanCancellationToken> &cancellationToken)
{
    ManagerVersionProcessResult result;
    if (cancellationToken && cancellationToken->is_cancelled()) {
        result.cancelled = true;
        return result;
    }

    const QString program = QString::fromStdString(command.program);
    const QString executable = QStandardPaths::findExecutable(program);
    if (executable.isEmpty()) {
        result.command_not_found = true;
        return result;
    }

    QStringList arguments;
    arguments.reserve(static_cast<qsizetype>(command.arguments.size()));
    for (const std::string &argument : command.arguments)
        arguments.push_back(QString::fromStdString(argument));

    QProcess process;
    process.setProgram(executable);
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start();
    if (!process.waitForStarted(kStartTimeoutMs)) {
        result.failed_to_start = true;
        result.command_not_found = process.error() == QProcess::FailedToStart;
        return result;
    }

    QByteArray output;
    QElapsedTimer elapsed;
    elapsed.start();
    bool terminateForCancellation = false;
    bool terminateForOutputLimit = false;
    const auto collectOutput = [&] {
        output += process.readAllStandardOutput();
        output += process.readAllStandardError();
        if (output.size() > kMaximumOutputBytes)
            terminateForOutputLimit = true;
    };

    while (process.state() != QProcess::NotRunning) {
        collectOutput();
        if (terminateForOutputLimit) {
            process.kill();
            process.waitForFinished(250);
            break;
        }
        if (cancellationToken && cancellationToken->is_cancelled()) {
            terminateForCancellation = true;
            process.terminate();
            if (!process.waitForFinished(150)) {
                process.kill();
                process.waitForFinished(250);
            }
            break;
        }
        const qint64 remaining = timeoutMs - elapsed.elapsed();
        if (remaining <= 0) {
            process.kill();
            process.waitForFinished(250);
            result.timed_out = true;
            break;
        }
        process.waitForFinished(static_cast<int>(std::min<qint64>(remaining, 25)));
    }

    collectOutput();
    result.cancelled = terminateForCancellation;
    result.output_limit_exceeded = terminateForOutputLimit;
    result.exit_code = process.exitStatus() == QProcess::NormalExit
        ? process.exitCode() : -1;
    result.output = output.toStdString();
    return result;
}

} // namespace

std::optional<ManagerVersionCommandSpec> fixed_manager_version_command(
    std::string_view manager)
{
    const auto entry = std::find_if(kManagerCommands.cbegin(), kManagerCommands.cend(),
        [manager](const ManagerCommandEntry &candidate) {
            return candidate.manager == manager;
        });
    if (entry == kManagerCommands.cend())
        return std::nullopt;
    return ManagerVersionCommandSpec{std::string(entry->program), {"--version"}};
}

ManagerVersionEvidence probe_manager_version(
    std::string_view manager, std::string captureId,
    const std::shared_ptr<ScanCancellationToken> &cancellationToken,
    ManagerVersionProcessRunner runner)
{
    ManagerVersionEvidence evidence;
    evidence.manager = std::string(manager);
    evidence.adapter_id = std::string(source_adapter_id(manager));
    evidence.capture_id = std::move(captureId);
    if (evidence.adapter_id.empty()) {
        evidence.status = ManagerVersionProbeStatus::unsupported;
        evidence.detail = "没有对应的正式 Core 适配器";
        return evidence;
    }
    if (evidence.capture_id.empty()) {
        evidence.status = ManagerVersionProbeStatus::invalid_identity;
        evidence.detail = "缺少本次请求 Capture 身份；未采集版本";
        return evidence;
    }
    const auto command = fixed_manager_version_command(manager);
    if (!command) {
        evidence.status = ManagerVersionProbeStatus::unsupported;
        evidence.detail = "没有固定的只读版本接口";
        return evidence;
    }
    evidence.program = command->program;
    evidence.arguments = command->arguments;
    evidence.evidence_source = command->program + " --version";
    if (cancellationToken && cancellationToken->is_cancelled()) {
        evidence.status = ManagerVersionProbeStatus::cancelled;
        evidence.detail = "版本探测已取消";
        return evidence;
    }

    if (!runner)
        runner = run_fixed_version_command;
    const ManagerVersionProcessResult process = runner(
        *command, kManagerVersionTimeoutMs, cancellationToken);
    if (process.cancelled || (cancellationToken && cancellationToken->is_cancelled())) {
        evidence.status = ManagerVersionProbeStatus::cancelled;
        evidence.detail = "版本探测已取消";
    } else if (process.timed_out) {
        evidence.status = ManagerVersionProbeStatus::timed_out;
        evidence.detail = "固定只读版本命令超时";
    } else if (process.command_not_found) {
        evidence.status = ManagerVersionProbeStatus::unavailable;
        evidence.detail = "固定只读版本命令不可用";
    } else if (process.failed_to_start || process.output_limit_exceeded
               || process.exit_code != 0) {
        evidence.status = ManagerVersionProbeStatus::failed;
        evidence.detail = "固定只读版本命令失败";
    } else {
        const auto parsed = parse_manager_version(manager, process.output);
        if (!parsed) {
            evidence.status = ManagerVersionProbeStatus::output_unrecognized;
            evidence.detail = "版本输出格式未识别；未推断管理器版本";
        } else {
            evidence.status = ManagerVersionProbeStatus::detected;
            evidence.version = parsed->toStdString();
            evidence.detail = "版本来自绑定到本次请求的固定只读管理器接口";
        }
    }
    return evidence;
}

std::string_view manager_version_probe_status_name(
    ManagerVersionProbeStatus status) noexcept
{
    switch (status) {
    case ManagerVersionProbeStatus::detected: return "detected";
    case ManagerVersionProbeStatus::unsupported: return "unsupported";
    case ManagerVersionProbeStatus::invalid_identity: return "invalid_identity";
    case ManagerVersionProbeStatus::unavailable: return "unavailable";
    case ManagerVersionProbeStatus::failed: return "failed";
    case ManagerVersionProbeStatus::timed_out: return "timed_out";
    case ManagerVersionProbeStatus::output_unrecognized: return "output_unrecognized";
    case ManagerVersionProbeStatus::cancelled: return "cancelled";
    }
    return "unsupported";
}

} // namespace ecosystem::core
