#include "pacman_update_history_store.hpp"

#include "pacman_update_execution.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <sys/types.h>
#include <unistd.h>

namespace ecosystem::inventory::pacman {
namespace {

constexpr auto kTasksDirectory = "tasks";
constexpr auto kLockFile = "history.lock";
constexpr auto kRetentionSettingsFile = "retention.json";
constexpr qsizetype kMaximumOutputBytes = 128 * 1024;

QString taskPath(const QString &directory, const QString &taskId)
{
    return QDir(directory).filePath(QStringLiteral("%1/%2.json")
        .arg(QString::fromLatin1(kTasksDirectory), taskId));
}

bool validTaskId(const QString &taskId)
{
    static const QRegularExpression pattern(
        QStringLiteral(R"(^[a-z0-9][a-z0-9-]{0,127}$)"));
    return pattern.match(taskId).hasMatch();
}

bool privateOwnedDirectory(const QString &path)
{
    const QFileInfo info(path);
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

bool trustedRecordFile(const QFileInfo &info)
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

QJsonArray outputLines(const QJsonObject &record)
{
    return record.value(QStringLiteral("diagnosticLog")).toObject()
        .value(QStringLiteral("output")).toArray();
}

qint64 diagnosticSize(const QJsonObject &record)
{
    return QJsonDocument(outputLines(record)).toJson(QJsonDocument::Compact).size();
}

bool resolvedSummary(const QJsonObject &record)
{
    if (!record.value(QStringLiteral("resolved")).toBool(false))
        return false;
    const QString state = record.value(QStringLiteral("taskState")).toString();
    return state != QStringLiteral("execution_starting")
        && state != QStringLiteral("execution_running")
        && state != QStringLiteral("execution_succeeded")
        && state != QStringLiteral("verification_running")
        && state != QStringLiteral("partially_verified")
        && state != QStringLiteral("outcome_unknown")
        && state != QStringLiteral("verification_unknown")
        && state != QStringLiteral("verification_cancelled")
        && state != QStringLiteral("not_verified");
}

bool validRetentionSettings(const PacmanUpdateHistoryRetentionSettings &settings)
{
    return settings.taskSummaryRetentionDays >= 0
        && settings.diagnosticRetentionDays >= 1
        && settings.diagnosticCapacityBytes >= 0
        && settings.diagnosticCapacityBytes
            <= PacmanUpdateHistoryStore::maximumDiagnosticBytes();
}

QString retentionSettingsPath(const QString &directory)
{
    return QDir(directory).filePath(QString::fromLatin1(kRetentionSettingsFile));
}

QJsonObject retentionSettingsObject(
    const PacmanUpdateHistoryRetentionSettings &settings)
{
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("taskSummaryRetentionDays"), settings.taskSummaryRetentionDays},
            {QStringLiteral("diagnosticRetentionDays"), settings.diagnosticRetentionDays},
            {QStringLiteral("diagnosticCapacityBytes"),
             static_cast<double>(settings.diagnosticCapacityBytes)}};
}

QDateTime recordTime(const QJsonObject &record, const QString &key)
{
    return QDateTime::fromString(record.value(key).toString(), Qt::ISODateWithMs)
        .toUTC();
}

QJsonValue sanitizeStrings(const QJsonValue &value)
{
    if (value.isString())
        return sanitize_system_update_output(value.toString());
    if (value.isArray()) {
        QJsonArray result;
        for (const QJsonValue &item : value.toArray())
            result.append(sanitizeStrings(item));
        return result;
    }
    if (value.isObject()) {
        QJsonObject result;
        const QJsonObject object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it)
            result.insert(it.key(), sanitizeStrings(it.value()));
        return result;
    }
    return value;
}

bool writeObjectAtomically(const QString &path, const QJsonObject &record,
                           QString *error)
{
    const QFileInfo existing(path);
    if (existing.exists() && !trustedRecordFile(existing)) {
        if (error)
            *error = QStringLiteral("任务留痕文件不是当前用户的私有普通文件。");
        return false;
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法打开任务留痕原子写入：%1")
                .arg(file.errorString());
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = QJsonDocument(record).toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("任务摘要未能完整原子保存：%1")
                .arg(file.errorString());
        return false;
    }
    return true;
}

