#include "system_update_broker.hpp"
#include "pacman_trusted_paths.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUuid>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QProcess>
#include <QProcessEnvironment>

#include <algorithm>
#include <set>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ecosystem::inventory::pacman {
namespace {

constexpr qsizetype kMaximumJournalBytes = 1024 * 1024;
constexpr qsizetype kMaximumJournalEntries = 128;
constexpr qsizetype kMaximumInputBytes = 4096;
constexpr auto kPolkitCheck = "/usr/bin/pkcheck";
constexpr auto kPolkitActionFile =
    "/usr/share/polkit-1/actions/org.cosmos.SoftwareVersionManager.policy";

QString state_name(SystemUpdateExecutionState state)
{
    switch (state) {
    case SystemUpdateExecutionState::not_started: return QStringLiteral("not_started");
    case SystemUpdateExecutionState::ready: return QStringLiteral("ready");
    case SystemUpdateExecutionState::stale: return QStringLiteral("stale");
    case SystemUpdateExecutionState::blocked: return QStringLiteral("blocked");
    case SystemUpdateExecutionState::starting: return QStringLiteral("starting");
    case SystemUpdateExecutionState::running: return QStringLiteral("running");
    case SystemUpdateExecutionState::succeeded: return QStringLiteral("succeeded");
    case SystemUpdateExecutionState::cancelled: return QStringLiteral("cancelled");
    case SystemUpdateExecutionState::failed: return QStringLiteral("failed");
    case SystemUpdateExecutionState::outcome_unknown: return QStringLiteral("outcome_unknown");
    }
    return QStringLiteral("outcome_unknown");
}

QString preflight_status_name(PreflightCheckStatus status)
{
    switch (status) {
    case PreflightCheckStatus::passed: return QStringLiteral("passed");
    case PreflightCheckStatus::blocked: return QStringLiteral("blocked");
    case PreflightCheckStatus::unknown: return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

bool terminal(SystemUpdateExecutionState state)
{
    return state == SystemUpdateExecutionState::succeeded
        || state == SystemUpdateExecutionState::cancelled
        || state == SystemUpdateExecutionState::failed
        || state == SystemUpdateExecutionState::blocked
        || state == SystemUpdateExecutionState::stale
        || state == SystemUpdateExecutionState::outcome_unknown;
}

bool valid_identifier(const QString &value, qsizetype maximum = 128)
{
    static const QRegularExpression allowed(QStringLiteral("^[A-Za-z0-9._:-]+$"));
    return !value.isEmpty() && value.size() <= maximum && allowed.match(value).hasMatch();
}

bool valid_request(const SystemUpdateBrokerRequest &request)
{
    const QUuid requestUuid(request.request_id);
    static const QRegularExpression fingerprint(QStringLiteral("^[a-f0-9]{64}$"));
    return !requestUuid.isNull()
        && requestUuid.toString(QUuid::WithoutBraces) == request.request_id.toLower()
        && valid_identifier(request.run_id)
        && fingerprint.match(request.plan_fingerprint).hasMatch()
        && valid_identifier(request.preflight_id)
        && (request.route == QStringLiteral("pacman_full_system")
            || request.route == QStringLiteral("omarchy_standard"));
}

bool trusted_route_program(const QString &program)
{
    return trusted_root_regular_file(program, true);
}

QString digest_fields(const QStringList &fields)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const QString &field : fields) {
        const QByteArray bytes = field.toUtf8();
        hash.addData(QByteArray::number(bytes.size()));
        hash.addData(QByteArrayLiteral(":"));
        hash.addData(bytes);
        hash.addData(QByteArrayLiteral(";"));
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString transaction_key(const SystemUpdateBrokerRequest &request, uint uid)
{
    return digest_fields({QString::number(uid), request.run_id,
                          request.plan_fingerprint, request.preflight_id,
                          request.route});
}

QVariantMap result_map(const SystemUpdateExecutionResult &result,
                       const QString &requestId)
{
    QStringList output;
    output.reserve(static_cast<qsizetype>(result.output.size()));
    for (const std::string &line : result.output)
        output.push_back(QString::fromStdString(line));
    return {{QStringLiteral("requestId"), requestId},
            {QStringLiteral("state"), state_name(result.state)},
            {QStringLiteral("permissionState"),
             QString::fromStdString(result.permission_state)},
            {QStringLiteral("runId"), QString::fromStdString(result.run_id)},
            {QStringLiteral("planFingerprint"),
             QString::fromStdString(result.plan_fingerprint)},
            {QStringLiteral("preflightId"), QString::fromStdString(result.preflight_id)},
            {QStringLiteral("executorAvailable"), result.executor_available},
            {QStringLiteral("interactionAvailable"), result.interaction_available},
            {QStringLiteral("brokerPreflightStatus"),
             QString::fromStdString(result.broker_preflight_status)},
            {QStringLiteral("brokerPreflightDetail"),
             QString::fromStdString(result.broker_preflight_detail)},
            {QStringLiteral("brokerPreflightCheckedAtUtc"),
             QString::fromStdString(result.broker_preflight_checked_at_utc)},
            {QStringLiteral("brokerPreflightEvidenceDigest"),
             QString::fromStdString(result.broker_preflight_evidence_digest)},
            {QStringLiteral("brokerPreflightBlockedCount"),
             static_cast<int>(result.broker_preflight_blocked_count)},
            {QStringLiteral("brokerPreflightUnknownCount"),
             static_cast<int>(result.broker_preflight_unknown_count)},
            {QStringLiteral("output"), output},
            {QStringLiteral("detail"), QString::fromStdString(result.detail)}};
}

QStringList programs_for_route(const SystemUpdateExecutablePolicy &policy,
                               const QString &route)
{
    const SystemUpdateRoute parsed = route == QStringLiteral("pacman_full_system")
        ? SystemUpdateRoute::pacman_full_system
        : route == QStringLiteral("omarchy_standard")
            ? SystemUpdateRoute::omarchy_standard : SystemUpdateRoute::unknown;
    const auto &programs = parsed == SystemUpdateRoute::pacman_full_system
        ? policy.pacman_programs : policy.omarchy_programs;
    QStringList result;
    for (const std::string &program : programs)
        result.push_back(QString::fromStdString(program));
    return result;
}

class PolkitTaskAuthorizationProvider final
    : public SystemUpdateTaskAuthorizationProvider {
public:
    PolkitTaskAuthorizationProvider(SystemUpdateBrokerPeer peer,
                                    SystemUpdateBrokerRequest request)
        : m_peer(std::move(peer)), m_request(std::move(request))
    {}

    SystemUpdateTaskAuthorizationGrant request(
        const SystemUpdateTaskBinding &binding) override
    {
        static const QRegularExpression busNamePattern(
            QStringLiteral("^:[A-Za-z0-9_.-]{1,63}$"));
        if (!busNamePattern.match(m_peer.bus_name).hasMatch())
            return unavailable(QStringLiteral("D-Bus 调用者身份不可验证。"));

        const QFileInfo executable(QStringLiteral("/usr/bin/pkcheck"));
        const QFileInfo canonical(executable.canonicalFilePath());
        const auto permissions = canonical.permissions();
        if (!executable.isAbsolute() || executable.canonicalFilePath() != executable.filePath()
            || !canonical.isFile() || !canonical.isExecutable()
            || canonical.ownerId() != 0
            || permissions.testFlag(QFileDevice::WriteGroup)
            || permissions.testFlag(QFileDevice::WriteOther)) {
            return unavailable(QStringLiteral("系统 pkcheck 路径不是可信 root-owned 可执行文件。"));
        }

        QProcess check;
        QProcessEnvironment environment;
        environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
        environment.insert(QStringLiteral("HOME"), QStringLiteral("/root"));
        environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
        check.setProcessEnvironment(environment);
        check.setProgram(QStringLiteral("/usr/bin/pkcheck"));
        // pkcheck 128 rejects the long --details spelling with exit 126
        // ("Unexpected argument"); the documented short -d form works.
        check.setArguments({QStringLiteral("--action-id"),
                            QString::fromLatin1(kSystemUpdatePolkitAction),
                            QStringLiteral("--system-bus-name"), m_peer.bus_name,
                            QStringLiteral("-d"), QStringLiteral("route"),
                            m_request.route,
                            QStringLiteral("-d"), QStringLiteral("request-id"),
                            m_request.request_id,
                            QStringLiteral("--allow-user-interaction")});
        check.setProcessChannelMode(QProcess::SeparateChannels);
        check.start(QIODevice::ReadOnly);
        if (!check.waitForStarted(5000))
            return unavailable(QStringLiteral("无法启动固定 Polkit 检查器：%1")
                                   .arg(check.errorString()));
        if (!check.waitForFinished(300000)) {
            check.terminate();
            if (!check.waitForFinished(1000))
                check.kill();
            return unavailable(QStringLiteral("本次 Polkit 授权等待超时；未启动事务。"));
        }
        if (check.exitStatus() != QProcess::NormalExit)
            return unavailable(QStringLiteral("Polkit 检查器异常退出；未启动事务。"));
        if (check.exitCode() == 1)
            return {SystemUpdateTaskAuthorizationStatus::denied, {}, {}, {},
                    "系统管理员未批准本次完整系统事务；未启动更新。"};
        if (check.exitCode() != 0)
            return unavailable(QStringLiteral("Polkit 检查失败（退出码 %1）；未启动事务。")
                                    .arg(check.exitCode()));

        const auto now = std::chrono::steady_clock::now();
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        SystemUpdateTaskAuthorizationGrant grant;
        grant.status = SystemUpdateTaskAuthorizationStatus::granted;
        grant.grant_id = id.toStdString();
        grant.binding_digest = system_update_task_binding_digest(binding);
        grant.expires_at = now + std::chrono::seconds(30);
        grant.detail = "Polkit 为当前 D-Bus 调用者批准了一次完整系统事务。";
        return grant;
    }

    bool consume(const SystemUpdateTaskBinding &binding,
                 const SystemUpdateTaskAuthorizationGrant &grant) override
    {
        if (grant.status != SystemUpdateTaskAuthorizationStatus::granted
            || grant.grant_id.empty()
            || grant.binding_digest != system_update_task_binding_digest(binding)
            || grant.expires_at <= std::chrono::steady_clock::now()) {
            return false;
        }
        return m_consumed.insert(grant.grant_id).second;
    }

private:
    static SystemUpdateTaskAuthorizationGrant unavailable(const QString &detail)
    {
        return {SystemUpdateTaskAuthorizationStatus::unavailable, {}, {}, {},
                detail.toStdString()};
    }

    SystemUpdateBrokerPeer m_peer;
    SystemUpdateBrokerRequest m_request;
    std::set<std::string> m_consumed;
};

class PeerBoundAuthorizationProvider final
    : public SystemUpdateTaskAuthorizationProvider {
public:
    PeerBoundAuthorizationProvider(
        QDBusConnection bus, SystemUpdateBrokerPeer peer,
        SystemUpdateBrokerRequest request,
        SystemUpdateBrokerPreflightVerifier verifier,
        std::shared_ptr<SystemUpdateTaskAuthorizationProvider> delegate)
        : m_bus(std::move(bus)), m_peer(std::move(peer)),
          m_request(std::move(request)), m_verifier(std::move(verifier)),
          m_delegate(std::move(delegate))
    {}

    SystemUpdateTaskAuthorizationGrant request(
        const SystemUpdateTaskBinding &binding) override
    {
        return m_delegate->request(binding);
    }

    bool consume(const SystemUpdateTaskBinding &binding,
                 const SystemUpdateTaskAuthorizationGrant &grant) override
    {
        const SystemUpdateBrokerPreflight refreshed = m_verifier
            ? m_verifier(m_request)
            : SystemUpdateBrokerPreflight{PreflightCheckStatus::unknown,
                  QStringLiteral("授权期间无法重新核对事务预检。")};
        if (refreshed.status != PreflightCheckStatus::passed)
            return false;
        QDBusConnectionInterface *interface = m_bus.interface();
        if (!interface)
            return false;
        const QDBusReply<uint> uid = interface->serviceUid(m_peer.bus_name);
        const QDBusReply<uint> pid = interface->servicePid(m_peer.bus_name);
        if (!uid.isValid() || !pid.isValid() || uid.value() != m_peer.uid
            || pid.value() != m_peer.pid)
            return false;
        return m_delegate->consume(binding, grant);
    }

private:
    QDBusConnection m_bus;
    SystemUpdateBrokerPeer m_peer;
    SystemUpdateBrokerRequest m_request;
    SystemUpdateBrokerPreflightVerifier m_verifier;
    std::shared_ptr<SystemUpdateTaskAuthorizationProvider> m_delegate;
};

bool secure_directory(const QString &path, uint expectedOwner, QString *error)
{
    QFileInfo info(path);
    if (!info.exists()) {
        const QFileInfo parent(QFileInfo(path).absolutePath());
        if (!parent.isDir() || parent.isSymLink() || parent.ownerId() != expectedOwner
            || parent.permissions().testFlag(QFileDevice::WriteGroup)
            || parent.permissions().testFlag(QFileDevice::WriteOther)
            || !QDir().mkdir(path)) {
            if (error)
                *error = QStringLiteral("无法在可信父目录中创建 Broker 状态目录。");
            return false;
        }
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner);
        info.setFile(path);
    }
    const QFileDevice::Permissions permissions = info.permissions();
    if (!info.isDir() || info.isSymLink() || info.ownerId() != expectedOwner
        || permissions.testFlag(QFileDevice::WriteGroup)
        || permissions.testFlag(QFileDevice::WriteOther)
        || !permissions.testFlag(QFileDevice::ReadOwner)
        || !permissions.testFlag(QFileDevice::WriteOwner)
        || !permissions.testFlag(QFileDevice::ExeOwner)) {
        if (error)
            *error = QStringLiteral("Broker 状态目录所有者或权限不安全；拒绝打开。");
        return false;
    }
    return true;
}

} // namespace

SystemUpdateBrokerReadiness inspect_system_update_broker_readiness(
    const QString &route, const SystemUpdateExecutablePolicy &policy,
    bool authorizationProviderConfigured, uint brokerUid)
{
    SystemUpdateBrokerReadiness readiness;
    if (brokerUid != 0) {
        readiness.task_authorization_detail =
            QStringLiteral("系统 Broker 未以 root 身份运行；任务授权能力不可用。");
        readiness.privileged_executor_detail =
            QStringLiteral("系统 Broker 未以 root 身份运行；特权执行边界不可用。");
        return readiness;
    }

    const QStringList programs = programs_for_route(policy, route);
    const bool routeSupported = route == QStringLiteral("pacman_full_system")
        || route == QStringLiteral("omarchy_standard");
    bool routeProgramTrusted = routeSupported && !programs.isEmpty();
    for (const QString &program : programs)
        routeProgramTrusted = routeProgramTrusted && trusted_route_program(program);
    const SystemUpdateRoute parsedRoute = route == QStringLiteral("omarchy_standard")
        ? SystemUpdateRoute::omarchy_standard
        : route == QStringLiteral("pacman_full_system")
            ? SystemUpdateRoute::pacman_full_system : SystemUpdateRoute::unknown;
    const QString contextProblem = system_update_execution_context_block_reason(
        parsedRoute, brokerUid);
    if (!contextProblem.isEmpty())
        routeProgramTrusted = false;
    readiness.privileged_executor_available = routeProgramTrusted;
    readiness.privileged_executor_detail = !contextProblem.isEmpty()
        ? contextProblem
        : routeProgramTrusted
            ? QStringLiteral("Broker 以 root 运行，且所请求路由的固定程序由 root 拥有并位于不可替换路径。")
            : QStringLiteral("Broker 路由不受支持，或固定事务程序/其父目录无法验证为 root-owned；拒绝执行。");

    QFile policyFile(QString::fromLatin1(kPolkitActionFile));
    const bool actionPolicyTrusted = trusted_root_regular_file(
        QString::fromLatin1(kPolkitActionFile), false)
        && policyFile.open(QIODevice::ReadOnly)
        && policyFile.size() <= 64 * 1024;
    const QByteArray policyContents = actionPolicyTrusted ? policyFile.readAll() : QByteArray{};
    const bool actionConfigured = policyContents.contains(kSystemUpdatePolkitAction)
        && policyContents.contains("<allow_active>auth_admin</allow_active>");
    readiness.task_authorization_available = authorizationProviderConfigured
        && trusted_root_regular_file(QString::fromLatin1(kPolkitCheck), true)
        && actionConfigured;
    readiness.task_authorization_detail = readiness.task_authorization_available
        ? QStringLiteral("固定 root-owned pkcheck 与本事务 Polkit action 可用；尚未请求本次事务授权。")
        : QStringLiteral("固定 pkcheck、任务级 Polkit action 或授权 provider 不可验证；未请求授权。");
    return readiness;
}

class SystemUpdateBrokerService::Journal {
public:
    explicit Journal(QString directory) : m_directory(std::move(directory)) {}

