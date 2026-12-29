#include "notification_digest.hpp"

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QTimeZone>

#include <algorithm>
#include <cmath>
#include <set>

namespace ecosystem::core::notify {
namespace {

constexpr int kMaxSettingsJsonBytes = 64 * 1024;
constexpr int kMaxTitleLength = 200;
constexpr int kMaxBodyLength = 8000;
constexpr int kMaxTimeZoneIdLength = 64;
constexpr int kMaxDisplayNameLength = 48;
constexpr int kMaxListedItems = 5;

const char *const kWeekdayLabels[] = {
    "周一", "周二", "周三", "周四", "周五", "周六", "周日"
};

QString to_qstring(const std::string &value)
{
    return QString::fromStdString(value);
}

std::string to_stdstring(const QString &value)
{
    return value.toStdString();
}

bool parse_utc(const std::string &value, QDateTime *result)
{
    if (value.empty() || !result)
        return false;
    const QString text = to_qstring(value);
    QDateTime parsed = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!parsed.isValid())
        parsed = QDateTime::fromString(text, Qt::ISODate);
    if (!parsed.isValid())
        return false;
    *result = parsed.toUTC();
    return true;
}

QString format_utc(const QDateTime &utc)
{
    return utc.toUTC().toString(Qt::ISODateWithMs);
}

bool resolve_time_zone(const std::string &requested,
                       const std::string &override_id,
                       QTimeZone *zone,
                       std::string *error)
{
    if (!zone)
        return false;
    const std::string &identifier = override_id.empty() ? requested : override_id;
    if (identifier.empty()) {
        *zone = QTimeZone::systemTimeZone();
    } else {
        if (static_cast<int>(identifier.size()) > kMaxTimeZoneIdLength) {
            if (error)
                *error = "时区标识过长。";
            return false;
        }
        *zone = QTimeZone(QByteArray::fromStdString(identifier));
    }
    if (!zone->isValid()) {
        if (error)
            *error = "时区标识无效；摘要计划未启用。";
        return false;
    }
    return true;
}

bool valid_time_zone_id(const std::string &identifier)
{
    if (identifier.empty())
        return true;
    if (static_cast<int>(identifier.size()) > kMaxTimeZoneIdLength)
        return false;
    return QTimeZone(QByteArray::fromStdString(identifier)).isValid();
}

bool bounded_string(const std::string &value, std::size_t maximum)
{
    return value.size() <= maximum;
}

std::string bounded_display_name(const std::string &value)
{
    QString text = to_qstring(value);
    text.remove(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f]")));
    text = text.trimmed();
    if (text.size() > kMaxDisplayNameLength)
        text = text.left(kMaxDisplayNameLength - 1) + QStringLiteral("…");
    return to_stdstring(text);
}

std::string event_type_label(const std::string &event_type)
{
    if (event_type == "update_available")
        return "发现可更新";
    if (event_type == "source_unavailable")
        return "来源不可用";
    if (event_type == "source_check_failed")
        return "来源检查失败";
    if (event_type == "system_update_failed")
        return "系统更新事务失败";
    if (event_type == "system_update_completed")
        return "系统更新事务完成";
    if (event_type == "system_update_unknown")
        return "系统更新事务待核实";
    return "通知事件";
}

bool is_source_issue_type(const std::string &event_type)
{
    return event_type == "source_unavailable" || event_type == "source_check_failed";
}

bool is_system_update_type(const std::string &event_type)
{
    return event_type.rfind("system_update_", 0) == 0;
}

bool is_unresolved(const DigestEvent &event)
{
    return !event.resolved && event.outcome != "resolved"
        && event.outcome != "completed";
}

std::string join_names(const std::set<std::string> &names, int total)
{
    QStringList listed;
    int index = 0;
    for (const std::string &name : names) {
        if (index >= kMaxListedItems)
            break;
        listed.append(to_qstring(name));
        ++index;
    }
    QString text = listed.join(QStringLiteral("、"));
    if (total > static_cast<int>(listed.size()))
        text += QStringLiteral(" 等 %1 项").arg(total);
    return to_stdstring(text);
}

std::string weekday_label(int mask)
{
    QStringList labels;
    for (int bit = 0; bit < 7; ++bit) {
        if (mask & (1 << bit))
            labels.append(QString::fromUtf8(kWeekdayLabels[bit]));
    }
    return to_stdstring(labels.join(QStringLiteral("、")));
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

bool read_int(const QJsonObject &object, const QString &key, int *value,
              bool required, int fallback)
{
    const QJsonValue raw = object.value(key);
    if (raw.isUndefined()) {
        if (required)
            return false;
        *value = fallback;
        return true;
    }
    if (!raw.isDouble())
        return false;
    const double number = raw.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number
        || number < -2147483648.0 || number > 2147483647.0)
        return false;
    *value = static_cast<int>(number);
    return true;
}

bool read_string(const QJsonObject &object, const QString &key, std::string *value,
                 bool required, const std::string &fallback)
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
    *value = to_stdstring(raw.toString());
    return true;
}

} // namespace

