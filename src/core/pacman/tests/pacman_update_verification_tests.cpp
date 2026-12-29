#include "pacman_update_verification.hpp"

#include <QTest>

using namespace ecosystem::core;
using namespace ecosystem::inventory::pacman;

namespace {

CoreSnapshot planned_snapshot(int candidateCount = 1)
{
    CoreSnapshot snapshot;
    for (int index = 0; index < candidateCount; ++index) {
        CoreRecord record;
        const std::string package = index == 0 ? "bash" : "coreutils";
        record.installed.identity = {
            "pacman", "system", "/", package, "", "", "x86_64", "", "local"};
        record.installed.software_id.value = package;
        record.installed.instance_id = *make_install_instance_id(
            record.installed.identity).id;
        record.installed.version.descriptor.manager = "pacman";
        record.installed.version.descriptor.raw = index == 0 ? "5.2-1" : "9.5-1";
        record.update_status = UpdateStatus::candidate;

        UpdateCandidate candidate;
        candidate.software_id = record.installed.software_id;
        candidate.instance_id = record.installed.instance_id;
        candidate.version.descriptor.manager = "pacman";
        candidate.version.descriptor.raw = index == 0 ? "5.2-2" : "9.6-1";
        record.candidate = candidate;
        snapshot.records.push_back(std::move(record));
    }
    return snapshot;
}

SystemUpdateVerificationRequest request_for(const CoreSnapshot &snapshot,
                                            SystemUpdateExecutionState state =
                                                SystemUpdateExecutionState::succeeded)
{
    SystemUpdateVerificationRequest request;
    request.plan = plan_system_update(snapshot);
    request.execution_state = state;
    request.run_id = "transaction-run-1";
    request.plan_fingerprint = system_update_plan_fingerprint(
        snapshot, request.run_id);
    request.preflight_id = "preflight-1";
    request.execution_id = "execution-1";
    request.previous_capture_id = "before-capture";
    return request;
}

ScanSnapshot after_snapshot(const CoreSnapshot &planned,
                           const std::vector<std::string> &versions)
{
    ScanSnapshot snapshot;
    snapshot.source_id = "pacman";
    snapshot.capture_id = "after-capture";
    snapshot.state = SnapshotState::complete;
    for (std::size_t index = 0; index < planned.records.size(); ++index) {
        const CoreRecord &record = planned.records[index];
        InstalledInstance installed = record.installed;
        if (index < versions.size())
            installed.version.descriptor.raw = versions[index];
        snapshot.instances.push_back(std::move(installed));
    }
    return snapshot;
}

CoreSnapshot planned_snapshot_with_architecture(const std::string &architecture)
{
    CoreSnapshot snapshot = planned_snapshot();
    CoreRecord &record = snapshot.records.front();
    record.installed.identity.architecture = architecture;
    record.installed.instance_id = *make_install_instance_id(record.installed.identity).id;
    record.candidate->instance_id = record.installed.instance_id;
    record.candidate->source_evidence.source_name = "pacman";
    record.candidate->source_evidence.channel = "extra";
    record.candidate->source_evidence.checked_at_utc = "2026-12-28T14:48:42Z";
    record.candidate->source_evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
    return snapshot;
}

ScanSnapshot after_snapshot_with_architecture(const CoreSnapshot &planned,
                                              const std::string &architecture,
                                              const std::string &version)
{
    ScanSnapshot snapshot = after_snapshot(planned, {version});
    InstalledInstance &installed = snapshot.instances.front();
    installed.identity.architecture = architecture;
    installed.instance_id = *make_install_instance_id(installed.identity).id;
    return snapshot;
}

} // namespace

