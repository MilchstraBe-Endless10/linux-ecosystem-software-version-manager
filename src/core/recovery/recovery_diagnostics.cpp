#include "recovery_diagnostics.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>

namespace ecosystem::core::recovery {
namespace {

std::string trimmed(const std::string &value)
{
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin])) != 0)
        ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0)
        --end;
    return value.substr(begin, end - begin);
}

std::string truncate_utf8(const std::string &value, std::size_t max_bytes)
{
    if (value.size() <= max_bytes)
        return value;
    std::size_t end = max_bytes;
    while (end > 0 && (static_cast<unsigned char>(value[end]) & 0xC0U) == 0x80U)
        --end;
    return value.substr(0, end) + "…";
}

bool starts_with_ci(const std::string &text, std::size_t offset, const char *prefix)
{
    const std::size_t length = std::char_traits<char>::length(prefix);
    if (offset + length > text.size())
        return false;
    for (std::size_t index = 0; index < length; ++index) {
        if (std::tolower(static_cast<unsigned char>(text[offset + index]))
            != std::tolower(static_cast<unsigned char>(prefix[index])))
            return false;
    }
    return true;
}

bool is_url_terminator(char ch)
{
    return std::isspace(static_cast<unsigned char>(ch)) != 0
        || ch == '"' || ch == '\'' || ch == '<' || ch == '>' || ch == ')'
        || ch == ']' || ch == '}';
}

std::string redact_single_url(const std::string &url)
{
    const std::size_t scheme = url.find("://");
    if (scheme == std::string::npos)
        return url;
    std::string prefix = url.substr(0, scheme + 3);
    std::string rest = url.substr(scheme + 3);
    std::size_t authority_end = rest.find_first_of("/?#");
    std::string authority = authority_end == std::string::npos
        ? rest : rest.substr(0, authority_end);
    std::string tail = authority_end == std::string::npos
        ? std::string{} : rest.substr(authority_end);
    const std::size_t at = authority.rfind('@');
    if (at != std::string::npos)
        authority = authority.substr(at + 1);
    const std::size_t query = tail.find('?');
    if (query != std::string::npos)
        tail = tail.substr(0, query) + "?<redacted>";
    return prefix + authority + tail;
}

void redact_header_line(std::string *text, const char *header)
{
    const std::size_t length = std::char_traits<char>::length(header);
    std::size_t search_from = 0;
    while (true) {
        std::size_t found = std::string::npos;
        for (std::size_t index = search_from; index + length <= text->size(); ++index) {
            if (starts_with_ci(*text, index, header)) {
                found = index;
                break;
            }
        }
        if (found == std::string::npos)
            return;
        const std::size_t value_start = found + length;
        std::size_t line_end = text->find('\n', value_start);
        if (line_end == std::string::npos)
            line_end = text->size();
        const std::string replacement = " <redacted>";
        text->replace(value_start, line_end - value_start, replacement);
        search_from = value_start + replacement.size();
    }
}

void add_action(std::vector<DiagnosticAction> *actions, std::string title,
                std::string confirmed_fact, std::string diagnostic_basis,
                std::string impact_scope, std::string risk_level,
                bool changes_system, bool requires_admin, std::string guidance)
{
    DiagnosticAction action;
    action.title = std::move(title);
    action.confirmed_fact = std::move(confirmed_fact);
    action.diagnostic_basis = std::move(diagnostic_basis);
    action.impact_scope = std::move(impact_scope);
    action.risk_level = std::move(risk_level);
    action.changes_system = changes_system;
    action.requires_admin = requires_admin;
    action.executable = false;
    action.guidance = std::move(guidance);
    actions->push_back(std::move(action));
}

