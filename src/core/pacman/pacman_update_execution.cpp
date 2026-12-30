#include "pacman_update_execution.hpp"
#include "pacman_trusted_paths.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFileDevice>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QThread>

#include <algorithm>
#include <exception>
#include <set>

#include <csignal>
#include <sys/prctl.h>
#include <sys/types.h>
#include <unistd.h>

namespace ecosystem::inventory::pacman {
namespace {

constexpr qsizetype kMaximumOutputBytes = 128 * 1024;
constexpr qsizetype kMaximumInputBytes = 4096;
constexpr auto kMaximumGrantLifetime = std::chrono::minutes(2);

const std::vector<std::string> &programs_for_route(
    const SystemUpdateExecutablePolicy &policy, SystemUpdateRoute route)
{
    static const std::vector<std::string> empty;
    switch (route) {
    case SystemUpdateRoute::omarchy_standard: return policy.omarchy_programs;
    case SystemUpdateRoute::pacman_full_system: return policy.pacman_programs;
    case SystemUpdateRoute::unknown: return empty;
    }
    return empty;
}

bool contains_program(const std::vector<std::string> &programs, const std::string &program)
{
    return std::find(programs.begin(), programs.end(), program) != programs.end();
}

QString validate_executable(const SystemUpdateCommand &command,
                             const SystemUpdateExecutablePolicy &policy)
{
    const auto &allowed = programs_for_route(policy, command.route);
    if (!contains_program(allowed, command.program))
        return QStringLiteral("执行程序不在管理器固定白名单中。");

    const QString program = QString::fromStdString(command.program);
    const QFileInfo requested(program);
    if (!requested.isAbsolute() || !requested.exists() || !requested.isFile()
        || !requested.isExecutable()) {
        return QStringLiteral("固定执行程序不存在、不是普通文件或不可执行。");
    }
    const QString canonicalPath = requested.canonicalFilePath();
    const QFileInfo canonical(canonicalPath);
    if (canonicalPath.isEmpty() || requested.isSymLink() || canonicalPath != program
        || !contains_program(allowed, canonicalPath.toStdString()))
        return QStringLiteral("执行程序解析到白名单之外的路径；拒绝启动。");
    if (!canonical.isFile() || !canonical.isExecutable())
        return QStringLiteral("执行程序目标不是可执行普通文件。");
    if (policy.require_root_owned && !trusted_root_regular_file(canonicalPath, true))
        return QStringLiteral("执行程序或其父目录不属于 root 或可被其他用户替换；拒绝启动。");
    return {};
}

QString validate_command_arguments(const SystemUpdateCommand &command)
{
    if (!command.requires_privilege)
        return QStringLiteral("事务命令未声明所需权限；拒绝启动。");
    switch (command.route) {
    case SystemUpdateRoute::omarchy_standard:
        if (command.arguments.empty())
            return {};
        return QStringLiteral("Omarchy 事务不允许附加软件包或其他命令参数。");
    case SystemUpdateRoute::pacman_full_system:
        if (command.arguments == std::vector<std::string>{"-Syu"})
            return {};
        return QStringLiteral("纯 Arch 事务只允许完整 pacman -Syu 命令。");
    case SystemUpdateRoute::unknown:
        return QStringLiteral("事务路由未知；拒绝启动。");
    }
    return QStringLiteral("事务路由无效；拒绝启动。");
}

QByteArray command_digest(const SystemUpdateCommand &command)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const auto add = [&hash](const QByteArray &value) {
        const QByteArray size = QByteArray::number(value.size());
        hash.addData(size);
        hash.addData(QByteArrayLiteral(":"));
        hash.addData(value);
        hash.addData(QByteArrayLiteral(";"));
    };
    add(QByteArray::number(static_cast<int>(command.route)));
    add(QByteArray::fromStdString(command.program));
    add(command.requires_privilege ? QByteArrayLiteral("privileged")
                                   : QByteArrayLiteral("unprivileged"));
    for (const std::string &argument : command.arguments)
        add(QByteArray::fromStdString(argument));
    return hash.result().toHex();
}

QByteArray binding_digest(const SystemUpdateTaskBinding &binding)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const std::string *field : {&binding.run_id, &binding.plan_fingerprint,
                                     &binding.preflight_id,
                                     &binding.program, &binding.command_digest}) {
        const QByteArray value = QByteArray::fromStdString(*field);
        hash.addData(QByteArray::number(value.size()));
        hash.addData(QByteArrayLiteral(":"));
        hash.addData(value);
        hash.addData(QByteArrayLiteral(";"));
    }
    hash.addData(QByteArray::number(static_cast<int>(binding.route)));
    hash.addData(binding.requires_privilege ? QByteArrayLiteral("privileged")
                                            : QByteArrayLiteral("unprivileged"));
    for (const std::string &argument : binding.arguments) {
        const QByteArray value = QByteArray::fromStdString(argument);
        hash.addData(QByteArray::number(value.size()));
        hash.addData(QByteArrayLiteral(":"));
        hash.addData(value);
        hash.addData(QByteArrayLiteral(";"));
    }
    return hash.result().toHex();
}

