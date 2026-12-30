#include "../model/readonly_query_proxy.hpp"
#include "pacman_candidate_adapter.hpp"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrlQuery>

#include <algorithm>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <alpm.h>
#include <unistd.h>

namespace ecosystem::inventory::pacman {
namespace {

const QStringList upgradeArguments{
    QStringLiteral("--nocolor")
};
const QStringList nativePackageArguments{
    QStringLiteral("-Qn"), QStringLiteral("--quiet")
};

const QStringList cachedUpgradeArguments{
    QStringLiteral("-Qu"), QStringLiteral("--color"), QStringLiteral("never")
};

QString default_checkupdates_database_path()
{
    QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    if (cacheRoot.isEmpty())
        cacheRoot = QDir::home().filePath(QStringLiteral(".cache"));
    return QDir(cacheRoot).filePath(
        QStringLiteral("linux-ecosystem-software-version-manager/checkupdates/db"));
}

bool ensure_private_database_parent(const QString &databasePath, QString &error)
{
    const QString parentPath = QFileInfo(databasePath).absolutePath();
    if (!QDir().mkpath(parentPath)) {
        error = QStringLiteral("could not create the per-user checkupdates cache directory");
        return false;
    }
    QFileInfo parent(parentPath);
    if (parent.isSymLink() || !parent.isDir() || parent.ownerId() != static_cast<uint>(::getuid())) {
        error = QStringLiteral("checkupdates cache directory is not a user-owned directory");
        return false;
    }
    if (!QFile::setPermissions(parentPath, QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
        error = QStringLiteral("could not restrict checkupdates cache directory permissions");
        return false;
    }
    parent.refresh();
    const auto permissions = parent.permissions();
    const auto publicPermissions = QFileDevice::ReadGroup | QFileDevice::WriteGroup
        | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther
        | QFileDevice::ExeOther;
    if (parent.ownerId() != static_cast<uint>(::getuid())
        || permissions.testAnyFlags(publicPermissions)) {
        error = QStringLiteral("checkupdates cache directory permissions are not private");
        return false;
    }
    return true;
}

void add_error(ecosystem::core::ScanSnapshot &snapshot,
               ecosystem::core::SourceErrorCode code,
               std::string message,
               bool retryable = false)
{
    snapshot.errors.push_back({snapshot.source_id,
                               ecosystem::core::SourceOperation::discover_candidates,
                               code, std::move(message), retryable});
    snapshot.state = ecosystem::core::SnapshotState::partial;
}

struct UpgradeLine {
    std::string repository;
    std::string package;
    std::string installed_version;
    std::string candidate_version;
};

bool parse_upgrade_line(const QString &line, UpgradeLine &result)
{
    const QStringList fields = line.trimmed().split(
        QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    if (fields.size() != 4 || fields.at(2) != QStringLiteral("->"))
        return false;

    const QString packageToken = fields.at(0);
    if (packageToken.count(QLatin1Char('/')) > 1)
        return false;
    const bool hasRepository = packageToken.contains(QLatin1Char('/'));
    const QString repository = hasRepository
        ? packageToken.section(QLatin1Char('/'), 0, 0) : QString{};
    const QString package = hasRepository
        ? packageToken.section(QLatin1Char('/'), 1) : packageToken;
    if ((hasRepository && repository.isEmpty()) || package.isEmpty()
        || fields.at(1).isEmpty() || fields.at(3).isEmpty())
        return false;

    result.repository = repository.toStdString();
    result.package = package.toStdString();
    result.installed_version = fields.at(1).toStdString();
    result.candidate_version = fields.at(3).toStdString();
    return true;
}

bool parse_native_package_list(const QString &output,
                               std::unordered_set<std::string> &packages)
{
    for (const QString &line : output.split(QLatin1Char('\n'))) {
        const QString package = line.trimmed();
        if (package.isEmpty())
            continue;
        if (package.contains(QRegularExpression(QStringLiteral("\\s")))
            || package.contains(QLatin1Char('/'))
            || !packages.insert(package.toStdString()).second) {
            return false;
        }
    }
    return true;
}

const QString aurRpcEndpoint{
    QStringLiteral("https://aur.archlinux.org/rpc/v5/info")};

struct AurPackageInfo {
    std::string name;
    std::string version;
    std::string url;
    std::string package_base;
    bool out_of_date = false;
};

// AUR RPC v5 "info" answer: {"resultcount":N,"results":[{"Name":..,"Version":..,
// "URL":..,"OutOfDate":null|epoch}]}. Any malformed member invalidates the whole
// batch instead of silently producing a partial upstream view.
std::vector<AurPackageInfo> parse_aur_rpc(const QByteArray &body, bool &valid)
{
    std::vector<AurPackageInfo> packages;
    valid = false;
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return packages;
    const QJsonObject root = document.object();
    const QJsonValue type = root.value(QStringLiteral("type"));
    if (type.isString() && type.toString() != QLatin1String("multiinfo"))
        return packages;
    const QJsonArray results = root.value(QStringLiteral("results")).toArray();
    if (root.value(QStringLiteral("resultcount")).toInt(-1) != results.size())
        return packages;
    for (const QJsonValue &value : results) {
        const QJsonObject object = value.toObject();
        AurPackageInfo info;
        info.name = object.value(QStringLiteral("Name")).toString().toStdString();
        info.version = object.value(QStringLiteral("Version")).toString().toStdString();
        info.url = object.value(QStringLiteral("URL")).toString().toStdString();
        info.package_base = object.value(QStringLiteral("PackageBase")).toString().toStdString();
        const QJsonValue outOfDate = object.value(QStringLiteral("OutOfDate"));
        info.out_of_date = outOfDate.isDouble();
        if (info.name.empty() || info.version.empty())
            return {};
        packages.push_back(std::move(info));
    }
    valid = true;
    return packages;
}

QByteArray fetch_aur_rpc(const QStringList &packages, int timeout_ms)
{
    if (packages.isEmpty() || timeout_ms <= 0)
        return {};
    QUrl url(aurRpcEndpoint);
    QUrlQuery query;
    for (const QString &package : packages)
        query.addQueryItem(QStringLiteral("arg[]"), package);
    url.setQuery(query);
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                         QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                         QNetworkRequest::Manual);
    request.setRawHeader("Accept", "application/json");
    QNetworkReply *reply = manager.get(request);
    QByteArray body;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::readyRead, &loop,
                     [&] { body += reply->readAll(); });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        reply->abort();
        loop.quit();
    });
    timer.start(timeout_ms);
    loop.exec();
    timer.stop();
    body += reply->readAll();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();
    if (status != 200)
        return {};
    return body;
}

