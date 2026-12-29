#include "core_model.hpp"

#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace ecosystem::core {
namespace {

void append_component(std::string &encoded, std::string_view value)
{
    encoded += std::to_string(value.size());
    encoded += ':';
    encoded.append(value.data(), value.size());
    encoded += '|';
}

std::string extended_qualifier(const InstanceIdentity &identity)
{
    std::string encoded = "core-instance-v1|";
    append_component(encoded, identity.qualifier);
    append_component(encoded, identity.architecture);
    append_component(encoded, identity.branch);
    append_component(encoded, identity.origin);
    return encoded;
}

VersionRelation to_relation(version_id_001::Comparison comparison)
{
    switch (comparison) {
    case version_id_001::Comparison::less: return VersionRelation::less;
    case version_id_001::Comparison::equal: return VersionRelation::equal;
    case version_id_001::Comparison::greater: return VersionRelation::greater;
    case version_id_001::Comparison::incomparable: return VersionRelation::incomparable;
    }
    return VersionRelation::unknown;
}

void add_error(CoreSnapshot &snapshot, const ScanSnapshot &source,
               SourceOperation operation, SourceErrorCode code,
               std::string message)
{
    snapshot.state = SnapshotState::partial;
    snapshot.errors.push_back({source.source_id, operation, code,
                               std::move(message), false});
}

bool safe_npm_registry_uri(const std::string &uri, std::string &host)
{
    const std::size_t schemeEnd = uri.find("://");
    if (schemeEnd == std::string::npos
        || (uri.compare(0, schemeEnd, "https") != 0
            && uri.compare(0, schemeEnd, "http") != 0)
        || uri.find_first_of("?#") != std::string::npos
        || uri.find_first_of(" \t\r\n") != std::string::npos)
        return false;

    const std::size_t authorityStart = schemeEnd + 3;
    const std::size_t authorityEnd = uri.find('/', authorityStart);
    const std::string authority = uri.substr(
        authorityStart, authorityEnd == std::string::npos
            ? std::string::npos : authorityEnd - authorityStart);
    if (authority.empty() || authority.find('@') != std::string::npos)
        return false;
    if (authority.front() == '[') {
        const std::size_t closingBracket = authority.find(']');
        if (closingBracket == std::string::npos)
            return false;
        host = authority.substr(1, closingBracket - 1);
    } else {
        const std::size_t port = authority.find(':');
        host = authority.substr(0, port);
    }
    return !host.empty();
}

bool npm_configuration_key_matches(const InstanceIdentity &identity,
                                   const std::string &key)
{
    if (identity.package_id.empty())
        return false;
    if (identity.package_id.front() != '@')
        return key == "registry";
    const std::size_t slash = identity.package_id.find('/');
    if (slash <= 1 || slash + 1 >= identity.package_id.size()
        || identity.package_id.find('/', slash + 1) != std::string::npos)
        return false;
    return key == "registry"
        || key == identity.package_id.substr(0, slash) + ":registry";
}

std::string evidence_mismatch(const InstalledInstance &instance,
                              const UpdateSourceEvidence &evidence,
                              bool candidateSourceRequired = false)
{
    const auto &identity = instance.identity;
    if (!evidence.installation_scope.empty()
        && evidence.installation_scope != identity.scope)
        return "source evidence installation scope does not match";
    if (!evidence.installation_root.empty()
        && evidence.installation_root != identity.install_root)
        return "source evidence installation root does not match";

    if (identity.manager == "flatpak") {
        if (evidence.installation_scope.empty() || evidence.installation_root.empty()
            || evidence.remote_ref.empty() || evidence.source_name.empty()
            || evidence.channel.empty())
            return "Flatpak source evidence is missing its remote ref or installation identity";
        const std::string expectedRef = "app/" + identity.package_id + "/"
            + identity.architecture + "/" + identity.branch;
        if (evidence.installation_scope != identity.scope
            || evidence.installation_root != identity.install_root
            || evidence.remote_ref != expectedRef
            || evidence.source_name != identity.origin
            || evidence.channel != identity.branch)
            return "Flatpak source evidence does not match the installed remote ref and installation";
    }
    if (identity.manager == "npm") {
        if (evidence.checked_at_utc.empty())
            return "npm source evidence is missing its query time";
        std::string registryHost;
        if (!safe_npm_registry_uri(evidence.source_uri, registryHost)
            || evidence.source_name != registryHost)
            return "npm source evidence has an unsafe Registry URI or mismatched host label";

        if (evidence.basis == UpdateSourceEvidenceBasis::current_manager_configuration) {
            const std::string expectedChannel = identity.channel.empty()
                ? "latest" : identity.channel;
            if (!npm_configuration_key_matches(identity, evidence.configuration_key)
                || evidence.channel != expectedChannel)
                return "npm current-configuration evidence is incomplete or does not match the package scope";
        } else if (evidence.basis == UpdateSourceEvidenceBasis::install_metadata) {
            const SourceBindingResult binding = resolve_update_source(identity);
            if (binding.state != SourceBindingState::bound || !binding.binding)
                return "npm installed instance has no exact registry/channel binding";
            if (evidence.source_uri != binding.binding->source_uri
                || evidence.channel != binding.binding->channel
                || !evidence.configuration_key.empty())
                return "npm source evidence does not match the installed registry and channel";
        } else {
            return "npm source evidence has no supported provenance basis";
        }
    }
    if (identity.manager == "pacman") {
        const bool exactAurQuery = evidence.source_name == "aur"
            && evidence.channel == "aur"
            && evidence.basis == UpdateSourceEvidenceBasis::current_manager_query
            && !evidence.checked_at_utc.empty()
            && !identity.package_id.empty()
            && identity.package_id.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789@._+-")
                == std::string::npos
            && evidence.source_uri == "https://aur.archlinux.org/packages/" + identity.package_id;
        if ((!exactAurQuery && evidence.source_name != "pacman")
            || (candidateSourceRequired && evidence.channel.empty())
            || evidence.installation_scope != identity.scope
            || evidence.installation_root != identity.install_root)
            return "pacman source evidence does not match the installed repository query and instance";
    }
    return {};
}

} // namespace

