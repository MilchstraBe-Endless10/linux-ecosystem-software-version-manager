#include "appimage_replace.hpp"

#include "desktop_update_source.hpp"

#include <QByteArray>
#include <QByteArrayView>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QUuid>
#include <QUrl>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace ecosystem::core::appimage {

namespace {

bool fail(std::string *error, const std::string &message)
{
    if (error)
        *error = message;
    return false;
}

bool is_hex_sha256(const std::string &value)
{
    if (value.size() != 64)
        return false;
    for (const char character : value) {
        if (!((character >= '0' && character <= '9')
              || (character >= 'a' && character <= 'f')))
            return false;
    }
    return true;
}

std::string lower_ascii(std::string value)
{
    for (char &character : value) {
        if (character >= 'A' && character <= 'Z')
            character = static_cast<char>(character - 'A' + 'a');
    }
    return value;
}

bool safe_path_text(const std::string &path)
{
    if (path.empty() || path.front() != '/' || path.find('\0') != std::string::npos)
        return false;
    const QString cleaned = QDir::cleanPath(QString::fromStdString(path));
    return cleaned.toStdString() == path;
}

QByteArray encoded_path(const QString &path)
{
    return QFile::encodeName(path);
}

bool path_exists(const QByteArray &encoded, struct stat *info = nullptr)
{
    struct stat localInfo {};
    if (::lstat(encoded.constData(), info ? info : &localInfo) == 0)
        return true;
    return errno != ENOENT;
}

bool fsync_directory(const QString &directory, std::string *error)
{
    const QByteArray encoded = encoded_path(directory);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return fail(error, "无法打开目标目录进行同步：" + std::string(std::strerror(errno)));
    const int syncResult = ::fsync(fd);
    const int syncErrno = errno;
    ::close(fd);
    if (syncResult != 0)
        return fail(error, "目标目录同步失败：" + std::string(std::strerror(syncErrno)));
    return true;
}

bool check_regular_user_file(const QString &path, const struct stat &info,
                             bool require_single_link, std::string *error)
{
    if (!S_ISREG(info.st_mode))
        return fail(error, "目标不是普通文件（拒绝符号链接或目录）：" + path.toStdString());
    if (info.st_uid != ::geteuid())
        return fail(error, "目标文件不属于当前用户，需系统级人工确认，不由 GUI 替换。");
    if (require_single_link && info.st_nlink != 1)
        return fail(error, "目标文件存在多个硬链接，拒绝替换以免改写其他路径。");
    return true;
}

bool check_safe_parent_directory(const QString &targetPath, std::string *error)
{
    const QString parent = QFileInfo(targetPath).absolutePath();
    const QByteArray encoded = encoded_path(parent);
    struct stat info {};
    if (::lstat(encoded.constData(), &info) != 0)
        return fail(error, "无法检查目标目录：" + std::string(std::strerror(errno)));
    if (!S_ISDIR(info.st_mode))
        return fail(error, "目标父目录不是真实目录（拒绝符号链接父目录）。");
    if (info.st_uid != ::geteuid())
        return fail(error, "目标父目录不属于当前用户，需系统级人工确认，不由 GUI 替换。");
    if ((info.st_mode & (S_IWGRP | S_IWOTH)) != 0)
        return fail(error, "目标父目录允许组或其他用户写入，拒绝替换。");
    return true;
}

bool hash_regular_file(const QString &path, bool require_user_owner,
                       bool require_single_link, std::string *sha256,
                       std::uint64_t *size, struct stat *infoOut, std::string *error)
{
    const QByteArray encoded = encoded_path(path);
    struct stat before {};
    if (::lstat(encoded.constData(), &before) != 0)
        return fail(error, "无法读取文件状态：" + std::string(std::strerror(errno)));
    if (!S_ISREG(before.st_mode))
        return fail(error, "文件不是普通文件（拒绝符号链接或目录）：" + path.toStdString());
    if (require_user_owner && before.st_uid != ::geteuid())
        return fail(error, "文件不属于当前用户。");
    if (require_single_link && before.st_nlink != 1)
        return fail(error, "文件存在多个硬链接，拒绝操作。");
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return fail(error, "无法打开文件：" + std::string(std::strerror(errno)));
    struct stat after {};
    if (::fstat(fd, &after) != 0) {
        const int openErrno = errno;
        ::close(fd);
        return fail(error, "无法读取已打开文件状态：" + std::string(std::strerror(openErrno)));
    }
    if (after.st_dev != before.st_dev || after.st_ino != before.st_ino
        || !S_ISREG(after.st_mode) || after.st_uid != before.st_uid
        || after.st_nlink != before.st_nlink) {
        ::close(fd);
        return fail(error, "文件在检查期间发生变化，拒绝继续。");
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    std::uint64_t total = 0;
    char buffer[64 * 1024];
    while (true) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count < 0) {
            if (errno == EINTR)
                continue;
            const int readErrno = errno;
            ::close(fd);
            return fail(error, "读取文件失败：" + std::string(std::strerror(readErrno)));
        }
        if (count == 0)
            break;
        hash.addData(QByteArrayView(buffer, count));
        total += static_cast<std::uint64_t>(count);
    }
    ::close(fd);
    if (sha256)
        *sha256 = hash.result().toHex().toStdString();
    if (size)
        *size = total;
    if (infoOut)
        *infoOut = after;
    return true;
}

