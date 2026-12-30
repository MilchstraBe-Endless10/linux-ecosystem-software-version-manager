#pragma once

#include <QString>

#include <cstdint>
#include <string>

namespace ecosystem::core::appimage {

inline constexpr std::uint64_t kMaxAppImageBytes = 1024ULL * 1024ULL * 1024ULL;

struct AppImageReplaceRequest {
    std::string instance_id;
    std::string check_id;
    std::string source_kind;
    std::string source_target;
    std::string asset_pattern;
    std::string check_state;
    std::string relation;
    std::string installed_version;
    std::string latest_version;
    std::string latest_tag;
    std::string matched_asset_name;
    std::string matched_asset_download_url;
    std::uint64_t matched_asset_size = 0;
    std::string matched_asset_sha256;
    std::string target_path;
};

struct AppImageReplaceResult {
    bool replaced = false;
    bool rolled_back = false;
    std::string target_path;
    std::string backup_path;
    std::string old_sha256;
    std::string new_sha256;
    std::uint64_t old_size = 0;
    std::uint64_t new_size = 0;
    std::uint32_t new_mode = 0700;
};

struct AppImageRollbackResult {
    bool restored = false;
    std::string target_path;
    std::string backup_path;
    std::string restored_sha256;
    std::uint32_t new_mode = 0700;
};

bool parse_sha256_digest(const std::string &digest, std::string *sha256,
                         std::string *error);
bool normalize_sha256(const std::string &value, std::string *sha256,
                      std::string *error);
bool is_protected_system_path(const std::string &path);
bool is_safe_download_url(const std::string &url, const std::string &owner,
                          const std::string &repo, const std::string &asset_name,
                          std::string *error);
bool validate_replacement_request(const AppImageReplaceRequest &request,
                                  std::string *error);
bool validate_target_path(const QString &target_path, std::string *error);
bool compute_file_sha256(const QString &path, std::string *sha256,
                         std::uint64_t *size, std::string *error);
bool verify_downloaded_appimage(const AppImageReplaceRequest &request,
                                const QString &staging_path, std::string *error);
bool replace_appimage_file(const AppImageReplaceRequest &request,
                           const QString &staging_path,
                           AppImageReplaceResult *result, std::string *error);
bool rollback_appimage_file(const QString &target_path, const QString &backup_path,
                            const std::string &expected_new_sha256,
                            const std::string &expected_old_sha256,
                            AppImageRollbackResult *result, std::string *error);

} // namespace ecosystem::core::appimage
