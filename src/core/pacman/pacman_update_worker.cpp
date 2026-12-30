#include "pacman_update_worker.hpp"
#include "system_update_broker.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <set>

#include <sys/socket.h>
#include <sys/prctl.h>
#include <sys/types.h>
#include <unistd.h>

namespace ecosystem::inventory::pacman {
namespace {

constexpr qsizetype kMaximumRequestBytes = 8192;
constexpr qsizetype kMaximumResultBytes = 160 * 1024;
constexpr qsizetype kMaximumOutputChunkBytes = 48 * 1024;
constexpr qsizetype kMaximumOutputLineBytes = 8 * 1024;
constexpr qsizetype kMaximumOutputEntries = 16384;
constexpr qsizetype kMaximumInputBytes = 4096;
constexpr auto kWorkerHandshakeTimeoutMs = 5000;
// The client waits for the worker's hello on the GUI thread; under memory
// pressure the GUI thread can stall on swapped pages for several seconds, so
// the client-side handshake deadline is deliberately more generous.
constexpr auto kWorkerClientHandshakeTimeoutMs = 30000;
volatile sig_atomic_t g_parentSignal = 0;
pid_t g_parentPid = -1;

#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
QDBusConnection system_update_broker_bus()
{
#ifdef COSMOS_PACMAN_WORKER_SESSION_BUS_TEST
    return QDBusConnection::sessionBus();
#else
    return QDBusConnection::systemBus();
#endif
}
#endif

void record_parent_signal(int)
{
    g_parentSignal = 1;
}

struct PeerCredentials {
    pid_t pid = -1;
    uid_t uid = static_cast<uid_t>(-1);
};

bool peer_credentials(qintptr descriptor, PeerCredentials &peer)
{
#if defined(SO_PEERCRED)
    struct ucred credentials {};
    socklen_t length = sizeof(credentials);
    if (descriptor < 0
        || ::getsockopt(static_cast<int>(descriptor), SOL_SOCKET, SO_PEERCRED,
                        &credentials, &length) != 0
        || length != sizeof(credentials)) {
        return false;
    }
    peer.pid = credentials.pid;
    peer.uid = credentials.uid;
    return true;
#else
    Q_UNUSED(descriptor)
    Q_UNUSED(peer)
    return false;
#endif
}

QString route_name(SystemUpdateRoute route)
{
    switch (route) {
    case SystemUpdateRoute::omarchy_standard: return QStringLiteral("omarchy_standard");
    case SystemUpdateRoute::pacman_full_system: return QStringLiteral("pacman_full_system");
    case SystemUpdateRoute::unknown: return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

std::optional<SystemUpdateRoute> parse_route(const QString &value)
{
    if (value == QStringLiteral("omarchy_standard"))
        return SystemUpdateRoute::omarchy_standard;
    if (value == QStringLiteral("pacman_full_system"))
        return SystemUpdateRoute::pacman_full_system;
    return std::nullopt;
}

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
    return QStringLiteral("failed");
}

std::optional<SystemUpdateExecutionState> parse_state(const QString &value)
{
    for (const auto state : {SystemUpdateExecutionState::not_started,
                             SystemUpdateExecutionState::ready,
                             SystemUpdateExecutionState::stale,
                             SystemUpdateExecutionState::blocked,
                             SystemUpdateExecutionState::starting,
                             SystemUpdateExecutionState::running,
                             SystemUpdateExecutionState::succeeded,
                             SystemUpdateExecutionState::cancelled,
                             SystemUpdateExecutionState::failed,
                             SystemUpdateExecutionState::outcome_unknown}) {
        if (state_name(state) == value)
            return state;
    }
    return std::nullopt;
}

bool has_exact_keys(const QJsonObject &object, std::initializer_list<const char *> keys)
{
    std::set<QString> expected;
    for (const char *key : keys)
        expected.insert(QString::fromLatin1(key));
    if (object.size() != static_cast<int>(expected.size()))
        return false;
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (expected.erase(it.key()) == 0)
            return false;
    }
    return expected.empty();
}

bool valid_text(const QJsonValue &value, qsizetype maximum)
{
    if (!value.isString())
        return false;
    const QString text = value.toString();
    if (text.isEmpty() || text.size() > maximum || text.contains(QChar::Null))
        return false;
    for (const QChar character : text) {
        if (character.category() == QChar::Other_Control)
            return false;
    }
    return true;
}

QString execution_runtime_directory(const QString &socketName)
{
    return QFileInfo(socketName).absolutePath();
}

bool private_directory(const QString &path)
{
    const QFileInfo info(path);
    return info.isDir() && !info.isSymLink()
        && info.ownerId() == static_cast<uint>(::getuid())
        && !info.permissions().testFlag(QFileDevice::ReadGroup)
        && !info.permissions().testFlag(QFileDevice::WriteGroup)
        && !info.permissions().testFlag(QFileDevice::ExeGroup)
        && !info.permissions().testFlag(QFileDevice::ReadOther)
        && !info.permissions().testFlag(QFileDevice::WriteOther)
        && !info.permissions().testFlag(QFileDevice::ExeOther);
}

bool is_terminal(SystemUpdateExecutionState state);

QJsonObject execution_event(const SystemUpdateExecutionResult &result,
                            const QString &requestId,
                            const std::vector<std::string> &newOutput)
{
    QJsonArray output;
    for (const std::string &line : newOutput)
        output.append(QString::fromStdString(line));
    return {{QStringLiteral("schema"), 1},
            {QStringLiteral("type"), QStringLiteral("result")},
            {QStringLiteral("requestId"), requestId},
            {QStringLiteral("runId"), QString::fromStdString(result.run_id)},
            {QStringLiteral("planFingerprint"),
             QString::fromStdString(result.plan_fingerprint)},
            {QStringLiteral("preflightId"), QString::fromStdString(result.preflight_id)},
            {QStringLiteral("state"), state_name(result.state)},
            {QStringLiteral("executorAvailable"), result.executor_available},
            {QStringLiteral("permissionState"),
             QString::fromStdString(result.permission_state)},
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
            {QStringLiteral("detail"), QString::fromStdString(result.detail)},
            {QStringLiteral("output"), output}};
}

bool write_frame(QLocalSocket &socket, const QJsonObject &object,
                 qsizetype maximumBytes = kMaximumResultBytes)
{
    QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (line.size() + 1 > maximumBytes)
        return false;
    line.append('\n');
    return socket.write(line) == line.size();
}

#ifdef COSMOS_PACMAN_WORKER_TEST_MODE
constexpr auto kTestRunId = "pacman-plan-fixture-run";
constexpr auto kTestPlanFingerprint = "pacman-plan-ready-fingerprint";
constexpr auto kTestPreflightId = "pacman-preflight-ready-id";
constexpr auto kTestCapability = "fixture-only-task-capability";

class FixtureAuthorizationProvider final : public SystemUpdateTaskAuthorizationProvider {
public:
    SystemUpdateTaskAuthorizationGrant request(
        const SystemUpdateTaskBinding &binding) override
    {
        return {SystemUpdateTaskAuthorizationStatus::granted,
                "worker-test-once",
                system_update_task_binding_digest(binding),
                std::chrono::steady_clock::now() + std::chrono::seconds(20),
                "test-only worker capability"};
    }

