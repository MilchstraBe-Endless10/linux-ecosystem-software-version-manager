#pragma once

#include "core_model.hpp"
#include "pacman_inventory_adapter.hpp"

namespace ecosystem::inventory::pacman {

// Pure bridge from a locally captured PacmanScanResult to the Core ScanSnapshot
// contract. It performs no pacman database access, process execution, network
// query, package command, version comparison, or update-candidate inference.
ecosystem::core::ScanSnapshot to_scan_snapshot(
    const PacmanScanResult &scan_result,
    const ecosystem::core::SnapshotInputs &snapshot_inputs);

} // namespace ecosystem::inventory::pacman