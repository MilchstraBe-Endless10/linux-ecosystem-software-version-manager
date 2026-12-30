#include "flatpak_update_execution.hpp"

#include <QStringList>

#include <iostream>
#include <string>
#include <vector>

using namespace ecosystem::inventory::flatpak_cli;

namespace {

int failures = 0;

void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

const std::string kCurrent(64, 'a');
const std::string kTarget(64, 'b');
const std::string kOther(64, 'c');

FlatpakUserUpdateRequest validRequest()
{
    FlatpakUserUpdateRequest request;
    request.app_id = "org.example.Editor";
    request.architecture = "x86_64";
    request.branch = "stable";
    request.remote = "flathub";
    request.scope = "user";
    request.install_root = "/home/user/.local/share/flatpak";
    request.current_commit = kCurrent;
    request.target_commit = kTarget;
    return request;
}

ProcessResult successfulResult(const QString &stdOut)
{
    ProcessResult result;
    result.started = true;
    result.exit_code = 0;
    result.std_out = stdOut;
    return result;
}

} // namespace

int main()
{
    {
        const FlatpakUserUpdateRequest request = validRequest();
        const FlatpakUserUpdateValidation validation =
            validate_flatpak_user_update_request(request);
        check(validation.valid, "valid user-scope request passes validation");
        check(validation.error.empty(), "valid request has no validation error");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.scope = "system";
        const auto validation = validate_flatpak_user_update_request(request);
        check(!validation.valid, "system scope is rejected");
        check(validation.error.find("用户范围") != std::string::npos,
              "system scope rejection explains user-only boundary");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.scope.clear();
        check(!validate_flatpak_user_update_request(request).valid,
              "missing scope is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.app_id = "-org.example.Editor";
        check(!validate_flatpak_user_update_request(request).valid,
              "dash-prefixed app id is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.app_id = "org.example.Editor//stable";
        check(!validate_flatpak_user_update_request(request).valid,
              "app id containing ref separators is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.app_id.clear();
        check(!validate_flatpak_user_update_request(request).valid,
              "empty app id is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.architecture = "x86_64;rm";
        check(!validate_flatpak_user_update_request(request).valid,
              "architecture with shell metacharacters is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.branch = "-stable";
        check(!validate_flatpak_user_update_request(request).valid,
              "dash-prefixed branch is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.remote = "local";
        check(!validate_flatpak_user_update_request(request).valid,
              "local remote is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.remote.clear();
        check(!validate_flatpak_user_update_request(request).valid,
              "empty remote is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.current_commit = "aaaaaaaaaaaa";
        check(!validate_flatpak_user_update_request(request).valid,
              "short current commit is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.target_commit = "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB";
        check(!validate_flatpak_user_update_request(request).valid,
              "uppercase target commit is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.target_commit = std::string(63, 'b');
        check(!validate_flatpak_user_update_request(request).valid,
              "truncated target commit is rejected");
    }
    {
        FlatpakUserUpdateRequest request = validRequest();
        request.target_commit = request.current_commit;
        check(!validate_flatpak_user_update_request(request).valid,
              "identical current and target commits are rejected");
    }
    {
        const FlatpakUserUpdateRequest request = validRequest();
        const QStringList updateArgs = flatpak_user_update_arguments(request);
        const QStringList expected{
            QStringLiteral("update"),
            QStringLiteral("--user"),
            QStringLiteral("--noninteractive"),
            QStringLiteral("--app"),
            QStringLiteral("--arch=x86_64"),
            QStringLiteral("--commit=") + QString::fromStdString(kTarget),
            QStringLiteral("org.example.Editor//stable")};
        check(updateArgs == expected, "update arguments lock user scope, app, arch, commit, and ref");
        const QStringList verifyArgs = flatpak_user_update_verify_arguments(request);
        const QStringList expectedVerify{
            QStringLiteral("info"),
            QStringLiteral("--show-commit"),
            QStringLiteral("--arch=x86_64"),
            QStringLiteral("--user"),
            QStringLiteral("org.example.Editor"),
            QStringLiteral("stable")};
        check(verifyArgs == expectedVerify, "verify arguments read back the installed commit");
    }
    {
        ProcessResult update;
        update.executable_missing = true;
        const auto outcome = evaluate_flatpak_user_update(
            validRequest(), update, ProcessResult{});
        check(outcome.state == FlatpakUserUpdateState::Failed,
              "missing executable is a failure");
        check(!outcome.update_started && !outcome.verified,
              "missing executable did not start or verify");
        check(outcome.detail.find("未找到") != std::string::npos,
              "missing executable detail names the cause");
    }
    {
        ProcessResult update;
        update.started = true;
        update.timed_out = true;
        const auto outcome = evaluate_flatpak_user_update(
            validRequest(), update, ProcessResult{});
        check(outcome.state == FlatpakUserUpdateState::TimedOut,
              "timed out update is reported as timed out");
        check(outcome.update_started && !outcome.update_exit_ok && !outcome.verified,
              "timed out update is not verified");
    }
    {
        ProcessResult update;
        update.started = true;
        update.exit_code = 1;
        update.std_err = QStringLiteral("error: failed to pull");
        const auto outcome = evaluate_flatpak_user_update(
            validRequest(), update, ProcessResult{});
        check(outcome.state == FlatpakUserUpdateState::Failed,
              "non-zero exit is a failure");
        check(outcome.detail.find("退出码 1") != std::string::npos,
              "failure detail retains the exit code");
        check(outcome.output_tail.contains(QStringLiteral("failed to pull")),
              "failure output tail retains stderr");
    }
    {
        ProcessResult update = successfulResult(QStringLiteral("Updated"));
        const auto outcome = evaluate_flatpak_user_update(
            validRequest(), update, ProcessResult{});
        check(outcome.state == FlatpakUserUpdateState::VerificationFailed,
              "update exit 0 without verify start is verification_failed");
        check(outcome.update_exit_ok && !outcome.verified,
              "update exit 0 alone never marks verified");
    }
    {
        ProcessResult update = successfulResult(QString());
        ProcessResult verify;
        verify.started = true;
        verify.timed_out = true;
        const auto outcome = evaluate_flatpak_user_update(validRequest(), update, verify);
        check(outcome.state == FlatpakUserUpdateState::VerificationFailed,
              "verify timeout is verification_failed");
    }
    {
        ProcessResult update = successfulResult(QString());
        ProcessResult verify;
        verify.started = true;
        verify.exit_code = 1;
        const auto outcome = evaluate_flatpak_user_update(validRequest(), update, verify);
        check(outcome.state == FlatpakUserUpdateState::VerificationFailed,
              "verify non-zero exit is verification_failed");
        check(outcome.detail.find("退出码 1") != std::string::npos,
              "verify failure detail retains the exit code");
    }
    {
        ProcessResult update = successfulResult(QString());
        ProcessResult verify = successfulResult(QStringLiteral("abc123\n"));
        const auto outcome = evaluate_flatpak_user_update(validRequest(), update, verify);
        check(outcome.state == FlatpakUserUpdateState::VerificationFailed,
              "short verify commit is verification_failed");
        check(outcome.observed_commit.empty(),
              "invalid verify commit is not recorded as observed");
    }
    {
        ProcessResult update = successfulResult(QString());
        ProcessResult verify = successfulResult(QString::fromStdString(kOther) + QStringLiteral("\n"));
        const auto outcome = evaluate_flatpak_user_update(validRequest(), update, verify);
        check(outcome.state == FlatpakUserUpdateState::VerificationFailed,
              "verify commit mismatch is verification_failed");
        check(outcome.observed_commit == kOther,
              "mismatched verify commit is retained as evidence");
        check(!outcome.verified, "mismatched commit is never verified");
    }
    {
        ProcessResult update = successfulResult(QStringLiteral("Updated org.example.Editor"));
        ProcessResult verify = successfulResult(QString::fromStdString(kTarget) + QStringLiteral("\n"));
        const auto outcome = evaluate_flatpak_user_update(validRequest(), update, verify);
        check(outcome.state == FlatpakUserUpdateState::Succeeded,
              "matching verify commit succeeds");
        check(outcome.update_started && outcome.update_exit_ok && outcome.verified,
              "success records started, exit ok, and verified");
        check(outcome.observed_commit == kTarget,
              "success records the observed target commit");
    }
    {
        ProcessResult update = successfulResult(QString(5000, QLatin1Char('x')));
        update.std_err = QStringLiteral("tail-marker");
        const auto outcome = evaluate_flatpak_user_update(
            validRequest(), update, ProcessResult{});
        check(outcome.output_tail.size() <= 1200,
              "output tail is bounded to 1200 characters");
        check(outcome.output_tail.contains(QStringLiteral("tail-marker")),
              "output tail keeps the latest stderr marker");
    }
    check(flatpak_user_update_state_name(FlatpakUserUpdateState::Succeeded) == "succeeded",
          "succeeded state name");
    check(flatpak_user_update_state_name(FlatpakUserUpdateState::VerificationFailed)
              == "verification_failed",
          "verification_failed state name");
    check(flatpak_user_update_state_name(FlatpakUserUpdateState::TimedOut) == "timed_out",
          "timed_out state name");
    check(flatpak_user_update_state_name(FlatpakUserUpdateState::Blocked) == "blocked",
          "blocked state name");
    {
        std::vector<std::pair<QString, QStringList>> calls;
        const ProcessRunner runner = [&](const QString &program, const QStringList &arguments,
                                         int, int) {
            calls.emplace_back(program, arguments);
            if (calls.size() == 1)
                return successfulResult(QStringLiteral("Updated"));
            return successfulResult(QString::fromStdString(kTarget) + QStringLiteral("\n"));
        };
        FlatpakUserUpdateRequest request = validRequest();
        request.scope = "system";
        const auto outcome = execute_flatpak_user_update(request, runner);
        check(outcome.state == FlatpakUserUpdateState::Blocked,
              "invalid request is blocked before running any process");
        check(calls.empty(), "blocked request never invokes the runner");
    }
    {
        std::vector<std::pair<QString, QStringList>> calls;
        std::vector<int> timeouts;
        const ProcessRunner runner = [&](const QString &program, const QStringList &arguments,
                                         int timeout, int) {
            calls.emplace_back(program, arguments);
            timeouts.push_back(timeout);
            if (calls.size() == 1)
                return successfulResult(QStringLiteral("Updated"));
            return successfulResult(QString::fromStdString(kTarget) + QStringLiteral("\n"));
        };
        const auto outcome = execute_flatpak_user_update(validRequest(), runner);
        check(outcome.state == FlatpakUserUpdateState::Succeeded,
              "execute succeeds with matching verify output");
        check(calls.size() == 2, "execute runs update then verify");
        if (calls.size() == 2) {
            check(calls[0].first == QStringLiteral("flatpak")
                      && calls[0].second == flatpak_user_update_arguments(validRequest()),
                  "first call is flatpak update with locked arguments");
            check(calls[1].first == QStringLiteral("flatpak")
                      && calls[1].second == flatpak_user_update_verify_arguments(validRequest()),
                  "second call is flatpak info read-back");
        }
        check(timeouts.size() == 2 && timeouts[1] == 15000,
              "verify call uses the bounded 15 second timeout");
    }
    {
        int calls = 0;
        const ProcessRunner runner = [&](const QString &, const QStringList &, int, int) {
            ++calls;
            ProcessResult update;
            update.started = true;
            update.exit_code = 1;
            return update;
        };
        const auto outcome = execute_flatpak_user_update(validRequest(), runner);
        check(outcome.state == FlatpakUserUpdateState::Failed,
              "failed update returns failed");
        check(calls == 1, "failed update skips the verify call");
    }
    {
        int calls = 0;
        const ProcessRunner runner = [&](const QString &, const QStringList &, int, int) {
            ++calls;
            if (calls == 1)
                return successfulResult(QStringLiteral("Updated"));
            return successfulResult(QString::fromStdString(kOther) + QStringLiteral("\n"));
        };
        const auto outcome = execute_flatpak_user_update(validRequest(), runner);
        check(outcome.state == FlatpakUserUpdateState::VerificationFailed,
              "execute reports verification_failed on commit mismatch");
        check(calls == 2, "verify mismatch runs both update and verify");
    }

    if (failures == 0) {
        std::cout << "PASS: flatpak user update execution validation, arguments, and verification\n";
        return 0;
    }
    std::cerr << failures << " flatpak update execution assertion(s) failed\n";
    return 1;
}
