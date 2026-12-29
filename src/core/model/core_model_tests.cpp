#include "core_model.hpp"
#include "cli_path.hpp"

#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QTemporaryDir>

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/resource.h>

using namespace ecosystem::core;

namespace {

int checks = 0;

void check(bool condition, const char *label)
{
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        std::exit(1);
    }
}

InstalledVersion version(std::string manager, std::string raw,
                         version_id_001::VersionScheme scheme = version_id_001::VersionScheme::semver)
{
    return {{std::move(manager), std::move(raw), scheme}};
}

InstanceIdentity identity(std::string manager = "flatpak",
                          std::string scope = "user",
                          std::string root = "/mock/flatpak/user",
                          std::string package = "org.example.Editor",
                          std::string channel = "stable",
                          std::string qualifier = {},
                          std::string architecture = "x86_64",
                          std::string branch = "stable",
                          std::string origin = "flathub")
{
    return {std::move(manager), std::move(scope), std::move(root),
            std::move(package), std::move(channel), std::move(qualifier),
            std::move(architecture), std::move(branch), std::move(origin)};
}

InstallInstanceId instance_id(const InstanceIdentity &value)
{
    const auto result = make_install_instance_id(value);
    check(result.id.has_value(), "instance identity builds");
    return *result.id;
}

InstalledInstance installed(std::string software, InstallInstanceId id,
                            std::string manager, std::string raw,
                            TrustSource trust = TrustSource::unknown,
                            UpdateRisk risk = UpdateRisk::unknown)
{
    return {{std::move(software)}, std::move(id),
            version(std::move(manager), std::move(raw)), trust, risk};
}

UpdateCandidate candidate(std::string software, InstallInstanceId id,
                          std::string manager, std::string raw,
                          TrustSource trust = TrustSource::unknown,
                          UpdateRisk risk = UpdateRisk::unknown)
{
    return {{std::move(software)}, std::move(id),
            version(std::move(manager), std::move(raw)), trust, risk};
}

UpdateSourceEvidence flatpak_evidence(const InstanceIdentity &sourceIdentity,
                                      const std::string &revision)
{
    UpdateSourceEvidence evidence;
    evidence.source_name = sourceIdentity.origin;
    evidence.channel = sourceIdentity.branch;
    evidence.checked_at_utc = "2026-11-02T00:00:00Z";
    evidence.metadata_revision = revision;
    evidence.freshness = MetadataFreshness::unknown;
    evidence.remote_ref = "app/" + sourceIdentity.package_id + "/"
        + sourceIdentity.architecture + "/" + sourceIdentity.branch;
    evidence.installation_scope = sourceIdentity.scope;
    evidence.installation_root = sourceIdentity.install_root;
    return evidence;
}

class FixtureAdapter final : public SourceAdapter {
public:
    explicit FixtureAdapter(SnapshotInputs inputs) : m_inputs(std::move(inputs)) {}

    std::string source_id() const override { return m_inputs.source_id; }

    ScanSnapshot discover_instances(const SnapshotInputs &snapshot_inputs) const override
    {
        return {source_id(), snapshot_inputs.capture_id, snapshot_inputs.generation,
                snapshot_inputs.state, snapshot_inputs.instances, {}, snapshot_inputs.errors};
    }

    ScanSnapshot discover_candidates(const SnapshotInputs &snapshot_inputs) const override
    {
        return {source_id(), snapshot_inputs.capture_id, snapshot_inputs.generation,
                snapshot_inputs.state, {}, snapshot_inputs.candidates, snapshot_inputs.errors};
    }

private:
    SnapshotInputs m_inputs;
};

void test_instance_identity_dimensions()
{
    const auto base = identity();
    const auto expected = instance_id(base);
    check(expected.value == instance_id(base).value, "identity is deterministic");

    auto changed = base;
    changed.manager = "pacman";
    check(expected.value != instance_id(changed).value, "manager separates instances");
    changed = base; changed.scope = "system";
    check(expected.value != instance_id(changed).value, "scope separates instances");
    changed = base; changed.install_root = "/mock/flatpak/other";
    check(expected.value != instance_id(changed).value, "install root separates instances");
    changed = base; changed.package_id = "org.example.Other";
    check(expected.value != instance_id(changed).value, "package separates instances");
    changed = base; changed.channel = "beta";
    check(expected.value != instance_id(changed).value, "channel separates instances");
    changed = base; changed.qualifier = "project-a";
    check(expected.value != instance_id(changed).value, "qualifier separates instances");
    changed = base; changed.architecture = "aarch64";
    check(expected.value != instance_id(changed).value, "architecture separates instances");
    changed = base; changed.branch = "beta";
    check(expected.value != instance_id(changed).value, "branch separates instances");
    changed = base; changed.origin = "private-remote";
    check(expected.value != instance_id(changed).value, "origin separates instances");

    changed = base; changed.install_root = " /mock/flatpak/user ";
    const auto opaque_root = instance_id(changed);
    changed.install_root = "/mock/flatpak/user";
    check(opaque_root.value == instance_id(changed).value,
          "base identity trims surrounding root whitespace but does not resolve paths");

    changed = base; changed.install_root.clear();
    check(!make_install_instance_id(changed).id,
          "missing required install root is rejected");
}

