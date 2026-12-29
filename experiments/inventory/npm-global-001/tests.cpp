#include "npm_adapter.hpp"

#include "core_model.hpp"

#include <cassert>
#include <iostream>
#include <string>

using namespace ecosystem::inventory::npm_global;
using namespace ecosystem::core;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        std::exit(1);
    }
}

static void test_scoped_and_valid_record()
{
    const std::string json = R"({
        "dependencies": {
            "@scope/pkg": {
                "version": "1.2.3",
                "resolved": "https://registry.npmjs.org/@scope/pkg/-/pkg-1.2.3.tgz",
                "extraneous": false,
                "overridden": false
            }
        }
    })";

    NpmGlobalAdapter adapter(json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "c1";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::complete, "valid record should produce complete snapshot");
    check(snap.errors.empty(), "valid record should not produce errors");
    check(snap.instances.size() == 1, "one dependency should produce one instance");
    check(snap.instances[0].software_id.value == "@scope/pkg", "scoped package name should be preserved");
    check(snap.instances[0].version.descriptor.raw == "1.2.3", "version should remain opaque");
    check(snap.instances[0].version.descriptor.manager == "npm", "manager should be npm");
    check(snap.instances[0].version.descriptor.scheme == version_id_001::VersionScheme::opaque,
          "npm version should be opaque");
    std::cout << "PASS test_scoped_and_valid_record\n";
}

static void test_missing_prefix_no_instances()
{
    const std::string json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    NpmGlobalAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "no-prefix";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.empty(), "missing prefix/path should not generate instances");
    check(!snap.errors.empty(), "missing prefix/path should produce an error");
    check(snap.errors.front().code == SourceErrorCode::invalid_identity,
          "missing prefix/path should be invalid_identity");
    check(snap.state == SnapshotState::partial, "missing prefix/path should be partial");
    std::cout << "PASS test_missing_prefix_no_instances\n";
}

