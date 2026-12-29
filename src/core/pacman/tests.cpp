#include "pacman_candidate_adapter.hpp"
#include "pacman_core_snapshot_adapter.hpp"
#include "pacman_inventory_adapter.hpp"
#include "pacman_update_execution.hpp"
#include "pacman_update_plan.hpp"
#include "pacman_update_worker.hpp"

#include "core_model.hpp"

#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTimer>
#include <QThread>

#include <chrono>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <optional>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <unistd.h>

using ecosystem::core::ScanSnapshot;
using ecosystem::core::UpdateRisk;
using ecosystem::core::InstalledInstance;
using ecosystem::core::SnapshotState;
using ecosystem::core::SnapshotInputs;
using ecosystem::inventory::pacman::PacmanCandidateAdapter;
using ecosystem::inventory::pacman::PacmanProcessResult;
using ecosystem::inventory::pacman::PacmanScanResult;
using ecosystem::inventory::pacman::to_scan_snapshot;
using ecosystem::inventory::pacman::plan_system_update;

namespace {

void check(bool condition, const char *message);
ecosystem::core::CoreRecord pacman_record(
    const std::string &package, ecosystem::core::UpdateStatus status);

class TestTaskAuthorizationProvider final
    : public ecosystem::inventory::pacman::SystemUpdateTaskAuthorizationProvider {
public:
    using Status = ecosystem::inventory::pacman::SystemUpdateTaskAuthorizationStatus;

    Status status = Status::granted;
    std::chrono::seconds lifetime{30};
    bool mismatchDigest = false;
    int requestCount = 0;
    int consumeCount = 0;
    bool consumed = false;

    ecosystem::inventory::pacman::SystemUpdateTaskAuthorizationGrant request(
        const ecosystem::inventory::pacman::SystemUpdateTaskBinding &binding) override
    {
        ++requestCount;
        auto grant = ecosystem::inventory::pacman::SystemUpdateTaskAuthorizationGrant{
            status, "fixture-grant-1",
            ecosystem::inventory::pacman::system_update_task_binding_digest(binding),
            std::chrono::steady_clock::now() + lifetime, "fixture authorization"};
        if (mismatchDigest)
            grant.binding_digest = "different-task";
        return grant;
    }

    bool consume(const ecosystem::inventory::pacman::SystemUpdateTaskBinding &binding,
                 const ecosystem::inventory::pacman::SystemUpdateTaskAuthorizationGrant &grant)
        override
    {
        ++consumeCount;
        if (consumed || grant.grant_id != "fixture-grant-1"
            || grant.binding_digest
                != ecosystem::inventory::pacman::system_update_task_binding_digest(binding))
            return false;
        consumed = true;
        return true;
    }
};

struct ProcessFixtureContext {
    ecosystem::inventory::pacman::SystemUpdateExecutionPreparation preparation;
    ecosystem::inventory::pacman::SystemUpdateExecutablePolicy policy;
};

ProcessFixtureContext make_process_fixture_context(
    const QString &program,
    ecosystem::inventory::pacman::SystemUpdateRoute route =
        ecosystem::inventory::pacman::SystemUpdateRoute::omarchy_standard)
{
    using namespace ecosystem::inventory::pacman;
    SystemUpdatePlan plan;
    plan.state = SystemUpdatePlanState::candidate_preview;
    plan.installed_count = 1;
    plan.checked_count = 1;
    auto record = pacman_record("bash", ecosystem::core::UpdateStatus::candidate);
    ecosystem::core::UpdateCandidate candidate;
    candidate.instance_id = record.installed.instance_id;
    record.candidate = candidate;
    plan.candidate_records.push_back(record);

    SystemUpdatePreflight preflight;
    preflight.execution_available = true;
    preflight.update_route = route;
    preflight.update_route_program = program.toStdString();
    preflight.checks.push_back({"transaction_plan", PreflightCheckStatus::passed, "complete"});

    SystemUpdateConfirmationIdentity identity;
    identity.expected_run_id = identity.current_run_id = "process-fixture-run";
    identity.expected_plan_fingerprint = identity.current_plan_fingerprint = "process-fixture-plan";
    identity.expected_preflight_id = identity.current_preflight_id = "process-fixture-preflight";
    const SystemUpdateExecutionAuthorization authorization{
        true, "process-fixture-run", "process-fixture-plan", "process-fixture-preflight"};

    SystemUpdateExecutablePolicy policy;
    policy.omarchy_programs = {program.toStdString()};
    policy.pacman_programs = {program.toStdString()};
    policy.require_root_owned = false;
    return {prepare_confirmed_system_update(plan, preflight, identity, authorization,
                                            false, policy),
            std::move(policy)};
}

ProcessFixtureContext make_worker_fixture_context(
    const QString &program,
    ecosystem::inventory::pacman::SystemUpdateRoute route =
        ecosystem::inventory::pacman::SystemUpdateRoute::omarchy_standard)
{
    ProcessFixtureContext context = make_process_fixture_context(program, route);
    context.preparation.result.run_id = "pacman-plan-fixture-run";
    context.preparation.result.plan_fingerprint = "pacman-plan-ready-fingerprint";
    context.preparation.result.preflight_id = "pacman-preflight-ready-id";
    return context;
}

ecosystem::inventory::pacman::SystemUpdateExecutionResult run_process_fixture(
    ecosystem::inventory::pacman::SystemUpdateProcessExecutor &executor,
    const ecosystem::inventory::pacman::SystemUpdateExecutionPreparation &preparation,
    const QString &input, bool *timedOut = nullptr,
    bool *cancelWasNonDestructive = nullptr,
    bool *concurrentStartWasBlocked = nullptr)
{
    using namespace ecosystem::inventory::pacman;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool inputSent = false;
    bool confirmationKeySent = false;
    bool cancelAsked = false;
    bool concurrentCheckDone = false;
    bool didTimeout = false;
    SystemUpdateExecutionResult finalResult;
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        didTimeout = true;
        if (executor.active())
            executor.sendInputLine(input);
    });
    timeout.start(5000);
    const SystemUpdateExecutionResult initial = executor.start(preparation,
        [&](const SystemUpdateExecutionResult &event) {
            finalResult = event;
            if (event.state == SystemUpdateExecutionState::running
                && !inputSent && !cancelAsked) {
                cancelAsked = true;
                const auto cancel = executor.requestCancellation();
                if (cancelWasNonDestructive)
                    *cancelWasNonDestructive = cancel
                        == SystemUpdateCancellationDisposition::cannot_reliably_cancel
                        && executor.active();
            }
            if (event.state == SystemUpdateExecutionState::running
                && !concurrentCheckDone) {
                concurrentCheckDone = true;
                const auto concurrent = executor.start(preparation);
                if (concurrentStartWasBlocked)
                    *concurrentStartWasBlocked =
                        concurrent.state == SystemUpdateExecutionState::blocked
                        && executor.active()
                        && executor.currentResult().state == SystemUpdateExecutionState::running;
            }
            const bool waitingForInput = std::any_of(event.output.begin(), event.output.end(),
                [](const std::string &line) {
                    return line.find("awaiting input") != std::string::npos;
                });
            const bool waitingForConfirmationKey = std::any_of(
                event.output.begin(), event.output.end(), [](const std::string &line) {
                    return line.find("awaiting confirm key") != std::string::npos;
                });
            if (waitingForConfirmationKey && !confirmationKeySent)
                confirmationKeySent = executor.sendInputLine(QStringLiteral("y"));
            if (waitingForInput && !inputSent) {
                inputSent = executor.sendInputLine(input);
            }
            if (event.state == SystemUpdateExecutionState::succeeded
                || event.state == SystemUpdateExecutionState::cancelled
                || event.state == SystemUpdateExecutionState::failed
                || (event.state == SystemUpdateExecutionState::blocked && !executor.active())) {
                timeout.stop();
                loop.quit();
            }
        });
    if (initial.state == SystemUpdateExecutionState::blocked
        || initial.state == SystemUpdateExecutionState::stale
        || initial.state == SystemUpdateExecutionState::failed) {
        finalResult = initial;
    } else if (finalResult.state != SystemUpdateExecutionState::succeeded
               && finalResult.state != SystemUpdateExecutionState::failed) {
        loop.exec();
    }
    timeout.stop();
    if (timedOut)
        *timedOut = didTimeout;
    return finalResult;
}

