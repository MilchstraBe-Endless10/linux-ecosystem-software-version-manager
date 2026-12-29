#include "desktop_update_source.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QList>
#include <QString>
#include <QTemporaryDir>
#include <QUrl>

#include <cstdio>
#include <cstring>
#include <string>

using namespace ecosystem::inventory::desktop;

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

struct ElfSectionSpec {
    QByteArray name;
    quint32 type = 1;
    QByteArray data;
};

QByteArray buildElf(bool is64, const QList<ElfSectionSpec> &sections,
                    bool appImageMagic)
{
    QByteArray stringTable("\0", 1);
    const auto addName = [&stringTable](const QByteArray &name) {
        const int offset = stringTable.size();
        stringTable.append(name);
        stringTable.append('\0');
        return offset;
    };
    const int shstrNameOffset = addName(".shstrtab");
    QList<int> nameOffsets;
    for (const ElfSectionSpec &section : sections)
        nameOffsets.append(addName(section.name));

    const int shnum = 2 + sections.size();
    const int shentsize = is64 ? 64 : 40;
    const quint64 shoff = 64;
    const int tableSize = shnum * shentsize;
    quint64 cursor = shoff + static_cast<quint64>(tableSize);
    const quint64 shstrOffset = cursor;
    cursor += static_cast<quint64>(stringTable.size());
    QList<quint64> dataOffsets;
    for (const ElfSectionSpec &section : sections) {
        dataOffsets.append(cursor);
        cursor += static_cast<quint64>(section.data.size());
    }

    QByteArray out(static_cast<int>(cursor), '\0');
    std::memcpy(out.data(), "\x7f" "ELF", 4);
    out[4] = static_cast<char>(is64 ? 2 : 1);
    out[5] = static_cast<char>(1);
    out[6] = static_cast<char>(1);
    if (appImageMagic) {
        out[8] = 'A';
        out[9] = 'I';
        out[10] = static_cast<char>(2);
    }
    if (is64) {
        put64(out, 0x28, shoff);
        put16(out, 0x3a, static_cast<quint16>(shentsize));
        put16(out, 0x3c, static_cast<quint16>(shnum));
        put16(out, 0x3e, static_cast<quint16>(1));
    } else {
        put32(out, 0x20, static_cast<quint32>(shoff));
        put16(out, 0x2e, static_cast<quint16>(shentsize));
        put16(out, 0x30, static_cast<quint16>(shnum));
        put16(out, 0x32, static_cast<quint16>(1));
    }

    const auto writeSection = [&](int index, quint32 nameOffset, quint32 type,
                                  quint64 offset, quint64 size) {
        const int base = static_cast<int>(shoff) + index * shentsize;
        put32(out, base, nameOffset);
        put32(out, base + 4, type);
        if (is64) {
            put64(out, base + 24, offset);
            put64(out, base + 32, size);
        } else {
            put32(out, base + 16, static_cast<quint32>(offset));
            put32(out, base + 20, static_cast<quint32>(size));
        }
    };
    writeSection(0, 0, 0, 0, 0);
    writeSection(1, static_cast<quint32>(shstrNameOffset), 3, shstrOffset,
                 static_cast<quint64>(stringTable.size()));
    for (int index = 0; index < sections.size(); ++index) {
        writeSection(2 + index, static_cast<quint32>(nameOffsets.at(index)),
                     sections.at(index).type, dataOffsets.at(index),
                     static_cast<quint64>(sections.at(index).data.size()));
    }
    out.replace(static_cast<int>(shstrOffset), stringTable.size(), stringTable);
    for (int index = 0; index < sections.size(); ++index) {
        out.replace(static_cast<int>(dataOffsets.at(index)),
                    sections.at(index).data.size(), sections.at(index).data);
    }
    return out;
}

QByteArray elfWithUpdInfo(bool is64, const QByteArray &info, bool appImageMagic,
                          quint32 sectionType = 1)
{
    return buildElf(is64, {ElfSectionSpec{QByteArray(".upd_info"), sectionType, info}},
                    appImageMagic);
}

