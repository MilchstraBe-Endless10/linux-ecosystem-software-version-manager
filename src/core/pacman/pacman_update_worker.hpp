#pragma once

#include "pacman_update_execution.hpp"

#include <QByteArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>

namespace ecosystem::inventory::pacman {

// GUI-side client. The request carries a route and transaction identity only;
// the worker owns the manager command and will fail closed without a trusted
// operating-system authorization service.
class SystemUpdateWorkerClient final : public QObject {
public:
    explicit SystemUpdateWorkerClient(QString workerProgram = {},
                                      QString runtimeDirectory = {},
                                      QString testCapability = {},
                                      QObject *parent = nullptr);
    ~SystemUpdateWorkerClient() override;

    SystemUpdateExecutionResult start(
        const SystemUpdateExecutionPreparation &preparation,
        const SystemUpdateExecutionObserver &observer = {});
    bool sendInputLine(const QString &line);
    SystemUpdateCancellationDisposition requestCancellation();
    bool active() const;
    const SystemUpdateExecutionResult &currentResult() const;

private:
    void acceptWorkerConnection();
    void readWorkerMessages();
    void sendExecuteRequest();
    void sendControlMessage(const QString &type, const QString &line = {});
    void publish();
    void setTerminal(SystemUpdateExecutionState state, const QString &detail);
    bool validateWorkerMessage(const QByteArray &line, const QJsonObject &object) const;

    QString m_workerProgram;
    QString m_runtimeDirectory;
    QString m_testCapability;
    QLocalServer m_server;
    QLocalSocket *m_socket = nullptr;
    QProcess m_worker;
    QTimer m_handshakeTimer;
    QByteArray m_readBuffer;
    QString m_requestId;
    SystemUpdateExecutionPreparation m_preparation;
    SystemUpdateExecutionResult m_current;
    SystemUpdateExecutionObserver m_observer;
    bool m_workerAuthenticated = false;
    bool m_requestSent = false;
    bool m_terminal = false;
};

// Entry point shared by the production worker and the test-only worker build.
int run_system_update_worker(const QString &socketName);

} // namespace ecosystem::inventory::pacman
