#include "aur_helper_update.hpp"

#include <QStandardPaths>

#include <alpm.h>

#include <algorithm>
#include <cctype>

namespace ecosystem::inventory::pacman {
namespace {

QString default_locator(const QString &program)
{
    return QStandardPaths::findExecutable(program);
}

bool is_safe_package_id(const std::string &value)
{
    if (value.empty() || value.size() > 255 || value.front() == '-'
        || value.front() == '.')
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) != 0 || character == '@' || character == '.'
            || character == '_' || character == '+' || character == '-';
    });
}

bool is_supported_helper(const std::string &helper)
{
    return helper == "paru" || helper == "yay";
}

bool is_supported_terminal(const std::string &terminal)
{
    return terminal == "foot" || terminal == "kitty" || terminal == "alacritty"
        || terminal == "ghostty" || terminal == "xterm"
        || terminal == "xdg-terminal-exec";
}

} // namespace

std::vector<AurHelperInfo> detect_aur_helpers(const AurExecutableLocator &locator)
{
    const AurExecutableLocator resolve = locator ? locator : AurExecutableLocator(default_locator);
    std::vector<AurHelperInfo> helpers;
    for (const char *name : {"paru", "yay"}) {
        const QString path = resolve(QString::fromLatin1(name));
        if (path.isEmpty())
            continue;
        helpers.push_back({name, path.toStdString()});
    }
    return helpers;
}

std::vector<AurTerminalInfo> detect_aur_terminals(const AurExecutableLocator &locator)
{
    const AurExecutableLocator resolve = locator ? locator : AurExecutableLocator(default_locator);
    std::vector<AurTerminalInfo> terminals;
    for (const char *name : {"foot", "kitty", "alacritty", "ghostty", "xterm",
                             "xdg-terminal-exec"}) {
        const QString path = resolve(QString::fromLatin1(name));
        if (path.isEmpty())
            continue;
        terminals.push_back({name, path.toStdString()});
    }
    return terminals;
}

std::string aur_package_page_url(const std::string &package_id)
{
    return "https://aur.archlinux.org/packages/" + package_id;
}

std::string aur_pkgbuild_url(const std::string &package_id)
{
    return "https://aur.archlinux.org/cgit/aur.git/tree/PKGBUILD?h=" + package_id;
}

AurDelegatedUpdateValidation validate_aur_delegated_update_request(
    const AurDelegatedUpdateRequest &request)
{
    if (!is_supported_helper(request.helper))
        return {false, "AUR helper 不是受信任的 yay 或 paru。"};
    if (!is_supported_terminal(request.terminal))
        return {false, "终端模拟器不在受支持列表中（foot / kitty / alacritty / ghostty / xterm / xdg-terminal-exec）。"};
    if (!is_safe_package_id(request.package_id))
        return {false, "AUR 包名为空或包含不安全的字符。"};
    if (request.scope != "system")
        return {false, "pacman/AUR 包属于系统安装范围；缺少系统范围安装身份。"};
    if (request.install_root.empty() || request.install_root.front() != '/')
        return {false, "pacman 安装根目录不是有效的绝对路径。"};
    if (request.installed_version.empty() || request.target_version.empty())
        return {false, "当前版本或目标版本为空，无法证明这是一次版本升级。"};
    if (request.installed_version == request.target_version
        || alpm_pkg_vercmp(request.target_version.c_str(),
                           request.installed_version.c_str()) <= 0)
        return {false, "目标 AUR 版本不高于当前已安装版本。"};
    if (request.source_name != "aur" || request.source_channel != "aur")
        return {false, "候选证据不是精确的 AUR 来源记录。"};
    if (request.source_uri != aur_package_page_url(request.package_id))
        return {false, "AUR 来源地址与包名不匹配。"};
    if (request.checked_at_utc.empty())
        return {false, "AUR 候选缺少查询时间证据。"};
    if (!request.evidence_basis_current_query)
        return {false, "AUR 候选不是来自当前管理器查询。"};
    if (request.candidate_freshness_stale)
        return {false, "AUR 候选证据已过期；请重新检查来源。"};
    if (request.omarchy_route_covers_aur)
        return {false, "Omarchy 标准更新流程会代执行 AUR 更新；请通过 Omarchy 系统更新处理，避免重复派发。"};
    return {true, {}};
}

QStringList aur_helper_update_arguments(const AurDelegatedUpdateRequest &request)
{
    return {QStringLiteral("-S"), QStringLiteral("--aur"),
            QString::fromStdString(request.package_id)};
}

QStringList aur_helper_update_command(const AurDelegatedUpdateRequest &request,
                                      const QString &helper_path)
{
    QStringList command;
    command << (helper_path.isEmpty()
                    ? QString::fromStdString(request.helper)
                    : helper_path);
    command << aur_helper_update_arguments(request);
    return command;
}

QStringList aur_terminal_launch_arguments(const AurDelegatedUpdateRequest &request,
                                          const QString &terminal_path,
                                          const QString &helper_path)
{
    const QString terminal = terminal_path.isEmpty()
        ? QString::fromStdString(request.terminal) : terminal_path;
    const QStringList helper = aur_helper_update_command(request, helper_path);
    if (request.terminal == "foot")
        return QStringList{terminal, QStringLiteral("-H")} + helper;
    if (request.terminal == "kitty")
        return QStringList{terminal, QStringLiteral("--hold")} + helper;
    if (request.terminal == "alacritty")
        return QStringList{terminal, QStringLiteral("--hold"), QStringLiteral("-e")} + helper;
    if (request.terminal == "ghostty")
        return QStringList{terminal, QStringLiteral("-e")} + helper;
    if (request.terminal == "xterm")
        return QStringList{terminal, QStringLiteral("-hold"), QStringLiteral("-e")} + helper;
    return QStringList{terminal, QStringLiteral("--hold"), QStringLiteral("--")} + helper;
}

} // namespace ecosystem::inventory::pacman