void clearDiagnostics(QJsonObject *record, const QString &status,
                      const QDateTime &nowUtc)
{
    QJsonObject diagnostics = record->value(QStringLiteral("diagnosticLog")).toObject();
    diagnostics.insert(QStringLiteral("output"), QJsonArray{});
    diagnostics.insert(QStringLiteral("status"), status);
    diagnostics.insert(QStringLiteral("clearedAtUtc"),
                       nowUtc.toUTC().toString(Qt::ISODateWithMs));
    record->insert(QStringLiteral("diagnosticLog"), diagnostics);
}

QJsonObject sanitizeRecord(QJsonObject record)
{
    QJsonObject diagnostics = record.value(QStringLiteral("diagnosticLog")).toObject();
    QJsonArray lines = diagnostics.value(QStringLiteral("output")).toArray();
    QJsonArray safeLines;
    qsizetype outputBytes = 0;
    bool truncated = diagnostics.value(QStringLiteral("truncated")).toBool(false);
    for (const QJsonValue &lineValue : lines) {
        if (!lineValue.isString())
            continue;
        const QString safe = sanitize_system_update_output(lineValue.toString());
        const QByteArray encoded = safe.toUtf8();
        if (outputBytes + encoded.size() > kMaximumOutputBytes) {
            truncated = true;
            break;
        }
        safeLines.append(safe);
        outputBytes += encoded.size();
    }
    if (truncated && (safeLines.isEmpty()
        || safeLines.last().toString() != QStringLiteral("[output truncated at 128 KiB]")))
        safeLines.append(QStringLiteral("[output truncated at 128 KiB]"));
    diagnostics.insert(QStringLiteral("output"), safeLines);
    diagnostics.insert(QStringLiteral("truncated"), truncated);
    record.insert(QStringLiteral("diagnosticLog"), diagnostics);
    return sanitizeStrings(record).toObject();
}

} // namespace

PacmanUpdateHistoryStore::PacmanUpdateHistoryStore(QString directory)
    : m_directory(QDir::cleanPath(std::move(directory)))
{
}