static void test_empty_result()
{
    NpmGlobalAdapter adapter(R"({"dependencies": {}})", "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "empty";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::complete, "empty dependencies should be complete");
    check(snap.errors.empty(), "empty dependencies should not error");
    check(snap.instances.empty(), "empty dependencies should produce no instances");

    const auto candidates = adapter.discover_candidates(inputs);
    check(candidates.candidates.empty(), "candidate discovery should be empty");
    check(candidates.state == SnapshotState::complete, "candidate discovery should be complete");
    std::cout << "PASS test_empty_result\n";
}

static void test_malformed_json()
{
    NpmGlobalAdapter adapter("{ this is not json", "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "bad";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::partial, "malformed JSON should be partial");
    check(!snap.errors.empty(), "malformed JSON should produce an error");
    check(snap.errors.front().code == SourceErrorCode::malformed_data,
          "malformed JSON should be malformed_data");
    check(snap.instances.empty(), "malformed JSON should produce no instances");
    std::cout << "PASS test_malformed_json\n";
}

static void test_dependency_record_type_error()
{
    NpmGlobalAdapter adapter(R"({"dependencies": {"bad-record": "not an object"}})", "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "record-type";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::partial, "dependency record type error should be partial");
    check(!snap.errors.empty(), "dependency record type error should produce an error");
    check(snap.errors.front().code == SourceErrorCode::malformed_data,
          "dependency record type error should be malformed_data");
    check(snap.instances.empty(), "dependency record type error should produce no instances");
    std::cout << "PASS test_dependency_record_type_error\n";
}

static void test_wrong_dependencies_type()
{
    NpmGlobalAdapter adapter(R"({"dependencies": "wrong"})", "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "deps-type";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::partial, "wrong dependencies type should be partial");
    check(!snap.errors.empty(), "wrong dependencies type should error");
    check(snap.errors.front().code == SourceErrorCode::malformed_data,
          "wrong dependencies type should be malformed_data");
    std::cout << "PASS test_wrong_dependencies_type\n";
}

static void test_missing_fields()
{
    const std::string json = R"({
        "dependencies": {
            "noversion": { "resolved": "https://example.test/noversion.tgz" }
        }
    })";
    NpmGlobalAdapter adapter(json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "missing";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.empty(), "missing version should not produce an instance");
    check(!snap.errors.empty(), "missing version should produce an error");
    check(snap.errors.front().code == SourceErrorCode::invalid_identity,
          "missing version should be invalid_identity");
    check(snap.state == SnapshotState::partial, "missing version should be partial");
    std::cout << "PASS test_missing_fields\n";
}

static void test_top_level_not_object()
{
    NpmGlobalAdapter adapter(R"([1,2,3])", "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "array";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::partial, "top-level array should be partial");
    check(snap.errors.front().code == SourceErrorCode::malformed_data,
          "top-level array should be malformed_data");
    check(snap.instances.empty(), "top-level array should produce no instances");
    std::cout << "PASS test_top_level_not_object\n";
}

static void test_distinct_prefixes()
{
    const std::string json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    NpmGlobalAdapter a(json, "/usr/lib/node_modules");
    NpmGlobalAdapter b(json, "/home/me/.npm-global/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "prefix";
    inputs.generation = 1;
    const auto snap_a = a.discover_instances(inputs);
    const auto snap_b = b.discover_instances(inputs);

    check(snap_a.instances.size() == 1, "prefix A should produce one instance");
    check(snap_b.instances.size() == 1, "prefix B should produce one instance");
    check(snap_a.instances[0].instance_id.value != snap_b.instances[0].instance_id.value,
          "different global prefixes must not alias");
    std::cout << "PASS test_distinct_prefixes\n";
}

static void test_metadata_does_not_change_identity()
{
    const std::string json_a = R"({"dependencies": {"express": {"version": "4.18.2", "resolved": "https://a.test/express.tgz", "extraneous": true, "overridden": true}}})";
    const std::string json_b = R"({"dependencies": {"express": {"version": "4.19.0", "resolved": "https://b.test/express.tgz", "extraneous": false}}})";

    NpmGlobalAdapter adapter_a(json_a, "/usr/lib/node_modules");
    NpmGlobalAdapter adapter_b(json_b, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "meta";
    inputs.generation = 1;
    const auto snap_a = adapter_a.discover_instances(inputs);
    const auto snap_b = adapter_b.discover_instances(inputs);

    check(snap_a.instances.size() == 1, "metadata fixture A should produce one instance");
    check(snap_b.instances.size() == 1, "metadata fixture B should produce one instance");
    check(snap_a.instances[0].instance_id.value == snap_b.instances[0].instance_id.value,
          "metadata and version differences must not split instance identity");
    check(snap_a.instances[0].version.descriptor.raw == "4.18.2", "version should remain opaque in A");
    check(snap_b.instances[0].version.descriptor.raw == "4.19.0", "version should remain opaque in B");
    std::cout << "PASS test_metadata_does_not_change_identity\n";
}

static void test_config_selector_stability()
{
    // npm JSON has no config selectors; ensure an unrelated metadata key cannot alter identity.
    const std::string json_a = R"({"dependencies": {"typescript": {"version": "5.4.5", "peerDependencies": {"node": ">=14"}}}})";
    const std::string json_b = R"({"dependencies": {"typescript": {"version": "5.4.5", "engines": {"node": ">=14"}}}})";

    NpmGlobalAdapter adapter_a(json_a, "/usr/lib/node_modules");
    NpmGlobalAdapter adapter_b(json_b, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "config";
    inputs.generation = 1;
    const auto snap_a = adapter_a.discover_instances(inputs);
    const auto snap_b = adapter_b.discover_instances(inputs);

    check(snap_a.instances[0].instance_id.value == snap_b.instances[0].instance_id.value,
          "non-identity metadata must not split instance");
    std::cout << "PASS test_config_selector_stability\n";
}

static void test_duplicate_identity_reconcile()
{
    const std::string json = R"({"dependencies": {"same": {"version": "1.0.0"}}})";
    NpmGlobalAdapter adapter(json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "dup";
    inputs.generation = 1;
    const auto installed = adapter.discover_instances(inputs);

    // Build a second identical snapshot to simulate duplicate identity.
    NpmGlobalAdapter adapter2(json, "/usr/lib/node_modules");
    const auto installed2 = adapter2.discover_instances(inputs);

    // Combine instances into one snapshot manually via reconcile of two identical snapshots.
    auto combined = installed;
    for (const auto &instance : installed2.instances) {
        combined.instances.push_back(instance);
    }
    const auto candidates = adapter.discover_candidates(inputs);
    const auto core = reconcile_snapshots(combined, candidates);

    check(core.state == SnapshotState::partial, "duplicate identity should make Core result partial");
    bool has_duplicate = false;
    for (const auto &error : core.errors) {
        if (error.code == SourceErrorCode::duplicate_identity) {
            has_duplicate = true;
            break;
        }
    }
    check(has_duplicate, "Core result should contain duplicate_identity");
    std::cout << "PASS test_duplicate_identity_reconcile\n";
}

static void test_scope_unknown()
{
    const std::string json = R"({"dependencies": {"npm": {"version": "10.0.0"}}})";
    const std::string prefix = "/root/.npm-global/lib/node_modules";
    NpmGlobalAdapter adapter(json, prefix);
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "scope";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "scope fixture should produce one instance");
    check(snap.errors.empty(), "scope fixture should not error");

    ecosystem::core::InstanceIdentity identity;
    identity.manager = "npm";
    identity.scope = "unknown";
    identity.install_root = prefix;
    identity.package_id = "npm";
    identity.channel = "";
    identity.qualifier = "";
    identity.architecture = "";
    identity.branch = "";
    identity.origin = "";
    const auto expected = ecosystem::core::make_install_instance_id(identity);
    check(expected.id.has_value(), "expected identity should be valid");
    check(snap.instances[0].instance_id.value == expected.id->value,
          "adapter instance id should match Core identity with unknown scope");
    std::cout << "PASS test_scope_unknown\n";
}

static void test_json_root_path()
{
    const std::string json = R"({"path": "/usr/lib/node_modules", "dependencies": {"lodash": {"version": "4.17.21"}}})";
    NpmGlobalAdapter adapter(json);
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "root-path";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "JSON root path should produce one instance");
    check(snap.errors.empty(), "JSON root path should not error");
    std::cout << "PASS test_json_root_path\n";
}

static void test_explicit_prefix_overrides_root_path()
{
    const std::string json = R"({"path": "/wrong/root/path", "dependencies": {"lodash": {"version": "4.17.21"}}})";
    const std::string explicit_prefix = "/explicit/global/prefix";
    NpmGlobalAdapter adapter(json, explicit_prefix);
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "conflict";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "conflicting prefix should produce one instance");
    check(snap.errors.empty(), "conflicting prefix should not error");

    ecosystem::core::InstanceIdentity identity;
    identity.manager = "npm";
    identity.scope = "unknown";
    identity.install_root = explicit_prefix;
    identity.package_id = "lodash";
    identity.channel = "";
    identity.qualifier = "";
    identity.architecture = "";
    identity.branch = "";
    identity.origin = "";
    const auto expected = ecosystem::core::make_install_instance_id(identity);
    check(expected.id.has_value(), "expected identity should be valid");
    check(snap.instances[0].instance_id.value == expected.id->value,
          "explicit prefix must override JSON root path");
    std::cout << "PASS test_explicit_prefix_overrides_root_path\n";
}

int main()
{
    test_scoped_and_valid_record();
    test_missing_prefix_no_instances();
    test_json_root_path();
    test_explicit_prefix_overrides_root_path();
    test_empty_result();
    test_malformed_json();
    test_dependency_record_type_error();
    test_wrong_dependencies_type();
    test_missing_fields();
    test_top_level_not_object();
    test_distinct_prefixes();
    test_metadata_does_not_change_identity();
    test_config_selector_stability();
    test_duplicate_identity_reconcile();
    test_scope_unknown();
    std::cout << "ALL TESTS PASSED\n";
    return 0;
}