    bool initialize(QString *error)
    {
        if (!secure_directory(m_directory, static_cast<uint>(::geteuid()), error))
            return false;
        m_path = QDir(m_directory).filePath(QStringLiteral("transactions.json"));
        QFileInfo info(m_path);
        if (info.exists()) {
            const auto permissions = info.permissions();
            if (!info.isFile() || info.isSymLink()
                || info.ownerId() != static_cast<uint>(::geteuid())
                || permissions.testFlag(QFileDevice::WriteGroup)
                || permissions.testFlag(QFileDevice::WriteOther)) {
                if (error)
                    *error = QStringLiteral("Broker 事务日志不是可信普通文件或权限过宽。");
                return false;
            }
            QFile file(m_path);
            if (!file.open(QIODevice::ReadOnly) || file.size() > kMaximumJournalBytes) {
                if (error)
                    *error = QStringLiteral("Broker 事务日志不可读或超过长度上限。");
                return false;
            }
            const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
            if (!document.isArray()) {
                if (error)
                    *error = QStringLiteral("Broker 事务日志格式无效；保持 fail-closed。");
                return false;
            }
            m_entries = document.array();
        }
        if (m_entries.size() > kMaximumJournalEntries) {
            if (error)
                *error = QStringLiteral("Broker 事务日志达到容量上限；拒绝新事务。");
            return false;
        }
        bool recovered = false;
        for (qsizetype i = 0; i < m_entries.size(); ++i) {
            QJsonObject entry = m_entries.at(i).toObject();
            const QString status = entry.value(QStringLiteral("state")).toString();
            if (status == QStringLiteral("authorization_pending")
                || status == QStringLiteral("starting")
                || status == QStringLiteral("running")) {
                entry.insert(QStringLiteral("state"), QStringLiteral("outcome_unknown"));
                entry.insert(QStringLiteral("detail"), QStringLiteral(
                    "Broker 重启时事务仍处于活动状态；结果未知，自动重放已禁止。"));
                entry.insert(QStringLiteral("updatedAtUtc"),
                             QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
                m_entries.replace(i, entry);
                recovered = true;
            }
        }
        if (recovered && !save(error))
            return false;
        return true;
    }

    bool hasUnresolved() const
    {
        for (const QJsonValue &value : m_entries) {
            const QString state = value.toObject().value(QStringLiteral("state")).toString();
            if (state == QStringLiteral("authorization_pending")
                || state == QStringLiteral("starting")
                || state == QStringLiteral("running")
                || state == QStringLiteral("failed")
                || state == QStringLiteral("outcome_unknown")) {
                return true;
            }
        }
        return false;
    }

    QString reserve(const SystemUpdateBrokerRequest &request,
                    const SystemUpdateBrokerPeer &peer,
                    const SystemUpdateBrokerPreflight &preflight, QString *error)
    {
        const QString key = transaction_key(request, peer.uid);
        for (const QJsonValue &value : m_entries) {
            const QJsonObject entry = value.toObject();
            if (entry.value(QStringLiteral("requestId")).toString() == request.request_id
                || entry.value(QStringLiteral("transactionKey")).toString() == key)
                return QStringLiteral("replay");
        }
        if (hasUnresolved())
            return QStringLiteral("unresolved");
        if (m_entries.size() >= kMaximumJournalEntries)
            return QStringLiteral("full");

        QJsonObject entry{
            {QStringLiteral("requestId"), request.request_id},
            {QStringLiteral("transactionKey"), key},
            {QStringLiteral("runId"), request.run_id},
            {QStringLiteral("planFingerprint"), request.plan_fingerprint},
            {QStringLiteral("preflightId"), request.preflight_id},
            {QStringLiteral("route"), request.route},
            {QStringLiteral("uid"), static_cast<int>(peer.uid)},
            {QStringLiteral("pid"), static_cast<int>(peer.pid)},
            {QStringLiteral("state"), QStringLiteral("authorization_pending")},
            {QStringLiteral("permissionState"), QStringLiteral("requesting")},
            {QStringLiteral("brokerPreflightStatus"), preflight_status_name(preflight.status)},
            {QStringLiteral("brokerPreflightDetail"), preflight.detail},
            {QStringLiteral("detail"), QStringLiteral("正在等待本次任务的系统授权。")},
            {QStringLiteral("brokerPreflightCheckedAtUtc"), preflight.checked_at_utc},
            {QStringLiteral("brokerPreflightEvidenceDigest"), preflight.evidence_digest},
            {QStringLiteral("brokerPreflightBlockedCount"),
             static_cast<int>(preflight.blocked_count)},
            {QStringLiteral("brokerPreflightUnknownCount"),
             static_cast<int>(preflight.unknown_count)},
            {QStringLiteral("output"), QJsonArray{}},
            {QStringLiteral("createdAtUtc"),
             QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
            {QStringLiteral("updatedAtUtc"),
             QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
        m_entries.push_back(entry);
        if (!save(error)) {
            m_entries.removeLast();
            return QStringLiteral("error");
        }
        return key;
    }

    bool update(const QString &key, const QVariantMap &result, QString *error)
    {
        for (qsizetype i = 0; i < m_entries.size(); ++i) {
            QJsonObject entry = m_entries.at(i).toObject();
            if (entry.value(QStringLiteral("transactionKey")).toString() != key)
                continue;
            entry.insert(QStringLiteral("state"), result.value(QStringLiteral("state")).toString());
            entry.insert(QStringLiteral("permissionState"),
                         result.value(QStringLiteral("permissionState")).toString());
            entry.insert(QStringLiteral("detail"), result.value(QStringLiteral("detail")).toString());
            entry.insert(QStringLiteral("output"), QJsonArray::fromStringList(
                result.value(QStringLiteral("output")).toStringList()));
            entry.insert(QStringLiteral("updatedAtUtc"),
                         QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
            const QJsonValue previous = m_entries.at(i);
            m_entries.replace(i, entry);
            if (save(error))
                return true;
            m_entries.replace(i, previous);
            return false;
        }
        if (error)
            *error = QStringLiteral("事务日志中不存在当前事务身份。");
        return false;
    }

    bool acknowledgeFailed(const QString &requestId, uint uid, QString *error)
    {
        for (qsizetype i = 0; i < m_entries.size(); ++i) {
            QJsonObject entry = m_entries.at(i).toObject();
            if (entry.value(QStringLiteral("requestId")).toString() != requestId
                || static_cast<uint>(entry.value(QStringLiteral("uid")).toInt(-1)) != uid)
                continue;
            if (entry.value(QStringLiteral("state")).toString() != QStringLiteral("failed")) {
                if (error)
                    *error = QStringLiteral("只有已确认失败的 Broker 事务可以由用户核实后解除阻断。");
                return false;
            }
            entry.insert(QStringLiteral("state"), QStringLiteral("failed_acknowledged"));
            entry.insert(QStringLiteral("detail"),
                         QStringLiteral("用户已核实失败事务并允许后续新事务。"));
            entry.insert(QStringLiteral("updatedAtUtc"),
                         QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
            const QJsonValue previous = m_entries.at(i);
            m_entries.replace(i, entry);
            if (save(error))
                return true;
            m_entries.replace(i, previous);
            return false;
        }
        if (error)
            *error = QStringLiteral("事务日志中不存在当前用户的该事务记录。");
        return false;
    }

    QVariantMap status(const QString &requestId, uint uid) const
    {
        for (const QJsonValue &value : m_entries) {
            const QJsonObject entry = value.toObject();
            if (entry.value(QStringLiteral("requestId")).toString() != requestId
                || static_cast<uint>(entry.value(QStringLiteral("uid")).toInt(-1)) != uid)
                continue;
            return {{QStringLiteral("requestId"), requestId},
                    {QStringLiteral("state"), entry.value(QStringLiteral("state")).toString()},
                    {QStringLiteral("permissionState"),
                     entry.value(QStringLiteral("permissionState")).toString()},
                    {QStringLiteral("runId"), entry.value(QStringLiteral("runId")).toString()},
                    {QStringLiteral("planFingerprint"),
                     entry.value(QStringLiteral("planFingerprint")).toString()},
                    {QStringLiteral("preflightId"),
                     entry.value(QStringLiteral("preflightId")).toString()},
                    {QStringLiteral("brokerPreflightStatus"),
                     entry.value(QStringLiteral("brokerPreflightStatus")).toString()},
                    {QStringLiteral("brokerPreflightDetail"),
                     entry.value(QStringLiteral("brokerPreflightDetail")).toString()},
                    {QStringLiteral("brokerPreflightCheckedAtUtc"),
                     entry.value(QStringLiteral("brokerPreflightCheckedAtUtc")).toString()},
                    {QStringLiteral("brokerPreflightEvidenceDigest"),
                     entry.value(QStringLiteral("brokerPreflightEvidenceDigest")).toString()},
                    {QStringLiteral("brokerPreflightBlockedCount"),
                     entry.value(QStringLiteral("brokerPreflightBlockedCount")).toInt()},
                    {QStringLiteral("brokerPreflightUnknownCount"),
                     entry.value(QStringLiteral("brokerPreflightUnknownCount")).toInt()},
                    {QStringLiteral("route"), entry.value(QStringLiteral("route")).toString()},
                    {QStringLiteral("brokerPreflightCheckedAtUtc"),
                     entry.value(QStringLiteral("brokerPreflightCheckedAtUtc")).toString()},
                    {QStringLiteral("brokerPreflightEvidenceDigest"),
                     entry.value(QStringLiteral("brokerPreflightEvidenceDigest")).toString()},
                    {QStringLiteral("brokerPreflightBlockedCount"),
                     entry.value(QStringLiteral("brokerPreflightBlockedCount")).toInt()},
                    {QStringLiteral("brokerPreflightUnknownCount"),
                     entry.value(QStringLiteral("brokerPreflightUnknownCount")).toInt()},
                    {QStringLiteral("detail"), entry.value(QStringLiteral("detail")).toString()},
                    {QStringLiteral("output"), [&entry] {
                         QStringList output;
                         for (const QJsonValue &line :
                              entry.value(QStringLiteral("output")).toArray())
                             output.push_back(line.toString());
                         return output;
                     }()}};
        }
        return {};
    }

private:
    bool save(QString *error)
    {
        QSaveFile file(m_path);
        if (!file.open(QIODevice::WriteOnly)) {
            if (error)
                *error = QStringLiteral("无法写入 Broker 事务日志：%1").arg(file.errorString());
            return false;
        }
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        const QByteArray bytes = QJsonDocument(m_entries).toJson(QJsonDocument::Compact);
        if (bytes.size() > kMaximumJournalBytes || file.write(bytes) != bytes.size()
            || !file.commit()) {
            if (error)
                *error = QStringLiteral("Broker 事务日志未能原子写入或超过容量上限。");
            return false;
        }
        return true;
    }

    QString m_directory;
    QString m_path;
    QJsonArray m_entries;
};

SystemUpdateBrokerService::SystemUpdateBrokerService(
    QDBusConnection bus, QString stateDirectory,
    SystemUpdateBrokerPreflightVerifier preflightVerifier,
    SystemUpdateBrokerAuthorizationFactory authorizationFactory,
    SystemUpdateExecutablePolicy executablePolicy, QObject *parent)
    : QObject(parent), m_bus(std::move(bus)), m_stateDirectory(std::move(stateDirectory)),
      m_preflightVerifier(std::move(preflightVerifier)),
      m_authorizationFactory(std::move(authorizationFactory)),
      m_executablePolicy(std::move(executablePolicy)),
      m_journal(std::make_unique<Journal>(m_stateDirectory))
{}

SystemUpdateBrokerService::~SystemUpdateBrokerService()
{
    if (m_transactionLockFd >= 0) {
        ::flock(m_transactionLockFd, LOCK_UN);
        ::close(m_transactionLockFd);
    }
}

bool SystemUpdateBrokerService::registerOnBus(QString *error)
{
    if (!m_journal->initialize(error))
        return false;
    if (!m_bus.isConnected()) {
        if (error)
            *error = QStringLiteral("系统 D-Bus 连接不可用。");
        return false;
    }
    if (!m_bus.registerObject(QString::fromLatin1(kSystemUpdateBrokerObjectPath), this,
                              QDBusConnection::ExportAllSlots)) {
        if (error)
            *error = m_bus.lastError().message();
        return false;
    }
    if (!m_bus.registerService(QString::fromLatin1(kSystemUpdateBrokerBusName))) {
        m_bus.unregisterObject(QString::fromLatin1(kSystemUpdateBrokerObjectPath));
        if (error)
            *error = m_bus.lastError().message();
        return false;
    }
    return true;
}

std::optional<SystemUpdateBrokerPeer> SystemUpdateBrokerService::callerPeer() const
{
    if (!calledFromDBus())
        return std::nullopt;
    const QString busName = message().service();
    if (!busName.startsWith(QLatin1Char(':')))
        return std::nullopt;
    QDBusConnectionInterface *interface = m_bus.interface();
    if (!interface)
        return std::nullopt;
    const QDBusReply<uint> uid = interface->serviceUid(busName);
    const QDBusReply<uint> pid = interface->servicePid(busName);
    if (!uid.isValid() || !pid.isValid() || pid.value() == 0)
        return std::nullopt;
    return SystemUpdateBrokerPeer{busName, uid.value(), pid.value()};
}

QVariantMap SystemUpdateBrokerService::failure(const QString &state,
                                                const QString &detail,
                                                const QString &permission) const
{
    return {{QStringLiteral("state"), state},
            {QStringLiteral("permissionState"), permission},
            {QStringLiteral("executorAvailable"), false},
            {QStringLiteral("interactionAvailable"), false},
            {QStringLiteral("detail"), detail}};
}

QVariantMap SystemUpdateBrokerService::StartSystemUpdate(
    const QString &requestId, const QString &runId, const QString &planFingerprint,
    const QString &preflightId, const QString &route)
{
    const auto peer = callerPeer();
    if (!peer || peer->uid == 0)
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("Broker 无法验证普通用户 D-Bus 身份；未启动事务。"),
                       QStringLiteral("denied"));

    SystemUpdateBrokerRequest request{
        requestId, runId, planFingerprint, preflightId, route};
    request.caller_uid = peer->uid;
    if (!valid_request(request))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("事务标识无效，或请求了未支持的更新路由。"),
                       QStringLiteral("denied"));

    const SystemUpdateRoute requestedRoute = route == QStringLiteral("pacman_full_system")
        ? SystemUpdateRoute::pacman_full_system : SystemUpdateRoute::omarchy_standard;
    const QString contextProblem = system_update_execution_context_block_reason(
        requestedRoute, static_cast<uint>(::geteuid()));
    if (!contextProblem.isEmpty()) {
        QVariantMap response = failure(QStringLiteral("blocked"), contextProblem,
                                      QStringLiteral("not_requested"));
        response.insert(QStringLiteral("runId"), runId);
        response.insert(QStringLiteral("planFingerprint"), planFingerprint);
        response.insert(QStringLiteral("preflightId"), preflightId);
        response.insert(QStringLiteral("brokerPreflightStatus"),
                        QStringLiteral("not_checked"));
        response.insert(QStringLiteral("brokerPreflightDetail"), contextProblem);
        return response;
    }

    if (!m_activeRequestId.isEmpty() || (m_executor && m_executor->active()))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("系统 Broker 已持有事务；拒绝并发请求。"),
                       QStringLiteral("denied"));
    if (m_journal->hasUnresolved())
        return failure(QStringLiteral("outcome_unknown"),
                       QStringLiteral("上一次系统事务状态未核实；禁止自动重放或启动新事务。"),
                       QStringLiteral("denied"));

    const SystemUpdateBrokerPreflight checked = m_preflightVerifier
        ? m_preflightVerifier(request)
        : SystemUpdateBrokerPreflight{PreflightCheckStatus::unknown,
              QStringLiteral("系统 Broker 没有独立预检验证器。")};
    if (checked.status != PreflightCheckStatus::passed) {
        const QString state = checked.status == PreflightCheckStatus::blocked
            ? QStringLiteral("blocked") : QStringLiteral("unknown");
        QVariantMap response = failure(state, checked.detail.isEmpty()
            ? QStringLiteral("系统 Broker 的独立预检未通过；未请求授权。")
            : checked.detail, QStringLiteral("not_requested"));
        response.insert(QStringLiteral("runId"), runId);
        response.insert(QStringLiteral("planFingerprint"), planFingerprint);
        response.insert(QStringLiteral("preflightId"), preflightId);
        response.insert(QStringLiteral("brokerPreflightStatus"), preflight_status_name(checked.status));
        response.insert(QStringLiteral("brokerPreflightDetail"), checked.detail);
        response.insert(QStringLiteral("brokerPreflightCheckedAtUtc"),
                        checked.checked_at_utc);
        response.insert(QStringLiteral("brokerPreflightEvidenceDigest"),
                        checked.evidence_digest);
        response.insert(QStringLiteral("brokerPreflightBlockedCount"),
                        static_cast<int>(checked.blocked_count));
        response.insert(QStringLiteral("brokerPreflightUnknownCount"),
                        static_cast<int>(checked.unknown_count));
        return response;
    }

    const QStringList programs = programs_for_route(m_executablePolicy, route);
    if (programs.isEmpty())
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("Broker 没有此路由的固定程序白名单。"));

    const QString lockPath = QDir(m_stateDirectory).filePath(
        QStringLiteral("transaction.lock"));
    const QByteArray nativeLockPath = QFile::encodeName(lockPath);
    const int lockFd = ::open(nativeLockPath.constData(),
                              O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lockFd < 0)
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("无法打开 Broker 系统事务互斥锁。"));
    struct stat lockInfo {};
    if (::fstat(lockFd, &lockInfo) != 0 || !S_ISREG(lockInfo.st_mode)
        || lockInfo.st_uid != static_cast<uid_t>(::geteuid())
        || (lockInfo.st_mode & 0077) != 0
        || ::flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        ::close(lockFd);
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("Broker 系统事务锁不安全或已被其他实例持有。"));
    }
    m_transactionLockFd = lockFd;