bool PacmanUpdateHistoryStore::ensureDirectory(QString *error) const
{
    if (m_directory.isEmpty() || !QDir().mkpath(m_directory)) {
        if (error)
            *error = QStringLiteral("无法创建本机任务留痕目录。");
        return false;
    }
    QFileInfo info(m_directory);
    if (!info.exists() || !info.isDir() || info.isSymLink()
        || info.ownerId() != static_cast<uint>(::geteuid())) {
        if (error)
            *error = QStringLiteral("本机任务留痕目录所有者或类型不可信。");
        return false;
    }
    if (!QFile::setPermissions(m_directory, QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
        || !privateOwnedDirectory(m_directory)) {
        if (error)
            *error = QStringLiteral("无法将本机任务留痕目录限制为当前用户私有。");
        return false;
    }

    const QString tasks = QDir(m_directory).filePath(QString::fromLatin1(kTasksDirectory));
    if (!QDir().mkpath(tasks)) {
        if (error)
            *error = QStringLiteral("无法创建任务摘要子目录。");
        return false;
    }
    const QFileInfo taskInfo(tasks);
    if (!taskInfo.exists() || !taskInfo.isDir() || taskInfo.isSymLink()
        || taskInfo.ownerId() != static_cast<uint>(::geteuid())
        || !QFile::setPermissions(tasks, QFileDevice::ReadOwner
                | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
        || !privateOwnedDirectory(tasks)) {
        if (error)
            *error = QStringLiteral("任务摘要子目录权限或所有者不可信。");
        return false;
    }
    return true;
}

bool PacmanUpdateHistoryStore::initialize(QString *error)
{
    if (!ensureDirectory(error))
        return false;
    QLockFile lock(QDir(m_directory).filePath(QString::fromLatin1(kLockFile)));
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("任务留痕正在被另一个应用实例更新。");
        return false;
    }
    if (!loadRetentionSettingsUnlocked(error))
        return false;
    m_initialized = true;
    if (!applyRetentionUnlocked(QDateTime::currentDateTimeUtc(), error)) {
        m_initialized = false;
        return false;
    }
    return true;
}

bool PacmanUpdateHistoryStore::loadRetentionSettingsUnlocked(QString *error)
{
    const QString path = retentionSettingsPath(m_directory);
    const QFileInfo info(path);
    if (!info.exists()) {
        m_retentionSettings = {};
        return writeRetentionSettingsUnlocked(error);
    }
    if (!trustedRecordFile(info)) {
        if (error)
            *error = QStringLiteral("保留设置文件不是当前用户的私有普通文件；保留原文件并拒绝启用历史存储。");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("保留设置文件不可读；保留现有文件并拒绝启用历史存储。");
        return false;
    }
    const QByteArray bytes = file.read(64 * 1024 + 1);
    if (bytes.size() > 64 * 1024) {
        if (error)
            *error = QStringLiteral("保留设置文件超出安全读取上限；拒绝覆盖。");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QStringLiteral("保留设置文件格式损坏；保留原文件并拒绝启用历史存储。");
        return false;
    }
    const QJsonObject object = document.object();
    const QJsonValue summaryDays = object.value(QStringLiteral("taskSummaryRetentionDays"));
    const QJsonValue diagnosticDays = object.value(QStringLiteral("diagnosticRetentionDays"));
    const QJsonValue capacityBytes = object.value(QStringLiteral("diagnosticCapacityBytes"));
    if (object.value(QStringLiteral("schemaVersion")).toInt(-1) != 1
        || !summaryDays.isDouble() || !diagnosticDays.isDouble() || !capacityBytes.isDouble()
        || std::floor(summaryDays.toDouble()) != summaryDays.toDouble()
        || std::floor(diagnosticDays.toDouble()) != diagnosticDays.toDouble()
        || std::floor(capacityBytes.toDouble()) != capacityBytes.toDouble()
        || summaryDays.toDouble() < 0
        || summaryDays.toDouble() > std::numeric_limits<int>::max()
        || diagnosticDays.toDouble() < 1
        || diagnosticDays.toDouble() > std::numeric_limits<int>::max()
        || capacityBytes.toDouble() < 0
        || capacityBytes.toDouble() > maximumDiagnosticBytes()) {
        if (error)
            *error = QStringLiteral("保留设置值不在 PRD 允许范围内；保留原文件并拒绝启用历史存储。");
        return false;
    }
    m_retentionSettings = {
        static_cast<int>(summaryDays.toDouble()),
        static_cast<int>(diagnosticDays.toDouble()),
        static_cast<qint64>(capacityBytes.toDouble())};
    return validRetentionSettings(m_retentionSettings);
}

bool PacmanUpdateHistoryStore::writeRetentionSettingsUnlocked(QString *error) const
{
    QJsonObject object = retentionSettingsObject(m_retentionSettings);
    const QString path = retentionSettingsPath(m_directory);
    const QFileInfo existing(path);
    if ((existing.exists() || existing.isSymLink()) && !trustedRecordFile(existing)) {
        if (error)
            *error = QStringLiteral("保留设置文件不是当前用户的私有普通文件；拒绝覆盖。");
        return false;
    }
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法原子写入历史保留设置：%1").arg(file.errorString());
        return false;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("历史保留设置未能完整原子保存：%1")
                .arg(file.errorString());
        return false;
    }
    return true;
}

PacmanUpdateHistoryRetentionSettings PacmanUpdateHistoryStore::retentionSettings() const
{
    return m_retentionSettings;
}

bool PacmanUpdateHistoryStore::setRetentionSettings(
    const PacmanUpdateHistoryRetentionSettings &settings, QString *error)
{
    if (!m_initialized) {
        if (error)
            *error = QStringLiteral("任务留痕存储尚未初始化；保留设置未更改。");
        return false;
    }
    if (!validRetentionSettings(settings)) {
        if (error)
            *error = QStringLiteral("保留设置值无效；允许任务摘要自定义天数或永久保留，诊断日志期限为正数且容量不超过 1 GiB。");
        return false;
    }
    QLockFile lock(QDir(m_directory).filePath(QString::fromLatin1(kLockFile)));
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("任务留痕正在被另一个应用实例更新；保留设置未更改。");
        return false;
    }
    const auto previous = m_retentionSettings;
    m_retentionSettings = settings;
    if (!writeRetentionSettingsUnlocked(error)) {
        m_retentionSettings = previous;
        return false;
    }
    return applyRetentionUnlocked(QDateTime::currentDateTimeUtc(), error);
}

