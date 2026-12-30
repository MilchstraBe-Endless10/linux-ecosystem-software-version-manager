#include "bun_global_adapter.hpp"

#include "core_model.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include <QDir>
#include <QTemporaryDir>
#include <QFile>
#include <QtGlobal>

using namespace ecosystem::inventory::bun_global;
using namespace ecosystem::core;

static QString isolated_install_root(const QString &name = QStringLiteral("root"))
{
    static QTemporaryDir roots;
    const QString path = roots.filePath(name);
    QDir().mkpath(path);
    return path;
}

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        std::exit(1);
    }
}

struct PathGuard {
    bool had_path = qEnvironmentVariableIsSet("PATH");
    QByteArray original_path = qgetenv("PATH");
    ~PathGuard() {
        if (had_path)
            qputenv("PATH", original_path);
        else
            qunsetenv("PATH");
    }
};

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

int main()
{
    // successful multiple + scoped
    {
        const QString bunRoot = isolated_install_root(QStringLiteral("multiple"));
        const std::string output = bunRoot.toStdString() + " (2 installed)\n"
                                   "├── typescript@5.0.4\n"
                                   "└── @types/node@20.10.0\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "ok";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "successful bun result should be complete");
        check(snap.errors.empty(), "successful bun result should not error");
        check(snap.instances.size() == 2, "successful bun result should expose two instances");
        // sorted? order preserved
        check(snap.instances[0].software_id.value == "typescript", "first software id");
        check(snap.instances[0].version.descriptor.raw == "5.0.4", "version opaque");
        check(snap.instances[0].identity.manager == "bun", "manager bun");
        check(snap.instances[0].identity.install_root == bunRoot.toStdString(), "root preserved");
        check(snap.instances[0].identity.package_id == "typescript", "package_id");
        check(snap.instances[1].software_id.value == "@types/node", "scoped software id");
        check(snap.instances[1].version.descriptor.raw == "20.10.0", "scoped version");
        // command args recorded via separate test below
        std::cout << "PASS test_successful_multiple_scoped\n";
    }

    // command arguments
    {
        std::vector<RecordedCall> calls;
        const std::string output = isolated_install_root(QStringLiteral("args")).toStdString() + " (1 installed)\n└── a@1.0.0\n";
        auto runner = [&calls, output](const QString &program, const QStringList &arguments, int, int) {
            calls.push_back({program, arguments});
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "args";
        inputs.generation = 1;
        adapter.discover_instances(inputs);
        check(calls.size() == 1, "bun should invoke one command");
        check(calls[0].program == QStringLiteral("bun"), "bun executable");
        check(calls[0].arguments.size() == 3, "three args");
        check(calls[0].arguments[0] == QStringLiteral("pm"), "first arg pm");
        check(calls[0].arguments[1] == QStringLiteral("ls"), "second arg ls");
        check(calls[0].arguments[2] == QStringLiteral("--global"), "third arg --global");
        std::cout << "PASS test_command_arguments\n";
    }

    // empty list
    {
        const std::string output = isolated_install_root(QStringLiteral("empty")).toStdString() + " (0 installed)\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "empty";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "empty list should be complete");
        check(snap.instances.empty(), "empty list no instances");
        std::cout << "PASS test_empty_list\n";
    }

    // count mismatch
    {
        const std::string output = isolated_install_root(QStringLiteral("count-mismatch")).toStdString() + " (2 installed)\n└── a@1.0.0\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "mismatch";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "count mismatch should be partial");
        check(!snap.errors.empty(), "count mismatch should error");
        check(snap.instances.size() == 1, "retained safe record");
        std::cout << "PASS test_count_mismatch\n";
    }

    // malformed/unknown row
    {
        const std::string output = isolated_install_root(QStringLiteral("malformed-row")).toStdString() + " (2 installed)\n└── a@1.0.0\nthis is not a package\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "malformed";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "malformed row should be partial");
        check(!snap.errors.empty(), "malformed row should error");
        check(snap.instances.size() == 1, "safe record retained");
        std::cout << "PASS test_malformed_row\n";
    }

    // duplicate identity
    {
        const std::string output = isolated_install_root(QStringLiteral("duplicate-rows")).toStdString() + " (2 installed)\n└── a@1.0.0\n└── a@2.0.0\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "dup";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "duplicate should be partial");
        check(!snap.errors.empty(), "duplicate should error");
        check(snap.instances.size() == 1, "first record retained");
        std::cout << "PASS test_duplicate_identity\n";
    }

    // scoped split at final @
    {
        const std::string output = isolated_install_root(QStringLiteral("scoped")).toStdString() + " (1 installed)\n└── @scope/pkg@1.2.3\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "scoped";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "scoped should be complete");
        check(snap.instances.size() == 1, "one instance");
        check(snap.instances[0].software_id.value == "@scope/pkg", "scoped name");
        check(snap.instances[0].version.descriptor.raw == "1.2.3", "scoped version");
        std::cout << "PASS test_scoped_split\n";
    }

    // start failure
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            return make_result(false, false, false, -1, "", "start failed");
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "startfail";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "start failure partial");
        check(snap.instances.empty(), "no instances");
        check(!snap.errors.empty(), "error present");
        check(snap.errors.front().code == SourceErrorCode::unavailable,
              "ordinary process start failure remains unavailable");
        std::cout << "PASS test_start_failure\n";
    }

    // The default QProcess runner distinguishes a missing Bun CLI.
    {
        QTemporaryDir emptyPath;
        check(emptyPath.isValid(), "empty PATH fixture is valid");
        PathGuard restorePath;
        check(qputenv("PATH", emptyPath.path().toLocal8Bit()), "install isolated empty PATH");

        const ProcessResult process = BunGlobalAdapter::run_bun_pm_ls(1000, 1024);
        check(process.executable_missing && !process.started,
              "default runner marks bun missing when PATH has no executable");

        BunGlobalAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "manager-missing";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial && snap.instances.empty(),
              "missing Bun is not a successful empty inventory");
        check(snap.errors.size() == 1
                  && snap.errors.front().code == SourceErrorCode::manager_unavailable,
              "missing Bun maps to manager_unavailable");
    }

    // The default QProcess runner executes a private synthetic Bun binary.
    {
        QTemporaryDir fakeBin;
        check(fakeBin.isValid(), "fake Bun directory is valid");
        const QString executablePath = fakeBin.filePath(QStringLiteral("bun"));
        const QString bunRoot = isolated_install_root(QStringLiteral("default-fake-runner"));
        QFile executable(executablePath);
        check(executable.open(QIODevice::WriteOnly), "open fake Bun executable");
        executable.write(QByteArrayLiteral("#!/bin/sh\nprintf '")
                         + QFile::encodeName(bunRoot)
                         + QByteArrayLiteral(" (1 installed)\\n└── fixture@1.2.3\\n'\n"));
        executable.close();
        check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner), "make fake Bun executable");

        PathGuard restorePath;
        check(qputenv("PATH", fakeBin.path().toLocal8Bit()), "install fake Bun PATH");
        BunGlobalAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "default-fake-runner";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete && snap.instances.size() == 1,
              "default runner parses the private Bun executable output");
        if (!snap.instances.empty())
            check(snap.instances.front().software_id.value == "fixture",
                  "default runner preserves fake Bun package identity");
    }

    // nonzero exit
    {
        const std::string output = isolated_install_root(QStringLiteral("nonzero")).toStdString() + " (1 installed)\n└── a@1.0.0\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 1, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "nonzero";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "nonzero partial");
        check(!snap.errors.empty(), "nonzero error");
        check(snap.instances.size() == 1, "retained safe record");
        std::cout << "PASS test_nonzero_exit\n";
    }

    // timeout
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            return make_result(true, true, false, 0, "");
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "timeout";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "timeout partial");
        check(snap.instances.empty(), "no instances");
        std::cout << "PASS test_timeout\n";
    }

    // truncation
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            return make_result(true, false, true, 0, "");
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "trunc";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "truncation partial");
        check(snap.instances.empty(), "no instances");
        std::cout << "PASS test_truncation\n";
    }

    // fixture constructor
    {
        const std::string output = isolated_install_root(QStringLiteral("fixture")).toStdString() + " (1 installed)\n└── zod@3.21.4\n";
        BunGlobalAdapter adapter(output);
        SnapshotInputs inputs;
        inputs.capture_id = "fixture";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "fixture complete");
        check(snap.instances.size() == 1, "fixture one");
        check(snap.instances[0].software_id.value == "zod", "fixture name");
        std::cout << "PASS test_fixture_constructor\n";
    }

    {
        BunGlobalAdapter adapter([](const QString &, const QStringList &, int, int) {
            auto result = make_result(true, false, false, 1, "");
            result.std_err = QStringLiteral("error: No package.json was found for directory \"/private/path\"\n");
            return result;
        });
        const auto snap = adapter.discover_instances({});
        check(snap.state == SnapshotState::complete && snap.instances.empty(),
              "uninitialized Bun global root is an empty complete inventory");
        check(snap.errors.empty(),
              "missing global manifest is not reported as a source failure or private path");
        std::cout << "PASS test_missing_global_manifest_is_empty\n";
    }

    // missing root/count header
    {
        const std::string output = "no header here\n└── a@1.0.0\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "noheader";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "missing header partial");
        check(snap.instances.empty(), "no instances");
        std::cout << "PASS test_missing_header\n";
    }

    // text after the installed-count suffix is not part of the Bun header
    {
        const std::string output = isolated_install_root(QStringLiteral("malformed-header")).toStdString() + " (1 installed) trailing\n"
                                   "└── a@1.0.0\n";
        auto runner = [output](const QString &, const QStringList &, int, int) {
            return make_result(true, false, false, 0, output);
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "malformed-header-suffix";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "malformed header suffix should be partial");
        check(snap.instances.empty(), "malformed header must not emit identities");
        check(!snap.errors.empty(), "malformed header should carry an error");
        std::cout << "PASS test_malformed_header_suffix\n";
    }

    // candidates remain unqueried until update checks are implemented
    {
        bool runnerCalled = false;
        auto runner = [&runnerCalled](const QString &, const QStringList &, int, int) {
            runnerCalled = true;
            return make_result(false, false, false, -1, "");
        };
        BunGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "candidates";
        inputs.generation = 3;
        const auto snap = adapter.discover_candidates(inputs);
        check(snap.source_id == "bun-global", "candidate source id");
        check(snap.capture_id == "candidates", "candidate capture id");
        check(snap.generation == 3, "candidate generation");
        check(snap.state == SnapshotState::complete, "empty candidate scan is complete");
        check(snap.candidates.empty(), "Bun candidates remain empty until checked");
        check(snap.errors.empty(), "empty candidate scan has no errors");
        check(!runnerCalled, "candidate discovery does not invoke Bun");
        std::cout << "PASS test_candidates_unchecked\n";
    }

    // identity version not part of identity: different versions same name/root produce same?
    // We don't test instance_id equality across versions here; just ensure version raw preserved.
    std::cout << "ALL TESTS PASSED\n";
    return 0;
}
