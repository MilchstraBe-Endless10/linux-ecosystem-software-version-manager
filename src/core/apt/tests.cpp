#include "dpkg_adapter.hpp"
#include "core_model.hpp"
#include "version_id.hpp"

#include <cassert>
#include <iostream>
#include <string>

#include <QTemporaryDir>
#include <QFile>
#include <QtGlobal>

using namespace ecosystem::core;
using namespace ecosystem::inventory::dpkg;

namespace {
int failures = 0;
void check(bool cond, const std::string &msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++failures;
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
} // namespace

int main() {
    // --- Parser: valid output ---
    {
        const QString output =
            "bash\tamd64\t5.2.15-2+b1\tii \n"
            "coreutils\tamd64\t9.4-2\tii \n";
        auto parsed = parse_dpkg_query_output(output);
        check(parsed.ok, "valid parse ok");
        check(parsed.packages.size() == 2, "valid count");
        if (parsed.packages.size() == 2) {
            check(parsed.packages[0].name == "bash", "name 0");
            check(parsed.packages[0].architecture == "amd64", "arch 0");
            check(parsed.packages[0].version == "5.2.15-2+b1", "version 0");
            check(parsed.packages[0].status == "ii", "status 0");
        }
    }

    // --- Parser: empty output ---
    {
        auto parsed = parse_dpkg_query_output(QString{});
        check(parsed.ok, "empty ok");
        check(parsed.packages.empty(), "empty packages");
    }
    {
        auto parsed = parse_dpkg_query_output(QString::fromStdString("   \n\n"));
        check(parsed.ok, "whitespace ok");
        check(parsed.packages.empty(), "whitespace packages");
    }

    // --- Parser: non-installed rows filtered ---
    {
        const QString output = "removedpkg\tamd64\t1.0\trc \n";
        auto parsed = parse_dpkg_query_output(output);
        check(parsed.ok, "removed parse ok");
        check(parsed.packages.empty(), "removed filtered");
    }

    // --- Parser: wrong field count ---
    {
        auto parsed = parse_dpkg_query_output(QString::fromStdString("bash\tamd64\t5.2.15\n"));
        check(!parsed.ok, "wrong field count rejected");
    }

    // --- Parser: empty required field ---
    {
        auto parsed = parse_dpkg_query_output(QString::fromStdString("\tamd64\t1.0\tii \n"));
        check(!parsed.ok, "empty name rejected");
    }
    {
        auto parsed = parse_dpkg_query_output(QString::fromStdString("bash\t\t1.0\tii \n"));
        check(!parsed.ok, "empty arch rejected");
    }
    {
        auto parsed = parse_dpkg_query_output(QString::fromStdString("bash\tamd64\t\tii \n"));
        check(!parsed.ok, "empty version rejected");
    }

    // --- Adapter: unavailable ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = false; r.std_err = "not found"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "u"; inputs.generation = 1;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "unavailable partial");
        check(snap.instances.empty(), "unavailable no instances");
        check(!snap.errors.empty() && snap.errors[0].code == SourceErrorCode::unavailable, "unavailable code");
    }

