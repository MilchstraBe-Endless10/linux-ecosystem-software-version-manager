#pragma once

#include "flatpak_cli_adapter.hpp"

#include <QStringList>
#include <string>

namespace ecosystem::inventory::flatpak_cli {

// A single user-scope Flatpak application update bound to the commit that a
// current candidate query observed. System installs are intentionally excluded.
struct FlatpakUserUpdateRequest {
    std::string app_id;
    std::string architecture;
    std::string branch;
    std::string remote;
    std::string scope;          // must be "user"
    std::string install_root;   // user installation root observed in the snapshot
    std::string current_commit; // 64 lowercase hex observed before the update
    std::string target_commit;  // 64 lowercase hex from the current candidate
};

struct FlatpakUserUpdateValidation {
    bool valid = false;
    std::string error;
};

FlatpakUserUpdateValidation validate_flatpak_user_update_request(
    const FlatpakUserUpdateRequest &request);

QStringList flatpak_user_update_arguments(const FlatpakUserUpdateRequest &request);
QStringList flatpak_user_update_verify_arguments(const FlatpakUserUpdateRequest &request);

enum class FlatpakUserUpdateState {
    Succeeded,
    VerificationFailed,
    Failed,
    TimedOut,
    Blocked,
    NotStarted,
};

struct FlatpakUserUpdateOutcome {
    FlatpakUserUpdateState state = FlatpakUserUpdateState::NotStarted;
    bool update_started = false;
    bool update_exit_ok = false;
    bool verified = false;
    std::string observed_commit;
    std::string detail;
    QString output_tail;
};

std::string flatpak_user_update_state_name(FlatpakUserUpdateState state);

FlatpakUserUpdateOutcome evaluate_flatpak_user_update(
    const FlatpakUserUpdateRequest &request,
    const ProcessResult &update_process,
    const ProcessResult &verify_process);

FlatpakUserUpdateOutcome execute_flatpak_user_update(
    const FlatpakUserUpdateRequest &request,
    ProcessRunner runner = {},
    int timeout_ms = 300000,
    int max_output_bytes = 4 * 1024 * 1024);

} // namespace ecosystem::inventory::flatpak_cli