void check(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

ecosystem::core::CoreRecord pacman_record(const std::string &package,
                                          ecosystem::core::UpdateStatus status)
{
    ecosystem::core::CoreRecord record;
    record.installed.identity.manager = "pacman";
    record.installed.identity.package_id = package;
    record.installed.identity.scope = "system";
    record.installed.identity.install_root = "/";
    record.installed.software_id.value = package;
    record.installed.instance_id.value = "pacman-system-" + package;
    record.installed.version.descriptor.raw = "1.0-1";
    record.update_status = status;
    return record;
}

void test_pacman_candidates_share_one_system_update_boundary()
{
    using namespace ecosystem::core;

    CoreSnapshot snapshot;
    CoreRecord candidate = pacman_record("bash", UpdateStatus::candidate);
    UpdateCandidate observedCandidate;
    observedCandidate.instance_id = candidate.installed.instance_id;
    observedCandidate.version.descriptor.raw = "1.1-1";
    candidate.candidate = observedCandidate;
    snapshot.records.push_back(candidate);
    snapshot.records.push_back(pacman_record("glibc", UpdateStatus::no_candidate));

    CoreRecord unavailable = pacman_record("foreign-tool", UpdateStatus::unavailable);
    unavailable.update_check_reason = UpdateCheckReason::foreign_package_outside_sync_databases;
    snapshot.records.push_back(unavailable);

    CoreRecord unrelated = pacman_record("mise-tool", UpdateStatus::candidate);
    unrelated.installed.identity.manager = "mise";
    unrelated.candidate = observedCandidate;
    snapshot.records.push_back(unrelated);

    const auto plan = plan_system_update(snapshot);
    check(plan.state == ecosystem::inventory::pacman::SystemUpdatePlanState::candidate_preview,
          "a pacman candidate should produce a transaction preview");
    check(plan.installed_count == 3 && plan.candidate_records.size() == 1,
          "all pacman records belong to one preview while only observed candidates are listed");
    check(plan.checked_count == 2 && plan.foreign_count == 1 && plan.unavailable_count == 0,
          "foreign packages outside sync databases must not block the sync transaction plan");
    check(plan.candidate_records.front().installed.identity.package_id == "bash",
          "the candidate preview must preserve the exact package instance");

    CoreSnapshot unchecked;
    unchecked.records.push_back(pacman_record("bash", UpdateStatus::unknown));
    check(plan_system_update(unchecked).state
              == ecosystem::inventory::pacman::SystemUpdatePlanState::not_checked,
          "unknown results must not be reported as no updates");

    CoreSnapshot emptyResult;
    emptyResult.records.push_back(pacman_record("bash", UpdateStatus::no_candidate));
    check(plan_system_update(emptyResult).state
              == ecosystem::inventory::pacman::SystemUpdatePlanState::no_candidates,
          "only a complete checked result may report no candidates");
}

void test_pacman_plan_rejects_incomplete_and_conflicting_results()
{
    using namespace ecosystem::core;
    using ecosystem::inventory::pacman::SystemUpdatePlanState;

    CoreSnapshot missingCandidatePayload;
    missingCandidatePayload.records.push_back(
        pacman_record("bash", UpdateStatus::candidate));
    const auto missingPlan = plan_system_update(missingCandidatePayload);
    check(missingPlan.state == SystemUpdatePlanState::partial
              && missingPlan.checked_count == 0
              && missingPlan.candidate_records.empty()
              && missingPlan.incomplete_count == 1,
          "candidate status without a matching payload must remain incomplete");

    CoreSnapshot cancelledCandidate;
    CoreRecord cancelled = pacman_record("bash", UpdateStatus::candidate);
    UpdateCandidate candidate;
    candidate.instance_id = cancelled.installed.instance_id;
    candidate.version.descriptor.raw = "1.1-1";
    cancelled.candidate = candidate;
    cancelled.update_check_reason = UpdateCheckReason::cancelled;
    cancelledCandidate.records.push_back(cancelled);
    const auto cancelledPlan = plan_system_update(cancelledCandidate);
    check(cancelledPlan.state == SystemUpdatePlanState::partial
              && cancelledPlan.checked_count == 0
              && cancelledPlan.candidate_records.empty()
              && cancelledPlan.cancelled_count == 1
              && cancelledPlan.unavailable_count == 0,
          "a cancelled instance must not also count as a checked candidate");

    CoreSnapshot unavailableNoCandidate;
    CoreRecord unavailable = pacman_record("bash", UpdateStatus::no_candidate);
    unavailable.update_check_result = UpdateCheckResult{
        unavailable.installed.instance_id, UpdateCheckStatus::unavailable, {}};
    unavailableNoCandidate.records.push_back(unavailable);
    const auto unavailablePlan = plan_system_update(unavailableNoCandidate);
    check(unavailablePlan.state == SystemUpdatePlanState::partial
              && unavailablePlan.checked_count == 0
              && unavailablePlan.unavailable_count == 1
              && unavailablePlan.cancelled_count == 0,
          "an unavailable result must take precedence over a conflicting no-candidate status");
}

void test_pacman_plan_uses_only_pacman_source_errors()
{
    using namespace ecosystem::core;
    using ecosystem::inventory::pacman::SystemUpdatePlanState;

    CoreSnapshot pacmanError;
    pacmanError.records.push_back(pacman_record("bash", UpdateStatus::no_candidate));
    pacmanError.errors.push_back({"pacman", SourceOperation::discover_candidates,
                                  SourceErrorCode::unavailable,
                                  "candidate capture incomplete", true});
    const auto errorPlan = plan_system_update(pacmanError);
    check(errorPlan.state == SystemUpdatePlanState::partial
              && errorPlan.checked_count == 1
              && errorPlan.source_error_count == 1,
          "a pacman source error must prevent a complete no-candidate conclusion");

    CoreSnapshot unrelatedError;
    unrelatedError.state = SnapshotState::partial;
    unrelatedError.records.push_back(pacman_record("bash", UpdateStatus::no_candidate));
    unrelatedError.errors.push_back({"npm", SourceOperation::discover_candidates,
                                     SourceErrorCode::unavailable,
                                     "npm is unavailable", true});
    const auto isolatedPlan = plan_system_update(unrelatedError);
    check(isolatedPlan.state == SystemUpdatePlanState::no_candidates
              && isolatedPlan.checked_count == 1
              && isolatedPlan.source_error_count == 0,
          "other-manager errors and aggregate snapshot state must not contaminate pacman status");

    CoreSnapshot inventoryErrorWithoutRows;
    inventoryErrorWithoutRows.errors.push_back(
        {"pacman", SourceOperation::discover_instances, SourceErrorCode::unavailable,
         "inventory unavailable", true});
    const auto emptyErrorPlan = plan_system_update(inventoryErrorWithoutRows);
    check(emptyErrorPlan.state == SystemUpdatePlanState::partial
              && emptyErrorPlan.source_error_count == 1,
          "a failed pacman inventory must not be reported as a confirmed empty inventory");
}

void test_pacman_preflight_never_implies_execution_readiness()
{
    using namespace ecosystem::core;
    using ecosystem::inventory::pacman::PreflightCheckStatus;
    using ecosystem::inventory::pacman::SystemUpdatePreflightFacts;
    using ecosystem::inventory::pacman::SystemUpdateRoute;

    CoreSnapshot snapshot;
    CoreRecord record = pacman_record("bash", UpdateStatus::candidate);
    UpdateCandidate candidate;
    candidate.software_id = record.installed.software_id;
    candidate.instance_id = record.installed.instance_id;
    candidate.version.descriptor.raw = "1.1-1";
    candidate.source_evidence.source_name = "pacman";
    candidate.source_evidence.channel = "extra";
    candidate.source_evidence.checked_at_utc = "2026-11-05T12:00:00Z";
    candidate.source_evidence.installation_scope = "system";
    candidate.source_evidence.installation_root = "/";
    candidate.source_evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
    record.candidate = candidate;
    record.update_source = candidate.source_evidence;
    snapshot.records.push_back(record);

    ecosystem::inventory::pacman::SystemUpdatePreflightFacts facts;
    facts.pacman_executable_available = true;
    facts.database_lock_present = false;
    facts.database_lock_path = "/fixture/custom-pacman/db.lck";
    facts.pacman_process_present = false;
    facts.root_available_bytes = 1024ULL * 1024ULL * 1024ULL;
    const auto plan = plan_system_update(snapshot);
    const auto preflight = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);

    check(preflight.blocked_count == 0 && preflight.unknown_count > 0
              && !preflight.execution_available,
          "unknown source/runtime checks and missing broker facts must not imply readiness");
    bool planPassed = false;
    bool lockPassed = false;
    bool processSnapshotObserved = false;
    bool sourceUnknown = false;
    bool candidateSourceConsistent = false;
    bool historicalSourceUnknown = false;
    bool permissionRemainsUnknown = false;
    bool executorRemainsUnknown = false;
    for (const auto &item : preflight.checks) {
        planPassed |= item.id == "transaction_plan"
            && item.status == PreflightCheckStatus::passed;
        lockPassed |= item.id == "database_lock"
            && item.status == PreflightCheckStatus::passed;
        processSnapshotObserved |= item.id == "active_pacman_process"
            && item.status == PreflightCheckStatus::passed
            && item.detail.find("不能代替 pacman DBPath 锁") != std::string::npos;
        sourceUnknown |= item.id == "source_freshness"
            && item.status == PreflightCheckStatus::unknown;
        candidateSourceConsistent |= item.id == "candidate_source_evidence"
            && item.status == PreflightCheckStatus::passed;
        historicalSourceUnknown |= item.id == "historical_install_source"
            && item.status == PreflightCheckStatus::unknown;
        permissionRemainsUnknown |= item.id == "permission_policy"
            && item.status == PreflightCheckStatus::unknown
            && item.detail.find("任务级权限授权") != std::string::npos;
        executorRemainsUnknown |= item.id == "privileged_executor"
            && item.status == PreflightCheckStatus::unknown;
    }
    check(planPassed && lockPassed && processSnapshotObserved
              && sourceUnknown && candidateSourceConsistent
              && historicalSourceUnknown && permissionRemainsUnknown && executorRemainsUnknown,
          "a negative process observation is reported narrowly and never replaces lock, source, or authorization evidence");

    CoreSnapshot freshSource = snapshot;
    freshSource.records.front().candidate->source_evidence.freshness = MetadataFreshness::fresh;
    freshSource.records.front().update_source =
        freshSource.records.front().candidate->source_evidence;
    const auto freshSourcePreflight = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan_system_update(freshSource), facts);
    bool freshSourcePassed = false;
    for (const auto &item : freshSourcePreflight.checks)
        freshSourcePassed |= item.id == "source_freshness"
            && item.status == PreflightCheckStatus::passed;
    check(freshSourcePassed,
          "only explicitly fresh candidate source evidence may pass freshness review");

    CoreSnapshot staleSource = snapshot;
    staleSource.records.front().candidate->source_evidence.freshness = MetadataFreshness::stale;
    staleSource.records.front().update_source =
        staleSource.records.front().candidate->source_evidence;
    const auto staleSourcePreflight = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan_system_update(staleSource), facts);
    bool staleSourceBlocked = false;
    for (const auto &item : staleSourcePreflight.checks)
        staleSourceBlocked |= item.id == "source_freshness"
            && item.status == PreflightCheckStatus::blocked;
    check(staleSourceBlocked,
          "explicitly stale candidate source metadata must block without a refresh attempt");

    facts.pacman_process_present = true;
    const auto active = ecosystem::inventory::pacman::assess_system_update_preflight(plan, facts);
    bool activeProcessBlocked = false;
    for (const auto &item : active.checks)
        activeProcessBlocked |= item.id == "active_pacman_process"
            && item.status == PreflightCheckStatus::blocked;
    check(activeProcessBlocked,
          "a visible pacman process must block the preflight report");

    facts.pacman_process_present.reset();
    const auto unreadable = ecosystem::inventory::pacman::assess_system_update_preflight(plan, facts);
    bool unreadableProcessUnknown = false;
    for (const auto &item : unreadable.checks)
        unreadableProcessUnknown |= item.id == "active_pacman_process"
            && item.status == PreflightCheckStatus::unknown;
    check(unreadableProcessUnknown,
          "an unavailable process snapshot must remain unknown");

    facts.database_lock_present = true;
    const auto locked = ecosystem::inventory::pacman::assess_system_update_preflight(plan, facts);
    bool lockBlocked = false;
    for (const auto &item : locked.checks)
        lockBlocked |= item.id == "database_lock"
            && item.status == PreflightCheckStatus::blocked;
    check(lockBlocked, "a present database lock must block the preflight report");

    facts.database_lock_present.reset();
    facts.database_lock_path.clear();
    facts.database_lock_error = "pacman-conf timed out";
    const auto unresolvedLock = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool lockUnknownWithReason = false;
    for (const auto &item : unresolvedLock.checks)
        lockUnknownWithReason |= item.id == "database_lock"
            && item.status == PreflightCheckStatus::unknown
            && item.detail.find("pacman-conf timed out") != std::string::npos;
    check(lockUnknownWithReason,
          "an unresolved effective DBPath must remain unknown with its concrete probe reason");

    facts.database_lock_present = false;
    facts.database_lock_path = "/fixture/custom-pacman/db.lck";
    facts.database_lock_error.clear();
    facts.omarchy_route_available = true;
    facts.update_route_detail = "verified Omarchy fixture route";
    facts.omarchy_channel_consistent = true;
    facts.omarchy_channel_detail = "Omarchy 4.0.6-1 stable / stable";
    facts.omarchy_minimum_free_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;
    facts.disk_space_policy_detail = "threshold read from the current helper";
    facts.omarchy_lock_held = false;
    facts.omarchy_lock_path = "/fixture/omarchy-update.lock";
    facts.root_available_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;
    facts.root_snapshot_observed = true;
    facts.recovery_detail = "root snapshot observed; recovery unverified";
    facts.interactive_stages_known = true;
    facts.interactive_stages_present = true;
    facts.interactive_stages_detail = "manual Omarchy stages are present";
    const auto omarchy = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool diskThresholdPassed = false;
    bool omarchyLockPassed = false;
    bool routePassed = false;
    bool channelPassed = false;
    bool recoveryRemainsUnknown = false;
    bool manualStageBlocks = false;
    for (const auto &item : omarchy.checks) {
        diskThresholdPassed |= item.id == "disk_space"
            && item.status == PreflightCheckStatus::passed;
        omarchyLockPassed |= item.id == "omarchy_lock"
            && item.status == PreflightCheckStatus::passed;
        routePassed |= item.id == "update_route"
            && item.status == PreflightCheckStatus::passed;
        channelPassed |= item.id == "environment_channel"
            && item.status == PreflightCheckStatus::passed;
        recoveryRemainsUnknown |= item.id == "recovery_snapshot"
            && item.status == PreflightCheckStatus::unknown;
        manualStageBlocks |= item.id == "interactive_stages"
            && item.status == PreflightCheckStatus::blocked;
    }
    check(diskThresholdPassed && omarchyLockPassed && routePassed && channelPassed
              && recoveryRemainsUnknown && manualStageBlocks,
          "Omarchy route, lock, threshold, recovery limits, and manual stages must retain separate statuses");

    facts.omarchy_minimum_free_bytes.reset();
    const auto unknownThreshold = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool missingHelperThresholdUnknown = false;
    for (const auto &item : unknownThreshold.checks)
        missingHelperThresholdUnknown |= item.id == "disk_space"
            && item.status == PreflightCheckStatus::unknown;
    check(missingHelperThresholdUnknown,
          "an unreadable or unrecognized Omarchy threshold must remain unknown");
    facts.omarchy_minimum_free_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;

    facts.omarchy_lock_held = true;
    const auto omarchyLocked = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool omarchyLockBlocks = false;
    for (const auto &item : omarchyLocked.checks)
        omarchyLockBlocks |= item.id == "omarchy_lock"
            && item.status == PreflightCheckStatus::blocked;
    check(omarchyLockBlocks,
          "a positively observed Omarchy flock must block the preflight report");
    facts.omarchy_lock_held = false;
    facts.omarchy_channel_consistent = false;
    const auto channelMismatch = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool channelMismatchBlocks = false;
    for (const auto &item : channelMismatch.checks)
        channelMismatchBlocks |= item.id == "environment_channel"
            && item.status == PreflightCheckStatus::blocked;
    check(channelMismatchBlocks,
          "a known mismatch between Omarchy mirror and package channels must block");
    facts.omarchy_channel_consistent = true;

    facts.root_available_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL - 1;
    const auto lowSpace = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool diskThresholdBlocks = false;
    for (const auto &item : lowSpace.checks)
        diskThresholdBlocks |= item.id == "disk_space"
            && item.status == PreflightCheckStatus::blocked;
    check(diskThresholdBlocks,
          "Omarchy free-space below its observed 10 GiB script threshold must block");

    facts.omarchy_route_available = false;
    facts.pure_arch_route_identified = true;
    facts.omarchy_minimum_free_bytes.reset();
    facts.root_available_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;
    const auto pureArch = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool archSpacePassed = false;
    bool omarchyLockNotApplicable = false;
    for (const auto &item : pureArch.checks) {
        archSpacePassed |= item.id == "disk_space"
            && item.status == PreflightCheckStatus::passed
            && item.detail.find("默认 10 GiB") != std::string::npos;
        omarchyLockNotApplicable |= item.id == "omarchy_lock"
            && item.status == PreflightCheckStatus::passed;
    }
    check(archSpacePassed && omarchyLockNotApplicable,
          "pure Arch must not inherit the Omarchy threshold or Omarchy lock requirement; it uses the documented 10 GiB full-system threshold");
    facts.root_available_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL - 1;
    const auto pureArchLowSpace = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan, facts);
    bool archSpaceBlocks = false;
    for (const auto &item : pureArchLowSpace.checks)
        archSpaceBlocks |= item.id == "disk_space"
            && item.status == PreflightCheckStatus::blocked;
    check(archSpaceBlocks,
          "pure Arch free space below the 10 GiB full-system threshold must block");
    facts.root_available_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;

    CoreSnapshot confirmedHistory = snapshot;
    confirmedHistory.records.front().installed.historical_source = {
        InstallSourceEvidenceState::user_confirmed, "extra", "", "stable"};
    const auto confirmedHistoryPreflight = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan_system_update(confirmedHistory), facts);
    bool historyPassed = false;
    for (const auto &item : confirmedHistoryPreflight.checks)
        historyPassed |= item.id == "historical_install_source"
            && item.status == PreflightCheckStatus::passed;
    check(historyPassed,
          "only explicit complete user-confirmed historical provenance may pass that separate row");

    CoreSnapshot conflictingSource = snapshot;
    conflictingSource.records.front().update_source.channel = "core";
    const auto conflictingPlan = plan_system_update(conflictingSource);
    const auto conflictingPreflight = ecosystem::inventory::pacman::assess_system_update_preflight(
        conflictingPlan, facts);
    bool sourceConflictBlocked = false;
    for (const auto &item : conflictingPreflight.checks)
        sourceConflictBlocked |= item.id == "candidate_source_evidence"
            && item.status == PreflightCheckStatus::blocked;
    check(sourceConflictBlocked,
          "a Core source channel conflicting with the candidate evidence must block preflight");

    CoreSnapshot missingSource = snapshot;
    missingSource.records.front().candidate->source_evidence.channel.clear();
    missingSource.records.front().update_source =
        missingSource.records.front().candidate->source_evidence;
    const auto missingSourcePreflight = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan_system_update(missingSource), facts);
    bool sourceMissingUnknown = false;
    for (const auto &item : missingSourcePreflight.checks)
        sourceMissingUnknown |= item.id == "candidate_source_evidence"
            && item.status == PreflightCheckStatus::unknown;
    check(sourceMissingUnknown,
          "missing source evidence must remain unknown rather than passed");

    CoreSnapshot completeSnapshot = snapshot;
    auto &completeRecord = completeSnapshot.records.front();
    completeRecord.candidate->source_evidence.freshness = MetadataFreshness::fresh;
    completeRecord.update_source = completeRecord.candidate->source_evidence;
    completeRecord.installed.historical_source = {
        InstallSourceEvidenceState::user_confirmed, "extra", "", "stable"};
    SystemUpdatePreflightFacts completeFacts;
    completeFacts.pacman_executable_available = true;
    completeFacts.database_lock_present = false;
    completeFacts.database_lock_path = "/fixture/db/db.lck";
    completeFacts.pacman_process_present = false;
    completeFacts.root_available_bytes = 20ULL * 1024ULL * 1024ULL * 1024ULL;
    completeFacts.omarchy_route_available = true;
    completeFacts.update_route = SystemUpdateRoute::omarchy_standard;
    completeFacts.update_route_program = "/usr/bin/omarchy-update";
    completeFacts.omarchy_channel_consistent = true;
    completeFacts.omarchy_minimum_free_bytes = 10ULL * 1024ULL * 1024ULL * 1024ULL;
    completeFacts.omarchy_lock_held = false;
    completeFacts.root_snapshot_observed = true;
    completeFacts.recovery_path_verified = true;
    completeFacts.recovery_detail = "fixture restore path verified";
    completeFacts.task_authorization_available = true;
    completeFacts.privileged_executor_available = true;
    completeFacts.interactive_stages_known = true;
    const auto ready = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan_system_update(completeSnapshot), completeFacts);
    check(ready.blocked_count == 0 && ready.unknown_count == 0
              && ready.execution_available,
          "execution availability is derived only after every required check passes");

    completeFacts.task_authorization_available = false;
    const auto authUnavailable = ecosystem::inventory::pacman::assess_system_update_preflight(
        plan_system_update(completeSnapshot), completeFacts);
    bool authUnavailableBlocked = false;
    for (const auto &item : authUnavailable.checks)
        authUnavailableBlocked |= item.id == "permission_policy"
            && item.status == PreflightCheckStatus::blocked;
    check(authUnavailableBlocked && !authUnavailable.execution_available,
          "unavailable task authorization mechanism blocks before any per-task authorization request");
}

