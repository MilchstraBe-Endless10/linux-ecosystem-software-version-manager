#include "notification_history_store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLockFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <sys/types.h>
#include <unistd.h>

namespace ecosystem::core {
namespace {

constexpr auto kRecordsFile = "events.json";
constexpr auto kRetentionFile = "retention.json";
constexpr auto kLockFile = "notifications.lock";

bool privateDirectory(const QFileInfo &info)
{
    if (!info.exists() || !info.isDir() || info.isSymLink()
        || info.ownerId() != static_cast<uint>(::geteuid()))
        return false;
    const auto permissions = info.permissions();
    return !permissions.testFlag(QFileDevice::ReadGroup)
        && !permissions.testFlag(QFileDevice::WriteGroup)
        && !permissions.testFlag(QFileDevice::ExeGroup)
        && !permissions.testFlag(QFileDevice::ReadOther)
        && !permissions.testFlag(QFileDevice::WriteOther)
        && !permissions.testFlag(QFileDevice::ExeOther);
}

bool privateFile(const QFileInfo &info)
{
    if (!info.exists() || !info.isFile() || info.isSymLink()
        || info.ownerId() != static_cast<uint>(::geteuid()))
        return false;
    const auto permissions = info.permissions();
    return !permissions.testFlag(QFileDevice::ReadGroup)
        && !permissions.testFlag(QFileDevice::WriteGroup)
        && !permissions.testFlag(QFileDevice::ExeGroup)
        && !permissions.testFlag(QFileDevice::ReadOther)
        && !permissions.testFlag(QFileDevice::WriteOther)
        && !permissions.testFlag(QFileDevice::ExeOther);
}

QString recordsPath(const QString &directory)
{
    return QDir(directory).filePath(QString::fromLatin1(kRecordsFile));
}

QString retentionPath(const QString &directory)
{
    return QDir(directory).filePath(QString::fromLatin1(kRetentionFile));
}

QString lockPath(const QString &directory)
{
    return QDir(directory).filePath(QString::fromLatin1(kLockFile));
}

QString boundedText(QString value, qsizetype maximum)
{
    value.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    if (value.size() > maximum)
        value.truncate(maximum);
    return value;
}

QString eventTypeName(NotificationEventType type)
{
    switch (type) {
    case NotificationEventType::update_available: return QStringLiteral("update_available");
    case NotificationEventType::source_unavailable: return QStringLiteral("source_unavailable");
    case NotificationEventType::source_check_failed: return QStringLiteral("source_check_failed");
    case NotificationEventType::system_update_failed: return QStringLiteral("system_update_failed");
    case NotificationEventType::system_update_completed: return QStringLiteral("system_update_completed");
    case NotificationEventType::system_update_unknown: return QStringLiteral("system_update_unknown");
    }
    return QStringLiteral("unknown");
}

QString outcomeName(NotificationEventOutcome outcome)
{
    switch (outcome) {
    case NotificationEventOutcome::pending: return QStringLiteral("pending");
    case NotificationEventOutcome::failed: return QStringLiteral("failed");
    case NotificationEventOutcome::completed: return QStringLiteral("completed");
    case NotificationEventOutcome::unknown: return QStringLiteral("unknown");
    case NotificationEventOutcome::resolved: return QStringLiteral("resolved");
    }
    return QStringLiteral("unknown");
}

bool validEventId(const QString &eventId)
{
    static const QRegularExpression pattern(QStringLiteral("^[a-f0-9]{64}$"));
    return pattern.match(eventId).hasMatch();
}

bool resolvedExpired(const QJsonObject &record, const QDateTime &cutoffUtc)
{
    if (!record.value(QStringLiteral("resolved")).toBool(false))
        return false;
    const QDateTime resolvedAt = QDateTime::fromString(
        record.value(QStringLiteral("resolvedAtUtc")).toString(), Qt::ISODateWithMs).toUTC();
    return resolvedAt.isValid() && resolvedAt < cutoffUtc;
}

QJsonObject eventObject(const NotificationEvent &event)
{
    const QString outcome = outcomeName(event.outcome);
    const bool resolved = event.outcome == NotificationEventOutcome::completed;
    return {{QStringLiteral("eventId"), QString::fromStdString(event.event_id)},
            {QStringLiteral("eventType"), eventTypeName(event.type)},
            {QStringLiteral("sourceCategory"), QString::fromStdString(event.source_category)},
            {QStringLiteral("sourceId"), boundedText(QString::fromStdString(event.source_id), 128)},
            {QStringLiteral("querySourceIdentityId"), boundedText(
                QString::fromStdString(event.query_source_identity_id), 128)},
            {QStringLiteral("sourceName"), boundedText(QString::fromStdString(event.source_name), 256)},
            {QStringLiteral("instanceId"), boundedText(QString::fromStdString(event.instance_id), 256)},
            {QStringLiteral("softwareId"), boundedText(QString::fromStdString(event.software_id), 256)},
            {QStringLiteral("softwareName"), boundedText(QString::fromStdString(event.software_name), 256)},
            {QStringLiteral("currentVersion"), boundedText(QString::fromStdString(event.current_version), 128)},
            {QStringLiteral("candidateVersion"), boundedText(QString::fromStdString(event.candidate_version), 128)},
            {QStringLiteral("relatedRunId"), boundedText(QString::fromStdString(event.related_run_id), 128)},
            {QStringLiteral("occurredAtUtc"), boundedText(QString::fromStdString(event.occurred_at_utc), 64)},
            {QStringLiteral("lastSeenAtUtc"), boundedText(QString::fromStdString(event.occurred_at_utc), 64)},
            {QStringLiteral("summary"), QString::fromStdString(event.summary)},
            {QStringLiteral("outcome"), outcome},
            {QStringLiteral("read"), false},
            {QStringLiteral("pending"), event.pending},
            {QStringLiteral("resolved"), resolved},
            {QStringLiteral("resolvedAtUtc"), resolved
                ? boundedText(QString::fromStdString(event.occurred_at_utc), 64) : QString{}},
            {QStringLiteral("desktopDeliveryState"), QStringLiteral("not_attempted")},
            {QStringLiteral("desktopDeliveryReason"), QString{}},
            {QStringLiteral("desktopDeliveryAtUtc"), QString{}}};
}

} // namespace

NotificationHistoryStore::NotificationHistoryStore(QString directory)
    : m_directory(QDir::cleanPath(std::move(directory)))
{
}

bool NotificationHistoryStore::ensureDirectory(QString *error) const
{
    if (m_directory.isEmpty()) {
        if (error)
            *error = QStringLiteral("通知历史目录为空。");
        return false;
    }
    const QFileInfo before(m_directory);
    if (before.exists()) {
        if (!privateDirectory(before)) {
            if (error)
                *error = QStringLiteral("通知历史目录不是当前用户的私有目录。");
            return false;
        }
        return true;
    }
    if (!QDir().mkpath(m_directory)) {
        if (error)
            *error = QStringLiteral("无法创建本机通知历史目录。");
        return false;
    }
    QFile::setPermissions(m_directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                       | QFileDevice::ExeOwner);
    if (!privateDirectory(QFileInfo(m_directory))) {
        if (error)
            *error = QStringLiteral("新建的通知历史目录权限不满足私有存储要求。");
        return false;
    }
    return true;
}

bool NotificationHistoryStore::initialize(QString *error)
{
    if (!ensureDirectory(error))
        return false;
    QLockFile lock(lockPath(m_directory));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("无法取得通知历史跨实例锁。");
        return false;
    }
    if (!loadRetentionUnlocked(error))
        return false;
    QJsonArray records;
    if (!readRecordsUnlocked(&records, error))
        return false;
    const qsizetype originalCount = records.size();
    if (!applyRetentionUnlocked(&records, QDateTime::currentDateTimeUtc(), error))
        return false;
    if (records.size() != originalCount && !writeRecordsUnlocked(records, error))
        return false;
    m_initialized = true;
    return true;
}

