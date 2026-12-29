#include "flatpak_update_execution.hpp"

#include <algorithm>
#include <cctype>

namespace ecosystem::inventory::flatpak_cli {
namespace {

bool is_safe_identifier(const std::string &value)
{
    if (value.empty() || value.size() > 255 || value.front() == '-')
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) != 0 || character == '.' || character == '_'
            || character == '-';
    });
}

bool is_full_lower_hex_commit(const std::string &value)
{
    if (value.size() != 64)
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return (character >= '0' && character <= '9')
            || (character >= 'a' && character <= 'f');
    });
}

QString tail_text(const ProcessResult &result, int limit)
{
    QString combined = result.std_out;
    if (!result.std_err.isEmpty()) {
        if (!combined.isEmpty() && !combined.endsWith(QLatin1Char('\n')))
            combined += QLatin1Char('\n');
        combined += result.std_err;
    }
    combined = combined.trimmed();
    return combined.size() > limit ? combined.right(limit) : combined;
}

} // namespace

FlatpakUserUpdateValidation validate_flatpak_user_update_request(
    const FlatpakUserUpdateRequest &request)
{
    if (request.scope != "user")
        return {false, "仅支持 Flatpak 用户范围更新；系统或其他安装范围不在此路径执行。"};
    if (!is_safe_identifier(request.app_id))
        return {false, "App ID 为空或包含不安全的字符。"};
    if (!is_safe_identifier(request.architecture))
        return {false, "架构为空或包含不安全的字符。"};
    if (!is_safe_identifier(request.branch))
        return {false, "branch 为空或包含不安全的字符。"};
    if (!is_safe_identifier(request.remote))
        return {false, "remote 为空或包含不安全的字符。"};
    if (request.remote == "local")
        return {false, "remote 为 local；不能据此执行远端更新。"};
    if (!is_full_lower_hex_commit(request.current_commit))
        return {false, "当前已装 commit 不是完整的 64 位小写十六进制标识。"};
    if (!is_full_lower_hex_commit(request.target_commit))
        return {false, "目标 commit 不是完整的 64 位小写十六进制标识。"};
    if (request.current_commit == request.target_commit)
        return {false, "目标 commit 与当前已装 commit 相同，没有不同的更新目标。"};
    return {true, {}};
}

QStringList flatpak_user_update_arguments(const FlatpakUserUpdateRequest &request)
{
    return {QStringLiteral("update"),
            QStringLiteral("--user"),
            QStringLiteral("--noninteractive"),
            QStringLiteral("--app"),
            QStringLiteral("--arch=") + QString::fromStdString(request.architecture),
            QStringLiteral("--commit=") + QString::fromStdString(request.target_commit),
            QString::fromStdString(request.app_id) + QStringLiteral("//")
                + QString::fromStdString(request.branch)};
}

QStringList flatpak_user_update_verify_arguments(const FlatpakUserUpdateRequest &request)
{
    return {QStringLiteral("info"),
            QStringLiteral("--show-commit"),
            QStringLiteral("--arch=") + QString::fromStdString(request.architecture),
            QStringLiteral("--user"),
            QString::fromStdString(request.app_id),
            QString::fromStdString(request.branch)};
}

std::string flatpak_user_update_state_name(FlatpakUserUpdateState state)
{
    switch (state) {
    case FlatpakUserUpdateState::Succeeded:
        return "succeeded";
    case FlatpakUserUpdateState::VerificationFailed:
        return "verification_failed";
    case FlatpakUserUpdateState::Failed:
        return "failed";
    case FlatpakUserUpdateState::TimedOut:
        return "timed_out";
    case FlatpakUserUpdateState::Blocked:
        return "blocked";
    case FlatpakUserUpdateState::NotStarted:
        return "not_started";
    }
    return "not_started";
}