void test_pacman_confirmation_is_scoped_and_fail_closed()
{
    using namespace ecosystem::core;
    using namespace ecosystem::inventory::pacman;

    SystemUpdatePlan plan;
    plan.state = SystemUpdatePlanState::candidate_preview;
    plan.installed_count = 2;
    plan.checked_count = 2;
    CoreRecord candidateRecord = pacman_record("bash", UpdateStatus::candidate);
    UpdateCandidate candidate;
    candidate.instance_id = candidateRecord.installed.instance_id;
    candidate.version.descriptor.raw = "1.1-1";
    candidateRecord.candidate = candidate;
    plan.candidate_records.push_back(candidateRecord);

    SystemUpdatePreflight ready;
    ready.execution_available = true;
    ready.checks.push_back({"transaction_plan", PreflightCheckStatus::passed, "complete"});
    ready.checks.push_back({"database_lock", PreflightCheckStatus::passed, "clear"});

    SystemUpdateConfirmationIdentity identity;
    identity.expected_run_id = identity.current_run_id = "run-current";
    identity.expected_plan_fingerprint = identity.current_plan_fingerprint = "plan-current";
    identity.expected_preflight_id = identity.current_preflight_id = "preflight-current";

    const auto approved = decide_system_update_confirmation(
        plan, ready, identity, SystemUpdateConfirmationDecision::confirm);
    check(approved.state == SystemUpdateConfirmationState::confirmed
              && approved.execution_authorized,
          "confirmation may grant only the exact current complete transaction");

    const auto rejected = decide_system_update_confirmation(
        plan, ready, identity, SystemUpdateConfirmationDecision::reject);
    const auto cancelled = decide_system_update_confirmation(
        plan, ready, identity, SystemUpdateConfirmationDecision::cancel);
    check(rejected.state == SystemUpdateConfirmationState::rejected
              && !rejected.execution_authorized
              && cancelled.state == SystemUpdateConfirmationState::cancelled
              && !cancelled.execution_authorized,
          "reject and cancel must never grant execution authorization");

    auto staleIdentity = identity;
    staleIdentity.expected_run_id = "old-run";
    check(decide_system_update_confirmation(
              plan, ready, staleIdentity, SystemUpdateConfirmationDecision::confirm).state
              == SystemUpdateConfirmationState::stale,
          "a confirmation from a different scan run must be rejected");
    staleIdentity = identity;
    staleIdentity.expected_plan_fingerprint = "old-plan";
    check(decide_system_update_confirmation(
              plan, ready, staleIdentity, SystemUpdateConfirmationDecision::confirm).state
              == SystemUpdateConfirmationState::stale,
          "changed candidate data must invalidate the captured plan fingerprint");
    staleIdentity = identity;
    staleIdentity.expected_preflight_id = "old-preflight";
    check(decide_system_update_confirmation(
              plan, ready, staleIdentity, SystemUpdateConfirmationDecision::confirm).state
              == SystemUpdateConfirmationState::stale,
          "a refreshed preflight must invalidate an older confirmation view");
    staleIdentity = identity;
    staleIdentity.scan_running = true;
    check(decide_system_update_confirmation(
              plan, ready, staleIdentity, SystemUpdateConfirmationDecision::confirm).state
              == SystemUpdateConfirmationState::stale,
          "a scan in progress must invalidate confirmation");

    auto blockedPlan = plan;
    blockedPlan.state = SystemUpdatePlanState::partial;
    check(!decide_system_update_confirmation(
              blockedPlan, ready, identity, SystemUpdateConfirmationDecision::confirm)
               .execution_authorized,
          "an incomplete transaction plan must not advance");
    auto unknownPreflight = ready;
    unknownPreflight.execution_available = false;
    unknownPreflight.unknown_count = 1;
    unknownPreflight.checks.push_back(
        {"recovery_snapshot", PreflightCheckStatus::unknown, "not readable"});
    check(!decide_system_update_confirmation(
              plan, unknownPreflight, identity, SystemUpdateConfirmationDecision::confirm)
               .execution_authorized,
          "unknown preflight evidence must not be treated as passed");
    auto inconsistentPreflight = ready;
    inconsistentPreflight.checks.push_back(
        {"privileged_executor", PreflightCheckStatus::blocked, "unavailable"});
    check(!decide_system_update_confirmation(
              plan, inconsistentPreflight, identity, SystemUpdateConfirmationDecision::confirm)
               .execution_authorized,
          "an inconsistent summary cannot hide a blocking check");
}

void test_confirmed_system_update_uses_only_bound_fake_executor()
{
    using namespace ecosystem::inventory::pacman;

    SystemUpdatePlan plan;
    plan.state = SystemUpdatePlanState::candidate_preview;
    plan.installed_count = 1;
    plan.checked_count = 1;
    auto candidateRecord = pacman_record("bash", ecosystem::core::UpdateStatus::candidate);
    ecosystem::core::UpdateCandidate candidate;
    candidate.instance_id = candidateRecord.installed.instance_id;
    candidateRecord.candidate = candidate;
    plan.candidate_records.push_back(candidateRecord);

    SystemUpdatePreflight preflight;
    preflight.execution_available = true;
    preflight.update_route = SystemUpdateRoute::omarchy_standard;
    preflight.update_route_program = "/usr/bin/omarchy-update";
    preflight.checks.push_back({"transaction_plan", PreflightCheckStatus::passed, "complete"});

    SystemUpdateConfirmationIdentity identity;
    identity.expected_run_id = identity.current_run_id = "run-current";
    identity.expected_plan_fingerprint = identity.current_plan_fingerprint = "plan-current";
    identity.expected_preflight_id = identity.current_preflight_id = "preflight-current";
    SystemUpdateExecutionAuthorization authorization{
        true, "run-current", "plan-current", "preflight-current"};

    int executorCalls = 0;
    bool exactOmarchyCommand = false;
    const SystemUpdateExecutor successfulFake =
        [&executorCalls, &exactOmarchyCommand](const SystemUpdateCommand &command,
                                                const SystemUpdateExecutorOutput &output) {
            ++executorCalls;
            exactOmarchyCommand = command.route == SystemUpdateRoute::omarchy_standard
                && command.program == "/usr/bin/omarchy-update"
                && command.arguments.empty() && command.requires_privilege;
            output("FAKE: transaction started");
            output("FAKE: transaction finished");
            return SystemUpdateExecutorResult{true, true, "fake completed"};
        };
    std::vector<SystemUpdateExecutionState> observedStates;
    const auto success = execute_confirmed_system_update(
        plan, preflight, identity, authorization, successfulFake,
        [&observedStates](const SystemUpdateExecutionResult &event) {
            observedStates.push_back(event.state);
        });
    check(success.state == SystemUpdateExecutionState::succeeded
              && success.executor_available && success.output.size() == 2
              && executorCalls == 1 && exactOmarchyCommand
              && observedStates.front() == SystemUpdateExecutionState::running
              && observedStates.back() == SystemUpdateExecutionState::succeeded,
          "Omarchy should receive its complete updater command and stream fake output");

    auto uncertain = success;
    uncertain.state = SystemUpdateExecutionState::outcome_unknown;
    check(same_system_update_transaction_already_started(uncertain, identity),
          "an unknown outcome for this exact transaction must prevent another execution request");
    uncertain.run_id = "different-run";
    check(!same_system_update_transaction_already_started(uncertain, identity),
          "an unknown outcome must not block a distinct transaction identity");

    auto archPreflight = preflight;
    archPreflight.update_route = SystemUpdateRoute::pacman_full_system;
    archPreflight.update_route_program = "/usr/bin/pacman";
    const auto archCommand = build_system_update_command(plan, archPreflight);
    check(archCommand
              && archCommand->route == SystemUpdateRoute::pacman_full_system
              && archCommand->program == "/usr/bin/pacman"
              && archCommand->arguments == std::vector<std::string>{"-Syu"}
              && archCommand->requires_privilege,
          "pure Arch should receive one full-system pacman transaction, never candidate packages");
    auto archIdentity = identity;
    archIdentity.expected_preflight_id = archIdentity.current_preflight_id = "preflight-arch";
    const SystemUpdateExecutionAuthorization archAuthorization{
        true, "run-current", "plan-current", "preflight-arch"};
    bool exactArchDispatch = false;
    const auto archExecution = execute_confirmed_system_update(
        plan, archPreflight, archIdentity, archAuthorization,
        [&exactArchDispatch](const SystemUpdateCommand &command,
                             const SystemUpdateExecutorOutput &) {
            exactArchDispatch = command.route == SystemUpdateRoute::pacman_full_system
                && command.program == "/usr/bin/pacman"
                && command.arguments == std::vector<std::string>{"-Syu"}
                && command.requires_privilege;
            return SystemUpdateExecutorResult{true, true, "fake Arch transaction complete"};
        });
    check(archExecution.state == SystemUpdateExecutionState::succeeded && exactArchDispatch,
          "the Core execution gate should pass the complete pacman -Syu command to its fake executor");
    auto invalidRoute = archPreflight;
    invalidRoute.update_route = SystemUpdateRoute::unknown;
    check(!build_system_update_command(plan, invalidRoute),
          "unknown manager routes must not produce an executable command");
    invalidRoute = archPreflight;
    invalidRoute.update_route_program = "pacman";
    check(!build_system_update_command(plan, invalidRoute),
          "relative executable paths must not produce an executable command");
    invalidRoute = archPreflight;
    invalidRoute.update_route_program = "/usr/bin/omarchy-update";
    check(!build_system_update_command(plan, invalidRoute),
          "a route cannot dispatch through another manager's executable");

    const SystemUpdateExecutor failingFake = [&executorCalls](
        const SystemUpdateCommand &, const SystemUpdateExecutorOutput &output) {
        ++executorCalls;
        output("FAKE: transaction stopped at package operation");
        return SystemUpdateExecutorResult{true, false, "fake exit status 1"};
    };
    const auto failure = execute_confirmed_system_update(
        plan, preflight, identity, authorization, failingFake);
    check(failure.state == SystemUpdateExecutionState::failed
              && failure.detail == "fake exit status 1"
              && failure.output.size() == 1 && executorCalls == 2,
          "executor failure and its output must remain visible without retrying");

    const auto unavailable = execute_confirmed_system_update(
        plan, preflight, identity, authorization, {});
    check(unavailable.state == SystemUpdateExecutionState::blocked
              && !unavailable.executor_available && executorCalls == 2,
          "an absent production executor must block before any operation starts");

    auto staleAuthorization = authorization;
    staleAuthorization.run_id = "old-run";
    const auto stale = execute_confirmed_system_update(
        plan, preflight, identity, staleAuthorization, successfulFake);
    check(stale.state == SystemUpdateExecutionState::stale && executorCalls == 2,
          "authorization from another run must not call an executor");

    auto deniedAuthorization = authorization;
    deniedAuthorization.granted = false;
    const auto denied = execute_confirmed_system_update(
        plan, preflight, identity, deniedAuthorization, successfulFake);
    check(denied.state == SystemUpdateExecutionState::blocked && executorCalls == 2,
          "missing or rejected user authorization must not call an executor");

    auto unknownPreflight = preflight;
    unknownPreflight.execution_available = false;
    unknownPreflight.unknown_count = 1;
    unknownPreflight.checks.push_back(
        {"recovery_snapshot", PreflightCheckStatus::unknown, "unknown"});
    const auto blocked = execute_confirmed_system_update(
        plan, unknownPreflight, identity, authorization, successfulFake);
    check(blocked.state == SystemUpdateExecutionState::blocked && executorCalls == 2,
          "an unknown preflight condition must remain blocking for execution");

    const auto duplicate = execute_confirmed_system_update(
        plan, preflight, identity, authorization, successfulFake, {}, true);
    check(duplicate.state == SystemUpdateExecutionState::blocked && executorCalls == 2,
          "the same transaction must not be dispatched twice");
}

