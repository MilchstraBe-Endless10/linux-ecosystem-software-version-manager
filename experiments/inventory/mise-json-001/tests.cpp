#include "mise_adapter.hpp"

#include "core_model.hpp"

#include <cassert>
#include <iostream>
#include <string>

using namespace ecosystem::inventory::mise_json;
using namespace ecosystem::core;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        std::exit(1);
    }
}

static void test_installed_mapping()
{
    const std::string json = R"({
        "node": [
            {
                "version": "24.21.0",
                "requested_version": "24",
                "install_path": "/home/me/.local/share/mise/installs/node/24.21.0",
                "installed": true,
                "active": true,
                "source": { "type": "mise.toml", "path": "/home/me/src/app/mise.toml" }
            }
        ]
    })";

    MiseJsonAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "c1";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::complete, "installed record should produce complete snapshot");
    check(snap.errors.empty(), "installed record should not produce errors");
    check(snap.instances.size() == 1, "one installed record should produce one instance");
    check(snap.instances[0].software_id.value == "node", "tool name should be preserved");
    check(snap.instances[0].version.descriptor.raw == "24.21.0", "version should remain opaque");
    check(snap.instances[0].version.descriptor.manager == "mise", "manager should be mise");
    check(snap.instances[0].trust_source == TrustSource::local, "provenance should be local");

    const auto candidate_snap = adapter.discover_candidates(inputs);
    check(candidate_snap.candidates.empty(),
          "active+installed fixture must not produce candidates");
    std::cout << "PASS test_installed_mapping\n";
}

static void test_distinct_install_paths()
{
    const std::string json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/a/node/24.21.0",
                "installed": true
            },
            {
                "version": "24.21.0",
                "install_path": "/tmp/b/node/24.21.0",
                "installed": true
            }
        ]
    })";

    MiseJsonAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "c2";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 2, "distinct install paths should produce two instances");
    check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value,
          "distinct install paths must not alias");
    std::cout << "PASS test_distinct_install_paths\n";
}

static void test_installed_false_ignored()
{
    const std::string json = R"({
        "python": [
            {
                "version": "3.12.0",
                "install_path": "/tmp/python/3.12.0",
                "installed": false,
                "requested_version": "3.12"
            }
        ]
    })";

    MiseJsonAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "c3";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.empty(), "non-installed request must not become an instance");
    check(snap.errors.empty(), "ignored non-installed request should not be an error");
    check(snap.state == SnapshotState::complete, "ignored request should leave snapshot complete");
    std::cout << "PASS test_installed_false_ignored\n";
}

static void test_missing_or_malformed_data()
{
    const std::string json = R"({
        "tool": [
            {
                "version": "1.0.0",
                "installed": true
            }
        ]
    })";

    MiseJsonAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "c4";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.empty(), "missing install_path should not produce an instance");
    check(!snap.errors.empty(), "missing install_path should produce an error");
    check(snap.state == SnapshotState::partial, "missing data should make snapshot partial");
    std::cout << "PASS test_missing_or_malformed_data\n";
}

static void test_empty_candidate_discovery()
{
    MiseJsonAdapter adapter("{}");
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "c5";
    inputs.generation = 1;
    const auto snap = adapter.discover_candidates(inputs);

    check(snap.source_id == "mise-json", "candidate snapshot source id should match adapter");
    check(snap.state == SnapshotState::complete, "candidate discovery should be complete");
    check(snap.candidates.empty(), "candidate discovery should return no candidates");
    check(snap.instances.empty(), "candidate discovery should not return instances");
    check(snap.errors.empty(), "candidate discovery should not report errors");
    std::cout << "PASS test_empty_candidate_discovery\n";
}

static void test_invalid_json()
{
    MiseJsonAdapter adapter("{ this is not valid json");
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "c6";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::partial, "invalid JSON should make snapshot partial");
    check(!snap.errors.empty(), "invalid JSON should produce an error");
    check(snap.errors.front().code == SourceErrorCode::malformed_data,
          "invalid JSON should be typed as malformed_data");
    check(snap.instances.empty(), "invalid JSON should not produce instances");
    std::cout << "PASS test_invalid_json\n";
}

