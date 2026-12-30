#include "pacman_update_verification.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace ecosystem::inventory::pacman {
namespace {

using ecosystem::core::InstalledInstance;
using ecosystem::core::InstanceIdentity;

bool valid_full_candidate_plan(const SystemUpdatePlan &plan)
{
    if (plan.state != SystemUpdatePlanState::candidate_preview
        || plan.installed_count == 0
        || plan.checked_count + plan.foreign_count != plan.installed_count
        || plan.unavailable_count != 0 || plan.cancelled_count != 0
        || plan.incomplete_count != 0 || plan.source_error_count != 0
        || plan.candidate_records.empty()) {
        return false;
    }

    std::set<std::string> seen;
    for (const auto &record : plan.candidate_records) {
        if (!record.candidate
            || record.installed.identity.manager != "pacman"
            || record.installed.identity.package_id.empty()
            || record.installed.instance_id.value.empty()
            || record.installed.version.descriptor.raw.empty()
            || record.candidate->version.descriptor.raw.empty()
            || record.candidate->instance_id.value != record.installed.instance_id.value
            || record.candidate->software_id.value != record.installed.software_id.value
            || !seen.insert(record.installed.instance_id.value).second) {
            return false;
        }
    }
    return true;
}

bool same_required_identity(const InstanceIdentity &expected,
                            const InstanceIdentity &actual)
{
    return expected.manager == actual.manager
        && expected.scope == actual.scope
        && expected.install_root == actual.install_root
        && expected.package_id == actual.package_id
        && expected.architecture == actual.architecture;
}

bool valid_architecture_token(const std::string &architecture)
{
    if (architecture.empty() || architecture.size() > 32)
        return false;
    for (const char character : architecture) {
        const bool valid = (character >= 'a' && character <= 'z')
            || (character >= 'A' && character <= 'Z')
            || (character >= '0' && character <= '9')
            || character == '_' || character == '-';
        if (!valid)
            return false;
    }
    return true;
}

bool identity_transition_verified(const SystemUpdateVerificationRequest &request,
                                  const ecosystem::core::CoreRecord &planned,
                                  const InstalledInstance &actual)
{
    if (!planned.candidate)
        return false;
    const InstanceIdentity &before = planned.installed.identity;
    const InstanceIdentity &after = actual.identity;
    if (before.manager != "pacman" || after.manager != "pacman"
        || before.package_id.empty() || after.package_id != before.package_id
        || planned.installed.software_id.value.empty()
        || actual.software_id.value != planned.installed.software_id.value)
        return false;
    const auto &evidence = planned.candidate->source_evidence;
    if (evidence.source_name != "pacman" || evidence.channel.empty()
        || evidence.checked_at_utc.empty()
        || evidence.basis != ecosystem::core::UpdateSourceEvidenceBasis::current_manager_query)
        return false;
    const std::string &previous = planned.installed.version.descriptor.raw;
    const std::string &expected = planned.candidate->version.descriptor.raw;
    bool logged = false;
    for (const auto &record : request.transaction_records) {
        if (record.package_id == before.package_id
            && record.previous_version == previous
            && record.new_version == expected) {
            logged = true;
            break;
        }
    }
    if (!logged)
        return false;
    if (actual.version.descriptor.manager != "pacman"
        || actual.version.descriptor.raw != expected)
        return false;
    if (!valid_architecture_token(before.architecture)
        || !valid_architecture_token(after.architecture)
        || before.architecture == after.architecture)
        return false;
    if (before.scope != after.scope || before.install_root != after.install_root
        || before.channel != after.channel || before.qualifier != after.qualifier
        || before.branch != after.branch || before.origin != after.origin)
        return false;
    return true;
}

SystemUpdatePackageVerification package_result(
    SystemUpdatePackageVerificationState state,
    const ecosystem::core::CoreRecord &planned,
    const InstalledInstance *actual)
{
    SystemUpdatePackageVerification item;
    item.state = state;
    item.instance_id = planned.installed.instance_id.value;
    item.package_id = planned.installed.identity.package_id;
    item.previous_version = planned.installed.version.descriptor.raw;
    item.expected_version = planned.candidate
        ? planned.candidate->version.descriptor.raw : std::string{};
    if (actual)
        item.actual_version = actual->version.descriptor.raw;
    return item;
}

void retain_unverified_planned_components(SystemUpdateVerificationResult *result,
                                          const SystemUpdatePlan &plan)
{
    if (!result || !valid_full_candidate_plan(plan))
        return;
    result->packages.reserve(plan.candidate_records.size());
    for (const auto &planned : plan.candidate_records)
        result->packages.push_back(package_result(
            SystemUpdatePackageVerificationState::not_checked, planned, nullptr));
    result->unknown_change_count = result->packages.size();
}

} // namespace

