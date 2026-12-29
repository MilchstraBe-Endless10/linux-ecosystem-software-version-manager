#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::bun_global {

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

class BunGlobalAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit BunGlobalAdapter(ProcessRunner runner = {},
                             int timeout_ms = 10000,
                             int max_output_bytes = 1024 * 1024);
    explicit BunGlobalAdapter(std::string output_text);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ProcessResult run_bun_pm_ls(int timeout_ms, int max_output_bytes);

private:
    ProcessRunner runner_;
    int timeout_ms_;
    int max_output_bytes_;
    std::string output_text_;
    bool fixture_mode_ = false;
};

} // namespace ecosystem::inventory::bun_global
