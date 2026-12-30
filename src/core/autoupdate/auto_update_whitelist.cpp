#include "auto_update_whitelist.hpp"

#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cctype>

namespace ecosystem::core::autoupdate {
namespace {

constexpr int kMaxJsonBytes = 256 * 1024;
constexpr std::size_t kMaxEntries = 64;
constexpr std::size_t kMaxIdentity = 256;
constexpr std::size_t kMaxSourceIdentity = 512;
constexpr std::size_t kMaxDetail = 512;
constexpr std::size_t kMaxDisplayName = 128;

struct ParsedVersion {
    long long major = 0;
    long long minor = 0;
    long long patch = 0;
    bool prerelease = false;
};

bool allowed_manager(const std::string &manager)
{
    return manager == "npm" || manager == "pnpm" || manager == "bun"
        || manager == "pipx" || manager == "mise" || manager == "uv";
}

bool parse_utc(const std::string &value)
{
    if (value.empty())
        return false;
    const QString text = QString::fromStdString(value);
    QDateTime parsed = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(text, Qt::ISODate);
    return parsed.isValid();
}

bool parse_version(const std::string &raw, ParsedVersion *out)
{
    if (!out)
        return false;
    std::string text = raw;
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.erase(text.begin());
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.pop_back();
    if (text.size() > 1 && (text.front() == 'v' || text.front() == 'V'))
        text.erase(text.begin());
    if (text.empty())
        return false;
    const std::size_t plus = text.find('+');
    if (plus != std::string::npos)
        text.erase(plus);
    bool prerelease = false;
    const std::size_t dash = text.find('-');
    if (dash != std::string::npos) {
        prerelease = true;
        text.erase(dash);
    }
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t dot = text.find('.', start);
        const std::size_t end = dot == std::string::npos ? text.size() : dot;
        parts.push_back(text.substr(start, end - start));
        if (dot == std::string::npos)
            break;
        start = dot + 1;
    }
    if (parts.empty() || parts.size() > 3)
        return false;
    long long numbers[3] = {0, 0, 0};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].empty() || parts[i].size() > 9)
            return false;
        for (char ch : parts[i]) {
            if (!std::isdigit(static_cast<unsigned char>(ch)))
                return false;
        }
        numbers[i] = std::stoll(parts[i]);
    }
    ParsedVersion parsed;
    parsed.major = numbers[0];
    parsed.minor = numbers[1];
    parsed.patch = numbers[2];
    parsed.prerelease = prerelease;
    *out = parsed;
    return true;
}

bool version_less_or_equal(const ParsedVersion &a, const ParsedVersion &b)
{
    if (a.major != b.major)
        return a.major < b.major;
    if (a.minor != b.minor)
        return a.minor < b.minor;
    return a.patch <= b.patch;
}

bool bounded(const std::string &value, std::size_t maximum)
{
    return value.size() <= maximum;
}

bool valid_result(const std::string &result)
{
    return result.empty() || result == "succeeded" || result == "failed"
        || result == "verification_mismatch" || result == "partial"
        || result == "skipped";
}

bool valid_entry_fields(const WhitelistEntry &entry, std::string *error)
{
    auto fail = [&](const std::string &message) {
        if (error)
            *error = message;
        return false;
    };
    if (entry.entry_id.empty()
        || entry.entry_id != make_entry_id(entry.manager, entry.scope,
                                           entry.instance_id, entry.package_id))
        return fail("白名单项身份与实例/管理器/scope/包名不一致。");
    if (entry.instance_id.empty() || !bounded(entry.instance_id, kMaxIdentity))
        return fail("白名单项缺少有效安装实例 ID。");
    if (entry.package_id.empty() || !bounded(entry.package_id, kMaxIdentity))
        return fail("白名单项缺少有效包名。");
    if (!allowed_manager(entry.manager))
        return fail("白名单项管理器不在 B3 允许的用户级 CLI 范围内。");
    if (entry.scope != "user")
        return fail("白名单项只允许用户级安装 scope。");
    if (!bounded(entry.display_name, kMaxDisplayName))
        return fail("白名单项显示名过长。");
    if (entry.source_id.empty() || !bounded(entry.source_id, kMaxIdentity))
        return fail("白名单项缺少来源 ID。");
    if (entry.source_identity_id.empty()
        || !bounded(entry.source_identity_id, kMaxSourceIdentity))
        return fail("白名单项缺少已验证的来源身份。");
    if (entry.version_policy != VersionPolicy::patch
        && entry.version_policy != VersionPolicy::minor)
        return fail("白名单项版本策略无效。");
    if (!entry.added_at_utc.empty() && !parse_utc(entry.added_at_utc))
        return fail("白名单项加入时间无效。");
    if (!entry.last_attempt_at_utc.empty() && !parse_utc(entry.last_attempt_at_utc))
        return fail("白名单项最近尝试时间无效。");
    if (!valid_result(entry.last_result))
        return fail("白名单项最近结果无效。");
    if (!bounded(entry.last_detail, kMaxDetail))
        return fail("白名单项最近详情过长。");
    return true;
}