bool parse_foreign_package_list(const QString &output, std::unordered_set<std::string> &packages)
{
    for (const QString &line : output.split(QLatin1Char('\n'))) {
        const QString package = line.trimmed();
        if (package.isEmpty())
            continue;
        if (package.contains(QLatin1Char(' ')) || package.contains(QLatin1Char('\t'))
            || package.contains(QLatin1Char('/')))
            return false;
        packages.insert(package.toStdString());
    }
    return true;
}

struct SyncPackageInfo {
    std::string repository;
    std::string package;
    std::string version;
    // Upstream project URL as published by the package itself (pacman -Si URL).
    // This is the software's own home page, not a distribution mirror.
    std::string url;
};

// Risk is evidence-based, never inferred from absence of evidence: a package
// served by one of Arch's own official repositories comes from the project's
// signed package source and is low risk; any other synced repository (a local
// overlay such as "omarchy", a community overlay, a testing/staging overlay of
// unknown provenance) is medium because its content is not verified here.
// A package name can legitimately appear in more than one repository: on
// Omarchy the local "omarchy" repository shadows several packages from
// core/extra/multilib, so "pacman -Si" returns two records for the same name.
// Keeping every record and letting the caller pick the one whose version
// matches the observed candidate avoids discarding the whole query.
using SyncPackageIndex = std::unordered_map<std::string, std::vector<SyncPackageInfo>>;

// Evidence-based risk policy (matches the SyncPackageIndex contract comment):
// packages served by Arch's own signed repositories are low risk; AUR and any
// other synced overlay repository of unverified provenance are medium risk.
bool is_official_arch_repository(const std::string &repository)
{
    static const std::unordered_set<std::string> official_repositories{
        "core", "extra", "multilib",
        "core-testing", "extra-testing", "multilib-testing",
        "core-staging", "extra-staging", "multilib-staging"};
    return official_repositories.count(repository) > 0;
}

SyncPackageIndex parse_sync_package_info(
    const QString &output, bool &valid)
{
    SyncPackageIndex result;
    SyncPackageInfo current;
    const auto finishRecord = [&] {
        if (current.repository.empty() && current.package.empty() && current.version.empty())
            return;
        if (current.repository.empty() || current.package.empty() || current.version.empty()) {
            valid = false;
        } else {
            result[current.package].push_back(current);
        }
        current = {};
    };

    for (const QString &line : output.split(QLatin1Char('\n'))) {
        const QString trimmedLine = line.trimmed();
        if (trimmedLine.isEmpty()) {
            finishRecord();
            continue;
        }
        const qsizetype separator = line.indexOf(QLatin1Char(':'));
        if (separator < 0)
            continue;
        const QString key = line.left(separator).trimmed();
        const std::string value = line.mid(separator + 1).trimmed().toStdString();
        if (key == QStringLiteral("Repository"))
            current.repository = value;
        else if (key == QStringLiteral("Name"))
            current.package = value;
        else if (key == QStringLiteral("Version"))
            current.version = value;
        else if (key == QStringLiteral("URL"))
            current.url = value;
    }
    finishRecord();
    return result;
}

} // namespace