std::string state_label(const std::string &state)
{
    if (state == "state_unknown" || state == "outcome_unknown"
        || state == "execution_state_unknown")
        return "状态待核实";
    if (state == "failed" || state == "execution_failed")
        return "失败";
    if (state == "verification_failed")
        return "回读核验失败";
    if (state == "waiting_retry")
        return "等待重试";
    if (state == "blocked")
        return "已阻断";
    if (state == "running" || state == "execution_running")
        return "执行中";
    if (state == "verifying" || state == "verification_running")
        return "核验中";
    if (state == "delegated_launched")
        return "已委托外部终端";
    if (state == "observed_other_version")
        return "观察到其他版本";
    if (state == "unverified")
        return "待核验";
    if (state == "error" || state == "rate_limited" || state == "timeout"
        || state == "not_found" || state == "invalid_release")
        return "只读检查失败";
    if (state == "execution_denied")
        return "系统授权被拒绝";
    if (state == "partially_verified")
        return "部分核验";
    if (state == "verification_unknown")
        return "核验结果未知";
    if (state == "not_verified")
        return "未核验";
    if (state == "execution_cancelled" || state == "cancelled")
        return "已取消";
    if (state == "succeeded")
        return "已成功";
    if (state.empty())
        return "未记录";
    return state;
}

std::string failure_stage_label(const std::string &stage)
{
    if (stage == "preflight_or_authorization")
        return "事务未启动：预检或授权阶段";
    if (stage == "confirmation")
        return "事务未启动：用户确认阶段";
    if (stage == "execution")
        return "执行阶段";
    if (stage == "execution_state_unknown")
        return "执行阶段状态待核实";
    if (stage == "post_update_verification")
        return "执行后安装状态核验阶段";
    if (stage == "download")
        return "下载阶段（未写入）";
    if (stage == "lock")
        return "包数据库锁冲突";
    if (stage == "signature_verification")
        return "签名 / 校验和验证阶段";
    if (stage == "read_only_check")
        return "只读检查阶段";
    if (stage == "runtime_after_update")
        return "更新后运行阶段";
    if (stage.empty())
        return "未记录";
    return stage;
}

bool is_failure_state(const std::string &state)
{
    return state == "state_unknown" || state == "outcome_unknown"
        || state == "execution_state_unknown" || state == "failed"
        || state == "execution_failed" || state == "verification_failed"
        || state == "partially_verified" || state == "verification_unknown"
        || state == "not_verified" || state == "unverified"
        || state == "observed_other_version" || state == "execution_denied"
        || state == "error" || state == "rate_limited" || state == "timeout"
        || state == "not_found" || state == "invalid_release"
        || state == "waiting_retry";
}

} // namespace

const char *failure_kind_name(FailureKind kind) noexcept
{
    switch (kind) {
    case FailureKind::none: return "none";
    case FailureKind::read_only_check_failed: return "read_only_check_failed";
    case FailureKind::download_failed: return "download_failed";
    case FailureKind::lock_conflict: return "lock_conflict";
    case FailureKind::signature_verification_failed:
        return "signature_verification_failed";
    case FailureKind::interrupted_state_unknown: return "interrupted_state_unknown";
    case FailureKind::verification_mismatch: return "verification_mismatch";
    case FailureKind::post_update_runtime_issue: return "post_update_runtime_issue";
    case FailureKind::reboot_required: return "reboot_required";
    case FailureKind::write_failed: return "write_failed";
    case FailureKind::unknown: return "unknown";
    }
    return "unknown";
}

const char *failure_kind_label(FailureKind kind) noexcept
{
    switch (kind) {
    case FailureKind::none:
        return "当前无待处理故障";
    case FailureKind::read_only_check_failed:
        return "只读检查失败（保留旧数据，不标记最新）";
    case FailureKind::download_failed:
        return "下载失败（未写入）";
    case FailureKind::lock_conflict:
        return "包数据库锁冲突（不清锁、不杀进程）";
    case FailureKind::signature_verification_failed:
        return "签名 / 校验和验证失败（阻止写入）";
    case FailureKind::interrupted_state_unknown:
        return "状态待核实（安装中断 / 异常退出）";
    case FailureKind::verification_mismatch:
        return "验证不一致（版本 / PATH 与预期不符）";
    case FailureKind::post_update_runtime_issue:
        return "更新完成但程序运行异常（与更新结果分开记录）";
    case FailureKind::reboot_required:
        return "需要重启 / 重新登录";
    case FailureKind::write_failed:
        return "写入失败（不自动重试）";
    case FailureKind::unknown:
        return "故障类型待核实";
    }
    return "故障类型待核实";
}