bool read_bool(const QJsonObject &object, const QString &key, bool *value,
               bool required, bool fallback)
{
    const QJsonValue raw = object.value(key);
    if (raw.isUndefined()) {
        if (required)
            return false;
        *value = fallback;
        return true;
    }
    if (!raw.isBool())
        return false;
    *value = raw.toBool();
    return true;
}

bool read_string(const QJsonObject &object, const QString &key, std::string *value,
                 bool required, const std::string &fallback = {})
{
    const QJsonValue raw = object.value(key);
    if (raw.isUndefined()) {
        if (required)
            return false;
        *value = fallback;
        return true;
    }
    if (!raw.isString())
        return false;
    *value = raw.toString().toStdString();
    return true;
}

Evaluation blocked(const WhitelistEntry &entry, const std::string &reason)
{
    Evaluation result;
    result.decision = WhitelistDecision::blocked_high_risk;
    result.label = decision_label(result.decision);
    result.reason = reason;
    result.entry_id = entry.entry_id;
    return result;
}

} // namespace

const char *version_policy_name(VersionPolicy policy) noexcept
{
    switch (policy) {
    case VersionPolicy::patch: return "patch";
    case VersionPolicy::minor: return "minor";
    }
    return "minor";
}

const char *version_policy_label(VersionPolicy policy) noexcept
{
    switch (policy) {
    case VersionPolicy::patch: return "仅补丁更新";
    case VersionPolicy::minor: return "次版本与补丁更新";
    }
    return "次版本与补丁更新";
}

bool parse_version_policy(const std::string &name, VersionPolicy *policy) noexcept
{
    if (!policy)
        return false;
    if (name == "patch") {
        *policy = VersionPolicy::patch;
        return true;
    }
    if (name == "minor") {
        *policy = VersionPolicy::minor;
        return true;
    }
    return false;
}

const char *decision_name(WhitelistDecision decision) noexcept
{
    switch (decision) {
    case WhitelistDecision::eligible: return "eligible";
    case WhitelistDecision::disabled: return "disabled";
    case WhitelistDecision::rule_not_matched: return "rule_not_matched";
    case WhitelistDecision::paused: return "paused";
    case WhitelistDecision::blocked_high_risk: return "blocked_high_risk";
    case WhitelistDecision::waiting_manual_authorization:
        return "waiting_manual_authorization";
    case WhitelistDecision::manager_conflict: return "manager_conflict";
    case WhitelistDecision::source_unreachable: return "source_unreachable";
    }
    return "disabled";
}

const char *decision_label(WhitelistDecision decision) noexcept
{
    switch (decision) {
    case WhitelistDecision::eligible: return "符合自动更新条件";
    case WhitelistDecision::disabled: return "B3 总开关关闭（未执行）";
    case WhitelistDecision::rule_not_matched: return "规则不匹配（未执行）";
    case WhitelistDecision::paused: return "白名单项已暂停（未执行）";
    case WhitelistDecision::blocked_high_risk: return "因高风险被阻止（未执行）";
    case WhitelistDecision::waiting_manual_authorization:
        return "等待人工授权（未执行）";
    case WhitelistDecision::manager_conflict: return "管理器冲突（未执行）";
    case WhitelistDecision::source_unreachable: return "来源不可达（未执行）";
    }
    return "未执行";
}

bool validate_settings(const WhitelistSettings &settings, std::string *error)
{
    auto fail = [&](const std::string &message) {
        if (error)
            *error = message;
        return false;
    };
    if (settings.entries.size() > kMaxEntries)
        return fail("白名单项数量超过上限。");
    std::vector<std::string> seen;
    seen.reserve(settings.entries.size());
    for (const WhitelistEntry &entry : settings.entries) {
        std::string entryError;
        if (!valid_entry_fields(entry, &entryError))
            return fail(entryError);
        if (std::find(seen.cbegin(), seen.cend(), entry.entry_id) != seen.cend())
            return fail("白名单项身份重复。");
        seen.push_back(entry.entry_id);
    }
    if (error)
        error->clear();
    return true;
}