bool NotificationHistoryStore::readRecordsUnlocked(QJsonArray *records, QString *error) const
{
    if (!records)
        return false;
    const QString path = recordsPath(m_directory);
    const QFileInfo info(path);
    if (!info.exists()) {
        *records = {};
        return true;
    }
    if (!privateFile(info)) {
        if (error)
            *error = QStringLiteral("通知历史文件不是当前用户的私有普通文件。");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法读取通知历史文件：%1").arg(file.errorString());
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
        if (error)
            *error = QStringLiteral("通知历史文件损坏，原文件已保留且未覆盖。");
        return false;
    }
    QSet<QString> seen;
    for (const QJsonValue &value : document.array()) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("eventId")).toString();
        if (!value.isObject() || !validEventId(id) || seen.contains(id)) {
            if (error)
                *error = QStringLiteral("通知历史包含无效或重复身份，原文件已保留。");
            return false;
        }
        seen.insert(id);
    }
    *records = document.array();
    return true;
}

bool NotificationHistoryStore::writeRecordsUnlocked(const QJsonArray &records,
                                                      QString *error) const
{
    const QString path = recordsPath(m_directory);
    const QFileInfo existing(path);
    if (existing.exists() && !privateFile(existing)) {
        if (error)
            *error = QStringLiteral("拒绝替换非私有通知历史文件。");
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法打开通知历史原子写入：%1").arg(file.errorString());
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = QJsonDocument(records).toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("通知历史未能完整原子保存：%1").arg(file.errorString());
        return false;
    }
    return true;
}