QJsonArray PacmanUpdateHistoryStore::records(QString *error) const
{
    if (!m_initialized) {
        if (error)
            *error = QStringLiteral("任务留痕存储尚未初始化。");
        return {};
    }
    QLockFile lock(QDir(m_directory).filePath(QString::fromLatin1(kLockFile)));
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("任务留痕正在被另一个应用实例读取或更新。");
        return {};
    }
    QJsonArray loaded;
    if (!readRecordsUnlocked(&loaded, error))
        return {};
    QList<QJsonObject> sorted;
    for (const QJsonValue &value : loaded)
        sorted.push_back(value.toObject());
    std::sort(sorted.begin(), sorted.end(), [](const QJsonObject &left,
                                               const QJsonObject &right) {
        return recordTime(left, QStringLiteral("createdAtUtc"))
            > recordTime(right, QStringLiteral("createdAtUtc"));
    });
    QJsonArray result;
    for (const QJsonObject &record : sorted)
        result.append(record);
    return result;
}

bool PacmanUpdateHistoryStore::upsert(QJsonObject &record, QString *error)
{
    return upsertWithLock(record, false, error);
}

bool PacmanUpdateHistoryStore::upsertForExecutionStart(QJsonObject &record,
                                                        QString *error)
{
    return upsertWithLock(record, true, error);
}

bool PacmanUpdateHistoryStore::upsertWithLock(QJsonObject &record,
                                               bool executionStart,
                                               QString *error)
{
    if (!m_initialized) {
        if (error)
            *error = QStringLiteral("任务留痕存储不可用；事务不能启动。");
        return false;
    }
    const QString taskId = record.value(QStringLiteral("taskId")).toString();
    if (!validTaskId(taskId)) {
        if (error)
            *error = QStringLiteral("任务留痕标识无效。");
        return false;
    }

    QLockFile lock(QDir(m_directory).filePath(QString::fromLatin1(kLockFile)));
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("任务留痕正在被另一个应用实例更新。");
        return false;
    }
    const QDateTime nowUtc = QDateTime::currentDateTimeUtc();
    if (!applyRetentionUnlocked(nowUtc, error))
        return false;

    QJsonArray currentRecords;
    if (!readRecordsUnlocked(&currentRecords, error))
        return false;
    int existingIndex = -1;
    for (qsizetype index = 0; index < currentRecords.size(); ++index) {
        const QJsonValue value = currentRecords.at(index);
        const QJsonObject existing = value.toObject();
        if (existing.value(QStringLiteral("taskId")).toString() != taskId)
            continue;
        const bool sameIdentity = existing.value(QStringLiteral("runId"))
                == record.value(QStringLiteral("runId"))
            && existing.value(QStringLiteral("planFingerprint"))
                == record.value(QStringLiteral("planFingerprint"))
            && existing.value(QStringLiteral("preflightId"))
                == record.value(QStringLiteral("preflightId"));
        if (!sameIdentity) {
            if (error)
                *error = QStringLiteral("稳定任务标识已绑定到不同的运行计划；拒绝混合记录。");
            return false;
        }
        existingIndex = static_cast<int>(index);
        break;
    }

    qint64 protectedBytes = 0;
    for (const QJsonValue &value : currentRecords) {
        const QJsonObject existing = value.toObject();
        if (!resolvedSummary(existing))
            protectedBytes += diagnosticSize(existing);
    }
    if (executionStart && existingIndex < 0
        && m_retentionSettings.diagnosticCapacityBytes > 0
        && protectedBytes >= m_retentionSettings.diagnosticCapacityBytes) {
        m_diagnosticCapacityLimited = true;
        if (error)
            *error = QStringLiteral("受保护的未完成或待核实任务已占满诊断容量；未请求授权，未启动新事务。");
        return false;
    }

    record = sanitizeRecord(std::move(record));
    const QJsonObject previousRecord = existingIndex >= 0
        ? currentRecords.at(existingIndex).toObject() : QJsonObject{};
    const qint64 replacingBytes = existingIndex >= 0
        ? diagnosticSize(previousRecord) : qint64{0};
    qint64 totalBytes = 0;
    for (const QJsonValue &value : currentRecords)
        totalBytes += diagnosticSize(value.toObject());
    totalBytes -= replacingBytes;

    qint64 newBytes = diagnosticSize(record);
    bool diagnosticsLimited = false;
    const qint64 capacity = m_retentionSettings.diagnosticCapacityBytes;
    if (capacity == 0 && newBytes > 0) {
        if (existingIndex >= 0 && !resolvedSummary(previousRecord)
            && diagnosticSize(previousRecord) > 0) {
            QJsonObject diagnostics = previousRecord
                .value(QStringLiteral("diagnosticLog")).toObject();
            diagnostics.insert(QStringLiteral("status"), QStringLiteral("capacity_limited"));
            diagnostics.insert(QStringLiteral("truncated"), true);
            record.insert(QStringLiteral("diagnosticLog"), diagnostics);
            QJsonObject continuity = record.value(QStringLiteral("logContinuity")).toObject();
            continuity.insert(QStringLiteral("continuous"), false);
            record.insert(QStringLiteral("logContinuity"), continuity);
            newBytes = diagnosticSize(record);
        } else {
            clearDiagnostics(&record, QStringLiteral("capacity_limited"), nowUtc);
            QJsonObject diagnostics = record.value(QStringLiteral("diagnosticLog")).toObject();
            diagnostics.insert(QStringLiteral("truncated"), true);
            record.insert(QStringLiteral("diagnosticLog"), diagnostics);
            newBytes = 0;
        }
        diagnosticsLimited = true;
    }
    if (totalBytes + newBytes > capacity) {
        QList<QJsonObject> pruneCandidates;
        for (const QJsonValue &value : currentRecords) {
            QJsonObject candidate = value.toObject();
            if (candidate.value(QStringLiteral("taskId")).toString() != taskId
                && resolvedSummary(candidate) && diagnosticSize(candidate) > 0)
                pruneCandidates.push_back(candidate);
        }
        std::sort(pruneCandidates.begin(), pruneCandidates.end(), [](const QJsonObject &left,
                                                                     const QJsonObject &right) {
            return recordTime(left, QStringLiteral("createdAtUtc"))
                < recordTime(right, QStringLiteral("createdAtUtc"));
        });
        for (QJsonObject &candidate : pruneCandidates) {
            if (totalBytes + newBytes <= capacity)
                break;
            const qint64 oldSize = diagnosticSize(candidate);
            clearDiagnostics(&candidate, QStringLiteral("capacity_pruned"), nowUtc);
            if (writeRecordUnlocked(candidate, error))
                totalBytes -= oldSize;
            else
                return false;
        }
        if (totalBytes + newBytes > capacity && resolvedSummary(record)) {
            clearDiagnostics(&record, QStringLiteral("capacity_limited"), nowUtc);
            QJsonObject diagnostics = record.value(QStringLiteral("diagnosticLog")).toObject();
            diagnostics.insert(QStringLiteral("truncated"), true);
            record.insert(QStringLiteral("diagnosticLog"), diagnostics);
            newBytes = 0;
            diagnosticsLimited = true;
        } else if (totalBytes + newBytes > capacity) {
            // Keep evidence for an unresolved transaction, even when the
            // configured ordinary-log capacity is exhausted. New starts are
            // blocked below until the protected evidence is resolved/archived.
            diagnosticsLimited = true;
        }
    }

    if (!writeRecordUnlocked(record, error))
        return false;
    const qint64 storedBytes = totalBytes + newBytes;
    m_diagnosticCapacityLimited = diagnosticsLimited
        || (capacity == 0 ? storedBytes > 0 : storedBytes >= capacity);
    return true;
}