    bool consume(const SystemUpdateTaskBinding &binding,
                 const SystemUpdateTaskAuthorizationGrant &grant) override
    {
        if (m_consumed || grant.grant_id != "worker-test-once"
            || grant.binding_digest != system_update_task_binding_digest(binding))
            return false;
        m_consumed = true;
        return true;
    }

private:
    bool m_consumed = false;
};

SystemUpdateExecutionPreparation fixture_preparation(SystemUpdateRoute route)
{
    SystemUpdatePlan plan;
    plan.state = SystemUpdatePlanState::candidate_preview;
    plan.installed_count = 1;
    plan.checked_count = 1;
    ecosystem::core::CoreRecord record;
    record.installed.instance_id.value = "worker-fixture-instance";
    record.installed.software_id.value = "worker-fixture-package";
    record.installed.identity.manager = "pacman";
    record.installed.identity.scope = "system";
    record.installed.identity.install_root = "/";
    record.installed.identity.package_id = "worker-fixture-package";
    record.update_status = ecosystem::core::UpdateStatus::candidate;
    ecosystem::core::UpdateCandidate candidate;
    candidate.instance_id = record.installed.instance_id;
    record.candidate = candidate;
    plan.candidate_records.push_back(record);

    const QString fixturePath = QString::fromUtf8(COSMOS_PACMAN_WORKER_TEST_FIXTURE_PATH);
    SystemUpdatePreflight preflight;
    preflight.execution_available = true;
    preflight.update_route = route;
    preflight.update_route_program = fixturePath.toStdString();
    preflight.checks = {{"transaction_plan", PreflightCheckStatus::passed, "fixture plan"},
                        {"manager_lock", PreflightCheckStatus::passed, "fixture lock"}};

    SystemUpdateConfirmationIdentity identity;
    identity.expected_run_id = identity.current_run_id = kTestRunId;
    identity.expected_plan_fingerprint = identity.current_plan_fingerprint =
        kTestPlanFingerprint;
    identity.expected_preflight_id = identity.current_preflight_id = kTestPreflightId;
    const SystemUpdateExecutionAuthorization authorization{
        true, kTestRunId, kTestPlanFingerprint, kTestPreflightId};

    SystemUpdateExecutablePolicy policy;
    policy.pacman_programs = {fixturePath.toStdString()};
    policy.omarchy_programs = {fixturePath.toStdString()};
    policy.require_root_owned = false;
    return prepare_confirmed_system_update(plan, preflight, identity, authorization,
                                           false, policy);
}
#endif

class WorkerSession final : public QObject {
public:
    WorkerSession(QLocalSocket *socket, QString runtimeDirectory,
                  QCoreApplication *application)
        : m_socket(socket), m_runtimeDirectory(std::move(runtimeDirectory)),
          m_application(application)
    {
        m_socket->setReadBufferSize(kMaximumRequestBytes);
        connect(m_socket, &QLocalSocket::readyRead, this, [this] { readMessages(); });
        connect(m_socket, &QLocalSocket::disconnected, this, [this] {
            if (m_executor && m_executor->active())
                m_executor->requestCancellation();
            m_application->quit();
        });
        QTimer *parentWatch = new QTimer(this);
        parentWatch->setInterval(100);
        connect(parentWatch, &QTimer::timeout, this, [this] {
            if (g_parentSignal != 0 || ::getppid() != g_parentPid) {
                m_application->quit();
            }
        });
        parentWatch->start();
#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
        m_brokerPollTimer.setInterval(250);
        connect(&m_brokerPollTimer, &QTimer::timeout, this,
                [this] { pollSystemBroker(); });
#endif
        write_frame(*m_socket, {{QStringLiteral("schema"), 1},
                                {QStringLiteral("type"), QStringLiteral("hello")},
                                {QStringLiteral("pid"), static_cast<qint64>(::getpid())}});
    }

private:
    void readMessages()
    {
        m_input.append(m_socket->readAll());
        if (m_input.size() > kMaximumRequestBytes) {
            reject(QStringLiteral("IPC 消息超过长度上限；未启动事务。"));
            return;
        }
        while (true) {
            const qsizetype newline = m_input.indexOf('\n');
            if (newline < 0)
                break;
            const QByteArray line = m_input.left(newline);
            m_input.remove(0, newline + 1);
            if (line.isEmpty() || line.size() > kMaximumRequestBytes) {
                reject(QStringLiteral("IPC 帧为空或超过长度上限；未启动事务。"));
                return;
            }
            const QJsonDocument document = QJsonDocument::fromJson(line);
            if (!document.isObject()) {
                reject(QStringLiteral("IPC 帧不是有效 JSON 对象；未启动事务。"));
                return;
            }
            handle(document.object());
            if (m_finished)
                return;
        }
    }

    void handle(const QJsonObject &object)
    {
        const QString type = object.value(QStringLiteral("type")).toString();
        if (type == QStringLiteral("execute")) {
            handleExecute(object);
        } else if (type == QStringLiteral("input")) {
            handleInput(object);
        } else if (type == QStringLiteral("cancel")) {
            handleCancel(object);
        } else if (type == QStringLiteral("ack")) {
            if (!has_exact_keys(object, {"schema", "type", "requestId"})
                || object.value(QStringLiteral("schema")).toInt() != 1
                || object.value(QStringLiteral("requestId")).toString() != m_requestId
                || !m_terminal) {
                reject(QStringLiteral("IPC 确认无效；worker 关闭。"));
                return;
            }
            m_finished = true;
            m_application->quit();
        } else {
            reject(QStringLiteral("IPC 操作未知；拒绝请求。"));
        }
    }