bool NotificationHistoryStore::loadRetentionUnlocked(QString *error)
{
    const QFileInfo info(retentionPath(m_directory));
    if (!info.exists()) {
        m_retentionDays = defaultRetentionDays();
        return writeRetentionUnlocked(error);
    }
    if (!privateFile(info)) {
        if (error)
            *error = QStringLiteral("通知保留设置不是当前用户的私有普通文件。");
        return false;
    }
    QFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("无法读取通知保留设置。");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    const QJsonValue value = document.object().value(QStringLiteral("retentionDays"));
    if (parseError.error != QJsonParseError::NoError || !document.isObject()
        || !value.isDouble() || value.toDouble() < 0
        || value.toDouble() > 2147483647.0
        || std::floor(value.toDouble()) != value.toDouble()) {
        if (error)
            *error = QStringLiteral("通知保留设置损坏；为避免误删，清理已停用。");
        return false;
    }
    m_retentionDays = static_cast<int>(value.toDouble());
    return true;
}

bool NotificationHistoryStore::writeRetentionUnlocked(QString *error) const
{
    const QString path = retentionPath(m_directory);
    const QFileInfo existing(path);
    if (existing.exists() && !privateFile(existing)) {
        if (error)
            *error = QStringLiteral("拒绝替换非私有通知保留设置。");
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法打开通知保留设置原子写入。");
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = QJsonDocument(QJsonObject{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("retentionDays"), m_retentionDays}})
        .toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("通知保留设置未能完整原子保存。");
        return false;
    }
    return true;
}

bool NotificationHistoryStore::applyRetentionUnlocked(QJsonArray *records,
                                                        const QDateTime &nowUtc,
                                                        QString *error) const
{
    Q_UNUSED(error);
    if (!records || m_retentionDays == 0)
        return true;
    const QDateTime cutoff = nowUtc.toUTC().addDays(-m_retentionDays);
    QJsonArray retained;
    for (const QJsonValue &value : *records) {
        const QJsonObject record = value.toObject();
        if (!resolvedExpired(record, cutoff))
            retained.append(record);
    }
    *records = retained;
    return true;
}

QJsonArray NotificationHistoryStore::records(QString *error) const
{
    if (!m_initialized || !ensureDirectory(error))
        return {};
    QLockFile lock(lockPath(m_directory));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("无法取得通知历史读取锁。");
        return {};
    }
    QJsonArray result;
    if (!readRecordsUnlocked(&result, error))
        return {};
    QVector<QJsonObject> ordered;
    ordered.reserve(result.size());
    for (const QJsonValue &value : result)
        ordered.push_back(value.toObject());
    std::sort(ordered.begin(), ordered.end(), [](const QJsonObject &left,
                                                  const QJsonObject &right) {
        return left.value(QStringLiteral("occurredAtUtc")).toString()
            > right.value(QStringLiteral("occurredAtUtc")).toString();
    });
    QJsonArray sorted;
    for (const QJsonObject &object : ordered)
        sorted.append(object);
    return sorted;
}

