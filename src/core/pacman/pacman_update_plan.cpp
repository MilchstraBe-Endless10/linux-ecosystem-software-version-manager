#include "pacman_update_plan.hpp"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace ecosystem::inventory::pacman {

namespace {

bool is_completed_without_candidate(ecosystem::core::UpdateStatus status)
{
    using ecosystem::core::UpdateStatus;
    return status == UpdateStatus::no_candidate
        || status == UpdateStatus::observed_revision_matches
        || status == UpdateStatus::up_to_date;
}

bool result_matches_record(const ecosystem::core::CoreRecord &record)
{
    using namespace ecosystem::core;
    if (!record.update_check_result)
        return true;

    const UpdateCheckResult &result = *record.update_check_result;
    if (result.instance_id.value != record.installed.instance_id.value)
        return false;

    switch (record.update_status) {
    case UpdateStatus::no_candidate:
        return result.status == UpdateCheckStatus::no_candidate;
    case UpdateStatus::observed_revision_matches:
        return result.status == UpdateCheckStatus::observed_revision_matches;
    case UpdateStatus::up_to_date:
        return result.status == UpdateCheckStatus::up_to_date;
    case UpdateStatus::candidate:
    case UpdateStatus::unknown:
    case UpdateStatus::unavailable:
        return false;
    }
    return false;
}

// The GUI redacts credentials, query strings and fragments from source URLs
// before it computes the plan fingerprint; the Broker reads the raw adapter
// snapshot. Canonicalize both sides to the same redacted form so a confirmed
// plan fingerprint stays comparable across the two processes.
QString canonical_source_uri(const std::string &raw)
{
    const QString value = QString::fromStdString(raw);
    static const QRegularExpression urlPattern(
        QStringLiteral("[A-Za-z][A-Za-z0-9+.-]*://[^\\s\"'<>]+"));
    QString result;
    qsizetype copiedThrough = 0;
    auto matches = urlPattern.globalMatch(value);
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        QString token = match.captured();
        QString trailingPunctuation;
        while (!token.isEmpty()
               && QStringLiteral(".,;!)]}").contains(token.back())) {
            trailingPunctuation.prepend(token.back());
            token.chop(1);
        }
        result += value.mid(copiedThrough, match.capturedStart() - copiedThrough);
        const QUrl parsed(token, QUrl::TolerantMode);
        if (!parsed.isValid() || parsed.scheme().isEmpty()) {
            result += token;
        } else {
            QUrl sanitized = parsed;
            sanitized.setUserName(QString{});
            sanitized.setPassword(QString{});
            sanitized.setQuery(QString{});
            sanitized.setFragment(QString{});
            const QString redacted = sanitized.toString(QUrl::FullyEncoded);
            result += redacted.isEmpty() ? token : redacted;
        }
        result += trailingPunctuation;
        copiedThrough = match.capturedEnd();
    }
    result += value.mid(copiedThrough);
    return result;
}

bool source_evidence_matches(const ecosystem::core::UpdateSourceEvidence &left,
                             const ecosystem::core::UpdateSourceEvidence &right)
{
    return left.source_name == right.source_name
        && left.source_uri == right.source_uri
        && left.channel == right.channel
        && left.checked_at_utc == right.checked_at_utc
        && left.metadata_revision == right.metadata_revision
        && left.freshness == right.freshness
        && left.metadata_cached == right.metadata_cached
        && left.remote_ref == right.remote_ref
        && left.installation_scope == right.installation_scope
        && left.installation_root == right.installation_root
        && left.basis == right.basis
        && left.configuration_key == right.configuration_key;
}

} // namespace

