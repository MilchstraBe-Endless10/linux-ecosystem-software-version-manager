#include "pipx_adapter.hpp"

#include "core_model.hpp"
#include "version_id.hpp"

#include <cassert>
#include <iostream>
#include <string>

using ecosystem::core::ScanSnapshot;
using ecosystem::core::SnapshotState;
using ecosystem::inventory::pipx::PipxAdapter;

namespace {

std::string make_snapshot() {
    return R"({
  "pipx_spec_version": "0.1",
  "venvs": {
    "black": {
      "metadata": {
        "pipx_metadata_version": "0.12",
        "environment": "black",
        "main_package": {
          "package": "black",
          "package_version": "24.10.0",
          "package_or_url": "https://secret.example/black.git",
          "pip_args": ["--index-url", "https://user:pass@example/simple"]
        }
      }
    },
    "black-tools": {
      "metadata": {
        "pipx_metadata_version": "0.12",
        "environment": null,
        "main_package": {
          "package": "black",
          "package_version": "24.10.0"
        }
      }
    }
  }
})";
}

void check(bool cond, const std::string &msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

} // namespace

int main() {
    const std::string home = "/tmp/pipxhome";
    PipxAdapter adapter(make_snapshot(), home);
    ecosystem::core::SnapshotInputs inputs;
    inputs.capture_id = "cap1";
    inputs.generation = 7;
    ScanSnapshot installed = adapter.discover_instances(inputs);
    check(installed.state == SnapshotState::complete, "clean snapshot complete");
    check(installed.instances.size() == 2, "two instances");
    check(installed.errors.empty(), "no errors");
    check(installed.instances[0].version.descriptor.raw == "24.10.0", "version preserved");
    check(installed.instances[0].version.descriptor.scheme == version_id_001::VersionScheme::opaque,
          "opaque scheme");
    check(installed.instances[0].software_id.value == "black", "software id");
    check(installed.instances[0].instance_id.value != installed.instances[1].instance_id.value,
          "distinct instance ids for distinct venv keys");

    // install roots lexical
    // verify via recomputing id not needed; just ensure no fs. Check candidate snapshot empty.
    ScanSnapshot candidates = adapter.discover_candidates(inputs);
    check(candidates.candidates.empty(), "candidates empty");
    check(candidates.state == SnapshotState::complete, "candidate complete");

    auto snap = ecosystem::core::reconcile_snapshots(installed, candidates);
    check(snap.records.size() == 2, "records");
    for (const auto &r : snap.records) {
        check(r.update_status == ecosystem::core::UpdateStatus::unknown, "update unknown");
        check(!r.candidate.has_value(), "no candidate");
    }

    // private fields not leaked
    for (const auto &e : installed.errors) {
        check(e.message.find("secret.example") == std::string::npos, "no url leak");
        check(e.message.find("user:pass") == std::string::npos, "no cred leak");
    }
    for (const auto &in : installed.instances) {
        check(in.instance_id.value.find("secret.example") == std::string::npos, "id no url");
    }

    // malformed top-level version
    {
        std::string bad = R"({"pipx_spec_version":"0.2","venvs":{}})";
        PipxAdapter a(bad, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "bad version partial");
        check(!s.errors.empty(), "bad version error");
        check(s.instances.empty(), "no instances");
    }

    // malformed entry (missing main_package)
    {
        std::string bad = R"({
  "pipx_spec_version":"0.1",
  "venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12"}}}
})";
        PipxAdapter a(bad, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "missing main_package partial");
        check(s.instances.empty(), "no instances on malformed entry");
    }

    // partial entry handling: one good one bad
    {
        std::string mix = R"({
  "pipx_spec_version":"0.1",
  "venvs":{
    "good":{"metadata":{"pipx_metadata_version":"0.12","environment":"good","main_package":{"package":"black","package_version":"1.0.0"}}},
    "bad":{"metadata":{"pipx_metadata_version":"0.12"}}
  }
})";
        PipxAdapter a(mix, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "mixed partial");
        check(s.instances.size() == 1, "one good instance");
        check(s.errors.size() == 1, "one error");
    }

    // missing pipx home
    {
        std::string ok = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12","main_package":{"package":"p","package_version":"1.0"}}}}})";
        PipxAdapter a(ok, "");
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "empty home partial");
        check(s.instances.empty(), "no instance without home");
    }

    // environment: exact string match accepted
    {
        std::string ok = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12","environment":"x","main_package":{"package":"p","package_version":"1.0"}}}}})";
        PipxAdapter a(ok, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::complete, "env exact match complete");
        check(s.instances.size() == 1, "env exact match instance");
        check(s.errors.empty(), "env exact match no errors");
    }

    // environment: null accepted
    {
        std::string ok = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12","environment":null,"main_package":{"package":"p","package_version":"1.0"}}}}})";
        PipxAdapter a(ok, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::complete, "env null complete");
        check(s.instances.size() == 1, "env null instance");
        check(s.errors.empty(), "env null no errors");
    }

    // environment: mismatching string rejected
    {
        std::string bad = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12","environment":"y","main_package":{"package":"p","package_version":"1.0"}}}}})";
        PipxAdapter a(bad, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "env mismatch partial");
        check(s.instances.empty(), "env mismatch no instance");
        check(!s.errors.empty(), "env mismatch error");
        check(s.errors.front().code == ecosystem::core::SourceErrorCode::invalid_identity,
              "env mismatch typed error");
    }

    // environment: missing field rejected
    {
        std::string bad = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12","main_package":{"package":"p","package_version":"1.0"}}}}})";
        PipxAdapter a(bad, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "env missing partial");
        check(s.instances.empty(), "env missing no instance");
        check(!s.errors.empty(), "env missing error");
        check(s.errors.front().code == ecosystem::core::SourceErrorCode::invalid_identity,
              "env missing typed error");
    }

    // environment: invalid type rejected
    {
        std::string bad = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12","environment":42,"main_package":{"package":"p","package_version":"1.0"}}}}})";
        PipxAdapter a(bad, home);
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "env invalid type partial");
        check(s.instances.empty(), "env invalid type no instance");
        check(!s.errors.empty(), "env invalid type error");
        check(s.errors.front().code == ecosystem::core::SourceErrorCode::invalid_identity,
              "env invalid type typed error");
    }

    std::cout << "pipx_json_tests: all passed\n";
    return 0;
}