bool PacmanUpdateHistoryStore::applyRetention(const QDateTime &nowUtc, QString *error)
{
    if (!m_initialized) {
        if (error)
            *error = QStringLiteral("任务留痕存储尚未初始化。");
        return false;
    }
    QLockFile lock(QDir(m_directory).filePath(QString::fromLatin1(kLockFile)));
    if (!lock.tryLock(5000)) {
        if (error)
            *error = QStringLiteral("任务留痕正在被另一个应用实例清理。");
        return false;
    }
    return applyRetentionUnlocked(nowUtc.toUTC(), error);
}

bool PacmanUpdateHistoryStore::applyRetentionUnlocked(const QDateTime &nowUtc,
                                                       QString *error)
{
    QJsonArray loaded;
    if (!readRecordsUnlocked(&loaded, error))
        return false;

    qint64 totalBytes = 0;
    QList<QJsonObject> candidates;
    for (const QJsonValue &value : loaded) {
        QJsonObject record = value.toObject();
        const QString taskId = record.value(QStringLiteral("taskId")).toString();
        const QString path = taskPath(m_directory, taskId);
        const QDateTime created = recordTime(record, QStringLiteral("createdAtUtc"));
        if (m_retentionSettings.taskSummaryRetentionDays > 0
            && resolvedSummary(record) && created.isValid()
            && created.addDays(m_retentionSettings.taskSummaryRetentionDays) <= nowUtc) {
            if (!QFile::remove(path)) {
                if (error)
                    *error = QStringLiteral("无法清理已到期的任务摘要；保留现有留痕。");
                return false;
            }
            continue;
        }
        QJsonObject diagnostics = record.value(QStringLiteral("diagnosticLog")).toObject();
        const QDateTime diagnosticsUpdated = recordTime(
            diagnostics, QStringLiteral("updatedAtUtc"));
        if (m_retentionSettings.diagnosticRetentionDays > 0
            && resolvedSummary(record) && !outputLines(record).isEmpty()
            && diagnosticsUpdated.isValid()
            && diagnosticsUpdated.addDays(m_retentionSettings.diagnosticRetentionDays) <= nowUtc) {
            clearDiagnostics(&record, QStringLiteral("expired"), nowUtc);
            if (!writeRecordUnlocked(record, error))
                return false;
        }
        totalBytes += diagnosticSize(record);
        if (resolvedSummary(record) && diagnosticSize(record) > 0)
            candidates.push_back(record);
    }

    std::sort(candidates.begin(), candidates.end(), [](const QJsonObject &left,
                                                       const QJsonObject &right) {
        return recordTime(left, QStringLiteral("createdAtUtc"))
            < recordTime(right, QStringLiteral("createdAtUtc"));
    });
    const qint64 capacity = m_retentionSettings.diagnosticCapacityBytes;
    for (QJsonObject &candidate : candidates) {
        if (totalBytes <= capacity)
            break;
        const qint64 oldSize = diagnosticSize(candidate);
        clearDiagnostics(&candidate, QStringLiteral("capacity_pruned"), nowUtc);
        if (!writeRecordUnlocked(candidate, error))
            return false;
        totalBytes -= oldSize;
    }
    m_diagnosticCapacityLimited = capacity == 0 ? totalBytes > 0 : totalBytes >= capacity;
    return true;
}