SystemUpdatePlan plan_system_update(const ecosystem::core::CoreSnapshot &snapshot)
{
    using namespace ecosystem::core;

    SystemUpdatePlan plan;
    for (const CoreRecord &record : snapshot.records) {
        if (record.installed.identity.manager != "pacman")
            continue;

        ++plan.installed_count;
        if (record.update_check_result
            && record.update_check_result->instance_id.value
                != record.installed.instance_id.value) {
            ++plan.incomplete_count;
            continue;
        }

        if (record.update_check_reason == UpdateCheckReason::cancelled
            || (record.update_check_result
                && record.update_check_result->status == UpdateCheckStatus::cancelled)) {
            ++plan.cancelled_count;
            continue;
        }
        if (record.update_status == UpdateStatus::unavailable
            || (record.update_check_result
                && record.update_check_result->status == UpdateCheckStatus::unavailable)) {
            const bool foreign = record.update_check_reason
                    == UpdateCheckReason::foreign_package_outside_sync_databases
                || (record.update_check_result
                    && record.update_check_result->reason
                        == UpdateCheckReason::foreign_package_outside_sync_databases);
            if (foreign)
                ++plan.foreign_count;
            else
                ++plan.unavailable_count;
            continue;
        }

        if (record.update_status == UpdateStatus::candidate) {
            if (!record.candidate
                || record.candidate->instance_id.value != record.installed.instance_id.value
                || record.update_check_result) {
                ++plan.incomplete_count;
                continue;
            }
            // AUR package versions are discovered separately from sync repositories.
            if (record.candidate->source_evidence.source_name != "aur"
                && record.candidate->source_evidence.channel != "aur")
                plan.candidate_records.push_back(record);
            ++plan.checked_count;
            continue;
        }

        if (is_completed_without_candidate(record.update_status)) {
            if (record.candidate || !result_matches_record(record)) {
                ++plan.incomplete_count;
                continue;
            }
            ++plan.checked_count;
            continue;
        }

        if (record.candidate || record.update_check_result)
            ++plan.incomplete_count;
    }

    for (const SourceError &error : snapshot.errors) {
        if (error.source_id == "pacman")
            ++plan.source_error_count;
    }

    if (plan.installed_count == 0) {
        plan.state = plan.source_error_count == 0
            ? SystemUpdatePlanState::no_instances : SystemUpdatePlanState::partial;
    } else if (!plan.candidate_records.empty()) {
        plan.state = SystemUpdatePlanState::candidate_preview;
    } else if (plan.checked_count + plan.foreign_count == plan.installed_count
               && plan.unavailable_count == 0 && plan.cancelled_count == 0
               && plan.incomplete_count == 0 && plan.source_error_count == 0) {
        plan.state = SystemUpdatePlanState::no_candidates;
    } else if (plan.checked_count == 0 && plan.foreign_count == 0
               && plan.unavailable_count == 0
               && plan.cancelled_count == 0 && plan.incomplete_count == 0
               && plan.source_error_count == 0) {
        plan.state = SystemUpdatePlanState::not_checked;
    } else {
        plan.state = SystemUpdatePlanState::partial;
    }

    return plan;
}

