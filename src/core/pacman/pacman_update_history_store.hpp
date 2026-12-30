#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace ecosystem::inventory::pacman {

struct PacmanUpdateHistoryRetentionSettings {
    int taskSummaryRetentionDays = 180;
    int diagnosticRetentionDays = 30;
    qint64 diagnosticCapacityBytes = 1024LL * 1024LL * 1024LL;
};

// User-visible, per-task summaries. This store is a presentation/history
// projection; it is never an authorization or execution-recovery authority.
class PacmanUpdateHistoryStore final {
public:
    explicit PacmanUpdateHistoryStore(QString directory);

    bool initialize(QString *error = nullptr);
    QJsonArray records(QString *error = nullptr) const;
    bool upsert(QJsonObject &record, QString *error = nullptr);
    bool upsertForExecutionStart(QJsonObject &record, QString *error = nullptr);
    bool applyRetention(const QDateTime &nowUtc, QString *error = nullptr);
    PacmanUpdateHistoryRetentionSettings retentionSettings() const;
    bool setRetentionSettings(const PacmanUpdateHistoryRetentionSettings &settings,
                             QString *error = nullptr);

    QString directory() const;
    bool diagnosticCapacityLimited() const;

    static constexpr qint64 maximumDiagnosticBytes() noexcept
    {
        return 1024LL * 1024LL * 1024LL;
    }
    static constexpr int diagnosticRetentionDays() noexcept { return 30; }
    static constexpr int summaryRetentionDays() noexcept { return 180; }

private:
    bool ensureDirectory(QString *error) const;
    bool loadRetentionSettingsUnlocked(QString *error);
    bool writeRetentionSettingsUnlocked(QString *error) const;
    bool readRecordsUnlocked(QJsonArray *records, QString *error) const;
    bool writeRecordUnlocked(const QJsonObject &record, QString *error) const;
    bool upsertWithLock(QJsonObject &record, bool executionStart, QString *error);
    bool applyRetentionUnlocked(const QDateTime &nowUtc, QString *error);

    QString m_directory;
    PacmanUpdateHistoryRetentionSettings m_retentionSettings;
    bool m_initialized = false;
    bool m_diagnosticCapacityLimited = false;
};

} // namespace ecosystem::inventory::pacman
