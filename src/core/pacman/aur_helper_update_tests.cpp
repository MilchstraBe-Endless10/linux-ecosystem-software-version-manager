#include "aur_helper_update.hpp"

#include <QStringList>

#include <iostream>
#include <string>

using namespace ecosystem::inventory::pacman;

namespace {

int failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

AurDelegatedUpdateRequest validRequest()
{
    AurDelegatedUpdateRequest request;
    request.helper = "yay";
    request.terminal = "foot";
    request.package_id = "backintime";
    request.scope = "system";
    request.install_root = "/";
    request.installed_version = "1.4.3-1";
    request.target_version = "1.5.0-1";
    request.source_name = "aur";
    request.source_channel = "aur";
    request.source_uri = "https://aur.archlinux.org/packages/backintime";
    request.checked_at_utc = "2026-12-29T10:00:00Z";
    request.evidence_basis_current_query = true;
    request.candidate_freshness_stale = false;
    request.omarchy_route_covers_aur = false;
    return request;
}

bool containsFlag(const QStringList &arguments, const QString &flag)
{
    return arguments.contains(flag);
}

} // namespace

int main()
{
    {
        const auto helpers = detect_aur_helpers([](const QString &program) {
            return program == QStringLiteral("yay") ? QStringLiteral("/usr/bin/yay") : QString{};
        });
        check(helpers.size() == 1, "only the available helper is detected");
        if (helpers.size() == 1) {
            check(helpers[0].name == "yay" && helpers[0].path == "/usr/bin/yay",
                  "detected helper keeps name and absolute path");
        }
    }
    {
        const auto helpers = detect_aur_helpers([](const QString &program) {
            return QStringLiteral("/usr/bin/") + program;
        });
        check(helpers.size() == 2, "both helpers are detected");
        if (helpers.size() == 2) {
            check(helpers[0].name == "paru" && helpers[1].name == "yay",
                  "helper preference order is paru then yay");
        }
    }
    check(detect_aur_helpers([](const QString &) { return QString{}; }).empty(),
          "no helpers yields an empty list");
    {
        const auto terminals = detect_aur_terminals([](const QString &program) {
            if (program == QStringLiteral("foot"))
                return QStringLiteral("/usr/bin/foot");
            if (program == QStringLiteral("kitty"))
                return QStringLiteral("/usr/bin/kitty");
            if (program == QStringLiteral("xdg-terminal-exec"))
                return QStringLiteral("/usr/bin/xdg-terminal-exec");
            return QString{};
        });
        check(terminals.size() == 3, "supported terminals are detected");
        if (terminals.size() == 3) {
            check(terminals[0].name == "foot" && terminals[1].name == "kitty"
                      && terminals[2].name == "xdg-terminal-exec",
                  "terminal preference order is deterministic");
        }
    }
    {
        const auto validation = validate_aur_delegated_update_request(validRequest());
        check(validation.valid, "valid AUR delegated request passes validation");
        check(validation.error.empty(), "valid request has no error");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.helper = "trizen";
        check(!validate_aur_delegated_update_request(request).valid,
              "untrusted helper is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.terminal = "tmux";
        check(!validate_aur_delegated_update_request(request).valid,
              "unsupported terminal is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.package_id = "-backintime";
        check(!validate_aur_delegated_update_request(request).valid,
              "dash-prefixed package id is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.package_id = "backintime;rm";
        check(!validate_aur_delegated_update_request(request).valid,
              "package id with shell metacharacters is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.package_id = "a/b";
        check(!validate_aur_delegated_update_request(request).valid,
              "package id containing a slash is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.package_id.clear();
        check(!validate_aur_delegated_update_request(request).valid,
              "empty package id is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.scope = "user";
        check(!validate_aur_delegated_update_request(request).valid,
              "non-system scope is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.install_root = "relative/root";
        check(!validate_aur_delegated_update_request(request).valid,
              "relative install root is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.target_version = request.installed_version;
        check(!validate_aur_delegated_update_request(request).valid,
              "same installed and target version is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.installed_version = "2.0.0-1";
        request.target_version = "1.0.0-1";
        check(!validate_aur_delegated_update_request(request).valid,
              "target version lower than installed is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.installed_version = "1.0.0-2";
        request.target_version = "1.0.0-1";
        check(!validate_aur_delegated_update_request(request).valid,
              "pkgrel downgrade is rejected by version comparison");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.source_name = "pacman";
        check(!validate_aur_delegated_update_request(request).valid,
              "non-AUR source name is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.source_channel = "stable";
        check(!validate_aur_delegated_update_request(request).valid,
              "non-AUR channel is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.source_uri = "https://aur.archlinux.org/packages/other";
        check(!validate_aur_delegated_update_request(request).valid,
              "AUR source URI must match the package id");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.checked_at_utc.clear();
        check(!validate_aur_delegated_update_request(request).valid,
              "missing query time is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.evidence_basis_current_query = false;
        check(!validate_aur_delegated_update_request(request).valid,
              "non-current-query evidence is rejected");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.candidate_freshness_stale = true;
        const auto validation = validate_aur_delegated_update_request(request);
        check(!validation.valid, "stale candidate is rejected");
        check(validation.error.find("过期") != std::string::npos,
              "stale rejection names expiry");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.omarchy_route_covers_aur = true;
        const auto validation = validate_aur_delegated_update_request(request);
        check(!validation.valid, "Omarchy-covered AUR is rejected from independent dispatch");
        check(validation.error.find("Omarchy") != std::string::npos,
              "Omarchy rejection explains delegated ownership");
    }
    check(aur_package_page_url("backintime") == "https://aur.archlinux.org/packages/backintime",
          "package page URL");
    check(aur_pkgbuild_url("backintime")
              == "https://aur.archlinux.org/cgit/aur.git/tree/PKGBUILD?h=backintime",
          "PKGBUILD review URL");
    {
        const auto args = aur_helper_update_arguments(validRequest());
        const QStringList expected{QStringLiteral("-S"), QStringLiteral("--aur"),
                                   QStringLiteral("backintime")};
        check(args == expected, "helper arguments are -S --aur <package>");
        check(!containsFlag(args, QStringLiteral("--noconfirm")),
              "helper arguments never include --noconfirm");
    }
    {
        const auto command = aur_helper_update_command(validRequest(), QStringLiteral("/usr/bin/yay"));
        const QStringList expected{QStringLiteral("/usr/bin/yay"), QStringLiteral("-S"),
                                   QStringLiteral("--aur"), QStringLiteral("backintime")};
        check(command == expected, "helper command uses the resolved absolute helper path");
    }
    {
        const auto command = aur_helper_update_command(validRequest(), QString{});
        check(command.size() == 4 && command[0] == QStringLiteral("yay"),
              "helper command falls back to the helper name");
    }
    {
        const auto args = aur_terminal_launch_arguments(
            validRequest(), QStringLiteral("/usr/bin/foot"), QStringLiteral("/usr/bin/yay"));
        const QStringList expected{
            QStringLiteral("/usr/bin/foot"), QStringLiteral("-H"), QStringLiteral("/usr/bin/yay"),
            QStringLiteral("-S"), QStringLiteral("--aur"), QStringLiteral("backintime")};
        check(args == expected, "foot launch keeps terminal open and runs the helper interactively");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.terminal = "kitty";
        const auto args = aur_terminal_launch_arguments(
            request, QStringLiteral("/usr/bin/kitty"), QStringLiteral("/usr/bin/paru"));
        const QStringList expected{
            QStringLiteral("/usr/bin/kitty"), QStringLiteral("--hold"),
            QStringLiteral("/usr/bin/paru"), QStringLiteral("-S"), QStringLiteral("--aur"),
            QStringLiteral("backintime")};
        check(args == expected, "kitty launch keeps terminal open and runs the helper");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.terminal = "alacritty";
        const auto args = aur_terminal_launch_arguments(
            request, QStringLiteral("/usr/bin/alacritty"), QStringLiteral("/usr/bin/yay"));
        check(args.mid(0, 4) == QStringList({QStringLiteral("/usr/bin/alacritty"),
                                             QStringLiteral("--hold"), QStringLiteral("-e"),
                                             QStringLiteral("/usr/bin/yay")}),
              "alacritty launch uses --hold -e helper");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.terminal = "xterm";
        const auto args = aur_terminal_launch_arguments(
            request, QStringLiteral("/usr/bin/xterm"), QStringLiteral("/usr/bin/yay"));
        check(args.mid(0, 4) == QStringList({QStringLiteral("/usr/bin/xterm"),
                                             QStringLiteral("-hold"), QStringLiteral("-e"),
                                             QStringLiteral("/usr/bin/yay")}),
              "xterm launch uses -hold -e helper");
    }
    {
        AurDelegatedUpdateRequest request = validRequest();
        request.terminal = "xdg-terminal-exec";
        const auto args = aur_terminal_launch_arguments(
            request, QStringLiteral("/usr/bin/xdg-terminal-exec"), QStringLiteral("/usr/bin/yay"));
        check(args.mid(0, 4) == QStringList({QStringLiteral("/usr/bin/xdg-terminal-exec"),
                                             QStringLiteral("--hold"), QStringLiteral("--"),
                                             QStringLiteral("/usr/bin/yay")}),
              "xdg-terminal-exec launch passes --hold -- helper");
    }

    if (failures == 0) {
        std::cout << "PASS: AUR delegated helper validation, detection, and terminal command\n";
        return 0;
    }
    std::cerr << failures << " AUR helper update assertion(s) failed\n";
    return 1;
}
