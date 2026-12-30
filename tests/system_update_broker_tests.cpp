#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <cerrno>
#include <signal.h>
#include <unistd.h>

namespace {

const QString kService = QStringLiteral("org.cosmos.SoftwareVersionManager1");
const QString kPath = QStringLiteral("/org/cosmos/SoftwareVersionManager1");
const QString kInterface = QStringLiteral("org.cosmos.SoftwareVersionManager1");

struct Request {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString run = QStringLiteral("broker-fixture-run");
    QString fingerprint = QString(64, QLatin1Char('a'));
    QString preflight = QStringLiteral("broker-fixture-preflight");
    QString route = QStringLiteral("pacman_full_system");
};

class BrokerProcess final : public QProcess {
public:
    ~BrokerProcess() override
    {
        if (state() != QProcess::NotRunning) {
            terminate();
            if (!waitForFinished(1000)) {
                kill();
                waitForFinished(1000);
            }
        }
    }
};

QDBusInterface interfaceFor(const QDBusConnection &bus)
{
    return QDBusInterface(kService, kPath, kInterface, bus);
}

QVariantMap callStart(const QDBusConnection &bus, const Request &request)
{
    QDBusInterface interface = interfaceFor(bus);
    const QDBusReply<QVariantMap> reply = interface.call(
        QStringLiteral("StartSystemUpdate"), request.id, request.run,
        request.fingerprint, request.preflight, request.route);
    return reply.isValid() ? reply.value()
                           : QVariantMap{{QStringLiteral("state"), QStringLiteral("dbus_error")},
                                         {QStringLiteral("detail"), reply.error().message()}};
}

QVariantMap callStatus(const QDBusConnection &bus, const QString &requestId)
{
    QDBusInterface interface = interfaceFor(bus);
    const QDBusReply<QVariantMap> reply = interface.call(
        QStringLiteral("GetTaskStatus"), requestId);
    return reply.isValid() ? reply.value() : QVariantMap{};
}

QString stateOf(const QVariantMap &map)
{
    return map.value(QStringLiteral("state")).toString();
}

bool waitForState(const QString &requestId, const QString &expected,
                  QVariantMap *last = nullptr)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 5000) {
        const QVariantMap status = callStatus(QDBusConnection::sessionBus(), requestId);
        if (last)
            *last = status;
        if (stateOf(status) == expected)
            return true;
        QTest::qWait(40);
    }
    return false;
}

} // namespace

class SystemUpdateBrokerTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(QDBusConnection::sessionBus().isConnected());
    }

    void preflightUnknownDoesNotRequestAuthorization()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("unknown")));

        Request request;
        const QVariantMap result = callStart(QDBusConnection::sessionBus(), request);
        QCOMPARE(stateOf(result), QStringLiteral("unknown"));
        QVERIFY(result.value(QStringLiteral("detail")).toString()
                    .contains(QStringLiteral("unknown")));
        QVERIFY(!QFile::exists(stateDirectory.filePath(QStringLiteral("authorization-calls"))));

        request.route = QStringLiteral("arbitrary-command");
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), request)),
                 QStringLiteral("blocked"));
        stopService(service);
    }

    void deniedGrantDoesNotLaunchAndCannotReplay()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("deny"),
                             QStringLiteral("pass")));

        Request request;
        const QVariantMap result = callStart(QDBusConnection::sessionBus(), request);
        QCOMPARE(stateOf(result), QStringLiteral("blocked"));
        QCOMPARE(result.value(QStringLiteral("permissionState")).toString(),
                 QStringLiteral("denied"));
        QVERIFY(result.value(QStringLiteral("output")).toList().isEmpty());
        QCOMPARE(lineCount(stateDirectory.filePath(QStringLiteral("authorization-calls"))), 1);

        Request replay = request;
        replay.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), replay)),
                 QStringLiteral("blocked"));
        QCOMPARE(lineCount(stateDirectory.filePath(QStringLiteral("authorization-calls"))), 1);

        Request reusedId = request;
        reusedId.fingerprint = QString(64, QLatin1Char('b'));
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), reusedId)),
                 QStringLiteral("blocked"));
        QCOMPARE(lineCount(stateDirectory.filePath(QStringLiteral("authorization-calls"))), 1);
        stopService(service);
    }

    void disconnectedCallerDuringAuthorizationCannotLaunch()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass"), 1000));

        Request request;
        BrokerProcess client;
        client.setProgram(QStringLiteral(PACMAN_BROKER_CLIENT_FIXTURE));
        client.setArguments({request.id, request.run, request.fingerprint,
                             request.preflight, request.route});
        client.start();
        QVERIFY(client.waitForStarted(3000));

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 2000
               && lineCount(stateDirectory.filePath(QStringLiteral("authorization-calls"))) == 0)
            QTest::qWait(10);
        QCOMPARE(lineCount(stateDirectory.filePath(QStringLiteral("authorization-calls"))), 1);
        client.terminate();
        QVERIFY(client.waitForFinished(3000));

        QVariantMap finalStatus;
        const bool denied = waitForState(request.id, QStringLiteral("denied"), &finalStatus);
        QVERIFY2(denied, qPrintable(finalStatus.value(QStringLiteral("state")).toString()
                                   + QStringLiteral(": ")
                                   + finalStatus.value(QStringLiteral("detail")).toString()));
        QVERIFY(finalStatus.value(QStringLiteral("output")).toStringList().isEmpty());
        QCOMPARE(finalStatus.value(QStringLiteral("permissionState")).toString(),
                 QStringLiteral("denied"));
        stopService(service);
    }

    void authorizedFixtureRunsThroughBrokerAndPersistsStatus()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));

        Request request;
        const QVariantMap started = callStart(QDBusConnection::sessionBus(), request);
        QVERIFY(stateOf(started) == QStringLiteral("starting")
                || stateOf(started) == QStringLiteral("running"));

        // A second bus connection represents a second independent client.
        const QString connectionName = QStringLiteral("broker-test-")
            + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QDBusConnection secondClient = QDBusConnection::connectToBus(
            QDBusConnection::SessionBus, connectionName);
        QVERIFY(secondClient.isConnected());

        const QDBusReply<QVariantMap> hostileInput = interfaceFor(secondClient).call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("fail"));
        QVERIFY(hostileInput.isValid());
        QCOMPARE(stateOf(hostileInput.value()), QStringLiteral("blocked"));
        const QDBusReply<QVariantMap> hostileCancellation = interfaceFor(secondClient).call(
            QStringLiteral("RequestCancellation"), request.id);
        QVERIFY(hostileCancellation.isValid());
        QCOMPARE(stateOf(hostileCancellation.value()), QStringLiteral("blocked"));

        Request concurrent;
        concurrent.run = QStringLiteral("broker-fixture-run-2");
        concurrent.fingerprint = QString(64, QLatin1Char('b'));
        concurrent.preflight = QStringLiteral("broker-fixture-preflight-2");
        QCOMPARE(stateOf(callStart(secondClient, concurrent)), QStringLiteral("blocked"));
        QDBusConnection::disconnectFromBus(connectionName);

        // The initial reply may still be "starting" after the second client's
        // calls. The fixture process accepts input only after it is running.
        QVERIFY(waitForState(request.id, QStringLiteral("running")));
        const QDBusReply<QVariantMap> input = interfaceFor(QDBusConnection::sessionBus()).call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("continue"));
        QVERIFY(input.isValid());
        QCOMPARE(input.value().value(QStringLiteral("detail")).toString(),
                 QStringLiteral("输入已传递给当前事务。"));
        QVariantMap finalStatus;
        QVERIFY(waitForState(request.id, QStringLiteral("succeeded"), &finalStatus));
        const QStringList output = finalStatus.value(QStringLiteral("output")).toStringList();
        QVERIFY(output.join(QLatin1Char('\n')).contains(QStringLiteral("PROCESS_FIXTURE: completed")));
        QCOMPARE(lineCount(stateDirectory.filePath(QStringLiteral("authorization-calls"))), 1);

        Request replay = request;
        replay.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), replay)),
                 QStringLiteral("blocked"));
        stopService(service);

        BrokerProcess restarted;
        QVERIFY(startService(restarted, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));
        const QVariantMap recovered = callStatus(QDBusConnection::sessionBus(), request.id);
        QCOMPARE(stateOf(recovered), QStringLiteral("succeeded"));
        stopService(restarted);
    }

    void failedFixtureResultIsPersistedAndBlocksBlindRetry()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));

        Request request;
        const QVariantMap started = callStart(QDBusConnection::sessionBus(), request);
        QVERIFY(stateOf(started) == QStringLiteral("starting")
                || stateOf(started) == QStringLiteral("running"));
        QVERIFY(waitForState(request.id, QStringLiteral("running")));
        const QDBusReply<QVariantMap> input = interfaceFor(QDBusConnection::sessionBus()).call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("fail"));
        QVERIFY(input.isValid());
        QVariantMap finalStatus;
        QVERIFY(waitForState(request.id, QStringLiteral("failed"), &finalStatus));
        QVERIFY(finalStatus.value(QStringLiteral("detail")).toString()
                    .contains(QStringLiteral("非零状态码")));
        QVERIFY(finalStatus.value(QStringLiteral("output")).toStringList().join(
                    QLatin1Char('\n')).contains(QStringLiteral("operation failed")));

        Request followup;
        followup.run = QStringLiteral("broker-fixture-run-2");
        followup.fingerprint = QString(64, QLatin1Char('b'));
        followup.preflight = QStringLiteral("broker-fixture-preflight-2");
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), followup)),
                 QStringLiteral("outcome_unknown"));
        stopService(service);
    }

    void journalWriteFailureKeepsTaskOutcomeUnknown()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));

        Request request;
        const QVariantMap started = callStart(QDBusConnection::sessionBus(), request);
        QVERIFY(stateOf(started) == QStringLiteral("starting")
                || stateOf(started) == QStringLiteral("running"));
        QVERIFY(waitForState(request.id, QStringLiteral("running")));
        QVERIFY(QFile::setPermissions(stateDirectory.path(),
            QFileDevice::ReadOwner | QFileDevice::ExeOwner));

        const QDBusReply<QVariantMap> input = interfaceFor(QDBusConnection::sessionBus()).call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("continue"));
        QVERIFY(input.isValid());
        QVariantMap finalStatus;
        QVERIFY(waitForState(request.id, QStringLiteral("outcome_unknown"), &finalStatus));
        QVERIFY(finalStatus.value(QStringLiteral("detail")).toString()
                    .contains(QStringLiteral("日志写入失败")));

        QVERIFY(QFile::setPermissions(stateDirectory.path(),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        stopService(service);

        BrokerProcess restarted;
        QVERIFY(startService(restarted, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));
        QCOMPARE(stateOf(callStatus(QDBusConnection::sessionBus(), request.id)),
                 QStringLiteral("outcome_unknown"));
        Request followup;
        followup.run = QStringLiteral("broker-fixture-run-2");
        followup.fingerprint = QString(64, QLatin1Char('b'));
        followup.preflight = QStringLiteral("broker-fixture-preflight-2");
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), followup)),
                 QStringLiteral("outcome_unknown"));
        stopService(restarted);
    }

    void brokerRestartMarksActiveTaskUnknownAndBlocksNewWork()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));

        Request request;
        const QVariantMap started = callStart(QDBusConnection::sessionBus(), request);
        QVERIFY(stateOf(started) == QStringLiteral("starting")
                || stateOf(started) == QStringLiteral("running"));
        QVariantMap active;
        QVERIFY(waitForState(request.id, QStringLiteral("running"), &active));
        QElapsedTimer outputTimer;
        outputTimer.start();
        while (outputTimer.elapsed() < 2000
               && !active.value(QStringLiteral("output")).toStringList().join(
                   QLatin1Char('\n')).contains(QStringLiteral("PROCESS_FIXTURE_PID:"))) {
            active = callStatus(QDBusConnection::sessionBus(), request.id);
            QTest::qWait(25);
        }
        const QString joinedOutput = active.value(QStringLiteral("output")).toStringList()
            .join(QLatin1Char('\n'));
        QVERIFY(joinedOutput.contains(QStringLiteral("PROCESS_FIXTURE_PID:")));
        const QString pidText = joinedOutput.section(QStringLiteral("PROCESS_FIXTURE_PID:"),
                                                      1, 1).section(QLatin1Char('\n'), 0, 0).trimmed();
        bool pidValid = false;
        const qint64 fixturePid = pidText.toLongLong(&pidValid);
        QVERIFY(pidValid && fixturePid > 0);

        service.kill();
        QVERIFY(service.waitForFinished(3000));
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));
        const QVariantMap recovered = callStatus(QDBusConnection::sessionBus(), request.id);
        QCOMPARE(stateOf(recovered), QStringLiteral("outcome_unknown"));
        Request newRequest;
        newRequest.run = QStringLiteral("broker-fixture-run-2");
        newRequest.fingerprint = QString(64, QLatin1Char('b'));
        newRequest.preflight = QStringLiteral("broker-fixture-preflight-2");
        QCOMPARE(stateOf(callStart(QDBusConnection::sessionBus(), newRequest)),
                 QStringLiteral("outcome_unknown"));

        // The only child in this test is the temporary, unprivileged fixture.
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 1500 && ::kill(static_cast<pid_t>(fixturePid), 0) == 0)
            QTest::qWait(25);
        const bool childExited = ::kill(static_cast<pid_t>(fixturePid), 0) != 0
            && errno == ESRCH;
        if (!childExited && ::kill(static_cast<pid_t>(fixturePid), 0) == 0)
            ::kill(static_cast<pid_t>(fixturePid), SIGTERM);
        QVERIFY2(childExited, "fixture child survived Broker termination");
        stopService(service);
    }

    void sendInputValidatesTextAndRefusesAfterTerminal()
    {
        QTemporaryDir stateDirectory;
        QVERIFY(stateDirectory.isValid());
        BrokerProcess service;
        QVERIFY(startService(service, stateDirectory.path(), QStringLiteral("allow"),
                             QStringLiteral("pass")));

        Request request;
        const QVariantMap started = callStart(QDBusConnection::sessionBus(), request);
        QVERIFY(stateOf(started) == QStringLiteral("starting")
                || stateOf(started) == QStringLiteral("running"));
        QVERIFY(waitForState(request.id, QStringLiteral("running")));

        QDBusInterface interface = interfaceFor(QDBusConnection::sessionBus());
        const QDBusReply<QVariantMap> newline = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("bad\nline"));
        QVERIFY(newline.isValid());
        QCOMPARE(stateOf(newline.value()), QStringLiteral("blocked"));
        QVERIFY(newline.value().value(QStringLiteral("detail")).toString()
                    .contains(QStringLiteral("换行")));

        const QDBusReply<QVariantMap> carriageReturn = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("bad\rline"));
        QVERIFY(carriageReturn.isValid());
        QCOMPARE(stateOf(carriageReturn.value()), QStringLiteral("blocked"));

        const QDBusReply<QVariantMap> oversized = interface.call(
            QStringLiteral("SendInput"), request.id, QString(5000, QLatin1Char('x')));
        QVERIFY(oversized.isValid());
        QCOMPARE(stateOf(oversized.value()), QStringLiteral("blocked"));

        const QDBusReply<QVariantMap> wrongIdentity = interface.call(
            QStringLiteral("SendInput"), QStringLiteral("other-request"),
            QStringLiteral("continue"));
        QVERIFY(wrongIdentity.isValid());
        QCOMPARE(stateOf(wrongIdentity.value()), QStringLiteral("blocked"));

        const QDBusReply<QVariantMap> echo = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("echo"));
        QVERIFY(echo.isValid());
        QCOMPARE(stateOf(echo.value()), QStringLiteral("running"));
        const QString chinese = QStringLiteral("中文输入：确认继续 ✓");
        const QDBusReply<QVariantMap> chineseReply = interface.call(
            QStringLiteral("SendInput"), request.id, chinese);
        QVERIFY(chineseReply.isValid());
        QCOMPARE(stateOf(chineseReply.value()), QStringLiteral("running"));
        const QDBusReply<QVariantMap> duplicateFirst = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("duplicate-line"));
        QVERIFY(duplicateFirst.isValid());
        const QDBusReply<QVariantMap> duplicateSecond = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("duplicate-line"));
        QVERIFY(duplicateSecond.isValid());
        const QDBusReply<QVariantMap> finish = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("continue"));
        QVERIFY(finish.isValid());

        QVariantMap finalStatus;
        QVERIFY(waitForState(request.id, QStringLiteral("succeeded"), &finalStatus));
        const QString joined = finalStatus.value(QStringLiteral("output")).toStringList()
            .join(QLatin1Char('\n'));
        QVERIFY(joined.contains(QStringLiteral("PROCESS_FIXTURE_ECHO:") + chinese));
        QCOMPARE(joined.count(QStringLiteral("PROCESS_FIXTURE_ECHO:duplicate-line")), 2);
        QVERIFY(!joined.contains(QStringLiteral("PROCESS_FIXTURE_ECHO:bad")));

        const QDBusReply<QVariantMap> late = interface.call(
            QStringLiteral("SendInput"), request.id, QStringLiteral("after-exit"));
        QVERIFY(late.isValid());
        QCOMPARE(stateOf(late.value()), QStringLiteral("blocked"));
        QCOMPARE(stateOf(callStatus(QDBusConnection::sessionBus(), request.id)),
                 QStringLiteral("succeeded"));
        stopService(service);
    }