std::string_view source_adapter_id(std::string_view manager) noexcept
{
    if (manager == "pacman") return "pacman";
    if (manager == "rpm") return "rpm-query";
    if (manager == "dpkg") return "dpkg-query";
    if (manager == "flatpak") return "flatpak-cli";
    if (manager == "npm") return "npm-global";
    if (manager == "pnpm") return "pnpm-global";
    if (manager == "bun") return "bun-global";
    if (manager == "pipx") return "pipx";
    if (manager == "mise") return "mise";
    if (manager == "uv") return "uv-cli";
    return {};
}

SourceBindingResult resolve_update_source(const InstanceIdentity &identity)
{
    const std::string_view adapterId = source_adapter_id(identity.manager);
    if (adapterId.empty())
        return {SourceBindingState::unsupported_manager, std::nullopt,
                "no registered source adapter for this manager"};

    if (identity.package_id.empty() || identity.install_root.empty())
        return {SourceBindingState::invalid_identity, std::nullopt,
                "installed identity is missing its package ID or root"};

    if (identity.manager == "npm") {
        const std::string &origin = identity.origin;
        const std::size_t schemeEnd = origin.find("://");
        if (schemeEnd == std::string::npos
            || (origin.compare(0, schemeEnd, "https") != 0
                && origin.compare(0, schemeEnd, "http") != 0))
            return {SourceBindingState::query_required, std::nullopt,
                    "npm installation does not contain a recognized HTTP registry origin"};
        const std::size_t authorityStart = schemeEnd + 3;
        const std::size_t authorityEnd = origin.find_first_of("/?#", authorityStart);
        const std::string authority = origin.substr(
            authorityStart, authorityEnd == std::string::npos
                ? std::string::npos : authorityEnd - authorityStart);
        if (authority.empty() || authority.find('@') != std::string::npos
            || origin.find_first_of("?#") != std::string::npos
            || origin.find_first_of(" \t\r\n") != std::string::npos)
            return {SourceBindingState::invalid_identity, std::nullopt,
                    "npm registry origin is malformed or contains credentials"};
        UpdateSourceBinding binding{
            identity.manager,
            std::string(adapterId),
            authority,
            origin,
            identity.channel.empty() ? std::string("latest") : identity.channel
        };
        return {SourceBindingState::bound, std::move(binding), {}};
    }

    if (identity.manager == "flatpak") {
        if (identity.origin.empty() || identity.origin == "local"
            || identity.scope.empty() || identity.package_id.empty()
            || identity.architecture.empty() || identity.branch.empty())
            return {SourceBindingState::query_required, std::nullopt,
                    "Flatpak update source requires an exact remote, scope, architecture, and branch"};
        UpdateSourceBinding binding{
            identity.manager, std::string(adapterId), identity.origin, {}, identity.branch
        };
        return {SourceBindingState::bound, std::move(binding), {}};
    }

    if (identity.manager == "pacman") {
        if (identity.origin != "local")
            return {SourceBindingState::query_required, std::nullopt,
                    "pacman repository attribution must come from a per-instance query result"};
        return {SourceBindingState::query_required, std::nullopt,
                "pacman local database does not identify the configured repository or AUR source"};
    }

    return {SourceBindingState::query_required, std::nullopt,
            "this adapter has no verified per-instance update source binding yet"};
}