    void handleExecute(const QJsonObject &object)
    {
        if (m_requestAccepted) {
            reject(QStringLiteral("worker 已处理过事务请求；拒绝重放。"));
            return;
        }
        if (!has_exact_keys(object, {"schema", "type", "requestId", "runId",
                                     "planFingerprint", "preflightId", "route",
                                     "capability"})
            || object.value(QStringLiteral("schema")).toInt() != 1
            || !valid_text(object.value(QStringLiteral("requestId")), 64)
            || !valid_text(object.value(QStringLiteral("runId")), 256)
            || !valid_text(object.value(QStringLiteral("planFingerprint")), 256)
            || !valid_text(object.value(QStringLiteral("preflightId")), 256)
            || !valid_text(object.value(QStringLiteral("route")), 64)
            || !object.value(QStringLiteral("capability")).isString()
            || object.value(QStringLiteral("capability")).toString().size() > 512) {
            reject(QStringLiteral("事务 IPC 字段非法或包含未支持字段；未启动事务。"));
            return;
        }
        m_requestAccepted = true;
        m_requestId = object.value(QStringLiteral("requestId")).toString();
        m_runId = object.value(QStringLiteral("runId")).toString();
        m_planFingerprint = object.value(QStringLiteral("planFingerprint")).toString();
        m_preflightId = object.value(QStringLiteral("preflightId")).toString();
        const auto route = parse_route(object.value(QStringLiteral("route")).toString());
        if (!route) {
            reject(QStringLiteral("事务路由未列入受支持的完整系统事务；未启动事务。"));
            return;
        }

#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
        Q_UNUSED(route)
        startSystemBroker(object.value(QStringLiteral("route")).toString());
        return;
#else
        if (object.value(QStringLiteral("capability")).toString()
            != QString::fromLatin1(kTestCapability)) {
            block(SystemUpdateExecutionState::blocked,
                  QStringLiteral("测试 worker 未收到专用测试能力；未启动子进程。"),
                  QStringLiteral("denied"));
            return;
        }
        if (m_runId != QString::fromLatin1(kTestRunId)
            || m_planFingerprint != QString::fromLatin1(kTestPlanFingerprint)
            || m_preflightId != QString::fromLatin1(kTestPreflightId)) {
            block(SystemUpdateExecutionState::stale,
                  QStringLiteral("worker 的可信测试清单与事务身份不匹配；未启动子进程。"),
                  QStringLiteral("denied"));
            return;
        }

        if (!private_directory(m_runtimeDirectory)) {
            block(SystemUpdateExecutionState::blocked,
                  QStringLiteral("worker IPC 运行目录权限或所有者不符合要求；未启动子进程。"),
                  QStringLiteral("denied"));
            return;
        }
        m_transactionLock = std::make_unique<QLockFile>(
            QDir(m_runtimeDirectory).filePath(QStringLiteral("pacman-transaction.lock")));
        m_transactionLock->setStaleLockTime(0);
        if (!m_transactionLock->tryLock(0)) {
            block(SystemUpdateExecutionState::blocked,
                  QStringLiteral("已有 worker 持有同一运行域事务锁；拒绝并发事务。"),
                  QStringLiteral("denied"));
            return;
        }

        m_executor = std::make_unique<SystemUpdateProcessExecutor>(
            std::make_shared<FixtureAuthorizationProvider>(), fixture_policy());
        const SystemUpdateExecutionPreparation preparation = fixture_preparation(*route);
        if (!preparation.command || preparation.result.state != SystemUpdateExecutionState::ready) {
            block(SystemUpdateExecutionState::blocked,
                  QStringLiteral("worker 侧 Core 事务门控未通过；未启动子进程。"),
                  QStringLiteral("denied"));
            return;
        }
        const auto result = m_executor->start(preparation,
            [this](const SystemUpdateExecutionResult &event) { publish(event); });
        if (is_terminal(result.state))
            m_terminal = true;
#endif
    }

#ifdef COSMOS_PACMAN_WORKER_TEST_MODE
    SystemUpdateExecutablePolicy fixture_policy() const
    {
        const std::string path = QString::fromUtf8(COSMOS_PACMAN_WORKER_TEST_FIXTURE_PATH)
            .toStdString();
        SystemUpdateExecutablePolicy policy;
        policy.pacman_programs = {path};
        policy.omarchy_programs = {path};
        policy.require_root_owned = false;
        return policy;
    }

    static bool is_terminal(SystemUpdateExecutionState state)
    {
        return state == SystemUpdateExecutionState::succeeded
            || state == SystemUpdateExecutionState::cancelled
            || state == SystemUpdateExecutionState::failed
            || state == SystemUpdateExecutionState::blocked
            || state == SystemUpdateExecutionState::stale
            || state == SystemUpdateExecutionState::outcome_unknown;
    }
#endif

    void handleInput(const QJsonObject &object)
    {
        if (!has_exact_keys(object, {"schema", "type", "requestId", "line"})
            || object.value(QStringLiteral("schema")).toInt() != 1
            || object.value(QStringLiteral("requestId")).toString() != m_requestId
            || !valid_text(object.value(QStringLiteral("line")), kMaximumInputBytes)) {
            reject(QStringLiteral("交互 IPC 输入无效；拒绝传递。"));
            return;
        }
#ifdef COSMOS_PACMAN_WORKER_TEST_MODE
        if (object.value(QStringLiteral("line")).toString()
            == QStringLiteral("__test_worker_crash__")) {
            ::_exit(71);
        }
#endif
#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
        if (m_brokerTaskActive) {
            if (!m_brokerLastResult.interaction_available) {
                publish_worker_state(SystemUpdateExecutionState::running,
                    QStringLiteral("Broker 当前未开放事务输入；输入未传递。"),
                    m_brokerLastResult.permission_state.empty()
                        ? QStringLiteral("granted_for_task")
                        : QString::fromStdString(m_brokerLastResult.permission_state),
                    true, false);
                return;
            }
            QDBusInterface broker(QString::fromLatin1(kSystemUpdateBrokerBusName),
                QString::fromLatin1(kSystemUpdateBrokerObjectPath),
                QString::fromLatin1(kSystemUpdateBrokerInterface),
                system_update_broker_bus());
            const QDBusReply<QVariantMap> reply = broker.call(
                QStringLiteral("SendInput"), m_requestId,
                object.value(QStringLiteral("line")).toString());
            if (!reply.isValid())
                publish_worker_state(SystemUpdateExecutionState::running,
                    QStringLiteral("系统 Broker 未确认输入；未重复发送。"),
                    QStringLiteral("granted_for_task"), true, false);
            return;
        }
#endif
        if (!m_executor || !m_executor->sendInputLine(
                object.value(QStringLiteral("line")).toString())) {
            publish_worker_state(SystemUpdateExecutionState::running,
                QStringLiteral("当前进程不接受此输入；事务保持受控。"),
                QStringLiteral("granted_for_task"), true, false);
        }
    }