std::string redact_sensitive_text(const std::string &text)
{
    std::string result;
    result.reserve(text.size());
    std::size_t index = 0;
    while (index < text.size()) {
        std::size_t scheme_pos = std::string::npos;
        std::size_t scheme_len = 0;
        for (std::size_t probe = index; probe < text.size(); ++probe) {
            if (starts_with_ci(text, probe, "https://")) {
                scheme_pos = probe;
                scheme_len = 8;
                break;
            }
            if (starts_with_ci(text, probe, "http://")) {
                scheme_pos = probe;
                scheme_len = 7;
                break;
            }
        }
        if (scheme_pos == std::string::npos) {
            result.append(text, index, std::string::npos);
            break;
        }
        result.append(text, index, scheme_pos - index);
        std::size_t end = scheme_pos + scheme_len;
        while (end < text.size() && !is_url_terminator(text[end]))
            ++end;
        result.append(redact_single_url(text.substr(scheme_pos, end - scheme_pos)));
        index = end;
    }
    redact_header_line(&result, "authorization:");
    redact_header_line(&result, "proxy-authorization:");
    redact_header_line(&result, "set-cookie:");
    redact_header_line(&result, "cookie:");
    return result;
}

std::string sanitize_diagnostic_line(const std::string &line)
{
    std::string cleaned;
    cleaned.reserve(line.size());
    for (char ch : line) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if (byte == '\r' || byte == '\n' || byte == '\t') {
            cleaned.push_back(' ');
        } else if (byte < 0x20U || byte == 0x7FU) {
            continue;
        } else {
            cleaned.push_back(ch);
        }
    }
    cleaned = trimmed(cleaned);
    cleaned = redact_sensitive_text(cleaned);
    return truncate_utf8(cleaned, 400);
}

FailureKind classify_failure(const DiagnosticInput &input) noexcept
{
    if (input.signature_or_checksum_failed)
        return FailureKind::signature_verification_failed;
    if (input.lock_conflict)
        return FailureKind::lock_conflict;
    if (input.state == "state_unknown" || input.state == "outcome_unknown"
        || input.state == "execution_state_unknown"
        || input.failure_stage == "execution_state_unknown")
        return FailureKind::interrupted_state_unknown;
    if (input.runtime_issue_after_update)
        return FailureKind::post_update_runtime_issue;
    if (input.path_mismatch)
        return FailureKind::verification_mismatch;
    if (input.requires_reboot)
        return FailureKind::reboot_required;
    if (input.download_incomplete && !input.write_attempted)
        return FailureKind::download_failed;
    if (input.write_attempted) {
        if (input.state == "verification_failed" || input.state == "partially_verified"
            || input.state == "verification_unknown" || input.state == "not_verified"
            || input.state == "observed_other_version" || input.state == "unverified"
            || input.failure_stage == "post_update_verification")
            return FailureKind::verification_mismatch;
        if (is_failure_state(input.state) || !input.failure_stage.empty())
            return FailureKind::write_failed;
    }
    if (!input.write_attempted && input.download_incomplete)
        return FailureKind::download_failed;
    if (is_failure_state(input.state) || input.state == "blocked"
        || input.state == "unknown" || input.state == "unavailable")
        return FailureKind::read_only_check_failed;
    if (input.state.empty() || input.state == "none" || input.state == "succeeded"
        || input.state == "up_to_date" || input.state == "candidate"
        || input.state == "installed_newer")
        return FailureKind::none;
    return FailureKind::unknown;
}