bool set_file_mode_0700(const QString &path, std::string *error)
{
    const QByteArray encoded = encoded_path(path);
    const int fd = ::open(encoded.constData(), O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return fail(error, "无法打开待设置权限的文件：" + std::string(std::strerror(errno)));
    struct stat info {};
    if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != ::geteuid()) {
        ::close(fd);
        return fail(error, "待设置权限的文件不是当前用户的普通文件。");
    }
    if (::fchmod(fd, 0700) != 0) {
        const int modeErrno = errno;
        ::close(fd);
        return fail(error, "设置文件权限 0700 失败：" + std::string(std::strerror(modeErrno)));
    }
    if (::fsync(fd) != 0) {
        const int syncErrno = errno;
        ::close(fd);
        return fail(error, "同步文件失败：" + std::string(std::strerror(syncErrno)));
    }
    ::close(fd);
    return true;
}

QString unique_hidden_path(const QString &targetPath, const QString &kind)
{
    const QFileInfo info(targetPath);
    const QString directory = info.absolutePath();
    const QString baseName = info.fileName();
    for (int attempt = 0; attempt < 16; ++attempt) {
        const QString stamp = QDateTime::currentDateTimeUtc()
            .toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
        const QString random = QUuid::createUuid().toString(QUuid::Id128).left(12);
        const QString candidate = QDir(directory).filePath(
            QStringLiteral(".%1.cosmos-%2-%3-%4").arg(baseName, kind, stamp, random));
        if (!path_exists(encoded_path(candidate)))
            return candidate;
    }
    return {};
}

bool rename_checked(const QString &from, const QString &to, std::string *error)
{
    const QByteArray fromBytes = encoded_path(from);
    const QByteArray toBytes = encoded_path(to);
    if (::rename(fromBytes.constData(), toBytes.constData()) != 0)
        return fail(error, "重命名失败：" + std::string(std::strerror(errno)));
    return true;
}

bool verify_sha256_matches(const QString &path, bool require_user_owner,
                           bool require_single_link, const std::string &expected,
                           std::uint64_t expectedSize, std::string *error)
{
    std::string actual;
    std::uint64_t size = 0;
    if (!hash_regular_file(path, require_user_owner, require_single_link, &actual, &size,
                           nullptr, error))
        return false;
    if (size != expectedSize)
        return fail(error, "文件大小不匹配。");
    if (actual != expected)
        return fail(error, "文件 SHA-256 不匹配。");
    return true;
}

bool split_source_target(const std::string &sourceTarget, std::string *owner,
                         std::string *repo)
{
    const std::size_t slash = sourceTarget.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= sourceTarget.size()
        || sourceTarget.find('/', slash + 1) != std::string::npos)
        return false;
    const std::string ownerValue = sourceTarget.substr(0, slash);
    const std::string repoValue = sourceTarget.substr(slash + 1);
    if (!ecosystem::inventory::desktop::is_safe_github_coordinate(ownerValue, repoValue))
        return false;
    if (owner)
        *owner = ownerValue;
    if (repo)
        *repo = repoValue;
    return true;
}