bool NotificationHistoryStore::reconcile(const NotificationReconciliation &observation,
                                         const QDateTime &nowUtc, QString *error,
                                         QStringList *insertedEventIds)
{
    if (insertedEventIds)
        insertedEventIds->clear();
    if (!m_initialized || !ensureDirectory(error))
        return false;
    QLockFile lock(lockPath(m_directory));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("无法取得通知历史写入锁。");
        return false;
    }
    if (!loadRetentionUnlocked(error))
        return false;
    QJsonArray loaded;
    if (!readRecordsUnlocked(&loaded, error))
        return false;
    QHash<QString, int> indexById;
    QStringList inserted;
    for (int i = 0; i < loaded.size(); ++i)
        indexById.insert(loaded[i].toObject().value(QStringLiteral("eventId")).toString(), i);

    QSet<QString> currentIds;
    for (const NotificationEvent &event : observation.events) {
        if (!validEventId(QString::fromStdString(event.event_id))) {
            if (error)
                *error = QStringLiteral("Core 通知事件身份无效；本轮没有写入。");
            return false;
        }
        QJsonObject item = eventObject(event);
        const QString id = item.value(QStringLiteral("eventId")).toString();
        currentIds.insert(id);
        if (indexById.contains(id)) {
            item = loaded[indexById.value(id)].toObject();
            item.insert(QStringLiteral("lastSeenAtUtc"),
                        nowUtc.toUTC().toString(Qt::ISODateWithMs));
            item.insert(QStringLiteral("relatedRunId"),
                        QString::fromStdString(event.related_run_id));
            item.insert(QStringLiteral("pending"), event.pending);
            const bool resolved = event.outcome == NotificationEventOutcome::completed;
            item.insert(QStringLiteral("resolved"), resolved);
            item.insert(QStringLiteral("resolvedAtUtc"), resolved
                ? nowUtc.toUTC().toString(Qt::ISODateWithMs) : QString{});
            item.insert(QStringLiteral("outcome"), outcomeName(event.outcome));
            loaded[indexById.value(id)] = item;
        } else {
            indexById.insert(id, loaded.size());
            loaded.append(item);
            inserted.push_back(id);
        }
    }

    QSet<QString> confirmedInstances;
    for (const std::string &id : observation.confirmed_instance_ids)
        confirmedInstances.insert(QString::fromStdString(id));
    QSet<QString> confirmedSources;
    for (const std::string &id : observation.confirmed_source_ids)
        confirmedSources.insert(QString::fromStdString(id));
    const QString now = nowUtc.toUTC().toString(Qt::ISODateWithMs);
    for (int i = 0; i < loaded.size(); ++i) {
        QJsonObject item = loaded[i].toObject();
        if (item.value(QStringLiteral("resolved")).toBool())
            continue;
        const QString type = item.value(QStringLiteral("eventType")).toString();
        const QString instance = item.value(QStringLiteral("instanceId")).toString();
        const QString source = item.value(QStringLiteral("sourceId")).toString();
        const bool confirmed = type == QStringLiteral("update_available")
            ? confirmedInstances.contains(instance) && !currentIds.contains(
                item.value(QStringLiteral("eventId")).toString())
            : (type == QStringLiteral("source_unavailable")
                || type == QStringLiteral("source_check_failed"))
                && confirmedSources.contains(source);
        if (confirmed) {
            item.insert(QStringLiteral("pending"), false);
            item.insert(QStringLiteral("resolved"), true);
            item.insert(QStringLiteral("resolvedAtUtc"), now);
            item.insert(QStringLiteral("outcome"), type == QStringLiteral("update_available")
                ? QStringLiteral("resolved") : QStringLiteral("completed"));
            loaded[i] = item;
        }
    }

    if (!applyRetentionUnlocked(&loaded, nowUtc, error))
        return false;
    if (!writeRecordsUnlocked(loaded, error))
        return false;
    if (insertedEventIds)
        *insertedEventIds = inserted;
    return true;
}

bool NotificationHistoryStore::updateDesktopNotificationDelivery(
    const QStringList &eventIds, const QString &state, const QString &reason,
    const QDateTime &nowUtc, const QString &expectedState, QString *error)
{
    static const QSet<QString> finalStates{
        QStringLiteral("accepted"), QStringLiteral("service_unavailable"),
        QStringLiteral("request_failed"), QStringLiteral("outcome_unknown"),
        QStringLiteral("suppressed_disabled"), QStringLiteral("suppressed_dnd"),
        QStringLiteral("silent_policy"), QStringLiteral("suppressed_rule_conflict")};
    if (!m_initialized || eventIds.isEmpty()
        || (state != QStringLiteral("attempting") && !finalStates.contains(state))
        || expectedState.isEmpty() || !ensureDirectory(error)) {
        if (error && error->isEmpty())
            *error = QStringLiteral("桌面通知投递状态或事件身份无效。");
        return false;
    }
    QSet<QString> uniqueIds;
    for (const QString &eventId : eventIds) {
        if (!validEventId(eventId) || uniqueIds.contains(eventId)) {
            if (error)
                *error = QStringLiteral("桌面通知投递包含无效或重复事件身份。");
            return false;
        }
        uniqueIds.insert(eventId);
    }

    QLockFile lock(lockPath(m_directory));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("无法取得桌面通知投递状态锁。");
        return false;
    }
    QJsonArray loaded;
    if (!readRecordsUnlocked(&loaded, error))
        return false;
    QHash<QString, int> indexById;
    for (int i = 0; i < loaded.size(); ++i)
        indexById.insert(loaded[i].toObject().value(QStringLiteral("eventId")).toString(), i);
    for (const QString &eventId : eventIds) {
        if (!indexById.contains(eventId)) {
            if (error)
                *error = QStringLiteral("桌面通知事件已不存在；没有使用内存旧记录。");
            return false;
        }
        const QJsonObject item = loaded[indexById.value(eventId)].toObject();
        if (item.value(QStringLiteral("desktopDeliveryState")).toString() != expectedState) {
            if (error)
                *error = QStringLiteral("桌面通知事件已被其他投递尝试处理；不会重复投递。");
            return false;
        }
    }

    const QString boundedReason = boundedText(reason, 160);
    const QString timestamp = nowUtc.toUTC().toString(Qt::ISODateWithMs);
    for (const QString &eventId : eventIds) {
        QJsonObject item = loaded[indexById.value(eventId)].toObject();
        item.insert(QStringLiteral("desktopDeliveryState"), state);
        item.insert(QStringLiteral("desktopDeliveryReason"), boundedReason);
        item.insert(QStringLiteral("desktopDeliveryAtUtc"), timestamp);
        loaded[indexById.value(eventId)] = item;
    }
    return writeRecordsUnlocked(loaded, error);
}