DiagnosticReport build_diagnostic_report(const DiagnosticInput &input)
{
    DiagnosticReport report;
    report.kind = classify_failure(input);
    report.kind_label = failure_kind_label(report.kind);
    report.task_id = trimmed(input.task_id);
    report.manager = trimmed(input.manager);
    report.target = trimmed(input.target);
    report.title = trimmed(input.title);
    report.state_label = state_label(input.state);
    report.failure_stage_label = failure_stage_label(input.failure_stage);
    report.error_detail = truncate_utf8(sanitize_diagnostic_line(input.error_detail), 300);
    report.created_at_utc = trimmed(input.created_at_utc);
    report.updated_at_utc = trimmed(input.updated_at_utc);
    report.installed_version = trimmed(input.installed_version);
    report.target_version = trimmed(input.target_version);
    report.recovery_level = trimmed(input.recovery_level);
    report.recovery_detail = truncate_utf8(sanitize_diagnostic_line(input.recovery_detail), 300);
    report.generated_at_utc = trimmed(input.generated_at_utc);
    report.read_only = true;
    report.auto_rollback = false;
    report.has_executable_recovery = false;

    const std::size_t log_start = input.log_lines.size() > 20
        ? input.log_lines.size() - 20 : 0;
    for (std::size_t index = log_start; index < input.log_lines.size(); ++index) {
        std::string line = sanitize_diagnostic_line(input.log_lines[index]);
        if (!line.empty())
            report.log_lines.push_back(std::move(line));
    }

    if (report.kind == FailureKind::none) {
        report.known_facts.push_back("当前没有待核实、失败或需人工介入的任务记录。");
        report.known_facts.push_back(
            "故障恢复页仅提供只读诊断：不会修改系统、不会自动回滚，也不会清除包锁或强杀进程。");
        report.uncertainties.push_back(
            "未发现故障记录不等于系统绝对健康；仍需以重新扫描与来源检查结果为准。");
        add_action(&report.actions, "查看任务历史与脱敏诊断",
                   "当前没有待处理的故障记录。",
                   "任务队列、历史任务与来源检查均未报告失败或待核实状态。",
                   "仅打开只读的任务历史与诊断导出，不改变系统。",
                   "low", false, false,
                   "可在任务历史中筛选并导出脱敏诊断；导出不会查询来源或执行软件事务。");
        report.potential_impacts.push_back("只读诊断不改变系统状态。");
        return report;
    }

    if (!report.task_id.empty())
        report.known_facts.push_back("任务 ID：" + report.task_id);
    if (!report.manager.empty())
        report.known_facts.push_back("来源 / 管理器：" + report.manager);
    if (!report.target.empty())
        report.known_facts.push_back("目标 / 安装包：" + report.target);
    if (!report.title.empty() && report.title != report.target)
        report.known_facts.push_back("任务：" + report.title);
    if (!input.state.empty())
        report.known_facts.push_back("当前状态：" + report.state_label);
    if (!input.failure_stage.empty())
        report.known_facts.push_back("故障阶段：" + report.failure_stage_label);
    if (!report.error_detail.empty())
        report.known_facts.push_back("错误 / 细节：" + report.error_detail);
    if (!report.installed_version.empty() || !report.target_version.empty()) {
        report.known_facts.push_back("版本：" + (report.installed_version.empty()
            ? std::string("未登记") : report.installed_version)
            + (report.target_version.empty() ? std::string{}
                : " → " + report.target_version));
    }
    if (!report.updated_at_utc.empty())
        report.known_facts.push_back("记录时间：" + report.updated_at_utc);
    else if (!report.created_at_utc.empty())
        report.known_facts.push_back("记录时间：" + report.created_at_utc);
    if (input.write_attempted)
        report.known_facts.push_back("写入尝试：是（不自动重试写入）");
    else
        report.known_facts.push_back("写入尝试：否");
    if (input.exit_code_zero)
        report.known_facts.push_back("命令退出码：0（不等于安装已验证成功）");
    if (input.version_verified)
        report.known_facts.push_back("回读核验：已验证版本一致");
    if (input.lock_conflict) {
        report.known_facts.push_back("本地只读探测：包数据库锁被占用"
            + (input.lock_holder.empty() ? std::string{} : "（" + input.lock_holder + "）"));
    }
    if (input.signature_or_checksum_failed)
        report.known_facts.push_back("签名 / 校验和验证：失败，写入已阻止");
    if (input.rescan_completed)
        report.known_facts.push_back("故障后重扫：已完成");
    else if (report.kind == FailureKind::interrupted_state_unknown
             || report.kind == FailureKind::write_failed)
        report.known_facts.push_back("故障后重扫：尚未完成");
    if (!report.recovery_level.empty()) {
        report.known_facts.push_back("恢复能力证据：" + report.recovery_level
            + (report.recovery_detail.empty() ? std::string{}
                : " — " + report.recovery_detail));
    }
    for (const std::string &point : input.recovery_points) {
        const std::string cleaned = truncate_utf8(sanitize_diagnostic_line(point), 200);
        if (!cleaned.empty())
            report.known_facts.push_back("恢复点：" + cleaned);
    }
    if (input.snapshot_observed)
        report.known_facts.push_back("已观察到快照证据（恢复路径与覆盖范围未验证）");
    for (const std::string &fact : input.extra_facts) {
        const std::string cleaned = truncate_utf8(sanitize_diagnostic_line(fact), 300);
        if (!cleaned.empty())
            report.known_facts.push_back(cleaned);
    }

    switch (report.kind) {
    case FailureKind::read_only_check_failed:
        report.uncertainties.push_back(
            "未取得最新版本证据；上次成功检查的数据与时间仍保留，不标记为最新。");
        report.uncertainties.push_back(
            "无法仅凭本次失败区分网络断开、来源限流或来源配置错误，需查看来源诊断。");
        add_action(&report.actions, "按退避策略重新检查来源",
                   "检查失败但未进入写入阶段。",
                   "任务状态与错误详情：" + (report.error_detail.empty()
                       ? std::string("只读检查失败") : report.error_detail),
                   "仅重新查询来源，不修改已安装软件。",
                   "low", false, false,
                   "等待退避或网络恢复后在应用内重新检查；失败的检查不会被标记为最新。");
        add_action(&report.actions, "查看来源与适配器诊断",
                   "来源错误与不可用计数可在来源页查看。",
                   "来源页保留最近来源诊断与检查时间。",
                   "只读查看来源诊断，不改变系统。",
                   "low", false, false,
                   "打开来源与适配器页核对失败来源、最近成功时间与下次检查条件。");
        report.potential_impacts.push_back(
            "不影响已安装软件；但不会获得最新版本证据，也不会把失败检查标为最新。");
        break;
    case FailureKind::download_failed:
        report.uncertainties.push_back("下载文件完整性尚未验证；尚未进入写入阶段。");
        report.uncertainties.push_back("来源或目标版本是否变化尚未重新确认。");
        add_action(&report.actions, "重新验证来源后重新下载",
                   "下载失败且未进入写入阶段。",
                   "任务阶段为下载，写入尝试为否。",
                   "仅涉及可信来源下载，不修改已安装软件。",
                   "low", false, false,
                   "先重新检查来源与目标版本并核对校验信息，再决定是否重新下载；来源或目标版本改变即停止。");
        add_action(&report.actions, "核对下载来源与校验和",
                   "当前没有可信的完整下载文件。",
                   "下载阶段报错与来源证据。",
                   "只读核对来源与校验和，不执行下载文件。",
                   "low", false, false,
                   "在重新下载前核对来源地址、版本与校验信息；不要执行未校验的下载文件。");
        report.potential_impacts.push_back("仅涉及下载阶段；不会修改已安装版本。");
        break;
    case FailureKind::lock_conflict:
        report.uncertainties.push_back("外部事务的进度与结果未知；不能判断锁何时释放。");
        report.uncertainties.push_back("占用进程身份可能不完整（仅本地只读探测）。");
        add_action(&report.actions, "等待外部事务结束并重新预检",
                   "包数据库锁被其他进程占用。",
                   "本地只读锁探测与占用信息。",
                   "不改动锁文件、不结束外部进程；仅等待并重新预检。",
                   "low", false, false,
                   "不要清除包数据库锁或强杀外部包管理器；等待终端或其他更新结束后重新预检。");
        add_action(&report.actions, "查看占用信息",
                   "已记录只读探测到的锁占用信息。",
                   "锁占用信息：" + (input.lock_holder.empty()
                       ? std::string("未取得进程详情") : input.lock_holder),
                   "只读查看，不改变系统。",
                   "low", false, false,
                   "可在任务历史或系统终端中人工确认占用进程；本应用不提供强制解锁按钮。");
        report.potential_impacts.push_back(
            "清除锁或并发写入会破坏包数据库一致性；本应用只读等待，不清锁、不杀进程。");
        break;
    case FailureKind::signature_verification_failed:
        report.uncertainties.push_back("镜像源或官方信任链的当前状态尚未核实。");
        report.uncertainties.push_back("是否存在镜像不同步、密钥过期或系统时间异常未知。");
        add_action(&report.actions, "人工核查官方信任链或镜像源后重新审核",
                   "签名或校验和验证失败，写入已阻止。",
                   "验签 / 校验失败记录与来源证据。",
                   "修复信任链或镜像源前不会安装该软件。",
                   "medium", false, true,
                   "检查官方密钥环、镜像源与系统时间后重新审核；不要跳过验签。");
        add_action(&report.actions, "查看来源与诊断证据",
                   "当前安装被阻止。",
                   "来源证据与失败阶段。",
                   "只读查看，不改变系统。",
                   "low", false, false,
                   "在来源与适配器页核对镜像源与签名配置，必要时导出脱敏诊断人工排查。");
        report.potential_impacts.push_back(
            "跳过验签会安装未经信任的软件；本应用不会自动跳过验证或重试绕过校验。");
        break;
    case FailureKind::interrupted_state_unknown:
        report.uncertainties.push_back(
            "包数据库与实际安装状态尚未重新扫描核实；不能假定事务已完成或未发生部分写入。");
        if (!input.rescan_completed)
            report.uncertainties.push_back("故障后尚未完成只读重扫核验。");
        if (report.recovery_level.empty() || report.recovery_level == "unknown") {
            report.uncertainties.push_back("恢复能力与恢复点证据不足，未验证可用的回滚路径。");
        } else if (!input.recovery_path_verified) {
            report.uncertainties.push_back(
                "已观察到的快照 / 恢复点只是潜在恢复证据，恢复路径与覆盖范围尚未验证。");
        }
        if (!input.lock_conflict)
            report.uncertainties.push_back("是否仍有外部包管理器进程或锁占用尚未确认。");
        add_action(&report.actions, "只读重新扫描核验包数据库与实例",
                   "任务状态待核实，不能确认写入是否完成。",
                   "任务状态与故障阶段（" + report.failure_stage_label + "）。",
                   "只读查询，不写入、不重放事务、不自动回滚。",
                   "low", false, false,
                   "在应用内重新扫描核验实际安装版本、服务与路径；核实前禁止自动重试或重复执行写入。");
        add_action(&report.actions, "查看任务历史与导出脱敏诊断",
                   "任务保留了故障阶段与最近诊断输出。",
                   "任务历史中的诊断记录。",
                   "只读查看与导出脱敏 JSON，不改变系统。",
                   "low", false, false,
                   "核对任务 ID、时间、来源、安装包与日志；导出前检查脱敏内容。");
        add_action(&report.actions, "人工确认后再重新授权更新",
                   "状态待核实期间不会自动重放写入。",
                   "状态待核实与无自动重试策略。",
                   "重新授权会创建新任务、重新预检并可能改变系统。",
                   "medium", true, true,
                   "只有在只读核验完成且确认系统状态后，才由用户重新发起并批准新的更新计划。");
        report.potential_impacts.push_back(
            "盲目续装、重复执行写入或自动回滚可能造成重复写入、包数据库不一致或覆盖新近配置；本应用不会自动重放或自动回滚。");
        report.potential_impacts.push_back("清除包锁或强杀外部事务可能损坏包数据库。");
        break;
    case FailureKind::verification_mismatch:
        report.uncertainties.push_back(
            "PATH、别名、shell 缓存或多个并存实例中哪一个生效尚未完全确认。");
        report.uncertainties.push_back("命令退出码为 0 不等于新版本已生效或功能正常。");
        add_action(&report.actions, "只读诊断 PATH、别名与并存实例",
                   "写入后版本 / PATH 与预期不一致。",
                   "回读核验结果与版本对比。",
                   "只读检查，不覆盖其他管理器或并存实例。",
                   "low", false, false,
                   "核对当前生效路径、别名、shell 缓存与多个并存实例；不擅自覆盖另一个管理器的软件。");
        add_action(&report.actions, "人工确认当前生效实例后再决定是否重装",
                   "验证不一致，当前生效实例尚未确认。",
                   "版本不一致与生效路径证据。",
                   "重新安装会改变系统状态并可能影响其他实例。",
                   "medium", true, true,
                   "先确认当前生效路径与来源，再由用户决定是否重新安装或调整 PATH；修复动作需另行批准。");
        report.potential_impacts.push_back(
            "覆盖其他管理器或并存实例可能破坏来源归属与运行环境。");
        break;
    case FailureKind::post_update_runtime_issue:
        report.uncertainties.push_back("运行异常的具体原因（库、配置、服务或权限）尚未确定。");
        report.uncertainties.push_back("更新完成与功能故障是两件事，需要分别记录与核验。");
        add_action(&report.actions, "只读查看进程、日志与服务状态",
                   "更新已完成，但程序运行异常。",
                   "更新结果与运行异常记录分开保存。",
                   "只读查看，不改变系统。",
                   "low", false, false,
                   "核对程序日志、依赖库与服务状态，确认是否为配置或环境问题。");
        add_action(&report.actions, "人工评估重启服务或重装",
                   "只读诊断无法修复运行异常。",
                   "运行异常记录与日志证据。",
                   "重启服务或重装会改变系统状态。",
                   "medium", true, true,
                   "修复动作必须另行审批并由用户执行；本应用不提供自动修复或回滚按钮。");
        report.potential_impacts.push_back(
            "重启服务或重装会改变系统状态，需另行审批；更新完成与功能故障需分开记录。");
        break;
    case FailureKind::reboot_required:
        report.uncertainties.push_back("重启或重新登录前，内核、服务或会话是否已使用新版本未知。");
        add_action(&report.actions, "由用户选择合适时机重启或重新登录",
                   "任务已标记需要重启 / 重新登录。",
                   "任务状态与重启要求。",
                   "重启会中断正在运行的任务与未保存状态。",
                   "medium", true, true,
                   "保留当前任务与记录，由用户选择时机重启；本应用不会自动重启设备。");
        add_action(&report.actions, "保留已安装版本记录",
                   "已安装版本记录已保存在任务历史中。",
                   "任务历史与版本证据。",
                   "只读查看，不改变系统。",
                   "low", false, false,
                   "重启前可查看任务历史与版本记录，重启后重新扫描核验。");
        report.potential_impacts.push_back("重启会中断正在运行的任务；本应用不会自动重启。");
        break;
    case FailureKind::write_failed:
        report.uncertainties.push_back("是否已发生部分写入或钩子副作用需重新扫描核验。");
        if (!input.rescan_completed)
            report.uncertainties.push_back("故障后尚未完成只读重扫核验。");
        add_action(&report.actions, "只读重新扫描核验实际安装状态",
                   "写入失败，不能假定未发生部分写入。",
                   "写入失败记录与故障阶段（" + report.failure_stage_label + "）。",
                   "只读查询，不重试写入、不自动回滚。",
                   "low", false, false,
                   "在应用内重新扫描核验实际版本与状态；核实前不重复执行写入。");
        add_action(&report.actions, "查看任务历史与导出脱敏诊断",
                   "任务保留了失败阶段与最近诊断输出。",
                   "任务历史中的诊断记录。",
                   "只读查看与导出脱敏 JSON，不改变系统。",
                   "low", false, false,
                   "核对任务 ID、时间、来源、安装包与日志；导出前检查脱敏内容。");
        add_action(&report.actions, "重新执行写入前重新授权",
                   "写入失败不自动重试（自动重试次数为 0）。",
                   "写入任务策略与失败记录。",
                   "重新执行写入会重新预检并可能改变系统。",
                   "medium", true, true,
                   "由用户重新发起并批准新的更新计划；本应用不会自动重试或回滚写入。");
        report.potential_impacts.push_back(
            "自动重试写入可能造成重复写入；本应用禁止写入自动重试，需重新预检与授权。");
        break;
    case FailureKind::unknown:
        report.uncertainties.push_back("故障类型无法确定；需要更多日志与只读核验证据。");
        add_action(&report.actions, "查看任务历史并导出脱敏诊断",
                   "当前故障记录不完整。",
                   "任务状态与可用日志。",
                   "只读查看与导出脱敏 JSON，不改变系统。",
                   "low", false, false,
                   "收集任务 ID、时间、来源、安装包与日志后再判断故障类型。");
        add_action(&report.actions, "人工核实后再决定后续操作",
                   "故障类型未确定，不能自动重试或回滚。",
                   "未知状态与无自动重放策略。",
                   "任何修复动作都可能改变系统状态。",
                   "medium", true, true,
                   "在只读核验与人工确认前不要重复执行写入或回滚。");
        report.potential_impacts.push_back(
            "在状态核实前自动重试或回滚可能扩大影响范围；本应用只执行只读诊断。");
        break;
    case FailureKind::none:
        break;
    }

    if (report.known_facts.empty())
        report.known_facts.push_back("未提供可核对的故障字段。");
    if (report.uncertainties.empty())
        report.uncertainties.push_back("故障细节尚待进一步只读核验。");
    if (report.actions.empty())
        add_action(&report.actions, "查看任务历史与脱敏诊断",
                   "存在故障记录，但没有可用的进一步自动操作。",
                   "任务状态与日志。",
                   "只读查看，不改变系统。",
                   "low", false, false,
                   "核对任务记录并导出脱敏诊断人工排查。");
    if (report.potential_impacts.empty())
        report.potential_impacts.push_back(
            "在状态核实前自动重试或回滚可能扩大影响范围；本应用只执行只读诊断。");
    report.has_executable_recovery = false;
    return report;
}

