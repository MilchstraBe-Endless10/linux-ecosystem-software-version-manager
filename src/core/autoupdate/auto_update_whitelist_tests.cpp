#include "auto_update_whitelist.hpp"

#include <cstdio>
#include <string>

using namespace ecosystem::core::autoupdate;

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

CandidateFacts base_candidate()
{
    CandidateFacts candidate;
    candidate.instance_id = "npm:fixture-cli";
    candidate.manager = "npm";
    candidate.package_id = "fixture-cli";
    candidate.display_name = "fixture-cli";
    candidate.scope = "user";
    candidate.source_id = "npm-global";
    candidate.source_identity_id = "query:registry-fingerprint-1";
    candidate.installed_version = "1.2.0";
    candidate.candidate_version = "1.2.3";
    candidate.source_verified = true;
    return candidate;
}

WhitelistSettings enabled_with_entry(const CandidateFacts &candidate,
                                     VersionPolicy policy = VersionPolicy::minor)
{
    WhitelistSettings settings;
    settings.enabled = true;
    std::string error;
    CHECK(upsert_entry(&settings, candidate, policy,
                       "2026-12-29T12:00:00.000Z", nullptr, &error));
    CHECK(error.empty());
    return settings;
}

void testNamesAndDefaults()
{
    CHECK_EQ(std::string(version_policy_name(VersionPolicy::patch)), std::string("patch"));
    CHECK_EQ(std::string(version_policy_name(VersionPolicy::minor)), std::string("minor"));
    CHECK_EQ(std::string(version_policy_label(VersionPolicy::patch)), std::string("仅补丁更新"));
    CHECK_EQ(std::string(version_policy_label(VersionPolicy::minor)),
             std::string("次版本与补丁更新"));
    VersionPolicy policy = VersionPolicy::patch;
    CHECK(parse_version_policy("minor", &policy));
    CHECK(policy == VersionPolicy::minor);
    CHECK(parse_version_policy("patch", &policy));
    CHECK(policy == VersionPolicy::patch);
    CHECK(!parse_version_policy("major", &policy));
    CHECK(!parse_version_policy("minor", nullptr));
    CHECK_EQ(std::string(decision_name(WhitelistDecision::eligible)), std::string("eligible"));
    CHECK(contains(decision_label(WhitelistDecision::blocked_high_risk), "高风险"));
    CHECK(contains(decision_label(WhitelistDecision::waiting_manual_authorization),
                   "等待人工授权"));
    CHECK(contains(decision_label(WhitelistDecision::manager_conflict), "冲突"));

    WhitelistSettings settings;
    CHECK(!settings.enabled);
    CHECK(settings.entries.empty());
    std::string error;
    CHECK(validate_settings(settings, &error));
    CHECK(error.empty());
    const Evaluation disabled = evaluate_candidate(settings, base_candidate());
    CHECK(disabled.decision == WhitelistDecision::disabled);
    CHECK(contains(disabled.reason, "默认关闭"));
}