const char *digest_period_name(DigestPeriod period) noexcept
{
    switch (period) {
    case DigestPeriod::daily: return "daily";
    case DigestPeriod::weekly: return "weekly";
    }
    return "daily";
}

const char *digest_period_label(DigestPeriod period) noexcept
{
    switch (period) {
    case DigestPeriod::daily: return "每日";
    case DigestPeriod::weekly: return "每周";
    }
    return "每日";
}

bool parse_digest_period(const std::string &name, DigestPeriod *period) noexcept
{
    if (!period)
        return false;
    if (name == "daily") {
        *period = DigestPeriod::daily;
        return true;
    }
    if (name == "weekly") {
        *period = DigestPeriod::weekly;
        return true;
    }
    return false;
}

bool validate_digest_settings(const DigestSettings &settings, std::string *error)
{
    auto fail = [&](const std::string &message) {
        if (error)
            *error = message;
        return false;
    };
    if (settings.period != DigestPeriod::daily
        && settings.period != DigestPeriod::weekly)
        return fail("摘要周期无效。");
    if (settings.minute_of_day < 0 || settings.minute_of_day >= 24 * 60)
        return fail("摘要时间必须位于 00:00 到 23:59 之间。");
    if (settings.weekday_mask < 1 || settings.weekday_mask > 127)
        return fail("每周摘要的星期选择无效。");
    if (!valid_time_zone_id(settings.time_zone_id))
        return fail("时区标识无效。");
    QDateTime lastGenerated;
    if (!settings.last_generated_at_utc.empty()
        && !parse_utc(settings.last_generated_at_utc, &lastGenerated))
        return fail("上次摘要生成时间无效。");
    if (!bounded_string(settings.last_digest_title, kMaxTitleLength)
        || !bounded_string(settings.last_digest_body, kMaxBodyLength))
        return fail("上次摘要内容超过长度上限。");
    if (error)
        error->clear();
    return true;
}

std::string digest_settings_to_json(const DigestSettings &settings)
{
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("enabled"), settings.enabled},
        {QStringLiteral("period"), QString::fromLatin1(digest_period_name(settings.period))},
        {QStringLiteral("minuteOfDay"), settings.minute_of_day},
        {QStringLiteral("weekdayMask"), settings.weekday_mask},
        {QStringLiteral("timeZoneId"), to_qstring(settings.time_zone_id)},
        {QStringLiteral("lastGeneratedAtUtc"), to_qstring(settings.last_generated_at_utc)},
        {QStringLiteral("lastDigestTitle"), to_qstring(settings.last_digest_title)},
        {QStringLiteral("lastDigestBody"), to_qstring(settings.last_digest_body)},
        {QStringLiteral("lastDigestHadContent"), settings.last_digest_had_content}};
    return QJsonDocument(object).toJson(QJsonDocument::Indented).toStdString();
}