QString writeFile(const QTemporaryDir &dir, const QString &name, const QByteArray &data)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        ++failures;
        std::fprintf(stderr, "FAIL cannot write %s\n", path.toUtf8().constData());
        return path;
    }
    file.write(data);
    file.close();
    return path;
}

void testReadUpdInfo()
{
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QByteArray info("gh-releases-zsync|Owner|repo|latest|App-*-x86_64.AppImage");
    std::string error;

    const QString path64 = writeFile(dir, "app64.AppImage", elfWithUpdInfo(true, info, true));
    const auto value64 = read_appimage_updinfo(path64, error);
    CHECK(value64.has_value());
    CHECK(error.empty());
    if (value64)
        CHECK_EQ_STR(*value64, info.toStdString());

    const QString path32 = writeFile(dir, "app32.AppImage", elfWithUpdInfo(false, info, true));
    const auto value32 = read_appimage_updinfo(path32, error);
    CHECK(value32.has_value());
    if (value32)
        CHECK_EQ_STR(*value32, info.toStdString());

    QByteArray padded = info;
    padded.append('\0');
    padded.append('\n');
    const QString paddedPath = writeFile(dir, "padded.AppImage",
                                         elfWithUpdInfo(true, padded, true));
    const auto paddedValue = read_appimage_updinfo(paddedPath, error);
    CHECK(paddedValue.has_value());
    if (paddedValue)
        CHECK_EQ_STR(*paddedValue, info.toStdString());

    const QString noSection = writeFile(dir, "none.AppImage",
                                        buildElf(true, {ElfSectionSpec{QByteArray(".data"), 1, QByteArray("x")}}, true));
    error.clear();
    CHECK(!read_appimage_updinfo(noSection, error).has_value());
    CHECK(!error.empty());

    const QString missing = dir.filePath("missing.AppImage");
    error.clear();
    CHECK(!read_appimage_updinfo(missing, error).has_value());
    CHECK(!error.empty());

    const QString tiny = writeFile(dir, "tiny.AppImage", QByteArray("\x7f" "ELF", 4));
    error.clear();
    CHECK(!read_appimage_updinfo(tiny, error).has_value());
    CHECK(!error.empty());

    const QString notElf = writeFile(dir, "text.AppImage", QByteArray("hello world, not an elf file at all, padding padding padding padding padding"));
    error.clear();
    CHECK(!read_appimage_updinfo(notElf, error).has_value());
    CHECK(!error.empty());

    QByteArray bigEndian = elfWithUpdInfo(true, info, true);
    bigEndian[5] = static_cast<char>(2);
    const QString bigEndianPath = writeFile(dir, "be.AppImage", bigEndian);
    error.clear();
    CHECK(!read_appimage_updinfo(bigEndianPath, error).has_value());
    CHECK(!error.empty());

    const QString oversized = writeFile(dir, "big.AppImage",
                                        elfWithUpdInfo(true, QByteArray(5000, 'a'), true));
    error.clear();
    CHECK(!read_appimage_updinfo(oversized, error).has_value());
    CHECK(!error.empty());

    const QString empty = writeFile(dir, "empty.AppImage", elfWithUpdInfo(true, QByteArray(), true));
    error.clear();
    CHECK(!read_appimage_updinfo(empty, error).has_value());
    CHECK(!error.empty());

    const QString binary = writeFile(dir, "binary.AppImage",
                                     elfWithUpdInfo(true, QByteArray("abc\x01" "def", 7), true));
    error.clear();
    CHECK(!read_appimage_updinfo(binary, error).has_value());
    CHECK(!error.empty());

    const QString wrongType = writeFile(dir, "wrongtype.AppImage",
                                        elfWithUpdInfo(true, info, true, 8));
    error.clear();
    CHECK(!read_appimage_updinfo(wrongType, error).has_value());
    CHECK(!error.empty());

    const QString duplicate = writeFile(
        dir, "dup.AppImage",
        buildElf(true, {ElfSectionSpec{QByteArray(".upd_info"), 1, info},
                        ElfSectionSpec{QByteArray(".upd_info"), 1, info}}, true));
    error.clear();
    CHECK(!read_appimage_updinfo(duplicate, error).has_value());
    CHECK(!error.empty());
}

