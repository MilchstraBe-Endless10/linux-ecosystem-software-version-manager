#include "desktop_update_source.hpp"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace ecosystem::inventory::desktop {
namespace {

bool is_printable_ascii(const std::string &value)
{
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return character >= 0x20 && character <= 0x7e;
    });
}

std::string trim_ascii(const std::string &value)
{
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin])) != 0)
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0)
        --end;
    return value.substr(begin, end - begin);
}

bool is_safe_token(const std::string &value, std::size_t max_length)
{
    if (value.empty() || value.size() > max_length || value == "." || value == ".."
        || value.front() == '-')
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) != 0 || character == '.' || character == '_'
            || character == '-';
    });
}

bool is_safe_asset_pattern(const std::string &value)
{
    if (value.empty() || value.size() > 200 || value == "." || value == ".."
        || value.front() == '-')
        return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char character) {
        return std::isalnum(character) != 0 || character == '.' || character == '_'
            || character == '*' || character == '?' || character == '+' || character == '-';
    });
}

std::uint16_t read_le16(const QByteArray &bytes, int offset)
{
    const auto *data = reinterpret_cast<const unsigned char *>(bytes.constData() + offset);
    return static_cast<std::uint16_t>(data[0]) | (static_cast<std::uint16_t>(data[1]) << 8);
}

std::uint32_t read_le32(const QByteArray &bytes, int offset)
{
    const auto *data = reinterpret_cast<const unsigned char *>(bytes.constData() + offset);
    return static_cast<std::uint32_t>(data[0])
        | (static_cast<std::uint32_t>(data[1]) << 8)
        | (static_cast<std::uint32_t>(data[2]) << 16)
        | (static_cast<std::uint32_t>(data[3]) << 24);
}

std::uint64_t read_le64(const QByteArray &bytes, int offset)
{
    const auto *data = reinterpret_cast<const unsigned char *>(bytes.constData() + offset);
    std::uint64_t value = 0;
    for (int index = 7; index >= 0; --index)
        value = (value << 8) | data[index];
    return value;
}

bool range_within(std::uint64_t offset, std::uint64_t size, std::uint64_t total)
{
    return offset <= total && size <= total - offset;
}