bool validate_staging_path(const AppImageReplaceRequest &request,
                           const QString &stagingPath, std::string *error)
{
    if (stagingPath.isEmpty() || !QDir::isAbsolutePath(stagingPath))
        return fail(error, "暂存下载路径不是绝对路径。");
    if (QDir::cleanPath(stagingPath).toStdString() != stagingPath.toStdString())
        return fail(error, "暂存下载路径不是规范路径。");
    if (stagingPath == QString::fromStdString(request.target_path))
        return fail(error, "暂存下载路径不能与目标文件相同。");
    if (QFileInfo(stagingPath).absolutePath()
        != QFileInfo(QString::fromStdString(request.target_path)).absolutePath())
        return fail(error, "暂存下载文件必须位于目标目录内，才能原子替换。");
    if (is_protected_system_path(stagingPath.toStdString()))
        return fail(error, "暂存下载路径位于受保护系统目录。");
    const QByteArray encoded = encoded_path(stagingPath);
    struct stat info {};
    if (::lstat(encoded.constData(), &info) != 0)
        return fail(error, "无法读取暂存下载文件状态：" + std::string(std::strerror(errno)));
    if (!S_ISREG(info.st_mode))
        return fail(error, "暂存下载文件不是普通文件（拒绝符号链接）。");
    if (info.st_uid != ::geteuid())
        return fail(error, "暂存下载文件不属于当前用户。");
    if (info.st_nlink != 1)
        return fail(error, "暂存下载文件存在多个硬链接，拒绝替换。");
    return true;
}

} // namespace

bool normalize_sha256(const std::string &value, std::string *sha256,
                      std::string *error)
{
    std::string trimmed = value;
    while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t'
                                || trimmed.front() == '\r' || trimmed.front() == '\n'))
        trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t'
                                || trimmed.back() == '\r' || trimmed.back() == '\n'))
        trimmed.pop_back();
    std::string lower = lower_ascii(trimmed);
    if (lower.rfind("sha256:", 0) == 0)
        lower = lower.substr(7);
    if (!is_hex_sha256(lower))
        return fail(error, "SHA-256 摘要必须为 64 位十六进制（或 sha256:<hex>）。");
    if (sha256)
        *sha256 = lower;
    return true;
}

bool parse_sha256_digest(const std::string &digest, std::string *sha256,
                         std::string *error)
{
    std::string trimmed = digest;
    while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t'
                                || trimmed.front() == '\r' || trimmed.front() == '\n'))
        trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t'
                                || trimmed.back() == '\r' || trimmed.back() == '\n'))
        trimmed.pop_back();
    if (lower_ascii(trimmed).rfind("sha256:", 0) != 0)
        return fail(error, "资产摘要必须使用 sha256:<64 位十六进制> 格式。");
    return normalize_sha256(trimmed, sha256, error);
}

bool is_protected_system_path(const std::string &path)
{
    if (!safe_path_text(path))
        return true;
    static const char *const protectedRoots[] = {
        "/usr", "/opt", "/etc", "/var", "/bin", "/sbin", "/lib", "/lib32",
        "/lib64", "/boot", "/root", "/proc", "/sys", "/dev", "/run", "/snap",
        "/nix", "/lost+found"};
    for (const char *root : protectedRoots) {
        const std::string rootValue(root);
        if (path == rootValue || path.rfind(rootValue + "/", 0) == 0)
            return true;
    }
    return false;
}

