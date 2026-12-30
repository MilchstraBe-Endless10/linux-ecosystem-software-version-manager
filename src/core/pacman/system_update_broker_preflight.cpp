#include "system_update_broker.hpp"

#include "pacman_candidate_adapter.hpp"
#include "pacman_core_snapshot_adapter.hpp"
#include "pacman_inventory_adapter.hpp"
#include "pacman_trusted_paths.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>

#include <unistd.h>

namespace ecosystem::inventory::pacman {
namespace {

constexpr auto kPacman = "/usr/bin/pacman";
constexpr auto kPacmanConf = "/usr/bin/pacman-conf";
constexpr auto kCheckupdates = "/usr/bin/checkupdates";
constexpr auto kPacmanConfig = "/etc/pacman.conf";
constexpr qsizetype kMaximumQueryOutput = 1024 * 1024;

QString status_name(PreflightCheckStatus status)
{
    switch (status) {
    case PreflightCheckStatus::passed: return QStringLiteral("passed");
    case PreflightCheckStatus::blocked: return QStringLiteral("blocked");
    case PreflightCheckStatus::unknown: return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

PacmanProcessResult run_fixed_query(const QString &program,
                                    const QStringList &arguments,
                                    const QString &checkupdatesDatabasePath,
                                    int timeoutMs = 30000)
{
    PacmanProcessResult result;
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    environment.insert(QStringLiteral("HOME"), QStringLiteral("/root"));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("CHECKUPDATES_DB"), checkupdatesDatabasePath);
    process.setProcessEnvironment(environment);

    QByteArray standardOutput;
    QByteArray standardError;
    const auto drain = [&] {
        const QByteArray out = process.readAllStandardOutput();
        const QByteArray err = process.readAllStandardError();
        const qsizetype remaining = kMaximumQueryOutput
            - standardOutput.size() - standardError.size();
        if (out.size() + err.size() > remaining) {
            result.output_truncated = true;
            return;
        }
        standardOutput.append(out);
        standardError.append(err);
    };

    process.start();
    if (!process.waitForStarted(3000)) {
        result.std_err = process.errorString();
        return result;
    }
    result.started = true;
    QElapsedTimer timer;
    timer.start();
    while (process.state() != QProcess::NotRunning) {
        if (timer.elapsed() >= timeoutMs) {
            result.timed_out = true;
            process.kill();
            process.waitForFinished(1000);
            break;
        }
        process.waitForReadyRead(100);
        drain();
        if (result.output_truncated) {
            process.kill();
            process.waitForFinished(1000);
            break;
        }
    }
    drain();
    result.std_out = QString::fromUtf8(standardOutput);
    result.std_err = QString::fromUtf8(standardError);
    if (!result.timed_out && !result.output_truncated
        && process.exitStatus() == QProcess::NormalExit) {
        result.normal_exit = true;
        result.exit_code = process.exitCode();
    }
    return result;
}

std::optional<QString> query_pacman_config(const QString &directive, QString *error)
{
    const PacmanProcessResult result = run_fixed_query(
        QString::fromLatin1(kPacmanConf),
        {QStringLiteral("--config"), QString::fromLatin1(kPacmanConfig), directive}, {});
    if (!result.started || result.timed_out || result.output_truncated
        || !result.normal_exit || result.exit_code != 0) {
        if (error)
            *error = QStringLiteral("受信任 pacman-conf 的 %1 只读查询失败：%2")
                .arg(directive, result.std_err.isEmpty()
                    ? QStringLiteral("退出码 %1").arg(result.exit_code)
                    : result.std_err.trimmed());
        return std::nullopt;
    }
    const QString value = result.std_out.trimmed();
    if (value.isEmpty() || value.contains(QLatin1Char('\n'))
        || value.contains(QLatin1Char('\r'))) {
        if (error)
            *error = QStringLiteral("pacman-conf 的 %1 返回空值或多行结果").arg(directive);
        return std::nullopt;
    }
    return value;
}

std::optional<QString> effective_database_directory(QString root, QString databasePath)
{
    root = QDir::cleanPath(root.trimmed());
    databasePath = QDir::cleanPath(databasePath.trimmed());
    if (!QDir::isAbsolutePath(root) || root.isEmpty() || databasePath.isEmpty())
        return std::nullopt;
    const QString relative = QDir::isAbsolutePath(databasePath)
        ? databasePath.mid(1) : databasePath;
    const QString effective = QDir::cleanPath(QDir(root).filePath(relative));
    const QString boundary = root == QStringLiteral("/")
        ? root : root + QLatin1Char('/');
    if (!QDir::isAbsolutePath(effective)
        || (root != QStringLiteral("/") && effective != root
            && !effective.startsWith(boundary)))
        return std::nullopt;
    return effective;
}

std::optional<bool> database_lock_present(const QString &databaseDirectory,
                                         QString *lockPath, QString *error)
{
    if (!trusted_root_directory(databaseDirectory)) {
        if (error)
            *error = QStringLiteral("有效 DBPath 不存在、不可遍历、不是 root 所有或路径不规范：%1")
                .arg(databaseDirectory);
        return std::nullopt;
    }
    const QString path = QDir(databaseDirectory).filePath(QStringLiteral("db.lck"));
    if (lockPath)
        *lockPath = path;
    const QFileInfo lock(path);
    return lock.exists() || lock.isSymLink();
}

std::optional<bool> transaction_process_present(QString *error)
{
    const QDir proc(QStringLiteral("/proc"));
    if (!proc.isReadable()) {
        if (error)
            *error = QStringLiteral("/proc 不可读取");
        return std::nullopt;
    }
    const QRegularExpression pidPattern(QStringLiteral("^[0-9]+$"));
    const QStringList entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                               QDir::Name);
    for (const QString &entry : entries) {
        if (!pidPattern.match(entry).hasMatch())
            continue;
        const QString processDirectory = proc.filePath(entry);
        QFile comm(proc.filePath(entry + QStringLiteral("/comm")));
        if (!comm.open(QIODevice::ReadOnly)) {
            if (!QFileInfo::exists(processDirectory))
                continue;
            if (error)
                *error = QStringLiteral("无法读取进程 %1 的 comm；活动事务状态未知").arg(entry);
            return std::nullopt;
        }
        const QByteArray name = comm.readLine().trimmed();
        if (comm.error() != QFileDevice::NoError) {
            if (error)
                *error = QStringLiteral("读取进程 %1 的 comm 时发生 I/O 错误").arg(entry);
            return std::nullopt;
        }
        if (name == QByteArrayLiteral("pacman")
            || name == QByteArrayLiteral("checkupdates")
            || name == QByteArrayLiteral("omarchy")
            || name == QByteArrayLiteral("omarchy-update"))
            return true;
    }
    return false;
}

QString read_distro_id()
{
    const QString path = QStringLiteral("/etc/os-release");
    if (!trusted_root_regular_file(path, false))
        return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QByteArray bytes = file.read(1024 * 1024 + 1);
    if (bytes.size() > 1024 * 1024)
        return {};
    for (const QString &line : QString::fromUtf8(bytes).split(QLatin1Char('\n'))) {
        if (!line.startsWith(QStringLiteral("ID=")))
            continue;
        QString id = line.mid(3).trimmed();
        if (id.size() >= 2 && id.front() == QLatin1Char('"')
            && id.back() == QLatin1Char('"'))
            id = id.mid(1, id.size() - 2);
        return id;
    }
    return {};
}

std::optional<QByteArray> read_bounded_root_file(const QString &path, qsizetype maximum)
{
    if (!trusted_root_regular_file(path, false))
        return std::nullopt;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QByteArray bytes = file.read(maximum + 1);
    if (bytes.size() > maximum || !file.atEnd())
        return std::nullopt;
    return bytes;
}

QString channel_in_file(const QString &path, bool mirrorList)
{
    const auto bytes = read_bounded_root_file(path, 1024 * 1024);
    if (!bytes)
        return {};
    const QList<QPair<QByteArray, QString>> known{
        {mirrorList ? QByteArrayLiteral("https://stable-mirror.omarchy.org/")
                    : QByteArrayLiteral("https://pkgs.omarchy.org/stable/"), QStringLiteral("stable")},
        {mirrorList ? QByteArrayLiteral("https://rc-mirror.omarchy.org/")
                    : QByteArrayLiteral("https://pkgs.omarchy.org/rc/"), QStringLiteral("rc")},
        {mirrorList ? QByteArrayLiteral("https://mirror.omarchy.org/")
                    : QByteArrayLiteral("https://pkgs.omarchy.org/edge/"), QStringLiteral("edge")}
    };
    for (const auto &entry : known) {
        if (bytes->contains(entry.first))
            return entry.second;
    }
    return QStringLiteral("unknown");
}

void inspect_update_route(SystemUpdatePreflightFacts &facts)
{
    const QString launcher = QStringLiteral("/usr/bin/omarchy");
    const QString updater = QStringLiteral("/usr/share/omarchy/bin/omarchy-update");
    const QString updaterTarget = QStringLiteral("/usr/bin/omarchy-update");
    const QString lockHelper = QStringLiteral("/usr/bin/omarchy-update-lock");
    const QString spaceHelper = QStringLiteral("/usr/bin/omarchy-update-requires-free-space");
    const bool anyOmarchyPath = QFileInfo::exists(launcher) || QFileInfo::exists(updater)
        || QFileInfo::exists(lockHelper);
    if (!anyOmarchyPath && read_distro_id() == QStringLiteral("arch")) {
        facts.omarchy_route_available = false;
        facts.pure_arch_route_identified = true;
        facts.update_route = SystemUpdateRoute::pacman_full_system;
        facts.update_route_program = kPacman;
        facts.update_route_detail = "由 /etc/os-release 的 ID=arch 识别为纯 Arch；未发现 Omarchy 更新入口。";
        return;
    }
    if (!anyOmarchyPath) {
        facts.update_route_detail = "发行版或 Omarchy 更新入口无法唯一识别；未推测事务路由。";
        return;
    }

    const auto launcherBytes = read_bounded_root_file(launcher, 65536);
    const auto updaterBytes = read_bounded_root_file(updaterTarget, 65536);
    const auto lockBytes = read_bounded_root_file(lockHelper, 65536);
    if (!trusted_root_regular_file(launcher, true)
        || !trusted_root_symlink_to_file(updater, updaterTarget, true)
        || !trusted_root_regular_file(lockHelper, true) || !launcherBytes || !updaterBytes
        || !lockBytes || !launcherBytes->contains("register_command")
        || !updaterBytes->contains("omarchy:summary=Update Omarchy and system packages")
        || !updaterBytes->contains("omarchy:requires-sudo=true")
        || !updaterBytes->contains("omarchy-update-lock held")
        || !updaterBytes->contains("omarchy-update-lock run")
        || !updaterBytes->contains("omarchy-update-confirm")
        || !updaterBytes->contains("omarchy-migrate")
        || !updaterBytes->contains("omarchy-update-restart")
        || !lockBytes->contains("flock -n \"$OMARCHY_UPDATE_LOCK_FD\"")) {
        facts.update_route_detail = "Omarchy 调用链未能按固定 root-owned launcher/updater/锁助手核实；保持未知。";
        return;
    }
    facts.omarchy_route_available = true;
    facts.update_route = SystemUpdateRoute::omarchy_standard;
    facts.update_route_program = updaterTarget.toStdString();
    facts.update_route_detail = "已读取并校验固定 Omarchy launcher、updater 与锁助手；未调用更新命令。";
    facts.interactive_stages_known = true;
    facts.interactive_stages_present = true;
    facts.interactive_stages_detail =
        "Omarchy updater 声明确认、迁移和重启阶段；需要人工处理，Broker 不自动确认。";

    const QString mirrorChannel = channel_in_file(
        QStringLiteral("/etc/pacman.d/mirrorlist"), true);
    const QString packageChannel = channel_in_file(QString::fromLatin1(kPacmanConfig), false);
    if (!mirrorChannel.isEmpty() && !packageChannel.isEmpty()
        && mirrorChannel != QStringLiteral("unknown")
        && packageChannel != QStringLiteral("unknown")) {
        facts.omarchy_channel_consistent = mirrorChannel == packageChannel;
        facts.omarchy_channel_detail = QStringLiteral("Omarchy 镜像通道 %1，pacman 仓库通道 %2。")
            .arg(mirrorChannel, packageChannel).toStdString();
    } else {
        facts.omarchy_channel_detail = "无法从当前 root-owned mirrorlist 与 pacman 配置唯一确认 Omarchy 通道。";
    }
    facts.disk_space_policy_detail = "Broker 未执行 Omarchy 空间 helper；当前阈值和实际条件保持未知。";
    facts.omarchy_lock_error = "Broker 未能将调用用户的 runtime 锁 inode 与 /proc/locks 重新核对；保持未知。";
    Q_UNUSED(spaceHelper)
}

PacmanProcessRunner broker_candidate_runner(const QString &databasePath)
{
    return [databasePath](const QString &requestedProgram, const QStringList &arguments,
                          int, int) {
        const QString pacman = QString::fromLatin1(kPacman);
        const QString checkupdates = QString::fromLatin1(kCheckupdates);
        bool permitted = false;
        QString program;
        static const QRegularExpression packageName(QStringLiteral("^[A-Za-z0-9@._+:-]+$"));
        if (requestedProgram == QStringLiteral("pacman")) {
            program = pacman;
            if (arguments == QStringList{QStringLiteral("-Qn"), QStringLiteral("--quiet")}) {
                permitted = true;
            } else if (arguments.size() >= 5
                       && arguments.at(0) == QStringLiteral("-Si")
                       && arguments.at(1) == QStringLiteral("--dbpath")
                       && QDir::cleanPath(arguments.at(2)) == QDir::cleanPath(databasePath)
                       && arguments.at(3) == QStringLiteral("--")) {
                permitted = std::all_of(arguments.cbegin() + 4, arguments.cend(),
                    [](const QString &name) {
                        return packageName.match(name).hasMatch();
                    });
            }
            // Cached system -Qu fallback is intentionally rejected.
        } else if (requestedProgram == QStringLiteral("checkupdates")
                   && arguments == QStringList{QStringLiteral("--nocolor")}) {
            program = checkupdates;
            permitted = true;
        }
        if (!permitted || !trusted_root_regular_file(program, true)) {
            PacmanProcessResult denied;
            denied.std_err = QStringLiteral("Broker 只允许固定 root-owned pacman/checkupdates 只读查询 argv");
            return denied;
        }
        return run_fixed_query(program, arguments, databasePath);
    };
}

SystemUpdateBrokerPreflight finalize_preflight(
    const SystemUpdateBrokerRequest &request, SystemUpdateBrokerPreflight result,
    const QJsonArray &sourceEvidence = {})
{
    if (result.checked_at_utc.isEmpty())
        result.checked_at_utc = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QJsonArray checkRows;
    for (const QString &line : result.detail.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        checkRows.append(line);
    const QJsonObject evidence{
        {QStringLiteral("requestId"), request.request_id},
        {QStringLiteral("callerUid"), static_cast<int>(request.caller_uid)},
        {QStringLiteral("runId"), request.run_id},
        {QStringLiteral("requestedPlanFingerprint"), request.plan_fingerprint},
        {QStringLiteral("preflightIdCorrelation"), request.preflight_id},
        {QStringLiteral("route"), request.route},
        {QStringLiteral("checkedAtUtc"), result.checked_at_utc},
        {QStringLiteral("status"), status_name(result.status)},
        {QStringLiteral("blockedCount"), static_cast<int>(result.blocked_count)},
        {QStringLiteral("unknownCount"), static_cast<int>(result.unknown_count)},
        {QStringLiteral("checks"), checkRows},
        {QStringLiteral("sourceEvidence"), sourceEvidence}
    };
    result.evidence_digest = QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(evidence).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
    return result;
}

} // namespace

SystemUpdateBrokerPreflight verify_system_update_broker_evidence(
    const SystemUpdateBrokerRequest &request,
    const ecosystem::core::CoreSnapshot &snapshot,
    const SystemUpdatePreflightFacts &facts)
{
    const auto requestedRoute = request.route == QStringLiteral("pacman_full_system")
        ? SystemUpdateRoute::pacman_full_system
        : request.route == QStringLiteral("omarchy_standard")
            ? SystemUpdateRoute::omarchy_standard : SystemUpdateRoute::unknown;
    if (requestedRoute == SystemUpdateRoute::unknown || facts.update_route != requestedRoute) {
        return finalize_preflight(request, {
            PreflightCheckStatus::blocked,
            QStringLiteral("Broker 检测到的当前完整系统路由与请求不一致；拒绝任务。"), 1, 0});
    }

    const std::string actualFingerprint = system_update_plan_fingerprint(
        snapshot, request.run_id.toStdString());
    if (QString::fromStdString(actualFingerprint) != request.plan_fingerprint) {
        return finalize_preflight(request, {
            PreflightCheckStatus::blocked,
            QStringLiteral("Broker 重新读取的 pacman 完整候选集合、版本或当前仓库证据与确认计划不同；确认已失效。"),
            1, 0});
    }

    const SystemUpdatePlan plan = plan_system_update(snapshot);
    const SystemUpdatePreflight report = assess_system_update_preflight(plan, facts);
    SystemUpdateBrokerPreflight result;
    result.blocked_count = report.blocked_count;
    result.unknown_count = report.unknown_count;
    result.status = report.blocked_count > 0 ? PreflightCheckStatus::blocked
        : report.unknown_count > 0 ? PreflightCheckStatus::unknown
                                  : PreflightCheckStatus::passed;
    QStringList details;
    for (const SystemUpdatePreflightCheck &check : report.checks) {
        details.push_back(QStringLiteral("%1=%2: %3")
            .arg(QString::fromStdString(check.id), status_name(check.status),
                 QString::fromStdString(check.detail)));
    }
    result.detail = details.join(QLatin1Char('\n'));

    QJsonArray sourceEvidence;
    for (const ecosystem::core::CoreRecord &record : snapshot.records) {
        if (!record.candidate)
            continue;
        const auto &evidence = record.candidate->source_evidence;
        sourceEvidence.append(QJsonObject{
            {QStringLiteral("instanceId"), QString::fromStdString(record.candidate->instance_id.value)},
            {QStringLiteral("packageId"), QString::fromStdString(record.installed.identity.package_id)},
            {QStringLiteral("installedVersion"), QString::fromStdString(record.installed.version.descriptor.raw)},
            {QStringLiteral("candidateVersion"), QString::fromStdString(record.candidate->version.descriptor.raw)},
            {QStringLiteral("sourceName"), QString::fromStdString(evidence.source_name)},
            {QStringLiteral("sourceUri"), QString::fromStdString(evidence.source_uri)},
            {QStringLiteral("channel"), QString::fromStdString(evidence.channel)},
            {QStringLiteral("checkedAtUtc"), QString::fromStdString(evidence.checked_at_utc)},
            {QStringLiteral("metadataRevision"), QString::fromStdString(evidence.metadata_revision)},
            {QStringLiteral("freshness"), static_cast<int>(evidence.freshness)},
            {QStringLiteral("metadataCached"), evidence.metadata_cached.has_value()
                ? QJsonValue(*evidence.metadata_cached) : QJsonValue(QJsonValue::Undefined)},
            {QStringLiteral("remoteRef"), QString::fromStdString(evidence.remote_ref)},
            {QStringLiteral("installationScope"), QString::fromStdString(evidence.installation_scope)},
            {QStringLiteral("installationRoot"), QString::fromStdString(evidence.installation_root)},
            {QStringLiteral("basis"), static_cast<int>(evidence.basis)},
            {QStringLiteral("configurationKey"), QString::fromStdString(evidence.configuration_key)}
        });
    }
    return finalize_preflight(request, std::move(result), sourceEvidence);
}

SystemUpdateBrokerPreflight production_system_update_broker_preflight(
    const SystemUpdateBrokerRequest &request)
{
    if (::geteuid() != 0)
        return finalize_preflight(request, {
            PreflightCheckStatus::unknown,
            QStringLiteral("系统 Broker 未以 root 身份运行；不能建立可信本地事务视图。"), 0, 1});
    if (!trusted_root_regular_file(QString::fromLatin1(kPacman), true)
        || !trusted_root_regular_file(QString::fromLatin1(kPacmanConf), true)
        || !trusted_root_regular_file(QString::fromLatin1(kPacmanConfig), false)) {
        return finalize_preflight(request, {
            PreflightCheckStatus::unknown,
            QStringLiteral("固定 pacman/pacman-conf 或 /etc/pacman.conf 的 root 身份不可验证。"), 0, 1});
    }

    QString configError;
    const auto rootDir = query_pacman_config(QStringLiteral("RootDir"), &configError);
    const auto databasePath = query_pacman_config(QStringLiteral("DBPath"), &configError);
    if (!rootDir || !databasePath) {
        return finalize_preflight(request, {PreflightCheckStatus::unknown,
            QStringLiteral("无法从当前 pacman 配置复核有效 RootDir/DBPath：%1").arg(configError), 0, 1});
    }
    const auto effectivePath = effective_database_directory(*rootDir, *databasePath);
    if (!effectivePath || *rootDir != QStringLiteral("/")) {
        return finalize_preflight(request, {PreflightCheckStatus::blocked,
            QStringLiteral("当前 pacman RootDir/DBPath 不对应本产品的当前宿主系统事务；拒绝猜测路由。"), 1, 0});
    }

    QString lockPath;
    QString lockError;
    const auto lockPresent = database_lock_present(*effectivePath, &lockPath, &lockError);
    QString processError;
    const auto processPresent = transaction_process_present(&processError);
    QStorageInfo rootStorage(QStringLiteral("/"));

    SystemUpdatePreflightFacts facts;
    facts.pacman_executable_available = true;
    facts.database_lock_path = lockPath.toStdString();
    facts.database_lock_present = lockPresent;
    facts.database_lock_error = lockError.toStdString();
    facts.pacman_process_present = processPresent;
    if (!processPresent)
        facts.update_route_detail = processError.toStdString();
    if (rootStorage.isValid() && rootStorage.isReady() && rootStorage.bytesAvailable() >= 0)
        facts.root_available_bytes = static_cast<std::uint64_t>(rootStorage.bytesAvailable());
    if (request.route == QStringLiteral("pacman_full_system")) {
        facts.omarchy_route_available = false;
        facts.pure_arch_route_identified = true;
        facts.update_route = SystemUpdateRoute::pacman_full_system;
        facts.update_route_program = kPacman;
        facts.update_route_detail =
            "调用方选择 pacman 完整系统事务（pacman -Syu）；Broker 独立复核固定 pacman 程序与完整事务边界。";
        facts.interactive_stages_known = true;
        facts.interactive_stages_present = false;
        facts.interactive_stages_detail =
            "pacman -Syu 完整系统事务；确认提示由界面交互输入处理，无 Omarchy 迁移/重启阶段。";
        const auto spaceHelperBytes = read_bounded_root_file(
            QStringLiteral("/usr/bin/omarchy-update-requires-free-space"), 65536);
        if (spaceHelperBytes) {
            const QRegularExpression formula(QStringLiteral(
                "available_bytes\\s*<\\s*(\\d+)\\s*\\*\\s*1024\\s*\\*\\s*1024\\s*\\*\\s*1024"));
            const QRegularExpressionMatch match =
                formula.match(QString::fromUtf8(*spaceHelperBytes));
            if (match.hasMatch()) {
                bool valid = false;
                const qulonglong gibibytes = match.captured(1).toULongLong(&valid, 10);
                if (valid && gibibytes > 0
                    && gibibytes <= std::numeric_limits<std::uint64_t>::max()
                            / (1024ULL * 1024ULL * 1024ULL)) {
                    facts.omarchy_minimum_free_bytes =
                        static_cast<std::uint64_t>(gibibytes * 1024ULL * 1024ULL * 1024ULL);
                }
            }
        }
    } else {
        inspect_update_route(facts);
    }
    QString routeName;
    if (facts.update_route == SystemUpdateRoute::omarchy_standard)
        routeName = QStringLiteral("omarchy_standard");
    else if (facts.update_route == SystemUpdateRoute::pacman_full_system)
        routeName = QStringLiteral("pacman_full_system");
    if (!routeName.isEmpty()) {
        const SystemUpdateBrokerReadiness readiness = inspect_system_update_broker_readiness(
            routeName, production_system_update_executable_policy(), true,
            static_cast<uint>(::geteuid()));
        facts.task_authorization_available = readiness.task_authorization_available;
        facts.task_authorization_detail = readiness.task_authorization_detail.toStdString();
        facts.privileged_executor_available = readiness.privileged_executor_available;
        facts.privileged_executor_detail = readiness.privileged_executor_detail.toStdString();
    }
    facts.root_snapshot_observed = std::nullopt;
    facts.recovery_detail = "Broker 尚未独立核验可恢复的根快照和完整恢复步骤；保持未知。";
    if (facts.update_route == SystemUpdateRoute::pacman_full_system) {
        const auto logFile = query_pacman_config(QStringLiteral("LogFile"), &configError);
        const auto cacheDir = query_pacman_config(QStringLiteral("CacheDir"), &configError);
        bool logAvailable = false;
        bool cacheAvailable = false;
        if (logFile) {
            const QFileInfo info(*logFile);
            logAvailable = info.isAbsolute() && info.exists() && info.isFile() && info.isReadable();
        }
        if (cacheDir) {
            const QFileInfo info(*cacheDir);
            cacheAvailable = info.isAbsolute() && info.exists() && info.isDir() && info.isReadable();
        }
        facts.installation_log_available = logAvailable;
        facts.package_cache_available = cacheAvailable;
        facts.recovery_artifact_detail = QStringLiteral("LogFile：%1；CacheDir：%2。")
            .arg(logAvailable ? QStringLiteral("可读取") : QStringLiteral("不可读取"),
                 cacheAvailable ? QStringLiteral("可读取") : QStringLiteral("不可读取"))
            .toStdString();
        facts.recovery_detail = (logAvailable || cacheAvailable)
            ? "Broker 已核对 pacman 安装日志或包缓存可读取；无根快照，回滚需人工使用缓存包。"
            : "Broker 未发现可读取的 pacman 安装日志或包缓存；恢复证据不足。";
    }

    QTemporaryDir isolatedCache(QStringLiteral("/tmp/cosmos-pacman-broker-XXXXXX"));
    if (!isolatedCache.isValid() || !trusted_root_directory(isolatedCache.path())) {
        return finalize_preflight(request, {PreflightCheckStatus::unknown,
            QStringLiteral("无法创建仅供 checkupdates 使用的 root-owned 临时数据库目录。"), 0, 1});
    }
    const QString queryDatabasePath = QDir(isolatedCache.path()).filePath(QStringLiteral("db"));
    PacmanInventoryAdapter inventory(rootDir->toStdString(), effectivePath->toStdString());
    const PacmanScanResult inventoryResult = inventory.scan();
    const ecosystem::core::SnapshotInputs inputs{
        "pacman", request.run_id.toStdString(), 1};
    const ecosystem::core::ScanSnapshot installed = to_scan_snapshot(inventoryResult, inputs);
    PacmanCandidateAdapter candidateAdapter(
        broker_candidate_runner(queryDatabasePath), 30000, 1024 * 1024, queryDatabasePath);
    const ecosystem::core::ScanSnapshot candidates =
        candidateAdapter.discover_candidates(installed);
    const ecosystem::core::CoreSnapshot current =
        ecosystem::core::reconcile_snapshots(installed, candidates);

    return verify_system_update_broker_evidence(request, current, facts);
}

} // namespace ecosystem::inventory::pacman
