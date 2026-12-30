#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::uv {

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
using CandidateProcessRunner = std::function<ProcessResult(
    const QString &program, const QStringList &arguments,
    const QProcessEnvironment &environment, int timeout_ms, int max_output_bytes)>;

// One parsed uv tool installation. All text is preserved verbatim; the version
// is an opaque descriptor and is never compared or interpreted. Executable/path
// data is only populated when the CLI output supplies it.
struct UvToolRow {
    std::string name;
    std::string version;          // opaque descriptor, never compared
    std::string version_specifier;
    std::string latest_version;   // populated by `uv tool list --outdated`
    std::string install_dir;      // install root/path when supplied
    std::vector<std::string> executables; // entrypoint paths/names when supplied
};

struct ParseResult {
    std::vector<UvToolRow> rows;
    bool ok = false;
    std::string error;
};

ParseResult parse_uv_tool_list_output(const QString &output);

ProcessResult run_uv_tool_list(int timeout_ms, int max_output_bytes);
ProcessResult run_uv_tool_list_outdated(const QString &tool_name,
                                       const QString &install_dir,
                                       int timeout_ms,
                                       int max_output_bytes);

class UvAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit UvAdapter(ProcessRunner runner = {},
                       int timeout_ms = 10000,
                       int max_output_bytes = 1024 * 1024,
                       QStringList candidate_tools = {},
                       CandidateProcessRunner candidate_runner = {});

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ParseResult parse(const QString &output) { return parse_uv_tool_list_output(output); }

private:
    ProcessRunner runner_;
    CandidateProcessRunner candidate_runner_;
    int timeout_ms_;
    int max_output_bytes_;
    QStringList candidate_tools_;
};

} // namespace ecosystem::inventory::uv