void test_source_registry_binds_exact_manager_and_instance_source()
{
    check(source_adapter_id("pacman") == "pacman", "pacman maps to its candidate adapter");
    check(source_adapter_id("rpm") == "rpm-query", "rpm maps to its inventory adapter ID");
    check(source_adapter_id("dpkg") == "dpkg-query", "dpkg maps to its inventory adapter ID");
    check(source_adapter_id("flatpak") == "flatpak-cli", "Flatpak maps to its CLI adapter");
    check(source_adapter_id("npm") == "npm-global", "npm maps to its global adapter");
    check(source_adapter_id("pnpm") == "pnpm-global", "pnpm maps to its global adapter");
    check(source_adapter_id("bun") == "bun-global", "Bun maps to its global adapter");
    check(source_adapter_id("pipx") == "pipx", "pipx maps to its adapter");
    check(source_adapter_id("mise") == "mise", "mise maps to its adapter");
    check(source_adapter_id("uv") == "uv-cli", "uv maps to its CLI adapter");
    check(source_adapter_id("unknown-manager").empty(), "unregistered managers stay unsupported");

    InstanceIdentity npm = identity("npm", "user", "/mock/node/lib/node_modules",
                                    "@example/cli", "", {}, "", "",
                                    "https://registry.npmjs.org");
    auto npmBinding = resolve_update_source(npm);
    check(npmBinding.state == SourceBindingState::bound && npmBinding.binding.has_value(),
          "npm binds from its recorded registry and instance identity");
    if (npmBinding.binding) {
        check(npmBinding.binding->adapter_id == "npm-global"
                  && npmBinding.binding->source_uri == "https://registry.npmjs.org"
                  && npmBinding.binding->channel == "latest",
              "npm binding retains exact registry and effective dist-tag");
    }

    npm.origin = "https://token@registry.npmjs.org";
    check(resolve_update_source(npm).state == SourceBindingState::invalid_identity,
          "npm credentials are rejected from a source binding");

    InstanceIdentity flatpak = identity();
    const auto flatpakBinding = resolve_update_source(flatpak);
    check(flatpakBinding.state == SourceBindingState::bound && flatpakBinding.binding
              && flatpakBinding.binding->source_name == "flathub"
              && flatpakBinding.binding->channel == "stable",
          "Flatpak binds the exact installed remote and branch");

    InstanceIdentity pacman = identity("pacman", "system", "/", "bash", "", {},
                                       "x86_64", "", "local");
    const auto pacmanBinding = resolve_update_source(pacman);
    check(pacmanBinding.state == SourceBindingState::query_required
              && !pacmanBinding.binding,
          "pacman local database provenance does not guess a repository or AUR source");

    InstanceIdentity mise = identity("mise", "user", "/mock/mise/node/1.0.0",
                                     "node", "", {}, "x86_64", "", "");
    check(resolve_update_source(mise).state == SourceBindingState::query_required,
          "mise waits for verified backend/channel evidence");
}

void test_npm_source_evidence_must_match_installed_registry()
{
    InstanceIdentity npmIdentity = identity("npm", "user", "/mock/node/lib/node_modules",
                                            "sample-cli", "", {}, "", "",
                                            "https://registry.npmjs.org");
    const InstallInstanceId id = instance_id(npmIdentity);
    InstalledInstance npm = installed("sample-cli", id, "npm", "1.0.0");
    npm.identity = npmIdentity;

    ScanSnapshot installedSnapshot{"npm-global", "npm-source-capture", 1,
                                   SnapshotState::complete, {npm}, {}, {}};
    UpdateCandidate candidate = ecosystem::core::UpdateCandidate{};
    candidate.software_id.value = "sample-cli";
    candidate.instance_id = id;
    candidate.version = version("npm", "1.1.0");
    candidate.source_evidence = {"registry.npmjs.org", "https://registry.npmjs.org",
                                 "latest", "2026-11-03T00:00:00.000Z", "",
                                 MetadataFreshness::unknown, std::nullopt};
    candidate.source_evidence.basis = UpdateSourceEvidenceBasis::install_metadata;
    ScanSnapshot candidateSnapshot{"npm-global", "npm-source-capture", 1,
                                   SnapshotState::complete, {}, {candidate}, {}};
    const auto bound = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(bound.records.size() == 1
              && bound.records.front().update_status == UpdateStatus::candidate
              && bound.records.front().update_source.source_uri == "https://registry.npmjs.org",
          "npm candidate binds to the exact installed Registry instance");

    candidateSnapshot.candidates.front().source_evidence.source_uri = "https://other.example";
    const auto wrongRegistry = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(wrongRegistry.records.size() == 1
              && wrongRegistry.records.front().update_status == UpdateStatus::unavailable
              && !wrongRegistry.errors.empty()
              && wrongRegistry.errors.back().code == SourceErrorCode::inconsistent_snapshot,
          "candidate evidence from another Registry cannot bind to the installed instance");
}

void test_npm_current_configuration_is_distinct_from_install_history()
{
    InstanceIdentity npmIdentity = identity("npm", "unknown", "/mock/npm/node_modules",
                                            "@scope/tool", "", {}, "", "", "");
    const InstallInstanceId id = instance_id(npmIdentity);
    InstalledInstance npm = installed("@scope/tool", id, "npm", "1.0.0");
    npm.identity = npmIdentity;

    ScanSnapshot installedSnapshot{"npm-global", "npm-config-capture", 4,
                                   SnapshotState::complete, {npm}, {}, {}};
    UpdateCandidate candidate;
    candidate.software_id.value = "@scope/tool";
    candidate.instance_id = id;
    candidate.version = version("npm", "1.1.0");
    candidate.source_evidence.source_name = "registry.example.invalid";
    candidate.source_evidence.source_uri = "https://registry.example.invalid/team/";
    candidate.source_evidence.channel = "latest";
    candidate.source_evidence.checked_at_utc = "2026-11-03T00:00:00.000Z";
    candidate.source_evidence.freshness = MetadataFreshness::unknown;
    candidate.source_evidence.basis =
        UpdateSourceEvidenceBasis::current_manager_configuration;
    candidate.source_evidence.configuration_key = "@scope:registry";
    ScanSnapshot candidateSnapshot{"npm-global", "npm-config-capture", 4,
                                   SnapshotState::complete, {}, {candidate}, {}};

    const auto configured = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(configured.records.size() == 1
              && configured.records.front().update_status == UpdateStatus::candidate
              && configured.records.front().update_source.basis
                  == UpdateSourceEvidenceBasis::current_manager_configuration
              && configured.records.front().update_source.configuration_key == "@scope:registry",
          "scoped current npm Registry configuration can support a read-only candidate check");
    check(configured.records.front().installed.historical_source.state
              == InstallSourceEvidenceState::unknown
              && configured.records.front().execution_authorization
                  == UpdateExecutionAuthorization::not_granted
              && resolve_update_source(npmIdentity).state == SourceBindingState::query_required,
          "current Registry configuration must not become historical provenance or update authorization");

    candidateSnapshot.candidates.front().source_evidence.configuration_key = "@other:registry";
    const auto wrongScope = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(wrongScope.records.front().update_status == UpdateStatus::unavailable
              && !wrongScope.errors.empty(),
          "a scoped Registry configuration for another package scope cannot bind");

    candidateSnapshot.candidates.front().source_evidence.configuration_key = "@scope:registry";
    candidateSnapshot.candidates.front().source_evidence.source_name = "other.example.invalid";
    const auto wrongHost = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(wrongHost.records.front().update_status == UpdateStatus::unavailable,
          "Registry display name must match the configured endpoint host");

    candidateSnapshot.candidates.front().source_evidence.source_name = "registry.example.invalid";
    candidateSnapshot.candidates.front().source_evidence.configuration_key = "registry";
    const auto defaultRegistry = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(defaultRegistry.records.front().update_status == UpdateStatus::candidate,
          "the current default Registry may be used when no scoped Registry override is selected");

    candidateSnapshot.candidates.front().source_evidence.source_uri =
        "https://token:secret@registry.example.invalid/";
    const auto unsafeRegistry = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(unsafeRegistry.records.front().update_status == UpdateStatus::unavailable,
          "credential-bearing current Registry evidence must fail closed");
}