FlatpakUserUpdateOutcome evaluate_flatpak_user_update(
    const FlatpakUserUpdateRequest &request,
    const ProcessResult &update_process,
    const ProcessResult &verify_process)
{
    FlatpakUserUpdateOutcome outcome;
    outcome.output_tail = tail_text(update_process, 1200);
    if (!update_process.started) {
        outcome.state = FlatpakUserUpdateState::Failed;
        outcome.detail = update_process.executable_missing
            ? "未找到 flatpak 可执行文件；未执行更新。"
            : "无法启动 flatpak update 进程；未执行更新。";
        return outcome;
    }
    outcome.update_started = true;
    if (update_process.timed_out) {
        outcome.state = FlatpakUserUpdateState::TimedOut;
        outcome.detail = "flatpak update 执行超时并被终止；未回读核验。";
        return outcome;
    }
    if (update_process.exit_code != 0) {
        outcome.state = FlatpakUserUpdateState::Failed;
        outcome.detail = QStringLiteral("flatpak update 退出码 %1；未回读核验。")
            .arg(update_process.exit_code).toStdString();
        return outcome;
    }
    outcome.update_exit_ok = true;
    if (!verify_process.started) {
        outcome.state = FlatpakUserUpdateState::VerificationFailed;
        outcome.detail = "更新命令返回 0，但无法启动回读核验（flatpak info）。";
        return outcome;
    }
    if (verify_process.timed_out) {
        outcome.state = FlatpakUserUpdateState::VerificationFailed;
        outcome.detail = "更新命令返回 0，但回读核验超时。";
        return outcome;
    }
    if (verify_process.exit_code != 0) {
        outcome.state = FlatpakUserUpdateState::VerificationFailed;
        outcome.detail = QStringLiteral("更新命令返回 0，但回读已安装 commit 失败（退出码 %1）。")
            .arg(verify_process.exit_code).toStdString();
        return outcome;
    }
    const QString verifyLine = verify_process.std_out.trimmed().section(QLatin1Char('\n'), 0, 0)
        .trimmed();
    const std::string observed = verifyLine.toStdString();
    if (!is_full_lower_hex_commit(observed)) {
        outcome.state = FlatpakUserUpdateState::VerificationFailed;
        outcome.detail = "更新命令返回 0，但回读输出不是完整 64 位 commit，无法确认更新结果。";
        return outcome;
    }
    outcome.observed_commit = observed;
    if (observed != request.target_commit) {
        outcome.state = FlatpakUserUpdateState::VerificationFailed;
        outcome.detail = "更新命令返回 0，但已安装 commit 与目标不一致，未确认更新生效。";
        return outcome;
    }
    outcome.state = FlatpakUserUpdateState::Succeeded;
    outcome.verified = true;
    outcome.detail = "更新完成并已回读核验：已安装 commit 等于目标 commit。";
    return outcome;
}

FlatpakUserUpdateOutcome execute_flatpak_user_update(
    const FlatpakUserUpdateRequest &request,
    ProcessRunner runner,
    int timeout_ms,
    int max_output_bytes)
{
    const FlatpakUserUpdateValidation validation =
        validate_flatpak_user_update_request(request);
    if (!validation.valid) {
        FlatpakUserUpdateOutcome outcome;
        outcome.state = FlatpakUserUpdateState::Blocked;
        outcome.detail = validation.error;
        return outcome;
    }
    if (!runner) {
        runner = [](const QString &program, const QStringList &arguments,
                    int timeout, int maxBytes) {
            return run_flatpak_process(program, arguments, timeout, maxBytes);
        };
    }
    const ProcessResult update_process = runner(
        QStringLiteral("flatpak"), flatpak_user_update_arguments(request),
        timeout_ms, max_output_bytes);
    if (!update_process.started || update_process.timed_out
        || update_process.exit_code != 0) {
        return evaluate_flatpak_user_update(request, update_process, ProcessResult{});
    }
    const ProcessResult verify_process = runner(
        QStringLiteral("flatpak"), flatpak_user_update_verify_arguments(request),
        15000, 64 * 1024);
    return evaluate_flatpak_user_update(request, update_process, verify_process);
}

} // namespace ecosystem::inventory::flatpak_cli