    // The default QProcess runner distinguishes a missing dpkg-query CLI.
    {
        QTemporaryDir emptyPath;
        check(emptyPath.isValid(), "empty PATH fixture is valid");
        PathGuard restorePath;
        check(qputenv("PATH", emptyPath.path().toLocal8Bit()), "install isolated empty PATH");

        const ProcessResult process = run_dpkg_query(1000, 1024);
        check(process.executable_missing && !process.started,
              "default runner marks dpkg-query missing when PATH has no executable");

        DpkgInventoryAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "manager-missing";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial && snap.instances.empty(),
              "missing dpkg-query is not a successful empty inventory");
        check(snap.errors.size() == 1
                  && snap.errors.front().code == SourceErrorCode::manager_unavailable,
              "missing dpkg-query maps to manager_unavailable");
    }

    // The default QProcess runner executes a private synthetic dpkg-query binary.
    {
        QTemporaryDir fakeBin;
        check(fakeBin.isValid(), "fake dpkg-query directory is valid");
        const QString executablePath = fakeBin.filePath(QStringLiteral("dpkg-query"));
        QFile executable(executablePath);
        check(executable.open(QIODevice::WriteOnly), "open fake dpkg-query executable");
        executable.write("#!/bin/sh\nprintf 'bash\\tamd64\\t5.2-1\\tii\\n'\n");
        executable.close();
        check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner), "make fake dpkg-query executable");

        PathGuard restorePath;
        check(qputenv("PATH", fakeBin.path().toLocal8Bit()), "install fake dpkg-query PATH");
        DpkgInventoryAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "default-fake-runner";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete && snap.instances.size() == 1,
              "default runner parses the private dpkg-query executable output");
        if (!snap.instances.empty())
            check(snap.instances.front().software_id.value == "bash",
                  "default runner preserves fake dpkg package identity");
    }

    // --- Adapter: timeout ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.timed_out = true; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "t"; inputs.generation = 2;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "timeout partial");
        check(snap.errors[0].code == SourceErrorCode::unavailable, "timeout code");
    }

    // --- Adapter: truncated ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0; r.output_truncated = true;
            r.std_out = "bash\tamd64\t1.0\tii \n"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "o"; inputs.generation = 3;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "truncated partial");
        check(snap.errors[0].code == SourceErrorCode::malformed_data, "truncated code");
    }

    // --- Adapter: nonzero exit ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 1; r.std_err = "boom"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "e"; inputs.generation = 4;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "exit partial");
        check(snap.errors[0].code == SourceErrorCode::unavailable, "exit code");
    }

    // --- Adapter: parse failure ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0; r.std_out = "not a row\n"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "p"; inputs.generation = 5;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "parse partial");
        check(snap.errors[0].code == SourceErrorCode::malformed_data, "parse code");
    }

    // --- Adapter: success empty ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0; r.std_out = ""; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "empty"; inputs.generation = 6;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "empty success complete");
        check(snap.instances.empty(), "empty success no instances");
        check(snap.errors.empty(), "empty success no errors");
    }

    // --- Adapter: success with identity/version opaque ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0;
            r.std_out = "foo\tamd64\t1.2.3-1\tii \n"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs; inputs.capture_id = "c"; inputs.generation = 3;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "valid state");
        check(snap.instances.size() == 1, "one instance");
        if (snap.instances.size() == 1) {
            check(snap.instances[0].software_id.value == "foo", "software id");
            check(snap.instances[0].version.descriptor.raw == "1.2.3-1", "version raw");
            check(snap.source_id == "dpkg-query", "source id");
        }
    }

    // --- Adapter: version/status changes keep instance_id stable ---
    {
        auto run = [](const std::string &version, const std::string &status) {
            ProcessRunner runner = [version, status](const QString &, const QStringList &, int, int) {
                ProcessResult r; r.started = true; r.exit_code = 0;
                r.std_out = QString::fromStdString("pkg\tamd64\t" + version + "\t" + status + " \n");
                return r;
            };
            DpkgInventoryAdapter adapter(runner, 1000, 1024);
            SnapshotInputs inputs;
            return adapter.discover_instances(inputs);
        };
        auto snap1 = run("1.0", "ii");
        auto snap2 = run("2.0", "ii");
        auto snap3 = run("1.0", "hi");
        check(snap1.instances.size() == 1, "stable id instance 1");
        check(snap2.instances.size() == 1, "stable id instance 2");
        check(snap3.instances.size() == 1, "stable id instance 3");
        if (snap1.instances.size() == 1 && snap2.instances.size() == 1 && snap3.instances.size() == 1) {
            check(snap1.instances[0].instance_id.value == snap2.instances[0].instance_id.value,
                  "version change same instance_id");
            check(snap1.instances[0].instance_id.value == snap3.instances[0].instance_id.value,
                  "status change same instance_id");
            check(snap1.instances[0].version.descriptor.raw == "1.0", "version retained 1");
            check(snap2.instances[0].version.descriptor.raw == "2.0", "version retained 2");
        }
    }

    // --- Adapter: different architecture remains different instance ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0;
            r.std_out = "pkg\tamd64\t1.0\tii \npkg\ti386\t2.0\tii \n"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        auto snap = adapter.discover_instances(inputs);
        check(snap.instances.size() == 2, "arch distinct count 2");
        if (snap.instances.size() == 2) {
            check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value,
                  "different arch different instance_id");
        }
    }


    // --- Adapter: exact duplicate rejected ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0;
            r.std_out = "pkg\tamd64\t1.0\tii \npkg\tamd64\t1.0\tii \n"; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "duplicate state");
        check(snap.instances.size() == 1, "duplicate keeps first");
        check(!snap.errors.empty(), "duplicate error present");
    }

    // --- Adapter: discover_candidates empty complete ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r; r.started = true; r.exit_code = 0; r.std_out = ""; return r;
        };
        DpkgInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        auto snap = adapter.discover_candidates(inputs);
        check(snap.candidates.empty(), "no candidates");
        check(snap.state == SnapshotState::complete, "candidates complete");
    }

    // --- Adapter: runner receives exact read-only command ---
    {
        QString captured_program;
        QStringList captured_args;
        int captured_timeout = 0;
        int captured_output = 0;
        ProcessRunner runner = [&](const QString &program, const QStringList &arguments,
                                   int timeout_ms, int max_output_bytes) {
            captured_program = program;
            captured_args = arguments;
            captured_timeout = timeout_ms;
            captured_output = max_output_bytes;
            ProcessResult r; r.started = true; r.exit_code = 0; r.std_out = ""; return r;
        };
        DpkgInventoryAdapter adapter(runner, 999999, 999999999);
        SnapshotInputs inputs; inputs.capture_id = "cmd"; inputs.generation = 9;
        auto snap = adapter.discover_instances(inputs);
        check(captured_program == QStringLiteral("dpkg-query"), "runner program");
        check(captured_args.size() == 2, "runner arg count");
        if (captured_args.size() == 2) {
            check(captured_args[0] == QStringLiteral("-W"), "runner arg 0");
            check(captured_args[1] == QStringLiteral(R"(-f=${binary:Package}\t${Architecture}\t${Version}\t${db:Status-Abbrev}\n)"),
                  "runner arg 1");
        }
        check(captured_timeout == 30000, "timeout clamped");
        check(captured_output == 16 * 1024 * 1024, "output clamped");
        check(snap.state == SnapshotState::complete, "cmd scan complete");
    }

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "dpkg adapter tests passed\n";
    return 0;
}