void test_flatpak_and_pacman_mock_contracts()
{
    const auto flatpak_user = instance_id(identity(
        "flatpak", "user", "/mock/flatpak/user", "org.example.Editor",
        "stable", {}, "x86_64", "stable", "flathub"));
    const auto flatpak_games = instance_id(identity(
        "flatpak", "installation:games", "/mock/flatpak/games", "org.example.Editor",
        "beta", {}, "aarch64", "beta", "private"));
    const auto pacman_system = instance_id(identity(
        "pacman", "system", "/mock/pacman/root", "editor",
        "core", {}, "x86_64", "", "core"));

    check(flatpak_user.value != flatpak_games.value,
          "Flatpak user and named installation are distinct");
    check(flatpak_user.value != pacman_system.value,
          "same logical software from different managers remains a distinct instance");

    SnapshotInputs flatpak_inputs{
        "flatpak", "flatpak-capture-1", 1, SnapshotState::complete,
        {installed("editor", flatpak_user, "flatpak", "1.0.0", TrustSource::official),
         installed("editor", flatpak_games, "flatpak", "1.0.0", TrustSource::community)},
        {candidate("editor", flatpak_user, "flatpak", "1.0.0",
                   TrustSource::official, UpdateRisk::low)},
        {}
    };
    FixtureAdapter flatpak_adapter(flatpak_inputs);
    const auto flatpak_result = reconcile_snapshots(
        flatpak_adapter.discover_instances(flatpak_inputs),
        flatpak_adapter.discover_candidates(flatpak_inputs));
    check(flatpak_result.records.size() == 2, "Flatpak fixture keeps both install instances");
    check(flatpak_result.records[0].update_status == UpdateStatus::candidate,
          "explicit Flatpak candidate is visible even when display versions are equal");
    check(flatpak_result.records[0].version_relation == VersionRelation::equal,
          "version relation is informational and separate from candidate membership");
    check(flatpak_result.records[1].update_status == UpdateStatus::unknown,
          "no candidate is unknown, not an assertion that it is current");

    SnapshotInputs pacman_inputs{
        "pacman", "pacman-capture-1", 1, SnapshotState::complete,
        {installed("editor", pacman_system, "pacman", "1.0.0", TrustSource::official)},
        {candidate("editor", pacman_system, "pacman", "1.2.0",
                   TrustSource::official, UpdateRisk::medium)},
        {}
    };
    pacman_inputs.instances.front().identity = identity(
        "pacman", "system", "/mock/pacman/root", "editor", {}, {}, "x86_64", {}, "local");
    pacman_inputs.candidates.front().source_evidence.source_name = "pacman";
    pacman_inputs.candidates.front().source_evidence.channel = "core";
    pacman_inputs.candidates.front().source_evidence.installation_scope = "system";
    pacman_inputs.candidates.front().source_evidence.installation_root = "/mock/pacman/root";
    pacman_inputs.candidates.front().source_evidence.basis =
        UpdateSourceEvidenceBasis::current_manager_query;
    FixtureAdapter pacman_adapter(pacman_inputs);
    const auto pacman_result = reconcile_snapshots(
        pacman_adapter.discover_instances(pacman_inputs),
        pacman_adapter.discover_candidates(pacman_inputs));
    check(pacman_result.records.size() == 1
          && pacman_result.records[0].version_relation == VersionRelation::less,
          "pacman mock candidate is represented without executing pacman");
}

void test_pacman_no_candidate_is_not_latest_and_never_grants_execution()
{
    const InstanceIdentity sourceIdentity = identity(
        "pacman", "system", "/mock/pacman/root", "editor", {}, {}, "x86_64", {}, "local");
    const InstallInstanceId id = instance_id(sourceIdentity);
    InstalledInstance install = installed("editor", id, "pacman", "1.0.0");
    install.identity = sourceIdentity;
    ScanSnapshot installedSnapshot{"pacman", "pacman-capture-status", 4,
        SnapshotState::complete, {install}, {}, {}};
    ScanSnapshot candidateSnapshot{"pacman", "pacman-capture-status", 4,
        SnapshotState::complete, {}, {}, {}};
    UpdateSourceEvidence evidence;
    evidence.source_name = "pacman";
    evidence.checked_at_utc = "2026-11-03T00:00:00Z";
    evidence.freshness = MetadataFreshness::unknown;
    evidence.metadata_cached = false;
    evidence.installation_scope = "system";
    evidence.installation_root = "/mock/pacman/root";
    evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
    candidateSnapshot.update_checks.push_back({id, UpdateCheckStatus::no_candidate, evidence});

    const CoreSnapshot checked = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(checked.records.size() == 1
              && checked.records.front().update_status == UpdateStatus::no_candidate,
          "a complete pacman empty result remains no_candidate rather than a global latest claim");
    check(checked.records.front().update_source.channel.empty()
              && checked.records.front().installed.historical_source.state
                  == InstallSourceEvidenceState::unknown,
          "an empty result does not invent a repository or historical install source");
    check(checked.records.front().execution_authorization
              == UpdateExecutionAuthorization::not_granted,
          "read-only candidate discovery never grants update execution");

    candidateSnapshot.update_checks.front().status = UpdateCheckStatus::unavailable;
    candidateSnapshot.update_checks.front().reason =
        UpdateCheckReason::foreign_package_outside_sync_databases;
    candidateSnapshot.update_checks.front().detail =
        "该包不在当前同步仓库中；历史来源未知，不能据此认定来自 AUR。";
    const CoreSnapshot foreignPackage = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    const auto rows = to_software_row_dtos(foreignPackage);
    check(foreignPackage.records.front().update_check_reason
                  == UpdateCheckReason::foreign_package_outside_sync_databases
              && foreignPackage.records.front().update_check_detail
                  == "该包不在当前同步仓库中；历史来源未知，不能据此认定来自 AUR。"
              && rows.front().update_check_reason
                  == UpdateCheckReason::foreign_package_outside_sync_databases
              && rows.front().update_check_detail
                  == foreignPackage.records.front().update_check_detail,
          "instance-scoped foreign-package reason survives Core reconciliation and DTO projection");

    candidateSnapshot.update_checks.clear();
    UpdateCandidate candidateValue = candidate("editor", id, "pacman", "1.1.0");
    candidateValue.source_evidence = evidence;
    candidateSnapshot.candidates.push_back(candidateValue);
    const CoreSnapshot missingRepository = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(missingRepository.records.front().update_status == UpdateStatus::unavailable
              && !missingRepository.errors.empty(),
          "a pacman update candidate without an exact current repository is rejected");
}

