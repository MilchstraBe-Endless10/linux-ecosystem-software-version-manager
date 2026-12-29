#pragma once

#include "core_model.hpp"

#include <alpm.h>

#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::pacman_lib {

struct PacmanPackageRecord {
    std::string name;
    std::string version;
    std::string architecture;
};

struct PacmanMappingResult {
    std::optional<ecosystem::core::InstalledInstance> instance;
    std::optional<ecosystem::core::SourceError> error;
};

// Pure mapping seam: testable without libalpm or host database.
PacmanMappingResult map_pacman_package(const PacmanPackageRecord &record);

class PacmanLibAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit PacmanLibAdapter(std::string root, std::string dbpath);
    ~PacmanLibAdapter() override;

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

private:
    std::string root_;
    std::string dbpath_;
    alpm_handle_t *handle_ = nullptr;
    bool init_failed_ = false;
    std::string init_error_;
};

} // namespace ecosystem::inventory::pacman_lib