QString redact_output(QString text)
{
    static const QRegularExpression urlCredentials(
        QStringLiteral(R"((https?://)[^/@\s]+@)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression secretParameters(
        QStringLiteral(R"(((?:[A-Z0-9_.-]*[_-])?(?:token|access[_-]?token|refresh[_-]?token|auth|password|passwd|api[_-]?key|secret|client[_-]?secret)=)[^\s&;,]+)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression authorizationHeader(
        QStringLiteral(R"(((?:proxy-)?authorization\s*:\s*)[^\r\n]+)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression cookieHeader(
        QStringLiteral(R"(((?:set-cookie|cookie)\s*:\s*)[^\r\n]+)"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(urlCredentials, QStringLiteral("\\1[REDACTED]@"));
    text.replace(secretParameters, QStringLiteral("\\1[REDACTED]"));
    text.replace(authorizationHeader, QStringLiteral("\\1[REDACTED]"));
    text.replace(cookieHeader, QStringLiteral("\\1[REDACTED]"));
    return text;
}

qsizetype terminal_safe_partial_length(const QString &line)
{
    static const QRegularExpression sensitiveStart(
        QStringLiteral(R"((?:https?://|(?:token|access_token|auth|password|passwd|api[_-]?key)=|authorization\s*:))"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match = sensitiveStart.match(line);
    return match.hasMatch() ? match.capturedStart() : line.size();
}

QString shell_quote(const QString &value)
{
    QString quoted = QStringLiteral("'");
    for (const QChar character : value) {
        if (character == QLatin1Char('\''))
            quoted += QStringLiteral("'\\''");
        else
            quoted += character;
    }
    quoted += QLatin1Char('\'');
    return quoted;
}

QString validate_omarchy_terminal_tools(QString *shellPath)
{
    const QString script = QStringLiteral("/usr/bin/script");
    const QString stty = QStringLiteral("/usr/bin/stty");
    if (!trusted_root_regular_file(script, true)
        || !trusted_root_regular_file(stty, true)) {
        return QStringLiteral("Omarchy 终端所需的 script/stty 不可用或不属于受信任的系统路径。");
    }

    const QString resolvedShell = QFileInfo(QStringLiteral("/bin/sh")).canonicalFilePath();
    if (resolvedShell.isEmpty() || !trusted_root_regular_file(resolvedShell, true))
        return QStringLiteral("Omarchy 固定命令解释器不是受信任的 root-owned 程序。");
    if (shellPath)
        *shellPath = resolvedShell;
    return {};
}

class UnavailableAuthorizationProvider final
    : public SystemUpdateTaskAuthorizationProvider {
public:
    SystemUpdateTaskAuthorizationGrant request(
        const SystemUpdateTaskBinding &) override
    {
        return {SystemUpdateTaskAuthorizationStatus::unavailable, {}, {}, {},
                "任务级系统权限服务尚未验收；事务执行保持禁用。"};
    }

    bool consume(const SystemUpdateTaskBinding &,
                 const SystemUpdateTaskAuthorizationGrant &) override
    {
        return false;
    }
};

} // namespace

QString sanitize_system_update_output(const QString &text)
{
    return redact_output(text);
}

SystemUpdateExecutablePolicy production_system_update_executable_policy()
{
    SystemUpdateExecutablePolicy policy;
    policy.pacman_programs = {"/usr/bin/pacman"};
    policy.omarchy_programs = {"/usr/bin/omarchy-update"};
    policy.require_root_owned = true;
    return policy;
}

QString system_update_execution_context_block_reason(SystemUpdateRoute route,
                                                     uint executorUid)
{
    if (route != SystemUpdateRoute::omarchy_standard || executorUid != 0)
        return {};
    return QStringLiteral(
        "Omarchy 更新入口依赖事务发起用户的 HOME 状态，并在混合流程中自行调用 sudo；"
        "root Broker 的 /root 上下文不能代表该用户。尚无经验证的用户/特权步骤分离执行器；拒绝请求。");
}

std::string system_update_task_binding_digest(const SystemUpdateTaskBinding &binding)
{
    return binding_digest(binding).toStdString();
}

bool same_system_update_transaction_already_started(
    const SystemUpdateExecutionResult &current,
    const SystemUpdateConfirmationIdentity &identity)
{
    if (current.run_id != identity.current_run_id
        || current.plan_fingerprint != identity.current_plan_fingerprint
        || current.preflight_id != identity.current_preflight_id)
        return false;

    switch (current.state) {
    case SystemUpdateExecutionState::starting:
    case SystemUpdateExecutionState::running:
    case SystemUpdateExecutionState::succeeded:
    case SystemUpdateExecutionState::failed:
    case SystemUpdateExecutionState::blocked:
    case SystemUpdateExecutionState::cancelled:
    case SystemUpdateExecutionState::outcome_unknown:
        return true;
    case SystemUpdateExecutionState::not_started:
    case SystemUpdateExecutionState::ready:
    case SystemUpdateExecutionState::stale:
        return false;
    }
    return true;
}

std::optional<SystemUpdateCommand> build_system_update_command(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateExecutablePolicy &policy)
{
    const QString program = QString::fromStdString(preflight.update_route_program);
    const auto &allowedPrograms = programs_for_route(policy, preflight.update_route);
    const bool validProgram = QDir::isAbsolutePath(program)
        && contains_program(allowedPrograms, preflight.update_route_program);
    if (plan.state != SystemUpdatePlanState::candidate_preview
        || plan.installed_count == 0
        || plan.checked_count + plan.foreign_count != plan.installed_count
        || plan.unavailable_count != 0 || plan.cancelled_count != 0
        || plan.incomplete_count != 0 || plan.source_error_count != 0
        || plan.candidate_records.empty() || !preflight.execution_available
        || preflight.blocked_count != 0 || preflight.unknown_count != 0
        || preflight.checks.empty()
        || std::any_of(preflight.checks.begin(), preflight.checks.end(),
            [](const SystemUpdatePreflightCheck &check) {
                return check.status != PreflightCheckStatus::passed;
            })
        || !validProgram) {
        return std::nullopt;
    }

    SystemUpdateCommand command;
    command.route = preflight.update_route;
    command.program = preflight.update_route_program;
    switch (preflight.update_route) {
    case SystemUpdateRoute::omarchy_standard:
        // Omarchy owns its full migration/package/hook workflow.
        break;
    case SystemUpdateRoute::pacman_full_system:
        command.arguments = {"-Syu"};
        break;
    case SystemUpdateRoute::unknown:
        return std::nullopt;
    }
    return command;
}

SystemUpdateExecutionPreparation prepare_confirmed_system_update(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateConfirmationIdentity &identity,
    const SystemUpdateExecutionAuthorization &authorization,
    bool same_transaction_already_started,
    const SystemUpdateExecutablePolicy &policy)
{
    SystemUpdateExecutionPreparation preparation;
    auto &result = preparation.result;
    result.run_id = identity.current_run_id;
    result.plan_fingerprint = identity.current_plan_fingerprint;
    result.preflight_id = identity.current_preflight_id;

    const SystemUpdateConfirmation eligibility = decide_system_update_confirmation(
        plan, preflight, identity, SystemUpdateConfirmationDecision::confirm);
    if (eligibility.state == SystemUpdateConfirmationState::stale) {
        result.state = SystemUpdateExecutionState::stale;
        result.detail = eligibility.detail;
        return preparation;
    }
    if (!eligibility.execution_authorized) {
        result.state = SystemUpdateExecutionState::blocked;
        result.detail = "事务计划或预检未通过；未启动更新执行。";
        return preparation;
    }

    const bool authorizationMatches = authorization.granted
        && authorization.run_id == identity.current_run_id
        && authorization.plan_fingerprint == identity.current_plan_fingerprint
        && authorization.preflight_id == identity.current_preflight_id;
    if (!authorizationMatches) {
        const bool authorizationIdentityMatches =
            authorization.run_id == identity.current_run_id
            && authorization.plan_fingerprint == identity.current_plan_fingerprint
            && authorization.preflight_id == identity.current_preflight_id;
        result.state = authorizationIdentityMatches
            ? SystemUpdateExecutionState::blocked : SystemUpdateExecutionState::stale;
        result.detail = authorizationIdentityMatches
            ? "当前事务没有用户确认授权；未启动更新执行。"
            : "确认授权属于其他事务或预检；未启动更新执行。";
        return preparation;
    }

    if (same_transaction_already_started) {
        result.state = SystemUpdateExecutionState::blocked;
        result.detail = "该事务已有执行尝试；请重新扫描和预检后再决定。";
        return preparation;
    }
    preparation.command = build_system_update_command(plan, preflight, policy);
    if (!preparation.command) {
        result.state = SystemUpdateExecutionState::blocked;
        result.detail = "没有可验证的完整系统事务路由、固定程序或命令；未启动更新执行。";
        return preparation;
    }

    result.state = SystemUpdateExecutionState::ready;
    result.permission_state = "not_requested";
    result.detail = "Core 事务门控通过；尚未请求任务级系统权限。";
    return preparation;
}

SystemUpdateExecutionResult execute_confirmed_system_update(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateConfirmationIdentity &identity,
    const SystemUpdateExecutionAuthorization &authorization,
    const SystemUpdateExecutor &executor,
    const SystemUpdateExecutionObserver &observer,
    bool same_transaction_already_started,
    const SystemUpdateExecutablePolicy &policy)
{
    SystemUpdateExecutionPreparation preparation = prepare_confirmed_system_update(
        plan, preflight, identity, authorization, same_transaction_already_started, policy);
    SystemUpdateExecutionResult result = preparation.result;
    if (result.state != SystemUpdateExecutionState::ready) {
        if (observer)
            observer(result);
        return result;
    }
    if (!executor) {
        result.state = SystemUpdateExecutionState::blocked;
        result.detail = "没有可用的受控更新执行器（隔离与任务级权限控制尚未实现）；未启动更新。";
        if (observer)
            observer(result);
        return result;
    }

    result.executor_available = true;
    result.state = SystemUpdateExecutionState::running;
    result.detail = "隔离执行器已启动；等待事务结果。";
    if (observer)
        observer(result);

    const SystemUpdateExecutorOutput onOutput = [&](const std::string &line) {
        result.output.push_back(line);
        if (observer)
            observer(result);
    };

    SystemUpdateExecutorResult executorResult;
    try {
        executorResult = executor(*preparation.command, onOutput);
    } catch (const std::exception &error) {
        executorResult.started = true;
        executorResult.detail = error.what();
    } catch (...) {
        executorResult.started = true;
        executorResult.detail = "更新执行器抛出未知异常。";
    }

    if (!executorResult.started) {
        result.state = SystemUpdateExecutionState::failed;
        result.detail = executorResult.detail.empty()
            ? "受控更新执行器未能启动。" : executorResult.detail;
    } else if (!executorResult.succeeded) {
        result.state = SystemUpdateExecutionState::failed;
        result.detail = executorResult.detail.empty()
            ? "更新执行器报告事务失败。" : executorResult.detail;
    } else {
        result.state = SystemUpdateExecutionState::succeeded;
        result.detail = executorResult.detail.empty()
            ? "更新执行器报告事务完成。" : executorResult.detail;
    }
    if (observer)
        observer(result);
    return result;
}

std::shared_ptr<SystemUpdateTaskAuthorizationProvider>
make_unavailable_system_update_authorization_provider()
{
    return std::make_shared<UnavailableAuthorizationProvider>();
}

class SystemUpdateProcessExecutor::Impl {
public:
    Impl(SystemUpdateProcessExecutor *owner,
         std::shared_ptr<SystemUpdateTaskAuthorizationProvider> provider,
         SystemUpdateExecutablePolicy policy)
        : q(owner), authorizationProvider(provider ? std::move(provider)
            : make_unavailable_system_update_authorization_provider()),
          executablePolicy(std::move(policy))
    {
        QObject::connect(&process, &QProcess::started, q, [this] {
            current.state = SystemUpdateExecutionState::running;
            current.interaction_available = true;
            current.detail = terminalSession
                ? "Omarchy 终端会话正在运行；确认键和回复仅作用于当前事务。"
                : "受控子进程正在运行；交互输入仅作用于当前事务。";
            publish();
        });
        QObject::connect(&process, &QProcess::readyReadStandardOutput, q, [this] {
            readChannel(false);
        });
        QObject::connect(&process, &QProcess::readyReadStandardError, q, [this] {
            readChannel(true);
        });
        QObject::connect(&process, &QProcess::errorOccurred, q,
                         [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart)
                return;
            current.state = SystemUpdateExecutionState::failed;
            current.interaction_available = false;
            current.detail = "子进程启动失败：" + process.errorString().toStdString();
            publish();
        });
        QObject::connect(&process,
                         qOverload<int, QProcess::ExitStatus>(&QProcess::finished), q,
                         [this](int exitCode, QProcess::ExitStatus exitStatus) {
            readChannel(false);
            readChannel(true);
            if (terminalSession)
                finishTerminalLine();
            else {
                flushPending(false);
                flushPending(true);
            }
            current.interaction_available = false;
            if (exitStatus == QProcess::CrashExit) {
                current.state = SystemUpdateExecutionState::failed;
                current.detail = "事务进程异常退出。";
            } else if (terminalSession && omarchyCancellationReported) {
                current.state = SystemUpdateExecutionState::cancelled;
                current.detail = "Omarchy 输出报告 Update cancelled；未将退出码 "
                    + std::to_string(exitCode) + " 解释为更新成功。";
            } else if (exitCode == 0) {
                current.state = SystemUpdateExecutionState::succeeded;
                current.detail = "事务进程以状态码 0 完成。";
            } else {
                current.state = SystemUpdateExecutionState::failed;
                current.detail = "事务进程以非零状态码 " + std::to_string(exitCode) + " 退出。";
            }
            publish();
        });
    }

    void setIdentity(const SystemUpdateExecutionResult &base)
    {
        current = base;
    }

    void publish()
    {
        if (observer)
            observer(current);
    }

    void appendOutput(bool standardError, const QByteArray &raw)
    {
        if (raw.isEmpty() || truncated)
            return;
        QByteArray &pending = standardError ? stderrPending : stdoutPending;
        pending.append(raw);
        if (pending.size() > kMaximumOutputBytes)
            pending = pending.right(kMaximumOutputBytes);
        detectSecretPrompt(QString::fromUtf8(pending));
        int newline = -1;
        while ((newline = pending.indexOf('\n')) >= 0) {
            QByteArray line = pending.left(newline);
            pending.remove(0, newline + 1);
            if (line.endsWith('\r'))
                line.chop(1);
            appendLine(standardError, QString::fromUtf8(line));
            if (truncated)
                return;
        }
    }

    void readChannel(bool standardError)
    {
        if (standardError) {
            appendOutput(true, process.readAllStandardError());
            return;
        }
        const QByteArray raw = process.readAllStandardOutput();
        if (terminalSession)
            appendTerminalOutput(raw);
        else
            appendOutput(false, raw);
    }

    void flushPending(bool standardError)
    {
        QByteArray &pending = standardError ? stderrPending : stdoutPending;
        if (pending.isEmpty())
            return;
        appendLine(standardError, QString::fromUtf8(pending));
        pending.clear();
    }

    void appendLine(bool standardError, const QString &raw)
    {
        const QString prefix = terminalSession && !standardError
            ? QStringLiteral("[terminal] ")
            : standardError ? QStringLiteral("[stderr] ") : QStringLiteral("[stdout] ");
        const QString redacted = redact_output(raw);
        detectSecretPrompt(redacted);
        const QByteArray safe = (prefix + redacted).toUtf8();
        if (outputBytes + safe.size() > kMaximumOutputBytes) {
            current.output.push_back("[output truncated at 128 KiB]");
            truncated = true;
            publish();
            return;
        }
        outputBytes += safe.size();
        current.output.push_back(safe.toStdString());
        publish();
    }

    void appendTerminalOutput(const QByteArray &raw)
    {
        if (raw.isEmpty() || truncated)
            return;
        const QString decoded = terminalDecoder(raw);
        for (const QChar character : decoded) {
            if (skipTerminalLf) {
                skipTerminalLf = false;
                if (character == QLatin1Char('\n'))
                    continue;
            }

            if (terminalEscapeState != TerminalEscapeState::text) {
                if (terminalEscapeState == TerminalEscapeState::escape) {
                    terminalEscapeState = character == QLatin1Char('[')
                        ? TerminalEscapeState::csi
                        : character == QLatin1Char(']')
                            ? TerminalEscapeState::osc : TerminalEscapeState::text;
                } else if (terminalEscapeState == TerminalEscapeState::csi) {
                    const ushort code = character.unicode();
                    if (code >= 0x40 && code <= 0x7e)
                        terminalEscapeState = TerminalEscapeState::text;
                } else if (terminalEscapeState == TerminalEscapeState::osc) {
                    if (character == QChar::CarriageReturn || character == QChar::LineFeed
                        || character == QChar(0x07)) {
                        terminalEscapeState = TerminalEscapeState::text;
                    } else if (character == QChar(0x1b)) {
                        terminalEscapeState = TerminalEscapeState::oscEscape;
                    }
                } else if (terminalEscapeState == TerminalEscapeState::oscEscape) {
                    terminalEscapeState = character == QLatin1Char('\\')
                        ? TerminalEscapeState::text
                        : character == QChar(0x1b) ? TerminalEscapeState::oscEscape
                                                   : TerminalEscapeState::osc;
                }
                continue;
            }

            if (character == QChar(0x1b)) {
                terminalEscapeState = TerminalEscapeState::escape;
                continue;
            }
            if (character == QLatin1Char('\r')) {
                finishTerminalLine();
                skipTerminalLf = true;
                continue;
            }
            if (character == QLatin1Char('\n')) {
                finishTerminalLine();
                continue;
            }
            const ushort code = character.unicode();
            if ((code < 0x20 && character != QLatin1Char('\t')) || code == 0x7f)
                continue;

            terminalLine.append(character);
            if (terminalLine.size() > kMaximumOutputBytes) {
                current.output.push_back("[terminal output truncated at 128 KiB]");
                truncated = true;
                terminalLine.clear();
                terminalLinePublishedCharacters = 0;
                publish();
                return;
            }
        }
        if (!terminalLine.isEmpty()) {
            detectSecretPrompt(terminalLine);
            publishTerminalPartial();
        }
    }

    void publishTerminalPartial()
    {
        const qsizetype safeLength = terminal_safe_partial_length(terminalLine);
        if (safeLength <= terminalLinePublishedCharacters)
            return;
        appendLine(false, terminalLine.mid(terminalLinePublishedCharacters,
                                           safeLength - terminalLinePublishedCharacters));
        terminalLinePublishedCharacters = safeLength;
    }

    void finishTerminalLine()
    {
        if (terminalLine.isEmpty())
            return;
        const QString redacted = redact_output(terminalLine);
        if (terminalLinePublishedCharacters < redacted.size())
            appendLine(false, redacted.mid(terminalLinePublishedCharacters));
        const QString normalized = redacted.trimmed();
        if (route == SystemUpdateRoute::omarchy_standard
            && normalized == QStringLiteral("Update cancelled")) {
            omarchyCancellationReported = true;
        }
        terminalLine.clear();
        terminalLinePublishedCharacters = 0;
    }

    void detectSecretPrompt(const QString &text)
    {
        static const QRegularExpression secretPrompt(
            QStringLiteral(R"((password|passphrase|authentication code|security token))"),
            QRegularExpression::CaseInsensitiveOption);
        if (secretPromptPending || !secretPrompt.match(text).hasMatch())
            return;
        secretPromptPending = true;
        current.interaction_available = false;
        current.detail = "输出包含可能的密码或凭证提示；普通 GUI 输入已关闭，需由系统授权服务处理。";
        publish();
    }

    SystemUpdateProcessExecutor *q;
    std::shared_ptr<SystemUpdateTaskAuthorizationProvider> authorizationProvider;
    SystemUpdateExecutablePolicy executablePolicy;
    QProcess process;
    SystemUpdateExecutionResult current;
    SystemUpdateExecutionObserver observer;
    QByteArray stdoutPending;
    QByteArray stderrPending;
    qsizetype outputBytes = 0;
    bool truncated = false;
    bool secretPromptPending = false;
    bool terminalSession = false;
    bool omarchyCancellationReported = false;
    bool skipTerminalLf = false;
    SystemUpdateRoute route = SystemUpdateRoute::unknown;
    QString terminalLine;
    qsizetype terminalLinePublishedCharacters = 0;
    QStringDecoder terminalDecoder{QStringDecoder::Utf8};
    enum class TerminalEscapeState { text, escape, csi, osc, oscEscape };
    TerminalEscapeState terminalEscapeState = TerminalEscapeState::text;
    std::set<std::string> attemptedBindings;
    std::set<std::string> consumedGrantIds;
};

SystemUpdateProcessExecutor::SystemUpdateProcessExecutor(
    std::shared_ptr<SystemUpdateTaskAuthorizationProvider> authorizationProvider,
    SystemUpdateExecutablePolicy executablePolicy, QObject *parent)
    : QObject(parent),
      m_impl(std::make_unique<Impl>(this, std::move(authorizationProvider),
                                    std::move(executablePolicy)))
{}

SystemUpdateProcessExecutor::~SystemUpdateProcessExecutor() = default;

SystemUpdateExecutionResult SystemUpdateProcessExecutor::start(
    const SystemUpdateExecutionPreparation &preparation,
    const SystemUpdateExecutionObserver &observer)
{
    auto &impl = *m_impl;
    const auto rejectWithoutReplacingCurrent = [&preparation, &observer](
        SystemUpdateExecutionState state, const std::string &detail) {
        SystemUpdateExecutionResult rejected = preparation.result;
        rejected.state = state;
        rejected.executor_available = false;
        rejected.interaction_available = false;
        rejected.detail = detail;
        if (observer)
            observer(rejected);
        return rejected;
    };

    if (impl.process.state() != QProcess::NotRunning)
        return rejectWithoutReplacingCurrent(SystemUpdateExecutionState::blocked,
                    "已有 pacman 事务进程运行；并发事务被拒绝。");
    if (preparation.result.state != SystemUpdateExecutionState::ready
        || !preparation.command) {
        return rejectWithoutReplacingCurrent(
            preparation.result.state == SystemUpdateExecutionState::stale
                ? SystemUpdateExecutionState::stale : SystemUpdateExecutionState::blocked,
            preparation.result.detail.empty()
                ? "Core 执行门控没有生成有效事务命令。"
                : preparation.result.detail);
    }

    const SystemUpdateCommand &command = *preparation.command;
    const QString contextProblem = system_update_execution_context_block_reason(
        command.route, static_cast<uint>(::geteuid()));
    if (!contextProblem.isEmpty())
        return rejectWithoutReplacingCurrent(SystemUpdateExecutionState::blocked,
                                               contextProblem.toStdString());
    const QString executableProblem = validate_executable(command, impl.executablePolicy);
    if (!executableProblem.isEmpty())
        return rejectWithoutReplacingCurrent(SystemUpdateExecutionState::blocked,
                    executableProblem.toStdString());
    const QString argumentsProblem = validate_command_arguments(command);
    if (!argumentsProblem.isEmpty())
        return rejectWithoutReplacingCurrent(SystemUpdateExecutionState::blocked,
                    argumentsProblem.toStdString());

    QString omarchyShellPath;
    if (command.route == SystemUpdateRoute::omarchy_standard) {
        const QString terminalProblem = validate_omarchy_terminal_tools(&omarchyShellPath);
        if (!terminalProblem.isEmpty())
            return rejectWithoutReplacingCurrent(SystemUpdateExecutionState::blocked,
                                                  terminalProblem.toStdString());
    }

    SystemUpdateTaskBinding binding;
    binding.run_id = preparation.result.run_id;
    binding.plan_fingerprint = preparation.result.plan_fingerprint;
    binding.preflight_id = preparation.result.preflight_id;
    binding.route = command.route;
    binding.program = command.program;
    binding.arguments = command.arguments;
    binding.requires_privilege = command.requires_privilege;
    binding.command_digest = command_digest(command).toStdString();
    const std::string bindingDigest = system_update_task_binding_digest(binding);
    if (impl.attemptedBindings.count(bindingDigest) != 0)
        return rejectWithoutReplacingCurrent(SystemUpdateExecutionState::blocked,
                    "该事务已请求过任务级授权或启动尝试；请重新扫描和预检。");

    impl.observer = observer;
    impl.setIdentity(preparation.result);
    impl.stdoutPending.clear();
    impl.stderrPending.clear();
    impl.outputBytes = 0;
    impl.truncated = false;
    impl.secretPromptPending = false;
    impl.terminalSession = command.route == SystemUpdateRoute::omarchy_standard;
    impl.omarchyCancellationReported = false;
    impl.skipTerminalLf = false;
    impl.route = command.route;
    impl.terminalLine.clear();
    impl.terminalLinePublishedCharacters = 0;
    impl.terminalDecoder.resetState();
    impl.terminalEscapeState = SystemUpdateProcessExecutor::Impl::TerminalEscapeState::text;
    impl.attemptedBindings.insert(bindingDigest);
    const auto fail = [&impl](SystemUpdateExecutionState state,
                              const std::string &detail,
                              const char *permissionState = "not_requested") {
        impl.current.state = state;
        impl.current.permission_state = permissionState;
        impl.current.executor_available = false;
        impl.current.interaction_available = false;
        impl.current.detail = detail;
        impl.publish();
        return impl.current;
    };

    impl.current.state = SystemUpdateExecutionState::starting;
    impl.current.permission_state = "requesting";
    impl.current.detail = "正在为当前事务请求一次性任务权限。";
    impl.publish();
    const SystemUpdateTaskAuthorizationGrant grant =
        impl.authorizationProvider->request(binding);
    if (grant.status != SystemUpdateTaskAuthorizationStatus::granted) {
        const bool denied = grant.status == SystemUpdateTaskAuthorizationStatus::denied;
        return fail(SystemUpdateExecutionState::blocked,
                    grant.detail.empty()
                        ? denied ? "任务权限被拒绝；未启动事务。"
                                 : "任务级系统权限服务不可用；未启动事务。"
                        : grant.detail,
                    denied ? "denied" : "unavailable");
    }

    const auto now = std::chrono::steady_clock::now();
    if (grant.grant_id.empty() || grant.binding_digest != bindingDigest
        || grant.expires_at <= now || grant.expires_at > now + kMaximumGrantLifetime
        || impl.consumedGrantIds.count(grant.grant_id) != 0) {
        return fail(SystemUpdateExecutionState::blocked,
                    "任务授权身份、有效期或单次使用校验失败；未启动事务。",
                    "denied");
    }
    if (!impl.authorizationProvider->consume(binding, grant)) {
        return fail(SystemUpdateExecutionState::blocked,
                    "任务授权已失效、已被消费、授权期间的 Broker 预检已变化，或调用者身份不匹配；未启动事务。",
                    "denied");
    }
    impl.consumedGrantIds.insert(grant.grant_id);

    impl.current.permission_state = "granted_for_task";
    impl.current.executor_available = true;
    impl.current.interaction_available = false;
    impl.current.state = SystemUpdateExecutionState::starting;
    impl.current.detail = "一次性任务权限已消费；正在启动白名单中的管理器程序。";

    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    const QProcessEnvironment systemEnvironment = QProcessEnvironment::systemEnvironment();
    const QStringList inheritedKeys{
        QStringLiteral("HOME"), QStringLiteral("USER"), QStringLiteral("LOGNAME"),
        QStringLiteral("LANG"), QStringLiteral("LC_ALL"), QStringLiteral("TERM"),
        QStringLiteral("XDG_RUNTIME_DIR"), QStringLiteral("WAYLAND_DISPLAY"),
        QStringLiteral("DBUS_SESSION_BUS_ADDRESS")};
    for (const QString &key : inheritedKeys) {
        const QString value = systemEnvironment.value(key);
        if (!value.isEmpty())
            environment.insert(key, value);
    }
    if (command.route == SystemUpdateRoute::pacman_full_system) {
        // Omarchy's pre-transaction guard hook aborts a direct pacman -Syu
        // unless this documented bypass is present; the user explicitly chose
        // the pacman full-system route in the app.
        environment.insert(QStringLiteral("OMARCHY_ALLOW_DIRECT_PACMAN"), QStringLiteral("1"));
    }
    if (impl.terminalSession) {
        environment.insert(QStringLiteral("SHELL"), omarchyShellPath);
        if (!environment.contains(QStringLiteral("TERM")))
            environment.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
        environment.insert(QStringLiteral("COLUMNS"), QStringLiteral("80"));
        environment.insert(QStringLiteral("LINES"), QStringLiteral("24"));
        environment.insert(QStringLiteral("OMARCHY_UPDATE_LOGGED"), QStringLiteral("1"));
    }
    impl.process.setProcessEnvironment(environment);
    impl.process.setWorkingDirectory(QDir::homePath());
    QString program = QString::fromStdString(command.program);
    QStringList arguments;
    if (impl.terminalSession) {
        program = QStringLiteral("/usr/bin/script");
        const QString fixedCommand = QStringLiteral("/usr/bin/stty rows 24 cols 80 || exit $?; exec %1")
            .arg(shell_quote(QString::fromStdString(command.program)));
        arguments = {QStringLiteral("--quiet"), QStringLiteral("--return"),
                     QStringLiteral("--flush"), QStringLiteral("--command"),
                     fixedCommand, QStringLiteral("/dev/null")};
    } else {
        for (const std::string &argument : command.arguments)
            arguments.push_back(QString::fromStdString(argument));
    }
    impl.process.setProgram(program);
    impl.process.setArguments(arguments);
    impl.process.setProcessChannelMode(QProcess::SeparateChannels);
#if defined(__linux__)
    const pid_t workerParentPid = ::getpid();
    impl.process.setChildProcessModifier([workerParentPid] {
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != workerParentPid)
            ::_exit(127);
    });
#endif
    impl.process.start(QIODevice::ReadWrite);
    impl.publish();
    return impl.current;
}

bool SystemUpdateProcessExecutor::sendInputLine(const QString &line)
{
    auto &impl = *m_impl;
    if (impl.process.state() != QProcess::Running || impl.secretPromptPending
        || line.toUtf8().size() > kMaximumInputBytes
        || line.contains(QChar::Null)) {
        return false;
    }
    for (const QChar character : line) {
        if (character.category() == QChar::Other_Control)
            return false;
    }
    QByteArray bytes = line.toUtf8();
    const bool terminalChoice = impl.terminalSession
        && (line == QStringLiteral("y") || line == QStringLiteral("Y")
            || line == QStringLiteral("n") || line == QStringLiteral("N"));
    if (!terminalChoice)
        bytes.append('\n');
    return impl.process.write(bytes) == bytes.size();
}

SystemUpdateCancellationDisposition SystemUpdateProcessExecutor::requestCancellation()
{
    auto &impl = *m_impl;
    if (impl.process.state() == QProcess::NotRunning)
        return SystemUpdateCancellationDisposition::not_running;
    impl.current.detail = "该完整系统事务不支持可靠取消；子进程未被终止，请等待完成。";
    impl.publish();
    return SystemUpdateCancellationDisposition::cannot_reliably_cancel;
}

bool SystemUpdateProcessExecutor::active() const
{
    return m_impl->process.state() != QProcess::NotRunning;
}

const SystemUpdateExecutionResult &SystemUpdateProcessExecutor::currentResult() const
{
    return m_impl->current;
}

} // namespace ecosystem::inventory::pacman
