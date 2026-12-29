# Core software model

Production C++17 model for software identity, installed instances, explicit update candidates, reconciliation, and the Qt list-model projection.

The version parser treats versions as opaque unless a source declares a supported scheme. Instance identity includes manager, scope, install root, package ID, architecture, branch, and origin where supplied. A missing candidate remains `unknown`; no version-string ordering is inferred.

Update-source evidence retains freshness, check time, and any source-specific ref/install identity. Reconciliation validates populated identity evidence against the installed instance. Immutable-revision sources may report `observed_revision_matches` when the observed revision equals the installed revision; that state does not imply the source is fresh or globally latest.

Update checks accept a shared cancellation token. Adapters test it before starting each later query; an operation already in progress may finish. Cancelled instances are reported as `cancelled` with `request_attempted=false` and reconcile to `unknown`, never to `no_candidate` or `up_to_date`. The separate check reason is `cancelled`, so Qt can show the cancellation state and detail while preserving the unknown update status.

Configure and verify this module through the project CMake entry point. Its fixture tests do not inspect host package state or perform updates.