    void handleCancel(const QJsonObject &object)
    {
        if (!has_exact_keys(object, {"schema", "type", "requestId"})
            || object.value(QStringLiteral("schema")).toInt() != 1
            || object.value(QStringLiteral("requestId")).toString() != m_requestId) {
            reject(QStringLiteral("取消 IPC 身份不匹配；拒绝请求。"));
            return;
        }
#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
        if (m_brokerTaskActive) {
            QDBusInterface broker(QString::fromLatin1(kSystemUpdateBrokerBusName),
                QString::fromLatin1(kSystemUpdateBrokerObjectPath),
                QString::fromLatin1(kSystemUpdateBrokerInterface),
                system_update_broker_bus());
            const QDBusReply<QVariantMap> reply = broker.call(
                QStringLiteral("RequestCancellation"), m_requestId);
            if (!reply.isValid()) {
                publish_worker_state(SystemUpdateExecutionState::running,
                    QStringLiteral("系统 Broker 未确认取消请求；事务继续受控运行。"),
                    QStringLiteral("granted_for_task"), true,
                    m_brokerLastResult.interaction_available);
            } else {
                pollSystemBroker();
            }
            return;
        }
#endif
        if (m_executor && m_executor->active())
            m_executor->requestCancellation();
        if (m_executor)
            publish(m_executor->currentResult());
    }

    void publish(const SystemUpdateExecutionResult &result)
    {
        if (result.output.size() < m_lastOutputCount)
            m_lastOutputCount = 0;
        const bool terminal = is_terminal(result.state);
        std::size_t index = m_lastOutputCount;
        while (true) {
            std::vector<std::string> delta;
            qsizetype bytes = 0;
            while (index < result.output.size()) {
                std::string line = result.output[index];
                if (static_cast<qsizetype>(line.size()) > kMaximumOutputLineBytes)
                    line = "…" + line.substr(line.size()
                        - static_cast<std::size_t>(kMaximumOutputLineBytes));
                const qsizetype lineBytes = static_cast<qsizetype>(line.size()) + 16;
                if (!delta.empty() && bytes + lineBytes > kMaximumOutputChunkBytes)
                    break;
                delta.push_back(std::move(line));
                bytes += lineBytes;
                ++index;
            }
            const bool lastChunk = index >= result.output.size();
            SystemUpdateExecutionResult chunk = result;
            if (!lastChunk && terminal)
                chunk.state = SystemUpdateExecutionState::running;
            if (!write_frame(*m_socket, execution_event(chunk, m_requestId, delta))) {
                m_finished = true;
                m_application->quit();
                return;
            }
            if (lastChunk)
                break;
        }
        m_lastOutputCount = index;
        m_terminal = terminal;
    }

#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
    void startSystemBroker(const QString &route)
    {
        const QDBusConnection bus = system_update_broker_bus();
        if (!bus.isConnected()) {
            block(SystemUpdateExecutionState::blocked,
                  QStringLiteral("操作系统任务授权服务不可用：系统 D-Bus 不可用，未启动事务。"),
                  QStringLiteral("unavailable"));
            return;
        }
        QDBusInterface broker(QString::fromLatin1(kSystemUpdateBrokerBusName),
            QString::fromLatin1(kSystemUpdateBrokerObjectPath),
            QString::fromLatin1(kSystemUpdateBrokerInterface), bus);
        // The Broker runs two independent full preflights (before and after the
        // Polkit grant) before it answers; each re-syncs and queries checkupdates.
        broker.setTimeout(180000);
        const QDBusReply<QVariantMap> reply = broker.call(
            QStringLiteral("StartSystemUpdate"), m_requestId, m_runId,
            m_planFingerprint, m_preflightId, route);
        if (!reply.isValid()) {
            block(SystemUpdateExecutionState::blocked,
                  QStringLiteral("操作系统任务授权服务（系统 Broker）不可用：%1；未启动事务。")
                      .arg(reply.error().message()),
                  QStringLiteral("unavailable"));
            return;
        }
        const QVariantMap response = reply.value();
        publishBrokerStatus(response, true);
        if (m_terminal)
            return;
        m_brokerTaskActive = true;
        m_brokerPollTimer.start();
    }

    void pollSystemBroker()
    {
        if (!m_brokerTaskActive)
            return;
        QDBusInterface broker(QString::fromLatin1(kSystemUpdateBrokerBusName),
            QString::fromLatin1(kSystemUpdateBrokerObjectPath),
            QString::fromLatin1(kSystemUpdateBrokerInterface),
            system_update_broker_bus());
        const QDBusReply<QVariantMap> reply = broker.call(
            QStringLiteral("GetTaskStatus"), m_requestId);
        if (!reply.isValid()) {
            m_brokerPollTimer.stop();
            m_brokerTaskActive = false;
            SystemUpdateExecutionResult unknown = m_brokerLastResult;
            unknown.state = SystemUpdateExecutionState::outcome_unknown;
            unknown.permission_state = "unavailable";
            unknown.interaction_available = false;
            unknown.detail = "Broker 状态连接中断；事务结果未知，禁止自动重试。";
            publish(unknown);
            return;
        }
        publishBrokerStatus(reply.value(), true);
        if (m_terminal) {
            m_brokerPollTimer.stop();
            m_brokerTaskActive = false;
        }
    }