void test_production_process_executor_uses_task_bound_qprocess()
{
    using namespace ecosystem::inventory::pacman;
    const QString fixture = QString::fromUtf8(PACMAN_PROCESS_FIXTURE);
    check(QFileInfo(fixture).isExecutable(), "the isolated process fixture must be executable");
    const ProcessFixtureContext context = make_process_fixture_context(fixture);
    check(context.preparation.result.state == SystemUpdateExecutionState::ready
              && context.preparation.command,
          "the production Core gate must prepare the complete task-bound command");

    const QByteArray oldTestEnvironment = qgetenv("COSMOS_UNTRUSTED_TEST_ENV");
    qputenv("COSMOS_UNTRUSTED_TEST_ENV", QByteArrayLiteral("must-not-cross-process-boundary"));
    auto provider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor executor(provider, context.policy);
    bool timedOut = false;
    bool cancellationRemainedNonDestructive = false;
    bool concurrentStartWasBlocked = false;
    const auto success = run_process_fixture(executor, context.preparation,
        QStringLiteral("continue"), &timedOut, &cancellationRemainedNonDestructive,
        &concurrentStartWasBlocked);
    if (oldTestEnvironment.isNull())
        qunsetenv("COSMOS_UNTRUSTED_TEST_ENV");
    else
        qputenv("COSMOS_UNTRUSTED_TEST_ENV", oldTestEnvironment);

    const auto hasLine = [&success](const char *needle) {
        return std::any_of(success.output.begin(), success.output.end(),
            [needle](const std::string &line) {
                return line.find(needle) != std::string::npos;
            });
    };
    if (timedOut || !cancellationRemainedNonDestructive || !concurrentStartWasBlocked
        || success.state != SystemUpdateExecutionState::succeeded
        || !hasLine("[terminal] PROCESS_FIXTURE: awaiting input")
        || !hasLine("[terminal] PROCESS_FIXTURE: completed")
        || !hasLine("[terminal] https://[REDACTED]@example.invalid/repo?token=[REDACTED]")) {
        std::cerr << "process-fixture diagnostics state=" << static_cast<int>(success.state)
                  << " timeout=" << timedOut
                  << " cancellation_safe=" << cancellationRemainedNonDestructive << '\n';
        for (const auto &line : success.output)
            std::cerr << line << '\n';
        std::cerr << "detail=" << success.detail << '\n';
    }
    check(!timedOut && cancellationRemainedNonDestructive && concurrentStartWasBlocked
              && success.state == SystemUpdateExecutionState::succeeded
              && success.run_id == "process-fixture-run"
              && success.plan_fingerprint == "process-fixture-plan"
              && success.preflight_id == "process-fixture-preflight"
              && success.permission_state == "granted_for_task"
              && success.output.size() >= 3
              && hasLine("[terminal] PROCESS_FIXTURE: awaiting input")
              && hasLine("[terminal] PROCESS_FIXTURE: completed")
              && hasLine("[terminal] https://[REDACTED]@example.invalid/repo?token=[REDACTED]")
              && !hasLine("FIXTURE_ENV_LEAKED")
              && !hasLine("alice:secret")
              && !hasLine("fixture-secret"),
          "QProcess must stream/redact output, accept one input line, preserve identity, and not kill on cancel request");
    check(provider->requestCount == 1 && provider->consumeCount == 1 && provider->consumed,
          "the task grant must be requested and atomically consumed once");
    const auto replay = executor.start(context.preparation);
    check(replay.state == SystemUpdateExecutionState::blocked && !executor.active(),
          "a consumed task cannot be replayed by the same process executor");

    auto failedProvider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor failedExecutor(failedProvider, context.policy);
    const auto failed = run_process_fixture(failedExecutor, context.preparation,
                                             QStringLiteral("fail"));
    check(failed.state == SystemUpdateExecutionState::failed
              && failed.detail.find("状态码 7") != std::string::npos
              && std::any_of(failed.output.begin(), failed.output.end(), [](const std::string &line) {
                     return line.find("[terminal] PROCESS_FIXTURE: operation failed")
                         != std::string::npos;
                 }),
          "a nonzero child exit and stderr must remain visible as a real failure");

    auto crashProvider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor crashExecutor(crashProvider, context.policy);
    const auto crashed = run_process_fixture(crashExecutor, context.preparation,
                                              QStringLiteral("crash"));
    check(crashed.state == SystemUpdateExecutionState::failed
              && (crashed.detail.find("异常退出") != std::string::npos
                  || crashed.detail.find("状态码 143") != std::string::npos),
          "a signaled terminal child must remain a failed nonzero transaction, never success");
}

void test_task_authorization_and_executable_checks_fail_closed()
{
    using namespace ecosystem::inventory::pacman;
    const QString fixture = QString::fromUtf8(PACMAN_PROCESS_FIXTURE);
    const ProcessFixtureContext context = make_process_fixture_context(fixture);

    auto deniedProvider = std::make_shared<TestTaskAuthorizationProvider>();
    deniedProvider->status = SystemUpdateTaskAuthorizationStatus::denied;
    SystemUpdateProcessExecutor denied(deniedProvider, context.policy);
    const auto deniedResult = denied.start(context.preparation);
    check(deniedResult.state == SystemUpdateExecutionState::blocked
              && deniedResult.permission_state == "denied"
              && !denied.active() && deniedProvider->consumeCount == 0,
          "permission denial must not start a child process");

    SystemUpdateProcessExecutor unavailable({}, context.policy);
    const auto unavailableResult = unavailable.start(context.preparation);
    check(unavailableResult.state == SystemUpdateExecutionState::blocked
              && unavailableResult.permission_state == "unavailable"
              && !unavailable.active(),
          "the production default must refuse all transactions without an OS authorization broker");

    auto expiredProvider = std::make_shared<TestTaskAuthorizationProvider>();
    expiredProvider->lifetime = std::chrono::seconds(-1);
    SystemUpdateProcessExecutor expired(expiredProvider, context.policy);
    const auto expiredResult = expired.start(context.preparation);
    check(expiredResult.state == SystemUpdateExecutionState::blocked
              && expiredProvider->consumeCount == 0 && !expired.active(),
          "expired task authorization must not be consumed or start a process");

    auto mismatchedProvider = std::make_shared<TestTaskAuthorizationProvider>();
    mismatchedProvider->mismatchDigest = true;
    SystemUpdateProcessExecutor mismatched(mismatchedProvider, context.policy);
    const auto mismatchedResult = mismatched.start(context.preparation);
    check(mismatchedResult.state == SystemUpdateExecutionState::blocked
              && mismatchedProvider->consumeCount == 0 && !mismatched.active(),
          "a grant bound to another run, plan, preflight, or command must be rejected");

    const ProcessFixtureContext passwordContext = make_process_fixture_context(
        QString::fromUtf8(PACMAN_PASSWORD_FIXTURE));
    auto passwordProvider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor passwordExecutor(passwordProvider, passwordContext.policy);
    QEventLoop passwordLoop;
    QTimer passwordTimeout;
    passwordTimeout.setSingleShot(true);
    bool passwordInputWasRefused = false;
    QObject::connect(&passwordTimeout, &QTimer::timeout, &passwordLoop,
                     &QEventLoop::quit);
    passwordTimeout.start(3000);
    const auto passwordStart = passwordExecutor.start(passwordContext.preparation,
        [&](const SystemUpdateExecutionResult &event) {
            if (event.state == SystemUpdateExecutionState::running
                && event.detail.find("密码或凭证提示") != std::string::npos) {
                passwordInputWasRefused = !passwordExecutor.sendInputLine("not-a-password");
            }
            if (event.state == SystemUpdateExecutionState::failed)
                passwordLoop.quit();
        });
    if (passwordStart.state == SystemUpdateExecutionState::starting)
        passwordLoop.exec();
    passwordTimeout.stop();
    check(passwordInputWasRefused
              && passwordExecutor.currentResult().state == SystemUpdateExecutionState::failed
              && passwordExecutor.currentResult().detail.find("状态码 12") != std::string::npos,
          "a partial password prompt must close GUI stdin before a reply can be sent");

    auto badArguments = context.preparation;
    badArguments.command->arguments = {"-S", "untrusted-package"};
    auto noRequestProvider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor arbitraryArguments(noRequestProvider, context.policy);
    const auto argumentsResult = arbitraryArguments.start(badArguments);
    check(argumentsResult.state == SystemUpdateExecutionState::blocked
              && noRequestProvider->requestCount == 0,
          "the process boundary must reject arbitrary arguments before requesting privilege");

    QTemporaryDir fixtureDirectory;
    check(fixtureDirectory.isValid(), "temporary process-path fixture directory");
    const QString brokenScriptPath = fixtureDirectory.filePath(QStringLiteral("broken-updater"));
    QFile brokenScript(brokenScriptPath);
    check(brokenScript.open(QIODevice::WriteOnly)
              && brokenScript.write("#!/nonexistent/cosmos-test-interpreter\n") > 0,
          "write startup-failure fixture");
    brokenScript.close();
    check(brokenScript.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                      | QFileDevice::ExeOwner),
          "make startup-failure fixture executable");
    const ProcessFixtureContext brokenContext = make_process_fixture_context(brokenScriptPath);
    auto startupProvider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor startupFailure(startupProvider, brokenContext.policy);
    QEventLoop startupLoop;
    QTimer startupTimeout;
    startupTimeout.setSingleShot(true);
    QObject::connect(&startupTimeout, &QTimer::timeout, &startupLoop, &QEventLoop::quit);
    startupTimeout.start(3000);
    const auto startupInitial = startupFailure.start(brokenContext.preparation,
        [&](const SystemUpdateExecutionResult &event) {
            if (event.state == SystemUpdateExecutionState::failed
                || event.state == SystemUpdateExecutionState::blocked)
                startupLoop.quit();
        });
    if (startupInitial.state == SystemUpdateExecutionState::starting)
        startupLoop.exec();
    startupTimeout.stop();
    check(startupFailure.currentResult().state == SystemUpdateExecutionState::failed
              && startupFailure.currentResult().output.size() > 0
              && startupFailure.currentResult().output.back().find(
                     "nonexistent/cosmos-test-interpreter") != std::string::npos,
          "an executable whose interpreter is missing must retain the terminal start diagnostic");

    const QString symlinkPath = fixtureDirectory.filePath(QStringLiteral("manager-entry"));
    std::error_code linkError;
    std::filesystem::create_symlink(fixture.toStdString(), symlinkPath.toStdString(), linkError);
    check(!linkError, "create isolated manager symlink fixture");
    ProcessFixtureContext symlinkContext = make_process_fixture_context(symlinkPath);
    symlinkContext.policy.omarchy_programs.push_back(fixture.toStdString());
    symlinkContext.preparation = make_process_fixture_context(symlinkPath).preparation;
    const std::string savedRunId = symlinkContext.preparation.result.run_id;
    std::filesystem::remove(symlinkPath.toStdString());
    std::filesystem::create_symlink("/usr/bin/true", symlinkPath.toStdString(), linkError);
    check(!linkError, "replace only the isolated test symlink target");
    auto replacementProvider = std::make_shared<TestTaskAuthorizationProvider>();
    SystemUpdateProcessExecutor replacement(replacementProvider, symlinkContext.policy);
    const auto replacementResult = replacement.start(symlinkContext.preparation);
    check(replacementResult.state == SystemUpdateExecutionState::blocked
              && replacementProvider->requestCount == 0
              && replacementResult.run_id == savedRunId,
          "a substituted executable target must be rejected before task authorization");
}

bool execution_is_terminal(ecosystem::inventory::pacman::SystemUpdateExecutionState state)
{
    using ecosystem::inventory::pacman::SystemUpdateExecutionState;
    return state == SystemUpdateExecutionState::blocked
        || state == SystemUpdateExecutionState::stale
        || state == SystemUpdateExecutionState::succeeded
        || state == SystemUpdateExecutionState::cancelled
        || state == SystemUpdateExecutionState::failed
        || state == SystemUpdateExecutionState::outcome_unknown;
}

ecosystem::inventory::pacman::SystemUpdateExecutionResult run_worker_client(
    ecosystem::inventory::pacman::SystemUpdateWorkerClient &client,
    const ecosystem::inventory::pacman::SystemUpdateExecutionPreparation &preparation,
    const QString &input, bool *timedOut = nullptr)
{
    using namespace ecosystem::inventory::pacman;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    bool inputSent = false;
    bool confirmationKeySent = false;
    bool didTimeout = false;
    SystemUpdateExecutionResult finalResult;
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        didTimeout = true;
        loop.quit();
    });
    timeout.start(6000);
    const auto initial = client.start(preparation, [&](const SystemUpdateExecutionResult &event) {
        finalResult = event;
        const bool waitingForInput = std::any_of(event.output.begin(), event.output.end(),
            [](const std::string &line) {
                return line.find("PROCESS_FIXTURE: awaiting input") != std::string::npos;
            });
        const bool waitingForConfirmationKey = std::any_of(
            event.output.begin(), event.output.end(), [](const std::string &line) {
                return line.find("PROCESS_FIXTURE: awaiting confirm key") != std::string::npos;
            });
        if (!confirmationKeySent && event.state == SystemUpdateExecutionState::running
            && waitingForConfirmationKey) {
            confirmationKeySent = client.sendInputLine(QStringLiteral("y"));
        }
        if (!inputSent && !input.isEmpty() && event.state == SystemUpdateExecutionState::running
            && waitingForInput) {
            inputSent = client.sendInputLine(input);
        }
        if (execution_is_terminal(event.state)) {
            timeout.stop();
            loop.quit();
        }
    });
    if (execution_is_terminal(initial.state))
        finalResult = initial;
    else
        loop.exec();
    timeout.stop();
    if (timedOut)
        *timedOut = didTimeout;
    if (didTimeout)
        return client.currentResult();
    return finalResult;
}