std::string settings_to_json(const WhitelistSettings &settings)
{
    QJsonArray entries;
    for (const WhitelistEntry &entry : settings.entries) {
        entries.append(QJsonObject{
            {QStringLiteral("entryId"), QString::fromStdString(entry.entry_id)},
            {QStringLiteral("instanceId"), QString::fromStdString(entry.instance_id)},
            {QStringLiteral("manager"), QString::fromStdString(entry.manager)},
            {QStringLiteral("scope"), QString::fromStdString(entry.scope)},
            {QStringLiteral("packageId"), QString::fromStdString(entry.package_id)},
            {QStringLiteral("displayName"), QString::fromStdString(entry.display_name)},
            {QStringLiteral("sourceId"), QString::fromStdString(entry.source_id)},
            {QStringLiteral("sourceIdentityId"),
             QString::fromStdString(entry.source_identity_id)},
            {QStringLiteral("versionPolicy"),
             QString::fromLatin1(version_policy_name(entry.version_policy))},
            {QStringLiteral("paused"), entry.paused},
            {QStringLiteral("addedAtUtc"), QString::fromStdString(entry.added_at_utc)},
            {QStringLiteral("lastAttemptAtUtc"),
             QString::fromStdString(entry.last_attempt_at_utc)},
            {QStringLiteral("lastResult"), QString::fromStdString(entry.last_result)},
            {QStringLiteral("lastDetail"), QString::fromStdString(entry.last_detail)}});
    }
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("enabled"), settings.enabled},
        {QStringLiteral("entries"), entries}};
    return QJsonDocument(object).toJson(QJsonDocument::Indented).toStdString();
}

bool settings_from_json(const std::string &json, WhitelistSettings *settings,
                        std::string *error)
{
    if (settings)
        *settings = WhitelistSettings{};
    auto fail = [&](const std::string &message) {
        if (settings)
            *settings = WhitelistSettings{};
        if (error)
            *error = message;
        return false;
    };
    if (!settings)
        return fail("白名单设置输出为空。");
    if (static_cast<int>(json.size()) > kMaxJsonBytes)
        return fail("白名单设置文件超过大小上限。");
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray::fromStdString(json), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail("白名单设置不是有效 JSON 对象。");
    const QJsonObject object = document.object();
    const QJsonValue schema = object.value(QStringLiteral("schemaVersion"));
    if (!schema.isDouble() || schema.toDouble() != 1.0)
        return fail("白名单设置 schemaVersion 不受支持。");
    WhitelistSettings candidate;
    if (!read_bool(object, QStringLiteral("enabled"), &candidate.enabled, true, false))
        return fail("白名单设置 enabled 字段无效。");
    const QJsonValue entriesValue = object.value(QStringLiteral("entries"));
    if (!entriesValue.isArray())
        return fail("白名单设置 entries 字段无效。");
    const QJsonArray entries = entriesValue.toArray();
    if (static_cast<std::size_t>(entries.size()) > kMaxEntries)
        return fail("白名单项数量超过上限。");
    for (const QJsonValue &value : entries) {
        if (!value.isObject())
            return fail("白名单项不是对象。");
        const QJsonObject item = value.toObject();
        WhitelistEntry entry;
        if (!read_string(item, QStringLiteral("entryId"), &entry.entry_id, true)
            || !read_string(item, QStringLiteral("instanceId"), &entry.instance_id, true)
            || !read_string(item, QStringLiteral("manager"), &entry.manager, true)
            || !read_string(item, QStringLiteral("scope"), &entry.scope, true)
            || !read_string(item, QStringLiteral("packageId"), &entry.package_id, true)
            || !read_string(item, QStringLiteral("displayName"), &entry.display_name, false)
            || !read_string(item, QStringLiteral("sourceId"), &entry.source_id, true)
            || !read_string(item, QStringLiteral("sourceIdentityId"),
                            &entry.source_identity_id, true))
            return fail("白名单项字段类型无效。");
        // Read version policy separately (kept explicit for fail-closed clarity).
        std::string policyName;
        if (!read_string(item, QStringLiteral("versionPolicy"), &policyName, true)
            || !parse_version_policy(policyName, &entry.version_policy))
            return fail("白名单项版本策略无效。");
        if (!read_bool(item, QStringLiteral("paused"), &entry.paused, false, false))
            return fail("白名单项 paused 字段无效。");
        if (!read_string(item, QStringLiteral("addedAtUtc"), &entry.added_at_utc, false)
            || !read_string(item, QStringLiteral("lastAttemptAtUtc"),
                            &entry.last_attempt_at_utc, false)
            || !read_string(item, QStringLiteral("lastResult"), &entry.last_result, false)
            || !read_string(item, QStringLiteral("lastDetail"), &entry.last_detail, false))
            return fail("白名单项时间或结果字段无效。");
        std::string validationError;
        if (!valid_entry_fields(entry, &validationError))
            return fail(validationError);
        candidate.entries.push_back(std::move(entry));
    }
    if (!validate_settings(candidate, error))
        return fail(error ? *error : "白名单设置校验失败。");
    *settings = candidate;
    if (error)
        error->clear();
    return true;
}