    void publishBrokerStatus(const QVariantMap &map, bool verifyIdentity)
    {
        const QString stateText = map.value(QStringLiteral("state")).toString();
        const QString detail = map.value(QStringLiteral("detail")).toString();
        const QString permission = map.value(QStringLiteral("permissionState"),
            QStringLiteral("not_requested")).toString();
        const bool hasIdentity = map.contains(QStringLiteral("runId"))
            && map.contains(QStringLiteral("planFingerprint"))
            && map.contains(QStringLiteral("preflightId"));
        const bool identityMatches = map.value(QStringLiteral("runId")).toString() == m_runId
            && map.value(QStringLiteral("planFingerprint")).toString() == m_planFingerprint
            && map.value(QStringLiteral("preflightId")).toString() == m_preflightId;
        if (verifyIdentity && hasIdentity && !identityMatches) {
            block(SystemUpdateExecutionState::stale,
                  QStringLiteral("Broker 返回了不匹配的事务身份；不再跟随该任务。"),
                  QStringLiteral("denied"));
            return;
        }
        const auto attachPreflightEvidence = [&map](SystemUpdateExecutionResult &result) {
            result.broker_preflight_status = map.value(
                QStringLiteral("brokerPreflightStatus"),
                QStringLiteral("not_checked")).toString().toStdString();
            result.broker_preflight_detail = map.value(
                QStringLiteral("brokerPreflightDetail")).toString().toStdString();
            result.broker_preflight_checked_at_utc = map.value(
                QStringLiteral("brokerPreflightCheckedAtUtc")).toString().toStdString();
            result.broker_preflight_evidence_digest = map.value(
                QStringLiteral("brokerPreflightEvidenceDigest")).toString().toStdString();
            result.broker_preflight_blocked_count = static_cast<std::size_t>(
                map.value(QStringLiteral("brokerPreflightBlockedCount")).toULongLong());
            result.broker_preflight_unknown_count = static_cast<std::size_t>(
                map.value(QStringLiteral("brokerPreflightUnknownCount")).toULongLong());
        };
        if (stateText == QStringLiteral("unknown")) {
            if (!hasIdentity || !identityMatches
                || map.value(QStringLiteral("brokerPreflightStatus")).toString()
                    != QStringLiteral("unknown")) {
                block(SystemUpdateExecutionState::outcome_unknown,
                      QStringLiteral("Broker 返回未知预检但缺少匹配事务证据；结果未知，禁止自动重试。"),
                      QStringLiteral("unavailable"));
                return;
            }
            SystemUpdateExecutionResult result;
            result.state = SystemUpdateExecutionState::blocked;
            result.run_id = m_runId.toStdString();
            result.plan_fingerprint = m_planFingerprint.toStdString();
            result.preflight_id = m_preflightId.toStdString();
            result.permission_state = permission.toStdString();
            result.detail = detail.isEmpty()
                ? "Broker 无法独立验证完整事务预检；未请求授权。"
                : detail.toStdString();
            attachPreflightEvidence(result);
            m_brokerLastResult = result;
            publish(result);
            return;
        }
        if (stateText == QStringLiteral("outcome_unknown")) {
            SystemUpdateExecutionResult result;
            result.state = SystemUpdateExecutionState::outcome_unknown;
            result.run_id = m_runId.toStdString();
            result.plan_fingerprint = m_planFingerprint.toStdString();
            result.preflight_id = m_preflightId.toStdString();
            result.permission_state = permission.toStdString();
            result.detail = detail.isEmpty()
                ? "Broker 无法核实事务结果。" : detail.toStdString();
            attachPreflightEvidence(result);
            m_brokerLastResult = result;
            publish(result);
            return;
        }
        if (stateText == QStringLiteral("denied")) {
            SystemUpdateExecutionResult result;
            result.state = SystemUpdateExecutionState::blocked;
            result.run_id = m_runId.toStdString();
            result.plan_fingerprint = m_planFingerprint.toStdString();
            result.preflight_id = m_preflightId.toStdString();
            result.permission_state = QStringLiteral("denied").toStdString();
            result.detail = detail.isEmpty()
                ? "本次任务权限被拒绝；未继续事务。" : detail.toStdString();
            attachPreflightEvidence(result);
            m_brokerLastResult = result;
            publish(result);
            return;
        }
        const auto parsed = parse_state(stateText);
        if (!parsed) {
            block(SystemUpdateExecutionState::outcome_unknown,
                  QStringLiteral("Broker 返回未知状态；事务结果必须人工核实。"),
                  QStringLiteral("unavailable"));
            return;
        }

        SystemUpdateExecutionResult result;
        result.state = *parsed;
        result.run_id = m_runId.toStdString();
        result.plan_fingerprint = m_planFingerprint.toStdString();
        result.preflight_id = m_preflightId.toStdString();
        result.permission_state = permission.toStdString();
        result.executor_available = map.value(QStringLiteral("executorAvailable")).toBool();
        result.interaction_available = map.value(QStringLiteral("interactionAvailable")).toBool();
        attachPreflightEvidence(result);
        result.detail = detail.toStdString();
        for (const QString &line : map.value(QStringLiteral("output")).toStringList())
            result.output.push_back(line.toStdString());
        const bool unchanged = result.state == m_brokerLastResult.state
            && result.detail == m_brokerLastResult.detail
            && result.permission_state == m_brokerLastResult.permission_state
            && result.executor_available == m_brokerLastResult.executor_available
            && result.interaction_available == m_brokerLastResult.interaction_available
            && result.output.size() == m_brokerLastResult.output.size()
            && result.broker_preflight_status == m_brokerLastResult.broker_preflight_status
            && result.broker_preflight_detail == m_brokerLastResult.broker_preflight_detail
            && result.broker_preflight_checked_at_utc
                == m_brokerLastResult.broker_preflight_checked_at_utc
            && result.broker_preflight_evidence_digest
                == m_brokerLastResult.broker_preflight_evidence_digest
            && result.broker_preflight_blocked_count
                == m_brokerLastResult.broker_preflight_blocked_count
            && result.broker_preflight_unknown_count
                == m_brokerLastResult.broker_preflight_unknown_count;
        m_brokerLastResult = result;
        // The Broker poll runs every 250ms; only forward real changes so the GUI
        // does not rewrite its history file and repaint on every idle poll.
        if (!unchanged)
            publish(result);
    }
#endif

    void publish_worker_state(SystemUpdateExecutionState state, const QString &detail,
                              const QString &permission, bool executorAvailable,
                              bool interactionAvailable)
    {
        SystemUpdateExecutionResult result;
        result.state = state;
        result.run_id = m_runId.toStdString();
        result.plan_fingerprint = m_planFingerprint.toStdString();
        result.preflight_id = m_preflightId.toStdString();
        result.detail = detail.toStdString();
        result.permission_state = permission.toStdString();
        result.executor_available = executorAvailable;
        result.interaction_available = interactionAvailable;
        publish(result);
    }

    void block(SystemUpdateExecutionState state, const QString &detail,
               const QString &permission)
    {
        m_terminal = true;
        publish_worker_state(state, detail, permission, false, false);
    }

    void reject(const QString &detail)
    {
        if (!m_requestId.isEmpty())
            block(SystemUpdateExecutionState::blocked, detail, QStringLiteral("denied"));
        else {
            m_finished = true;
            m_application->quit();
        }
    }