std::string system_update_plan_fingerprint(
    const ecosystem::core::CoreSnapshot &snapshot, std::string_view run_id)
{
    using namespace ecosystem::core;
    const SystemUpdatePlan plan = plan_system_update(snapshot);
    QString state;
    switch (plan.state) {
    case SystemUpdatePlanState::no_instances: state = QStringLiteral("no_instances"); break;
    case SystemUpdatePlanState::not_checked: state = QStringLiteral("not_checked"); break;
    case SystemUpdatePlanState::candidate_preview: state = QStringLiteral("candidate_preview"); break;
    case SystemUpdatePlanState::no_candidates: state = QStringLiteral("no_candidates"); break;
    case SystemUpdatePlanState::partial: state = QStringLiteral("partial"); break;
    }

    struct CandidateProjection {
        QString instance_id;
        QJsonObject value;
    };
    std::vector<CandidateProjection> candidates;
    candidates.reserve(plan.candidate_records.size());
    for (const CoreRecord &record : plan.candidate_records) {
        if (!record.candidate)
            continue;
        const UpdateCandidate &candidate = *record.candidate;
        QString risk;
        switch (candidate.risk) {
        case UpdateRisk::unknown: risk = QStringLiteral("unknown"); break;
        case UpdateRisk::low: risk = QStringLiteral("low"); break;
        case UpdateRisk::medium: risk = QStringLiteral("medium"); break;
        case UpdateRisk::high: risk = QStringLiteral("high"); break;
        case UpdateRisk::critical: risk = QStringLiteral("critical"); break;
        }
        const QString instanceId = QString::fromStdString(record.installed.instance_id.value);
        const auto &evidence = candidate.source_evidence;
        const auto &identity = record.installed.identity;
        const auto &historical = record.installed.historical_source;
        const QJsonObject sourceEvidence{
            {QStringLiteral("sourceName"), QString::fromStdString(evidence.source_name)},
            {QStringLiteral("sourceUri"), canonical_source_uri(evidence.source_uri)},
            {QStringLiteral("channel"), QString::fromStdString(evidence.channel)},
            {QStringLiteral("metadataRevision"), QString::fromStdString(evidence.metadata_revision)},
            {QStringLiteral("freshness"), static_cast<int>(evidence.freshness)},
            {QStringLiteral("metadataCached"), evidence.metadata_cached
                ? QJsonValue(*evidence.metadata_cached) : QJsonValue(QJsonValue::Undefined)},
            {QStringLiteral("remoteRef"), QString::fromStdString(evidence.remote_ref)},
            {QStringLiteral("installationScope"), QString::fromStdString(evidence.installation_scope)},
            {QStringLiteral("installationRoot"), QString::fromStdString(evidence.installation_root)},
            {QStringLiteral("basis"), static_cast<int>(evidence.basis)},
            {QStringLiteral("configurationKey"), QString::fromStdString(evidence.configuration_key)}
        };
        candidates.push_back({instanceId, {
            {QStringLiteral("instanceId"), instanceId},
            {QStringLiteral("packageId"), QString::fromStdString(
                record.installed.identity.package_id)},
            {QStringLiteral("manager"), QString::fromStdString(identity.manager)},
            {QStringLiteral("scope"), QString::fromStdString(identity.scope)},
            {QStringLiteral("installRoot"), QString::fromStdString(identity.install_root)},
            {QStringLiteral("architecture"), QString::fromStdString(identity.architecture)},
            {QStringLiteral("origin"), QString::fromStdString(identity.origin)},
            {QStringLiteral("installedVersion"), QString::fromStdString(
                record.installed.version.descriptor.raw)},
            {QStringLiteral("candidateVersion"), QString::fromStdString(
                candidate.version.descriptor.raw)},
            {QStringLiteral("versionScheme"), static_cast<int>(candidate.version.descriptor.scheme)},
            {QStringLiteral("trustSource"), static_cast<int>(candidate.trust_source)},
            {QStringLiteral("risk"), risk},
            {QStringLiteral("sourceEvidence"), sourceEvidence},
            {QStringLiteral("historicalInstallSource"), QJsonObject{
                {QStringLiteral("state"), static_cast<int>(historical.state)},
                {QStringLiteral("sourceName"), QString::fromStdString(historical.source_name)},
                {QStringLiteral("sourceUri"), canonical_source_uri(historical.source_uri)},
                {QStringLiteral("channel"), QString::fromStdString(historical.channel)}
            }}
        }});
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto &left, const auto &right) {
        return left.instance_id < right.instance_id;
    });
    QJsonArray candidateArray;
    for (const auto &candidate : candidates)
        candidateArray.append(candidate.value);

    const QJsonObject projection{
        {QStringLiteral("state"), state},
        {QStringLiteral("runId"), QString::fromUtf8(
            run_id.data(), static_cast<qsizetype>(run_id.size()))},
        {QStringLiteral("installedCount"), static_cast<int>(plan.installed_count)},
        {QStringLiteral("candidateCount"), static_cast<int>(candidateArray.size())},
        {QStringLiteral("unavailableCount"), static_cast<int>(plan.unavailable_count)},
        {QStringLiteral("cancelledCount"), static_cast<int>(plan.cancelled_count)},
        {QStringLiteral("incompleteCount"), static_cast<int>(plan.incomplete_count)},
        {QStringLiteral("sourceErrorCount"), static_cast<int>(plan.source_error_count)},
        {QStringLiteral("candidates"), candidateArray},
        {QStringLiteral("transactionScope"), QStringLiteral("full_system")},
        {QStringLiteral("executionAvailable"), false}
    };
    return QCryptographicHash::hash(QJsonDocument(projection).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex().toStdString();
}

SystemUpdateRecoveryAssessment assess_system_update_recovery(
    const SystemUpdatePreflightFacts &facts)
{
    SystemUpdateRecoveryAssessment assessment;
    assessment.recovery_points = facts.recovery_points;

    if (facts.recovery_path_verified.value_or(false)) {
        assessment.level = SystemUpdateRecoveryLevel::A;
        assessment.detail = facts.recovery_detail.empty()
            ? "系统回退路径已独立验证。" : facts.recovery_detail;
        return assessment;
    }
    if (facts.root_snapshot_observed.value_or(false)) {
        assessment.level = SystemUpdateRecoveryLevel::B;
        assessment.detail = facts.recovery_detail.empty()
            ? "发现根快照；覆盖范围与恢复路径尚未验证。" : facts.recovery_detail;
        return assessment;
    }
    if (facts.manager_rollback_available.value_or(false)) {
        assessment.level = SystemUpdateRecoveryLevel::C;
        assessment.detail = facts.manager_rollback_detail.empty()
            ? "已确认管理器提供回退能力；本次未执行回退。"
            : facts.manager_rollback_detail;
        return assessment;
    }
    if (facts.installation_log_available.value_or(false)
        || facts.package_cache_available.value_or(false)) {
        assessment.level = SystemUpdateRecoveryLevel::D;
        assessment.detail = facts.recovery_artifact_detail.empty()
            ? "仅观察到安装日志或包缓存；不证明可恢复当前事务。"
            : facts.recovery_artifact_detail;
        return assessment;
    }

    const bool completeNoRecoveryInventory = facts.recovery_inventory_complete.value_or(false)
        && facts.root_snapshot_observed.has_value() && !*facts.root_snapshot_observed
        && facts.manager_rollback_available.has_value() && !*facts.manager_rollback_available
        && facts.installation_log_available.has_value() && !*facts.installation_log_available
        && facts.package_cache_available.has_value() && !*facts.package_cache_available;
    if (completeNoRecoveryInventory) {
        assessment.level = SystemUpdateRecoveryLevel::E;
        assessment.detail = "已完成声明范围内的恢复方式盘点，未发现快照、管理器回退、安装日志或包缓存。";
        return assessment;
    }

    assessment.level = SystemUpdateRecoveryLevel::unknown;
    assessment.detail = facts.recovery_detail.empty()
        ? "恢复方式盘点不完整；不能把未观察到的能力认定为不存在。"
        : facts.recovery_detail;
    if (!facts.recovery_artifact_detail.empty())
        assessment.detail += " " + facts.recovery_artifact_detail;
    return assessment;
}

