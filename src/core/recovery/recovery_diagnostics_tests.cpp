#include "recovery_diagnostics.hpp"

#include <cstdio>
#include <string>

using namespace ecosystem::core::recovery;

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

#define CHECK_EQ(actual, expected)                                             \
    do {                                                                       \
        const auto actualValue = (actual);                                     \
        const auto expectedValue = (expected);                                 \
        if (!(actualValue == expectedValue)) {                                 \
            ++failures;                                                        \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s\n", __FILE__, __LINE__, \
                         #actual, #expected);                                  \
        }                                                                      \
    } while (false)

bool contains(const std::string &text, const char *needle)
{
    return text.find(needle) != std::string::npos;
}

bool has_action_title(const DiagnosticReport &report, const char *title)
{
    for (const DiagnosticAction &action : report.actions) {
        if (action.title == title)
            return true;
    }
    return false;
}

DiagnosticInput base_input()
{
    DiagnosticInput input;
    input.task_id = "task-7";
    input.manager = "pacman";
    input.target = "linux";
    input.title = "Fixture update";
    input.state = "failed";
    input.failure_stage = "execution";
    input.error_detail = "fixture error detail";
    input.created_at_utc = "2026-12-29T10:00:00Z";
    input.updated_at_utc = "2026-12-29T10:05:00Z";
    input.installed_version = "6.6.1";
    input.target_version = "6.6.2";
    input.generated_at_utc = "2026-12-29T10:06:00Z";
    return input;
}

void expect_valid_readonly_report(const DiagnosticReport &report)
{
    std::string error;
    const bool valid = validate_diagnostic_report(report, &error);
    if (!valid)
        std::fprintf(stderr, "validate failed: %s\n", error.c_str());
    CHECK(valid);
    CHECK(report.read_only);
    CHECK(!report.auto_rollback);
    CHECK(!report.has_executable_recovery);
    CHECK(!report.known_facts.empty());
    CHECK(!report.uncertainties.empty());
    CHECK(!report.actions.empty());
    CHECK(!report.potential_impacts.empty());
    for (const DiagnosticAction &action : report.actions) {
        CHECK(!action.title.empty());
        CHECK(!action.confirmed_fact.empty());
        CHECK(!action.diagnostic_basis.empty());
        CHECK(!action.impact_scope.empty());
        CHECK(!action.risk_level.empty());
        CHECK(!action.guidance.empty());
        CHECK(!action.executable);
        CHECK(action.risk_level == "low" || action.risk_level == "medium"
              || action.risk_level == "high");
    }
}

void testKindNamesAndLabels()
{
    const FailureKind kinds[] = {
        FailureKind::none, FailureKind::read_only_check_failed,
        FailureKind::download_failed, FailureKind::lock_conflict,
        FailureKind::signature_verification_failed,
        FailureKind::interrupted_state_unknown, FailureKind::verification_mismatch,
        FailureKind::post_update_runtime_issue, FailureKind::reboot_required,
        FailureKind::write_failed, FailureKind::unknown};
    for (FailureKind kind : kinds) {
        CHECK(std::string(failure_kind_name(kind)).size() > 0);
        CHECK(std::string(failure_kind_label(kind)).size() > 0);
    }
    CHECK_EQ(std::string(failure_kind_name(FailureKind::interrupted_state_unknown)),
             std::string("interrupted_state_unknown"));
    CHECK_EQ(std::string(failure_kind_name(FailureKind::write_failed)),
             std::string("write_failed"));
}

void testClassificationPriority()
{
    DiagnosticInput input = base_input();
    input.signature_or_checksum_failed = true;
    input.lock_conflict = true;
    input.state = "state_unknown";
    CHECK(classify_failure(input) == FailureKind::signature_verification_failed);

    input.signature_or_checksum_failed = false;
    CHECK(classify_failure(input) == FailureKind::lock_conflict);

    input.lock_conflict = false;
    CHECK(classify_failure(input) == FailureKind::interrupted_state_unknown);

    input.state = "failed";
    input.failure_stage = "execution";
    input.runtime_issue_after_update = true;
    CHECK(classify_failure(input) == FailureKind::post_update_runtime_issue);

    input.runtime_issue_after_update = false;
    input.path_mismatch = true;
    CHECK(classify_failure(input) == FailureKind::verification_mismatch);

    input.path_mismatch = false;
    input.requires_reboot = true;
    CHECK(classify_failure(input) == FailureKind::reboot_required);

    input.requires_reboot = false;
    input.write_attempted = false;
    input.download_incomplete = true;
    CHECK(classify_failure(input) == FailureKind::download_failed);

    input.download_incomplete = false;
    input.write_attempted = true;
    CHECK(classify_failure(input) == FailureKind::write_failed);

    input.write_attempted = false;
    input.state = "error";
    input.failure_stage = "read_only_check";
    CHECK(classify_failure(input) == FailureKind::read_only_check_failed);

    input.state = "state_unknown";
    input.failure_stage = "execution_state_unknown";
    input.write_attempted = true;
    CHECK(classify_failure(input) == FailureKind::interrupted_state_unknown);

    input = base_input();
    input.state = "partially_verified";
    input.failure_stage = "post_update_verification";
    input.write_attempted = true;
    CHECK(classify_failure(input) == FailureKind::verification_mismatch);

    input = base_input();
    input.write_attempted = false;
    input.failure_stage = "read_only_check";
    input.state = "waiting_retry";
    CHECK(classify_failure(input) == FailureKind::read_only_check_failed);

    input = base_input();
    input.state = "succeeded";
    input.failure_stage.clear();
    CHECK(classify_failure(input) == FailureKind::none);

    input = base_input();
    input.state = "mystery";
    input.failure_stage.clear();
    CHECK(classify_failure(input) == FailureKind::unknown);
}

void testNoFaultReport()
{
    DiagnosticInput input;
    input.generated_at_utc = "2026-12-29T10:06:00Z";
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::none);
    CHECK_EQ(report.kind_label, std::string(failure_kind_label(FailureKind::none)));
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "查看任务历史与脱敏诊断"));
    CHECK(contains(report.known_facts.front(), "没有待核实"));
}

