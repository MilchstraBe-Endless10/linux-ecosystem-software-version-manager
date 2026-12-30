# CORE-001 — mock-only installation model

This C++17 experiment composes with `experiments/version-id-001/` and defines a pure-data core contract for installed software instances, explicit update candidates, source trust/risk, scan snapshots, and source errors. It performs no filesystem discovery, process execution, network access, package-manager calls, or updates.

## Identity contract

`SoftwareId` identifies the catalog concept supplied by the caller. It does not claim that equal package names from different managers are the same software. `InstallInstanceId` composes the existing VERSION-ID-001 identity key with architecture, branch, origin, and caller qualifier. The install root remains opaque input; this module does not resolve or normalize filesystem paths.

Different manager, scope, install root, package ID, channel, qualifier, architecture, branch, or origin values produce distinct instance IDs. VERSION-ID-001 continues to handle required fields, ASCII trimming, and unambiguous field encoding.

## Snapshot and candidate rules

- `SourceAdapter` exposes `discover_instances(snapshot_inputs)` and `discover_candidates(snapshot_inputs)` as pure adapter operations. A real adapter must separately receive reviewed authority to access its source; this interface itself executes nothing.
- The two snapshots must share a source ID and capture ID before reconciliation. A mismatch preserves installed rows but reports a partial snapshot and does not join candidates.
- An installed instance is marked `candidate` only when a candidate with the same instance and software IDs is explicitly present. Absence remains `unknown`.
- Version precedence is separate display information from candidate membership. SemVer comparisons delegate to VERSION-ID-001; opaque or unsupported schemes remain incomparable.
- Partial source errors survive reconciliation and mark the merged result partial.

## Mock fixtures

The tests include Flatpak-shaped identities (installation scope, app ID, origin, branch, architecture) and a pacman-shaped system package identity (system scope, root, repository/channel, package ID, architecture). Both are synthetic values; they make no source calls.

## UI boundary

`to_software_row_dtos()` projects pure C++ records to standard-library DTOs. A later `QAbstractItemModel` can map those fields to `QVariant` roles. QML must consume that model and must not call shells or package managers directly. This experiment intentionally has no Qt dependency.

## Build and test

From the registered project root:

```sh
cmake -S experiments/core-model-001 -B experiments/core-model-001/cmake-build-core-model-001 -DCMAKE_BUILD_TYPE=Release
cmake --build experiments/core-model-001/cmake-build-core-model-001 --parallel
ctest --test-dir experiments/core-model-001/cmake-build-core-model-001 --output-on-failure
```

The 10,000-row check reports reconciliation time and peak RSS and requires the test process to stay below 64 MiB. The measurement is a local microbenchmark, not a production performance guarantee.

Latest local result (2026-10-28): Release build succeeded; CTest passed 2/2 targets (`core_model_tests` and the existing VERSION-ID-001 tests). The Core test executable reported 51 checks; 10,000-row reconciliation took 2 ms, DTO projection rounded below 1 ms, and peak RSS was 10,868 KiB on this host.

## Qt model bridge (experimental)

This experiment now also contains a minimal Qt 6 `QAbstractListModel` adapter for the existing `SoftwareRowDto` projection. The adapter is an experimental bridge only: it maps stable Core DTO fields to Qt model roles and does not change the domain model, VERSION-ID-001, source adapters, or any QML/GUI code. It performs no filesystem, package-manager, network, or update operation.

Exposed roles:

- `softwareId`
- `instanceId`
- `installedVersion`
- `candidateVersion`
- `updateStatus`
- `versionRelation`
- `candidateTrust`
- `candidateRisk`

`instanceId` is preserved from `SoftwareRowDto`. Rows without an explicit update candidate keep an empty `candidateVersion`; `unknown` is not displayed as a latest candidate version.

Build and test the Qt bridge from the registered project root:

```sh
cmake -S experiments/core-model-001 -B experiments/core-model-001/cmake-build-qt-model-bridge -DCMAKE_BUILD_TYPE=Release
cmake --build experiments/core-model-001/cmake-build-qt-model-bridge --parallel 2
ctest --test-dir experiments/core-model-001/cmake-build-qt-model-bridge --output-on-failure
```

The Qt bridge tests cover an empty model, role mapping, invalid index/role handling, replace/reset behavior, unknown candidate display, and 10,000 records with first and last identity checks. Qt Core is the only added dependency; no test framework is introduced.

## Status

Supervised, isolated experiment for Issue #9. The Flatpak PR #6 API remains separate and must be independently reviewed and integrated against this contract. The Qt model bridge is experimental and is not a production integration. No production architecture or live adapter has been frozen.