class PacmanUpdateVerificationTests final : public QObject {
    Q_OBJECT

private slots:
    void successful_execution_requires_exact_fresh_readback()
    {
        const CoreSnapshot before = planned_snapshot();
        auto after = after_snapshot(before, {"5.2-2"});
        const auto result = verify_system_update_after_scan(
            request_for(before), after, "verification-run-1");
        QCOMPARE(result.state, SystemUpdateVerificationState::verified_complete);
        QCOMPARE(result.verified_count, std::size_t(1));
        QCOMPARE(result.packages.front().actual_version, std::string("5.2-2"));
        QCOMPARE(result.packages.front().change_state,
                 SystemUpdateComponentChangeState::changed);
        QCOMPARE(result.changed_count, std::size_t(1));
        QCOMPARE(result.manual_intervention_state,
                 SystemUpdateManualInterventionState::not_required);
        QCOMPARE(result.run_id, std::string("transaction-run-1"));
        QCOMPARE(result.execution_id, std::string("execution-1"));
        QCOMPARE(result.verification_run_id, std::string("verification-run-1"));
        QCOMPARE(result.verification_capture_id, std::string("after-capture"));
    }

    void recovery_assessment_stays_bound_to_the_transaction()
    {
        const CoreSnapshot before = planned_snapshot();
        auto request = request_for(before);
        request.recovery.level = SystemUpdateRecoveryLevel::B;
        request.recovery.recovery_points = {"snapshot-before-transaction"};
        request.recovery.detail = "该事务预检观察到快照，但未验证恢复路径。";

        const auto result = verify_system_update_after_scan(
            request, after_snapshot(before, {"5.2-2"}), "verification-run-recovery");
        QCOMPARE(result.recovery.level, SystemUpdateRecoveryLevel::B);
        QCOMPARE(result.recovery.recovery_points.size(), std::size_t(1));
        QCOMPARE(result.recovery.recovery_points.front(),
                 std::string("snapshot-before-transaction"));
        QCOMPARE(result.recovery.detail, request.recovery.detail);
    }

    void mismatched_or_unchanged_version_is_not_success()
    {
        const CoreSnapshot before = planned_snapshot();
        auto after = after_snapshot(before, {"5.2-1"});
        const auto result = verify_system_update_after_scan(
            request_for(before), after, "verification-run-2");
        QCOMPARE(result.state, SystemUpdateVerificationState::not_verified);
        QCOMPARE(result.verified_count, std::size_t(0));
        QCOMPARE(result.packages.front().state,
                 SystemUpdatePackageVerificationState::unchanged);

        after.instances.front().version.descriptor.raw = "5.2-3";
        const auto unexpected = verify_system_update_after_scan(
            request_for(before), after, "verification-run-3");
        QCOMPARE(unexpected.state, SystemUpdateVerificationState::not_verified);
        QCOMPARE(unexpected.packages.front().state,
                 SystemUpdatePackageVerificationState::version_mismatch);
        QCOMPARE(unexpected.packages.front().change_state,
                 SystemUpdateComponentChangeState::changed);
        QCOMPARE(unexpected.manual_intervention_state,
                 SystemUpdateManualInterventionState::required);
    }

    void partial_transaction_is_reported_per_instance()
    {
        const CoreSnapshot before = planned_snapshot(2);
        auto after = after_snapshot(before, {"5.2-2", "9.5-1"});
        const auto result = verify_system_update_after_scan(
            request_for(before), after, "verification-run-4");
        QCOMPARE(result.state, SystemUpdateVerificationState::partially_verified);
        QCOMPARE(result.candidate_count, std::size_t(2));
        QCOMPARE(result.verified_count, std::size_t(1));
        QCOMPARE(result.packages.at(0).state,
                 SystemUpdatePackageVerificationState::verified);
        QCOMPARE(result.packages.at(1).state,
                 SystemUpdatePackageVerificationState::unchanged);
        QCOMPARE(result.changed_count, std::size_t(1));
        QCOMPARE(result.unchanged_count, std::size_t(1));
        QCOMPARE(result.manual_intervention_state,
                 SystemUpdateManualInterventionState::required);
    }

    void missing_and_changed_identity_are_not_matched()
    {
        const CoreSnapshot before = planned_snapshot();
        auto after = after_snapshot(before, {"5.2-2"});
        after.instances.clear();
        auto missing = verify_system_update_after_scan(
            request_for(before), after, "verification-run-5");
        QCOMPARE(missing.state, SystemUpdateVerificationState::not_verified);
        QCOMPARE(missing.packages.front().state,
                 SystemUpdatePackageVerificationState::missing);

        after = after_snapshot(before, {"5.2-2"});
        after.instances.front().identity.architecture = "aarch64";
        auto changed = verify_system_update_after_scan(
            request_for(before), after, "verification-run-6");
        QCOMPARE(changed.state, SystemUpdateVerificationState::not_verified);
        QCOMPARE(changed.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);
    }