void testReadOnlyCheckReport()
{
    DiagnosticInput input = base_input();
    input.manager = "flatpak";
    input.target = "org.example.App";
    input.state = "error";
    input.failure_stage = "read_only_check";
    input.write_attempted = false;
    input.error_detail = "network timeout";
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::read_only_check_failed);
    expect_valid_readonly_report(report);
    CHECK_EQ(report.task_id, std::string("task-7"));
    CHECK_EQ(report.manager, std::string("flatpak"));
    CHECK_EQ(report.target, std::string("org.example.App"));
    CHECK(contains(report.known_facts[0], "任务 ID：task-7"));
    CHECK(contains(report.known_facts[1], "来源 / 管理器：flatpak"));
    bool errorFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "错误 / 细节：network timeout"))
            errorFact = true;
    }
    CHECK(errorFact);
    CHECK(contains(report.uncertainties[0], "不标记为最新"));
    CHECK(has_action_title(report, "按退避策略重新检查来源"));
    CHECK(contains(report.potential_impacts[0], "不影响已安装软件"));
    CHECK(report.failure_stage_label == "只读检查阶段");
}

void testDownloadReport()
{
    DiagnosticInput input = base_input();
    input.manager = "flatpak";
    input.state = "failed";
    input.failure_stage = "download";
    input.write_attempted = false;
    input.download_incomplete = true;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::download_failed);
    expect_valid_readonly_report(report);
    bool noWriteFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "写入尝试：否"))
            noWriteFact = true;
    }
    CHECK(noWriteFact);
    CHECK(has_action_title(report, "重新验证来源后重新下载"));
    CHECK(contains(report.potential_impacts[0], "不会修改已安装版本"));
}

void testLockConflictReport()
{
    DiagnosticInput input = base_input();
    input.state = "blocked";
    input.failure_stage = "lock";
    input.lock_conflict = true;
    input.lock_holder = "pid 4242 pacman";
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::lock_conflict);
    expect_valid_readonly_report(report);
    bool holderFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "pid 4242 pacman"))
            holderFact = true;
    }
    CHECK(holderFact);
    CHECK(has_action_title(report, "等待外部事务结束并重新预检"));
    CHECK(contains(report.potential_impacts[0], "不清锁"));
    CHECK(contains(report.potential_impacts[0], "不杀进程"));
}