SystemUpdateVerificationResult verify_system_update_after_scan(
    const SystemUpdateVerificationRequest &request,
    const ecosystem::core::ScanSnapshot &installed_snapshot,
    const std::string &verification_run_id)
{
    using ecosystem::core::SnapshotState;

    SystemUpdateVerificationResult result;
    result.execution_state = request.execution_state;
    result.recovery = request.recovery;
    result.manual_intervention_detail =
        "执行状态、事务身份或完整回读证据不足；人工处理结论保持待核实。";
    result.run_id = request.run_id;
    result.plan_fingerprint = request.plan_fingerprint;
    result.preflight_id = request.preflight_id;
    result.execution_id = request.execution_id;
    result.verification_run_id = verification_run_id;
    result.verification_capture_id = installed_snapshot.capture_id;
    result.candidate_count = request.plan.candidate_records.size();
    retain_unverified_planned_components(&result, request.plan);

    if (request.execution_state == SystemUpdateExecutionState::outcome_unknown) {
        result.state = SystemUpdateVerificationState::unknown;
        result.detail = "执行结果未知；未自动扫描，以免把仍在运行的事务状态误判为最终状态。";
        return result;
    }
    if (request.run_id.empty() || request.plan_fingerprint.empty()
        || request.preflight_id.empty() || request.execution_id.empty()
        || !valid_full_candidate_plan(request.plan)) {
        result.state = SystemUpdateVerificationState::stale;
        result.detail = "事务身份或完整候选计划不完整；拒绝关联更新后验证结果。";
        return result;
    }
    if (verification_run_id.empty() || verification_run_id == request.run_id
        || installed_snapshot.capture_id.empty()
        || installed_snapshot.capture_id == request.previous_capture_id) {
        result.state = SystemUpdateVerificationState::stale;
        result.detail = "回读扫描身份无效或复用了更新前快照；不能作为更新后验证。";
        return result;
    }
    if (installed_snapshot.source_id != "pacman") {
        result.state = SystemUpdateVerificationState::unknown;
        result.detail = "回读快照不属于 pacman 本地安装来源；安装状态未知。";
        return result;
    }
    if (installed_snapshot.cancelled
        || (installed_snapshot.cancellation_token
            && installed_snapshot.cancellation_token->is_cancelled())) {
        result.state = SystemUpdateVerificationState::cancelled;
        result.detail = "更新后只读回读已取消；不宣告成功。";
        return result;
    }
    if (installed_snapshot.state != SnapshotState::complete
        || !installed_snapshot.errors.empty()) {
        result.state = SystemUpdateVerificationState::unknown;
        result.detail = "pacman 本地数据库回读不完整或含诊断；实际安装状态待核实。";
        return result;
    }
    if (request.execution_state != SystemUpdateExecutionState::succeeded
        && request.execution_state != SystemUpdateExecutionState::failed
        && request.execution_state != SystemUpdateExecutionState::cancelled) {
        result.state = SystemUpdateVerificationState::unknown;
        result.detail = "执行器没有可验证的终态；不使用该回读快照判定事务完成。";
        return result;
    }

    result.packages.clear();
    result.unknown_change_count = 0;

    std::map<std::string, std::vector<const InstalledInstance *>> by_instance_id;
    std::map<std::string, std::vector<const InstalledInstance *>> by_package_scope;
    for (const InstalledInstance &instance : installed_snapshot.instances) {
        by_instance_id[instance.instance_id.value].push_back(&instance);
        const InstanceIdentity &identity = instance.identity;
        if (identity.manager == "pacman") {
            const std::string key = identity.scope + "\n" + identity.install_root
                + "\n" + identity.package_id;
            by_package_scope[key].push_back(&instance);
        }
    }

    bool ambiguous_identity = false;
    for (const auto &planned : request.plan.candidate_records) {
        const auto matches = by_instance_id.find(planned.installed.instance_id.value);
        if (matches == by_instance_id.end()) {
            const auto &identity = planned.installed.identity;
            const std::string key = identity.scope + "\n" + identity.install_root
                + "\n" + identity.package_id;
            const auto related = by_package_scope.find(key);
            if (related != by_package_scope.end()) {
                if (related->second.size() == 1) {
                    const InstalledInstance &actual = *related->second.front();
                    if (identity_transition_verified(request, planned, actual)) {
                        auto item = package_result(
                            SystemUpdatePackageVerificationState::identity_transition_verified,
                            planned, &actual);
                        item.change_state = SystemUpdateComponentChangeState::changed;
                        item.previous_architecture = planned.installed.identity.architecture;
                        item.actual_architecture = actual.identity.architecture;
                        item.identity_transition_detail =
                            "实例身份发生架构迁移（" + item.previous_architecture + " → "
                            + item.actual_architecture
                            + "）；包名一致、pacman 事务日志记录升级、新版本达到计划目标、架构变化有包元数据证据。";
                        result.packages.push_back(std::move(item));
                        ++result.identity_transition_verified_count;
                    } else {
                        result.packages.push_back(package_result(
                            SystemUpdatePackageVerificationState::identity_mismatch,
                            planned, related->second.front()));
                    }
                } else {
                    result.packages.push_back(package_result(
                        SystemUpdatePackageVerificationState::ambiguous, planned, nullptr));
                    ambiguous_identity = true;
                }
            } else {
                result.packages.push_back(package_result(
                    SystemUpdatePackageVerificationState::missing, planned, nullptr));
            }
            continue;
        }

        if (matches->second.size() != 1) {
            result.packages.push_back(package_result(
                SystemUpdatePackageVerificationState::ambiguous, planned, nullptr));
            ambiguous_identity = true;
            continue;
        }

        const InstalledInstance &actual = *matches->second.front();
        const auto actualStableId = ecosystem::core::make_install_instance_id(actual.identity);
        if (!same_required_identity(planned.installed.identity, actual.identity)
            || actual.software_id.value != planned.installed.software_id.value
            || !actualStableId.id
            || actualStableId.id->value != actual.instance_id.value) {
            result.packages.push_back(package_result(
                SystemUpdatePackageVerificationState::identity_mismatch, planned, &actual));
            continue;
        }

        const std::string actual_version = actual.version.descriptor.raw;
        const std::string expected_version = planned.candidate->version.descriptor.raw;
        const std::string previous_version = planned.installed.version.descriptor.raw;
        if (actual.version.descriptor.manager != "pacman" || actual_version.empty()) {
            result.packages.push_back(package_result(
                SystemUpdatePackageVerificationState::version_mismatch, planned, &actual));
        } else if (actual_version == expected_version) {
            auto item = package_result(
                SystemUpdatePackageVerificationState::verified, planned, &actual);
            item.change_state = actual_version == previous_version
                ? SystemUpdateComponentChangeState::unchanged
                : SystemUpdateComponentChangeState::changed;
            result.packages.push_back(std::move(item));
            ++result.verified_count;
        } else if (actual_version == previous_version) {
            auto item = package_result(
                SystemUpdatePackageVerificationState::unchanged, planned, &actual);
            item.change_state = SystemUpdateComponentChangeState::unchanged;
            result.packages.push_back(std::move(item));
        } else {
            auto item = package_result(
                SystemUpdatePackageVerificationState::version_mismatch, planned, &actual);
            item.change_state = SystemUpdateComponentChangeState::changed;
            result.packages.push_back(std::move(item));
        }
    }

    for (const auto &item : result.packages) {
        switch (item.change_state) {
        case SystemUpdateComponentChangeState::changed: ++result.changed_count; break;
        case SystemUpdateComponentChangeState::unchanged: ++result.unchanged_count; break;
        case SystemUpdateComponentChangeState::unknown: ++result.unknown_change_count; break;
        }
    }

    const std::size_t matched_count = result.verified_count
        + result.identity_transition_verified_count;
    if (ambiguous_identity) {
        result.state = SystemUpdateVerificationState::unknown;
        result.detail = "回读快照中的实例身份不唯一；不能安全匹配本次事务候选。";
    } else if (matched_count == result.candidate_count
               && request.execution_state == SystemUpdateExecutionState::succeeded) {
        if (result.identity_transition_verified_count > 0) {
            result.state = SystemUpdateVerificationState::verified_with_identity_transitions;
            result.detail = "执行器报告成功；本次完整计划中的所有候选版本均与新的 pacman 本地回读精确匹配，其中 "
                + std::to_string(result.identity_transition_verified_count)
                + " 个候选发生有证据的实例身份迁移（架构变化）。";
        } else {
            result.state = SystemUpdateVerificationState::verified_complete;
            result.detail = "执行器报告成功，且本次完整计划中的所有候选版本均与新的 pacman 本地回读精确匹配。";
        }
    } else if (matched_count > 0 && matched_count < result.candidate_count) {
        result.state = SystemUpdateVerificationState::partially_verified;
        result.detail = "仅部分候选版本与新 pacman 本地回读匹配；事务不能标记为完整成功。";
    } else if (request.execution_state == SystemUpdateExecutionState::failed) {
        result.state = SystemUpdateVerificationState::execution_failed;
        result.detail = "执行器报告失败；已保留只读回读结果，事务不能标记为成功。";
    } else if (request.execution_state == SystemUpdateExecutionState::cancelled) {
        result.state = SystemUpdateVerificationState::execution_cancelled;
        result.detail = "执行器报告取消；已保留只读回读结果，事务不能标记为成功。";
    } else {
        result.state = SystemUpdateVerificationState::not_verified;
        result.detail = "执行器报告结束，但新安装版本未与本次计划目标完全匹配。";
    }

    if (result.state == SystemUpdateVerificationState::verified_complete) {
        result.manual_intervention_state = SystemUpdateManualInterventionState::not_required;
        result.manual_intervention_detail =
            "执行器报告成功且完整候选计划均与新 pacman 回读匹配；未发现未完成的包事务证据。"
            "此判断不覆盖重启、重新登录或事务范围外的系统状态。";
    } else if (result.state
               == SystemUpdateVerificationState::verified_with_identity_transitions) {
        result.manual_intervention_state = SystemUpdateManualInterventionState::not_required;
        result.manual_intervention_detail =
            "执行器报告成功；完整候选计划均与新 pacman 回读匹配，其中 "
            + std::to_string(result.identity_transition_verified_count)
            + " 个候选的实例身份发生架构迁移，且具备包名一致、pacman 事务日志记录升级、"
              "新版本达到计划目标与包元数据架构证据。"
              "此判断不覆盖重启、重新登录或事务范围外的系统状态。";
    } else if (result.changed_count > 0
               && matched_count < result.candidate_count
               && (result.state == SystemUpdateVerificationState::partially_verified
                   || result.state == SystemUpdateVerificationState::not_verified
                   || result.state == SystemUpdateVerificationState::execution_failed
                   || result.state == SystemUpdateVerificationState::execution_cancelled)) {
        result.manual_intervention_state = SystemUpdateManualInterventionState::required;
        result.manual_intervention_detail =
            "完整身份匹配的只读回读确认计划候选中已有版本变化，但并非全部候选达到目标版本；"
            "需要人工核实并决定如何完成或修复。未生成自动恢复命令。";
    } else {
        result.manual_intervention_state = SystemUpdateManualInterventionState::unknown;
        result.manual_intervention_detail =
            "现有执行状态和候选包回读不足以证明无需人工处理，也没有独立的未完成事务证据；保持待核实。";
    }
    return result;
}

} // namespace ecosystem::inventory::pacman
