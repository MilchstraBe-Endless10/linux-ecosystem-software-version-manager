#include "pacman_inventory_adapter.hpp"

#include "core_model.hpp"

#include <alpm.h>

#include <filesystem>
#include <memory>
#include <string>
#include <utility>

namespace ecosystem::inventory::pacman {
namespace {

struct AlpmHandleDeleter {
    void operator()(alpm_handle_t *handle) const
    {
        if (handle)
            alpm_release(handle);
    }
};

std::string from_alpm(const char *value)
{
    return value ? std::string(value) : std::string();
}

void add_error(PacmanScanResult &result, const std::string &message)
{
    result.errors.push_back(message.empty() ? "libalpm returned an unspecified error" : message);
}

} // namespace

PacmanInventoryAdapter::PacmanInventoryAdapter(std::string root, std::string dbpath)
    : root_(std::move(root)), dbpath_(std::move(dbpath))
{
}

PacmanScanResult PacmanInventoryAdapter::scan() const
{
    PacmanScanResult result;
    alpm_errno_t error = ALPM_ERR_OK;
    std::unique_ptr<alpm_handle_t, AlpmHandleDeleter> handle(
        alpm_initialize(root_.c_str(), dbpath_.c_str(), &error));
    if (!handle) {
        add_error(result, std::string("libalpm initialization failed: ") + alpm_strerror(error));
        return result;
    }

    alpm_db_t *localDatabase = alpm_get_localdb(handle.get());
    if (!localDatabase) {
        add_error(result, "libalpm local database is unavailable");
        return result;
    }
    result.available = true;

    for (alpm_list_t *node = alpm_db_get_pkgcache(localDatabase); node; node = node->next) {
        auto *package = static_cast<alpm_pkg_t *>(node->data);
        if (!package) {
            add_error(result, "libalpm returned an empty package entry");
            continue;
        }

        PacmanPackageRecord record;
        record.name = from_alpm(alpm_pkg_get_name(package));
        record.version = from_alpm(alpm_pkg_get_version(package));
        record.description = from_alpm(alpm_pkg_get_desc(package));
        record.architecture = from_alpm(alpm_pkg_get_arch(package));
        if (record.name.empty() || record.version.empty() || record.architecture.empty()) {
            add_error(result, "pacman package has incomplete name/version/architecture metadata");
            continue;
        }

        ecosystem::core::InstanceIdentity identity;
        identity.manager = "pacman";
        identity.scope = "system";
        identity.install_root = root_;
        identity.package_id = record.name;
        identity.architecture = record.architecture;
        identity.origin = "local";
        const auto stableId = ecosystem::core::make_install_instance_id(identity);
        if (!stableId.id) {
            add_error(result, "could not construct a stable pacman installation identity: " + stableId.error);
            continue;
        }
        record.instance_id = stableId.id->value;
        record.identity = identity;
        const int checks = alpm_pkg_get_validation(package);
        if (checks == ALPM_PKG_VALIDATION_NONE) {
            record.installation_validation.emplace_back("none");
        } else if (checks > 0 && !(checks & ALPM_PKG_VALIDATION_NONE)) {
            if (checks & ALPM_PKG_VALIDATION_SIGNATURE)
                record.installation_validation.emplace_back("PGP");
            if (checks & ALPM_PKG_VALIDATION_SHA256SUM)
                record.installation_validation.emplace_back("SHA-256");
            if (checks & ALPM_PKG_VALIDATION_MD5SUM)
                record.installation_validation.emplace_back("MD5");
        }
        record.database_path = (std::filesystem::path(dbpath_) / "local"
                                / (record.name + "-" + record.version)).string();

        if (const alpm_filelist_t *files = alpm_pkg_get_files(package)) {
            for (std::size_t index = 0; index < files->count; ++index) {
                const char *name = files->files[index].name;
                if (!name)
                    continue;
                const std::string path(name);
                constexpr const char *applications = "usr/share/applications/";
                if (path.compare(0, std::char_traits<char>::length(applications), applications) == 0
                    && path.size() >= 8 && path.compare(path.size() - 8, 8, ".desktop") == 0)
                    record.desktop_files.push_back(path);
            }
        }
        result.packages.push_back(std::move(record));
    }
    return result;
}

} // namespace ecosystem::inventory::pacman