void testJsonRoundTripAndFailClosed()
{
    WhitelistSettings settings = enabled_with_entry(base_candidate(), VersionPolicy::patch);
    std::string error;
    CHECK(record_entry_result(&settings, make_entry_id("npm", "user", "npm:fixture-cli",
                                                      "fixture-cli"),
                              "succeeded", "已更新并核验", "2026-12-29T12:05:00.000Z",
                              &error));
    const std::string json = settings_to_json(settings);
    WhitelistSettings parsed;
    CHECK(settings_from_json(json, &parsed, &error));
    CHECK(parsed.enabled);
    CHECK_EQ(parsed.entries.size(), static_cast<std::size_t>(1));
    CHECK_EQ(parsed.entries[0].entry_id, settings.entries[0].entry_id);
    CHECK_EQ(parsed.entries[0].instance_id, std::string("npm:fixture-cli"));
    CHECK_EQ(parsed.entries[0].manager, std::string("npm"));
    CHECK_EQ(parsed.entries[0].scope, std::string("user"));
    CHECK_EQ(parsed.entries[0].package_id, std::string("fixture-cli"));
    CHECK(parsed.entries[0].version_policy == VersionPolicy::patch);
    CHECK(!parsed.entries[0].paused);
    CHECK_EQ(parsed.entries[0].last_result, std::string("succeeded"));
    CHECK_EQ(parsed.entries[0].last_detail, std::string("已更新并核验"));

    const auto expect_rejected = [&](const std::string &badJson) {
        WhitelistSettings output;
        output.enabled = true;
        output.entries = settings.entries;
        std::string parseError;
        CHECK(!settings_from_json(badJson, &output, &parseError));
        CHECK(!output.enabled);
        CHECK(output.entries.empty());
        CHECK(!parseError.empty());
    };
    expect_rejected("");
    expect_rejected("[]");
    expect_rejected("{");
    expect_rejected(R"({"schemaVersion":2,"enabled":true,"entries":[]})");
    expect_rejected(R"({"schemaVersion":1,"enabled":"yes","entries":[]})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"entries":{}})");
    expect_rejected(R"({"schemaVersion":1,"enabled":true,"entries":[{"entryId":"bad"}]})");
    expect_rejected(std::string(300 * 1024, ' '));
    // Unsupported system manager entries must fail closed even if JSON is shaped correctly.
    WhitelistSettings systemEntry;
    systemEntry.enabled = true;
    WhitelistEntry entry;
    entry.instance_id = "pacman:linux";
    entry.manager = "pacman";
    entry.scope = "system";
    entry.package_id = "linux";
    entry.display_name = "linux";
    entry.source_id = "pacman";
    entry.source_identity_id = "adapter:pacman";
    entry.entry_id = make_entry_id(entry.manager, entry.scope,
                                   entry.instance_id, entry.package_id);
    systemEntry.entries.push_back(entry);
    CHECK(!validate_settings(systemEntry, &error));
    CHECK(contains(error, "管理器"));
}