struct ElfSectionHeader {
    std::uint32_t name_offset = 0;
    std::uint32_t type = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

bool read_section_header(const QByteArray &table, int index, bool is64,
                         ElfSectionHeader *header)
{
    const int entrySize = is64 ? 64 : 40;
    const int base = index * entrySize;
    if (base < 0 || base + entrySize > table.size())
        return false;
    header->name_offset = read_le32(table, base);
    header->type = read_le32(table, base + 4);
    if (is64) {
        header->offset = read_le64(table, base + 24);
        header->size = read_le64(table, base + 32);
    } else {
        header->offset = read_le32(table, base + 16);
        header->size = read_le32(table, base + 20);
    }
    return true;
}

bool has_appimage_magic(const QByteArray &header)
{
    return header.size() >= 11 && header.startsWith("\x7f" "ELF")
        && header.at(8) == 'A' && header.at(9) == 'I'
        && (static_cast<unsigned char>(header.at(10)) == 1
            || static_cast<unsigned char>(header.at(10)) == 2);
}

std::string section_name(const QByteArray &stringTable, std::uint32_t offset)
{
    if (offset >= static_cast<std::uint32_t>(stringTable.size()))
        return {};
    const auto *start = stringTable.constData() + offset;
    const int remaining = stringTable.size() - static_cast<int>(offset);
    const void *nul = std::memchr(start, '\0', static_cast<std::size_t>(remaining));
    const int length = nul
        ? static_cast<int>(static_cast<const char *>(nul) - start) : remaining;
    return std::string(start, static_cast<std::size_t>(length));
}

bool read_appimage_updinfo_impl(const QString &path, std::string &error,
                                std::optional<std::string> *value)
{
    QFile file(path);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        error = "AppImage 文件不存在或不是普通文件";
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        error = "无法读取 AppImage 文件：" + file.errorString().toStdString();
        return false;
    }
    const std::uint64_t fileSize = static_cast<std::uint64_t>(file.size());
    if (fileSize < 64) {
        error = "文件小于 ELF 头长度";
        return false;
    }
    const QByteArray header = file.read(64);
    if (header.size() < 64 || !header.startsWith("\x7f" "ELF")) {
        error = "缺少 ELF 魔数";
        return false;
    }
    const unsigned char elfClass = static_cast<unsigned char>(header.at(4));
    const unsigned char elfData = static_cast<unsigned char>(header.at(5));
    if (elfClass != 1 && elfClass != 2) {
        error = "不支持的 ELF class";
        return false;
    }
    if (elfData != 1) {
        error = "不支持的 ELF 字节序（仅支持小端）";
        return false;
    }
    const bool is64 = elfClass == 2;
    const std::uint64_t shoff = is64 ? read_le64(header, 0x28) : read_le32(header, 0x20);
    const std::uint16_t shentsize = read_le16(header, is64 ? 0x3a : 0x2e);
    const std::uint16_t shnum = read_le16(header, is64 ? 0x3c : 0x30);
    const std::uint16_t shstrndx = read_le16(header, is64 ? 0x3e : 0x32);
    if (shoff == 0 || shnum == 0 || shnum > 4096 || shentsize != (is64 ? 64 : 40)
        || shstrndx >= shnum) {
        error = "ELF section 头表无效或不受支持";
        return false;
    }
    const std::uint64_t tableSize = static_cast<std::uint64_t>(shnum) * shentsize;
    if (!range_within(shoff, tableSize, fileSize)) {
        error = "ELF section 头表超出文件范围";
        return false;
    }
    if (!file.seek(static_cast<qint64>(shoff))) {
        error = "无法定位 ELF section 头表";
        return false;
    }
    const QByteArray table = file.read(static_cast<qint64>(tableSize));
    if (static_cast<std::uint64_t>(table.size()) != tableSize) {
        error = "ELF section 头表读取不完整";
        return false;
    }
    ElfSectionHeader stringHeader;
    if (!read_section_header(table, shstrndx, is64, &stringHeader)) {
        error = "无法读取 section 名称表头";
        return false;
    }
    if (stringHeader.type != 3 || stringHeader.size == 0
        || stringHeader.size > 1024 * 1024
        || !range_within(stringHeader.offset, stringHeader.size, fileSize)) {
        error = "ELF section 名称表无效";
        return false;
    }
    if (!file.seek(static_cast<qint64>(stringHeader.offset))) {
        error = "无法定位 section 名称表";
        return false;
    }
    const QByteArray stringTable = file.read(static_cast<qint64>(stringHeader.size));
    if (static_cast<std::uint64_t>(stringTable.size()) != stringHeader.size) {
        error = "section 名称表读取不完整";
        return false;
    }