bool is_safe_download_url(const std::string &url, const std::string &owner,
                          const std::string &repo, const std::string &asset_name,
                          std::string *error)
{
    if (!ecosystem::inventory::desktop::is_safe_github_coordinate(owner, repo))
        return fail(error, "GitHub 坐标无效。");
    if (asset_name.empty() || asset_name.size() > 255
        || asset_name.find('/') != std::string::npos
        || asset_name.find('\\') != std::string::npos
        || asset_name == "." || asset_name == "..")
        return fail(error, "资产名称无效。");
    const QUrl parsed(QString::fromStdString(url));
    if (!parsed.isValid() || parsed.scheme() != QLatin1String("https"))
        return fail(error, "下载地址必须是有效的 HTTPS 地址。");
    if (parsed.host() != QLatin1String("github.com"))
        return fail(error, "下载地址必须位于 github.com。");
    if (!parsed.userInfo().isEmpty())
        return fail(error, "下载地址不得包含用户信息。");
    if (parsed.port() != -1 && parsed.port() != 443)
        return fail(error, "下载地址端口无效。");
    if (parsed.hasQuery() || parsed.hasFragment())
        return fail(error, "下载地址不得包含查询参数或片段。");
    const QString encodedPath = parsed.path(QUrl::FullyEncoded);
    const QString prefix = QStringLiteral("/%1/%2/releases/download/")
        .arg(QString::fromStdString(owner), QString::fromStdString(repo));
    if (!encodedPath.startsWith(prefix))
        return fail(error, "下载地址路径不属于该仓库的 GitHub Releases 资产。");
    const QString remainder = encodedPath.mid(prefix.size());
    if (remainder.contains(QLatin1Char('/')) != true)
        return fail(error, "下载地址缺少 release tag 或资产名。");
    const QStringList segments = remainder.split(QLatin1Char('/'));
    if (segments.size() != 2)
        return fail(error, "下载地址包含多余的路径段。");
    const QString tag = QUrl::fromPercentEncoding(segments.at(0).toUtf8());
    const QString asset = QUrl::fromPercentEncoding(segments.at(1).toUtf8());
    if (tag.isEmpty() || tag.size() > 128 || tag == QLatin1String(".")
        || tag == QLatin1String("..") || tag.contains(QLatin1Char('/'))
        || tag.contains(QLatin1Char('\\')) || tag.contains(QChar('\0')))
        return fail(error, "下载地址 release tag 无效。");
    if (asset != QString::fromStdString(asset_name))
        return fail(error, "下载地址资产名与匹配资产不一致。");
    return true;
}

bool validate_replacement_request(const AppImageReplaceRequest &request,
                                  std::string *error)
{
    if (request.instance_id.empty() || request.check_id.empty())
        return fail(error, "替换请求缺少实例或检查记录标识。");
    if (request.source_kind != "appimage-gh-releases-zsync")
        return fail(error, "仅支持 AppImage .upd_info gh-releases-zsync 安全替换；其他来源保持只读。");
    std::string owner;
    std::string repo;
    if (!split_source_target(request.source_target, &owner, &repo))
        return fail(error, "AppImage 来源坐标无效。");
    if (request.asset_pattern.empty() || request.asset_pattern.size() > 255)
        return fail(error, "AppImage 资产模式无效。");
    if (request.check_state != "candidate" || request.relation != "candidate")
        return fail(error, "仅已确认候选新版本的只读检查记录可进入安全替换。");
    if (request.installed_version.empty() || request.latest_version.empty()
        || request.latest_tag.empty())
        return fail(error, "替换请求缺少版本信息。");
    if (request.matched_asset_name.empty() || request.matched_asset_size == 0)
        return fail(error, "替换请求缺少匹配资产名称或大小。");
    if (request.matched_asset_size > kMaxAppImageBytes)
        return fail(error, "下载资产超过安全大小上限（1 GiB）。");
    std::string digest;
    if (!normalize_sha256(request.matched_asset_sha256, &digest, error))
        return fail(error, "替换请求缺少可验证的资产 SHA-256 摘要。");
    if (!is_safe_download_url(request.matched_asset_download_url, owner, repo,
                              request.matched_asset_name, error))
        return false;
    if (!safe_path_text(request.target_path))
        return fail(error, "AppImage 目标路径不是规范绝对路径。");
    if (is_protected_system_path(request.target_path))
        return fail(error, "目标位于受保护系统目录，需系统级人工确认，不由 GUI 替换。");
    return true;
}

bool validate_target_path(const QString &target_path, std::string *error)
{
    if (target_path.isEmpty() || !QDir::isAbsolutePath(target_path))
        return fail(error, "AppImage 目标路径不是绝对路径。");
    if (QDir::cleanPath(target_path).toStdString() != target_path.toStdString())
        return fail(error, "AppImage 目标路径不是规范路径。");
    const std::string raw = target_path.toStdString();
    if (is_protected_system_path(raw))
        return fail(error, "目标位于受保护系统目录，需系统级人工确认，不由 GUI 替换。");
    if (!check_safe_parent_directory(target_path, error))
        return false;
    const QByteArray encoded = encoded_path(target_path);
    struct stat info {};
    if (::lstat(encoded.constData(), &info) != 0)
        return fail(error, "无法读取 AppImage 目标文件状态：" + std::string(std::strerror(errno)));
    if (!check_regular_user_file(target_path, info, true, error))
        return false;
    if (info.st_size <= 0)
        return fail(error, "AppImage 目标文件为空，拒绝替换。");
    return true;
}

