#include "pacman_update_history_store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCoreApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>
#include <vector>
#include <unistd.h>

using ecosystem::inventory::pacman::PacmanUpdateHistoryStore;

namespace {

QJsonObject makeRecord(const QString &taskId, const QString &runId,
                       const QString &fingerprint, const QString &preflightId,
                       const QDateTime &created, bool resolved,
                       const QJsonArray &output = {})
{
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("taskId"), taskId},
            {QStringLiteral("runId"), runId},
            {QStringLiteral("planFingerprint"), fingerprint},
            {QStringLiteral("preflightId"), preflightId},
            {QStringLiteral("createdAtUtc"), created.toUTC().toString(Qt::ISODateWithMs)},
            {QStringLiteral("updatedAtUtc"), created.toUTC().toString(Qt::ISODateWithMs)},
            {QStringLiteral("resolved"), resolved},
            {QStringLiteral("taskState"), resolved ? QStringLiteral("verified_complete")
                                                     : QStringLiteral("outcome_unknown")},
            {QStringLiteral("diagnosticLog"), QJsonObject{
                {QStringLiteral("updatedAtUtc"), created.toUTC().toString(Qt::ISODateWithMs)},
                {QStringLiteral("status"), QStringLiteral("available")},
                {QStringLiteral("truncated"), false},
                {QStringLiteral("output"), output}}}};
}

QString taskPath(const QString &directory, const QString &taskId)
{
    return QDir(directory).filePath(QStringLiteral("tasks/%1.json").arg(taskId));
}

QJsonObject findTask(const QJsonArray &records, const QString &taskId)
{
    for (const QJsonValue &value : records) {
        const QJsonObject record = value.toObject();
        if (record.value(QStringLiteral("taskId")).toString() == taskId)
            return record;
    }
    return {};
}

QJsonArray diagnosticOfSize(qint64 bytes)
{
    Q_ASSERT(bytes >= 5);
    return {QString(static_cast<int>(bytes - 4), QLatin1Char('x'))};
}

QJsonObject processFixtureRecord(const QString &taskId)
{
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    return {{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("taskId"), taskId},
            {QStringLiteral("runId"), taskId + QStringLiteral("-run")},
            {QStringLiteral("planFingerprint"), taskId + QStringLiteral("-fingerprint")},
            {QStringLiteral("preflightId"), taskId + QStringLiteral("-preflight")},
            {QStringLiteral("createdAtUtc"), now},
            {QStringLiteral("updatedAtUtc"), now},
            {QStringLiteral("resolved"), true},
            {QStringLiteral("taskState"), QStringLiteral("verified_complete")},
            {QStringLiteral("diagnosticLog"), QJsonObject{
                {QStringLiteral("updatedAtUtc"), now},
                {QStringLiteral("output"), diagnosticOfSize(1004)}}}};
}

} // namespace

class PacmanUpdateHistoryStoreTests final : public QObject {
    Q_OBJECT

private slots:
    void atomicPrivateRoundTripAndIdentityBinding()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        PacmanUpdateHistoryStore store(temp.path());
        QString error;
        QVERIFY2(store.initialize(&error), qPrintable(error));

        QJsonObject first = makeRecord(QStringLiteral("pacman-001"),
            QStringLiteral("run-a"), QStringLiteral("fingerprint-a"),
            QStringLiteral("preflight-a"), QDateTime::currentDateTimeUtc(), false,
            {QStringLiteral("https://user:secret@mirror.invalid/pkg?token=private")});
        QVERIFY2(store.upsert(first, &error), qPrintable(error));

        QFile saved(taskPath(temp.path(), QStringLiteral("pacman-001")));
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray bytes = saved.readAll();
        QVERIFY(!bytes.contains("secret"));
        QVERIFY(!bytes.contains("token=private"));
        const auto permissions = QFileInfo(saved).permissions();
        QVERIFY(permissions.testFlag(QFileDevice::ReadOwner));
        QVERIFY(permissions.testFlag(QFileDevice::WriteOwner));
        QVERIFY(!permissions.testFlag(QFileDevice::ReadGroup));
        QVERIFY(!permissions.testFlag(QFileDevice::ReadOther));
        saved.close();