std::string make_entry_id(const std::string &manager, const std::string &scope,
                          const std::string &instance_id,
                          const std::string &package_id)
{
    return manager + "|" + scope + "|" + instance_id + "|" + package_id;
}

bool find_entry(const WhitelistSettings &settings, const std::string &entry_id,
                WhitelistEntry *entry)
{
    for (const WhitelistEntry &candidate : settings.entries) {
        if (candidate.entry_id == entry_id) {
            if (entry)
                *entry = candidate;
            return true;
        }
    }
    return false;
}

bool can_add_whitelist_entry(const CandidateFacts &candidate, std::string *error)
{
    auto fail = [&](const std::string &message) {
        if (error)
            *error = message;
        return false;
    };
    if (!allowed_manager(candidate.manager))
        return fail("该管理器不在 B3 允许的用户级 CLI 范围内（系统级、AUR、Flatpak/AppImage 资格标准未确认）。");
    if (candidate.scope != "user")
        return fail("仅用户级安装实例可以加入 B3 白名单。");
    if (candidate.instance_id.empty() || candidate.package_id.empty())
        return fail("缺少稳定的安装实例或包身份。");
    if (candidate.identity_unknown)
        return fail("实例身份不清，不能加入白名单。");
    if (candidate.system_package || candidate.requires_admin
        || candidate.full_system_upgrade || candidate.requires_manual_review)
        return fail("系统级、需要管理员权限、完整系统升级或需人工审核的更新不能加入白名单。");
    if (candidate.runtime_tool)
        return fail("语言运行时工具不自动更新。");
    if (candidate.pinned || candidate.project_scoped)
        return fail("固定版本或项目级依赖不能加入白名单。");
    if (candidate.download_asset_unknown || candidate.dependency_lock_change)
        return fail("未知下载资产或会改变项目依赖锁文件的更新不能加入白名单。");
    if (candidate.source_changed)
        return fail("来源身份已变化，需人工核实后重新加入。");
    if (!candidate.source_verified || candidate.source_identity_id.empty())
        return fail("来源证据未确认，不能加入白名单。");
    ParsedVersion installed;
    ParsedVersion target;
    if (!parse_version(candidate.installed_version, &installed)
        || !parse_version(candidate.candidate_version, &target))
        return fail("版本无法比较，不能加入白名单。");
    if (target.prerelease)
        return fail("预发布版本不自动更新。");
    if (version_less_or_equal(target, installed))
        return fail("候选版本不高于当前版本。");
    if (target.major != installed.major)
        return fail("跨主版本更新默认不自动执行。");
    if (error)
        error->clear();
    return true;
}

