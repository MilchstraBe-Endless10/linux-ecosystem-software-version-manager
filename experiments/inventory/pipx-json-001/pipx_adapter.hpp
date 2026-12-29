#pragma once

#include "core_model.hpp"

#include <string>

namespace ecosystem::inventory::pipx {

class PipxAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit PipxAdapter(std::string json_text);
    PipxAdapter(std::string json_text, std::string pipx_home);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

private:
    std::string json_text_;
    std::string pipx_home_;
};

} // namespace ecosystem::inventory::pipx