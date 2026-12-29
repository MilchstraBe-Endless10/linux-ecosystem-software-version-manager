#pragma once

#include "core_model.hpp"

#include <string>

namespace ecosystem::inventory::npm_global {

class NpmGlobalAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit NpmGlobalAdapter(std::string json_text);
    NpmGlobalAdapter(std::string json_text, std::string global_prefix);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

private:
    std::string json_text_;
    std::string global_prefix_;
};

} // namespace ecosystem::inventory::npm_global