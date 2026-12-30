#pragma once

#include "pacman_update_execution.hpp"

#include <QDBusConnection>
#include <QDBusContext>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <functional>
#include <cstddef>
#include <memory>
#include <optional>

namespace ecosystem::inventory::pacman {

inline constexpr auto kSystemUpdateBrokerBusName =
    "org.cosmos.SoftwareVersionManager1";
inline constexpr auto kSystemUpdateBrokerObjectPath =
    "/org/cosmos/SoftwareVersionManager1";
inline constexpr auto kSystemUpdateBrokerInterface =
    "org.cosmos.SoftwareVersionManager1";
inline constexpr auto kSystemUpdatePolkitAction =
    "org.cosmos.SoftwareVersionManager.system-update";

struct SystemUpdateBrokerRequest {
    QString request_id;
    QString run_id;
    QString plan_fingerprint;
    QString preflight_id;
    QString route;
    // Set by the Broker from the authenticated D-Bus peer, never from IPC data.
    uint caller_uid = 0;
};

struct SystemUpdateBrokerPeer {
    QString bus_name;
    uint uid = 0;
    uint pid = 0;
};

struct SystemUpdateBrokerPreflight {
    PreflightCheckStatus status = PreflightCheckStatus::unknown;
    QString detail;
    std::size_t blocked_count = 0;
    std::size_t unknown_count = 0;
    QString checked_at_utc;
    QString evidence_digest;
};

struct SystemUpdateBrokerReadiness {
    bool task_authorization_available = false;
    bool privileged_executor_available = false;
    QString task_authorization_detail;
    QString privileged_executor_detail;
};

using SystemUpdateBrokerPreflightVerifier =
    std::function<SystemUpdateBrokerPreflight(const SystemUpdateBrokerRequest &)>;
using SystemUpdateBrokerAuthorizationFactory =
    std::function<std::shared_ptr<SystemUpdateTaskAuthorizationProvider>(
        const SystemUpdateBrokerPeer &, const SystemUpdateBrokerRequest &)>;

class SystemUpdateBrokerService final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.cosmos.SoftwareVersionManager1")

public:
    SystemUpdateBrokerService(
        QDBusConnection bus, QString state_directory,
        SystemUpdateBrokerPreflightVerifier preflight_verifier,
        SystemUpdateBrokerAuthorizationFactory authorization_factory,
        SystemUpdateExecutablePolicy executable_policy =
            production_system_update_executable_policy(),
        QObject *parent = nullptr);
    ~SystemUpdateBrokerService() override;

    bool registerOnBus(QString *error = nullptr);

public slots:
    QVariantMap StartSystemUpdate(const QString &requestId, const QString &runId,
                                  const QString &planFingerprint,
                                  const QString &preflightId, const QString &route);
    QVariantMap GetExecutionReadiness(const QString &route);
    QVariantMap SendInput(const QString &requestId, const QString &line);
    QVariantMap RequestCancellation(const QString &requestId);
    QVariantMap GetTaskStatus(const QString &requestId);
    QVariantMap AcknowledgeFailedTransaction(const QString &requestId);

private:
    class Journal;

    std::optional<SystemUpdateBrokerPeer> callerPeer() const;
    QVariantMap failure(const QString &state, const QString &detail,
                        const QString &permission = QStringLiteral("not_requested")) const;
    void publish(const SystemUpdateExecutionResult &result);
    bool requestBelongsToCaller(const QString &requestId,
                                const SystemUpdateBrokerPeer &peer) const;

    QDBusConnection m_bus;
    QString m_stateDirectory;
    SystemUpdateBrokerPreflightVerifier m_preflightVerifier;
    SystemUpdateBrokerAuthorizationFactory m_authorizationFactory;
    SystemUpdateExecutablePolicy m_executablePolicy;
    std::unique_ptr<Journal> m_journal;
    int m_transactionLockFd = -1;
    std::unique_ptr<SystemUpdateProcessExecutor> m_executor;
    SystemUpdateExecutionResult m_activeResult;
    QString m_activeRequestId;
    QString m_activeTransactionKey;
    QString m_activeBusName;
    uint m_activeUid = 0;
    uint m_activePid = 0;
};

std::shared_ptr<SystemUpdateTaskAuthorizationProvider>
make_polkit_system_update_authorization_provider(
    const SystemUpdateBrokerPeer &peer, const SystemUpdateBrokerRequest &request);

SystemUpdateBrokerReadiness inspect_system_update_broker_readiness(
    const QString &route, const SystemUpdateExecutablePolicy &policy,
    bool authorization_provider_configured, uint broker_uid);

SystemUpdateBrokerPreflight production_system_update_broker_preflight(
    const SystemUpdateBrokerRequest &request);
SystemUpdateBrokerPreflight verify_system_update_broker_evidence(
    const SystemUpdateBrokerRequest &request,
    const ecosystem::core::CoreSnapshot &snapshot,
    const SystemUpdatePreflightFacts &facts);

} // namespace ecosystem::inventory::pacman