void test_snapshot_errors_and_consistency()
{
    const auto id = instance_id(identity());
    SnapshotInputs input{
        "flatpak", "capture-a", 7, SnapshotState::complete,
        {installed("editor", id, "flatpak", "1.0.0")},
        {candidate("editor", id, "flatpak", "1.1.0")},
        {}
    };
    FixtureAdapter adapter(input);
    auto installed_snapshot = adapter.discover_instances(input);
    auto candidate_snapshot = adapter.discover_candidates(input);

    candidate_snapshot.capture_id = "capture-b";
    auto inconsistent = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(inconsistent.state == SnapshotState::partial
          && inconsistent.records[0].update_status == UpdateStatus::unknown,
          "mismatched capture IDs cannot create a candidate join");

    candidate_snapshot = adapter.discover_candidates(input);
    candidate_snapshot.generation = 8;
    const auto stale_generation = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(stale_generation.state == SnapshotState::partial
          && stale_generation.records[0].update_status == UpdateStatus::unknown,
          "mismatched source generations cannot create a candidate join");

    candidate_snapshot = adapter.discover_candidates(input);
    candidate_snapshot.state = SnapshotState::partial;
    candidate_snapshot.errors.push_back({"flatpak", SourceOperation::discover_candidates,
                                         SourceErrorCode::unavailable,
                                         "synthetic remote unavailable", true});
    const auto partial = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(partial.state == SnapshotState::partial && partial.errors.size() == 1,
          "partial source failure is retained in the merged snapshot");

    candidate_snapshot = adapter.discover_candidates(input);
    candidate_snapshot.candidates.push_back(candidate_snapshot.candidates.front());
    const auto duplicate = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(duplicate.state == SnapshotState::partial
          && duplicate.errors.back().code == SourceErrorCode::duplicate_identity,
          "duplicate update candidates are reported");

    candidate_snapshot = adapter.discover_candidates(input);
    candidate_snapshot.candidates.front().software_id.value = "different-software";
    const auto wrong_software = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(wrong_software.records[0].update_status == UpdateStatus::unknown
          && wrong_software.errors.back().code == SourceErrorCode::inconsistent_snapshot,
          "matching instance ID cannot override a mismatched SoftwareId");

    candidate_snapshot = adapter.discover_candidates(input);
    candidate_snapshot.candidates.front().version.descriptor.scheme = version_id_001::VersionScheme::opaque;
    const auto opaque = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(opaque.records[0].update_status == UpdateStatus::candidate
          && opaque.records[0].version_relation == VersionRelation::incomparable,
          "opaque versions remain explicit candidates with incomparable relation");
}

void test_flatpak_revision_evidence_is_scoped()
{
    InstanceIdentity sourceIdentity = identity();
    const auto id = instance_id(sourceIdentity);
    InstalledInstance local = installed("editor", id, "flatpak", "1.0");
    local.identity = sourceIdentity;
    local.source_revision = "commit-a";

    ScanSnapshot installedSnapshot{"flatpak-cli", "scoped-capture", 1,
        SnapshotState::complete, {local}, {}, {}};
    ScanSnapshot checkedSnapshot{"flatpak-cli", "scoped-capture", 1,
        SnapshotState::complete, {}, {}, {}};
    auto addCheck = [&](UpdateCheckStatus status, UpdateSourceEvidence evidence) {
        checkedSnapshot.update_checks = {{id, status, std::move(evidence)}};
        return reconcile_snapshots(installedSnapshot, checkedSnapshot);
    };

    const auto observed = addCheck(UpdateCheckStatus::observed_revision_matches,
                                   flatpak_evidence(sourceIdentity, "commit-a"));
    check(observed.records.size() == 1
              && observed.records.front().update_status
                  == UpdateStatus::observed_revision_matches
              && observed.records.front().update_source.freshness == MetadataFreshness::unknown,
          "matching Flatpak commit is scoped as an observation, with freshness independent");

    const auto rejectEvidence = [&](const UpdateSourceEvidence &evidence,
                                    const std::string &label) {
        const auto result = addCheck(UpdateCheckStatus::no_candidate, evidence);
        check(result.state == SnapshotState::partial && result.records.size() == 1
                  && result.records.front().update_status == UpdateStatus::unavailable
                  && !result.errors.empty()
                  && result.errors.back().code == SourceErrorCode::inconsistent_snapshot,
              label.c_str());
    };

    auto wrong = flatpak_evidence(sourceIdentity, "commit-a");
    wrong.source_name = "other-remote";
    rejectEvidence(wrong, "remote evidence from a different origin is rejected");
    wrong = flatpak_evidence(sourceIdentity, "commit-a");
    wrong.remote_ref = "app/org.example.Editor/x86_64/beta";
    wrong.channel = "beta";
    rejectEvidence(wrong, "a different Flatpak branch ref is rejected");
    wrong = flatpak_evidence(sourceIdentity, "commit-a");
    wrong.remote_ref = "app/org.example.Editor/aarch64/stable";
    rejectEvidence(wrong, "a different Flatpak architecture ref is rejected");
    wrong = flatpak_evidence(sourceIdentity, "commit-a");
    wrong.installation_scope = "system";
    rejectEvidence(wrong, "a different Flatpak installation scope is rejected");
    wrong = flatpak_evidence(sourceIdentity, "commit-a");
    wrong.installation_root = "/mock/flatpak/other";
    rejectEvidence(wrong, "a different Flatpak installation root is rejected");
    wrong = flatpak_evidence(sourceIdentity, "commit-a");
    wrong.remote_ref.clear();
    rejectEvidence(wrong, "missing Flatpak ref evidence is rejected");

    auto unprovenLatest = addCheck(UpdateCheckStatus::up_to_date,
                                   flatpak_evidence(sourceIdentity, "commit-a"));
    check(unprovenLatest.records.front().update_status == UpdateStatus::unavailable
              && !unprovenLatest.errors.empty(),
          "unknown-freshness Flatpak evidence cannot claim up-to-date");

    checkedSnapshot.update_checks.clear();
    auto mismatchedCandidate = candidate("editor", id, "flatpak", "1.1");
    mismatchedCandidate.source_evidence = flatpak_evidence(sourceIdentity, "commit-b");
    mismatchedCandidate.source_evidence.installation_root = "/mock/flatpak/other";
    checkedSnapshot.candidates = {mismatchedCandidate};
    const auto candidateResult = reconcile_snapshots(installedSnapshot, checkedSnapshot);
    check(candidateResult.records.front().update_status == UpdateStatus::unavailable
              && !candidateResult.errors.empty(),
          "candidate from a different Flatpak installation root is rejected");

    checkedSnapshot.candidates.front().source_evidence = flatpak_evidence(sourceIdentity, "commit-a");
    const auto sameCommitCandidate = reconcile_snapshots(installedSnapshot, checkedSnapshot);
    check(sameCommitCandidate.records.front().update_status
              == UpdateStatus::observed_revision_matches
              && !sameCommitCandidate.records.front().candidate,
          "a Flatpak candidate with the installed commit is downgraded to an observation");
}

