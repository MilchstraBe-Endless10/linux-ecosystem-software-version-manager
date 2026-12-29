#pragma once

#include "core_model.hpp"

#include <string>
#include <vector>

namespace ecosystem::inventory::pacman {

struct PacmanPackageRecord {
    std::string name;
    std::string version; // opaque local descriptor; never compared here
    std::string description;
    std::string architecture;
    std::string instance_id;
    std::string database_path;
    std::vector<std::string> desktop_files; // paths relative to the install root
    ecosystem::core::InstanceIdentity identity;
    // Local database record for this package version, never a fresh file check.
    std::vector<std::string> installation_validation;
};

struct PacmanScanResult {
    std::vector<PacmanPackageRecord> packages;
    std::vector<std::string> errors;
    bool available = false;
};

// Read only access to the local libalpm database. No sync database is registered.
class PacmanInventoryAdapter {
public:
    explicit PacmanInventoryAdapter(std::string root = "/",
                                    std::string dbpath = "/var/lib/pacman");

    PacmanScanResult scan() const;

private:
    std::string root_;
    std::string dbpath_;
};

} // namespace ecosystem::inventory::pacman
