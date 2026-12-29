#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ecosystem::inventory::rpm {

// Result of invoking the rpm query process. Kept separate from parsing so
// that process execution can be replaced in tests without touching the parser.
struct ProcessResult {
    bool started = false;
    bool timed_out = false;
    bool output_truncated = false;
    bool executable_missing = false;
    int exit_code = -1;
    QString std_out;
    QString std_err;
};

// Injectable process runner. The default implementation uses QProcess with a
// strict timeout and an output cap; tests inject canned results.
using ProcessRunner = std::function<ProcessResult(const QString &program,
                                                  const QStringList &arguments,
                                                  int timeout_ms,
                                                  int max_output_bytes)>;

// One parsed RPM package record from a read-only `rpm -qa --queryformat`
// invocation. All text is preserved verbatim; the version is an opaque descriptor
// and is never compared or interpreted.
struct RpmPackageRecord {
    std::string name;
    std::string epoch;        // opaque epoch text, empty when absent/(none)
    std::string version;      // opaque descriptor, never compared
    std::string release;      // opaque release text, empty when absent
    std::string architecture; // e.g. x86_64, noarch
    std::string summary;      // unused for real query (no summary output); kept for compat
};

struct ParseResult {
    std::vector<RpmPackageRecord> packages;
    bool ok = false;
    std::string error;
};

// Pure, separately testable parser. Accepts captured stdout from a read-only
// `rpm -qa --queryformat` invocation. No rpm command is executed here.
ParseResult parse_rpm_query_output(const QString &output);

// Default QProcess-backed runner. Bounded by timeout_ms and max_output_bytes.
ProcessResult run_rpm_query(int timeout_ms, int max_output_bytes);

class RpmInventoryAdapter : public ecosystem::core::SourceAdapter {
public:
    explicit RpmInventoryAdapter(ProcessRunner runner = {},
                                int timeout_ms = 10000,
                                int max_output_bytes = 1024 * 1024);

    std::string source_id() const override;
    ecosystem::core::ScanSnapshot discover_instances(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;
    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::SnapshotInputs &snapshot_inputs) const override;

    static ParseResult parse(const QString &output) { return parse_rpm_query_output(output); }

private:
    ProcessRunner runner_;
    int timeout_ms_;
    int max_output_bytes_;
};

} // namespace ecosystem::inventory::rpm