    QString journalError;
    const QString key = m_journal->reserve(request, *peer, checked, &journalError);
    if (key == QStringLiteral("replay") || key == QStringLiteral("unresolved")
        || key == QStringLiteral("full") || key == QStringLiteral("error")) {
        ::flock(m_transactionLockFd, LOCK_UN);
        ::close(m_transactionLockFd);
        m_transactionLockFd = -1;
        const QString detail = key == QStringLiteral("replay")
            ? QStringLiteral("该事务身份已被消费；拒绝重放请求。")
            : key == QStringLiteral("unresolved")
                ? QStringLiteral("事务日志存在未解决任务；拒绝并发或重放。")
                : key == QStringLiteral("full")
                    ? QStringLiteral("事务日志达到容量上限；需人工审查后才能继续。")
                    : journalError;
        return failure(QStringLiteral("blocked"), detail, QStringLiteral("denied"));
    }

    const SystemUpdateRoute parsedRoute = route == QStringLiteral("pacman_full_system")
        ? SystemUpdateRoute::pacman_full_system : SystemUpdateRoute::omarchy_standard;
    SystemUpdateCommand command;
    command.route = parsedRoute;
    command.program = programs.front().toStdString();
    command.requires_privilege = true;
    if (parsedRoute == SystemUpdateRoute::pacman_full_system)
        command.arguments = {"-Syu"};