bool PacmanUpdateHistoryStore::readRecordsUnlocked(QJsonArray *loaded,
                                                    QString *error) const
{
    if (!loaded || !privateOwnedDirectory(m_directory)
        || !privateOwnedDirectory(QDir(m_directory).filePath(
            QString::fromLatin1(kTasksDirectory)))) {
        if (error)
            *error = QStringLiteral("任务留痕目录权限或所有者已变化；拒绝读取。");
        return false;
    }
    *loaded = QJsonArray{};
    const QDir tasks(QDir(m_directory).filePath(QString::fromLatin1(kTasksDirectory)));
    const QFileInfoList files = tasks.entryInfoList({QStringLiteral("*.json")},
        QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : files) {
        if (!trustedRecordFile(info)) {
            if (error)
                *error = QStringLiteral("存在权限不安全或非普通文件的任务留痕；拒绝覆盖。");
            return false;
        }
        QFile file(info.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            if (error)
                *error = QStringLiteral("任务留痕不可读；拒绝覆盖或丢弃现有记录。");
            return false;
        }
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        if (!document.isObject()) {
            if (error)
                *error = QStringLiteral("任务留痕格式损坏；保留原文件并拒绝写入。");
            return false;
        }
        const QJsonObject record = document.object();
        const QString taskId = record.value(QStringLiteral("taskId")).toString();
        if (!validTaskId(taskId) || info.fileName() != taskId + QStringLiteral(".json")) {
            if (error)
                *error = QStringLiteral("任务留痕文件名与稳定任务标识不一致。");
            return false;
        }
        loaded->append(record);
    }
    return true;
}

bool PacmanUpdateHistoryStore::writeRecordUnlocked(const QJsonObject &record,
                                                    QString *error) const
{
    const QString taskId = record.value(QStringLiteral("taskId")).toString();
    if (!validTaskId(taskId)) {
        if (error)
            *error = QStringLiteral("拒绝写入无效任务标识。");
        return false;
    }
    return writeObjectAtomically(taskPath(m_directory, taskId), record, error);
}

QString PacmanUpdateHistoryStore::directory() const
{
    return m_directory;
}

bool PacmanUpdateHistoryStore::diagnosticCapacityLimited() const
{
    return m_diagnosticCapacityLimited;
}

} // namespace ecosystem::inventory::pacman