    bool found = false;
    ElfSectionHeader target;
    for (int index = 0; index < shnum; ++index) {
        ElfSectionHeader section;
        if (!read_section_header(table, index, is64, &section)) {
            error = "无法读取 ELF section 头";
            return false;
        }
        if (section.name_offset >= static_cast<std::uint32_t>(stringTable.size()))
            continue;
        if (section_name(stringTable, section.name_offset) != ".upd_info")
            continue;
        if (found) {
            error = "ELF 中存在多个 .upd_info 段";
            return false;
        }
        if (section.type != 1) {
            error = ".upd_info 段类型不是 SHT_PROGBITS";
            return false;
        }
        if (section.size == 0 || section.size > 4096
            || !range_within(section.offset, section.size, fileSize)) {
            error = ".upd_info 段大小或偏移无效";
            return false;
        }
        target = section;
        found = true;
    }
    if (!found) {
        error = "ELF 中没有 .upd_info 段";
        return false;
    }
    if (!file.seek(static_cast<qint64>(target.offset))) {
        error = "无法定位 .upd_info 段";
        return false;
    }
    QByteArray raw = file.read(static_cast<qint64>(target.size));
    if (static_cast<std::uint64_t>(raw.size()) != target.size) {
        error = ".upd_info 段读取不完整";
        return false;
    }
    while (!raw.isEmpty()
           && (raw.back() == '\0' || raw.back() == '\n' || raw.back() == '\r'
               || raw.back() == ' ' || raw.back() == '\t')) {
        raw.chop(1);
    }
    while (!raw.isEmpty()
           && (raw.front() == '\n' || raw.front() == '\r' || raw.front() == ' '
               || raw.front() == '\t')) {
        raw.remove(0, 1);
    }
    if (raw.isEmpty()) {
        error = ".upd_info 段为空";
        return false;
    }
    if (raw.size() > 2048) {
        error = ".upd_info 段超过 2048 字节";
        return false;
    }
    const std::string text(raw.constData(), static_cast<std::size_t>(raw.size()));
    if (!is_printable_ascii(text) || text.find('\0') != std::string::npos) {
        error = ".upd_info 段包含 NUL 或不可打印字符";
        return false;
    }
    if (value)
        *value = text;
    return true;
}

bool wildcard_match(const std::string &text, const std::string &pattern)
{
    std::size_t t = 0;
    std::size_t p = 0;
    std::size_t star = std::string::npos;
    std::size_t matched = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
            ++t;
            ++p;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            matched = t;
        } else if (star != std::string::npos) {
            p = star + 1;
            t = ++matched;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}

bool is_numeric_identifier(const std::string &value)
{
    return !value.empty() && value.size() <= 18
        && std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return character >= '0' && character <= '9';
        });
}

std::string trim_numeric_zeros(const std::string &value)
{
    std::size_t index = 0;
    while (index + 1 < value.size() && value[index] == '0')
        ++index;
    return value.substr(index);
}

int compare_numeric_strings(const std::string &left, const std::string &right)
{
    const std::string a = trim_numeric_zeros(left);
    const std::string b = trim_numeric_zeros(right);
    if (a.size() != b.size())
        return a.size() < b.size() ? -1 : 1;
    if (a == b)
        return 0;
    return a < b ? -1 : 1;
}

bool split_desktop_version(const std::string &input, std::vector<std::string> *core,
                           std::vector<std::string> *prerelease)
{
    std::string value = trim_ascii(input);
    if (value.empty() || value.size() > 100)
        return false;
    if (value.front() == 'v' || value.front() == 'V')
        value.erase(value.begin());
    const std::size_t build = value.find('+');
    if (build != std::string::npos)
        value.erase(build);
    const std::size_t dash = value.find('-');
    std::string corePart = value;
    std::string prePart;
    if (dash != std::string::npos) {
        corePart = value.substr(0, dash);
        prePart = value.substr(dash + 1);
        if (prePart.empty())
            return false;
    }
    if (corePart.empty())
        return false;
    std::size_t start = 0;
    while (start <= corePart.size()) {
        const std::size_t next = corePart.find('.', start);
        const std::string segment = next == std::string::npos
            ? corePart.substr(start) : corePart.substr(start, next - start);
        if (!is_numeric_identifier(segment))
            return false;
        core->push_back(segment);
        if (next == std::string::npos)
            break;
        start = next + 1;
    }
    if (core->empty() || core->size() > 4)
        return false;
    if (!prePart.empty()) {
        std::size_t preStart = 0;
        while (preStart <= prePart.size()) {
            const std::size_t next = prePart.find('.', preStart);
            const std::string identifier = next == std::string::npos
                ? prePart.substr(preStart) : prePart.substr(preStart, next - preStart);
            if (identifier.empty() || identifier.size() > 32
                || !std::all_of(identifier.begin(), identifier.end(),
                       [](unsigned char character) {
                           return std::isalnum(character) != 0 || character == '-';
                       })) {
                return false;
            }
            prerelease->push_back(identifier);
            if (next == std::string::npos)
                break;
            preStart = next + 1;
        }
    }
    return true;
}

