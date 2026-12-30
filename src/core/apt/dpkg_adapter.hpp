#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::dpkg {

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

struct DpkgPackageRecord {
    std::string name;
    std::string architecture;
    std::string version;   // opaque descriptor, never compared
    std::string status;    // dpkg status abbreviation, e.g. "ii "
};

struct ParseResult {
    std::vector<DpkgPackageRecord> packages;
    bool ok = false;
    std::string error;
};

ParseResult parse_dpkg_query_output(const QString &output);

ProcessResult run_dpkg_query(int timeout_ms, int max_output_bytes);

class DpkgInventoryAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit DpkgInventoryAdapter(ProcessRunner runner = {},
                                 int timeout_ms = 10000,
                                 int max_output_bytes = 1024 * 1024);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ParseResult parse(const QString &output) { return parse_dpkg_query_output(output); }

private:
    ProcessRunner runner_;
    int timeout_ms_;
    int max_output_bytes_;
};

} // namespace ecosystem::inventory::dpkg
