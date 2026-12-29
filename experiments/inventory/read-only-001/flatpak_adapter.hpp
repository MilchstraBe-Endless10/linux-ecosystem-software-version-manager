#pragma once

#include "core_model.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::flatpak_readonly {

struct FlatpakInstalledRef {
    std::string app_id;
    std::string scope;          // "user" or "system"
    std::string install_root;
    std::string architecture;
    std::string branch;
    std::string origin;         // remote origin name; required
    std::string version;        // descriptive version string
};

struct FlatpakIconAssociation {
    std::string app_id;         // exact key, no fuzzy matching
    std::string icon_name;
};

struct FlatpakFixture {
    std::vector<FlatpakInstalledRef> installed_refs;
    std::vector<FlatpakIconAssociation> icons;
};

class FlatpakMockAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit FlatpakMockAdapter(FlatpakFixture fixture);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    // Exact-key icon lookup. Returns nullopt when app_id is not an exact key.
    std::optional<std::string> icon_for(const std::string &app_id) const;

private:
    FlatpakFixture fixture_;
};

} // namespace ecosystem::inventory::flatpak_readonly