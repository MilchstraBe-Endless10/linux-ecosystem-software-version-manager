#pragma once

#include "core_model.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ecosystem::core {

enum class ManagerVersionProbeStatus {
    detected,
    unsupported,
    invalid_identity,
    unavailable,
    failed,
    timed_out,
    output_unrecognized,
    cancelled
};

struct ManagerVersionCommandSpec {
    std::string program;
    std::vector<std::string> arguments;
};

struct ManagerVersionProcessResult {
    bool command_not_found = false;
    bool failed_to_start = false;
    bool timed_out = false;
    bool cancelled = false;
    bool output_limit_exceeded = false;
    int exit_code = -1;
    std::string output;
};

struct ManagerVersionEvidence {
    std::string manager;
    std::string adapter_id;
    std::string capture_id;
    std::string program;
    std::vector<std::string> arguments;
    ManagerVersionProbeStatus status = ManagerVersionProbeStatus::unsupported;
    std::string version;
    std::string evidence_source;
    std::string detail;
};

using ManagerVersionProcessRunner = std::function<ManagerVersionProcessResult(
    const ManagerVersionCommandSpec &, int,
    const std::shared_ptr<ScanCancellationToken> &)>;

// Only managers with a registered production adapter receive a fixed local,
// read-only version command. Callers cannot supply the program or arguments.
std::optional<ManagerVersionCommandSpec> fixed_manager_version_command(
    std::string_view manager);

ManagerVersionEvidence probe_manager_version(
    std::string_view manager, std::string captureId,
    const std::shared_ptr<ScanCancellationToken> &cancellationToken = {},
    ManagerVersionProcessRunner runner = {});

std::string_view manager_version_probe_status_name(
    ManagerVersionProbeStatus status) noexcept;

} // namespace ecosystem::core