std::optional<pid_t> process_fixture_pid(
    const ecosystem::inventory::pacman::SystemUpdateExecutionResult &result)
{
    for (const std::string &line : result.output) {
        const std::string marker = "PROCESS_FIXTURE_PID:";
        const auto position = line.find(marker);
        if (position == std::string::npos)
            continue;
        try {
            return static_cast<pid_t>(std::stol(line.substr(position + marker.size())));
        } catch (...) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

bool process_is_running(pid_t pid)
{
    if (pid <= 0)
        return false;
    QFile statFile(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!statFile.open(QIODevice::ReadOnly))
        return false;
    const QByteArray stat = statFile.readAll();
    const qsizetype closingParen = stat.lastIndexOf(')');
    if (closingParen < 0 || closingParen + 2 >= stat.size())
        return true;
    const char state = stat.at(closingParen + 2);
    return state != 'Z' && state != 'X';
}

void test_independent_worker_ipc_routes_and_refuses_untrusted_requests()
{
    using namespace ecosystem::inventory::pacman;
    const QString worker = QString::fromUtf8(PACMAN_WORKER_FIXTURE);
    const QString fixture = QString::fromUtf8(PACMAN_PROCESS_FIXTURE);
    QTemporaryDir runtime;
    check(runtime.isValid(), "private worker IPC runtime fixture directory");

    auto omarchy = make_worker_fixture_context(fixture);
    SystemUpdateWorkerClient omarchyClient(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    bool timedOut = false;
    const auto omarchyResult = run_worker_client(omarchyClient, omarchy.preparation,
                                                  QStringLiteral("continue"), &timedOut);
    const auto hasOmarchyOutput = [&omarchyResult](const char *needle) {
        return std::any_of(omarchyResult.output.begin(), omarchyResult.output.end(),
            [needle](const std::string &line) { return line.find(needle) != std::string::npos; });
    };
    const bool omarchyPassed = !timedOut
        && omarchyResult.state == SystemUpdateExecutionState::succeeded
              && omarchyResult.run_id == "pacman-plan-fixture-run"
              && omarchyResult.plan_fingerprint == "pacman-plan-ready-fingerprint"
              && omarchyResult.preflight_id == "pacman-preflight-ready-id"
              && omarchyResult.permission_state == "granted_for_task"
              && hasOmarchyOutput("PROCESS_FIXTURE: awaiting input")
              && hasOmarchyOutput("PROCESS_FIXTURE: completed")
              && hasOmarchyOutput("alice:secret") == false
              && hasOmarchyOutput("fixture-secret") == false;
    if (!omarchyPassed) {
        std::cerr << "worker diagnostic: timedOut=" << timedOut
                  << " state=" << static_cast<int>(omarchyResult.state)
                  << " permission=" << omarchyResult.permission_state
                  << " detail=" << omarchyResult.detail << " output=";
        for (const std::string &line : omarchyResult.output)
            std::cerr << " [" << line << "]";
        std::cerr << '\n';
    }
    check(omarchyPassed,
          "independent worker must stream the exact Omarchy test route over peer-checked IPC");

    auto arch = make_worker_fixture_context(fixture, SystemUpdateRoute::pacman_full_system);
    SystemUpdateWorkerClient archClient(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    const auto archResult = run_worker_client(archClient, arch.preparation,
                                               QStringLiteral("continue"), &timedOut);
    check(!timedOut && archResult.state == SystemUpdateExecutionState::succeeded,
          "worker must preserve the complete pacman -Syu route using its own command policy");

    SystemUpdateWorkerClient unauthorized(worker, runtime.path());
    const auto denied = run_worker_client(unauthorized, omarchy.preparation, {}, &timedOut);
    check(!timedOut && denied.state == SystemUpdateExecutionState::blocked
              && denied.permission_state == "denied" && denied.output.empty(),
          "missing task capability must be refused in the independent worker before child start");

    auto stalePreparation = omarchy.preparation;
    stalePreparation.result.run_id = "old-run-id";
    SystemUpdateWorkerClient stale(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    const auto staleResult = run_worker_client(stale, stalePreparation, {}, &timedOut);
    check(!timedOut && staleResult.state == SystemUpdateExecutionState::stale
              && staleResult.output.empty(),
          "worker-side trusted fixture identity must reject an old run before child start");

    auto unknownRoute = omarchy.preparation;
    unknownRoute.command->route = SystemUpdateRoute::unknown;
    SystemUpdateWorkerClient routeRefusal(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    const auto routeResult = run_worker_client(routeRefusal, unknownRoute, {}, &timedOut);
    check(!timedOut && routeResult.state == SystemUpdateExecutionState::blocked
              && routeResult.output.empty(),
          "worker must reject a route outside the fixed pacman/Omarchy transaction set");

    SystemUpdateWorkerClient production(QString::fromUtf8(PACMAN_WORKER_PRODUCTION),
                                         runtime.path());
    const auto productionResult = run_worker_client(production, omarchy.preparation, {}, &timedOut);
    const bool productionRefused = productionResult.permission_state == "unavailable"
        || productionResult.permission_state == "not_requested"
        || productionResult.permission_state == "denied";
    check(!timedOut && productionResult.state == SystemUpdateExecutionState::blocked
              && productionRefused
              && productionResult.output.empty(),
          "production worker must refuse when the system Broker is unavailable or declines authorization");
}

void test_independent_worker_ipc_enforces_shared_lock_and_lifecycle()
{
    using namespace ecosystem::inventory::pacman;
    const QString worker = QString::fromUtf8(PACMAN_WORKER_FIXTURE);
    const QString fixture = QString::fromUtf8(PACMAN_PROCESS_FIXTURE);
    QTemporaryDir runtime;
    check(runtime.isValid(), "shared runtime fixture directory for concurrent workers");
    const auto preparation = make_worker_fixture_context(fixture).preparation;
    SystemUpdateWorkerClient first(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    SystemUpdateWorkerClient second(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    QEventLoop firstStartedLoop;
    QTimer startupTimeout;
    startupTimeout.setSingleShot(true);
    bool firstRunning = false;
    bool firstSucceeded = false;
    bool firstConfirmationSent = false;
    startupTimeout.start(5000);
    QObject::connect(&startupTimeout, &QTimer::timeout, &firstStartedLoop,
                     &QEventLoop::quit);
    const auto firstInitial = first.start(preparation,
        [&](const SystemUpdateExecutionResult &event) {
            const bool waitingForConfirmation = std::any_of(
                event.output.begin(), event.output.end(), [](const std::string &line) {
                    return line.find("awaiting confirm key") != std::string::npos;
                });
            if (event.state == SystemUpdateExecutionState::running
                && waitingForConfirmation && !firstConfirmationSent) {
                firstConfirmationSent = first.sendInputLine(QStringLiteral("y"));
            }
            const bool waitingForInput = std::any_of(
                event.output.begin(), event.output.end(), [](const std::string &line) {
                    return line.find("PROCESS_FIXTURE: awaiting input") != std::string::npos;
                });
            if (event.state == SystemUpdateExecutionState::running
                && process_fixture_pid(event).has_value() && waitingForInput) {
                firstRunning = true;
                firstStartedLoop.quit();
            }
            if (event.state == SystemUpdateExecutionState::succeeded)
                firstSucceeded = true;
        });
    if (firstInitial.state == SystemUpdateExecutionState::starting)
        firstStartedLoop.exec();
    startupTimeout.stop();
    check(firstRunning && first.active(),
          "first independent worker must hold its transaction lock while child waits");

    QEventLoop completionLoop;
    QTimer completionTimeout;
    completionTimeout.setSingleShot(true);
    bool secondBlocked = false;
    bool completionTimedOut = false;
    completionTimeout.start(6000);
    QObject::connect(&completionTimeout, &QTimer::timeout, &completionLoop, [&] {
        completionTimedOut = true;
        completionLoop.quit();
    });
    const auto finishWhenSettled = [&] {
        if (secondBlocked && firstSucceeded)
            completionLoop.quit();
    };
    const auto secondInitial = second.start(preparation,
        [&](const SystemUpdateExecutionResult &event) {
            if (event.state == SystemUpdateExecutionState::blocked) {
                secondBlocked = true;
                first.sendInputLine(QStringLiteral("continue"));
                finishWhenSettled();
            }
        });
    check(secondInitial.state == SystemUpdateExecutionState::starting,
          "second client must be independently launched and checked by worker mutex");
    QTimer poll;
    poll.setInterval(20);
    QObject::connect(&poll, &QTimer::timeout, &completionLoop, [&] {
        if (second.currentResult().state == SystemUpdateExecutionState::blocked)
            secondBlocked = true;
        if (first.currentResult().state == SystemUpdateExecutionState::succeeded)
            firstSucceeded = true;
        finishWhenSettled();
    });
    poll.start();
    if (!secondBlocked || !firstSucceeded)
        completionLoop.exec();
    poll.stop();
    completionTimeout.stop();
    check(!completionTimedOut && secondBlocked && firstSucceeded
              && second.currentResult().output.empty()
              && second.currentResult().detail.find("事务锁") != std::string::npos,
          "two worker processes must serialize on the shared runtime lock without duplicate child start");

    SystemUpdateWorkerClient crashing(worker, runtime.path(),
        QStringLiteral("fixture-only-task-capability"));
    QEventLoop crashLoop;
    QTimer crashTimeout;
    crashTimeout.setSingleShot(true);
    bool crashInputSent = false;
    bool crashConfirmationSent = false;
    std::optional<pid_t> childPid;
    crashTimeout.start(5000);
    QObject::connect(&crashTimeout, &QTimer::timeout, &crashLoop,
                     &QEventLoop::quit);
    const auto crashInitial = crashing.start(preparation,
        [&](const SystemUpdateExecutionResult &event) {
            if (!childPid)
                childPid = process_fixture_pid(event);
            const bool waiting = std::any_of(event.output.begin(), event.output.end(),
                [](const std::string &line) {
                    return line.find("PROCESS_FIXTURE: awaiting input") != std::string::npos;
                });
            const bool waitingForConfirmation = std::any_of(
                event.output.begin(), event.output.end(), [](const std::string &line) {
                    return line.find("awaiting confirm key") != std::string::npos;
                });
            if (!crashConfirmationSent && event.state == SystemUpdateExecutionState::running
                && waitingForConfirmation) {
                crashConfirmationSent = crashing.sendInputLine(QStringLiteral("y"));
            }
            if (!crashInputSent && event.state == SystemUpdateExecutionState::running && waiting)
                crashInputSent = crashing.sendInputLine(QStringLiteral("__test_worker_crash__"));
            if (event.state == SystemUpdateExecutionState::outcome_unknown)
                crashLoop.quit();
        });
    if (crashInitial.state == SystemUpdateExecutionState::starting)
        crashLoop.exec();
    crashTimeout.stop();
    check(crashInputSent && childPid.has_value()
              && crashing.currentResult().state == SystemUpdateExecutionState::outcome_unknown,
          "worker death after start must report unknown rather than success or retryability");
    QElapsedTimer childExitWait;
    childExitWait.start();
    while (childPid && process_is_running(*childPid) && childExitWait.elapsed() < 1500) {
        QCoreApplication::processEvents();
        QThread::msleep(10);
    }
    check(childPid && !process_is_running(*childPid),
          "worker death must deliver parent-death signal so the isolated child is not orphaned");
}

void test_independent_worker_rejects_arbitrary_ipc_command_fields()
{
    const QString workerProgram = QString::fromUtf8(PACMAN_WORKER_FIXTURE);
    QTemporaryDir runtime;
    check(runtime.isValid(), "private runtime directory for hostile IPC fixture");
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    const QString socketPath = runtime.filePath(QStringLiteral("hostile.sock"));
    check(server.listen(socketPath), "create private IPC server for hostile request test");

    QProcess worker;
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime.path());
    worker.setProcessEnvironment(environment);
    worker.start(workerProgram, {QStringLiteral("--socket"), server.fullServerName()});
    check(worker.waitForStarted(3000), "start actual independent worker process for hostile IPC");
    check(server.waitForNewConnection(3000), "accept actual worker IPC connection");
    QLocalSocket *socket = server.nextPendingConnection();
    check(socket != nullptr && socket->waitForReadyRead(1500), "receive worker IPC handshake");
    const QByteArray helloLine = socket->readLine();
    const QJsonDocument hello = QJsonDocument::fromJson(helloLine);
    check(hello.isObject() && hello.object().value(QStringLiteral("type")).toString()
              == QStringLiteral("hello"),
          "worker must perform protocol handshake before transaction request");

    QJsonObject hostile{{QStringLiteral("schema"), 1},
                        {QStringLiteral("type"), QStringLiteral("execute")},
                        {QStringLiteral("requestId"), QStringLiteral("hostile-request")},
                        {QStringLiteral("runId"), QStringLiteral("pacman-plan-fixture-run")},
                        {QStringLiteral("planFingerprint"), QStringLiteral("pacman-plan-ready-fingerprint")},
                        {QStringLiteral("preflightId"), QStringLiteral("pacman-preflight-ready-id")},
                        {QStringLiteral("route"), QStringLiteral("omarchy_standard")},
                        {QStringLiteral("capability"), QStringLiteral("fixture-only-task-capability")},
                        {QStringLiteral("executable"), QStringLiteral("/usr/bin/true")},
                        {QStringLiteral("arguments"), QJsonArray{QStringLiteral("-c"),
                                                                  QStringLiteral("untrusted")}},
                        {QStringLiteral("environment"), QJsonObject{}}};
    QByteArray frame = QJsonDocument(hostile).toJson(QJsonDocument::Compact);
    frame.append('\n');
    check(socket->write(frame) == frame.size(), "send arbitrary-command IPC payload");
    socket->flush();
    check(worker.waitForFinished(2500), "worker must terminate after rejecting unsupported IPC fields");
    const bool rejectedCleanly = worker.exitStatus() == QProcess::NormalExit
        && worker.exitCode() == 0;
    if (!rejectedCleanly) {
        std::cerr << "hostile IPC diagnostic: exitStatus="
                  << static_cast<int>(worker.exitStatus())
                  << " exitCode=" << worker.exitCode()
                  << " stdout=" << worker.readAllStandardOutput().toStdString()
                  << " stderr=" << worker.readAllStandardError().toStdString() << '\n';
    }
    check(rejectedCleanly,
          "hostile request is handled as a clean protocol rejection");
    const QByteArray workerFrames = helloLine + socket->readAll();
    check(!workerFrames.contains("\"type\":\"result\"")
              && !workerFrames.contains("PROCESS_FIXTURE"),
          "arbitrary executable/arguments/environment from IPC must not launch a child");
}

void test_bridge_maps_installed_package_facts()
{
    PacmanScanResult scan;
    scan.available = true;

    ecosystem::inventory::pacman::PacmanPackageRecord record;
    record.name = "bash";
    record.version = "5.2.21-1";
    record.description = "The GNU shell";
    record.architecture = "x86_64";
    record.instance_id = "pacman-system-bash-x86_64";
    record.database_path = "/var/lib/pacman/local/bash-5.2.21-1";
    record.desktop_files.push_back("usr/share/applications/example.desktop");
    record.identity = {
        "pacman", "system", "/", "bash", "", "", "x86_64", "", "local"
    };
    scan.packages.push_back(record);

    SnapshotInputs inputs;
    inputs.source_id = "pacman";
    inputs.capture_id = "capture-1";
    inputs.generation = 7;

    const ScanSnapshot snapshot = to_scan_snapshot(scan, inputs);

    check(snapshot.source_id == "pacman", "source provenance should be preserved");
    check(snapshot.capture_id == "capture-1", "capture provenance should be preserved");
    check(snapshot.generation == 7, "generation provenance should be preserved");
    check(snapshot.state == ecosystem::core::SnapshotState::complete, "valid scan should be complete");
    check(snapshot.instances.size() == 1, "one installed package should map to one instance");
    check(snapshot.candidates.empty(), "bridge must not infer update candidates");
    check(snapshot.errors.empty(), "valid scan should have no errors");
    const auto &instance = snapshot.instances.front();
    check(instance.software_id.value == "bash", "software id should map package name");
    check(instance.instance_id.value == "pacman-system-bash-x86_64", "stable identity should be preserved");
    check(instance.version.descriptor.raw == "5.2.21-1", "installed version should be preserved verbatim");
    check(instance.version.descriptor.scheme == version_id_001::VersionScheme::opaque,
          "version should remain opaque");
    check(instance.identity.manager == "pacman", "manager identity should be preserved");
    check(instance.identity.scope == "system", "installation scope should be preserved");
    check(instance.identity.install_root == "/", "installation root should be preserved");
    check(instance.identity.package_id == "bash", "package ID should be preserved");
    check(instance.identity.architecture == "x86_64", "architecture should map from scan record");
    check(instance.identity.origin == "local", "local origin should be preserved");
}

void test_bridge_propagates_unavailable_scan()
{
    PacmanScanResult scan;
    scan.available = false;
    scan.errors.push_back("libalpm initialization failed");

    SnapshotInputs inputs;
    inputs.source_id = "pacman";
    inputs.capture_id = "capture-2";
    inputs.generation = 9;

    const ScanSnapshot snapshot = to_scan_snapshot(scan, inputs);

    check(snapshot.state == ecosystem::core::SnapshotState::partial, "unavailable scan should be partial");
    check(snapshot.instances.empty(), "unavailable scan should not fabricate instances");
    check(snapshot.candidates.empty(), "unavailable scan should not fabricate candidates");
    check(snapshot.errors.size() == 1, "scan error should propagate");
    check(snapshot.errors.front().code == ecosystem::core::SourceErrorCode::unavailable,
          "propagated error should be unavailable");
}

void test_bridge_propagates_malformed_and_duplicate_identities()
{
    PacmanScanResult scan;
    scan.available = true;

    ecosystem::inventory::pacman::PacmanPackageRecord missing_id;
    missing_id.name = "bash";
    missing_id.version = "5.2.21-1";
    missing_id.architecture = "x86_64";
    missing_id.instance_id.clear();
    scan.packages.push_back(missing_id);

    ecosystem::inventory::pacman::PacmanPackageRecord duplicate;
    duplicate.name = "coreutils";
    duplicate.version = "9.5";
    duplicate.architecture = "x86_64";
    duplicate.instance_id = "same-id";
    scan.packages.push_back(duplicate);

    ecosystem::inventory::pacman::PacmanPackageRecord duplicate_second = duplicate;
    duplicate_second.name = "grep";
    scan.packages.push_back(duplicate_second);

    SnapshotInputs inputs;
    inputs.source_id = "pacman";
    inputs.capture_id = "capture-3";
    inputs.generation = 11;

    const ScanSnapshot snapshot = to_scan_snapshot(scan, inputs);

    check(snapshot.state == ecosystem::core::SnapshotState::partial, "malformed scan should be partial");
    check(snapshot.instances.size() == 1, "only the first duplicate identity should map");
    check(snapshot.errors.size() == 2, "missing and duplicate identities should propagate");
}

void test_bridge_unavailable_scan_without_diagnostic()
{
    PacmanScanResult scan;
    scan.available = false;

    SnapshotInputs inputs;
    inputs.source_id = "pacman";
    inputs.capture_id = "capture-4";
    inputs.generation = 13;

    const ScanSnapshot snapshot = to_scan_snapshot(scan, inputs);

    check(snapshot.state == ecosystem::core::SnapshotState::partial,
          "unavailable scan without diagnostics should still be partial");
    check(snapshot.instances.empty(), "unavailable scan should not fabricate instances");
    check(snapshot.candidates.empty(), "unavailable scan should not fabricate candidates");
    check(snapshot.errors.size() == 1, "missing diagnostic should synthesize one unavailable error");
    check(snapshot.errors.front().source_id == "pacman", "synthesized error should carry source id");
    check(snapshot.errors.front().operation == ecosystem::core::SourceOperation::discover_instances,
          "unavailable scan should report discovery operation");
    check(snapshot.errors.front().code == ecosystem::core::SourceErrorCode::unavailable,
          "missing diagnostic should become unavailable");
    check(snapshot.errors.front().message == "pacman local database is unavailable",
          "missing diagnostic should use default unavailable message");
    check(snapshot.errors.front().retryable, "unavailable scan should be retryable");
}

void test_bridge_available_scan_retains_valid_instances_with_malformed_diagnostics()
{
    PacmanScanResult scan;
    scan.available = true;
    scan.errors.push_back("malformed package metadata");

    ecosystem::inventory::pacman::PacmanPackageRecord valid;
    valid.name = "bash";
    valid.version = "5.2.21-1";
    valid.architecture = "x86_64";
    valid.instance_id = "pacman-system-bash-x86_64";
    valid.identity = {"pacman", "system", "/", "bash", "", "", "x86_64", "", "local"};
    scan.packages.push_back(valid);

    ecosystem::inventory::pacman::PacmanPackageRecord invalid;
    invalid.name = "broken";
    invalid.version = "1.0";
    invalid.architecture = "x86_64";
    invalid.instance_id.clear();
    scan.packages.push_back(invalid);

    SnapshotInputs inputs;
    inputs.source_id = "pacman";
    inputs.capture_id = "capture-5";
    inputs.generation = 17;

    const ScanSnapshot snapshot = to_scan_snapshot(scan, inputs);

    check(snapshot.state == ecosystem::core::SnapshotState::partial,
          "malformed available scan should be partial");
    check(snapshot.instances.size() == 1, "valid instance should be retained");
    check(snapshot.instances.front().instance_id.value == "pacman-system-bash-x86_64",
          "retained instance should preserve identity");
    check(snapshot.candidates.empty(), "bridge must not infer update candidates");
    check(snapshot.errors.size() == 2, "identity and source diagnostics should both propagate");
    check(snapshot.errors[0].code == ecosystem::core::SourceErrorCode::invalid_identity,
          "missing identity should be reported");
    check(snapshot.errors[0].operation == ecosystem::core::SourceOperation::parse,
          "identity diagnostic should be a parse error");
    check(snapshot.errors[1].code == ecosystem::core::SourceErrorCode::malformed_data,
          "source diagnostic should be reported as malformed data");
    check(snapshot.errors[1].message == "malformed package metadata",
          "source diagnostic message should be preserved");
}

void test_bridge_rejects_empty_software_id_without_consuming_instance_id()
{
    PacmanScanResult scan;
    scan.available = true;

    ecosystem::inventory::pacman::PacmanPackageRecord invalid;
    invalid.name.clear();
    invalid.version = "1.0";
    invalid.architecture = "x86_64";
    invalid.instance_id = "shared-id";
    invalid.identity = {"pacman", "system", "/", "", "", "", "x86_64", "", "local"};
    scan.packages.push_back(invalid);

    ecosystem::inventory::pacman::PacmanPackageRecord valid;
    valid.name = "bash";
    valid.version = "5.2.21-1";
    valid.architecture = "x86_64";
    valid.instance_id = "shared-id";
    valid.identity = {"pacman", "system", "/", "bash", "", "", "x86_64", "", "local"};
    scan.packages.push_back(valid);

    SnapshotInputs inputs;
    inputs.source_id = "pacman";
    inputs.capture_id = "capture-6";
    inputs.generation = 19;

    const ScanSnapshot snapshot = to_scan_snapshot(scan, inputs);

    check(snapshot.state == ecosystem::core::SnapshotState::partial,
          "malformed scan should be partial");
    check(snapshot.instances.size() == 1,
          "valid neighboring record should be retained");
    check(snapshot.instances.front().software_id.value == "bash",
          "retained instance should be the valid record");
    check(snapshot.instances.front().instance_id.value == "shared-id",
          "valid record should keep the shared stable id");
    check(snapshot.errors.size() == 1,
          "only the malformed record should be reported");
    check(snapshot.errors.front().code == ecosystem::core::SourceErrorCode::invalid_identity,
          "empty software id should be invalid_identity");
    check(snapshot.errors.front().message == "pacman package has no software ID",
          "empty software id should report the actual malformed field");
}

ScanSnapshot installed_snapshot(std::string package = "bash",
                                std::string version = "5.2.21-1",
                                std::string architecture = "x86_64")
{
    ScanSnapshot snapshot;
    snapshot.source_id = "pacman";
    snapshot.capture_id = "pacman-capture-1";
    snapshot.generation = 42;
    snapshot.state = SnapshotState::complete;

    InstalledInstance instance;
    instance.software_id.value = package;
    instance.instance_id.value = "pacman-system-" + package + "-" + architecture;
    instance.version.descriptor.manager = "pacman";
    instance.version.descriptor.raw = version;
    instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
    instance.identity = {"pacman", "system", "/", package, "", "",
                         architecture, "", "local"};
    snapshot.instances.push_back(std::move(instance));
    return snapshot;
}

PacmanProcessResult successful_query(QString output)
{
    return {true, false, false, true, 0, std::move(output), {}};
}

void test_candidate_query_maps_exact_pacman_candidate_without_version_ordering()
{
    bool queriedNativePackages = false;
    bool queriedCandidates = false;
    PacmanCandidateAdapter adapter([&](const QString &program, const QStringList &arguments,
                                       int timeout, int outputLimit) {
        check(timeout == 30000 && outputLimit == 1024 * 1024,
              "candidate query should use bounded process defaults");
        if (arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")}) {
            check(program == QStringLiteral("pacman"), "native membership uses the local pacman database");
            queriedNativePackages = true;
            return successful_query(QStringLiteral("bash\n"));
        }
        check(program == QStringLiteral("checkupdates")
                  && arguments == QStringList{QStringLiteral("--nocolor")},
              "candidate scan should use checkupdates' isolated sync database");
        queriedCandidates = true;
        return successful_query(QStringLiteral("core/bash 5.2.21-1 -> 5.3-2\n"));
    });

    const ScanSnapshot installed = installed_snapshot();
    const ScanSnapshot candidates = adapter.discover_candidates(installed);
    check(queriedNativePackages && queriedCandidates,
          "valid installed snapshot should identify native packages and query upgrade candidates");
    check(candidates.state == SnapshotState::complete, "valid upgrade output should be complete");
    check(candidates.source_id == installed.source_id
              && candidates.capture_id == installed.capture_id
              && candidates.generation == installed.generation,
          "candidate snapshot should retain installed provenance");
    check(candidates.instances.empty(), "candidate scan must not fabricate installed instances");
    check(candidates.candidates.size() == 1, "one explicit Pacman row should yield one candidate");
    const auto &candidate = candidates.candidates.front();
    check(candidate.software_id.value == "bash", "repository prefix should not alter package identity");
    check(candidate.instance_id.value == installed.instances.front().instance_id.value,
          "candidate should map to the exact installed instance");
    check(candidate.version.descriptor.manager == "pacman"
              && candidate.version.descriptor.raw == "5.3-2"
              && candidate.version.descriptor.scheme == version_id_001::VersionScheme::opaque,
          "candidate version should remain an opaque Pacman-provided descriptor");
    check(candidate.source_evidence.source_name == "pacman"
              && candidate.source_evidence.channel == "core"
              && candidate.source_evidence.metadata_cached == std::optional<bool>(false)
              && candidate.source_evidence.freshness == ecosystem::core::MetadataFreshness::unknown
              && candidate.source_evidence.installation_scope == "system"
              && candidate.source_evidence.installation_root == "/",
          "candidate should preserve its exact repository, instance scope, and temporary DB freshness limits");

    const auto core = ecosystem::core::reconcile_snapshots(installed, candidates);
    check(core.records.size() == 1
              && core.records.front().update_status == ecosystem::core::UpdateStatus::candidate
              && core.records.front().update_source.channel == "core",
          "Core reconciliation should expose the candidate and its repository evidence");
}

void test_cancellation_prevents_pacman_update_query()
{
    auto cancellation = std::make_shared<ecosystem::core::ScanCancellationToken>();
    int processCount = 0;
    PacmanCandidateAdapter adapter([&](const QString &program, const QStringList &arguments,
                                       int, int) {
        ++processCount;
        check(program == QStringLiteral("pacman")
                  && arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")},
              "local native-package lookup is the only command before cancellation");
        cancellation->cancel();
        return successful_query(QStringLiteral("bash\n"));
    });
    ScanSnapshot installed = installed_snapshot();
    installed.cancellation_token = cancellation;

    const ScanSnapshot result = adapter.discover_candidates(installed);
    check(processCount == 1,
          "cancellation after local membership lookup prevents checkupdates from starting");
    check(result.cancelled && result.state == SnapshotState::partial
              && result.update_checks.size() == 1
              && result.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::cancelled
              && result.update_checks.front().reason
                  == ecosystem::core::UpdateCheckReason::cancelled
              && !result.update_checks.front().request_attempted,
          "pacman cancellation is explicit and remains unqueried");
}

void test_default_process_runner_uses_each_query_argument_list()
{
    QTemporaryDir tempDirectory;
    check(tempDirectory.isValid(), "default runner fixture should have a temporary directory");

    QFile fakePacman(tempDirectory.filePath(QStringLiteral("pacman")));
    check(fakePacman.open(QIODevice::WriteOnly), "fake pacman executable should open");
    const QByteArray pacmanScript = R"(#!/bin/sh
if [ "$1" = "-Qn" ] && [ "$2" = "--quiet" ]; then
    printf 'bash\n'
else
    exit 64
fi
)";
    check(fakePacman.write(pacmanScript) == pacmanScript.size(), "fake pacman fixture should be complete");
    check(fakePacman.flush(), "fake pacman fixture should flush");
    fakePacman.close();
    check(fakePacman.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                    | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                    | QFileDevice::ExeGroup | QFileDevice::ReadOther
                                    | QFileDevice::ExeOther),
          "fake pacman fixture should be executable");

    const QString databasePathMarker = tempDirectory.filePath(QStringLiteral("checkupdates-db-path"));
    QFile fakeCheckupdates(tempDirectory.filePath(QStringLiteral("checkupdates")));
    check(fakeCheckupdates.open(QIODevice::WriteOnly), "fake checkupdates executable should open");
    const QByteArray checkupdatesScript = QByteArray("#!/bin/sh\n")
        + QByteArray("if [ \"$1\" != \"--nocolor\" ] || [ -z \"$CHECKUPDATES_DB\" ]; then exit 65; fi\n")
        + QByteArray("printf '%s' \"$CHECKUPDATES_DB\" > '") + databasePathMarker.toUtf8()
        + QByteArray("'\nmkdir -p \"$CHECKUPDATES_DB\"\nprintf 'core/bash 5.2.21-1 -> 5.3-2\\n'\n");
    check(fakeCheckupdates.write(checkupdatesScript) == checkupdatesScript.size(),
          "fake checkupdates fixture should be complete");
    fakeCheckupdates.flush();
    fakeCheckupdates.close();
    check(fakeCheckupdates.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                          | QFileDevice::ExeOwner | QFileDevice::ReadGroup
                                          | QFileDevice::ExeGroup | QFileDevice::ReadOther
                                          | QFileDevice::ExeOther),
          "fake checkupdates fixture should be executable");

    struct PathRestore {
        QByteArray value = qgetenv("PATH");
        bool wasSet = qEnvironmentVariableIsSet("PATH");
        ~PathRestore()
        {
            if (wasSet)
                qputenv("PATH", value);
            else
                qunsetenv("PATH");
        }
    } restore;

    const QByteArray testPath = tempDirectory.path().toUtf8() + ':' + restore.value;
    check(qputenv("PATH", testPath), "test PATH should select the synthetic pacman executable");

    const QString isolatedDb = tempDirectory.filePath(QStringLiteral("cache/checkupdates-db"));
    const ScanSnapshot result = PacmanCandidateAdapter({}, 30000, 1024 * 1024, isolatedDb)
        .discover_candidates(installed_snapshot());
    check(result.state == SnapshotState::complete && result.errors.empty(),
          "default QProcess runner should use native-query args and isolated checkupdates");
    check(result.candidates.size() == 1
              && result.candidates.front().software_id.value == "bash"
              && result.candidates.front().version.descriptor.raw == "5.3-2",
          "default QProcess runner should preserve the synthetic candidate");
    QFile marker(databasePathMarker);
    check(marker.open(QIODevice::ReadOnly), "checkupdates fixture should record its isolated database path");
    const QString databasePath = QString::fromUtf8(marker.readAll());
    marker.close();
    check(databasePath == isolatedDb && QFileInfo(databasePath).isDir(),
          "checkupdates should use its dedicated persistent test cache directory");
}

void test_empty_candidate_output_is_a_complete_empty_scan()
{
    PacmanCandidateAdapter adapter([](const QString &, const QStringList &arguments, int, int) {
        return successful_query(arguments.contains(QStringLiteral("-Qn"))
            ? QStringLiteral("bash\n") : QString{});
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.state == SnapshotState::complete, "empty successful query should be complete");
    check(result.candidates.empty() && result.errors.empty(),
          "empty successful query should not fabricate candidates or errors");
    check(result.update_checks.size() == 1
              && result.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::no_candidate
              && result.update_checks.front().source_evidence.channel.empty()
              && result.update_checks.front().source_evidence.metadata_cached
                  == std::optional<bool>(false)
              && result.update_checks.front().source_evidence.freshness
                  == ecosystem::core::MetadataFreshness::unknown,
          "fresh empty results should say no candidate and keep the queried channel unspecified");
}

void test_checkupdates_exit_two_means_no_updates()
{
    PacmanCandidateAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman") && arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        PacmanProcessResult result = successful_query({});
        result.exit_code = 2;
        return result;
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.state == SnapshotState::complete && result.errors.empty()
              && result.candidates.empty(),
          "checkupdates exit code 2 with empty output is its documented no-update result");
    check(result.update_checks.size() == 1
              && result.update_checks.front().status == ecosystem::core::UpdateCheckStatus::no_candidate,
          "checkupdates exit 2 means no candidate, not proof that every repository is current");
}

void test_checkupdates_exit_two_with_verification_rows_recovers_candidates()
{
    PacmanCandidateAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman") && arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        if (program == QStringLiteral("checkupdates")) {
            PacmanProcessResult result = successful_query({});
            result.exit_code = 2;
            return result;
        }
        if (program == QStringLiteral("pacman")
            && arguments.contains(QStringLiteral("-Qu"))
            && arguments.contains(QStringLiteral("--dbpath")))
            return successful_query(QStringLiteral("core/bash 5.2.21-1 -> 5.3-2\n"));
        if (program == QStringLiteral("pacman")
            && arguments.first() == QStringLiteral("-Si"))
            return successful_query(QStringLiteral(
                "Repository : core\nName : bash\nVersion : 5.3-2\n\n"));
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.candidates.size() == 1
              && result.candidates.front().version.descriptor.raw == "5.3-2"
              && result.candidates.front().source_evidence.channel == "core"
              && result.candidates.front().source_evidence.metadata_cached
                  == std::optional<bool>(false),
          "isolated -Qu rows that contradict checkupdates' silent empty exit must recover the real candidate");
    check(result.update_checks.empty(),
          "recovered candidate instances are represented by the candidate row itself");
    check(!result.errors.empty()
              && result.errors.front().message.find("verification rows are used")
                  != std::string::npos,
          "the silent-empty contradiction must stay visible in source diagnostics");
}

void test_checkupdates_exit_two_with_failed_verification_stays_unavailable()
{
    PacmanCandidateAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman") && arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        if (program == QStringLiteral("checkupdates")) {
            PacmanProcessResult result = successful_query({});
            result.exit_code = 2;
            return result;
        }
        if (program == QStringLiteral("pacman")
            && arguments.contains(QStringLiteral("-Qu"))
            && arguments.contains(QStringLiteral("--dbpath"))) {
            PacmanProcessResult result = successful_query({});
            result.exit_code = 1;
            result.std_err = QStringLiteral("error: could not lock database");
            return result;
        }
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.candidates.empty() && result.errors.size() == 1
              && result.errors.front().code == ecosystem::core::SourceErrorCode::unavailable
              && result.errors.front().retryable
              && result.errors.front().message.find("failed isolated verification")
                  != std::string::npos
              && result.errors.front().message.find("could not lock database")
                  != std::string::npos,
          "a failed isolated verification must surface its stderr instead of a false no-update verdict");
    check(result.update_checks.size() == 1
              && result.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::unavailable,
          "unverified empty results must not mark installed packages as no_candidate");
}