bool digest_settings_from_json(const std::string &json,
                               DigestSettings *settings,
                               std::string *error)
{
    if (settings)
        *settings = DigestSettings{};
    auto fail = [&](const std::string &message) {
        if (settings)
            *settings = DigestSettings{};
        if (error)
            *error = message;
        return false;
    };
    if (!settings)
        return fail("摘要设置输出为空。");
    if (static_cast<int>(json.size()) > kMaxSettingsJsonBytes)
        return fail("摘要设置文件超过大小上限。");
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray::fromStdString(json), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail("摘要设置不是有效 JSON 对象。");
    const QJsonObject object = document.object();

    const QJsonValue schema = object.value(QStringLiteral("schemaVersion"));
    if (!schema.isDouble() || schema.toDouble() != 1.0)
        return fail("摘要设置 schemaVersion 不受支持。");

    DigestSettings candidate;
    if (!read_bool(object, QStringLiteral("enabled"), &candidate.enabled, true, false))
        return fail("摘要设置 enabled 字段无效。");
    std::string periodName;
    if (!read_string(object, QStringLiteral("period"), &periodName, true, {}))
        return fail("摘要设置 period 字段无效。");
    if (!parse_digest_period(periodName, &candidate.period))
        return fail("摘要周期不受支持。");
    if (!read_int(object, QStringLiteral("minuteOfDay"), &candidate.minute_of_day, true, 0))
        return fail("摘要时间字段无效。");
    if (!read_int(object, QStringLiteral("weekdayMask"), &candidate.weekday_mask, false, 1))
        return fail("每周摘要星期字段无效。");
    if (!read_string(object, QStringLiteral("timeZoneId"), &candidate.time_zone_id, false, {}))
        return fail("时区字段无效。");
    if (!read_string(object, QStringLiteral("lastGeneratedAtUtc"),
                     &candidate.last_generated_at_utc, false, {}))
        return fail("上次生成时间字段无效。");
    if (!read_string(object, QStringLiteral("lastDigestTitle"),
                     &candidate.last_digest_title, false, {}))
        return fail("上次摘要标题字段无效。");
    if (!read_string(object, QStringLiteral("lastDigestBody"),
                     &candidate.last_digest_body, false, {}))
        return fail("上次摘要正文字段无效。");
    if (!read_bool(object, QStringLiteral("lastDigestHadContent"),
                   &candidate.last_digest_had_content, false, false))
        return fail("上次摘要内容标记无效。");

    std::string validationError;
    if (!validate_digest_settings(candidate, &validationError))
        return fail(validationError);
    *settings = candidate;
    if (error)
        error->clear();
    return true;
}

bool digest_due(const DigestSettings &settings, const std::string &now_utc,
                std::string *detail, const std::string &time_zone_override)
{
    auto set_detail = [&](const std::string &message) {
        if (detail)
            *detail = message;
    };
    if (!settings.enabled) {
        set_detail("摘要计划已关闭（默认关闭）。");
        return false;
    }
    std::string validationError;
    if (!validate_digest_settings(settings, &validationError)) {
        set_detail(validationError);
        return false;
    }
    QDateTime now;
    if (!parse_utc(now_utc, &now)) {
        set_detail("当前时间无效，无法判断摘要是否到期。");
        return false;
    }
    QTimeZone zone;
    std::string zoneError;
    if (!resolve_time_zone(settings.time_zone_id, time_zone_override, &zone, &zoneError)) {
        set_detail(zoneError);
        return false;
    }
    const QDateTime localNow = now.toTimeZone(zone);
    const int localMinute = localNow.time().hour() * 60 + localNow.time().minute();
    if (localMinute < settings.minute_of_day) {
        set_detail("尚未到计划时刻。");
        return false;
    }
    QDateTime lastGenerated;
    const bool hasLast = !settings.last_generated_at_utc.empty()
        && parse_utc(settings.last_generated_at_utc, &lastGenerated);
    const QDateTime lastLocal = hasLast ? lastGenerated.toTimeZone(zone) : QDateTime{};
    const QDate localDate = localNow.date();

    if (settings.period == DigestPeriod::daily) {
        if (hasLast && lastLocal.date() == localDate) {
            set_detail("今日摘要已生成。");
            return false;
        }
        set_detail("已到每日摘要计划时间。");
        return true;
    }

    const int bit = localDate.dayOfWeek() - 1;
    if (bit < 0 || bit > 6 || (settings.weekday_mask & (1 << bit)) == 0) {
        set_detail("今日不在每周摘要计划内。");
        return false;
    }
    if (hasLast) {
        const QDate currentMonday = localDate.addDays(1 - localDate.dayOfWeek());
        const QDate lastMonday = lastLocal.date().addDays(1 - lastLocal.date().dayOfWeek());
        if (currentMonday == lastMonday) {
            set_detail("本周摘要已生成。");
            return false;
        }
    }
    set_detail("已到每周摘要计划时间。");
    return true;
}