Evaluation evaluate_candidate(const WhitelistSettings &settings,
                              const CandidateFacts &candidate)
{
    Evaluation result;
    if (!settings.enabled) {
        result.decision = WhitelistDecision::disabled;
        result.label = decision_label(result.decision);
        result.reason = "B3 高级自动更新总开关默认关闭；未执行自动更新。";
        return result;
    }
    const std::string entryId = make_entry_id(candidate.manager, candidate.scope,
                                              candidate.instance_id, candidate.package_id);
    const WhitelistEntry *matched = nullptr;
    for (const WhitelistEntry &entry : settings.entries) {
        if (entry.entry_id == entryId
            && entry.instance_id == candidate.instance_id
            && entry.manager == candidate.manager
            && entry.scope == candidate.scope
            && entry.package_id == candidate.package_id) {
            matched = &entry;
            break;
        }
    }
    if (!matched) {
        result.decision = WhitelistDecision::rule_not_matched;
        result.label = decision_label(result.decision);
        result.reason = "实例/管理器/scope/包名未命中白名单（B3 不按显示名匹配）。";
        return result;
    }
    result.entry_id = matched->entry_id;
    if (matched->paused) {
        result.decision = WhitelistDecision::paused;
        result.label = decision_label(result.decision);
        result.reason = "白名单项已暂停；删除规则不会卸载软件。";
        return result;
    }
    if (!allowed_manager(candidate.manager)) {
        result = blocked(*matched, "该管理器不在 B3 允许的用户级 CLI 范围内（系统级、AUR、Flatpak/AppImage 资格标准未确认）。");
        return result;
    }
    if (candidate.scope != "user" || candidate.system_package || candidate.requires_admin) {
        result = blocked(*matched, "系统级包、内核/基础包/驱动或需要管理员权限的更新不能进入 B3 无人值守。");
        return result;
    }
    if (candidate.full_system_upgrade || candidate.requires_manual_review) {
        result = blocked(*matched, "完整系统升级、Omarchy 流程或需人工审核的构建不能自动跳过。");
        return result;
    }
    if (candidate.runtime_tool) {
        result = blocked(*matched, "语言运行时工具不自动更新，避免破坏依赖它们的全局包。");
        return result;
    }
    if (candidate.pinned || candidate.project_scoped) {
        result = blocked(*matched, "固定版本、项目级 pin 或项目依赖不允许自动修改。");
        return result;
    }
    if (candidate.identity_unknown) {
        result = blocked(*matched, "实例身份不清；不能自动更新。");
        return result;
    }
    if (candidate.download_asset_unknown || candidate.dependency_lock_change) {
        result = blocked(*matched, "未知下载资产或会改变项目依赖锁文件的更新不能自动执行。");
        return result;
    }
    if (candidate.source_changed
        || candidate.source_identity_id.empty()
        || matched->source_identity_id != candidate.source_identity_id) {
        result.decision = WhitelistDecision::waiting_manual_authorization;
        result.label = decision_label(result.decision);
        result.reason = "来源身份已变化；B3 权限暂停，需重新核实并重新加入白名单。";
        return result;
    }
    if (!candidate.source_verified) {
        result.decision = WhitelistDecision::waiting_manual_authorization;
        result.label = decision_label(result.decision);
        result.reason = "来源证据未确认；等待人工授权。";
        return result;
    }
    if (candidate.source_unreachable) {
        result.decision = WhitelistDecision::source_unreachable;
        result.label = decision_label(result.decision);
        result.reason = "来源当前不可达；未执行自动更新。";
        return result;
    }
    if (candidate.manager_conflict) {
        result.decision = WhitelistDecision::manager_conflict;
        result.label = decision_label(result.decision);
        result.reason = "存在冲突任务或同一实例的其他管理器任务；未执行自动更新。";
        return result;
    }
    ParsedVersion installed;
    ParsedVersion target;
    if (!parse_version(candidate.installed_version, &installed)
        || !parse_version(candidate.candidate_version, &target)) {
        result = blocked(*matched, "版本无法比较；未执行自动更新。");
        return result;
    }
    if (target.prerelease) {
        result = blocked(*matched, "预发布版本不自动更新。");
        return result;
    }
    if (version_less_or_equal(target, installed)) {
        result = blocked(*matched, "候选版本不高于当前版本；未执行自动更新。");
        return result;
    }
    if (target.major != installed.major) {
        result = blocked(*matched, "跨主版本更新默认不自动执行，需要人工确认。");
        return result;
    }
    if (matched->version_policy == VersionPolicy::patch
        && target.minor != installed.minor) {
        result = blocked(*matched, "版本策略仅允许补丁更新；次版本更新未执行。");
        return result;
    }
    result.decision = WhitelistDecision::eligible;
    result.label = decision_label(result.decision);
    result.reason = "符合 B3 白名单与安全边界，可进入自动更新队列。";
    return result;
}