    QLocalSocket *m_socket = nullptr;
    QString m_runtimeDirectory;
    QCoreApplication *m_application = nullptr;
    QByteArray m_input;
    QString m_requestId;
    QString m_runId;
    QString m_planFingerprint;
    QString m_preflightId;
    std::unique_ptr<QLockFile> m_transactionLock;
    std::unique_ptr<SystemUpdateProcessExecutor> m_executor;
    QTimer m_brokerPollTimer;
    SystemUpdateExecutionResult m_brokerLastResult;
    std::size_t m_lastOutputCount = 0;
    bool m_requestAccepted = false;
    bool m_terminal = false;
    bool m_finished = false;
#ifndef COSMOS_PACMAN_WORKER_TEST_MODE
    bool m_brokerTaskActive = false;
#endif
};

bool is_terminal(SystemUpdateExecutionState state)
{
    return state == SystemUpdateExecutionState::succeeded
        || state == SystemUpdateExecutionState::cancelled
        || state == SystemUpdateExecutionState::failed
        || state == SystemUpdateExecutionState::blocked
        || state == SystemUpdateExecutionState::stale
        || state == SystemUpdateExecutionState::outcome_unknown;
}

QString private_runtime_root(const QString &overrideDirectory)
{
    QString root = overrideDirectory;
    if (root.isEmpty()) {
        const QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (base.isEmpty())
            return {};
#ifdef COSMOS_PACMAN_WORKER_SESSION_BUS_TEST
        // Keep the isolated E2E local-socket address below sockaddr_un's
        // path limit even when CTest places its XDG tree on a long TMPDIR.
        root = QDir(base).filePath(QStringLiteral("svm-test"));
#else
        root = QDir(base).filePath(QStringLiteral("cosmos-software-version-manager"));
#endif
        if (!QFileInfo::exists(root)) {
            if (!QDir().mkpath(root))
                return {};
            QFile::setPermissions(root, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                            | QFileDevice::ExeOwner);
        }
    }
    return private_directory(root) ? QFileInfo(root).canonicalFilePath() : QString{};
}

} // namespace

SystemUpdateWorkerClient::SystemUpdateWorkerClient(QString workerProgram,
                                                   QString runtimeDirectory,
                                                   QString testCapability,
                                                   QObject *parent)
    : QObject(parent), m_workerProgram(std::move(workerProgram)),
      m_runtimeDirectory(std::move(runtimeDirectory)),
      m_testCapability(std::move(testCapability))
{
    m_handshakeTimer.setSingleShot(true);
    m_handshakeTimer.setInterval(kWorkerClientHandshakeTimeoutMs);
    connect(&m_handshakeTimer, &QTimer::timeout, this, [this] {
        if (!m_workerAuthenticated && !m_terminal) {
            setTerminal(SystemUpdateExecutionState::failed,
                        QStringLiteral("worker 未在限时内完成双向身份握手。"));
            m_worker.terminate();
        }
    });
    if (m_workerProgram.isEmpty())
        m_workerProgram = QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("pacman_update_worker"));
    connect(&m_server, &QLocalServer::newConnection, this,
            [this] { acceptWorkerConnection(); });
    connect(&m_worker, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !m_terminal)
            setTerminal(SystemUpdateExecutionState::failed,
                        QStringLiteral("独立事务 worker 启动失败：") + m_worker.errorString());
    });
    connect(&m_worker, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
        Q_UNUSED(exitCode)
        Q_UNUSED(exitStatus)
        if (!m_terminal) {
            if (m_requestSent)
                setTerminal(SystemUpdateExecutionState::outcome_unknown,
                            QStringLiteral("worker 或 IPC 在事务结果确认前中断；执行结果未知，禁止自动重试。"));
            else
                setTerminal(SystemUpdateExecutionState::failed,
                            QStringLiteral("独立事务 worker 在接收请求前退出。"));
        }
        m_server.close();
        m_socket = nullptr;
    });
}

SystemUpdateWorkerClient::~SystemUpdateWorkerClient()
{
    if (m_worker.state() != QProcess::NotRunning) {
        m_worker.terminate();
        if (!m_worker.waitForFinished(750)) {
            m_worker.kill();
            m_worker.waitForFinished(1000);
        }
    }
    m_server.close();
}

SystemUpdateExecutionResult SystemUpdateWorkerClient::start(
    const SystemUpdateExecutionPreparation &preparation,
    const SystemUpdateExecutionObserver &observer)
{
    if (active()) {
        SystemUpdateExecutionResult rejected = preparation.result;
        rejected.state = SystemUpdateExecutionState::blocked;
        rejected.executor_available = false;
        rejected.detail = "已有独立事务 worker 正在受控运行；拒绝并发启动。";
        if (observer)
            observer(rejected);
        return rejected;
    }
    if (preparation.result.state != SystemUpdateExecutionState::ready
        || !preparation.command) {
        SystemUpdateExecutionResult rejected = preparation.result;
        rejected.state = preparation.result.state == SystemUpdateExecutionState::stale
            ? SystemUpdateExecutionState::stale : SystemUpdateExecutionState::blocked;
        rejected.executor_available = false;
        rejected.detail = preparation.result.detail.empty()
            ? "Core 执行门控没有生成有效事务；未启动 worker。"
            : preparation.result.detail;
        if (observer)
            observer(rejected);
        return rejected;
    }
    if (!QFileInfo(m_workerProgram).isAbsolute() || !QFileInfo(m_workerProgram).isExecutable()) {
        SystemUpdateExecutionResult rejected = preparation.result;
        rejected.state = SystemUpdateExecutionState::blocked;
        rejected.detail = "独立事务 worker 路径不是已验证的绝对可执行文件；未启动事务。";
        if (observer)
            observer(rejected);
        return rejected;
    }

    const QString runtime = private_runtime_root(m_runtimeDirectory);
    if (runtime.isEmpty()) {
        SystemUpdateExecutionResult rejected = preparation.result;
        rejected.state = SystemUpdateExecutionState::blocked;
        rejected.detail = "无法建立所有者正确且仅当前用户可访问的 IPC 运行目录；未启动事务。";
        if (observer)
            observer(rejected);
        return rejected;
    }

    m_preparation = preparation;
    m_observer = observer;
    m_current = preparation.result;
    m_current.state = SystemUpdateExecutionState::starting;
    m_current.permission_state = "requesting";
    m_current.executor_available = false;
    m_current.interaction_available = false;
    m_current.output.clear();
    m_requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_current.execution_id = m_requestId.toStdString();
    m_readBuffer.clear();
    m_workerAuthenticated = false;
    m_requestSent = false;
    m_terminal = false;

    m_server.close();
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    const QString socketName = QDir(runtime).filePath(
        QStringLiteral("worker-%1.sock").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    if (!m_server.listen(socketName)) {
        setTerminal(SystemUpdateExecutionState::failed,
                    QStringLiteral("建立受限 IPC 端点失败：") + m_server.errorString());
        return m_current;
    }

    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
#ifdef COSMOS_PACMAN_WORKER_SESSION_BUS_TEST
    const QString sessionBusAddress = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
    if (!sessionBusAddress.isEmpty())
        environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), sessionBusAddress);
#endif
    m_worker.setProcessEnvironment(environment);
    m_worker.setProgram(m_workerProgram);
    m_worker.setArguments({QStringLiteral("--socket"), m_server.fullServerName()});
    m_handshakeTimer.start();
    publish();
    m_worker.start(QIODevice::ReadWrite);
    return m_current;
}

