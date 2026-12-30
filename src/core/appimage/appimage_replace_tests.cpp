#include "appimage_replace.hpp"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QString>
#include <QTemporaryDir>

#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

using namespace ecosystem::core::appimage;

namespace {

int failures = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            ++failures;                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,       \
                         #condition);                                          \
        }                                                                      \
    } while (false)

#define CHECK_EQ_STR(actual, expected)                                         \
    do {                                                                       \
        const std::string actualValue = (actual);                              \
        const std::string expectedValue = (expected);                          \
        if (actualValue != expectedValue) {                                    \
            ++failures;                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s (got '%s', expected '%s')\n", \
                         __FILE__, __LINE__, #actual, #expected,               \
                         actualValue.c_str(), expectedValue.c_str());          \
        }                                                                      \
    } while (false)

void put16(QByteArray &bytes, int offset, quint16 value)
{
    bytes[offset] = static_cast<char>(value & 0xff);
    bytes[offset + 1] = static_cast<char>((value >> 8) & 0xff);
}

void put32(QByteArray &bytes, int offset, quint32 value)
{
    for (int index = 0; index < 4; ++index)
        bytes[offset + index] = static_cast<char>((value >> (8 * index)) & 0xff);
}

void put64(QByteArray &bytes, int offset, quint64 value)
{
    for (int index = 0; index < 8; ++index)
        bytes[offset + index] = static_cast<char>((value >> (8 * index)) & 0xff);
}

QByteArray buildAppImage(const QByteArray &updInfo)
{
    QByteArray stringTable("\0", 1);
    const auto addName = [&stringTable](const QByteArray &name) {
        const int offset = stringTable.size();
        stringTable.append(name);
        stringTable.append('\0');
        return offset;
    };
    const int shstrNameOffset = addName(".shstrtab");
    const int updNameOffset = addName(".upd_info");
    const int shnum = 3;
    const int shentsize = 64;
    const quint64 shoff = 64;
    const quint64 tableSize = static_cast<quint64>(shnum * shentsize);
    const quint64 shstrOffset = shoff + tableSize;
    const quint64 updOffset = shstrOffset + static_cast<quint64>(stringTable.size());
    const quint64 total = updOffset + static_cast<quint64>(updInfo.size());

    QByteArray out(static_cast<int>(total), '\0');
    std::memcpy(out.data(), "\x7f" "ELF", 4);
    out[4] = 2;
    out[5] = 1;
    out[6] = 1;
    out[8] = 'A';
    out[9] = 'I';
    out[10] = 2;
    put64(out, 0x28, shoff);
    put16(out, 0x3a, static_cast<quint16>(shentsize));
    put16(out, 0x3c, static_cast<quint16>(shnum));
    put16(out, 0x3e, 1);

    const auto writeSection = [&](int index, quint32 nameOffset, quint32 type,
                                  quint64 offset, quint64 size) {
        const int base = static_cast<int>(shoff) + index * shentsize;
        put32(out, base, nameOffset);
        put32(out, base + 4, type);
        put64(out, base + 24, offset);
        put64(out, base + 32, size);
    };
    writeSection(0, 0, 0, 0, 0);
    writeSection(1, static_cast<quint32>(shstrNameOffset), 3, shstrOffset,
                 static_cast<quint64>(stringTable.size()));
    writeSection(2, static_cast<quint32>(updNameOffset), 1, updOffset,
                 static_cast<quint64>(updInfo.size()));
    out.replace(static_cast<int>(shstrOffset), stringTable.size(), stringTable);
    out.replace(static_cast<int>(updOffset), updInfo.size(), updInfo);
    return out;
}

bool writeBytes(const QString &path, const QByteArray &data, mode_t mode = 0600)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const bool written = file.write(data) == data.size();
    file.close();
    ::chmod(QFile::encodeName(path).constData(), mode);
    return written;
}

QByteArray readBytes(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

mode_t modeOf(const QString &path)
{
    struct stat info {};
    if (::lstat(QFile::encodeName(path).constData(), &info) != 0)
        return 0;
    return info.st_mode;
}

struct Fixture {
    QTemporaryDir dir;
    QString oldPath;
    QString newPath;
    QString stagingPath;
    QByteArray oldBytes;
    QByteArray newBytes;
    AppImageReplaceRequest request;

    Fixture()
    {
        if (!dir.isValid())
            return;
        const QByteArray updInfo("gh-releases-zsync|Owner|repo|latest|App-*-x86_64.AppImage");
        newBytes = buildAppImage(updInfo);
        oldBytes = buildAppImage(updInfo) + QByteArray("old-payload");
        oldPath = dir.filePath(QStringLiteral("App-1.4.1-x86_64.AppImage"));
        newPath = dir.filePath(QStringLiteral("download-new.AppImage"));
        stagingPath = dir.filePath(QStringLiteral(".App-1.4.1-x86_64.AppImage.cosmos-download-test.part"));
        writeBytes(oldPath, oldBytes, 0777);
        writeBytes(newPath, newBytes, 0600);
        const QString newHash = QString::fromLatin1(
            QCryptographicHash::hash(newBytes, QCryptographicHash::Sha256).toHex());
        request.instance_id = "xdg-desktop:fixture";
        request.check_id = "desktop-check-1";
        request.source_kind = "appimage-gh-releases-zsync";
        request.source_target = "Owner/repo";
        request.asset_pattern = "App-*-x86_64.AppImage";
        request.check_state = "candidate";
        request.relation = "candidate";
        request.installed_version = "1.4.1";
        request.latest_version = "1.4.2";
        request.latest_tag = "v1.4.2";
        request.matched_asset_name = "App-1.4.2-x86_64.AppImage";
        request.matched_asset_download_url =
            "https://github.com/Owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage";
        request.matched_asset_size = static_cast<std::uint64_t>(newBytes.size());
        request.matched_asset_sha256 = newHash.toStdString();
        request.target_path = oldPath.toStdString();
    }
};

void testValidation()
{
    Fixture fixture;
    CHECK(fixture.dir.isValid());
    std::string error;
    CHECK(validate_replacement_request(fixture.request, &error));
    CHECK(error.empty());
    CHECK(validate_target_path(fixture.oldPath, &error));

    std::string digest;
    CHECK(parse_sha256_digest("SHA256:" + fixture.request.matched_asset_sha256, &digest, &error));
    CHECK_EQ_STR(digest, fixture.request.matched_asset_sha256);
    CHECK(!parse_sha256_digest("md5:abc", &digest, &error));
    CHECK(!parse_sha256_digest("sha256:xyz", &digest, &error));

    CHECK(is_protected_system_path("/usr/bin/app.AppImage"));
    CHECK(is_protected_system_path("/opt/app/App.AppImage"));
    CHECK(is_protected_system_path("/etc/app.AppImage"));
    CHECK(is_protected_system_path("/home/user/../etc/app.AppImage"));
    CHECK(!is_protected_system_path("/home/user/Applications/App.AppImage"));

    CHECK(is_safe_download_url(fixture.request.matched_asset_download_url, "Owner", "repo",
                               "App-1.4.2-x86_64.AppImage", &error));
    CHECK(!is_safe_download_url("http://github.com/Owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage",
                                "Owner", "repo", "App-1.4.2-x86_64.AppImage", &error));
    CHECK(!is_safe_download_url("https://evil.example/Owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage",
                                "Owner", "repo", "App-1.4.2-x86_64.AppImage", &error));
    CHECK(!is_safe_download_url("https://github.com/Other/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage",
                                "Owner", "repo", "App-1.4.2-x86_64.AppImage", &error));
    CHECK(!is_safe_download_url("https://github.com/Owner/repo/releases/download/v1.4.2/Other.AppImage",
                                "Owner", "repo", "App-1.4.2-x86_64.AppImage", &error));
    CHECK(!is_safe_download_url("https://github.com/Owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage?token=x",
                                "Owner", "repo", "App-1.4.2-x86_64.AppImage", &error));
    CHECK(!is_safe_download_url("https://github.com/Owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage/extra",
                                "Owner", "repo", "App-1.4.2-x86_64.AppImage", &error));

    AppImageReplaceRequest bad = fixture.request;
    bad.source_kind = "appimage-zsync";
    CHECK(!validate_replacement_request(bad, &error));
    bad = fixture.request;
    bad.check_state = "up_to_date";
    CHECK(!validate_replacement_request(bad, &error));
    bad = fixture.request;
    bad.matched_asset_sha256.clear();
    CHECK(!validate_replacement_request(bad, &error));
    bad = fixture.request;
    bad.matched_asset_size = 0;
    CHECK(!validate_replacement_request(bad, &error));
    bad = fixture.request;
    bad.target_path = "/usr/local/bin/App.AppImage";
    CHECK(!validate_replacement_request(bad, &error));
    bad = fixture.request;
    bad.target_path = "relative/App.AppImage";
    CHECK(!validate_replacement_request(bad, &error));

    const QString symlinkPath = fixture.dir.filePath(QStringLiteral("link.AppImage"));
    CHECK(::symlink(QFile::encodeName(fixture.oldPath).constData(),
                    QFile::encodeName(symlinkPath).constData()) == 0);
    CHECK(!validate_target_path(symlinkPath, &error));

    const QString hardlinkPath = fixture.dir.filePath(QStringLiteral("hard.AppImage"));
    CHECK(::link(QFile::encodeName(fixture.oldPath).constData(),
                 QFile::encodeName(hardlinkPath).constData()) == 0);
    CHECK(!validate_target_path(fixture.oldPath, &error));
    ::unlink(QFile::encodeName(hardlinkPath).constData());
    CHECK(validate_target_path(fixture.oldPath, &error));

    QTemporaryDir looseDir;
    CHECK(looseDir.isValid());
    const QString looseTarget = looseDir.filePath(QStringLiteral("App.AppImage"));
    writeBytes(looseTarget, fixture.oldBytes, 0700);
    ::chmod(QFile::encodeName(looseDir.path()).constData(), 0775);
    CHECK(!validate_target_path(looseTarget, &error));
    ::chmod(QFile::encodeName(looseDir.path()).constData(), 0700);
}

void testVerifyDownloaded()
{
    Fixture fixture;
    CHECK(verify_downloaded_appimage(fixture.request, fixture.newPath, nullptr));

    QString wrongSize = fixture.newPath;
    writeBytes(fixture.dir.filePath(QStringLiteral("wrong-size.AppImage")),
               fixture.newBytes + QByteArray("x"), 0600);
    wrongSize = fixture.dir.filePath(QStringLiteral("wrong-size.AppImage"));
    std::string error;
    CHECK(!verify_downloaded_appimage(fixture.request, wrongSize, &error));
    CHECK(!error.empty());

    const QString wrongHash = fixture.dir.filePath(QStringLiteral("wrong-hash.AppImage"));
    writeBytes(wrongHash, fixture.newBytes, 0600);
    AppImageReplaceRequest changed = fixture.request;
    changed.matched_asset_sha256 = std::string(64, 'a');
    CHECK(!verify_downloaded_appimage(changed, wrongHash, &error));

    const QString notAppImage = fixture.dir.filePath(QStringLiteral("plain.AppImage"));
    writeBytes(notAppImage, QByteArray("not an appimage"), 0600);
    AppImageReplaceRequest plainRequest = fixture.request;
    plainRequest.matched_asset_size = 15;
    plainRequest.matched_asset_sha256 = std::string(
        QCryptographicHash::hash(QByteArray("not an appimage"), QCryptographicHash::Sha256)
            .toHex().constData()).substr(0, 64);
    CHECK(!verify_downloaded_appimage(plainRequest, notAppImage, &error));

    const QByteArray otherSource("gh-releases-zsync|Other|repo|latest|App-*-x86_64.AppImage");
    const QByteArray otherBytes = buildAppImage(otherSource);
    const QString otherPath = fixture.dir.filePath(QStringLiteral("other.AppImage"));
    writeBytes(otherPath, otherBytes, 0600);
    AppImageReplaceRequest otherRequest = fixture.request;
    otherRequest.matched_asset_size = static_cast<std::uint64_t>(otherBytes.size());
    otherRequest.matched_asset_sha256 = std::string(
        QCryptographicHash::hash(otherBytes, QCryptographicHash::Sha256).toHex().constData());
    CHECK(!verify_downloaded_appimage(otherRequest, otherPath, &error));

    const QString otherDirPath = fixture.dir.filePath(QStringLiteral("sub/different.AppImage"));
    QDir(fixture.dir.path()).mkpath(QStringLiteral("sub"));
    writeBytes(otherDirPath, fixture.newBytes, 0600);
    CHECK(!verify_downloaded_appimage(fixture.request, otherDirPath, &error));

    const QString linkPath = fixture.dir.filePath(QStringLiteral("staging-link.AppImage"));
    CHECK(::symlink(QFile::encodeName(fixture.newPath).constData(),
                    QFile::encodeName(linkPath).constData()) == 0);
    CHECK(!verify_downloaded_appimage(fixture.request, linkPath, &error));
}

void testReplaceAndRollback()
{
    Fixture fixture;
    const std::string oldHash = QCryptographicHash::hash(
        fixture.oldBytes, QCryptographicHash::Sha256).toHex().toStdString();
    AppImageReplaceResult result;
    std::string error;
    CHECK(replace_appimage_file(fixture.request, fixture.newPath, &result, &error));
    CHECK(error.empty());
    CHECK(result.replaced);
    CHECK(!result.rolled_back);
    CHECK_EQ_STR(result.target_path, fixture.request.target_path);
    CHECK_EQ_STR(result.old_sha256, oldHash);
    CHECK_EQ_STR(result.new_sha256, fixture.request.matched_asset_sha256);
    CHECK(result.old_size == static_cast<std::uint64_t>(fixture.oldBytes.size()));
    CHECK(result.new_size == static_cast<std::uint64_t>(fixture.newBytes.size()));
    CHECK(result.new_mode == 0700);
    CHECK(QFile::exists(fixture.oldPath));
    CHECK(!QFile::exists(fixture.newPath));
    CHECK(QFile::exists(QString::fromStdString(result.backup_path)));
    CHECK(readBytes(fixture.oldPath) == fixture.newBytes);
    CHECK(readBytes(QString::fromStdString(result.backup_path)) == fixture.oldBytes);
    CHECK((modeOf(fixture.oldPath) & 0777) == 0700);
    CHECK((modeOf(fixture.oldPath) & (S_ISUID | S_ISGID | S_ISVTX)) == 0);
    CHECK(QFileInfo(QString::fromStdString(result.backup_path)).fileName()
              .startsWith(QStringLiteral(".App-1.4.1-x86_64.AppImage.cosmos-backup-")));

    AppImageRollbackResult rollback;
    CHECK(rollback_appimage_file(fixture.oldPath,
                                 QString::fromStdString(result.backup_path),
                                 result.new_sha256, result.old_sha256, &rollback, &error));
    CHECK(error.empty());
    CHECK(rollback.restored);
    CHECK(readBytes(fixture.oldPath) == fixture.oldBytes);
    CHECK(!QFile::exists(QString::fromStdString(result.backup_path)));
    CHECK((modeOf(fixture.oldPath) & 0777) == 0700);
    const QStringList leftovers = QDir(fixture.dir.path()).entryList(
        QStringList{QStringLiteral(".*.cosmos-*")}, QDir::Files | QDir::Hidden);
    CHECK(leftovers.isEmpty());
}

void testReplaceFailuresPreserveOld()
{
    Fixture fixture;
    std::string error;
    AppImageReplaceRequest badHashRequest = fixture.request;
    badHashRequest.matched_asset_sha256 = std::string(64, 'b');
    AppImageReplaceResult result;
    CHECK(!replace_appimage_file(badHashRequest, fixture.newPath, &result, &error));
    CHECK(!result.replaced);
    CHECK(readBytes(fixture.oldPath) == fixture.oldBytes);
    CHECK(QFile::exists(fixture.newPath));
    CHECK((modeOf(fixture.oldPath) & 0777) == 0777);
    const QStringList backups = QDir(fixture.dir.path()).entryList(
        QStringList{QStringLiteral(".*.cosmos-backup-*")}, QDir::Files | QDir::Hidden);
    CHECK(backups.isEmpty());

    Fixture second;
    const QString dirPath = second.dir.path();
    ::chmod(QFile::encodeName(dirPath).constData(), 0500);
    error.clear();
    CHECK(!replace_appimage_file(second.request, second.newPath, &result, &error));
    CHECK(!error.empty());
    CHECK(!result.replaced);
    CHECK(readBytes(second.oldPath) == second.oldBytes);
    CHECK(QFile::exists(second.newPath));
    ::chmod(QFile::encodeName(dirPath).constData(), 0700);
    const QStringList secondBackups = QDir(second.dir.path()).entryList(
        QStringList{QStringLiteral(".*.cosmos-backup-*")}, QDir::Files | QDir::Hidden);
    CHECK(secondBackups.isEmpty());
}

void testRollbackRefusals()
{
    Fixture fixture;
    AppImageReplaceResult result;
    std::string error;
    CHECK(replace_appimage_file(fixture.request, fixture.newPath, &result, &error));

    const QString backupPath = QString::fromStdString(result.backup_path);
    writeBytes(fixture.oldPath, QByteArray("tampered"), 0700);
    AppImageRollbackResult rollback;
    CHECK(!rollback_appimage_file(fixture.oldPath, backupPath, result.new_sha256,
                                  result.old_sha256, &rollback, &error));
    CHECK(!rollback.restored);
    CHECK(readBytes(fixture.oldPath) == QByteArray("tampered"));
    CHECK(QFile::exists(backupPath));

    Fixture second;
    CHECK(replace_appimage_file(second.request, second.newPath, &result, &error));
    const QString secondBackup = QString::fromStdString(result.backup_path);
    const QString arbitraryPath = second.dir.filePath(QStringLiteral("arbitrary.AppImage"));
    writeBytes(arbitraryPath, second.oldBytes, 0700);
    CHECK(!rollback_appimage_file(second.oldPath, arbitraryPath, result.new_sha256,
                                  result.old_sha256, &rollback, &error));
    CHECK(readBytes(second.oldPath) == second.newBytes);
    CHECK(QFile::exists(secondBackup));
    CHECK(QFile::exists(arbitraryPath));
}

} // namespace

int main()
{
    testValidation();
    testVerifyDownloaded();
    testReplaceAndRollback();
    testReplaceFailuresPreserveOld();
    testRollbackRefusals();
    if (failures == 0) {
        std::printf("appimage_replace_tests: all checks passed\n");
        return 0;
    }
    std::fprintf(stderr, "appimage_replace_tests: %d failure(s)\n", failures);
    return 1;
}