        PacmanUpdateHistoryStore reopened(temp.path());
        QVERIFY2(reopened.initialize(&error), qPrintable(error));
        const QJsonArray loaded = reopened.records(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(loaded.size(), 1);
        QCOMPARE(loaded.first().toObject().value(QStringLiteral("runId")).toString(),
                 QStringLiteral("run-a"));

        QJsonObject mismatched = first;
        mismatched.insert(QStringLiteral("runId"), QStringLiteral("run-b"));
        QVERIFY(!reopened.upsert(mismatched, &error));
        QVERIFY(error.contains(QStringLiteral("不同的运行计划")));
        QCOMPARE(reopened.records().size(), 1);
    }

    void retentionProtectsUnknownAndExpiresResolvedRecords()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        PacmanUpdateHistoryStore store(temp.path());
        QString error;
        QVERIFY2(store.initialize(&error), qPrintable(error));
        const QDateTime now = QDateTime::currentDateTimeUtc().addDays(1);

        QJsonObject oldResolved = makeRecord(QStringLiteral("pacman-old"),
            QStringLiteral("run-old"), QStringLiteral("fp-old"), QStringLiteral("pf-old"),
            now.addDays(-181), true, {QStringLiteral("old diagnostic")});
        QVERIFY2(store.upsert(oldResolved, &error), qPrintable(error));

        QJsonObject recentResolved = makeRecord(QStringLiteral("pacman-log"),
            QStringLiteral("run-log"), QStringLiteral("fp-log"), QStringLiteral("pf-log"),
            now.addDays(-40), true, {QStringLiteral("expired diagnostic")});
        QVERIFY2(store.upsert(recentResolved, &error), qPrintable(error));

        QJsonObject protectedUnknown = makeRecord(QStringLiteral("pacman-unknown"),
            QStringLiteral("run-unknown"), QStringLiteral("fp-unknown"),
            QStringLiteral("pf-unknown"), now.addDays(-365), false,
            {QStringLiteral("recovery evidence")});
        QVERIFY2(store.upsert(protectedUnknown, &error), qPrintable(error));

        QVERIFY2(store.applyRetention(now, &error), qPrintable(error));
        const QJsonArray loaded = store.records(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(loaded.size(), 2);
        QVERIFY(!QFileInfo::exists(taskPath(temp.path(), QStringLiteral("pacman-old"))));

        const QJsonObject logRecord = findTask(loaded, QStringLiteral("pacman-log"));
        QVERIFY(logRecord.value(QStringLiteral("diagnosticLog")).toObject()
                    .value(QStringLiteral("output")).toArray().isEmpty());
        QCOMPARE(logRecord.value(QStringLiteral("diagnosticLog")).toObject()
                     .value(QStringLiteral("status")).toString(),
                 QStringLiteral("expired"));
        const QJsonObject unknownRecord = findTask(loaded, QStringLiteral("pacman-unknown"));
        QCOMPARE(unknownRecord.value(QStringLiteral("diagnosticLog")).toObject()
                     .value(QStringLiteral("output")).toArray().size(), 1);
    }

    void customRetentionSettingsPersistAndInvalidValuesAreRejected()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QString error;
        PacmanUpdateHistoryStore store(temp.path());
        QVERIFY2(store.initialize(&error), qPrintable(error));
        const auto defaults = store.retentionSettings();
        QCOMPARE(defaults.taskSummaryRetentionDays, 180);
        QCOMPARE(defaults.diagnosticRetentionDays, 30);
        QCOMPARE(defaults.diagnosticCapacityBytes,
                 PacmanUpdateHistoryStore::maximumDiagnosticBytes());

        const ecosystem::inventory::pacman::PacmanUpdateHistoryRetentionSettings custom{
            14, 12, 4096};
        QVERIFY2(store.setRetentionSettings(custom, &error), qPrintable(error));
        QCOMPARE(store.retentionSettings().taskSummaryRetentionDays, 14);
        QCOMPARE(store.retentionSettings().diagnosticRetentionDays, 12);
        QCOMPARE(store.retentionSettings().diagnosticCapacityBytes, qint64(4096));

        QFile settings(QDir(temp.path()).filePath(QStringLiteral("retention.json")));
        QVERIFY(settings.open(QIODevice::ReadOnly));
        const QByteArray persisted = settings.readAll();
        QVERIFY(!persisted.isEmpty());
        const auto permissions = QFileInfo(settings).permissions();
        QVERIFY(permissions.testFlag(QFileDevice::ReadOwner));
        QVERIFY(permissions.testFlag(QFileDevice::WriteOwner));
        QVERIFY(!permissions.testFlag(QFileDevice::ReadGroup));
        QVERIFY(!permissions.testFlag(QFileDevice::ReadOther));
        settings.close();