void test_checkupdates_exit_two_with_clean_exit_one_means_no_updates()
{
    PacmanCandidateAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman") && arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        if (program == QStringLiteral("checkupdates")) {
            PacmanProcessResult result = successful_query({});
            result.exit_code = 2;
            return result;
        }
        if (program == QStringLiteral("pacman")
            && arguments.contains(QStringLiteral("-Qu"))
            && arguments.contains(QStringLiteral("--dbpath"))) {
            PacmanProcessResult result = successful_query({});
            result.exit_code = 1;
            return result;
        }
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.state == SnapshotState::complete && result.errors.empty()
              && result.candidates.empty(),
          "pacman -Qu exit code 1 with empty output and clean stderr is the no-update result");
    check(result.update_checks.size() == 1
              && result.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::no_candidate,
          "verified empty isolated query marks installed packages as no_candidate");
}

void test_checkupdates_timeout_stays_unavailable()
{
    PacmanCandidateAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman") && arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        return PacmanProcessResult{true, true, false, false, -1, {}, {}};
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.state == SnapshotState::partial && result.candidates.empty()
              && result.errors.size() == 2
              && result.errors.front().code == ecosystem::core::SourceErrorCode::unavailable
              && result.errors.front().message.find("timeout") != std::string::npos,
          "checkupdates timeout and unavailable cached fallback remain separately diagnosed");
    check(result.update_checks.size() == 1
              && result.update_checks.front().status == ecosystem::core::UpdateCheckStatus::unavailable,
          "checkupdates timeout must not become a no-candidate or current result");
}