bool compute_file_sha256(const QString &path, std::string *sha256,
                         std::uint64_t *size, std::string *error)
{
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return fail(error, "文件路径不是绝对路径。");
    return hash_regular_file(path, false, false, sha256, size, nullptr, error);
}

bool verify_downloaded_appimage(const AppImageReplaceRequest &request,
                                const QString &staging_path, std::string *error)
{
    if (!validate_replacement_request(request, error))
        return false;
    if (!validate_staging_path(request, staging_path, error))
        return false;
    std::string expectedDigest;
    if (!normalize_sha256(request.matched_asset_sha256, &expectedDigest, error))
        return false;
    if (!verify_sha256_matches(staging_path, true, true, expectedDigest,
                               request.matched_asset_size, error))
        return false;
    const ecosystem::inventory::desktop::AppImageInspection inspection =
        ecosystem::inventory::desktop::inspect_appimage(staging_path);
    if (!inspection.is_appimage)
        return fail(error, "下载文件不是可识别的 AppImage。");
    if (!inspection.error.empty())
        return fail(error, "下载文件 AppImage 校验失败：" + inspection.error);
    if (!inspection.has_update_info)
        return fail(error, "下载文件缺少 .upd_info 更新信息。");
    const auto &info = inspection.update_info;
    if (info.kind != "gh-releases-zsync" || !info.github_releases_supported)
        return fail(error, "下载文件的 .upd_info 不是受支持的 gh-releases-zsync。");
    if (info.github_owner + "/" + info.github_repo != request.source_target)
        return fail(error, "下载文件的 .upd_info 来源坐标与检查记录不一致。");
    if (info.github_pattern != request.asset_pattern)
        return fail(error, "下载文件的 .upd_info 资产模式与检查记录不一致。");
    return true;
}