bool upsert_entry(WhitelistSettings *settings, const CandidateFacts &candidate,
                  VersionPolicy policy, const std::string &now_utc,
                  WhitelistEntry *entry, std::string *error)
{
    if (!settings) {
        if (error)
            *error = "白名单设置输出为空。";
        return false;
    }
    std::string validationError;
    if (!can_add_whitelist_entry(candidate, &validationError)) {
        if (error)
            *error = validationError;
        return false;
    }
    if (!parse_utc(now_utc)) {
        if (error)
            *error = "当前时间无效，无法加入白名单。";
        return false;
    }
    WhitelistEntry updated;
    updated.entry_id = make_entry_id(candidate.manager, candidate.scope,
                                     candidate.instance_id, candidate.package_id);
    updated.instance_id = candidate.instance_id;
    updated.manager = candidate.manager;
    updated.scope = candidate.scope;
    updated.package_id = candidate.package_id;
    updated.display_name = candidate.display_name.empty()
        ? candidate.package_id : candidate.display_name;
    if (updated.display_name.size() > kMaxDisplayName)
        updated.display_name.resize(kMaxDisplayName);
    updated.source_id = candidate.source_id;
    updated.source_identity_id = candidate.source_identity_id;
    updated.version_policy = policy;
    updated.paused = false;
    updated.added_at_utc = now_utc;
    bool replaced = false;
    for (WhitelistEntry &existing : settings->entries) {
        if (existing.entry_id == updated.entry_id) {
            existing = updated;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        if (settings->entries.size() >= kMaxEntries) {
            if (error)
                *error = "白名单项数量超过上限。";
            return false;
        }
        settings->entries.push_back(updated);
    }
    if (!validate_settings(*settings, error))
        return false;
    if (entry) {
        for (const WhitelistEntry &item : settings->entries) {
            if (item.entry_id == updated.entry_id) {
                *entry = item;
                break;
            }
        }
    }
    if (error)
        error->clear();
    return true;
}

bool set_entry_paused(WhitelistSettings *settings, const std::string &entry_id,
                      bool paused, std::string *error)
{
    if (!settings) {
        if (error)
            *error = "白名单设置输出为空。";
        return false;
    }
    for (WhitelistEntry &entry : settings->entries) {
        if (entry.entry_id == entry_id) {
            entry.paused = paused;
            return validate_settings(*settings, error);
        }
    }
    if (error)
        *error = "未找到该白名单项。";
    return false;
}

bool set_entry_version_policy(WhitelistSettings *settings,
                              const std::string &entry_id,
                              VersionPolicy policy, std::string *error)
{
    if (!settings) {
        if (error)
            *error = "白名单设置输出为空。";
        return false;
    }
    if (policy != VersionPolicy::patch && policy != VersionPolicy::minor) {
        if (error)
            *error = "版本策略无效。";
        return false;
    }
    for (WhitelistEntry &entry : settings->entries) {
        if (entry.entry_id == entry_id) {
            entry.version_policy = policy;
            return validate_settings(*settings, error);
        }
    }
    if (error)
        *error = "未找到该白名单项。";
    return false;
}

bool remove_entry(WhitelistSettings *settings, const std::string &entry_id,
                  std::string *error)
{
    if (!settings) {
        if (error)
            *error = "白名单设置输出为空。";
        return false;
    }
    const auto found = std::find_if(settings->entries.begin(), settings->entries.end(),
        [&entry_id](const WhitelistEntry &entry) {
            return entry.entry_id == entry_id;
        });
    if (found == settings->entries.end()) {
        if (error)
            *error = "未找到该白名单项。";
        return false;
    }
    settings->entries.erase(found);
    return validate_settings(*settings, error);
}

bool record_entry_result(WhitelistSettings *settings, const std::string &entry_id,
                         const std::string &result, const std::string &detail,
                         const std::string &now_utc, std::string *error)
{
    if (!settings) {
        if (error)
            *error = "白名单设置输出为空。";
        return false;
    }
    if (!valid_result(result) || result.empty()) {
        if (error)
            *error = "白名单执行结果无效。";
        return false;
    }
    if (!parse_utc(now_utc)) {
        if (error)
            *error = "当前时间无效。";
        return false;
    }
    for (WhitelistEntry &entry : settings->entries) {
        if (entry.entry_id == entry_id) {
            entry.last_attempt_at_utc = now_utc;
            entry.last_result = result;
            entry.last_detail = detail;
            if (entry.last_detail.size() > kMaxDetail)
                entry.last_detail.resize(kMaxDetail);
            return validate_settings(*settings, error);
        }
    }
    if (error)
        *error = "未找到该白名单项。";
    return false;
}

} // namespace ecosystem::core::autoupdate
