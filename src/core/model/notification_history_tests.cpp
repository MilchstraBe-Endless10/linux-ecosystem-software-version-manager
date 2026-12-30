#include "notification_history_store.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

using namespace ecosystem::core;

namespace {

void check(bool condition, const char *label)
{
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        std::exit(1);
    }
}

NotificationEvent candidateEvent()
{
    CoreSnapshot snapshot;
    CoreRecord record;
    record.installed.identity = {"flatpak", "user", "/fixture/flatpak", "org.example.Editor",
                                 "stable", "", "x86_64", "stable", "flathub"};
    const IdentityResult identity = make_install_instance_id(record.installed.identity);
    check(identity.id.has_value(), "fixture has stable Core instance identity");
    record.installed.instance_id = *identity.id;
    record.installed.software_id.value = "org.example.Editor";
    record.installed.version.descriptor.raw = "1.0";
    record.update_status = UpdateStatus::candidate;
    record.update_check_result = UpdateCheckResult{};
    record.update_check_result->status = UpdateCheckStatus::no_candidate;
    record.update_source.source_name = "flathub";
    UpdateCandidate candidate;
    candidate.instance_id = *identity.id;
    candidate.software_id.value = "org.example.Editor";
    candidate.version.descriptor.raw = "1.1";
    record.candidate = candidate;
    snapshot.records.push_back(record);
    const auto events = make_notification_reconciliation(
        snapshot, "run-notification-1", "2026-11-08T00:00:00.000Z");
    check(events.events.size() == 1, "Core produces one candidate event");
    return events.events.front();
}

NotificationEvent npmCandidateEvent(const std::string &registryUri,
                                    const std::string &registryHost)
{
    CoreSnapshot snapshot;
    CoreRecord record;
    record.installed.identity = {"npm", "user", "/fixture/npm/global", "@alpha/tool",
                                 "", "", "", "", ""};
    const IdentityResult identity = make_install_instance_id(record.installed.identity);
    check(identity.id.has_value(), "npm fixture has stable Core instance identity");
    record.installed.instance_id = *identity.id;
    record.installed.software_id.value = "@alpha/tool";
    record.installed.version.descriptor.raw = "1.0.0";
    record.update_status = UpdateStatus::candidate;
    UpdateSourceEvidence evidence;
    evidence.source_name = registryHost;
    evidence.source_uri = registryUri;
    evidence.channel = "latest";
    evidence.checked_at_utc = "2026-11-14T00:00:00.000Z";
    evidence.basis = UpdateSourceEvidenceBasis::current_manager_configuration;
    evidence.configuration_key = "@alpha:registry";
    record.update_source = evidence;
    UpdateCandidate candidate;
    candidate.instance_id = *identity.id;
    candidate.software_id = record.installed.software_id;
    candidate.version.descriptor.raw = "2.0.0";
    candidate.source_evidence = evidence;
    record.candidate = candidate;
    snapshot.records.push_back(record);
    const auto events = make_notification_reconciliation(
        snapshot, "run-npm-notification", "2026-11-14T00:00:00.000Z");
    check(events.events.size() == 1, "Core maps one npm candidate event");
    return events.events.front();
}

void verifyNpmQuerySourceIdentity()
{
    const NotificationEvent registryA = npmCandidateEvent(
        "https://registry-a.invalid/npm/", "registry-a.invalid");
    const NotificationEvent registryB = npmCandidateEvent(
        "https://registry-b.invalid/npm/", "registry-b.invalid");
    check(registryA.source_id == "npm-global" && registryB.source_id == "npm-global",
          "npm events retain the legacy adapter identity");
    check(registryA.query_source_identity_id.rfind("npm-registry-v1:", 0) == 0
              && registryB.query_source_identity_id.rfind("npm-registry-v1:", 0) == 0
              && registryA.query_source_identity_id != registryB.query_source_identity_id,
          "different exact npm query registries receive distinct opaque identities");
    const NotificationEvent equivalentRegistryA = npmCandidateEvent(
        "https://REGISTRY-A.invalid:443/npm", "registry-a.invalid");
    check(equivalentRegistryA.query_source_identity_id == registryA.query_source_identity_id,
          "Registry identity normalizes host case, default HTTPS port, and one trailing slash");
    check(registryA.event_id == registryB.event_id,
          "adding query source evidence does not change legacy deduplication identity");
    check(npmCandidateEvent("", "").query_source_identity_id.empty(),
          "missing exact Registry evidence remains unscoped");
    check(npmCandidateEvent("https://token@registry-a.invalid/npm/",
                            "registry-a.invalid").query_source_identity_id.empty(),
          "credentialed Registry URLs never produce a user-facing identity");
}

