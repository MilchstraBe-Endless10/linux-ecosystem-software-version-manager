#include "core_model.hpp"

#include <QCryptographicHash>
#include <QByteArray>
#include <QDateTime>
#include <QUrl>

#include <algorithm>

namespace ecosystem::core {
namespace {

std::string hex_digest(const std::string &value)
{
    return QCryptographicHash::hash(QByteArray::fromStdString(value),
                                    QCryptographicHash::Sha256)
        .toHex().toStdString();
}

std::string source_category(std::string_view manager)
{
    if (manager == "pacman" || manager == "rpm" || manager == "dpkg"
        || manager == "apt")
        return "system";
    if (manager == "npm" || manager == "pnpm" || manager == "bun"
        || manager == "pipx" || manager == "mise" || manager == "uv")
        return "cli";
    if (manager == "flatpak")
        return "application";
    return "unknown";
}

std::string source_category_from_adapter(std::string_view source)
{
    if (source == "pacman" || source == "rpm-query" || source == "dpkg-query"
        || source == "apt")
        return "system";
    if (source == "flatpak-cli")
        return "application";
    if (source == "npm-global" || source == "pnpm-global" || source == "bun-global"
        || source == "pipx" || source == "mise" || source == "uv-cli")
        return "cli";
    return "unknown";
}

std::string make_id(NotificationEventType type, const std::string &scope,
                    const std::string &instance, const std::string &version)
{
    const char *kind = "unknown";
    switch (type) {
    case NotificationEventType::update_available: kind = "update-available"; break;
    case NotificationEventType::source_unavailable: kind = "source-unavailable"; break;
    case NotificationEventType::source_check_failed: kind = "source-check-failed"; break;
    case NotificationEventType::system_update_failed: kind = "system-update-failed"; break;
    case NotificationEventType::system_update_completed: kind = "system-update-completed"; break;
    case NotificationEventType::system_update_unknown: kind = "system-update-unknown"; break;
    }
    return hex_digest(std::string("cosmos-notification-v1|") + kind + "|"
                      + scope + "|" + instance + "|" + version);
}

std::string software_name(const CoreRecord &record)
{
    if (!record.installed.identity.package_id.empty())
        return record.installed.identity.package_id;
    return record.installed.software_id.value;
}

std::string exact_npm_registry_identity(const CoreRecord &record)
{
    if (record.installed.identity.manager != "npm"
        || record.update_status != UpdateStatus::candidate
        || !record.candidate
        || record.installed.instance_id.value.empty()
        || record.candidate->instance_id.value != record.installed.instance_id.value)
        return {};

    // This must be the exact endpoint attached to this completed candidate
    // query. It is not an install-source claim or a trust/authorization grant.
    const UpdateSourceEvidence &evidence = record.candidate->source_evidence;
    const QDateTime checkedAt = QDateTime::fromString(
        QString::fromStdString(evidence.checked_at_utc), Qt::ISODateWithMs);
    if ((evidence.basis != UpdateSourceEvidenceBasis::install_metadata
         && evidence.basis != UpdateSourceEvidenceBasis::current_manager_configuration)
        || evidence.source_uri.empty() || !checkedAt.isValid()
        || checkedAt.timeSpec() == Qt::LocalTime || checkedAt.offsetFromUtc() != 0
        || evidence.source_uri != record.update_source.source_uri
        || evidence.source_name != record.update_source.source_name
        || evidence.channel != record.update_source.channel
        || evidence.checked_at_utc != record.update_source.checked_at_utc
        || evidence.basis != record.update_source.basis)
        return {};

    const QUrl parsed(QString::fromStdString(evidence.source_uri), QUrl::StrictMode);
    if (!parsed.isValid()
        || (parsed.scheme() != QStringLiteral("http")
            && parsed.scheme() != QStringLiteral("https"))
        || parsed.host().isEmpty() || !parsed.userInfo().isEmpty()
        || !parsed.query().isEmpty() || !parsed.fragment().isEmpty()
        || evidence.source_name != parsed.host().toStdString())
        return {};

    // The adapter emits a sanitized, fully encoded Registry endpoint. Keep its
    // path prefix in the identity, normalize only scheme/host/default port and
    // a trailing slash, and never persist the endpoint itself in notification
    // history or user rules.
    QUrl canonical = parsed;
    canonical.setScheme(parsed.scheme().toLower());
    canonical.setHost(parsed.host().toLower());
    const int port = parsed.port(-1);
    if ((canonical.scheme() == QStringLiteral("http") && port == 80)
        || (canonical.scheme() == QStringLiteral("https") && port == 443))
        canonical.setPort(-1);
    QString canonicalEndpoint = canonical.toString(QUrl::FullyEncoded);
    // A single terminal slash is equivalent for these Registry base URLs;
    // preserve any additional slash because it can identify another endpoint.
    if (canonicalEndpoint.endsWith(QLatin1Char('/')))
        canonicalEndpoint.chop(1);
    const QByteArray identityInput = QByteArrayLiteral("npm-registry-v1|")
        + canonicalEndpoint.toUtf8();
    const QByteArray digest = QCryptographicHash::hash(
        identityInput, QCryptographicHash::Sha256).toHex();
    return std::string("npm-registry-v1:") + digest.toStdString();
}

} // namespace

NotificationReconciliation make_notification_reconciliation(
    const CoreSnapshot &snapshot, std::string related_run_id,
    std::string occurred_at_utc)
{
    NotificationReconciliation result;
    for (const CoreRecord &record : snapshot.records) {
        const std::string &manager = record.installed.identity.manager;
        const std::string_view adapterView = source_adapter_id(manager);
        const std::string adapter(adapterView);
        if (record.update_check_result
            && (record.update_status == UpdateStatus::candidate
                || record.update_status == UpdateStatus::no_candidate
                || record.update_status == UpdateStatus::up_to_date
                || record.update_status == UpdateStatus::observed_revision_matches)) {
            if (!record.installed.instance_id.value.empty())
                result.confirmed_instance_ids.push_back(record.installed.instance_id.value);
            if (!adapter.empty())
                result.confirmed_source_ids.push_back(adapter);
        }

        if (record.update_status != UpdateStatus::candidate || !record.candidate
            || record.installed.instance_id.value.empty()
            || record.candidate->instance_id.value != record.installed.instance_id.value
            || record.candidate->version.descriptor.raw.empty())
            continue;

        const std::string candidateVersion = record.candidate->version.descriptor.raw;
        const std::string currentVersion = record.installed.version.descriptor.raw;
        const std::string category = source_category(manager);
        NotificationEvent event;
        event.type = NotificationEventType::update_available;
        event.event_id = make_id(event.type, manager,
                                 record.installed.instance_id.value, candidateVersion);
        event.source_category = category;
        event.source_id = adapter.empty() ? manager : adapter;
        // Keep the adapter identity as the legacy/general rule scope. Exact
        // Registry matching uses only an opaque ID derived from the verified
        // candidate query evidence; neither install metadata nor a display name
        // is used as a substitute for a current query result.
        event.source_name = event.source_id;
        event.query_source_identity_id = exact_npm_registry_identity(record);
        event.instance_id = record.installed.instance_id.value;
        event.software_id = record.installed.software_id.value;
        event.software_name = software_name(record);
        event.current_version = currentVersion;
        event.candidate_version = candidateVersion;
        event.related_run_id = related_run_id;
        event.occurred_at_utc = occurred_at_utc;
        event.summary = "发现可更新版本";
        result.events.push_back(std::move(event));
    }

    for (const SourceError &error : snapshot.errors) {
        if (error.operation != SourceOperation::discover_candidates)
            continue;
        NotificationEvent event;
        event.type = error.code == SourceErrorCode::unavailable
                || error.code == SourceErrorCode::manager_unavailable
            ? NotificationEventType::source_unavailable
            : NotificationEventType::source_check_failed;
        event.outcome = NotificationEventOutcome::failed;
        event.pending = true;
        event.event_id = make_id(event.type, error.source_id, {}, {});
        event.source_id = error.source_id;
        event.source_name = error.source_id;
        event.related_run_id = related_run_id;
        event.occurred_at_utc = occurred_at_utc;
        event.source_category = source_category_from_adapter(error.source_id);
        // Error detail can contain private paths, URLs, or credentials. Keep
        // only the stable source identity and a fixed, non-sensitive summary.
        event.summary = event.type == NotificationEventType::source_unavailable
            ? "更新来源暂时不可用" : "更新检查失败";
        result.events.push_back(std::move(event));
    }

    std::sort(result.confirmed_instance_ids.begin(), result.confirmed_instance_ids.end());
    result.confirmed_instance_ids.erase(
        std::unique(result.confirmed_instance_ids.begin(), result.confirmed_instance_ids.end()),
        result.confirmed_instance_ids.end());
    std::sort(result.confirmed_source_ids.begin(), result.confirmed_source_ids.end());
    result.confirmed_source_ids.erase(
        std::unique(result.confirmed_source_ids.begin(), result.confirmed_source_ids.end()),
        result.confirmed_source_ids.end());
    return result;
}

NotificationEvent make_system_update_notification_event(
    NotificationEventType type, std::string related_run_id,
    std::string occurred_at_utc)
{
    NotificationEvent event;
    if (type != NotificationEventType::system_update_failed
        && type != NotificationEventType::system_update_completed
        && type != NotificationEventType::system_update_unknown)
        return event;
    event.type = type;
    event.source_category = "system";
    event.source_id = "pacman";
    event.source_name = "pacman";
    event.software_name = "完整系统升级事务";
    event.related_run_id = std::move(related_run_id);
    event.occurred_at_utc = std::move(occurred_at_utc);
    event.event_id = make_id(type, "pacman", event.related_run_id, {});
    switch (type) {
    case NotificationEventType::system_update_failed:
        event.outcome = NotificationEventOutcome::failed;
        event.pending = true;
        event.summary = "系统更新事务失败";
        break;
    case NotificationEventType::system_update_completed:
        event.outcome = NotificationEventOutcome::completed;
        event.pending = false;
        event.summary = "系统更新已完成并通过更新后核验";
        break;
    case NotificationEventType::system_update_unknown:
        event.outcome = NotificationEventOutcome::unknown;
        event.pending = true;
        event.summary = "系统更新结果或核验状态待核实";
        break;
    default:
        break;
    }
    return event;
}

} // namespace ecosystem::core
