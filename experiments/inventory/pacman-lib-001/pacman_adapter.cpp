#include "pacman_adapter.hpp"

#include "core_model.hpp"
#include "version_id.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>

namespace ecosystem::inventory::pacman_lib {
namespace {

bool empty_after_trim(const std::string &value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return true;
    const auto last = value.find_last_not_of(" \t\r\n");
    return first > last;
}

} // namespace

PacmanMappingResult map_pacman_package(const PacmanPackageRecord &record)
{
    PacmanMappingResult result;
    const std::string source_id = "pacman-lib";

    if (empty_after_trim(record.name) || empty_after_trim(record.version) ||
        empty_after_trim(record.architecture)) {
        ecosystem::core::SourceError err;
        err.source_id = source_id;
        err.operation = ecosystem::core::SourceOperation::parse;
        err.code = ecosystem::core::SourceErrorCode::invalid_identity;
        err.message = "pacman package has invalid metadata (requires name, version, architecture)";
        err.retryable = false;
        result.error = err;
        return result;
    }

    ecosystem::core::InstanceIdentity identity;
    identity.manager = "pacman";
    identity.scope = "system";
    identity.install_root = "/";
    identity.package_id = record.name;
    identity.channel = "";
    identity.qualifier = "";
    identity.architecture = record.architecture;
    identity.branch = "";
    identity.origin = "local";

    const auto id_result = ecosystem::core::make_install_instance_id(identity);
    if (!id_result.id) {
        ecosystem::core::SourceError err;
        err.source_id = source_id;
        err.operation = ecosystem::core::SourceOperation::parse;
        err.code = ecosystem::core::SourceErrorCode::invalid_identity;
        err.message = "pacman package produced invalid installation identity";
        err.retryable = false;
        result.error = err;
        return result;
    }

    ecosystem::core::InstalledInstance instance;
    instance.software_id.value = record.name;
    instance.instance_id = *id_result.id;
    instance.version.descriptor.manager = "pacman";
    instance.version.descriptor.raw = record.version;
    instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
    instance.trust_source = ecosystem::core::TrustSource::local;
    instance.risk = ecosystem::core::UpdateRisk::unknown;

    result.instance = std::move(instance);
    return result;
}

PacmanLibAdapter::PacmanLibAdapter(std::string root, std::string dbpath)
    : root_(std::move(root)), dbpath_(std::move(dbpath))
{
    alpm_errno_t err = ALPM_ERR_OK;
    handle_ = alpm_initialize(root_.c_str(), dbpath_.c_str(), &err);
    if (!handle_) {
        init_failed_ = true;
        init_error_ = alpm_strerror(err);
    }
}

PacmanLibAdapter::~PacmanLibAdapter()
{
    if (handle_) {
        alpm_release(handle_);
        handle_ = nullptr;
    }
}

std::string PacmanLibAdapter::source_id() const
{
    return "pacman-lib";
}

ecosystem::core::ScanSnapshot PacmanLibAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;

    if (init_failed_ || !handle_) {
        result.state = ecosystem::core::SnapshotState::partial;
        ecosystem::core::SourceError err;
        err.source_id = source_id();
        err.operation = ecosystem::core::SourceOperation::discover_instances;
        err.code = ecosystem::core::SourceErrorCode::unavailable;
        err.message = init_failed_ ? ("libalpm init failed: " + init_error_) : "libalpm handle unavailable";
        err.retryable = false;
        result.errors.push_back(std::move(err));
        return result;
    }

    alpm_db_t *localdb = alpm_get_localdb(handle_);
    if (!localdb) {
        result.state = ecosystem::core::SnapshotState::partial;
        ecosystem::core::SourceError err;
        err.source_id = source_id();
        err.operation = ecosystem::core::SourceOperation::discover_instances;
        err.code = ecosystem::core::SourceErrorCode::unavailable;
        err.message = "libalpm local database unavailable";
        err.retryable = false;
        result.errors.push_back(std::move(err));
        return result;
    }

    for (alpm_list_t *node = alpm_db_get_pkgcache(localdb); node; node = node->next) {
        alpm_pkg_t *pkg = static_cast<alpm_pkg_t *>(node->data);
        if (!pkg)
            continue;

        PacmanPackageRecord rec;
        const char *n = alpm_pkg_get_name(pkg);
        const char *v = alpm_pkg_get_version(pkg);
        const char *a = alpm_pkg_get_arch(pkg);
        rec.name = n ? n : "";
        rec.version = v ? v : "";
        rec.architecture = a ? a : "";

        const auto mapped = map_pacman_package(rec);
        if (mapped.error) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(*mapped.error);
            continue;
        }
        if (mapped.instance) {
            result.instances.push_back(*mapped.instance);
        }
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

ecosystem::core::ScanSnapshot PacmanLibAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    return result;
}

} // namespace ecosystem::inventory::pacman_lib