void verifyLegacyNotificationIdentityCompatibility()
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "legacy history fixture directory is available");
    NotificationHistoryStore store(temporary.path());
    QString error;
    check(store.initialize(&error), "legacy history store initializes");
    const NotificationEvent original = npmCandidateEvent(
        "https://registry-a.invalid/npm/", "registry-a.invalid");
    const QString eventId = QString::fromStdString(original.event_id);
    QStringList inserted;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    check(store.reconcile(NotificationReconciliation{{original}, {}, {}}, now,
                          &error, &inserted)
              && inserted == QStringList{eventId},
          "original exact-source event is inserted once");
    check(store.claimDesktopNotificationDelivery({eventId}, now.addSecs(1), &error)
              && store.finishDesktopNotificationDelivery(
                  {eventId}, QStringLiteral("accepted"), QStringLiteral("accepted"),
                  now.addSecs(2), &error),
          "original event delivery result is durable");

    const QString historyPath = QDir(temporary.path()).filePath(QStringLiteral("events.json"));
    QFile history(historyPath);
    check(history.open(QIODevice::ReadOnly), "legacy history can be read for migration fixture");
    QJsonArray legacyRecords = QJsonDocument::fromJson(history.readAll()).array();
    history.close();
    check(legacyRecords.size() == 1, "legacy fixture contains its event");
    QJsonObject legacyEvent = legacyRecords.at(0).toObject();
    legacyEvent.remove(QStringLiteral("querySourceIdentityId"));
    legacyRecords[0] = legacyEvent;
    check(history.open(QIODevice::WriteOnly | QIODevice::Truncate),
          "legacy fixture can be persisted without the newly added field");
    history.write(QJsonDocument(legacyRecords).toJson(QJsonDocument::Compact));
    history.close();

    NotificationHistoryStore reloaded(temporary.path());
    check(reloaded.initialize(&error), "legacy event reloads without source identity metadata");
    const NotificationEvent sameCandidateFromRegistryB = npmCandidateEvent(
        "https://registry-b.invalid/npm/", "registry-b.invalid");
    inserted.clear();
    check(reloaded.reconcile(NotificationReconciliation{{sameCandidateFromRegistryB}, {}, {}},
                             now.addSecs(3), &error, &inserted)
              && inserted.isEmpty(),
          "adding current Registry evidence does not create a second delivery for legacy ID");
    const QJsonArray reloadedRecords = reloaded.records(&error);
    check(error.isEmpty(), "reloaded legacy history can be read");
    check(reloadedRecords.size() == 1
              && !reloadedRecords.at(0).toObject().contains(
                  QStringLiteral("querySourceIdentityId"))
              && reloadedRecords.at(0).toObject().value(
                  QStringLiteral("desktopDeliveryState")).toString()
                    == QStringLiteral("accepted"),
          "legacy history is not backfilled or rearmed by later source evidence");
}