bool validate_diagnostic_report(const DiagnosticReport &report, std::string *error)
{
    const auto fail = [error](const std::string &message) {
        if (error)
            *error = message;
        return false;
    };
    if (error)
        error->clear();
    if (!report.read_only)
        return fail("report must be read_only");
    if (report.auto_rollback)
        return fail("report must not claim auto_rollback");
    if (report.known_facts.empty())
        return fail("known_facts is empty");
    if (report.uncertainties.empty())
        return fail("uncertainties is empty");
    if (report.actions.empty())
        return fail("actions is empty");
    if (report.potential_impacts.empty())
        return fail("potential_impacts is empty");
    bool has_executable = false;
    for (const DiagnosticAction &action : report.actions) {
        if (action.title.empty() || action.confirmed_fact.empty()
            || action.diagnostic_basis.empty() || action.impact_scope.empty()
            || action.risk_level.empty() || action.guidance.empty())
            return fail("action is missing a mandatory field");
        if (action.risk_level != "low" && action.risk_level != "medium"
            && action.risk_level != "high")
            return fail("action risk_level must be low, medium or high");
        if (action.executable)
            has_executable = true;
    }
    if (report.has_executable_recovery != has_executable)
        return fail("has_executable_recovery does not match actions");
    return true;
}

} // namespace ecosystem::core::recovery
