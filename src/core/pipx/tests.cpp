#include "pipx_adapter.hpp"

#include "core_model.hpp"

#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtGlobal>

using namespace ecosystem::inventory::pipx;
using namespace ecosystem::core;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        std::exit(1);
    }
}

static ProcessResult make_result(bool started, bool timed_out, bool truncated,
                                int exit_code, const std::string &stdout_text,
                                const std::string &stderr_text = {})
{
    ProcessResult result;
    result.started = started;
    result.timed_out = timed_out;
    result.output_truncated = truncated;
    result.exit_code = exit_code;
    result.std_out = QString::fromStdString(stdout_text);
    result.std_err = QString::fromStdString(stderr_text);
    return result;
}

static std::string make_snapshot()
{
    return R"({
  "pipx_spec_version": "0.1",
  "venvs": {
    "black": {
      "python_version": "3.12.7",
      "metadata": {
        "pipx_metadata_version": "0.12",
        "environment": "black",
        "main_package": {
          "package": "black",
          "package_version": "24.10.0",
            "apps": ["black"],
          "package_or_url": "https://secret.example/black.git",
          "pip_args": ["--index-url", "https://user:pass@example/simple"]
        },
        "injected_packages": {
          "colorama": {
            "package": "colorama",
            "package_version": "0.4.6",
            "package_or_url": "https://secret.example/colorama.git",
            "pip_args": ["--index-url", "https://user:pass@example/simple"]
          }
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
        },
        "injected_packages": {}
      }
    }
  }
})";
}

static ScanSnapshot query_candidate_entry(const std::string &package_entry)
{
    const std::string home = "/tmp/pipxhome";
    PipxAdapter inventoryAdapter(make_snapshot(), home);
    SnapshotInputs inputs;
    inputs.capture_id = "candidate-pin-evidence";
    inputs.generation = 2;
    inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
    const std::string json = R"({
      "pipx_result_version":"1",
      "command":["list"],
      "status":"success",
      "exit_code":0,
      "data":{"packages_checked":2,"packages":[)" + package_entry + R"(],"skipped":[]},
      "errors":[]
    })";
    PipxAdapter adapter([json](const QString &, const QStringList &, int, int) {
        return make_result(true, false, false, 0, json);
    });
    return adapter.discover_candidates(inputs);
}

static void write_fake_pipx(const QString &path, const QByteArray &body)
{
    QFile executable(path);
    check(executable.open(QIODevice::WriteOnly | QIODevice::Truncate), "open synthetic pipx executable");
    check(executable.write(body) == body.size(), "write synthetic pipx executable");
    executable.close();
    check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner),
          "make synthetic pipx executable runnable");
}

struct PathGuard {
    bool hadPath = qEnvironmentVariableIsSet("PATH");
    QByteArray original = qgetenv("PATH");
    ~PathGuard() {
        if (hadPath) qputenv("PATH", original);
        else qunsetenv("PATH");
    }
};

