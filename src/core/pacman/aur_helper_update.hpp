#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <string>
#include <vector>

namespace ecosystem::inventory::pacman {

// Resolves an executable name to an absolute path, or an empty string when it
// is not available. Injected in tests so no test touches the host PATH.
using AurExecutableLocator = std::function<QString(const QString &program)>;

struct AurHelperInfo {
    std::string name; // "paru" or "yay"
    std::string path;
};

struct AurTerminalInfo {
    std::string name; // "foot", "kitty", "alacritty", "ghostty", "xterm", "xdg-terminal-exec"
    std::string path;
};

// Deterministic preference order: paru, yay.
std::vector<AurHelperInfo> detect_aur_helpers(const AurExecutableLocator &locator = {});
// Deterministic preference order: foot, kitty, alacritty, ghostty, xterm, xdg-terminal-exec.
std::vector<AurTerminalInfo> detect_aur_terminals(const AurExecutableLocator &locator = {});

// A single AUR package update delegated to a trusted AUR helper in an
// interactive terminal. The GUI never gains root: the helper prompts for
// PKGBUILD review and sudo inside the terminal the user opened.
struct AurDelegatedUpdateRequest {
    std::string helper;          // "paru" or "yay"
    std::string terminal;        // supported terminal launcher name
    std::string package_id;      // exact AUR package name
    std::string scope;           // must be "system" (pacman installs system-wide)
    std::string install_root;    // pacman installation root, e.g. "/"
    std::string installed_version;
    std::string target_version;
    std::string source_name;     // must be "aur"
    std::string source_channel;  // must be "aur"
    std::string source_uri;      // https://aur.archlinux.org/packages/<package_id>
    std::string checked_at_utc;
    bool evidence_basis_current_query = false;
    bool candidate_freshness_stale = false;
    bool omarchy_route_covers_aur = false;
};

struct AurDelegatedUpdateValidation {
    bool valid = false;
    std::string error;
};

AurDelegatedUpdateValidation validate_aur_delegated_update_request(
    const AurDelegatedUpdateRequest &request);

std::string aur_package_page_url(const std::string &package_id);
std::string aur_pkgbuild_url(const std::string &package_id);

// Interactive helper arguments: no --noconfirm and no answer presets, so the
// user reviews the PKGBUILD diff and confirms the build in the terminal.
QStringList aur_helper_update_arguments(const AurDelegatedUpdateRequest &request);

// Full helper command using the resolved absolute helper path when known.
QStringList aur_helper_update_command(const AurDelegatedUpdateRequest &request,
                                      const QString &helper_path);

// Terminal launcher arguments that run the helper interactively.
QStringList aur_terminal_launch_arguments(const AurDelegatedUpdateRequest &request,
                                          const QString &terminal_path,
                                          const QString &helper_path);

} // namespace ecosystem::inventory::pacman