void SystemUpdateWorkerClient::acceptWorkerConnection()
{
    while (m_server.hasPendingConnections()) {
        QLocalSocket *socket = m_server.nextPendingConnection();
        PeerCredentials peer;
        if (m_terminal || m_socket
            || !peer_credentials(socket->socketDescriptor(), peer)
            || peer.uid != ::getuid() || peer.pid != m_worker.processId()) {
            socket->disconnectFromServer();
            socket->deleteLater();
            if (!m_terminal)
                setTerminal(SystemUpdateExecutionState::blocked,
                            QStringLiteral("IPC 对端 UID/PID 与本次启动的 worker 不匹配；拒绝事务。"));
            m_server.close();
            if (m_worker.state() != QProcess::NotRunning)
                m_worker.terminate();
            continue;
        }
        m_socket = socket;
        m_socket->setReadBufferSize(kMaximumResultBytes);
        connect(m_socket, &QLocalSocket::readyRead, this,
                [this] { readWorkerMessages(); });
        connect(m_socket, &QLocalSocket::disconnected, this, [this] {
            if (!m_terminal && m_requestSent)
                setTerminal(SystemUpdateExecutionState::outcome_unknown,
                            QStringLiteral("worker IPC 断开且未收到终态；事务结果未知，禁止自动重试。"));
        });
    }
}

bool SystemUpdateWorkerClient::validateWorkerMessage(const QByteArray &line,
                                                     const QJsonObject &object) const
{
    Q_UNUSED(line)
    const QString type = object.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("hello")) {
        return has_exact_keys(object, {"schema", "type", "pid"})
            && object.value(QStringLiteral("schema")).toInt() == 1
            && object.value(QStringLiteral("pid")).toInteger() == m_worker.processId();
    }
    if (type != QStringLiteral("result")
        || !has_exact_keys(object, {"schema", "type", "requestId", "runId",
                                    "planFingerprint", "preflightId", "state",
                                    "executorAvailable", "permissionState",
                                    "interactionAvailable", "brokerPreflightStatus",
                                    "brokerPreflightDetail", "brokerPreflightCheckedAtUtc",
                                    "brokerPreflightEvidenceDigest",
                                    "brokerPreflightBlockedCount",
                                    "brokerPreflightUnknownCount", "detail", "output"}))
        return false;
    const QString brokerPreflightStatus = object.value(
        QStringLiteral("brokerPreflightStatus")).toString();
    const QString brokerPreflightDigest = object.value(
        QStringLiteral("brokerPreflightEvidenceDigest")).toString();
    static const QRegularExpression digestPattern(QStringLiteral("^[a-f0-9]{64}$"));
    return object.value(QStringLiteral("schema")).toInt() == 1
        && object.value(QStringLiteral("requestId")).toString() == m_requestId
        && object.value(QStringLiteral("runId")).toString()
            == QString::fromStdString(m_preparation.result.run_id)
        && object.value(QStringLiteral("planFingerprint")).toString()
            == QString::fromStdString(m_preparation.result.plan_fingerprint)
        && object.value(QStringLiteral("preflightId")).toString()
            == QString::fromStdString(m_preparation.result.preflight_id)
        && parse_state(object.value(QStringLiteral("state")).toString()).has_value()
        && object.value(QStringLiteral("executorAvailable")).isBool()
        && object.value(QStringLiteral("permissionState")).isString()
        && object.value(QStringLiteral("interactionAvailable")).isBool()
        && (brokerPreflightStatus == QStringLiteral("not_checked")
            || brokerPreflightStatus == QStringLiteral("passed")
            || brokerPreflightStatus == QStringLiteral("blocked")
            || brokerPreflightStatus == QStringLiteral("unknown"))
        && object.value(QStringLiteral("brokerPreflightDetail")).isString()
        && object.value(QStringLiteral("brokerPreflightDetail")).toString().size() <= 8192
        && object.value(QStringLiteral("brokerPreflightCheckedAtUtc")).isString()
        && object.value(QStringLiteral("brokerPreflightCheckedAtUtc")).toString().size() <= 64
        && object.value(QStringLiteral("brokerPreflightEvidenceDigest")).isString()
        && (brokerPreflightDigest.isEmpty()
            || digestPattern.match(brokerPreflightDigest).hasMatch())
        && (brokerPreflightStatus == QStringLiteral("not_checked")
            ? (brokerPreflightDigest.isEmpty()
               && object.value(QStringLiteral("brokerPreflightCheckedAtUtc")).toString().isEmpty())
            : (!brokerPreflightDigest.isEmpty()
               && !object.value(QStringLiteral("brokerPreflightCheckedAtUtc")).toString().isEmpty()))
        && object.value(QStringLiteral("brokerPreflightBlockedCount")).isDouble()
        && object.value(QStringLiteral("brokerPreflightBlockedCount")).toInt(-1) >= 0
        && object.value(QStringLiteral("brokerPreflightUnknownCount")).isDouble()
        && object.value(QStringLiteral("brokerPreflightUnknownCount")).toInt(-1) >= 0
        && object.value(QStringLiteral("detail")).isString()
        && object.value(QStringLiteral("output")).isArray();
}