std::optional<int> compare_desktop_versions_raw(const std::string &left,
                                                const std::string &right)
{
    std::vector<std::string> leftCore;
    std::vector<std::string> leftPre;
    std::vector<std::string> rightCore;
    std::vector<std::string> rightPre;
    if (!split_desktop_version(left, &leftCore, &leftPre)
        || !split_desktop_version(right, &rightCore, &rightPre))
        return std::nullopt;
    const std::size_t coreCount = std::max(leftCore.size(), rightCore.size());
    for (std::size_t index = 0; index < coreCount; ++index) {
        const std::string a = index < leftCore.size() ? leftCore[index] : "0";
        const std::string b = index < rightCore.size() ? rightCore[index] : "0";
        const int result = compare_numeric_strings(a, b);
        if (result != 0)
            return result;
    }
    if (leftPre.empty() && rightPre.empty())
        return 0;
    if (leftPre.empty())
        return 1;
    if (rightPre.empty())
        return -1;
    const std::size_t count = std::min(leftPre.size(), rightPre.size());
    for (std::size_t index = 0; index < count; ++index) {
        const bool aNumeric = is_numeric_identifier(leftPre[index]);
        const bool bNumeric = is_numeric_identifier(rightPre[index]);
        if (aNumeric && bNumeric) {
            const int result = compare_numeric_strings(leftPre[index], rightPre[index]);
            if (result != 0)
                return result;
        } else if (aNumeric != bNumeric) {
            return aNumeric ? -1 : 1;
        } else if (leftPre[index] != rightPre[index]) {
            return leftPre[index] < rightPre[index] ? -1 : 1;
        }
    }
    if (leftPre.size() == rightPre.size())
        return 0;
    return leftPre.size() < rightPre.size() ? -1 : 1;
}

} // namespace

bool is_safe_github_coordinate(const std::string &owner, const std::string &repo)
{
    return is_safe_token(owner, 100) && is_safe_token(repo, 100);
}

std::optional<std::string> read_appimage_updinfo(const QString &path, std::string &error)
{
    error.clear();
    std::optional<std::string> value;
    if (!read_appimage_updinfo_impl(path, error, &value))
        return std::nullopt;
    return value;
}

std::optional<AppImageUpdateInfo> parse_appimage_update_information(
    const std::string &information)
{
    const std::string raw = trim_ascii(information);
    if (raw.empty() || raw.size() > 2048 || !is_printable_ascii(raw))
        return std::nullopt;
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= raw.size()) {
        const std::size_t next = raw.find('|', start);
        parts.push_back(next == std::string::npos
            ? raw.substr(start) : raw.substr(start, next - start));
        if (next == std::string::npos)
            break;
        start = next + 1;
    }
    if (parts.empty() || parts[0].empty())
        return std::nullopt;
    AppImageUpdateInfo info;
    info.raw = raw;
    info.kind = parts[0];
    if (info.kind == "gh-releases-zsync") {
        if (parts.size() != 5) {
            info.detail = "gh-releases-zsync 需要 5 个字段，格式无效";
            return info;
        }
        const std::string &owner = parts[1];
        const std::string &repo = parts[2];
        const std::string &tag = parts[3];
        const std::string &pattern = parts[4];
        if (!is_safe_github_coordinate(owner, repo)) {
            info.detail = "gh-releases-zsync 的 GitHub 坐标无效";
            return info;
        }
        if (!is_safe_token(tag, 100)) {
            info.detail = "gh-releases-zsync 的 tag 无效";
            return info;
        }
        if (!is_safe_asset_pattern(pattern)) {
            info.detail = "gh-releases-zsync 的资产模式无效";
            return info;
        }
        info.github_owner = owner;
        info.github_repo = repo;
        info.github_tag = tag;
        info.github_pattern = pattern;
        info.github_releases_supported = tag == "latest";
        info.detail = info.github_releases_supported
            ? "gh-releases-zsync · latest 通道"
            : "gh-releases-zsync 指定 tag，当前只读检查仅支持 latest 通道";
        return info;
    }
    if (info.kind == "zsync") {
        info.detail = "zsync 直链更新信息暂不提供只读版本查询";
        return info;
    }
    if (info.kind == "bintray-zsync") {
        info.detail = "bintray-zsync 已弃用，不提供只读检查";
        return info;
    }
    if (info.kind == "pling-v1-zsync") {
        info.detail = "pling-v1-zsync 暂不提供只读检查";
        return info;
    }
    info.detail = "不支持的 AppImage 更新信息类型："
        + info.kind.substr(0, 40);
    return info;
}