void testParseUpdateInformation()
{
    const auto latest = parse_appimage_update_information(
        "gh-releases-zsync|Owner-Name|my.repo_1|latest|My-App-*-x86_64.AppImage");
    CHECK(latest.has_value());
    if (latest) {
        CHECK_EQ_STR(latest->kind, "gh-releases-zsync");
        CHECK_EQ_STR(latest->github_owner, "Owner-Name");
        CHECK_EQ_STR(latest->github_repo, "my.repo_1");
        CHECK_EQ_STR(latest->github_tag, "latest");
        CHECK_EQ_STR(latest->github_pattern, "My-App-*-x86_64.AppImage");
        CHECK(latest->github_releases_supported);
        CHECK(!latest->detail.empty());
    }

    const auto pinned = parse_appimage_update_information(
        "gh-releases-zsync|owner|repo|v1.2.3|App.AppImage");
    CHECK(pinned.has_value());
    if (pinned) {
        CHECK_EQ_STR(pinned->github_tag, "v1.2.3");
        CHECK(!pinned->github_releases_supported);
        CHECK(pinned->detail.find("latest") != std::string::npos);
    }

    const auto tooFew = parse_appimage_update_information("gh-releases-zsync|owner|repo|latest");
    CHECK(tooFew.has_value());
    if (tooFew) {
        CHECK(!tooFew->github_releases_supported);
        CHECK(tooFew->detail.find("5") != std::string::npos);
    }

    const auto badOwner = parse_appimage_update_information(
        "gh-releases-zsync|bad/owner|repo|latest|App.AppImage");
    CHECK(badOwner.has_value());
    if (badOwner)
        CHECK(!badOwner->github_releases_supported);

    const auto badPattern = parse_appimage_update_information(
        "gh-releases-zsync|owner|repo|latest|../evil");
    CHECK(badPattern.has_value());
    if (badPattern)
        CHECK(!badPattern->github_releases_supported);

    const auto badTag = parse_appimage_update_information(
        "gh-releases-zsync|owner|repo|..|App.AppImage");
    CHECK(badTag.has_value());
    if (badTag)
        CHECK(!badTag->github_releases_supported);

    const auto zsync = parse_appimage_update_information("zsync|https://example.com/app.zsync");
    CHECK(zsync.has_value());
    if (zsync) {
        CHECK_EQ_STR(zsync->kind, "zsync");
        CHECK(!zsync->github_releases_supported);
        CHECK(!zsync->detail.empty());
    }

    const auto bintray = parse_appimage_update_information("bintray-zsync|owner|repo|app|app.zsync");
    CHECK(bintray.has_value());
    if (bintray)
        CHECK(!bintray->github_releases_supported);

    const auto pling = parse_appimage_update_information("pling-v1-zsync|https://example.com");
    CHECK(pling.has_value());
    if (pling)
        CHECK(!pling->github_releases_supported);

    const auto unknown = parse_appimage_update_information("mystery|a|b");
    CHECK(unknown.has_value());
    if (unknown) {
        CHECK_EQ_STR(unknown->kind, "mystery");
        CHECK(!unknown->github_releases_supported);
        CHECK(!unknown->detail.empty());
    }

    CHECK(!parse_appimage_update_information("").has_value());
    CHECK(!parse_appimage_update_information("   ").has_value());
    CHECK(!parse_appimage_update_information("|owner|repo").has_value());
    CHECK(!parse_appimage_update_information(std::string(2049, 'a')).has_value());
    CHECK(!parse_appimage_update_information(std::string("gh\x01|x")).has_value());
}

void testGithubCoordinateAndUrl()
{
    CHECK(is_safe_github_coordinate("owner", "repo"));
    CHECK(is_safe_github_coordinate("Owner-Name", "my.repo_1"));
    CHECK(!is_safe_github_coordinate("", "repo"));
    CHECK(!is_safe_github_coordinate("owner", ""));
    CHECK(!is_safe_github_coordinate("a/b", "repo"));
    CHECK(!is_safe_github_coordinate("owner", "repo?x=1"));
    CHECK(!is_safe_github_coordinate("..", "repo"));
    CHECK(!is_safe_github_coordinate("owner", ".."));
    CHECK(!is_safe_github_coordinate("-owner", "repo"));
    CHECK(!is_safe_github_coordinate(std::string(101, 'a'), "repo"));
    CHECK(!is_safe_github_coordinate("own er", "repo"));

    const QUrl url = github_release_api_url("Owner", "repo.name");
    CHECK(url.isValid());
    CHECK_EQ_STR(url.toString().toStdString(),
                 "https://api.github.com/repos/Owner/repo.name/releases/latest");
    CHECK(github_release_api_url("bad/owner", "repo").isEmpty());
}