IdentityResult make_install_instance_id(const InstanceIdentity &identity)
{
    version_id_001::InstallationInstanceDescriptor descriptor;
    descriptor.manager = identity.manager;
    descriptor.scope = identity.scope;
    descriptor.installRoot = identity.install_root;
    descriptor.channel = identity.channel;
    descriptor.packageId = identity.package_id;
    descriptor.instanceQualifier = extended_qualifier(identity);

    const auto result = version_id_001::makeInstallationInstanceKey(descriptor);
    if (!result.key)
        return {std::nullopt, "invalid installation identity"};
    return {InstallInstanceId{*result.key}, {}};
}

CoreSnapshot reconcile_snapshots(const ScanSnapshot &installed,
                                 const ScanSnapshot &candidates)
{
    CoreSnapshot result;
    result.state = installed.state == SnapshotState::complete
                       && candidates.state == SnapshotState::complete
        ? SnapshotState::complete : SnapshotState::partial;
    result.errors.insert(result.errors.end(), installed.errors.begin(), installed.errors.end());
    result.errors.insert(result.errors.end(), candidates.errors.begin(), candidates.errors.end());
    result.records.reserve(installed.instances.size());

    std::unordered_map<std::string, std::size_t> record_by_id;
    record_by_id.reserve(installed.instances.size());
    for (const auto &instance : installed.instances) {
        if (instance.software_id.value.empty() || instance.instance_id.value.empty()) {
            add_error(result, installed, SourceOperation::reconcile,
                      SourceErrorCode::invalid_identity,
                      "installed record has an empty software or instance ID");
            continue;
        }
        const auto [it, inserted] = record_by_id.emplace(instance.instance_id.value,
                                                         result.records.size());
        if (!inserted) {
            add_error(result, installed, SourceOperation::reconcile,
                      SourceErrorCode::duplicate_identity,
                      "duplicate installed instance ID");
            continue;
        }
        result.records.push_back({instance, std::nullopt,
                                  UpdateStatus::unknown,
                                  VersionRelation::unknown});
    }

    const bool same_capture = !installed.source_id.empty()
                           && !candidates.source_id.empty()
                           && !installed.capture_id.empty()
                           && !candidates.capture_id.empty()
                           && installed.source_id == candidates.source_id
                           && installed.capture_id == candidates.capture_id
                           && installed.generation == candidates.generation;
    if (!same_capture) {
        add_error(result, candidates, SourceOperation::reconcile,
                  SourceErrorCode::inconsistent_snapshot,
                  "installed and candidate snapshots do not share a source, capture ID, and generation");
        return result;
    }

    for (const auto &authorization : candidates.query_authorizations) {
        const auto found = record_by_id.find(authorization.instance_id.value);
        if (found == record_by_id.end()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::unmatched_candidate,
                      "query authorization has no matching installed instance");
            continue;
        }
        auto &record = result.records[found->second];
        if (record.query_authorization) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::duplicate_identity,
                      "duplicate query authorization result");
            continue;
        }
        record.query_authorization = authorization;
    }

    std::unordered_set<std::string> seen_checks;
    seen_checks.reserve(candidates.update_checks.size());
    for (const auto &check : candidates.update_checks) {
        if (check.instance_id.value.empty()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::invalid_identity,
                      "update check has an empty instance ID");
            continue;
        }
        if (!seen_checks.insert(check.instance_id.value).second) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::duplicate_identity,
                      "duplicate update check result");
            continue;
        }
        const auto found = record_by_id.find(check.instance_id.value);
        if (found == record_by_id.end()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::unmatched_candidate,
                      "update check has no matching installed instance");
            continue;
        }
        auto &record = result.records[found->second];
        record.update_check_result = check;
        record.update_check_reason = check.status == UpdateCheckStatus::cancelled
            ? UpdateCheckReason::cancelled : check.reason;
        record.update_check_detail = check.detail;
        const std::string mismatch = (check.status == UpdateCheckStatus::unavailable
                                      || check.status == UpdateCheckStatus::cancelled)
            ? std::string{} : evidence_mismatch(record.installed, check.source_evidence);
        if (!mismatch.empty()) {
            record.update_status = UpdateStatus::unavailable;
            record.update_source = check.source_evidence;
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::inconsistent_snapshot, mismatch);
            continue;
        }
        switch (check.status) {
        case UpdateCheckStatus::no_candidate:
            record.update_status = UpdateStatus::no_candidate;
            break;
        case UpdateCheckStatus::observed_revision_matches:
            if (record.installed.source_revision.empty()
                || check.source_evidence.metadata_revision.empty()
                || check.source_evidence.checked_at_utc.empty()
                || check.source_evidence.metadata_revision
                    != record.installed.source_revision) {
                record.update_status = UpdateStatus::unavailable;
                add_error(result, candidates, SourceOperation::reconcile,
                          SourceErrorCode::inconsistent_snapshot,
                          "observed revision match lacks an exact installed/source revision and check time");
                break;
            }
            record.update_status = UpdateStatus::observed_revision_matches;
            break;
        case UpdateCheckStatus::up_to_date:
            if (record.installed.identity.manager == "flatpak"
                && check.source_evidence.freshness != MetadataFreshness::fresh) {
                record.update_status = UpdateStatus::unavailable;
                add_error(result, candidates, SourceOperation::reconcile,
                          SourceErrorCode::inconsistent_snapshot,
                          "Flatpak up-to-date evidence is not known fresh");
                break;
            }
            record.update_status = UpdateStatus::up_to_date;
            break;
        case UpdateCheckStatus::unavailable:
            record.update_status = UpdateStatus::unavailable;
            break;
        case UpdateCheckStatus::cancelled:
            record.update_status = UpdateStatus::unknown;
            break;
        }
        record.update_source = check.source_evidence;
    }

    for (const auto &assessment : candidates.installed_risks) {
        if (assessment.instance_id.value.empty()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::invalid_identity,
                      "installed risk assessment has an empty instance ID");
            continue;
        }
        const auto found = record_by_id.find(assessment.instance_id.value);
        if (found == record_by_id.end()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::unmatched_candidate,
                      "installed risk assessment has no matching installed instance");
            continue;
        }
        auto &record = result.records[found->second];
        if (record.installed.risk == UpdateRisk::unknown)
            record.installed.risk = assessment.risk;
    }

    std::unordered_set<std::string> seen_candidates;
    seen_candidates.reserve(candidates.candidates.size());
    for (const auto &candidate : candidates.candidates) {
        if (candidate.software_id.value.empty() || candidate.instance_id.value.empty()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::invalid_identity,
                      "candidate has an empty software or instance ID");
            continue;
        }
        if (!seen_candidates.insert(candidate.instance_id.value).second) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::duplicate_identity,
                      "duplicate update candidate ID");
            continue;
        }
        const auto found = record_by_id.find(candidate.instance_id.value);
        if (found == record_by_id.end()) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::unmatched_candidate,
                      "candidate has no matching installed instance");
            continue;
        }
        auto &record = result.records[found->second];
        if (record.installed.software_id.value != candidate.software_id.value) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::inconsistent_snapshot,
                      "candidate software ID does not match its installed instance");
            continue;
        }
        const std::string mismatch = evidence_mismatch(record.installed,
                                                       candidate.source_evidence, true);
        if (!mismatch.empty()) {
            record.update_status = UpdateStatus::unavailable;
            record.update_source = candidate.source_evidence;
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::inconsistent_snapshot, mismatch);
            continue;
        }
        if (record.update_status != UpdateStatus::unknown) {
            add_error(result, candidates, SourceOperation::reconcile,
                      SourceErrorCode::inconsistent_snapshot,
                      "candidate conflicts with an explicit update check result");
            continue;
        }
        if (record.installed.identity.manager == "flatpak") {
            if (record.installed.source_revision.empty()
                || candidate.source_evidence.metadata_revision.empty()
                || candidate.source_evidence.checked_at_utc.empty()) {
                record.update_status = UpdateStatus::unavailable;
                record.update_source = candidate.source_evidence;
                add_error(result, candidates, SourceOperation::reconcile,
                          SourceErrorCode::inconsistent_snapshot,
                          "Flatpak candidate lacks installed/source commit or check-time evidence");
                continue;
            }
            if (record.installed.source_revision
                == candidate.source_evidence.metadata_revision) {
                record.update_status = UpdateStatus::observed_revision_matches;
                record.update_source = candidate.source_evidence;
                continue;
            }
        }
        record.candidate = candidate;
        record.update_status = UpdateStatus::candidate;
        record.update_source = candidate.source_evidence;
        record.version_relation = to_relation(version_id_001::compareVersions(
            record.installed.version.descriptor, candidate.version.descriptor));
    }

    if (!result.errors.empty())
        result.state = SnapshotState::partial;
    return result;
}

std::vector<SoftwareRowDto> to_software_row_dtos(const CoreSnapshot &snapshot)
{
    std::vector<SoftwareRowDto> result;
    result.reserve(snapshot.records.size());
    for (const auto &record : snapshot.records) {
        SoftwareRowDto row;
        row.software_id = record.installed.software_id.value;
        row.instance_id = record.installed.instance_id.value;
        row.installed_version = record.installed.version.descriptor.raw;
        row.update_status = record.update_status;
        row.version_relation = record.version_relation;
        row.installed_source_revision = record.installed.source_revision;
        row.installed_source_uri = record.installed.source_uri;
        row.historical_source = record.installed.historical_source;
        row.execution_authorization = record.execution_authorization;
        row.update_check_reason = record.update_check_reason;
        row.update_check_detail = record.update_check_detail;
        if (record.candidate) {
            row.candidate_version = record.candidate->version.descriptor.raw;
            row.candidate_trust = record.candidate->trust_source;
            row.candidate_risk = record.candidate->risk;
        } else {
            row.candidate_risk = record.installed.risk;
        }
        row.update_source = record.update_source;
        row.icon_name = record.installed.icon_name;
        result.push_back(std::move(row));
    }
    return result;
}

} // namespace ecosystem::core