SystemUpdatePreflight assess_system_update_preflight(
    const SystemUpdatePlan &plan, const SystemUpdatePreflightFacts &facts)
{
    using namespace ecosystem::core;
    SystemUpdatePreflight report;
    report.recovery = assess_system_update_recovery(facts);
    report.update_route = facts.update_route;
    report.update_route_program = facts.update_route_program;
    const auto add = [&report](const char *id, PreflightCheckStatus status,
                               std::string detail) {
        report.checks.push_back({id, status, std::move(detail)});
        if (status == PreflightCheckStatus::blocked)
            ++report.blocked_count;
        else if (status == PreflightCheckStatus::unknown)
            ++report.unknown_count;
    };

    const bool plan_complete = plan.state == SystemUpdatePlanState::candidate_preview
        && plan.installed_count > 0
        && plan.checked_count + plan.foreign_count == plan.installed_count
        && plan.unavailable_count == 0 && plan.cancelled_count == 0
        && plan.incomplete_count == 0 && plan.source_error_count == 0;
    add("transaction_plan", plan_complete ? PreflightCheckStatus::passed
                                           : PreflightCheckStatus::blocked,
        plan_complete ? "当前运行有完整 pacman 系统事务候选计划。"
                      : "候选计划缺失、不完整或含有来源错误。");

    bool source_evidence_complete = !plan.candidate_records.empty();
    bool source_evidence_conflict = false;
    bool historical_source_proven = !plan.candidate_records.empty();
    bool source_fresh = !plan.candidate_records.empty();
    bool source_stale = false;
    for (const auto &record : plan.candidate_records) {
        if (!record.candidate) {
            source_evidence_complete = false;
            historical_source_proven = false;
            source_fresh = false;
            continue;
        }
        const auto &candidate = *record.candidate;
        const auto &evidence = candidate.source_evidence;
        const auto &identity = record.installed.identity;
        const bool evidencePresent = !candidate.instance_id.value.empty()
            && !candidate.software_id.value.empty()
            && !evidence.source_name.empty() && !evidence.channel.empty()
            && !evidence.checked_at_utc.empty()
            && !evidence.installation_scope.empty()
            && !evidence.installation_root.empty()
            && evidence.basis != UpdateSourceEvidenceBasis::unknown;
        source_evidence_complete = source_evidence_complete && evidencePresent;
        if ((!candidate.instance_id.value.empty()
             && candidate.instance_id.value != record.installed.instance_id.value)
            || (!candidate.software_id.value.empty()
                && candidate.software_id.value != record.installed.software_id.value)
            || identity.manager != "pacman") {
            source_evidence_conflict = true;
        } else if (evidencePresent
            && (evidence.source_name != "pacman"
                || evidence.basis != UpdateSourceEvidenceBasis::current_manager_query
                || evidence.installation_scope != identity.scope
                || evidence.installation_root != identity.install_root
                || record.update_source.basis == UpdateSourceEvidenceBasis::unknown
                || !source_evidence_matches(record.update_source, evidence))) {
            source_evidence_conflict = true;
        }
        historical_source_proven = historical_source_proven
            && record.installed.historical_source.state
                == InstallSourceEvidenceState::user_confirmed
            && !record.installed.historical_source.source_name.empty()
            && !record.installed.historical_source.channel.empty();
        const bool freshQueryEvidence =
            evidence.basis == UpdateSourceEvidenceBasis::current_manager_query
            && evidence.metadata_cached.has_value() && !*evidence.metadata_cached;
        source_fresh = source_fresh
            && (evidence.freshness == MetadataFreshness::fresh
                || (facts.update_route == SystemUpdateRoute::pacman_full_system
                    && freshQueryEvidence));
        source_stale = source_stale || evidence.freshness == MetadataFreshness::stale;
    }
    add("candidate_source_evidence",
        source_evidence_conflict ? PreflightCheckStatus::blocked
        : source_evidence_complete ? PreflightCheckStatus::passed
                                   : PreflightCheckStatus::unknown,
        source_evidence_conflict
            ? "候选身份、pacman 当前查询证据或 Core 当前来源字段互相不一致。"
        : source_evidence_complete
            ? "候选身份、pacman 当前仓库查询证据及 Core 当前来源字段一致；这不证明历史安装来源。"
            : "候选来源证据不完整，无法确认实例、仓库、scope/root 或查询依据的一致性。");

    const bool pacmanFullSystemRoute =
        facts.update_route == SystemUpdateRoute::pacman_full_system;
    const bool historicalSourceAccepted = historical_source_proven
        || (pacmanFullSystemRoute && source_evidence_complete && !source_evidence_conflict);
    add("historical_install_source",
        historicalSourceAccepted ? PreflightCheckStatus::passed
                                 : PreflightCheckStatus::unknown,
        historical_source_proven
            ? "候选实例的历史安装来源有用户确认记录。"
            : historicalSourceAccepted
                ? "pacman 完整系统事务只使用已配置的同步仓库；候选来源证据完整，历史安装来源不影响本次事务。"
                : "当前仓库候选不证明历史安装来源；历史来源仍未知或未获用户确认。");

    if (!facts.pacman_executable_available) {
        add("manager_available", PreflightCheckStatus::unknown,
            "尚未确认本机 PATH 中是否存在 pacman。");
    } else {
        add("manager_available", *facts.pacman_executable_available
                ? PreflightCheckStatus::passed : PreflightCheckStatus::blocked,
            *facts.pacman_executable_available ? "本机 PATH 中找到 pacman。"
                                               : "本机 PATH 中未找到 pacman。");
    }

    if (!facts.database_lock_present) {
        add("database_lock", PreflightCheckStatus::unknown,
            facts.database_lock_error.empty()
                ? "pacman 有效 DBPath 对应的数据库锁路径尚未检查。"
                : "无法确认 pacman 数据库锁：" + facts.database_lock_error);
    } else {
        const std::string lock_path = facts.database_lock_path.empty()
            ? "pacman 有效 DBPath 下的 db.lck" : facts.database_lock_path;
        add("database_lock", *facts.database_lock_present
                ? PreflightCheckStatus::blocked : PreflightCheckStatus::passed,
            *facts.database_lock_present
                ? lock_path + " 存在；不得清除锁或并发执行。"
                : lock_path + " 当前不存在；该检查只覆盖 pacman 有效 DBPath。 ");
    }
    if (!facts.pacman_process_present) {
        add("active_pacman_process", PreflightCheckStatus::unknown,
            "无法完整读取包管理器进程快照；Omarchy 自身更新流程仍需单独核实。");
    } else if (*facts.pacman_process_present) {
        add("active_pacman_process", PreflightCheckStatus::blocked,
            "本次进程快照发现包管理器或 Omarchy 更新进程；请等待外部事务完成后重新预检。");
    } else {
        add("active_pacman_process", PreflightCheckStatus::passed,
            "本次可见进程快照未发现 pacman/Omarchy 进程；这只说明当前观察结果，不能代替 pacman DBPath 锁、Omarchy 锁或 Broker 互斥检查。");
    }

    if (facts.omarchy_route_available.value_or(false)) {
        if (!facts.omarchy_minimum_free_bytes) {
            add("disk_space", PreflightCheckStatus::unknown,
                facts.disk_space_policy_detail.empty()
                    ? "无法从当前 Omarchy 更新脚本核实空间阈值；不能套用猜测值。"
                    : facts.disk_space_policy_detail);
        } else if (!facts.root_available_bytes) {
            add("disk_space", PreflightCheckStatus::unknown,
                facts.disk_space_policy_detail.empty()
                    ? "本次无法读取 Omarchy 更新脚本所要求的根分区可用空间。"
                    : facts.disk_space_policy_detail + " 根分区可用空间读取失败。");
        } else {
            const bool enough = *facts.root_available_bytes >= *facts.omarchy_minimum_free_bytes;
            add("disk_space", enough ? PreflightCheckStatus::passed
                                      : PreflightCheckStatus::blocked,
                "Omarchy 根分区可用 " + std::to_string(*facts.root_available_bytes)
                    + " 字节；" + (facts.disk_space_policy_detail.empty()
                        ? "当前更新脚本阈值为 "
                        : facts.disk_space_policy_detail + " 阈值为 ")
                    + std::to_string(*facts.omarchy_minimum_free_bytes)
                    + " 字节。空间不足时阻断事务；快照、下载缓存与 Btrfs Copy-on-Write 可能增加实际占用。预检不会执行 helper 或设置绕过变量。");
        }
    } else if (facts.pure_arch_route_identified) {
        constexpr std::uint64_t kDefaultFullSystemMinimumFreeBytes =
            10ULL * 1024ULL * 1024ULL * 1024ULL;
        const std::uint64_t threshold = facts.omarchy_minimum_free_bytes
            ? *facts.omarchy_minimum_free_bytes : kDefaultFullSystemMinimumFreeBytes;
        if (!facts.root_available_bytes) {
            add("disk_space", PreflightCheckStatus::unknown,
                "pacman 完整系统事务未读取根分区空间；不能据此判定空间充足。"
                "快照、下载缓存与 Btrfs Copy-on-Write 可能增加实际占用。");
        } else {
            const bool enough = *facts.root_available_bytes >= threshold;
            add("disk_space", enough ? PreflightCheckStatus::passed
                                      : PreflightCheckStatus::blocked,
                "根分区可用 " + std::to_string(*facts.root_available_bytes)
                    + " 字节；pacman 完整系统事务空间阈值 "
                    + std::to_string(threshold) + " 字节"
                    + (facts.omarchy_minimum_free_bytes
                        ? "（取自本机 Omarchy 空间检查 helper）。"
                        : "（默认 10 GiB 安全阈值）。")
                    + "快照、下载缓存与 Btrfs Copy-on-Write 可能增加实际占用。");
        }
    } else {
        add("disk_space", PreflightCheckStatus::unknown,
            "更新路径未确定，无法选择对应的空间阈值；不能将空间条件视为安全。");
    }

    if (source_stale) {
        add("source_freshness", PreflightCheckStatus::blocked,
            "至少一个当前候选来源明确标记为过期；本预检不会刷新元数据。");
    } else if (source_fresh) {
        add("source_freshness", PreflightCheckStatus::passed,
            facts.update_route == SystemUpdateRoute::pacman_full_system
                ? "所有候选均来自本轮非缓存的 pacman 同步仓库查询；预检保留原查询时间且不会重新访问网络。"
                : "所有候选的来源证据均标记为 fresh；预检保留原查询时间且不会重新访问网络。");
    } else {
        add("source_freshness", PreflightCheckStatus::unknown,
            "来源查询时间会保留，但来源新鲜度未被来源本身确认；本预检不会访问网络。");
    }

    if (facts.omarchy_route_available.value_or(false)) {
        add("update_route", PreflightCheckStatus::passed,
            facts.update_route_detail.empty()
                ? "已识别 Omarchy 更新入口；只确认路由，不调用更新命令。"
                : facts.update_route_detail);
    } else if (facts.pure_arch_route_identified) {
        add("update_route", PreflightCheckStatus::passed,
            facts.update_route_detail.empty()
                ? "已从本机发行版标识识别为纯 Arch 路径；必须保持完整系统事务语义。"
                : facts.update_route_detail);
    } else {
        add("update_route", PreflightCheckStatus::unknown,
            facts.update_route_detail.empty()
                ? "未能确认 Omarchy 标准入口或纯 Arch 更新路径。"
                : facts.update_route_detail);
    }

    if (facts.pure_arch_route_identified
        && !facts.omarchy_route_available.value_or(false)) {
        add("environment_channel", PreflightCheckStatus::passed,
            facts.omarchy_channel_detail.empty()
                ? "已识别纯 Arch；Omarchy 发行版通道不适用，pacman 仓库来源仍按候选证据展示。"
                : facts.omarchy_channel_detail);
    } else if (!facts.omarchy_route_available.value_or(false)
               && !facts.omarchy_channel_consistent) {
        add("environment_channel", PreflightCheckStatus::unknown,
            facts.omarchy_channel_detail.empty()
                ? "Omarchy 路径未确认，无法核实安装版本和当前通道。"
                : facts.omarchy_channel_detail);
    } else if (!facts.omarchy_channel_consistent) {
        add("environment_channel", PreflightCheckStatus::unknown,
            facts.omarchy_channel_detail.empty()
                ? "无法从本地安装清单和配置唯一确认 Omarchy 版本/通道。"
                : facts.omarchy_channel_detail);
    } else {
        add("environment_channel", *facts.omarchy_channel_consistent
                ? PreflightCheckStatus::passed : PreflightCheckStatus::blocked,
            facts.omarchy_channel_detail.empty()
                ? (*facts.omarchy_channel_consistent
                    ? "Omarchy 版本和活动通道已核实。"
                    : "Omarchy 镜像通道与包仓库通道不一致。")
                : facts.omarchy_channel_detail);
    }

    if (facts.pure_arch_route_identified && !facts.omarchy_route_available.value_or(false)) {
        add("omarchy_lock", PreflightCheckStatus::passed,
            "已识别纯 Arch 路径，Omarchy 专用锁不适用；pacman DBPath 锁仍单独检查。");
    } else if (!facts.omarchy_route_available.value_or(false)) {
        add("omarchy_lock", PreflightCheckStatus::unknown,
            facts.omarchy_lock_error.empty()
                ? "Omarchy 路径未确定，不能判断其专用更新锁是否适用。"
                : "无法确认 Omarchy 专用更新锁：" + facts.omarchy_lock_error);
    } else if (!facts.omarchy_lock_held) {
        add("omarchy_lock", PreflightCheckStatus::unknown,
            facts.omarchy_lock_error.empty()
                ? "未能读取 Omarchy 锁文件与系统锁表。"
                : "无法确认 Omarchy 更新锁：" + facts.omarchy_lock_error);
    } else {
        const std::string path = facts.omarchy_lock_path.empty()
            ? "Omarchy 运行时更新锁" : facts.omarchy_lock_path;
        add("omarchy_lock", *facts.omarchy_lock_held
                ? PreflightCheckStatus::blocked : PreflightCheckStatus::passed,
            *facts.omarchy_lock_held
                ? path + " 当前在系统锁表中显示为已持有；不得清理或抢占。"
                : path + " 本次观察未发现已持有 flock；该快照不保证未来状态。");
    }
    const auto capability_status = [](const std::optional<bool> &available) {
        if (!available)
            return PreflightCheckStatus::unknown;
        return *available ? PreflightCheckStatus::passed : PreflightCheckStatus::blocked;
    };
    const std::string permissionDetail = facts.task_authorization_detail.empty()
        ? (facts.omarchy_route_available.value_or(false)
            ? "尚未验证本机可为单次 Omarchy 事务提供任务级权限授权。"
            : facts.pure_arch_route_identified
                ? "尚未验证本机可为单次 pacman 完整系统事务提供任务级权限授权。"
                : "更新路径与任务级权限授权能力尚未核实。")
        : facts.task_authorization_detail;
    add("permission_policy", capability_status(facts.task_authorization_available),
        facts.task_authorization_available.value_or(false)
            ? "任务级权限机制可用；本预检没有请求或复用授权，只有用户确认后才会为本次事务单独申请。"
            : permissionDetail);
    const std::string executorDetail = facts.privileged_executor_detail.empty()
        ? "无法确认受信任系统 Broker 与固定事务路由可用；生产事务保持阻断。"
        : facts.privileged_executor_detail;
    add("privileged_executor", capability_status(facts.privileged_executor_available),
        facts.privileged_executor_available.value_or(false)
            ? "受信任系统 Broker 的固定事务路由可用；这不代表本次事务已获授权。"
            : executorDetail);
    const bool pacmanFullSystemRecoveryEvidence =
        facts.update_route == SystemUpdateRoute::pacman_full_system
        && (facts.root_snapshot_observed.value_or(false)
            || facts.manager_rollback_available.value_or(false)
            || facts.installation_log_available.value_or(false)
            || facts.package_cache_available.value_or(false));
    if (facts.recovery_path_verified.value_or(false)) {
        add("recovery_snapshot", PreflightCheckStatus::passed,
            facts.recovery_detail.empty()
                ? "本次运行已核验具体恢复点及其恢复路径。"
                : facts.recovery_detail);
    } else if (pacmanFullSystemRecoveryEvidence) {
        add("recovery_snapshot", PreflightCheckStatus::passed,
            facts.recovery_detail.empty()
                ? "pacman 完整系统事务已观察到安装日志或包缓存等恢复证据；回滚需人工使用缓存包。"
                : facts.recovery_detail);
    } else if (facts.recovery_path_verified.has_value()) {
        add("recovery_snapshot", PreflightCheckStatus::blocked,
            facts.recovery_detail.empty()
                ? "本次运行未能验证可用恢复路径；需人工处理后重新预检。"
                : facts.recovery_detail);
    } else if (!facts.root_snapshot_observed) {
        add("recovery_snapshot", PreflightCheckStatus::unknown,
            facts.recovery_detail.empty()
                ? "尚未读取根子卷快照配置和实际快照；不能承诺恢复能力。"
                : facts.recovery_detail);
    } else if (*facts.root_snapshot_observed) {
        add("recovery_snapshot", PreflightCheckStatus::unknown,
            facts.recovery_detail.empty()
                ? "观察到根子卷快照，但启动卷覆盖和恢复步骤未验证；按 FR-07 仅为 B 级证据。"
                : facts.recovery_detail);
    } else {
        add("recovery_snapshot", PreflightCheckStatus::blocked,
            facts.recovery_detail.empty()
                ? "本次成功读取的快照清单未发现根子卷恢复点；需人工评估恢复条件。"
                : facts.recovery_detail);
    }
    if (!facts.interactive_stages_known) {
        add("interactive_stages", PreflightCheckStatus::unknown,
            facts.interactive_stages_detail.empty()
                ? "尚不能判断该事务的交互公告、迁移及重启阶段。"
                : facts.interactive_stages_detail);
    } else {
        add("interactive_stages", facts.interactive_stages_present
                ? PreflightCheckStatus::blocked : PreflightCheckStatus::passed,
            facts.interactive_stages_detail.empty()
                ? (facts.interactive_stages_present
                    ? "该更新路径含需人工处理的交互阶段。"
                    : "已核对更新路径，没有发现已声明的交互阶段。")
                : facts.interactive_stages_detail);
    }

    report.execution_available = !report.checks.empty()
        && report.blocked_count == 0 && report.unknown_count == 0;

    return report;
}

