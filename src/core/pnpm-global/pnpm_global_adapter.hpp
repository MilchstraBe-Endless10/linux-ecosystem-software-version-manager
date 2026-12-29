#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::pnpm_global {

struct ProcessResult {
    bool started = false;
    bool timed_out = false;
    bool output_truncated = false;
    bool executable_missing = false;
    int exit_code = -1;
    QString std_out;
    QString std_err;
};

using ProcessRunner = std::function<ProcessResult(const QString &program,
                                                  const QStringList &arguments,
                                                  int timeout_ms,
                                                  int max_output_bytes)>;

class PnpmGlobalAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit PnpmGlobalAdapter(ProcessRunner runner = {},
                              int timeout_ms = 10000,
                              int max_output_bytes = 1024 * 1024);
    explicit PnpmGlobalAdapter(std::string json_text);
    PnpmGlobalAdapter(std::string json_text, std::string global_prefix);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ProcessResult run_pnpm_list(int timeout_ms, int max_output_bytes);
    static ProcessResult run_pnpm_root(int timeout_ms, int max_output_bytes);

private:
    ProcessRunner runner_;
    int timeout_ms_;
    int max_output_bytes_;
    std::string json_text_;
    std::string global_prefix_;
    bool fixture_mode_ = false;
};

} // namespace ecosystem::inventory::pnpm_global
