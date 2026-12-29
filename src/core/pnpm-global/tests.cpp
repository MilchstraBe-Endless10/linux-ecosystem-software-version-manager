#include "pnpm_global_adapter.hpp"

#include "core_model.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>

using namespace ecosystem::inventory::pnpm_global;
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

struct RecordedCall {
    QString program;
    QStringList arguments;
};

static QString isolated_install_root(const QString &name = QStringLiteral("root"))
{
    static QTemporaryDir roots;
    const QString path = roots.filePath(name);
    QDir().mkpath(path);
    return path;
}

struct PathGuard {
    QByteArray original = qgetenv("PATH");
    ~PathGuard() { qputenv("PATH", original); }
};

static void assert_list_arguments(const RecordedCall &call)
{
    check(call.program == QStringLiteral("pnpm"), "pnpm list must use pnpm executable");
    check(call.arguments.size() == 3, "pnpm list must have three arguments");
    check(call.arguments[0] == QStringLiteral("list"), "first pnpm list argument must be list");
    check(call.arguments[1] == QStringLiteral("--global"), "second pnpm list argument must be --global");
    check(call.arguments[2] == QStringLiteral("--json"), "third pnpm list argument must be --json");
}

static void assert_root_arguments(const RecordedCall &call)
{
    check(call.program == QStringLiteral("pnpm"), "pnpm root must use pnpm executable");
    check(call.arguments.size() == 2, "pnpm root must have two arguments");
    check(call.arguments[0] == QStringLiteral("root"), "first pnpm root argument must be root");
    check(call.arguments[1] == QStringLiteral("--global"), "second pnpm root argument must be --global");
}