bool replace_appimage_file(const AppImageReplaceRequest &request,
                           const QString &staging_path,
                           AppImageReplaceResult *result, std::string *error)
{
    if (result)
        *result = AppImageReplaceResult{};
    if (error)
        error->clear();
    if (!validate_replacement_request(request, error))
        return false;
    const QString targetPath = QString::fromStdString(request.target_path);
    if (!validate_target_path(targetPath, error))
        return false;
    if (!verify_downloaded_appimage(request, staging_path, error))
        return false;

    std::string expectedDigest;
    if (!normalize_sha256(request.matched_asset_sha256, &expectedDigest, error))
        return false;

    std::string oldDigest;
    std::uint64_t oldSize = 0;
    struct stat targetStat {};
    if (!hash_regular_file(targetPath, true, true, &oldDigest, &oldSize, &targetStat, error))
        return false;
    if (oldSize == 0)
        return fail(error, "目标 AppImage 文件为空，拒绝替换。");
    if (!set_file_mode_0700(staging_path, error))
        return false;

    const QString backupPath = unique_hidden_path(targetPath, QStringLiteral("backup"));
    if (backupPath.isEmpty())
        return fail(error, "无法生成唯一备份路径。");
    const QString targetDirectory = QFileInfo(targetPath).absolutePath();

    if (!rename_checked(targetPath, backupPath, error))
        return false;
    std::string syncError;
    if (!fsync_directory(targetDirectory, &syncError)) {
        std::string restoreError;
        const bool restored = rename_checked(backupPath, targetPath, &restoreError);
        if (restored)
            fsync_directory(targetDirectory, nullptr);
        if (result) {
            result->target_path = request.target_path;
            result->backup_path = restored ? std::string{} : backupPath.toStdString();
            result->old_sha256 = oldDigest;
            result->old_size = oldSize;
            result->rolled_back = restored;
        }
        return fail(error, syncError + (restored
            ? "；已恢复旧版。"
            : "；恢复旧版失败，备份保留在 " + backupPath.toStdString()));
    }
    std::string renameError;
    if (!rename_checked(staging_path, targetPath, &renameError)) {
        std::string restoreError;
        const bool restored = rename_checked(backupPath, targetPath, &restoreError);
        if (restored)
            fsync_directory(targetDirectory, nullptr);
        if (result) {
            result->target_path = request.target_path;
            result->backup_path = restored ? std::string{} : backupPath.toStdString();
            result->old_sha256 = oldDigest;
            result->old_size = oldSize;
            result->rolled_back = restored;
        }
        return fail(error, renameError + (restored
            ? "；已恢复旧版。"
            : "；恢复旧版失败，备份保留在 " + backupPath.toStdString()));
    }
    if (!fsync_directory(targetDirectory, &syncError)) {
        const QString failedNewPath = unique_hidden_path(targetPath, QStringLiteral("failed"));
        const bool movedNew = !failedNewPath.isEmpty()
            && rename_checked(targetPath, failedNewPath, nullptr);
        std::string restoreError;
        const bool restored = movedNew && rename_checked(backupPath, targetPath, &restoreError);
        if (restored) {
            fsync_directory(targetDirectory, nullptr);
            ::unlink(encoded_path(failedNewPath).constData());
        }
        if (result) {
            result->target_path = request.target_path;
            result->backup_path = restored ? std::string{} : backupPath.toStdString();
            result->old_sha256 = oldDigest;
            result->old_size = oldSize;
            result->rolled_back = restored;
        }
        return fail(error, syncError + (restored
            ? "；已恢复旧版。"
            : "；自动恢复旧版失败，备份保留在 " + backupPath.toStdString()));
    }

    std::string verifyError;
    if (!verify_sha256_matches(targetPath, true, true, expectedDigest,
                               request.matched_asset_size, &verifyError)) {
        const QString failedNewPath = unique_hidden_path(targetPath, QStringLiteral("failed"));
        bool rolledBack = false;
        if (!failedNewPath.isEmpty() && rename_checked(targetPath, failedNewPath, nullptr)) {
            if (rename_checked(backupPath, targetPath, nullptr)) {
                fsync_directory(targetDirectory, nullptr);
                ::unlink(encoded_path(failedNewPath).constData());
                rolledBack = true;
            } else {
                rename_checked(failedNewPath, targetPath, nullptr);
            }
        }
        if (result) {
            result->target_path = request.target_path;
            result->backup_path = rolledBack ? std::string{} : backupPath.toStdString();
            result->old_sha256 = oldDigest;
            result->old_size = oldSize;
            result->rolled_back = rolledBack;
        }
        return fail(error, verifyError + (rolledBack
            ? "；替换后校验失败，已恢复旧版。"
            : "；替换后校验失败且自动恢复旧版失败，备份保留在 " + backupPath.toStdString()));
    }

    if (result) {
        result->replaced = true;
        result->rolled_back = false;
        result->target_path = request.target_path;
        result->backup_path = backupPath.toStdString();
        result->old_sha256 = oldDigest;
        result->new_sha256 = expectedDigest;
        result->old_size = oldSize;
        result->new_size = request.matched_asset_size;
        result->new_mode = 0700;
    }
    if (error)
        error->clear();
    return true;
}