void testParseLatestRelease()
{
    std::string error;
    const QByteArray good = R"({
        "tag_name": "v1.4.2",
        "draft": false,
        "prerelease": false,
        "html_url": "https://github.com/owner/repo/releases/tag/v1.4.2",
        "published_at": "2026-11-01T10:00:00Z",
        "assets": [
            {"name": "App-1.4.2-x86_64.AppImage", "browser_download_url": "https://github.com/owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage", "size": 123456789, "digest": "sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"},
            {"name": "App-1.4.2-aarch64.AppImage", "browser_download_url": "https://github.com/owner/repo/releases/download/v1.4.2/App-1.4.2-aarch64.AppImage", "size": 98765432}
        ]
    })";
    const auto release = parse_github_latest_release(good, "App-*-x86_64.AppImage", error);
    CHECK(release.has_value());
    CHECK(error.empty());
    if (release) {
        CHECK_EQ_STR(release->tag_name, "v1.4.2");
        CHECK_EQ_STR(release->version, "1.4.2");
        CHECK_EQ_STR(release->published_at_utc, "2026-11-01T10:00:00Z");
        CHECK_EQ_STR(release->html_url,
                     "https://github.com/owner/repo/releases/tag/v1.4.2");
        CHECK(release->has_matching_asset);
        CHECK_EQ_STR(release->matched_asset_name, "App-1.4.2-x86_64.AppImage");
        CHECK_EQ_STR(release->matched_asset_download_url,
                     "https://github.com/owner/repo/releases/download/v1.4.2/App-1.4.2-x86_64.AppImage");
        CHECK(release->matched_asset_size == 123456789ULL);
        CHECK_EQ_STR(release->matched_asset_sha256,
                     "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
        CHECK(release->detail.empty());
    }

    const auto question = parse_github_latest_release(good, "App-?.4.2-x86_64.AppImage", error);
    CHECK(question.has_value());
    if (question)
        CHECK(question->has_matching_asset);

    const auto noMatch = parse_github_latest_release(good, "Other-*.AppImage", error);
    CHECK(noMatch.has_value());
    if (noMatch) {
        CHECK(!noMatch->has_matching_asset);
        CHECK_EQ_STR(noMatch->version, "1.4.2");
        CHECK(noMatch->detail.find("Other-*.AppImage") != std::string::npos);
    }

    const auto noPattern = parse_github_latest_release(good, "", error);
    CHECK(noPattern.has_value());
    if (noPattern) {
        CHECK(!noPattern->has_matching_asset);
        CHECK(!noPattern->detail.empty());
    }

    const QByteArray plainTag = R"({"tag_name": "2.0.0", "assets": []})";
    const auto plain = parse_github_latest_release(plainTag, "", error);
    CHECK(plain.has_value());
    if (plain)
        CHECK_EQ_STR(plain->version, "2.0.0");

    const QByteArray nightlyTag = R"({"tag_name": "nightly", "assets": []})";
    const auto nightly = parse_github_latest_release(nightlyTag, "", error);
    CHECK(nightly.has_value());
    if (nightly) {
        CHECK(nightly->version.empty());
        CHECK(!nightly->detail.empty());
    }

    const QByteArray draft = R"({"tag_name": "v1.0.0", "draft": true, "assets": []})";
    error.clear();
    CHECK(!parse_github_latest_release(draft, "", error).has_value());
    CHECK(!error.empty());

    const QByteArray prerelease = R"({"tag_name": "v1.0.0", "prerelease": true, "assets": []})";
    error.clear();
    CHECK(!parse_github_latest_release(prerelease, "", error).has_value());
    CHECK(!error.empty());

    error.clear();
    CHECK(!parse_github_latest_release("not json", "", error).has_value());
    CHECK(!error.empty());

    error.clear();
    CHECK(!parse_github_latest_release("[1,2,3]", "", error).has_value());
    CHECK(!error.empty());

    error.clear();
    CHECK(!parse_github_latest_release(R"({"assets": []})", "", error).has_value());
    CHECK(!error.empty());

    error.clear();
    CHECK(!parse_github_latest_release(QByteArray(1024 * 1024 + 1, 'x'), "", error).has_value());
    CHECK(!error.empty());

    const QByteArray insecureAsset = R"({
        "tag_name": "v3.0.0",
        "assets": [{"name": "App.AppImage", "browser_download_url": "http://example.com/App.AppImage", "size": 10}]
    })";
    const auto insecure = parse_github_latest_release(insecureAsset, "App.AppImage", error);
    CHECK(insecure.has_value());
    if (insecure) {
        CHECK(insecure->has_matching_asset);
        CHECK(insecure->matched_asset_download_url.empty());
        CHECK(insecure->matched_asset_sha256.empty());
    }

    const QByteArray badDigest = R"({
        "tag_name": "v3.0.1",
        "assets": [{"name": "App.AppImage", "browser_download_url": "https://github.com/owner/repo/releases/download/v3.0.1/App.AppImage", "size": 10, "digest": "sha256:not-hex"}, {"name": "App.AppImage", "digest": "md5:abc"}]
    })";
    const auto bad = parse_github_latest_release(badDigest, "App.AppImage", error);
    CHECK(bad.has_value());
    if (bad) {
        CHECK(bad->matched_asset_sha256.empty());
        CHECK_EQ_STR(bad->matched_asset_download_url,
                     "https://github.com/owner/repo/releases/download/v3.0.1/App.AppImage");
    }
}

