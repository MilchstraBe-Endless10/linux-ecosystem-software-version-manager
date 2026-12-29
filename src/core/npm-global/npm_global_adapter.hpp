#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::npm_global {

struct ProcessResult {
    bool started = false;
    bool timed_out = false;
    bool output_truncated = false;
    int exit_code = -1;
    QString std_out;
    QString std_err;
};

using ProcessRunner = std::function<ProcessResult(const QString &program,
                                                  const QStringList &arguments,
                                                  int timeout_ms,
                                                  int max_output_bytes)>;

struct RegistryFetchResult {
    bool timed_out = false;
    bool output_truncated = false;
    int http_status = 0;
    QString body;
    QString error;
    bool rate_limited = false;
    bool retry_after_known = false;
    std::int64_t retry_after_epoch_seconds = 0;
};

using RegistryFetcher = std::function<RegistryFetchResult(const QUrl &url,
                                                           int timeout_ms,
                                                           int max_output_bytes)>;

enum class RegistryAuditState {
    public_registry,
    custom_registry,
    unavailable,
    unsafe,
    invalid_identity
};

struct RegistryAudit {
    ecosystem::core::InstallInstanceId instance_id;
    RegistryAuditState state = RegistryAuditState::unavailable;
    bool query_eligible = false;
    ecosystem::core::UpdateSourceEvidence source_evidence;
    std::string source_fingerprint;
    std::string reason;
};

class NpmGlobalAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit NpmGlobalAdapter(ProcessRunner runner = {},
                              int timeout_ms = 10000,
                              int max_output_bytes = 1024 * 1024,
                              RegistryFetcher registry_fetcher = {});
    // Compatibility constructor for captured fixture JSON. This mode never
    // invokes npm and is retained for existing fixture-based callers/tests.
    explicit NpmGlobalAdapter(std::string json_text);
    NpmGlobalAdapter(std::string json_text, std::string global_prefix);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    // Reads only npm's effective local configuration; never contacts a registry.
    std::vector<RegistryAudit> audit_current_sources(
        const std::vector<ecosystem::core::InstalledInstance> &instances) const;
    static std::string source_fingerprint(
        const std::string &instance_id, const std::string &package_id,
        const std::string &source_uri, const std::string &channel,
        ecosystem::core::UpdateSourceEvidenceBasis basis,
        const std::string &configuration_key);

    static ProcessResult run_npm_ls(int timeout_ms, int max_output_bytes);
    static ProcessResult run_npm_root(int timeout_ms, int max_output_bytes);

private:
    ProcessRunner runner_;
    RegistryFetcher registry_fetcher_;
    int timeout_ms_;
    int max_output_bytes_;
    std::string json_text_;
    std::string global_prefix_;
    bool fixture_mode_ = false;
};

} // namespace ecosystem::inventory::npm_global