    SystemUpdateExecutionPreparation preparation;
    preparation.result.state = SystemUpdateExecutionState::ready;
    preparation.result.run_id = runId.toStdString();
    preparation.result.plan_fingerprint = planFingerprint.toStdString();
    preparation.result.preflight_id = preflightId.toStdString();
    preparation.result.detail = "Broker 独立预检通过；正在申请本次事务的 Polkit 授权。";
    preparation.result.broker_preflight_status =
        preflight_status_name(checked.status).toStdString();
    preparation.result.broker_preflight_detail = checked.detail.toStdString();
    preparation.result.broker_preflight_checked_at_utc = checked.checked_at_utc.toStdString();
    preparation.result.broker_preflight_evidence_digest = checked.evidence_digest.toStdString();
    preparation.result.broker_preflight_blocked_count = checked.blocked_count;
    preparation.result.broker_preflight_unknown_count = checked.unknown_count;
    preparation.command = command;

    const auto authorizationProvider = m_authorizationFactory
        ? m_authorizationFactory(*peer, request) : nullptr;
    if (!authorizationProvider) {
        m_journal->update(key, failure(QStringLiteral("blocked"),
            QStringLiteral("系统授权 provider 不可用；未启动事务。"),
            QStringLiteral("unavailable")), &journalError);
        ::flock(m_transactionLockFd, LOCK_UN);
        ::close(m_transactionLockFd);
        m_transactionLockFd = -1;
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("系统授权 provider 不可用；未启动事务。"),
                       QStringLiteral("unavailable"));
    }
    const auto authorization = std::make_shared<PeerBoundAuthorizationProvider>(
        m_bus, *peer, request, m_preflightVerifier, authorizationProvider);

