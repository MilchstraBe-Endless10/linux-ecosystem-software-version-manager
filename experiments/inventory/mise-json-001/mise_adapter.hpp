#pragma once

#include "core_model.hpp"

#include <string>

namespace ecosystem::inventory::mise_json {

class MiseJsonAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit MiseJsonAdapter(std::string json_text,
                            std::string outdated_json_text = {});

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

private:
    std::string json_text_;
    std::string outdated_json_text_;
};

} // namespace ecosystem::inventory::mise_json