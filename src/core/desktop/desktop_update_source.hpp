#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <cstdint>
#include <optional>
#include <string>

namespace ecosystem::inventory::desktop {

// Parsed AppImage update information (the embedded `.upd_info` ELF section).
struct AppImageUpdateInfo {
    std::string raw;
    std::string kind;
    std::string github_owner;
    std::string github_repo;
    std::string github_tag;
    std::string github_pattern;
    bool github_releases_supported = false;
    std::string detail;
};

struct AppImageInspection {
    bool is_appimage = false;
    bool has_update_info = false;
    std::string error;
    AppImageUpdateInfo update_info;
};

bool is_safe_github_coordinate(const std::string &owner, const std::string &repo);

// Reads only the ELF section headers, section-name table, and `.upd_info`
// section of the file. It never executes the AppImage and never reads payload
// data. Failures return nullopt and fill error.
std::optional<std::string> read_appimage_updinfo(const QString &path, std::string &error);

std::optional<AppImageUpdateInfo> parse_appimage_update_information(
    const std::string &information);

// Detects an AppImage by extension or AppImage ELF magic and inspects its
// update information read-only.
AppImageInspection inspect_appimage(const QString &path);

// Exact public GitHub Releases API endpoint for the validated coordinate.
QUrl github_release_api_url(const std::string &owner, const std::string &repo);

struct GithubLatestRelease {
    std::string tag_name;
    std::string version; // normalized tag without a leading v; empty when not comparable
    std::string published_at_utc;
    std::string html_url;
    std::string matched_asset_name;
    std::string matched_asset_download_url;
    std::uint64_t matched_asset_size = 0;
    std::string matched_asset_sha256;
    bool has_matching_asset = false;
    std::string detail;
};

// Parses the JSON body of GET /repos/{owner}/{repo}/releases/latest. Rejects
// draft and prerelease responses; never treats a malformed body as a version.
std::optional<GithubLatestRelease> parse_github_latest_release(
    const QByteArray &body, const std::string &asset_pattern, std::string &error);

enum class DesktopVersionRelation { unknown, candidate, up_to_date, installed_newer };

DesktopVersionRelation compare_desktop_versions(const std::string &installed,
                                                const std::string &latest);
std::string desktop_version_relation_name(DesktopVersionRelation relation);

} // namespace ecosystem::inventory::desktop