void test_qt_dto_boundary()
{
    const auto id = instance_id(identity());
    SnapshotInputs input{
        "flatpak", "capture-ui", 2, SnapshotState::complete,
        {installed("editor", id, "flatpak", "1.0.0")},
        {candidate("editor", id, "flatpak", "1.1.0",
                   TrustSource::official, UpdateRisk::low)},
        {}
    };
    input.instances.front().historical_source = {
        InstallSourceEvidenceState::manager_metadata_observed,
        "flathub", "", "stable"};
    FixtureAdapter adapter(input);
    const auto snapshot = reconcile_snapshots(adapter.discover_instances(input),
                                              adapter.discover_candidates(input));
    const auto rows = to_software_row_dtos(snapshot);
    check(rows.size() == 1 && rows[0].software_id == "editor",
          "pure DTO projection preserves SoftwareId");
    check(rows[0].candidate_version == "1.1.0"
          && rows[0].update_status == UpdateStatus::candidate,
          "pure DTO exposes candidate status to a future Qt model");
    check(rows[0].candidate_trust == TrustSource::official
          && rows[0].candidate_risk == UpdateRisk::low,
          "pure DTO carries trust and risk dimensions");
    check(rows[0].historical_source.source_name == "flathub"
              && rows[0].historical_source.state
                  == InstallSourceEvidenceState::manager_metadata_observed,
          "pure DTO keeps historical install evidence separate from candidate source evidence");
    check(rows[0].execution_authorization == UpdateExecutionAuthorization::not_granted,
          "pure DTO defaults update execution authorization to not_granted");
}

void test_installed_risk_assessment_reaches_rows_without_candidates()
{
    const InstanceIdentity sourceIdentity = identity(
        "pacman", "system", "/mock/pacman/root", "editor", {}, {}, "x86_64", {}, "local");
    const InstallInstanceId id = instance_id(sourceIdentity);
    InstalledInstance install = installed("editor", id, "pacman", "1.0.0");
    install.identity = sourceIdentity;
    ScanSnapshot installedSnapshot{"pacman", "pacman-capture-risk", 5,
        SnapshotState::complete, {install}, {}, {}};
    ScanSnapshot candidateSnapshot{"pacman", "pacman-capture-risk", 5,
        SnapshotState::complete, {}, {}, {}};
    UpdateSourceEvidence evidence;
    evidence.source_name = "pacman";
    evidence.checked_at_utc = "2026-11-03T00:00:00Z";
    evidence.freshness = MetadataFreshness::unknown;
    evidence.metadata_cached = false;
    evidence.installation_scope = "system";
    evidence.installation_root = "/mock/pacman/root";
    evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
    candidateSnapshot.update_checks.push_back({id, UpdateCheckStatus::no_candidate, evidence});
    candidateSnapshot.installed_risks.push_back({id, UpdateRisk::low, "core"});

    const CoreSnapshot checked = reconcile_snapshots(installedSnapshot, candidateSnapshot);
    check(checked.records.size() == 1
              && checked.records.front().update_status == UpdateStatus::no_candidate
              && checked.records.front().installed.risk == UpdateRisk::low,
          "installed source risk is attached to a checked row without a candidate");
    const auto rows = to_software_row_dtos(checked);
    check(rows.size() == 1 && rows[0].candidate_version.empty()
              && rows[0].candidate_risk == UpdateRisk::low,
          "a row without a candidate reports the installed source risk");
}

void test_ten_thousand_records()
{
    constexpr std::size_t count = 10000;
    ScanSnapshot installed_snapshot{
        "synthetic", "large-capture", 1, SnapshotState::complete, {}, {}, {}};
    ScanSnapshot candidate_snapshot{
        "synthetic", "large-capture", 1, SnapshotState::complete, {}, {}, {}};
    installed_snapshot.instances.reserve(count);
    candidate_snapshot.candidates.reserve(count / 5);

    for (std::size_t i = 0; i < count; ++i) {
        const auto suffix = std::to_string(i);
        const InstallInstanceId id{"instance-" + suffix};
        installed_snapshot.instances.push_back(
            installed("software-" + suffix, id, "mock", "1.0.0"));
        if (i % 5 == 0)
            candidate_snapshot.candidates.push_back(
                candidate("software-" + suffix, id, "mock", "1.1.0"));
    }

    const auto start = std::chrono::steady_clock::now();
    const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    const auto dto_start = std::chrono::steady_clock::now();
    const auto rows = to_software_row_dtos(merged);
    const auto dto_elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - dto_start).count();
    rusage usage{};
    check(getrusage(RUSAGE_SELF, &usage) == 0, "read process peak RSS");
    check(merged.records.size() == count, "10,000 installed records are retained");
    check(rows.size() == count, "10,000 records project into the UI DTO boundary");
    std::size_t matched = 0;
    for (const auto &record : merged.records)
        matched += record.update_status == UpdateStatus::candidate;
    check(matched == count / 5, "10,000-row reconciliation matches explicit candidates");
    check(usage.ru_maxrss < 64 * 1024, "10,000-row peak RSS remains below 64 MiB");
    std::cout << "10k records: reconcile_ms=" << elapsed
              << " dto_projection_ms=" << dto_elapsed
              << " peak_rss_kib=" << usage.ru_maxrss << '\n';
}