    m_activeRequestId = requestId;
    m_activeTransactionKey = key;
    m_activeBusName = peer->bus_name;
    m_activeUid = peer->uid;
    m_activePid = peer->pid;
    m_activeResult = preparation.result;
    m_executor = std::make_unique<SystemUpdateProcessExecutor>(authorization,
                                                               m_executablePolicy);
    const SystemUpdateExecutionResult result = m_executor->start(
        preparation, [this](const SystemUpdateExecutionResult &event) { publish(event); });
    if (terminal(result.state) && !m_activeRequestId.isEmpty())
        publish(result);
    QVariantMap response = result_map(result, requestId);
    response.insert(QStringLiteral("brokerPreflightCheckedAtUtc"), checked.checked_at_utc);
    response.insert(QStringLiteral("brokerPreflightEvidenceDigest"), checked.evidence_digest);
    response.insert(QStringLiteral("brokerPreflightBlockedCount"),
                    static_cast<int>(checked.blocked_count));
    response.insert(QStringLiteral("brokerPreflightUnknownCount"),
                    static_cast<int>(checked.unknown_count));
    return response;
}

QVariantMap SystemUpdateBrokerService::GetExecutionReadiness(const QString &route)
{
    const auto peer = callerPeer();
    if (!peer || peer->uid == 0)
        return {{QStringLiteral("available"), false},
                {QStringLiteral("detail"),
                 QStringLiteral("Broker 无法验证普通用户 D-Bus 身份。")}};

    const SystemUpdateBrokerReadiness readiness = inspect_system_update_broker_readiness(
        route, m_executablePolicy, static_cast<bool>(m_authorizationFactory),
        static_cast<uint>(::geteuid()));
    return {{QStringLiteral("available"), readiness.task_authorization_available
                && readiness.privileged_executor_available},
            {QStringLiteral("route"), route},
            {QStringLiteral("taskAuthorizationAvailable"),
             readiness.task_authorization_available},
            {QStringLiteral("taskAuthorizationDetail"),
             readiness.task_authorization_detail},
            {QStringLiteral("privilegedExecutorAvailable"),
             readiness.privileged_executor_available},
            {QStringLiteral("privilegedExecutorDetail"),
             readiness.privileged_executor_detail}};
}

