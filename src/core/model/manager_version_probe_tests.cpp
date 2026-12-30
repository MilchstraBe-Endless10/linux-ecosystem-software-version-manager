#include "manager_version_probe.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <array>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

using namespace ecosystem::core;

namespace {

int checks = 0;

void check(bool condition, const char *label)
{
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        std::exit(1);
    }
}

struct VersionFixture {
    const char *manager;
    const char *adapter_id;
    const char *output;
    const char *version;
};

constexpr std::array<VersionFixture, 12> fixtures{{
    {"pacman", "pacman", "Pacman v6.1.0 - libalpm v15.0.0", "6.1.0"},
    {"pacman", "pacman",
     "\n .--.                  Pacman v7.1.0 - libalpm v16.0.1\n/ _.-' .-.  .-.  .-.   Copyright (C) 2006-2025 Pacman Development Team\n",
     "7.1.0"},
    {"mise", "mise", "2026.11.14 linux-x64 (2026-11-24)\n", "2026.11.14"},
    {"flatpak", "flatpak-cli", "Flatpak 1.16.2", "1.16.2"},
    {"npm", "npm-global", "11.2.0\n", "11.2.0"},
    {"pipx", "pipx", "1.8.0\n", "1.8.0"},
    {"uv", "uv-cli", "uv 0.8.2 (x86_64-unknown-linux-gnu)", "0.8.2"},
    {"pnpm", "pnpm-global", "10.5.0\n", "10.5.0"},
    {"bun", "bun-global", "1.2.3\n", "1.2.3"},
    {"mise", "mise", "mise 2025.1.0 linux-x64", "2025.1.0"},
    {"rpm", "rpm-query", "RPM version 4.19.1", "4.19.1"},
    {"dpkg", "dpkg-query",
     "Debian 'dpkg' package management program version 1.22.6 (amd64).",
     "1.22.6"}
}};

void test_fixed_commands_and_formats()
{
    for (const VersionFixture &fixture : fixtures) {
        const auto command = fixed_manager_version_command(fixture.manager);
        check(command.has_value(), "registered manager has a fixed version command");
        check(command->program == fixture.manager, "fixed probe uses its manager CLI");
        check(command->arguments == std::vector<std::string>{"--version"},
              "fixed probe accepts no caller-provided arguments");

        bool runnerCalled = false;
        bool exactSpec = false;
        const ManagerVersionProcessRunner runner =
            [&](const ManagerVersionCommandSpec &observed, int timeoutMs,
                const std::shared_ptr<ScanCancellationToken> &) {
                runnerCalled = true;
                exactSpec = observed.program == fixture.manager
                    && observed.arguments == std::vector<std::string>{"--version"}
                    && timeoutMs == 2500;
                ManagerVersionProcessResult result;
                result.exit_code = 0;
                result.output = fixture.output;
                return result;
            };
        const ManagerVersionEvidence evidence = probe_manager_version(
            fixture.manager, "request-capture", {}, runner);
        check(runnerCalled && exactSpec, "injected runner receives the fixed program and argv");
        check(evidence.status == ManagerVersionProbeStatus::detected,
              "recognized manager output reports a detected version");
        check(evidence.manager == fixture.manager && evidence.adapter_id == fixture.adapter_id
                  && evidence.capture_id == "request-capture",
              "version evidence binds manager adapter and request capture");
        check(evidence.version == fixture.version,
              "manager-specific parser extracts only the manager version");
        check(evidence.evidence_source == std::string(fixture.manager) + " --version",
              "version evidence identifies the fixed local interface");
    }
}

void test_uncertain_and_stopped_results()
{
    bool invoked = false;
    const ManagerVersionProcessRunner runner = [&](const ManagerVersionCommandSpec &, int,
                                                    const std::shared_ptr<ScanCancellationToken> &) {
        invoked = true;
        ManagerVersionProcessResult result;
        result.exit_code = 0;
        result.output = "package version 99.0.0";
        return result;
    };
    const auto malformed = probe_manager_version("pacman", "capture-a", {}, runner);
    check(invoked && malformed.status == ManagerVersionProbeStatus::output_unrecognized
              && malformed.version.empty(),
          "unrecognized output does not become an inferred manager version");

    invoked = false;
    const auto missingCapture = probe_manager_version("npm", "", {}, runner);
    check(!invoked && missingCapture.status == ManagerVersionProbeStatus::invalid_identity,
          "missing capture identity prevents the version request");
    const auto unsupported = probe_manager_version("cargo", "capture-a", {}, runner);
    check(unsupported.status == ManagerVersionProbeStatus::unsupported
              && unsupported.adapter_id.empty(),
          "unregistered manager cannot receive a version probe");

    auto token = std::make_shared<ScanCancellationToken>();
    token->cancel();
    invoked = false;
    const auto cancelled = probe_manager_version("npm", "capture-a", token, runner);
    check(!invoked && cancelled.status == ManagerVersionProbeStatus::cancelled,
          "cancelled request does not start a version probe");

    const auto timedOut = probe_manager_version("pnpm", "capture-b", {},
        [](const ManagerVersionCommandSpec &, int,
           const std::shared_ptr<ScanCancellationToken> &) {
            ManagerVersionProcessResult result;
            result.timed_out = true;
            return result;
        });
    check(timedOut.status == ManagerVersionProbeStatus::timed_out
              && timedOut.version.empty(),
          "timeout does not expose a version");

    const auto unavailable = probe_manager_version("pnpm", "capture-c", {},
        [](const ManagerVersionCommandSpec &, int,
           const std::shared_ptr<ScanCancellationToken> &) {
            ManagerVersionProcessResult result;
            result.command_not_found = true;
            return result;
        });
    check(unavailable.status == ManagerVersionProbeStatus::unavailable,
          "missing manager executable remains unavailable");
}

void test_default_qprocess_uses_private_executable_and_exact_argv()
{
    QTemporaryDir fakeBin;
    check(fakeBin.isValid(), "private executable directory exists");
    const QString executablePath = QDir(fakeBin.path()).filePath(QStringLiteral("pnpm"));
    QFile executable(executablePath);
    check(executable.open(QIODevice::WriteOnly | QIODevice::Truncate),
          "private version fixture opens");
    const QByteArray script =
        "#!/bin/sh\n"
        "if [ \"$#\" -ne 1 ] || [ \"$1\" != \"--version\" ]; then\n"
        "  exit 91\n"
        "fi\n"
        "printf '10.9.0\\n'\n";
    check(executable.write(script) == script.size(), "private version fixture is written");
    executable.close();
    check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
              | QFileDevice::ExeOwner),
          "private version fixture is executable");

    const bool hadPath = qEnvironmentVariableIsSet("PATH");
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", QFile::encodeName(fakeBin.path()));
    const ManagerVersionEvidence evidence = probe_manager_version("pnpm", "qprocess-capture");
    if (hadPath)
        qputenv("PATH", oldPath);
    else
        qunsetenv("PATH");

    check(evidence.status == ManagerVersionProbeStatus::detected
              && evidence.version == "10.9.0"
              && evidence.program == "pnpm"
              && evidence.arguments == std::vector<std::string>{"--version"}
              && evidence.capture_id == "qprocess-capture",
          "default QProcess runner uses only the isolated executable and exact fixed argv");
}

} // namespace

int main()
{
    test_fixed_commands_and_formats();
    test_uncertain_and_stopped_results();
    test_default_qprocess_uses_private_executable_and_exact_argv();
    std::cout << "PASS manager_version_probe_tests checks=" << checks << '\n';
    return 0;
}