QJsonArray records(NotificationHistoryStore &store)
{
    QString error;
    const QJsonArray result = store.records(&error);
    check(error.isEmpty(), "history reload succeeds");
    return result;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    verifyNpmQuerySourceIdentity();
    verifyLegacyNotificationIdentityCompatibility();
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary directory is available");
    NotificationHistoryStore store(temporary.filePath(QStringLiteral("notifications")));
    QString error;
    check(store.initialize(&error), "store initializes: no initialization error");
    check(store.retentionDays() == 90, "H1 notification retention defaults to 90 days");

    const NotificationEvent event = candidateEvent();
    CoreSnapshot coreSnapshot;
    CoreRecord record;
    record.installed.identity = {"flatpak", "user", "/fixture/flatpak", "org.example.Editor",
                                 "stable", "", "x86_64", "stable", "flathub"};
    record.installed.instance_id = make_install_instance_id(record.installed.identity).id.value();
    record.installed.software_id.value = "org.example.Editor";
    record.update_status = UpdateStatus::candidate;
    record.update_check_result = UpdateCheckResult{};
    record.update_check_result->status = UpdateCheckStatus::no_candidate;
    record.update_source.source_name = "flathub";
    UpdateCandidate candidate;
    candidate.instance_id = record.installed.instance_id;
    candidate.software_id = record.installed.software_id;
    candidate.version.descriptor.raw = "1.1";
    record.candidate = candidate;
    coreSnapshot.records.push_back(record);
    auto observation = make_notification_reconciliation(
        coreSnapshot, "run-notification-1", "2026-11-08T00:00:00.000Z");
    check(observation.events.front().event_id == event.event_id,
          "event identity is deterministic for instance and candidate");
    QStringList insertedEventIds;
    check(store.reconcile(observation, QDateTime::fromString(
              QStringLiteral("2026-11-08T00:00:00.000Z"), Qt::ISODateWithMs),
              &error, &insertedEventIds),
          "Core observation persists: no write error");
    check(records(store).size() == 1, "one real Core event is persisted");
    const QString eventId = QString::fromStdString(event.event_id);
    check(insertedEventIds == QStringList{eventId},
          "only newly inserted Core event identities are returned for delivery");
    check(store.claimDesktopNotificationDelivery(insertedEventIds,
              QDateTime::fromString(QStringLiteral("2026-11-08T00:00:01.000Z"),
                                    Qt::ISODateWithMs), &error),
          "delivery attempt is claimed durably before contacting a service");
    check(!store.claimDesktopNotificationDelivery(insertedEventIds,
              QDateTime::fromString(QStringLiteral("2026-11-08T00:00:02.000Z"),
                                    Qt::ISODateWithMs), &error),
          "a second process cannot claim an already attempted event");
    check(store.finishDesktopNotificationDelivery(insertedEventIds,
              QStringLiteral("accepted"),
              QStringLiteral("service accepted; display is not guaranteed"),
              QDateTime::fromString(QStringLiteral("2026-11-08T00:00:03.000Z"),
                                    Qt::ISODateWithMs), &error),
          "service acceptance is persisted as a request result");
    check(store.reconcile(observation, QDateTime::fromString(
              QStringLiteral("2026-11-08T00:01:00.000Z"), Qt::ISODateWithMs),
              &error, &insertedEventIds),
          "duplicate scan merges: no write error");
    QJsonArray loaded = records(store);
    check(loaded.size() == 1 && insertedEventIds.isEmpty(),
          "same version scan does not duplicate or redispatch the event");
    check(loaded.at(0).toObject().value(QStringLiteral("pending")).toBool(),
          "candidate remains objectively pending");
    check(loaded.at(0).toObject().value(QStringLiteral("desktopDeliveryState")).toString()
              == QStringLiteral("accepted"),
          "repeated projection preserves the service request result");
    NotificationHistoryStore reloadedStore(store.directory());
    check(reloadedStore.initialize(&error), "delivery state reloads from the existing history store");
    loaded = records(reloadedStore);
    check(loaded.size() == 1
              && loaded.at(0).toObject().value(QStringLiteral("desktopDeliveryState")).toString()
                    == QStringLiteral("accepted"),
          "application restart preserves the no-redelivery result");

    check(store.markRead(eventId, true, &error), "read state persists independently");
    loaded = records(store);
    check(loaded.at(0).toObject().value(QStringLiteral("read")).toBool()
              && loaded.at(0).toObject().value(QStringLiteral("pending")).toBool(),
          "marking read does not resolve the update fact");

    NotificationReconciliation resolvedObservation;
    resolvedObservation.confirmed_instance_ids.push_back(record.installed.instance_id.value);
    resolvedObservation.confirmed_source_ids.push_back("flatpak-cli");
    check(store.reconcile(resolvedObservation, QDateTime::fromString(
              QStringLiteral("2026-11-09T00:00:00.000Z"), Qt::ISODateWithMs), &error),
          "fresh no-candidate evidence resolves event");
    loaded = records(store);
    check(loaded.size() == 1
              && loaded.at(0).toObject().value(QStringLiteral("resolved")).toBool()
              && !loaded.at(0).toObject().value(QStringLiteral("pending")).toBool()
              && loaded.at(0).toObject().value(QStringLiteral("outcome")).toString()
                    == QStringLiteral("resolved"),
          "candidate disappearance resolves the notice without claiming an update completed");

    check(store.setRetentionDays(1, QDateTime::fromString(
              QStringLiteral("2026-11-11T00:00:00.000Z"), Qt::ISODateWithMs), &error),
          "custom retention applies atomically");
    check(records(store).isEmpty(), "resolved event expires at configured age");
    check(store.setRetentionDays(0, QDateTime::currentDateTimeUtc(), &error)
              && store.retentionDays() == 0,
          "zero selects no automatic deletion");
    check(!store.setRetentionDays(-1, QDateTime::currentDateTimeUtc(), &error),
          "negative retention is rejected");

    NotificationReconciliation pendingObservation;
    pendingObservation.events.push_back(event);
    check(store.reconcile(pendingObservation, QDateTime::fromString(
              QStringLiteral("2026-11-08T00:00:00.000Z"), Qt::ISODateWithMs), &error),
          "pending event can be re-recorded after resolution");
    check(store.setRetentionDays(1, QDateTime::fromString(
              QStringLiteral("2030-01-01T00:00:00.000Z"), Qt::ISODateWithMs), &error),
          "retention cleanup leaves unresolved event protected");
    loaded = records(store);
    check(loaded.size() == 1 && loaded.at(0).toObject()
              .value(QStringLiteral("pending")).toBool(),
          "unresolved fact survives retention cleanup");

    CoreSnapshot unavailableSnapshot;
    unavailableSnapshot.state = SnapshotState::partial;
    unavailableSnapshot.errors.push_back({"flatpak-cli", SourceOperation::discover_candidates,
        SourceErrorCode::unavailable, "private path /home/alice/.config/token=secret", true});
    unavailableSnapshot.errors.push_back({"flatpak-cli", SourceOperation::discover_candidates,
        SourceErrorCode::malformed_data, "credential=secret in private source response", false});
    auto unavailableObservation = make_notification_reconciliation(
        unavailableSnapshot, "run-source-unavailable", "2026-11-08T00:30:00.000Z");
    check(unavailableObservation.events.size() == 2
              && unavailableObservation.events[0].summary == "更新来源暂时不可用"
              && unavailableObservation.events[1].summary == "更新检查失败",
          "source errors map to fixed, non-sensitive Core events");
    check(store.reconcile(unavailableObservation, QDateTime::fromString(
              QStringLiteral("2026-11-08T00:30:00.000Z"), Qt::ISODateWithMs), &error),
          "source failure notification persists");
    loaded = records(store);
    int sourceFailureCount = 0;
    for (const QJsonValue &value : loaded) {
        const auto object = value.toObject();
        if (object.value(QStringLiteral("relatedRunId")).toString()
            == QStringLiteral("run-source-unavailable")) {
            ++sourceFailureCount;
            check(object.value(QStringLiteral("outcome")).toString()
                      == QStringLiteral("failed")
                      && !QJsonDocument(object).toJson().contains("alice")
                      && !QJsonDocument(object).toJson().contains("secret"),
                  "source failure record omits raw diagnostics and sensitive path content");
        }
    }
    check(sourceFailureCount == 2, "both source failure types are stored distinctly");
    NotificationReconciliation sourceRecovered;
    sourceRecovered.confirmed_source_ids.push_back("flatpak-cli");
    check(store.reconcile(sourceRecovered, QDateTime::fromString(
              QStringLiteral("2026-11-08T00:45:00.000Z"), Qt::ISODateWithMs), &error),
          "successful source check resolves its previous source-unavailable event");

    NotificationReconciliation transactionEvents;
    transactionEvents.events.push_back(make_system_update_notification_event(
        NotificationEventType::system_update_failed, "run-failed",
        "2026-11-08T01:00:00.000Z"));
    transactionEvents.events.push_back(make_system_update_notification_event(
        NotificationEventType::system_update_completed, "run-verified",
        "2026-11-08T02:00:00.000Z"));
    transactionEvents.events.push_back(make_system_update_notification_event(
        NotificationEventType::system_update_unknown, "run-unknown",
        "2026-11-08T03:00:00.000Z"));
    check(store.reconcile(transactionEvents, QDateTime::fromString(
              QStringLiteral("2026-11-08T03:00:00.000Z"), Qt::ISODateWithMs), &error),
          "typed system transaction events persist from Core outcome mapping");
    loaded = records(store);
    const auto eventForRun = [&loaded](const QString &runId) {
        for (const QJsonValue &value : loaded) {
            if (value.toObject().value(QStringLiteral("relatedRunId")).toString() == runId)
                return value.toObject();
        }
        return QJsonObject{};
    };
    const QJsonObject failed = eventForRun(QStringLiteral("run-failed"));
    const QJsonObject completed = eventForRun(QStringLiteral("run-verified"));
    const QJsonObject unknown = eventForRun(QStringLiteral("run-unknown"));
    check(failed.value(QStringLiteral("outcome")).toString() == QStringLiteral("failed")
              && failed.value(QStringLiteral("pending")).toBool(),
          "transaction failure remains a pending failure event");
    check(completed.value(QStringLiteral("outcome")).toString() == QStringLiteral("completed")
              && completed.value(QStringLiteral("resolved")).toBool()
              && !completed.value(QStringLiteral("pending")).toBool(),
          "only the verified system transaction event is completed");
    check(unknown.value(QStringLiteral("outcome")).toString() == QStringLiteral("unknown")
              && unknown.value(QStringLiteral("pending")).toBool(),
          "unknown transaction state remains unresolved");

    QFile corrupt(QDir(temporary.filePath(QStringLiteral("notifications")))
                      .filePath(QStringLiteral("events.json")));
    check(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate),
          "test can replace private fixture record with corruption");
    corrupt.write("{");
    corrupt.close();
    error.clear();
    check(store.records(&error).isEmpty() && !error.isEmpty(),
          "damaged history reports unavailable instead of stale memory");
    check(corrupt.open(QIODevice::ReadOnly) && corrupt.readAll() == QByteArray("{"),
          "corrupt source file is preserved without overwrite");

    std::cout << "PASS: notification history checks\n";
    return 0;
}
