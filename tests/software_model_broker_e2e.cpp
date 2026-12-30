#include <QCoreApplication>
#include <QAbstractItemModel>
#include <QClipboard>
#include <QDate>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSValue>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSet>
#include <QSignalSpy>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QElapsedTimer>
#include <QTimeZone>

#include "pacman_update_history_store.hpp"

#include <functional>
#include <algorithm>
#include <limits>
#include <memory>
#include <unistd.h>

#ifndef PACMAN_BROKER_FIXTURE_PATH
#error "The SoftwareModel integration test requires the isolated Broker fixture."
#endif
#ifndef PACMAN_PROCESS_FIXTURE_PATH
#error "The SoftwareModel integration test requires the isolated child fixture."
#endif

namespace {

constexpr auto kBrokerService = "org.cosmos.SoftwareVersionManager1";
constexpr auto kNotificationService = "org.freedesktop.Notifications";
constexpr auto kNotificationPath = "/org/freedesktop/Notifications";
constexpr auto kNotificationInterface = "org.freedesktop.Notifications";

class NotificationServiceFixture final : public QDBusVirtualObject {
public:
    bool handleMessage(const QDBusMessage &message,
                       const QDBusConnection &connection) override
    {
        if (message.interface() != QLatin1String(kNotificationInterface))
            return false;
        if (message.member() == QStringLiteral("GetCapabilities")) {
            ++m_capabilityProbeCount;
            return connection.send(message.createReply(QVariant::fromValue(
                QStringList{QStringLiteral("body"), QStringLiteral("body-markup")})));
        }
        if (message.member() != QStringLiteral("Notify"))
            return false;
        ++m_callCount;
        const QList<QVariant> arguments = message.arguments();
        if (arguments.size() == 8) {
            m_lastSummary = arguments.at(3).toString();
            m_lastBody = arguments.at(4).toString();
        }
        if (m_rejectRequests) {
            return connection.send(message.createErrorReply(
                QStringLiteral("org.example.NotificationFixture.Rejected"),
                QStringLiteral("isolated test rejection")));
        }
        return connection.send(message.createReply(QVariant::fromValue<uint>(
            static_cast<uint>(++m_notificationId))));
    }

    QString introspect(const QString &) const override
    {
        return QStringLiteral(
            "<node><interface name='org.freedesktop.Notifications'>"
            "<method name='GetCapabilities'><arg type='as' direction='out'/></method>"
            "<method name='Notify'>"
            "<arg type='s' direction='in'/><arg type='u' direction='in'/>"
            "<arg type='s' direction='in'/><arg type='s' direction='in'/>"
            "<arg type='s' direction='in'/><arg type='as' direction='in'/>"
            "<arg type='a{sv}' direction='in'/><arg type='i' direction='in'/>"
            "<arg type='u' direction='out'/></method>"
            "</interface></node>");
    }

    int callCount() const { return m_callCount; }
    int capabilityProbeCount() const { return m_capabilityProbeCount; }
    QString lastSummary() const { return m_lastSummary; }
    QString lastBody() const { return m_lastBody; }
    void setRejectRequests(bool reject) { m_rejectRequests = reject; }

private:
    int m_callCount = 0;
    int m_capabilityProbeCount = 0;
    int m_notificationId = 0;
    bool m_rejectRequests = false;
    QString m_lastSummary;
    QString m_lastBody;
};

class NotificationServiceGuard final {
public:
    NotificationServiceGuard()
        : m_connection(QDBusConnection::sessionBus())
    {
    }

    bool start()
    {
        return m_connection.registerVirtualObject(
                   QString::fromLatin1(kNotificationPath), &m_service,
                   QDBusConnection::SingleNode)
            && m_connection.registerService(QString::fromLatin1(kNotificationService));
    }

    bool stopService()
    {
        return m_connection.unregisterService(QString::fromLatin1(kNotificationService));
    }

    bool startService()
    {
        return m_connection.registerService(QString::fromLatin1(kNotificationService));
    }

    ~NotificationServiceGuard()
    {
        m_connection.unregisterService(QString::fromLatin1(kNotificationService));
        m_connection.unregisterObject(QString::fromLatin1(kNotificationPath));
    }

    NotificationServiceFixture &service() { return m_service; }

private:
    QDBusConnection m_connection;
    NotificationServiceFixture m_service;
};

class TestIconProvider final : public QQuickImageProvider {
public:
    TestIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &, QSize *size, const QSize &requestedSize) override
    {
        const QSize actual = requestedSize.isEmpty() ? QSize(48, 48) : requestedSize;
        if (size)
            *size = actual;
        QPixmap pixmap(actual);
        pixmap.fill(QColor(QStringLiteral("#d9e2f6")));
        return pixmap;
    }
};

bool waitUntil(const std::function<bool()> &predicate, int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
        if (predicate())
            return true;
        QTest::qWait(20);
    }
    return predicate();
}

QVariantMap installFixture(QObject *model, const QString &scenario)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(
        model, "installPacmanBrokerE2eFixture", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, scenario));
    return invoked ? result : QVariantMap{};
}

QVariantMap installAgentCliPathFixture(QObject *model, const QString &pathValue,
                                       const QString &workingDirectory,
                                       const QString &npmTarget, const QString &uvTarget)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(
        model, "installAgentCliPathFixtureForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, pathValue),
        Q_ARG(QString, workingDirectory), Q_ARG(QString, npmTarget), Q_ARG(QString, uvTarget));
    return invoked ? result : QVariantMap{};
}

QVariantMap installSourceAdapterCenterFixture(QObject *model, bool mismatchedCapture = false)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(
        model, "installSourceAdapterCenterFixtureForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, result), Q_ARG(bool, mismatchedCapture));
    return invoked ? result : QVariantMap{};
}

bool configureFlatpakCandidateQueryFixture(QObject *model, const QString &outcome)
{
    bool configured = false;
    return QMetaObject::invokeMethod(model, "configureFlatpakCandidateQueryFixtureForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, configured), Q_ARG(QString, outcome))
        && configured;
}

QVariantMap flatpakCandidateQueryStats(QObject *model)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(model,
        "flatpakCandidateQueryStatsForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, result));
    return invoked ? result : QVariantMap{};
}

bool configureAdapterRecheckFixture(QObject *model, const QString &adapterId,
                                    const QString &outcome, bool hold = false)
{
    bool configured = false;
    return QMetaObject::invokeMethod(model, "configureAdapterRecheckFixtureForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, configured),
        Q_ARG(QString, adapterId), Q_ARG(QString, outcome), Q_ARG(bool, hold))
        && configured;
}

bool setAdapterRecheckVersionFixture(QObject *model, const QString &adapterId,
                                     const QString &output)
{
    bool configured = false;
    return QMetaObject::invokeMethod(model, "setAdapterRecheckVersionFixtureForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, configured),
        Q_ARG(QString, adapterId), Q_ARG(QString, output)) && configured;
}

int adapterRecheckCalls(QObject *model, const QString &adapterId)
{
    int calls = -1;
    const bool invoked = QMetaObject::invokeMethod(model,
        "adapterRecheckCallCountForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(int, calls), Q_ARG(QString, adapterId));
    return invoked ? calls : -1;
}

int managerVersionProbeCalls(QObject *model, const QString &adapterId)
{
    int calls = -1;
    const bool invoked = QMetaObject::invokeMethod(model,
        "managerVersionProbeCallCountForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(int, calls), Q_ARG(QString, adapterId));
    return invoked ? calls : -1;
}

bool adapterRecheckFixtureStarted(QObject *model)
{
    bool started = false;
    return QMetaObject::invokeMethod(model,
        "adapterRecheckFixtureStartedForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, started)) && started;
}

bool startSourceAdapterRecheck(QObject *model, const QString &adapterId)
{
    bool started = false;
    return QMetaObject::invokeMethod(model, "recheckSourceAdapter",
        Qt::DirectConnection, Q_RETURN_ARG(bool, started), Q_ARG(QString, adapterId))
        && started;
}

void releaseAdapterRecheckFixture(QObject *model)
{
    QMetaObject::invokeMethod(model, "releaseAdapterRecheckFixtureForE2e",
                              Qt::DirectConnection);
}

QVariantMap sourceAdapterById(QObject *model, const QString &adapterId)
{
    for (const QVariant &value : model->property("sourceAdapterItems").toList()) {
        const QVariantMap row = value.toMap();
        if (row.value(QStringLiteral("adapterId")).toString() == adapterId)
            return row;
    }
    return {};
}

bool setSourceAdapterEnabled(QObject *model, const QString &adapterId, bool enabled)
{
    bool result = false;
    return QMetaObject::invokeMethod(model, "setSourceAdapterEnabled",
        Qt::DirectConnection, Q_RETURN_ARG(bool, result),
        Q_ARG(QString, adapterId), Q_ARG(bool, enabled)) && result;
}

bool reloadSourceAdapterEnablementSettings(QObject *model)
{
    bool result = false;
    return QMetaObject::invokeMethod(model, "reloadSourceAdapterEnablementSettingsForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, result)) && result;
}

bool sourceAdapterEnabled(QObject *model, const QString &adapterId)
{
    bool result = false;
    return QMetaObject::invokeMethod(model, "sourceAdapterEnabledForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, result), Q_ARG(QString, adapterId))
        && result;
}

QVariantMap decide(QObject *model, const QVariantMap &fixture,
                   const QString &decision, const QString &runIdOverride = {})
{
    const QVariantMap plan = fixture.value(QStringLiteral("plan")).toMap();
    const QVariantMap preflight = fixture.value(QStringLiteral("preflight")).toMap();
    QVariantMap result;
    const QString runId = runIdOverride.isEmpty()
        ? fixture.value(QStringLiteral("runId")).toString() : runIdOverride;
    const bool invoked = QMetaObject::invokeMethod(
        model, "decidePacmanUpdateConfirmation", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, result),
        Q_ARG(QString, runId),
        Q_ARG(QString, plan.value(QStringLiteral("planFingerprint")).toString()),
        Q_ARG(QString, preflight.value(QStringLiteral("preflightId")).toString()),
        Q_ARG(QString, decision));
    return invoked ? result : QVariantMap{};
}

QVariantMap modelMap(QObject *model, const char *property)
{
    return model->property(property).toMap();
}

QVariantList modelList(QObject *model, const char *property)
{
    return model->property(property).toList();
}

QVariantMap historyForRun(QObject *model, const QString &runId)
{
    for (const QVariant &value : modelList(model, "pacmanUpdateHistory")) {
        const QVariantMap record = value.toMap();
        if (record.value(QStringLiteral("runId")).toString() == runId)
            return record;
    }
    return {};
}

bool setHistoryFilters(QObject *model, const QVariantMap &filters)
{
    bool updated = false;
    return QMetaObject::invokeMethod(model, "setPacmanUpdateHistoryFilters",
        Qt::DirectConnection, Q_RETURN_ARG(bool, updated), Q_ARG(QVariantMap, filters))
        && updated;
}

bool setHistoryRetention(QObject *model, const QVariantMap &settings)
{
    bool updated = false;
    return QMetaObject::invokeMethod(model, "setPacmanHistoryRetentionSettings",
        Qt::DirectConnection, Q_RETURN_ARG(bool, updated), Q_ARG(QVariantMap, settings))
        && updated;
}

QJsonObject storedHistory(const QString &directory, const QString &taskId)
{
    QFile file(QDir(directory).filePath(QStringLiteral("tasks/%1.json").arg(taskId)));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? document.object() : QJsonObject{};
}

bool configureHistory(QObject *model, const QString &directory)
{
    bool configured = false;
    return QMetaObject::invokeMethod(
        model, "configurePacmanHistoryDirectoryForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, configured), Q_ARG(QString, directory)) && configured;
}

bool configureNotificationHistory(QObject *model, const QString &directory)
{
    bool configured = false;
    return QMetaObject::invokeMethod(
        model, "configureNotificationHistoryDirectoryForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, configured), Q_ARG(QString, directory)) && configured;
}

bool projectCandidateNotification(QObject *model, const QString &version,
                                  const QString &runId, int instances = 1)
{
    bool projected = false;
    return QMetaObject::invokeMethod(model, "projectCandidateNotificationForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, projected),
        Q_ARG(QString, version), Q_ARG(QString, runId), Q_ARG(int, instances))
        && projected;
}

bool projectSourceFailureNotification(QObject *model, const QString &runId)
{
    bool projected = false;
    return QMetaObject::invokeMethod(model, "projectSourceFailureNotificationForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, projected), Q_ARG(QString, runId))
        && projected;
}

bool projectMultiSourceNotification(QObject *model, const QString &runId,
                                    const QString &candidateVersion)
{
    bool projected = false;
    return QMetaObject::invokeMethod(model, "projectMultiSourceNotificationForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, projected), Q_ARG(QString, runId),
        Q_ARG(QString, candidateVersion)) && projected;
}

bool projectSourceCheckFailureNotification(QObject *model, const QString &runId)
{
    bool projected = false;
    return QMetaObject::invokeMethod(model,
        "projectSourceCheckFailureNotificationForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, projected), Q_ARG(QString, runId)) && projected;
}

QVariantMap projectNpmQueryNotifications(QObject *model, const QString &version,
                                         const QString &runId,
                                         bool omitExactSourceEvidence = false)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(model,
        "projectNpmQueryNotificationsForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, version),
        Q_ARG(QString, runId), Q_ARG(bool, omitExactSourceEvidence));
    return invoked ? result : QVariantMap{};
}

bool setDesktopNotificationRule(QObject *model, const QString &eventType,
                                const QString &sourceId,
                                const QString &querySourceIdentityId,
                                const QString &instanceId,
                                const QString &action)
{
    bool saved = false;
    return QMetaObject::invokeMethod(model, "setDesktopNotificationRule", Qt::DirectConnection,
        Q_RETURN_ARG(bool, saved), Q_ARG(QString, eventType), Q_ARG(QString, sourceId),
        Q_ARG(QString, querySourceIdentityId), Q_ARG(QString, instanceId),
        Q_ARG(QString, action)) && saved;
}

int notificationIdentityOptionIndex(QQuickItem *combo, const QString &identity)
{
    if (!combo)
        return -1;
    const QVariantList options = combo->property("model").toList();
    for (int index = 0; index < options.size(); ++index) {
        if (options.at(index).toMap().value(QStringLiteral("value")).toString() == identity)
            return index;
    }
    return -1;
}

QVariantList notificationsForVersion(QObject *model, const QString &version)
{
    QVariantList matches;
    for (const QVariant &value : modelList(model, "notificationHistory")) {
        const QVariantMap event = value.toMap();
        if (event.value(QStringLiteral("candidateVersion")).toString() == version)
            matches.push_back(event);
    }
    return matches;
}

bool notificationGroupHasState(QObject *model, const QString &version,
                               int expectedCount, const QString &state)
{
    const QVariantList matches = notificationsForVersion(model, version);
    if (matches.size() != expectedCount)
        return false;
    for (qsizetype i = 0; i < matches.size(); ++i) {
        const QVariantMap event = matches.at(i).toMap();
        const QString id = event.value(QStringLiteral("eventId")).toString();
        if (id.isEmpty()
            || event.value(QStringLiteral("desktopDeliveryState")).toString() != state)
            return false;
        for (qsizetype j = i + 1; j < matches.size(); ++j) {
            if (matches.at(j).toMap().value(QStringLiteral("eventId")).toString() == id)
                return false;
        }
    }
    return true;
}

QVariantMap notificationStatesForRun(QObject *model, const QString &runId)
{
    QVariantMap states;
    for (const QVariant &value : modelList(model, "notificationHistory")) {
        const QVariantMap event = value.toMap();
        if (event.value(QStringLiteral("relatedRunId")).toString() == runId)
            states.insert(event.value(QStringLiteral("instanceId")).toString(),
                          event.value(QStringLiteral("desktopDeliveryState")).toString());
    }
    return states;
}

QVariantMap notificationSourcesForRun(QObject *model, const QString &runId)
{
    QVariantMap sources;
    for (const QVariant &value : modelList(model, "notificationHistory")) {
        const QVariantMap event = value.toMap();
        if (event.value(QStringLiteral("relatedRunId")).toString() == runId)
            sources.insert(event.value(QStringLiteral("sourceId")).toString(),
                           event.value(QStringLiteral("desktopDeliveryState")).toString());
    }
    return sources;
}

QVariantList notificationEventsForRun(QObject *model, const QString &runId)
{
    QVariantList events;
    for (const QVariant &value : modelList(model, "notificationHistory")) {
        if (value.toMap().value(QStringLiteral("relatedRunId")).toString() == runId)
            events.push_back(value);
    }
    return events;
}

QVariantMap npmRegistryIdentitiesForRun(QObject *model, const QString &runId)
{
    QVariantMap result;
    for (const QVariant &value : notificationEventsForRun(model, runId)) {
        const QVariantMap event = value.toMap();
        result.insert(event.value(QStringLiteral("softwareId")).toString(),
                      event.value(QStringLiteral("querySourceIdentityId")));
    }
    return result;
}

bool configureUpdateCheckPolicy(QObject *model, const QString &directory)
{
    bool configured = false;
    return QMetaObject::invokeMethod(model, "configureUpdateCheckPolicyDirectoryForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, configured), Q_ARG(QString, directory))
        && configured;
}

bool setCheckClockForE2e(QObject *model, qint64 epochSeconds)
{
    bool set = false;
    return QMetaObject::invokeMethod(model, "setCheckClockForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, set), Q_ARG(qint64, epochSeconds)) && set;
}

bool setCheckSourceLimitsForE2e(QObject *model, const QString &instanceId,
                                qint64 minimumIntervalSeconds,
                                qint64 lastRequestEpochSeconds,
                                qint64 rateLimitUntilEpochSeconds,
                                bool rateLimitUnknown)
{
    bool set = false;
    return QMetaObject::invokeMethod(model, "setCheckSourceLimitsForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, set), Q_ARG(QString, instanceId),
        Q_ARG(qint64, minimumIntervalSeconds), Q_ARG(qint64, lastRequestEpochSeconds),
        Q_ARG(qint64, rateLimitUntilEpochSeconds), Q_ARG(bool, rateLimitUnknown)) && set;
}

QVariantMap runManualCheckForE2e(QObject *model)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(model, "runManualCheckForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, result));
    return invoked ? result : QVariantMap{};
}

bool setUpdateCheckPolicyRule(QObject *model, const QString &level, const QString &key,
                              bool enabled, const QVariant &intervalHours)
{
    bool saved = false;
    return QMetaObject::invokeMethod(model, "setUpdateCheckPolicyRule", Qt::DirectConnection,
        Q_RETURN_ARG(bool, saved), Q_ARG(QString, level), Q_ARG(QString, key),
        Q_ARG(bool, enabled), Q_ARG(QVariant, intervalHours)) && saved;
}

bool clearUpdateCheckPolicyRule(QObject *model, const QString &level, const QString &key)
{
    bool cleared = false;
    return QMetaObject::invokeMethod(model, "clearUpdateCheckPolicyRule", Qt::DirectConnection,
        Q_RETURN_ARG(bool, cleared), Q_ARG(QString, level), Q_ARG(QString, key)) && cleared;
}

QVariantMap runDueCheckCycle(QObject *model)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(model, "runDueCheckCycleForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, result));
    return invoked ? result : QVariantMap{};
}

bool setScheduledCheckHoldForE2e(QObject *model, bool hold)
{
    bool set = false;
    return QMetaObject::invokeMethod(model, "setScheduledCheckHoldForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(bool, set), Q_ARG(bool, hold)) && set;
}

void releaseScheduledCheckForE2e(QObject *model)
{
    QMetaObject::invokeMethod(model, "releaseScheduledCheckForE2e",
        Qt::DirectConnection);
}

QVariantMap updateCheckScheduleStats(QObject *model)
{
    QVariantMap result;
    const bool invoked = QMetaObject::invokeMethod(model, "updateCheckScheduleStatsForE2e",
        Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, result));
    return invoked ? result : QVariantMap{};
}

QJsonObject updateCheckPolicyState(const QString &directory)
{
    QFile file(QDir(directory).filePath(QStringLiteral("update-check-policy.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? document.object() : QJsonObject{};
}

bool setNotificationFilters(QObject *model, const QVariantMap &filters)
{
    bool updated = false;
    return QMetaObject::invokeMethod(model, "setNotificationHistoryFilters",
        Qt::DirectConnection, Q_RETURN_ARG(bool, updated), Q_ARG(QVariantMap, filters))
        && updated;
}

bool clearNotificationFilters(QObject *model)
{
    bool updated = false;
    return QMetaObject::invokeMethod(model, "clearNotificationHistoryFilters",
        Qt::DirectConnection, Q_RETURN_ARG(bool, updated)) && updated;
}

bool workerStoppedForE2e(QObject *model)
{
    bool active = true;
    const bool invoked = QMetaObject::invokeMethod(
        model, "pacmanWorkerActiveForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, active));
    return invoked && !active;
}

int pacmanWorkerStartCountForE2e(QObject *model)
{
    int starts = -1;
    const bool invoked = QMetaObject::invokeMethod(
        model, "pacmanWorkerStartCountForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(int, starts));
    return invoked ? starts : -1;
}

bool prepareVerificationScan(QObject *model, const QString &version, bool blocked)
{
    bool accepted = false;
    return QMetaObject::invokeMethod(
        model, "preparePacmanPostUpdateVerificationFixture", Qt::DirectConnection,
        Q_RETURN_ARG(bool, accepted), Q_ARG(QString, version), Q_ARG(bool, blocked))
        && accepted;
}

bool verificationScanStarted(QObject *model)
{
    bool started = false;
    return QMetaObject::invokeMethod(
        model, "pacmanVerificationFixtureStartedForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, started)) && started;
}

void releaseVerificationScan(QObject *model)
{
    QMetaObject::invokeMethod(model, "releasePacmanVerificationFixtureForE2e",
                              Qt::DirectConnection);
}

bool cancelVerification(QObject *model)
{
    bool accepted = false;
    return QMetaObject::invokeMethod(
        model, "cancelPacmanPostUpdateVerification", Qt::DirectConnection,
        Q_RETURN_ARG(bool, accepted)) && accepted;
}

QQuickItem *findItem(QQuickItem *root, const QString &name)
{
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    for (QQuickItem *child : root->childItems()) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

QQuickItem *deepestItemAt(QQuickItem *parent, const QPointF &position)
{
    if (!parent)
        return nullptr;
    auto children = parent->childItems();
    std::stable_sort(children.begin(), children.end(),
                     [](QQuickItem *left, QQuickItem *right) {
                         return left->z() < right->z();
                     });
    for (auto child = children.crbegin(); child != children.crend(); ++child) {
        QQuickItem *item = *child;
        if (!item || !item->isVisible())
            continue;
        const QPointF itemPosition = item->mapFromItem(parent, position);
        if (!item->contains(itemPosition))
            continue;
        return deepestItemAt(item, itemPosition);
    }
    return parent;
}

QObject *findObject(QObject *root, const QString &name)
{
    if (!root)
        return nullptr;
    if (root->objectName() == name)
        return root;
    if (QQuickItem *visualRoot = qobject_cast<QQuickItem *>(root)) {
        if (QQuickItem *found = findItem(visualRoot, name))
            return found;
    }
    for (QObject *child : root->children()) {
        if (QObject *found = findObject(child, name))
            return found;
    }
    if (root->metaObject()->indexOfProperty("contentItem") >= 0) {
        QQuickItem *contentItem = root->property("contentItem").value<QQuickItem *>();
        if (contentItem && contentItem != root) {
            if (QQuickItem *found = findItem(contentItem, name))
                return found;
        }
    }
    return nullptr;
}

void ensureItemVisibleInFlickables(QQuickItem *item)
{
    for (QQuickItem *parent = item ? item->parentItem() : nullptr;
         parent; parent = parent->parentItem()) {
        const QMetaObject *meta = parent->metaObject();
        if (meta->indexOfProperty("contentY") < 0
            || meta->indexOfProperty("contentHeight") < 0
            || meta->indexOfProperty("flickableDirection") < 0)
            continue;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        const qreal viewportHeight = parent->height();
        const qreal contentHeight = parent->property("contentHeight").toReal();
        qreal contentY = parent->property("contentY").toReal();
        const QPointF center = item->mapToItem(parent,
            QPointF(item->width() / 2.0, item->height() / 2.0));
        qreal desired = contentY;
        if (center.y() < 0)
            desired = contentY + center.y() - 16.0;
        else if (center.y() > viewportHeight)
            desired = contentY + center.y() - viewportHeight / 2.0;
        desired = qBound(0.0, desired, qMax(0.0, contentHeight - viewportHeight));
        if (!qFuzzyCompare(desired, contentY)) {
            parent->setProperty("contentY", desired);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        }
    }
}

bool clickNamed(QQuickWindow *window, const QString &name)
{
    QQuickItem *item = findItem(window->contentItem(), name);
    if (!item || !item->isVisible() || !item->isEnabled())
        return false;
    const int clickedSignal = item->metaObject()->indexOfSignal("clicked()");
    const int checkableProperty = item->metaObject()->indexOfProperty("checkable");
    const bool checkable = checkableProperty >= 0
        && item->property("checkable").toBool();
    if (clickedSignal >= 0 && !checkable)
        return QMetaObject::invokeMethod(item, "clicked", Qt::DirectConnection);
    ensureItemVisibleInFlickables(item);
    const QPointF center = item->mapToItem(window->contentItem(),
        QPointF(item->width() / 2.0, item->height() / 2.0));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return true;
}

bool activateButtonNamed(QQuickWindow *window, const QString &name)
{
    QQuickItem *item = qobject_cast<QQuickItem *>(findObject(window, name));
    return item && item->isVisible() && item->isEnabled()
        && QMetaObject::invokeMethod(item, "clicked", Qt::DirectConnection);
}

bool startBroker(QProcess &broker, const QString &stateDirectory,
                 const QString &authorization,
                 const QString &preflight = QStringLiteral("pass"))
{
    if (!QDir().mkpath(stateDirectory)
        || qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS").isEmpty())
        return false;
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"),
                       qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS"));
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    environment.insert(QStringLiteral("HOME"), stateDirectory);
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("TMPDIR"), stateDirectory);
    environment.insert(QStringLiteral("DBUS_SYSTEM_BUS_ADDRESS"),
                       qEnvironmentVariable("DBUS_SYSTEM_BUS_ADDRESS"));
    broker.setProcessEnvironment(environment);
    broker.setProgram(QString::fromUtf8(PACMAN_BROKER_FIXTURE_PATH));
    broker.setArguments({QStringLiteral("--state-dir"), stateDirectory,
                         QStringLiteral("--authorization"), authorization,
                         QStringLiteral("--preflight"), preflight});
    broker.setWorkingDirectory(stateDirectory);
    broker.start();
    if (!broker.waitForStarted(3000))
        return false;
    return waitUntil([&broker] {
        if (broker.state() != QProcess::Running)
            return true;
        const QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || !bus.interface())
            return false;
        const QDBusReply<bool> registered = bus.interface()->isServiceRegistered(
            QString::fromLatin1(kBrokerService));
        return registered.isValid() && registered.value();
    }, 3000) && broker.state() == QProcess::Running;
}

void stopBroker(QProcess &broker, bool crash = false)
{
    if (broker.state() == QProcess::NotRunning)
        return;
    if (crash)
        broker.kill();
    else
        broker.terminate();
    if (!broker.waitForFinished(1500)) {
        broker.kill();
        broker.waitForFinished(1500);
    }
}

bool brokerServiceReleased(QProcess &broker)
{
    return waitUntil([&broker] {
        if (broker.state() != QProcess::NotRunning)
            return false;
        const QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.isConnected() || !bus.interface())
            return false;
        const QDBusReply<bool> registered = bus.interface()->isServiceRegistered(
            QString::fromLatin1(kBrokerService));
        return registered.isValid() && !registered.value();
    }, 3000);
}

class BrokerGuard final {
public:
    explicit BrokerGuard(QProcess &broker) : m_broker(broker) {}
    ~BrokerGuard() { stopBroker(m_broker); }

private:
    QProcess &m_broker;
};

int authorizationCallCount(const QString &stateDirectory)
{
    QFile file(QDir(stateDirectory).filePath(QStringLiteral("authorization-calls")));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 0;
    int count = 0;
    while (!file.atEnd()) {
        if (!file.readLine().trimmed().isEmpty())
            ++count;
    }
    return count;
}

QJsonArray journal(const QString &stateDirectory)
{
    QFile file(QDir(stateDirectory).filePath(QStringLiteral("transactions.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    return document.isArray() ? document.array() : QJsonArray{};
}

QString childPidFrom(const QVariantMap &execution)
{
    for (const QVariant &lineValue : execution.value(QStringLiteral("output")).toList()) {
        const QString line = lineValue.toString();
        const QString prefix = QStringLiteral("PROCESS_FIXTURE_PID:");
        const qsizetype prefixOffset = line.indexOf(prefix);
        if (prefixOffset >= 0)
            return line.mid(prefixOffset + prefix.size()).trimmed();
    }
    return {};
}

bool childGone(const QString &pid)
{
    bool valid = false;
    const qlonglong number = pid.toLongLong(&valid);
    return valid && number > 1
        && !QFileInfo::exists(QStringLiteral("/proc/%1").arg(number));
}

bool assertCondition(bool condition, const QString &failure)
{
    if (!condition)
        qCritical().noquote() << "SOFTWAREMODEL_BROKER_E2E_FAIL" << failure;
    return condition;
}

} // namespace

int runSoftwareModelBrokerE2e(QGuiApplication &application, QObject *softwareModel,
                              QObject *competingSoftwareModel,
                              QObject *npmAuthorizationStore,
                              const QString &workspaceRoot, const QString &mainQmlPath)
{
    if (!assertCondition(QGuiApplication::platformName() == QStringLiteral("offscreen"),
                         QStringLiteral("must run only on Qt offscreen platform"))
        || !assertCondition(!qEnvironmentVariableIsSet("DISPLAY")
                                && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY"),
                            QStringLiteral("display variables must be absent"))
        || !assertCondition(!qEnvironmentVariableIsSet("XDG_SESSION_TYPE")
                                && qEnvironmentVariable("XDG_CURRENT_DESKTOP")
                                       == QStringLiteral("generic"),
                            QStringLiteral("desktop session variables must not leak"))
        || !assertCondition(qEnvironmentVariable("DBUS_SYSTEM_BUS_ADDRESS")
                                .startsWith(QStringLiteral("unix:path="))
                                && !QFileInfo::exists(qEnvironmentVariable(
                                    "DBUS_SYSTEM_BUS_ADDRESS").mid(10)),
                            QStringLiteral("test must use a deliberately unavailable system bus")))
        return 2;

    const auto saveProxy = [softwareModel](int port) {
        bool saved = false;
        return QMetaObject::invokeMethod(softwareModel, "saveReleaseProxyPort",
            Q_RETURN_ARG(bool, saved), Q_ARG(int, port)) && saved;
    };
    bool managerSaved = false;
    const auto saveManager = [softwareModel, &managerSaved](int port) {
        return QMetaObject::invokeMethod(softwareModel, "saveManagerProxyPort",
            Q_RETURN_ARG(bool, managerSaved), Q_ARG(int, port)) && managerSaved;
    };
    if (!assertCondition(saveManager(8844) && !saveManager(65536)
            && competingSoftwareModel->property("managerProxyPort").toInt() == 8844
            && saveManager(0) && saveProxy(3128) && !saveProxy(65536) && !saveProxy(-1)
            && competingSoftwareModel->property("releaseProxyPort").toInt() == 3128
            && saveProxy(0) && competingSoftwareModel->property("releaseProxyPort").toInt() == 0,
            QStringLiteral("release proxy settings must persist and reject invalid ports")))
        return 2;
    // Keep this fixture on the isolated test volume selected by CTest while
    // keeping IPC paths short enough for Linux local sockets.
    QTemporaryDir temp(QDir::tempPath() + QStringLiteral("/ce2e-XXXXXX"));
    if (!temp.isValid())
        return 2;
    const QString configDirectory = temp.filePath(QStringLiteral("config"));
    const QString runtimeDirectory = temp.filePath(QStringLiteral("runtime"));
    const QString historyDirectory = temp.filePath(QStringLiteral("history"));
    const QString competingHistoryDirectory = temp.filePath(QStringLiteral("competing-history"));
    const QString notificationDirectory = temp.filePath(QStringLiteral("notifications"));
    if (!QDir().mkpath(configDirectory) || !QDir().mkpath(runtimeDirectory))
        return 2;
    QFile::setPermissions(runtimeDirectory, QFileDevice::ReadOwner
        | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("XDG_CONFIG_HOME", configDirectory.toUtf8());
    qputenv("XDG_RUNTIME_DIR", runtimeDirectory.toUtf8());
    bool registeredProjectsReloaded = false;
    if (!QMetaObject::invokeMethod(softwareModel,
            "reloadRegisteredProjectSettingsForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(bool, registeredProjectsReloaded))
        || !registeredProjectsReloaded)
        return 2;
    if (!assertCondition(configureHistory(softwareModel, historyDirectory)
            && configureHistory(competingSoftwareModel, competingHistoryDirectory)
            && configureNotificationHistory(softwareModel, notificationDirectory),
        QStringLiteral("formal models did not initialize isolated task/notification history stores")))
        return 2;
    NotificationServiceGuard notificationService;
    if (!assertCondition(notificationService.start(),
        QStringLiteral("isolated freedesktop notification service fixture did not start")))
        return 2;
    const auto setNotificationPreference = [](QObject *model, const char *method, bool value) {
        bool saved = false;
        return QMetaObject::invokeMethod(model, method, Qt::DirectConnection,
            Q_RETURN_ARG(bool, saved), Q_ARG(bool, value)) && saved;
    };
    for (const QVariant &entry : modelList(softwareModel, "desktopNotificationRules")) {
        const QVariantMap rule = entry.toMap();
        bool removed = false;
        if (!QMetaObject::invokeMethod(softwareModel, "removeDesktopNotificationRule",
                Qt::DirectConnection, Q_RETURN_ARG(bool, removed),
                Q_ARG(QString, rule.value(QStringLiteral("eventType")).toString()),
                Q_ARG(QString, rule.value(QStringLiteral("sourceId")).toString()),
                Q_ARG(QString, rule.value(QStringLiteral("querySourceIdentityId")).toString()),
                Q_ARG(QString, rule.value(QStringLiteral("instanceId")).toString()))
            || !removed)
            return 2;
    }
    if (!assertCondition(setNotificationPreference(softwareModel,
                "setDesktopNotificationsEnabled", true)
            && setNotificationPreference(softwareModel, "setDoNotDisturbEnabled", false),
        QStringLiteral("isolated E2E could not initialize notification preferences")))
        return 2;

    const QVariantMap blockedFixture = installFixture(softwareModel, QStringLiteral("blocked"));
    const QVariantMap blockedPlan = blockedFixture.value(QStringLiteral("plan")).toMap();
    const QVariantMap blockedPreflight = blockedFixture.value(QStringLiteral("preflight")).toMap();
    const QVariantMap blockedDecision = decide(softwareModel, blockedFixture,
                                               QStringLiteral("confirm"));
    if (!assertCondition(!blockedFixture.isEmpty()
            && blockedPlan.value(QStringLiteral("runId")).toString()
                == blockedPreflight.value(QStringLiteral("runId")).toString()
            && blockedPreflight.value(QStringLiteral("blockedCount")).toInt() > 0
            && blockedDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && !blockedDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && modelMap(softwareModel, "pacmanUpdateExecution")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("not_started"),
        QStringLiteral("blocked preflight changed state or authorized execution")))
        return 3;

    const QVariantMap unknownFixture = installFixture(softwareModel, QStringLiteral("unknown"));
    const QVariantMap unknownPreflight = unknownFixture.value(QStringLiteral("preflight")).toMap();
    const QVariantMap unknownDecision = decide(softwareModel, unknownFixture,
                                               QStringLiteral("confirm"));
    if (!assertCondition(unknownPreflight.value(QStringLiteral("unknownCount")).toInt() > 0
            && unknownDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && !unknownDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && modelMap(softwareModel, "pacmanUpdateExecution")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("not_started"),
        QStringLiteral("unknown preflight was treated as passed")))
        return 4;

    const QVariantMap staleFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const QVariantMap staleDecision = decide(softwareModel, staleFixture,
        QStringLiteral("confirm"), staleFixture.value(QStringLiteral("runId")).toString()
            + QStringLiteral("-old"));
    if (!assertCondition(staleDecision.value(QStringLiteral("state")).toString()
            == QStringLiteral("stale")
            && !staleDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && modelMap(softwareModel, "pacmanUpdateExecution")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("stale"),
        QStringLiteral("stale run identity reached the execution worker")))
        return 5;

    const QVariantMap rejectedFixture = installFixture(
        softwareModel, QStringLiteral("ready"));
    const QVariantMap rejectedDecision = decide(softwareModel, rejectedFixture,
                                                 QStringLiteral("reject"));
    const QVariantMap rejectedHistory = historyForRun(softwareModel,
        rejectedFixture.value(QStringLiteral("runId")).toString());
    if (!assertCondition(rejectedDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("rejected")
            && !rejectedDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && rejectedHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("rejected")
            && rejectedHistory.value(QStringLiteral("resolved")).toBool()
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("user rejection was not durably recorded without starting the worker")))
        return 5;

    QQmlApplicationEngine engine;
    QQmlContext *context = engine.rootContext();
    context->setContextProperty(QStringLiteral("softwareModel"), softwareModel);
    context->setContextProperty(QStringLiteral("npmAuthorizationStore"), npmAuthorizationStore);
    context->setContextProperty(QStringLiteral("appStressMode"), false);
    context->setContextProperty(QStringLiteral("appStressScroll"), false);
    context->setContextProperty(QStringLiteral("appReducedMotion"), true);
    context->setContextProperty(QStringLiteral("appBackdropBlurEnabled"), false);
    context->setContextProperty(QStringLiteral("appCompareMode"), false);
    context->setContextProperty(QStringLiteral("appGridViewMode"), false);
    context->setContextProperty(QStringLiteral("appVisualReferenceMode"), false);
    const QString assetDirectory = QDir(workspaceRoot).filePath(
        QStringLiteral("Linux全生态版本管理中心_定稿视觉素材库_V3.0"));
    context->setContextProperty(QStringLiteral("assetRoot"),
        QUrl::fromLocalFile(assetDirectory + QLatin1Char('/')).toString());
    engine.addImageProvider(QStringLiteral("theme-icons"), new TestIconProvider);
    engine.load(QUrl::fromLocalFile(mainQmlPath));
    if (!assertCondition(engine.rootObjects().size() == 1,
                         QStringLiteral("formal Main.qml did not load exactly one root")))
        return 6;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!assertCondition(window != nullptr, QStringLiteral("Main.qml root is not a Quick window")))
        return 6;
    window->setProperty("currentPageId", QStringLiteral("updates"));
    window->setProperty("detailPanelOpen", true);
    window->setProperty("detailTabIndex", 4);
    window->show();
    if (!waitUntil([window] { return window->isVisible(); }, 1500))
        return 6;

    const QString projectFixtureRoot = temp.filePath(QStringLiteral("registered-projects"));
    const QString projectAPath = QDir(projectFixtureRoot).filePath(QStringLiteral("project-a"));
    const QString projectBPath = QDir(projectFixtureRoot).filePath(QStringLiteral("project-b"));
    const QString unregisteredPath = QDir(projectFixtureRoot).filePath(
        QStringLiteral("never-registered"));
    if (!QDir().mkpath(projectAPath) || !QDir().mkpath(projectBPath)
        || !QDir().mkpath(unregisteredPath))
        return 6;
    const QByteArray projectAManifest = R"({"name":"fixture-a","dependencies":{"alpha":"^1.0.0","@scope/beta":"~2.0","private-client":"git+https://report-user:report-token@registry.example.invalid/private/repo.git?access_token=report-query-secret#revision-secret","missing":"^8.0.0"}})";
    const QByteArray projectALock = R"({"name":"fixture-a","lockfileVersion":3,"packages":{"node_modules/alpha":{"version":"1.2.3"},"node_modules/@scope/beta":{"version":"2.0.4"},"node_modules/private-client":{"version":"3.0.0"},"node_modules/missing":{"version":"8.1.0"}}})";
    const QByteArray projectAAlphaInstall = R"({"name":"alpha","version":"2.0.0"})";
    const QByteArray projectAScopedInstall = R"({"name":"@scope/beta","version":"2.1.0"})";
    const QByteArray projectAPrivateClientInstall = R"({"name":"private-client","version":"4.0.0"})";
    const QByteArray projectBManifest = R"({"name":"fixture-b","devDependencies":{"beta":"~2.0"}})";
    const QByteArray projectBInstall = R"({"name":"beta","version":"2.0.1"})";
    const QByteArray unregisteredManifest = R"({"dependencies":{"outside-scope":"99.0.0"}})";
    const QByteArray unregisteredInstall = R"({"name":"outside-scope","version":"99.0.0"})";
    const auto writeProjectFile = [](const QString &path, const QByteArray &contents) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
            && file.write(contents) == contents.size();
    };
    const auto readProjectFile = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    if (!writeProjectFile(QDir(projectAPath).filePath(QStringLiteral("package.json")),
                          projectAManifest)
        || !writeProjectFile(QDir(projectAPath).filePath(QStringLiteral("package-lock.json")),
                             projectALock)
        || !writeProjectFile(QDir(projectBPath).filePath(QStringLiteral("package.json")),
                             projectBManifest)
        || !writeProjectFile(QDir(unregisteredPath).filePath(QStringLiteral("package.json")),
                             unregisteredManifest)
        || !QDir().mkpath(QDir(projectAPath).filePath(QStringLiteral("node_modules/alpha")))
        || !QDir().mkpath(QDir(projectAPath).filePath(QStringLiteral("node_modules/@scope/beta")))
        || !QDir().mkpath(QDir(projectAPath).filePath(QStringLiteral("node_modules/private-client")))
        || !QDir().mkpath(QDir(projectBPath).filePath(QStringLiteral("node_modules/beta")))
        || !QDir().mkpath(QDir(unregisteredPath).filePath(
            QStringLiteral("node_modules/outside-scope")))
        || !writeProjectFile(QDir(projectAPath).filePath(
            QStringLiteral("node_modules/alpha/package.json")), projectAAlphaInstall)
        || !writeProjectFile(QDir(projectAPath).filePath(
            QStringLiteral("node_modules/@scope/beta/package.json")), projectAScopedInstall)
        || !writeProjectFile(QDir(projectAPath).filePath(
            QStringLiteral("node_modules/private-client/package.json")),
            projectAPrivateClientInstall)
        || !writeProjectFile(QDir(projectBPath).filePath(
            QStringLiteral("node_modules/beta/package.json")), projectBInstall)
        || !writeProjectFile(QDir(unregisteredPath).filePath(
            QStringLiteral("node_modules/outside-scope/package.json")), unregisteredInstall))
        return 6;
    const QString completedRunBeforeProjectAudit =
        softwareModel->property("completedRunId").toString();
    const int notificationsBeforeProjectAudit = notificationService.service().callCount();
    if (!assertCondition(clickNamed(window, QStringLiteral("navItem_software-list"))
            && clickNamed(window, QStringLiteral("projectDependencyAuditTab")),
        QStringLiteral("formal software-list project audit section did not open")))
        return 6;
    QObject *projectRootInput = findObject(window, QStringLiteral("projectRootPathInput"));
    if (!assertCondition(projectRootInput != nullptr,
        QStringLiteral("formal project root input is missing")))
        return 6;
    projectRootInput->setProperty("text", projectAPath);
    if (!assertCondition(clickNamed(window, QStringLiteral("registerProjectButton"))
            && waitUntil([softwareModel] {
                return modelList(softwareModel, "registeredProjects").size() == 1;
            }),
        QStringLiteral("QML registration did not persist the explicitly selected project")))
        return 6;
    QVariantList projectRows = modelList(softwareModel, "registeredProjects");
    const QString projectAId = projectRows.front().toMap()
        .value(QStringLiteral("projectId")).toString();
    if (!assertCondition(!projectAId.isEmpty()
            && projectRows.front().toMap().value(QStringLiteral("rootPath")).toString()
                == QFileInfo(projectAPath).canonicalFilePath()
            && !QFileInfo::exists(QDir(unregisteredPath).filePath(
                QStringLiteral("package-lock.json")))
            && modelList(softwareModel, "selectedProjectDependencies").isEmpty(),
        QStringLiteral("registration inspected files, omitted the root identity, or included an unregistered folder")))
        return 6;
    QObject *projectReportResultDialog = findObject(window,
        QStringLiteral("projectAuditReportResultDialog"));
    QObject *projectReportResultText = findObject(window,
        QStringLiteral("projectAuditReportResultText"));
    const bool emptyReportEntryClicked = clickNamed(window,
        QStringLiteral("exportSelectedProjectAuditReportButton"));
    const bool emptyReportRejected = emptyReportEntryClicked
        && projectReportResultDialog && projectReportResultText
        && projectReportResultDialog->property("visible").toBool()
        && projectReportResultText->property("text").toString()
            .contains(QStringLiteral("没有仍有效的本次审计结果"));
    if (!assertCondition(emptyReportRejected
            && QMetaObject::invokeMethod(projectReportResultDialog, "close",
                Qt::DirectConnection),
        QStringLiteral("formal project page did not report that no audit result is exportable")))
        return 6;
    projectRootInput = findObject(window, QStringLiteral("projectRootPathInput"));
    projectRootInput->setProperty("text", projectBPath);
    if (!assertCondition(clickNamed(window, QStringLiteral("registerProjectButton"))
            && waitUntil([softwareModel] {
                return modelList(softwareModel, "registeredProjects").size() == 2;
            }),
        QStringLiteral("second project did not remain a separate registration")))
        return 6;
    projectRows = modelList(softwareModel, "registeredProjects");
    QString projectBId;
    for (const QVariant &value : projectRows) {
        const QVariantMap row = value.toMap();
        if (row.value(QStringLiteral("rootPath")).toString()
            == QFileInfo(projectBPath).canonicalFilePath())
            projectBId = row.value(QStringLiteral("projectId")).toString();
    }
    if (!assertCondition(!projectBId.isEmpty() && projectBId != projectAId,
        QStringLiteral("different registered project roots did not receive isolated identities")))
        return 6;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel,
            "reloadRegisteredProjectSettingsForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(bool, registeredProjectsReloaded))
            && registeredProjectsReloaded
            && modelList(softwareModel, "registeredProjects").size() == 2,
        QStringLiteral("registered projects did not survive settings reload")))
        return 6;
    QQuickItem *auditAButton = findItem(window->contentItem(),
        QStringLiteral("auditRegisteredProject_") + projectAId);
    if (!assertCondition(auditAButton != nullptr,
        QStringLiteral("formal per-project audit button delegate was not instantiated")))
        return 6;
    if (!assertCondition(clickNamed(window,
            QStringLiteral("auditRegisteredProject_") + projectAId),
        QStringLiteral("formal per-project audit button was not clickable")))
        return 6;
    const bool projectAAuditFinished = waitUntil([softwareModel] {
        const QVariantMap audit = softwareModel->property(
            "selectedProjectAudit").toMap();
        return audit.value(QStringLiteral("state")).toString()
            != QStringLiteral("auditing");
    });
    if (!assertCondition(projectAAuditFinished,
        QStringLiteral("per-project async audit remained in state %1, status %2")
            .arg(softwareModel->property("selectedProjectAudit").toMap()
                .value(QStringLiteral("state")).toString(),
                 softwareModel->property("registeredProjectsStatus").toString())))
        return 6;
    QVariantMap projectAAudit = softwareModel->property("selectedProjectAudit").toMap();
    QVariantList projectADependencies = modelList(softwareModel,
        "selectedProjectDependencies");
    QObject *projectEvidenceText = findObject(window,
        QStringLiteral("projectAuditEvidenceStatus"));
    QVariantMap projectAAlpha;
    QVariantMap projectAScoped;
    QVariantMap projectAPrivateClient;
    QVariantMap projectAMissing;
    for (const QVariant &dependencyValue : projectADependencies) {
        const QVariantMap dependency = dependencyValue.toMap();
        if (dependency.value(QStringLiteral("name")).toString() == QStringLiteral("alpha"))
            projectAAlpha = dependency;
        else if (dependency.value(QStringLiteral("name")).toString()
                 == QStringLiteral("@scope/beta"))
            projectAScoped = dependency;
        else if (dependency.value(QStringLiteral("name")).toString()
                 == QStringLiteral("private-client"))
            projectAPrivateClient = dependency;
        else if (dependency.value(QStringLiteral("name")).toString()
                 == QStringLiteral("missing"))
            projectAMissing = dependency;
    }
    // Core completion precedes the ListView's deferred delegate/layout work.
    // Wait for the actual formal projection, never an arbitrary sleep or a
    // relaxed Core assertion. Re-find items after the wait to avoid stale rows.
    QElapsedTimer projectProjectionTimer;
    projectProjectionTimer.start();
    const bool projectProjectionReady = waitUntil([window] {
        const auto hasText = [window](const QString &name, const QString &text) {
            QQuickItem *item = findItem(window->contentItem(), name);
            return item && item->property("text").toString().contains(text);
        };
        return hasText(QStringLiteral("projectDependencyInstalledVersion_alpha"),
                       QStringLiteral("2.0.0"))
            && hasText(QStringLiteral("projectDependencyInstalledEvidence_alpha"),
                       QStringLiteral("node_modules/alpha/package.json"))
            && hasText(QStringLiteral("projectDependencyInstalledVersion_@scope/beta"),
                       QStringLiteral("2.1.0"))
            && hasText(QStringLiteral("projectDependencyInstalledEvidence_@scope/beta"),
                       QStringLiteral("node_modules/@scope/beta/package.json"));
    });
    QQuickItem *projectListItem = findItem(window->contentItem(),
        QStringLiteral("projectDependencyList"));
    qInfo() << "PROJECT_AUDIT_FORMAL_PROJECTION"
            << "ready" << projectProjectionReady
            << "wait_ms" << projectProjectionTimer.elapsed()
            << "height" << (projectListItem ? projectListItem->height() : -1)
            << "contentY" << (projectListItem ? projectListItem->property("contentY") : QVariant{})
            << "count" << (projectListItem ? projectListItem->property("count") : QVariant{});
    QQuickItem *alphaInstallVersionText = findItem(window->contentItem(),
        QStringLiteral("projectDependencyInstalledVersion_alpha"));
    QQuickItem *alphaInstallEvidenceText = findItem(window->contentItem(),
        QStringLiteral("projectDependencyInstalledEvidence_alpha"));
    QQuickItem *scopedInstallVersionText = findItem(window->contentItem(),
        QStringLiteral("projectDependencyInstalledVersion_@scope/beta"));
    QQuickItem *scopedInstallEvidenceText = findItem(window->contentItem(),
        QStringLiteral("projectDependencyInstalledEvidence_@scope/beta"));
    if (!assertCondition(projectProjectionReady
            && projectAAudit.value(QStringLiteral("projectId")).toString()
                == projectAId
            && projectAAudit.value(QStringLiteral("state")).toString()
                == QStringLiteral("complete")
            && !projectAAudit.value(QStringLiteral("requestId")).toString().isEmpty()
            && projectADependencies.size() == 4
            && projectAAlpha.value(QStringLiteral("declaredConstraint")).toString()
                == QStringLiteral("^1.0.0")
            && projectAAlpha.value(QStringLiteral("lockedVersion")).toString()
                == QStringLiteral("1.2.3")
            && projectAAlpha.value(QStringLiteral("installedVersion")).toString()
                == QStringLiteral("2.0.0")
            && projectAAlpha.value(QStringLiteral("installedEvidence")).toString()
                == QStringLiteral("node_modules/alpha/package.json")
            && projectAAlpha.value(QStringLiteral("installedEvidenceState")).toString()
                == QStringLiteral("valid")
            && projectAAlpha.value(QStringLiteral("latestVersion")).toString()
                .contains(QStringLiteral("未知"))
            && projectAScoped.value(QStringLiteral("declaredConstraint")).toString()
                == QStringLiteral("~2.0")
            && projectAScoped.value(QStringLiteral("lockedVersion")).toString()
                == QStringLiteral("2.0.4")
            && projectAScoped.value(QStringLiteral("installedVersion")).toString()
                == QStringLiteral("2.1.0")
            && projectAScoped.value(QStringLiteral("installedEvidenceState")).toString()
                == QStringLiteral("valid")
            && projectAPrivateClient.value(QStringLiteral("declaredConstraint")).toString()
                .contains(QStringLiteral("report-token"))
            && projectAPrivateClient.value(QStringLiteral("lockedVersion")).toString()
                == QStringLiteral("3.0.0")
            && projectAPrivateClient.value(QStringLiteral("installedVersion")).toString()
                == QStringLiteral("4.0.0")
            && projectAMissing.value(QStringLiteral("lockedVersion")).toString()
                == QStringLiteral("8.1.0")
            && projectAMissing.value(QStringLiteral("installedEvidenceState")).toString()
                == QStringLiteral("missing")
            && projectAMissing.value(QStringLiteral("installedVersion")).toString()
                .contains(QStringLiteral("未知"))
            && alphaInstallVersionText
            && alphaInstallVersionText->property("text").toString().contains(
                QStringLiteral("2.0.0"))
            && alphaInstallEvidenceText
            && alphaInstallEvidenceText->property("text").toString().contains(
                QStringLiteral("node_modules/alpha/package.json"))
            && scopedInstallVersionText
            && scopedInstallVersionText->property("text").toString().contains(
                QStringLiteral("2.1.0"))
            && scopedInstallEvidenceText
            && scopedInstallEvidenceText->property("text").toString().contains(
                QStringLiteral("node_modules/@scope/beta/package.json"))
            && projectEvidenceText
            && projectEvidenceText->property("text").toString().contains(
                QStringLiteral("package-lock.json")),
        QStringLiteral("formal QML did not show independent declaration, lock and local versions/evidence; ")
            + QStringLiteral("alphaVersion=%1 alphaEvidence=%2 scopedVersion=%3 scopedEvidence=%4 projectEvidence=%5")
                .arg(alphaInstallVersionText
                        ? alphaInstallVersionText->property("text").toString()
                        : QStringLiteral("<missing>"),
                     alphaInstallEvidenceText
                        ? alphaInstallEvidenceText->property("text").toString()
                        : QStringLiteral("<missing>"),
                     scopedInstallVersionText
                        ? scopedInstallVersionText->property("text").toString()
                        : QStringLiteral("<missing>"),
                     scopedInstallEvidenceText
                        ? scopedInstallEvidenceText->property("text").toString()
                        : QStringLiteral("<missing>"),
                     projectEvidenceText
                        ? projectEvidenceText->property("text").toString()
                        : QStringLiteral("<missing>"))))
        return 6;

    QObject *projectReportPrivacyDialog = findObject(window,
        QStringLiteral("projectAuditReportPrivacyDialog"));
    QObject *projectReportFileDialog = findObject(window,
        QStringLiteral("projectAuditReportFileDialog"));
    QObject *projectReportDisclosure = findObject(window,
        QStringLiteral("projectAuditReportPrivacyDisclosure"));
    const auto beginProjectReportSave = [window, projectReportPrivacyDialog,
                                         projectReportFileDialog]() {
        return clickNamed(window,
                QStringLiteral("exportSelectedProjectAuditReportButton"))
            && projectReportPrivacyDialog
            && waitUntil([projectReportPrivacyDialog] {
                return projectReportPrivacyDialog->property("visible").toBool();
            })
            && QMetaObject::invokeMethod(projectReportPrivacyDialog, "accept",
                Qt::DirectConnection)
            && projectReportFileDialog
            && waitUntil([projectReportFileDialog] {
                return projectReportFileDialog->property("visible").toBool();
            });
    };
    const auto saveProjectReportThroughQml = [window](const QString &path) {
        return QMetaObject::invokeMethod(window, "saveSelectedProjectAuditReport",
            Qt::DirectConnection,
            Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(path))));
    };
    const QString reportAPath = temp.filePath(QStringLiteral("project-a-audit.json"));
    const QString reportARequestId = projectAAudit.value(
        QStringLiteral("requestId")).toString();
    const bool reportAFlowStarted = beginProjectReportSave();
    const QString privacyDisclosureText = projectReportDisclosure
        ? projectReportDisclosure->property("text").toString() : QString{};
    const QString expectedReportProjectId = window->property(
        "projectAuditReportExpectedProjectId").toString();
    const QString expectedReportRequestId = window->property(
        "projectAuditReportExpectedRequestId").toString();
    const QString expectedSelectionRevision = window->property(
        "projectAuditReportExpectedSelectionRevision").toString();
    const bool reportAIdentityCaptured = reportAFlowStarted
        && expectedReportProjectId == projectAId
        && expectedReportRequestId == reportARequestId
        && !expectedSelectionRevision.isEmpty()
        && !privacyDisclosureText.contains(QStringLiteral("report-token"));
    const bool reportASaveInvoked = reportAIdentityCaptured
        && saveProjectReportThroughQml(reportAPath);
    QFile reportAFile(reportAPath);
    const bool reportARead = reportASaveInvoked && reportAFile.open(QIODevice::ReadOnly);
    const QByteArray reportABytes = reportARead ? reportAFile.readAll() : QByteArray{};
    const QJsonDocument reportADocument = QJsonDocument::fromJson(reportABytes);
    const QJsonObject reportA = reportADocument.object();
    const QJsonObject reportAProject = reportA.value(QStringLiteral("project")).toObject();
    const QJsonObject reportAProjectPath = reportAProject.value(
        QStringLiteral("rootPath")).toObject();
    const QJsonObject reportAAudit = reportA.value(QStringLiteral("audit")).toObject();
    const QJsonObject reportAScope = reportA.value(QStringLiteral("scope")).toObject();
    const QJsonArray reportADependencies = reportA.value(
        QStringLiteral("dependencies")).toArray();
    QJsonObject reportAlpha;
    QJsonObject reportPrivateClient;
    QJsonObject reportMissing;
    for (const QJsonValue &dependencyValue : reportADependencies) {
        const QJsonObject dependency = dependencyValue.toObject();
        const QString name = dependency.value(QStringLiteral("name")).toString();
        if (name == QStringLiteral("alpha"))
            reportAlpha = dependency;
        else if (name == QStringLiteral("private-client"))
            reportPrivateClient = dependency;
        else if (name == QStringLiteral("missing"))
            reportMissing = dependency;
    }
    const QJsonObject reportAlphaVersions = reportAlpha.value(
        QStringLiteral("versions")).toObject();
    const QJsonObject reportPrivateVersions = reportPrivateClient.value(
        QStringLiteral("versions")).toObject();
    const QJsonObject reportMissingVersions = reportMissing.value(
        QStringLiteral("versions")).toObject();
    const QJsonObject reportPrivateDeclared = reportPrivateVersions.value(
        QStringLiteral("declaredConstraint")).toObject();
    const QJsonObject reportMissingInstalled = reportMissingVersions.value(
        QStringLiteral("localInstalledVersion")).toObject();
    const QJsonObject reportLatest = reportAlphaVersions.value(
        QStringLiteral("upstreamLatestVersion")).toObject();
    // Qt exposes POSIX owner bits through both Owner and User permission flags.
    const QFileDevice::Permissions reportOwnerOnlyPermissions = QFileDevice::ReadOwner
        | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser;
    const bool reportAIsSanitizedAndFaithful = reportARead
        && reportA.value(QStringLiteral("schema")).toString()
            == QStringLiteral("cosmos.registered-project-npm-audit")
        && reportA.value(QStringLiteral("schemaVersion")).toInt() == 1
        && reportAProject.value(QStringLiteral("projectId")).toString() == projectAId
        && reportAProjectPath.value(QStringLiteral("value")).isNull()
        && reportAProjectPath.value(QStringLiteral("state")).toString()
            == QStringLiteral("redacted")
        && reportAAudit.value(QStringLiteral("requestId")).toString() == reportARequestId
        && reportAScope.value(QStringLiteral("projectBoundary")).toString()
            == QStringLiteral("registered_root_only")
        && reportAScope.value(QStringLiteral("dependencyDepth")).toString()
            == QStringLiteral("direct_only")
        && reportADependencies.size() == 4
        && reportAlphaVersions.value(QStringLiteral("declaredConstraint")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("^1.0.0")
        && reportAlphaVersions.value(QStringLiteral("lockedVersion")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("1.2.3")
        && reportAlphaVersions.value(QStringLiteral("localInstalledVersion")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("2.0.0")
        && reportPrivateDeclared.value(QStringLiteral("state")).toString()
            == QStringLiteral("redacted")
        && reportPrivateDeclared.value(QStringLiteral("value")).isNull()
        && reportPrivateDeclared.value(QStringLiteral("display")).toString()
            .contains(QStringLiteral("已脱敏"))
        && reportPrivateVersions.value(QStringLiteral("lockedVersion")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("3.0.0")
        && reportPrivateVersions.value(QStringLiteral("localInstalledVersion")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("4.0.0")
        && reportMissingVersions.value(QStringLiteral("lockedVersion")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("8.1.0")
        && reportMissingInstalled.value(QStringLiteral("state")).toString()
            == QStringLiteral("unknown")
        && reportMissingInstalled.value(QStringLiteral("value")).isNull()
        && reportMissingInstalled.value(QStringLiteral("display")).toString()
            == QStringLiteral("未知")
        && reportMissingInstalled.value(QStringLiteral("reason")).toString()
            .contains(QStringLiteral("不代表其他运行上下文"))
        && reportLatest.value(QStringLiteral("state")).toString()
            == QStringLiteral("not_checked")
        && reportLatest.value(QStringLiteral("value")).isNull()
        && !reportABytes.contains("report-user")
        && !reportABytes.contains("report-token")
        && !reportABytes.contains("registry.example.invalid")
        && !reportABytes.contains("private/repo.git")
        && !reportABytes.contains("report-query-secret")
        && !reportABytes.contains("revision-secret")
        && !reportABytes.contains(projectAPath.toUtf8())
        && reportAFile.permissions() == reportOwnerOnlyPermissions;
    const QVariantMap reportAAuditAfterSave = softwareModel->property(
        "selectedProjectAudit").toMap();
    const bool reportDidNotReaudit = reportAAuditAfterSave.value(
            QStringLiteral("requestId")).toString() == reportARequestId
        && reportAAuditAfterSave.value(QStringLiteral("state")).toString()
            == QStringLiteral("complete")
        && softwareModel->property("completedRunId").toString()
            == completedRunBeforeProjectAudit
        && notificationService.service().callCount() == notificationsBeforeProjectAudit;
    if (!assertCondition(reportAIsSanitizedAndFaithful && reportDidNotReaudit
            && projectReportResultDialog && projectReportResultText
            && projectReportResultDialog->property("visible").toBool()
            && projectReportResultText->property("text").toString()
                .contains(QStringLiteral("已保存脱敏项目审计报告")),
        QStringLiteral("formal project report export leaked private data, changed audit identity, or lost version evidence")))
        return 6;
    reportAFile.close();
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);

    const QString cancelledReportPath = temp.filePath(QStringLiteral("cancelled-project-report.json"));
    const bool cancelFlowStarted = beginProjectReportSave();
    const bool reportSaveCancelled = cancelFlowStarted
        && QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection)
        && projectReportResultDialog->property("visible").toBool()
        && projectReportResultText->property("text").toString()
            .contains(QStringLiteral("保存已取消"))
        && !QFileInfo::exists(cancelledReportPath);
    if (!assertCondition(reportSaveCancelled,
        QStringLiteral("canceling the native report save did not report cancellation without a file")))
        return 6;
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);

    const bool failedWriteFlowStarted = beginProjectReportSave();
    const QString failedReportPath = temp.filePath(
        QStringLiteral("missing-report-directory/project.json"));
    const bool failedWriteInvoked = failedWriteFlowStarted
        && saveProjectReportThroughQml(failedReportPath);
    const bool failedWriteReported = failedWriteInvoked
        && !QFileInfo::exists(failedReportPath)
        && projectReportResultDialog->property("visible").toBool()
        && projectReportResultText->property("text").toString()
            .contains(QStringLiteral("未能安全保存"));
    if (!assertCondition(failedWriteReported,
        QStringLiteral("failed report write produced a success state or left a report file")))
        return 6;
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);

    const bool noOverwriteFlowStarted = beginProjectReportSave();
    const bool noOverwriteInvoked = noOverwriteFlowStarted
        && saveProjectReportThroughQml(reportAPath);
    QFile reportAAfterNoOverwrite(reportAPath);
    const bool existingReportProtected = noOverwriteInvoked
        && reportAAfterNoOverwrite.open(QIODevice::ReadOnly)
        && reportAAfterNoOverwrite.readAll() == reportABytes
        && projectReportResultDialog->property("visible").toBool()
        && !window->property("projectAuditReportSucceeded").toBool();
    if (!assertCondition(existingReportProtected,
        QStringLiteral("report export overwrote an existing target or reported success")))
        return 6;
    reportAAfterNoOverwrite.close();
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);

    if (!assertCondition(clickNamed(window, QStringLiteral("auditRegisteredProject_") + projectBId)
            && waitUntil([softwareModel] {
                return softwareModel->property("selectedProjectAudit").toMap()
                    .value(QStringLiteral("state")).toString()
                    != QStringLiteral("auditing");
            }),
        QStringLiteral("second registered project audit did not finish")))
        return 6;
    const QVariantMap projectBAudit = softwareModel->property("selectedProjectAudit").toMap();
    const QVariantList projectBDependencies = modelList(softwareModel,
        "selectedProjectDependencies");
    if (!assertCondition(projectBAudit.value(QStringLiteral("projectId")).toString()
                == projectBId
            && projectBAudit.value(QStringLiteral("state")).toString()
                == QStringLiteral("partial")
            && projectBAudit.value(QStringLiteral("lockState")).toString()
                == QStringLiteral("missing")
            && projectBDependencies.size() == 1
            && projectBDependencies.front().toMap().value(
                QStringLiteral("name")).toString() == QStringLiteral("beta")
            && projectBDependencies.front().toMap().value(
                QStringLiteral("lockedVersion")).toString() == QStringLiteral("未知")
            && projectBDependencies.front().toMap().value(
                QStringLiteral("installedVersion")).toString() == QStringLiteral("2.0.1")
            && projectBDependencies.front().toMap().value(
                QStringLiteral("installedEvidence")).toString()
                == QStringLiteral("node_modules/beta/package.json"),
        QStringLiteral("project B inherited project A's lock result or hid the missing lock")))
        return 6;

    const QString reportBPath = temp.filePath(QStringLiteral("project-b-audit.json"));
    const bool reportBFlowStarted = beginProjectReportSave();
    const QString expectedProjectBId = window->property(
        "projectAuditReportExpectedProjectId").toString();
    const QString expectedProjectBRequest = window->property(
        "projectAuditReportExpectedRequestId").toString();
    const bool reportBSaveInvoked = reportBFlowStarted
        && expectedProjectBId == projectBId
        && expectedProjectBRequest
            == projectBAudit.value(QStringLiteral("requestId")).toString()
        && saveProjectReportThroughQml(reportBPath);
    QFile reportBFile(reportBPath);
    const bool reportBRead = reportBSaveInvoked && reportBFile.open(QIODevice::ReadOnly);
    const QByteArray reportBBytes = reportBRead ? reportBFile.readAll() : QByteArray{};
    const QJsonObject reportB = QJsonDocument::fromJson(reportBBytes).object();
    const QJsonArray reportBRows = reportB.value(QStringLiteral("dependencies")).toArray();
    const QJsonObject reportBDependency = reportBRows.size() == 1
        ? reportBRows.at(0).toObject() : QJsonObject{};
    const QJsonObject reportBVersions = reportBDependency.value(
        QStringLiteral("versions")).toObject();
    const QJsonObject reportBLocked = reportBVersions.value(
        QStringLiteral("lockedVersion")).toObject();
    const bool reportBIsolated = reportBRead
        && reportB.value(QStringLiteral("project")).toObject()
            .value(QStringLiteral("projectId")).toString() == projectBId
        && reportB.value(QStringLiteral("audit")).toObject()
            .value(QStringLiteral("requestId")).toString() == expectedProjectBRequest
        && reportBRows.size() == 1
        && reportBDependency.value(QStringLiteral("name")).toString()
            == QStringLiteral("beta")
        && reportBVersions.value(QStringLiteral("declaredConstraint")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("~2.0")
        && reportBLocked.value(QStringLiteral("state")).toString()
            == QStringLiteral("unknown")
        && reportBLocked.value(QStringLiteral("value")).isNull()
        && reportBVersions.value(QStringLiteral("localInstalledVersion")).toObject()
            .value(QStringLiteral("value")).toString() == QStringLiteral("2.0.1")
        && !reportBBytes.contains("private-client")
        && !reportBBytes.contains("report-token")
        && !reportBBytes.contains("registry.example.invalid");
    if (!assertCondition(reportBIsolated,
        QStringLiteral("project B report included another project's dependencies or lost unknown lock evidence")))
        return 6;
    reportBFile.close();
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);

    const bool staleSelectionFlowStarted = beginProjectReportSave();
    const QString staleSelectionPath = temp.filePath(
        QStringLiteral("stale-selected-project-report.json"));
    const bool selectionChanged = staleSelectionFlowStarted
        && QMetaObject::invokeMethod(softwareModel, "selectRegisteredProject",
            Qt::DirectConnection, Q_ARG(QString, projectAId))
        && QMetaObject::invokeMethod(softwareModel, "selectRegisteredProject",
            Qt::DirectConnection, Q_ARG(QString, projectBId));
    const bool staleSelectionSaveInvoked = selectionChanged
        && saveProjectReportThroughQml(staleSelectionPath);
    const bool staleSelectionRejected = staleSelectionSaveInvoked
        && !QFileInfo::exists(staleSelectionPath)
        && projectReportResultText->property("text").toString()
            .contains(QStringLiteral("项目选择或审计请求身份已变化"));
    if (!assertCondition(staleSelectionRejected,
        QStringLiteral("changing the selected project while the save dialog was open wrote a report")))
        return 6;
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);

    const QString projectBRequestBeforePause = projectBAudit
        .value(QStringLiteral("requestId")).toString();
    if (!assertCondition(clickNamed(window,
            QStringLiteral("pauseRegisteredProject_") + projectBId)
            && waitUntil([softwareModel, projectBId] {
                for (const QVariant &value : modelList(softwareModel, "registeredProjects")) {
                    const QVariantMap row = value.toMap();
                    if (row.value(QStringLiteral("projectId")).toString() == projectBId)
                        return row.value(QStringLiteral("paused")).toBool();
                }
                return false;
            }),
        QStringLiteral("project pause action did not persist through the formal page")))
        return 6;
    bool pausedSettingsReloaded = false;
    if (!QMetaObject::invokeMethod(softwareModel,
            "reloadRegisteredProjectSettingsForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(bool, pausedSettingsReloaded))
        || !pausedSettingsReloaded
        || !QMetaObject::invokeMethod(softwareModel, "selectRegisteredProject",
            Qt::DirectConnection, Q_ARG(QString, projectBId)))
        return 6;
    bool pausedAuditStarted = true;
    if (!QMetaObject::invokeMethod(softwareModel, "auditRegisteredProject",
            Qt::DirectConnection, Q_RETURN_ARG(bool, pausedAuditStarted),
            Q_ARG(QString, projectBId))
        || pausedAuditStarted
        || softwareModel->property("selectedProjectAudit").toMap()
            .value(QStringLiteral("state")).toString() != QStringLiteral("paused"))
        return 6;
    if (!assertCondition(clickNamed(window,
            QStringLiteral("pauseRegisteredProject_") + projectBId)
            && waitUntil([softwareModel, projectBId] {
                for (const QVariant &value : modelList(softwareModel, "registeredProjects")) {
                    const QVariantMap row = value.toMap();
                    if (row.value(QStringLiteral("projectId")).toString() == projectBId)
                        return !row.value(QStringLiteral("paused")).toBool();
                }
                return false;
            })
            && softwareModel->property("selectedProjectAudit").toMap()
                .value(QStringLiteral("requestId")).toString() == projectBRequestBeforePause,
        QStringLiteral("resuming project settings replayed a prior audit instead of preserving its result")))
        return 6;

    QMetaObject::invokeMethod(softwareModel, "selectRegisteredProject",
        Qt::DirectConnection, Q_ARG(QString, projectAId));
    const bool staleRequestFlowStarted = beginProjectReportSave();
    const QString staleRequestId = window->property(
        "projectAuditReportExpectedRequestId").toString();
    const QString staleRequestPath = temp.filePath(
        QStringLiteral("stale-request-project-report.json"));
    bool replacementAuditStarted = false;
    const bool replacementAuditRequested = staleRequestFlowStarted
        && !staleRequestId.isEmpty()
        && QMetaObject::invokeMethod(softwareModel, "auditRegisteredProject",
            Qt::DirectConnection, Q_RETURN_ARG(bool, replacementAuditStarted),
            Q_ARG(QString, projectAId))
        && replacementAuditStarted;
    const bool replacementAuditFinished = replacementAuditRequested
        && waitUntil([softwareModel, staleRequestId] {
            const QVariantMap audit = softwareModel->property(
                "selectedProjectAudit").toMap();
            return audit.value(QStringLiteral("state")).toString()
                    != QStringLiteral("auditing")
                && audit.value(QStringLiteral("requestId")).toString() != staleRequestId;
        });
    const QString replacementRequestId = softwareModel->property(
        "selectedProjectAudit").toMap().value(QStringLiteral("requestId")).toString();
    const bool staleRequestSaveInvoked = replacementAuditFinished
        && saveProjectReportThroughQml(staleRequestPath);
    const bool staleRequestReportRejected = staleRequestSaveInvoked
        && !replacementRequestId.isEmpty() && replacementRequestId != staleRequestId
        && !QFileInfo::exists(staleRequestPath)
        && projectReportResultText->property("text").toString()
            .contains(QStringLiteral("身份已变化"));
    if (!assertCondition(staleRequestReportRejected,
        QStringLiteral("a completed newer project audit did not invalidate the pending report identity")))
        return 6;
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);

    QString firstRequestId;
    QString latestRequestId;
    bool firstAuditStarted = false;
    bool secondAuditStarted = false;
    if (!QMetaObject::invokeMethod(softwareModel, "auditRegisteredProject",
            Qt::DirectConnection, Q_RETURN_ARG(bool, firstAuditStarted),
            Q_ARG(QString, projectAId))
        || !firstAuditStarted)
        return 6;
    firstRequestId = softwareModel->property("selectedProjectAudit").toMap()
        .value(QStringLiteral("requestId")).toString();
    if (!QMetaObject::invokeMethod(softwareModel, "auditRegisteredProject",
            Qt::DirectConnection, Q_RETURN_ARG(bool, secondAuditStarted),
            Q_ARG(QString, projectAId))
        || !secondAuditStarted)
        return 6;
    latestRequestId = softwareModel->property("selectedProjectAudit").toMap()
        .value(QStringLiteral("requestId")).toString();
    if (!assertCondition(!firstRequestId.isEmpty() && !latestRequestId.isEmpty()
            && firstRequestId != latestRequestId
            && waitUntil([softwareModel, latestRequestId] {
                const QVariantMap audit = softwareModel->property(
                    "selectedProjectAudit").toMap();
                return audit.value(QStringLiteral("state")).toString()
                        != QStringLiteral("auditing")
                    && audit.value(QStringLiteral("requestId")).toString() == latestRequestId;
            })
            && softwareModel->property("selectedProjectAudit").toMap()
                .value(QStringLiteral("requestId")).toString() == latestRequestId,
        QStringLiteral("stale project audit callback overwrote the newer request")))
        return 6;

    bool projectRemoved = false;
    const bool removalReportFlowStarted = beginProjectReportSave();
    const QString removalReportPath = temp.filePath(
        QStringLiteral("removed-project-report.json"));
    if (!removalReportFlowStarted
        || !QMetaObject::invokeMethod(softwareModel, "removeRegisteredProject",
            Qt::DirectConnection, Q_RETURN_ARG(bool, projectRemoved),
            Q_ARG(QString, projectAId))
        || !projectRemoved
        || !waitUntil([softwareModel] {
            return modelList(softwareModel, "registeredProjects").size() == 1;
        })
        || modelList(softwareModel, "registeredProjects").front().toMap()
            .value(QStringLiteral("projectId")).toString() != projectBId)
        return 6;
    const bool removedProjectSaveInvoked = saveProjectReportThroughQml(removalReportPath);
    if (!assertCondition(removedProjectSaveInvoked
            && !QFileInfo::exists(removalReportPath)
            && projectReportResultText->property("text").toString()
                .contains(QStringLiteral("没有选中仍登记的项目")),
        QStringLiteral("a pending report was written after its registered project was removed")))
        return 6;
    QMetaObject::invokeMethod(projectReportResultDialog, "close", Qt::DirectConnection);
    QMetaObject::invokeMethod(projectReportFileDialog, "reject", Qt::DirectConnection);
    if (!assertCondition(readProjectFile(QDir(projectAPath).filePath(QStringLiteral("package.json")))
                == projectAManifest
            && readProjectFile(QDir(projectAPath).filePath(QStringLiteral("package-lock.json")))
                == projectALock
            && readProjectFile(QDir(projectAPath).filePath(
                QStringLiteral("node_modules/alpha/package.json"))) == projectAAlphaInstall
            && readProjectFile(QDir(projectAPath).filePath(
                QStringLiteral("node_modules/@scope/beta/package.json"))) == projectAScopedInstall
            && readProjectFile(QDir(projectAPath).filePath(
                QStringLiteral("node_modules/private-client/package.json")))
                == projectAPrivateClientInstall
            && readProjectFile(QDir(projectBPath).filePath(QStringLiteral("package.json")))
                == projectBManifest
            && readProjectFile(QDir(projectBPath).filePath(
                QStringLiteral("node_modules/beta/package.json"))) == projectBInstall
            && readProjectFile(QDir(unregisteredPath).filePath(QStringLiteral("package.json")))
                == unregisteredManifest
            && readProjectFile(QDir(unregisteredPath).filePath(
                QStringLiteral("node_modules/outside-scope/package.json"))) == unregisteredInstall
            && softwareModel->property("completedRunId").toString()
                == completedRunBeforeProjectAudit
            && notificationService.service().callCount() == notificationsBeforeProjectAudit,
        QStringLiteral("project audit changed source files, global scan state, or desktop delivery")))
        return 6;
    window->setProperty("currentPageId", QStringLiteral("updates"));
    window->setProperty("currentPageTitle", QStringLiteral("更新任务"));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);

    const QVariantList notificationEvents = modelList(softwareModel, "notificationHistory");
    const QVariantMap initialNotification = notificationEvents.isEmpty()
        ? QVariantMap{} : notificationEvents.front().toMap();
    if (!assertCondition(notificationEvents.size() == 1
            && initialNotification.value(QStringLiteral("sourceCategory")).toString()
                == QStringLiteral("system")
            && initialNotification.value(QStringLiteral("pending")).toBool()
            && initialNotification.value(QStringLiteral("candidateVersion")).toString()
                == QStringLiteral("5.2-2")
            && initialNotification
                   .value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("accepted")
            && notificationService.service().callCount() == 1
            && notificationService.service().capabilityProbeCount() == 1
            && notificationService.service().lastSummary() == QStringLiteral("发现可更新软件")
            && notificationService.service().lastBody().contains(QStringLiteral("1 个可更新实例"))
            && !notificationService.service().lastBody().contains(QStringLiteral("mirror.invalid")),
        QStringLiteral("Core candidate did not reach the isolated service as one sanitized E2 summary: events=%1 state=%2 calls=%3 probes=%4 status=%5")
            .arg(notificationEvents.size())
            .arg(initialNotification.value(QStringLiteral("desktopDeliveryState")).toString())
            .arg(notificationService.service().callCount())
            .arg(notificationService.service().capabilityProbeCount())
            .arg(softwareModel->property("desktopNotificationStatus").toString())))
        return 6;
    // The homepage bell must use the real control/input path and preserve
    // the same Core event without another desktop delivery or transaction.
    if (!assertCondition(waitUntil([&] {
                return !projectReportResultDialog->property("visible").toBool()
                    && !projectReportFileDialog->property("visible").toBool();
            }), QStringLiteral("prior report dialogs did not finish closing before the header click")))
        return 6;
    const QVariantMap executionBeforeHeaderHistory = modelMap(softwareModel, "pacmanUpdateExecution");
    const int workerStartsBeforeHeaderHistory = pacmanWorkerStartCountForE2e(softwareModel);
    const QString runBeforeHeaderHistory = softwareModel->property("completedRunId").toString();
    window->setProperty("currentPageId", QStringLiteral("workbench"));
    window->setProperty("currentPageTitle", QStringLiteral("工作台"));
    {
        QSignalSpy headerHistoryFrame(window, &QQuickWindow::frameSwapped);
        window->update();
        if (!assertCondition(waitUntil([&] { return headerHistoryFrame.count() > 0; }),
            QStringLiteral("homepage header did not finish a real frame before input")))
            return 6;
    }
    QQuickItem *headerHistoryButton = findItem(window->contentItem(),
        QStringLiteral("workbenchHeaderActionButton"));
    QObject *headerHistoryDialog = findObject(window, QStringLiteral("notificationHistoryDialog"));
    if (!assertCondition(headerHistoryButton && headerHistoryButton->isVisible()
            && headerHistoryButton->isEnabled() && headerHistoryDialog,
        QStringLiteral("the formal homepage notification entry was not available")))
        return 6;
    QSignalSpy headerHistoryClicks(headerHistoryButton, SIGNAL(clicked()));
    if (!assertCondition(headerHistoryClicks.isValid(),
        QStringLiteral("could not observe actual header input activation")))
        return 6;
    const QPointF headerHistoryPoint = headerHistoryButton->mapToItem(window->contentItem(),
        QPointF(headerHistoryButton->width() / 2, headerHistoryButton->height() / 2));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, headerHistoryPoint.toPoint());
    if (!assertCondition(waitUntil([&] {
                return headerHistoryClicks.count() == 1
                    && headerHistoryDialog->property("opened").toBool();
            })
            && modelList(softwareModel, "notificationHistory") == notificationEvents
            && notificationService.service().callCount() == 1
            && notificationService.service().capabilityProbeCount() == 1
            && modelMap(softwareModel, "pacmanUpdateExecution") == executionBeforeHeaderHistory
            && pacmanWorkerStartCountForE2e(softwareModel) == workerStartsBeforeHeaderHistory
            && softwareModel->property("completedRunId").toString() == runBeforeHeaderHistory,
        QStringLiteral("actual header click lost the Core event, replayed delivery, or changed execution state")))
        return 6;
    const QString coreCaptureDirectory = qEnvironmentVariable("COSMOS_CORE_CAPTURE_DIR");
    if (!coreCaptureDirectory.isEmpty()) {
        QSignalSpy notificationPaint(window, &QQuickWindow::frameSwapped);
        window->update();
        if (!assertCondition(waitUntil([&] { return notificationPaint.count() > 0; }),
            QStringLiteral("opened Core history did not render a frame for capture")))
            return 6;
        const QImage image = window->grabWindow();
        QFile captureFile(QDir(coreCaptureDirectory).filePath(
            QStringLiteral("core-header-notification-history.png")));
        if (!assertCondition(QDir(coreCaptureDirectory).exists() && !image.isNull()
                && captureFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                && captureFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                && image.save(&captureFile, "PNG"),
            QStringLiteral("could not save the private, new-only Core history frame")))
            return 6;
        captureFile.close();
        qInfo().noquote() << "[HEADER_HISTORY_CORE_CAPTURE]" << image.size();
    }
    qInfo().noquote() << "[HEADER_HISTORY_CORE_EVENT] clicks=" << headerHistoryClicks.count()
        << "events=" << notificationEvents.size()
        << "desktop_notify=" << notificationService.service().callCount()
        << "worker_starts=" << workerStartsBeforeHeaderHistory;
    QMetaObject::invokeMethod(headerHistoryDialog, "close", Qt::DirectConnection);
    if (!assertCondition(waitUntil([&] {
                return !headerHistoryDialog->property("visible").toBool();
            }), QStringLiteral("header history did not finish closing")))
        return 6;
    window->setProperty("currentPageId", QStringLiteral("updates"));
    window->setProperty("currentPageTitle", QStringLiteral("更新任务"));
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("notificationHistoryButton")),
        QStringLiteral("formal Main.qml notification history entry did not open")))
        return 6;
    QObject *notificationDialog = findObject(window, QStringLiteral("notificationHistoryDialog"));
    QQuickItem *notificationHistoryContent = notificationDialog
        ? notificationDialog->property("contentItem").value<QQuickItem *>() : nullptr;
    const bool notificationDialogVisible = notificationDialog
        && notificationDialog->property("visible").toBool();
    const bool notificationHistoryEntryVisible = notificationDialogVisible
        && waitUntil([notificationHistoryContent] {
            return findItem(notificationHistoryContent,
                QStringLiteral("notificationHistoryEntry_0")) != nullptr;
        });
    QObject *notificationHistoryListObject = notificationDialog
        ? findObject(notificationDialog, QStringLiteral("notificationHistoryList")) : nullptr;
    const QString notificationDialogDiagnostic = QStringLiteral(
        "formal notification history row was not visible in Main.qml: dialog=%1 content=%2 list=%3 listCount=%4 filtered=%5 total=%6")
        .arg(notificationDialogVisible ? QStringLiteral("visible") : QStringLiteral("closed"))
        .arg(notificationHistoryContent ? QStringLiteral("present") : QStringLiteral("missing"))
        .arg(notificationHistoryListObject ? QStringLiteral("present") : QStringLiteral("missing"))
        .arg(notificationHistoryListObject
            ? notificationHistoryListObject->property("count").toInt() : -1)
        .arg(softwareModel->property("notificationHistoryCount").toInt())
        .arg(softwareModel->property("notificationHistoryTotalCount").toInt());
    if (!assertCondition(notificationDialogVisible && notificationHistoryEntryVisible,
        notificationDialogDiagnostic))
        return 6;
    QQuickItem *notificationDelivery = findItem(notificationHistoryContent,
        QStringLiteral("notificationHistoryDelivery_0"));
    if (!assertCondition(notificationDelivery
            && notificationDelivery->property("text").toString()
                .contains(QStringLiteral("服务已接受请求"))
            && notificationDelivery->property("text").toString()
                .contains(QStringLiteral("不代表已显示")),
        QStringLiteral("formal QML did not distinguish service acceptance from display")))
        return 6;
    if (!assertCondition(setNotificationFilters(softwareModel,
            {{QStringLiteral("readState"), QStringLiteral("unread")},
             {QStringLiteral("pendingState"), QStringLiteral("pending")},
             {QStringLiteral("sourceCategory"), QStringLiteral("system")}})
            && softwareModel->property("notificationHistoryCount").toInt() == 1,
        QStringLiteral("formal notification filters do not match persisted Core event")))
        return 6;
    if (!assertCondition(clearNotificationFilters(softwareModel),
        QStringLiteral("notification filters could not be cleared")))
        return 6;
    QObject *notificationRetention = findObject(window,
        QStringLiteral("notificationHistoryRetention"));
    if (!assertCondition(notificationRetention != nullptr,
        QStringLiteral("notification retention control is missing")))
        return 6;
    notificationRetention->setProperty("currentIndex", 0);
    if (!assertCondition(clickNamed(window, QStringLiteral("notificationHistoryRetentionSave"))
            && softwareModel->property("notificationHistoryRetentionDays").toInt() == 7,
        QStringLiteral("QML notification retention did not persist the selected 7-day policy")))
        return 6;
    const QString notificationId = notificationEvents.front().toMap()
        .value(QStringLiteral("eventId")).toString();
    bool markedRead = false;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel, "markNotificationRead",
                Qt::DirectConnection, Q_RETURN_ARG(bool, markedRead),
                Q_ARG(QString, notificationId), Q_ARG(bool, true))
            && markedRead
            && modelList(softwareModel, "notificationHistory").front().toMap()
                .value(QStringLiteral("read")).toBool()
            && modelList(softwareModel, "notificationHistory").front().toMap()
                .value(QStringLiteral("pending")).toBool(),
        QStringLiteral("marking Core notification read changed its pending fact")))
        return 6;
    if (!assertCondition(configureNotificationHistory(softwareModel, notificationDirectory)
            && modelList(softwareModel, "notificationHistory").front().toMap()
                .value(QStringLiteral("read")).toBool(),
        QStringLiteral("notification history did not reload persisted read state")))
        return 6;
    QMetaObject::invokeMethod(notificationDialog, "close", Qt::DirectConnection);
    if (!assertCondition(waitUntil([notificationDialog] {
            return !notificationDialog->property("visible").toBool();
        }), QStringLiteral("notification history dialog did not finish closing")))
        return 6;

    window->setProperty("currentPageId", QStringLiteral("settings"));
    const bool disableSwitchFound = waitUntil([window] {
        return findItem(window->contentItem(),
            QStringLiteral("desktopNotificationsEnabledSwitch")) != nullptr;
    });
    QQuickItem *disableSwitch = findItem(window->contentItem(),
        QStringLiteral("desktopNotificationsEnabledSwitch"));
    const QPointF disableSwitchCenter = disableSwitch
        ? disableSwitch->mapToItem(window->contentItem(),
            QPointF(disableSwitch->width() / 2.0, disableSwitch->height() / 2.0))
        : QPointF{};
    QQuickItem *disableSwitchHit = window->contentItem()->childAt(
        disableSwitchCenter.x(), disableSwitchCenter.y());
    const bool disableSwitchClicked = disableSwitchFound
        && clickNamed(window, QStringLiteral("desktopNotificationsEnabledSwitch"));
    const bool desktopNotificationsWereDisabled =
        !softwareModel->property("desktopNotificationsEnabled").toBool();
    const bool disabledNotificationProjected = desktopNotificationsWereDisabled
        && projectCandidateNotification(softwareModel, QStringLiteral("5.2-3"),
                                         QStringLiteral("notification-run-disabled"), 2);
    const bool disabledNotificationSuppressed = disabledNotificationProjected
        && notificationService.service().callCount() == 1
        && notificationGroupHasState(softwareModel, QStringLiteral("5.2-3"), 2,
                                     QStringLiteral("suppressed_disabled"));
    if (!assertCondition(disableSwitchFound && disableSwitchClicked
            && desktopNotificationsWereDisabled && disabledNotificationSuppressed,
        QStringLiteral("formal total-off control failed: switch_found=%1 visible=%2 enabled=%3 clicked=%4 model_enabled=%5 projected=%6 calls=%7 suppressed=%8 status=%9 geometry=%10x%11 padding=%12/%13 origin=%14,%15 window=%16x%17 center=%18,%19 hit=%20")
            .arg(disableSwitchFound)
            .arg(disableSwitch && disableSwitch->isVisible())
            .arg(disableSwitch && disableSwitch->isEnabled())
            .arg(disableSwitchClicked)
            .arg(softwareModel->property("desktopNotificationsEnabled").toBool())
            .arg(disabledNotificationProjected)
            .arg(notificationService.service().callCount())
            .arg(disabledNotificationSuppressed)
            .arg(softwareModel->property("desktopNotificationStatus").toString())
            .arg(disableSwitch ? disableSwitch->width() : 0)
            .arg(disableSwitch ? disableSwitch->height() : 0)
            .arg(disableSwitch ? disableSwitch->property("leftPadding").toDouble() : 0)
            .arg(disableSwitch ? disableSwitch->property("rightPadding").toDouble() : 0)
            .arg(disableSwitch ? disableSwitch->x() : 0)
            .arg(disableSwitch ? disableSwitch->y() : 0)
            .arg(window->width())
            .arg(window->height())
            .arg(disableSwitchCenter.x())
            .arg(disableSwitchCenter.y())
            .arg(disableSwitchHit ? disableSwitchHit->objectName() : QStringLiteral("none"))))
        return 6;
    if (!assertCondition(clickNamed(window, QStringLiteral("desktopNotificationsEnabledSwitch"))
            && softwareModel->property("desktopNotificationsEnabled").toBool()
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-3"),
                QStringLiteral("notification-run-disabled"), 2)
            && notificationService.service().callCount() == 1
            && clickNamed(window, QStringLiteral("doNotDisturbEnabledSwitch"))
            && softwareModel->property("doNotDisturbEnabled").toBool()
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-4"),
                                             QStringLiteral("notification-run-dnd"), 2)
            && notificationService.service().callCount() == 1
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-4"), 2,
                                         QStringLiteral("suppressed_dnd")),
        QStringLiteral("formal DND control failed to suppress a new grouped event")))
        return 6;
    if (!assertCondition(clickNamed(window, QStringLiteral("doNotDisturbEnabledSwitch"))
            && !softwareModel->property("doNotDisturbEnabled").toBool()
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-4"),
                QStringLiteral("notification-run-dnd"), 2)
            && notificationService.service().callCount() == 1
            && notificationService.stopService()
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-5"),
                                             QStringLiteral("notification-run-no-service"), 2)
            && notificationService.service().callCount() == 1
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-5"), 2,
                                         QStringLiteral("service_unavailable")),
        QStringLiteral("missing notification service was not isolated from history")))
        return 6;
    if (!assertCondition(notificationService.startService(),
        QStringLiteral("isolated notification service could not be restored")))
        return 6;
    if (!assertCondition(projectCandidateNotification(softwareModel, QStringLiteral("5.2-5"),
                QStringLiteral("notification-run-no-service"), 2)
            && notificationService.service().callCount() == 1
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-5"), 2,
                                         QStringLiteral("service_unavailable")),
        QStringLiteral("restoring the service replayed an event already recorded unavailable")))
        return 6;
    notificationService.service().setRejectRequests(true);
    if (!assertCondition(projectCandidateNotification(softwareModel, QStringLiteral("5.2-6"),
                QStringLiteral("notification-run-rejected"), 2)
            && notificationService.service().callCount() == 2
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-6"), 2,
                                         QStringLiteral("request_failed")),
        QStringLiteral("notification service rejection was not recorded as a failed request")))
        return 6;
    notificationService.service().setRejectRequests(false);
    if (!assertCondition(projectCandidateNotification(softwareModel, QStringLiteral("5.2-7"),
                QStringLiteral("notification-run-success"), 2)
            && notificationService.service().callCount() == 3
            && notificationService.service().capabilityProbeCount() == 3
            && notificationService.service().lastBody().contains(QStringLiteral("2 个可更新实例"))
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-7"), 2,
                                         QStringLiteral("accepted"))
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-7"),
                QStringLiteral("notification-run-success"), 2)
            && notificationService.service().callCount() == 3,
        QStringLiteral("same-run E2 grouping or event-identity de-duplication failed")))
        return 6;
    if (!assertCondition(projectSourceFailureNotification(softwareModel,
                QStringLiteral("notification-run-source-failure"))
            && notificationService.service().callCount() == 3,
        QStringLiteral("source failure generated an unapproved desktop notification")))
        return 6;
    QVariantMap sourceFailureEvent;
    for (const QVariant &value : modelList(softwareModel, "notificationHistory")) {
        const QVariantMap event = value.toMap();
        if (event.value(QStringLiteral("eventType")).toString()
                == QStringLiteral("source_unavailable")
            && event.value(QStringLiteral("relatedRunId")).toString()
                == QStringLiteral("notification-run-source-failure")) {
            sourceFailureEvent = event;
            break;
        }
    }
    bool reloadedSettings = false;
    if (!assertCondition(sourceFailureEvent.value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("silent_policy")
            && configureNotificationHistory(softwareModel, notificationDirectory)
            && notificationService.service().callCount() == 3
            && QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, reloadedSettings))
            && reloadedSettings
            && softwareModel->property("desktopNotificationsEnabled").toBool()
            && !softwareModel->property("doNotDisturbEnabled").toBool()
            && !softwareModel->property("scanRunning").toBool()
            && modelMap(softwareModel, "pacmanUpdateExecution")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("not_started"),
        QStringLiteral("history reload repeated delivery or notification settings failed to persist")))
        return 6;

    QSettings isolatedNotificationSettings(QSettings::IniFormat, QSettings::UserScope,
        QStringLiteral("Cosmos"), QStringLiteral("cosmos-software-version-manager"));
    isolatedNotificationSettings.setFallbacksEnabled(false);
    const QString savedRulesJson = isolatedNotificationSettings.value(
        QStringLiteral("notifications/deliveryRulesJson"), QStringLiteral("[]")).toString();
    isolatedNotificationSettings.setValue(QStringLiteral("notifications/deliveryRulesJson"),
                                          QStringLiteral("not-json"));
    isolatedNotificationSettings.sync();
    bool malformedSettingsReloaded = true;
    const bool malformedReloadInvoked = QMetaObject::invokeMethod(softwareModel,
        "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, malformedSettingsReloaded));
    const bool malformedSettingsFailedClosed = malformedReloadInvoked
        && !malformedSettingsReloaded
        && !softwareModel->property("desktopNotificationsEnabled").toBool()
        && softwareModel->property("doNotDisturbEnabled").toBool()
        && modelList(softwareModel, "desktopNotificationRules").isEmpty();
    isolatedNotificationSettings.setValue(QStringLiteral("notifications/deliveryRulesJson"),
                                          savedRulesJson);
    isolatedNotificationSettings.setValue(QStringLiteral("notifications/desktopEnabled"), true);
    isolatedNotificationSettings.setValue(QStringLiteral("notifications/doNotDisturb"), false);
    isolatedNotificationSettings.sync();
    bool restoredSettingsReloaded = false;
    const bool restoreReloadInvoked = QMetaObject::invokeMethod(softwareModel,
        "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, restoredSettingsReloaded));
    if (!assertCondition(malformedSettingsFailedClosed && restoreReloadInvoked
            && restoredSettingsReloaded
            && softwareModel->property("desktopNotificationsEnabled").toBool()
            && !softwareModel->property("doNotDisturbEnabled").toBool()
            && notificationService.service().callCount() == 3,
        QStringLiteral("malformed fine-grained settings did not fail closed or reload cleanly")))
        return 6;

    const QString legacyAdapterMute = QStringLiteral(
        R"json([{"eventType":"update_available","sourceId":"npm-global","instanceId":"","action":"mute"}])json");
    isolatedNotificationSettings.setValue(QStringLiteral("notifications/deliveryRulesJson"),
                                          legacyAdapterMute);
    isolatedNotificationSettings.sync();
    bool legacyRulesReloaded = false;
    const bool legacyRuleReloadInvoked = QMetaObject::invokeMethod(softwareModel,
        "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(bool, legacyRulesReloaded));
    const QVariantMap legacyNpmProjection = projectNpmQueryNotifications(
        softwareModel, QStringLiteral("7.0.0"),
        QStringLiteral("notification-run-legacy-adapter-rule"));
    const QVariantList legacyNpmEvents = notificationEventsForRun(
        softwareModel, QStringLiteral("notification-run-legacy-adapter-rule"));
    QSet<QString> legacyRegistryIdentities;
    bool allLegacyRuleEventsMuted = legacyNpmEvents.size() == 2;
    for (const QVariant &value : legacyNpmEvents) {
        const QVariantMap event = value.toMap();
        legacyRegistryIdentities.insert(
            event.value(QStringLiteral("querySourceIdentityId")).toString());
        allLegacyRuleEventsMuted = allLegacyRuleEventsMuted
            && event.value(QStringLiteral("sourceId")).toString()
                == QStringLiteral("npm-global")
            && event.value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("silent_policy");
    }
    if (!assertCondition(legacyRuleReloadInvoked && legacyRulesReloaded
            && modelList(softwareModel, "desktopNotificationRules").size() == 1
            && legacyNpmProjection.value(QStringLiteral("persisted")).toBool()
            && legacyNpmProjection.value(QStringLiteral("requestCount")).toInt() == 2
            && legacyNpmProjection.value(QStringLiteral("candidateCount")).toInt() == 2
            && legacyNpmProjection.value(QStringLiteral("exactSourceIdentityPresent")).toBool()
            && legacyRegistryIdentities.size() == 2 && !legacyRegistryIdentities.contains(QString{})
            && allLegacyRuleEventsMuted && notificationService.service().callCount() == 3,
        QStringLiteral("legacy adapter rule did not retain its whole-adapter scope for two exact npm Registry results")))
        return 6;
    isolatedNotificationSettings.setValue(QStringLiteral("notifications/deliveryRulesJson"),
                                          savedRulesJson);
    isolatedNotificationSettings.sync();
    bool rulesRestoredAfterLegacyTest = false;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel,
            "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(bool, rulesRestoredAfterLegacyTest))
            && rulesRestoredAfterLegacyTest
            && modelList(softwareModel, "desktopNotificationRules").isEmpty()
            && notificationService.service().callCount() == 3,
        QStringLiteral("restoring isolated settings after legacy-rule compatibility test changed history delivery")))
        return 6;

    window->setProperty("currentPageId", QStringLiteral("settings"));
    const bool notificationRuleEditorOpened = clickNamed(
        window, QStringLiteral("notificationRuleEditorToggle"));
    const bool notificationRuleControlsReady = notificationRuleEditorOpened && waitUntil([window] {
        return findItem(window->contentItem(), QStringLiteral("notificationRuleEventType"))
            && findItem(window->contentItem(), QStringLiteral("notificationRuleSourceId"))
            && findItem(window->contentItem(), QStringLiteral("notificationRuleQuerySourceIdentity"))
            && findItem(window->contentItem(), QStringLiteral("notificationRuleInstanceId"))
            && findItem(window->contentItem(), QStringLiteral("notificationRuleAction"))
            && findItem(window->contentItem(), QStringLiteral("notificationRuleSave"));
    });
    QQuickItem *ruleEventType = findItem(window->contentItem(),
        QStringLiteral("notificationRuleEventType"));
    QQuickItem *ruleSourceId = findItem(window->contentItem(),
        QStringLiteral("notificationRuleSourceId"));
    QQuickItem *ruleQuerySourceIdentity = findItem(window->contentItem(),
        QStringLiteral("notificationRuleQuerySourceIdentity"));
    QQuickItem *ruleInstanceId = findItem(window->contentItem(),
        QStringLiteral("notificationRuleInstanceId"));
    QQuickItem *ruleAction = findItem(window->contentItem(),
        QStringLiteral("notificationRuleAction"));
    const QString firstInstanceId = notificationEvents.front().toMap()
        .value(QStringLiteral("instanceId")).toString();
    const bool instanceRuleEntered = notificationRuleControlsReady
        && !firstInstanceId.isEmpty()
        && ruleEventType->setProperty("currentIndex", 0)
        && ruleSourceId->setProperty("text", QString{})
        && ruleInstanceId->setProperty("text", firstInstanceId)
        && ruleAction->setProperty("currentIndex", 1)
        && clickNamed(window, QStringLiteral("notificationRuleSave"));
    QVariantList configuredRules = modelList(softwareModel, "desktopNotificationRules");
    bool notificationRulesReloaded = false;
    const bool notificationSettingsReloadInvoked = QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, notificationRulesReloaded));
    const QVariantList rulesAfterReload = modelList(softwareModel, "desktopNotificationRules");
    if (!assertCondition(instanceRuleEntered && configuredRules.size() == 1
            && configuredRules.front().toMap().value(QStringLiteral("instanceId")).toString()
                == firstInstanceId
            && notificationSettingsReloadInvoked && notificationRulesReloaded
            && rulesAfterReload.size() == 1,
        QStringLiteral("formal QML rule save/reload failed: controls=%1 entered=%2 before=%3 after=%4 eventValue=%5 actionValue=%6 status=%7")
            .arg(notificationRuleControlsReady).arg(instanceRuleEntered)
            .arg(configuredRules.size()).arg(rulesAfterReload.size())
            .arg(ruleEventType ? ruleEventType->property("currentValue").toString()
                               : QStringLiteral("<missing>"))
            .arg(ruleAction ? ruleAction->property("currentValue").toString()
                            : QStringLiteral("<missing>"))
            .arg(softwareModel->property("desktopNotificationStatus").toString())))
        return 6;
    if (!assertCondition(projectCandidateNotification(softwareModel, QStringLiteral("5.2-8"),
                QStringLiteral("notification-run-instance-rule"), 2)
            && notificationService.service().callCount() == 4,
        QStringLiteral("instance-scoped rule did not filter before E2 grouping")))
        return 6;
    QVariantMap instanceRuleStates = notificationStatesForRun(
        softwareModel, QStringLiteral("notification-run-instance-rule"));
    const QString secondInstanceId = [&instanceRuleStates, &firstInstanceId] {
        for (auto it = instanceRuleStates.cbegin(); it != instanceRuleStates.cend(); ++it) {
            if (it.key() != firstInstanceId)
                return it.key();
        }
        return QString{};
    }();
    if (!assertCondition(instanceRuleStates.size() == 2
            && instanceRuleStates.value(firstInstanceId).toString()
                == QStringLiteral("silent_policy")
            && instanceRuleStates.value(secondInstanceId).toString()
                == QStringLiteral("accepted")
            && notificationService.service().lastBody().contains(
                QStringLiteral("1 个可更新实例")),
        QStringLiteral("muted instance entered the same-run summary or another instance inherited its rule")))
        return 6;

    if (!assertCondition(clickNamed(window, QStringLiteral("notificationRuleRemove_0"))
            && modelList(softwareModel, "desktopNotificationRules").isEmpty()
            && configureNotificationHistory(softwareModel, notificationDirectory)
            && QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, notificationRulesReloaded))
            && notificationRulesReloaded
            && notificationService.service().callCount() == 4,
        QStringLiteral("rule changes or history reload replayed a prior event")))
        return 6;

    ruleEventType->setProperty("currentIndex", 0);
    ruleSourceId->setProperty("text", QStringLiteral("flatpak-cli"));
    ruleInstanceId->setProperty("text", QString{});
    ruleAction->setProperty("currentIndex", 1);
    if (!assertCondition(clickNamed(window, QStringLiteral("notificationRuleSave"))
            && modelList(softwareModel, "desktopNotificationRules").size() == 1
            && projectMultiSourceNotification(softwareModel,
                QStringLiteral("notification-run-source-rule"), QStringLiteral("6.0"))
            && notificationService.service().callCount() == 5,
        QStringLiteral("source-bound rule did not isolate a second manager source")))
        return 6;
    const QVariantMap sourceRuleStates = notificationSourcesForRun(
        softwareModel, QStringLiteral("notification-run-source-rule"));
    const QVariantList sourceRuleEvents = notificationEventsForRun(
        softwareModel, QStringLiteral("notification-run-source-rule"));
    QSet<QString> sourceRuleInstanceIds;
    int flatpakMutedCount = 0;
    int pacmanAcceptedCount = 0;
    for (const QVariant &value : sourceRuleEvents) {
        const QVariantMap event = value.toMap();
        sourceRuleInstanceIds.insert(event.value(QStringLiteral("instanceId")).toString());
        if (event.value(QStringLiteral("sourceId")).toString() == QStringLiteral("flatpak-cli")
            && event.value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("silent_policy"))
            ++flatpakMutedCount;
        if (event.value(QStringLiteral("sourceId")).toString() == QStringLiteral("pacman")
            && event.value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("accepted"))
            ++pacmanAcceptedCount;
    }
    if (!assertCondition(sourceRuleStates.size() == 2 && sourceRuleEvents.size() == 3
            && sourceRuleInstanceIds.size() == 3 && flatpakMutedCount == 2
            && pacmanAcceptedCount == 1
            && sourceRuleStates.value(QStringLiteral("pacman")).toString()
                == QStringLiteral("accepted")
            && sourceRuleStates.value(QStringLiteral("flatpak-cli")).toString()
                == QStringLiteral("silent_policy")
            && notificationService.service().lastBody().contains(
                QStringLiteral("1 个可更新实例")),
        QStringLiteral("source identity rule leaked across same-name instances or counted a muted source")))
        return 6;

    ruleSourceId->setProperty("text", QStringLiteral("pacman"));
    ruleAction->setProperty("currentIndex", 1);
    const bool pacmanMuteSaved = clickNamed(window, QStringLiteral("notificationRuleSave"));
    ruleSourceId->setProperty("text", QString{});
    ruleAction->setProperty("currentIndex", 0);
    const bool eventAllowSaved = clickNamed(window, QStringLiteral("notificationRuleSave"));
    if (!assertCondition(pacmanMuteSaved && eventAllowSaved
            && modelList(softwareModel, "desktopNotificationRules").size() == 3
            && projectMultiSourceNotification(softwareModel,
                QStringLiteral("notification-run-rule-conflict"), QStringLiteral("6.1"))
            && notificationService.service().callCount() == 5,
        QStringLiteral("overlapping allow/mute rules did not fail closed before notification delivery")))
        return 6;
    const QVariantMap conflictStates = notificationSourcesForRun(
        softwareModel, QStringLiteral("notification-run-rule-conflict"));
    const QVariantList conflictEvents = notificationEventsForRun(
        softwareModel, QStringLiteral("notification-run-rule-conflict"));
    QSet<QString> conflictInstanceIds;
    for (const QVariant &value : conflictEvents)
        conflictInstanceIds.insert(value.toMap()
            .value(QStringLiteral("instanceId")).toString());
    if (!assertCondition(conflictStates.size() == 2 && conflictEvents.size() == 3
            && conflictInstanceIds.size() == 3
            && conflictStates.value(QStringLiteral("pacman")).toString()
                == QStringLiteral("suppressed_rule_conflict")
            && conflictStates.value(QStringLiteral("flatpak-cli")).toString()
                == QStringLiteral("suppressed_rule_conflict"),
        QStringLiteral("unresolved rule priority did not remain explicit and suppressed")))
        return 6;

    ruleEventType->setProperty("currentIndex", 2);
    ruleSourceId->setProperty("text", QStringLiteral("flatpak-cli"));
    ruleAction->setProperty("currentIndex", 0);
    const QString optedInSourceFailureRun =
        QStringLiteral("notification-run-source-failure-opt-in");
    if (!assertCondition(clickNamed(window, QStringLiteral("notificationRuleSave"))
            && modelList(softwareModel, "desktopNotificationRules").size() == 4
            && projectSourceCheckFailureNotification(softwareModel, optedInSourceFailureRun)
            && notificationService.service().callCount() == 6,
        QStringLiteral("explicit source-check-failure allow rule did not reach E2 delivery")))
        return 6;
    const QVariantList optedInSourceFailureEvents = notificationEventsForRun(
        softwareModel, optedInSourceFailureRun);
    if (!assertCondition(optedInSourceFailureEvents.size() == 1
            && optedInSourceFailureEvents.front().toMap()
                .value(QStringLiteral("eventType")).toString()
                == QStringLiteral("source_check_failed")
            && optedInSourceFailureEvents.front().toMap()
                .value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("accepted")
            && notificationService.service().lastSummary()
                == QStringLiteral("更新来源检查失败")
            && notificationService.service().lastBody().contains(
                QStringLiteral("1 个来源检查失败"))
            && !notificationService.service().lastBody().contains(
                QStringLiteral("flatpak-cli")),
        QStringLiteral("opted-in source failure was not grouped into a privacy-safe summary")))
        return 6;

    // Explicit event-level allow rules remain subordinate to the existing global switch and DND.
    while (!modelList(softwareModel, "desktopNotificationRules").isEmpty()) {
        const QVariantMap rule = modelList(softwareModel, "desktopNotificationRules").front().toMap();
        if (!QMetaObject::invokeMethod(softwareModel, "removeDesktopNotificationRule",
                Qt::DirectConnection, Q_RETURN_ARG(bool, notificationRulesReloaded),
                Q_ARG(QString, rule.value(QStringLiteral("eventType")).toString()),
                Q_ARG(QString, rule.value(QStringLiteral("sourceId")).toString()),
                Q_ARG(QString, rule.value(QStringLiteral("querySourceIdentityId")).toString()),
                Q_ARG(QString, rule.value(QStringLiteral("instanceId")).toString()))
            || !notificationRulesReloaded)
            return 6;
    }
    ruleSourceId->setProperty("text", QString{});
    ruleInstanceId->setProperty("text", QString{});
    ruleAction->setProperty("currentIndex", 0);
    if (!assertCondition(clickNamed(window, QStringLiteral("notificationRuleSave"))
            && modelList(softwareModel, "desktopNotificationRules").size() == 1
            && clickNamed(window, QStringLiteral("desktopNotificationsEnabledSwitch"))
            && !softwareModel->property("desktopNotificationsEnabled").toBool()
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-9"),
                QStringLiteral("notification-run-rule-disabled"), 1)
            && notificationService.service().callCount() == 6
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-9"), 1,
                QStringLiteral("suppressed_disabled")),
        QStringLiteral("fine-grained allow rule bypassed the total notification switch")))
        return 6;
    if (!assertCondition(clickNamed(window, QStringLiteral("desktopNotificationsEnabledSwitch"))
            && clickNamed(window, QStringLiteral("doNotDisturbEnabledSwitch"))
            && projectCandidateNotification(softwareModel, QStringLiteral("5.2-10"),
                QStringLiteral("notification-run-rule-dnd"), 1)
            && notificationService.service().callCount() == 6
            && notificationGroupHasState(softwareModel, QStringLiteral("5.2-10"), 1,
                QStringLiteral("suppressed_dnd"))
            && clickNamed(window, QStringLiteral("doNotDisturbEnabledSwitch")),
        QStringLiteral("fine-grained allow rule bypassed DND or settings changes replayed an event")))
        return 6;

    bool invalidRuleAccepted = true;
    const bool invalidRuleInvoked = QMetaObject::invokeMethod(softwareModel,
        "setDesktopNotificationRule", Qt::DirectConnection,
        Q_RETURN_ARG(bool, invalidRuleAccepted),
        Q_ARG(QString, QStringLiteral("invented_event")),
        Q_ARG(QString, QStringLiteral("")), Q_ARG(QString, QStringLiteral("")),
        Q_ARG(QString, QStringLiteral("")),
        Q_ARG(QString, QStringLiteral("notify")));
    if (!assertCondition(invalidRuleInvoked && !invalidRuleAccepted
            && modelList(softwareModel, "desktopNotificationRules").size() == 1
            && modelList(softwareModel, "notificationHistory").size() > notificationEvents.size(),
        QStringLiteral("invalid rule value was accepted or an event was lost from application history")))
        return 6;

    if (!assertCondition(clickNamed(window, QStringLiteral("notificationRuleRemove_0"))
            && modelList(softwareModel, "desktopNotificationRules").isEmpty(),
        QStringLiteral("the existing broad test rule could not be removed before Registry-scope checks")))
        return 6;

    const QVariantMap legacyRegistryIdentitiesByPackage = npmRegistryIdentitiesForRun(
        softwareModel, QStringLiteral("notification-run-legacy-adapter-rule"));
    const QString registryAIdentity = legacyRegistryIdentitiesByPackage
        .value(QStringLiteral("@alpha/tool")).toString();
    const QString registryBIdentity = legacyRegistryIdentitiesByPackage
        .value(QStringLiteral("@beta/tool")).toString();
    const int registryAOptionIndex = notificationIdentityOptionIndex(
        ruleQuerySourceIdentity, registryAIdentity);
    bool identityLabelsArePrivate = registryAOptionIndex > 0;
    const QVariantList registryIdentityOptions = ruleQuerySourceIdentity
        ? ruleQuerySourceIdentity->property("model").toList() : QVariantList{};
    for (const QVariant &value : registryIdentityOptions) {
        if (value.toMap().value(QStringLiteral("label")).toString().contains(
                QStringLiteral("://")))
            identityLabelsArePrivate = false;
    }
    const bool exactRegistryRuleSaved = identityLabelsArePrivate
        && !registryAIdentity.isEmpty() && !registryBIdentity.isEmpty()
        && registryAIdentity != registryBIdentity
        && ruleEventType->setProperty("currentIndex", 0)
        && ruleSourceId->setProperty("text", QStringLiteral("npm-global"))
        && ruleQuerySourceIdentity->setProperty("currentIndex", registryAOptionIndex)
        && ruleInstanceId->setProperty("text", QString{})
        && ruleAction->setProperty("currentIndex", 1)
        && clickNamed(window, QStringLiteral("notificationRuleSave"));
    configuredRules = modelList(softwareModel, "desktopNotificationRules");
    if (!assertCondition(exactRegistryRuleSaved && configuredRules.size() == 1
            && configuredRules.front().toMap()
                .value(QStringLiteral("querySourceIdentityId")).toString() == registryAIdentity
            && QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, notificationRulesReloaded))
            && notificationRulesReloaded,
        QStringLiteral("formal settings did not persist one private, exact npm Registry rule")))
        return 6;

    const QString exactRegistryRun = QStringLiteral("notification-run-npm-exact-source");
    const QVariantMap exactRegistryProjection = projectNpmQueryNotifications(
        softwareModel, QStringLiteral("7.0.1"), exactRegistryRun);
    const QVariantList exactRegistryEvents = notificationEventsForRun(
        softwareModel, exactRegistryRun);
    QString registryAState;
    QString registryBState;
    for (const QVariant &value : exactRegistryEvents) {
        const QVariantMap event = value.toMap();
        const QString eventSourceIdentity = event.value(
            QStringLiteral("querySourceIdentityId")).toString();
        if (event.value(QStringLiteral("softwareId")).toString()
            == QStringLiteral("@alpha/tool")) {
            registryAState = event.value(QStringLiteral("desktopDeliveryState")).toString();
            if (eventSourceIdentity != registryAIdentity)
                registryAState.clear();
        } else if (event.value(QStringLiteral("softwareId")).toString()
                   == QStringLiteral("@beta/tool")) {
            registryBState = event.value(QStringLiteral("desktopDeliveryState")).toString();
            if (eventSourceIdentity != registryBIdentity)
                registryBState.clear();
        }
    }
    if (!assertCondition(exactRegistryProjection.value(QStringLiteral("persisted")).toBool()
            && exactRegistryProjection.value(QStringLiteral("requestCount")).toInt() == 2
            && exactRegistryProjection.value(QStringLiteral("exactSourceIdentityPresent")).toBool()
            && exactRegistryEvents.size() == 2
            && registryAState == QStringLiteral("silent_policy")
            && registryBState == QStringLiteral("accepted")
            && notificationService.service().callCount() == 7
            && notificationService.service().lastBody().contains(
                QStringLiteral("1 个可更新实例"))
            && !notificationService.service().lastBody().contains(QStringLiteral("registry-")),
        QStringLiteral("same npm adapter did not mute only Registry A before E2 grouping")))
        return 6;

    if (!assertCondition(configureNotificationHistory(softwareModel, notificationDirectory)
            && QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, notificationRulesReloaded))
            && notificationRulesReloaded
            && notificationService.service().callCount() == 7,
        QStringLiteral("history or exact-source rule reload redelivered an existing npm event")))
        return 6;

    const QString missingIdentityRun = QStringLiteral("notification-run-npm-source-unknown");
    const QVariantMap missingIdentityProjection = projectNpmQueryNotifications(
        softwareModel, QStringLiteral("7.0.2"), missingIdentityRun, true);
    const QVariantList missingIdentityEvents = notificationEventsForRun(
        softwareModel, missingIdentityRun);
    bool missingIdentityAllowedByDefault = missingIdentityEvents.size() == 2;
    for (const QVariant &value : missingIdentityEvents) {
        const QVariantMap event = value.toMap();
        missingIdentityAllowedByDefault = missingIdentityAllowedByDefault
            && event.value(QStringLiteral("querySourceIdentityId")).toString().isEmpty()
            && event.value(QStringLiteral("desktopDeliveryState")).toString()
                == QStringLiteral("accepted");
    }
    if (!assertCondition(missingIdentityProjection.value(QStringLiteral("persisted")).toBool()
            && missingIdentityProjection.value(QStringLiteral("requestCount")).toInt() == 2
            && !missingIdentityProjection.value(QStringLiteral("exactSourceIdentityPresent")).toBool()
            && missingIdentityAllowedByDefault
            && notificationService.service().callCount() == 8
            && notificationService.service().lastBody().contains(
                QStringLiteral("2 个可更新实例")),
        QStringLiteral("missing-identity projection failed: persisted=%1 requests=%2 exact=%3 events=%4 expectedStates=%5 calls=%6 body=%7 A=%8 B=%9")
            .arg(missingIdentityProjection.value(QStringLiteral("persisted")).toBool())
            .arg(missingIdentityProjection.value(QStringLiteral("requestCount")).toInt())
            .arg(missingIdentityProjection.value(
                QStringLiteral("exactSourceIdentityPresent")).toBool())
            .arg(missingIdentityEvents.size()).arg(missingIdentityAllowedByDefault)
            .arg(notificationService.service().callCount())
            .arg(notificationService.service().lastBody())
            .arg(missingIdentityEvents.value(0).toMap()
                .value(QStringLiteral("desktopDeliveryState")).toString())
            .arg(missingIdentityEvents.value(1).toMap()
                .value(QStringLiteral("desktopDeliveryState")).toString())))
        return 6;

    const QVariantMap duplicateMissingIdentityProjection = projectNpmQueryNotifications(
        softwareModel, QStringLiteral("7.0.2"), missingIdentityRun, true);
    if (!assertCondition(duplicateMissingIdentityProjection.value(
                QStringLiteral("persisted")).toBool()
            && duplicateMissingIdentityProjection.value(QStringLiteral("requestCount")).toInt() == 2
            && notificationService.service().callCount() == 8,
        QStringLiteral("repeating an event with missing Registry identity caused another Notify")))
        return 6;

    const int anyRegistryOptionIndex = notificationIdentityOptionIndex(
        ruleQuerySourceIdentity, QString{});
    const bool adapterRuleSaved = anyRegistryOptionIndex == 0
        && ruleEventType->setProperty("currentIndex", 0)
        && ruleSourceId->setProperty("text", QStringLiteral("npm-global"))
        && ruleQuerySourceIdentity->setProperty("currentIndex", anyRegistryOptionIndex)
        && ruleInstanceId->setProperty("text", QString{})
        && ruleAction->setProperty("currentIndex", 0)
        && clickNamed(window, QStringLiteral("notificationRuleSave"));
    if (!assertCondition(adapterRuleSaved
            && modelList(softwareModel, "desktopNotificationRules").size() == 2
            && QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, notificationRulesReloaded))
            && notificationRulesReloaded,
        QStringLiteral("adapter-level npm rule did not coexist with the precise Registry rule")))
        return 6;

    const QString conflictRegistryRun = QStringLiteral("notification-run-npm-rule-conflict");
    const QVariantMap conflictRegistryProjection = projectNpmQueryNotifications(
        softwareModel, QStringLiteral("7.0.3"), conflictRegistryRun);
    const QVariantList conflictRegistryEvents = notificationEventsForRun(
        softwareModel, conflictRegistryRun);
    registryAState.clear();
    registryBState.clear();
    for (const QVariant &value : conflictRegistryEvents) {
        const QVariantMap event = value.toMap();
        if (event.value(QStringLiteral("softwareId")).toString()
            == QStringLiteral("@alpha/tool"))
            registryAState = event.value(QStringLiteral("desktopDeliveryState")).toString();
        else if (event.value(QStringLiteral("softwareId")).toString()
                 == QStringLiteral("@beta/tool"))
            registryBState = event.value(QStringLiteral("desktopDeliveryState")).toString();
    }
    if (!assertCondition(conflictRegistryProjection.value(QStringLiteral("persisted")).toBool()
            && conflictRegistryProjection.value(QStringLiteral("requestCount")).toInt() == 2
            && conflictRegistryEvents.size() == 2
            && registryAState == QStringLiteral("suppressed_rule_conflict")
            && registryBState == QStringLiteral("accepted")
            && notificationService.service().callCount() == 9
            && notificationService.service().lastBody().contains(
                QStringLiteral("1 个可更新实例")),
        QStringLiteral("contradictory adapter and exact-Registry rules did not silence only their overlap")))
        return 6;

    if (!assertCondition(configureNotificationHistory(softwareModel, notificationDirectory)
            && QMetaObject::invokeMethod(softwareModel,
                "reloadDesktopNotificationSettingsForE2e", Qt::DirectConnection,
                Q_RETURN_ARG(bool, notificationRulesReloaded))
            && notificationRulesReloaded
            && notificationService.service().callCount() == 9,
        QStringLiteral("reloading conflicted npm history reissued an accepted summary")))
        return 6;

    if (!assertCondition(clickNamed(window, QStringLiteral("notificationRuleEditorToggle")),
        QStringLiteral("formal notification settings could not collapse the rule editor after use")))
        return 6;

    window->setProperty("currentPageId", QStringLiteral("updates"));

    auto runQmlDecision = [window](const QString &button, const QString &dialogButton) {
        if (!clickNamed(window, button)) {
            qWarning().noquote() << "PACMAN_DECISION_DIAGNOSTIC"
                << "stage=confirm_button" << "button=" << button
                << "page=" << window->property("currentPageId").toString()
                << "size=" << window->width() << 'x' << window->height();
            return false;
        }
        QObject *dialog = findObject(window, QStringLiteral("pacmanSystemConfirmationDialog"));
        if (!waitUntil([dialog] { return dialog && dialog->property("visible").toBool(); }, 1500)) {
            qWarning().noquote() << "PACMAN_DECISION_DIAGNOSTIC"
                << "stage=dialog_open" << "button=" << button
                << "dialog_found=" << (dialog != nullptr)
                << "page=" << window->property("currentPageId").toString()
                << "size=" << window->width() << 'x' << window->height();
            return false;
        }
        const bool clicked = clickNamed(window, dialogButton);
        if (!clicked)
            qWarning().noquote() << "PACMAN_DECISION_DIAGNOSTIC"
                << "stage=dialog_button" << "button=" << dialogButton
                << "dialog_visible=" << dialog->property("visible").toBool();
        return clicked;
    };

    QVariantMap rejectFixture = installFixture(softwareModel, QStringLiteral("ready"));
    if (!assertCondition(rejectFixture.value(QStringLiteral("preflight")).toMap()
                .value(QStringLiteral("state")).toString() == QStringLiteral("ready")
            && runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                              QStringLiteral("pacmanConfirmationRejectButton"))
            && modelMap(softwareModel, "pacmanUpdateConfirmation")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("rejected")
            && modelMap(softwareModel, "pacmanUpdateExecution")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("not_started"),
        QStringLiteral("QML rejection did not stay on the formal Core path")))
        return 7;

    QVariantMap cancelFixture = installFixture(softwareModel, QStringLiteral("ready"));
    if (!assertCondition(runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                                        QStringLiteral("pacmanConfirmationCancelButton"))
            && modelMap(softwareModel, "pacmanUpdateConfirmation")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("cancelled")
            && modelMap(softwareModel, "pacmanUpdateExecution")
                   .value(QStringLiteral("state")).toString() == QStringLiteral("not_started"),
        QStringLiteral("QML cancellation did not stay on the formal Core path")))
        return 8;

    QProcess broker;
    BrokerGuard brokerGuard(broker);
    const QString unknownBrokerDirectory = temp.filePath(QStringLiteral("broker-unknown"));
    if (!assertCondition(startBroker(broker, unknownBrokerDirectory,
                                     QStringLiteral("allow"), QStringLiteral("unknown")),
                         QStringLiteral("isolated unknown-preflight Broker failed to start")))
        return 9;
    const QVariantMap brokerUnknownFixture = installFixture(
        softwareModel, QStringLiteral("ready"));
    const bool brokerConfirmClicked = clickNamed(
        window, QStringLiteral("pacmanConfirmButton"));
    QObject *brokerConfirmationDialog = findObject(
        window, QStringLiteral("pacmanSystemConfirmationDialog"));
    const bool brokerConfirmationShown = waitUntil([brokerConfirmationDialog] {
        return brokerConfirmationDialog
            && brokerConfirmationDialog->property("visible").toBool();
    }, 1500);
    const bool brokerDecisionClicked = brokerConfirmationShown
        && clickNamed(window, QStringLiteral("pacmanConfirmationAcceptButton"));
    const bool brokerUnknownStopped = brokerDecisionClicked && waitUntil([softwareModel] {
            return modelMap(softwareModel, "pacmanUpdateExecution")
                .value(QStringLiteral("state")).toString() == QStringLiteral("blocked");
        });
    QQuickItem *brokerPreflightDetails = findItem(
        window->contentItem(), QStringLiteral("pacmanBrokerPreflightDetails"));
    const QVariantMap brokerUnknownExecution = modelMap(
        softwareModel, "pacmanUpdateExecution");
    const QVariantMap brokerUnknownPreflight = modelMap(softwareModel, "pacmanPreflight");
    const QVariantMap brokerUnknownConfirmation = modelMap(
        softwareModel, "pacmanUpdateConfirmation");
    const bool brokerUnknownNoChild = childPidFrom(brokerUnknownExecution).isEmpty();
    const bool brokerUnknownDetailsMatch = brokerPreflightDetails
        && brokerPreflightDetails->property("text").toString()
               .contains(QStringLiteral("未知，未授权"));
    const bool brokerUnknownProjectionPassed = !brokerUnknownFixture.isEmpty()
        && brokerUnknownStopped
            && authorizationCallCount(unknownBrokerDirectory) == 0
            && journal(unknownBrokerDirectory).isEmpty()
            && brokerUnknownNoChild
            && brokerUnknownDetailsMatch;
    if (!brokerUnknownProjectionPassed) {
        qWarning().noquote() << "BROKER_UNKNOWN_DIAGNOSTIC"
            << "fixture=" << !brokerUnknownFixture.isEmpty()
            << "confirm_clicked=" << brokerConfirmClicked
            << "dialog_shown=" << brokerConfirmationShown
            << "decision_clicked=" << brokerDecisionClicked
            << "blocked=" << brokerUnknownStopped
            << "preflight_state=" << brokerUnknownPreflight.value(QStringLiteral("state")).toString()
            << "preflight_id_present=" << !brokerUnknownPreflight.value(QStringLiteral("preflightId")).toString().isEmpty()
            << "confirmation_state=" << brokerUnknownConfirmation.value(QStringLiteral("state")).toString()
            << "execution_state=" << brokerUnknownExecution.value(QStringLiteral("state")).toString()
            << "execution_detail=" << brokerUnknownExecution.value(QStringLiteral("detail")).toString()
            << "broker_preflight_status=" << brokerUnknownExecution.value(QStringLiteral("brokerPreflightStatus")).toString()
            << "broker_preflight_detail=" << brokerUnknownExecution.value(QStringLiteral("brokerPreflightDetail")).toString()
            << "permission_state=" << brokerUnknownExecution.value(QStringLiteral("permissionState")).toString()
            << "executor_available=" << brokerUnknownExecution.value(QStringLiteral("executorAvailable")).toBool()
            << "authorization_calls=" << authorizationCallCount(unknownBrokerDirectory)
            << "journal_entries=" << journal(unknownBrokerDirectory).size()
            << "child_pid_empty=" << brokerUnknownNoChild
            << "details_found=" << (brokerPreflightDetails != nullptr)
            << "details_text=" << (brokerPreflightDetails
                ? brokerPreflightDetails->property("text").toString()
                : QStringLiteral("<missing>"));
    }
    if (!assertCondition(brokerUnknownProjectionPassed,
        QStringLiteral("formal model/QML did not preserve Broker-unknown as a no-authorization block"))) {
        stopBroker(broker);
        return 9;
    }
    // The blocked outcome arrives before QProcess::finished releases the
    // worker. Wait for that real boundary before installing another snapshot.
    if (!assertCondition(waitUntil([softwareModel] {
            return workerStoppedForE2e(softwareModel);
        }), QStringLiteral("blocked Broker worker did not finish before the next fixture"))) {
        stopBroker(broker);
        return 9;
    }
    stopBroker(broker);

    const QString successfulBrokerDirectory = temp.filePath(QStringLiteral("broker-success"));
    if (!assertCondition(startBroker(broker, successfulBrokerDirectory, QStringLiteral("allow")),
                         QStringLiteral("isolated success Broker failed to start")))
        return 9;

    const QVariantMap successFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const QVariantMap successPlan = successFixture.value(QStringLiteral("plan")).toMap();
    const QVariantMap successPreflight = successFixture.value(QStringLiteral("preflight")).toMap();
    const bool successIdentityMatches = successPlan.value(QStringLiteral("runId")).toString()
                == successPreflight.value(QStringLiteral("runId")).toString()
            && successPlan.value(QStringLiteral("runId")).toString()
                == successFixture.value(QStringLiteral("runId")).toString()
            && successPlan.value(QStringLiteral("planFingerprint")).toString().size() == 64
            && successPreflight.value(QStringLiteral("preflightId")).toString().size() > 0;
    const bool verificationFixturePrepared = successIdentityMatches
        && prepareVerificationScan(softwareModel, QStringLiteral("5.2-2"), false);
    const bool successDecisionSubmitted = verificationFixturePrepared
        && runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                          QStringLiteral("pacmanConfirmationAcceptButton"));
    if (!successIdentityMatches) {
        qWarning().noquote() << "PACMAN_IDENTITY_DIAGNOSTIC"
            << "fixture_keys=" << successFixture.keys().join(QLatin1Char(','))
            << "fixture_run=" << successFixture.value(QStringLiteral("runId")).toString()
            << "plan_run=" << successPlan.value(QStringLiteral("runId")).toString()
            << "preflight_run=" << successPreflight.value(QStringLiteral("runId")).toString()
            << "plan_state=" << successPlan.value(QStringLiteral("state")).toString()
            << "candidate_count=" << successPlan.value(QStringLiteral("candidateCount")).toInt()
            << "fingerprint_length="
                << successPlan.value(QStringLiteral("planFingerprint")).toString().size()
            << "preflight_id_present="
                << !successPreflight.value(QStringLiteral("preflightId")).toString().isEmpty()
            << "preflight_state=" << successPreflight.value(QStringLiteral("state")).toString();
    }
    if (!assertCondition(successIdentityMatches && verificationFixturePrepared
            && successDecisionSubmitted,
        QStringLiteral("QML could not submit current plan/preflight identity (identity=%1 verification=%2 decision=%3)")
            .arg(successIdentityMatches).arg(verificationFixturePrepared)
            .arg(successDecisionSubmitted)))
        return 10;

    const bool runningStateReceived = waitUntil([softwareModel] {
            const QVariantMap execution = modelMap(softwareModel, "pacmanUpdateExecution");
            return execution.value(QStringLiteral("state")).toString()
                    == QStringLiteral("running")
                && execution.value(QStringLiteral("interactionAvailable")).toBool();
        });
    if (!runningStateReceived) {
        const QVariantMap execution = modelMap(softwareModel, "pacmanUpdateExecution");
        const QString stateJson = QString::fromUtf8(
            QJsonDocument::fromVariant(execution).toJson(QJsonDocument::Compact));
        const QString journalJson = QString::fromUtf8(
            QJsonDocument(journal(successfulBrokerDirectory)).toJson(QJsonDocument::Compact));
        const QString brokerOutput = QString::fromUtf8(
            broker.readAllStandardOutput() + broker.readAllStandardError());
        stopBroker(broker);
        assertCondition(false, QStringLiteral(
            "formal model did not receive Broker running/interaction state; model=%1 journal=%2 broker=%3")
            .arg(stateJson, journalJson, brokerOutput));
        return 11;
    }

    if (!assertCondition(waitUntil([softwareModel] {
            return !childPidFrom(modelMap(softwareModel,
                "pacmanUpdateExecution")).isEmpty();
        }), QStringLiteral("formal model did not receive the test child output; model=%1 journal=%2")
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(
                     modelMap(softwareModel, "pacmanUpdateExecution"))
                     .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument(journal(successfulBrokerDirectory))
                     .toJson(QJsonDocument::Compact))))) {
        stopBroker(broker);
        return 12;
    }
    const QVariantMap runningExecution = modelMap(softwareModel, "pacmanUpdateExecution");
    const QString firstChildPid = childPidFrom(runningExecution);
    const QVariantMap runningHistory = historyForRun(softwareModel,
        successPlan.value(QStringLiteral("runId")).toString());
    if (!assertCondition(runningExecution.value(QStringLiteral("runId")).toString()
                == successPlan.value(QStringLiteral("runId")).toString()
            && runningExecution.value(QStringLiteral("planFingerprint")).toString()
                == successPlan.value(QStringLiteral("planFingerprint")).toString()
            && runningExecution.value(QStringLiteral("preflightId")).toString()
                == successPreflight.value(QStringLiteral("preflightId")).toString()
            && runningHistory.value(QStringLiteral("displayState")).toString()
                == QStringLiteral("执行中")
            && !firstChildPid.isEmpty(),
        QStringLiteral("running status or history lost the current transaction identity")))
        return 12;
    const QString initialTerminalOutput = runningExecution.value(QStringLiteral("output"))
        .toStringList().join(QLatin1Char('\n'));
    if (!assertCondition(initialTerminalOutput.contains(QStringLiteral("24x80"))
            && initialTerminalOutput.contains(QStringLiteral("CONTROL_TTY:present"))
            && initialTerminalOutput.contains(QStringLiteral("awaiting confirm key"))
            && !initialTerminalOutput.contains(QChar(0x1b)),
        QStringLiteral("Omarchy fake process did not receive a controlling 24x80 terminal prompt"))) {
        stopBroker(broker);
        return 12;
    }

    const QVariantMap competingFixture = installFixture(
        competingSoftwareModel, QStringLiteral("ready"));
    const QVariantMap competingDecision = decide(competingSoftwareModel, competingFixture,
                                                  QStringLiteral("confirm"));
    if (!assertCondition(competingDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("confirmed")
            && waitUntil([competingSoftwareModel] {
                return modelMap(competingSoftwareModel, "pacmanUpdateExecution")
                    .value(QStringLiteral("state")).toString() == QStringLiteral("blocked");
            })
            && authorizationCallCount(successfulBrokerDirectory) == 1
            && childPidFrom(modelMap(competingSoftwareModel,
                                     "pacmanUpdateExecution")).isEmpty(),
        QStringLiteral("a competing formal SoftwareModel started a second task"))) {
        stopBroker(broker);
        return 13;
    }

    QQuickItem *input = findItem(window->contentItem(),
                                 QStringLiteral("pacmanExecutionInput"));
    if (!assertCondition(input && input->isVisible() && input->isEnabled(),
                         QStringLiteral("formal QML did not expose the current-task input"))) {
        stopBroker(broker);
        return 14;
    }
    input->setProperty("text", QStringLiteral("x"));
    if (!assertCondition(QMetaObject::invokeMethod(input, "accepted", Qt::DirectConnection),
                         QStringLiteral("QML could not send an invalid confirmation key"))) {
        stopBroker(broker);
        return 15;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            const QString output = modelMap(softwareModel, "pacmanUpdateExecution")
                .value(QStringLiteral("output")).toStringList().join(QLatin1Char('\n'));
            return output.contains(QStringLiteral("invalid confirm key"));
        }), QStringLiteral("terminal did not report the rejected key before recovery"))) {
        stopBroker(broker);
        return 15;
    }
    input->setProperty("text", QStringLiteral("y"));
    if (!assertCondition(QMetaObject::invokeMethod(input, "accepted", Qt::DirectConnection),
                         QStringLiteral("QML could not send the confirmation key"))) {
        stopBroker(broker);
        return 15;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            const QString output = modelMap(softwareModel, "pacmanUpdateExecution")
                .value(QStringLiteral("output")).toStringList().join(QLatin1Char('\n'));
            return output.contains(QStringLiteral("PROCESS_FIXTURE: awaiting input"));
        }), QStringLiteral("terminal did not advance from confirmation to the next stage"))) {
        stopBroker(broker);
        return 15;
    }
    input->setProperty("text", QStringLiteral("invalid"));
    if (!assertCondition(QMetaObject::invokeMethod(input, "accepted", Qt::DirectConnection)
            && waitUntil([softwareModel] {
                const QString output = modelMap(softwareModel, "pacmanUpdateExecution")
                    .value(QStringLiteral("output")).toStringList().join(QLatin1Char('\n'));
                return output.contains(QStringLiteral("invalid input; retry"));
            }), QStringLiteral("terminal did not surface recoverable invalid input"))) {
        stopBroker(broker);
        return 15;
    }
    input->setProperty("text", QStringLiteral("stage-one"));
    if (!assertCondition(QMetaObject::invokeMethod(input, "accepted", Qt::DirectConnection)
            && waitUntil([softwareModel] {
                const QString output = modelMap(softwareModel, "pacmanUpdateExecution")
                    .value(QStringLiteral("output")).toStringList().join(QLatin1Char('\n'));
                return output.contains(QStringLiteral("awaiting second stage"));
            }), QStringLiteral("terminal did not retain the second interaction stage"))) {
        stopBroker(broker);
        return 15;
    }
    input->setProperty("text", QStringLiteral("continue"));
    if (!assertCondition(QMetaObject::invokeMethod(input, "accepted", Qt::DirectConnection),
                         QStringLiteral("QML interaction signal could not be delivered"))) {
        stopBroker(broker);
        return 15;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            return modelMap(softwareModel, "pacmanUpdateExecution")
                .value(QStringLiteral("state")).toString() == QStringLiteral("succeeded");
        }), QStringLiteral("formal model did not receive terminal Broker success"))) {
        stopBroker(broker);
        return 16;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            return modelMap(softwareModel, "pacmanUpdateVerification")
                .value(QStringLiteral("state")).toString() == QStringLiteral("verified_complete");
        }), QStringLiteral("successful execution did not receive a fresh matching pacman readback"))) {
        stopBroker(broker);
        return 16;
    }

    const QVariantMap succeeded = modelMap(softwareModel, "pacmanUpdateExecution");
    const QVariantList output = succeeded.value(QStringLiteral("output")).toList();
    const QString outputText = [&output] {
        QStringList lines;
        for (const QVariant &line : output)
            lines.push_back(line.toString());
        return lines.join(QLatin1Char('\n'));
    }();
    const QJsonArray successJournal = journal(successfulBrokerDirectory);
    const QJsonObject successEntry = successJournal.isEmpty()
        ? QJsonObject{} : successJournal.at(0).toObject();
    const QString uiStatus = findItem(window->contentItem(),
        QStringLiteral("pacmanExecutionStatus"))
            ? findItem(window->contentItem(), QStringLiteral("pacmanExecutionStatus"))
                  ->property("text").toString() : QString{};
    const QString uiOutput = findItem(window->contentItem(),
        QStringLiteral("pacmanExecutionOutput"))
            ? findItem(window->contentItem(), QStringLiteral("pacmanExecutionOutput"))
                  ->property("text").toString() : QString{};
    const QVariantMap verified = modelMap(softwareModel, "pacmanUpdateVerification");
    const QString successRunId = successPlan.value(QStringLiteral("runId")).toString();
    const QVariantList notificationsAtCompletion = modelList(softwareModel,
        "notificationHistory");
    const auto successNotification = std::find_if(
        notificationsAtCompletion.cbegin(), notificationsAtCompletion.cend(),
        [&successRunId](const QVariant &value) {
            const QVariantMap event = value.toMap();
            return event.value(QStringLiteral("eventType")).toString()
                    == QStringLiteral("system_update_completed")
                && event.value(QStringLiteral("relatedRunId")).toString() == successRunId;
        });
    const QVariantMap successfulNotification = successNotification
        == notificationsAtCompletion.cend() ? QVariantMap{} : successNotification->toMap();
    const QVariantMap successHistory = historyForRun(softwareModel,
        successPlan.value(QStringLiteral("runId")).toString());
    const QString successTaskId = successHistory.value(QStringLiteral("taskId")).toString();
    QFile storedSuccessFile(QDir(historyDirectory).filePath(
        QStringLiteral("tasks/%1.json").arg(successTaskId)));
    QJsonObject storedSuccess;
    if (storedSuccessFile.open(QIODevice::ReadOnly))
        storedSuccess = QJsonDocument::fromJson(storedSuccessFile.readAll()).object();
    const QJsonObject storedDiagnostic = storedSuccess
        .value(QStringLiteral("diagnosticLog")).toObject();
    const QJsonArray storedOutput = storedDiagnostic.value(QStringLiteral("output")).toArray();
    const QByteArray storedOutputBytes = QJsonDocument(storedOutput)
        .toJson(QJsonDocument::Compact);
    window->setProperty("detailPanelOpen", true);
    window->setProperty("detailTabIndex", 4);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QQuickItem *historyEntry = findItem(window->contentItem(),
        QStringLiteral("pacmanTransactionHistoryEntry_0"));
    QQuickItem *historyStatus = findItem(window->contentItem(),
        QStringLiteral("pacmanHistoryPersistenceStatus"));
    const QString uiVerificationStatus = findItem(window->contentItem(),
        QStringLiteral("pacmanVerificationStatus"))
            ? findItem(window->contentItem(), QStringLiteral("pacmanVerificationStatus"))
                  ->property("text").toString() : QString{};
    const QString uiVerificationDetails = findItem(window->contentItem(),
        QStringLiteral("pacmanVerificationDetails"))
            ? findItem(window->contentItem(), QStringLiteral("pacmanVerificationDetails"))
                  ->property("text").toString() : QString{};
    const bool notificationDialogOpened = activateButtonNamed(
        window, QStringLiteral("notificationHistoryButton"));
    const bool notificationFilterApplied = notificationDialogOpened
        && setNotificationFilters(softwareModel,
            {{QStringLiteral("sourceCategory"), QStringLiteral("system")},
             {QStringLiteral("outcome"), QStringLiteral("completed")}});
    QQuickItem *completedNotificationEntry = nullptr;
    QQuickItem *completedNotificationDetails = nullptr;
    const bool completedNotificationVisible = notificationFilterApplied
        && waitUntil([&] {
            completedNotificationEntry = findItem(notificationHistoryContent,
                QStringLiteral("notificationHistoryEntry_0"));
            completedNotificationDetails = findItem(notificationHistoryContent,
                QStringLiteral("notificationHistoryDetails_0"));
            return completedNotificationEntry && completedNotificationEntry->isVisible()
                && completedNotificationDetails && completedNotificationDetails->isVisible()
                && completedNotificationDetails->property("text").toString().contains(
                    QStringLiteral("系统更新已完成并通过更新后核验"))
                && completedNotificationDetails->property("text").toString().contains(
                    QStringLiteral("已完成"));
        });
    const bool completedNotificationReloaded = completedNotificationVisible
        && waitUntil([softwareModel] { return workerStoppedForE2e(softwareModel); })
        && configureNotificationHistory(softwareModel, notificationDirectory)
        && modelList(softwareModel, "notificationHistory").size() == 1
        && modelList(softwareModel, "notificationHistory").front().toMap()
            .value(QStringLiteral("relatedRunId")).toString() == successRunId
        && setNotificationFilters(softwareModel,
            {{QStringLiteral("sourceCategory"), QStringLiteral("system")},
             {QStringLiteral("outcome"), QStringLiteral("completed")} });
    const bool completedNotificationVisibleAfterReload = completedNotificationReloaded
        && waitUntil([&] {
            completedNotificationEntry = findItem(notificationHistoryContent,
                QStringLiteral("notificationHistoryEntry_0"));
            completedNotificationDetails = findItem(notificationHistoryContent,
                QStringLiteral("notificationHistoryDetails_0"));
            return completedNotificationEntry && completedNotificationEntry->isVisible()
                && completedNotificationDetails && completedNotificationDetails->isVisible()
                && completedNotificationDetails->property("text").toString().contains(
                    QStringLiteral("系统更新已完成并通过更新后核验"));
        });
    if (!assertCondition(succeeded.value(QStringLiteral("simulated")).toBool()
            && succeeded.value(QStringLiteral("runId")).toString()
                == successEntry.value(QStringLiteral("runId")).toString()
            && succeeded.value(QStringLiteral("planFingerprint")).toString()
                == successEntry.value(QStringLiteral("planFingerprint")).toString()
            && succeeded.value(QStringLiteral("preflightId")).toString()
                == successEntry.value(QStringLiteral("preflightId")).toString()
            && successEntry.value(QStringLiteral("state")).toString()
                == QStringLiteral("succeeded")
            && !succeeded.value(QStringLiteral("executionId")).toString().isEmpty()
            && succeeded.value(QStringLiteral("executionId")).toString()
                == successEntry.value(QStringLiteral("requestId")).toString()
            && verified.value(QStringLiteral("runId")).toString()
                == successPlan.value(QStringLiteral("runId")).toString()
            && successfulNotification.value(QStringLiteral("outcome")).toString()
                == QStringLiteral("completed")
            && !successfulNotification.value(QStringLiteral("pending")).toBool()
            && successfulNotification.value(QStringLiteral("relatedRunId")).toString()
                == successRunId
            && notificationFilterApplied
            && softwareModel->property("notificationHistoryCount").toInt() == 1
            && completedNotificationVisible
            && completedNotificationReloaded
            && completedNotificationVisibleAfterReload
            && completedNotificationEntry->property("text").toString()
                .contains(QStringLiteral("已解决"))
            && verified.value(QStringLiteral("planFingerprint")).toString()
                == successPlan.value(QStringLiteral("planFingerprint")).toString()
            && verified.value(QStringLiteral("preflightId")).toString()
                == successPreflight.value(QStringLiteral("preflightId")).toString()
            && verified.value(QStringLiteral("executionId")).toString()
                == successEntry.value(QStringLiteral("requestId")).toString()
            && verified.value(QStringLiteral("verificationRunId")).toString()
                != successPlan.value(QStringLiteral("runId")).toString()
            && verified.value(QStringLiteral("verificationCaptureId")).toString().startsWith(
                QStringLiteral("pacman-post-update-"))
            && verified.value(QStringLiteral("candidateCount")).toInt() == 1
            && verified.value(QStringLiteral("verifiedCount")).toInt() == 1
            && verified.value(QStringLiteral("packages")).toList().size() == 1
            && verified.value(QStringLiteral("packages")).toList().first().toMap()
                .value(QStringLiteral("actualVersion")).toString() == QStringLiteral("5.2-2")
            && !successTaskId.isEmpty()
            && successHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("verified_complete")
            && successHistory.value(QStringLiteral("resolved")).toBool()
            && successHistory.value(QStringLiteral("runId")).toString()
                == verified.value(QStringLiteral("runId")).toString()
            && successHistory.value(QStringLiteral("planFingerprint")).toString()
                == verified.value(QStringLiteral("planFingerprint")).toString()
            && successHistory.value(QStringLiteral("preflightId")).toString()
                == verified.value(QStringLiteral("preflightId")).toString()
            && successHistory.value(QStringLiteral("executionId")).toString()
                == verified.value(QStringLiteral("executionId")).toString()
            && successHistory.value(QStringLiteral("verificationRunId")).toString()
                == verified.value(QStringLiteral("verificationRunId")).toString()
            && successHistory.value(QStringLiteral("verificationCaptureId")).toString()
                == verified.value(QStringLiteral("verificationCaptureId")).toString()
            && !successHistory.value(QStringLiteral("verificationCompletedAtUtc")).toString().isEmpty()
            && storedSuccess.value(QStringLiteral("execution")).toObject()
                .value(QStringLiteral("state")).toString() == QStringLiteral("succeeded")
            && storedSuccess.value(QStringLiteral("verification")).toObject()
                .value(QStringLiteral("state")).toString()
                    == QStringLiteral("verified_complete")
            && storedSuccess.value(QStringLiteral("sourceEvidence")).toArray().size() == 1
            && storedSuccess.value(QStringLiteral("originalPlan")).toObject()
                .value(QStringLiteral("candidates")).toArray().first().toObject()
                .value(QStringLiteral("installedVersion")).toString() == QStringLiteral("5.2-1")
            && storedSuccess.value(QStringLiteral("originalPlan")).toObject()
                .value(QStringLiteral("candidates")).toArray().first().toObject()
                .value(QStringLiteral("candidateVersion")).toString() == QStringLiteral("5.2-2")
            && !storedSuccess.value(QStringLiteral("executionTime")).toObject()
                .value(QStringLiteral("startedAtUtc")).toString().isEmpty()
            && !storedSuccess.value(QStringLiteral("executionTime")).toObject()
                .value(QStringLiteral("finishedAtUtc")).toString().isEmpty()
            && storedOutputBytes.contains("PROCESS_FIXTURE: completed")
            && !storedOutputBytes.contains("alice")
            && !storedOutputBytes.contains("secret")
            && !storedOutputBytes.contains("token=fixture-secret")
            && historyEntry && historyEntry->isVisible()
            && historyEntry->property("text").toString()
                .contains(QStringLiteral("更新后核验完成"))
            && historyEntry->property("text").toString().contains(QStringLiteral("5.2-2"))
            && historyStatus && historyStatus->property("text").toString()
                .contains(QStringLiteral("180 天"))
            && authorizationCallCount(successfulBrokerDirectory) == 1
            && outputText.contains(QStringLiteral("PROCESS_FIXTURE: completed"))
            && !outputText.contains(QStringLiteral("alice"))
            && !outputText.contains(QStringLiteral("secret"))
            && !outputText.contains(QStringLiteral("token=fixture-secret"))
            && uiStatus.contains(QStringLiteral("隔离 fake executor"))
            && uiOutput.contains(QStringLiteral("PROCESS_FIXTURE: completed"))
            && uiVerificationStatus.contains(QStringLiteral("隔离回读夹具已匹配"))
            && uiVerificationDetails.contains(successPlan.value(QStringLiteral("runId")).toString())
            && uiVerificationDetails.contains(QStringLiteral("5.2-2"))
            && uiVerificationDetails.contains(QStringLiteral("不代表真实宿主安装状态")),
        QStringLiteral("Broker journal, formal model, or QML diverged for the successful transaction"))) {
        stopBroker(broker);
        return 17;
    }
    if (QObject *dialog = findObject(window, QStringLiteral("notificationHistoryDialog")))
        QMetaObject::invokeMethod(dialog, "close", Qt::DirectConnection);

    const QVariantList historyBeforeDiagnosticUi = modelList(softwareModel,
        "pacmanUpdateHistory");
    const QString latestTaskId = historyBeforeDiagnosticUi.isEmpty() ? QString{}
        : historyBeforeDiagnosticUi.front().toMap().value(QStringLiteral("taskId")).toString();
    const bool taskHistoryOpened = !latestTaskId.isEmpty()
        && activateButtonNamed(window, QStringLiteral("pacmanHistoryFilterButton"));
    QObject *taskHistoryDialog = findObject(window, QStringLiteral("pacmanHistoryDialog"));
    QQuickItem *taskHistoryContent = taskHistoryDialog
        ? taskHistoryDialog->property("contentItem").value<QQuickItem *>() : nullptr;
    const QString taskCopyButtonName = QStringLiteral("copyPacmanTaskDiagnostics_%1")
        .arg(latestTaskId);
    QQuickItem *taskCopyButton = findItem(taskHistoryContent, taskCopyButtonName);
    const bool taskCopyButtonReady = taskHistoryOpened && waitUntil([&] {
        taskCopyButton = findItem(taskHistoryContent, taskCopyButtonName);
        return taskHistoryDialog && taskHistoryDialog->property("visible").toBool()
            && taskCopyButton && taskCopyButton->isVisible() && taskCopyButton->isEnabled();
    });
    const bool taskDiagnosticsCopied = taskCopyButtonReady
        && QMetaObject::invokeMethod(taskCopyButton, "clicked", Qt::DirectConnection);
    const QString taskClipboard = QGuiApplication::clipboard()
        ? QGuiApplication::clipboard()->text() : QString{};
    const QJsonObject taskReport = QJsonDocument::fromJson(taskClipboard.toUtf8()).object();
    const QJsonObject exportedTask = taskReport;
    QObject *diagnosticResult = findObject(window,
        QStringLiteral("diagnosticResultDialog"));
    QObject *diagnosticResultText = findObject(window,
        QStringLiteral("diagnosticActionResult"));
    const QString diagnosticUiMessage = diagnosticResult && diagnosticResultText
            && diagnosticResult->property("visible").toBool()
        ? diagnosticResultText->property("text").toString() : QString{};
    if (!assertCondition(taskDiagnosticsCopied
            && exportedTask.value(QStringLiteral("taskId")).toString() == latestTaskId
            && exportedTask.value(QStringLiteral("taskState")).toString()
                == historyBeforeDiagnosticUi.front().toMap()
                    .value(QStringLiteral("taskState")).toString()
            && exportedTask.value(QStringLiteral("execution")).toObject()
                .value(QStringLiteral("runId")).toString()
                    == exportedTask.value(QStringLiteral("runId")).toString()
            && !taskClipboard.contains(QStringLiteral("alice"))
            && !taskClipboard.contains(QStringLiteral("secret"))
            && !taskClipboard.contains(QStringLiteral("token=fixture-secret"))
            && diagnosticUiMessage.contains(QStringLiteral("已复制脱敏事务诊断信息")),
        QStringLiteral("formal QML task diagnostic copy changed identity/state or exposed unredacted output")))
        return 27;
    if (diagnosticResult)
        QMetaObject::invokeMethod(diagnosticResult, "close", Qt::DirectConnection);
    QUrl taskExportUrl = QUrl::fromLocalFile(temp.filePath(QStringLiteral("task-diagnostics.json")));
    QVariantMap taskExportResult;
    const bool taskExportCalled = QMetaObject::invokeMethod(
        softwareModel, "exportPacmanTaskDiagnostics", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, taskExportResult), Q_ARG(QUrl, taskExportUrl),
        Q_ARG(QString, latestTaskId));
    QFile taskExportFile(taskExportUrl.toLocalFile());
    const bool taskExportRead = taskExportFile.open(QIODevice::ReadOnly);
    const QJsonObject taskExportDocument = taskExportRead
        ? QJsonDocument::fromJson(taskExportFile.readAll()).object() : QJsonObject{};
    if (!assertCondition(taskExportCalled
            && taskExportResult.value(QStringLiteral("success")).toBool()
            && taskExportRead
            && taskExportDocument.value(QStringLiteral("taskId")).toString() == latestTaskId
            && (taskExportFile.permissions() & (QFileDevice::ReadGroup
                    | QFileDevice::WriteGroup | QFileDevice::ReadOther
                    | QFileDevice::WriteOther)) == QFileDevice::Permissions{},
        QStringLiteral("persisted task diagnostics were not exported privately with their stored identity")))
        return 27;
    taskExportFile.close();
    if (QObject *historyDialog = findObject(window,
            QStringLiteral("pacmanHistoryDialog")))
        QMetaObject::invokeMethod(historyDialog, "close", Qt::DirectConnection);

    const QVariantMap replayDecision = decide(
        softwareModel, successFixture, QStringLiteral("confirm"));
    if (!assertCondition(replayDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("stale")
            && !replayDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && authorizationCallCount(successfulBrokerDirectory) == 1
            && journal(successfulBrokerDirectory).size() == 1,
        QStringLiteral("the completed plan remained confirmable after its verification scan"))) {
        stopBroker(broker);
        return 18;
    }

    const QVariantMap failedFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const bool failureTaskStarted =
        prepareVerificationScan(softwareModel, QStringLiteral("5.2-1"), false)
        && runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                          QStringLiteral("pacmanConfirmationAcceptButton"))
        && waitUntil([softwareModel] {
            const QVariantMap execution = modelMap(softwareModel, "pacmanUpdateExecution");
            return execution.value(QStringLiteral("state")).toString()
                    == QStringLiteral("running")
                && execution.value(QStringLiteral("interactionAvailable")).toBool()
                && execution.value(QStringLiteral("output")).toStringList().join(
                    QLatin1Char('\n')).contains(QStringLiteral("awaiting confirm key"));
        });
    QQuickItem *failureInput = findItem(window->contentItem(),
                                        QStringLiteral("pacmanExecutionInput"));
    const bool failureKeySent = failureTaskStarted && failureInput
        && failureInput->isVisible() && failureInput->isEnabled()
        && failureInput->setProperty("text", QStringLiteral("y"))
        && QMetaObject::invokeMethod(failureInput, "accepted", Qt::DirectConnection);
    const bool failureInputReady = failureKeySent && waitUntil([softwareModel] {
        return modelMap(softwareModel, "pacmanUpdateExecution")
            .value(QStringLiteral("output")).toStringList().join(QLatin1Char('\n'))
            .contains(QStringLiteral("PROCESS_FIXTURE: awaiting input"));
    });
    const bool failureDelivered = failureInputReady && failureInput
        && failureInput->setProperty("text", QStringLiteral("fail"))
        && QMetaObject::invokeMethod(failureInput, "accepted", Qt::DirectConnection);
    const bool failureReturned = failureDelivered && waitUntil([softwareModel] {
        return modelMap(softwareModel, "pacmanUpdateExecution")
            .value(QStringLiteral("state")).toString() == QStringLiteral("failed");
    });
    const bool failureReadbackReturned = failureReturned && waitUntil([softwareModel] {
        return modelMap(softwareModel, "pacmanUpdateVerification")
            .value(QStringLiteral("state")).toString() == QStringLiteral("execution_failed");
    });
    const QVariantMap failedExecution = modelMap(softwareModel, "pacmanUpdateExecution");
    const QVariantMap failedVerification = modelMap(softwareModel, "pacmanUpdateVerification");
    const QVariantMap failedHistory = historyForRun(softwareModel,
        failedFixture.value(QStringLiteral("runId")).toString());
    const QJsonArray failureJournal = journal(successfulBrokerDirectory);
    const QJsonObject failureEntry = failureJournal.size() < 2
        ? QJsonObject{} : failureJournal.at(1).toObject();
    QQuickItem *failureStatus = findItem(window->contentItem(),
                                          QStringLiteral("pacmanExecutionStatus"));
    QQuickItem *failureVerificationDetails = findItem(window->contentItem(),
        QStringLiteral("pacmanVerificationDetails"));
    QQuickItem *failureOutput = findItem(window->contentItem(),
                                          QStringLiteral("pacmanExecutionOutput"));
    const QString failureMessage = QStringLiteral("PROCESS_FIXTURE: operation failed");
    if (!assertCondition(failureReturned && failureReadbackReturned
            && failureEntry.value(QStringLiteral("runId")).toString()
                == failedFixture.value(QStringLiteral("runId")).toString()
            && failureEntry.value(QStringLiteral("state")).toString()
                == QStringLiteral("failed")
            && failedExecution.value(QStringLiteral("output")).toStringList()
                   .join(QLatin1Char('\n')).contains(failureMessage)
            && failedVerification.value(QStringLiteral("executionId")).toString()
                == failedExecution.value(QStringLiteral("executionId")).toString()
            && failedVerification.value(QStringLiteral("recoveryLevel")).toString()
                == QStringLiteral("A")
            && failedVerification.value(QStringLiteral("recoveryLevelLabel")).toString()
                == QStringLiteral("A · 已验证系统回退路径")
            && failedVerification.value(QStringLiteral("recoveryPoints")).toList().size() == 1
            && failedVerification.value(QStringLiteral("verifiedCount")).toInt() == 0
            && failedVerification.value(QStringLiteral("packages")).toList().size() == 1
            && failedVerification.value(QStringLiteral("packages")).toList().first().toMap()
                .value(QStringLiteral("state")).toString() == QStringLiteral("unchanged")
            && failedHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("execution_failed")
            && failedHistory.value(QStringLiteral("resolved")).toBool()
            && failedHistory.value(QStringLiteral("executionId")).toString()
                == failedExecution.value(QStringLiteral("executionId")).toString()
            && failedHistory.value(QStringLiteral("verification")).toMap()
                .value(QStringLiteral("state")).toString()
                    == QStringLiteral("execution_failed")
            && failedHistory.value(QStringLiteral("verification")).toMap()
                .value(QStringLiteral("packages")).toList().first().toMap()
                .value(QStringLiteral("actualVersion")).toString() == QStringLiteral("5.2-1")
            && failedHistory.value(QStringLiteral("manualInterventionState")).toString()
                == QStringLiteral("unknown")
            && !failedHistory.contains(QStringLiteral("needsUserIntervention"))
            && failedHistory.value(QStringLiteral("failureStage")).toString()
                == QStringLiteral("execution")
            && !failedHistory.value(QStringLiteral("failureStageDetail")).toString().isEmpty()
            && failedHistory.value(QStringLiteral("recoveryAssessment")).toMap()
                .value(QStringLiteral("level")).toString() == QStringLiteral("A")
            && failureStatus
            && failureStatus->property("text").toString().contains(QStringLiteral("失败"))
            && failureVerificationDetails
            && failureVerificationDetails->property("text").toString()
                .contains(QStringLiteral("人工处理判断待核实"))
            && failureVerificationDetails->property("text").toString()
                .contains(QStringLiteral("恢复能力：A · 已验证系统回退路径"))
            && failureVerificationDetails->property("text").toString()
                .contains(QStringLiteral("恢复点：仅测试夹具恢复点 fixture-root-42"))
            && failureOutput
            && failureOutput->property("text").toString().contains(failureMessage),
        QStringLiteral("failed child status/error or transaction-bound recovery evidence diverged across Broker, formal model, and QML"))) {
        stopBroker(broker);
        return 19;
    }
    const bool failedUnknownInterventionFilter = setHistoryFilters(softwareModel, {
        {QStringLiteral("phase"), QStringLiteral("execution_failed")},
        {QStringLiteral("needsUserIntervention"), QStringLiteral("unknown")}});
    const int unknownInterventionCount = softwareModel
        ->property("pacmanUpdateHistoryCount").toInt();
    QMetaObject::invokeMethod(softwareModel, "clearPacmanUpdateHistoryFilters",
                              Qt::DirectConnection);
    if (!assertCondition(failedUnknownInterventionFilter && unknownInterventionCount == 1,
        QStringLiteral("missing manual-intervention evidence was inferred from another task field"))) {
        stopBroker(broker);
        return 19;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            return workerStoppedForE2e(softwareModel);
        }), QStringLiteral("failed worker did not release before installing the next preflight"))) {
        stopBroker(broker);
        return 19;
    }

    const QString failedDiagnosticPath = temp.filePath(QStringLiteral("failed-task-diagnostics.json"));
    QVariantMap failedDiagnosticExport;
    const bool failedDiagnosticExportCalled = QMetaObject::invokeMethod(
        softwareModel, "exportPacmanTaskDiagnostics", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, failedDiagnosticExport),
        Q_ARG(QUrl, QUrl::fromLocalFile(failedDiagnosticPath)),
        Q_ARG(QString, failedHistory.value(QStringLiteral("taskId")).toString()));
    QFile failedDiagnosticFile(failedDiagnosticPath);
    const bool failedDiagnosticReadable = failedDiagnosticFile.open(QIODevice::ReadOnly);
    const QByteArray failedDiagnosticBytes = failedDiagnosticReadable
        ? failedDiagnosticFile.readAll() : QByteArray{};
    const QJsonObject failedDiagnostic =
        QJsonDocument::fromJson(failedDiagnosticBytes).object();
    const QJsonObject failedExecutionReport =
        failedDiagnostic.value(QStringLiteral("execution")).toObject();
    const QJsonObject failedVerificationReport =
        failedDiagnostic.value(QStringLiteral("verification")).toObject();
    const QJsonArray failedDiagnosticOutput = failedDiagnostic
        .value(QStringLiteral("diagnosticLog")).toObject()
        .value(QStringLiteral("output")).toArray();
    const QJsonObject failedDiagnosticRecovery = failedDiagnostic
        .value(QStringLiteral("recoveryAssessment")).toObject();
    const QJsonArray failedDiagnosticRecoveryPoints = failedDiagnosticRecovery
        .value(QStringLiteral("points")).toArray();
    if (!assertCondition(failedDiagnosticExportCalled
            && failedDiagnosticExport.value(QStringLiteral("success")).toBool()
            && failedDiagnosticReadable
            && failedDiagnostic.value(QStringLiteral("taskId")).toString()
                == failedHistory.value(QStringLiteral("taskId")).toString()
            && failedDiagnostic.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("execution_failed")
            && failedDiagnostic.value(QStringLiteral("failureStage")).toString()
                == QStringLiteral("execution")
            && failedDiagnostic.value(QStringLiteral("manualInterventionState")).toString()
                == QStringLiteral("unknown")
            && failedDiagnostic.contains(QStringLiteral("componentChangeScope"))
            && failedExecutionReport.value(QStringLiteral("state")).toString()
                == QStringLiteral("failed")
            && failedVerificationReport.value(QStringLiteral("state")).toString()
                == QStringLiteral("execution_failed")
            && failedDiagnosticRecovery.value(QStringLiteral("levelLabel")).toString()
                == failedVerification.value(QStringLiteral("recoveryLevelLabel")).toString()
            && failedVerificationReport.value(QStringLiteral("recoveryLevelLabel")).toString()
                == failedVerification.value(QStringLiteral("recoveryLevelLabel")).toString()
            && failedDiagnosticRecoveryPoints.size() == 1
            && failedDiagnosticRecoveryPoints.first().toString()
                == QStringLiteral("仅测试夹具恢复点 fixture-root-42")
            && !failedDiagnosticOutput.isEmpty()
            && failedDiagnosticOutput.at(failedDiagnosticOutput.size() - 1)
                .toString().contains(
                QStringLiteral("PROCESS_FIXTURE: operation failed"))
            && !failedDiagnosticBytes.contains("fixture-secret"),
        QStringLiteral("failed-task diagnostic export lost its stage/output or changed failure status"))) {
        stopBroker(broker);
        return 19;
    }
    failedDiagnosticFile.close();

    // A failed system transaction is deliberately journaled as unresolved and
    // must block later updates. Exercise the independent cancellation path
    // with its own empty private Broker journal instead of bypassing that gate.
    stopBroker(broker);
    if (!assertCondition(brokerServiceReleased(broker),
                         QStringLiteral("failure Broker name was not released before cancellation fixture")))
        return 19;
    const QString cancellationBrokerDirectory = temp.filePath(QStringLiteral("broker-cancel"));
    if (!assertCondition(startBroker(broker, cancellationBrokerDirectory,
                                     QStringLiteral("allow")),
                         QStringLiteral("isolated cancellation Broker failed to start")))
        return 19;

    const QVariantMap cancelledFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const bool cancellationPromptShown =
        prepareVerificationScan(softwareModel, QStringLiteral("5.2-1"), true)
        && runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                          QStringLiteral("pacmanConfirmationAcceptButton"))
        && waitUntil([softwareModel] {
            const QVariantMap execution = modelMap(softwareModel, "pacmanUpdateExecution");
            return execution.value(QStringLiteral("state")).toString()
                    == QStringLiteral("running")
                && execution.value(QStringLiteral("output")).toStringList().join(
                    QLatin1Char('\n')).contains(QStringLiteral("awaiting confirm key"));
        });
    QQuickItem *cancelInput = findItem(window->contentItem(),
                                       QStringLiteral("pacmanExecutionInput"));
    const bool cancelKeySent = cancellationPromptShown && cancelInput
        && cancelInput->setProperty("text", QStringLiteral("n"))
        && QMetaObject::invokeMethod(cancelInput, "accepted", Qt::DirectConnection);
    const bool cancellationReturned = cancelKeySent && waitUntil([softwareModel] {
        return modelMap(softwareModel, "pacmanUpdateExecution")
            .value(QStringLiteral("state")).toString() == QStringLiteral("cancelled");
    });
    const bool verificationCancellationStarted = cancellationReturned
        && waitUntil([softwareModel] {
            return modelMap(softwareModel, "pacmanUpdateVerification")
                    .value(QStringLiteral("state")).toString() == QStringLiteral("verifying")
                && verificationScanStarted(softwareModel);
        });
    const bool verificationCancelAccepted = verificationCancellationStarted
        && cancelVerification(softwareModel);
    if (verificationCancelAccepted)
        releaseVerificationScan(softwareModel);
    const bool verificationCancelled = verificationCancelAccepted
        && waitUntil([softwareModel] {
            return modelMap(softwareModel, "pacmanUpdateVerification")
                .value(QStringLiteral("state")).toString() == QStringLiteral("cancelled");
        });
    const QVariantMap cancelledExecution = modelMap(softwareModel, "pacmanUpdateExecution");
    const QVariantMap cancelledHistory = historyForRun(softwareModel,
        cancelledFixture.value(QStringLiteral("runId")).toString());
    const QJsonObject cancelledStored = storedHistory(historyDirectory,
        cancelledHistory.value(QStringLiteral("taskId")).toString());
    const QJsonArray cancelledJournal = journal(cancellationBrokerDirectory);
    const QJsonObject cancelledEntry = cancelledJournal.isEmpty()
        ? QJsonObject{} : cancelledJournal.at(0).toObject();
    QQuickItem *cancelStatus = findItem(window->contentItem(),
                                        QStringLiteral("pacmanExecutionStatus"));
    const bool cancellationConsistent = cancellationReturned && verificationCancelled
            && cancelledFixture.value(QStringLiteral("runId")).toString()
                == cancelledEntry.value(QStringLiteral("runId")).toString()
            && cancelledEntry.value(QStringLiteral("state")).toString()
                == QStringLiteral("cancelled")
            && cancelledExecution.value(QStringLiteral("output")).toStringList().join(
                QLatin1Char('\n')).contains(QStringLiteral("Update cancelled"))
            && cancelledExecution.value(QStringLiteral("output")).toStringList().join(
                QLatin1Char('\n')).contains(
                    QStringLiteral("cleanup after cancelled confirmation"))
            && cancelStatus
            && cancelStatus->property("text").toString().contains(QStringLiteral("已报告取消"))
            && modelMap(softwareModel, "pacmanUpdateVerification")
                   .value(QStringLiteral("runId")).toString()
                == cancelledFixture.value(QStringLiteral("runId")).toString()
            && cancelledHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("verification_cancelled")
            && !cancelledHistory.value(QStringLiteral("resolved")).toBool()
            && cancelledHistory.value(QStringLiteral("diagnosticLog")).isNull()
            && cancelledStored.value(QStringLiteral("execution")).toObject()
                .value(QStringLiteral("state")).toString() == QStringLiteral("cancelled")
            && cancelledStored.value(QStringLiteral("verification")).toObject()
                .value(QStringLiteral("state")).toString() == QStringLiteral("cancelled")
            && cancelledStored.value(QStringLiteral("diagnosticLog")).toObject()
                .value(QStringLiteral("output")).toArray().size() > 0
            && !cancelledStored.value(QStringLiteral("verificationRunId")).toString().isEmpty()
            && cancelledStored.value(QStringLiteral("verificationCaptureId")).toString()
                == modelMap(softwareModel, "pacmanUpdateVerification")
                    .value(QStringLiteral("verificationCaptureId")).toString();
    if (!cancellationConsistent) {
        qWarning().noquote() << "Cancellation diagnostics returned=" << cancellationReturned
                             << "run=" << cancelledFixture.value(QStringLiteral("runId"))
                             << "history=" << QJsonDocument(
                                    QJsonObject::fromVariantMap(cancelledHistory))
                                    .toJson(QJsonDocument::Compact)
                             << "storedHistory=" << QJsonDocument(cancelledStored)
                                    .toJson(QJsonDocument::Compact)
                             << "verification=" << QJsonDocument(
                                    QJsonObject::fromVariantMap(modelMap(
                                        softwareModel, "pacmanUpdateVerification")))
                                    .toJson(QJsonDocument::Compact)
                             << "journal=" << QJsonDocument(cancelledEntry)
                                    .toJson(QJsonDocument::Compact)
                             << "execution=" << QJsonDocument(
                                    QJsonObject::fromVariantMap(cancelledExecution))
                                    .toJson(QJsonDocument::Compact)
                             << "cancelledFixture=" << QJsonDocument(
                                    QJsonObject::fromVariantMap(cancelledFixture))
                                    .toJson(QJsonDocument::Compact)
                             << "status=" << (cancelStatus
                                    ? cancelStatus->property("text").toString()
                                    : QStringLiteral("<missing>"));
    }
    if (!assertCondition(cancellationConsistent,
        QStringLiteral("Omarchy cancellation was not preserved across Broker, SoftwareModel, and QML"))) {
        stopBroker(broker);
        return 19;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            return workerStoppedForE2e(softwareModel);
        }), QStringLiteral("cancelled worker did not release before the next transaction"))) {
        stopBroker(broker);
        return 19;
    }
    stopBroker(broker);

    const QString crashBrokerDirectory = temp.filePath(QStringLiteral("broker-crash"));
    if (!assertCondition(startBroker(broker, crashBrokerDirectory, QStringLiteral("allow")),
                         QStringLiteral("isolated crash Broker failed to start")))
        return 19;
    const QVariantMap crashFixture = installFixture(softwareModel, QStringLiteral("ready"));
    if (!assertCondition(runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                                        QStringLiteral("pacmanConfirmationAcceptButton"))
            && waitUntil([softwareModel] {
                const QVariantMap execution = modelMap(softwareModel, "pacmanUpdateExecution");
                return execution.value(QStringLiteral("state")).toString()
                        == QStringLiteral("running")
                    && execution.value(QStringLiteral("interactionAvailable")).toBool();
            }), QStringLiteral("crash-path task did not reach the isolated child"))) {
        stopBroker(broker);
        return 20;
    }
    if (!assertCondition(waitUntil([softwareModel] {
            return !childPidFrom(modelMap(softwareModel,
                "pacmanUpdateExecution")).isEmpty();
        }), QStringLiteral("crash-path child PID output did not arrive"))) {
        stopBroker(broker);
        return 20;
    }
    const QString crashChildPid = childPidFrom(
        modelMap(softwareModel, "pacmanUpdateExecution"));
    stopBroker(broker, true);
    const bool crashReported = waitUntil([softwareModel] {
        return modelMap(softwareModel, "pacmanUpdateExecution")
            .value(QStringLiteral("state")).toString()
            == QStringLiteral("outcome_unknown");
    });
    const QVariantMap crashExecution = modelMap(softwareModel, "pacmanUpdateExecution");
    const QVariantMap crashVerification = modelMap(softwareModel, "pacmanUpdateVerification");
    const QVariantMap crashHistory = historyForRun(softwareModel,
        crashFixture.value(QStringLiteral("runId")).toString());
    const QJsonObject crashStored = storedHistory(historyDirectory,
        crashHistory.value(QStringLiteral("taskId")).toString());
    QQuickItem *crashVerificationStatus = findItem(
        window->contentItem(), QStringLiteral("pacmanVerificationStatus"));
    if (!assertCondition(crashReported && !crashChildPid.isEmpty()
            && waitUntil([&crashChildPid] { return childGone(crashChildPid); }, 3000)
            && findItem(window->contentItem(), QStringLiteral("pacmanExecutionStatus"))
                   ->property("text").toString().contains(QStringLiteral("事务结果未知"))
            && crashVerification.value(QStringLiteral("state")).toString()
                == QStringLiteral("unknown")
            && crashVerification.value(QStringLiteral("executionState")).toString()
                == QStringLiteral("outcome_unknown")
            && crashVerification.value(QStringLiteral("detail")).toString()
                .contains(QStringLiteral("不会自动开始回读"))
            && crashVerification.value(QStringLiteral("runId")).toString()
                == crashFixture.value(QStringLiteral("runId")).toString()
            && crashVerification.value(QStringLiteral("executionId")).toString()
                == crashExecution.value(QStringLiteral("executionId")).toString()
            && crashHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("outcome_unknown")
            && !crashHistory.value(QStringLiteral("resolved")).toBool()
            && crashStored.value(QStringLiteral("execution")).toObject()
                .value(QStringLiteral("state")).toString()
                    == QStringLiteral("outcome_unknown")
            && crashStored.value(QStringLiteral("verification")).toObject()
                .value(QStringLiteral("state")).toString() == QStringLiteral("unknown")
            && !verificationScanStarted(softwareModel)
            && crashVerificationStatus
            && crashVerificationStatus->property("text").toString()
                .contains(QStringLiteral("状态待核实")),
        QStringLiteral("Broker crash was not reported as unknown or left a child running")))
        return 21;

    const QString deniedBrokerDirectory = temp.filePath(QStringLiteral("broker-denied"));
    if (!assertCondition(startBroker(broker, deniedBrokerDirectory, QStringLiteral("deny")),
                         QStringLiteral("isolated denial Broker failed to start")))
        return 22;
    const QVariantMap deniedFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const bool deniedReturned = runQmlDecision(QStringLiteral("pacmanConfirmButton"),
                                        QStringLiteral("pacmanConfirmationAcceptButton"))
            && waitUntil([softwareModel] {
                return modelMap(softwareModel, "pacmanUpdateExecution")
                    .value(QStringLiteral("state")).toString() == QStringLiteral("blocked");
            });
    QQuickItem *deniedStatus = findItem(window->contentItem(),
                                        QStringLiteral("pacmanExecutionStatus"));
    const QVariantMap deniedHistory = historyForRun(softwareModel,
        deniedFixture.value(QStringLiteral("runId")).toString());
    if (!assertCondition(deniedReturned
            && !deniedFixture.isEmpty()
            && authorizationCallCount(deniedBrokerDirectory) == 1
            && childPidFrom(modelMap(softwareModel,
                                     "pacmanUpdateExecution")).isEmpty()
            && deniedStatus
            && deniedStatus->property("text").toString().contains(QStringLiteral("执行未启动"))
            && deniedStatus->property("text").toString().contains(QStringLiteral("denied"))
            && deniedHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("execution_denied")
            && deniedHistory.value(QStringLiteral("resolved")).toBool(),
        QStringLiteral("denied task authorization started a child or was hidden from QML"))) {
        stopBroker(broker);
        return 23;
    }
    stopBroker(broker);
    if (!assertCondition(brokerServiceReleased(broker),
                         QStringLiteral("denial Broker process/name remained live; unavailable case is not isolated")))
        return 24;
    if (!assertCondition(waitUntil([softwareModel] {
            return workerStoppedForE2e(softwareModel);
        }), QStringLiteral("denial worker did not release before installing the unavailable-Broker fixture")))
        return 24;

    const QVariantMap unavailableFixture = installFixture(
        softwareModel, QStringLiteral("ready"));
    const bool unavailableDecisionAccepted = runQmlDecision(
        QStringLiteral("pacmanConfirmButton"),
        QStringLiteral("pacmanConfirmationAcceptButton"));
    const bool unavailableBecameBlocked = waitUntil([softwareModel] {
        return modelMap(softwareModel, "pacmanUpdateExecution")
            .value(QStringLiteral("state")).toString() == QStringLiteral("blocked");
    });
    const QVariantMap unavailableExecution = modelMap(softwareModel,
                                                       "pacmanUpdateExecution");
    const QVariantMap unavailableHistory = historyForRun(softwareModel,
        unavailableFixture.value(QStringLiteral("runId")).toString());
    const int denialCallsAfterUnavailable = authorizationCallCount(deniedBrokerDirectory);
    if (!assertCondition(unavailableDecisionAccepted
            && unavailableBecameBlocked
            && !unavailableExecution.value(QStringLiteral("detail")).toString().isEmpty()
            && unavailableExecution.value(QStringLiteral("permissionState")).toString()
                == QStringLiteral("unavailable")
            && unavailableExecution.value(QStringLiteral("detail")).toString()
                .contains(QStringLiteral("未启动事务"))
            && childPidFrom(unavailableExecution).isEmpty()
            && unavailableHistory.value(QStringLiteral("taskState")).toString()
                == QStringLiteral("execution_denied")
            && unavailableHistory.value(QStringLiteral("resolved")).toBool()
            && denialCallsAfterUnavailable == 1,
        QStringLiteral("unavailable Broker was not distinguished from authorization denial through the formal model; fixture=%1 execution=%2 auth_calls=%3")
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(unavailableFixture)
                     .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument::fromVariant(unavailableExecution)
                     .toJson(QJsonDocument::Compact)),
                 QString::number(denialCallsAfterUnavailable))))
        return 24;

    const bool workerStopped = waitUntil([softwareModel, competingSoftwareModel] {
        bool firstActive = true;
        bool secondActive = true;
        QMetaObject::invokeMethod(softwareModel, "pacmanWorkerActiveForE2e",
                                  Qt::DirectConnection, Q_RETURN_ARG(bool, firstActive));
        QMetaObject::invokeMethod(competingSoftwareModel, "pacmanWorkerActiveForE2e",
                                  Qt::DirectConnection, Q_RETURN_ARG(bool, secondActive));
        return !firstActive && !secondActive;
    });
    if (!assertCondition(workerStopped,
                         QStringLiteral("a test worker remained after all terminal states")))
        return 25;

    const QString capacityHistoryDirectory =
        temp.filePath(QStringLiteral("protected-capacity-history"));
    ecosystem::inventory::pacman::PacmanUpdateHistoryStore pressureStore(
        capacityHistoryDirectory);
    QString pressureError;
    if (!assertCondition(pressureStore.initialize(&pressureError), pressureError))
        return 25;
    auto pressureSettings = pressureStore.retentionSettings();
    pressureSettings.diagnosticCapacityBytes = 64;
    if (!assertCondition(pressureStore.setRetentionSettings(pressureSettings,
                                                            &pressureError), pressureError))
        return 25;
    const QString pressureNow = QDateTime::currentDateTimeUtc()
        .toString(Qt::ISODateWithMs);
    QJsonObject protectedCapacityRecord{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("taskId"), QStringLiteral("pacman-protected-capacity")},
        {QStringLiteral("runId"), QStringLiteral("run-protected-capacity")},
        {QStringLiteral("planFingerprint"), QStringLiteral("fp-protected-capacity")},
        {QStringLiteral("preflightId"), QStringLiteral("pf-protected-capacity")},
        {QStringLiteral("createdAtUtc"), pressureNow},
        {QStringLiteral("updatedAtUtc"), pressureNow},
        {QStringLiteral("resolved"), false},
        {QStringLiteral("taskState"), QStringLiteral("outcome_unknown")},
        {QStringLiteral("diagnosticLog"), QJsonObject{
            {QStringLiteral("updatedAtUtc"), pressureNow},
            {QStringLiteral("status"), QStringLiteral("available")},
            {QStringLiteral("truncated"), false},
            {QStringLiteral("output"), QJsonArray{QString(100, QLatin1Char('r'))}}}}};
    if (!assertCondition(pressureStore.upsert(protectedCapacityRecord, &pressureError),
                         pressureError))
        return 25;
    const QString capacityBrokerDirectory = temp.filePath(QStringLiteral("capacity-broker"));
    QProcess capacityBroker;
    if (!assertCondition(startBroker(capacityBroker, capacityBrokerDirectory,
                                     QStringLiteral("allow"))
            && configureHistory(softwareModel, capacityHistoryDirectory),
        QStringLiteral("could not prepare the protected-history capacity fixture")))
        return 25;
    const QVariantMap capacityFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const QVariantMap capacityDecision = decide(softwareModel, capacityFixture,
                                                  QStringLiteral("confirm"));
    const QVariantMap capacityExecution = modelMap(softwareModel, "pacmanUpdateExecution");
    if (!assertCondition(capacityDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && !capacityDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && capacityExecution.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && capacityExecution.value(QStringLiteral("permissionState")).toString()
                == QStringLiteral("not_requested")
            && capacityExecution.value(QStringLiteral("output")).toStringList().isEmpty()
            && authorizationCallCount(capacityBrokerDirectory) == 0
            && workerStoppedForE2e(softwareModel)
            && childPidFrom(capacityExecution).isEmpty(),
        QStringLiteral("protected history capacity did not block before Broker authorization and worker start"))) {
        stopBroker(capacityBroker);
        return 25;
    }
    stopBroker(capacityBroker);

    if (!assertCondition(configureHistory(softwareModel, historyDirectory),
        QStringLiteral("formal model could not reload persistent transaction history")))
        return 25;
    ecosystem::inventory::pacman::PacmanUpdateHistoryStore historyFixtureStore(historyDirectory);
    if (!assertCondition(historyFixtureStore.initialize(&pressureError), pressureError))
        return 25;
    QJsonObject partialRecord{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("taskId"), QStringLiteral("pacman-partial-e2e")},
        {QStringLiteral("runId"), QStringLiteral("run-partial-e2e")},
        {QStringLiteral("planFingerprint"), QStringLiteral("fp-partial-e2e")},
        {QStringLiteral("preflightId"), QStringLiteral("pf-partial-e2e")},
        {QStringLiteral("createdAtUtc"), pressureNow},
        {QStringLiteral("updatedAtUtc"), pressureNow},
        {QStringLiteral("resolved"), false},
        {QStringLiteral("taskState"), QStringLiteral("partially_verified")},
        {QStringLiteral("execution"), QJsonObject{
            {QStringLiteral("state"), QStringLiteral("succeeded")}}},
        {QStringLiteral("verification"), QJsonObject{
            {QStringLiteral("state"), QStringLiteral("partially_verified")},
            {QStringLiteral("detail"), QStringLiteral("隔离记录：部分包版本尚待核实")}}},
        {QStringLiteral("diagnosticLog"), QJsonObject{
            {QStringLiteral("updatedAtUtc"), pressureNow},
            {QStringLiteral("status"), QStringLiteral("available")},
            {QStringLiteral("output"), QJsonArray{QStringLiteral("partial verification fixture")}}}}};
    if (!assertCondition(historyFixtureStore.upsert(partialRecord, &pressureError)
            && configureHistory(softwareModel, historyDirectory), pressureError))
        return 25;

    const int authorizationsBeforeHistorySettings =
        authorizationCallCount(successfulBrokerDirectory);
    window->setProperty("detailPanelOpen", true);
    window->setProperty("detailTabIndex", 4);
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("pacmanHistoryRetentionButton")),
        QStringLiteral("formal history panel did not open retention settings")))
        return 25;
    QObject *retentionDialog = findObject(window, QStringLiteral("pacmanHistoryRetentionDialog"));
    QObject *summaryControl = findObject(window, QStringLiteral("pacmanHistorySummaryRetention"));
    QObject *customSummaryControl = findObject(window,
        QStringLiteral("pacmanHistoryCustomSummaryDays"));
    QObject *diagnosticDaysControl = findObject(window,
        QStringLiteral("pacmanHistoryDiagnosticRetentionDays"));
    QObject *capacityControl = findObject(window,
        QStringLiteral("pacmanHistoryDiagnosticCapacityBytes"));
    if (!assertCondition(retentionDialog && retentionDialog->property("visible").toBool()
            && summaryControl && customSummaryControl && diagnosticDaysControl && capacityControl,
        QStringLiteral("retention dialog controls are missing from formal Main.qml: dialog=%1 summary=%2 custom=%3 diagnostics=%4 capacity=%5")
            .arg(retentionDialog && retentionDialog->property("visible").toBool())
            .arg(summaryControl != nullptr).arg(customSummaryControl != nullptr)
            .arg(diagnosticDaysControl != nullptr).arg(capacityControl != nullptr)))
        return 25;
    summaryControl->setProperty("currentIndex", 6);
    customSummaryControl->setProperty("text", QStringLiteral("14"));
    diagnosticDaysControl->setProperty("text", QStringLiteral("7"));
    capacityControl->setProperty("text", QStringLiteral("16777216"));
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("pacmanHistoryRetentionSave")),
        QStringLiteral("retention settings could not be saved from formal Main.qml")))
        return 25;
    if (!assertCondition(waitUntil([retentionDialog] {
            return !retentionDialog->property("visible").toBool();
        }), QStringLiteral("retention settings dialog did not finish closing")))
        return 25;
    const QVariantMap configuredRetention = softwareModel
        ->property("pacmanHistoryRetentionSettings").toMap();
    if (!assertCondition(configuredRetention.value(QStringLiteral("taskSummaryRetentionDays")).toInt()
                == 14
            && configuredRetention.value(QStringLiteral("diagnosticRetentionDays")).toInt() == 7
            && configuredRetention.value(QStringLiteral("diagnosticCapacityBytes")).toLongLong()
                == 16777216
            && !retentionDialog->property("visible").toBool()
            && authorizationCallCount(successfulBrokerDirectory)
                == authorizationsBeforeHistorySettings,
        QStringLiteral("history retention changes altered an unrelated authorization or failed to reach the model")))
        return 25;

    const QVariantMap validRetention{
        {QStringLiteral("taskSummaryRetentionDays"), 14},
        {QStringLiteral("diagnosticRetentionDays"), 7},
        {QStringLiteral("diagnosticCapacityBytes"), 16777216}};
    const QList<QPair<QString, QVariant>> invalidRetentionValues{
        {QStringLiteral("taskSummaryRetentionDays"), 14.5},
        {QStringLiteral("diagnosticRetentionDays"),
         std::numeric_limits<double>::quiet_NaN()},
        {QStringLiteral("diagnosticRetentionDays"), true},
        {QStringLiteral("diagnosticCapacityBytes"), QStringLiteral("16777216.5")},
        {QStringLiteral("diagnosticCapacityBytes"), 1073741825.0}};
    for (const auto &invalidValue : invalidRetentionValues) {
        QVariantMap invalidRetention = validRetention;
        invalidRetention.insert(invalidValue.first, invalidValue.second);
        if (!assertCondition(!setHistoryRetention(softwareModel, invalidRetention)
                && softwareModel->property("pacmanHistoryRetentionSettings").toMap()
                    == configuredRetention,
            QStringLiteral("invalid retention value changed persisted settings: %1")
                .arg(invalidValue.first)))
            return 25;
    }
    if (!assertCondition(authorizationCallCount(successfulBrokerDirectory)
            == authorizationsBeforeHistorySettings,
        QStringLiteral("retention validation changed Broker authorization count")))
        return 25;

    if (!assertCondition(configureHistory(softwareModel, historyDirectory)
            && softwareModel->property("pacmanHistoryRetentionSettings").toMap()
                .value(QStringLiteral("taskSummaryRetentionDays")).toInt() == 14
            && softwareModel->property("pacmanUpdateHistoryTotalCount").toInt() >= 2,
        QStringLiteral("retention settings or history did not survive a fresh store load")))
        return 25;

    const QVariantList successSources = successHistory
        .value(QStringLiteral("sourceEvidence")).toList();
    const QVariantMap successSource = successSources.isEmpty()
        ? QVariantMap{} : successSources.first().toMap();
    const QString successRun = successHistory.value(QStringLiteral("runId")).toString();
    const QDateTime successCreatedAt = QDateTime::fromString(
        successHistory.value(QStringLiteral("createdAtUtc")).toString(), Qt::ISODateWithMs);
    const QVariantMap successFilters{
        {QStringLiteral("instanceId"), successSource.value(QStringLiteral("instanceId"))},
        {QStringLiteral("source"), successSource.value(QStringLiteral("sourceUri"))},
        {QStringLiteral("phase"), QStringLiteral("verified_complete")},
        {QStringLiteral("errorType"), QStringLiteral("none")},
        {QStringLiteral("date"), successCreatedAt.toLocalTime().date().toString(Qt::ISODate)},
        {QStringLiteral("requiresReboot"), QStringLiteral("unknown")},
        {QStringLiteral("needsUserIntervention"), QStringLiteral("no")}};
    const bool successFiltersSet = setHistoryFilters(softwareModel, successFilters);
    const QVariantMap activeHistoryFilters = softwareModel
        ->property("pacmanUpdateHistoryFilters").toMap();
    if (!assertCondition(successFiltersSet
            && softwareModel->property("pacmanUpdateHistoryCount").toInt() == 1
            && historyForRun(softwareModel, successRun)
                .value(QStringLiteral("taskState")).toString()
                == QStringLiteral("verified_complete"),
        QStringLiteral("history filter mismatch: set=%1 active=%2 total=%3 filtered=%4 instance=%5 source=%6 date=%7 flags=%8/%9 task=%10")
            .arg(successFiltersSet ? QStringLiteral("true") : QStringLiteral("false"))
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(activeHistoryFilters)
                .toJson(QJsonDocument::Compact)))
            .arg(softwareModel->property("pacmanUpdateHistoryTotalCount").toInt())
            .arg(softwareModel->property("pacmanUpdateHistoryCount").toInt())
            .arg(successSource.value(QStringLiteral("instanceId")).toString())
            .arg(successSource.value(QStringLiteral("sourceUri")).toString())
            .arg(successFilters.value(QStringLiteral("date")).toString())
            .arg(successFilters.value(QStringLiteral("requiresReboot")).toString())
            .arg(successFilters.value(QStringLiteral("needsUserIntervention")).toString())
            .arg(successHistory.value(QStringLiteral("taskState")).toString())))
        return 25;
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("pacmanHistoryFilterButton")),
        QStringLiteral("formal history filter dialog did not open")))
        return 25;
    QObject *historyDialog = findObject(window, QStringLiteral("pacmanHistoryDialog"));
    QObject *filteredList = findObject(window, QStringLiteral("pacmanHistoryFilteredList"));
    QObject *filteredCount = findObject(window, QStringLiteral("pacmanHistoryFilterCount"));
    QQuickItem *filteredEntry = nullptr;
    const bool filteredEntryReady = waitUntil([&] {
        filteredEntry = qobject_cast<QQuickItem *>(findObject(historyDialog,
            QStringLiteral("pacmanHistoryFilteredEntry_0")));
        return filteredEntry
            && filteredEntry->property("text").toString()
                .contains(QStringLiteral("更新后核验完成"));
    });
    const QString filteredEntryText = filteredEntry
        ? filteredEntry->property("text").toString() : QStringLiteral("<missing>");
    const QString filteredCountText = filteredCount
        ? filteredCount->property("text").toString() : QStringLiteral("<missing>");
    if (!assertCondition(historyDialog && historyDialog->property("visible").toBool()
            && filteredList && filteredList->property("count").toInt() == 1
            && filteredCountText.startsWith(QStringLiteral("1 / "))
            && filteredEntryReady
            && filteredEntryText.contains(QStringLiteral("更新后核验完成")),
        QStringLiteral("QML filter count or result list diverged: dialog=%1 rows=%2 count=%3 entryReady=%4 entry=%5")
            .arg(historyDialog && historyDialog->property("visible").toBool())
            .arg(filteredList ? filteredList->property("count").toInt() : -1)
            .arg(filteredCountText)
            .arg(filteredEntryReady)
            .arg(filteredEntryText)))
        return 25;
    const QVariantMap invalidDateFilters{
        {QStringLiteral("date"), QStringLiteral("not-a-date")}};
    const bool invalidDateAccepted = setHistoryFilters(softwareModel, invalidDateFilters);
    if (!assertCondition(!invalidDateAccepted
            && softwareModel->property("pacmanUpdateHistoryCount").toInt() == 1
            && !softwareModel->property("pacmanHistoryFilterStatus").toString().isEmpty(),
        QStringLiteral("invalid date filter replaced valid persisted-history results")))
        return 25;
    QQuickItem *partialEntry = nullptr;
    const bool partialEntryReady = setHistoryFilters(softwareModel,
            {{QStringLiteral("phase"), QStringLiteral("partially_verified")}})
        && waitUntil([&] {
            partialEntry = findItem(window->contentItem(),
                QStringLiteral("pacmanHistoryFilteredEntry_0"));
            return partialEntry != nullptr
                && partialEntry->property("text").toString()
                    .contains(QStringLiteral("部分核验"))
                && softwareModel->property("pacmanUpdateHistoryCount").toInt() == 1;
        });
    if (!assertCondition(partialEntryReady
            && historyForRun(softwareModel, QStringLiteral("run-partial-e2e"))
                .value(QStringLiteral("displayState")).toString()
                == QStringLiteral("部分核验")
            && partialEntry->property("text").toString().contains(QStringLiteral("部分核验")),
        QStringLiteral("partial verification was not retained as unresolved history")))
        return 25;
    QMetaObject::invokeMethod(historyDialog, "close", Qt::DirectConnection);
    if (!assertCondition(softwareModel->property("pacmanUpdateHistoryTotalCount").toInt()
                > softwareModel->property("pacmanUpdateHistoryCount").toInt()
            && QMetaObject::invokeMethod(softwareModel, "clearPacmanUpdateHistoryFilters",
                Qt::DirectConnection),
        QStringLiteral("history filter clearing did not restore the complete persistent list")))
        return 25;

    QVariantMap summaryOnlyRetention = validRetention;
    summaryOnlyRetention.insert(QStringLiteral("diagnosticCapacityBytes"), 0);
    if (!assertCondition(setHistoryRetention(softwareModel, summaryOnlyRetention),
        QStringLiteral("zero diagnostic capacity could not be persisted as summary-only mode")))
        return 25;
    QCoreApplication::processEvents();
    QObject *historyPersistenceStatus = findObject(window,
        QStringLiteral("pacmanHistoryPersistenceStatus"));
    const QString summaryOnlyStatus = historyPersistenceStatus
        ? historyPersistenceStatus->property("text").toString() : QString{};
    if (!assertCondition(historyPersistenceStatus
            && summaryOnlyStatus.contains(QStringLiteral("新诊断输出不保存"))
            && !summaryOnlyStatus.contains(QStringLiteral("拒绝新事务"))
            && authorizationCallCount(successfulBrokerDirectory)
                == authorizationsBeforeHistorySettings,
        QStringLiteral("summary-only status incorrectly claimed capacity blocks new transactions")))
        return 25;

    const QString corruptHistoryPath = QDir(historyDirectory)
        .filePath(QStringLiteral("tasks/corrupt-cleanup-fixture.json"));
    QFile corruptHistoryRecord(corruptHistoryPath);
    if (!assertCondition(corruptHistoryRecord.open(QIODevice::WriteOnly)
            && corruptHistoryRecord.write("{") == 1,
        QStringLiteral("could not create isolated retention-cleanup failure fixture")))
        return 25;
    corruptHistoryRecord.close();
    if (!assertCondition(QFile::setPermissions(corruptHistoryPath,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner),
        QStringLiteral("could not make isolated corrupt record private")))
        return 25;

    const int authorizationsBeforeCleanupFailure =
        authorizationCallCount(successfulBrokerDirectory);
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("pacmanHistoryRetentionButton"))
            && retentionDialog->property("visible").toBool(),
        QStringLiteral("history retention dialog did not reopen for cleanup-failure test")))
        return 25;
    summaryControl->setProperty("currentIndex", 6);
    customSummaryControl->setProperty("text", QStringLiteral("14"));
    diagnosticDaysControl->setProperty("text", QStringLiteral("8"));
    capacityControl->setProperty("text", QStringLiteral("0"));
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("pacmanHistoryRetentionSave")),
        QStringLiteral("retention cleanup-failure save action could not be triggered")))
        return 25;
    QCoreApplication::processEvents();
    const QString cleanupFailureStatus = historyPersistenceStatus
        ? historyPersistenceStatus->property("text").toString() : QString{};
    if (!assertCondition(retentionDialog->property("visible").toBool()
            && cleanupFailureStatus.contains(QStringLiteral("清理未完成"))
            && softwareModel->property("pacmanUpdateHistoryTotalCount").toInt() == 0
            && authorizationCallCount(successfulBrokerDirectory)
                == authorizationsBeforeCleanupFailure,
        QStringLiteral("cleanup failure was reported as success or changed transaction authorization")))
        return 25;

    const QString storageBlocker = temp.filePath(QStringLiteral("history-storage-blocker"));
    QFile blockerFile(storageBlocker);
    if (!blockerFile.open(QIODevice::WriteOnly)
        || blockerFile.write("not a directory") < 0)
        return 26;
    blockerFile.close();
    const bool invalidStoreRejected = !configureHistory(
        softwareModel, QDir(storageBlocker).filePath(QStringLiteral("history")));
    const QString storageFailureBrokerDirectory =
        temp.filePath(QStringLiteral("broker-history-write-failure"));
    if (!assertCondition(invalidStoreRejected
            && startBroker(broker, storageFailureBrokerDirectory, QStringLiteral("allow")),
        QStringLiteral("could not prepare isolated history-write-failure fixture")))
        return 26;
    const QVariantMap storageFailureFixture = installFixture(
        softwareModel, QStringLiteral("ready"));
    const QVariantMap storageFailureDecision = decide(
        softwareModel, storageFailureFixture, QStringLiteral("confirm"));
    const QVariantMap storageFailureExecution = modelMap(
        softwareModel, "pacmanUpdateExecution");
    const QString storageFailureStatus = softwareModel
        ->property("pacmanHistoryPersistenceStatus").toString();
    if (!assertCondition(storageFailureDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && !storageFailureDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && storageFailureExecution.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && storageFailureExecution.value(QStringLiteral("permissionState")).toString()
                == QStringLiteral("not_requested")
            && storageFailureStatus.contains(QStringLiteral("写入失败"))
            && authorizationCallCount(storageFailureBrokerDirectory) == 0
            && workerStoppedForE2e(softwareModel)
            && childPidFrom(storageFailureExecution).isEmpty(),
        QStringLiteral("failed history persistence reached Broker authorization or child start"))) {
        stopBroker(broker);
        return 26;
    }

    if (QObject *dialog = findObject(window,
            QStringLiteral("pacmanHistoryRetentionDialog")))
        QMetaObject::invokeMethod(dialog, "close", Qt::DirectConnection);
    const QVariantMap runDiagnosticFixture = [&softwareModel] {
        QVariantMap result;
        QMetaObject::invokeMethod(softwareModel, "installRunDiagnosticFixtureForE2e",
            Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, result));
        return result;
    }();
    const QString diagnosticRunId = runDiagnosticFixture
        .value(QStringLiteral("runId")).toString();
    if (!assertCondition(!diagnosticRunId.isEmpty()
            && runDiagnosticFixture.value(QStringLiteral("captureId")).toString().size() > 0,
        QStringLiteral("formal Core diagnostic fixture did not retain its run/capture identity"))) {
        stopBroker(broker);
        return 28;
    }

    const int authorizationsBeforeDiagnosticActions =
        authorizationCallCount(storageFailureBrokerDirectory);
    const bool runCopyClicked = activateButtonNamed(window,
        QStringLiteral("copyCurrentRunDiagnosticsButton"));
    const QString runClipboard = QGuiApplication::clipboard()
        ? QGuiApplication::clipboard()->text() : QString{};
    const QJsonObject runReport = QJsonDocument::fromJson(runClipboard.toUtf8()).object();
    const QJsonArray runSourceErrors = runReport.value(QStringLiteral("sourceErrors")).toArray();
    const QJsonArray runFailedChecks = runReport.value(QStringLiteral("failedUpdateChecks")).toArray();
    QObject *runResultDialog = findObject(window, QStringLiteral("diagnosticResultDialog"));
    QObject *runResultText = findObject(window, QStringLiteral("diagnosticActionResult"));
    const QString runCopyMessage = runResultDialog && runResultText
            && runResultDialog->property("visible").toBool()
        ? runResultText->property("text").toString() : QString{};
    if (!assertCondition(runCopyClicked
            && runReport.value(QStringLiteral("runId")).toString() == diagnosticRunId
            && runReport.value(QStringLiteral("captureId")).toString()
                == runDiagnosticFixture.value(QStringLiteral("captureId")).toString()
            && runReport.value(QStringLiteral("scanState")).toString()
                == QStringLiteral("partial")
            && !runReport.value(QStringLiteral("diagnosticsComplete")).toBool()
            && !runSourceErrors.isEmpty()
            && runSourceErrors.at(0).toObject().value(QStringLiteral("sourceId")).toString()
                == QStringLiteral("flatpak")
            && runFailedChecks.size() == 1
            && runFailedChecks.at(0).toObject().value(QStringLiteral("status")).toString()
                == QStringLiteral("unavailable")
            && !runClipboard.contains(QStringLiteral("private-secret"))
            && !runClipboard.contains(QStringLiteral("run-secret"))
            && !runClipboard.contains(QStringLiteral("check-secret"))
            && !runClipboard.contains(QStringLiteral("user:private-secret"))
            && runCopyMessage.contains(QStringLiteral("已复制脱敏诊断信息")),
        QStringLiteral("Core→QML run diagnostics lost identity/state or exposed credentials"))) {
        stopBroker(broker);
        return 28;
    }

    QVariantMap staleCopyResult;
    const QString clipboardBeforeStaleCopy = QGuiApplication::clipboard()->text();
    const bool staleCopyCalled = QMetaObject::invokeMethod(
        softwareModel, "copyCompletedRunDiagnostics", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, staleCopyResult),
        Q_ARG(QString, diagnosticRunId + QStringLiteral("-stale")));
    if (!assertCondition(staleCopyCalled
            && !staleCopyResult.value(QStringLiteral("success")).toBool()
            && QGuiApplication::clipboard()->text() == clipboardBeforeStaleCopy,
        QStringLiteral("expired diagnostic identity changed the clipboard"))) {
        stopBroker(broker);
        return 28;
    }
    if (runResultDialog)
        QMetaObject::invokeMethod(runResultDialog, "close", Qt::DirectConnection);

    const bool runExportClicked = activateButtonNamed(window,
        QStringLiteral("exportCurrentRunDiagnosticsButton"));
    QObject *privacyDialog = findObject(window, QStringLiteral("diagnosticPrivacyDialog"));
    const bool privacyBoundToRun = runExportClicked && privacyDialog
        && privacyDialog->property("visible").toBool()
        && findObject(window, QStringLiteral("diagnosticPrivacyIdentity"))
        && findObject(window, QStringLiteral("diagnosticPrivacyIdentity"))
            ->property("text").toString().contains(diagnosticRunId);
    const bool privacyAccepted = privacyBoundToRun
        && QMetaObject::invokeMethod(privacyDialog, "accept", Qt::DirectConnection);
    QObject *fileDialog = findObject(window, QStringLiteral("diagnosticFileDialog"));
    const QString runExportPath = temp.filePath(QStringLiteral("run-diagnostics.json"));
    const bool saveDialogShown = privacyAccepted && fileDialog
        && waitUntil([fileDialog] { return fileDialog->property("visible").toBool(); });
    const bool saveDialogClosed = saveDialogShown
        && QMetaObject::invokeMethod(fileDialog, "reject", Qt::DirectConnection);
    const bool fileDialogAccepted = saveDialogClosed
        && QMetaObject::invokeMethod(window, "saveDiagnosticFile", Qt::DirectConnection,
            Q_ARG(QVariant, QVariant::fromValue(QUrl::fromLocalFile(runExportPath))));
    QFile runExportFile(runExportPath);
    const bool runExportRead = fileDialogAccepted && runExportFile.open(QIODevice::ReadOnly);
    const QByteArray runExportBytes = runExportRead ? runExportFile.readAll() : QByteArray{};
    const QJsonObject runExportDocument = QJsonDocument::fromJson(runExportBytes).object();
    const QFileDevice::Permissions publicPermissions = QFileDevice::ReadGroup
        | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther
        | QFileDevice::WriteOther | QFileDevice::ExeOther;
    if (!assertCondition(privacyBoundToRun && saveDialogShown && saveDialogClosed
            && fileDialogAccepted && runExportRead
            && runExportDocument.value(QStringLiteral("runId")).toString() == diagnosticRunId
            && !runExportBytes.contains("private-secret")
            && !runExportBytes.contains("run-secret")
            && !runExportBytes.contains("check-secret")
            && (runExportFile.permissions() & publicPermissions)
                == QFileDevice::Permissions{}
            && authorizationCallCount(storageFailureBrokerDirectory)
                == authorizationsBeforeDiagnosticActions,
        QStringLiteral("formal QML diagnostic export was not private, sanitized, identity-bound, or read-only"))) {
        stopBroker(broker);
        return 29;
    }
    runExportFile.close();
    QObject *exportResultDialog = findObject(window,
        QStringLiteral("diagnosticResultDialog"));
    const bool exportResultWasShown = exportResultDialog
        && exportResultDialog->property("visible").toBool();
    const bool exportResultClosed = exportResultDialog
        && QMetaObject::invokeMethod(exportResultDialog, "close", Qt::DirectConnection)
        && waitUntil([exportResultDialog] {
            return !exportResultDialog->property("visible").toBool();
        });
    if (!assertCondition(exportResultWasShown && exportResultClosed,
        QStringLiteral("formal diagnostic export result dialog did not close before the next UI interaction"))) {
        stopBroker(broker);
        return 29;
    }

    QVariantMap overwriteResult;
    const bool overwriteCalled = QMetaObject::invokeMethod(
        softwareModel, "exportCompletedRunDiagnostics", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, overwriteResult),
        Q_ARG(QUrl, QUrl::fromLocalFile(runExportPath)), Q_ARG(QString, diagnosticRunId));
    QFile verifyUnchangedExport(runExportPath);
    const bool unchangedExportRead = verifyUnchangedExport.open(QIODevice::ReadOnly);
    const QByteArray unchangedExport = unchangedExportRead
        ? verifyUnchangedExport.readAll() : QByteArray{};
    if (!assertCondition(overwriteCalled
            && !overwriteResult.value(QStringLiteral("success")).toBool()
            && unchangedExportRead && unchangedExport == runExportBytes,
        QStringLiteral("diagnostic export replaced an existing file after confirmation was absent"))) {
        stopBroker(broker);
        return 29;
    }

    const QString symlinkTarget = temp.filePath(QStringLiteral("diagnostic-target.txt"));
    const QString symlinkDestination = temp.filePath(QStringLiteral("diagnostic-link.json"));
    QFile symlinkTargetFile(symlinkTarget);
    const bool symlinkFixtureReady = symlinkTargetFile.open(QIODevice::WriteOnly)
        && symlinkTargetFile.write("preserve-existing") == 17;
    symlinkTargetFile.close();
    const bool symlinkCreated = symlinkFixtureReady
        && ::symlink(QFile::encodeName(symlinkTarget).constData(),
                     QFile::encodeName(symlinkDestination).constData()) == 0;
    QVariantMap symlinkExportResult;
    const bool symlinkExportCalled = symlinkCreated && QMetaObject::invokeMethod(
        softwareModel, "exportCompletedRunDiagnostics", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, symlinkExportResult),
        Q_ARG(QUrl, QUrl::fromLocalFile(symlinkDestination)),
        Q_ARG(QString, diagnosticRunId));
    QFile verifySymlinkTarget(symlinkTarget);
    const bool symlinkTargetPreserved = verifySymlinkTarget.open(QIODevice::ReadOnly)
        && verifySymlinkTarget.readAll() == QByteArrayLiteral("preserve-existing");
    QVariantMap unavailableDirectoryResult;
    const bool unavailableDirectoryCalled = QMetaObject::invokeMethod(
        softwareModel, "exportCompletedRunDiagnostics", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, unavailableDirectoryResult),
        Q_ARG(QUrl, QUrl::fromLocalFile(QStringLiteral("/dev/null/cosmos-diagnostic.json"))),
        Q_ARG(QString, diagnosticRunId));
    if (!assertCondition(symlinkCreated && symlinkExportCalled
            && !symlinkExportResult.value(QStringLiteral("success")).toBool()
            && symlinkTargetPreserved && unavailableDirectoryCalled
            && !unavailableDirectoryResult.value(QStringLiteral("success")).toBool()
            && authorizationCallCount(storageFailureBrokerDirectory)
                == authorizationsBeforeDiagnosticActions,
        QStringLiteral("diagnostic export did not safely reject symlinks/write failures"))) {
        stopBroker(broker);
        return 29;
    }
    stopBroker(broker);

    const QString cliPathFirst = temp.filePath(QStringLiteral("agent-cli-path-first"));
    const QString cliPathSecond = temp.filePath(QStringLiteral("agent-cli-path-second"));
    const QString npmTarget = temp.filePath(QStringLiteral("npm-instance/cli.js"));
    const QString uvTarget = temp.filePath(QStringLiteral("uv-instance/cli.py"));
    const auto writeFixtureExecutable = [](const QString &path) {
        if (!QDir().mkpath(QFileInfo(path).absolutePath()))
            return false;
        QFile file(path);
        const QByteArray contents = QByteArrayLiteral("fixture");
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || file.write(contents) != contents.size())
            return false;
        file.close();
        return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                   | QFileDevice::ExeOwner);
    };
    const QString npmLink = QDir(cliPathFirst).filePath(QStringLiteral("shared-tool"));
    const QString uvLink = QDir(cliPathSecond).filePath(QStringLiteral("shared-tool"));
    const bool cliPathReady = QDir().mkpath(cliPathFirst) && QDir().mkpath(cliPathSecond)
        && writeFixtureExecutable(npmTarget) && writeFixtureExecutable(uvTarget)
        && QFile::link(npmTarget, npmLink) && QFile::link(uvTarget, uvLink);
    if (!assertCondition(cliPathReady,
        QStringLiteral("isolated executable targets and PATH links were not created")))
        return 30;

    const int authorizationCallsBeforeAgentPage = authorizationCallCount(storageFailureBrokerDirectory);
    const int preflightCallsBeforeAgentPage = softwareModel->property("pacmanPreflightCallCount").toInt();
    const int executionCallsBeforeAgentPage = softwareModel->property("updateExecutionCallCount").toInt();
    const QString orderedCliPath = cliPathFirst + QLatin1Char(':') + cliPathSecond;
    const QVariantMap firstPathFixture = installAgentCliPathFixture(
        softwareModel, orderedCliPath, temp.path(), npmTarget, uvTarget);
    const QVariantList firstCliRows = modelList(softwareModel, "agentCliInstances");
    if (!assertCondition(!firstPathFixture.isEmpty() && firstCliRows.size() == 3,
        QStringLiteral("formal SoftwareModel did not project all three isolated CLI installation instances")))
        return 30;
    if (!assertCondition(softwareModel->property("agentCliInventoryCountLabel").toString()
            == QStringLiteral("≥3"),
        QStringLiteral("the CLI inventory count must reflect three observed instances with incomplete source coverage")))
        return 30;
    const QVariantMap npmCliRow = firstCliRows.at(0).toMap();
    const QVariantMap uvCliRow = firstCliRows.at(1).toMap();
    const QVariantMap pipxCliRow = firstCliRows.at(2).toMap();
    const QString npmInstanceId = npmCliRow.value(QStringLiteral("instanceId")).toString();
    const QString uvInstanceId = uvCliRow.value(QStringLiteral("instanceId")).toString();
    const QString pipxInstanceId = pipxCliRow.value(QStringLiteral("instanceId")).toString();
    const QVariantMap npmCommand = npmCliRow.value(QStringLiteral("commands")).toList().front().toMap();
    const QVariantMap uvCommand = uvCliRow.value(QStringLiteral("commands")).toList().front().toMap();
    if (!assertCondition(!npmInstanceId.isEmpty() && !uvInstanceId.isEmpty()
            && npmInstanceId != uvInstanceId
            && npmCliRow.value(QStringLiteral("manager")).toString() == QStringLiteral("npm")
            && uvCliRow.value(QStringLiteral("manager")).toString() == QStringLiteral("uv")
            && npmCommand.value(QStringLiteral("pathState")).toString() == QStringLiteral("hit")
            && npmCommand.value(QStringLiteral("resolvedPath")).toString() == npmLink
            && npmCommand.value(QStringLiteral("ownerInstanceIds")).toList().contains(npmInstanceId)
            && npmCommand.value(QStringLiteral("conflict")).toBool()
            && !uvCommand.value(QStringLiteral("ownedByThisInstance")).toBool()
            && npmCliRow.value(QStringLiteral("candidateVersion")).toString() == QStringLiteral("2.0.0")
            && npmCliRow.value(QStringLiteral("upstreamLatestVersion")).toString() == QStringLiteral("未检查")
            && npmCliRow.value(QStringLiteral("historicalInstallSourceName")).toString()
                == QStringLiteral("npm Registry install metadata")
            && npmCliRow.value(QStringLiteral("updateSource")).toString()
                == QStringLiteral("current npm query")
            && npmCliRow.value(QStringLiteral("runtimeAssociation")).toString().contains(QStringLiteral("未从"))
            && pipxCliRow.value(QStringLiteral("runtimeAssociation")).toString()
                == QStringLiteral("Python 3.12.7")
            && pipxCliRow.value(QStringLiteral("runtimeAssociationEvidence")).toString()
                .contains(QStringLiteral("pipx venv metadata python_version")),
        QStringLiteral("formal SoftwareModel conflated CLI instance identity, PATH hit, version, source, or runtime evidence")))
        return 30;

    window->setProperty("currentPageId", QStringLiteral("workbench"));
    const auto setSearchFilter = [softwareModel](int filter) {
        return QMetaObject::invokeMethod(softwareModel, "setFilterMode",
            Qt::DirectConnection, Q_ARG(int, filter));
    };
    if (!assertCondition(setSearchFilter(0), QStringLiteral("could not reset inventory filters for search")))
        return 30;

    const auto setSearchQuery = [softwareModel](const QString &query) {
        return QMetaObject::invokeMethod(softwareModel, "setSearchText",
            Qt::DirectConnection, Q_ARG(QString, query))
            && softwareModel->property("searchText").toString() == query;
    };
    const auto visibleInstanceIds = [softwareModel] {
        QStringList ids;
        for (int row = 0; row < softwareModel->property("visibleCount").toInt(); ++row) {
            QVariantMap record;
            if (QMetaObject::invokeMethod(softwareModel, "recordAt", Qt::DirectConnection,
                    Q_RETURN_ARG(QVariantMap, record), Q_ARG(int, row)))
                ids.push_back(record.value(QStringLiteral("instanceId")).toString());
        }
        std::sort(ids.begin(), ids.end());
        return ids;
    };
    QStringList commandOwners{npmInstanceId, uvInstanceId};
    std::sort(commandOwners.begin(), commandOwners.end());
    const bool commandQueryApplied = setSearchQuery(QStringLiteral("SHARED-TOOL"));
    const QStringList commandMatches = visibleInstanceIds();
    if (!assertCondition(commandQueryApplied && commandMatches == commandOwners,
        QStringLiteral("workbench search for an observed command alias did not match its two installed instances: query=%1 matches=%2")
            .arg(commandQueryApplied).arg(commandMatches.size())))
        return 30;
    if (!assertCondition(setSearchFilter(3) && visibleInstanceIds() == QStringList{npmInstanceId}
            && setSearchFilter(0) && setSearchQuery(QStringLiteral("unknown-cli-entry"))
            && visibleInstanceIds().isEmpty()
            && setSearchQuery(QStringLiteral("black"))
            && visibleInstanceIds() == QStringList{pipxInstanceId}
            && clickNamed(window, QStringLiteral("clearSearchButton"))
            && softwareModel->property("searchText").toString().isEmpty()
            && authorizationCallCount(storageFailureBrokerDirectory) == authorizationCallsBeforeAgentPage
            && softwareModel->property("pacmanPreflightCallCount").toInt() == preflightCallsBeforeAgentPage
            && softwareModel->property("updateExecutionCallCount").toInt() == executionCallsBeforeAgentPage,
        QStringLiteral("workbench search did not preserve normal filters and read-only side effects")))
        return 30;
    qInfo() << "[WORKBENCH_COMMAND_SEARCH] core_matches=2 npm_filter_matches=1 unknown_matches=0";

    // The homepage comparison uses this same, current Core PATH projection.
    // Prove exact record binding before exercising the separate Agent page.
    QVariantMap comparisonNpmRecord;
    for (int row = 0; row < softwareModel->property("visibleCount").toInt(); ++row) {
        QVariantMap record;
        if (QMetaObject::invokeMethod(softwareModel, "recordAt", Qt::DirectConnection,
                Q_RETURN_ARG(QVariantMap, record), Q_ARG(int, row))
                && record.value(QStringLiteral("instanceId")).toString() == npmInstanceId) {
            comparisonNpmRecord = record;
            break;
        }
    }
    window->setProperty("compareMode", true);
    const auto comparisonPath = [window](const QVariantMap &record) {
        QVariant value;
        if (!QMetaObject::invokeMethod(window, "comparisonCommandEvidence", Qt::DirectConnection,
                Q_RETURN_ARG(QVariant, value), Q_ARG(QVariant, QVariant(record))))
            return QVariantMap{};
        return value.metaType() == QMetaType::fromType<QJSValue>()
            ? value.value<QJSValue>().toVariant().toMap() : value.toMap();
    };
    const QVariantMap comparisonPathEvidence = comparisonPath(comparisonNpmRecord);
    QVariantMap wrongComparisonRoot = comparisonNpmRecord;
    wrongComparisonRoot.insert(QStringLiteral("installRoot"), QStringLiteral("/different-root"));
    if (!assertCondition(!comparisonNpmRecord.isEmpty()
            && comparisonPathEvidence.value(QStringLiteral("known")).toBool()
            && comparisonPathEvidence.value(QStringLiteral("value")).toString().contains(npmLink)
            && !comparisonPath(wrongComparisonRoot).value(QStringLiteral("known")).toBool(),
        QStringLiteral("homepage comparison borrowed PATH evidence across identities or dropped real Core evidence")))
        return 30;
    qInfo() << "[HOMEPAGE_CMP3_CORE_PATH] exact_known=true wrong_root_known=false";
    window->setProperty("compareMode", false);

    window->setProperty("currentPageId", QStringLiteral("agents"));
    const bool agentPageVisible = waitUntil([window] {
                QQuickItem *page = findItem(window->contentItem(), QStringLiteral("agentCliPage"));
                return page && page->isVisible();
            });
    if (!assertCondition(agentPageVisible,
        QStringLiteral("formal Main.qml did not render the production Agent/CLI instance view")))
        return 30;
    const QString uvRowObjectName = QStringLiteral("agentCliRowMouseArea_") + uvInstanceId;
    const QString uvRowItemObjectName = QStringLiteral("agentCliRow_") + uvInstanceId;
    const bool uvTargetReady = waitUntil([window, uvRowObjectName, uvRowItemObjectName] {
        QQuickItem *row = findItem(window->contentItem(), uvRowItemObjectName);
        QQuickItem *target = findItem(window->contentItem(), uvRowObjectName);
        return row && target && row->width() > 0 && row->height() > 0
            && target->width() > 0 && target->height() > 0
            && target->isVisible() && target->isEnabled();
    });
    if (!assertCondition(uvTargetReady,
        QStringLiteral("formal Agent/CLI row did not finish layout"))) {
        QQuickItem *pageList = findItem(window->contentItem(), QStringLiteral("agentCliPageList"));
        QQuickItem *page = findItem(window->contentItem(), QStringLiteral("agentCliPage"));
        QQuickItem *row = findItem(window->contentItem(), uvRowItemObjectName);
        QQuickItem *target = findItem(window->contentItem(), uvRowObjectName);
        qCritical().noquote() << QStringLiteral(
            "AGENT_CLI_LAYOUT page=%1x%2 list=%3x%4 row=%5x%6 target=%7x%8 visible=%9 enabled=%10")
            .arg(page ? page->width() : -1).arg(page ? page->height() : -1)
            .arg(pageList ? pageList->width() : -1).arg(pageList ? pageList->height() : -1)
            .arg(row ? row->width() : -1).arg(row ? row->height() : -1)
            .arg(target ? target->width() : -1).arg(target ? target->height() : -1)
            .arg(target && target->isVisible()).arg(target && target->isEnabled());
        return 30;
    }
    QQuickItem *uvRowMouseArea = findItem(window->contentItem(), uvRowObjectName);
    window->requestActivate();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    const QPointF rowCenter = uvRowMouseArea->mapToItem(
        window->contentItem(),
        QPointF(uvRowMouseArea->width() / 2.0, uvRowMouseArea->height() / 2.0));
    QQuickItem *rowHit = deepestItemAt(window->contentItem(), rowCenter);
    bool rowOwnsHit = false;
    for (QQuickItem *ancestor = rowHit; ancestor; ancestor = ancestor->parentItem()) {
        if (ancestor == uvRowMouseArea) {
            rowOwnsHit = true;
            break;
        }
    }
    if (!assertCondition(rowOwnsHit,
        QStringLiteral("formal Agent/CLI row is covered at its click point")))
        return 30;
    QMetaMethod clickedMethod;
    for (int methodIndex = 0;
         uvRowMouseArea && methodIndex < uvRowMouseArea->metaObject()->methodCount();
         ++methodIndex) {
        const QMetaMethod method = uvRowMouseArea->metaObject()->method(methodIndex);
        if (method.methodType() == QMetaMethod::Signal
            && method.name() == QByteArrayLiteral("clicked")) {
            clickedMethod = method;
            break;
        }
    }
    const auto rowClickedSpy = clickedMethod.isValid()
        ? std::make_unique<QSignalSpy>(uvRowMouseArea, clickedMethod)
        : std::unique_ptr<QSignalSpy>{};
    const QPoint clickPosition = uvRowMouseArea->mapToItem(
        window->contentItem(),
        QPointF(uvRowMouseArea->width() / 2.0, uvRowMouseArea->height() / 2.0)).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, clickPosition, 0);
    if (!waitUntil([&] {
            return rowClickedSpy && rowClickedSpy->count() > 0
                && window->property("selectedAgentCliInstanceId").toString() == uvInstanceId;
        })) {
        qCritical().noquote() << QStringLiteral(
            "AGENT_CLI_SELECTION expected=%1 actual=%2 clicked_signal=%3 hit=%4 owns=%5")
            .arg(uvInstanceId,
                 window->property("selectedAgentCliInstanceId").toString())
            .arg(rowClickedSpy ? rowClickedSpy->count() : -1)
            .arg(rowHit ? (rowHit->objectName().isEmpty()
                               ? QString::fromLatin1(rowHit->metaObject()->className())
                               : rowHit->objectName())
                        : QStringLiteral("<none>"))
            .arg(rowOwnsHit);
        assertCondition(false,
            QStringLiteral("selecting a same-name row did not retain the exact installation identity"));
        return 30;
    }
    QQuickItem *agentCliDetailsTitle = findItem(window->contentItem(), QStringLiteral("agentCliDetailsTitle"));
    QQuickItem *agentCliInstalledVersion = findItem(window->contentItem(), QStringLiteral("agentCliInstalledVersion"));
    QQuickItem *agentCliCandidateVersion = findItem(window->contentItem(), QStringLiteral("agentCliCandidateVersion"));
    QQuickItem *agentCliUpstreamLatest = findItem(window->contentItem(), QStringLiteral("agentCliUpstreamLatestVersion"));
    if (!assertCondition(activateButtonNamed(window, QStringLiteral("agentCliTab_path")),
        QStringLiteral("formal Agent/CLI PATH and runtime tab did not open")))
        return 30;
    QQuickItem *agentCliPathOwner = findItem(window->contentItem(), QStringLiteral("agentCliPathOwner"));
    QQuickItem *agentCliCompetingHits = findItem(window->contentItem(), QStringLiteral("agentCliCompetingHits"));
    const bool pathEvidenceVisible = waitUntil([&] {
        return agentCliPathOwner && agentCliPathOwner->isVisible()
            && agentCliCompetingHits
            && agentCliCompetingHits->property("visible").toBool()
            && agentCliCompetingHits->property("text").toString()
                .contains(QStringLiteral("PATH #2"));
    });
    const bool agentCliDetailsMatch = agentCliDetailsTitle
            && agentCliDetailsTitle->property("text").toString().contains(QStringLiteral("browser-use"))
            && agentCliInstalledVersion
            && agentCliInstalledVersion->property("text").toString() == QStringLiteral("0.13.11")
            && agentCliCandidateVersion
            && agentCliCandidateVersion->property("text").toString() == QStringLiteral("未检查")
            && agentCliUpstreamLatest
            && agentCliUpstreamLatest->property("text").toString() == QStringLiteral("未检查")
            && agentCliPathOwner
            && agentCliPathOwner->property("text").toString().contains(QStringLiteral("其他实例"))
            && pathEvidenceVisible;
    if (!agentCliDetailsMatch) {
        qCritical().noquote() << QStringLiteral(
            "AGENT_CLI_DETAILS title=%1 installed=%2 candidate=%3 upstream=%4 owner=%5 competing_visible=%6 competing=%7")
            .arg(agentCliDetailsTitle ? agentCliDetailsTitle->property("text").toString() : QStringLiteral("<missing>"))
            .arg(agentCliInstalledVersion ? agentCliInstalledVersion->property("text").toString() : QStringLiteral("<missing>"))
            .arg(agentCliCandidateVersion ? agentCliCandidateVersion->property("text").toString() : QStringLiteral("<missing>"))
            .arg(agentCliUpstreamLatest ? agentCliUpstreamLatest->property("text").toString() : QStringLiteral("<missing>"))
            .arg(agentCliPathOwner ? agentCliPathOwner->property("text").toString() : QStringLiteral("<missing>"))
            .arg(agentCliCompetingHits && agentCliCompetingHits->property("visible").toBool())
            .arg(agentCliCompetingHits ? agentCliCompetingHits->property("text").toString() : QStringLiteral("<missing>"));
    }
    if (!assertCondition(agentCliDetailsMatch,
        QStringLiteral("formal Main.qml did not display the selected instance, unknown versions, and cross-manager PATH conflict")))
        return 30;

    const QString pipxRowObjectName = QStringLiteral("agentCliRowMouseArea_") + pipxInstanceId;
    QQuickItem *pipxRowMouseArea = findItem(window->contentItem(), pipxRowObjectName);
    const bool pipxRowReady = pipxRowMouseArea && pipxRowMouseArea->width() > 0
        && pipxRowMouseArea->height() > 0 && pipxRowMouseArea->isVisible();
    if (!assertCondition(pipxRowReady,
        QStringLiteral("formal Agent/CLI view did not create the pipx runtime-evidence row")))
        return 30;
    const QPoint pipxClickPosition = pipxRowMouseArea->mapToItem(
        window->contentItem(), QPointF(pipxRowMouseArea->width() / 2.0,
                                       pipxRowMouseArea->height() / 2.0)).toPoint();
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pipxClickPosition, 0);
    QQuickItem *agentCliRuntimeAssociation = findItem(
        window->contentItem(), QStringLiteral("agentCliRuntimeAssociationEvidence"));
    const bool pipxRuntimeRendered = waitUntil([&] {
        return window->property("selectedAgentCliInstanceId").toString() == pipxInstanceId
            && agentCliRuntimeAssociation
            && agentCliRuntimeAssociation->property("text").toString()
                .contains(QStringLiteral("pipx venv metadata python_version"))
            && agentCliRuntimeAssociation->property("text").toString()
                .contains(QStringLiteral("未提供运行时可执行文件路径"));
    });
    if (!assertCondition(pipxRuntimeRendered,
        QStringLiteral("formal Main.qml did not show the exact pipx runtime evidence and its path limitation")))
        return 30;

    const QVariantMap reversedPathFixture = installAgentCliPathFixture(
        softwareModel, cliPathSecond + QLatin1Char(':') + cliPathFirst,
        temp.path(), npmTarget, uvTarget);
    const QVariantList reversedCliRows = modelList(softwareModel, "agentCliInstances");
    const QVariantMap reversedNpmCommand = reversedCliRows.isEmpty() ? QVariantMap{}
        : reversedCliRows.front().toMap().value(QStringLiteral("commands")).toList().front().toMap();
    const QVariantMap reversedUvCommand = reversedCliRows.size() < 2 ? QVariantMap{}
        : reversedCliRows.at(1).toMap().value(QStringLiteral("commands")).toList().front().toMap();
    if (!assertCondition(!reversedPathFixture.isEmpty() && reversedCliRows.size() == 3
            && reversedCliRows.at(0).toMap().value(QStringLiteral("instanceId")).toString() == npmInstanceId
            && reversedCliRows.at(1).toMap().value(QStringLiteral("instanceId")).toString() == uvInstanceId
            && reversedCliRows.at(2).toMap().value(QStringLiteral("instanceId")).toString() == pipxInstanceId
            && reversedNpmCommand.value(QStringLiteral("resolvedPath")).toString() == uvLink
            && !reversedNpmCommand.value(QStringLiteral("ownedByThisInstance")).toBool()
            && reversedUvCommand.value(QStringLiteral("resolvedPath")).toString() == uvLink
            && reversedUvCommand.value(QStringLiteral("ownedByThisInstance")).toBool(),
        QStringLiteral("reordering the isolated PATH did not change the hit while preserving both stable instance IDs")))
        return 30;
    if (!assertCondition(authorizationCallCount(storageFailureBrokerDirectory)
                == authorizationCallsBeforeAgentPage
            && softwareModel->property("pacmanPreflightCallCount").toInt() == preflightCallsBeforeAgentPage
            && softwareModel->property("updateExecutionCallCount").toInt() == executionCallsBeforeAgentPage
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("Agent/CLI view navigation or PATH resolution triggered a new Broker authorization or executor")))
        return 30;

    const int authorizationCallsBeforeSourcePage = authorizationCallCount(storageFailureBrokerDirectory);
    const int preflightCallsBeforeSourcePage = softwareModel->property("pacmanPreflightCallCount").toInt();
    const int executionCallsBeforeSourcePage = softwareModel->property("updateExecutionCallCount").toInt();
    const QVariantMap sourceCenterFixture = installSourceAdapterCenterFixture(softwareModel);
    const QVariantList sourceAdapters = modelList(softwareModel, "sourceAdapterItems");
    const QVariantList sourceEvidence = modelList(softwareModel, "sourceEvidenceItems");
    const QString sourceRunId = sourceCenterFixture.value(QStringLiteral("runId")).toString();
    const QString sourceCaptureId = sourceCenterFixture.value(QStringLiteral("captureId")).toString();
    const auto adapterFor = [&](const QString &manager) {
        for (const QVariant &value : sourceAdapters) {
            const QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("manager")).toString() == manager)
                return row;
        }
        return QVariantMap{};
    };
    const auto evidenceFor = [&](const QString &manager, const QString &role) {
        QVariantList matches;
        for (const QVariant &value : sourceEvidence) {
            const QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("manager")).toString() == manager
                && row.value(QStringLiteral("role")).toString() == role)
                matches.push_back(row);
        }
        return matches;
    };
    const QVariantMap pnpmAdapter = adapterFor(QStringLiteral("pnpm"));
    const QVariantMap rpmAdapter = adapterFor(QStringLiteral("rpm"));
    const QVariantMap pacmanAdapter = adapterFor(QStringLiteral("pacman"));
    const QVariantMap flatpakAdapter = adapterFor(QStringLiteral("flatpak"));
    const QVariantList pacmanCurrent = evidenceFor(QStringLiteral("pacman"),
        QStringLiteral("manager_metadata_affiliation"));
    const QVariantList pacmanHistory = evidenceFor(QStringLiteral("pacman"),
        QStringLiteral("historical_install_source"));
    const QVariantList pacmanQuery = evidenceFor(QStringLiteral("pacman"),
        QStringLiteral("current_update_query_source"));
    const QVariantList npmAffiliations = evidenceFor(QStringLiteral("npm"),
        QStringLiteral("manager_metadata_affiliation"));
    const QVariantList npmHistorical = evidenceFor(QStringLiteral("npm"),
        QStringLiteral("historical_install_source"));
    const QVariantList npmQuery = evidenceFor(QStringLiteral("npm"),
        QStringLiteral("current_update_query_source"));
    QVariantMap sharedNpmQuery;
    for (const QVariant &value : npmQuery) {
        const QVariantMap row = value.toMap();
        if (row.value(QStringLiteral("sourceName")).toString()
            == QStringLiteral("registry-one.example.invalid"))
            sharedNpmQuery = row;
    }
    bool sharedSourceReportsLatest = false;
    bool sharedSourceReportsUnavailable = false;
    for (const QVariant &value : sharedNpmQuery.value(
             QStringLiteral("instanceEvidence")).toList()) {
        const QString status = value.toMap().value(QStringLiteral("checkStatus")).toString();
        sharedSourceReportsLatest |= status == QStringLiteral("本次检查报告已是最新");
        sharedSourceReportsUnavailable |= status == QStringLiteral("本次检查不可用");
    }
    const QVariantList flatpakDiagnostics = flatpakAdapter.value(
        QStringLiteral("diagnostics")).toList();
    const bool sourceDataBound = !sourceRunId.isEmpty() && !sourceCaptureId.isEmpty()
        && sourceCenterFixture.value(QStringLiteral("adapters")).toList().size() == sourceAdapters.size()
        && sourceCenterFixture.value(QStringLiteral("sources")).toList().size() == sourceEvidence.size()
        && sourceAdapters.size() == 13 && sourceEvidence.size() == 12
        && pnpmAdapter.value(QStringLiteral("versionStatus")).toString() == QStringLiteral("未实现")
        && pnpmAdapter.value(QStringLiteral("planCapability")).toString().contains(QStringLiteral("未实现"))
        && rpmAdapter.value(QStringLiteral("available")).toString() == QStringLiteral("未安装")
        && pacmanAdapter.value(QStringLiteral("executionCapability")).toString().contains(QStringLiteral("fail-closed"))
        && flatpakDiagnostics.size() == 1
        && !flatpakDiagnostics.front().toMap().value(QStringLiteral("detail")).toString()
            .contains(QStringLiteral("diagnostic-secret"))
        && !flatpakDiagnostics.front().toMap().value(QStringLiteral("detail")).toString()
            .contains(QStringLiteral("private-secret"))
        && pacmanCurrent.size() == 1 && pacmanHistory.size() == 1 && pacmanQuery.size() == 1
        && pacmanCurrent.front().toMap().value(QStringLiteral("trust")).toString()
            == QStringLiteral("Core 标记：官方")
        && pacmanHistory.front().toMap().value(QStringLiteral("trust")).toString()
            == QStringLiteral("未知")
        && pacmanQuery.front().toMap().value(QStringLiteral("trust")).toString()
            == QStringLiteral("未知")
        && pacmanCurrent.front().toMap().value(QStringLiteral("sourceId")).toString()
            != pacmanHistory.front().toMap().value(QStringLiteral("sourceId")).toString()
        && pacmanCurrent.front().toMap().value(QStringLiteral("sourceId")).toString()
            != pacmanQuery.front().toMap().value(QStringLiteral("sourceId")).toString()
        && npmAffiliations.size() == 2
        && npmAffiliations.at(0).toMap().value(QStringLiteral("sourceName")).toString()
            == npmAffiliations.at(1).toMap().value(QStringLiteral("sourceName")).toString()
        && npmAffiliations.at(0).toMap().value(QStringLiteral("sourceId")).toString()
            != npmAffiliations.at(1).toMap().value(QStringLiteral("sourceId")).toString()
        && npmHistorical.size() == 2 && npmQuery.size() == 2
        && sharedNpmQuery.value(QStringLiteral("instanceCount")).toInt() == 2
        && sharedNpmQuery.value(QStringLiteral("checkStatus")).toString()
            == QStringLiteral("不同关联实例的证据状态不一致")
        && sharedNpmQuery.value(QStringLiteral("freshness")).toString()
            == QStringLiteral("不同关联实例的证据状态不一致")
        && sharedNpmQuery.value(QStringLiteral("instanceEvidence")).toList().size() == 2
        && sharedSourceReportsLatest && sharedSourceReportsUnavailable
        && sourceEvidence.front().toMap().value(QStringLiteral("runId")).toString() == sourceRunId
        && sourceEvidence.front().toMap().value(QStringLiteral("captureId")).toString() == sourceCaptureId;
    if (!assertCondition(sourceDataBound,
        QStringLiteral("formal source/adapter model mixed source roles, identities, scan status, or redaction evidence")))
        return 30;

    window->setProperty("currentPageId", QStringLiteral("agents"));
    QQuickItem *sourceNavigationItem = findItem(window->contentItem(),
        QStringLiteral("navItem_sources"));
    const bool sourceNavigationActivated = sourceNavigationItem
        && QMetaObject::invokeMethod(sourceNavigationItem, "activatePage",
                                     Qt::DirectConnection);
    if (!assertCondition(sourceNavigationActivated
            && window->property("currentPageId").toString() == QStringLiteral("sources"),
        QStringLiteral("existing source-center navigation handler did not route to the formal page")))
        return 30;
    const bool sourcePageVisible = waitUntil([window] {
        QQuickItem *page = findItem(window->contentItem(), QStringLiteral("sourceAdapterCenterPage"));
        QQuickItem *status = findItem(window->contentItem(), QStringLiteral("sourceAdapterCenterStatus"));
        return page && page->isVisible() && status
            && status->property("text").toString().contains(QStringLiteral("Run"))
            && status->property("text").toString().contains(QStringLiteral("Capture"));
    });
    if (!sourcePageVisible) {
        QQuickItem *page = findItem(window->contentItem(), QStringLiteral("sourceAdapterCenterPage"));
        QQuickItem *status = findItem(window->contentItem(), QStringLiteral("sourceAdapterCenterStatus"));
        qCritical().noquote() << QStringLiteral(
            "SOURCE_CENTER_LAYOUT page=%1 visible=%2 size=%3x%4 status=%5 currentPage=%6 modelStatus=%7 adapterCount=%8 sourceCount=%9")
            .arg(page != nullptr).arg(page && page->isVisible())
            .arg(page ? page->width() : -1).arg(page ? page->height() : -1)
            .arg(status ? status->property("text").toString() : QStringLiteral("<missing>"))
            .arg(window->property("currentPageId").toString())
            .arg(softwareModel->property("sourceCenterStatus").toString())
            .arg(sourceAdapters.size()).arg(sourceEvidence.size());
    }
    if (!assertCondition(sourcePageVisible,
        QStringLiteral("formal Main.qml did not render the run-bound source and adapter center")))
        return 30;
    if (!assertCondition(clickNamed(window, QStringLiteral("sourceAdapterCenterAdapter_pacman"))
            && window->property("selectedSourceAdapterId").toString() == QStringLiteral("pacman"),
        QStringLiteral("source adapter selection did not filter the real source evidence list")))
        return 30;
    const QString selectedPacmanSourceId = pacmanQuery.front().toMap()
        .value(QStringLiteral("sourceId")).toString();
    const QString sourceRowObjectName = QStringLiteral("sourceAdapterCenterEvidence_")
        + selectedPacmanSourceId;
    const bool sourceRowReady = waitUntil([window, sourceRowObjectName] {
        QQuickItem *row = findItem(window->contentItem(), sourceRowObjectName);
        return row && row->isVisible() && row->width() > 0 && row->height() > 0;
    });
    if (!assertCondition(sourceRowReady && clickNamed(window, sourceRowObjectName),
        QStringLiteral("formal source evidence row was not selectable in Main.qml")))
        return 30;
    QQuickItem *sourceDetail = findItem(window->contentItem(),
        QStringLiteral("sourceAdapterCenterEvidenceDetail"));
    const bool sourceDetailMatches = sourceDetail
        && sourceDetail->property("text").toString().contains(QStringLiteral("current_update_query_source"))
        && sourceDetail->property("text").toString().contains(QStringLiteral("mirror.example.invalid"))
        && !sourceDetail->property("text").toString().contains(QStringLiteral("query-secret"))
        && !sourceDetail->property("text").toString().contains(QStringLiteral("source-center-secret"))
        && sourceDetail->property("text").toString().contains(sourceRunId)
        && sourceDetail->property("text").toString().contains(sourceCaptureId);
    if (!assertCondition(sourceDetailMatches,
        QStringLiteral("formal source detail did not preserve the selected query source identity and safe URI")))
        return 30;

    const QString sharedNpmSourceId = sharedNpmQuery.value(QStringLiteral("sourceId")).toString();
    window->setProperty("selectedSourceAdapterId", QStringLiteral("npm"));
    window->setProperty("selectedSourceEvidenceId", sharedNpmSourceId);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    const bool mixedQueryDetailsRendered = sourceDetail
        && sourceDetail->property("text").toString().contains(
            QStringLiteral("不同关联实例的证据状态不一致"))
        && sourceDetail->property("text").toString().contains(
            QStringLiteral("本次检查报告已是最新"))
        && sourceDetail->property("text").toString().contains(
            QStringLiteral("本次检查不可用"))
        && sourceDetail->property("text").toString().contains(
            QStringLiteral("source-center-secret")) == false
        && sourceDetail->property("text").toString().contains(
            QStringLiteral("query-secret")) == false;
    if (!assertCondition(mixedQueryDetailsRendered,
        QStringLiteral("Main.qml lost per-instance query results or exposed the fixture's private diagnostic")))
        return 30;

    const auto waitForAdapterState = [&](const QString &adapterId, const QString &expected) {
        return waitUntil([&] {
            return sourceAdapterById(softwareModel, adapterId)
                .value(QStringLiteral("recheckStatus")).toString() == expected;
        });
    };
    const QString sourceRunBeforeRecheck = softwareModel->property("completedRunId").toString();
    const int sourceEvidenceCountBeforeRecheck = modelList(
        softwareModel, "sourceEvidenceItems").size();
    if (!assertCondition(configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("pacman"), QStringLiteral("complete"))
            && setAdapterRecheckVersionFixture(softwareModel, QStringLiteral("pacman"),
                QStringLiteral("Pacman v6.1.0 - libalpm v15.0.0"))
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_pacman")),
        QStringLiteral("formal source page did not dispatch the selected stable pacman adapter ID")))
        return 30;
    const bool pacmanRecheckAccepted = waitForAdapterState(
        QStringLiteral("pacman"), QStringLiteral("本次完成"));
    const QVariantMap pacmanRecheckRow = sourceAdapterById(
        softwareModel, QStringLiteral("pacman"));
    const QStringList otherAdapterIds{
        QStringLiteral("flatpak-cli"), QStringLiteral("npm-global"),
        QStringLiteral("pipx"), QStringLiteral("uv-cli"), QStringLiteral("pnpm-global"),
        QStringLiteral("bun-global"), QStringLiteral("mise"), QStringLiteral("rpm-query"),
        QStringLiteral("dpkg-query")};
    bool noOtherAdapterCalled = true;
    bool noOtherVersionProbeCalled = true;
    for (const QString &adapterId : otherAdapterIds) {
        noOtherAdapterCalled &= adapterRecheckCalls(softwareModel, adapterId) == 0;
        noOtherVersionProbeCalled &= managerVersionProbeCalls(softwareModel, adapterId) == 0;
    }
    QQuickItem *pacmanRecheckStatus = findItem(window->contentItem(),
        QStringLiteral("sourceAdapterCenterRecheckStatus_pacman"));
    QQuickItem *pacmanManagerVersion = findItem(window->contentItem(),
        QStringLiteral("sourceAdapterCenterManagerVersion_pacman"));
    QQuickItem *pacmanCompatibility = findItem(window->contentItem(),
        QStringLiteral("sourceAdapterCenterCompatibility_pacman"));
    const bool pacmanRecheckProjected = pacmanRecheckAccepted
        && adapterRecheckCalls(softwareModel, QStringLiteral("pacman")) == 1
        && managerVersionProbeCalls(softwareModel, QStringLiteral("pacman")) == 1
        && noOtherAdapterCalled
        && noOtherVersionProbeCalled
        && pacmanRecheckRow.value(QStringLiteral("recheckInstanceCount")).toInt() == 1
        && pacmanRecheckRow.value(QStringLiteral("recheckEvidenceCurrent")).toBool()
        && !pacmanRecheckRow.value(QStringLiteral("recheckRequestId")).toString().isEmpty()
        && !pacmanRecheckRow.value(QStringLiteral("recheckCaptureId")).toString().isEmpty()
        && pacmanRecheckRow.value(QStringLiteral("lastSuccessfulLocalDiscovery")).toString()
            .contains(QStringLiteral("T"))
        && pacmanRecheckRow.value(QStringLiteral("managerVersion")).toString()
            == QStringLiteral("6.1.0")
        && pacmanRecheckRow.value(QStringLiteral("managerVersionProbeStatus")).toString()
            == QStringLiteral("detected")
        && pacmanRecheckRow.value(QStringLiteral("managerVersionEvidenceSource")).toString()
            == QStringLiteral("pacman --version")
        && pacmanRecheckRow.value(QStringLiteral("managerVersionEvidenceCurrent")).toBool()
        && pacmanRecheckRow.value(QStringLiteral("managerVersionRequestId")).toString()
            == pacmanRecheckRow.value(QStringLiteral("recheckRequestId")).toString()
        && pacmanRecheckRow.value(QStringLiteral("managerVersionCaptureId")).toString()
            == pacmanRecheckRow.value(QStringLiteral("recheckCaptureId")).toString()
        && pacmanRecheckRow.value(QStringLiteral("compatibility")).toString()
            .contains(QStringLiteral("未核实"))
        && pacmanRecheckRow.value(QStringLiteral("compatibilityEvidence")).toString()
            .contains(QStringLiteral("不自动证明"))
        && pacmanRecheckStatus
        && pacmanRecheckStatus->property("text").toString().contains(QStringLiteral("本次完成"))
        && pacmanManagerVersion
        && pacmanManagerVersion->property("text").toString().contains(QStringLiteral("6.1.0"))
        && pacmanManagerVersion->property("text").toString().contains(
            QStringLiteral("pacman --version"))
        && pacmanCompatibility
        && pacmanCompatibility->property("text").toString().contains(QStringLiteral("未核实"))
        && softwareModel->property("completedRunId").toString() == sourceRunBeforeRecheck
        && modelList(softwareModel, "sourceEvidenceItems").size()
            == sourceEvidenceCountBeforeRecheck
        && sourceAdapterById(softwareModel, QStringLiteral("npm-global"))
            .value(QStringLiteral("recheckStatus")).toString() == QStringLiteral("未执行");
    if (!assertCondition(pacmanRecheckProjected,
        QStringLiteral("single-adapter success did not stay local, retain old evidence identity, or render its request result")))
        return 30;

    if (!assertCondition(configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("pacman"), QStringLiteral("complete"))
            && setAdapterRecheckVersionFixture(softwareModel, QStringLiteral("pacman"),
                QStringLiteral("Pacman release unknown"))
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_pacman")),
        QStringLiteral("manager-version parse-failure fixture did not start through the formal page")))
        return 30;
    const bool managerVersionParseFailed = waitUntil([&] {
        const QVariantMap row = sourceAdapterById(softwareModel, QStringLiteral("pacman"));
        return row.value(QStringLiteral("recheckStatus")).toString() == QStringLiteral("本次完成")
            && row.value(QStringLiteral("managerVersionProbeStatus")).toString()
                == QStringLiteral("output_unrecognized");
    });
    const QVariantMap parseFailureRow = sourceAdapterById(
        softwareModel, QStringLiteral("pacman"));
    QQuickItem *parseFailureVersion = findItem(window->contentItem(),
        QStringLiteral("sourceAdapterCenterManagerVersion_pacman"));
    const bool parseFailurePreservedPriorEvidence = managerVersionParseFailed
        && managerVersionProbeCalls(softwareModel, QStringLiteral("pacman")) == 1
        && parseFailureRow.value(QStringLiteral("managerVersion")).toString()
            .contains(QStringLiteral("上次检测，非本次确认"))
        && parseFailureRow.value(QStringLiteral("managerVersion")).toString()
            .contains(QStringLiteral("6.1.0"))
        && parseFailureRow.value(QStringLiteral("lastKnownManagerVersion")).toString()
            == QStringLiteral("6.1.0")
        && !parseFailureRow.value(QStringLiteral("managerVersionEvidenceCurrent")).toBool()
        && parseFailureRow.value(QStringLiteral("managerVersionProbeCurrent")).toBool()
        && parseFailureRow.value(QStringLiteral("managerVersionRequestId")).toString()
            == parseFailureRow.value(QStringLiteral("recheckRequestId")).toString()
        && parseFailureRow.value(QStringLiteral("managerVersionCaptureId")).toString()
            == parseFailureRow.value(QStringLiteral("recheckCaptureId")).toString()
        && parseFailureVersion
        && parseFailureVersion->property("text").toString().contains(
            QStringLiteral("输出未识别"))
        && parseFailureVersion->property("text").toString().contains(
            QStringLiteral("上次检测，非本次确认"));
    if (!assertCondition(parseFailurePreservedPriorEvidence,
        QStringLiteral("unrecognized version output was inferred or stale manager-version evidence was shown as current")))
        return 30;

    if (!assertCondition(configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("flatpak-cli"), QStringLiteral("failure"))
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_flatpak-cli")),
        QStringLiteral("formal source page did not dispatch the selected Flatpak adapter recheck")))
        return 30;
    const bool flatpakRecheckFailed = waitForAdapterState(
        QStringLiteral("flatpak-cli"), QStringLiteral("失败"));
    const QVariantMap flatpakRecheckRow = sourceAdapterById(
        softwareModel, QStringLiteral("flatpak-cli"));
    const bool flatpakFailureSafe = flatpakRecheckFailed
        && adapterRecheckCalls(softwareModel, QStringLiteral("flatpak-cli")) == 1
        && adapterRecheckCalls(softwareModel, QStringLiteral("pacman")) == 0
        && flatpakRecheckRow.value(QStringLiteral("recheckDetail")).toString()
            .contains(QStringLiteral("isolated failure"))
        && !flatpakRecheckRow.value(QStringLiteral("recheckDetail")).toString()
            .contains(QStringLiteral("private-secret"))
        && !flatpakRecheckRow.value(QStringLiteral("recheckDetail")).toString()
            .contains(QStringLiteral("Bearer"))
        && flatpakRecheckRow.value(QStringLiteral("lastSuccessfulLocalDiscovery")).toString()
            .contains(QStringLiteral("未记录"));
    if (!assertCondition(flatpakFailureSafe,
        QStringLiteral("failed adapter recheck overwrote success time, leaked diagnostics, or called a different adapter")))
        return 30;

    if (!assertCondition(configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("npm-global"), QStringLiteral("held"), true)
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_npm-global"))
            && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); }),
        QStringLiteral("npm local adapter recheck did not enter the isolated cancellable path")))
        return 30;
    if (!assertCondition(waitForAdapterState(
            QStringLiteral("npm-global"), QStringLiteral("检查中"))
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_npm-global")),
        QStringLiteral("formal recheck cancel control was not available while the adapter was running")))
        return 30;
    const bool npmRecheckCancelled = waitForAdapterState(
        QStringLiteral("npm-global"), QStringLiteral("已取消"));
    const bool npmCancelScoped = npmRecheckCancelled
        && adapterRecheckCalls(softwareModel, QStringLiteral("npm-global")) == 1
        && managerVersionProbeCalls(softwareModel, QStringLiteral("npm-global")) == 0
        && adapterRecheckCalls(softwareModel, QStringLiteral("flatpak-cli")) == 0
        && sourceAdapterById(softwareModel, QStringLiteral("npm-global"))
            .value(QStringLiteral("updateCheckStatus")).toString()
            .contains(QStringLiteral("需要查询授权"))
        && sourceAdapterById(softwareModel, QStringLiteral("npm-global"))
            .value(QStringLiteral("managerVersionProbeStatus")).toString()
            == QStringLiteral("cancelled")
        && !sourceAdapterById(softwareModel, QStringLiteral("npm-global"))
            .value(QStringLiteral("managerVersionEvidenceCurrent")).toBool();
    if (!assertCondition(npmCancelScoped,
        QStringLiteral("cancelled local npm recheck changed remote query authorization or invoked another adapter")))
        return 30;

    if (!assertCondition(configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("pacman"), QStringLiteral("held"), true)
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_pacman"))
            && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); }),
        QStringLiteral("pacman recheck did not enter the isolated delayed-result path")))
        return 30;
    const QVariantMap newerSourceFixture = installSourceAdapterCenterFixture(softwareModel);
    releaseAdapterRecheckFixture(softwareModel);
    const bool staleRecheckDiscarded = !newerSourceFixture.isEmpty()
        && newerSourceFixture.value(QStringLiteral("runId")).toString()
            != sourceRunBeforeRecheck
        && waitForAdapterState(QStringLiteral("pacman"), QStringLiteral("结果已丢弃"))
        && adapterRecheckCalls(softwareModel, QStringLiteral("pacman")) == 1
        && sourceAdapterById(softwareModel, QStringLiteral("pacman"))
            .value(QStringLiteral("recheckInstanceCount")).toInt() == -1
        && sourceAdapterById(softwareModel, QStringLiteral("pacman"))
            .value(QStringLiteral("managerVersionProbeStatus")).toString()
            == QStringLiteral("stale")
        && !sourceAdapterById(softwareModel, QStringLiteral("pacman"))
            .value(QStringLiteral("managerVersionEvidenceCurrent")).toBool()
        && sourceAdapterById(softwareModel, QStringLiteral("pacman"))
            .value(QStringLiteral("managerVersion")).toString()
            .contains(QStringLiteral("上次检测，非本次确认"))
        && softwareModel->property("completedRunId").toString()
            == newerSourceFixture.value(QStringLiteral("runId")).toString();
    if (!assertCondition(staleRecheckDiscarded,
        QStringLiteral("a late adapter result replaced evidence bound to a newer scan run")))
        return 30;
    bool unsupportedAdapterAccepted = true;
    const bool unsupportedAdapterInvoked = QMetaObject::invokeMethod(
        softwareModel, "recheckSourceAdapter", Qt::DirectConnection,
        Q_RETURN_ARG(bool, unsupportedAdapterAccepted),
        Q_ARG(QString, QStringLiteral("not-a-registered-adapter")));
    if (!assertCondition(unsupportedAdapterInvoked && !unsupportedAdapterAccepted,
        QStringLiteral("unsupported adapter identity was accepted for recheck")))
        return 30;

    const int preflightCallsBeforeToggle = softwareModel->property(
        "pacmanPreflightCallCount").toInt();
    const int executionCallsBeforeToggle = softwareModel->property(
        "updateExecutionCallCount").toInt();
    const int authorizationCallsBeforeToggle = authorizationCallCount(
        storageFailureBrokerDirectory);
    if (!assertCondition(sourceAdapterById(softwareModel, QStringLiteral("pacman"))
                .value(QStringLiteral("adapterEnabled")).toBool()
            && clickNamed(window, QStringLiteral("sourceAdapterCenterToggle_pacman")),
        QStringLiteral("formal source page did not expose the enabled pacman adapter control")))
        return 30;
    const bool pacmanDisabledByPage = waitUntil([&] {
        return !sourceAdapterById(softwareModel, QStringLiteral("pacman"))
            .value(QStringLiteral("adapterEnabled")).toBool();
    });
    bool rejectedDisabledRecheck = true;
    const bool disabledRecheckInvoked = QMetaObject::invokeMethod(softwareModel,
        "recheckSourceAdapter", Qt::DirectConnection,
        Q_RETURN_ARG(bool, rejectedDisabledRecheck),
        Q_ARG(QString, QStringLiteral("pacman")));
    if (!assertCondition(pacmanDisabledByPage && !sourceAdapterEnabled(
                softwareModel, QStringLiteral("pacman"))
            && reloadSourceAdapterEnablementSettings(softwareModel)
            && !sourceAdapterEnabled(softwareModel, QStringLiteral("pacman"))
            && configureAdapterRecheckFixture(softwareModel, QStringLiteral("pacman"),
                QStringLiteral("complete"))
            && !clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_pacman"))
            && disabledRecheckInvoked && !rejectedDisabledRecheck
            && adapterRecheckCalls(softwareModel, QStringLiteral("pacman")) == 0
            && managerVersionProbeCalls(softwareModel, QStringLiteral("pacman")) == 0,
        QStringLiteral("disabling pacman did not persist or block the actual single-adapter recheck path")))
        return 30;
    if (!assertCondition(sourceAdapterById(softwareModel, QStringLiteral("flatpak-cli"))
                .value(QStringLiteral("adapterEnabled")).toBool()
            && configureAdapterRecheckFixture(softwareModel, QStringLiteral("flatpak-cli"),
                QStringLiteral("complete"))
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_flatpak-cli"))
            && waitForAdapterState(QStringLiteral("flatpak-cli"), QStringLiteral("本次完成"))
            && adapterRecheckCalls(softwareModel, QStringLiteral("flatpak-cli")) == 1
            && adapterRecheckCalls(softwareModel, QStringLiteral("pacman")) == 0,
        QStringLiteral("disabling pacman affected the independent Flatpak adapter recheck")))
        return 30;
    if (!assertCondition(clickNamed(window, QStringLiteral("sourceAdapterCenterToggle_pacman"))
            && waitUntil([&] {
                return sourceAdapterById(softwareModel, QStringLiteral("pacman"))
                    .value(QStringLiteral("adapterEnabled")).toBool();
            })
            && reloadSourceAdapterEnablementSettings(softwareModel)
            && sourceAdapterEnabled(softwareModel, QStringLiteral("pacman"))
            && adapterRecheckCalls(softwareModel, QStringLiteral("pacman")) == 0
            && softwareModel->property("pacmanPreflightCallCount").toInt()
                == preflightCallsBeforeToggle
            && softwareModel->property("updateExecutionCallCount").toInt()
                == executionCallsBeforeToggle
            && authorizationCallCount(storageFailureBrokerDirectory)
                == authorizationCallsBeforeToggle,
        QStringLiteral("re-enabling pacman did not persist cleanly or triggered a query, preflight, execution, or authorization")))
        return 30;

    if (!assertCondition(configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("flatpak-cli"), QStringLiteral("held"), true)
            && clickNamed(window, QStringLiteral("sourceAdapterCenterRecheck_flatpak-cli"))
            && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); })
            && clickNamed(window, QStringLiteral("sourceAdapterCenterToggle_flatpak-cli"))
            && waitUntil([&] {
                return !sourceAdapterById(softwareModel, QStringLiteral("flatpak-cli"))
                    .value(QStringLiteral("adapterEnabled")).toBool();
            }),
        QStringLiteral("could not disable Flatpak while its isolated recheck was already running")))
        return 30;
    releaseAdapterRecheckFixture(softwareModel);
    const bool runningRecheckSurvivedDisable = waitForAdapterState(
        QStringLiteral("flatpak-cli"), QStringLiteral("本次完成"));
    if (!assertCondition(runningRecheckSurvivedDisable
            && adapterRecheckCalls(softwareModel, QStringLiteral("flatpak-cli")) == 1
            && !sourceAdapterEnabled(softwareModel, QStringLiteral("flatpak-cli")),
        QStringLiteral("disabling an adapter killed or restarted an already dispatched read-only recheck")))
        return 30;
    if (!assertCondition(clickNamed(window, QStringLiteral("sourceAdapterCenterToggle_flatpak-cli"))
            && waitUntil([&] {
                return sourceAdapterById(softwareModel, QStringLiteral("flatpak-cli"))
                    .value(QStringLiteral("adapterEnabled")).toBool();
            })
            && adapterRecheckCalls(softwareModel, QStringLiteral("flatpak-cli")) == 1,
        QStringLiteral("re-enabling Flatpak replayed the prior completed recheck")))
        return 30;

    const QVariantMap mismatchedCaptureFixture = installSourceAdapterCenterFixture(
        softwareModel, true);
    QQuickItem *mismatchedSourceStatus = findItem(window->contentItem(),
        QStringLiteral("sourceAdapterCenterStatus"));
    const bool mismatchedCaptureHidden = mismatchedCaptureFixture.value(
            QStringLiteral("adapters")).toList().isEmpty()
        && mismatchedCaptureFixture.value(QStringLiteral("sources")).toList().isEmpty()
        && modelList(softwareModel, "sourceAdapterItems").isEmpty()
        && modelList(softwareModel, "sourceEvidenceItems").isEmpty()
        && softwareModel->property("sourceCenterStatus").toString()
            .contains(QStringLiteral("扫描身份不一致"))
        && mismatchedSourceStatus
        && mismatchedSourceStatus->property("text").toString()
            .contains(QStringLiteral("扫描身份不一致"));
    if (!assertCondition(mismatchedCaptureHidden,
        QStringLiteral("source or adapter evidence survived a CoreSnapshot/CoverageSnapshot capture mismatch")))
        return 30;
    if (!assertCondition(authorizationCallCount(storageFailureBrokerDirectory)
                == authorizationCallsBeforeSourcePage
            && softwareModel->property("pacmanPreflightCallCount").toInt() == preflightCallsBeforeSourcePage
            && softwareModel->property("updateExecutionCallCount").toInt() == executionCallsBeforeSourcePage
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("source center navigation triggered authorization, preflight, or software execution")))
        return 30;

    const QString updateCheckPolicyDirectory = temp.filePath(QStringLiteral("update-check-policy"));
    if (!assertCondition(QDir().mkpath(updateCheckPolicyDirectory)
            && configureUpdateCheckPolicy(softwareModel, updateCheckPolicyDirectory),
        QStringLiteral("formal SoftwareModel did not load the isolated B2 policy store")))
        return 31;
    const QVariantMap scheduleSeed = installFixture(softwareModel, QStringLiteral("ready"));
    const QVariantMap scheduleStatsBeforeAdapterDisable = updateCheckScheduleStats(
        softwareModel);
    if (!assertCondition(!scheduleSeed.isEmpty()
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), false),
        QStringLiteral("could not disable the stable pacman adapter for B2 dispatch testing")))
        return 31;
    const QVariantList disabledAdapterPolicyRows = modelList(
        softwareModel, "updateCheckPolicyItems");
    const QVariantMap disabledAdapterPolicyRow = disabledAdapterPolicyRows.isEmpty()
        ? QVariantMap{} : disabledAdapterPolicyRows.front().toMap();
    const QVariantMap disabledManualCheck = runManualCheckForE2e(softwareModel);
    const QVariantMap disabledPeriodicCheck = runDueCheckCycle(softwareModel);
    const QVariantMap scheduleStatsAfterAdapterDisable = updateCheckScheduleStats(
        softwareModel);
    if (!assertCondition(disabledAdapterPolicyRow.value(QStringLiteral("adapterEnabled")).toBool()
                == false
            && disabledAdapterPolicyRow.value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("adapter_disabled")
            && !disabledManualCheck.value(QStringLiteral("started")).toBool()
            && disabledManualCheck.value(QStringLiteral("status")).toString()
                .contains(QStringLiteral("停用"))
            && !disabledPeriodicCheck.value(QStringLiteral("started")).toBool()
            && disabledPeriodicCheck.value(QStringLiteral("adapterDisabledCount")).toInt() == 1
            && scheduleStatsAfterAdapterDisable.value(QStringLiteral("fakeScannerCalls")).toInt()
                == scheduleStatsBeforeAdapterDisable.value(QStringLiteral("fakeScannerCalls")).toInt()
            && scheduleStatsAfterAdapterDisable.value(QStringLiteral("scheduledDispatches")).toInt()
                == scheduleStatsBeforeAdapterDisable.value(QStringLiteral("scheduledDispatches")).toInt()
            && !softwareModel->property("scanRunning").toBool(),
        QStringLiteral("disabled adapter reached a manual or periodic production query dispatch")))
        return 31;
    if (!assertCondition(setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), true)
            && reloadSourceAdapterEnablementSettings(softwareModel)
            && sourceAdapterEnabled(softwareModel, QStringLiteral("pacman"))
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt()
                == scheduleStatsBeforeAdapterDisable.value(QStringLiteral("fakeScannerCalls")).toInt(),
        QStringLiteral("re-enabling an adapter started a query or failed to survive settings reload")))
        return 31;
    const QVariantList factoryCategories = modelList(softwareModel, "updateCheckPolicyCategories");
    const QVariantList factorySources = modelList(softwareModel, "updateCheckPolicySources");
    const QVariantList factoryItems = modelList(softwareModel, "updateCheckPolicyItems");
    const auto policyRow = [](const QVariantList &rows, const QString &keyName,
                              const QString &key) {
        for (const QVariant &value : rows) {
            const QVariantMap row = value.toMap();
            if (row.value(keyName).toString() == key)
                return row;
        }
        return QVariantMap{};
    };
    const QVariantMap factorySystem = policyRow(factoryCategories,
        QStringLiteral("id"), QStringLiteral("system"));
    const QVariantMap factoryUnclassified = policyRow(factoryCategories,
        QStringLiteral("id"), QStringLiteral("uncategorized"));
    if (!assertCondition(!scheduleSeed.isEmpty() && factorySources.size() == 1
            && factoryItems.size() == 1
            && factorySystem.value(QStringLiteral("effectiveIntervalSeconds")).toString()
                == QStringLiteral("86400")
            && factorySystem.value(QStringLiteral("inheritedFrom")).toString()
                == QStringLiteral("factory")
            && factoryUnclassified.value(QStringLiteral("effectiveIntervalSeconds")).toString()
                == QStringLiteral("259200")
            && modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("backgroundChecksEnabled")).toBool() == false
            && modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("automaticUpdatesEnabled")).toBool() == false,
        QStringLiteral("formal Core policy projection lost the 24/72-hour factory defaults or C2/B3 closed state")))
        return 31;

    window->setProperty("currentPageId", QStringLiteral("settings"));
    const bool policyPageReady = waitUntil([window] {
        QQuickItem *page = findItem(window->contentItem(),
            QStringLiteral("updateCheckPolicySettingsPage"));
        return page && page->isVisible() && page->width() > 0 && page->height() > 0;
    });
    QQuickItem *policyPage = findItem(window->contentItem(),
        QStringLiteral("updateCheckPolicySettingsPage"));
    QQuickItem *globalHoursControl = findItem(window->contentItem(),
        QStringLiteral("checkPolicyGlobalHours"));
    if (!assertCondition(policyPageReady && policyPage && globalHoursControl
            && findItem(window->contentItem(), QStringLiteral("checkPolicyPauseSwitch"))
            && findItem(window->contentItem(), QStringLiteral("checkPolicySaveGlobal")),
        QStringLiteral("formal Main.qml B2 settings page did not lay out its real policy controls")))
        return 31;

    globalHoursControl->setProperty("text", QStringLiteral("48"));
    if (!assertCondition(clickNamed(window, QStringLiteral("checkPolicySaveGlobal"))
            && modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("globalIntervalSeconds")).toString()
                == QStringLiteral("172800")
            && policyRow(modelList(softwareModel, "updateCheckPolicyCategories"),
                QStringLiteral("id"), QStringLiteral("system"))
                .value(QStringLiteral("inheritedFrom")).toString() == QStringLiteral("global"),
        QStringLiteral("formal Main.qml global rule did not persist and project into system-category inheritance")))
        return 31;

    QQuickItem *systemCategoryHours = findItem(window->contentItem(),
        QStringLiteral("checkPolicyCategoryHours_system"));
    if (!assertCondition(systemCategoryHours != nullptr,
        QStringLiteral("formal Main.qml system-category interval control is missing")))
        return 31;
    systemCategoryHours->setProperty("text", QStringLiteral("36"));
    if (!assertCondition(clickNamed(window, QStringLiteral("checkPolicySaveCategory_system"))
            && policyRow(modelList(softwareModel, "updateCheckPolicyCategories"),
                QStringLiteral("id"), QStringLiteral("system"))
                .value(QStringLiteral("effectiveIntervalSeconds")).toString()
                == QStringLiteral("129600")
            && policyRow(modelList(softwareModel, "updateCheckPolicyCategories"),
                QStringLiteral("id"), QStringLiteral("system"))
                .value(QStringLiteral("inheritedFrom")).toString() == QStringLiteral("category"),
        QStringLiteral("formal Main.qml category rule did not override the global interval")))
        return 31;

    const QString policySourceKey = factorySources.front().toMap()
        .value(QStringLiteral("key")).toString();
    const QString policyInstanceId = factoryItems.front().toMap()
        .value(QStringLiteral("instanceId")).toString();
    if (!assertCondition(!policySourceKey.isEmpty() && !policyInstanceId.isEmpty()
            && setUpdateCheckPolicyRule(softwareModel, QStringLiteral("source"),
                policySourceKey, true, QStringLiteral("72")),
        QStringLiteral("Core rejected a source override for the source identity in its current snapshot")))
        return 31;
    QVariantMap sourceEffectiveItem = modelList(softwareModel, "updateCheckPolicyItems")
        .front().toMap();
    QQuickItem *sourceRuleDetails = findItem(window->contentItem(),
        QStringLiteral("checkPolicySourceRuleDetails"));
    if (!assertCondition(sourceEffectiveItem.value(QStringLiteral("effectiveIntervalSeconds"))
                .toString() == QStringLiteral("259200")
            && sourceEffectiveItem.value(QStringLiteral("inheritedFrom")).toString()
                == QStringLiteral("source")
            && sourceRuleDetails && sourceRuleDetails->property("text").toString()
                .contains(QStringLiteral("3 天"))
            && sourceRuleDetails->property("text").toString()
                .contains(QStringLiteral("来源规则")),
        QStringLiteral("formal Main.qml did not reflect the Core source-level override")))
        return 31;

    if (!assertCondition(setUpdateCheckPolicyRule(softwareModel, QStringLiteral("instance"),
            policyInstanceId, true, QStringLiteral("48")),
        QStringLiteral("Core rejected an instance override for the current stable installation identity")))
        return 31;
    QVariantMap instanceEffectiveItem = modelList(softwareModel, "updateCheckPolicyItems")
        .front().toMap();
    QQuickItem *instanceRuleDetails = findItem(window->contentItem(),
        QStringLiteral("checkPolicyInstanceRuleDetails"));
    if (!assertCondition(instanceEffectiveItem.value(QStringLiteral("effectiveIntervalSeconds"))
                .toString() == QStringLiteral("172800")
            && instanceEffectiveItem.value(QStringLiteral("inheritedFrom")).toString()
                == QStringLiteral("instance")
            && instanceRuleDetails && instanceRuleDetails->property("text").toString()
                .contains(QStringLiteral("2 天"))
            && instanceRuleDetails->property("text").toString()
                .contains(QStringLiteral("实例规则")),
        QStringLiteral("formal Main.qml did not reflect the highest-priority instance override")))
        return 31;

    const QVariantMap beforeInvalidPolicy = modelMap(softwareModel,
        "updateCheckPolicySettings");
    if (!assertCondition(!setUpdateCheckPolicyRule(softwareModel, QStringLiteral("global"),
            {}, true, QStringLiteral("0"))
            && modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("globalIntervalSeconds")).toString()
                == beforeInvalidPolicy.value(QStringLiteral("globalIntervalSeconds")).toString(),
        QStringLiteral("invalid zero-hour override changed the persisted policy")))
        return 31;

    if (!assertCondition(configureUpdateCheckPolicy(softwareModel, updateCheckPolicyDirectory)
            && modelList(softwareModel, "updateCheckPolicyItems").front().toMap()
                .value(QStringLiteral("effectiveIntervalSeconds")).toString()
                == QStringLiteral("172800")
            && modelList(softwareModel, "updateCheckPolicyItems").front().toMap()
                .value(QStringLiteral("inheritedFrom")).toString() == QStringLiteral("instance"),
        QStringLiteral("application-style policy-store reload did not restore the instance override")))
        return 31;

    const QString policyFilePath = QDir(updateCheckPolicyDirectory)
        .filePath(QStringLiteral("update-check-policy.json"));
    QFile policyFile(policyFilePath);
    const QByteArray corruptPolicyBytes("{\"schema_version\":broken\n");
    if (!assertCondition(policyFile.open(QIODevice::WriteOnly | QIODevice::Truncate)
            && policyFile.write(corruptPolicyBytes) == corruptPolicyBytes.size(),
        QStringLiteral("could not create the isolated corrupt-policy recovery fixture")))
        return 31;
    policyFile.close();
    const bool corruptPolicyRejected = !configureUpdateCheckPolicy(
        softwareModel, updateCheckPolicyDirectory)
        && !modelMap(softwareModel, "updateCheckPolicySettings")
            .value(QStringLiteral("storageReady")).toBool()
        && softwareModel->property("updateCheckPolicyStatus").toString()
            .contains(QStringLiteral("损坏"))
        && updateCheckPolicyState(updateCheckPolicyDirectory).isEmpty();
    if (!assertCondition(corruptPolicyRejected,
        QStringLiteral("corrupt policy was not rejected safely or was rewritten during reload")))
        return 31;
    bool recoveredDefaults = false;
    if (!QMetaObject::invokeMethod(softwareModel, "restoreUpdateCheckPolicyDefaults",
            Qt::DirectConnection, Q_RETURN_ARG(bool, recoveredDefaults)) || !recoveredDefaults
        || !assertCondition(modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("storageReady")).toBool()
            && !modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("globalHasOverride")).toBool()
            && policyRow(modelList(softwareModel, "updateCheckPolicyCategories"),
                QStringLiteral("id"), QStringLiteral("system"))
                .value(QStringLiteral("effectiveIntervalSeconds")).toString()
                == QStringLiteral("86400"),
            QStringLiteral("explicit recovery did not replace the isolated corrupt policy with factory defaults")))
        return 31;

    const QVariantMap preScheduleFixture = installFixture(softwareModel, QStringLiteral("ready"));
    const QVariantList scheduleItems = modelList(softwareModel, "updateCheckPolicyItems");
    const QString scheduledInstanceId = scheduleItems.isEmpty() ? QString{}
        : scheduleItems.front().toMap().value(QStringLiteral("instanceId")).toString();
    if (!assertCondition(!preScheduleFixture.isEmpty() && !scheduledInstanceId.isEmpty()
            && setUpdateCheckPolicyRule(softwareModel, QStringLiteral("instance"),
                scheduledInstanceId, true, QStringLiteral("48")),
        QStringLiteral("could not prepare the stable, isolated pacman schedule subject")))
        return 31;

    QQuickItem *pausePolicySwitch = findItem(window->contentItem(),
        QStringLiteral("checkPolicyPauseSwitch"));
    if (!assertCondition(pausePolicySwitch && clickNamed(window,
            QStringLiteral("checkPolicyPauseSwitch"))
            && modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("paused")).toBool(),
        QStringLiteral("formal Main.qml pause control did not persist the paused state")))
        return 31;
    const QVariantMap pausedCycle = runDueCheckCycle(softwareModel);
    const QVariantMap pausedStats = updateCheckScheduleStats(softwareModel);
    if (!assertCondition(!pausedCycle.value(QStringLiteral("started")).toBool()
            && pausedCycle.value(QStringLiteral("status")).toString()
                == QStringLiteral("no_allowed_due_checks")
            && pausedStats.value(QStringLiteral("fakeScannerCalls")).toInt() == 0
            && pausedStats.value(QStringLiteral("scheduledDispatches")).toInt() == 0,
        QStringLiteral("a paused periodic policy dispatched the isolated scanner")))
        return 31;
    if (!assertCondition(clickNamed(window, QStringLiteral("checkPolicyPauseSwitch"))
            && !modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("paused")).toBool(),
        QStringLiteral("formal Main.qml could not resume periodic checks")))
        return 31;

    const QVariantMap firstScheduledCycle = runDueCheckCycle(softwareModel);
    const QString scheduledRunId = firstScheduledCycle.value(QStringLiteral("runId")).toString();
    if (!assertCondition(firstScheduledCycle.value(QStringLiteral("started")).toBool()
            && firstScheduledCycle.value(QStringLiteral("status")).toString()
                == QStringLiteral("started")
            && firstScheduledCycle.value(QStringLiteral("selectedInstanceCount")).toInt() == 1
            && firstScheduledCycle.value(QStringLiteral("managers")).toStringList()
                == QStringList{QStringLiteral("pacman")}
            && waitUntil([softwareModel] {
                return !softwareModel->property("scanRunning").toBool();
            }),
        QStringLiteral("the due B2 cycle did not run through the injected production scanner path")))
        return 31;
    const QVariantMap completedScheduleStats = updateCheckScheduleStats(softwareModel);
    const QJsonObject scheduledState = updateCheckPolicyState(updateCheckPolicyDirectory);
    const QJsonObject scheduleRuntime = scheduledState.value(QStringLiteral("runtime")).toObject();
    QJsonObject scheduledRuntimeRecord;
    for (const QJsonValue &value : scheduleRuntime) {
        const QJsonObject runtime = value.toObject();
        if (runtime.value(QStringLiteral("last_run_id")).toString() == scheduledRunId)
            scheduledRuntimeRecord = runtime;
    }
    if (!assertCondition(completedScheduleStats.value(QStringLiteral("fakeScannerCalls")).toInt() == 1
            && completedScheduleStats.value(QStringLiteral("scheduledDispatches")).toInt() == 1
            && !scheduledRuntimeRecord.isEmpty()
            && scheduledRuntimeRecord.value(QStringLiteral("has_last_attempt")).toBool()
            && scheduledRuntimeRecord.value(QStringLiteral("last_outcome")).toString()
                == QStringLiteral("unknown")
            && scheduledRuntimeRecord.value(QStringLiteral("last_run_id")).toString()
                == scheduledRunId,
        QStringLiteral("the fake B2 scan was not durably recorded against its exact run and instance")))
        return 31;

    if (!assertCondition(!installFixture(softwareModel, QStringLiteral("ready")).isEmpty()
            && configureUpdateCheckPolicy(softwareModel, updateCheckPolicyDirectory)
            && modelList(softwareModel, "updateCheckPolicyItems").front().toMap()
                .value(QStringLiteral("effectiveIntervalSeconds")).toString()
                == QStringLiteral("172800"),
        QStringLiteral("persisted interval or runtime was lost after an application-style policy reload")))
        return 31;
    const auto reconcilePolicyOutcome = [softwareModel](const QString &outcome) {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "reconcileCheckOutcomeForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, outcome));
        return invoked ? result : QVariantMap{};
    };
    const QVariantMap failedPolicyOutcome = reconcilePolicyOutcome(QStringLiteral("failed"));
    if (!assertCondition(failedPolicyOutcome.value(QStringLiteral("lastOutcome")).toString()
                == QStringLiteral("failed")
            && !failedPolicyOutcome.value(QStringLiteral("hasLastSuccess")).toBool()
            && failedPolicyOutcome.value(QStringLiteral("lastRunId")).toString()
                == failedPolicyOutcome.value(QStringLiteral("expectedRunId")).toString(),
        QStringLiteral("an explicit failed check was promoted to success by a stale cached candidate")))
        return 31;
    const QVariantMap cancelledPolicyOutcome = reconcilePolicyOutcome(
        QStringLiteral("cancelled"));
    if (!assertCondition(cancelledPolicyOutcome.value(QStringLiteral("lastOutcome")).toString()
                == QStringLiteral("cancelled")
            && !cancelledPolicyOutcome.value(QStringLiteral("hasLastSuccess")).toBool(),
        QStringLiteral("an explicit cancelled check was promoted to success by a stale cached candidate")))
        return 31;
    const QVariantMap successfulPolicyOutcome = reconcilePolicyOutcome(
        QStringLiteral("success"));
    if (!assertCondition(successfulPolicyOutcome.value(QStringLiteral("lastOutcome")).toString()
                == QStringLiteral("success")
            && successfulPolicyOutcome.value(QStringLiteral("hasLastSuccess")).toBool(),
        QStringLiteral("a current source-confirmed successful check was not persisted as success")))
        return 31;

    const QVariantMap notDueCycle = runDueCheckCycle(softwareModel);
    const QVariantMap notDueStats = updateCheckScheduleStats(softwareModel);
    if (!assertCondition(!notDueCycle.value(QStringLiteral("started")).toBool()
            && notDueCycle.value(QStringLiteral("status")).toString()
                == QStringLiteral("no_allowed_due_checks")
            && notDueCycle.value(QStringLiteral("dueCount")).toInt() == 0
            && notDueStats.value(QStringLiteral("fakeScannerCalls")).toInt() == 1
            && notDueStats.value(QStringLiteral("scheduledDispatches")).toInt() == 1,
        QStringLiteral("reload incorrectly repeated a still-fresh scheduled check")))
        return 31;

    const QString rateLimitPolicyDirectory = temp.filePath(
        QStringLiteral("update-check-policy-rate-limit"));
    const qint64 controlledCheckTime = 2000000000;
    if (!assertCondition(QDir().mkpath(rateLimitPolicyDirectory)
            && configureUpdateCheckPolicy(softwareModel, rateLimitPolicyDirectory)
            && setCheckClockForE2e(softwareModel, controlledCheckTime)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty(),
        QStringLiteral("could not prepare a clean policy store and controllable clock for source-limit acceptance")))
        return 31;
    const QVariantList limitedItems = modelList(softwareModel, "updateCheckPolicyItems");
    const QString limitedInstanceId = limitedItems.isEmpty() ? QString{}
        : limitedItems.front().toMap().value(QStringLiteral("instanceId")).toString();
    if (!assertCondition(!limitedInstanceId.isEmpty()
            && setCheckSourceLimitsForE2e(softwareModel, limitedInstanceId,
                3600, controlledCheckTime - 600, 0, false),
        QStringLiteral("could not persist the isolated source-declared minimum interval")))
        return 31;
    const QVariantMap minimumIntervalRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    const QVariantMap beforeMinimumBlockStats = updateCheckScheduleStats(softwareModel);
    const QVariantMap minimumBlockedCycle = runDueCheckCycle(softwareModel);
    const QVariantMap manualMinimumBlocked = runManualCheckForE2e(softwareModel);
    const QVariantMap afterMinimumBlockStats = updateCheckScheduleStats(softwareModel);
    if (!assertCondition(minimumIntervalRow.value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("source_minimum_interval")
            && minimumIntervalRow.value(QStringLiteral("sourceLimitNextAllowedAtUtc")).toString()
                .size() > 0
            && !minimumBlockedCycle.value(QStringLiteral("started")).toBool()
            && !manualMinimumBlocked.value(QStringLiteral("started")).toBool()
            && afterMinimumBlockStats.value(QStringLiteral("fakeScannerCalls")).toInt()
                == beforeMinimumBlockStats.value(QStringLiteral("fakeScannerCalls")).toInt(),
        QStringLiteral("source minimum interval was bypassed by a due or manual check")))
        return 31;

    const qint64 cooldownUntil = controlledCheckTime + 600;
    if (!assertCondition(setCheckSourceLimitsForE2e(softwareModel, limitedInstanceId,
            0, controlledCheckTime - 100, cooldownUntil, false),
        QStringLiteral("could not persist the isolated Retry-After cooldown")))
        return 31;
    const QVariantMap cooldownRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    const QVariantMap beforeCooldownBlockStats = updateCheckScheduleStats(softwareModel);
    const QVariantMap cooldownBlockedCycle = runDueCheckCycle(softwareModel);
    const QVariantMap manualCooldownBlocked = runManualCheckForE2e(softwareModel);
    const QVariantMap afterCooldownBlockStats = updateCheckScheduleStats(softwareModel);
    if (!assertCondition(cooldownRow.value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("source_rate_limited")
            && cooldownRow.value(QStringLiteral("sourceLimitNextAllowedAtUtc")).toString()
                .size() > 0
            && !cooldownBlockedCycle.value(QStringLiteral("started")).toBool()
            && !manualCooldownBlocked.value(QStringLiteral("started")).toBool()
            && afterCooldownBlockStats.value(QStringLiteral("fakeScannerCalls")).toInt()
                == beforeCooldownBlockStats.value(QStringLiteral("fakeScannerCalls")).toInt(),
        QStringLiteral("manual or periodic dispatch bypassed a persisted source cooldown")))
        return 31;
    if (!assertCondition(setCheckClockForE2e(softwareModel, cooldownUntil),
        QStringLiteral("could not advance the isolated schedule clock to the trusted cooldown deadline")))
        return 31;
    const int callsBeforeCooldownDispatch = afterCooldownBlockStats
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap cooldownEndedCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(cooldownEndedCycle.value(QStringLiteral("started")).toBool()
            && waitUntil([softwareModel] {
                return !softwareModel->property("scanRunning").toBool();
            })
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt()
                == callsBeforeCooldownDispatch + 1,
        QStringLiteral("an authorized isolated check did not dispatch exactly once when the source cooldown ended")))
        return 31;

    const auto reconcileRetryableFailure = [softwareModel](const QString &outcome) {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "reconcileCheckOutcomeForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, outcome));
        return invoked ? result : QVariantMap{};
    };
    if (!assertCondition(!installFixture(softwareModel, QStringLiteral("ready")).isEmpty(),
        QStringLiteral("could not restore the isolated source fixture before retry evaluation")))
        return 31;
    QVariantMap retryFailure = reconcileRetryableFailure(QStringLiteral("retryable-failure"));
    if (!assertCondition(retryFailure.value(QStringLiteral("lastOutcome")).toString()
                == QStringLiteral("retry_scheduled")
            && retryFailure.value(QStringLiteral("retryPending")).toBool()
            && retryFailure.value(QStringLiteral("readOnlyAttemptsUsed")).toInt() == 1,
        QStringLiteral("a retryable read-only failure did not persist attempt one and a bounded retry plan")))
        return 31;

    for (int expectedAttempt = 2; expectedAttempt <= 4; ++expectedAttempt) {
        const qint64 retryAt = retryFailure.value(
            QStringLiteral("retryAtEpochSeconds")).toString().toLongLong();
        const int callsBeforeRetryWait = updateCheckScheduleStats(softwareModel)
            .value(QStringLiteral("fakeScannerCalls")).toInt();
        const QVariantMap waitingCycle = runDueCheckCycle(softwareModel);
        if (!assertCondition(retryAt > controlledCheckTime
                && !waitingCycle.value(QStringLiteral("started")).toBool()
                && updateCheckScheduleStats(softwareModel)
                    .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeRetryWait,
            QStringLiteral("a persisted retry was dispatched before its bounded backoff deadline")))
            return 31;
        if (!assertCondition(configureUpdateCheckPolicy(softwareModel, rateLimitPolicyDirectory)
                && modelList(softwareModel, "updateCheckPolicyItems").front().toMap()
                    .value(QStringLiteral("retryPending")).toBool(),
            QStringLiteral("application-style policy reload cleared a pending read-only retry")))
            return 31;
        if (!assertCondition(setCheckClockForE2e(softwareModel, retryAt),
            QStringLiteral("could not advance the isolated schedule clock to the retry deadline")))
            return 31;
        const int callsBeforeRetryDispatch = updateCheckScheduleStats(softwareModel)
            .value(QStringLiteral("fakeScannerCalls")).toInt();
        const QVariantMap retryCycle = runDueCheckCycle(softwareModel);
        if (!assertCondition(retryCycle.value(QStringLiteral("started")).toBool()
                && waitUntil([softwareModel] {
                    return !softwareModel->property("scanRunning").toBool();
                })
                && updateCheckScheduleStats(softwareModel)
                    .value(QStringLiteral("fakeScannerCalls")).toInt()
                    == callsBeforeRetryDispatch + 1,
            QStringLiteral("an eligible retry did not make exactly one isolated scanner dispatch")))
            return 31;
        if (!assertCondition(!installFixture(softwareModel, QStringLiteral("ready")).isEmpty(),
            QStringLiteral("could not restore the same installation identity before the next retry decision")))
            return 31;
        retryFailure = reconcileRetryableFailure(QStringLiteral("retryable-failure"));
        if (expectedAttempt < 4) {
            if (!assertCondition(retryFailure.value(QStringLiteral("retryPending")).toBool()
                    && retryFailure.value(QStringLiteral("readOnlyAttemptsUsed")).toInt()
                        == expectedAttempt,
                QStringLiteral("the source retry budget did not advance once per actual query attempt")))
                return 31;
        } else if (!assertCondition(!retryFailure.value(QStringLiteral("retryPending")).toBool()
                && retryFailure.value(QStringLiteral("lastOutcome")).toString()
                    == QStringLiteral("retry_budget_exhausted")
                && retryFailure.value(QStringLiteral("readOnlyAttemptsUsed")).toInt() == 4,
            QStringLiteral("D-057 allowed more than four total read-only query attempts"))) {
            return 31;
        }
    }
    const QVariantMap exhaustedRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    QQuickItem *retryDetails = findItem(window->contentItem(),
        QStringLiteral("checkPolicySourceLimitDetails"));
    const QVariantMap exhaustedCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(exhaustedRow.value(QStringLiteral("readOnlyAttemptsUsed")).toInt() == 4
            && exhaustedRow.value(QStringLiteral("retryStatus")).toString()
                == QStringLiteral("只读重试预算耗尽")
            && retryDetails && retryDetails->property("text").toString()
                .contains(QStringLiteral("只读重试预算耗尽"))
            && !exhaustedCycle.value(QStringLiteral("started")).toBool()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt()
                == callsBeforeCooldownDispatch + 4
            && softwareModel->property("updateExecutionCallCount").toInt() == 0,
        QStringLiteral("the formal Settings model/QML did not expose the exhausted retry budget or stop dispatching")))
        return 31;

    const QVariantMap agentScheduleFixture = installAgentCliPathFixture(softwareModel,
        QStringLiteral("/fixture/bin"), QStringLiteral("/fixture/workspace"),
        QStringLiteral("/fixture/npm/bin/shared-tool"),
        QStringLiteral("/fixture/uv/bin/shared-tool"));
    const QVariantMap authorizationBlockedStatsBefore = updateCheckScheduleStats(softwareModel);
    const QVariantMap authorizationBlockedCycle = runDueCheckCycle(softwareModel);
    const QVariantMap authorizationBlockedStats = updateCheckScheduleStats(softwareModel);
    QQuickItem *scheduleStatusText = findItem(window->contentItem(),
        QStringLiteral("checkScheduleStatus"));
    const bool authorizationBlockedAsExpected = !agentScheduleFixture.isEmpty()
        && !authorizationBlockedCycle.value(QStringLiteral("started")).toBool()
        && authorizationBlockedCycle.value(QStringLiteral("status")).toString()
            == QStringLiteral("no_allowed_due_checks")
        && authorizationBlockedCycle.value(QStringLiteral("authorizationRequiredCount")).toInt()
            == 1
        && authorizationBlockedStats.value(QStringLiteral("fakeScannerCalls")).toInt()
            == authorizationBlockedStatsBefore.value(QStringLiteral("fakeScannerCalls")).toInt()
        && authorizationBlockedStats.value(QStringLiteral("scheduledDispatches")).toInt()
            == authorizationBlockedStatsBefore.value(QStringLiteral("scheduledDispatches")).toInt()
        && scheduleStatusText && scheduleStatusText->property("text").toString()
            .contains(QStringLiteral("等待授权 1"));
    if (!authorizationBlockedAsExpected) {
        qCritical().noquote() << QStringLiteral(
            "B2_AUTHORIZATION_DIAGNOSTIC cycle=%1 stats=%2 policy=%3 statusText=%4")
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(authorizationBlockedCycle)
                .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument::fromVariant(authorizationBlockedStats)
                .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument::fromVariant(
                    modelList(softwareModel, "updateCheckPolicyItems"))
                .toJson(QJsonDocument::Compact)),
                 scheduleStatusText ? scheduleStatusText->property("text").toString()
                    : QStringLiteral("<missing>"));
    }
    if (!assertCondition(authorizationBlockedAsExpected,
        QStringLiteral("unauthorized npm policy dispatched a check instead of waiting for exact-instance approval")))
        return 31;
    if (!assertCondition(modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("backgroundChecksEnabled")).toBool() == false
            && modelMap(softwareModel, "updateCheckPolicySettings")
                .value(QStringLiteral("automaticUpdatesEnabled")).toBool() == false
            && softwareModel->property("updateExecutionCallCount").toInt() == 0
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("B2 schedule testing enabled C2, B3, Broker authorization, or an update transaction")))
        return 31;

    const qint64 queuedCheckTime = controlledCheckTime + 10000;
    const auto queueRows = [softwareModel] {
        return modelList(softwareModel, "queuedReadOnlyCheckItems");
    };
    const auto queueStats = [softwareModel] {
        return updateCheckScheduleStats(softwareModel);
    };
    const QString queueDispatchDirectory = temp.filePath(
        QStringLiteral("q2-queued-dispatch-policy"));
    const bool queueDirectoryReady = QDir().mkpath(queueDispatchDirectory);
    const bool queuePolicyReady = queueDirectoryReady
        && configureUpdateCheckPolicy(softwareModel, queueDispatchDirectory);
    const bool queueClockReady = queuePolicyReady
        && setCheckClockForE2e(softwareModel, queuedCheckTime);
    const bool queueAdaptersEnabled = queueClockReady
        && setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), true);
    const bool queueInventoryReady = queueAdaptersEnabled
        && !installSourceAdapterCenterFixture(softwareModel).isEmpty();
    const bool conflictFixtureReady = queueInventoryReady
        && configureAdapterRecheckFixture(softwareModel,
            QStringLiteral("pacman"), QStringLiteral("held"), true);
    const bool conflictRecheckStarted = conflictFixtureReady
        && startSourceAdapterRecheck(softwareModel, QStringLiteral("pacman"));
    const bool conflictHeld = conflictRecheckStarted
        && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); });
    if (!assertCondition(queueDirectoryReady && queuePolicyReady && queueClockReady
            && queueAdaptersEnabled && queueInventoryReady && conflictFixtureReady
            && conflictRecheckStarted && conflictHeld,
        QStringLiteral("could not establish a held single-adapter conflict for queued B2 dispatch")))
    {
        qCritical().noquote() << QStringLiteral(
            "Q2_QUEUE_SETUP directory=%1 policy=%2 clock=%3 adapters=%4 inventory=%5 fixture=%6 start=%7 held=%8 enablement=%9 scan=%10")
            .arg(queueDirectoryReady).arg(queuePolicyReady).arg(queueClockReady)
            .arg(queueAdaptersEnabled).arg(queueInventoryReady).arg(conflictFixtureReady)
            .arg(conflictRecheckStarted).arg(conflictHeld)
            .arg(softwareModel->property("sourceAdapterEnablementStatus").toString())
            .arg(softwareModel->property("scanStatus").toString());
        return 31;
    }
    const int beforeQueuedDispatchCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap queuedDispatchDecision = runDueCheckCycle(softwareModel);
    const QVariantList queuedDispatchRows = queueRows();
    const QVariantMap queuedDispatchItem = queuedDispatchRows.isEmpty()
        ? QVariantMap{} : queuedDispatchRows.front().toMap();
    window->setProperty("currentPageId", QStringLiteral("settings"));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QQuickItem *queuedSummary = findItem(window->contentItem(),
        QStringLiteral("queuedReadOnlyChecks"));
    QQuickItem *queuedEntry = findItem(window->contentItem(),
        QStringLiteral("queuedReadOnlyCheckItem"));
    const bool queuedProjectionCorrect = queuedDispatchDecision
            .value(QStringLiteral("status")).toString() == QStringLiteral("queued_conflict")
        && !queuedDispatchDecision.value(QStringLiteral("started")).toBool()
        && queuedDispatchRows.size() == 1
        && queuedDispatchItem.value(QStringLiteral("adapterId")).toString()
            == QStringLiteral("pacman")
        && queuedDispatchItem.value(QStringLiteral("state")).toString()
            == QStringLiteral("waiting_conflict")
        && !queuedDispatchItem.value(QStringLiteral("requestId")).toString().isEmpty()
        && !queuedDispatchItem.value(QStringLiteral("baseRunId")).toString().isEmpty()
        && !queuedDispatchItem.value(QStringLiteral("baseCaptureId")).toString().isEmpty()
        && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
            == beforeQueuedDispatchCalls
        && queuedSummary && queuedSummary->isVisible()
        && queuedEntry && queuedEntry->property("text").toString()
            .contains(QStringLiteral("等待冲突资源释放"));
    if (!assertCondition(queuedProjectionCorrect,
        QStringLiteral("a due B2 request did not wait with stable identities and zero query attempts, or the formal Settings view hid its real queue state")))
        return 31;

    releaseAdapterRecheckFixture(softwareModel);
    if (!assertCondition(waitUntil([softwareModel] {
                return !softwareModel->property("sourceAdapterRecheckBusy").toBool();
            }),
        QStringLiteral("the isolated conflicting adapter recheck did not release its resource")))
        return 31;
    const QVariantMap afterConflictReleased = runDueCheckCycle(softwareModel);
    const bool queuedRequestDispatched = afterConflictReleased
            .value(QStringLiteral("started")).toBool()
        && afterConflictReleased.value(QStringLiteral("runId")).toString()
            == queuedDispatchItem.value(QStringLiteral("requestId")).toString()
        && waitUntil([&] {
            return !softwareModel->property("scanRunning").toBool()
                && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                    == beforeQueuedDispatchCalls + 1;
        })
        && queueRows().isEmpty();
    if (!assertCondition(queuedRequestDispatched,
        QStringLiteral("released B2 work did not redispatch using the stable queued request identity exactly once")))
        return 31;

    const QString cooldownQueueDirectory = temp.filePath(
        QStringLiteral("q2-queued-cooldown-policy"));
    const qint64 queuedCooldownUntil = queuedCheckTime + 600;
    if (!assertCondition(QDir().mkpath(cooldownQueueDirectory)
            && configureUpdateCheckPolicy(softwareModel, cooldownQueueDirectory)
            && setCheckClockForE2e(softwareModel, queuedCheckTime + 100)
            && !installSourceAdapterCenterFixture(softwareModel).isEmpty()
            && configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("pacman"), QStringLiteral("held"), true)
            && startSourceAdapterRecheck(softwareModel, QStringLiteral("pacman"))
            && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); }),
        QStringLiteral("could not prepare a clean queued-check cooldown fixture")))
        return 31;
    const int beforeCooldownQueuedCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap cooldownEnqueue = runDueCheckCycle(softwareModel);
    const QString queuedCooldownInstance = queuedDispatchItem
        .value(QStringLiteral("instanceId")).toString();
    const QVariantMap currentQueuedCooldown = queueRows().isEmpty()
        ? QVariantMap{} : queueRows().front().toMap();
    if (!assertCondition(cooldownEnqueue.value(QStringLiteral("status")).toString()
                == QStringLiteral("queued_conflict")
            && !queuedCooldownInstance.isEmpty()
            && currentQueuedCooldown.value(QStringLiteral("instanceId")).toString()
                == queuedCooldownInstance
            && setCheckSourceLimitsForE2e(softwareModel, queuedCooldownInstance, 0,
                queuedCheckTime, queuedCooldownUntil, false),
        QStringLiteral("the source cooldown could not be changed after the request entered the queue")))
        return 31;
    releaseAdapterRecheckFixture(softwareModel);
    if (!assertCondition(waitUntil([softwareModel] {
                return !softwareModel->property("sourceAdapterRecheckBusy").toBool();
            }),
        QStringLiteral("the cooldown fixture did not release its conflict")))
        return 31;
    const QVariantMap cooldownAtDequeue = runDueCheckCycle(softwareModel);
    const QVariantMap cooldownQueuedRow = queueRows().isEmpty()
        ? QVariantMap{} : queueRows().front().toMap();
    if (!assertCondition(!cooldownAtDequeue.value(QStringLiteral("started")).toBool()
            && cooldownAtDequeue.value(QStringLiteral("status")).toString()
                == QStringLiteral("queued_waiting_gate")
            && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                == beforeCooldownQueuedCalls
            && cooldownQueuedRow.value(QStringLiteral("state")).toString()
                == QStringLiteral("waiting_source_limit"),
        QStringLiteral("a newly cooled source escaped its dequeue-time gate or consumed a query attempt")))
        return 31;
    if (!assertCondition(setCheckClockForE2e(softwareModel, queuedCooldownUntil),
        QStringLiteral("could not advance the isolated clock to the source cooldown deadline")))
        return 31;
    const QVariantMap cooldownReleasedDispatch = runDueCheckCycle(softwareModel);
    if (!assertCondition(cooldownReleasedDispatch.value(QStringLiteral("started")).toBool()
            && cooldownReleasedDispatch.value(QStringLiteral("runId")).toString()
                == cooldownQueuedRow.value(QStringLiteral("requestId")).toString()
            && waitUntil([&] {
                return !softwareModel->property("scanRunning").toBool()
                    && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                        == beforeCooldownQueuedCalls + 1;
            }),
        QStringLiteral("a queued read-only request did not dispatch exactly once after its real cooldown elapsed")))
        return 31;

    const QString disabledQueueDirectory = temp.filePath(
        QStringLiteral("q2-queued-disable-policy"));
    if (!assertCondition(QDir().mkpath(disabledQueueDirectory)
            && configureUpdateCheckPolicy(softwareModel, disabledQueueDirectory)
            && setCheckClockForE2e(softwareModel, queuedCooldownUntil + 1000)
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), true)
            && !installSourceAdapterCenterFixture(softwareModel).isEmpty()
            && configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("pacman"), QStringLiteral("held"), true)
            && startSourceAdapterRecheck(softwareModel, QStringLiteral("pacman"))
            && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); }),
        QStringLiteral("could not prepare queued-adapter-disable fixture")))
        return 31;
    const int beforeQueuedDisableCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap queuedBeforeDisable = runDueCheckCycle(softwareModel);
    const QVariantList rowsBeforeDisable = queueRows();
    const bool disabledWhileQueued = rowsBeforeDisable.size() == 1
        && queuedBeforeDisable.value(QStringLiteral("status")).toString()
            == QStringLiteral("queued_conflict")
        && setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), false)
        && queueRows().isEmpty()
        && softwareModel->property("checkScheduleStatus").toString()
            .contains(QStringLiteral("停止了 1 项尚未派发"))
        && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
            == beforeQueuedDisableCalls;
    releaseAdapterRecheckFixture(softwareModel);
    const bool disabledRecheckReleased = waitUntil([softwareModel] {
        return !softwareModel->property("sourceAdapterRecheckBusy").toBool();
    });
    const bool reenableDidNotReplay = setSourceAdapterEnabled(
            softwareModel, QStringLiteral("pacman"), true)
        && queueRows().isEmpty()
        && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
            == beforeQueuedDisableCalls;
    if (!assertCondition(disabledWhileQueued && disabledRecheckReleased
            && reenableDidNotReplay,
        QStringLiteral("disabling an adapter did not stop its undispatched request, or re-enabling replayed it")))
        return 31;

    const QString staleQueueDirectory = temp.filePath(
        QStringLiteral("q2-queued-stale-policy"));
    if (!assertCondition(QDir().mkpath(staleQueueDirectory)
            && configureUpdateCheckPolicy(softwareModel, staleQueueDirectory)
            && setCheckClockForE2e(softwareModel, queuedCooldownUntil + 2000)
            && !installSourceAdapterCenterFixture(softwareModel).isEmpty()
            && configureAdapterRecheckFixture(softwareModel,
                QStringLiteral("pacman"), QStringLiteral("held"), true)
            && startSourceAdapterRecheck(softwareModel, QStringLiteral("pacman"))
            && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); }),
        QStringLiteral("could not prepare queued-request scan-identity invalidation fixture")))
        return 31;
    const int beforeStaleQueueCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap staleQueuedRequest = runDueCheckCycle(softwareModel);
    const QVariantMap staleQueuedItem = queueRows().isEmpty()
        ? QVariantMap{} : queueRows().front().toMap();
    const QVariantMap replacementSnapshot = installSourceAdapterCenterFixture(softwareModel);
    releaseAdapterRecheckFixture(softwareModel);
    const bool staleRecheckReleased = waitUntil([softwareModel] {
        return !softwareModel->property("sourceAdapterRecheckBusy").toBool();
    });
    const QVariantMap staleQueueDrain = runDueCheckCycle(softwareModel);
    if (!assertCondition(staleQueuedRequest.value(QStringLiteral("status")).toString()
                == QStringLiteral("queued_conflict")
            && !staleQueuedItem.value(QStringLiteral("requestId")).toString().isEmpty()
            && !replacementSnapshot.isEmpty() && staleRecheckReleased
            && staleQueueDrain.value(QStringLiteral("status")).toString()
                == QStringLiteral("queued_request_invalidated")
            && queueRows().isEmpty()
            && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                == beforeStaleQueueCalls,
        QStringLiteral("a queued request survived a changed Run/Capture or issued a query against stale identity")))
        return 31;

    const QString activeDispatchPolicyDirectory = temp.filePath(
        QStringLiteral("q2-active-dispatch-policy"));
    const qint64 activeDispatchTime = queuedCooldownUntil + 3000;
    if (!assertCondition(QDir().mkpath(activeDispatchPolicyDirectory)
            && configureUpdateCheckPolicy(softwareModel, activeDispatchPolicyDirectory)
            && setCheckClockForE2e(softwareModel, activeDispatchTime)
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), true)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty()
            && setScheduledCheckHoldForE2e(softwareModel, true),
        QStringLiteral("could not prepare the single-flight B2 dispatch fixture")))
        return 31;
    const int beforeActiveDispatchCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const int beforeActiveDispatchCount = queueStats()
        .value(QStringLiteral("scheduledDispatches")).toInt();
    const QVariantMap activeDispatch = runDueCheckCycle(softwareModel);
    const bool activeDispatchHeld = activeDispatch.value(QStringLiteral("started")).toBool()
        && waitUntil([&] {
            return queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                    == beforeActiveDispatchCalls + 1
                && softwareModel->property("scanRunning").toBool();
        });
    const QVariantMap duplicateActiveDispatch = runDueCheckCycle(softwareModel);
    const QVariantMap duplicateActiveStats = queueStats();
    window->setProperty("currentPageId", QStringLiteral("settings"));
    QQuickItem *activeDispatchScheduleStatus = findItem(window->contentItem(),
        QStringLiteral("checkScheduleStatus"));
    const bool duplicateWasCoalesced = duplicateActiveDispatch
            .value(QStringLiteral("status")).toString()
            == QStringLiteral("scheduled_check_already_running")
        && duplicateActiveDispatch.value(QStringLiteral("runId")).toString()
            == activeDispatch.value(QStringLiteral("runId")).toString()
        && duplicateActiveDispatch.value(QStringLiteral("pendingCount")).toInt() > 0
        && queueRows().isEmpty()
        && duplicateActiveStats.value(QStringLiteral("fakeScannerCalls")).toInt()
            == beforeActiveDispatchCalls + 1
        && duplicateActiveStats.value(QStringLiteral("scheduledDispatches")).toInt()
            == beforeActiveDispatchCount + 1
        && duplicateActiveStats.value(QStringLiteral("lastScheduledManagers")).toStringList()
            == QStringList{QStringLiteral("pacman")}
        && activeDispatchScheduleStatus
        && activeDispatchScheduleStatus->property("text").toString()
            .contains(QStringLiteral("不会重复排队"));
    releaseScheduledCheckForE2e(softwareModel);
    const bool activeDispatchFinished = waitUntil([softwareModel] {
        return !softwareModel->property("scanRunning").toBool();
    });
    const bool activeDispatchHoldReset = setScheduledCheckHoldForE2e(softwareModel, false);
    if (!assertCondition(activeDispatchHeld && duplicateWasCoalesced
            && activeDispatchFinished && activeDispatchHoldReset
            && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                == beforeActiveDispatchCalls + 1,
        QStringLiteral("an active scheduled read-only check was duplicated or added to the wait queue")))
        return 31;

    const QString npmQueuePolicyDirectory = temp.filePath(
        QStringLiteral("q2-queued-npm-revocation-policy"));
    const qint64 npmQueueBaseTime = activeDispatchTime + 2000;
    if (!assertCondition(QDir().mkpath(npmQueuePolicyDirectory)
            && configureUpdateCheckPolicy(softwareModel, npmQueuePolicyDirectory)
            && setCheckClockForE2e(softwareModel, npmQueueBaseTime)
            && !installAgentCliPathFixture(softwareModel,
                QStringLiteral("/fixture/bin"), QStringLiteral("/fixture/workspace"),
                QStringLiteral("/fixture/npm/bin/shared-tool"),
                QStringLiteral("/fixture/uv/bin/shared-tool")).isEmpty(),
        QStringLiteral("could not prepare the exact-Registry npm queue fixture")))
        return 31;
    QString queuedNpmInstanceId;
    for (const QVariant &value : modelList(softwareModel, "agentCliInstances")) {
        const QVariantMap row = value.toMap();
        if (row.value(QStringLiteral("manager")).toString() == QStringLiteral("npm")) {
            queuedNpmInstanceId = row.value(QStringLiteral("instanceId")).toString();
            break;
        }
    }
    bool npmGrantSaved = false;
    const bool npmGrantCallInvoked = npmAuthorizationStore
        && QMetaObject::invokeMethod(npmAuthorizationStore, "grantReadOnlyQuery",
            Qt::DirectConnection, Q_RETURN_ARG(bool, npmGrantSaved),
            Q_ARG(QString, queuedNpmInstanceId),
            Q_ARG(QString, QStringLiteral("@openai/codex")),
            Q_ARG(QString, QStringLiteral("https://registry.invalid/")),
            Q_ARG(QString, QStringLiteral("latest")),
            Q_ARG(QString, QStringLiteral("sha256:")
                + QString(64, QLatin1Char('a'))));
    if (!assertCondition(!queuedNpmInstanceId.isEmpty() && npmGrantCallInvoked
            && npmGrantSaved
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("npm-global"), true)
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("uv-cli"), false)
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("pipx"), false),
        QStringLiteral("could not grant the isolated exact npm query or isolate non-target adapters")))
        return 31;
    const int beforeAuthorizedNpmCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap authorizedNpmDispatch = runDueCheckCycle(softwareModel);
    const bool authorizedNpmDispatched = authorizedNpmDispatch
            .value(QStringLiteral("started")).toBool()
        && authorizedNpmDispatch.value(QStringLiteral("managers")).toStringList()
            == QStringList{QStringLiteral("npm")}
        && waitUntil([&] {
            return !softwareModel->property("scanRunning").toBool()
                && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                    == beforeAuthorizedNpmCalls + 1;
        });
    const QVariantMap refreshedNpmSnapshot = installAgentCliPathFixture(softwareModel,
        QStringLiteral("/fixture/bin"), QStringLiteral("/fixture/workspace"),
        QStringLiteral("/fixture/npm/bin/shared-tool"),
        QStringLiteral("/fixture/uv/bin/shared-tool"));
    const QVariantMap npmRetrySeed = authorizedNpmDispatched
        ? reconcileRetryableFailure(QStringLiteral("retryable-failure")) : QVariantMap{};
    const bool npmRetryReady = !refreshedNpmSnapshot.isEmpty()
        && npmRetrySeed.value(QStringLiteral("retryPending")).toBool()
        && npmRetrySeed.value(QStringLiteral("readOnlyAttemptsUsed")).toInt() > 0
        && npmRetrySeed.value(QStringLiteral("readOnlyAttemptsUsed")).toInt() < 4;
    const qint64 npmRetryAt = npmRetrySeed.value(
        QStringLiteral("retryAtEpochSeconds")).toString().toLongLong();
    const bool npmRetryTimeValid = npmRetryAt > npmQueueBaseTime;
    const bool npmRetryClockSet = npmRetryTimeValid
        && setCheckClockForE2e(softwareModel, npmRetryAt);
    const bool npmRecheckFixtureConfigured = npmRetryClockSet
        && configureAdapterRecheckFixture(softwareModel,
            QStringLiteral("npm-global"), QStringLiteral("held"), true);
    const bool npmRecheckStarted = npmRecheckFixtureConfigured
        && startSourceAdapterRecheck(softwareModel, QStringLiteral("npm-global"));
    const bool npmRecheckHeld = npmRecheckStarted
        && waitUntil([&] { return adapterRecheckFixtureStarted(softwareModel); });
    if (!assertCondition(authorizedNpmDispatched && npmRetryReady && npmRetryAt > npmQueueBaseTime
            && npmRetryClockSet && npmRecheckFixtureConfigured
            && npmRecheckStarted && npmRecheckHeld,
        QStringLiteral("could not prepare an authorized, due npm retry behind a live conflict")))
    {
        qCritical().noquote() << QStringLiteral(
            "Q2_NPM_QUEUE_SETUP fixture=%1 grant=%2 dispatch=%3 retry=%4 clock=%5 adapter=%6 started=%7 held=%8 policyRows=%9 adapterState=%10")
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(refreshedNpmSnapshot)
                    .toJson(QJsonDocument::Compact)),
                 QString::number(npmGrantSaved),
                 QString::fromUtf8(QJsonDocument::fromVariant(authorizedNpmDispatch)
                    .toJson(QJsonDocument::Compact)),
                 QString::fromUtf8(QJsonDocument::fromVariant(npmRetrySeed)
                    .toJson(QJsonDocument::Compact)),
                 QString::number(npmRetryClockSet),
                 QString::fromUtf8(QJsonDocument::fromVariant(sourceAdapterById(
                    softwareModel, QStringLiteral("npm-global")))
                    .toJson(QJsonDocument::Compact)),
                 QString::number(npmRecheckStarted), QString::number(npmRecheckHeld),
                 QString::fromUtf8(QJsonDocument::fromVariant(modelList(
                    softwareModel, "updateCheckPolicyItems"))
                    .toJson(QJsonDocument::Compact)),
                 softwareModel->property("sourceAdapterEnablementStatus").toString());
        return 31;
    }
    const int beforeNpmRetryQueueCalls = queueStats()
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const int beforeNpmRetryQueueDispatches = queueStats()
        .value(QStringLiteral("scheduledDispatches")).toInt();
    const QVariantMap npmRetryQueued = runDueCheckCycle(softwareModel);
    const QVariantList npmRetryQueueRows = queueRows();
    const QVariantMap npmRetryQueueItem = npmRetryQueueRows.isEmpty()
        ? QVariantMap{} : npmRetryQueueRows.front().toMap();
    const auto npmAttemptsUsed = [softwareModel, queuedNpmInstanceId] {
        for (const QVariant &value : modelList(softwareModel, "updateCheckPolicyItems")) {
            const QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("instanceId")).toString() == queuedNpmInstanceId)
                return row.value(QStringLiteral("readOnlyAttemptsUsed")).toInt();
        }
        return -1;
    };
    const int npmAttemptsBeforeRevocation = npmAttemptsUsed();
    const bool npmRetryQueuedWithoutAttempt = npmRetryQueued
            .value(QStringLiteral("status")).toString() == QStringLiteral("queued_conflict")
        && npmRetryQueueRows.size() == 1
        && npmRetryQueueItem.value(QStringLiteral("instanceId")).toString()
            == queuedNpmInstanceId
        && npmRetryQueueItem.value(QStringLiteral("trigger")).toString()
            == QStringLiteral("retry_read_only")
        && !npmRetryQueueItem.value(QStringLiteral("requestId")).toString().isEmpty()
        && npmAttemptsBeforeRevocation
            == npmRetrySeed.value(QStringLiteral("readOnlyAttemptsUsed")).toInt()
        && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
            == beforeNpmRetryQueueCalls
        && queueStats().value(QStringLiteral("scheduledDispatches")).toInt()
            == beforeNpmRetryQueueDispatches;
    bool npmAuthorizationRevoked = false;
    const bool npmRevokeCallInvoked = npmAuthorizationStore
        && QMetaObject::invokeMethod(npmAuthorizationStore, "revoke", Qt::DirectConnection,
            Q_RETURN_ARG(bool, npmAuthorizationRevoked), Q_ARG(QString, queuedNpmInstanceId));
    releaseAdapterRecheckFixture(softwareModel);
    const bool npmConflictReleased = waitUntil([softwareModel] {
        return !softwareModel->property("sourceAdapterRecheckBusy").toBool();
    });
    const QVariantMap npmRevokedAtDequeue = npmConflictReleased
        ? runDueCheckCycle(softwareModel) : QVariantMap{};
    const QVariantList npmRevokedQueueRows = queueRows();
    const QVariantMap npmRevokedQueueItem = npmRevokedQueueRows.isEmpty()
        ? QVariantMap{} : npmRevokedQueueRows.front().toMap();
    const bool npmQueuedStatePresented = waitUntil([&] {
        QQuickItem *item = findItem(window->contentItem(),
            QStringLiteral("queuedReadOnlyCheckItem"));
        return item && item->property("text").toString()
            .contains(QStringLiteral("等待查询授权"));
    });
    const bool npmAuthorizationRecheckedAtDequeue = npmRevokeCallInvoked
        && npmAuthorizationRevoked && npmConflictReleased
        && npmRevokedAtDequeue.value(QStringLiteral("status")).toString()
            == QStringLiteral("queued_waiting_gate")
        && npmRevokedAtDequeue.value(QStringLiteral("authorizationRequiredCount")).toInt() == 1
        && npmRevokedQueueRows.size() == 1
        && npmRevokedQueueItem.value(QStringLiteral("requestId")).toString()
            == npmRetryQueueItem.value(QStringLiteral("requestId")).toString()
        && npmRevokedQueueItem.value(QStringLiteral("state")).toString()
            == QStringLiteral("waiting_authorization")
        && npmRevokedQueueItem.value(QStringLiteral("trigger")).toString()
            == QStringLiteral("retry_read_only")
        && npmAttemptsUsed() == npmAttemptsBeforeRevocation
        && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
            == beforeNpmRetryQueueCalls
        && queueStats().value(QStringLiteral("scheduledDispatches")).toInt()
            == beforeNpmRetryQueueDispatches
        && npmQueuedStatePresented;
    if (!assertCondition(npmRetryQueuedWithoutAttempt
            && npmAuthorizationRecheckedAtDequeue,
        QStringLiteral("an npm retry was dispatched or consumed budget after its exact authorization was revoked while queued")))
        return 31;
    if (!assertCondition(setSourceAdapterEnabled(softwareModel,
                QStringLiteral("npm-global"), true)
            && queueRows().size() == 1
            && queueStats().value(QStringLiteral("fakeScannerCalls")).toInt()
                == beforeNpmRetryQueueCalls,
        QStringLiteral("re-enabling npm replayed a revoked queued request without a new authorized dispatch")))
        return 31;

    const QString npmParallelPolicyDirectory = temp.filePath(
        QStringLiteral("q2-independent-npm-registry-policy"));
    const qint64 npmParallelBaseTime = QDateTime(
        QDate(2034, 1, 1), QTime(0, 0), QTimeZone::UTC).toSecsSinceEpoch();
    QVariantList npmParallelGrantRequests;
    const bool npmParallelFixtureInstalled = QDir().mkpath(npmParallelPolicyDirectory)
        && configureUpdateCheckPolicy(softwareModel, npmParallelPolicyDirectory)
        && setCheckClockForE2e(softwareModel, npmParallelBaseTime)
        && QMetaObject::invokeMethod(softwareModel, "installNpmParallelFixtureForE2e",
            Qt::DirectConnection, Q_RETURN_ARG(QVariantList, npmParallelGrantRequests));
    bool npmParallelGrantsSaved = npmParallelFixtureInstalled
        && npmParallelGrantRequests.size() == 3;
    for (const QVariant &value : npmParallelGrantRequests) {
        const QVariantMap grant = value.toMap();
        bool saved = false;
        const bool invoked = npmAuthorizationStore
            && QMetaObject::invokeMethod(npmAuthorizationStore, "grantReadOnlyQuery",
                Qt::DirectConnection, Q_RETURN_ARG(bool, saved),
                Q_ARG(QString, grant.value(QStringLiteral("instanceId")).toString()),
                Q_ARG(QString, grant.value(QStringLiteral("packageId")).toString()),
                Q_ARG(QString, grant.value(QStringLiteral("sourceUri")).toString()),
                Q_ARG(QString, grant.value(QStringLiteral("channel")).toString()),
                Q_ARG(QString, grant.value(QStringLiteral("fingerprint")).toString()));
        npmParallelGrantsSaved = npmParallelGrantsSaved && invoked && saved;
    }
    const bool npmParallelEnabled = npmParallelGrantsSaved
        && setSourceAdapterEnabled(softwareModel, QStringLiteral("npm-global"), true);
    QVariantMap npmParallelDispatch;
    const bool npmParallelDispatchInvoked = npmParallelEnabled
        && QMetaObject::invokeMethod(softwareModel, "runDueNpmParallelCycleForE2e",
            Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, npmParallelDispatch));
    const auto npmParallelProbeStats = [softwareModel] {
        QVariantMap stats;
        QMetaObject::invokeMethod(softwareModel, "npmParallelQueryProbeStatsForE2e",
            Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, stats));
        return stats;
    };
    const auto sumHostCounts = [](const QVariantMap &map) {
        int total = 0;
        for (auto it = map.cbegin(); it != map.cend(); ++it)
            total += it.value().toInt();
        return total;
    };
    const bool bothRegistryRequestsOverlapped = npmParallelDispatchInvoked
        && npmParallelDispatch.value(QStringLiteral("started")).toBool()
        && waitUntil([&] {
            return sumHostCounts(npmParallelProbeStats().value(
                QStringLiteral("requestsByHost")).toMap()) >= 2;
        });
    const QVariantMap overlapStats = npmParallelProbeStats();
    const QVariantMap overlapRequests = overlapStats.value(
        QStringLiteral("requestsByHost")).toMap();
    const QVariantMap overlapActive = overlapStats.value(
        QStringLiteral("activeByHost")).toMap();
    const QVariantMap overlapPerScopeMaximum = overlapStats.value(
        QStringLiteral("maximumActiveByHost")).toMap();
    const bool actualPairWasInFlight = bothRegistryRequestsOverlapped
        && overlapStats.value(QStringLiteral("maximumActiveCount")).toInt() >= 2
        && overlapActive.value(QStringLiteral("registry-one.example.invalid")).toInt() == 1
        && overlapActive.value(QStringLiteral("registry-two.example.invalid")).toInt() == 1
        && overlapRequests.value(QStringLiteral("registry-one.example.invalid")).toInt() == 1
        && overlapRequests.value(QStringLiteral("registry-two.example.invalid")).toInt() == 1
        && overlapPerScopeMaximum.value(QStringLiteral("registry-one.example.invalid")).toInt() == 1
        && overlapPerScopeMaximum.value(QStringLiteral("registry-two.example.invalid")).toInt() == 1;

    bool registryTwoReleased = false;
    const bool registryTwoReleaseInvoked = QMetaObject::invokeMethod(softwareModel,
        "releaseNpmParallelQueryScopeForE2e", Qt::DirectConnection,
        Q_ARG(QString, QStringLiteral("registry-two.example.invalid")));
    const bool reverseCompletionObserved = registryTwoReleaseInvoked
        && waitUntil([&] {
            const QVariantMap stats = npmParallelProbeStats();
            registryTwoReleased = stats.value(QStringLiteral("completedByHost")).toMap()
                .value(QStringLiteral("registry-two.example.invalid")).toInt() == 1;
            return registryTwoReleased
                && stats.value(QStringLiteral("activeByHost")).toMap()
                    .value(QStringLiteral("registry-one.example.invalid")).toInt() == 1;
        });
    bool registryOneReleased = false;
    const bool registryOneReleaseInvoked = QMetaObject::invokeMethod(softwareModel,
        "releaseNpmParallelQueryScopeForE2e", Qt::DirectConnection,
        Q_ARG(QString, QStringLiteral("registry-one.example.invalid")));
    const bool parallelScanFinished = registryOneReleaseInvoked
        && waitUntil([&] {
            const QVariantMap stats = npmParallelProbeStats();
            const QVariantMap completed = stats.value(QStringLiteral("completedByHost")).toMap();
            registryOneReleased = completed.value(
                QStringLiteral("registry-one.example.invalid")).toInt() == 2;
            return !softwareModel->property("scanRunning").toBool()
                && registryOneReleased
                && completed.value(QStringLiteral("registry-two.example.invalid")).toInt() == 1;
        });
    QVariantList parallelResults;
    const bool parallelResultsInvoked = parallelScanFinished
        && QMetaObject::invokeMethod(softwareModel, "npmParallelResultsForE2e",
            Qt::DirectConnection, Q_RETURN_ARG(QVariantList, parallelResults));
    const auto parallelResultFor = [&](const QString &host, const QString &packageId) {
        for (const QVariant &value : parallelResults) {
            const QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("registryUri")).toString().contains(host)
                && row.value(QStringLiteral("packageId")).toString() == packageId)
                return row;
        }
        return QVariantMap{};
    };
    const QVariantMap failedSameScopeInstance = parallelResultFor(
        QStringLiteral("registry-one.example.invalid"), QStringLiteral("same-cli"));
    const QVariantMap successfulSameScopeInstance = parallelResultFor(
        QStringLiteral("registry-one.example.invalid"), QStringLiteral("another-cli"));
    const QVariantMap successfulIndependentInstance = parallelResultFor(
        QStringLiteral("registry-two.example.invalid"), QStringLiteral("same-cli"));
    const QVariantMap finalNpmParallelStats = npmParallelProbeStats();
    const QVariantMap finalParallelRequests = finalNpmParallelStats.value(
        QStringLiteral("requestsByHost")).toMap();
    const QVariantMap finalParallelMaximum = finalNpmParallelStats.value(
        QStringLiteral("maximumActiveByHost")).toMap();
    const bool perInstanceResultsMerged = parallelResultsInvoked
        && parallelResults.size() == 3
        && !failedSameScopeInstance.value(QStringLiteral("instanceId")).toString().isEmpty()
        && failedSameScopeInstance.value(QStringLiteral("checkStatus")).toString()
            == QStringLiteral("unavailable")
        && failedSameScopeInstance.value(QStringLiteral("requestAttempted")).toBool()
        && successfulSameScopeInstance.value(QStringLiteral("checkStatus")).toString()
            == QStringLiteral("candidate")
        && successfulSameScopeInstance.value(QStringLiteral("candidateVersion")).toString()
            == QStringLiteral("2.0.0")
        && successfulIndependentInstance.value(QStringLiteral("checkStatus")).toString()
            == QStringLiteral("candidate")
        && successfulIndependentInstance.value(QStringLiteral("candidateVersion")).toString()
            == QStringLiteral("2.0.0")
        && finalParallelRequests.value(QStringLiteral("registry-one.example.invalid")).toInt() == 2
        && finalParallelRequests.value(QStringLiteral("registry-two.example.invalid")).toInt() == 1
        && finalParallelMaximum.value(QStringLiteral("registry-one.example.invalid")).toInt() == 1
        && finalParallelMaximum.value(QStringLiteral("registry-two.example.invalid")).toInt() == 1
        && !failedSameScopeInstance.value(QStringLiteral("captureId")).toString().isEmpty()
        && failedSameScopeInstance.value(QStringLiteral("captureId")).toString()
            == successfulIndependentInstance.value(QStringLiteral("captureId")).toString();
    if (!assertCondition(npmParallelFixtureInstalled && npmParallelGrantsSaved
            && npmParallelEnabled && actualPairWasInFlight && reverseCompletionObserved
            && perInstanceResultsMerged,
        QStringLiteral("Q2+ did not overlap independently authorized npm Registry scopes, keep same-scope requests serial, or isolate reverse-completion failure results"))) {
        QMetaObject::invokeMethod(softwareModel, "releaseNpmParallelQueriesForE2e",
            Qt::DirectConnection);
        qCritical().noquote() << QStringLiteral(
            "Q2_NPM_PARALLEL fixture=%1 grants=%2 enabled=%3 dispatch=%4 overlap=%5 reverse=%6 finished=%7 results=%8 probe=%9")
            .arg(npmParallelFixtureInstalled).arg(npmParallelGrantsSaved)
            .arg(npmParallelEnabled)
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(npmParallelDispatch)
                .toJson(QJsonDocument::Compact)))
            .arg(actualPairWasInFlight).arg(reverseCompletionObserved)
            .arg(parallelScanFinished)
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(parallelResults)
                .toJson(QJsonDocument::Compact)))
            .arg(QString::fromUtf8(QJsonDocument::fromVariant(finalNpmParallelStats)
                .toJson(QJsonDocument::Compact)));
        return 31;
    }

    const QString weeklyPolicyDirectory = temp.filePath(QStringLiteral("weekly-calendar-policy"));
    const QDate weeklyDate(2033, 5, 18);
    const QDateTime weeklyRuleSaveTime(weeklyDate, QTime(9, 0), QTimeZone::UTC);
    const QDateTime weeklyOccurrence(weeklyDate, QTime(10, 0), QTimeZone::UTC);
    const qint64 weeklySaveEpoch = weeklyRuleSaveTime.toSecsSinceEpoch();
    const qint64 weeklyOccurrenceEpoch = weeklyOccurrence.toSecsSinceEpoch();
    const int weeklyWeekdayIndex = weeklyDate.dayOfWeek() - 1;
    if (!assertCondition(weeklyDate.isValid() && weeklyWeekdayIndex >= 0
            && weeklyWeekdayIndex < 7 && QDir().mkpath(weeklyPolicyDirectory)
            && configureUpdateCheckPolicy(softwareModel, weeklyPolicyDirectory)
            && setCheckClockForE2e(softwareModel, weeklySaveEpoch)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty(),
        QStringLiteral("could not prepare the isolated weekly schedule fixture and clock")))
        return 31;

    window->setProperty("currentPageId", QStringLiteral("settings"));
    QQuickItem *calendarLevel = findItem(window->contentItem(),
        QStringLiteral("checkPolicyCalendarLevel"));
    QQuickItem *calendarCategory = findItem(window->contentItem(),
        QStringLiteral("checkPolicyCalendarCategory"));
    QQuickItem *calendarDay = findItem(window->contentItem(),
        QStringLiteral("checkPolicyCalendarDay") + QString::number(weeklyWeekdayIndex + 1));
    QQuickItem *calendarTime = findItem(window->contentItem(),
        QStringLiteral("checkPolicyCalendarTime"));
    QQuickItem *calendarSave = findItem(window->contentItem(),
        QStringLiteral("checkPolicyCalendarSave"));
    int systemCategoryIndex = -1;
    const QVariantList calendarCategories = modelList(softwareModel,
        "updateCheckPolicyCategories");
    for (int index = 0; index < calendarCategories.size(); ++index) {
        if (calendarCategories.at(index).toMap().value(QStringLiteral("id")).toString()
            == QStringLiteral("system")) {
            systemCategoryIndex = index;
            break;
        }
    }
    if (!assertCondition(calendarLevel && calendarCategory && calendarDay && calendarTime
            && calendarSave && systemCategoryIndex >= 0,
        QStringLiteral("formal Main.qml weekly schedule controls were not available")))
        return 31;
    calendarLevel->setProperty("currentIndex", 1);
    calendarCategory->setProperty("currentIndex", systemCategoryIndex);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    calendarTime->setProperty("text", QStringLiteral("10:00"));
    if (!calendarDay->property("checked").toBool())
        QMetaObject::invokeMethod(calendarDay, "click", Qt::DirectConnection);
    const bool weeklySaveInvoked = QMetaObject::invokeMethod(
        calendarSave, "click", Qt::DirectConnection);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    const QVariantMap weeklySystemRule = policyRow(modelList(softwareModel,
        "updateCheckPolicyCategories"), QStringLiteral("id"), QStringLiteral("system"));
    const QVariantMap weeklyInstanceRule = modelList(softwareModel,
        "updateCheckPolicyItems").value(0).toMap();
    const QJsonObject weeklyPersistedState = updateCheckPolicyState(weeklyPolicyDirectory);
    const QJsonObject weeklyPersistedCategories = weeklyPersistedState
        .value(QStringLiteral("categories")).toObject();
    const QJsonObject weeklyPersistedRule = weeklyPersistedCategories
        .value(QStringLiteral("system")).toObject();
    const bool weeklyRulePersisted = weeklySaveInvoked
        && weeklySystemRule.value(QStringLiteral("effectiveScheduleKind")).toString()
            == QStringLiteral("weekly")
        && weeklySystemRule.value(QStringLiteral("effectiveCalendarWeekdayMask")).toInt()
            == (1 << weeklyWeekdayIndex)
        && weeklySystemRule.value(QStringLiteral("effectiveCalendarMinuteOfDay")).toInt() == 600
        && weeklyInstanceRule.value(QStringLiteral("effectiveScheduleKind")).toString()
            == QStringLiteral("weekly")
        && weeklyInstanceRule.value(QStringLiteral("inheritedFrom")).toString()
            == QStringLiteral("category")
        && weeklyPersistedState.value(QStringLiteral("schema_version")).toInt() == 3
        && weeklyPersistedRule.value(QStringLiteral("schedule_type")).toString()
            == QStringLiteral("weekly")
        && weeklyPersistedRule.value(QStringLiteral("weekday_mask")).toInt()
            == (1 << weeklyWeekdayIndex)
        && weeklyPersistedRule.value(QStringLiteral("minute_of_day")).toInt() == 600;
    if (!assertCondition(weeklyRulePersisted,
        QStringLiteral("the formal weekly editor did not persist its system-category rule and instance inheritance")))
        return 31;

    if (!assertCondition(configureUpdateCheckPolicy(softwareModel, weeklyPolicyDirectory)
            && setCheckClockForE2e(softwareModel, weeklyOccurrenceEpoch - 60)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty()
            && modelList(softwareModel, "updateCheckPolicyItems").front().toMap()
                .value(QStringLiteral("effectiveScheduleKind")).toString()
                == QStringLiteral("weekly"),
        QStringLiteral("weekly calendar settings did not reload through the formal SoftwareModel")))
        return 31;
    const QVariantMap beforeWeeklyDueRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    qint64 nextWeeklyTimerEpoch = 0;
    const bool weeklyTimerDecisionAvailable = QMetaObject::invokeMethod(softwareModel,
        "nextForegroundCheckEpochForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(qint64, nextWeeklyTimerEpoch));
    const int callsBeforeWeeklyDue = updateCheckScheduleStats(softwareModel)
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap beforeWeeklyDueCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(beforeWeeklyDueRow.value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("calendar_not_due")
            && beforeWeeklyDueRow.value(QStringLiteral("nextPlannedAtLocal")).toString()
                .contains(QStringLiteral("10:00:00"))
            && weeklyTimerDecisionAvailable
            && nextWeeklyTimerEpoch == weeklyOccurrenceEpoch
            && !beforeWeeklyDueCycle.value(QStringLiteral("started")).toBool()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeWeeklyDue,
        QStringLiteral("the production foreground timer did not target the next local occurrence, or a weekly query dispatched early")))
        return 31;

    const QString weeklyInstanceId = beforeWeeklyDueRow
        .value(QStringLiteral("instanceId")).toString();
    if (!assertCondition(!weeklyInstanceId.isEmpty()
            && setCheckSourceLimitsForE2e(softwareModel, weeklyInstanceId,
                60, weeklyOccurrenceEpoch - 20, 0, false)
            && setCheckClockForE2e(softwareModel, weeklyOccurrenceEpoch),
        QStringLiteral("could not bind the weekly occurrence to its source cooldown evidence")))
        return 31;
    const QVariantMap cooledWeeklyRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    nextWeeklyTimerEpoch = 0;
    const bool cooledWeeklyTimerAvailable = QMetaObject::invokeMethod(softwareModel,
        "nextForegroundCheckEpochForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(qint64, nextWeeklyTimerEpoch));
    const QVariantMap cooledWeeklyCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(cooledWeeklyRow.value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("source_minimum_interval")
            && cooledWeeklyRow.value(QStringLiteral("calendarPlanStatus")).toString()
                .contains(QStringLiteral("计划时点已到"))
            && cooledWeeklyTimerAvailable
            && nextWeeklyTimerEpoch == weeklyOccurrenceEpoch + 40
            && !cooledWeeklyCycle.value(QStringLiteral("started")).toBool()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeWeeklyDue,
        QStringLiteral("an exact weekly occurrence bypassed its source minimum interval or the foreground timer missed the same-minute release")))
        return 31;

    if (!assertCondition(setCheckClockForE2e(softwareModel, weeklyOccurrenceEpoch + 40),
        QStringLiteral("could not advance the weekly source cooldown using the injected clock")))
        return 31;
    const QVariantMap allowedWeeklyCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(allowedWeeklyCycle.value(QStringLiteral("started")).toBool()
            && waitUntil([softwareModel] {
                return !softwareModel->property("scanRunning").toBool();
            })
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt()
                == callsBeforeWeeklyDue + 1,
        QStringLiteral("the due weekly occurrence did not dispatch exactly once after its source limit ended")))
        return 31;
    const QJsonObject afterWeeklyDispatchState = updateCheckPolicyState(weeklyPolicyDirectory);
    const QJsonObject afterWeeklyDispatchRuntime = afterWeeklyDispatchState
        .value(QStringLiteral("runtime")).toObject();
    bool weeklyOccurrencePersisted = false;
    for (auto iterator = afterWeeklyDispatchRuntime.begin();
         iterator != afterWeeklyDispatchRuntime.end(); ++iterator) {
        const QJsonObject runtime = iterator.value().toObject();
        if (runtime.value(QStringLiteral("last_calendar_occurrence_epoch_seconds")).toString()
            == QString::number(weeklyOccurrenceEpoch)) {
            weeklyOccurrencePersisted = true;
            break;
        }
    }
    if (!assertCondition(weeklyOccurrencePersisted,
        QStringLiteral("the exact dispatched weekly occurrence was not persisted before restart")))
        return 31;

    if (!assertCondition(configureUpdateCheckPolicy(softwareModel, weeklyPolicyDirectory)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty()
            && setCheckClockForE2e(softwareModel, weeklyOccurrenceEpoch - 60),
        QStringLiteral("could not reload the persisted occurrence to verify clock rollback handling")))
        return 31;
    const int callsBeforeWeeklyRollback = updateCheckScheduleStats(softwareModel)
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap weeklyRollbackCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(!weeklyRollbackCycle.value(QStringLiteral("started")).toBool()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeWeeklyRollback,
        QStringLiteral("clock rollback after reload repeated a consumed weekly occurrence")))
        return 31;
    if (!assertCondition(setCheckClockForE2e(softwareModel, weeklyOccurrenceEpoch + 50),
        QStringLiteral("could not return to the already consumed weekly minute")))
        return 31;
    const QVariantMap repeatedWeeklyCycle = runDueCheckCycle(softwareModel);
    const QVariantMap finalWeeklyRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    if (!assertCondition(finalWeeklyRow.value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("calendar_occurrence_consumed")
            && !repeatedWeeklyCycle.value(QStringLiteral("started")).toBool()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeWeeklyRollback
            && softwareModel->property("updateExecutionCallCount").toInt() == 0
            && authorizationCallCount(storageFailureBrokerDirectory)
                == authorizationCallsBeforeSourcePage,
        QStringLiteral("a repeated or restored weekly poll re-dispatched the same occurrence or crossed the transaction boundary")))
        return 31;

    QVariantMap weeklyRetryFailure;
    if (!QMetaObject::invokeMethod(softwareModel, "reconcileCheckOutcomeForE2e",
            Qt::DirectConnection, Q_RETURN_ARG(QVariantMap, weeklyRetryFailure),
            Q_ARG(QString, QStringLiteral("retryable-failure")))
        || !assertCondition(weeklyRetryFailure.value(QStringLiteral("retryPending")).toBool()
            && weeklyRetryFailure.value(QStringLiteral("readOnlyAttemptsUsed")).toInt() == 1,
            QStringLiteral("the weekly retry timer fixture did not preserve its initial read-only attempt")))
        return 31;
    qint64 nextWeeklyRetryTimerEpoch = 0;
    const bool weeklyRetryTimerAvailable = QMetaObject::invokeMethod(softwareModel,
        "nextForegroundCheckEpochForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(qint64, nextWeeklyRetryTimerEpoch));
    if (!assertCondition(weeklyRetryTimerAvailable
            && nextWeeklyRetryTimerEpoch == weeklyRetryFailure
                .value(QStringLiteral("retryAtEpochSeconds")).toString().toLongLong()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeWeeklyRollback,
        QStringLiteral("a pending D-057 read-only retry was delayed to the next weekly occurrence or dispatched early")))
        return 31;

    const QTimeZone newYork(QByteArrayLiteral("America/New_York"));
    const auto inspectWeeklyOccurrence = [softwareModel](const QString &zoneId,
                                                           const QString &date,
                                                           const QString &time,
                                                           qint64 nowEpoch) {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "weeklyOccurrenceForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, zoneId),
            Q_ARG(QString, date), Q_ARG(QString, time), Q_ARG(qint64, nowEpoch));
        return invoked ? result : QVariantMap{};
    };
    const QDate springForwardDate(2026, 3, 8);
    const QDate fallBackDate(2026, 11, 1);
    const QDate ordinarySundayDate(2026, 11, 8);
    if (!assertCondition(newYork.isValid() && springForwardDate.dayOfWeek() == 7
            && fallBackDate.dayOfWeek() == 7 && ordinarySundayDate.dayOfWeek() == 7,
        QStringLiteral("the isolated DST fixture timezone or Sunday dates are unavailable")))
        return 31;
    const QVariantMap missingDstTime = inspectWeeklyOccurrence(
        QStringLiteral("America/New_York"), QStringLiteral("2026-03-08"),
        QStringLiteral("02:30"), QDateTime(springForwardDate, QTime(0, 0), newYork)
            .toSecsSinceEpoch());
    const QVariantMap repeatedDstTime = inspectWeeklyOccurrence(
        QStringLiteral("America/New_York"), QStringLiteral("2026-11-01"),
        QStringLiteral("01:30"), QDateTime(fallBackDate, QTime(0, 0), newYork)
            .toSecsSinceEpoch());
    const QVariantMap uniqueDstDayTime = inspectWeeklyOccurrence(
        QStringLiteral("America/New_York"), QStringLiteral("2026-11-08"),
        QStringLiteral("01:30"), QDateTime(ordinarySundayDate, QTime(0, 0), newYork)
            .toSecsSinceEpoch());
    if (!assertCondition(missingDstTime.value(QStringLiteral("valid")).toBool()
            && !missingDstTime.value(QStringLiteral("known")).toBool()
            && missingDstTime.value(QStringLiteral("ambiguousOrMissing")).toBool()
            && repeatedDstTime.value(QStringLiteral("valid")).toBool()
            && !repeatedDstTime.value(QStringLiteral("known")).toBool()
            && repeatedDstTime.value(QStringLiteral("ambiguousOrMissing")).toBool()
            && uniqueDstDayTime.value(QStringLiteral("valid")).toBool()
            && uniqueDstDayTime.value(QStringLiteral("known")).toBool()
            && !uniqueDstDayTime.value(QStringLiteral("ambiguousOrMissing")).toBool(),
        QStringLiteral("missing/repeated DST wall times were not blocked while an ordinary local time resolved uniquely")))
        return 31;

    const QString recoveryPolicyDirectory = temp.filePath(
        QStringLiteral("weekly-calendar-recovery-policy"));
    if (!assertCondition(QDir().mkpath(recoveryPolicyDirectory)
            && configureUpdateCheckPolicy(softwareModel, recoveryPolicyDirectory)
            && setCheckClockForE2e(softwareModel, weeklySaveEpoch)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty(),
        QStringLiteral("could not prepare an isolated missed-week recovery fixture")))
        return 31;
    bool recoveryRuleSaved = false;
    const QString recoveryTime = QStringLiteral("10:00");
    if (!QMetaObject::invokeMethod(softwareModel, "setWeeklyCheckPolicyRule",
            Qt::DirectConnection, Q_RETURN_ARG(bool, recoveryRuleSaved),
            Q_ARG(QString, QStringLiteral("category")),
            Q_ARG(QString, QStringLiteral("system")),
            Q_ARG(int, 1 << weeklyWeekdayIndex), Q_ARG(QString, recoveryTime))
        || !assertCondition(recoveryRuleSaved,
            QStringLiteral("the formal model rejected the recovery weekly rule")))
        return 31;
    const QDate recoveryDate = weeklyDate.addDays(14);
    const QDateTime recoveryLocal(recoveryDate, QTime(15, 2), newYork);
    const QDateTime recoveryOccurrence(recoveryDate, QTime(10, 0), newYork);
    const qint64 recoveryEpoch = recoveryLocal.toSecsSinceEpoch();
    const qint64 recoveryOccurrenceEpoch = recoveryOccurrence.toSecsSinceEpoch();
    if (!assertCondition(newYork.isValid() && recoveryLocal.isValid()
            && recoveryOccurrence.isValid()
            && QMetaObject::invokeMethod(softwareModel, "setCalendarTimeZoneForE2e",
                Qt::DirectConnection, Q_RETURN_ARG(bool, recoveryRuleSaved),
                Q_ARG(QString, QStringLiteral("America/New_York")))
            && recoveryRuleSaved,
        QStringLiteral("could not change the isolated calendar timezone after saving the rule")))
        return 31;
    if (!assertCondition(setCheckClockForE2e(softwareModel, recoveryEpoch),
        QStringLiteral("could not advance the isolated clock past multiple missed weekly occurrences")))
        return 31;
    const QVariantMap recoveryRow = modelList(softwareModel,
        "updateCheckPolicyItems").front().toMap();
    const int callsBeforeRecovery = updateCheckScheduleStats(softwareModel)
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap recoveryCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(recoveryRow.value(QStringLiteral("calendarPlanStatus")).toString()
                .contains(QStringLiteral("恢复后合并一次逾期计划检查"))
            && recoveryCycle.value(QStringLiteral("started")).toBool()
            && waitUntil([softwareModel] {
                return !softwareModel->property("scanRunning").toBool();
            })
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsBeforeRecovery + 1,
        QStringLiteral("missed weekly occurrences did not merge into exactly one foreground recovery check")))
        return 31;
    const QJsonObject recoveredPolicyState = updateCheckPolicyState(recoveryPolicyDirectory);
    const QJsonObject recoveredRuntime = recoveredPolicyState
        .value(QStringLiteral("runtime")).toObject();
    bool recoveryOccurrencePersisted = false;
    for (auto iterator = recoveredRuntime.begin(); iterator != recoveredRuntime.end(); ++iterator) {
        if (iterator.value().toObject()
                .value(QStringLiteral("last_calendar_occurrence_epoch_seconds")).toString()
            == QString::number(recoveryOccurrenceEpoch)) {
            recoveryOccurrencePersisted = true;
            break;
        }
    }
    if (!assertCondition(recoveryOccurrencePersisted,
        QStringLiteral("the consolidated recovery occurrence was not persisted for de-duplication")))
        return 31;
    if (!assertCondition(configureUpdateCheckPolicy(softwareModel, recoveryPolicyDirectory)
            && setCheckClockForE2e(softwareModel, recoveryEpoch)
            && !installFixture(softwareModel, QStringLiteral("ready")).isEmpty(),
        QStringLiteral("could not reload the recovery occurrence state")))
        return 31;
    const int callsAfterRecovery = updateCheckScheduleStats(softwareModel)
        .value(QStringLiteral("fakeScannerCalls")).toInt();
    const QVariantMap repeatedRecoveryCycle = runDueCheckCycle(softwareModel);
    if (!assertCondition(!repeatedRecoveryCycle.value(QStringLiteral("started")).toBool()
            && updateCheckScheduleStats(softwareModel)
                .value(QStringLiteral("fakeScannerCalls")).toInt() == callsAfterRecovery
            && modelList(softwareModel, "updateCheckPolicyItems").front().toMap()
                .value(QStringLiteral("decisionCode")).toString()
                == QStringLiteral("calendar_occurrence_consumed"),
        QStringLiteral("reopening the policy store repeated the consolidated missed-week query")))
        return 31;

    const QVariantMap adapterDisabledTransactionFixture = installFixture(
        softwareModel, QStringLiteral("ready"));
    const int brokerAuthorizationsBeforeAdapterDisable = authorizationCallCount(
        storageFailureBrokerDirectory);
    bool disabledPreflightInvoked = false;
    if (!assertCondition(!adapterDisabledTransactionFixture.isEmpty()
            && setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), false)
            && QMetaObject::invokeMethod(softwareModel, "runPacmanPreflight",
                Qt::DirectConnection, Q_RETURN_ARG(bool, disabledPreflightInvoked),
                Q_ARG(QString, adapterDisabledTransactionFixture.value(
                    QStringLiteral("runId")).toString()))
            && disabledPreflightInvoked
            && modelMap(softwareModel, "pacmanPreflight")
                .value(QStringLiteral("state")).toString()
                == QStringLiteral("adapter_disabled"),
        QStringLiteral("a disabled pacman adapter skipped into a ready preflight instead of blocking the new transaction")))
        return 31;
    const QVariantMap disabledTransactionDecision = decide(
        softwareModel, adapterDisabledTransactionFixture, QStringLiteral("confirm"));
    if (!assertCondition(disabledTransactionDecision.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && !disabledTransactionDecision.value(QStringLiteral("executionAuthorizationGranted")).toBool()
            && disabledTransactionDecision.value(QStringLiteral("detail")).toString()
                .contains(QStringLiteral("未请求 Broker 授权"))
            && authorizationCallCount(storageFailureBrokerDirectory)
                == brokerAuthorizationsBeforeAdapterDisable
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("an old preflight or confirmation bypassed the disabled pacman adapter gate")))
        return 31;
    if (!assertCondition(setSourceAdapterEnabled(softwareModel, QStringLiteral("pacman"), true)
            && reloadSourceAdapterEnablementSettings(softwareModel)
            && sourceAdapterEnabled(softwareModel, QStringLiteral("pacman"))
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("re-enabling pacman did not remain a settings-only operation")))
        return 31;

    const auto installFlatpakPlanFixture = [softwareModel](const QString &scenario) {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "installFlatpakUpdatePlanFixtureForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, scenario));
        return invoked ? result : QVariantMap{};
    };
    const auto generateFlatpakPlan = [softwareModel] {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "generateFlatpakUpdatePlanForSelectedInstance", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result));
        return invoked ? result : QVariantMap{};
    };
    const auto currentFlatpakPlan = [softwareModel] {
        return softwareModel->property("flatpakUpdatePlan").toMap();
    };
    window->requestActivate();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    const bool softwareListNavClicked = clickNamed(
        window, QStringLiteral("navItem_software-list"));
    const bool softwareListPageOpened = softwareListNavClicked && waitUntil([window] {
        return window->property("currentPageId").toString()
            == QStringLiteral("software-list");
    });
    if (!assertCondition(softwareListPageOpened,
        QStringLiteral("formal software-list navigation did not activate for the Flatpak plan scenario; click=%1 page=%2")
            .arg(softwareListNavClicked)
            .arg(window->property("currentPageId").toString())))
        return 32;
    QQuickItem *localInventoryTab = findItem(window->contentItem(), QStringLiteral("softwareInventoryTab"));
    if (!assertCondition(localInventoryTab && localInventoryTab->isVisible()
            && localInventoryTab->isEnabled(),
        QStringLiteral("the software inventory tab is unavailable before plan tests")))
        return 32;
    QSignalSpy localInventoryTabClicks(localInventoryTab, SIGNAL(clicked()));
    localInventoryTab->forceActiveFocus();
    if (!assertCondition(waitUntil([&] { return localInventoryTab->hasActiveFocus(); }),
        QStringLiteral("the local inventory tab did not accept keyboard focus")))
        return 32;
    QTest::keyClick(window, Qt::Key_Space);
    if (!assertCondition(waitUntil([&] {
                return localInventoryTabClicks.count() == 1
                    && window->property("softwareListView").toString() == QStringLiteral("inventory");
            }) && !projectReportResultDialog->property("visible").toBool(),
        QStringLiteral("plan tests remained behind the project audit page or its result dialog")))
        return 32;
    qInfo() << "[PLAN_TEST_INVENTORY_TAB] actual_keyboard_click=1 view=inventory";
    bool flatpakFilterApplied = false;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel, "setFilterMode",
            Qt::DirectConnection, Q_ARG(int, 5))
            && modelMap(softwareModel, "flatpakUpdatePlan").value(
                QStringLiteral("executionAvailable")).toBool() == false,
        QStringLiteral("the Flatpak filter or read-only plan model could not be selected")))
        return 32;
    flatpakFilterApplied = true;
    const QVariantMap flatpakFixture = installFlatpakPlanFixture(QStringLiteral("valid"));
    const QString flatpakRunBeforePlan = softwareModel->property("completedRunId").toString();
    const QString flatpakCaptureBeforePlan = flatpakFixture.value(
        QStringLiteral("captureId")).toString();
    const int flatpakNotifyCallsBeforePlan = notificationService.service().callCount();
    const int flatpakAuthorizationCallsBeforePlan = authorizationCallCount(
        storageFailureBrokerDirectory);
    const QVariantMap flatpakExecutionBeforePlan = modelMap(
        softwareModel, "pacmanUpdateExecution");
    if (!assertCondition(flatpakFilterApplied && !flatpakFixture.isEmpty()
            && flatpakRunBeforePlan == flatpakFixture.value(QStringLiteral("runId")).toString()
            && !softwareModel->property("scanRunning").toBool()
            && softwareModel->property("flatpakInstanceCount").toInt() == 3
            && softwareModel->property("recordCount").toInt() == 3,
        QStringLiteral("the isolated Flatpak snapshot did not contain three exact installation instances")))
        return 32;
    if (!assertCondition(waitUntil([window] {
                QQuickItem *row = findItem(window->contentItem(), QStringLiteral("inventoryPageRow_0"));
                return row && row->isVisible() && row->width() > 0 && row->height() > 0;
            }), QStringLiteral("the actual routed inventory row did not finish layout")))
        return 32;
    QSignalSpy inventoryRowPaint(window, &QQuickWindow::frameSwapped);
    window->update();
    if (!assertCondition(waitUntil([&] { return inventoryRowPaint.count() > 0; })
            && clickNamed(window, QStringLiteral("inventoryPageRow_0"))
            && waitUntil([window] {
                return window->property("currentPageId").toString() == QStringLiteral("workbench")
                    && window->property("detailPanelOpen").toBool();
            }), QStringLiteral("the actual inventory row did not open its homepage detail")))
        return 32;
    qInfo() << "[PLAN_TEST_INVENTORY_ROW] real_click=1 page=workbench detail_open=true";
    const auto selectFlatpakInstanceIndex = [window](int index) {
        if (index < 0 || index >= window->property("selectedInstances").toList().size())
            return false;
        window->setProperty("selectedInstanceIndex", index);
        return QMetaObject::invokeMethod(window, "syncFlatpakPlanSelection",
                                         Qt::DirectConnection);
    };
    const auto selectFlatpakInstanceId = [window, selectFlatpakInstanceIndex](
            const QString &instanceId) {
        const QVariantList instances = window->property("selectedInstances").toList();
        for (int index = 0; index < instances.size(); ++index) {
            if (instances.at(index).toMap().value(QStringLiteral("instanceId")).toString()
                == instanceId)
                return selectFlatpakInstanceIndex(index);
        }
        return false;
    };
    if (!assertCondition(selectFlatpakInstanceId(flatpakFixture.value(
                QStringLiteral("userStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3),
        QStringLiteral("formal detail state could not select the Flatpak instance and plan tab")))
        return 32;
    const bool flatpakPlanButtonReady = waitUntil([window] {
        QQuickItem *button = qobject_cast<QQuickItem *>(findObject(
            window, QStringLiteral("generateFlatpakUpdatePlanButton")));
        return button && button->isVisible() && button->isEnabled();
    });
    if (!assertCondition(flatpakPlanButtonReady && activateButtonNamed(window,
            QStringLiteral("generateFlatpakUpdatePlanButton")),
        QStringLiteral("formal Flatpak plan button was not visible and enabled after selection; page=%1 tab=%2 instance=%3 manager=%4 scanning=%5")
            .arg(window->property("currentPageId").toString())
            .arg(window->property("detailTabIndex").toInt())
            .arg(window->property("selectedInstanceIndex").toInt())
            .arg(window->property("selectedRecord").toMap()
                .value(QStringLiteral("identityManager")).toString())
            .arg(softwareModel->property("scanRunning").toBool())))
        return 32;
    const QVariantMap userPlan = currentFlatpakPlan();
    QObject *flatpakPlanStateText = findObject(window,
        QStringLiteral("flatpakUpdatePlanState"));
    QObject *flatpakPlanTargetText = findObject(window,
        QStringLiteral("flatpakUpdatePlanTarget"));
    QObject *flatpakPlanImpactText = findObject(window,
        QStringLiteral("flatpakUpdatePlanImpact"));
    QObject *flatpakPlanImpactSourcesText = findObject(window,
        QStringLiteral("flatpakUpdatePlanImpactSources"));
    if (!assertCondition(userPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && userPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_freshness_unknown")
            && userPlan.value(QStringLiteral("runId")).toString() == flatpakRunBeforePlan
            && userPlan.value(QStringLiteral("captureId")).toString() == flatpakCaptureBeforePlan
            && userPlan.value(QStringLiteral("instanceId")).toString()
                == flatpakFixture.value(QStringLiteral("userStableInstanceId")).toString()
            && userPlan.value(QStringLiteral("scope")).toString() == QStringLiteral("user")
            && userPlan.value(QStringLiteral("appId")).toString()
                == QStringLiteral("org.example.Editor")
            && userPlan.value(QStringLiteral("ref")).toString()
                == QStringLiteral("app/org.example.Editor/x86_64/stable")
            && userPlan.value(QStringLiteral("remote")).toString() == QStringLiteral("flathub")
            && userPlan.value(QStringLiteral("currentVersion")).toString()
                == QStringLiteral("1.0.0")
            && userPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("2.0.0")
            && userPlan.value(QStringLiteral("currentCommit")).toString()
                == QString(64, QLatin1Char('a'))
            && userPlan.value(QStringLiteral("targetCommit")).toString()
                == QString(64, QLatin1Char('b'))
            && userPlan.value(QStringLiteral("executionAvailable")).toBool()
            && userPlan.value(QStringLiteral("executionBlockedReason")).toString().isEmpty()
            && userPlan.value(QStringLiteral("executionCommandLabel")).toString()
                == QStringLiteral("flatpak update --user --noninteractive --app --arch=x86_64 --commit=bbbbbbbb org.example.Editor//stable")
            && userPlan.value(QStringLiteral("downloadSizeState")).toString()
                == QStringLiteral("candidate_ref_observed")
            && userPlan.value(QStringLiteral("downloadSize")).toString()
                .contains(QStringLiteral("38.7 MB"))
            && userPlan.value(QStringLiteral("downloadSizeSource")).toString()
                == QStringLiteral("flatpak remote-ls --columns=download-size")
            && userPlan.value(QStringLiteral("currentRuntimeRef")).toString()
                == QStringLiteral("org.freedesktop.Platform/x86_64/23.08")
            && userPlan.value(QStringLiteral("targetRuntimeRef")).toString()
                == QStringLiteral("org.freedesktop.Platform/x86_64/24.08")
            && userPlan.value(QStringLiteral("runtimeAssociationState")).toString()
                == QStringLiteral("declared_association_differs")
            && userPlan.value(QStringLiteral("runtimeImpactState")).toString()
                == QStringLiteral("unknown")
            && userPlan.value(QStringLiteral("permissionImpactState")).toString()
                == QStringLiteral("package_metadata_declaration_compared")
            && userPlan.value(QStringLiteral("permissionImpact")).toString()
                .contains(QStringLiteral("Context 新增 1 项、移除 1 项"))
            && userPlan.value(QStringLiteral("permissionImpactSource")).toString()
                == QStringLiteral("flatpak info --show-metadata + flatpak remote-info --show-metadata --commit=<candidate>")
            && userPlan.value(QStringLiteral("permissionImpact")).toString()
                .contains(QStringLiteral("本机 override、运行时策略与最终生效权限仍未知"))
            && userPlan.value(QStringLiteral("affectedItemsState")).toString()
                == QStringLiteral("unknown")
            && flatpakPlanStateText
            && flatpakPlanStateText->property("text").toString()
                == userPlan.value(QStringLiteral("stateLabel")).toString()
            && flatpakPlanTargetText
            && flatpakPlanTargetText->property("text").toString()
                .contains(QString(64, QLatin1Char('b')))
            && flatpakPlanImpactText
            && flatpakPlanImpactText->property("text").toString()
                .contains(QStringLiteral("38.7 MB"))
            && flatpakPlanImpactText->property("text").toString()
                .contains(QStringLiteral("Context 新增 1 项、移除 1 项"))
            && flatpakPlanImpactText->property("text").toString()
                .contains(QStringLiteral("完整事务下载总量"))
            && flatpakPlanImpactSourcesText
            && flatpakPlanImpactSourcesText->property("text").toString()
                .contains(QStringLiteral("flatpak remote-ls --columns=download-size"))
            && flatpakPlanImpactSourcesText->property("text").toString()
                .contains(QStringLiteral("flatpak remote-ls --columns=runtime"))
            && flatpakPlanImpactSourcesText->property("text").toString()
                .contains(QStringLiteral("flatpak info --show-metadata + flatpak remote-info --show-metadata --commit=<candidate>"))
            && softwareModel->property("completedRunId").toString() == flatpakRunBeforePlan
            && softwareModel->property("scanRunning").toBool() == false
            && notificationService.service().callCount() == flatpakNotifyCallsBeforePlan
            && authorizationCallCount(storageFailureBrokerDirectory)
                == flatpakAuthorizationCallsBeforePlan
            && modelMap(softwareModel, "pacmanUpdateExecution") == flatpakExecutionBeforePlan,
        QStringLiteral("the formal Flatpak plan lost instance/candidate identity, overstated effects, or crossed a query/authorization/write boundary")))
        return 32;

    const QString targetFlatpakInstanceId = flatpakFixture.value(
        QStringLiteral("userStableInstanceId")).toString();
    if (!assertCondition(configureFlatpakCandidateQueryFixture(
                softwareModel, QStringLiteral("candidate"))
            && activateButtonNamed(window, QStringLiteral("checkFlatpakCandidatesButton")),
        QStringLiteral("the formal page did not dispatch a selected-instance Flatpak candidate check")))
        return 32;
    const bool candidateCheckFinished = waitUntil([&] {
        const QVariantMap plan = currentFlatpakPlan();
        return !softwareModel->property("scanRunning").toBool()
            && plan.value(QStringLiteral("runId")).toString()
                != flatpakRunBeforePlan
            && softwareModel->property("flatpakCandidateCheckStatus").toString()
                .contains(QStringLiteral("本次精确实例查询完成"));
    });
    const QVariantMap checkedFlatpakPlan = currentFlatpakPlan();
    const QVariantMap flatpakQueryStats = flatpakCandidateQueryStats(softwareModel);
    QObject *flatpakCandidateStatusText = findObject(window,
        QStringLiteral("flatpakCandidateCheckStatus"));
    const QString candidateCheckDiagnostic = QStringLiteral(
        "selected Flatpak candidate query mismatch; finished=%1 state=%2 reason=%3 target=%4 run=%5 stats=%6 status=%7")
        .arg(candidateCheckFinished ? QStringLiteral("true") : QStringLiteral("false"))
        .arg(checkedFlatpakPlan.value(QStringLiteral("state")).toString())
        .arg(checkedFlatpakPlan.value(QStringLiteral("reasonCode")).toString())
        .arg(checkedFlatpakPlan.value(QStringLiteral("targetCommit")).toString())
        .arg(checkedFlatpakPlan.value(QStringLiteral("runId")).toString())
        .arg(QString::fromUtf8(QJsonDocument(
            QJsonObject::fromVariantMap(flatpakQueryStats)).toJson(QJsonDocument::Compact)))
        .arg(flatpakCandidateStatusText
            ? flatpakCandidateStatusText->property("text").toString()
            : QStringLiteral("<missing>"));
    if (!assertCondition(candidateCheckFinished
            && checkedFlatpakPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && checkedFlatpakPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_freshness_unknown")
            && checkedFlatpakPlan.value(QStringLiteral("instanceId")).toString()
                == targetFlatpakInstanceId
            && checkedFlatpakPlan.value(QStringLiteral("remote")).toString()
                == QStringLiteral("flathub")
            && checkedFlatpakPlan.value(QStringLiteral("ref")).toString()
                == QStringLiteral("app/org.example.Editor/x86_64/stable")
            && checkedFlatpakPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("2.1.0")
            && checkedFlatpakPlan.value(QStringLiteral("targetCommit")).toString()
                == QString(64, QLatin1Char('f'))
            && checkedFlatpakPlan.value(QStringLiteral("executionAvailable")).toBool()
            && checkedFlatpakPlan.value(QStringLiteral("executionBlockedReason")).toString().isEmpty()
            && checkedFlatpakPlan.value(QStringLiteral("executionCommandLabel")).toString()
                == QStringLiteral("flatpak update --user --noninteractive --app --arch=x86_64 --commit=ffffffff org.example.Editor//stable")
            && checkedFlatpakPlan.value(QStringLiteral("checkedAtUtc")).toString().size() > 10
            && checkedFlatpakPlan.value(QStringLiteral("candidateFreshness")).toString()
                == QStringLiteral("unknown")
            && checkedFlatpakPlan.value(QStringLiteral("freshnessEvidenceBoundary")).toString()
                .contains(QStringLiteral("summary 发布时间"))
            && checkedFlatpakPlan.value(QStringLiteral("downloadSizeState")).toString()
                == QStringLiteral("candidate_ref_observed")
            && checkedFlatpakPlan.value(QStringLiteral("downloadSizeSource")).toString()
                == QStringLiteral("flatpak remote-ls --columns=download-size")
            && checkedFlatpakPlan.value(QStringLiteral("runtimeAssociationSource")).toString()
                == QStringLiteral("flatpak remote-ls --columns=runtime")
            && checkedFlatpakPlan.value(QStringLiteral("runtimeImpactState")).toString()
                == QStringLiteral("unknown")
            && checkedFlatpakPlan.value(QStringLiteral("permissionImpactState")).toString()
                == QStringLiteral("package_metadata_declaration_compared")
            && checkedFlatpakPlan.value(QStringLiteral("permissionImpactSource")).toString()
                == QStringLiteral("flatpak info --show-metadata + flatpak remote-info --show-metadata --commit=<candidate>")
            && checkedFlatpakPlan.value(QStringLiteral("permissionImpact")).toString()
                .contains(QStringLiteral("Context 新增 1 项、移除 1 项"))
            && checkedFlatpakPlan.value(QStringLiteral("runId")).toString()
                == softwareModel->property("completedRunId").toString()
            && checkedFlatpakPlan.value(QStringLiteral("runId")).toString()
                == flatpakQueryStats.value(QStringLiteral("requestId")).toString()
            && flatpakQueryStats.value(QStringLiteral("baseRunId")).toString()
                == flatpakRunBeforePlan
            && flatpakQueryStats.value(QStringLiteral("baseCaptureId")).toString()
                == flatpakCaptureBeforePlan
            && flatpakQueryStats.value(QStringLiteral("candidateQueryCalls")).toInt() == 1
            && flatpakQueryStats.value(QStringLiteral("requestedManagers")).toStringList()
                == QStringList{QStringLiteral("flatpak")}
            && flatpakQueryStats.value(QStringLiteral("requestedInstanceIds")).toStringList()
                == QStringList{targetFlatpakInstanceId}
            && flatpakCandidateStatusText
            && flatpakCandidateStatusText->property("text").toString()
                .contains(QStringLiteral("上游时效未知"))
            && flatpakPlanImpactText->property("text").toString()
                .contains(QStringLiteral("Context 新增 1 项、移除 1 项"))
            && flatpakPlanImpactText->property("text").toString()
                .contains(QStringLiteral("最终生效权限仍未知"))
            && flatpakPlanImpactSourcesText
            && flatpakPlanImpactSourcesText->property("text").toString()
                .contains(QStringLiteral("flatpak info --show-metadata + flatpak remote-info --show-metadata --commit=<candidate>"))
            && authorizationCallCount(storageFailureBrokerDirectory)
                == flatpakAuthorizationCallsBeforePlan
            && modelMap(softwareModel, "pacmanUpdateExecution") == flatpakExecutionBeforePlan,
        candidateCheckDiagnostic))
        return 32;
    const int flatpakNotifyCallsAfterCandidateQuery = notificationService.service().callCount();

    const qint64 flatpakCooldownNow = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
    if (!assertCondition(setCheckClockForE2e(softwareModel, flatpakCooldownNow)
            && setCheckSourceLimitsForE2e(softwareModel, targetFlatpakInstanceId,
                0, flatpakCooldownNow, flatpakCooldownNow + 3600, false)
            && configureFlatpakCandidateQueryFixture(softwareModel,
                QStringLiteral("candidate"))
            && activateButtonNamed(window, QStringLiteral("checkFlatpakCandidatesButton")),
        QStringLiteral("could not prepare a source-cooldown-gated Flatpak check through the formal page")))
        return 32;
    const QVariantMap cooldownStats = flatpakCandidateQueryStats(softwareModel);
    const QVariantMap cooldownPlan = currentFlatpakPlan();
    if (!assertCondition(!softwareModel->property("scanRunning").toBool()
            && softwareModel->property("completedRunId").toString()
                == checkedFlatpakPlan.value(QStringLiteral("runId")).toString()
            && cooldownStats.value(QStringLiteral("candidateQueryCalls")).toInt() == 0
            && softwareModel->property("flatpakCandidateCheckStatus").toString()
                .contains(QStringLiteral("来源限制"))
            && cooldownPlan.value(QStringLiteral("checkedAtUtc")).toString()
                == checkedFlatpakPlan.value(QStringLiteral("checkedAtUtc")).toString(),
        QStringLiteral("manual Flatpak candidate query bypassed the shared source cooldown or relabeled old evidence")))
        return 32;

    if (!assertCondition(setCheckSourceLimitsForE2e(softwareModel, targetFlatpakInstanceId,
                0, -1, 0, false)
            && configureFlatpakCandidateQueryFixture(softwareModel,
                QStringLiteral("unavailable"))
            && activateButtonNamed(window, QStringLiteral("checkFlatpakCandidatesButton")),
        QStringLiteral("the failed Flatpak query could not be dispatched after cooldown release")))
        return 32;
    const bool failedCandidateQueryFinished = waitUntil([&] {
        return !softwareModel->property("scanRunning").toBool()
            && currentFlatpakPlan().value(QStringLiteral("runId")).toString()
                != checkedFlatpakPlan.value(QStringLiteral("runId")).toString()
            && softwareModel->property("flatpakCandidateCheckStatus").toString()
                .contains(QStringLiteral("失败或来源不可用"));
    });
    const QVariantMap failedFlatpakPlan = currentFlatpakPlan();
    const QVariantMap failedFlatpakQueryStats = flatpakCandidateQueryStats(softwareModel);
    if (!assertCondition(failedCandidateQueryFinished
            && failedFlatpakQueryStats.value(QStringLiteral("candidateQueryCalls")).toInt() == 1
            && failedFlatpakQueryStats.value(QStringLiteral("requestedManagers")).toStringList()
                == QStringList{QStringLiteral("flatpak")}
            && failedFlatpakQueryStats.value(QStringLiteral("requestedInstanceIds")).toStringList()
                == QStringList{targetFlatpakInstanceId}
            && failedFlatpakPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_unavailable")
            && failedFlatpakPlan.value(QStringLiteral("targetCommit")).toString()
                == QStringLiteral("未知"),
        QStringLiteral("a failed Flatpak candidate query reused the prior candidate or lost its failure state")))
        return 32;

    if (!assertCondition(window->setProperty("detailTabIndex", 1)
            && selectFlatpakInstanceId(flatpakFixture.value(
                QStringLiteral("systemStableInstanceId")).toString())
            && currentFlatpakPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("not_generated")
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window,
                QStringLiteral("generateFlatpakUpdatePlanButton")),
        QStringLiteral("switching the selected Flatpak instance did not invalidate the prior plan")))
        return 32;
    const QVariantMap systemPlan = currentFlatpakPlan();
    if (!assertCondition(systemPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && systemPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("unsupported_installation_scope")
            && systemPlan.value(QStringLiteral("instanceId")).toString()
                == flatpakFixture.value(QStringLiteral("systemStableInstanceId")).toString()
            && systemPlan.value(QStringLiteral("scope")).toString() == QStringLiteral("system")
            && !systemPlan.value(QStringLiteral("executionAvailable")).toBool()
            && !systemPlan.value(QStringLiteral("executionBlockedReason")).toString().isEmpty(),
        QStringLiteral("same-name user/system Flatpak installations were merged or the unsupported scope was not blocked")))
        return 32;

    if (!assertCondition(window->setProperty("detailTabIndex", 1)
            && selectFlatpakInstanceId(flatpakFixture.value(
                QStringLiteral("userBetaInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window,
                QStringLiteral("generateFlatpakUpdatePlanButton")),
        QStringLiteral("the formal plan entry could not select the other Flatpak branch")))
        return 32;
    const QVariantMap betaPlan = currentFlatpakPlan();
    if (!assertCondition(betaPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && betaPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_unknown")
            && betaPlan.value(QStringLiteral("instanceId")).toString()
                == flatpakFixture.value(QStringLiteral("userBetaInstanceId")).toString()
            && betaPlan.value(QStringLiteral("branch")).toString() == QStringLiteral("beta")
            && betaPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("未知")
            && betaPlan.value(QStringLiteral("targetCommit")).toString()
                == QStringLiteral("未知"),
        QStringLiteral("the beta branch reused the stable candidate or overstated an unqueried branch as candidate-absent: %1")
            .arg(QString::fromUtf8(QJsonDocument(
                QJsonObject::fromVariantMap(betaPlan)).toJson(QJsonDocument::Compact)))))
        return 32;

    const auto selectFirstFlatpakInstance = [&] {
        return selectFlatpakInstanceId(flatpakFixture.value(
                    QStringLiteral("userStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3);
    };
    const QVariantMap staleCandidateFixture = installFlatpakPlanFixture(
        QStringLiteral("stale"));
    if (!assertCondition(!staleCandidateFixture.isEmpty()
            && selectFirstFlatpakInstance()
            && activateButtonNamed(window,
                QStringLiteral("generateFlatpakUpdatePlanButton")),
        QStringLiteral("the isolated stale-candidate Flatpak plan could not be generated")))
        return 32;
    const QVariantMap expiredPlan = currentFlatpakPlan();
    if (!assertCondition(expiredPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_expired")
            && expiredPlan.value(QStringLiteral("candidateFreshness")).toString()
                == QStringLiteral("stale")
            && !expiredPlan.value(QStringLiteral("executionAvailable")).toBool(),
        QStringLiteral("a candidate marked stale was exposed as a usable plan")))
        return 32;

    const QVariantMap mismatchedPlanFixture = installFlatpakPlanFixture(
        QStringLiteral("identity_mismatch"));
    if (!assertCondition(!mismatchedPlanFixture.isEmpty()
            && selectFirstFlatpakInstance()
            && activateButtonNamed(window,
                QStringLiteral("generateFlatpakUpdatePlanButton"))
            && currentFlatpakPlan().value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_identity_mismatch"),
        QStringLiteral("a candidate bound to a different Flatpak installation instance was not rejected")))
        return 32;

    const QVariantMap refreshFixture = installFlatpakPlanFixture(QStringLiteral("valid"));
    if (!assertCondition(!refreshFixture.isEmpty()
            && selectFirstFlatpakInstance()
            && activateButtonNamed(window,
                QStringLiteral("generateFlatpakUpdatePlanButton"))
            && currentFlatpakPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete"),
        QStringLiteral("could not create a current Flatpak plan before the snapshot refresh test")))
        return 32;
    const QString priorPlanRunId = currentFlatpakPlan()
        .value(QStringLiteral("runId")).toString();
    const QVariantMap refreshedFixture = installFlatpakPlanFixture(QStringLiteral("refresh"));
    const QVariantMap invalidatedFlatpakPlan = currentFlatpakPlan();
    if (!assertCondition(!refreshedFixture.isEmpty()
            && refreshedFixture.value(QStringLiteral("runId")).toString() != priorPlanRunId
            && invalidatedFlatpakPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("stale")
            && invalidatedFlatpakPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("snapshot_or_selection_changed")
            && invalidatedFlatpakPlan.value(QStringLiteral("runId")).toString()
                == priorPlanRunId
            && softwareModel->property("completedRunId").toString()
                == refreshedFixture.value(QStringLiteral("runId")).toString()
            && notificationService.service().callCount() == flatpakNotifyCallsAfterCandidateQuery
            && authorizationCallCount(storageFailureBrokerDirectory)
                == flatpakAuthorizationCallsBeforePlan,
        QStringLiteral("refreshing the Flatpak scan kept an old plan current or triggered an external side effect")))
        return 32;

    const auto installPipxPlanFixture = [softwareModel](const QString &scenario) {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "installPipxUpdatePlanFixtureForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, scenario));
        return invoked ? result : QVariantMap{};
    };
    const auto currentPipxPlan = [softwareModel] {
        return softwareModel->property("pipxUpdatePlan").toMap();
    };
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel, "setFilterMode",
            Qt::DirectConnection, Q_ARG(int, 7)),
        QStringLiteral("the formal software list could not select pipx instances")))
        return 34;
    const QVariantMap pipxFixture = installPipxPlanFixture(QStringLiteral("valid"));
    if (!assertCondition(!pipxFixture.isEmpty()
            && softwareModel->property("pipxInstanceCount").toInt() == 2
            && softwareModel->property("recordCount").toInt() == 3
            && softwareModel->property("completedRunId").toString()
                == pipxFixture.value(QStringLiteral("runId")).toString()
            && pipxFixture.value(QStringLiteral("selectedStableInstanceId")).toString()
                != pipxFixture.value(QStringLiteral("sameNameAlternateInstanceId")).toString()
            && pipxFixture.value(QStringLiteral("selectedStableInstanceId")).toString()
                != pipxFixture.value(QStringLiteral("sameNameOtherManagerInstanceId")).toString()
            && pipxFixture.value(QStringLiteral("adapterProcessCalls")).toInt() == 2
            && pipxFixture.value(QStringLiteral("adapterArgumentsMatched")).toBool()
            && clickNamed(window, QStringLiteral("softwareRow_0")),
        QStringLiteral("the isolated pipx snapshot did not preserve two same-name, different-venv instances")))
        return 34;
    const auto selectPipxInstanceId = [window](const QString &instanceId) {
        const QVariantList instances = window->property("selectedInstances").toList();
        for (int index = 0; index < instances.size(); ++index) {
            if (instances.at(index).toMap().value(QStringLiteral("instanceId")).toString()
                != instanceId)
                continue;
            window->setProperty("selectedInstanceIndex", index);
            return QMetaObject::invokeMethod(window, "syncFlatpakPlanSelection",
                                             Qt::DirectConnection);
        }
        return false;
    };
    if (!assertCondition(selectPipxInstanceId(pipxFixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3),
        QStringLiteral("formal detail state could not select the pipx instance and plan tab")))
        return 34;
    QTemporaryDir pipxPlanCommandGuard;
    if (!assertCondition(pipxPlanCommandGuard.isValid(),
        QStringLiteral("could not create the isolated pipx command guard directory")))
        return 34;
    const QString pipxGuardLogPath = QDir(pipxPlanCommandGuard.path())
        .filePath(QStringLiteral("pipx-invoked"));
    QFile fakePipxCommand(QDir(pipxPlanCommandGuard.path()).filePath(QStringLiteral("pipx")));
    const QByteArray fakePipxScript = "#!/bin/sh\nprintf x >> \"$PIPX_PLAN_GUARD_LOG\"\n";
    const bool fakePipxWritten = fakePipxCommand.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && fakePipxCommand.write(fakePipxScript) == fakePipxScript.size();
    fakePipxCommand.close();
    const bool fakePipxReady = fakePipxWritten
        && fakePipxCommand.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                          | QFileDevice::ExeOwner);
    if (!assertCondition(fakePipxReady,
        QStringLiteral("could not install the isolated pipx command counter")))
        return 34;
    const QByteArray priorPipxPlanPath = qgetenv("PATH");
    const bool priorPipxGuardLogSet = qEnvironmentVariableIsSet("PIPX_PLAN_GUARD_LOG");
    const QByteArray priorPipxGuardLog = qgetenv("PIPX_PLAN_GUARD_LOG");
    qputenv("PATH", (pipxPlanCommandGuard.path().toUtf8()
        + ':' + priorPipxPlanPath));
    qputenv("PIPX_PLAN_GUARD_LOG", pipxGuardLogPath.toUtf8());
    const QString pipxRunBeforePlan = softwareModel->property("completedRunId").toString();
    const QString pipxCaptureBeforePlan = pipxFixture.value(
        QStringLiteral("captureId")).toString();
    const int pipxNotifyCallsBeforePlan = notificationService.service().callCount();
    const int pipxAuthorizationCallsBeforePlan = authorizationCallCount(
        storageFailureBrokerDirectory);
    const int pipxWorkerStartsBeforePlan = pacmanWorkerStartCountForE2e(softwareModel);
    const QVariantMap pipxExecutionBeforePlan = modelMap(softwareModel,
        "pacmanUpdateExecution");
    if (!assertCondition(activateButtonNamed(window,
            QStringLiteral("generatePipxUpdatePlanButton")),
        QStringLiteral("the formal page did not expose the read-only pipx plan action")))
        return 34;
    const QVariantMap pipxPlan = currentPipxPlan();
    QObject *pipxPlanStateText = findObject(window, QStringLiteral("pipxUpdatePlanState"));
    QObject *pipxPlanIdentityText = findObject(window, QStringLiteral("pipxUpdatePlanIdentity"));
    QObject *pipxPlanVersionsText = findObject(window, QStringLiteral("pipxUpdatePlanVersions"));
    QObject *pipxPlanEvidenceText = findObject(window, QStringLiteral("pipxUpdatePlanEvidence"));
    QObject *pipxPlanImpactText = findObject(window, QStringLiteral("pipxUpdatePlanImpact"));
    if (!assertCondition(pipxPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && pipxPlan.value(QStringLiteral("runId")).toString() == pipxRunBeforePlan
            && pipxPlan.value(QStringLiteral("captureId")).toString() == pipxCaptureBeforePlan
            && pipxPlan.value(QStringLiteral("instanceId")).toString()
                == pipxFixture.value(QStringLiteral("selectedStableInstanceId")).toString()
            && pipxPlan.value(QStringLiteral("scope")).toString() == QStringLiteral("user")
            && pipxPlan.value(QStringLiteral("packageName")).toString() == QStringLiteral("black")
            && pipxPlan.value(QStringLiteral("venvKey")).toString() == QStringLiteral("black")
            && pipxPlan.value(QStringLiteral("installRoot")).toString()
                == QStringLiteral("/fixture/pipx/home/black")
            && pipxPlan.value(QStringLiteral("currentVersion")).toString()
                == QStringLiteral("24.10.0")
            && pipxPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("25.1.0")
            && pipxPlan.value(QStringLiteral("sourceName")).toString()
                == QStringLiteral("pipx configured package index (effective URL not exposed)")
            && pipxPlan.value(QStringLiteral("sourceIdentityState")).toString()
                == QStringLiteral("configured_index_identity_unknown")
            && pipxPlan.value(QStringLiteral("sourceFreshness")).toString()
                == QStringLiteral("unknown")
            && pipxPlan.value(QStringLiteral("queryMethod")).toString()
                == QStringLiteral("pipx outdated check")
            && QDateTime::fromString(
                pipxPlan.value(QStringLiteral("checkedAtUtc")).toString(),
                Qt::ISODateWithMs).isValid()
            && pipxPlan.value(QStringLiteral("runtimeVersion")).toString()
                == QStringLiteral("3.12.7")
            && pipxPlan.value(QStringLiteral("runtimeEvidence")).toString()
                == QStringLiteral("pipx venv metadata python_version")
            && pipxPlan.value(QStringLiteral("pinState")).toString().startsWith(QStringLiteral("未知"))
            && pipxPlan.value(QStringLiteral("pinEvidenceSource")).toString()
                .contains(QStringLiteral("缺少有效的布尔 pinned 字段"))
            && pipxPlan.value(QStringLiteral("injectedPackageListState")).toString()
                == QStringLiteral("complete")
            && pipxPlan.value(QStringLiteral("injectedPackageList")).toString()
                .contains(QStringLiteral("colorama 0.4.6"))
            && pipxPlan.value(QStringLiteral("injectedPackageListSource")).toString()
                == QStringLiteral("pipx list --json metadata.injected_packages")
            && !pipxPlan.value(QStringLiteral("injectedPackageList")).toString()
                .contains(QStringLiteral("user:pass"))
            && pipxPlan.value(QStringLiteral("injectedPackageImpact")).toString().startsWith(QStringLiteral("未知"))
            && pipxPlan.value(QStringLiteral("dependencyImpact")).toString().startsWith(QStringLiteral("未知"))
            && !pipxPlan.value(QStringLiteral("planComplete")).toBool()
            && !pipxPlan.value(QStringLiteral("executionAvailable")).toBool()
            && pipxPlanStateText
            && pipxPlanStateText->property("text").toString()
                == pipxPlan.value(QStringLiteral("stateLabel")).toString()
            && pipxPlanIdentityText
            && pipxPlanIdentityText->property("text").toString()
                .contains(QStringLiteral("/fixture/pipx/home/black"))
            && pipxPlanVersionsText
            && pipxPlanVersionsText->property("text").toString()
                .contains(QStringLiteral("24.10.0"))
            && pipxPlanVersionsText->property("text").toString()
                .contains(QStringLiteral("25.1.0"))
            && pipxPlanEvidenceText
            && pipxPlanEvidenceText->property("text").toString()
                .contains(QStringLiteral("pipx outdated check"))
            && pipxPlanEvidenceText->property("text").toString()
                .contains(QStringLiteral("安装来源未知"))
            && pipxPlanImpactText
            && pipxPlanImpactText->property("text").toString()
                .contains(QStringLiteral("colorama 0.4.6"))
            && pipxPlanImpactText->property("text").toString()
                .contains(QStringLiteral("pipx list --json metadata.injected_packages"))
            && !pipxPlanImpactText->property("text").toString()
                .contains(QStringLiteral("user:pass"))
            && softwareModel->property("completedRunId").toString() == pipxRunBeforePlan
            && !softwareModel->property("scanRunning").toBool()
            && notificationService.service().callCount() == pipxNotifyCallsBeforePlan
            && authorizationCallCount(storageFailureBrokerDirectory)
                == pipxAuthorizationCallsBeforePlan
            && pacmanWorkerStartCountForE2e(softwareModel) == pipxWorkerStartsBeforePlan
            && modelMap(softwareModel, "pacmanUpdateExecution") == pipxExecutionBeforePlan,
        QStringLiteral("the formal pipx plan misbound instance/source evidence, overstated impacts, or crossed a query/authorization/write boundary")))
        return 34;

    if (!assertCondition(window->setProperty("detailTabIndex", 1)
            && selectPipxInstanceId(pipxFixture.value(
                QStringLiteral("sameNameAlternateInstanceId")).toString())
            && currentPipxPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("not_generated")
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton")),
        QStringLiteral("selecting a same-name pipx instance did not invalidate the prior plan")))
        return 34;
    const QVariantMap alternatePipxPlan = currentPipxPlan();
    if (!assertCondition(alternatePipxPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && alternatePipxPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_absent")
            && alternatePipxPlan.value(QStringLiteral("instanceId")).toString()
                == pipxFixture.value(QStringLiteral("sameNameAlternateInstanceId")).toString()
            && alternatePipxPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("未知")
            && alternatePipxPlan.value(QStringLiteral("pinState")).toString()
                == QStringLiteral("未知")
            && alternatePipxPlan.value(QStringLiteral("pinEvidenceSource")).toString()
                .contains(QStringLiteral("没有可绑定的 pipx pin 字段"))
            && alternatePipxPlan.value(QStringLiteral("injectedPackageListState")).toString()
                == QStringLiteral("complete")
            && alternatePipxPlan.value(QStringLiteral("injectedPackageList")).toString()
                == QStringLiteral("完整清单：无注入包")
            && alternatePipxPlan.value(QStringLiteral("injectedPackageListSource")).toString()
                == QStringLiteral("pipx list --json metadata.injected_packages")
            && !alternatePipxPlan.value(QStringLiteral("injectedPackageList")).toString()
                .contains(QStringLiteral("colorama")),
        QStringLiteral("the first pipx venv candidate leaked into a same-name alternate installation")))
        return 34;

    if (!assertCondition(QMetaObject::invokeMethod(softwareModel, "setFilterMode",
            Qt::DirectConnection, Q_ARG(int, 3))
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && window->property("selectedInstances").toList().size() == 1
            && window->property("selectedInstances").toList().at(0).toMap()
                .value(QStringLiteral("instanceId")).toString()
                == pipxFixture.value(QStringLiteral("sameNameOtherManagerInstanceId")).toString()
            && currentPipxPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("no_instance_selected"),
        QStringLiteral("selecting the same-name npm manager row retained or borrowed a pipx plan")))
        return 34;

    const QVariantMap pinnedPipxFixture = installPipxPlanFixture(QStringLiteral("pinned"));
    if (!assertCondition(!pinnedPipxFixture.isEmpty()
            && pinnedPipxFixture.value(QStringLiteral("candidateCount")).toInt() == 2
            && pinnedPipxFixture.value(QStringLiteral("adapterProcessCalls")).toInt() == 2
            && pinnedPipxFixture.value(QStringLiteral("adapterArgumentsMatched")).toBool()
            && QMetaObject::invokeMethod(softwareModel, "setFilterMode",
                Qt::DirectConnection, Q_ARG(int, 7))
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && selectPipxInstanceId(pinnedPipxFixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton")),
        QStringLiteral("the actual pipx adapter could not create same-name pinned candidate evidence for two venvs")))
        return 34;
    const QVariantMap pinnedPipxPlan = currentPipxPlan();
    QObject *pipxPinEvidenceText = findObject(window,
        QStringLiteral("pipxUpdatePlanPinEvidence"));
    if (!assertCondition(pinnedPipxPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("blocked")
            && pinnedPipxPlan.value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("pipx_instance_pinned")
            && pinnedPipxPlan.value(QStringLiteral("pinState")).toString()
                == QStringLiteral("已 pin")
            && pinnedPipxPlan.value(QStringLiteral("pinEvidenceSource")).toString()
                == QStringLiteral("pipx outdated JSON packages[].pinned")
            && pinnedPipxPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("25.1.0")
            && !pinnedPipxPlan.value(QStringLiteral("planComplete")).toBool()
            && !pinnedPipxPlan.value(QStringLiteral("executionAvailable")).toBool()
            && pipxPinEvidenceText
            && pipxPinEvidenceText->property("text").toString()
                .contains(QStringLiteral("已 pin"))
            && pipxPinEvidenceText->property("text").toString()
                .contains(QStringLiteral("pipx outdated JSON packages[].pinned")),
        QStringLiteral("a higher pipx candidate with an explicit pin did not block the formal plan with field evidence")))
        return 34;

    if (!assertCondition(selectPipxInstanceId(pinnedPipxFixture.value(
                QStringLiteral("sameNameAlternateInstanceId")).toString())
            && activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton")),
        QStringLiteral("the second venv could not generate its own pin-aware plan")))
        return 34;
    const QVariantMap alternatePinnedFixturePlan = currentPipxPlan();
    if (!assertCondition(alternatePinnedFixturePlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && alternatePinnedFixturePlan.value(QStringLiteral("instanceId")).toString()
                == pinnedPipxFixture.value(QStringLiteral("sameNameAlternateInstanceId")).toString()
            && alternatePinnedFixturePlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("24.0.0")
            && alternatePinnedFixturePlan.value(QStringLiteral("pinState")).toString()
                == QStringLiteral("明确未 pin")
            && alternatePinnedFixturePlan.value(QStringLiteral("pinEvidenceSource")).toString()
                == QStringLiteral("pipx outdated JSON packages[].pinned")
            && !alternatePinnedFixturePlan.value(QStringLiteral("executionAvailable")).toBool(),
        QStringLiteral("the second same-name pipx venv borrowed the first venv's pinned state or became executable")))
        return 34;

    const auto verifyUnknownPipxPin = [&](const QString &scenario) {
        const QVariantMap fixture = installPipxPlanFixture(scenario);
        if (fixture.isEmpty()
            || !clickNamed(window, QStringLiteral("softwareRow_0"))
            || !selectPipxInstanceId(fixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            || !window->setProperty("detailTabIndex", 3)
            || !activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton")))
            return false;
        const QVariantMap plan = currentPipxPlan();
        return plan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && plan.value(QStringLiteral("pinState")).toString()
                == QStringLiteral("未知")
            && plan.value(QStringLiteral("pinEvidenceSource")).toString()
                .contains(QStringLiteral("缺少有效的布尔 pinned 字段"))
            && !plan.value(QStringLiteral("executionAvailable")).toBool();
    };
    if (!assertCondition(verifyUnknownPipxPin(QStringLiteral("pin_missing"))
            && verifyUnknownPipxPin(QStringLiteral("pin_malformed")),
        QStringLiteral("missing or malformed structured pin evidence was inferred as unpinned")))
        return 34;

    const QVariantMap missingPipxFixture = installPipxPlanFixture(QStringLiteral("missing"));
    if (!assertCondition(!missingPipxFixture.isEmpty(),
        QStringLiteral("could not install the missing-candidate pipx fixture")))
        return 34;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel, "setFilterMode",
            Qt::DirectConnection, Q_ARG(int, 7)),
        QStringLiteral("could not restore the pipx filter for the missing-candidate scenario")))
        return 34;
    if (!assertCondition(clickNamed(window, QStringLiteral("softwareRow_0")),
        QStringLiteral("could not open the missing-candidate pipx software row")))
        return 34;
    if (!assertCondition(selectPipxInstanceId(missingPipxFixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3),
        QStringLiteral("could not select the missing-candidate pipx plan instance")))
        return 34;
    if (!assertCondition(activateButtonNamed(window,
            QStringLiteral("generatePipxUpdatePlanButton")),
        QStringLiteral("could not generate the missing-candidate pipx plan")))
        return 34;
    const QVariantMap missingPipxPlan = currentPipxPlan();
    if (!assertCondition(missingPipxPlan.value(QStringLiteral("reasonCode")).toString()
            == QStringLiteral("candidate_absent")
            && missingPipxPlan.value(QStringLiteral("pinState")).toString()
                == QStringLiteral("未知")
            && missingPipxPlan.value(QStringLiteral("pinEvidenceSource")).toString()
                .contains(QStringLiteral("没有可绑定的 pipx pin 字段"))
            && missingPipxPlan.value(QStringLiteral("injectedPackageListState")).toString()
                == QStringLiteral("complete")
            && missingPipxPlan.value(QStringLiteral("injectedPackageList")).toString()
                .contains(QStringLiteral("colorama 0.4.6"))
            && !missingPipxPlan.value(QStringLiteral("executionAvailable")).toBool(),
        QStringLiteral("a missing current-snapshot pipx candidate was not reported explicitly: state=%1 reasonCode=%2 reason=%3")
            .arg(missingPipxPlan.value(QStringLiteral("state")).toString(),
                 missingPipxPlan.value(QStringLiteral("reasonCode")).toString(),
                 missingPipxPlan.value(QStringLiteral("reason")).toString())))
        return 34;

    const auto verifyUnknownInjectedInventory = [&](const QString &scenario,
                                                    const QString &expectedMessage) {
        const QVariantMap fixture = installPipxPlanFixture(scenario);
        if (fixture.isEmpty()
            || !clickNamed(window, QStringLiteral("softwareRow_0"))
            || !selectPipxInstanceId(fixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            || !window->setProperty("detailTabIndex", 3)
            || !activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton")))
            return false;
        const QVariantMap plan = currentPipxPlan();
        return plan.value(QStringLiteral("injectedPackageListState")).toString()
                == QStringLiteral("unknown")
            && plan.value(QStringLiteral("injectedPackageList")).toString()
                .contains(expectedMessage)
            && plan.value(QStringLiteral("injectedPackageListSource")).toString()
                == QStringLiteral("pipx list --json metadata.injected_packages")
            && !plan.value(QStringLiteral("planComplete")).toBool()
            && !plan.value(QStringLiteral("executionAvailable")).toBool();
    };
    if (!assertCondition(verifyUnknownInjectedInventory(
                QStringLiteral("injected_missing"), QStringLiteral("未包含完整注入包字段"))
            && verifyUnknownInjectedInventory(
                QStringLiteral("injected_malformed"), QStringLiteral("字段格式无效")),
        QStringLiteral("missing or malformed installed injected-package metadata was overstated")))
        return 34;

    const QVariantMap mismatchedPipxFixture = installPipxPlanFixture(
        QStringLiteral("identity_mismatch"));
    if (!assertCondition(!mismatchedPipxFixture.isEmpty()
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && selectPipxInstanceId(mismatchedPipxFixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton"))
            && currentPipxPlan().value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_identity_or_evidence_mismatch"),
        QStringLiteral("a candidate carrying another same-name pipx instance ID was accepted")))
        return 34;

    const QVariantMap stalePipxFixture = installPipxPlanFixture(QStringLiteral("stale"));
    if (!assertCondition(!stalePipxFixture.isEmpty()
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && selectPipxInstanceId(stalePipxFixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton"))
            && currentPipxPlan().value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("candidate_expired")
            && !currentPipxPlan().value(QStringLiteral("executionAvailable")).toBool(),
        QStringLiteral("a pipx candidate marked stale was not blocked")))
        return 34;

    const QVariantMap refreshPipxFixture = installPipxPlanFixture(QStringLiteral("valid"));
    if (!assertCondition(!refreshPipxFixture.isEmpty()
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && selectPipxInstanceId(refreshPipxFixture.value(
                QStringLiteral("selectedStableInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window, QStringLiteral("generatePipxUpdatePlanButton"))
            && currentPipxPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete"),
        QStringLiteral("could not create a current pipx plan before refresh invalidation")))
        return 34;
    const QString priorPipxPlanRunId = currentPipxPlan()
        .value(QStringLiteral("runId")).toString();
    const QVariantMap refreshedPipxFixture = installPipxPlanFixture(QStringLiteral("refresh"));
    if (!assertCondition(!refreshedPipxFixture.isEmpty()
            && refreshedPipxFixture.value(QStringLiteral("runId")).toString()
                != priorPipxPlanRunId
            && currentPipxPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("stale")
            && currentPipxPlan().value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("snapshot_or_selection_changed")
            && currentPipxPlan().value(QStringLiteral("runId")).toString()
                == priorPipxPlanRunId
            && softwareModel->property("completedRunId").toString()
                == refreshedPipxFixture.value(QStringLiteral("runId")).toString(),
        QStringLiteral("a new pipx Run/Capture kept the previous plan current")))
        return 34;

    const bool pipxCommandCountZero = !QFileInfo::exists(pipxGuardLogPath);
    qputenv("PATH", priorPipxPlanPath);
    if (priorPipxGuardLogSet)
        qputenv("PIPX_PLAN_GUARD_LOG", priorPipxGuardLog);
    else
        qunsetenv("PIPX_PLAN_GUARD_LOG");
    if (!assertCondition(pipxCommandCountZero,
        QStringLiteral("generating pipx plans invoked the isolated pipx CLI counter")))
        return 34;

    QTemporaryDir npmPlanCommandGuard;
    if (!assertCondition(npmPlanCommandGuard.isValid(),
        QStringLiteral("the isolated npm plan command guard directory could not be created")))
        return 35;
    const QString npmPlanGuardExecutable = npmPlanCommandGuard.filePath(QStringLiteral("npm"));
    const QString npmPlanGuardLog = npmPlanCommandGuard.filePath(QStringLiteral("npm-called.log"));
    QFile npmPlanGuardScript(npmPlanGuardExecutable);
    if (!assertCondition(npmPlanGuardScript.open(QIODevice::WriteOnly | QIODevice::Truncate)
            && npmPlanGuardScript.write("#!/bin/sh\nprintf called >> \"$NPM_GLOBAL_PLAN_GUARD_LOG\"\nexit 88\n") > 0
            && npmPlanGuardScript.flush()
            && npmPlanGuardScript.setPermissions(QFileDevice::ReadOwner
                | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                | QFileDevice::ReadOther | QFileDevice::ExeOther),
        QStringLiteral("the isolated npm plan command guard could not be prepared")))
        return 35;
    const QByteArray npmPlanPreviousPath = qgetenv("PATH");
    const bool npmPlanPathWasSet = qEnvironmentVariableIsSet("PATH");
    const QByteArray npmPlanPreviousGuardLog = qgetenv("NPM_GLOBAL_PLAN_GUARD_LOG");
    const bool npmPlanGuardLogWasSet = qEnvironmentVariableIsSet("NPM_GLOBAL_PLAN_GUARD_LOG");
    struct NpmPlanEnvironmentGuard {
        QByteArray path;
        bool pathWasSet = false;
        QByteArray guardLog;
        bool guardLogWasSet = false;
        ~NpmPlanEnvironmentGuard()
        {
            if (pathWasSet)
                qputenv("PATH", path);
            else
                qunsetenv("PATH");
            if (guardLogWasSet)
                qputenv("NPM_GLOBAL_PLAN_GUARD_LOG", guardLog);
            else
                qunsetenv("NPM_GLOBAL_PLAN_GUARD_LOG");
        }
    } npmPlanEnvironmentGuard{npmPlanPreviousPath, npmPlanPathWasSet,
                              npmPlanPreviousGuardLog, npmPlanGuardLogWasSet};
    qputenv("PATH", npmPlanCommandGuard.path().toLocal8Bit() + QLatin1Char(':').toLatin1()
        + npmPlanPreviousPath);
    qputenv("NPM_GLOBAL_PLAN_GUARD_LOG", npmPlanGuardLog.toLocal8Bit());

    const auto installNpmPlanFixture = [softwareModel](const QString &scenario) {
        QVariantMap result;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "installNpmGlobalUpdatePlanFixtureForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, result), Q_ARG(QString, scenario));
        return invoked ? result : QVariantMap{};
    };
    const auto currentNpmPlan = [softwareModel] {
        return softwareModel->property("npmGlobalUpdatePlan").toMap();
    };
    const auto npmPlanRegistryCalls = [softwareModel] {
        int count = -1;
        const bool invoked = QMetaObject::invokeMethod(softwareModel,
            "npmGlobalPlanRegistryQueryCountForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(int, count));
        return invoked ? count : -1;
    };
    const auto selectNpmInstanceId = [window](const QString &instanceId) {
        const QVariantList instances = window->property("selectedInstances").toList();
        for (int index = 0; index < instances.size(); ++index) {
            if (instances.at(index).toMap().value(QStringLiteral("instanceId")).toString()
                != instanceId)
                continue;
            window->setProperty("selectedInstanceIndex", index);
            return QMetaObject::invokeMethod(window, "syncFlatpakPlanSelection",
                                             Qt::DirectConnection);
        }
        return false;
    };
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel, "setFilterMode",
            Qt::DirectConnection, Q_ARG(int, 3)),
        QStringLiteral("the formal software list could not select npm Global instances")))
        return 35;

    const QVariantMap npmFixture = installNpmPlanFixture(QStringLiteral("valid"));
    if (!assertCondition(!npmFixture.isEmpty()
            && npmFixture.value(QStringLiteral("candidateCount")).toInt() == 2
            && npmFixture.value(QStringLiteral("registryQueryCount")).toInt() == 2
            && npmPlanRegistryCalls() == 2
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && window->property("selectedInstances").toList().size() == 2
            && selectNpmInstanceId(npmFixture.value(QStringLiteral("firstInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3),
        QStringLiteral("the production npm adapters did not preserve same-name instances across separate prefixes and Registries")))
        return 35;
    // This scenario is the homepage comparison, not the inventory/project workspace.
    window->setProperty("currentPageId", QStringLiteral("workbench"));
    window->setProperty("currentPageTitle", QStringLiteral("工作台"));
    const auto comparisonFieldList = [window](const char *name) {
        const QVariant value = window->property(name);
        return value.metaType() == QMetaType::fromType<QJSValue>()
            ? value.value<QJSValue>().toVariant().toList() : value.toList();
    };
    const QVariantList cmpInstancesBefore = window->property("selectedInstances").toList();
    const QVariantList cmpTasksBefore = modelList(softwareModel, "batchUpdateSelection");
    const int cmpQueriesBefore = npmPlanRegistryCalls();
    const int cmpAuthorizationBefore = authorizationCallCount(storageFailureBrokerDirectory);
    const int cmpWorkerBefore = pacmanWorkerStartCountForE2e(softwareModel);
    window->setProperty("detailTabIndex", 1);
    const auto actualComparisonClick = [window, &coreCaptureDirectory](const QString &name) {
        QQuickItem *button = nullptr;
        if (!waitUntil([&] {
                button = findItem(window->contentItem(), name);
                return button && button->isVisible() && button->isEnabled()
                    && button->width() > 0 && button->height() > 0;
            }))
            return false;
        QSignalSpy clicks(button, SIGNAL(clicked()));
        QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
        window->update();
        if (!clicks.isValid() || !waitUntil([&] { return rendered.count() > 0; }))
            return false;
        const QPointF point = button->mapToItem(window->contentItem(),
            QPointF(button->width() / 2, button->height() / 2));
        if (!window->contentItem()->contains(point))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
        const bool received = waitUntil([&] { return clicks.count() == 1; });
        qInfo() << "[CMP3_CORE_INPUT]" << name << "clicks=" << clicks.count()
            << "point=" << point << "window=" << window->size();
        if (!received) {
            for (QObject *object : window->findChildren<QObject *>()) {
                if (object->property("modal").isValid() && object->property("visible").toBool())
                    qInfo() << "[CMP3_VISIBLE_POPUP]" << object->objectName()
                        << object->metaObject()->className() << "modal=" << object->property("modal");
            }
            qInfo() << "[CMP3_ACTIVE_FOCUS]" << window->activeFocusItem();
            if (!coreCaptureDirectory.isEmpty()) {
                QFile file(QDir(coreCaptureDirectory).filePath(QStringLiteral("cmp3-undelivered-click.png")));
                if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
                    window->grabWindow().save(&file, "PNG");
                }
            }
        }
        return received;
    };
    const bool cmpEntered = actualComparisonClick(window->property("comparisonEntryObjectName").toString())
        && window->property("compareMode").toBool();
    const bool cmpFull = cmpEntered
        && actualComparisonClick(QStringLiteral("comparisonFullMatrixButton"))
        && window->property("comparisonViewMode").toString() == QStringLiteral("full");
    const int cmpFieldCount = comparisonFieldList("comparisonFields").size();
    const int cmpVisibleCount = comparisonFieldList("comparisonRowsProjection").size();
    const bool cmpDifferences = cmpFull
        && actualComparisonClick(QStringLiteral("comparisonDifferencesButton"))
        && window->property("comparisonViewMode").toString() == QStringLiteral("differences");
    const bool cmpCandidateVisible = waitUntil([window] {
        QObject *cell = findObject(window, QStringLiteral("comparisonValue_latestVersion_0"));
        return cell && cell->property("text").toString() == QStringLiteral("1.5.0");
    });
    qInfo() << "[CMP3_CORE_STATE]" << cmpEntered << cmpFull << cmpDifferences
        << "fields=" << cmpFieldCount << "visible=" << cmpVisibleCount
        << "instances_equal=" << (window->property("selectedInstances").toList() == cmpInstancesBefore)
        << "tasks_equal=" << (modelList(softwareModel, "batchUpdateSelection") == cmpTasksBefore)
        << "queries=" << cmpQueriesBefore << npmPlanRegistryCalls()
        << "authorization=" << cmpAuthorizationBefore << authorizationCallCount(storageFailureBrokerDirectory)
        << "worker=" << cmpWorkerBefore << pacmanWorkerStartCountForE2e(softwareModel);
    if (!assertCondition(cmpEntered && cmpFull && cmpDifferences && cmpCandidateVisible
            && cmpInstancesBefore.front().toMap().value(QStringLiteral("coreUpdateStatus")).toString()
                == QStringLiteral("candidate")
            && cmpFieldCount >= 35 && cmpVisibleCount == cmpFieldCount
            && window->property("selectedInstances").toList() == cmpInstancesBefore
            && modelList(softwareModel, "batchUpdateSelection") == cmpTasksBefore
            && npmPlanRegistryCalls() == cmpQueriesBefore
            && authorizationCallCount(storageFailureBrokerDirectory) == cmpAuthorizationBefore
            && pacmanWorkerStartCountForE2e(softwareModel) == cmpWorkerBefore,
        QStringLiteral("actual Core-backed CMP3 controls lost instances, failed to switch, or triggered query/authorization/execution")))
        return 35;
    if (!coreCaptureDirectory.isEmpty()) {
        QSignalSpy comparisonPaint(window, &QQuickWindow::frameSwapped);
        window->update();
        if (!assertCondition(waitUntil([&] { return comparisonPaint.count() > 0; }),
            QStringLiteral("Core-backed comparison did not render")))
            return 35;
        const QImage image = window->grabWindow();
        QFile captureFile(QDir(coreCaptureDirectory).filePath(QStringLiteral("core-homepage-cmp3.png")));
        if (!assertCondition(!image.isNull()
                && captureFile.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                && captureFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
                && image.save(&captureFile, "PNG"),
            QStringLiteral("could not save Core-backed CMP3 frame")))
            return 35;
    }
    qInfo() << "[HOMEPAGE_CMP3_CORE_CONTROLS] instances=" << cmpInstancesBefore.size()
        << "actual_clicks=3 query_delta=0 authorization_delta=0 worker_delta=0";
    window->setProperty("compareMode", false);
    window->setProperty("detailTabIndex", 3);

    QObject *npmPlanStateText = findObject(window, QStringLiteral("npmGlobalUpdatePlanState"));
    QObject *npmPlanIdentityText = findObject(window, QStringLiteral("npmGlobalUpdatePlanIdentity"));
    QObject *npmPlanVersionsText = findObject(window, QStringLiteral("npmGlobalUpdatePlanVersions"));
    QObject *npmPlanQueryText = findObject(window, QStringLiteral("npmGlobalUpdatePlanQueryEvidence"));
    QObject *npmPlanHistoryText = findObject(window, QStringLiteral("npmGlobalUpdatePlanHistoricalSource"));
    QObject *npmPlanImpactText = findObject(window, QStringLiteral("npmGlobalUpdatePlanImpact"));
    QObject *npmPlanEvidenceScroll = findObject(
        window, QStringLiteral("npmGlobalUpdatePlanEvidenceScroll"));
    const int npmNotifyCallsBeforePlan = notificationService.service().callCount();
    const int npmAuthorizationCallsBeforePlan = authorizationCallCount(storageFailureBrokerDirectory);
    const int npmWorkerStartsBeforePlan = pacmanWorkerStartCountForE2e(softwareModel);
    const QVariantMap npmExecutionBeforePlan = modelMap(softwareModel, "pacmanUpdateExecution");
    if (!assertCondition(activateButtonNamed(window,
            QStringLiteral("generateNpmGlobalUpdatePlanButton")),
        QStringLiteral("the formal npm Global plan button could not be activated")))
        return 35;
    const QVariantMap npmPlan = currentNpmPlan();
    const int npmRegistryCallsAfterPlan = npmPlanRegistryCalls();
    if (!assertCondition(npmPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && npmPlan.value(QStringLiteral("instanceId")).toString()
                == npmFixture.value(QStringLiteral("firstInstanceId")).toString()
            && npmPlan.value(QStringLiteral("scope")).toString() == QStringLiteral("user")
            && npmPlan.value(QStringLiteral("packageName")).toString() == QStringLiteral("lodash")
            && npmPlan.value(QStringLiteral("currentVersion")).toString() == QStringLiteral("1.0.0")
            && npmPlan.value(QStringLiteral("targetVersion")).toString() == QStringLiteral("1.5.0")
            && npmPlan.value(QStringLiteral("targetChannel")).toString() == QStringLiteral("latest")
            && npmPlan.value(QStringLiteral("queryRegistry")).toString()
                .contains(QStringLiteral("registry.first.invalid"))
            && npmPlan.value(QStringLiteral("candidateFreshness")).toString()
                == QStringLiteral("unknown")
            && npmPlan.value(QStringLiteral("historicalInstallSourceState")).toString()
                == QStringLiteral("manager_metadata_observed")
            && npmPlan.value(QStringLiteral("historicalInstallSource")).toString()
                .contains(QStringLiteral("lodash-1.0.0.tgz"))
            && npmPlan.value(QStringLiteral("versionConstraint")).toString()
                .contains(QStringLiteral("未记录"))
            && npmPlan.value(QStringLiteral("dependencyImpact")).toString()
                .startsWith(QStringLiteral("未读取到已安装 package.json"))
            && npmPlan.value(QStringLiteral("dependencyImpact")).toString()
                .contains(QStringLiteral("未评估"))
            && npmPlan.value(QStringLiteral("scriptImpact")).toString()
                .startsWith(QStringLiteral("未读取到已安装 package.json"))
            && npmPlan.value(QStringLiteral("scriptImpact")).toString()
                .contains(QStringLiteral("未评估"))
            && !npmPlan.value(QStringLiteral("planComplete")).toBool()
            && !npmPlan.value(QStringLiteral("executionAvailable")).toBool()
            && npmPlanStateText
            && npmPlanStateText->property("text").toString()
                == npmPlan.value(QStringLiteral("stateLabel")).toString()
            && npmPlanIdentityText
            && npmPlanIdentityText->property("text").toString()
                .contains(npmPlan.value(QStringLiteral("installRoot")).toString())
            && npmPlanVersionsText
            && npmPlanVersionsText->property("text").toString().contains(QStringLiteral("1.5.0"))
            && npmPlanQueryText
            && npmPlanQueryText->property("text").toString()
                .contains(QStringLiteral("registry.first.invalid"))
            && npmPlanHistoryText
            && npmPlanHistoryText->property("text").toString()
                .contains(QStringLiteral("lodash-1.0.0.tgz"))
            && npmPlanImpactText
            && npmPlanImpactText->property("text").toString()
                .contains(QStringLiteral("依赖影响"))
            && npmPlanEvidenceScroll
            && npmPlanEvidenceScroll->property("visible").toBool()
            && npmPlanEvidenceScroll->property("clip").toBool()
            && npmRegistryCallsAfterPlan
                == npmFixture.value(QStringLiteral("registryQueryCount")).toInt()
            && !QFileInfo::exists(npmPlanGuardLog)
            && notificationService.service().callCount() == npmNotifyCallsBeforePlan
            && authorizationCallCount(storageFailureBrokerDirectory)
                == npmAuthorizationCallsBeforePlan
            && pacmanWorkerStartCountForE2e(softwareModel) == npmWorkerStartsBeforePlan
            && modelMap(softwareModel, "pacmanUpdateExecution") == npmExecutionBeforePlan,
        QStringLiteral("the formal npm plan misbound evidence, overstated execution/impact, leaked history boundaries, or performed an external action")))
        return 35;

    if (!assertCondition(selectNpmInstanceId(npmFixture.value(
                QStringLiteral("secondInstanceId")).toString())
            && currentNpmPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("not_generated")
            && activateButtonNamed(window, QStringLiteral("generateNpmGlobalUpdatePlanButton")),
        QStringLiteral("selecting the same-name npm instance did not clear the prior prefix plan")))
        return 35;
    const QVariantMap secondNpmPlan = currentNpmPlan();
    if (!assertCondition(secondNpmPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && secondNpmPlan.value(QStringLiteral("instanceId")).toString()
                == npmFixture.value(QStringLiteral("secondInstanceId")).toString()
            && secondNpmPlan.value(QStringLiteral("currentVersion")).toString()
                == QStringLiteral("2.0.0")
            && secondNpmPlan.value(QStringLiteral("targetVersion")).toString()
                == QStringLiteral("2.5.0")
            && secondNpmPlan.value(QStringLiteral("queryRegistry")).toString()
                .contains(QStringLiteral("registry.second.invalid"))
            && secondNpmPlan.value(QStringLiteral("versionConstraint")).toString()
                .startsWith(QStringLiteral("未记录"))
            && secondNpmPlan.value(QStringLiteral("installRoot")).toString()
                != npmPlan.value(QStringLiteral("installRoot")).toString(),
        QStringLiteral("a same-name npm instance borrowed another prefix or Registry candidate")))
        return 35;

    const QString otherManagerInstanceId = npmFixture.value(
        QStringLiteral("otherManagerInstanceId")).toString();
    const bool rejectedOtherManagerSelection = QMetaObject::invokeMethod(softwareModel,
        "selectNpmGlobalPlanInstance", Qt::DirectConnection,
        Q_ARG(QString, otherManagerInstanceId));
    const QVariantMap rejectedOtherManagerPlan = currentNpmPlan();
    if (!assertCondition(rejectedOtherManagerSelection
            && rejectedOtherManagerPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("not_generated")
            && rejectedOtherManagerPlan.value(QStringLiteral("instanceId")).toString()
                == secondNpmPlan.value(QStringLiteral("instanceId")).toString()
            && rejectedOtherManagerPlan.value(QStringLiteral("instanceId")).toString()
                != otherManagerInstanceId,
        QStringLiteral("a same-name non-npm instance could select or inherit an npm plan (invoked=%1, requested=%2, current=%3, state=%4, reason=%5)")
            .arg(rejectedOtherManagerSelection ? QStringLiteral("true") : QStringLiteral("false"),
                 otherManagerInstanceId,
                 rejectedOtherManagerPlan.value(QStringLiteral("instanceId")).toString(),
                 rejectedOtherManagerPlan.value(QStringLiteral("state")).toString(),
                 rejectedOtherManagerPlan.value(QStringLiteral("reason")).toString())))
        return 35;

    const auto verifyNpmPlanBlocked = [&](const QString &scenario, const QString &instanceKey,
                                          const QString &expectedReason) {
        const QVariantMap fixture = installNpmPlanFixture(scenario);
        if (fixture.isEmpty() || !clickNamed(window, QStringLiteral("softwareRow_0")))
            return false;
        const QString selectedId = fixture.value(instanceKey).toString();
        if (selectedId.isEmpty() || !selectNpmInstanceId(selectedId)
            || !window->setProperty("detailTabIndex", 3)
            || !activateButtonNamed(window, QStringLiteral("generateNpmGlobalUpdatePlanButton")))
            return false;
        const QVariantMap plan = currentNpmPlan();
        const QString constraint = plan.value(QStringLiteral("versionConstraint")).toString();
        return plan.value(QStringLiteral("state")).toString() == QStringLiteral("blocked")
            && plan.value(QStringLiteral("reasonCode")).toString() == expectedReason
            && (constraint.startsWith(QStringLiteral("未知"))
                || constraint.startsWith(QStringLiteral("未记录")))
            && !plan.value(QStringLiteral("executionAvailable")).toBool()
            && npmPlanRegistryCalls() == fixture.value(QStringLiteral("registryQueryCount")).toInt();
    };
    if (!assertCondition(verifyNpmPlanBlocked(QStringLiteral("missing"),
                QStringLiteral("secondInstanceId"), QStringLiteral("candidate_absent"))
            && verifyNpmPlanBlocked(QStringLiteral("identity_mismatch"),
                QStringLiteral("firstInstanceId"), QStringLiteral("candidate_identity_or_evidence_mismatch"))
            && verifyNpmPlanBlocked(QStringLiteral("source_mismatch"),
                QStringLiteral("firstInstanceId"), QStringLiteral("query_source_identity_mismatch"))
            && verifyNpmPlanBlocked(QStringLiteral("stale"),
                QStringLiteral("firstInstanceId"), QStringLiteral("candidate_expired"))
            && verifyNpmPlanBlocked(QStringLiteral("unknown_scope"),
                QStringLiteral("firstInstanceId"), QStringLiteral("user_scope_unverified")),
        QStringLiteral("a missing, mismatched, stale, or unknown-scope npm candidate was not blocked on the formal page")))
        return 35;

    const QVariantMap priorNpmRefreshFixture = installNpmPlanFixture(QStringLiteral("valid"));
    if (!assertCondition(!priorNpmRefreshFixture.isEmpty()
            && clickNamed(window, QStringLiteral("softwareRow_0"))
            && selectNpmInstanceId(priorNpmRefreshFixture.value(
                QStringLiteral("firstInstanceId")).toString())
            && window->setProperty("detailTabIndex", 3)
            && activateButtonNamed(window, QStringLiteral("generateNpmGlobalUpdatePlanButton"))
            && currentNpmPlan().value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete"),
        QStringLiteral("could not generate a current npm plan before snapshot refresh invalidation")))
        return 35;
    const QString priorNpmPlanRunId = currentNpmPlan().value(QStringLiteral("runId")).toString();
    const QVariantMap refreshedNpmFixture = installNpmPlanFixture(QStringLiteral("refresh"));
    if (!assertCondition(!refreshedNpmFixture.isEmpty()
            && refreshedNpmFixture.value(QStringLiteral("runId")).toString() != priorNpmPlanRunId
            && currentNpmPlan().value(QStringLiteral("state")).toString() == QStringLiteral("stale")
            && currentNpmPlan().value(QStringLiteral("reasonCode")).toString()
                == QStringLiteral("snapshot_or_selection_changed")
            && currentNpmPlan().value(QStringLiteral("runId")).toString() == priorNpmPlanRunId
            && currentNpmPlan().value(QStringLiteral("versionConstraint")).toString()
                .startsWith(QStringLiteral("未记录"))
            && softwareModel->property("completedRunId").toString()
                == refreshedNpmFixture.value(QStringLiteral("runId")).toString()
            && !QFileInfo::exists(npmPlanGuardLog),
        QStringLiteral("refreshing the npm snapshot kept an old plan current or invoked npm")))
        return 35;
    if (npmPlanPathWasSet)
        qputenv("PATH", npmPlanPreviousPath);
    else
        qunsetenv("PATH");
    if (npmPlanGuardLogWasSet)
        qputenv("NPM_GLOBAL_PLAN_GUARD_LOG", npmPlanPreviousGuardLog);
    else
        qunsetenv("NPM_GLOBAL_PLAN_GUARD_LOG");

    if (!assertCondition(clickNamed(window, QStringLiteral("navItem_updates")),
        QStringLiteral("the formal update page did not open for the T3 batch preflight scenario")))
        return 33;
    QVariantMap batchFixture;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel,
            "installBatchUpdatePreflightFixtureForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, batchFixture))
            && !batchFixture.isEmpty(),
        QStringLiteral("the isolated mixed-manager T3 fixture could not be installed")))
        return 33;

    const QString batchRunId = batchFixture.value(QStringLiteral("runId")).toString();
    const QString batchCaptureId = batchFixture.value(QStringLiteral("captureId")).toString();
    const QStringList selectedPacmanIds = batchFixture.value(
        QStringLiteral("pacmanInstanceIds")).toStringList();
    const QString selectedFlatpakId = batchFixture.value(
        QStringLiteral("flatpakInstanceId")).toString();
    const QString selectedUnsupportedId = batchFixture.value(
        QStringLiteral("unsupportedInstanceId")).toString();
    const bool resetVisibleInventory = QMetaObject::invokeMethod(softwareModel,
        "setFilterMode", Qt::DirectConnection, Q_ARG(int, 0))
        && QMetaObject::invokeMethod(softwareModel, "setSearchText", Qt::DirectConnection,
                                     Q_ARG(QString, QString{}));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    const bool homepageRouteOpened = clickNamed(window, QStringLiteral("navItem_workbench"));
    QQuickItem *homepageSelectAll = findItem(window->contentItem(),
        QStringLiteral("softwareSelectAllCheckbox"));
    const bool homepageSelectAllReady = homepageSelectAll
        && homepageSelectAll->isVisible() && homepageSelectAll->isEnabled();
    const QVariantMap visibleSelectionDiagnostics = softwareModel->property(
        "batchUpdateVisibleSelectionState").toMap();
    if (!assertCondition(resetVisibleInventory && homepageRouteOpened && homepageSelectAllReady,
        QStringLiteral("the formal homepage selector was unavailable: reset=%1 route=%2 item=%3 visible=%4 enabled=%5 scan=%6 rows=%7 selectable=%8 skipped=%9")
            .arg(resetVisibleInventory)
            .arg(homepageRouteOpened)
            .arg(homepageSelectAll != nullptr)
            .arg(homepageSelectAll ? homepageSelectAll->isVisible() : false)
            .arg(homepageSelectAll ? homepageSelectAll->isEnabled() : false)
            .arg(softwareModel->property("scanRunning").toBool())
            .arg(softwareModel->property("visibleCount").toInt())
            .arg(visibleSelectionDiagnostics.value(QStringLiteral("selectableCount")).toInt())
            .arg(visibleSelectionDiagnostics.value(QStringLiteral("skippedCount")).toInt())))
        return 33;
    const bool homepageSelectAllClicked = clickNamed(window,
        QStringLiteral("softwareSelectAllCheckbox"));
    if (!assertCondition(homepageSelectAllClicked,
        QStringLiteral("the formal homepage visible-instance selector did not receive a click")))
        return 33;
    const QStringList allVisibleBatchSelection = softwareModel->property(
        "batchUpdateSelection").toStringList();
    const QVariantMap allVisibleSelectionState = softwareModel->property(
        "batchUpdateVisibleSelectionState").toMap();
    if (!assertCondition(allVisibleSelectionState.value(
                QStringLiteral("allSelected")).toBool()
            && allVisibleBatchSelection.contains(selectedPacmanIds.value(0))
            && allVisibleBatchSelection.contains(selectedPacmanIds.value(1))
            && allVisibleBatchSelection.contains(selectedFlatpakId)
            && allVisibleBatchSelection.contains(selectedUnsupportedId)
            && clickNamed(window, QStringLiteral("softwareSelectAllCheckbox"))
            && softwareModel->property("batchUpdateSelection").toStringList().isEmpty()
            && clickNamed(window, QStringLiteral("navItem_updates")),
        QStringLiteral("homepage select-all did not select and clear the current visible Core instances")))
        return 33;
    const auto batchChoiceUiIndex = [softwareModel](const QString &instanceId) {
        const QVariantList rawChoices = softwareModel->property(
            "batchUpdateChoices").toList();
        QVector<QVariantMap> choices;
        for (const QVariant &value : rawChoices) {
            const QVariantMap row = value.toMap();
            if (row.value(QStringLiteral("manager")).toString()
                == QLatin1String("xdg-desktop"))
                continue;
            choices.push_back(row);
        }
        const auto rank = [](const QString &state) {
            return state == QLatin1String("candidate") ? 0
                : (state == QLatin1String("unknown") ? 1 : 2);
        };
        std::stable_sort(choices.begin(), choices.end(),
            [&rank](const QVariantMap &left, const QVariantMap &right) {
                const int leftRank = rank(left.value(QStringLiteral("checkState")).toString());
                const int rightRank = rank(right.value(QStringLiteral("checkState")).toString());
                if (leftRank != rightRank)
                    return leftRank < rightRank;
                return QString::compare(left.value(QStringLiteral("packageId")).toString(),
                                        right.value(QStringLiteral("packageId")).toString(),
                                        Qt::CaseInsensitive) < 0;
            });
        for (int index = 0; index < choices.size(); ++index) {
            if (choices.at(index).value(QStringLiteral("instanceId")).toString()
                == instanceId)
                return index;
        }
        return -1;
    };
    const auto setBatchChoiceThroughUi = [window, softwareModel, batchChoiceUiIndex](
            const QString &instanceId, bool selected) {
        const QStringList selection = softwareModel->property(
            "batchUpdateSelection").toStringList();
        if (selection.contains(instanceId) == selected)
            return true;
        const int index = batchChoiceUiIndex(instanceId);
        QQuickItem *choiceList = findItem(window->contentItem(),
            QStringLiteral("batchUpdateChoiceList"));
        if (index < 0 || !choiceList)
            return false;
        const qreal maximumContentY = qMax<qreal>(0.0,
            choiceList->property("contentHeight").toReal()
                - choiceList->property("height").toReal());
        choiceList->setProperty("contentY", qMin(maximumContentY, index * 28.0));
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        const QString checkboxName = QStringLiteral("batchUpdateChoiceCheckbox_%1")
            .arg(index);
        return clickNamed(window, checkboxName)
            && softwareModel->property("batchUpdateSelection").toStringList()
                .contains(instanceId) == selected;
    };
    const QVariantMap batchExecutionBefore = modelMap(softwareModel,
        "pacmanUpdateExecution");
    const int batchWorkerStartsBefore = pacmanWorkerStartCountForE2e(softwareModel);
    const int batchNotificationCallsBefore = notificationService.service().callCount();
    const int batchAuthorizationCallsBefore = authorizationCallCount(
        storageFailureBrokerDirectory);
    if (!assertCondition(batchRunId == softwareModel->property("completedRunId").toString()
            && !softwareModel->property("scanRunning").toBool()
            && selectedPacmanIds.size() == 2 && !selectedFlatpakId.isEmpty()
            && !selectedUnsupportedId.isEmpty()
            && setBatchChoiceThroughUi(selectedPacmanIds.at(0), true)
            && setBatchChoiceThroughUi(selectedPacmanIds.at(1), true)
            && setBatchChoiceThroughUi(selectedFlatpakId, true)
            && setBatchChoiceThroughUi(selectedUnsupportedId, true)
            && softwareModel->property("batchUpdateSelection").toStringList().size() == 4,
        QStringLiteral("the formal T3 page did not select the two pacman instances, Flatpak instance, and unsupported manager instance")))
        return 33;

    QVariantMap repeatedSelection;
    const bool repeatedSelectionInvoked = QMetaObject::invokeMethod(softwareModel,
        "setBatchUpdateInstanceSelected", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, repeatedSelection),
        Q_ARG(QString, selectedUnsupportedId), Q_ARG(bool, true));
    const QStringList fullBatchSelection = softwareModel->property(
        "batchUpdateSelection").toStringList();
    if (!assertCondition(repeatedSelectionInvoked
            && repeatedSelection.value(QStringLiteral("accepted")).toBool()
            && !repeatedSelection.value(QStringLiteral("changed")).toBool()
            && softwareModel->property("batchUpdateSelection").toStringList()
                == fullBatchSelection
            && fullBatchSelection.size() == 4
            && clickNamed(window, QStringLiteral("batchUpdatePreflightButton")),
        QStringLiteral("repeating a selected identity duplicated the T3 selection or the formal preflight action was unavailable")))
        return 33;

    const QVariantMap batchPreflight = softwareModel->property(
        "batchUpdatePreflight").toMap();
    const QVariantList batchItems = batchPreflight.value(QStringLiteral("items")).toList();
    QVariantMap pacmanBatchItem;
    QVariantMap flatpakBatchItem;
    QVariantMap unsupportedBatchItem;
    for (const QVariant &value : batchItems) {
        const QVariantMap item = value.toMap();
        const QString kind = item.value(QStringLiteral("unitKind")).toString();
        if (kind == QLatin1String("pacman_full_system_transaction"))
            pacmanBatchItem = item;
        else if (kind == QLatin1String("flatpak_instance"))
            flatpakBatchItem = item;
        else if (kind == QLatin1String("unsupported_manager"))
            unsupportedBatchItem = item;
    }
    const QVariantMap flatpakBatchPlan = flatpakBatchItem.value(
        QStringLiteral("plan")).toMap();
    QObject *batchResultText = findObject(window,
        QStringLiteral("batchUpdatePreflightResult"));
    const QVariantMap batchCandidateQueryStats = flatpakCandidateQueryStats(softwareModel);
    const QStringList pacmanBatchSelectedIds = pacmanBatchItem.value(
        QStringLiteral("selectedInstanceIds")).toStringList();
    const QString batchFailureDiagnostic = QStringLiteral(
        "the formal T3 mixed-batch result split pacman transactions, upgraded incomplete plans, or caused a query/authorization/notification/transaction side effect: preflight=%1 pacman=%2 flatpak=%3 unsupported=%4 queryStats=%5 authorizationCalls=%6/%7 notificationCalls=%8/%9 workerStartCalls=%10/%11 executionUnchanged=%12 workerStopped=%13 qml=%14")
        .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(batchPreflight))
            .toJson(QJsonDocument::Compact)))
        .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(pacmanBatchItem))
            .toJson(QJsonDocument::Compact)))
        .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(flatpakBatchItem))
            .toJson(QJsonDocument::Compact)))
        .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(unsupportedBatchItem))
            .toJson(QJsonDocument::Compact)))
        .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(batchCandidateQueryStats))
            .toJson(QJsonDocument::Compact)))
        .arg(authorizationCallCount(storageFailureBrokerDirectory))
        .arg(batchAuthorizationCallsBefore)
        .arg(notificationService.service().callCount())
        .arg(batchNotificationCallsBefore)
        .arg(pacmanWorkerStartCountForE2e(softwareModel))
        .arg(batchWorkerStartsBefore)
        .arg(modelMap(softwareModel, "pacmanUpdateExecution") == batchExecutionBefore)
        .arg(workerStoppedForE2e(softwareModel))
        .arg(batchResultText ? batchResultText->property("text").toString()
                             : QStringLiteral("<missing>"));
    if (!assertCondition(batchPreflight.value(QStringLiteral("state")).toString()
                == QStringLiteral("generated")
            && batchPreflight.value(QStringLiteral("current")).toBool()
            && batchPreflight.value(QStringLiteral("runId")).toString() == batchRunId
            && batchPreflight.value(QStringLiteral("captureId")).toString() == batchCaptureId
            && batchPreflight.value(QStringLiteral("selectedCount")).toInt() == 4
            && batchPreflight.value(QStringLiteral("unitCount")).toInt() == 3
            && batchItems.size() == 3
            && pacmanBatchItem.value(QStringLiteral("transactionScope")).toString()
                == QStringLiteral("full_system")
            && pacmanBatchSelectedIds.size() == 2
            && pacmanBatchSelectedIds.contains(selectedPacmanIds.at(0))
            && pacmanBatchSelectedIds.contains(selectedPacmanIds.at(1))
            && pacmanBatchItem.value(QStringLiteral("candidateCount")).toInt() == 2
            && pacmanBatchItem.value(QStringLiteral("candidatePackages")).toList().size() == 2
            && !pacmanBatchItem.value(QStringLiteral("executionAvailable")).toBool()
            && flatpakBatchPlan.value(QStringLiteral("state")).toString()
                == QStringLiteral("preview_incomplete")
            && flatpakBatchPlan.value(QStringLiteral("candidateFreshness")).toString()
                == QStringLiteral("unknown")
            && flatpakBatchItem.value(QStringLiteral("runId")).toString() == batchRunId
            && flatpakBatchItem.value(QStringLiteral("captureId")).toString() == batchCaptureId
            && !flatpakBatchItem.value(QStringLiteral("executionAvailable")).toBool()
            && unsupportedBatchItem.value(QStringLiteral("state")).toString()
                == QStringLiteral("not_supported")
            && !unsupportedBatchItem.value(QStringLiteral("planGenerated")).toBool()
            && !batchPreflight.value(QStringLiteral("executionAvailable")).toBool()
            && !batchPreflight.value(QStringLiteral("authorizationGranted")).toBool()
            && batchPreflight.value(QStringLiteral("approvalState")).toString()
                == QStringLiteral("not_requested")
            && !batchPreflight.value(QStringLiteral("dispatchStarted")).toBool()
            && batchResultText
            && batchResultText->property("text").toString()
                .contains(QStringLiteral("pacman 完整事务候选（2）"))
            && batchResultText->property("text").toString()
                .contains(QStringLiteral("计划不完整"))
            && batchResultText->property("text").toString()
                .contains(QStringLiteral("未接入计划"))
            && batchCandidateQueryStats.value(QStringLiteral("candidateQueryCalls")).toInt() == 0
            && batchWorkerStartsBefore >= 0
            && pacmanWorkerStartCountForE2e(softwareModel) == batchWorkerStartsBefore
            && authorizationCallCount(storageFailureBrokerDirectory)
                == batchAuthorizationCallsBefore
            && notificationService.service().callCount() == batchNotificationCallsBefore
            && modelMap(softwareModel, "pacmanUpdateExecution") == batchExecutionBefore
            && workerStoppedForE2e(softwareModel),
        batchFailureDiagnostic))
        return 33;

    const QString batchRequestId = batchPreflight.value(QStringLiteral("requestId")).toString();
    if (!assertCondition(setBatchChoiceThroughUi(selectedUnsupportedId, false)
            && softwareModel->property("batchUpdatePreflight").toMap()
                .value(QStringLiteral("state")).toString() == QStringLiteral("stale")
            && setBatchChoiceThroughUi(selectedUnsupportedId, true)
            && softwareModel->property("batchUpdatePreflight").toMap()
                .value(QStringLiteral("state")).toString() == QStringLiteral("stale")
            && clickNamed(window, QStringLiteral("batchUpdatePreflightButton")),
        QStringLiteral("changing and restoring the T3 selection left old per-item results current")))
        return 33;
    const QVariantMap regeneratedBatchPreflight = softwareModel->property(
        "batchUpdatePreflight").toMap();
    if (!assertCondition(regeneratedBatchPreflight.value(QStringLiteral("state")).toString()
                == QStringLiteral("generated")
            && regeneratedBatchPreflight.value(QStringLiteral("requestId")).toString()
                != batchRequestId
            && regeneratedBatchPreflight.value(QStringLiteral("current")).toBool(),
        QStringLiteral("the formal T3 page did not generate a new identity after selection changed")))
        return 33;

    const QString batchRunBeforeRefresh = regeneratedBatchPreflight.value(
        QStringLiteral("runId")).toString();
    QVariantMap refreshedBatchFixture;
    if (!assertCondition(QMetaObject::invokeMethod(softwareModel,
            "installBatchUpdatePreflightFixtureForE2e", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, refreshedBatchFixture))
            && !refreshedBatchFixture.isEmpty()
            && refreshedBatchFixture.value(QStringLiteral("runId")).toString()
                != batchRunBeforeRefresh,
        QStringLiteral("the T3 snapshot refresh did not replace the captured Run/Capture")))
        return 33;
    const QVariantMap invalidatedBatchPreflight = softwareModel->property(
        "batchUpdatePreflight").toMap();
    if (!assertCondition(invalidatedBatchPreflight.value(QStringLiteral("state")).toString()
                == QStringLiteral("stale")
            && !invalidatedBatchPreflight.value(QStringLiteral("current")).toBool()
            && invalidatedBatchPreflight.value(QStringLiteral("runId")).toString()
                == batchRunBeforeRefresh
            && softwareModel->property("completedRunId").toString()
                == refreshedBatchFixture.value(QStringLiteral("runId")).toString()
            && softwareModel->property("batchUpdateSelection").toStringList().size() == 4
            && flatpakCandidateQueryStats(softwareModel)
                .value(QStringLiteral("candidateQueryCalls")).toInt() == 0
            && authorizationCallCount(storageFailureBrokerDirectory)
                == batchAuthorizationCallsBefore
            && notificationService.service().callCount() == batchNotificationCallsBefore
            && pacmanWorkerStartCountForE2e(softwareModel) == batchWorkerStartsBefore
            && modelMap(softwareModel, "pacmanUpdateExecution") == batchExecutionBefore
            && workerStoppedForE2e(softwareModel),
        QStringLiteral("a snapshot refresh retained the prior T3 result as current or triggered an external operation")))
        return 33;

    window->resize(1672, 941);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    // A real Core snapshot replacement must refresh labels without losing
    // independent workbench edits. Reuse the existing batch -> homepage
    // Core fixture transition; do not add a query or new product entry.
    const bool detailBeforeOrbitRefresh = window->property("detailPanelOpen").toBool();
    const bool dismissedBeforeOrbitRefresh = window->property("detailPanelUserDismissed").toBool();
    window->setProperty("currentPageId", QStringLiteral("workbench"));
    window->setProperty("detailPanelUserDismissed", true);
    window->setProperty("detailPanelOpen", false);
    if (!assertCondition(QMetaObject::invokeMethod(window, "restoreDefaultOrbitLayout", Qt::DirectConnection)
            && waitUntil([window] { return !window->property("orbitReflowPending").toBool(); }),
        QStringLiteral("could not prepare workbench layout for Core refresh regression")))
        return 31;
    window->setProperty("selectedOrbitNodeIndex", 1);
    if (!assertCondition(QMetaObject::invokeMethod(window, "setSelectedOrbitScale", Qt::DirectConnection,
                         Q_ARG(QVariant, QVariant::fromValue(1.25)))
            && waitUntil([window] {
                QQuickItem *node = findItem(window->contentItem(), QStringLiteral("orbitNode_1"));
                return node && node->property("layoutScale").toDouble() == 1.25
                    && !window->property("orbitReflowPending").toBool();
            }), QStringLiteral("could not apply an actual workbench module edit before Core refresh")))
        return 31;
    QPointer<QQuickItem> orbitNodeBeforeRefresh = findItem(window->contentItem(), QStringLiteral("orbitNode_1"));
    const auto orbitEvidenceTextForRefresh = [window] {
        QStringList values;
        for (const QString &key : {QStringLiteral("agent"), QStringLiteral("pacman"),
                                  QStringLiteral("flatpak"), QStringLiteral("npm"),
                                  QStringLiteral("python"), QStringLiteral("mise"), QStringLiteral("rpm")}) {
            QQuickItem *label = findItem(window->contentItem(), QStringLiteral("orbitNodeSubtitle_") + key);
            values.push_back(label ? label->property("text").toString() : QStringLiteral("missing"));
        }
        return values.join(QLatin1Char('|'));
    };
    const QString orbitTextBeforeRefresh = orbitEvidenceTextForRefresh();
    const QString orbitRunBeforeRefresh = softwareModel->property("completedRunId").toString();
    const auto savedOrbitStateForRefresh = [window] {
        const QVariant value = window->property("savedOrbitPositions");
        return value.metaType() == QMetaType::fromType<QJSValue>()
            ? value.value<QJSValue>().toVariant().toMap() : value.toMap();
    };
    const QVariantMap orbitSavedBeforeRefresh = savedOrbitStateForRefresh();
    if (!assertCondition(orbitSavedBeforeRefresh.value(QStringLiteral("pacman")).toMap()
                .value(QStringLiteral("scale")).toDouble() == 1.25,
        QStringLiteral("the UI edit did not retain a usable saved-coordinate record")))
        return 31;
    QVariantMap homepageCategoryFixture;
    const bool homepageCategoryFixtureInstalled = QMetaObject::invokeMethod(softwareModel,
        "installHomepageCategoryFixtureForE2e", Qt::DirectConnection,
        Q_RETURN_ARG(QVariantMap, homepageCategoryFixture))
        && homepageCategoryFixture.value(QStringLiteral("candidateCount")).toInt() == 1
        && homepageCategoryFixture.value(QStringLiteral("cliCount")).toInt() == 1
        && homepageCategoryFixture.value(QStringLiteral("systemCount")).toInt() == 1
        && homepageCategoryFixture.value(QStringLiteral("desktopCount")).toInt() == 1
        && homepageCategoryFixture.value(QStringLiteral("npmCountLabel")).toString()
            == QStringLiteral("2")
        && homepageCategoryFixture.value(QStringLiteral("pnpmCountLabel")).toString()
            == QStringLiteral("0")
        && homepageCategoryFixture.value(QStringLiteral("bunCountLabel")).toString()
            == QStringLiteral("≥2")
        && homepageCategoryFixture.value(QStringLiteral("pipxCountLabel")).toString()
            == QStringLiteral("未知")
        && homepageCategoryFixture.value(QStringLiteral("uvCountLabel")).toString()
            == QStringLiteral("1");
    auto *homepageModel = qobject_cast<QAbstractItemModel *>(softwareModel);
    const int productCategoryRole = homepageModel
        ? homepageModel->roleNames().key(QByteArrayLiteral("productCategory"), -1) : -1;
    const int displayNameRole = homepageModel
        ? homepageModel->roleNames().key(QByteArrayLiteral("displayName"), -1) : -1;
    const int instanceIdRole = homepageModel
        ? homepageModel->roleNames().key(QByteArrayLiteral("instanceId"), -1) : -1;
    const bool homepageRouteReady = clickNamed(window, QStringLiteral("navItem_workbench"));
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QQuickItem *npmOrbitSummary = findItem(
        window->contentItem(), QStringLiteral("orbitNodeSubtitle_npm"));
    QQuickItem *pythonOrbitSummary = findItem(
        window->contentItem(), QStringLiteral("orbitNodeSubtitle_python"));
    const bool homepageCountSummariesPreserveEvidence = npmOrbitSummary && pythonOrbitSummary
        && npmOrbitSummary->property("text").toString()
            == QStringLiteral("npm 2 · pnpm 0\nBun ≥2 个包")
        && npmOrbitSummary->property("evidenceDetail").toString()
            == QStringLiteral("npm 2 个 · pnpm 0 个 · Bun ≥2 个")
        && pythonOrbitSummary->property("text").toString()
            == QStringLiteral("uv 1\npipx 未知")
        && pythonOrbitSummary->property("evidenceDetail").toString()
            == QStringLiteral("uv 1 个 · pipx 数量未知");
    if (!assertCondition(homepageCategoryFixtureInstalled && homepageRouteReady
                             && homepageCountSummariesPreserveEvidence,
        QStringLiteral("formal homepage manager summaries converted partial or unavailable sources into zero counts")))
        return 37;
    if (!assertCondition(waitUntil([window] {
                return findItem(window->contentItem(), QStringLiteral("orbitNode_1"))
                    && !window->property("orbitReflowPending").toBool();
            }), QStringLiteral("updated homepage modules did not finish layout")))
        return 37;
    QQuickItem *orbitNodeAfterRefresh = findItem(window->contentItem(), QStringLiteral("orbitNode_1"));
    const QString orbitTextAfterRefresh = orbitEvidenceTextForRefresh();
    qInfo().noquote() << "[WORKBENCH_CORE_COUNT_REFRESH]"
        << "recreated=" << (orbitNodeBeforeRefresh.data() != orbitNodeAfterRefresh)
        << "scale=" << orbitNodeAfterRefresh->property("layoutScale").toDouble()
        << "saved_scale=" << savedOrbitStateForRefresh().value(QStringLiteral("pacman")).toMap()
               .value(QStringLiteral("scale")).toDouble()
        << "before=" << orbitTextBeforeRefresh << "after=" << orbitTextAfterRefresh;
    if (!assertCondition(softwareModel->property("completedRunId").toString() != orbitRunBeforeRefresh
            && softwareModel->property("completedRunId").toString().startsWith(QStringLiteral("homepage-category-"))
            && orbitTextAfterRefresh != orbitTextBeforeRefresh
            && orbitNodeAfterRefresh->property("layoutScale").toDouble() == 1.25
            && savedOrbitStateForRefresh() == orbitSavedBeforeRefresh,
        QStringLiteral("new Core count evidence reset the independent workbench module edit")))
        return 37;
    // Inspect the rendered source marks against the current production map,
    // after a different Core snapshot has replaced the previous rows.
    for (int rowIndex = 0; homepageModel && rowIndex < homepageModel->rowCount(); ++rowIndex) {
        QVariantMap expectedRecord;
        QMetaObject::invokeMethod(softwareModel, "recordAt", Qt::DirectConnection,
            Q_RETURN_ARG(QVariantMap, expectedRecord), Q_ARG(int, rowIndex));
        const QString expectedInstance = expectedRecord.value(QStringLiteral("instanceId")).toString();
        const QString expectedManager = expectedRecord.value(QStringLiteral("identityManager")).toString();
        const QString expectedScope = expectedRecord.value(QStringLiteral("identityScope")).toString();
        QQuickItem *sourceRow = nullptr;
        if (!assertCondition(!expectedInstance.isEmpty() && !expectedManager.isEmpty()
                && waitUntil([&] {
                    sourceRow = findItem(window->contentItem(), QStringLiteral("softwareRow_%1").arg(rowIndex));
                    return sourceRow && sourceRow->property("instanceId").toString() == expectedInstance;
                }), QStringLiteral("current Core identity row was not projected into the homepage table")))
            return 37;
        QQuickItem *sourceMark = findItem(sourceRow, QStringLiteral("softwareRowSourceIdentity_%1").arg(rowIndex));
        qInfo().noquote() << "[HOMEPAGE_SOURCE_MARK]" << "row=" << rowIndex
            << "expected=" << expectedManager
            << "row_manager=" << sourceRow->property("identityManager").toString()
            << "mark_manager=" << (sourceMark ? sourceMark->property("managerId").toString() : QStringLiteral("missing"));
        if (!assertCondition(sourceMark && sourceMark->isVisible()
                && sourceRow->property("identityManager").toString() == expectedManager
                && sourceRow->property("identityScope").toString() == expectedScope
                && sourceMark->property("managerId").toString() == expectedManager,
            QStringLiteral("homepage source icon lost the current stable Core manager identity")))
            return 37;
    }
    QMetaObject::invokeMethod(window, "restoreDefaultOrbitLayout", Qt::DirectConnection);
    window->setProperty("detailPanelUserDismissed", dismissedBeforeOrbitRefresh);
    window->setProperty("detailPanelOpen", detailBeforeOrbitRefresh);

    const auto homepageFilterWorks = [&](int mode, const QString &name,
                                         const QString &category) {
        if (!clickNamed(window, QStringLiteral("softwareFilterButton_%1").arg(mode)))
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        return homepageModel && productCategoryRole >= 0
            && displayNameRole >= 0 && instanceIdRole >= 0
            && homepageModel->rowCount() == 1
            && !homepageModel->index(0, 0).data(instanceIdRole).toString().isEmpty()
            && homepageModel->index(0, 0).data(productCategoryRole).toString() == category
            && softwareModel->property("visibleCount").toInt() == 1
            && softwareModel->property("filterMode").toInt() == mode
            && homepageModel->index(0, 0).data(displayNameRole).toString() == name;
    };
    bool homepageUnclassifiedRecordRetained = false;
    if (homepageModel && productCategoryRole >= 0) {
        for (int row = 0; row < homepageModel->rowCount(); ++row) {
            if (homepageModel->index(row, 0).data(productCategoryRole).toString()
                == QStringLiteral("未分类")) {
                homepageUnclassifiedRecordRetained = true;
                break;
            }
        }
    }
    const bool homepageSemanticFiltersPass = homepageCategoryFixtureInstalled
        && homepageRouteReady
        && homepageFilterWorks(12, QStringLiteral("fixture-cli"), QStringLiteral("CLI 工具"))
        && homepageFilterWorks(13, QStringLiteral("fixture-cli"), QStringLiteral("CLI 工具"))
        && homepageFilterWorks(14, QStringLiteral("fixture-system-package"),
                               QStringLiteral("系统包与内核"))
        && homepageFilterWorks(2, QStringLiteral("fixture.desktop"),
                               QStringLiteral("桌面应用"))
        && QMetaObject::invokeMethod(softwareModel, "setFilterMode", Qt::DirectConnection,
                                     Q_ARG(int, 0))
        && homepageModel->rowCount() == 4
        && homepageUnclassifiedRecordRetained
        && softwareModel->property("recordCount").toInt() == 4;
    if (!assertCondition(homepageSemanticFiltersPass,
        QStringLiteral("the production SoftwareModel→Main.qml semantic filters did not use exact Core snapshot evidence")))
        return 36;

    window->close();
    qInfo().noquote() << "SOFTWAREMODEL_BROKER_E2E_PASS"
                      << "formal SoftwareModel → Core gate → worker → session Broker → Main.qml"
                      << "blocked/unknown/stale/reject/cancel/allow/compete/replay/crash/deny/unavailable"
                      << "B2/D2+ settings hierarchy, corrupt-store recovery, due/not-due/pause/authorization gates"
                      << "weekly catch-up merged once with durable occurrence identity; timezone follows system-local calendar"
                      << "homepage candidate/CLI/system/desktop semantic filters use captured Core identity"
                      << "all isolated; no system D-Bus, Polkit, pacman, or Omarchy command used";
    Q_UNUSED(application)
    Q_UNUSED(cancelFixture)
    Q_UNUSED(crashFixture)
    Q_UNUSED(deniedFixture)
    Q_UNUSED(unavailableFixture)
    return 0;
}
