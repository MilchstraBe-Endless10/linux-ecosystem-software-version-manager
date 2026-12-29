#pragma once

#include "core_model.hpp"

#include <QDateTime>
#include <QJsonArray>
#include <QString>
#include <QStringList>

namespace ecosystem::core {

class NotificationHistoryStore final {
public:
    explicit NotificationHistoryStore(QString directory);

    bool initialize(QString *error = nullptr);
    QJsonArray records(QString *error = nullptr) const;
    bool reconcile(const NotificationReconciliation &observation,
                   const QDateTime &nowUtc, QString *error = nullptr,
                   QStringList *insertedEventIds = nullptr);
    bool claimDesktopNotificationDelivery(const QStringList &eventIds,
                                          const QDateTime &nowUtc,
                                          QString *error = nullptr);
    bool finishDesktopNotificationDelivery(const QStringList &eventIds,
                                           const QString &state,
                                           const QString &reason,
                                           const QDateTime &nowUtc,
                                           QString *error = nullptr);
    bool suppressDesktopNotificationDelivery(const QStringList &eventIds,
                                             const QString &state,
                                             const QString &reason,
                                             const QDateTime &nowUtc,
                                             QString *error = nullptr);
    bool markRead(const QString &eventId, bool read, QString *error = nullptr);
    int retentionDays() const noexcept { return m_retentionDays; }
    bool setRetentionDays(int days, const QDateTime &nowUtc,
                          QString *error = nullptr);
    QString directory() const { return m_directory; }

    static constexpr int defaultRetentionDays() noexcept { return 90; }

private:
    bool ensureDirectory(QString *error) const;
    bool readRecordsUnlocked(QJsonArray *records, QString *error) const;
    bool writeRecordsUnlocked(const QJsonArray &records, QString *error) const;
    bool loadRetentionUnlocked(QString *error);
    bool writeRetentionUnlocked(QString *error) const;
    bool applyRetentionUnlocked(QJsonArray *records, const QDateTime &nowUtc,
                                QString *error) const;
    bool updateDesktopNotificationDelivery(const QStringList &eventIds,
                                           const QString &state,
                                           const QString &reason,
                                           const QDateTime &nowUtc,
                                           const QString &expectedState,
                                           QString *error);

    QString m_directory;
    int m_retentionDays = defaultRetentionDays();
    bool m_initialized = false;
};

} // namespace ecosystem::core