void test_invalid_installed_identity()
{
    const auto id = instance_id(identity());
    SnapshotInputs input{
        "flatpak", "capture-invalid-installed", 3, SnapshotState::complete,
        {installed("editor", id, "flatpak", "1.0.0"),
         installed("", id, "flatpak", "1.0.0"),
         installed("editor", InstallInstanceId{""}, "flatpak", "1.0.0")},
        {candidate("editor", id, "flatpak", "1.1.0")},
        {}
    };
    FixtureAdapter adapter(input);
    const auto merged = reconcile_snapshots(adapter.discover_instances(input),
                                            adapter.discover_candidates(input));
    check(merged.state == SnapshotState::partial,
          "invalid installed identity marks the merged result partial");
    check(merged.records.size() == 1,
          "invalid installed rows do not appear as valid records");
    bool has_invalid_identity = false;
    for (const auto &error : merged.errors) {
        if (error.code == SourceErrorCode::invalid_identity)
            has_invalid_identity = true;
    }
    check(has_invalid_identity,
          "invalid installed identity is reported as invalid_identity");
    check(merged.records[0].update_status == UpdateStatus::candidate,
          "valid installed row still reconciles its candidate");
}

void test_unmatched_update_candidate()
{
    const auto id = instance_id(identity());
    const auto missing_id = InstallInstanceId{"instance-that-does-not-exist"};
    SnapshotInputs input{
        "flatpak", "capture-unmatched-candidate", 4, SnapshotState::complete,
        {installed("editor", id, "flatpak", "1.0.0")},
        {candidate("editor", id, "flatpak", "1.1.0"),
         candidate("editor", missing_id, "flatpak", "1.2.0")},
        {}
    };
    FixtureAdapter adapter(input);
    const auto merged = reconcile_snapshots(adapter.discover_instances(input),
                                            adapter.discover_candidates(input));
    check(merged.state == SnapshotState::partial,
          "unmatched update candidate marks the merged result partial");
    check(merged.records.size() == 1,
          "unmatched candidate does not create or remove installed rows");
    check(merged.records[0].installed.version.descriptor.raw == "1.0.0",
          "unmatched candidate leaves installed row unchanged");
    check(merged.records[0].update_status == UpdateStatus::candidate,
          "matched candidate still updates its installed row");
    bool has_unmatched_candidate = false;
    for (const auto &error : merged.errors) {
        if (error.code == SourceErrorCode::unmatched_candidate)
            has_unmatched_candidate = true;
    }
    check(has_unmatched_candidate,
          "unmatched candidate is reported as unmatched_candidate");
}