AppImageInspection inspect_appimage(const QString &path)
{
    AppImageInspection inspection;
    const bool extension = path.endsWith(QStringLiteral(".AppImage"), Qt::CaseInsensitive);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile() || !info.isReadable()) {
        inspection.is_appimage = extension;
        inspection.error = extension
            ? "AppImage 文件不存在或不可读" : "不是 AppImage 文件";
        return inspection;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        inspection.is_appimage = extension;
        inspection.error = "无法读取文件：" + file.errorString().toStdString();
        return inspection;
    }
    const QByteArray header = file.read(16);
    file.close();
    if (!has_appimage_magic(header)) {
        inspection.is_appimage = extension;
        inspection.error = extension
            ? "文件扩展名为 .AppImage 但缺少 AppImage ELF 魔数"
            : "不是 AppImage 文件";
        return inspection;
    }
    inspection.is_appimage = true;
    std::string error;
    const auto raw = read_appimage_updinfo(path, error);
    if (!raw) {
        inspection.error = error;
        return inspection;
    }
    inspection.has_update_info = true;
    const auto parsed = parse_appimage_update_information(*raw);
    if (!parsed) {
        inspection.update_info.raw = *raw;
        inspection.update_info.kind = "invalid";
        inspection.error = ".upd_info 更新信息格式无效";
        return inspection;
    }
    inspection.update_info = *parsed;
    return inspection;
}

QUrl github_release_api_url(const std::string &owner, const std::string &repo)
{
    if (!is_safe_github_coordinate(owner, repo))
        return {};
    return QUrl(QStringLiteral("https://api.github.com/repos/%1/%2/releases/latest")
                    .arg(QString::fromStdString(owner), QString::fromStdString(repo)));
}