int main()
{
    const std::string home = "/tmp/pipxhome";
    {
        PipxAdapter adapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "cap1";
        inputs.generation = 7;
        ScanSnapshot installed = adapter.discover_instances(inputs);
        check(installed.state == SnapshotState::complete, "clean snapshot complete");
        check(installed.instances.size() == 2, "two instances");
        check(installed.errors.empty(), "no errors");
        check(installed.instances[0].version.descriptor.raw == "24.10.0", "version preserved");
        check(installed.instances[0].version.descriptor.scheme == version_id_001::VersionScheme::opaque, "opaque scheme");
        check(installed.instances[0].software_id.value == "black", "software id");
        check(installed.instances[0].executable_metadata_state
                  == ExecutableMetadataState::observed
                  && installed.instances[0].executable_commands.size() == 1
                  && installed.instances[0].executable_commands.front().command == "black"
                  && installed.instances[0].executable_commands.front().source == "pipx metadata apps",
              "CLI entrypoint evidence is projected from isolated pipx apps metadata");
        check(installed.instances[0].runtime_association.runtime_name == "Python"
                  && installed.instances[0].runtime_association.runtime_version == "3.12.7"
                  && installed.instances[0].runtime_association.source
                      == "pipx venv metadata python_version"
                  && installed.instances[1].runtime_association.runtime_version.empty(),
              "pipx runtime version is retained only when its per-venv metadata is present");
        check(installed.instances[0].pipx_injected_packages.state
                  == PipxInjectedPackageInventoryState::complete
                  && installed.instances[0].pipx_injected_packages.packages.size() == 1
                  && installed.instances[0].pipx_injected_packages.packages.front().package_name
                      == "colorama"
                  && installed.instances[0].pipx_injected_packages.packages.front().package_version
                      == "0.4.6"
                  && installed.instances[0].pipx_injected_packages.source
                      == "pipx list --json metadata.injected_packages",
              "complete injected package inventory and exact metadata field are projected from pipx list JSON");
        check(installed.instances[1].pipx_injected_packages.state
                  == PipxInjectedPackageInventoryState::complete
                  && installed.instances[1].pipx_injected_packages.packages.empty(),
              "an explicit complete empty map is distinct from missing injection metadata");
        check(installed.instances[0].instance_id.value != installed.instances[1].instance_id.value, "distinct instance ids");
        check(installed.instances[0].pipx_injected_packages.packages.front().package_name
                  != (installed.instances[1].pipx_injected_packages.packages.empty()
                      ? std::string{} : installed.instances[1].pipx_injected_packages.packages.front().package_name),
              "same-name pipx venvs retain independent injected package inventories");

        ScanSnapshot candidates = adapter.discover_candidates(inputs);
        check(candidates.candidates.empty(), "candidates empty");
        check(candidates.state == SnapshotState::complete, "candidate complete");

        auto snap = reconcile_snapshots(installed, candidates);
        check(snap.records.size() == 2, "records");
        for (const auto &r : snap.records) {
            check(r.update_status == UpdateStatus::unknown, "update unknown");
            check(!r.candidate.has_value(), "no candidate");
        }

        for (const auto &e : installed.errors) {
            check(e.message.find("secret.example") == std::string::npos, "no url leak");
            check(e.message.find("user:pass") == std::string::npos, "no cred leak");
        }
        for (const auto &in : installed.instances) {
            check(in.instance_id.value.find("secret.example") == std::string::npos, "id no url");
            check(in.identity.install_root.find("secret.example") == std::string::npos, "root no url");
        }
    }

    // empty valid inventory
    {
        std::string empty = R"({"pipx_spec_version":"0.1","venvs":{}})";
        PipxAdapter adapter(empty, home);
        SnapshotInputs inputs;
        inputs.capture_id = "empty";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::complete, "empty complete");
        check(s.instances.empty(), "empty instances");
        check(s.errors.empty(), "empty no errors");
    }

    // malformed top-level
    {
        std::string bad = R"({"pipx_spec_version":"0.2","venvs":{}})";
        PipxAdapter a(bad, home);
        SnapshotInputs inputs;
        inputs.capture_id = "bad";
        inputs.generation = 1;
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "bad version partial");
        check(!s.errors.empty(), "bad version error");
        check(s.instances.empty(), "no instances");
    }

    // malformed entry missing main_package
    {
        std::string bad = R"({"pipx_spec_version":"0.1","venvs":{"x":{"metadata":{"pipx_metadata_version":"0.12"}}}})";
        PipxAdapter a(bad, home);
        SnapshotInputs inputs;
        inputs.capture_id = "bad2";
        inputs.generation = 1;
        ScanSnapshot s = a.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "missing main_package partial");
        check(s.instances.empty(), "no instances on malformed entry");
    }

    // missing injection metadata remains unknown without invalidating the installation row
    {
        const std::string missing = R"({"pipx_spec_version":"0.1","venvs":{"black":{"metadata":{"pipx_metadata_version":"0.12","environment":"black","main_package":{"package":"black","package_version":"24.10.0"}}}}})";
        PipxAdapter adapter(missing, home);
        SnapshotInputs inputs;
        inputs.capture_id = "injected-missing";
        inputs.generation = 1;
        ScanSnapshot snapshot = adapter.discover_instances(inputs);
        check(snapshot.state == SnapshotState::complete && snapshot.instances.size() == 1,
              "missing optional injected list does not discard a valid installed instance");
        check(snapshot.instances.front().pipx_injected_packages.state
                  == PipxInjectedPackageInventoryState::unknown
                  && snapshot.instances.front().pipx_injected_packages.packages.empty()
                  && snapshot.instances.front().pipx_injected_packages.detail.find("did not include")
                      != std::string::npos,
              "missing injected list remains unknown rather than becoming a complete empty list");
    }

    // malformed injection package entries remain unknown and produce a sanitized diagnostic
    {
        const std::string malformed = R"({"pipx_spec_version":"0.1","venvs":{"black":{"metadata":{"pipx_metadata_version":"0.12","environment":"black","main_package":{"package":"black","package_version":"24.10.0"},"injected_packages":{"colorama":{"package":"colorama","package_version":7,"package_or_url":"https://user:pass@example/simple"}}}}}})";
        PipxAdapter adapter(malformed, home);
        SnapshotInputs inputs;
        inputs.capture_id = "injected-malformed";
        inputs.generation = 1;
        ScanSnapshot snapshot = adapter.discover_instances(inputs);
        check(snapshot.state == SnapshotState::partial && snapshot.instances.size() == 1,
              "malformed injected metadata keeps the main installation visible but marks discovery partial");
        check(snapshot.instances.front().pipx_injected_packages.state
                  == PipxInjectedPackageInventoryState::unknown
                  && snapshot.instances.front().pipx_injected_packages.packages.empty()
                  && snapshot.instances.front().pipx_injected_packages.detail.find("malformed")
                      != std::string::npos,
              "damaged injected metadata is not partially presented as a complete list");
        check(!snapshot.errors.empty()
                  && snapshot.errors.front().message.find("user:pass") == std::string::npos
                  && snapshot.errors.front().message.find("example/simple") == std::string::npos,
              "injected metadata diagnostics do not expose package URLs or credentials");
    }

    // process: start failure
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = false;
            r.std_err = QStringLiteral("pipx not found");
            return r;
        };
        PipxAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "start";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "start failure partial");
        check(!s.errors.empty(), "start failure error");
        check(s.errors.front().code == SourceErrorCode::unavailable, "start failure unavailable");
        check(s.instances.empty(), "start failure no instances");
    }

    // process: timeout
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = true;
            return r;
        };
        PipxAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "timeout";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "timeout partial");
        check(s.errors.front().code == SourceErrorCode::unavailable, "timeout unavailable");
        check(s.instances.empty(), "timeout no instances");
    }

    // process: truncated
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.output_truncated = true;
            r.exit_code = 0;
            return r;
        };
        PipxAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "trunc";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "truncated partial");
        check(s.errors.front().code == SourceErrorCode::malformed_data, "truncated malformed");
        check(s.instances.empty(), "truncated no instances");
    }

    // process: secret sentinel redaction
    {
        std::string json = R"({"pipx_spec_version":"0.1","venvs":{"secret":{"metadata":{"pipx_metadata_version":"0.12","environment":"secret","main_package":{"package":"pkg","package_version":"1.0","package_or_url":"TOKEN_SENTINEL_123","pip_args":["--password","TOKEN_SENTINEL_123"]}}}}})";
        auto runner = [json](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, json);
        };
        PipxAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "secret";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::complete, "secret complete");
        check(s.instances.size() == 1, "secret instance");
        for (const auto &e : s.errors) {
            check(e.message.find("TOKEN_SENTINEL_123") == std::string::npos, "error no sentinel");
        }
        for (const auto &in : s.instances) {
            check(in.instance_id.value.find("TOKEN_SENTINEL_123") == std::string::npos, "id no sentinel");
        }
    }

    // root resolution honors PIPX_HOME
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-inputs";
        inputs.generation = 4;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;

        const std::string json = R"({
          "pipx_result_version":"1",
          "command":["list"],
          "status":"success",
          "exit_code":0,
          "data":{"packages_checked":2,"packages":[
            {"environment":"black","package":"black","version":"24.10.0","latest_version":"25.1.0","injected":false,"pinned":false}
          ],"skipped":[]},
          "errors":[]
        })";
        bool runnerCalled = false;
        auto runner = [json, &runnerCalled](const QString &program, const QStringList &arguments, int, int) {
            runnerCalled = true;
            check(program == QStringLiteral("pipx"), "candidate query uses pipx executable");
            check(arguments == QStringList({QStringLiteral("list"), QStringLiteral("--outdated"),
                                            QStringLiteral("--output"), QStringLiteral("json")}),
                  "candidate query uses documented read-only arguments");
            return make_result(true, false, false, 0, json);
        };
        PipxAdapter adapter(runner);
        const ScanSnapshot candidates = adapter.discover_candidates(inputs);
        check(runnerCalled, "candidate query runs for pipx instances");
        check(candidates.state == SnapshotState::complete, "candidate query complete");
        check(candidates.candidates.size() == 1, "one outdated candidate");
        check(candidates.candidates.front().instance_id.value == inputs.instances.front().instance_id.value,
              "candidate matched by venv identity");
        check(candidates.candidates.front().version.descriptor.raw == "25.1.0",
              "latest version preserved");
        check(candidates.candidates.front().version.descriptor.scheme == version_id_001::VersionScheme::opaque,
              "Python candidate remains opaque until PEP 440 comparison is implemented");
        check(candidates.candidates.front().source_evidence.checked_at_utc.size() > 10,
              "candidate records check time");
        check(candidates.candidates.front().source_evidence.source_uri.empty(),
              "candidate does not invent an effective index URL");
        check(candidates.candidates.front().pipx_pinned.has_value()
                  && !*candidates.candidates.front().pipx_pinned
                  && candidates.candidates.front().pipx_pin_evidence_source
                      == "pipx outdated JSON packages[].pinned",
              "an explicit per-entry pinned=false value is retained with its production field source");
        check(candidates.update_checks.size() == 1
              && candidates.update_checks.front().status == UpdateCheckStatus::up_to_date,
              "other checked venv is explicitly current");
    }

    // A higher candidate can be reported for a pinned venv; the explicit pin is bound to that venv.
    {
        const ScanSnapshot result = query_candidate_entry(
            R"({"environment":"black","package":"black","version":"24.10.0","latest_version":"25.1.0","injected":false,"pinned":true})");
        check(result.state == SnapshotState::complete && result.candidates.size() == 1,
              "an explicit pinned candidate remains available for planning evidence");
        check(result.candidates.front().pipx_pinned == std::optional<bool>(true)
                  && result.candidates.front().instance_id.value
                      == ecosystem::core::make_install_instance_id({
                          "pipx", "user", "/tmp/pipxhome/black", "black", "", "black", "", "", ""})
                          .id->value,
              "pinned=true is bound to the exact environment-derived install instance");
    }

    // Missing and unsupported pin values do not become unpinned or invalidate an otherwise usable candidate.
    {
        const ScanSnapshot missing = query_candidate_entry(
            R"({"environment":"black","package":"black","version":"24.10.0","latest_version":"25.1.0","injected":false})");
        const ScanSnapshot malformed = query_candidate_entry(
            R"({"environment":"black","package":"black","version":"24.10.0","latest_version":"25.1.0","injected":false,"pinned":"false"})");
        check(missing.state == SnapshotState::complete && missing.candidates.size() == 1
                  && !missing.candidates.front().pipx_pinned.has_value(),
              "a missing pin field remains unknown without losing a valid candidate");
        check(malformed.state == SnapshotState::complete && malformed.candidates.size() == 1
                  && !malformed.candidates.front().pipx_pinned.has_value(),
              "a non-boolean pin field remains unknown without being coerced");
    }

    // cancellation before an update query leaves each installed instance unknown
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-cancelled";
        inputs.generation = 1;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
        inputs.cancellation_token = std::make_shared<ScanCancellationToken>();
        inputs.cancellation_token->cancel();
        bool runnerCalled = false;
        PipxAdapter adapter([&runnerCalled](const QString &, const QStringList &, int, int) {
            runnerCalled = true;
            return make_result(true, false, false, 0, "{}");
        });
        const ScanSnapshot result = adapter.discover_candidates(inputs);
        check(!runnerCalled && result.cancelled
                  && result.state == SnapshotState::partial,
              "a cancelled pipx check does not start the manager query");
        check(result.update_checks.size() == inputs.instances.size(),
              "cancellation is recorded for every unqueried pipx instance");
        for (const auto &checkResult : result.update_checks)
            check(checkResult.status == UpdateCheckStatus::cancelled
                      && checkResult.reason == ecosystem::core::UpdateCheckReason::cancelled
                      && !checkResult.request_attempted,
                  "an unqueried pipx instance remains explicitly cancelled");
    }

    // clean check with no available upgrades
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-current";
        inputs.generation = 1;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
        const std::string json = R"({"pipx_result_version":"1","command":["list"],"status":"success","exit_code":0,"data":{"packages_checked":2,"packages":[],"skipped":[]},"errors":[]})";
        PipxAdapter adapter([json](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, json);
        });
        const ScanSnapshot result = adapter.discover_candidates(inputs);
        check(result.state == SnapshotState::complete, "no-update check complete");
        check(result.candidates.empty(), "no candidate for current packages");
        check(result.update_checks.size() == 2, "no-update result covers both instances");
        for (const auto &update : result.update_checks)
            check(update.status == UpdateCheckStatus::up_to_date, "successful empty result means current");
    }

    // partial result preserves one candidate and marks the failed venv unavailable
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-partial";
        inputs.generation = 1;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
        const std::string json = R"({
          "pipx_result_version":"1","command":["list"],"status":"partial","exit_code":1,
          "data":{"packages_checked":1,"packages":[
            {"environment":"black","package":"black","version":"24.10.0","latest_version":"25.1.0","injected":false,"pinned":false}
          ],"skipped":[]},
          "errors":[{"code":"environment_outdated_check_failed","environment":"black-tools","message":"TOKEN_SENTINEL_123"}]
        })";
        PipxAdapter adapter([json](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 1, json);
        });
        const ScanSnapshot result = adapter.discover_candidates(inputs);
        check(result.state == SnapshotState::partial, "per-environment failure is partial");
        check(result.candidates.size() == 1, "successful environment candidate retained");
        check(result.update_checks.size() == 1
              && result.update_checks.front().instance_id.value == inputs.instances[1].instance_id.value
              && result.update_checks.front().status == UpdateCheckStatus::unavailable,
              "failed environment is unavailable");
        for (const auto &error : result.errors)
            check(error.message.find("TOKEN_SENTINEL_123") == std::string::npos,
                  "pipx error messages redact subprocess text");
    }

    // skipped source is not reported as current
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-skipped";
        inputs.generation = 1;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
        const std::string json = R"({"pipx_result_version":"1","command":["list"],"status":"success","exit_code":0,"data":{"packages_checked":1,"packages":[],"skipped":[{"environment":"black-tools","package":"black","reason":"non-index"}]},"errors":[]})";
        PipxAdapter adapter([json](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, json);
        });
        const ScanSnapshot result = adapter.discover_candidates(inputs);
        check(result.state == SnapshotState::partial, "skipped source marks partial coverage");
        check(result.update_checks.size() == 2, "skipped and checked instances both reported");
        check(result.update_checks[0].status == UpdateCheckStatus::up_to_date,
              "checked instance remains current");
        check(result.update_checks[1].status == UpdateCheckStatus::unavailable,
              "skipped source is not falsely marked current");
    }

    // malformed and failed subprocess results never leak raw output or stderr
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-malformed";
        inputs.generation = 1;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
        PipxAdapter malformed([](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, "TOKEN_SENTINEL_123");
        });
        const ScanSnapshot malformedResult = malformed.discover_candidates(inputs);
        check(malformedResult.state == SnapshotState::partial, "malformed result partial");
        check(malformedResult.update_checks.size() == 2, "malformed result marks instances unavailable");
        for (const auto &error : malformedResult.errors)
            check(error.message.find("TOKEN_SENTINEL_123") == std::string::npos,
                  "malformed stdout is not copied into errors");

        PipxAdapter failed([](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 2, "", "TOKEN_SENTINEL_123");
        });
        inputs.capture_id = "candidate-command-failed";
        const ScanSnapshot failedResult = failed.discover_candidates(inputs);
        check(failedResult.state == SnapshotState::partial, "nonzero query is partial");
        check(failedResult.errors.front().code == SourceErrorCode::unavailable,
              "nonzero query is unavailable");
        check(failedResult.errors.front().message.find("TOKEN_SENTINEL_123") == std::string::npos,
              "subprocess stderr is not copied into errors");
    }

    // timeout and truncated candidate output are unavailable, not current
    {
        PipxAdapter inventoryAdapter(make_snapshot(), home);
        SnapshotInputs inputs;
        inputs.capture_id = "candidate-limits";
        inputs.generation = 1;
        inputs.instances = inventoryAdapter.discover_instances(inputs).instances;
        PipxAdapter timeout([](const QString &, const QStringList &, int, int) {
            return make_result(true, true, false, -1, "");
        });
        const ScanSnapshot timeoutResult = timeout.discover_candidates(inputs);
        check(timeoutResult.state == SnapshotState::partial
              && timeoutResult.update_checks.size() == 2,
              "candidate query timeout is unavailable");

        PipxAdapter truncated([](const QString &, const QStringList &, int, int) {
            return make_result(true, false, true, 0, "");
        });
        const ScanSnapshot truncatedResult = truncated.discover_candidates(inputs);
        check(truncatedResult.state == SnapshotState::partial
              && truncatedResult.update_checks.size() == 2,
              "candidate output limit is unavailable");
    }

    // root resolution honors PIPX_HOME
    {
        qputenv("PIPX_HOME", "/tmp/custom-pipx-home");
        check(resolve_pipx_home() == "/tmp/custom-pipx-home", "pipx home honors env");
        check(resolve_pipx_home("/tmp/ignored-home", false) == "/tmp/custom-pipx-home",
              "pipx home env overrides injected state");
        qunsetenv("PIPX_HOME");
        check(resolve_pipx_home("/tmp/injected-home", true) == "/tmp/injected-home/.local/pipx",
              "pipx home legacy fallback");
        check(resolve_pipx_home("/tmp/injected-home", false) == "/tmp/injected-home/.local/share/pipx",
              "pipx home documented default");
    }

    // production-compatible record projection uses resolved root
    {
        qputenv("PIPX_HOME", "/tmp/pipx-prod-home");
        std::string json = R"({"pipx_spec_version":"0.1","venvs":{"black":{"metadata":{"pipx_metadata_version":"0.12","environment":"black","main_package":{"package":"black","package_version":"24.10.0"}}}}})";
        auto runner = [json](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, json);
        };
        PipxAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "prod";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::complete, "prod projection complete");
        check(s.instances.size() == 1, "prod projection instance");
        check(s.instances[0].identity.install_root == "/tmp/pipx-prod-home/black", "prod projection root");
        check(s.instances[0].version.descriptor.raw == "24.10.0", "prod projection version");
        check(s.instances[0].version.descriptor.scheme == version_id_001::VersionScheme::opaque, "prod projection opaque");
        qunsetenv("PIPX_HOME");
    }

    // A generic launch failure remains unavailable, not manager_unavailable.
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = false;
            r.std_err = QStringLiteral("pipx not found");
            return r;
        };
        PipxAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "missing";
        inputs.generation = 1;
        ScanSnapshot s = adapter.discover_instances(inputs);
        check(s.state == SnapshotState::partial, "missing pipx partial");
        check(s.errors.front().code == SourceErrorCode::unavailable,
              "ordinary pipx start failure remains unavailable");
        check(s.instances.empty(), "missing pipx no instances");
    }

    // The default QProcess runner distinguishes a missing pipx CLI.
    {
        QTemporaryDir emptyPath;
        check(emptyPath.isValid(), "empty PATH fixture is valid");
        PathGuard restorePath;
        check(qputenv("PATH", emptyPath.path().toLocal8Bit()), "install isolated empty PATH");

        const ProcessResult process = run_pipx_list(1000, 1024);
        check(process.executable_missing && !process.started,
              "default runner marks pipx missing when PATH has no executable");

        PipxAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "manager-missing";
        inputs.generation = 1;
        const ScanSnapshot snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial && snap.instances.empty(),
              "missing pipx is not a successful empty inventory");
        check(snap.errors.size() == 1
                  && snap.errors.front().code == SourceErrorCode::manager_unavailable,
              "missing pipx maps to manager_unavailable");
    }

    // Exercise the default QProcess runner using only a private synthetic executable.
    {
        QTemporaryDir temporary;
        check(temporary.isValid(), "default runner temporary directory");
        const QString fakePipx = QDir(temporary.path()).filePath(QStringLiteral("pipx"));
        const bool hadPath = qEnvironmentVariableIsSet("PATH");
        const QByteArray originalPath = qgetenv("PATH");
        const bool hadPipxHome = qEnvironmentVariableIsSet("PIPX_HOME");
        const QByteArray originalPipxHome = qgetenv("PIPX_HOME");
        qputenv("PATH", temporary.path().toLocal8Bit());
        qputenv("PIPX_HOME", QDir(temporary.path()).filePath(QStringLiteral("pipx-home")).toLocal8Bit());

        const QByteArray validJson = R"({"pipx_spec_version":"0.1","venvs":{"fixture-tool":{"metadata":{"pipx_metadata_version":"0.12","environment":"fixture-tool","main_package":{"package":"fixture-tool","package_version":"1.2.3"}}}}})";
        write_fake_pipx(fakePipx, "#!/bin/sh\nprintf '%s' '" + validJson + "'\nexit 0\n");
        PipxAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "default-runner-success";
        inputs.generation = 1;
        const ScanSnapshot success = adapter.discover_instances(inputs);

        write_fake_pipx(fakePipx,
                        "#!/bin/sh\nprintf '%s' '{\"pipx_spec_version\":\"0.1\",\"venvs\":{}}'\nexit 7\n");
        inputs.capture_id = "default-runner-nonzero";
        const ScanSnapshot nonzero = adapter.discover_instances(inputs);

        write_fake_pipx(fakePipx, "#!/bin/sh\nwhile :; do :; done\n");
        PipxAdapter shortTimeoutAdapter({}, 100);
        inputs.capture_id = "default-runner-timeout";
        const ScanSnapshot timeout = shortTimeoutAdapter.discover_instances(inputs);

        if (hadPath) qputenv("PATH", originalPath); else qunsetenv("PATH");
        if (hadPipxHome) qputenv("PIPX_HOME", originalPipxHome); else qunsetenv("PIPX_HOME");

        check(success.state == SnapshotState::complete, "default runner accepts synthetic JSON");
        check(success.instances.size() == 1 && success.instances.front().software_id.value == "fixture-tool",
              "default runner discovers synthetic package");
        check(success.instances.front().version.descriptor.raw == "1.2.3", "default runner preserves version");
        check(nonzero.state == SnapshotState::partial && nonzero.instances.empty(),
              "default runner rejects nonzero child result");
        check(nonzero.errors.size() == 1 && nonzero.errors.front().code == SourceErrorCode::unavailable
              && nonzero.errors.front().message.find("7") != std::string::npos,
              "default runner reports the actual nonzero exit code");
        check(timeout.state == SnapshotState::partial && timeout.instances.empty(),
              "default runner times out synthetic child");
        check(timeout.errors.size() == 1 && timeout.errors.front().message.find("timed out") != std::string::npos,
              "default runner identifies the timeout path");
    }

    std::cout << "pipx_adapter_tests: all passed\n";
    return 0;
}