static void test_duplicate_installed_records_reconcile()
{
    const std::string json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            },
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            }
        ]
    })";

    MiseJsonAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "dup";
    inputs.generation = 1;
    const auto installed = adapter.discover_instances(inputs);
    const auto candidates = adapter.discover_candidates(inputs);

    check(installed.instances.size() == 2,
          "two identical installed records should produce two instances");
    check(installed.instances[0].instance_id.value ==
              installed.instances[1].instance_id.value,
          "two identical installed records should share an instance_id");

    const auto core = reconcile_snapshots(installed, candidates);

    check(core.state == SnapshotState::partial,
          "duplicate installed instance should make Core result partial");
    check(core.records.size() == 1,
          "duplicate installed instance should leave only one CoreRecord");

    bool has_duplicate = false;
    for (const auto &error : core.errors) {
        if (error.code == SourceErrorCode::duplicate_identity) {
            has_duplicate = true;
            break;
        }
    }
    check(has_duplicate, "Core result should contain duplicate_identity");
    std::cout << "PASS test_duplicate_installed_records_reconcile\n";
}

static void test_stable_identity_across_config()
{
    const std::string json_a = R"({
        "node": [
            {
                "version": "24.21.0",
                "requested_version": "24",
                "install_path": "/tmp/node/24.21.0",
                "installed": true,
                "active": true,
                "source": { "type": "mise.toml", "path": "/a/mise.toml" },
                "sources": [ { "type": "env", "path": "/env" } ]
            }
        ]
    })";
    const std::string json_b = R"({
        "node": [
            {
                "version": "24.21.0",
                "requested_version": "latest",
                "install_path": "/tmp/node/24.21.0",
                "installed": true,
                "active": false,
                "source": [ { "type": "global", "path": "/b/mise.toml" } ]
            }
        ]
    })";

    MiseJsonAdapter adapter_a(json_a);
    MiseJsonAdapter adapter_b(json_b);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "stable";
    inputs.generation = 1;
    const auto snap_a = adapter_a.discover_instances(inputs);
    const auto snap_b = adapter_b.discover_instances(inputs);

    check(snap_a.instances.size() == 1, "stable identity fixture A should produce one instance");
    check(snap_b.instances.size() == 1, "stable identity fixture B should produce one instance");
    check(snap_a.instances[0].instance_id.value == snap_b.instances[0].instance_id.value,
          "same tool/version/install_path must share instance_id despite config differences");
    check(snap_a.instances[0].version.descriptor.raw == "24.21.0",
          "version should remain opaque");
    std::cout << "PASS test_stable_identity_across_config\n";
}

static void test_candidate_unique_mapping()
{
    const std::string ls_json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            }
        ]
    })";
    const std::string outdated_json = R"({
        "node": {
            "name": "node",
            "requested": "24",
            "current": "24.21.0",
            "bump": null,
            "latest": "24.22.0",
            "source": { "type": "mise.toml", "path": "/tmp/mise.toml" }
        }
    })";

    MiseJsonAdapter adapter(ls_json, outdated_json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "cand-unique";
    inputs.generation = 1;
    const auto installed = adapter.discover_instances(inputs);
    const auto candidates = adapter.discover_candidates(inputs);

    check(candidates.errors.empty(), "unique mapping should not report errors");
    check(candidates.state == SnapshotState::complete, "unique mapping should be complete");
    check(candidates.candidates.size() == 1, "unique mapping should emit one candidate");
    check(candidates.candidates[0].software_id.value == "node", "candidate tool should match");
    check(candidates.candidates[0].instance_id.value == installed.instances[0].instance_id.value,
          "candidate should reuse installed instance id");
    check(candidates.candidates[0].version.descriptor.raw == "24.22.0",
          "latest should be preserved as opaque raw value");
    std::cout << "PASS test_candidate_unique_mapping\n";
}

static void test_candidate_no_match()
{
    const std::string ls_json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            }
        ]
    })";
    const std::string outdated_json = R"({
        "node": {
            "current": "24.20.0",
            "latest": "24.22.0"
        }
    })";

    MiseJsonAdapter adapter(ls_json, outdated_json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "cand-nomatch";
    inputs.generation = 1;
    const auto candidates = adapter.discover_candidates(inputs);

    check(candidates.candidates.empty(), "unmatched current should emit no candidate");
    check(!candidates.errors.empty(), "unmatched current should report an error");
    check(candidates.state == SnapshotState::partial, "unmatched current should be partial");
    std::cout << "PASS test_candidate_no_match\n";
}