void test_timeout_falls_back_to_cached_candidate_with_repository_evidence()
{
    bool checkedFresh = false;
    bool checkedCached = false;
    bool resolvedRepository = false;
    PacmanCandidateAdapter adapter([&](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")})
            return successful_query(QStringLiteral("bash\n"));
        if (program == QStringLiteral("checkupdates")) {
            checkedFresh = true;
            return PacmanProcessResult{true, true, false, false, -1, {}, {}};
        }
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Qu"), QStringLiteral("--color"),
                                        QStringLiteral("never")}) {
            checkedCached = true;
            return successful_query(QStringLiteral("bash 5.2.21-1 -> 5.3-2\n"));
        }
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Si"), QStringLiteral("--"),
                                        QStringLiteral("bash")}) {
            resolvedRepository = true;
            return successful_query(QStringLiteral(
                "Repository : core\nName : bash\nVersion : 5.3-2\n\n"));
        }
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(checkedFresh && checkedCached && resolvedRepository,
          "fresh timeout should fall back to cached metadata and query the exact package record");
    check(result.state == SnapshotState::partial && result.candidates.size() == 1
              && result.candidates.front().version.descriptor.raw == "5.3-2"
              && result.candidates.front().source_evidence.channel == "core"
              && result.candidates.front().source_evidence.metadata_cached
                  == std::optional<bool>(true)
              && result.candidates.front().source_evidence.basis
                  == ecosystem::core::UpdateSourceEvidenceBasis::current_manager_query,
          "cached candidate must preserve repository, cache state, and source-query basis");
    check(!result.errors.empty()
              && result.errors.front().message.find("timeout") != std::string::npos,
          "cached fallback must not hide the fresh-query timeout");
}

void test_multi_repository_package_records_resolve_by_version()
{
    PacmanCandidateAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")})
            return successful_query(QStringLiteral("bash\n"));
        if (program == QStringLiteral("checkupdates"))
            return successful_query(QStringLiteral("bash 5.2.21-1 -> 5.3-2\n"));
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Si"), QStringLiteral("--dbpath"),
                                        QStringLiteral("/tmp/omarchy-fixture/db"),
                                        QStringLiteral("--"), QStringLiteral("bash")}) {
            // Omarchy ships a local "omarchy" repository that shadows packages
            // from the official repositories, so the same name resolves twice.
            return successful_query(QStringLiteral(
                "Repository : omarchy\nName : bash\nVersion : 5.3-2\n\n"
                "Repository : core\nName : bash\nVersion : 5.2.21-1\n\n"));
        }
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    }, 30000, 1024 * 1024, QStringLiteral("/tmp/omarchy-fixture/db"));
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.errors.empty(),
          "a package listed by two repositories is not malformed repository data");
    check(result.candidates.size() == 1
              && result.candidates.front().source_evidence.channel == "omarchy",
          "the repository whose version matches the observed candidate must win");
}

void test_unprefixed_candidate_uses_isolated_database_for_repository_resolution()
{
    QTemporaryDir temporaryDirectory;
    check(temporaryDirectory.isValid(), "fresh source fixture should have a private temp root");
    const QString databasePath = temporaryDirectory.filePath(QStringLiteral("db"));
    bool usedIsolatedDb = false;
    PacmanCandidateAdapter adapter([&](const QString &program, const QStringList &arguments, int, int) {
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")})
            return successful_query(QStringLiteral("bash\n"));
        if (program == QStringLiteral("checkupdates"))
            return successful_query(QStringLiteral("bash 5.2.21-1 -> 5.3-2\n"));
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Si"), QStringLiteral("--dbpath"),
                                        databasePath, QStringLiteral("--"), QStringLiteral("bash")}) {
            usedIsolatedDb = true;
            return successful_query(QStringLiteral(
                "Repository : extra\nName : bash\nVersion : 5.3-2\n\n"));
        }
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    }, 30000, 1024 * 1024, databasePath);
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(usedIsolatedDb && result.candidates.size() == 1
              && result.candidates.front().source_evidence.channel == "extra"
              && result.candidates.front().source_evidence.metadata_cached
                  == std::optional<bool>(false),
          "fresh candidate repository resolution must use the isolated synchronized database");
}

void test_foreign_packages_are_not_reported_up_to_date()
{
    PacmanCandidateAdapter adapter([](const QString &, const QStringList &, int, int) {
        return successful_query({});
    });
    const ScanSnapshot result = adapter.discover_candidates(installed_snapshot());
    check(result.state == SnapshotState::complete && result.candidates.empty(),
          "foreign package with no sync-database candidate should remain unavailable in a complete source query");
    check(result.update_checks.size() == 1
              && result.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::unavailable
              && result.update_checks.front().reason
                  == ecosystem::core::UpdateCheckReason::foreign_package_outside_sync_databases
              && result.update_checks.front().detail.find("不能据此认定来自 AUR")
                  != std::string::npos,
          "absence from pacman sync databases must not be reported as up to date");
    check(result.errors.empty(),
          "foreign package absence is a per-package condition and must not be reported as a source-level error");
}

void test_candidate_query_fails_closed_for_partial_or_invalid_results()
{
    bool invokedForPartial = false;
    PacmanCandidateAdapter adapter([&](const QString &, const QStringList &, int, int) {
        invokedForPartial = true;
        return successful_query(QStringLiteral("bash 5.2.21-1 -> 5.3-2 trailing\n"));
    });

    ScanSnapshot partial = installed_snapshot();
    partial.state = SnapshotState::partial;
    partial.errors.push_back({"pacman", ecosystem::core::SourceOperation::parse,
                              ecosystem::core::SourceErrorCode::malformed_data,
                              "fixture parse error", false});
    const ScanSnapshot skipped = adapter.discover_candidates(partial);
    check(!invokedForPartial && skipped.state == SnapshotState::partial
              && skipped.candidates.empty(),
          "partial installed data must not be queried or produce candidates");

    const ScanSnapshot malformed = adapter.discover_candidates(installed_snapshot());
    check(malformed.state == SnapshotState::partial && malformed.candidates.empty()
              && malformed.errors.front().code == ecosystem::core::SourceErrorCode::malformed_data,
          "unrecognized output must fail closed");
}