QVariantMap SystemUpdateBrokerService::SendInput(const QString &requestId,
                                                  const QString &line)
{
    const auto peer = callerPeer();
    if (!peer || !requestBelongsToCaller(requestId, *peer))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("交互输入的调用者或事务身份不匹配。"),
                       QStringLiteral("denied"));
    if (line.toUtf8().size() > kMaximumInputBytes || line.contains(QChar::Null)
        || line.contains(QLatin1Char('\n')) || line.contains(QLatin1Char('\r')))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("输入超出长度上限或包含换行；未传递。"),
                       QStringLiteral("denied"));
    if (!m_executor || !m_executor->sendInputLine(line))
        return failure(QStringLiteral("running"),
                       QStringLiteral("当前事务不接受此输入；事务仍由 Broker 管理。"));
    return {{QStringLiteral("state"), QStringLiteral("running")},
            {QStringLiteral("detail"), QStringLiteral("输入已传递给当前事务。")}};
}

QVariantMap SystemUpdateBrokerService::RequestCancellation(const QString &requestId)
{
    const auto peer = callerPeer();
    if (!peer || !requestBelongsToCaller(requestId, *peer))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("取消请求的调用者或事务身份不匹配。"),
                       QStringLiteral("denied"));
    if (!m_executor)
        return failure(QStringLiteral("not_started"),
                       QStringLiteral("当前事务没有运行中的执行器。"));
    m_executor->requestCancellation();
    return result_map(m_executor->currentResult(), requestId);
}