std::optional<GithubLatestRelease> parse_github_latest_release(
    const QByteArray &body, const std::string &asset_pattern, std::string &error)
{
    error.clear();
    if (body.size() > 1024 * 1024) {
        error = "GitHub Releases 响应超过 1 MiB 上限";
        return std::nullopt;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = "GitHub Releases 响应不是有效 JSON 对象";
        return std::nullopt;
    }
    const QJsonObject object = document.object();
    if (object.value(QStringLiteral("draft")).toBool()
        || object.value(QStringLiteral("prerelease")).toBool()) {
        error = "latest release 标记为 draft 或 prerelease；未使用";
        return std::nullopt;
    }
    const QString tag = object.value(QStringLiteral("tag_name")).toString().trimmed();
    if (tag.isEmpty() || tag.size() > 128) {
        error = "latest release 缺少有效的 tag_name";
        return std::nullopt;
    }
    GithubLatestRelease release;
    release.tag_name = tag.toStdString();
    QString normalized = tag;
    if (normalized.size() >= 2 && (normalized.at(0) == QLatin1Char('v')
                                   || normalized.at(0) == QLatin1Char('V'))
        && normalized.at(1).isDigit()) {
        normalized.remove(0, 1);
    }
    bool versionValid = !normalized.isEmpty() && normalized.size() <= 100
        && normalized.at(0).isDigit();
    if (versionValid) {
        for (const QChar character : normalized) {
            if (!character.isLetterOrNumber() && character != QLatin1Char('.')
                && character != QLatin1Char('+') && character != QLatin1Char('_')
                && character != QLatin1Char('-')) {
                versionValid = false;
                break;
            }
        }
    }
    if (versionValid) {
        release.version = normalized.toStdString();
    } else {
        release.detail = "发布 tag 不是可比较的版本号：" + release.tag_name;
    }
    const QString htmlUrl = object.value(QStringLiteral("html_url")).toString();
    if (htmlUrl.startsWith(QStringLiteral("https://github.com/")) && htmlUrl.size() <= 512)
        release.html_url = htmlUrl.toStdString();
    const QString publishedAt = object.value(QStringLiteral("published_at")).toString();
    if (publishedAt.size() <= 64)
        release.published_at_utc = publishedAt.toStdString();
    if (!asset_pattern.empty()) {
        const QJsonArray assets = object.value(QStringLiteral("assets")).toArray();
        for (const QJsonValue &value : assets) {
            if (!value.isObject())
                continue;
            const QJsonObject asset = value.toObject();
            const QString name = asset.value(QStringLiteral("name")).toString();
            if (name.isEmpty() || name.size() > 255)
                continue;
            if (!wildcard_match(name.toStdString(), asset_pattern))
                continue;
            release.matched_asset_name = name.toStdString();
            const QString downloadUrl = asset.value(
                QStringLiteral("browser_download_url")).toString();
            if (downloadUrl.startsWith(QStringLiteral("https://")) && downloadUrl.size() <= 512)
                release.matched_asset_download_url = downloadUrl.toStdString();
            const double size = asset.value(QStringLiteral("size")).toDouble(-1.0);
            if (size >= 0.0 && size <= 1.0e12)
                release.matched_asset_size = static_cast<std::uint64_t>(size);
            const QString digest = asset.value(QStringLiteral("digest")).toString().trimmed();
            if (digest.startsWith(QStringLiteral("sha256:"), Qt::CaseInsensitive)) {
                const QString hex = digest.mid(7).toLower();
                if (hex.size() == 64) {
                    bool validHex = true;
                    for (const QChar character : hex) {
                        if (!((character >= QLatin1Char('0') && character <= QLatin1Char('9'))
                              || (character >= QLatin1Char('a') && character <= QLatin1Char('f')))) {
                            validHex = false;
                            break;
                        }
                    }
                    if (validHex)
                        release.matched_asset_sha256 = hex.toStdString();
                }
            }
            release.has_matching_asset = true;
            break;
        }
        if (!release.has_matching_asset) {
            if (!release.detail.empty())
                release.detail += "；";
            release.detail += "未找到匹配资产模式 " + asset_pattern + " 的发布资产";
        }
    } else if (release.detail.empty()) {
        release.detail = "未指定资产模式；仅核对最新发布版本";
    }
    return release;
}

DesktopVersionRelation compare_desktop_versions(const std::string &installed,
                                                const std::string &latest)
{
    const auto result = compare_desktop_versions_raw(latest, installed);
    if (!result)
        return DesktopVersionRelation::unknown;
    if (*result > 0)
        return DesktopVersionRelation::candidate;
    if (*result == 0)
        return DesktopVersionRelation::up_to_date;
    return DesktopVersionRelation::installed_newer;
}

std::string desktop_version_relation_name(DesktopVersionRelation relation)
{
    switch (relation) {
    case DesktopVersionRelation::candidate: return "candidate";
    case DesktopVersionRelation::up_to_date: return "up_to_date";
    case DesktopVersionRelation::installed_newer: return "installed_newer";
    case DesktopVersionRelation::unknown: return "unknown";
    }
    return "unknown";
}

} // namespace ecosystem::inventory::desktop