void testCompareVersions()
{
    CHECK(compare_desktop_versions("1.2.0", "1.2.1") == DesktopVersionRelation::candidate);
    CHECK(compare_desktop_versions("1.2.0", "1.2.0") == DesktopVersionRelation::up_to_date);
    CHECK(compare_desktop_versions("1.2", "1.2.0") == DesktopVersionRelation::up_to_date);
    CHECK(compare_desktop_versions("v1.2.0", "1.2.0") == DesktopVersionRelation::up_to_date);
    CHECK(compare_desktop_versions("1.2.0", "v1.2.1") == DesktopVersionRelation::candidate);
    CHECK(compare_desktop_versions("2.0.0", "1.9.9") == DesktopVersionRelation::installed_newer);
    CHECK(compare_desktop_versions("1.10.0", "1.9.0") == DesktopVersionRelation::installed_newer);
    CHECK(compare_desktop_versions("1.2.0", "1.2.0-beta.1") == DesktopVersionRelation::installed_newer);
    CHECK(compare_desktop_versions("1.2.0-beta.1", "1.2.0") == DesktopVersionRelation::candidate);
    CHECK(compare_desktop_versions("1.2.0-beta.1", "1.2.0-beta.2") == DesktopVersionRelation::candidate);
    CHECK(compare_desktop_versions("1.2.0-beta.2", "1.2.0-beta.10") == DesktopVersionRelation::candidate);
    CHECK(compare_desktop_versions("1.2.0-alpha", "1.2.0-alpha.1") == DesktopVersionRelation::candidate);
    CHECK(compare_desktop_versions("1.2.0+build5", "1.2.0") == DesktopVersionRelation::up_to_date);
    CHECK(compare_desktop_versions("1.2.0", "1.2") == DesktopVersionRelation::up_to_date);
    CHECK(compare_desktop_versions("abc", "1.0") == DesktopVersionRelation::unknown);
    CHECK(compare_desktop_versions("1.2", "") == DesktopVersionRelation::unknown);
    CHECK(compare_desktop_versions("1..2", "1.0") == DesktopVersionRelation::unknown);
    CHECK(compare_desktop_versions("1.2.3.4.5", "1.0") == DesktopVersionRelation::unknown);
    CHECK(compare_desktop_versions("1.2-", "1.2") == DesktopVersionRelation::unknown);

    CHECK_EQ_STR(desktop_version_relation_name(DesktopVersionRelation::candidate), "candidate");
    CHECK_EQ_STR(desktop_version_relation_name(DesktopVersionRelation::up_to_date), "up_to_date");
    CHECK_EQ_STR(desktop_version_relation_name(DesktopVersionRelation::installed_newer),
                 "installed_newer");
    CHECK_EQ_STR(desktop_version_relation_name(DesktopVersionRelation::unknown), "unknown");
}

