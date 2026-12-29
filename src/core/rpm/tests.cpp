#include "rpm_inventory_adapter.hpp"
#include "core_model.hpp"
#include "process_path.hpp"
#include "version_id.hpp"

#include <cassert>
#include <iostream>
#include <string>

#include <QTemporaryDir>
#include <QFile>
#include <QtGlobal>

using namespace ecosystem::core;
using namespace ecosystem::inventory::rpm;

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
    // --- Parser: valid output (5 fields) ---
    {
        const QString output =
            "bash\t0\t5.2.21\t1.el9\tx86_64\n"
            "coreutils\t0\t9.3\t1.el9\tx86_64\n";
        auto parsed = parse_rpm_query_output(output);
        check(parsed.ok, "valid parse ok");
        check(parsed.packages.size() == 2, "valid count");
        if (parsed.packages.size() == 2) {
            check(parsed.packages[0].name == "bash", "name 0");
            check(parsed.packages[0].epoch == "0", "epoch 0");
            check(parsed.packages[0].version == "5.2.21", "version 0");
            check(parsed.packages[0].release == "1.el9", "release 0");
            check(parsed.packages[0].architecture == "x86_64", "arch 0");
        }
    }

    // --- Parser: empty output is empty inventory ---
    {
        auto parsed = parse_rpm_query_output(QString{});
        check(parsed.ok, "empty ok");
        check(parsed.packages.empty(), "empty packages");
    }
    {
        auto parsed = parse_rpm_query_output(QString::fromStdString("   \n\n"));
        check(parsed.ok, "whitespace ok");
        check(parsed.packages.empty(), "whitespace packages");
    }

    // --- Parser: (none) epoch normalized to empty ---
    {
        const QString output = "pkg\t(none)\t1.0\t1.fc40\tx86_64\n";
        auto parsed = parse_rpm_query_output(output);
        check(parsed.ok, "none epoch ok");
        check(parsed.packages.size() == 1, "none epoch count");
        if (parsed.packages.size() == 1) {
            check(parsed.packages[0].epoch.empty(), "none epoch empty");
        }
    }

    // --- Parser: wrong field count ---
    {
        auto parsed = parse_rpm_query_output(QString::fromStdString("bash\t5.2.21\tx86_64\n"));
        check(!parsed.ok, "wrong field count rejected");
    }

    // --- Parser: empty required field ---
    {
        auto parsed = parse_rpm_query_output(QString::fromStdString("\t0\t5.2.21\t1.el9\tx86_64\n"));
        check(!parsed.ok, "empty name rejected");
    }
    {
        auto parsed = parse_rpm_query_output(QString::fromStdString("bash\t0\t\t1.el9\tx86_64\n"));
        check(!parsed.ok, "empty version rejected");
    }
    {
        auto parsed = parse_rpm_query_output(QString::fromStdString("bash\t0\t5.2.21\t1.el9\t\n"));
        check(!parsed.ok, "empty arch rejected");
    }

    // --- Adapter: unavailable runner (rpm not found) ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = false;
            r.std_err = "not found";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-u";
        inputs.generation = 1;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "unavailable state partial");
        check(snap.instances.empty(), "unavailable no instances");
        check(!snap.errors.empty(), "unavailable has error");
        check(snap.errors[0].code == SourceErrorCode::unavailable, "unavailable code");
    }

    // The default QProcess runner distinguishes a missing rpm CLI from other start failures.
    {
        QTemporaryDir emptyPath;
        check(emptyPath.isValid(), "empty PATH fixture is valid");
        PathGuard restorePath;
        check(qputenv("PATH", emptyPath.path().toLocal8Bit()), "install isolated empty PATH");

        const ProcessResult process = run_rpm_query(1000, 1024);
        check(process.executable_missing && !process.started,
              "default runner marks rpm missing when PATH has no executable");

        RpmInventoryAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "manager-missing";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial && snap.instances.empty(),
              "missing rpm is not reported as a successful empty inventory");
        check(snap.errors.size() == 1
                  && snap.errors.front().code == SourceErrorCode::manager_unavailable,
              "missing rpm maps to manager_unavailable");
    }

    // A named but non-executable CLI entry is a start failure, not a missing manager.
    {
        QTemporaryDir nonExecutablePath;
        check(nonExecutablePath.isValid(), "non-executable PATH fixture is valid");
        const QString executablePath = nonExecutablePath.filePath(QStringLiteral("rpm"));
        QFile entry(executablePath);
        check(entry.open(QIODevice::WriteOnly), "create non-executable rpm path entry");
        entry.write("fixture");
        entry.close();
        check(entry.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner),
              "remove execute permission from rpm path entry");
        check(ecosystem::core::program_path_entry_exists(QStringLiteral("rpm"), nonExecutablePath.path()),
              "shared path check sees a present non-executable entry");

        PathGuard restorePath;
        check(qputenv("PATH", nonExecutablePath.path().toLocal8Bit()),
              "install non-executable rpm PATH");
        const ProcessResult process = run_rpm_query(1000, 1024);
        check(!process.started && !process.executable_missing,
              "default runner preserves non-executable entry as a start failure");

        RpmInventoryAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "non-executable-manager";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial && snap.instances.empty(),
              "non-executable rpm does not produce a successful empty inventory");
        check(snap.errors.size() == 1
                  && snap.errors.front().code == SourceErrorCode::unavailable,
              "non-executable rpm maps to unavailable rather than manager_unavailable");
    }

    // The default QProcess runner executes a private synthetic rpm binary.
    {
        QTemporaryDir fakeBin;
        check(fakeBin.isValid(), "fake rpm directory is valid");
        const QString executablePath = fakeBin.filePath(QStringLiteral("rpm"));
        QFile executable(executablePath);
        check(executable.open(QIODevice::WriteOnly), "open fake rpm executable");
        executable.write("#!/bin/sh\nprintf 'bash\\t0\\t5.2\\t1.fc\\tx86_64\\n'\n");
        executable.close();
        check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner), "make fake rpm executable");

        PathGuard restorePath;
        check(qputenv("PATH", fakeBin.path().toLocal8Bit()), "install fake rpm PATH");
        RpmInventoryAdapter adapter;
        SnapshotInputs inputs;
        inputs.capture_id = "default-fake-runner";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete && snap.instances.size() == 1,
              "default runner parses the private rpm executable output");
        if (!snap.instances.empty())
            check(snap.instances.front().software_id.value == "bash",
                  "default runner preserves fake rpm package identity");
    }

    // --- Adapter: timeout ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = true;
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-t";
        inputs.generation = 2;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "timeout state partial");
        check(snap.errors[0].code == SourceErrorCode::unavailable, "timeout code");
    }

    // --- Adapter: output truncated ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.output_truncated = true;
            r.std_out = "bash\t0\t5.2.21\t1.el9\tx86_64\n";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-o";
        inputs.generation = 3;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "truncated state partial");
        check(snap.errors[0].code == SourceErrorCode::malformed_data, "truncated code");
    }

    // --- Adapter: nonzero exit ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 1;
            r.std_err = "boom";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-e";
        inputs.generation = 4;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "exit state partial");
        check(snap.errors[0].code == SourceErrorCode::unavailable, "exit code");
    }

    // --- Adapter: parse failure via runner ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "not a valid row\n";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-p";
        inputs.generation = 5;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::partial, "parse state partial");
        check(snap.errors[0].code == SourceErrorCode::malformed_data, "parse code");
    }

    // --- Adapter: successful empty output (success with zero packages) ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-empty";
        inputs.generation = 6;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "empty success state complete");
        check(snap.instances.empty(), "empty success no instances");
        check(snap.errors.empty(), "empty success no errors");
    }

    // --- Adapter: successful discovery, identity & EVR ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "foo\t0\t1.0.0\t1.fc40\tnoarch\n";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 3;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "valid state");
        check(snap.instances.size() == 1, "one instance");
        if (snap.instances.size() == 1) {
            check(snap.instances[0].software_id.value == "foo", "software id");
            check(snap.instances[0].version.descriptor.raw == "0:1.0.0-1.fc40", "version raw");
            check(snap.capture_id == "c" && snap.generation == 3, "snapshot meta");
            check(snap.source_id == "rpm-query", "source id");
        }
    }

    // --- Adapter: (none) epoch produces EVR without leading separator ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "pkg\t(none)\t1.0\t1.fc40\tx86_64\n";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "none epoch state");
        check(snap.instances.size() == 1, "none epoch count");
        if (snap.instances.size() == 1) {
            check(snap.instances[0].version.descriptor.raw == "1.0-1.fc40", "none epoch evr");
        }
    }

    // --- Adapter: parallel installs distinct ids ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "pkg\t1\t2.0\t3.fc40\tx86_64\n"
                        "pkg\t0\t1.0\t1.fc40\tx86_64\n";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
        SnapshotInputs inputs;
        auto snap = adapter.discover_instances(inputs);
        check(snap.state == SnapshotState::complete, "parallel state");
        check(snap.instances.size() == 2, "parallel count");
        if (snap.instances.size() == 2) {
            check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value,
                  "different NEVRA => different instance id");
            check(snap.instances[0].version.descriptor.raw == "1:2.0-3.fc40", "parallel evr 0");
            check(snap.instances[1].version.descriptor.raw == "0:1.0-1.fc40", "parallel evr 1");
        }
    }

    // --- Adapter: exact duplicate rejected ---
    {
        ProcessRunner runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "pkg\t0\t1.0\t1.fc40\tx86_64\n"
                        "pkg\t0\t1.0\t1.fc40\tx86_64\n";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 1000, 1024);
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
        RpmInventoryAdapter adapter(runner, 1000, 1024);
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
            ProcessResult r;
            r.started = true;
            r.timed_out = false;
            r.exit_code = 0;
            r.std_out = "";
            return r;
        };
        RpmInventoryAdapter adapter(runner, 999999, 999999999);
        SnapshotInputs inputs;
        inputs.capture_id = "cap-cmd";
        inputs.generation = 9;
        auto snap = adapter.discover_instances(inputs);
        check(captured_program == QStringLiteral("rpm"), "runner program is rpm");
        check(captured_args.size() == 3, "runner arg count");
        if (captured_args.size() == 3) {
            check(captured_args[0] == QStringLiteral("-qa"), "runner arg 0");
            check(captured_args[1] == QStringLiteral("--queryformat"), "runner arg 1");
            check(captured_args[2] == QStringLiteral(R"(%{NAME}\t%{EPOCH}\t%{VERSION}\t%{RELEASE}\t%{ARCH}\n)"),
                  "runner arg 2");
        }
        check(captured_timeout == 30000, "runner timeout clamped upper");
        check(captured_output == 16 * 1024 * 1024, "runner output clamped upper");
        check(snap.state == SnapshotState::complete, "cmd scan completes");
        check(snap.instances.empty(), "cmd scan empty inventory");
        check(snap.errors.empty(), "cmd scan no errors");
    }

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "rpm adapter tests passed\n";
    return 0;
}