PacmanProcessResult PacmanCandidateAdapter::run_process(const QString &program,
                                                        const QStringList &arguments,
                                                        int timeout_ms,
                                                        int max_output_bytes,
                                                        const QString &checkupdates_database_path)
{
    PacmanProcessResult result;
    if (timeout_ms <= 0 || max_output_bytes <= 0) {
        result.std_err = QStringLiteral("timeout and output limit must be positive");
        return result;
    }

    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));

    if (program == QStringLiteral("checkupdates")) {
        environment.insert(QStringLiteral("CHECKUPDATES_DB"), checkupdates_database_path.isEmpty()
            ? default_checkupdates_database_path() : checkupdates_database_path);
    }
    if (program == QStringLiteral("checkupdates")
        && !ecosystem::core::apply_query_proxy(environment)) {
        result.std_err = QStringLiteral("invalid local query proxy setting");
        return result;
    }
    process.setProcessEnvironment(environment);

    QByteArray stdoutBytes;
    QByteArray stderrBytes;
    const auto drain = [&] {
        const QByteArray stdoutChunk = process.readAllStandardOutput();
        const QByteArray stderrChunk = process.readAllStandardError();
        int remaining = max_output_bytes - stdoutBytes.size() - stderrBytes.size();
        if (remaining < 0)
            remaining = 0;

        if (stdoutChunk.size() > remaining) {
            if (remaining > 0)
                stdoutBytes.append(stdoutChunk.constData(), remaining);
            result.output_truncated = true;
            remaining = 0;
        } else {
            stdoutBytes.append(stdoutChunk);
            remaining -= stdoutChunk.size();
        }

        if (stderrChunk.size() > remaining) {
            if (remaining > 0)
                stderrBytes.append(stderrChunk.constData(), remaining);
            result.output_truncated = true;
        } else {
            stderrBytes.append(stderrChunk);
        }
    };

    QElapsedTimer timer;
    timer.start();
    process.start();
    if (!process.waitForStarted(std::min(timeout_ms, 5000))) {
        result.std_err = process.errorString();
        return result;
    }
    result.started = true;

    while (process.state() != QProcess::NotRunning) {
        const int remaining = timeout_ms - static_cast<int>(timer.elapsed());
        if (remaining <= 0) {
            result.timed_out = true;
            process.kill();
            process.waitForFinished(1000);
            break;
        }
        process.waitForReadyRead(std::min(remaining, 100));
        drain();
        if (result.output_truncated) {
            process.kill();
            process.waitForFinished(1000);
            break;
        }
    }
    drain();

    result.std_out = QString::fromUtf8(stdoutBytes);
    result.std_err = QString::fromUtf8(stderrBytes);
    if (!result.timed_out && !result.output_truncated
        && process.exitStatus() == QProcess::NormalExit) {
        result.normal_exit = true;
        result.exit_code = process.exitCode();
    }
    return result;
}

PacmanCandidateAdapter::PacmanCandidateAdapter(PacmanProcessRunner runner,
                                               int timeout_ms,
                                               int max_output_bytes,
                                               QString checkupdates_database_path,
                                               AurInfoFetcher aur_fetcher)
    : runner_(),
      aur_fetcher_(),
      timeout_ms_(timeout_ms),
      max_output_bytes_(max_output_bytes),
      checkupdates_database_path_(checkupdates_database_path.isEmpty()
          ? default_checkupdates_database_path() : QDir::cleanPath(checkupdates_database_path))
{
    if (runner) {
        runner_ = std::move(runner);
    } else {
        uses_default_runner_ = true;
        const QString databasePath = checkupdates_database_path_;
        runner_ = [databasePath](const QString &program, const QStringList &arguments,
                                 int timeout, int outputLimit) {
            return run_process(program, arguments, timeout, outputLimit, databasePath);
        };
    }
    if (aur_fetcher) {
        aur_fetcher_ = std::move(aur_fetcher);
    } else if (uses_default_runner_) {
        // Production only: tests inject a fetcher or stay offline entirely.
        aur_fetcher_ = [](const QStringList &packages, int timeout) {
            return fetch_aur_rpc(packages, timeout);
        };
    }
}