    void stale_or_incomplete_scan_never_verifies()
    {
        const CoreSnapshot before = planned_snapshot();
        auto request = request_for(before);
        auto after = after_snapshot(before, {"5.2-2"});

        const auto reused_transaction_run = verify_system_update_after_scan(
            request, after, request.run_id);
        QCOMPARE(reused_transaction_run.state, SystemUpdateVerificationState::stale);

        after.capture_id = request.previous_capture_id;
        auto stale = verify_system_update_after_scan(request, after, "verification-run-7");
        QCOMPARE(stale.state, SystemUpdateVerificationState::stale);

        after.capture_id = "after-capture";
        after.state = SnapshotState::partial;
        auto incomplete = verify_system_update_after_scan(request, after, "verification-run-8");
        QCOMPARE(incomplete.state, SystemUpdateVerificationState::unknown);
        QCOMPARE(incomplete.unknown_change_count, std::size_t(1));
        QCOMPARE(incomplete.packages.front().state,
                 SystemUpdatePackageVerificationState::not_checked);

        after.state = SnapshotState::complete;
        after.cancellation_token = std::make_shared<ScanCancellationToken>();
        after.cancellation_token->cancel();
        auto cancelled = verify_system_update_after_scan(request, after, "verification-run-9");
        QCOMPARE(cancelled.state, SystemUpdateVerificationState::cancelled);
    }

    void execution_failure_and_unknown_remain_distinct()
    {
        const CoreSnapshot before = planned_snapshot();
        const auto after = after_snapshot(before, {"5.2-2"});

        auto failed = verify_system_update_after_scan(
            request_for(before, SystemUpdateExecutionState::failed),
            after, "verification-run-10");
        QCOMPARE(failed.state, SystemUpdateVerificationState::execution_failed);
        QCOMPARE(failed.verified_count, std::size_t(1));
        QCOMPARE(failed.manual_intervention_state,
                 SystemUpdateManualInterventionState::unknown);

        const auto failedUnchanged = verify_system_update_after_scan(
            request_for(before, SystemUpdateExecutionState::failed),
            after_snapshot(before, {"5.2-1"}), "verification-run-13");
        QCOMPARE(failedUnchanged.changed_count, std::size_t(0));
        QCOMPARE(failedUnchanged.unchanged_count, std::size_t(1));
        QCOMPARE(failedUnchanged.manual_intervention_state,
                 SystemUpdateManualInterventionState::unknown);

        auto cancelled = verify_system_update_after_scan(
            request_for(before, SystemUpdateExecutionState::cancelled),
            after, "verification-run-11");
        QCOMPARE(cancelled.state, SystemUpdateVerificationState::execution_cancelled);

        auto unknown = verify_system_update_after_scan(
            request_for(before, SystemUpdateExecutionState::outcome_unknown),
            after, "verification-run-12");
        QCOMPARE(unknown.state, SystemUpdateVerificationState::unknown);
        QCOMPARE(unknown.manual_intervention_state,
                 SystemUpdateManualInterventionState::unknown);
        QCOMPARE(unknown.unknown_change_count, std::size_t(1));
        QCOMPARE(unknown.packages.front().change_state,
                 SystemUpdateComponentChangeState::unknown);
        QVERIFY(unknown.detail.find("未自动扫描") != std::string::npos);
    }