void testEligibilityBoundaries()
{
    CandidateFacts candidate = base_candidate();
    WhitelistSettings settings = enabled_with_entry(candidate);

    Evaluation eval = evaluate_candidate(settings, candidate);
    CHECK(eval.decision == WhitelistDecision::eligible);
    CHECK(eval.entry_id == make_entry_id("npm", "user", "npm:fixture-cli", "fixture-cli"));
    CHECK(contains(eval.reason, "符合 B3"));

    // Exact instance + manager + scope + package match; display names never match.
    CandidateFacts other = candidate;
    other.instance_id = "npm:other";
    CHECK(evaluate_candidate(settings, other).decision == WhitelistDecision::rule_not_matched);
    other = candidate;
    other.manager = "pnpm";
    CHECK(evaluate_candidate(settings, other).decision == WhitelistDecision::rule_not_matched);
    other = candidate;
    other.scope = "system";
    CHECK(evaluate_candidate(settings, other).decision == WhitelistDecision::rule_not_matched);
    other = candidate;
    other.package_id = "other-cli";
    CHECK(evaluate_candidate(settings, other).decision == WhitelistDecision::rule_not_matched);

    // Paused entry.
    WhitelistSettings paused = settings;
    CHECK(set_entry_paused(&paused, settings.entries[0].entry_id, true));
    CHECK(evaluate_candidate(paused, candidate).decision == WhitelistDecision::paused);

    // High-risk facts block even with a matching entry.
    const auto expect_blocked = [&](auto mutate, const char *reasonNeedle) {
        CandidateFacts blockedCandidate = candidate;
        mutate(blockedCandidate);
        const Evaluation blocked = evaluate_candidate(settings, blockedCandidate);
        CHECK(blocked.decision == WhitelistDecision::blocked_high_risk);
        CHECK(contains(blocked.reason, reasonNeedle));
    };
    expect_blocked([](CandidateFacts &c) { c.scope = "user"; c.system_package = true; }, "系统级");
    expect_blocked([](CandidateFacts &c) { c.requires_admin = true; }, "管理员");
    expect_blocked([](CandidateFacts &c) { c.full_system_upgrade = true; }, "完整系统升级");
    expect_blocked([](CandidateFacts &c) { c.requires_manual_review = true; }, "人工审核");
    expect_blocked([](CandidateFacts &c) { c.runtime_tool = true; }, "运行时");
    expect_blocked([](CandidateFacts &c) { c.pinned = true; }, "固定版本");
    expect_blocked([](CandidateFacts &c) { c.project_scoped = true; }, "固定版本");
    expect_blocked([](CandidateFacts &c) { c.identity_unknown = true; }, "身份");
    expect_blocked([](CandidateFacts &c) { c.download_asset_unknown = true; }, "下载资产");
    expect_blocked([](CandidateFacts &c) { c.dependency_lock_change = true; }, "锁文件");
    CandidateFacts pacmanCandidate = candidate;
    pacmanCandidate.manager = "pacman";
    CHECK(evaluate_candidate(settings, pacmanCandidate).decision
          == WhitelistDecision::rule_not_matched);
    // Matching entry with a manager changed out of allowed scope is rejected by validation;
    // constructing it directly still fails closed as blocked.
    WhitelistSettings unsupported = settings;
    unsupported.entries[0].manager = "flatpak";
    unsupported.entries[0].entry_id = make_entry_id("flatpak", "user",
                                                    candidate.instance_id,
                                                    candidate.package_id);
    CandidateFacts flatpak = candidate;
    flatpak.manager = "flatpak";
    CHECK(evaluate_candidate(unsupported, flatpak).decision
          == WhitelistDecision::blocked_high_risk);

    // Source identity change suspends B3 instead of inheriting permission.
    CandidateFacts changed = candidate;
    changed.source_identity_id = "query:registry-fingerprint-2";
    changed.source_changed = true;
    Evaluation sourceEval = evaluate_candidate(settings, changed);
    CHECK(sourceEval.decision == WhitelistDecision::waiting_manual_authorization);
    CHECK(contains(sourceEval.reason, "来源身份已变化"));
    changed.source_changed = false;
    CHECK(evaluate_candidate(settings, changed).decision
          == WhitelistDecision::waiting_manual_authorization);
    CandidateFacts unverified = candidate;
    unverified.source_verified = false;
    CHECK(evaluate_candidate(settings, unverified).decision
          == WhitelistDecision::waiting_manual_authorization);
    CandidateFacts unreachable = candidate;
    unreachable.source_unreachable = true;
    CHECK(evaluate_candidate(settings, unreachable).decision
          == WhitelistDecision::source_unreachable);
    CandidateFacts conflict = candidate;
    conflict.manager_conflict = true;
    CHECK(evaluate_candidate(settings, conflict).decision
          == WhitelistDecision::manager_conflict);

    // Version policy: patch blocks minor; minor allows minor; major and prerelease blocked.
    WhitelistSettings patch = enabled_with_entry(candidate, VersionPolicy::patch);
    CandidateFacts minor = candidate;
    minor.candidate_version = "1.3.0";
    Evaluation minorEval = evaluate_candidate(patch, minor);
    CHECK(minorEval.decision == WhitelistDecision::blocked_high_risk);
    CHECK(contains(minorEval.reason, "补丁"));
    minor = candidate;
    minor.candidate_version = "1.2.4";
    CHECK(evaluate_candidate(patch, minor).decision == WhitelistDecision::eligible);
    CandidateFacts major = candidate;
    major.candidate_version = "2.0.0";
    Evaluation majorEval = evaluate_candidate(settings, major);
    CHECK(majorEval.decision == WhitelistDecision::blocked_high_risk);
    CHECK(contains(majorEval.reason, "主版本"));
    CandidateFacts prerelease = candidate;
    prerelease.candidate_version = "1.2.4-beta.1";
    CHECK(evaluate_candidate(settings, prerelease).decision
          == WhitelistDecision::blocked_high_risk);
    CandidateFacts invalid = candidate;
    invalid.candidate_version = "nightly";
    CHECK(evaluate_candidate(settings, invalid).decision
          == WhitelistDecision::blocked_high_risk);
}

