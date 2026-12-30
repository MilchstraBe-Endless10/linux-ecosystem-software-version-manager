#pragma once

#include "pacman_update_plan.hpp"

#include <functional>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <QObject>
#include <QString>

namespace ecosystem::inventory::pacman {

// Reuses the executor's secret redaction when diagnostics are copied into the
// user-visible transaction history.
QString sanitize_system_update_output(const QString &text);

enum class SystemUpdateExecutionState {
    not_started,
    ready,
    stale,
    blocked,
    starting,
    running,
    succeeded,
    cancelled,
    failed,
    outcome_unknown
};

struct SystemUpdateExecutionAuthorization {
    bool granted = false;
    std::string run_id;
    std::string plan_fingerprint;
    std::string preflight_id;
};

struct SystemUpdateExecutionResult {
    SystemUpdateExecutionState state = SystemUpdateExecutionState::not_started;
    bool executor_available = false;
    std::string run_id;
    std::string plan_fingerprint;
    std::string preflight_id;
    std::string execution_id;
    std::vector<std::string> output;
    std::string detail;
    std::string permission_state = "not_requested";
    bool interaction_available = false;
    std::string broker_preflight_status = "not_checked";
    std::string broker_preflight_detail;
    std::string broker_preflight_checked_at_utc;
    std::string broker_preflight_evidence_digest;
    std::size_t broker_preflight_blocked_count = 0;
    std::size_t broker_preflight_unknown_count = 0;
};

bool same_system_update_transaction_already_started(
    const SystemUpdateExecutionResult &current,
    const SystemUpdateConfirmationIdentity &identity);

struct SystemUpdateExecutorResult {
    bool started = false;
    bool succeeded = false;
    std::string detail;
};

struct SystemUpdateCommand {
    SystemUpdateRoute route = SystemUpdateRoute::unknown;
    std::string program;
    std::vector<std::string> arguments;
    bool requires_privilege = true;
};

// Production routes are fixed to the system's manager entry points. Tests may
// inject a private executable policy, but the GUI never accepts one from QML.
struct SystemUpdateExecutablePolicy {
    std::vector<std::string> pacman_programs{"/usr/bin/pacman"};
    std::vector<std::string> omarchy_programs{"/usr/bin/omarchy-update"};
    bool require_root_owned = true;
};

SystemUpdateExecutablePolicy production_system_update_executable_policy();

// The Omarchy updater is a mixed user/root workflow. A root Broker cannot
// represent the initiating user's HOME or per-user migration/restart state,
// so the route remains blocked until a separately verified user-context path
// exists. This policy never accepts client-provided environment values.
QString system_update_execution_context_block_reason(SystemUpdateRoute route,
                                                     uint executorUid);

// Constructs only the manager's full-system transaction command. Candidate rows
// are never translated into package-specific install arguments.
std::optional<SystemUpdateCommand> build_system_update_command(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateExecutablePolicy &policy = production_system_update_executable_policy());

struct SystemUpdateExecutionPreparation {
    SystemUpdateExecutionResult result;
    std::optional<SystemUpdateCommand> command;
};

// Applies the production Core gate and returns a command only for the exact
// current confirmed transaction. It does not request privilege or start a process.
SystemUpdateExecutionPreparation prepare_confirmed_system_update(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateConfirmationIdentity &identity,
    const SystemUpdateExecutionAuthorization &authorization,
    bool same_transaction_already_started = false,
    const SystemUpdateExecutablePolicy &policy = production_system_update_executable_policy());

using SystemUpdateExecutorOutput = std::function<void(const std::string &)>;
using SystemUpdateExecutor = std::function<SystemUpdateExecutorResult(
    const SystemUpdateCommand &, const SystemUpdateExecutorOutput &)>;
using SystemUpdateExecutionObserver = std::function<void(
    const SystemUpdateExecutionResult &)>;

// Runs only an injected executor after revalidating the exact confirmed transaction.
// The application currently supplies no executor; tests may inject an isolated fake.
SystemUpdateExecutionResult execute_confirmed_system_update(
    const SystemUpdatePlan &plan, const SystemUpdatePreflight &preflight,
    const SystemUpdateConfirmationIdentity &identity,
    const SystemUpdateExecutionAuthorization &authorization,
    const SystemUpdateExecutor &executor,
    const SystemUpdateExecutionObserver &observer = {},
    bool same_transaction_already_started = false,
    const SystemUpdateExecutablePolicy &policy = production_system_update_executable_policy());

enum class SystemUpdateTaskAuthorizationStatus {
    unavailable,
    denied,
    granted
};

struct SystemUpdateTaskBinding {
    std::string run_id;
    std::string plan_fingerprint;
    std::string preflight_id;
    SystemUpdateRoute route = SystemUpdateRoute::unknown;
    std::string program;
    std::vector<std::string> arguments;
    bool requires_privilege = true;
    std::string command_digest;
};

struct SystemUpdateTaskAuthorizationGrant {
    SystemUpdateTaskAuthorizationStatus status =
        SystemUpdateTaskAuthorizationStatus::unavailable;
    std::string grant_id;
    std::string binding_digest;
    std::chrono::steady_clock::time_point expires_at{};
    std::string detail;
};

std::string system_update_task_binding_digest(const SystemUpdateTaskBinding &binding);

// A platform broker must create a one-task, short-lived grant and atomically
// consume it. The production default is fail-closed until an OS broker exists.
class SystemUpdateTaskAuthorizationProvider {
public:
    virtual ~SystemUpdateTaskAuthorizationProvider() = default;
    virtual SystemUpdateTaskAuthorizationGrant request(
        const SystemUpdateTaskBinding &binding) = 0;
    virtual bool consume(const SystemUpdateTaskBinding &binding,
                         const SystemUpdateTaskAuthorizationGrant &grant) = 0;
};

std::shared_ptr<SystemUpdateTaskAuthorizationProvider>
make_unavailable_system_update_authorization_provider();

enum class SystemUpdateCancellationDisposition {
    not_running,
    cannot_reliably_cancel
};

// Asynchronous QProcess-backed manager used by the production Core→Qt path.
// It never invokes a shell, applies an exact executable policy, strips the
// inherited environment, and requires a consumed task-scoped authorization.
// The default authorization provider always refuses because no approved OS
// privilege broker is installed in this worktree.
class SystemUpdateProcessExecutor final : public QObject {
public:
    explicit SystemUpdateProcessExecutor(
        std::shared_ptr<SystemUpdateTaskAuthorizationProvider> authorizationProvider = {},
        SystemUpdateExecutablePolicy executablePolicy = production_system_update_executable_policy(),
        QObject *parent = nullptr);
    ~SystemUpdateProcessExecutor() override;

    SystemUpdateExecutionResult start(
        const SystemUpdateExecutionPreparation &preparation,
        const SystemUpdateExecutionObserver &observer = {});
    bool sendInputLine(const QString &line);
    SystemUpdateCancellationDisposition requestCancellation();
    bool active() const;
    const SystemUpdateExecutionResult &currentResult() const;

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ecosystem::inventory::pacman