int main()
{
    // successful multi-package
    {
        const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}, "typescript": {"version": "5.0.0"}}})";
        const std::string root_output = isolated_install_root(QStringLiteral("success")).toStdString() + "\n";
        std::vector<RecordedCall> calls;
        auto runner = [&calls, ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            calls.push_back({program, arguments});
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "ok";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(calls.size() == 2, "successful collection must invoke list and root");
        assert_list_arguments(calls[0]);
        assert_root_arguments(calls[1]);
        check(snap.state == SnapshotState::complete, "successful pnpm result should be complete");
        check(snap.errors.empty(), "successful pnpm result should not error");
        check(snap.instances.size() == 2, "successful pnpm result should expose two instances");
        check(snap.instances[0].version.descriptor.raw == "4.17.21", "version should stay opaque");
        check(snap.instances[0].identity.manager == "pnpm", "instance should preserve its manager");
        check(snap.instances[0].identity.scope == "unknown", "instance should preserve unknown scope");
        check(snap.instances[0].identity.install_root == isolated_install_root(QStringLiteral("success")).toStdString(), "instance should preserve global root");
        std::cout << "PASS test_successful_result\n";
    }

    // empty list
    {
        const std::string ls_json = R"({"dependencies": {}})";
        const std::string root_output = isolated_install_root(QStringLiteral("empty")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "empty";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "empty list should be complete");
        check(snap.instances.empty(), "empty list should expose no instances");
        std::cout << "PASS test_empty_list\n";
    }

    // a failed command with no output is unavailable, not malformed JSON
    {
        bool rootCalled = false;
        auto runner = [&rootCalled](const QString &, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list"))
                return make_result(true, false, false, 1, "", "global prefix is not configured");
            rootCalled = true;
            return make_result(true, false, false, 0,
                               isolated_install_root(QStringLiteral("nonzero-empty")).toStdString() + "\n");
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "nonzero-empty-output";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "failed empty output should be partial");
        check(snap.instances.empty(), "failed empty output should not expose records");
        check(snap.errors.size() == 1, "failed empty output should report one source error");
        check(snap.errors[0].code == SourceErrorCode::unavailable,
              "failed empty output should be unavailable, not malformed JSON");
        check(!rootCalled, "failed list must not call pnpm root");
        std::cout << "PASS test_nonzero_empty_output\n";
    }

    // different global roots produce different instance ids
    {
        const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
        auto make_adapter = [ls_json](const std::string &root) {
            auto runner = [ls_json, root](const QString &program, const QStringList &arguments, int, int) {
                if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                    return make_result(true, false, false, 0, ls_json);
                }
                return make_result(true, false, false, 0, root + "\n");
            };
            return PnpmGlobalAdapter(runner);
        };
        SnapshotInputs inputs;
        inputs.capture_id = "root-a";
        inputs.generation = 1;
        const auto snap_a = make_adapter(isolated_install_root(QStringLiteral("root-a")).toStdString()).discover_instances(inputs);
        inputs.capture_id = "root-b";
        const auto snap_b = make_adapter(isolated_install_root(QStringLiteral("root-b")).toStdString()).discover_instances(inputs);
        check(snap_a.instances.size() == 1 && snap_b.instances.size() == 1, "both should expose one instance");
        check(snap_a.instances[0].instance_id.value != snap_b.instances[0].instance_id.value, "different roots must produce different instance ids");
        std::cout << "PASS test_different_roots\n";
    }

    // alias collision: same resolved name and root, different aliases must differ
    {
        const std::string ls_json = R"({"dependencies": {"alias-a": {"name": "lodash", "version": "4.17.21"}, "alias-b": {"name": "lodash", "version": "4.17.21"}}})";
        const std::string root_output = isolated_install_root(QStringLiteral("collision")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "collision";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.instances.size() == 2, "collision case should expose two instances");
        check(snap.instances[0].software_id.value == "lodash" && snap.instances[1].software_id.value == "lodash", "software_id should preserve resolved name");
        check(snap.instances[0].identity.package_id != snap.instances[1].identity.package_id, "different aliases must produce different package_id");
        check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value, "different aliases must produce different instance_id");
        std::cout << "PASS test_alias_collision\n";
    }

    // alias
    {
        const std::string ls_json = R"({"dependencies": {"my-alias": {"name": "lodash", "version": "4.17.21"}}})";
        const std::string root_output = isolated_install_root(QStringLiteral("invalid-json")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "alias";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.instances.size() == 1, "alias should expose one instance");
        check(snap.instances[0].identity.package_id == "my-alias", "alias should be used as package_id");
        check(snap.instances[0].software_id.value == "lodash", "software_id should preserve resolved name");
        std::cout << "PASS test_alias\n";
    }

    // missing root
    {
        const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
        auto runner = [ls_json](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, "");
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "missing-root";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.instances.empty(), "missing root should expose no instances");
        check(snap.state == SnapshotState::partial, "missing root should be partial");
        check(!snap.errors.empty(), "missing root should produce an error");
        check(snap.errors.front().code == SourceErrorCode::invalid_identity, "missing root should be invalid identity");
        std::cout << "PASS test_missing_root\n";
    }

    // start failure
    {
        auto runner = [](const QString &program, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = false;
            result.std_err = QStringLiteral("pnpm not found");
            return result;
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "start-failure";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "start failure should be partial");
        check(!snap.errors.empty(), "start failure should produce an error");
        check(snap.errors.front().code == SourceErrorCode::unavailable, "start failure should be unavailable");
        check(snap.instances.empty(), "start failure should produce no instances");
        std::cout << "PASS test_start_failure\n";
    }

    // A missing executable is distinct from a launch failure and from an empty list.
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult result;
            result.executable_missing = true;
            result.std_err = QStringLiteral("pnpm not found");
            return result;
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "manager-unavailable";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "missing manager should be partial");
        check(snap.instances.empty(), "missing manager must not look like a successful empty list");
        check(snap.errors.size() == 1
                  && snap.errors.front().code == SourceErrorCode::manager_unavailable,
              "missing manager must be reported as manager_unavailable");
        check(snap.errors.front().message == "pnpm CLI not found on PATH",
              "missing manager diagnostic should be stable");
        std::cout << "PASS test_manager_unavailable\n";
    }

    // The default QProcess path detects a missing executable using an isolated PATH.
    {
        QTemporaryDir emptyPath;
        check(emptyPath.isValid(), "empty PATH fixture must be available");
        if (emptyPath.isValid()) {
            PathGuard restorePath;
            check(qputenv("PATH", emptyPath.path().toLocal8Bit()),
                  "empty PATH should be installed for the default runner test");

            const ProcessResult process = PnpmGlobalAdapter::run_pnpm_list(1000, 1024);
            check(process.executable_missing && !process.started,
                  "default QProcess runner must distinguish a missing pnpm executable");

            PnpmGlobalAdapter adapter;
            SnapshotInputs inputs;
            inputs.capture_id = "default-manager-unavailable";
            inputs.generation = 1;
            const auto snap = adapter.discover_instances(inputs);
            check(snap.state == SnapshotState::partial && snap.instances.empty(),
                  "default runner must not report an unavailable manager as an empty inventory");
            check(snap.errors.size() == 1
                      && snap.errors.front().code == SourceErrorCode::manager_unavailable,
                  "default runner must propagate manager_unavailable through the adapter");
        }
        std::cout << "PASS test_default_runner_missing_manager\n";
    }

    // timeout
    {
        auto runner = [](const QString &program, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = true;
            result.timed_out = true;
            result.exit_code = -1;
            return result;
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "timeout";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "timeout should be partial");
        check(!snap.errors.empty(), "timeout should produce an error");
        check(snap.errors.front().code == SourceErrorCode::unavailable, "timeout should be unavailable");
        check(snap.instances.empty(), "timeout should produce no instances");
        std::cout << "PASS test_timeout\n";
    }

    // truncated
    {
        auto runner = [](const QString &program, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = true;
            result.timed_out = false;
            result.output_truncated = true;
            result.exit_code = 0;
            return result;
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "truncated";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "truncation should be partial");
        check(!snap.errors.empty(), "truncation should produce an error");
        std::cout << "PASS test_truncated\n";
    }

    // nonzero exit with parseable partial output
    {
        const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
        const std::string root_output = isolated_install_root(QStringLiteral("root-3")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 1, ls_json, "pnpm warn");
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "nonzero";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.instances.size() == 1, "nonzero exit should still expose parseable instances");
        check(snap.state == SnapshotState::partial, "nonzero exit should be partial");
        std::cout << "PASS test_nonzero_exit\n";
    }

    // invalid json
    {
        const std::string ls_json = R"({not json})";
        const std::string root_output = isolated_install_root(QStringLiteral("root-4")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "invalid-json";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "invalid json should be partial");
        check(snap.instances.empty(), "invalid json should expose no instances");
        std::cout << "PASS test_invalid_json\n";
    }

    // missing dependencies field
    {
        const std::string ls_json = R"({"name": "project"})";
        const std::string root_output = isolated_install_root(QStringLiteral("root-5")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "missing-deps";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "missing dependencies should be partial");
        check(snap.instances.empty(), "missing dependencies should expose no instances");
        std::cout << "PASS test_missing_dependencies\n";
    }

    // stderr separation: error message should not include stdout; basic check no crash
    {
        const std::string ls_json = R"({"dependencies": {}})";
        auto runner = [ls_json](const QString &program, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json, "some stderr");
            }
            return make_result(true, false, false, 0,
                               isolated_install_root(QStringLiteral("stderr")).toStdString() + "\n",
                               "root stderr");
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "stderr";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "stderr should not fail success");
        std::cout << "PASS test_stderr_separation\n";
    }

    // candidates empty
    {
        PnpmGlobalAdapter adapter(std::string(R"({"dependencies": {}})"));
        SnapshotInputs inputs;
        inputs.capture_id = "cand";
        inputs.generation = 1;
        const auto snap = adapter.discover_candidates(inputs);
        check(snap.candidates.empty(), "candidates should be empty");
        std::cout << "PASS test_candidates_empty\n";
    }

    // multi-object array aggregation: packages from every object must be retained
    {
        const std::string ls_json = R"([{"dependencies": {"lodash": {"version": "4.17.21"}}}, {"dependencies": {"typescript": {"version": "5.0.0"}}}])";
        const std::string root_output = isolated_install_root(QStringLiteral("root-6")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "multi-object-array";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "multi-object array should be complete");
        check(snap.errors.empty(), "multi-object array should not error");
        check(snap.instances.size() == 2, "multi-object array should aggregate both packages");
        std::vector<std::string> names;
        for (const auto &instance : snap.instances) {
            names.push_back(instance.software_id.value);
        }
        check(std::find(names.begin(), names.end(), "lodash") != names.end(), "aggregated result should include lodash");
        check(std::find(names.begin(), names.end(), "typescript") != names.end(), "aggregated result should include typescript");
        std::cout << "PASS test_multi_object_array_aggregation\n";
    }

    // duplicate package keys across objects: deterministic merge, no crash or dropped count inflation
    {
        const std::string ls_json = R"([{"dependencies": {"lodash": {"version": "4.17.21"}}}, {"dependencies": {"lodash": {"version": "5.0.0"}}}])";
        const std::string root_output = isolated_install_root(QStringLiteral("root-7")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "duplicate-keys";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "duplicate keys should be complete");
        check(snap.instances.size() == 1, "duplicate keys should collapse to one instance");
        check(snap.instances[0].version.descriptor.raw == "5.0.0", "duplicate key merge should be deterministic (later wins)");
        std::cout << "PASS test_duplicate_keys_merge\n";
    }

    // invalid dependencies shape in array: partial, no instances
    {
        const std::string ls_json = R"([{"dependencies": {"lodash": {"version": "4.17.21"}}}, {"dependencies": [1, 2]}])";
        const std::string root_output = isolated_install_root(QStringLiteral("root-8")).toStdString() + "\n";
        auto runner = [ls_json, root_output](const QString &, const QStringList &arguments, int, int) {
            if (!arguments.isEmpty() && arguments[0] == QStringLiteral("list")) {
                return make_result(true, false, false, 0, ls_json);
            }
            return make_result(true, false, false, 0, root_output);
        };
        PnpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "invalid-deps-shape";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "invalid dependencies shape should be partial");
        check(snap.instances.empty(), "invalid dependencies shape should expose no instances");
        check(!snap.errors.empty(), "invalid dependencies shape should produce an error");
        std::cout << "PASS test_invalid_dependencies_shape\n";
    }

    // fixture-mode array aggregation with explicit root
    {
        const std::string ls_json = R"([{"dependencies": {"lodash": {"version": "4.17.21"}}}, {"dependencies": {"typescript": {"version": "5.0.0"}}}])";
        PnpmGlobalAdapter adapter(ls_json, isolated_install_root(QStringLiteral("fixture-mode")).toStdString());
        SnapshotInputs inputs;
        inputs.capture_id = "fixture-multi";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "fixture multi-object array should be complete");
        check(snap.instances.size() == 2, "fixture multi-object array should aggregate both packages");
        std::cout << "PASS test_fixture_multi_object_array\n";
    }

    // real-default-process PATH retry (fixture only, no host pnpm)
    {
        QTemporaryDir temp_root;
        check(temp_root.isValid(), "temporary root must be valid");
        QTemporaryDir global_bin;
        check(global_bin.isValid(), "temporary global-bin must be valid");

        const QString pnpm_dir = temp_root.path();
        const QString state_dir = temp_root.path() + QStringLiteral("/state");
        QDir().mkpath(state_dir);
        const QString global_bin_path = global_bin.path();
        const QString isolatedRoot = isolated_install_root(QStringLiteral("synthetic"));
        const QString root_output = isolatedRoot + QLatin1Char('\n');

        const QString pnpm_path = pnpm_dir + QStringLiteral("/pnpm");
        QFile pnpm_file(pnpm_path);
        check(pnpm_file.open(QIODevice::WriteOnly | QIODevice::Text), "must create synthetic pnpm");
        QTextStream stream(&pnpm_file);
        stream << "#!/bin/sh\n";
        stream << "count=0\n";
        stream << "if [ -f \"" << state_dir << "/total\" ]; then count=$(cat \"" << state_dir << "/total\"); fi\n";
        stream << "count=$((count+1))\n";
        stream << "echo $count > \"" << state_dir << "/total\"\n";
        stream << "case \"$1\" in\n";
        stream << "  list)\n";
        stream << "    ln=0\n";
        stream << "    if [ -f \"" << state_dir << "/list\" ]; then ln=$(cat \"" << state_dir << "/list\"); fi\n";
        stream << "    ln=$((ln+1))\n";
        stream << "    echo $ln > \"" << state_dir << "/list\"\n";
        stream << "    if [ \"$ln\" = \"1\" ]; then\n";
        stream << "      echo 'The configured global bin directory \"" << global_bin_path << "\" is not in PATH' >&2\n";
        stream << "      exit 1\n";
        stream << "    fi\n";
        stream << "    case \":$PATH:\" in\n";
        stream << "      *:\"" << global_bin_path << "\":*) ;;\n";
        stream << "      *) echo 'global-bin missing on retry' >&2; exit 1 ;;\n";
        stream << "    esac\n";
        stream << "    printf '%s\\n' '{\"dependencies\": {\"lodash\": {\"version\": \"4.17.21\"}}}'\n";
        stream << "    exit 0\n";
        stream << "    ;;\n";
        stream << "  root)\n";
        stream << "    rn=0\n";
        stream << "    if [ -f \"" << state_dir << "/root\" ]; then rn=$(cat \"" << state_dir << "/root\"); fi\n";
        stream << "    rn=$((rn+1))\n";
        stream << "    echo $rn > \"" << state_dir << "/root\"\n";
        stream << "    if [ \"$rn\" = \"1\" ]; then\n";
        stream << "      echo 'The configured global bin directory \"" << global_bin_path << "\" is not in PATH' >&2\n";
        stream << "      exit 1\n";
        stream << "    fi\n";
        stream << "    case \":$PATH:\" in\n";
        stream << "      *:\"" << global_bin_path << "\":*) ;;\n";
        stream << "      *) echo 'global-bin missing on root retry' >&2; exit 1 ;;\n";
        stream << "    esac\n";
        stream << "    printf '%s\\n' \"" << root_output.trimmed() << "\"\n";
        stream << "    exit 0\n";
        stream << "    ;;\n";
        stream << "esac\n";
        stream << "exit 2\n";
        stream.flush();
        pnpm_file.close();
        check(pnpm_file.setPermissions(QFile::ExeOwner | QFile::ReadOwner | QFile::WriteOwner |
                                       QFile::ExeGroup | QFile::ReadGroup |
                                       QFile::ExeOther | QFile::ReadOther),
              "synthetic pnpm must be executable");

        const QByteArray original_path = qgetenv("PATH");
        const QString new_path = pnpm_dir + QDir::listSeparator() + QString::fromLocal8Bit(original_path);
        check(!new_path.split(QDir::listSeparator()).contains(global_bin_path),
              "global-bin must be absent from the parent PATH before probing");
        qputenv("PATH", new_path.toLocal8Bit());

        PnpmGlobalAdapter adapter; // default runner -> real QProcess
        SnapshotInputs inputs;
        inputs.capture_id = "real-default-retry";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);

        // restore env
        const QByteArray path_during_run = qgetenv("PATH");
        qputenv("PATH", original_path);

        check(path_during_run == new_path.toLocal8Bit(), "adapter must not mutate the parent PATH");
        check(snap.state == SnapshotState::complete, "real-default retry should be complete");
        check(snap.errors.empty(), "real-default retry should not error");
        check(snap.instances.size() == 1, "real-default retry should expose one instance");
        check(snap.instances[0].version.descriptor.raw == "4.17.21", "version should stay opaque");
        check(snap.instances[0].identity.install_root == isolatedRoot.toStdString(), "install root should come from root output");

        QFile total_file(state_dir + QStringLiteral("/total"));
        check(total_file.open(QIODevice::ReadOnly), "total invocation counter must be readable");
        const int total = QString::fromUtf8(total_file.readAll()).trimmed().toInt();
        total_file.close();
        check(total == 4, "list and root must each retry exactly once");

        QFile list_file(state_dir + QStringLiteral("/list"));
        check(list_file.open(QIODevice::ReadOnly), "list invocation counter must be readable");
        const int list_count = QString::fromUtf8(list_file.readAll()).trimmed().toInt();
        list_file.close();
        check(list_count == 2, "list must be invoked exactly twice (fail then retry)");

        QFile root_file(state_dir + QStringLiteral("/root"));
        check(root_file.open(QIODevice::ReadOnly), "root invocation counter must be readable");
        const int root_count = QString::fromUtf8(root_file.readAll()).trimmed().toInt();
        root_file.close();
        check(root_count == 2, "root must be invoked exactly twice (fail then retry)");

        // parent PATH restored
        check(qgetenv("PATH") == original_path, "parent process PATH must be restored");

        std::cout << "PASS test_real_default_path_retry\n";
    }

    std::cout << "ALL TESTS PASSED\n";
    return 0;
}