static void test_candidate_rejects_malformed_installed_input()
{
    const std::string ls_json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            },
            {
                "version": "24.21.0",
                "installed": true
            }
        ]
    })";
    const std::string outdated_json = R"({
        "node": {
            "current": "24.21.0",
            "latest": "24.22.0"
        }
    })";

    MiseJsonAdapter adapter(ls_json, outdated_json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "cand-malformed-installed";
    inputs.generation = 1;
    const auto candidates = adapter.discover_candidates(inputs);

    check(candidates.candidates.empty(),
          "malformed installed input must not produce a guessed candidate");
    check(!candidates.errors.empty(),
          "malformed installed input should preserve its typed error");
    check(candidates.state == SnapshotState::partial,
          "malformed installed input should make candidate snapshot partial");
    std::cout << "PASS test_candidate_rejects_malformed_installed_input\n";
}

static void test_candidate_ambiguous_duplicate_installs()
{
    const std::string ls_json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/a/node/24.21.0",
                "installed": true
            },
            {
                "version": "24.21.0",
                "install_path": "/tmp/b/node/24.21.0",
                "installed": true
            }
        ]
    })";
    const std::string outdated_json = R"({
        "node": {
            "current": "24.21.0",
            "latest": "24.22.0"
        }
    })";

    MiseJsonAdapter adapter(ls_json, outdated_json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "cand-ambiguous";
    inputs.generation = 1;
    const auto candidates = adapter.discover_candidates(inputs);

    check(candidates.candidates.empty(), "ambiguous mapping should emit no candidate");
    check(!candidates.errors.empty(), "ambiguous mapping should report an error");
    check(candidates.state == SnapshotState::partial, "ambiguous mapping should be partial");
    std::cout << "PASS test_candidate_ambiguous_duplicate_installs\n";
}

static void test_candidate_malformed_latest()
{
    const std::string ls_json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            }
        ]
    })";
    const std::string outdated_json = R"({
        "node": {
            "current": "24.21.0"
        }
    })";

    MiseJsonAdapter adapter(ls_json, outdated_json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "cand-malformed";
    inputs.generation = 1;
    const auto candidates = adapter.discover_candidates(inputs);

    check(candidates.candidates.empty(), "missing latest should emit no candidate");
    check(!candidates.errors.empty(), "missing latest should report an error");
    check(candidates.state == SnapshotState::partial, "missing latest should be partial");
    std::cout << "PASS test_candidate_malformed_latest\n";
}

static void test_candidate_omitted_outdated_retains_behavior()
{
    const std::string ls_json = R"({
        "node": [
            {
                "version": "24.21.0",
                "install_path": "/tmp/node/24.21.0",
                "installed": true
            }
        ]
    })";

    MiseJsonAdapter adapter(ls_json);
    SnapshotInputs inputs;
    inputs.source_id = "mise-json";
    inputs.capture_id = "cand-omitted";
    inputs.generation = 1;
    const auto candidates = adapter.discover_candidates(inputs);

    check(candidates.candidates.empty(), "omitted outdated should keep no-candidate behavior");
    check(candidates.errors.empty(), "omitted outdated should not report errors");
    check(candidates.state == SnapshotState::complete, "omitted outdated should stay complete");
    std::cout << "PASS test_candidate_omitted_outdated_retains_behavior\n";
}

int main()
{
    test_installed_mapping();
    test_distinct_install_paths();
    test_installed_false_ignored();
    test_missing_or_malformed_data();
    test_empty_candidate_discovery();
    test_invalid_json();
    test_duplicate_installed_records_reconcile();
    test_stable_identity_across_config();
    test_candidate_unique_mapping();
    test_candidate_no_match();
    test_candidate_rejects_malformed_installed_input();
    test_candidate_ambiguous_duplicate_installs();
    test_candidate_malformed_latest();
    test_candidate_omitted_outdated_retains_behavior();
    std::cout << "ALL TESTS PASSED\n";
    return 0;
}