void testInspectAppImage()
{
    QTemporaryDir dir;
    CHECK(dir.isValid());

    const AppImageInspection missingPlain = inspect_appimage(dir.filePath("missing"));
    CHECK(!missingPlain.is_appimage);
    CHECK(!missingPlain.error.empty());

    const AppImageInspection missingAppImage = inspect_appimage(dir.filePath("missing.AppImage"));
    CHECK(missingAppImage.is_appimage);
    CHECK(!missingAppImage.error.empty());

    const QString textPath = writeFile(dir, "fake.AppImage", QByteArray("not an elf image, plain text padding padding padding padding padding"));
    const AppImageInspection fake = inspect_appimage(textPath);
    CHECK(fake.is_appimage);
    CHECK(!fake.has_update_info);
    CHECK(fake.error.find("魔数") != std::string::npos);

    const QString plainPath = writeFile(dir, "plain.bin", QByteArray("not an elf image, plain text padding padding padding padding padding"));
    const AppImageInspection plain = inspect_appimage(plainPath);
    CHECK(!plain.is_appimage);
    CHECK(!plain.error.empty());

    const QByteArray info("gh-releases-zsync|owner|repo|latest|App-*.AppImage");
    const QString goodPath = writeFile(dir, "good.AppImage", elfWithUpdInfo(true, info, true));
    const AppImageInspection good = inspect_appimage(goodPath);
    CHECK(good.is_appimage);
    CHECK(good.has_update_info);
    CHECK(good.error.empty());
    CHECK_EQ_STR(good.update_info.kind, "gh-releases-zsync");
    CHECK_EQ_STR(good.update_info.github_owner, "owner");
    CHECK(good.update_info.github_releases_supported);

    const QString elfOnlyPath = writeFile(dir, "elfonly.AppImage",
                                          buildElf(true, {ElfSectionSpec{QByteArray(".text"), 1, QByteArray("code")}}, false));
    const AppImageInspection elfOnly = inspect_appimage(elfOnlyPath);
    CHECK(elfOnly.is_appimage);
    CHECK(!elfOnly.has_update_info);
    CHECK(!elfOnly.error.empty());

    const QString noInfoPath = writeFile(dir, "noinfo.AppImage", elfWithUpdInfo(true, QByteArray(), true));
    const AppImageInspection noInfo = inspect_appimage(noInfoPath);
    CHECK(noInfo.is_appimage);
    CHECK(!noInfo.has_update_info);
    CHECK(!noInfo.error.empty());

    const QString invalidPath = writeFile(dir, "invalid.AppImage",
                                          elfWithUpdInfo(true, QByteArray("|broken"), true));
    const AppImageInspection invalid = inspect_appimage(invalidPath);
    CHECK(invalid.is_appimage);
    CHECK(invalid.has_update_info);
    CHECK_EQ_STR(invalid.update_info.kind, "invalid");
    CHECK(!invalid.error.empty());

    const QString extensionlessPath = writeFile(dir, "good-binary", elfWithUpdInfo(true, info, true));
    const AppImageInspection extensionless = inspect_appimage(extensionlessPath);
    CHECK(extensionless.is_appimage);
    CHECK(extensionless.has_update_info);
}

} // namespace

int main()
{
    testReadUpdInfo();
    testParseUpdateInformation();
    testGithubCoordinateAndUrl();
    testParseLatestRelease();
    testCompareVersions();
    testInspectAppImage();
    if (failures != 0) {
        std::fprintf(stderr, "desktop_update_source_tests: %d failure(s)\n", failures);
        return 1;
    }
    std::printf("desktop_update_source_tests: all checks passed\n");
    return 0;
}
