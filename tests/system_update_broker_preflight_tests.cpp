#include "system_update_broker.hpp"
#include "pacman_trusted_paths.hpp"

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace ecosystem::core;
using namespace ecosystem::inventory::pacman;

namespace {

CoreSnapshot candidate_snapshot()
{
    CoreSnapshot snapshot;
    CoreRecord record;
    record.installed.software_id.value = "bash";
    record.installed.instance_id.value = "pacman-system-bash-x86_64";
    record.installed.identity.manager = "pacman";
    record.installed.identity.scope = "system";
    record.installed.identity.install_root = "/";
    record.installed.identity.package_id = "bash";
    record.installed.identity.architecture = "x86_64";
    record.installed.identity.origin = "local";
    record.installed.version.descriptor.raw = "5.2.21-1";
    record.update_status = UpdateStatus::candidate;
    UpdateCandidate candidate;
    candidate.software_id.value = "bash";
    candidate.instance_id = record.installed.instance_id;
    candidate.version.descriptor.raw = "5.3-2";
    candidate.source_evidence.source_name = "pacman";
    candidate.source_evidence.channel = "core";
    candidate.source_evidence.checked_at_utc = "2026-11-06T08:00:00.000Z";
    candidate.source_evidence.installation_scope = "system";
    candidate.source_evidence.installation_root = "/";
    candidate.source_evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
    record.update_source = candidate.source_evidence;
    record.candidate = candidate;
    snapshot.records.push_back(std::move(record));
    return snapshot;
}

SystemUpdateBrokerRequest request_for(const CoreSnapshot &snapshot)
{
    SystemUpdateBrokerRequest request;
    request.request_id = QStringLiteral("58ba20d2-e8a5-4a87-9b31-6fa6d10df46c");
    request.run_id = QStringLiteral("fixture-run-1");
    request.plan_fingerprint = QString::fromStdString(
        system_update_plan_fingerprint(snapshot, request.run_id.toStdString()));
    request.preflight_id = QStringLiteral("fixture-preflight-1");
    request.route = QStringLiteral("pacman_full_system");
    request.caller_uid = 1000;
    return request;
}

SystemUpdatePreflightFacts route_facts()
{
    SystemUpdatePreflightFacts facts;
    facts.pacman_executable_available = true;
    facts.database_lock_present = false;
    facts.database_lock_path = "/tmp/pacman/db.lck";
    facts.pacman_process_present = false;
    facts.root_available_bytes = 8ULL * 1024ULL * 1024ULL * 1024ULL;
    facts.pure_arch_route_identified = true;
    facts.omarchy_route_available = false;
    facts.update_route = SystemUpdateRoute::pacman_full_system;
    facts.update_route_program = "/usr/bin/pacman";
    return facts;
}

} // namespace

class SystemUpdateBrokerPreflightTests final : public QObject {
    Q_OBJECT

private slots:
    void stablePlanIdentityExcludesQueryTimeButIncludesSourceAndVersions()
    {
        const CoreSnapshot original = candidate_snapshot();
        const std::string first = system_update_plan_fingerprint(original, "run-1");
        CoreSnapshot changed = original;
        changed.records.front().candidate->source_evidence.checked_at_utc =
            "2026-11-06T08:01:00.000Z";
        changed.records.front().update_source.checked_at_utc =
            "2026-11-06T08:01:00.000Z";
        QCOMPARE(system_update_plan_fingerprint(changed, "run-1"), first);

        changed = original;
        changed.records.front().candidate->version.descriptor.raw = "5.4-1";
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
        changed = original;
        changed.records.front().candidate->source_evidence.channel = "extra";
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
        changed = original;
        changed.records.front().candidate->source_evidence.metadata_revision = "repo-revision-2";
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
        changed = original;
        changed.records.front().candidate->source_evidence.freshness = MetadataFreshness::fresh;
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
        changed = original;
        changed.records.front().candidate->source_evidence.installation_root = "/mnt/root";
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
        changed = original;
        changed.records.front().candidate->source_evidence.configuration_key = "pacman.mirrorlist";
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
        changed = original;
        changed.records.front().installed.historical_source.state =
            InstallSourceEvidenceState::user_confirmed;
        changed.records.front().installed.historical_source.source_name = "core";
        QVERIFY(system_update_plan_fingerprint(changed, "run-1") != first);
    }