void testSignatureReport()
{
    DiagnosticInput input = base_input();
    input.state = "blocked";
    input.failure_stage = "signature_verification";
    input.signature_or_checksum_failed = true;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::signature_verification_failed);
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "人工核查官方信任链或镜像源后重新审核"));
    CHECK(contains(report.potential_impacts[0], "跳过验签"));
    CHECK(report.actions[0].requires_admin);
    CHECK(!report.actions[0].changes_system);
    CHECK(!report.actions[0].executable);
}

void testInterruptedStateUnknownReport()
{
    DiagnosticInput input = base_input();
    input.state = "state_unknown";
    input.failure_stage = "execution_state_unknown";
    input.write_attempted = true;
    input.rescan_completed = false;
    input.extra_facts.push_back("组件变化：fixture change");
    input.recovery_level = "B";
    input.recovery_detail = "fixture root snapshot observed; restore not tested";
    input.recovery_points = {"fixture-root-42"};
    input.snapshot_observed = true;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::interrupted_state_unknown);
    expect_valid_readonly_report(report);
    CHECK(contains(report.state_label, "状态待核实"));
    bool rescanUncertainty = false;
    bool snapshotUncertainty = false;
    for (const std::string &line : report.uncertainties) {
        if (contains(line, "尚未完成只读重扫核验"))
            rescanUncertainty = true;
        if (contains(line, "恢复路径与覆盖范围尚未验证"))
            snapshotUncertainty = true;
    }
    CHECK(rescanUncertainty);
    CHECK(snapshotUncertainty);
    CHECK(has_action_title(report, "只读重新扫描核验包数据库与实例"));
    CHECK(has_action_title(report, "查看任务历史与导出脱敏诊断"));
    CHECK(has_action_title(report, "人工确认后再重新授权更新"));
    bool reauthorizeLabeled = false;
    for (const DiagnosticAction &action : report.actions) {
        if (action.title == "人工确认后再重新授权更新") {
            reauthorizeLabeled = action.changes_system && action.requires_admin
                && !action.executable;
        }
    }
    CHECK(reauthorizeLabeled);
    CHECK(contains(report.potential_impacts[0], "不会自动重放或自动回滚"));
    bool recoveryPointFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "fixture-root-42"))
            recoveryPointFact = true;
    }
    CHECK(recoveryPointFact);
    bool extraFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "组件变化：fixture change"))
            extraFact = true;
    }
    CHECK(extraFact);
}

void testVerificationMismatchReport()
{
    DiagnosticInput input = base_input();
    input.state = "verification_failed";
    input.failure_stage = "post_update_verification";
    input.write_attempted = true;
    input.exit_code_zero = true;
    input.path_mismatch = true;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::verification_mismatch);
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "只读诊断 PATH、别名与并存实例"));
    bool exitZeroFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "不等于安装已验证成功"))
            exitZeroFact = true;
    }
    CHECK(exitZeroFact);
    CHECK(contains(report.potential_impacts[0], "覆盖其他管理器"));
}

void testRuntimeIssueReport()
{
    DiagnosticInput input = base_input();
    input.state = "failed";
    input.failure_stage = "runtime_after_update";
    input.runtime_issue_after_update = true;
    input.write_attempted = true;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::post_update_runtime_issue);
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "只读查看进程、日志与服务状态"));
    CHECK(contains(report.potential_impacts[0], "另行审批"));
}

void testRebootReport()
{
    DiagnosticInput input = base_input();
    input.state = "succeeded";
    input.failure_stage.clear();
    input.requires_reboot = true;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::reboot_required);
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "由用户选择合适时机重启或重新登录"));
    CHECK(contains(report.potential_impacts[0], "不会自动重启"));
}

void testWriteFailedReport()
{
    DiagnosticInput input = base_input();
    input.state = "execution_failed";
    input.failure_stage = "execution";
    input.write_attempted = true;
    input.rescan_completed = false;
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::write_failed);
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "只读重新扫描核验实际安装状态"));
    CHECK(has_action_title(report, "重新执行写入前重新授权"));
    bool retryFact = false;
    for (const std::string &fact : report.known_facts) {
        if (contains(fact, "不自动重试写入"))
            retryFact = true;
    }
    CHECK(retryFact);
    CHECK(contains(report.potential_impacts[0], "禁止写入自动重试"));
}

