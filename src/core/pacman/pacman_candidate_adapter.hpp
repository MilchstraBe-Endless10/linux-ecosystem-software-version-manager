#pragma once

#include "core_model.hpp"

#include <QProcess>
#include <QString>
#include <QStringList>

#include <functional>

namespace ecosystem::inventory::pacman {

struct PacmanProcessResult {
    bool started = false;
    bool timed_out = false;
    bool output_truncated = false;
    bool normal_exit = false;
    int exit_code = -1;
    QString std_out;
    QString std_err;
};

using PacmanProcessRunner = std::function<PacmanProcessResult(
    const QString &program, const QStringList &arguments, int timeout_ms,
    int max_output_bytes)>;

// Queries the AUR RPC for a batch of package names and returns its JSON body.
// Injected in tests so no test ever touches the network.
using AurInfoFetcher = std::function<QByteArray(const QStringList &packages, int timeout_ms)>;

// Uses checkupdates' separate per-user cache and never refreshes the system
// sync database or downloads packages into the system cache.
class PacmanCandidateAdapter {
public:
    explicit PacmanCandidateAdapter(PacmanProcessRunner runner = {},
                                    int timeout_ms = 30000,
                                    int max_output_bytes = 1024 * 1024,
                                    QString checkupdates_database_path = {},
                                    AurInfoFetcher aur_fetcher = {});

    ecosystem::core::ScanSnapshot discover_candidates(
        const ecosystem::core::ScanSnapshot &installed_snapshot) const;

    // Resolves the sync repository serving each installed native package and
    // reports the source-based risk of that installed instance, independent of
    // whether an update candidate exists.
    std::vector<ecosystem::core::InstalledRiskAssessment> assess_installed_risks(
        const ecosystem::core::ScanSnapshot &installed_snapshot) const;

    static PacmanProcessResult run_process(const QString &program,
                                           const QStringList &arguments,
                                           int timeout_ms,
                                           int max_output_bytes,
                                           const QString &checkupdates_database_path = {});

private:
    PacmanProcessRunner runner_;
    AurInfoFetcher aur_fetcher_;
    int timeout_ms_;
    int max_output_bytes_;
    QString checkupdates_database_path_;
    bool uses_default_runner_ = false;
};

} // namespace ecosystem::inventory::pacman