    void identity_transition_with_complete_evidence_is_verified()
    {
        const CoreSnapshot before = planned_snapshot_with_architecture("any");
        auto request = request_for(before);
        request.transaction_records = {{"bash", "5.2-1", "5.2-2"}};
        const auto after = after_snapshot_with_architecture(before, "x86_64", "5.2-2");
        const auto result = verify_system_update_after_scan(
            request, after, "verification-run-transition-1");
        QCOMPARE(result.state,
                 SystemUpdateVerificationState::verified_with_identity_transitions);
        QCOMPARE(result.identity_transition_verified_count, std::size_t(1));
        QCOMPARE(result.verified_count, std::size_t(0));
        QCOMPARE(result.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_transition_verified);
        QCOMPARE(result.packages.front().previous_architecture, std::string("any"));
        QCOMPARE(result.packages.front().actual_architecture, std::string("x86_64"));
        QCOMPARE(result.packages.front().change_state,
                 SystemUpdateComponentChangeState::changed);
        QCOMPARE(result.manual_intervention_state,
                 SystemUpdateManualInterventionState::not_required);
    }

    void identity_transition_requires_transaction_log_evidence()
    {
        const CoreSnapshot before = planned_snapshot_with_architecture("any");
        auto request = request_for(before);
        const auto after = after_snapshot_with_architecture(before, "x86_64", "5.2-2");
        const auto missingLog = verify_system_update_after_scan(
            request, after, "verification-run-transition-2");
        QCOMPARE(missingLog.state, SystemUpdateVerificationState::not_verified);
        QCOMPARE(missingLog.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);

        request.transaction_records = {{"bash", "5.2-0", "5.2-2"}};
        const auto wrongPrevious = verify_system_update_after_scan(
            request, after, "verification-run-transition-3");
        QCOMPARE(wrongPrevious.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);

        request.transaction_records = {{"bash", "5.2-1", "5.2-3"}};
        const auto wrongNew = verify_system_update_after_scan(
            request, after, "verification-run-transition-4");
        QCOMPARE(wrongNew.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);
    }

    void identity_transition_requires_target_version_and_source_evidence()
    {
        const CoreSnapshot before = planned_snapshot_with_architecture("any");
        auto request = request_for(before);
        request.transaction_records = {{"bash", "5.2-1", "5.2-2"}};
        const auto unchanged = after_snapshot_with_architecture(before, "x86_64", "5.2-1");
        const auto notReached = verify_system_update_after_scan(
            request, unchanged, "verification-run-transition-5");
        QCOMPARE(notReached.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);

        CoreSnapshot noChannel = planned_snapshot_with_architecture("any");
        noChannel.records.front().candidate->source_evidence.channel.clear();
        auto noChannelRequest = request_for(noChannel);
        noChannelRequest.transaction_records = {{"bash", "5.2-1", "5.2-2"}};
        const auto after = after_snapshot_with_architecture(noChannel, "x86_64", "5.2-2");
        const auto missingEvidence = verify_system_update_after_scan(
            noChannelRequest, after, "verification-run-transition-6");
        QCOMPARE(missingEvidence.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);

        CoreSnapshot wrongBasis = planned_snapshot_with_architecture("any");
        wrongBasis.records.front().candidate->source_evidence.basis =
            UpdateSourceEvidenceBasis::unknown;
        auto wrongBasisRequest = request_for(wrongBasis);
        wrongBasisRequest.transaction_records = {{"bash", "5.2-1", "5.2-2"}};
        const auto after2 = after_snapshot_with_architecture(wrongBasis, "x86_64", "5.2-2");
        const auto unknownBasis = verify_system_update_after_scan(
            wrongBasisRequest, after2, "verification-run-transition-7");
        QCOMPARE(unknownBasis.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);
    }

    void identity_transition_requires_only_architecture_change()
    {
        const CoreSnapshot before = planned_snapshot_with_architecture("any");
        auto request = request_for(before);
        request.transaction_records = {{"bash", "5.2-1", "5.2-2"}};
        auto after = after_snapshot_with_architecture(before, "x86_64", "5.2-2");
        after.instances.front().identity.origin = "remote";
        const auto result = verify_system_update_after_scan(
            request, after, "verification-run-transition-8");
        QCOMPARE(result.packages.front().state,
                 SystemUpdatePackageVerificationState::identity_mismatch);
    }
};

QTEST_APPLESS_MAIN(PacmanUpdateVerificationTests)
#include "pacman_update_verification_tests.moc"