ecosystem::core::ScanSnapshot PacmanCandidateAdapter::discover_candidates(
    const ecosystem::core::ScanSnapshot &installed_snapshot) const
{
    using namespace ecosystem::core;

    ScanSnapshot result;
    result.source_id = installed_snapshot.source_id;
    result.capture_id = installed_snapshot.capture_id;
    result.generation = installed_snapshot.generation;
    result.state = SnapshotState::complete;
    result.cancellation_token = installed_snapshot.cancellation_token;

    if (result.source_id != "pacman" || result.capture_id.empty()) {
        add_error(result, SourceErrorCode::inconsistent_snapshot,
                  "pacman candidate discovery requires a pacman source and capture ID");
        return result;
    }
    if (installed_snapshot.state != SnapshotState::complete
        || !installed_snapshot.errors.empty()) {
        add_error(result, SourceErrorCode::inconsistent_snapshot,
                  "pacman candidates require a complete installed snapshot");
        return result;
    }

    const auto cancellationRequested = [&] {
        return result.cancellation_token && result.cancellation_token->is_cancelled();
    };
    const auto markCancelled = [&] {
        result.cancelled = true;
        result.state = SnapshotState::partial;
        std::unordered_set<std::string> completed;
        for (const auto &check : result.update_checks)
            completed.insert(check.instance_id.value);
        for (const auto &candidate : result.candidates)
            completed.insert(candidate.instance_id.value);
        for (const auto &instance : installed_snapshot.instances) {
            if (completed.contains(instance.instance_id.value))
                continue;
            UpdateCheckResult check{instance.instance_id, UpdateCheckStatus::cancelled, {}};
            check.reason = UpdateCheckReason::cancelled;
            check.detail = "检查已取消，未发起后续查询";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
        }
    };
    if (cancellationRequested()) {
        markCancelled();
        return result;
    }

    std::unordered_map<std::string, std::vector<const InstalledInstance *>> byPackage;
    std::unordered_set<std::string> instanceIds;
    for (const InstalledInstance &instance : installed_snapshot.instances) {
        if (instance.software_id.value.empty() || instance.instance_id.value.empty()
            || instance.version.descriptor.raw.empty()
            || instance.identity.manager != "pacman"
            || instance.identity.package_id != instance.software_id.value
            || instance.identity.architecture.empty()
            || instance.identity.origin != "local"
            || !instanceIds.insert(instance.instance_id.value).second) {
            add_error(result, SourceErrorCode::invalid_identity,
                      "pacman installed snapshot contains an incomplete or duplicate identity");
            return result;
        }
        byPackage[instance.software_id.value].push_back(&instance);
    }

    const std::string checkedAt = QDateTime::currentDateTimeUtc()
        .toString(Qt::ISODateWithMs).toStdString();
    const auto sourceEvidence = [&](const InstalledInstance &instance,
                                    const std::string &repository,
                                    bool metadataCached) {
        UpdateSourceEvidence evidence;
        evidence.source_name = "pacman";
        evidence.channel = repository;
        evidence.checked_at_utc = checkedAt;
        evidence.freshness = MetadataFreshness::unknown;
        evidence.metadata_cached = metadataCached;
        evidence.installation_scope = instance.identity.scope;
        evidence.installation_root = instance.identity.install_root;
        evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
        return evidence;
    };

    std::unordered_set<std::string> nativePackages;
    std::unordered_set<std::string> candidateIds;
    bool nativeQueryComplete = false;
    const PacmanProcessResult nativeProcess = runner_(QStringLiteral("pacman"),
        nativePackageArguments, timeout_ms_, max_output_bytes_);
    if (cancellationRequested()) {
        markCancelled();
        return result;
    }
    if (!nativeProcess.started || nativeProcess.timed_out || nativeProcess.output_truncated
        || !nativeProcess.normal_exit || nativeProcess.exit_code != 0) {
        const bool retryable = !nativeProcess.started || nativeProcess.timed_out;
        add_error(result, retryable ? SourceErrorCode::unavailable
                                    : SourceErrorCode::malformed_data,
                  "pacman -Qn did not return a complete successful result", retryable);
    } else if (!parse_native_package_list(nativeProcess.std_out, nativePackages)) {
        add_error(result, SourceErrorCode::malformed_data,
                  "pacman -Qn returned an invalid or duplicate package name");
    } else {
        nativeQueryComplete = true;
    }

    std::unordered_set<std::string> observedCandidateIds;
    const auto addUnresolvedChecks = [&](bool candidateRowsComplete, bool metadataCached) {
        for (const InstalledInstance &instance : installed_snapshot.instances) {
            if (candidateIds.contains(instance.instance_id.value)
                || observedCandidateIds.contains(instance.instance_id.value))
                continue;
            const bool knownNative = nativeQueryComplete
                && nativePackages.contains(instance.software_id.value);
            const UpdateCheckStatus status = candidateRowsComplete && knownNative
                ? UpdateCheckStatus::no_candidate : UpdateCheckStatus::unavailable;
            UpdateCheckReason reason = UpdateCheckReason::unspecified;
            std::string detail;
            if (candidateRowsComplete && nativeQueryComplete && !knownNative) {
                reason = UpdateCheckReason::foreign_package_outside_sync_databases;
                detail = "该包不在当前已配置的同步仓库中；历史安装来源未知，不能据此认定来自 AUR。";
            }
            UpdateSourceEvidence evidence = sourceEvidence(instance, {}, metadataCached);
            result.update_checks.push_back(
                {instance.instance_id, status, std::move(evidence), reason, std::move(detail)});
        }
    };

    PacmanProcessResult process;
    bool freshQueryComplete = false;
    bool cachedQueryUsed = false;
    bool noFreshUpdates = false;
    QString freshQueryError;
    std::unique_ptr<QLockFile> databaseLock;
    if (uses_default_runner_) {
        if (ensure_private_database_parent(checkupdates_database_path_, freshQueryError)) {
            databaseLock = std::make_unique<QLockFile>(
                checkupdates_database_path_ + QStringLiteral(".lock"));
            if (!databaseLock->tryLock(0)) {
                freshQueryError = QStringLiteral("checkupdates isolated database is locked by another query");
                databaseLock.reset();
            }
        }
    }
    if (freshQueryError.isEmpty()) {
        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        process = runner_(QStringLiteral("checkupdates"), upgradeArguments,
                          timeout_ms_, max_output_bytes_);
        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        noFreshUpdates = process.started && !process.timed_out
            && !process.output_truncated && process.normal_exit && process.exit_code == 2
            && process.std_out.trimmed().isEmpty();
        freshQueryComplete = noFreshUpdates || (process.started && !process.timed_out
            && !process.output_truncated && process.normal_exit && process.exit_code == 0);
        if (!freshQueryComplete) {
            const bool malformed = process.output_truncated
                || (process.started && process.normal_exit && process.exit_code == 2
                    && !process.std_out.trimmed().isEmpty());
            freshQueryError = !process.started
                ? QStringLiteral("checkupdates process could not be started")
                : process.timed_out
                    ? QStringLiteral("checkupdates isolated sync and query exceeded the configured timeout")
                    : process.output_truncated
                        ? QStringLiteral("checkupdates output exceeded the configured byte limit")
                        : !process.normal_exit
                            ? QStringLiteral("checkupdates did not exit normally")
                            : process.exit_code == 2
                                ? QStringLiteral("checkupdates no-update exit returned unexpected output")
                                : QStringLiteral("checkupdates exited with status %1")
                                    .arg(process.exit_code);
            if (malformed)
                freshQueryError.prepend(QStringLiteral("malformed data: "));
        }
    }

    // A distribution repository is not the software's own source; packages the
    // distribution does not carry are resolved against the AUR, which is where
    // those projects actually publish their version and home page.
    const auto resolveUpstream = [&]() {
        // A distribution repository is not the software's own source. Packages the
        // distribution does not carry (AUR / locally built) get their version and
        // upstream URL from the AUR RPC, which is where those projects actually live.
        if (aur_fetcher_) {
            std::unordered_set<std::string> foreignPackages;
            const PacmanProcessResult foreignProcess = runner_(QStringLiteral("pacman"),
                {QStringLiteral("-Qm"), QStringLiteral("--quiet")},
                timeout_ms_, max_output_bytes_);
            const bool foreignComplete = !cancellationRequested() && foreignProcess.started
                && !foreignProcess.timed_out && !foreignProcess.output_truncated
                && foreignProcess.normal_exit && foreignProcess.exit_code == 0
                && parse_foreign_package_list(foreignProcess.std_out, foreignPackages);
            std::vector<const InstalledInstance *> upstreamTargets;
            if (foreignComplete) {
                for (const auto &row : byPackage) {
                    if (!foreignPackages.count(row.first) || row.second.size() != 1)
                        continue;
                    const InstalledInstance &instance = *row.second.front();
                    if (candidateIds.count(instance.instance_id.value))
                        continue;
                    upstreamTargets.push_back(&instance);
                }
            }
            std::unordered_map<std::string, AurPackageInfo> upstream;
            for (std::size_t offset = 0; offset < upstreamTargets.size(); offset += 100) {
                if (cancellationRequested())
                    break;
                QStringList batch;
                for (std::size_t index = offset;
                     index < std::min(upstreamTargets.size(), offset + 100); ++index)
                    batch << QString::fromStdString(upstreamTargets[index]->software_id.value);
                bool batchValid = false;
                const std::vector<AurPackageInfo> infos =
                    parse_aur_rpc(aur_fetcher_(batch, timeout_ms_), batchValid);
                if (!batchValid)
                    continue;
                for (const AurPackageInfo &info : infos)
                    upstream[info.name] = info;
            }
            for (const InstalledInstance *instance : upstreamTargets) {
                const auto entry = upstream.find(instance->software_id.value);
                if (entry == upstream.end())
                    continue;
                UpdateSourceEvidence evidence;
                evidence.source_name = "aur";
                evidence.channel = "aur";
                evidence.source_uri = "https://aur.archlinux.org/packages/" + entry->first;
                evidence.checked_at_utc = checkedAt;
                evidence.metadata_cached = std::optional<bool>(false);
                evidence.installation_scope = instance->identity.scope;
                evidence.installation_root = instance->identity.install_root;
                evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
                const int order = alpm_pkg_vercmp(entry->second.version.c_str(),
                    instance->version.descriptor.raw.c_str());
                if (order > 0) {
                    UpdateCandidate candidate;
                    candidate.software_id = instance->software_id;
                    candidate.instance_id = instance->instance_id;
                    candidate.version.descriptor.manager = "pacman";
                    candidate.version.descriptor.raw = entry->second.version;
                    candidate.version.descriptor.scheme =
                        version_id_001::VersionScheme::opaque;
                    candidate.source_evidence = evidence;
                    // Channel alone does not establish risk (recorded test semantic):
                    // AUR lookups stay unknown until stronger evidence exists.
                    candidate.risk = UpdateRisk::unknown;
                    candidateIds.insert(instance->instance_id.value);
                    result.candidates.push_back(std::move(candidate));
                } else {
                    result.update_checks.push_back({instance->instance_id,
                        UpdateCheckStatus::no_candidate, std::move(evidence),
                        UpdateCheckReason::unspecified,
                        "Published AUR version does not exceed the installed version: "
                            + entry->second.version});
                    candidateIds.insert(instance->instance_id.value);
                }
            }
        }
    };

    if (noFreshUpdates) {
        // pacman-contrib's checkupdates discards the isolated query's stderr
        // (`pacman -Qu --dbpath "$CHECKUPDATES_DB" 2> /dev/null`), so its
        // documented exit 2 cannot distinguish a genuine no-update state from a
        // silently failed isolated query (for example a leftover db.lck or an
        // unreadable database). Re-run the identical isolated query here with
        // stderr captured and accept the no-update verdict only when it
        // reproduces cleanly; otherwise surface the evidence instead of
        // reporting a false "no updates" for every installed package.
        const PacmanProcessResult verify = runner_(QStringLiteral("pacman"),
            {QStringLiteral("-Qu"), QStringLiteral("--color"), QStringLiteral("never"),
             QStringLiteral("--dbpath"), checkupdates_database_path_},
            timeout_ms_, max_output_bytes_);
        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        const bool verifyRan = verify.started && !verify.timed_out
            && !verify.output_truncated && verify.normal_exit;
        const bool verifyStderrClean = verify.std_err.trimmed().isEmpty();
        const bool verifyNoUpdates = verifyRan && verifyStderrClean
            && verify.std_out.trimmed().isEmpty()
            && (verify.exit_code == 0 || verify.exit_code == 1 || verify.exit_code == 2);
        const bool verifyRows = verifyRan && verifyStderrClean
            && verify.exit_code == 0 && !verify.std_out.trimmed().isEmpty();
        if (verifyNoUpdates) {
            resolveUpstream();
            addUnresolvedChecks(true, false);
            return result;
        }
        if (verifyRows) {
            // The script's empty result contradicts its own isolated database;
            // trust the direct query (clean exit, no stderr) so real candidates
            // are not lost, and keep the discrepancy visible in diagnostics.
            add_error(result, SourceErrorCode::inconsistent_snapshot,
                      "checkupdates exited 2 with empty output while the isolated -Qu query returned rows; verification rows are used");
            process = verify;
            freshQueryComplete = true;
        } else {
            const QStringList syncFiles = QDir(checkupdates_database_path_
                + QStringLiteral("/sync")).entryList(QDir::Files, QDir::Name);
            QString detail = QStringLiteral(
                "checkupdates empty no-update result failed isolated verification: "
                "verify exit=%1 stderr=%2 isolated_sync=[%3]")
                .arg(verifyRan ? verify.exit_code : -1)
                .arg(verifyRan
                    ? verify.std_err.left(300)
                    : QStringLiteral("process did not run cleanly"))
                .arg(syncFiles.join(QLatin1Char(' ')));
            add_error(result, SourceErrorCode::unavailable,
                      detail.toStdString(), true);
            resolveUpstream();
            addUnresolvedChecks(false, false);
            return result;
        }
    }

    if (!freshQueryComplete) {
        const bool malformedFreshOutput = freshQueryError.startsWith(QStringLiteral("malformed data:"));
        add_error(result, malformedFreshOutput ? SourceErrorCode::malformed_data
                                                : SourceErrorCode::unavailable,
                  freshQueryError.isEmpty() ? "checkupdates fresh query did not complete"
                                            : freshQueryError.toStdString(),
                  !malformedFreshOutput);

        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        const PacmanProcessResult cachedProcess = runner_(QStringLiteral("pacman"),
            cachedUpgradeArguments, timeout_ms_, max_output_bytes_);
        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        if (!cachedProcess.started || cachedProcess.timed_out || cachedProcess.output_truncated
            || !cachedProcess.normal_exit || cachedProcess.exit_code != 0) {
            const bool malformed = cachedProcess.output_truncated;
            add_error(result, malformed ? SourceErrorCode::malformed_data
                                        : SourceErrorCode::unavailable,
                      !cachedProcess.started
                          ? "pacman cached -Qu query could not be started"
                          : cachedProcess.timed_out
                              ? "pacman cached -Qu query exceeded the configured timeout"
                              : cachedProcess.output_truncated
                                  ? "pacman cached -Qu output exceeded the configured byte limit"
                                  : !cachedProcess.normal_exit
                                      ? "pacman cached -Qu query did not exit normally"
                                      : "pacman cached -Qu exited with status "
                                          + std::to_string(cachedProcess.exit_code),
                      !malformed);
            resolveUpstream();
            addUnresolvedChecks(false, true);
            return result;
        }
        process = cachedProcess;
        cachedQueryUsed = true;
    }

    std::vector<UpgradeLine> upgrades;
    std::unordered_map<std::string, std::size_t> lineCounts;
    bool candidateRowsComplete = true;
    const QStringList lines = process.std_out.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.trimmed().isEmpty())
            continue;
        UpgradeLine upgrade;
        if (!parse_upgrade_line(line, upgrade)) {
            add_error(result, SourceErrorCode::malformed_data,
                      "checkupdates returned an unrecognized upgrade line");
            candidateRowsComplete = false;
            continue;
        }
        ++lineCounts[upgrade.package];
        upgrades.push_back(std::move(upgrade));
    }

    struct PendingUpgrade {
        UpgradeLine upgrade;
        const InstalledInstance *instance = nullptr;
    };
    std::vector<PendingUpgrade> pending;
    std::unordered_set<std::string> packagesNeedingSource;
    for (const UpgradeLine &upgrade : upgrades) {
        if (lineCounts[upgrade.package] != 1) {
            add_error(result, SourceErrorCode::duplicate_identity,
                      "pacman -Qu returned duplicate candidate rows for package: " + upgrade.package);
            candidateRowsComplete = false;
            continue;
        }
        const auto installed = byPackage.find(upgrade.package);
        if (installed == byPackage.end() || installed->second.size() != 1) {
            add_error(result, SourceErrorCode::unmatched_candidate,
                      "pacman candidate does not map to exactly one installed instance: "
                          + upgrade.package);
            candidateRowsComplete = false;
            continue;
        }
        const InstalledInstance &instance = *installed->second.front();
        observedCandidateIds.insert(instance.instance_id.value);
        if (nativeQueryComplete && !nativePackages.contains(upgrade.package)) {
            add_error(result, SourceErrorCode::inconsistent_snapshot,
                      "pacman -Qu candidate is absent from the native package query: "
                          + upgrade.package);
            result.update_checks.push_back({instance.instance_id,
                UpdateCheckStatus::unavailable,
                sourceEvidence(instance, {}, cachedQueryUsed)});
            continue;
        }
        if (instance.version.descriptor.raw != upgrade.installed_version) {
            add_error(result, SourceErrorCode::inconsistent_snapshot,
                      "pacman candidate current version does not match the installed snapshot: "
                          + upgrade.package);
            result.update_checks.push_back({instance.instance_id,
                UpdateCheckStatus::unavailable,
                sourceEvidence(instance, {}, cachedQueryUsed)});
            continue;
        }

        pending.push_back({upgrade, &instance});
        if (upgrade.repository.empty())
            packagesNeedingSource.insert(upgrade.package);
    }

    SyncPackageIndex resolvedSources;
    bool sourceQueryValid = true;
    if (!packagesNeedingSource.empty()) {
        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        QStringList arguments{QStringLiteral("-Si")};
        if (!cachedQueryUsed) {
            arguments << QStringLiteral("--dbpath") << checkupdates_database_path_;
        }
        arguments << QStringLiteral("--");
        std::vector<std::string> sortedPackages(packagesNeedingSource.begin(),
                                                packagesNeedingSource.end());
        std::sort(sortedPackages.begin(), sortedPackages.end());
        for (const std::string &package : sortedPackages)
            arguments << QString::fromStdString(package);

        const PacmanProcessResult sourceProcess = runner_(QStringLiteral("pacman"), arguments,
                                                          timeout_ms_, max_output_bytes_);
        if (cancellationRequested()) {
            markCancelled();
            return result;
        }
        if (!sourceProcess.started || sourceProcess.timed_out || sourceProcess.output_truncated
            || !sourceProcess.normal_exit || sourceProcess.exit_code != 0) {
            sourceQueryValid = false;
            const bool malformed = sourceProcess.output_truncated;
            add_error(result, malformed ? SourceErrorCode::malformed_data
                                        : SourceErrorCode::unavailable,
                      !sourceProcess.started
                          ? "pacman -Si repository resolution could not be started"
                          : sourceProcess.timed_out
                              ? "pacman -Si repository resolution exceeded the configured timeout"
                              : sourceProcess.output_truncated
                                  ? "pacman -Si repository output exceeded the configured byte limit"
                                  : !sourceProcess.normal_exit
                                      ? "pacman -Si repository resolution did not exit normally"
                                      : "pacman -Si repository resolution exited with status "
                                          + std::to_string(sourceProcess.exit_code),
                      !malformed);
        } else {
            resolvedSources = parse_sync_package_info(sourceProcess.std_out, sourceQueryValid);
            if (!sourceQueryValid)
                add_error(result, SourceErrorCode::malformed_data,
                          "pacman -Si returned duplicate or incomplete repository records");
        }
    }

    for (const PendingUpgrade &entry : pending) {
        const UpgradeLine &upgrade = entry.upgrade;
        const InstalledInstance &instance = *entry.instance;
        std::string repository = upgrade.repository;
        std::string upstreamUrl;
        if (repository.empty()) {
            const auto source = resolvedSources.find(upgrade.package);
            bool matched = false;
            if (sourceQueryValid && source != resolvedSources.end()) {
                for (const SyncPackageInfo &info : source->second) {
                    if (info.version != upgrade.candidate_version)
                        continue;
                    repository = info.repository;
                    upstreamUrl = info.url;
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                add_error(result, sourceQueryValid ? SourceErrorCode::inconsistent_snapshot
                                                   : SourceErrorCode::unavailable,
                          "pacman candidate has no repository matching its observed version: "
                              + upgrade.package);
                result.update_checks.push_back({instance.instance_id,
                    UpdateCheckStatus::unavailable,
                    sourceEvidence(instance, {}, cachedQueryUsed)});
                continue;
            }
        }

        UpdateCandidate candidate;
        candidate.software_id = instance.software_id;
        candidate.instance_id = instance.instance_id;
        candidate.version.descriptor.manager = "pacman";
        candidate.version.descriptor.raw = upgrade.candidate_version;
        candidate.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
        candidate.source_evidence = sourceEvidence(instance, repository, cachedQueryUsed);
        // The package's own upstream URL is evidence of where the software comes
        // from, independent of whether the distribution repository carries it.
        if (!upstreamUrl.empty())
            candidate.source_evidence.source_uri = upstreamUrl;
        candidate.risk = is_official_arch_repository(repository)
            ? UpdateRisk::low
            : UpdateRisk::medium;
        candidateIds.insert(instance.instance_id.value);
        result.candidates.push_back(std::move(candidate));
    }

    resolveUpstream();
    addUnresolvedChecks(candidateRowsComplete, cachedQueryUsed);
    if (cancellationRequested())
        markCancelled();
    return result;
}