        PacmanUpdateHistoryStore reopened(temp.path());
        QVERIFY2(reopened.initialize(&error), qPrintable(error));
        QCOMPARE(reopened.retentionSettings().taskSummaryRetentionDays, 14);
        QCOMPARE(reopened.retentionSettings().diagnosticRetentionDays, 12);
        QCOMPARE(reopened.retentionSettings().diagnosticCapacityBytes, qint64(4096));

        auto invalid = custom;
        invalid.diagnosticCapacityBytes = PacmanUpdateHistoryStore::maximumDiagnosticBytes() + 1;
        QVERIFY(!reopened.setRetentionSettings(invalid, &error));
        QVERIFY(error.contains(QStringLiteral("无效")));
        QCOMPARE(reopened.retentionSettings().diagnosticCapacityBytes, qint64(4096));
    }

    void corruptOrLinkedRetentionSettingsFailClosedAndRemainUntouched()
    {
        QTemporaryDir corruptTemp;
        QVERIFY(corruptTemp.isValid());
        QString error;
        PacmanUpdateHistoryStore initial(corruptTemp.path());
        QVERIFY2(initial.initialize(&error), qPrintable(error));
        const QString settingsPath = QDir(corruptTemp.path())
            .filePath(QStringLiteral("retention.json"));
        const QByteArray invalid = R"({"schemaVersion":1,"taskSummaryRetentionDays":-1,"diagnosticRetentionDays":30,"diagnosticCapacityBytes":1073741824})";
        QFile invalidSettings(settingsPath);
        QVERIFY(invalidSettings.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(invalidSettings.write(invalid), qint64(invalid.size()));
        invalidSettings.close();

        PacmanUpdateHistoryStore rejected(corruptTemp.path());
        QVERIFY(!rejected.initialize(&error));
        QVERIFY(error.contains(QStringLiteral("不在 PRD 允许范围内")));
        QVERIFY(invalidSettings.open(QIODevice::ReadOnly));
        QCOMPARE(invalidSettings.readAll(), invalid);
        invalidSettings.close();

        QTemporaryDir linkedTemp;
        QVERIFY(linkedTemp.isValid());
        const QString target = linkedTemp.filePath(QStringLiteral("target.json"));
        QFile targetFile(target);
        QVERIFY(targetFile.open(QIODevice::WriteOnly));
        QCOMPARE(targetFile.write("{}"), qint64(2));
        targetFile.close();
        const QString linkedSettings = QDir(linkedTemp.path())
            .filePath(QStringLiteral("retention.json"));
        QCOMPARE(::symlink(target.toLocal8Bit().constData(),
                           linkedSettings.toLocal8Bit().constData()), 0);
        PacmanUpdateHistoryStore linked(linkedTemp.path());
        QVERIFY(!linked.initialize(&error));
        QVERIFY(error.contains(QStringLiteral("私有普通文件")));
        QVERIFY(targetFile.open(QIODevice::ReadOnly));
        QCOMPARE(targetFile.readAll(), QByteArray("{}"));
    }

    void retentionExpiryUsesCustomPeriodAndPreservesPermanentSummaries()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QString error;
        PacmanUpdateHistoryStore store(temp.path());
        QVERIFY2(store.initialize(&error), qPrintable(error));
        const ecosystem::inventory::pacman::PacmanUpdateHistoryRetentionSettings custom{
            7, 12, 4096};
        QVERIFY2(store.setRetentionSettings(custom, &error), qPrintable(error));
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QJsonObject oldTask = makeRecord(QStringLiteral("pacman-seven-days"),
            QStringLiteral("run-seven"), QStringLiteral("fp-seven"),
            QStringLiteral("pf-seven"), now.addDays(-8), true);
        QJsonObject recentTask = makeRecord(QStringLiteral("pacman-recent"),
            QStringLiteral("run-recent"), QStringLiteral("fp-recent"),
            QStringLiteral("pf-recent"), now.addDays(-6), true);
        QVERIFY2(store.upsert(oldTask, &error), qPrintable(error));
        QVERIFY2(store.upsert(recentTask, &error), qPrintable(error));
        QVERIFY2(store.applyRetention(now, &error), qPrintable(error));
        QVERIFY(!QFileInfo::exists(taskPath(temp.path(), QStringLiteral("pacman-seven-days"))));
        QVERIFY(QFileInfo::exists(taskPath(temp.path(), QStringLiteral("pacman-recent"))));

        auto permanent = custom;
        permanent.taskSummaryRetentionDays = 0;
        QVERIFY2(store.setRetentionSettings(permanent, &error), qPrintable(error));
        QJsonObject oldPermanent = makeRecord(QStringLiteral("pacman-permanent"),
            QStringLiteral("run-permanent"), QStringLiteral("fp-permanent"),
            QStringLiteral("pf-permanent"), now.addDays(-9000), true);
        QVERIFY2(store.upsert(oldPermanent, &error), qPrintable(error));
        QVERIFY2(store.applyRetention(now, &error), qPrintable(error));
        QVERIFY(QFileInfo::exists(taskPath(temp.path(), QStringLiteral("pacman-permanent"))));
    }

    void diagnosticCapacityBoundaryBelowEqualAndAbove()
    {
        const qint64 configuredProductionLimit =
            PacmanUpdateHistoryStore::maximumDiagnosticBytes();
        QCOMPARE(configuredProductionLimit, 1024LL * 1024LL * 1024LL);
        const QList<qint64> sizes{31, 32, 33};
        for (const qint64 size : sizes) {
            QTemporaryDir temp;
            QVERIFY(temp.isValid());
            QString error;
            PacmanUpdateHistoryStore store(temp.path());
            QVERIFY2(store.initialize(&error), qPrintable(error));
            auto settings = store.retentionSettings();
            settings.diagnosticCapacityBytes = 32;
            QVERIFY2(store.setRetentionSettings(settings, &error), qPrintable(error));
            const QString taskId = QStringLiteral("pacman-boundary-%1").arg(size);
            QJsonObject record = makeRecord(taskId,
                QStringLiteral("run-%1").arg(size), QStringLiteral("fp-%1").arg(size),
                QStringLiteral("pf-%1").arg(size), QDateTime::currentDateTimeUtc(), true,
                diagnosticOfSize(size));
            QCOMPARE(QJsonDocument(record.value(QStringLiteral("diagnosticLog")).toObject()
                         .value(QStringLiteral("output")).toArray())
                         .toJson(QJsonDocument::Compact).size(), static_cast<int>(size));
            QVERIFY2(store.upsert(record, &error), qPrintable(error));
            const QJsonObject saved = findTask(store.records(&error), taskId);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            const QJsonObject diagnostics = saved.value(QStringLiteral("diagnosticLog")).toObject();
            if (size <= 32) {
                QCOMPARE(diagnostics.value(QStringLiteral("output")).toArray().size(), 1);
                QCOMPARE(store.diagnosticCapacityLimited(), size == 32);
            } else {
                QVERIFY(diagnostics.value(QStringLiteral("output")).toArray().isEmpty());
                QCOMPARE(diagnostics.value(QStringLiteral("status")).toString(),
                         QStringLiteral("capacity_limited"));
                QVERIFY(store.diagnosticCapacityLimited());
            }
        }
    }

    void oldestOrdinaryLogsPrunedAndProtectedEvidenceBlocksNewStart()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QString error;
        PacmanUpdateHistoryStore store(temp.path());
        QVERIFY2(store.initialize(&error), qPrintable(error));
        auto settings = store.retentionSettings();
        settings.diagnosticCapacityBytes = 100;
        QVERIFY2(store.setRetentionSettings(settings, &error), qPrintable(error));

        const QDateTime now = QDateTime::currentDateTimeUtc();
        QJsonObject oldest = makeRecord(QStringLiteral("pacman-old-log"),
            QStringLiteral("run-old-log"), QStringLiteral("fp-old-log"),
            QStringLiteral("pf-old-log"), now.addDays(-2), true, diagnosticOfSize(45));
        QJsonObject newer = makeRecord(QStringLiteral("pacman-new-log"),
            QStringLiteral("run-new-log"), QStringLiteral("fp-new-log"),
            QStringLiteral("pf-new-log"), now.addDays(-1), true, diagnosticOfSize(45));
        QVERIFY2(store.upsert(oldest, &error), qPrintable(error));
        QVERIFY2(store.upsert(newer, &error), qPrintable(error));
        QJsonObject last = makeRecord(QStringLiteral("pacman-last-log"),
            QStringLiteral("run-last-log"), QStringLiteral("fp-last-log"),
            QStringLiteral("pf-last-log"), now, true, diagnosticOfSize(25));
        QVERIFY2(store.upsert(last, &error), qPrintable(error));
        QJsonArray loaded = store.records(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(findTask(loaded, QStringLiteral("pacman-old-log"))
            .value(QStringLiteral("diagnosticLog")).toObject()
            .value(QStringLiteral("output")).toArray().isEmpty());
        QCOMPARE(findTask(loaded, QStringLiteral("pacman-new-log"))
            .value(QStringLiteral("diagnosticLog")).toObject()
            .value(QStringLiteral("output")).toArray().size(), 1);
        QCOMPARE(findTask(loaded, QStringLiteral("pacman-last-log"))
            .value(QStringLiteral("diagnosticLog")).toObject()
            .value(QStringLiteral("output")).toArray().size(), 1);

        settings.diagnosticCapacityBytes = 20;
        QVERIFY2(store.setRetentionSettings(settings, &error), qPrintable(error));
        QJsonObject unknown = makeRecord(QStringLiteral("pacman-protected"),
            QStringLiteral("run-protected"), QStringLiteral("fp-protected"),
            QStringLiteral("pf-protected"), now.addDays(-900), false,
            diagnosticOfSize(24));
        QVERIFY2(store.upsert(unknown, &error), qPrintable(error));
        loaded = store.records(&error);
        const QJsonObject protectedRecord = findTask(loaded, QStringLiteral("pacman-protected"));
        QCOMPARE(protectedRecord.value(QStringLiteral("diagnosticLog")).toObject()
            .value(QStringLiteral("output")).toArray().size(), 1);
        QVERIFY(store.diagnosticCapacityLimited());

        QJsonObject next = makeRecord(QStringLiteral("pacman-blocked-start"),
            QStringLiteral("run-blocked-start"), QStringLiteral("fp-blocked-start"),
            QStringLiteral("pf-blocked-start"), now, false);
        QVERIFY(!store.upsertForExecutionStart(next, &error));
        QVERIFY(error.contains(QStringLiteral("未启动新事务")));
        QVERIFY(findTask(store.records(), QStringLiteral("pacman-blocked-start")).isEmpty());

        QJsonObject inconsistentUnknown = makeRecord(QStringLiteral("pacman-inconsistent"),
            QStringLiteral("run-inconsistent"), QStringLiteral("fp-inconsistent"),
            QStringLiteral("pf-inconsistent"), now.addDays(-9000), true,
            {QStringLiteral("recovery evidence")});
        inconsistentUnknown.insert(QStringLiteral("taskState"), QStringLiteral("outcome_unknown"));
        QVERIFY2(store.upsert(inconsistentUnknown, &error), qPrintable(error));
        QVERIFY2(store.applyRetention(now.addDays(10000), &error), qPrintable(error));
        QVERIFY(QFileInfo::exists(
            taskPath(temp.path(), QStringLiteral("pacman-inconsistent"))));
    }

    void diagnosticOutputIsBounded()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        PacmanUpdateHistoryStore store(temp.path());
        QString error;
        QVERIFY2(store.initialize(&error), qPrintable(error));

        const QString oversizedLine(150 * 1024, QLatin1Char('x'));
        QJsonObject record = makeRecord(QStringLiteral("pacman-large-log"),
            QStringLiteral("run-large"), QStringLiteral("fingerprint-large"),
            QStringLiteral("preflight-large"), QDateTime::currentDateTimeUtc(), false,
            {oversizedLine});
        QVERIFY2(store.upsert(record, &error), qPrintable(error));

        const QJsonObject saved = findTask(store.records(&error),
            QStringLiteral("pacman-large-log"));
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QJsonObject diagnostics = saved.value(QStringLiteral("diagnosticLog")).toObject();
        const QJsonArray output = diagnostics.value(QStringLiteral("output")).toArray();
        QVERIFY(diagnostics.value(QStringLiteral("truncated")).toBool());
        QCOMPARE(output.size(), 1);
        QCOMPARE(output.first().toString(), QStringLiteral("[output truncated at 128 KiB]"));
        QVERIFY(output.first().toString().toUtf8().size() < 128 * 1024);
    }

    void invalidDirectoryAndTaskIdFailClosed()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString filePath = temp.filePath(QStringLiteral("not-a-directory"));
        QFile file(filePath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("fixture"), qint64(7));
        file.close();

        PacmanUpdateHistoryStore unavailable(
            QDir(filePath).filePath(QStringLiteral("child")));
        QString error;
        QVERIFY(!unavailable.initialize(&error));

        PacmanUpdateHistoryStore store(temp.filePath(QStringLiteral("valid")));
        QVERIFY2(store.initialize(&error), qPrintable(error));
        QJsonObject invalid = makeRecord(QStringLiteral("../escape"),
            QStringLiteral("run"), QStringLiteral("fp"), QStringLiteral("pf"),
            QDateTime::currentDateTimeUtc(), false);
        QVERIFY(!store.upsert(invalid, &error));
        QVERIFY(error.contains(QStringLiteral("标识无效")));
        QVERIFY(QDir(QDir(store.directory()).filePath(QStringLiteral("tasks")))
                    .entryList({QStringLiteral("*.json")}).isEmpty());
    }

    void multipleProcessesCanWriteWhileRetentionRuns()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        QString error;
        PacmanUpdateHistoryStore store(temp.path());
        QVERIFY2(store.initialize(&error), qPrintable(error));

        std::vector<std::unique_ptr<QProcess>> writers;
        // Four independent processes are enough to overlap writers and cleanup
        // while staying within the store's existing five-second lock deadline.
        for (int index = 0; index < 4; ++index) {
            auto writer = std::make_unique<QProcess>();
            writer->setProcessChannelMode(QProcess::MergedChannels);
            const QString taskId = QStringLiteral("parallel-%1").arg(index);
            writer->start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--history-writer"), temp.path(), taskId});
            QVERIFY(writer->waitForStarted(5000));
            writers.push_back(std::move(writer));
        }
        QProcess cleaner;
        cleaner.setProcessChannelMode(QProcess::MergedChannels);
        cleaner.start(QCoreApplication::applicationFilePath(),
            {QStringLiteral("--history-cleaner"), temp.path()});
        QVERIFY(cleaner.waitForStarted(5000));
        const bool cleanerFinished = cleaner.waitForFinished(10000);
        QString childFailure;
        if (!cleanerFinished || cleaner.exitStatus() != QProcess::NormalExit
            || cleaner.exitCode() != 0)
            childFailure += QStringLiteral("cleaner exit=%1 output=%2\n")
                .arg(cleaner.exitCode()).arg(QString::fromUtf8(cleaner.readAll()));
        for (const auto &writer : writers) {
            const bool finished = writer->waitForFinished(10000);
            if (!finished || writer->exitStatus() != QProcess::NormalExit
                || writer->exitCode() != 0)
                childFailure += QStringLiteral("writer exit=%1 output=%2\n")
                    .arg(writer->exitCode()).arg(QString::fromUtf8(writer->readAll()));
        }
        QVERIFY2(childFailure.isEmpty(), qPrintable(childFailure));
        const QJsonArray loaded = store.records(&error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(loaded.size(), 4);
        for (int index = 0; index < 4; ++index)
            QVERIFY(!findTask(loaded, QStringLiteral("parallel-%1").arg(index)).isEmpty());
    }
};

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const QStringList arguments = application.arguments();
    if (arguments.size() == 4
        && arguments.at(1) == QStringLiteral("--history-writer")) {
        PacmanUpdateHistoryStore store(arguments.at(2));
        QString error;
        QJsonObject record = processFixtureRecord(arguments.at(3));
        if (!store.initialize(&error) || !store.upsert(record, &error)) {
            qCritical().noquote() << "history writer failed:" << error;
            return 2;
        }
        return 0;
    }
    if (arguments.size() == 3
        && arguments.at(1) == QStringLiteral("--history-cleaner")) {
        PacmanUpdateHistoryStore store(arguments.at(2));
        QString error;
        return store.initialize(&error)
                && store.applyRetention(QDateTime::currentDateTimeUtc(), &error)
            ? 0 : 3;
    }
    PacmanUpdateHistoryStoreTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "pacman_update_history_store_tests.moc"