void test_candidate_query_rejects_command_failure_and_version_mismatch()
{
    PacmanCandidateAdapter failed([](const QString &, const QStringList &, int, int) {
        return PacmanProcessResult{true, false, false, true, 1, {},
                                   QStringLiteral("query failed")};
    });
    const ScanSnapshot commandFailure = failed.discover_candidates(installed_snapshot());
    check(commandFailure.state == SnapshotState::partial && commandFailure.candidates.empty(),
          "failed pacman command must not produce candidates");
    check(commandFailure.update_checks.size() == 1
              && commandFailure.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::unavailable,
          "failed native/candidate queries must not become a no-update result");

    PacmanCandidateAdapter mismatch([](const QString &, const QStringList &arguments, int, int) {
        if (arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        return successful_query(QStringLiteral("bash 5.2.20-1 -> 5.3-2\n"));
    });
    const ScanSnapshot stale = mismatch.discover_candidates(installed_snapshot());
    check(stale.state == SnapshotState::partial && stale.candidates.empty()
              && stale.errors.front().code == ecosystem::core::SourceErrorCode::inconsistent_snapshot,
          "a query row for another installed version must not be attached to the snapshot");
}

void test_candidate_query_rejects_ambiguous_instances_and_duplicate_rows()
{
    PacmanCandidateAdapter adapter([](const QString &, const QStringList &arguments, int, int) {
        if (arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        return successful_query(QStringLiteral("bash 5.2.21-1 -> 5.3-2\n"));
    });
    ScanSnapshot ambiguous = installed_snapshot();
    InstalledInstance second = ambiguous.instances.front();
    second.instance_id.value += "-other-arch";
    second.identity.architecture = "i686";
    ambiguous.instances.push_back(std::move(second));
    const ScanSnapshot result = adapter.discover_candidates(ambiguous);
    check(result.state == SnapshotState::partial && result.candidates.empty()
              && result.errors.front().code == ecosystem::core::SourceErrorCode::unmatched_candidate,
          "a package-name row must not guess between multiple installed instances");

    PacmanCandidateAdapter duplicates([](const QString &, const QStringList &arguments, int, int) {
        if (arguments.contains(QStringLiteral("-Qn")))
            return successful_query(QStringLiteral("bash\n"));
        return successful_query(QStringLiteral(
            "bash 5.2.21-1 -> 5.3-2\nbash 5.2.21-1 -> 5.3-2\n"));
    });
    const ScanSnapshot duplicateRows = duplicates.discover_candidates(installed_snapshot());
    check(duplicateRows.state == SnapshotState::partial && duplicateRows.candidates.empty()
              && duplicateRows.errors.front().code == ecosystem::core::SourceErrorCode::duplicate_identity,
          "duplicate Pacman rows must not create duplicate candidates");
}

void test_recovery_level_requires_complete_evidence()
{
    using namespace ecosystem::inventory::pacman;
    SystemUpdatePreflightFacts facts;

    facts.recovery_path_verified = true;
    facts.recovery_detail = "fixture restore path independently verified";
    check(assess_system_update_recovery(facts).level == SystemUpdateRecoveryLevel::A,
          "only explicit verified restore-path evidence may produce recovery level A");

    facts = {};
    facts.root_snapshot_observed = true;
    facts.recovery_detail = "root config root snapshot #42; restore not tested";
    facts.recovery_points = {facts.recovery_detail};
    const auto snapshot = assess_system_update_recovery(facts);
    check(snapshot.level == SystemUpdateRecoveryLevel::B
              && snapshot.recovery_points.size() == 1
              && snapshot.detail.find("restore not tested") != std::string::npos,
          "an observed snapshot is level B and preserves its concrete result without claiming restore");

    facts = {};
    facts.manager_rollback_available = true;
    facts.manager_rollback_detail = "fixture manager rollback capability";
    check(assess_system_update_recovery(facts).level == SystemUpdateRecoveryLevel::C,
          "manager rollback evidence maps to level C");

    facts = {};
    facts.installation_log_available = true;
    facts.recovery_artifact_detail = "fixture installation log";
    check(assess_system_update_recovery(facts).level == SystemUpdateRecoveryLevel::D,
          "logs or package cache alone map to level D");

    facts = {};
    facts.root_snapshot_observed = false;
    facts.manager_rollback_available = false;
    facts.installation_log_available = false;
    facts.package_cache_available = false;
    facts.recovery_inventory_complete = true;
    check(assess_system_update_recovery(facts).level == SystemUpdateRecoveryLevel::E,
          "level E requires an explicitly complete inventory that found no recovery evidence");

    facts.recovery_inventory_complete.reset();
    check(assess_system_update_recovery(facts).level == SystemUpdateRecoveryLevel::unknown,
          "partial inventory must remain unknown rather than being treated as no recovery capability");
}

} // namespace

void test_aur_upstream_resolves_foreign_packages()
{
    using namespace ecosystem::core;
    // A package the distribution does not carry is not "unavailable": its own
    // upstream (AUR) publishes the project's real version and home page.
    const auto makeAdapter = [](const QString &aurVersion, QStringList *queried,
                                bool *fetched, const QString &url = QStringLiteral(
                                    "https://github.com/kopia/kopia")) {
        return PacmanCandidateAdapter(
            [](const QString &program, const QStringList &arguments, int, int) {
                if (program == QLatin1String("pacman")
                    && arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")})
                    return successful_query(QString{});
                if (program == QLatin1String("pacman")
                    && arguments == QStringList{QStringLiteral("-Qm"), QStringLiteral("--quiet")})
                    return successful_query(QStringLiteral("kopia-bin\n"));
                return PacmanProcessResult{true, false, false, true, 2, QString{}, QString{}};
            },
            30000, 1024 * 1024, {},
            [queried, fetched, aurVersion, url](const QStringList &packages, int) {
                *queried = packages;
                *fetched = true;
                const QString body = QStringLiteral(
                    "{\"resultcount\":1,\"type\":\"multiinfo\",\"results\":[{"
                    "\"Name\":\"kopia-bin\",\"Version\":\"%1\","
                    "\"URL\":\"%2\",\"PackageBase\":\"kopia-bin\","
                    "\"OutOfDate\":null}]}").arg(aurVersion, url);
                return body.toUtf8();
            });
    };

    ScanSnapshot installed = installed_snapshot("kopia-bin", "0.23.1-1");
    QStringList queried;
    bool fetched = false;
    PacmanCandidateAdapter adapter = makeAdapter(QStringLiteral("0.24.0-1"), &queried, &fetched);
    const ScanSnapshot result = adapter.discover_candidates(installed);
    check(fetched && queried == QStringList{QStringLiteral("kopia-bin")},
          "foreign packages should be looked up at their own upstream, not left unresolved");
    check(result.candidates.size() == 1,
          "an upstream version above the installed one should yield a candidate");
    const auto &candidate = result.candidates.front();
    check(candidate.version.descriptor.raw == "0.24.0-1",
          "the candidate should carry the upstream version");
    check(candidate.source_evidence.source_name == "aur"
              && candidate.source_evidence.channel == "aur",
          "candidate evidence should name the real upstream instead of the distribution");
    check(candidate.source_evidence.source_uri == "https://aur.archlinux.org/packages/kopia-bin",
          "candidate evidence must identify the actual AUR query channel");
    check(candidate.risk == UpdateRisk::unknown,
          "the AUR channel alone cannot establish update risk");

    const CoreSnapshot combined = reconcile_snapshots(installed, result);
    check(combined.records.size() == 1
              && combined.records.front().update_status == UpdateStatus::candidate,
          "an exact AUR query should survive the production Core evidence checks");
    ScanSnapshot mismatched = result;
    mismatched.candidates.front().source_evidence.source_uri =
        "https://aur.archlinux.org/packages/another-package";
    const auto rejected = reconcile_snapshots(installed, mismatched);
    check(rejected.records.size() == 1
              && rejected.records.front().update_status != UpdateStatus::candidate,
          "AUR evidence for another package must never become this instance's candidate");
    check(plan_system_update(combined).candidate_records.empty(),
          "an observed AUR version must stay out of the pacman sync transaction");

    const auto older = makeAdapter(QStringLiteral("0.22.0-1"), &queried, &fetched)
        .discover_candidates(installed);
    check(older.candidates.empty(),
          "an older published AUR version must not become an update candidate");

    QStringList queriedSame;
    bool fetchedSame = false;
    PacmanCandidateAdapter sameAdapter =
        makeAdapter(QStringLiteral("0.23.1-1"), &queriedSame, &fetchedSame);
    const ScanSnapshot same = sameAdapter.discover_candidates(installed);
    check(same.candidates.empty(),
          "an upstream version equal to the installed one is not a candidate");
    bool sawUpToDate = false;
    for (const auto &update : same.update_checks) {
        if (update.instance_id.value == installed.instances.front().instance_id.value
            && update.status == UpdateCheckStatus::no_candidate)
            sawUpToDate = true;
    }
    check(sawUpToDate,
          "a confirmed upstream match should be reported as no candidate, not unavailable");
}

void test_installed_risk_assessment_uses_sync_repository_evidence()
{
    ScanSnapshot installed = installed_snapshot("bash", "5.2.21-1");
    InstalledInstance overlay = installed.instances.front();
    overlay.software_id.value = "omarchy-keybindings";
    overlay.instance_id.value = "pacman-system-omarchy-keybindings-x86_64";
    overlay.version.descriptor.raw = "1.0-1";
    installed.instances.push_back(overlay);
    InstalledInstance shadowed = installed.instances.front();
    shadowed.software_id.value = "shadowed";
    shadowed.instance_id.value = "pacman-system-shadowed-x86_64";
    shadowed.version.descriptor.raw = "2.0-1";
    installed.instances.push_back(shadowed);
    InstalledInstance foreign = installed.instances.front();
    foreign.software_id.value = "aur-tool";
    foreign.instance_id.value = "pacman-system-aur-tool-x86_64";
    foreign.version.descriptor.raw = "0.1-1";
    installed.instances.push_back(foreign);

    bool sawRepositoryQuery = false;
    PacmanCandidateAdapter adapter([&](const QString &program, const QStringList &arguments,
                                       int, int outputLimit) {
        if (program == QStringLiteral("pacman")
            && arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")})
            return successful_query(QStringLiteral("bash\nomarchy-keybindings\nshadowed\n"));
        if (program == QStringLiteral("pacman") && arguments.first() == QStringLiteral("-Si")) {
            sawRepositoryQuery = true;
            check(outputLimit >= 8 * 1024 * 1024,
                  "full-inventory repository lookup needs its own larger output bound");
            return successful_query(QStringLiteral(
                "Repository : core\nName : bash\nVersion : 5.2.21-1\n\n"
                "Repository : omarchy\nName : omarchy-keybindings\nVersion : 1.0-1\n\n"
                "Repository : extra\nName : shadowed\nVersion : 2.0-1\n\n"
                "Repository : omarchy\nName : shadowed\nVersion : 2.0-1\n\n"));
        }
        return PacmanProcessResult{true, false, false, true, 64, {},
                                   QStringLiteral("unexpected command arguments")};
    });

    const auto assessments = adapter.assess_installed_risks(installed);
    check(sawRepositoryQuery, "installed risk assessment resolves sync repositories");
    check(assessments.size() == 3,
          "only packages served by a sync repository receive an installed risk");
    check(assessments[0].instance_id.value == "pacman-system-bash-x86_64"
              && assessments[0].risk == UpdateRisk::low
              && assessments[0].source_repository == "core",
          "an official Arch repository yields low installed risk");
    check(assessments[1].instance_id.value == "pacman-system-omarchy-keybindings-x86_64"
              && assessments[1].risk == UpdateRisk::medium
              && assessments[1].source_repository == "omarchy",
          "an overlay repository yields medium installed risk");
    check(assessments[2].instance_id.value == "pacman-system-shadowed-x86_64"
              && assessments[2].risk == UpdateRisk::medium,
          "a package shadowed by an overlay repository stays medium");
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    try {
        const QString sensitiveDiagnostics =
            QStringLiteral("Authorization: Bearer header-secret\n")
            + QStringLiteral("Cookie: session=cookie-secret\n")
            + QStringLiteral("NPM_TOKEN=environment-secret\n")
            + QStringLiteral("https://user:password@example.invalid/repo?token=url-secret");
        const QString safeDiagnostics = ecosystem::inventory::pacman::
            sanitize_system_update_output(sensitiveDiagnostics);
        check(!safeDiagnostics.contains(QStringLiteral("header-secret"))
                  && !safeDiagnostics.contains(QStringLiteral("cookie-secret"))
                  && !safeDiagnostics.contains(QStringLiteral("environment-secret"))
                  && !safeDiagnostics.contains(QStringLiteral("url-secret"))
                  && !safeDiagnostics.contains(QStringLiteral("user:password")),
              "diagnostic output redacts authorization, cookies, environment tokens and URL credentials");
        test_pacman_candidates_share_one_system_update_boundary();
        test_pacman_plan_rejects_incomplete_and_conflicting_results();
        test_pacman_plan_uses_only_pacman_source_errors();
        test_pacman_preflight_never_implies_execution_readiness();
        test_pacman_confirmation_is_scoped_and_fail_closed();
        test_confirmed_system_update_uses_only_bound_fake_executor();
        test_production_process_executor_uses_task_bound_qprocess();
        test_task_authorization_and_executable_checks_fail_closed();
        test_independent_worker_ipc_routes_and_refuses_untrusted_requests();
        test_independent_worker_ipc_enforces_shared_lock_and_lifecycle();
        test_independent_worker_rejects_arbitrary_ipc_command_fields();
        test_bridge_maps_installed_package_facts();
        test_bridge_propagates_unavailable_scan();
        test_bridge_propagates_malformed_and_duplicate_identities();
        test_bridge_unavailable_scan_without_diagnostic();
        test_bridge_available_scan_retains_valid_instances_with_malformed_diagnostics();
        test_bridge_rejects_empty_software_id_without_consuming_instance_id();
        test_candidate_query_maps_exact_pacman_candidate_without_version_ordering();
        test_recovery_level_requires_complete_evidence();
        test_cancellation_prevents_pacman_update_query();
        test_default_process_runner_uses_each_query_argument_list();
        test_empty_candidate_output_is_a_complete_empty_scan();
        test_checkupdates_exit_two_means_no_updates();
        test_checkupdates_exit_two_with_verification_rows_recovers_candidates();
        test_checkupdates_exit_two_with_failed_verification_stays_unavailable();
        test_checkupdates_exit_two_with_clean_exit_one_means_no_updates();
        test_checkupdates_timeout_stays_unavailable();
        test_timeout_falls_back_to_cached_candidate_with_repository_evidence();
        test_multi_repository_package_records_resolve_by_version();
        test_unprefixed_candidate_uses_isolated_database_for_repository_resolution();
        test_aur_upstream_resolves_foreign_packages();
        test_foreign_packages_are_not_reported_up_to_date();
        test_candidate_query_fails_closed_for_partial_or_invalid_results();
        test_candidate_query_rejects_command_failure_and_version_mismatch();
        test_candidate_query_rejects_ambiguous_instances_and_duplicate_rows();
        test_installed_risk_assessment_uses_sync_repository_evidence();
        std::cout << "ALL PACMAN CORE SNAPSHOT BRIDGE TESTS PASSED\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