SystemUpdateConfirmation decide_system_update_confirmation(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateConfirmationIdentity &identity,
    SystemUpdateConfirmationDecision decision)
{
    using namespace ecosystem::core;

    const bool currentIdentity = !identity.scan_running
        && !identity.expected_run_id.empty()
        && identity.expected_run_id == identity.current_run_id
        && !identity.expected_plan_fingerprint.empty()
        && identity.expected_plan_fingerprint == identity.current_plan_fingerprint
        && !identity.expected_preflight_id.empty()
        && identity.expected_preflight_id == identity.current_preflight_id;
    if (!currentIdentity) {
        return {SystemUpdateConfirmationState::stale, false,
                "事务计划或预检已变化；必须重新检查后再确认。"};
    }

    const bool planComplete = plan.state == SystemUpdatePlanState::candidate_preview
        && plan.installed_count > 0
        && plan.checked_count + plan.foreign_count == plan.installed_count
        && plan.unavailable_count == 0
        && plan.cancelled_count == 0
        && plan.incomplete_count == 0
        && plan.source_error_count == 0
        && !plan.candidate_records.empty();
    std::size_t observedBlocked = 0;
    std::size_t observedUnknown = 0;
    bool everyCheckPassed = !preflight.checks.empty();
    for (const SystemUpdatePreflightCheck &check : preflight.checks) {
        observedBlocked += check.status == PreflightCheckStatus::blocked;
        observedUnknown += check.status == PreflightCheckStatus::unknown;
        everyCheckPassed = everyCheckPassed && check.status == PreflightCheckStatus::passed;
    }
    const bool preflightReady = preflight.execution_available
        && preflight.blocked_count == 0
        && preflight.unknown_count == 0
        && observedBlocked == preflight.blocked_count
        && observedUnknown == preflight.unknown_count
        && everyCheckPassed;
    if (!planComplete || !preflightReady) {
        return {SystemUpdateConfirmationState::blocked, false,
                "事务计划不完整或预检存在阻断、未知及不可执行条件；未授予更新执行授权。"};
    }

    switch (decision) {
    case SystemUpdateConfirmationDecision::confirm:
        return {SystemUpdateConfirmationState::confirmed, true,
                "用户已确认当前完整 pacman 系统更新事务；本入口不会启动更新。"};
    case SystemUpdateConfirmationDecision::reject:
        return {SystemUpdateConfirmationState::rejected, false,
                "用户已拒绝当前事务；未授予更新执行授权。"};
    case SystemUpdateConfirmationDecision::cancel:
        return {SystemUpdateConfirmationState::cancelled, false,
                "用户已取消确认；未授予更新执行授权。"};
    }
    return {SystemUpdateConfirmationState::blocked, false,
            "确认决定无效；未授予更新执行授权。"};
}

} // namespace ecosystem::inventory::pacman