std::vector<ecosystem::core::InstalledRiskAssessment>
PacmanCandidateAdapter::assess_installed_risks(
    const ecosystem::core::ScanSnapshot &installed_snapshot) const
{
    using namespace ecosystem::core;

    std::vector<InstalledRiskAssessment> assessments;
    if (installed_snapshot.instances.empty())
        return assessments;

    const PacmanProcessResult nativeProcess = runner_(QStringLiteral("pacman"),
        nativePackageArguments, timeout_ms_, max_output_bytes_);
    if (!nativeProcess.started || nativeProcess.timed_out || nativeProcess.output_truncated
        || !nativeProcess.normal_exit || nativeProcess.exit_code != 0)
        return assessments;
    std::unordered_set<std::string> nativePackages;
    if (!parse_native_package_list(nativeProcess.std_out, nativePackages))
        return assessments;

    std::vector<std::string> packages;
    for (const InstalledInstance &instance : installed_snapshot.instances) {
        if (instance.instance_id.value.empty() || instance.software_id.value.empty())
            continue;
        if (nativePackages.count(instance.software_id.value) == 0)
            continue;
        packages.push_back(instance.software_id.value);
    }
    if (packages.empty())
        return assessments;
    std::sort(packages.begin(), packages.end());
    packages.erase(std::unique(packages.begin(), packages.end()), packages.end());

    QStringList arguments{QStringLiteral("-Si"), QStringLiteral("--")};
    for (const std::string &package : packages)
        arguments << QString::fromStdString(package);
    // A full desktop inventory prints roughly 750 bytes per package, which
    // exceeds the default query bound; this read-only lookup gets its own.
    const int outputLimit = std::max(max_output_bytes_, 8 * 1024 * 1024);
    const PacmanProcessResult sourceProcess = runner_(QStringLiteral("pacman"), arguments,
                                                      timeout_ms_, outputLimit);
    if (!sourceProcess.started || sourceProcess.timed_out || sourceProcess.output_truncated
        || !sourceProcess.normal_exit
        || (sourceProcess.exit_code != 0 && sourceProcess.exit_code != 1))
        return assessments;
    bool valid = true;
    const SyncPackageIndex index = parse_sync_package_info(sourceProcess.std_out, valid);
    if (!valid || index.empty())
        return assessments;

    assessments.reserve(installed_snapshot.instances.size());
    for (const InstalledInstance &instance : installed_snapshot.instances) {
        if (instance.instance_id.value.empty() || instance.software_id.value.empty())
            continue;
        if (nativePackages.count(instance.software_id.value) == 0)
            continue;
        const auto found = index.find(instance.software_id.value);
        if (found == index.end())
            continue;
        bool matchedInstalledVersion = false;
        bool officialOnly = true;
        std::string repository;
        for (const SyncPackageInfo &info : found->second) {
            if (info.version != instance.version.descriptor.raw)
                continue;
            matchedInstalledVersion = true;
            if (repository.empty())
                repository = info.repository;
            if (!is_official_arch_repository(info.repository))
                officialOnly = false;
        }
        if (!matchedInstalledVersion) {
            for (const SyncPackageInfo &info : found->second) {
                if (repository.empty())
                    repository = info.repository;
                if (!is_official_arch_repository(info.repository))
                    officialOnly = false;
            }
        }
        InstalledRiskAssessment assessment;
        assessment.instance_id = instance.instance_id;
        assessment.risk = officialOnly ? UpdateRisk::low : UpdateRisk::medium;
        assessment.source_repository = repository;
        assessments.push_back(std::move(assessment));
    }
    return assessments;
}

} // namespace ecosystem::inventory::pacman