DigestResult build_digest(const DigestSettings &settings,
                          const std::vector<DigestEvent> &events,
                          const std::string &now_utc,
                          const std::string &time_zone_override)
{
    DigestResult result;
    result.period = settings.period;
    std::string dueDetail;
    result.due = digest_due(settings, now_utc, &dueDetail, time_zone_override);
    result.detail = dueDetail;
    QDateTime now;
    if (!parse_utc(now_utc, &now)) {
        result.detail = "当前时间无效，无法生成摘要。";
        return result;
    }
    QTimeZone zone;
    std::string zoneError;
    if (!resolve_time_zone(settings.time_zone_id, time_zone_override, &zone, &zoneError)) {
        result.detail = zoneError;
        return result;
    }
    result.generated_at_utc = to_stdstring(format_utc(now));
    result.time_zone_id = to_stdstring(QString::fromUtf8(zone.id()));
    const qint64 windowSeconds = settings.period == DigestPeriod::daily
        ? 24 * 60 * 60 : 7 * 24 * 60 * 60;
    const QDateTime windowStart = now.addSecs(-windowSeconds);
    result.window_start_utc = to_stdstring(format_utc(windowStart));

    std::set<std::string> pendingInstances;
    std::set<std::string> pendingNames;
    std::set<std::string> transactionKeys;
    std::set<std::string> failureKeys;
    std::set<std::string> failureNames;
    std::set<std::string> sourceKeys;
    std::set<std::string> sourceNames;

    for (const DigestEvent &event : events) {
        QDateTime occurred;
        const bool occurredValid = parse_utc(event.occurred_at_utc, &occurred);
        const bool inWindow = occurredValid && occurred >= windowStart
            && occurred <= now;
        if (inWindow) {
            ++result.counts.events_in_window;
            if (!event.read)
                ++result.counts.unread_events;
        }
        if (event.resolved) {
            QDateTime resolvedAt;
            const bool resolvedValid = !event.resolved_at_utc.empty()
                && parse_utc(event.resolved_at_utc, &resolvedAt);
            const QDateTime resolvedTime = resolvedValid ? resolvedAt : occurred;
            if (resolvedValid || occurredValid) {
                if (resolvedTime >= windowStart && resolvedTime <= now)
                    ++result.counts.resolved_in_window;
            }
        }
        if (!is_unresolved(event))
            continue;

        if (event.event_type == "update_available") {
            const std::string key = !event.instance_id.empty()
                ? event.instance_id
                : (!event.software_id.empty() ? event.software_id : event.event_id);
            if (!key.empty()) {
                pendingInstances.insert(key);
                const std::string name = bounded_display_name(
                    !event.software_name.empty() ? event.software_name
                    : (!event.software_id.empty() ? event.software_id : event.instance_id));
                if (!name.empty())
                    pendingNames.insert(name);
            }
        }
        if (is_system_update_type(event.event_type) && inWindow) {
            const std::string key = !event.related_run_id.empty()
                ? event.related_run_id : event.event_id;
            if (!key.empty())
                transactionKeys.insert(key);
        }
        if (is_source_issue_type(event.event_type)) {
            const std::string key = event.event_id.empty()
                ? (event.source_name + "|" + event.event_type) : event.event_id;
            sourceKeys.insert(key);
            const std::string name = bounded_display_name(
                !event.source_name.empty() ? event.source_name
                : event_type_label(event.event_type));
            if (!name.empty())
                sourceNames.insert(name);
        } else if (event.outcome == "failed") {
            const std::string key = event.event_id.empty()
                ? (event.event_type + "|" + event.instance_id) : event.event_id;
            failureKeys.insert(key);
            const std::string name = bounded_display_name(
                !event.software_name.empty() ? event.software_name
                : event_type_label(event.event_type));
            if (!name.empty())
                failureNames.insert(name);
        }
    }

    result.counts.pending_update_instances = static_cast<int>(pendingInstances.size());
    result.counts.system_update_transactions = static_cast<int>(transactionKeys.size());
    result.counts.operation_failures = static_cast<int>(failureKeys.size());
    result.counts.source_issues = static_cast<int>(sourceKeys.size());
    result.has_content = result.counts.events_in_window > 0
        || result.counts.pending_update_instances > 0
        || result.counts.system_update_transactions > 0
        || result.counts.operation_failures > 0
        || result.counts.source_issues > 0
        || result.counts.resolved_in_window > 0;

    const QDateTime localNow = now.toTimeZone(zone);
    const QString periodLabel = QString::fromUtf8(digest_period_label(settings.period));
    const QString title = QStringLiteral("%1更新摘要 · %2")
        .arg(periodLabel, localNow.date().toString(QStringLiteral("yyyy-MM-dd")));
    result.title = to_stdstring(title);

    std::vector<std::string> lines;
    lines.push_back("待处理更新实例：" + std::to_string(result.counts.pending_update_instances) + " 个");
    lines.push_back("完整系统升级事务：" + std::to_string(result.counts.system_update_transactions) + " 个");
    lines.push_back("操作失败：" + std::to_string(result.counts.operation_failures) + " 项");
    lines.push_back("来源异常：" + std::to_string(result.counts.source_issues) + " 项");
    lines.push_back("未读通知：" + std::to_string(result.counts.unread_events) + " 条");
    lines.push_back("统计窗口（最近 " + std::string(settings.period == DigestPeriod::daily ? "24" : "168")
                    + " 小时）：事件 " + std::to_string(result.counts.events_in_window)
                    + " 条，已解决 " + std::to_string(result.counts.resolved_in_window) + " 条");
    if (!result.has_content)
        lines.push_back("本周期没有新的通知变化。");
    if (!pendingNames.empty())
        lines.push_back("待处理更新：" + join_names(pendingNames, result.counts.pending_update_instances));
    if (!failureNames.empty())
        lines.push_back("操作失败：" + join_names(failureNames, result.counts.operation_failures));
    if (!sourceNames.empty())
        lines.push_back("来源异常：" + join_names(sourceNames, result.counts.source_issues));
    lines.push_back("统计口径：待处理更新实例按实例去重；完整系统升级事务按事务去重（不按软件包计数）；操作失败与来源异常分开统计。");
    lines.push_back("只读汇总：不执行更新、不触发后台检查、不改变自动检查或自动更新设置。");
    result.lines = lines;

    QString body;
    for (std::size_t index = 0; index < lines.size(); ++index) {
        if (index > 0)
            body += QLatin1Char('\n');
        body += to_qstring(lines[index]);
    }
    result.body = to_stdstring(body);
    return result;
}

