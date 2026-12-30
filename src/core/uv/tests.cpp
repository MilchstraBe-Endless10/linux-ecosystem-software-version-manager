#include "uv_adapter.hpp"

#include <cassert>
#include <cstdlib>
#include <iostream>
#include <string>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QTemporaryDir>
#include <QTextStream>

using ecosystem::inventory::uv::ParseResult;
using ecosystem::inventory::uv::ProcessResult;
using ecosystem::inventory::uv::UvAdapter;
using ecosystem::inventory::uv::run_uv_tool_list;
using ecosystem::inventory::uv::run_uv_tool_list_outdated;

static void check(bool cond, const char *msg)
{
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

int main()
{
    // Valid rows with paths containing spaces.
    {
        const QString output = QString::fromStdString(
            "ruff v0.5.0 (/home/user/.local/share/uv/tools/ruff with space)\n"
            "- /home/user/.local/bin/ruff\n"
            "- /home/user/.local/bin/ruff-lsp\n"
            "black v24.4.2 (/opt/uv tools/black (alt))\n"
            "- /opt/bin/black\n");
        const ParseResult parsed = UvAdapter::parse(output);
        check(parsed.ok, "valid parse ok");
        check(parsed.rows.size() == 2, "two rows");
        check(parsed.rows[0].name == "ruff", "name 0");
        check(parsed.rows[0].version == "0.5.0", "version 0");
        check(parsed.rows[0].install_dir == "/home/user/.local/share/uv/tools/ruff with space", "install dir spaces");
        check(parsed.rows[0].executables.size() == 2, "two executables");
        check(parsed.rows[0].executables[0] == "/home/user/.local/bin/ruff", "exec 0");
        check(parsed.rows[1].name == "black", "name 1");
        check(parsed.rows[1].install_dir == "/opt/uv tools/black (alt)", "install dir with parentheses");
    }
    {
        const ParseResult parsed = UvAdapter::parse(QString::fromStdString(
            "browser-use v0.13.11 [latest: 0.13.14]\n"
            "headroom-ai v0.40.0 [required: ==0.40.0] [extras: mcp]\n"));
        check(parsed.ok && parsed.rows.size() == 2, "outdated and constrained rows parse");
        check(parsed.rows[0].latest_version == "0.13.14", "latest candidate parsed");
        check(parsed.rows[1].version_specifier == "==0.40.0", "exact version pin parsed");
    }

    // Empty inventory.
    {
        const ParseResult parsed = UvAdapter::parse(QString{});
        check(parsed.ok, "empty ok");
        check(parsed.rows.empty(), "empty rows");
    }
    {
        const ParseResult parsed = UvAdapter::parse(QString::fromStdString("   \n\n"));
        check(parsed.ok, "whitespace-only ok");
        check(parsed.rows.empty(), "whitespace rows");
    }

    // Malformed: entrypoint without header.
    {
        const ParseResult parsed = UvAdapter::parse(QString::fromStdString("- /bin/foo\n"));
        check(!parsed.ok, "malformed entrypoint rejected");
    }
    // Malformed: missing version.
    {
        const ParseResult parsed = UvAdapter::parse(QString::fromStdString("foo\n"));
        check(!parsed.ok, "missing version rejected");
    }
    // Malformed: row field count / partial (empty version).
    {
        const ParseResult parsed = UvAdapter::parse(QString::fromStdString("foo v\n"));
        check(!parsed.ok, "empty version rejected");
    }

    // Partial row: tool with no executables is still valid.
    {
        const ParseResult parsed = UvAdapter::parse(QString::fromStdString("foo v1.0.0 (/tmp/foo)\n"));
        check(parsed.ok, "no-exec ok");
        check(parsed.rows.size() == 1, "one row");
        check(parsed.rows[0].executables.empty(), "no executables");
    }

    // Unavailable executable via runner.
    {
        UvAdapter adapter([](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = false;
            r.std_err = QStringLiteral("not found");
            return r;
        });
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::partial, "unavailable partial");
        check(snap.instances.empty(), "no instances");
        check(!snap.errors.empty(), "error present");
    }

    // Timeout.
    {
        UvAdapter adapter([](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.timed_out = true;
            return r;
        });
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::partial, "timeout partial");
        check(snap.instances.empty(), "timeout no instances");
    }

    // Nonzero exit.
    {
        UvAdapter adapter([](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.exit_code = 2;
            r.std_err = QStringLiteral("boom");
            return r;
        });
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::partial, "nonzero partial");
        check(snap.instances.empty(), "nonzero no instances");
    }

    // Truncated output is rejected instead of parsing an incomplete inventory.
    {
        UvAdapter adapter([](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = true;
            r.exit_code = 0;
            r.output_truncated = true;
            r.std_out = QString::fromStdString("foo v1.0.0");
            return r;
        });
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::partial, "truncated partial");
        check(snap.instances.empty(), "truncated no instances");
    }

    // Valid adapter path with runner returning good output.
    {
        UvAdapter adapter([](const QString &program, const QStringList &arguments, int, int) {
            check(program == QStringLiteral("uv"), "uv command name");
            check(arguments == QStringList({QStringLiteral("tool"), QStringLiteral("list"),
                                            QStringLiteral("--show-paths"),
                                            QStringLiteral("--show-version-specifiers"),
                                            QStringLiteral("--color"), QStringLiteral("never")}),
                  "read-only args");
            ProcessResult r;
            r.started = true;
            r.exit_code = 0;
            r.std_out = QString::fromStdString(
                "foo v1.0.0 [required: ==1.0.0] (/tmp/foo)\n- /tmp/bin/foo\n");
            return r;
        });
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 7;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::complete, "valid state");
        check(snap.instances.size() == 1, "one instance");
        check(snap.instances[0].software_id.value == "foo", "software id");
        check(snap.instances[0].version.descriptor.raw == "1.0.0", "version raw");
        check(snap.instances[0].version.version_specifier == "==1.0.0",
              "installed version constraint retained");
        check(snap.capture_id == "c" && snap.generation == 7, "snapshot meta");
    }

    std::cout << "uv adapter tests passed\n";
    // Regression: successful empty inventory may write "No tools installed" to stderr.
    // The process channel must keep stderr separate from stdout.
    {
        QTemporaryDir tempDir;
        check(tempDir.isValid(), "temp dir");
        const QString fakeUvPath = tempDir.path() + QStringLiteral("/uv");
        QFile fakeUv(fakeUvPath);
        check(fakeUv.open(QIODevice::WriteOnly | QIODevice::Text), "fake uv open");
        QTextStream stream(&fakeUv);
        stream << "#!/bin/sh\n";
        stream << "echo 'No tools installed' >&2\n";
        stream << "exit 0\n";
        fakeUv.close();
        QFile::setPermissions(fakeUvPath, QFile::ExeOwner | QFile::ReadOwner | QFile::WriteOwner |
                                           QFile::ExeGroup | QFile::ReadGroup |
                                           QFile::ExeOther | QFile::ReadOther);

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", (tempDir.path() + QStringLiteral(":") + QString::fromLocal8Bit(oldPath)).toLocal8Bit());

        const ProcessResult result = run_uv_tool_list(5000, 1024 * 1024);
        check(result.started, "fake uv started");
                check(result.exit_code == 0, "fake uv success");
        check(result.exit_code == 0, "fake uv success");
        check(result.std_out.trimmed().isEmpty(), "stdout empty on empty inventory");
        check(result.std_err.contains(QStringLiteral("No tools installed")), "stderr preserved");

        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "c";
        inputs.generation = 3;
        UvAdapter adapter;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::complete, "empty inventory complete");
        check(snap.instances.empty(), "empty inventory no instances");

        qputenv("PATH", oldPath);
    }

    // Regression: stderr overflow must also count against the total byte budget.
    {
        QTemporaryDir tempDir;
        check(tempDir.isValid(), "temp dir for stderr overflow");
        const QString fakeUvPath = tempDir.path() + QStringLiteral("/uv");
        QFile fakeUv(fakeUvPath);
        check(fakeUv.open(QIODevice::WriteOnly | QIODevice::Text), "fake uv open for stderr overflow");
        QTextStream stream(&fakeUv);
        stream << "#!/bin/sh\n";
        stream << "head -c 1000 /dev/zero >&2\n";
        stream << "exit 0\n";
        fakeUv.close();
        QFile::setPermissions(fakeUvPath, QFile::ExeOwner | QFile::ReadOwner | QFile::WriteOwner |
                                           QFile::ExeGroup | QFile::ReadGroup |
                                           QFile::ExeOther | QFile::ReadOther);

        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", (tempDir.path() + QStringLiteral(":") + QString::fromLocal8Bit(oldPath)).toLocal8Bit());

        const int cap = 64;
        const ProcessResult result = run_uv_tool_list(5000, cap);
        check(result.started, "fake uv started for stderr overflow");
        check(result.output_truncated, "stderr overflow sets truncated");
        check(result.std_out.size() + result.std_err.size() <= cap,
              "combined stored bytes stay within cap");

        qputenv("PATH", oldPath);
    }

    // Exact-instance candidate checks isolate one uv tool and pin the public index.
    {
        QTemporaryDir tempDir;
        check(tempDir.isValid(), "candidate fixture temp dir");
        const QString installDir = tempDir.path() + QStringLiteral("/browser-use");
        check(QDir().mkpath(installDir + QStringLiteral("/bin")), "candidate fixture bin dir");
        check(QDir().mkpath(installDir + QStringLiteral("/lib")), "candidate fixture lib dir");
        QFile pyvenv(installDir + QStringLiteral("/pyvenv.cfg"));
        check(pyvenv.open(QIODevice::WriteOnly | QIODevice::Text), "candidate pyvenv fixture");
        pyvenv.write("version_info = 3.11.17\n");
        pyvenv.close();
        QFile receipt(installDir + QStringLiteral("/uv-receipt.toml"));
        check(receipt.open(QIODevice::WriteOnly | QIODevice::Text), "candidate receipt fixture");
        receipt.write("[tool]\nrequirements = [{ name = \"browser-use\" }]\n");
        receipt.close();

        QString installedOutput = QStringLiteral("browser-use v0.13.11 (%1)\n")
            .arg(installDir);
        UvAdapter inventoryAdapter([&](const QString &, const QStringList &, int, int) {
            ProcessResult process;
            process.started = true;
            process.exit_code = 0;
            process.std_out = installedOutput;
            return process;
        });
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "uv-candidate-test";
        inputs.generation = 2;
        const auto installed = inventoryAdapter.discover_instances(inputs);
        check(installed.instances.size() == 1, "candidate installed instance discovered");
        inputs.instances = installed.instances;
        QString isolatedToolsDir;
        int candidateRunnerCalls = 0;
        bool returnNoCandidate = false;
        UvAdapter candidateAdapter({}, 5000, 1024 * 1024, {QStringLiteral("browser-use")},
            [&](const QString &program, const QStringList &arguments,
                const QProcessEnvironment &environment, int, int) {
                ++candidateRunnerCalls;
                check(program == QStringLiteral("uv"), "candidate uses uv CLI");
                check(arguments == QStringList({QStringLiteral("tool"), QStringLiteral("list"),
                    QStringLiteral("--outdated"), QStringLiteral("--show-version-specifiers"),
                    QStringLiteral("--no-config"), QStringLiteral("--no-cache"),
                    QStringLiteral("--system-certs"), QStringLiteral("--color"),
                    QStringLiteral("never")}), "candidate argv is exact and read only");
                check(environment.value(QStringLiteral("UV_DEFAULT_INDEX"))
                      == QStringLiteral("https://pypi.org/simple"), "candidate index fixed");
                check(!environment.contains(QStringLiteral("UV_TEST_SECRET")),
                      "uv environment secrets removed");
                check(!environment.contains(QStringLiteral("PIP_INDEX_URL")),
                      "pip index override removed");
                check(!environment.contains(QStringLiteral("HTTPS_PROXY")),
                      "proxy override removed");
                isolatedToolsDir = environment.value(QStringLiteral("UV_TOOL_DIR"));
                const QDir isolated(isolatedToolsDir);
                check(isolated.entryList(QDir::Dirs | QDir::NoDotAndDotDot)
                      == QStringList{QStringLiteral("browser-use")},
                      "temporary tool dir contains only selected instance");
                check(QFile::exists(isolatedToolsDir
                      + QStringLiteral("/browser-use/uv-receipt.toml")),
                      "selected receipt copied into isolated tool dir");
                ProcessResult process;
                process.started = true;
                process.exit_code = 0;
                process.std_out = returnNoCandidate ? QString{}
                    : QStringLiteral("browser-use v0.13.11 [latest: 0.13.14]\n");
                return process;
            });
        const QByteArray oldUvSecret = qgetenv("UV_TEST_SECRET");
        const QByteArray oldPipIndex = qgetenv("PIP_INDEX_URL");
        const QByteArray oldProxy = qgetenv("HTTPS_PROXY");
        qputenv("UV_TEST_SECRET", "must-not-propagate");
        qputenv("PIP_INDEX_URL", "https://private.invalid/simple");
        qputenv("HTTPS_PROXY", "http://127.0.0.1:3128");
        const auto candidates = candidateAdapter.discover_candidates(inputs);
        oldUvSecret.isEmpty() ? qunsetenv("UV_TEST_SECRET") : qputenv("UV_TEST_SECRET", oldUvSecret);
        oldPipIndex.isEmpty() ? qunsetenv("PIP_INDEX_URL") : qputenv("PIP_INDEX_URL", oldPipIndex);
        oldProxy.isEmpty() ? qunsetenv("HTTPS_PROXY") : qputenv("HTTPS_PROXY", oldProxy);
        check(candidateRunnerCalls == 1, "one candidate query issued");
        check(candidates.candidates.size() == 1, "candidate returned");
        check(candidates.candidates.front().version.descriptor.raw == "0.13.14",
              "candidate version preserved");
        check(candidates.candidates.front().source_evidence.source_uri
              == "https://pypi.org/simple", "candidate source recorded");
        check(candidates.candidates.front().source_evidence.freshness
              == ecosystem::core::MetadataFreshness::unknown,
              "source freshness remains unknown");
        check(!QFileInfo::exists(isolatedToolsDir), "temporary uv tool dir cleaned");

        returnNoCandidate = true;
        const auto noCandidate = candidateAdapter.discover_candidates(inputs);
        check(candidateRunnerCalls == 2, "no-candidate check still sends one exact request");
        check(noCandidate.candidates.empty() && noCandidate.update_checks.size() == 1
                  && noCandidate.update_checks.front().status
                      == ecosystem::core::UpdateCheckStatus::no_candidate
                  && noCandidate.update_checks.front().request_attempted,
              "successful empty uv response is a queried no-candidate result");

        inputs.instances.front().version.version_specifier = "==0.13.11";
        candidateRunnerCalls = 0;
        const auto pinned = candidateAdapter.discover_candidates(inputs);
        check(candidateRunnerCalls == 0, "pinned uv tool is not queried");
        check(pinned.candidates.empty() && pinned.update_checks.size() == 1,
              "pinned tool remains without candidate");
        check(!pinned.update_checks.front().request_attempted
              && pinned.update_checks.front().status
                  == ecosystem::core::UpdateCheckStatus::unavailable
              && pinned.update_checks.front().reason
                  == ecosystem::core::UpdateCheckReason::not_attempted,
              "pin refusal is explicit and not a no-candidate result");
        check(pinned.errors.empty(),
              "a pinned tool is a per-instance condition and must not be reported as a source-level error");
    }

    // The production QProcess path uses one isolated tool and the exact argv.
    {
        QTemporaryDir tempDir;
        check(tempDir.isValid(), "default candidate runner temp dir");
        const QString installDir = tempDir.path() + QStringLiteral("/browser-use");
        const QString uvBin = tempDir.path() + QStringLiteral("/bin");
        check(QDir().mkpath(installDir + QStringLiteral("/bin")), "default fixture bin dir");
        check(QDir().mkpath(installDir + QStringLiteral("/lib")), "default fixture lib dir");
        check(QDir().mkpath(uvBin), "fake uv bin dir");
        QFile pyvenv(installDir + QStringLiteral("/pyvenv.cfg"));
        check(pyvenv.open(QIODevice::WriteOnly | QIODevice::Text), "default pyvenv fixture");
        pyvenv.write("version_info = 3.11.17\n");
        pyvenv.close();
        QFile receipt(installDir + QStringLiteral("/uv-receipt.toml"));
        check(receipt.open(QIODevice::WriteOnly | QIODevice::Text), "default receipt fixture");
        receipt.write("[tool]\nrequirements = [{ name = \"browser-use\" }]\n");
        receipt.close();
        const QString fakeUvPath = uvBin + QStringLiteral("/uv");
        QFile fakeUv(fakeUvPath);
        check(fakeUv.open(QIODevice::WriteOnly | QIODevice::Text), "fake candidate uv open");
        QTextStream stream(&fakeUv);
        stream << "#!/bin/sh\n";
        stream << "[ \"$#\" -eq 9 ] || exit 10\n";
        stream << "[ \"$1\" = tool ] && [ \"$2\" = list ] && [ \"$3\" = --outdated ] || exit 11\n";
        stream << "[ \"$UV_DEFAULT_INDEX\" = https://pypi.org/simple ] || exit 12\n";
        stream << "[ -f \"$UV_TOOL_DIR/browser-use/uv-receipt.toml\" ] || exit 13\n";
        stream << "[ -d \"$UV_TOOL_DIR/browser-use/bin\" ] || exit 14\n";
        stream << "for item in \"$UV_TOOL_DIR\"/*; do [ \"$item\" = \"$UV_TOOL_DIR/browser-use\" ] || exit 15; done\n";
        stream << "echo 'browser-use v0.13.11 [latest: 0.13.14]'\n";
        fakeUv.close();
        QFile::setPermissions(fakeUvPath, QFile::ExeOwner | QFile::ReadOwner | QFile::WriteOwner |
                                           QFile::ExeGroup | QFile::ReadGroup |
                                           QFile::ExeOther | QFile::ReadOther);
        const QByteArray oldPath = qgetenv("PATH");
        qputenv("PATH", (uvBin + QLatin1Char(':') + QString::fromLocal8Bit(oldPath)).toLocal8Bit());
        const ProcessResult result = run_uv_tool_list_outdated(
            QStringLiteral("browser-use"), installDir, 5000, 1024 * 1024);
        qputenv("PATH", oldPath);
        check(result.started && result.exit_code == 0, "default candidate QProcess succeeds");
        const ParseResult parsed = UvAdapter::parse(result.std_out);
        check(parsed.ok && parsed.rows.size() == 1
              && parsed.rows.front().latest_version == "0.13.14",
              "default candidate QProcess output parsed");
    }

    return 0;
}