void SystemUpdateWorkerClient::readWorkerMessages()
{
    if (!m_socket)
        return;
    m_readBuffer.append(m_socket->readAll());
    while (true) {
        const qsizetype newline = m_readBuffer.indexOf('\n');
        if (newline < 0) {
            if (m_readBuffer.size() > kMaximumResultBytes) {
                setTerminal(SystemUpdateExecutionState::outcome_unknown,
                            QStringLiteral("worker IPC 响应超过长度上限；事务结果未知。"));
                m_worker.terminate();
            }
            return;
        }
        if (newline > kMaximumResultBytes) {
            setTerminal(SystemUpdateExecutionState::outcome_unknown,
                        QStringLiteral("worker IPC 响应超过长度上限；事务结果未知。"));
            m_worker.terminate();
            return;
        }
        const QByteArray line = m_readBuffer.left(newline);
        m_readBuffer.remove(0, newline + 1);
        const QJsonDocument document = QJsonDocument::fromJson(line);
        if (!document.isObject() || !validateWorkerMessage(line, document.object())) {
            setTerminal(SystemUpdateExecutionState::outcome_unknown,
                        QStringLiteral("worker IPC 响应格式或事务身份不匹配；结果未知，禁止重试。"));
            m_worker.terminate();
            return;
        }
        const QJsonObject object = document.object();
        if (object.value(QStringLiteral("type")).toString() == QStringLiteral("hello")) {
            if (m_workerAuthenticated) {
                setTerminal(SystemUpdateExecutionState::outcome_unknown,
                            QStringLiteral("worker 重放了握手消息；事务结果未知。"));
                m_worker.terminate();
                return;
            }
            m_workerAuthenticated = true;
            m_handshakeTimer.stop();
            sendExecuteRequest();
            continue;
        }

        const auto state = parse_state(object.value(QStringLiteral("state")).toString());
        if (!state) {
            setTerminal(SystemUpdateExecutionState::outcome_unknown,
                        QStringLiteral("worker 返回未知状态；事务结果未知。"));
            return;
        }
        const QString brokerPreflightStatus = object.value(
            QStringLiteral("brokerPreflightStatus")).toString();
        const QString brokerPreflightDigest = object.value(
            QStringLiteral("brokerPreflightEvidenceDigest")).toString();
        const QJsonArray output = object.value(QStringLiteral("output")).toArray();
        for (const QJsonValue &item : output) {
            if (!item.isString() || m_current.output.size() >= kMaximumOutputEntries) {
                setTerminal(SystemUpdateExecutionState::outcome_unknown,
                            QStringLiteral("worker 输出字段非法或超过条目上限；结果未知。"));
                m_worker.terminate();
                return;
            }
            m_current.output.push_back(item.toString().toStdString());
        }
        m_current.state = *state;
        m_current.executor_available = object.value(QStringLiteral("executorAvailable")).toBool();
        m_current.permission_state = object.value(QStringLiteral("permissionState")).toString().toStdString();
        m_current.interaction_available = object.value(QStringLiteral("interactionAvailable")).toBool();
        m_current.broker_preflight_status = brokerPreflightStatus.toStdString();
        m_current.broker_preflight_detail = object.value(
            QStringLiteral("brokerPreflightDetail")).toString().toStdString();
        m_current.broker_preflight_checked_at_utc = object.value(
            QStringLiteral("brokerPreflightCheckedAtUtc")).toString().toStdString();
        m_current.broker_preflight_evidence_digest = brokerPreflightDigest.toStdString();
        m_current.broker_preflight_blocked_count = static_cast<std::size_t>(
            object.value(QStringLiteral("brokerPreflightBlockedCount")).toInt());
        m_current.broker_preflight_unknown_count = static_cast<std::size_t>(
            object.value(QStringLiteral("brokerPreflightUnknownCount")).toInt());
        m_current.detail = object.value(QStringLiteral("detail")).toString().toStdString();
        m_requestSent = true;
        m_terminal = is_terminal(m_current.state);
        publish();
        if (m_terminal)
            sendControlMessage(QStringLiteral("ack"));
    }
}

void SystemUpdateWorkerClient::sendExecuteRequest()
{
    if (m_terminal || !m_socket || !m_workerAuthenticated || m_requestSent)
        return;
    const SystemUpdateCommand &command = *m_preparation.command;
    QJsonObject request{{QStringLiteral("schema"), 1},
                        {QStringLiteral("type"), QStringLiteral("execute")},
                        {QStringLiteral("requestId"), m_requestId},
                        {QStringLiteral("runId"), QString::fromStdString(m_current.run_id)},
                        {QStringLiteral("planFingerprint"),
                         QString::fromStdString(m_current.plan_fingerprint)},
                        {QStringLiteral("preflightId"), QString::fromStdString(m_current.preflight_id)},
                        {QStringLiteral("route"), route_name(command.route)},
                        {QStringLiteral("capability"), m_testCapability}};
    if (!write_frame(*m_socket, request, kMaximumRequestBytes)) {
        setTerminal(SystemUpdateExecutionState::failed,
                    QStringLiteral("无法发送事务 IPC 请求；未启动事务。"));
        return;
    }
    m_requestSent = true;
}

void SystemUpdateWorkerClient::sendControlMessage(const QString &type, const QString &line)
{
    if (!m_socket || m_requestId.isEmpty())
        return;
    QJsonObject object{{QStringLiteral("schema"), 1},
                       {QStringLiteral("type"), type},
                       {QStringLiteral("requestId"), m_requestId}};
    if (type == QStringLiteral("input"))
        object.insert(QStringLiteral("line"), line);
    write_frame(*m_socket, object, kMaximumRequestBytes);
}

bool SystemUpdateWorkerClient::sendInputLine(const QString &line)
{
    if (m_current.state != SystemUpdateExecutionState::running
        || !m_current.interaction_available || line.isEmpty()
        || line.toUtf8().size() > kMaximumInputBytes || line.contains(QChar::Null))
        return false;
    for (const QChar character : line) {
        if (character.category() == QChar::Other_Control)
            return false;
    }
    sendControlMessage(QStringLiteral("input"), line);
    return m_socket != nullptr && m_socket->state() == QLocalSocket::ConnectedState;
}

SystemUpdateCancellationDisposition SystemUpdateWorkerClient::requestCancellation()
{
    if (!active())
        return SystemUpdateCancellationDisposition::not_running;
    sendControlMessage(QStringLiteral("cancel"));
    return SystemUpdateCancellationDisposition::cannot_reliably_cancel;
}

bool SystemUpdateWorkerClient::active() const
{
    return m_worker.state() != QProcess::NotRunning;
}

const SystemUpdateExecutionResult &SystemUpdateWorkerClient::currentResult() const
{
    return m_current;
}

void SystemUpdateWorkerClient::publish()
{
    if (m_observer)
        m_observer(m_current);
}

void SystemUpdateWorkerClient::setTerminal(SystemUpdateExecutionState state,
                                           const QString &detail)
{
    m_current.state = state;
    m_current.executor_available = false;
    m_current.interaction_available = false;
    m_current.detail = detail.toStdString();
    m_terminal = true;
    publish();
}

int run_system_update_worker(const QString &socketName)
{
    const pid_t parentPid = ::getppid();
    if (parentPid <= 1)
        return 2;
    struct sigaction action {};
    action.sa_handler = record_parent_signal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    if (::sigaction(SIGTERM, &action, nullptr) != 0)
        return 3;
    g_parentPid = parentPid;
    if (::prctl(PR_SET_PDEATHSIG, SIGTERM) != 0 || ::getppid() != parentPid)
        return 4;

    QLocalSocket socket;
    socket.connectToServer(socketName, QIODevice::ReadWrite);
    if (!socket.waitForConnected(kWorkerHandshakeTimeoutMs))
        return 5;
    PeerCredentials peer;
    if (!peer_credentials(socket.socketDescriptor(), peer)
        || peer.uid != ::getuid() || peer.pid != parentPid)
        return 6;

    QCoreApplication *application = QCoreApplication::instance();
    if (!application)
        return 7;
    WorkerSession session(&socket, execution_runtime_directory(socketName), application);
    return application->exec();
}

} // namespace ecosystem::inventory::pacman