bool mark_digest_generated(DigestSettings *settings, const DigestResult &result,
                           const std::string &now_utc)
{
    if (!settings)
        return false;
    QDateTime now;
    if (!parse_utc(now_utc, &now))
        return false;
    if (!bounded_string(result.title, kMaxTitleLength)
        || !bounded_string(result.body, kMaxBodyLength))
        return false;
    settings->last_generated_at_utc = to_stdstring(format_utc(now));
    settings->last_digest_title = result.title;
    settings->last_digest_body = result.body;
    settings->last_digest_had_content = result.has_content;
    return true;
}

std::string format_digest_schedule_label(const DigestSettings &settings,
                                         const std::string &now_utc,
                                         const std::string &time_zone_override)
{
    Q_UNUSED(now_utc);
    std::string zoneError;
    QTimeZone zone;
    if (!resolve_time_zone(settings.time_zone_id, time_zone_override, &zone, &zoneError))
        return "时区无效";
    if (settings.minute_of_day < 0 || settings.minute_of_day >= 24 * 60)
        return "时间无效";
    const QString time = QStringLiteral("%1:%2")
        .arg(settings.minute_of_day / 60, 2, 10, QLatin1Char('0'))
        .arg(settings.minute_of_day % 60, 2, 10, QLatin1Char('0'));
    if (settings.period == DigestPeriod::daily)
        return to_stdstring(QStringLiteral("每日 %1").arg(time));
    if (settings.weekday_mask < 1 || settings.weekday_mask > 127)
        return "星期无效";
    return to_stdstring(QStringLiteral("每%1 %2")
        .arg(to_qstring(weekday_label(settings.weekday_mask)), time));
}

} // namespace ecosystem::core::notify