void testUpsertPausePolicyRemoveAndResult()
{
    WhitelistSettings settings;
    settings.enabled = true;
    CandidateFacts candidate = base_candidate();
    std::string error;
    WhitelistEntry entry;
    CHECK(upsert_entry(&settings, candidate, VersionPolicy::minor,
                       "2026-12-29T12:00:00.000Z", &entry, &error));
    CHECK_EQ(settings.entries.size(), static_cast<std::size_t>(1));
    CHECK_EQ(entry.entry_id, make_entry_id("npm", "user", "npm:fixture-cli", "fixture-cli"));
    CHECK_EQ(entry.added_at_utc, std::string("2026-12-29T12:00:00.000Z"));
    CHECK(entry.version_policy == VersionPolicy::minor);

    // Upsert replaces the same exact entry (explicit re-confirmation) without duplicating.
    candidate.source_identity_id = "query:registry-fingerprint-2";
    CHECK(upsert_entry(&settings, candidate, VersionPolicy::patch,
                       "2026-12-29T12:10:00.000Z", &entry, &error));
    CHECK_EQ(settings.entries.size(), static_cast<std::size_t>(1));
    CHECK(entry.version_policy == VersionPolicy::patch);
    CHECK_EQ(entry.source_identity_id, std::string("query:registry-fingerprint-2"));

    CHECK(set_entry_version_policy(&settings, entry.entry_id, VersionPolicy::minor, &error));
    CHECK(settings.entries[0].version_policy == VersionPolicy::minor);
    CHECK(!set_entry_version_policy(&settings, "missing", VersionPolicy::minor, &error));
    CHECK(set_entry_paused(&settings, entry.entry_id, true, &error));
    CHECK(settings.entries[0].paused);
    CHECK(!set_entry_paused(&settings, "missing", false, &error));
    CHECK(record_entry_result(&settings, entry.entry_id, "failed", "命令失败",
                              "2026-12-29T12:20:00.000Z", &error));
    CHECK_EQ(settings.entries[0].last_result, std::string("failed"));
    CHECK_EQ(settings.entries[0].last_detail, std::string("命令失败"));
    CHECK_EQ(settings.entries[0].last_attempt_at_utc, std::string("2026-12-29T12:20:00.000Z"));
    CHECK(!record_entry_result(&settings, entry.entry_id, "bogus", "x",
                               "2026-12-29T12:20:00.000Z", &error));
    CHECK(!record_entry_result(&settings, entry.entry_id, "failed", "x",
                               "bad-time", &error));
    CHECK(remove_entry(&settings, entry.entry_id, &error));
    CHECK(settings.entries.empty());
    CHECK(!remove_entry(&settings, entry.entry_id, &error));

    // Cannot add system, pinned, unverified, major, runtime or unknown identities.
    const auto expect_rejected = [&](auto mutate, const char *needle) {
        CandidateFacts bad = base_candidate();
        mutate(bad);
        WhitelistSettings rejected;
        std::string addError;
        CHECK(!can_add_whitelist_entry(bad, &addError));
        CHECK(contains(addError, needle));
        CHECK(!upsert_entry(&rejected, bad, VersionPolicy::minor,
                            "2026-12-29T12:00:00.000Z", nullptr, &addError));
        CHECK(rejected.entries.empty());
    };
    expect_rejected([](CandidateFacts &c) { c.scope = "system"; }, "用户级");
    expect_rejected([](CandidateFacts &c) { c.system_package = true; }, "系统级");
    expect_rejected([](CandidateFacts &c) { c.manager = "pacman"; }, "管理器");
    expect_rejected([](CandidateFacts &c) { c.manager = "flatpak"; }, "管理器");
    expect_rejected([](CandidateFacts &c) { c.requires_admin = true; }, "管理员");
    expect_rejected([](CandidateFacts &c) { c.full_system_upgrade = true; }, "完整系统升级");
    expect_rejected([](CandidateFacts &c) { c.requires_manual_review = true; }, "人工审核");
    expect_rejected([](CandidateFacts &c) { c.runtime_tool = true; }, "运行时");
    expect_rejected([](CandidateFacts &c) { c.pinned = true; }, "固定版本");
    expect_rejected([](CandidateFacts &c) { c.project_scoped = true; }, "项目级");
    expect_rejected([](CandidateFacts &c) { c.identity_unknown = true; }, "身份");
    expect_rejected([](CandidateFacts &c) { c.download_asset_unknown = true; }, "下载资产");
    expect_rejected([](CandidateFacts &c) { c.dependency_lock_change = true; }, "锁文件");
    expect_rejected([](CandidateFacts &c) { c.source_changed = true; }, "来源");
    expect_rejected([](CandidateFacts &c) { c.source_verified = false; }, "来源证据");
    expect_rejected([](CandidateFacts &c) { c.candidate_version = "2.0.0"; }, "主版本");
    expect_rejected([](CandidateFacts &c) { c.candidate_version = "1.2.4-beta"; }, "预发布");
    expect_rejected([](CandidateFacts &c) { c.candidate_version = "1.2.0"; }, "不高于");
    expect_rejected([](CandidateFacts &c) { c.candidate_version = "nightly"; }, "无法比较");
}

} // namespace

int main()
{
    testNamesAndDefaults();
    testJsonRoundTripAndFailClosed();
    testEligibilityBoundaries();
    testUpsertPausePolicyRemoveAndResult();
    if (failures == 0)
        std::printf("auto_update_whitelist_tests: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