QVariantMap SystemUpdateBrokerService::GetTaskStatus(const QString &requestId)
{
    const auto peer = callerPeer();
    if (!peer || !valid_identifier(requestId, 64))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("任务状态查询的调用者或事务标识无效。"),
                       QStringLiteral("denied"));
    if (m_activeRequestId == requestId && m_activeUid == peer->uid)
        return result_map(m_activeResult, requestId);
    const QVariantMap stored = m_journal->status(requestId, peer->uid);
    return stored.isEmpty()
        ? failure(QStringLiteral("not_started"), QStringLiteral("未找到当前用户的该事务记录。"))
        : stored;
}

QVariantMap SystemUpdateBrokerService::AcknowledgeFailedTransaction(const QString &requestId)
{
    const auto peer = callerPeer();
    if (!peer || !valid_identifier(requestId, 64))
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("失败事务核实的调用者或事务标识无效。"),
                       QStringLiteral("denied"));
    if (m_activeRequestId == requestId)
        return failure(QStringLiteral("blocked"),
                       QStringLiteral("当前事务仍在 Broker 中活动；不能核实为已结束。"),
                       QStringLiteral("denied"));
    QString error;
    if (!m_journal->acknowledgeFailed(requestId, peer->uid, &error))
        return failure(QStringLiteral("blocked"), error, QStringLiteral("denied"));
    return {{QStringLiteral("state"), QStringLiteral("failed_acknowledged")},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("detail"),
             QStringLiteral("已记录用户核实；后续新事务不再被该失败记录阻断。")}};
}

