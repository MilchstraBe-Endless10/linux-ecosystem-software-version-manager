#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QJsonArray>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::mise {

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

struct MiseRow {
    std::string tool_name;
    std::string version;
    std::string install_path;
    std::string requested_version; // only when JSON provides
    std::string source;            // only when JSON provides
    std::string configuration_path; // only explicit mise.toml metadata
    bool installed = true;
};

struct ParseResult {
    std::vector<MiseRow> rows;
    bool ok = false;
    std::string error;
};

ParseResult parse_mise_ls_output(const QString &output);

ProcessResult run_mise_ls(int timeout_ms, int max_output_bytes);

std::optional<ecosystem::core::SourceQueryAuthorization> make_mise_query_authorization(
    const ecosystem::core::InstalledInstance &instance);
std::string mise_rate_limit_scope(const ecosystem::core::InstalledInstance &instance);

class MiseAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit MiseAdapter(ProcessRunner runner = {},
                         int timeout_ms = 10000,
                         int max_output_bytes = 1024 * 1024,
                         QStringList candidate_tools = {});
    explicit MiseAdapter(std::string json_text);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ParseResult parse(const QString &output) { return parse_mise_ls_output(output); }

private:
    ProcessRunner runner_;
    int timeout_ms_;
    int max_output_bytes_;
    QStringList candidate_tools_;
    std::string json_text_;
    bool fixture_mode_ = false;
};

} // namespace ecosystem::inventory::mise