private:
    bool startService(QProcess &service, const QString &stateDirectory,
                      const QString &authorization, const QString &preflight,
                      int authorizationDelayMs = 0)
    {
        service.setProgram(QStringLiteral(PACMAN_BROKER_FIXTURE));
        service.setProcessChannelMode(QProcess::ForwardedChannels);
        service.setArguments({QStringLiteral("--state-dir"), stateDirectory,
                              QStringLiteral("--authorization"), authorization,
                              QStringLiteral("--preflight"), preflight});
        if (authorizationDelayMs > 0) {
            QStringList arguments = service.arguments();
            arguments << QStringLiteral("--authorization-delay-ms")
                      << QString::number(authorizationDelayMs);
            service.setArguments(arguments);
        }
        service.start();
        if (!service.waitForStarted(3000))
            return false;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 3000) {
            const QDBusReply<bool> registered = QDBusConnection::sessionBus().interface()
                ->isServiceRegistered(kService);
            if (registered.isValid() && registered.value())
                return true;
            if (service.state() == QProcess::NotRunning)
                return false;
            QTest::qWait(20);
        }
        return false;
    }

    void stopService(QProcess &service)
    {
        if (service.state() != QProcess::NotRunning) {
            service.terminate();
            if (!service.waitForFinished(1500)) {
                service.kill();
                service.waitForFinished(1500);
            }
        }
    }

    int lineCount(const QString &path) const
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            return 0;
        int count = 0;
        while (!file.atEnd()) {
            file.readLine();
            ++count;
        }
        return count;
    }
};

QTEST_GUILESS_MAIN(SystemUpdateBrokerTests)
#include "system_update_broker_tests.moc"