bool NotificationHistoryStore::claimDesktopNotificationDelivery(
    const QStringList &eventIds, const QDateTime &nowUtc, QString *error)
{
    return updateDesktopNotificationDelivery(eventIds, QStringLiteral("attempting"),
        QStringLiteral("通知请求已开始；如应用中断，结果不自动重放。"), nowUtc,
        QStringLiteral("not_attempted"), error);
}

bool NotificationHistoryStore::finishDesktopNotificationDelivery(
    const QStringList &eventIds, const QString &state, const QString &reason,
    const QDateTime &nowUtc, QString *error)
{
    return updateDesktopNotificationDelivery(eventIds, state, reason, nowUtc,
        QStringLiteral("attempting"), error);
}

bool NotificationHistoryStore::suppressDesktopNotificationDelivery(
    const QStringList &eventIds, const QString &state, const QString &reason,
    const QDateTime &nowUtc, QString *error)
{
    if (state != QStringLiteral("suppressed_disabled")
        && state != QStringLiteral("suppressed_dnd")
        && state != QStringLiteral("silent_policy")
        && state != QStringLiteral("suppressed_rule_conflict")) {
        if (error)
            *error = QStringLiteral("桌面通知抑制状态无效。");
        return false;
    }
    return updateDesktopNotificationDelivery(eventIds, state, reason, nowUtc,
        QStringLiteral("not_attempted"), error);
}

bool NotificationHistoryStore::markRead(const QString &eventId, bool read, QString *error)
{
    if (!m_initialized || !validEventId(eventId) || !ensureDirectory(error))
        return false;
    QLockFile lock(lockPath(m_directory));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("无法取得通知历史写入锁。");
        return false;
    }
    QJsonArray loaded;
    if (!readRecordsUnlocked(&loaded, error))
        return false;
    bool found = false;
    for (int i = 0; i < loaded.size(); ++i) {
        QJsonObject item = loaded[i].toObject();
        if (item.value(QStringLiteral("eventId")).toString() == eventId) {
            item.insert(QStringLiteral("read"), read);
            loaded[i] = item;
            found = true;
            break;
        }
    }
    if (!found) {
        if (error)
            *error = QStringLiteral("通知事件已不存在；没有更新旧的内存记录。");
        return false;
    }
    return writeRecordsUnlocked(loaded, error);
}

bool NotificationHistoryStore::setRetentionDays(int days, const QDateTime &nowUtc,
                                                 QString *error)
{
    if (days < 0 || !m_initialized || !ensureDirectory(error))
        return false;
    QLockFile lock(lockPath(m_directory));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("无法取得通知保留设置写入锁。");
        return false;
    }
    const int previous = m_retentionDays;
    m_retentionDays = days;
    if (!writeRetentionUnlocked(error)) {
        m_retentionDays = previous;
        return false;
    }
    QJsonArray loaded;
    if (!readRecordsUnlocked(&loaded, error))
        return false;
    if (!applyRetentionUnlocked(&loaded, nowUtc, error))
        return false;
    return writeRecordsUnlocked(loaded, error);
}

} // namespace ecosystem::core
