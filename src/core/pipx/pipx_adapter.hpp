#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::pipx {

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

struct PipxRow {
    std::string venv_key;
    std::string package_name;
    std::string package_version;
    std::string python_version;
    bool executable_metadata_observed = false;
    std::vector<std::string> executable_commands;
    ecosystem::core::PipxInjectedPackageInventoryEvidence injected_packages;
    std::string injected_package_metadata_error;
};

struct ParseResult {
    std::vector<PipxRow> rows;
    bool ok = false;
    std::string error;
};

ParseResult parse_pipx_list_output(const QString &output, const std::string &pipx_home = {});

std::string resolve_pipx_home();
std::string resolve_pipx_home(const std::string &home_dir, bool legacy_pipx_exists);

ProcessResult run_pipx_list(int timeout_ms, int max_output_bytes);

class PipxAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit PipxAdapter(ProcessRunner runner = {},
                         int timeout_ms = 10000,
                         int max_output_bytes = 1024 * 1024);
    explicit PipxAdapter(std::string json_text);
    PipxAdapter(std::string json_text, std::string pipx_home);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ParseResult parse(const QString &output) { return parse_pipx_list_output(output); }
    static ParseResult parse(const QString &output, const std::string &pipx_home) {
        return parse_pipx_list_output(output, pipx_home);
    }

private:
    ProcessRunner runner_;
    int timeout_ms_;
    int max_output_bytes_;
    std::string json_text_;
    std::string pipx_home_;
    bool fixture_mode_ = false;
};

} // namespace ecosystem::inventory::pipx