bool rollback_appimage_file(const QString &target_path, const QString &backup_path,
                            const std::string &expected_new_sha256,
                            const std::string &expected_old_sha256,
                            AppImageRollbackResult *result, std::string *error)
{
    if (result)
        *result = AppImageRollbackResult{};
    if (error)
        error->clear();
    if (!validate_target_path(target_path, error))
        return false;
    const QString targetPath = target_path;
    if (backup_path.isEmpty() || !QDir::isAbsolutePath(backup_path)
        || QDir::cleanPath(backup_path).toStdString() != backup_path.toStdString())
        return fail(error, "备份路径无效。");
    if (is_protected_system_path(backup_path.toStdString()))
        return fail(error, "备份路径位于受保护系统目录。");
    if (QFileInfo(backup_path).absolutePath() != QFileInfo(target_path).absolutePath())
        return fail(error, "备份文件必须位于目标目录内。");
    const QString expectedBackupPrefix = QStringLiteral(".%1.cosmos-backup-")
        .arg(QFileInfo(target_path).fileName());
    if (!QFileInfo(backup_path).fileName().startsWith(expectedBackupPrefix))
        return fail(error, "备份路径不是本应用为该目标生成的备份文件。");
    const QByteArray backupEncoded = encoded_path(backup_path);
    struct stat backupStat {};
    if (::lstat(backupEncoded.constData(), &backupStat) != 0)
        return fail(error, "备份文件不存在或无法读取。");
    if (!S_ISREG(backupStat.st_mode))
        return fail(error, "备份文件不是普通文件（拒绝符号链接）。");
    if (backupStat.st_uid != ::geteuid() || backupStat.st_nlink != 1)
        return fail(error, "备份文件归属或链接数异常，拒绝恢复。");

    std::string expectedNew;
    std::string expectedOld;
    if (!normalize_sha256(expected_new_sha256, &expectedNew, error)
        || !normalize_sha256(expected_old_sha256, &expectedOld, error))
        return false;
    std::string currentDigest;
    std::uint64_t currentSize = 0;
    if (!hash_regular_file(target_path, true, true, &currentDigest, &currentSize, nullptr, error))
        return false;
    if (currentDigest != expectedNew)
        return fail(error, "当前目标文件哈希与替换记录不一致，拒绝回滚以免覆盖未知改动。");
    std::string backupDigest;
    std::uint64_t backupSize = 0;
    if (!hash_regular_file(backup_path, true, true, &backupDigest, &backupSize, nullptr, error))
        return false;
    if (backupDigest != expectedOld)
        return fail(error, "备份文件哈希与替换记录不一致，拒绝回滚。");

    const QString targetDirectory = QFileInfo(target_path).absolutePath();
    const QString currentNewPath = unique_hidden_path(targetPath, QStringLiteral("rollback-new"));
    if (currentNewPath.isEmpty())
        return fail(error, "无法生成回滚暂存路径。");
    if (!rename_checked(target_path, currentNewPath, error))
        return false;
    if (!fsync_directory(targetDirectory, error)) {
        std::string restoreError;
        const bool restored = rename_checked(currentNewPath, target_path, &restoreError);
        if (restored)
            fsync_directory(targetDirectory, nullptr);
        return fail(error, restored ? "；已保留当前版本。" : "；恢复当前版本失败，文件保留在 "
                    + currentNewPath.toStdString());
    }
    std::string restoreError;
    if (!rename_checked(backup_path, target_path, &restoreError)) {
        const bool restoredNew = rename_checked(currentNewPath, target_path, nullptr);
        if (restoredNew)
            fsync_directory(targetDirectory, nullptr);
        return fail(error, restoreError + (restoredNew
            ? "；已保留当前版本。"
            : "；当前版本保留在 " + currentNewPath.toStdString()));
    }
    fsync_directory(targetDirectory, nullptr);
    std::string verifyError;
    const bool oldVerified = verify_sha256_matches(target_path, true, true, expectedOld,
                                                    backupSize, &verifyError);
    if (!oldVerified) {
        const QString failedOldPath = unique_hidden_path(targetPath, QStringLiteral("rollback-old"));
        bool restoredNew = false;
        if (!failedOldPath.isEmpty() && rename_checked(target_path, failedOldPath, nullptr)) {
            if (rename_checked(currentNewPath, target_path, nullptr)) {
                fsync_directory(targetDirectory, nullptr);
                ::unlink(encoded_path(failedOldPath).constData());
                restoredNew = true;
            } else {
                rename_checked(failedOldPath, target_path, nullptr);
            }
        }
        return fail(error, verifyError + (restoredNew
            ? "；回滚后校验失败，已恢复当前版本。"
            : "；回滚后校验失败且恢复当前版本失败。"));
    }
    if (!set_file_mode_0700(target_path, error))
        return false;
    ::unlink(encoded_path(currentNewPath).constData());
    fsync_directory(targetDirectory, nullptr);
    if (result) {
        result->restored = true;
        result->target_path = target_path.toStdString();
        result->backup_path = backup_path.toStdString();
        result->restored_sha256 = expectedOld;
        result->new_mode = 0700;
    }
    if (error)
        error->clear();
    return true;
}

} // namespace ecosystem::core::appimage