void testUnknownReport()
{
    DiagnosticInput input = base_input();
    input.state = "mystery";
    input.failure_stage.clear();
    const DiagnosticReport report = build_diagnostic_report(input);
    CHECK(report.kind == FailureKind::unknown);
    expect_valid_readonly_report(report);
    CHECK(has_action_title(report, "查看任务历史并导出脱敏诊断"));
    CHECK(contains(report.potential_impacts[0], "只执行只读诊断"));
}

void testRedactionAndSanitization()
{
    CHECK_EQ(redact_sensitive_text("GET https://example.com/path?token=secret&user=a HTTP/1.1"),
             std::string("GET https://example.com/path?<redacted> HTTP/1.1"));
    CHECK_EQ(redact_sensitive_text("https://user:pass@example.com/repo/file"),
             std::string("https://example.com/repo/file"));
    CHECK_EQ(redact_sensitive_text("Authorization: Bearer abcdef"),
             std::string("Authorization: <redacted>"));
    CHECK_EQ(redact_sensitive_text("Cookie: session=123"),
             std::string("Cookie: <redacted>"));
    CHECK_EQ(redact_sensitive_text("plain text without secrets"),
             std::string("plain text without secrets"));

    const std::string cleaned = sanitize_diagnostic_line(
        std::string("  error\tline\r\n") + std::string(1, '\x01') + "token=ok");
    CHECK(!contains(cleaned, "\t"));
    CHECK(!contains(cleaned, "\n"));
    CHECK(!contains(cleaned, "\r"));
    CHECK(!contains(cleaned, std::string(1, '\x01').c_str()));
    CHECK(contains(cleaned, "token=ok"));

    DiagnosticInput input = base_input();
    input.state = "state_unknown";
    input.write_attempted = true;
    input.error_detail = "Authorization: Bearer topsecret https://api.example.com/x?token=abc";
    for (int index = 0; index < 25; ++index)
        input.log_lines.push_back("line-" + std::to_string(index)
            + " https://example.com/a?key=secret");
    const DiagnosticReport report = build_diagnostic_report(input);
    expect_valid_readonly_report(report);
    CHECK_EQ(report.log_lines.size(), std::size_t(20));
    CHECK_EQ(report.log_lines.front(), std::string("line-5 https://example.com/a?<redacted>"));
    CHECK_EQ(report.log_lines.back(), std::string("line-24 https://example.com/a?<redacted>"));
    CHECK(!contains(report.error_detail, "topsecret"));
    CHECK(!contains(report.error_detail, "token=abc"));
    CHECK(contains(report.error_detail, "<redacted>"));
}

void testValidationRejectsIncompleteReports()
{
    DiagnosticReport report = build_diagnostic_report(base_input());
    std::string error;
    CHECK(validate_diagnostic_report(report, &error));
    CHECK(error.empty());

    DiagnosticReport missing = report;
    missing.known_facts.clear();
    CHECK(!validate_diagnostic_report(missing, &error));
    CHECK(contains(error, "known_facts"));

    missing = report;
    missing.actions[0].diagnostic_basis.clear();
    CHECK(!validate_diagnostic_report(missing, &error));
    CHECK(contains(error, "mandatory field"));

    missing = report;
    missing.actions[0].risk_level = "unknown";
    CHECK(!validate_diagnostic_report(missing, &error));
    CHECK(contains(error, "risk_level"));

    missing = report;
    missing.read_only = false;
    CHECK(!validate_diagnostic_report(missing, &error));

    missing = report;
    missing.auto_rollback = true;
    CHECK(!validate_diagnostic_report(missing, &error));

    missing = report;
    missing.actions[0].executable = true;
    CHECK(!validate_diagnostic_report(missing, &error));
}

} // namespace

int main()
{
    testKindNamesAndLabels();
    testClassificationPriority();
    testNoFaultReport();
    testReadOnlyCheckReport();
    testDownloadReport();
    testLockConflictReport();
    testSignatureReport();
    testInterruptedStateUnknownReport();
    testVerificationMismatchReport();
    testRuntimeIssueReport();
    testRebootReport();
    testWriteFailedReport();
    testUnknownReport();
    testRedactionAndSanitization();
    testValidationRejectsIncompleteReports();
    if (failures == 0)
        std::printf("recovery_diagnostics_tests: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