void test_missing_provenance_prevents_candidate_join()
{
    const auto id = instance_id(identity());

    auto has_inconsistent = [](const CoreSnapshot &snapshot) {
        for (const auto &error : snapshot.errors) {
            if (error.code == SourceErrorCode::inconsistent_snapshot)
                return true;
        }
        return false;
    };

    {
        ScanSnapshot installed_snapshot{"", "capture-p", 1, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"", "capture-p", 1, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1, "empty source IDs retain installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "empty source IDs do not join candidates");
        check(merged.state == SnapshotState::partial,
              "empty source IDs mark the result partial");
        check(has_inconsistent(merged),
              "empty source IDs emit inconsistent_snapshot");
    }

    {
        ScanSnapshot installed_snapshot{"flatpak", "", 1, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "", 1, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1, "empty capture IDs retain installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "empty capture IDs do not join candidates");
        check(merged.state == SnapshotState::partial,
              "empty capture IDs mark the result partial");
        check(has_inconsistent(merged),
              "empty capture IDs emit inconsistent_snapshot");
    }

    {
        ScanSnapshot installed_snapshot{"flatpak", "capture-p", 1, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"", "capture-p", 1, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1,
              "one-sided missing source ID retains installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "one-sided missing source ID does not join candidates");
        check(has_inconsistent(merged),
              "one-sided missing source ID emits inconsistent_snapshot");
    }

    {
        ScanSnapshot installed_snapshot{"", "capture-p", 1, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "capture-p", 1, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1,
              "reverse one-sided missing source ID retains installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "reverse one-sided missing source ID does not join candidates");
        check(has_inconsistent(merged),
              "reverse one-sided missing source ID emits inconsistent_snapshot");
    }

    {
        ScanSnapshot installed_snapshot{"flatpak", "capture-p", 1, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "", 1, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1,
              "one-sided missing capture ID retains installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "one-sided missing capture ID does not join candidates");
        check(has_inconsistent(merged),
              "one-sided missing capture ID emits inconsistent_snapshot");
    }

    {
        ScanSnapshot installed_snapshot{"flatpak", "capture-zero", 0, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "capture-zero", 0, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1,
              "generation zero keeps installed records");
        check(merged.records[0].update_status == UpdateStatus::candidate,
              "generation zero with complete provenance joins candidates");
        check(!has_inconsistent(merged),
              "generation zero with complete provenance is not inconsistent");
    }

    {
        ScanSnapshot installed_snapshot{"flatpak", "capture-valid", 3, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "capture-valid", 3, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1,
              "valid provenance keeps installed records");
        check(merged.records[0].update_status == UpdateStatus::candidate,
              "valid provenance joins candidate");
        check(merged.records[0].version_relation == VersionRelation::less,
              "valid provenance preserves version relation");
    }
}

void test_existing_mismatched_capture_and_generation()
{
    const auto id = instance_id(identity());

    auto has_inconsistent = [](const CoreSnapshot &snapshot) {
        for (const auto &error : snapshot.errors) {
            if (error.code == SourceErrorCode::inconsistent_snapshot)
                return true;
        }
        return false;
    };

    {
        ScanSnapshot installed_snapshot{"flatpak", "capture-a", 7, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "capture-b", 7, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1, "mismatched capture keeps installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "mismatched capture does not join candidate");
        check(has_inconsistent(merged), "mismatched capture emits inconsistent_snapshot");
    }

    {
        ScanSnapshot installed_snapshot{"flatpak", "capture-a", 7, SnapshotState::complete,
                                       {installed("editor", id, "flatpak", "1.0.0")}, {}, {}};
        ScanSnapshot candidate_snapshot{"flatpak", "capture-a", 8, SnapshotState::complete,
                                       {}, {candidate("editor", id, "flatpak", "1.1.0")}, {}};
        const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
        check(merged.records.size() == 1, "mismatched generation keeps installed records");
        check(merged.records[0].update_status == UpdateStatus::unknown,
              "mismatched generation does not join candidate");
        check(has_inconsistent(merged), "mismatched generation emits inconsistent_snapshot");
    }
}

void test_cancelled_check_stays_unknown_without_request_attempt()
{
    const auto id = instance_id(identity());
    ScanSnapshot installed_snapshot{"npm-global", "capture-cancelled", 3,
        SnapshotState::complete, {installed("editor", id, "npm", "1.0.0")}, {}, {}};
    ScanSnapshot candidate_snapshot{"npm-global", "capture-cancelled", 3,
        SnapshotState::partial, {}, {}, {}};
    UpdateCheckResult cancelled{id, UpdateCheckStatus::cancelled, {}};
    cancelled.detail = "检查已取消，未发起后续 Registry 请求";
    cancelled.request_attempted = false;
    candidate_snapshot.update_checks.push_back(cancelled);

    const auto merged = reconcile_snapshots(installed_snapshot, candidate_snapshot);
    check(merged.state == SnapshotState::partial,
          "a cancelled candidate scan remains partial");
    check(merged.records.size() == 1
              && merged.records.front().update_status == UpdateStatus::unknown,
          "a cancelled check never becomes no_candidate, up_to_date, or unavailable");
    check(merged.records.front().update_check_reason == UpdateCheckReason::cancelled,
          "Core retains cancellation as a distinct check reason");
    check(merged.records.front().update_check_detail == cancelled.detail,
          "the UI data model retains the cancellation explanation");
    const auto rows = to_software_row_dtos(merged);
    check(rows.size() == 1 && rows.front().update_check_reason == UpdateCheckReason::cancelled
              && rows.front().update_check_detail == cancelled.detail,
          "the Qt row projection preserves cancellation reason and detail");
}

void test_cli_path_evidence_resolution()
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "CLI path fixture directory created");
    const QString first = temporary.filePath(QStringLiteral("first"));
    const QString second = temporary.filePath(QStringLiteral("second"));
    const QString firstTarget = temporary.filePath(QStringLiteral("npm/tool"));
    const QString secondTarget = temporary.filePath(QStringLiteral("uv/tool"));
    check(QDir().mkpath(first) && QDir().mkpath(second)
              && QDir().mkpath(QFileInfo(firstTarget).absolutePath())
              && QDir().mkpath(QFileInfo(secondTarget).absolutePath()),
          "CLI PATH directories and manager targets created");

    const auto writeExecutable = [](const QString &path, bool executable) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        if (file.write("fixture") != 7)
            return false;
        file.close();
        QFileDevice::Permissions permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
        if (executable)
            permissions |= QFileDevice::ExeOwner;
        return file.setPermissions(permissions);
    };
    check(writeExecutable(firstTarget, true) && writeExecutable(secondTarget, true),
          "temporary CLI targets written with controlled executable permissions");
    check(QFile::link(firstTarget, QDir(first).filePath(QStringLiteral("shared-tool")))
              && QFile::link(secondTarget, QDir(second).filePath(QStringLiteral("shared-tool"))),
          "PATH symlinks created for different manager instances");

    std::vector<CliExecutableOwner> owners{
        {"npm-instance", "npm", temporary.filePath(QStringLiteral("npm/node_modules")).toStdString(),
         {{"shared-tool", firstTarget.toStdString(), "package.json bin"}}},
        {"uv-instance", "uv", temporary.filePath(QStringLiteral("uv/tool")).toStdString(),
         {{"shared-tool", secondTarget.toStdString(), "uv tool list --show-paths"}}}
    };
    const QString orderedPath = first + QLatin1Char(':') + second;
    const CliPathResolution firstResolution = resolve_cli_path(
        QStringLiteral("shared-tool"), orderedPath, temporary.path(), owners);
    check(firstResolution.state == CliPathState::hit
              && firstResolution.first_hit.path == QDir(first).filePath(QStringLiteral("shared-tool"))
              && firstResolution.first_hit.path_index == 0
              && firstResolution.first_hit.symlink,
          "first executable PATH hit preserves order and symlink evidence");
    check(firstResolution.first_hit.owner_instance_ids == QStringList{QStringLiteral("npm-instance")}
              && firstResolution.conflict && firstResolution.hits.size() == 2,
          "same-name cross-manager PATH candidates remain distinct and conflict is visible");

    const CliPathResolution reversed = resolve_cli_path(
        QStringLiteral("shared-tool"), second + QLatin1Char(':') + first,
        temporary.path(), owners);
    check(reversed.state == CliPathState::hit
              && reversed.first_hit.owner_instance_ids == QStringList{QStringLiteral("uv-instance")}
              && reversed.first_hit.path_index == 0,
          "changing PATH order changes the first instance without changing either identity");

    const QString nonExecutablePath = QDir(first).filePath(QStringLiteral("uv-helper"));
    const QString executablePath = QDir(second).filePath(QStringLiteral("uv-helper"));
    check(writeExecutable(nonExecutablePath, false) && writeExecutable(executablePath, true),
          "non-executable and executable same-name entries created");
    owners.push_back({"uv-helper-instance", "uv", temporary.path().toStdString(),
                      {{"uv-helper", executablePath.toStdString(), "uv entrypoint"}}});
    const CliPathResolution executableAfterNonExecutable = resolve_cli_path(
        QStringLiteral("uv-helper"), orderedPath, temporary.path(), owners);
    check(executableAfterNonExecutable.state == CliPathState::hit
              && executableAfterNonExecutable.first_hit.path == executablePath
              && executableAfterNonExecutable.first_hit.path_index == 1,
          "non-executable earlier file is skipped when resolving PATH");

    const QString inaccessibleDirectory = temporary.filePath(QStringLiteral("inaccessible-first"));
    check(QDir().mkpath(inaccessibleDirectory), "inaccessible PATH directory created");
    const QFileDevice::Permissions originalDirectoryPermissions =
        QFileInfo(inaccessibleDirectory).permissions();
    const bool inaccessibleFixtureReady = QFile::setPermissions(
        inaccessibleDirectory, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const CliPathResolution inaccessibleBeforeHit = inaccessibleFixtureReady
        ? resolve_cli_path(QStringLiteral("shared-tool"),
                           inaccessibleDirectory + QLatin1Char(':') + second,
                           temporary.path(), owners)
        : CliPathResolution{};
    const bool inaccessibleFixtureRestored = QFile::setPermissions(
        inaccessibleDirectory, originalDirectoryPermissions);
    check(inaccessibleFixtureReady && inaccessibleFixtureRestored
              && inaccessibleBeforeHit.state == CliPathState::uncertain
              && !inaccessibleBeforeHit.search_complete
              && inaccessibleBeforeHit.first_hit.path == QDir(second).filePath(QStringLiteral("shared-tool"))
              && inaccessibleBeforeHit.reason.contains(QStringLiteral("前序 PATH")),
          "a non-searchable earlier PATH directory keeps a later hit from being claimed as the effective command");

    const CliPathResolution unknownOwner = resolve_cli_path(
        QStringLiteral("shared-tool"), first, temporary.path(), {});
    check(unknownOwner.state == CliPathState::hit
              && unknownOwner.first_hit.owner_instance_ids.isEmpty()
              && unknownOwner.reason.contains(QStringLiteral("无法按管理器")),
          "known PATH hit with no exact instance evidence remains owner-unknown");
    check(resolve_cli_path(QStringLiteral("shared-tool"), {}, temporary.path(), owners).state
              == CliPathState::context_missing,
          "missing PATH context is not guessed");
    check(resolve_cli_path(QStringLiteral("missing-tool"), orderedPath, temporary.path(), owners).state
              == CliPathState::not_found,
          "complete PATH with no executable hit is distinguished from unknown");
    check(resolve_cli_path(QStringLiteral("shared-tool"), firstTarget, temporary.path(), owners).state
              == CliPathState::uncertain,
          "non-directory PATH component makes the first-hit result uncertain");

    const QString brokenDirectory = temporary.filePath(QStringLiteral("broken-first"));
    const QString validDirectory = temporary.filePath(QStringLiteral("valid-second"));
    check(QDir().mkpath(brokenDirectory) && QDir().mkpath(validDirectory),
          "broken-link PATH fixture directories created");
    const QString brokenPath = QDir(brokenDirectory).filePath(QStringLiteral("broken-tool"));
    const QString validTarget = temporary.filePath(QStringLiteral("valid-tool"));
    const QString validPath = QDir(validDirectory).filePath(QStringLiteral("broken-tool"));
    check(writeExecutable(validTarget, true) && QFile::link(temporary.filePath(QStringLiteral("missing-target")), brokenPath)
              && QFile::link(validTarget, validPath),
          "broken and later valid command links created");
    const CliPathResolution brokenLinkResolution = resolve_cli_path(
        QStringLiteral("broken-tool"), brokenDirectory + QLatin1Char(':') + validDirectory,
        temporary.path(), {});
    check(brokenLinkResolution.state == CliPathState::uncertain
              && brokenLinkResolution.first_hit.path == validPath
              && brokenLinkResolution.reason.contains(QStringLiteral("失效")),
          "a dangling symlink before a later executable keeps the effective first hit uncertain");
}

void test_node_executable_manifest_evidence()
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "Node package fixture directory created");
    const QString packageRoot = temporary.filePath(QStringLiteral("@vendor/agent-tool"));
    check(QDir().mkpath(packageRoot), "scoped Node package directory created");
    QFile manifest(QDir(packageRoot).filePath(QStringLiteral("package.json")));
    check(manifest.open(QIODevice::WriteOnly | QIODevice::Truncate),
          "Node package manifest opened");
    const QByteArray json = R"({"name":"@vendor/agent-tool","bin":{"agent":"bin/agent.js","helper":"lib/helper.js"}})";
    check(manifest.write(json) == json.size(), "Node package manifest written");
    manifest.close();
    const NodeExecutableMetadata metadata = read_node_executable_metadata(
        temporary.path(), QStringLiteral("@vendor/agent-tool"));
    check(metadata.state == ExecutableMetadataState::observed
              && metadata.commands.size() == 2,
          "Node command names come from exact package.json bin metadata");
    check(metadata.commands[0].path.find("agent-tool/bin/agent.js") != std::string::npos
              && metadata.commands[0].source == "package.json bin",
          "Node command target remains attached to the manager package manifest");

    QFile malicious(QDir(packageRoot).filePath(QStringLiteral("package.json")));
    check(malicious.open(QIODevice::WriteOnly | QIODevice::Truncate),
          "malicious Node package manifest reopened");
    const QByteArray escaping = R"({"bin":{"escape":"../../outside"}})";
    check(malicious.write(escaping) == escaping.size(), "escaping Node bin path written");
    malicious.close();
    const NodeExecutableMetadata rejected = read_node_executable_metadata(
        temporary.path(), QStringLiteral("@vendor/agent-tool"));
    check(rejected.state == ExecutableMetadataState::unavailable
              && rejected.commands.empty(),
          "Node package bin paths cannot escape their exact install package directory");
    check(read_node_executable_metadata(temporary.path(), QStringLiteral("../outside")).state
              == ExecutableMetadataState::unavailable,
          "unsafe manager package identities cannot construct metadata paths");
}

} // namespace

int main()
{
    test_instance_identity_dimensions();
    test_source_registry_binds_exact_manager_and_instance_source();
    test_npm_source_evidence_must_match_installed_registry();
    test_npm_current_configuration_is_distinct_from_install_history();
    test_flatpak_and_pacman_mock_contracts();
    test_pacman_no_candidate_is_not_latest_and_never_grants_execution();
    test_snapshot_errors_and_consistency();
    test_flatpak_revision_evidence_is_scoped();
    test_qt_dto_boundary();
    test_installed_risk_assessment_reaches_rows_without_candidates();
    test_ten_thousand_records();
    test_invalid_installed_identity();
    test_unmatched_update_candidate();
    test_missing_provenance_prevents_candidate_join();
    test_existing_mismatched_capture_and_generation();
    test_cancelled_check_stays_unknown_without_request_attempt();
    test_cli_path_evidence_resolution();
    test_node_executable_manifest_evidence();
    std::cout << "OK " << checks << " checks\n";
    return 0;
}