    void brokerRebuildMismatchIsBlockedAsStale()
    {
        CoreSnapshot snapshot = candidate_snapshot();
        SystemUpdateBrokerRequest request = request_for(snapshot);
        request.plan_fingerprint = QString(64, QLatin1Char('a'));
        const auto result = verify_system_update_broker_evidence(
            request, snapshot, route_facts());
        QCOMPARE(result.status, PreflightCheckStatus::blocked);
        QCOMPARE(result.blocked_count, std::size_t(1));
        QVERIFY(result.detail.contains(QStringLiteral("确认已失效")));
        QVERIFY(!result.evidence_digest.isEmpty());
        QVERIFY(!result.checked_at_utc.isEmpty());
    }

    void brokerRetainsUnknownAndBlockedHostConditions()
    {
        const CoreSnapshot snapshot = candidate_snapshot();
        auto facts = route_facts();
        facts.database_lock_present = true;
        const auto result = verify_system_update_broker_evidence(
            request_for(snapshot), snapshot, facts);
        QCOMPARE(result.status, PreflightCheckStatus::blocked);
        QVERIFY(result.blocked_count > 0);
        QVERIFY(result.unknown_count > 0);
        // pacman_full_system only uses configured sync repositories; complete
        // candidate source evidence satisfies the historical-source check, while
        // host capabilities that were not verified stay unknown.
        QVERIFY(result.detail.contains(QStringLiteral("historical_install_source=passed")));
        QVERIFY(result.detail.contains(QStringLiteral("privileged_executor=unknown")));
        QVERIFY(result.evidence_digest.size() == 64);
    }

    void productionPolicyIsFixedAndPreservesFullTransactionArguments()
    {
        const auto policy = production_system_update_executable_policy();
        QCOMPARE(policy.pacman_programs, std::vector<std::string>{"/usr/bin/pacman"});
        QCOMPARE(policy.omarchy_programs,
                 std::vector<std::string>{"/usr/bin/omarchy-update"});
        QVERIFY(policy.require_root_owned);

        const CoreSnapshot snapshot = candidate_snapshot();
        const SystemUpdatePlan plan = plan_system_update(snapshot);
        SystemUpdatePreflight preflight;
        preflight.execution_available = true;
        preflight.update_route = SystemUpdateRoute::pacman_full_system;
        preflight.update_route_program = "/usr/bin/pacman";
        preflight.checks.push_back({"fixed-route", PreflightCheckStatus::passed, {}});
        const auto command = build_system_update_command(plan, preflight, policy);
        QVERIFY(command.has_value());
        QCOMPARE(command->program, std::string("/usr/bin/pacman"));
        QCOMPARE(command->arguments, std::vector<std::string>{"-Syu"});
    }

    void rootBrokerCannotClaimOmarchyUserContext()
    {
        const QString detail = system_update_execution_context_block_reason(
            SystemUpdateRoute::omarchy_standard, 0);
        QVERIFY(!detail.isEmpty());
        QVERIFY(detail.contains(QStringLiteral("发起用户的 HOME")));
        QVERIFY(detail.contains(QStringLiteral("用户/特权步骤分离")));

        const auto readiness = inspect_system_update_broker_readiness(
            QStringLiteral("omarchy_standard"), production_system_update_executable_policy(),
            true, 0);
        QVERIFY(!readiness.privileged_executor_available);
        QVERIFY(readiness.privileged_executor_detail.contains(
            QStringLiteral("事务发起用户的 HOME")));

        QVERIFY(system_update_execution_context_block_reason(
            SystemUpdateRoute::pacman_full_system, 0).isEmpty());
        QVERIFY(system_update_execution_context_block_reason(
            SystemUpdateRoute::omarchy_standard, 1000).isEmpty());
    }

    void trustedPathsRejectUnownedAndReplaceableDirectories()
    {
        QVERIFY(trusted_root_directory(QStringLiteral("/usr/bin")));
        QVERIFY(trusted_root_regular_file(QStringLiteral("/usr/bin/env"), true));

        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString userFile = temporary.filePath(QStringLiteral("program"));
        QFile file(userFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("fixture"), qint64(7));
        file.close();
        QVERIFY(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                    | QFileDevice::ExeOwner));
        QVERIFY(!trusted_root_directory(temporary.path()));
        QVERIFY(!trusted_root_regular_file(userFile, true));
    }

    void omarchyEntryResolvesToTheFixedExecutable()
    {
        const QString entry = QStringLiteral("/usr/share/omarchy/bin/omarchy-update");
        const QString target = QStringLiteral("/usr/bin/omarchy-update");
        if (!QFileInfo::exists(entry))
            QSKIP("Omarchy's standard update entry is not installed on this test host");
        QVERIFY(trusted_root_symlink_to_file(entry, target, true));
    }
};

QTEST_GUILESS_MAIN(SystemUpdateBrokerPreflightTests)
#include "system_update_broker_preflight_tests.moc"