void SystemUpdateBrokerService::publish(const SystemUpdateExecutionResult &result)
{
    m_activeResult = result;
    const QString state = state_name(result.state);
    QVariantMap event = result_map(result, m_activeRequestId);
    QString journalState = state;
    if (result.state == SystemUpdateExecutionState::blocked
        && result.permission_state == "denied")
        journalState = QStringLiteral("denied");
    event.insert(QStringLiteral("state"), journalState);
    QString journalError;
    const bool persisted = m_activeTransactionKey.isEmpty()
        || m_journal->update(m_activeTransactionKey, event, &journalError);
    if (!persisted) {
        m_activeResult.state = SystemUpdateExecutionState::outcome_unknown;
        m_activeResult.detail = "事务日志写入失败；执行状态未知，必须人工核实。";
        return;
    }

    if (terminal(m_activeResult.state)) {
        m_activeRequestId.clear();
        m_activeTransactionKey.clear();
        m_activeBusName.clear();
        m_activeUid = 0;
        m_activePid = 0;
        if (m_transactionLockFd >= 0) {
            ::flock(m_transactionLockFd, LOCK_UN);
            ::close(m_transactionLockFd);
            m_transactionLockFd = -1;
        }
    }
}

bool SystemUpdateBrokerService::requestBelongsToCaller(
    const QString &requestId, const SystemUpdateBrokerPeer &peer) const
{
    return !m_activeRequestId.isEmpty() && requestId == m_activeRequestId
        && peer.bus_name == m_activeBusName && peer.uid == m_activeUid
        && peer.pid == m_activePid;
}

std::shared_ptr<SystemUpdateTaskAuthorizationProvider>
make_polkit_system_update_authorization_provider(
    const SystemUpdateBrokerPeer &peer, const SystemUpdateBrokerRequest &request)
{
    return std::make_shared<PolkitTaskAuthorizationProvider>(peer, request);
}

} // namespace ecosystem::inventory::pacman
