#include "../model/readonly_query_proxy.hpp"
#include "flatpak_cli_adapter.hpp"
#include "process_path.hpp"

#include "version_id.hpp"

#include <QDir>
#include <QDateTime>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QSettings>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ecosystem::inventory::flatpak_cli {
namespace {

const QStringList flatpakListArguments{
    QStringLiteral("list"),
    QStringLiteral("--app"),
    QStringLiteral("--columns=application,arch,branch,version,origin,installation,active,runtime")
};

std::string trim(const std::string &value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
        return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> split_fields(const std::string &line)
{
    std::vector<std::string> fields;
    // Flatpak list output captured through a pipe is tab-delimited. Non-TSV
    // human table output is intentionally rejected by the caller.
    if (line.find('\t') == std::string::npos)
        return fields;

    std::size_t start = 0;
    for (;;) {
        const auto separator = line.find('\t', start);
        fields.push_back(trim(line.substr(start, separator == std::string::npos
                                                    ? std::string::npos
                                                    : separator - start)));
        if (separator == std::string::npos)
            break;
        start = separator + 1;
    }
    return fields;
}

std::string lower_ascii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool matches_header(const std::vector<std::string> &fields,
                    const std::vector<std::string> &expected)
{
    if (fields.size() < 2 || fields.size() > expected.size())
        return false;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (lower_ascii(fields[i]) != lower_ascii(expected[i]))
            return false;
    }
    return true;
}

bool looks_like_header(const std::vector<std::string> &fields,
                       const std::vector<std::string> &expected)
{
    if (fields.empty())
        return false;
    if (lower_ascii(fields.front()) == lower_ascii(expected.front()))
        return true;
    if (fields.size() < 2 || fields.size() > expected.size())
        return false;
    for (std::size_t i = 1; i < fields.size(); ++i) {
        if (lower_ascii(fields[i]) != lower_ascii(expected[i]))
            return false;
    }
    return true;
}

bool is_commit_id(const std::string &value, std::size_t expected_size)
{
    return value.size() == expected_size
        && std::all_of(value.begin(), value.end(), [](unsigned char c) {
            return std::isxdigit(c) != 0;
        });
}

bool is_safe_flatpak_metadata_value(const std::string &value)
{
    return !value.empty() && value.size() <= 512
        && std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return std::isalnum(character) != 0 || character == '.' || character == '_'
                || character == '-' || character == '/';
        });
}

using PermissionDeclarations = std::map<std::string, std::map<std::string, std::set<std::string>>>;

std::optional<PermissionDeclarations> parse_permission_declarations(const QString &metadata)
{
    if (metadata.isEmpty() || metadata.size() > 1024 * 1024 || metadata.contains(QChar(0)))
        return std::nullopt;

    PermissionDeclarations declarations;
    std::set<std::string> seenGroups;
    std::set<std::string> seenKeys;
    std::string group;
    const QStringList lines = metadata.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))
            || line.startsWith(QLatin1Char(';'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            group = line.mid(1, line.size() - 2).trimmed().toStdString();
            if (group.empty())
                return std::nullopt;
            if ((group == "Context" || group == "Session Bus Policy"
                 || group == "System Bus Policy") && !seenGroups.insert(group).second) {
                return std::nullopt;
            }
            continue;
        }

        const bool contextPermissions = group == "Context";
        const bool busPolicy = group == "Session Bus Policy" || group == "System Bus Policy";
        if (!contextPermissions && !busPolicy)
            continue;

        const qsizetype separator = line.indexOf(QLatin1Char('='));
        if (separator <= 0)
            return std::nullopt;
        const std::string key = line.left(separator).trimmed().toStdString();
        const QString rawValue = line.mid(separator + 1).trimmed();
        if (key.empty() || rawValue.contains(QLatin1Char('\\')))
            return std::nullopt;

        if (contextPermissions
            && key != "shared" && key != "sockets" && key != "devices"
            && key != "features" && key != "filesystems") {
            continue;
        }

        const std::string scopedKey = group + "\x1f" + key;
        if (!seenKeys.insert(scopedKey).second)
            return std::nullopt;
        auto &values = declarations[group][key];
        const QStringList entries = rawValue.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (const QString &entry : entries) {
            const QString normalized = entry.trimmed();
            if (normalized.isEmpty())
                return std::nullopt;
            values.insert(normalized.toStdString());
        }
    }
    return declarations;
}

std::pair<std::size_t, std::size_t> permission_delta_counts(
    const std::map<std::string, std::set<std::string>> &installed,
    const std::map<std::string, std::set<std::string>> &candidate)
{
    std::size_t added = 0;
    std::size_t removed = 0;
    std::set<std::string> keys;
    for (const auto &[key, unused] : installed) {
        Q_UNUSED(unused)
        keys.insert(key);
    }
    for (const auto &[key, unused] : candidate) {
        Q_UNUSED(unused)
        keys.insert(key);
    }
    for (const auto &key : keys) {
        const auto installedIt = installed.find(key);
        const auto candidateIt = candidate.find(key);
        const std::set<std::string> empty;
        const auto &installedValues = installedIt == installed.end() ? empty : installedIt->second;
        const auto &candidateValues = candidateIt == candidate.end() ? empty : candidateIt->second;
        for (const auto &value : candidateValues) {
            if (installedValues.find(value) == installedValues.end())
                ++added;
        }
        for (const auto &value : installedValues) {
            if (candidateValues.find(value) == candidateValues.end())
                ++removed;
        }
    }
    return {added, removed};
}

bool is_flatpak_download_size(const std::string &value)
{
    const std::string display = trim(value);
    if (display.empty() || display.size() > 64)
        return false;

    const auto separator = display.find_first_of(" \t");
    const std::string number = display.substr(0, separator);
    if (number.empty())
        return false;
    bool decimalSeen = false;
    bool digitSeen = false;
    for (const unsigned char character : number) {
        if (character == '.' && !decimalSeen) {
            decimalSeen = true;
            continue;
        }
        if (!std::isdigit(character))
            return false;
        digitSeen = true;
    }
    if (!digitSeen || number.back() == '.')
        return false;

    if (separator == std::string::npos)
        return true;
    const std::string unit = trim(display.substr(separator));
    static const std::unordered_set<std::string> units{
        "B", "bytes", "kB", "MB", "GB", "TB", "PB", "EB",
        "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"
    };
    return units.find(unit) != units.end();
}

bool matches_update_header(const std::vector<std::string> &fields)
{
    const std::vector<std::string> required{
        "Application", "Arch", "Branch", "Version", "Commit"
    };
    if (fields.size() == required.size())
        return matches_header(fields, required);
    if (fields.size() != 7)
        return false;
    if (!std::equal(required.begin(), required.end(), fields.begin(),
            [](const std::string &left, const std::string &right) {
                return lower_ascii(left) == lower_ascii(right);
            }))
        return false;
    const std::string runtime = lower_ascii(fields[5]);
    const std::string download = lower_ascii(fields[6]);
    return runtime == "runtime"
        && (download == "download" || download == "download size"
            || download == "download-size");
}

std::optional<std::string> installation_name_from_cli(const std::string &label)
{
    if (label == "user" || label == "system")
        return label;

    constexpr const char prefix[] = "system (";
    if (label.rfind(prefix, 0) == 0 && label.size() > sizeof(prefix)
        && label.back() == ')') {
        const auto name = label.substr(sizeof(prefix) - 1,
                                       label.size() - sizeof(prefix));
        if (!name.empty())
            return name;
    }
    if (label.find_first_of(" \t\r\n") == std::string::npos)
        return label;
    return std::nullopt;
}

bool is_empty_line(const std::string &line)
{
    return trim(line).empty();
}

ProcessResult run_process(const QString &program, const QStringList &arguments,
                          int timeout_ms, int max_output_bytes)
{
    ProcessResult result;
    if (timeout_ms <= 0 || max_output_bytes <= 0) {
        result.std_err = QStringLiteral("timeout and output limit must be positive");
        return result;
    }

    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    // Keep stdout and stderr as independent buffers. MergedChannels would
    // interleave stderr diagnostics into stdout and corrupt TSV parsing.
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LANGUAGE"), QStringLiteral("C"));
    if (program == QStringLiteral("flatpak")
        && (arguments.value(0) == QStringLiteral("remote-ls") || arguments.value(0) == QStringLiteral("remote-info"))
        && !ecosystem::core::apply_query_proxy(environment)) {
        result.std_err = QStringLiteral("invalid local query proxy setting");
        return result;
    }
    process.setProcessEnvironment(environment);

    if (QStandardPaths::findExecutable(program).isEmpty()
        && !ecosystem::core::program_path_entry_exists(program, environment.value(QStringLiteral("PATH")))) {
        result.executable_missing = true;
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    process.start();
    if (!process.waitForStarted(std::min(timeout_ms, 5000))) {
        result.std_err = process.errorString();
        return result;
    }
    result.started = true;

    QByteArray stdoutData;
    QByteArray stderrData;
    bool outputLimitReached = false;
    qsizetype totalOutput = 0;
    const auto appendCapped = [&](QByteArray &destination, const QByteArray &chunk) {
        if (outputLimitReached || chunk.isEmpty())
            return;
        const qsizetype remaining = max_output_bytes - totalOutput;
        if (chunk.size() > remaining) {
            if (remaining > 0) {
                destination.append(chunk.constData(), remaining);
                totalOutput += remaining;
            }
            outputLimitReached = true;
        } else {
            destination.append(chunk);
            totalOutput += chunk.size();
        }
    };
    const auto drainOutput = [&] {
        appendCapped(stdoutData, process.readAllStandardOutput());
        appendCapped(stderrData, process.readAllStandardError());
    };

    while (process.state() != QProcess::NotRunning) {
        drainOutput();
        if (outputLimitReached) {
            process.kill();
            process.waitForFinished(1000);
            drainOutput();
            result.output_truncated = true;
            break;
        }

        const int remainingMs = timeout_ms - static_cast<int>(timer.elapsed());
        if (remainingMs <= 0) {
            process.kill();
            process.waitForFinished(1000);
            drainOutput();
            result.timed_out = true;
            break;
        }
        // Read from either pipe so a full stderr/stdout buffer cannot stall
        // the child while waiting for the other channel.
        process.waitForReadyRead(std::min(remainingMs, 50));
    }
    drainOutput();

    result.exit_code = process.exitCode();
    result.std_out = QString::fromUtf8(stdoutData);
    result.std_err = QString::fromUtf8(stderrData);
    if (process.exitStatus() == QProcess::CrashExit) {
        if (result.std_err.isEmpty())
            result.std_err = QStringLiteral("flatpak process crashed");
    }
    if (outputLimitReached)
        result.output_truncated = true;
    return result;
}

} // namespace

std::optional<std::string> resolve_flatpak_install_root(
    const std::string &installation,
    const QString &home_directory,
    const QString &xdg_data_home,
    const QString &flatpak_user_dir,
    const QString &flatpak_system_dir,
    const QString &system_installations_directory)
{
    const auto absoluteCleanPath = [](QString path) -> std::optional<std::string> {
        path = path.trimmed();
        if (path.isEmpty() || !QDir::isAbsolutePath(path))
            return std::nullopt;
        return QDir::cleanPath(path).toStdString();
    };

    if (installation == "user") {
        if (!flatpak_user_dir.trimmed().isEmpty())
            return absoluteCleanPath(flatpak_user_dir);

        QString dataHome = xdg_data_home.trimmed();
        if (dataHome.isEmpty()) {
            if (home_directory.trimmed().isEmpty())
                return std::nullopt;
            dataHome = QDir(home_directory).filePath(QStringLiteral(".local/share"));
        }
        if (!QDir::isAbsolutePath(dataHome))
            return std::nullopt;
        return absoluteCleanPath(QDir(dataHome).filePath(QStringLiteral("flatpak")));
    }

    if (installation == "system" || installation == "default") {
        const QString root = flatpak_system_dir.trimmed().isEmpty()
            ? QStringLiteral("/var/lib/flatpak") : flatpak_system_dir;
        return absoluteCleanPath(root);
    }

    const QString name = QString::fromStdString(installation);
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")
        || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || system_installations_directory.trimmed().isEmpty()) {
        return std::nullopt;
    }

    const QString group = QStringLiteral("Installation \"%1\"").arg(name);
    const QDir configDirectory(system_installations_directory);
    const QStringList files = configDirectory.entryList(
        {QStringLiteral("*.conf")}, QDir::Files | QDir::Readable, QDir::Name);
    std::optional<std::string> resolvedRoot;
    for (const QString &fileName : files) {
        QSettings settings(configDirectory.filePath(fileName), QSettings::IniFormat);
        if (!settings.childGroups().contains(group))
            continue;
        settings.beginGroup(group);
        const QString path = settings.value(QStringLiteral("Path")).toString();
        settings.endGroup();
        if (settings.status() != QSettings::NoError)
            return std::nullopt;
        const auto candidate = absoluteCleanPath(path);
        if (!candidate || resolvedRoot)
            return std::nullopt;
        resolvedRoot = candidate;
    }
    return resolvedRoot;
}

std::vector<std::string> enumerate_flatpak_system_installations(
    const QString &directory, std::string &error)
{
    error.clear();
    std::vector<std::string> names;
    QDir dir(directory);
    const QFileInfo info(directory);
    if (!info.exists())
        return names;
    if (!info.isDir() || !dir.isReadable()) {
        error = "flatpak system installations directory is not readable: " +
                directory.toStdString();
        return names;
    }

    const QStringList files = dir.entryList(
        {QStringLiteral("*.conf")}, QDir::Files, QDir::Name);
    std::unordered_set<std::string> seen;
    for (const QString &fileName : files) {
        const QFileInfo configFile(dir.filePath(fileName));
        if (!configFile.isReadable()) {
            if (error.empty())
                error = "flatpak system installation config is not readable: " +
                        fileName.toStdString();
            continue;
        }
        QSettings settings(dir.filePath(fileName), QSettings::IniFormat);
        if (settings.status() != QSettings::NoError) {
            if (error.empty())
            error = "flatpak system installation config is malformed: " +
                    fileName.toStdString();
            continue;
        }
        for (const QString &group : settings.childGroups()) {
            const QString prefix = QStringLiteral("Installation \"");
            const QString suffix = QStringLiteral("\"");
            if (!group.startsWith(prefix) || !group.endsWith(suffix) ||
                group.size() <= prefix.size() + suffix.size()) {
                continue;
            }
            const std::string name =
                group.mid(prefix.size(), group.size() - prefix.size() - suffix.size())
                    .toStdString();
            if (name.empty() || !seen.insert(name).second) {
                if (error.empty())
                    error = "duplicate or invalid named flatpak installation: " + name;
                continue;
            }
            names.push_back(name);
        }
    }
    return names;
}

ProcessResult run_flatpak_list(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("flatpak"), flatpakListArguments,
                       timeout_ms, max_output_bytes);
}

ProcessResult run_flatpak_process(const QString &program, const QStringList &arguments,
                                 int timeout_ms, int max_output_bytes)
{
    return run_process(program, arguments, timeout_ms, max_output_bytes);
}

ParseResult parse_flatpak_list_output(const QString &output)
{
    ParseResult result;
    // Flatpak emits no header for --columns; an empty successful result is
    // the normal representation of an installation with no applications.
    if (output.isEmpty()) {
        result.ok = true;
        return result;
    }
    std::istringstream stream(output.toStdString());
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
    }
    while (!lines.empty() && is_empty_line(lines.back()))
        lines.pop_back();

    if (lines.empty()) {
        result.error = "flatpak output is missing its column header";
        return result;
    }

    std::size_t headerIndex = 0;
    while (headerIndex < lines.size() && is_empty_line(lines[headerIndex]))
        ++headerIndex;
    if (headerIndex == lines.size()) {
        result.error = "flatpak output is missing its column header";
        return result;
    }

    const std::vector<std::string> expected{
        "Application", "Arch", "Branch", "Version", "Origin", "Installation", "Active",
        "Runtime"
    };
    const auto firstFields = split_fields(lines[headerIndex]);
    if (firstFields.empty()) {
        result.error = "flatpak output is not tab-delimited";
        return result;
    }
    const bool hasHeader = (firstFields.size() == expected.size()
                            || firstFields.size() == expected.size() - 1
                            || firstFields.size() == expected.size() - 2)
        && matches_header(firstFields, expected);
    if (looks_like_header(firstFields, expected) && !hasHeader) {
        result.error = "malformed flatpak column header";
        return result;
    }
    const std::size_t rowFieldCount = firstFields.size();
    if (!hasHeader && rowFieldCount != expected.size()
        && rowFieldCount != expected.size() - 1
        && rowFieldCount != expected.size() - 2) {
        result.error = "unexpected flatpak row column count: "
            + std::to_string(rowFieldCount);
        return result;
    }

    for (std::size_t i = headerIndex + (hasHeader ? 1 : 0); i < lines.size(); ++i) {
        if (is_empty_line(lines[i]))
            continue;
        const auto fields = split_fields(lines[i]);
        if (fields.size() != rowFieldCount) {
            result.error = "row field count mismatch: " + std::to_string(fields.size());
            result.rows.clear();
            return result;
        }

        FlatpakCliRow row;
        row.app_id = fields[0];
        row.architecture = fields[1];
        row.branch = fields[2];
        row.version = fields[3];
        row.origin = fields[4];
        row.installation = fields[5];
        if (fields.size() >= expected.size() - 1)
            row.active_commit = fields[6];
        if (fields.size() == expected.size())
            row.runtime_ref = is_safe_flatpak_metadata_value(fields[7])
                ? fields[7] : std::string{};
        if (row.app_id.empty() || row.architecture.empty() || row.branch.empty()
            || row.origin.empty() || row.installation.empty()) {
            result.error = "row has an empty required identity field";
            result.rows.clear();
            return result;
        }
        if (!row.active_commit.empty() && !is_commit_id(row.active_commit, 12)
            && !is_commit_id(row.active_commit, 64)) {
            result.error = "row has an invalid active commit identifier";
            result.rows.clear();
            return result;
        }
        result.rows.push_back(std::move(row));
    }

    result.ok = true;
    return result;
}

UpdateParseResult parse_flatpak_remote_updates_output(const QString &output)
{
    UpdateParseResult result;
    // A successful no-update query is represented by empty stdout, not a
    // header-only table.
    if (output.isEmpty()) {
        result.ok = true;
        return result;
    }
    std::istringstream stream(output.toStdString());
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        lines.push_back(line);
    }
    while (!lines.empty() && is_empty_line(lines.back()))
        lines.pop_back();
    if (lines.empty()) {
        result.error = "flatpak remote update output is missing its column header";
        return result;
    }

    std::size_t headerIndex = 0;
    while (headerIndex < lines.size() && is_empty_line(lines[headerIndex]))
        ++headerIndex;
    const std::vector<std::string> expected{
        "Application", "Arch", "Branch", "Version", "Commit", "Runtime", "Download Size"
    };
    const auto firstFields = split_fields(lines[headerIndex]);
    if (firstFields.empty()) {
        result.error = "flatpak remote update output is not tab-delimited";
        return result;
    }
    const bool hasHeader = matches_update_header(firstFields);
    if (looks_like_header(firstFields, expected) && !hasHeader) {
        result.error = "malformed remote update column header";
        return result;
    }
    const std::size_t rowFieldCount = firstFields.size();
    if (!hasHeader && rowFieldCount != 5 && rowFieldCount != expected.size()) {
        result.error = "unexpected remote update row column count: "
            + std::to_string(rowFieldCount);
        return result;
    }

    for (std::size_t i = headerIndex + (hasHeader ? 1 : 0); i < lines.size(); ++i) {
        if (is_empty_line(lines[i]))
            continue;
        const auto fields = split_fields(lines[i]);
        if (fields.size() != rowFieldCount) {
            result.error = "remote update row field count mismatch: "
                + std::to_string(fields.size());
            result.rows.clear();
            return result;
        }
        FlatpakUpdateRow row{fields[0], fields[1], fields[2], fields[3], fields[4], {}, {}};
        if (fields.size() == expected.size()) {
            if (is_safe_flatpak_metadata_value(fields[5]))
                row.runtime_ref = fields[5];
            if (is_flatpak_download_size(fields[6]))
                row.download_size = fields[6];
        }
        if (row.app_id.empty() || row.architecture.empty() || row.branch.empty()
            || (!is_commit_id(row.commit, 12) && !is_commit_id(row.commit, 64))) {
            result.error = "remote update row has an empty required field";
            result.rows.clear();
            return result;
        }
        result.rows.push_back(std::move(row));
    }
    result.ok = true;
    return result;
}

PermissionMetadataComparison compare_flatpak_permission_metadata(
    const QString &installedMetadata, const QString &candidateMetadata)
{
    PermissionMetadataComparison result;
    const auto installed = parse_permission_declarations(installedMetadata);
    const auto candidate = parse_permission_declarations(candidateMetadata);
    if (!installed || !candidate)
        return result;

    const auto group = [](const PermissionDeclarations &declarations,
                          const std::string &name)
        -> const std::map<std::string, std::set<std::string>> & {
        static const std::map<std::string, std::set<std::string>> empty;
        const auto it = declarations.find(name);
        return it == declarations.end() ? empty : it->second;
    };
    const auto context = permission_delta_counts(group(*installed, "Context"),
                                                  group(*candidate, "Context"));
    const auto sessionBus = permission_delta_counts(
        group(*installed, "Session Bus Policy"), group(*candidate, "Session Bus Policy"));
    const auto systemBus = permission_delta_counts(
        group(*installed, "System Bus Policy"), group(*candidate, "System Bus Policy"));
    result.comparable = true;
    const std::size_t added = context.first + sessionBus.first + systemBus.first;
    const std::size_t removed = context.second + sessionBus.second + systemBus.second;
    if (added == 0 && removed == 0) {
        result.summary = "已比较应用包 metadata 的 Context 与总线策略声明，未检测到差异。";
    } else {
        result.summary = "应用包 metadata 声明差异：Context 新增 "
            + std::to_string(context.first) + " 项、移除 " + std::to_string(context.second)
            + " 项；会话总线策略新增 " + std::to_string(sessionBus.first) + " 项、移除 "
            + std::to_string(sessionBus.second) + " 项；系统总线策略新增 "
            + std::to_string(systemBus.first) + " 项、移除 "
            + std::to_string(systemBus.second) + " 项。";
    }
    return result;
}

FlatpakCliAdapter::FlatpakCliAdapter(ProcessRunner runner, int timeout_ms,
                                     int max_output_bytes,
                                     InstallRootResolver root_resolver,
                                     QString system_installations_directory)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &program, const QStringList &arguments, int timeout, int outputLimit) {
              return run_process(program, arguments, timeout, outputLimit);
          })),
      root_resolver_(root_resolver ? std::move(root_resolver) : InstallRootResolver(
          [](const std::string &installation) {
              return resolve_flatpak_install_root(
                  installation, QDir::homePath(),
                  qEnvironmentVariable("XDG_DATA_HOME"),
                  qEnvironmentVariable("FLATPAK_USER_DIR"),
                  qEnvironmentVariable("FLATPAK_SYSTEM_DIR"),
                  QStringLiteral("/etc/flatpak/installations.d"));
          })),
      system_installations_directory_(std::move(system_installations_directory)),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024))
{
}

std::string FlatpakCliAdapter::source_id() const
{
    return "flatpak-cli";
}

ecosystem::core::ScanSnapshot FlatpakCliAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.cancellation_token = snapshot_inputs.cancellation_token;

    const auto addError = [&](ecosystem::core::SourceOperation operation,
                              ecosystem::core::SourceErrorCode code,
                              const std::string &message, bool retryable) {
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back({result.source_id, operation, code, message, retryable});
    };

    std::unordered_set<std::string> seen_ids_;
    std::unordered_set<std::string> discovered_named_installations;

    const auto processQuery = [&](const QStringList &arguments) {
        const ProcessResult process = runner_(QStringLiteral("flatpak"), arguments,
                                              timeout_ms_, max_output_bytes_);
        if (process.executable_missing) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::manager_unavailable,
                     "flatpak CLI not found on PATH", false);
            return;
        }
        if (!process.started) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "flatpak CLI could not be started", true);
            return;
        }
        if (process.timed_out) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "flatpak CLI timed out", true);
            return;
        }
        if (process.output_truncated) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "flatpak CLI output exceeded the configured byte limit", false);
            return;
        }
        if (process.exit_code != 0) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "flatpak CLI exited with status " + std::to_string(process.exit_code), true);
            return;
        }

        const ParseResult parsed = parse_flatpak_list_output(process.std_out);
        if (!parsed.ok) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "flatpak output parse failed: " + parsed.error, false);
            return;
        }

        for (const auto &row : parsed.rows) {
            const auto installationName = installation_name_from_cli(row.installation);
            if (!installationName) {
                addError(ecosystem::core::SourceOperation::parse,
                         ecosystem::core::SourceErrorCode::invalid_identity,
                         "flatpak installation label could not be resolved", false);
                continue;
            }

            const auto installRoot = root_resolver_(*installationName);
            if (!installRoot || installRoot->empty()
                || !QDir::isAbsolutePath(QString::fromStdString(*installRoot))) {
                addError(ecosystem::core::SourceOperation::parse,
                         ecosystem::core::SourceErrorCode::invalid_identity,
                         "flatpak installation root could not be resolved", false);
                continue;
            }

            ecosystem::core::InstanceIdentity identity;
            identity.manager = "flatpak";
            identity.scope = *installationName == "user" ? "user" : "system";
            identity.install_root = *installRoot;
            identity.package_id = row.app_id;
            identity.architecture = row.architecture;
            identity.branch = row.branch;
            identity.origin = row.origin;

            const auto id = ecosystem::core::make_install_instance_id(identity);
            if (!id.id) {
                addError(ecosystem::core::SourceOperation::parse,
                         ecosystem::core::SourceErrorCode::invalid_identity,
                         "flatpak row produced an invalid installation identity", false);
                continue;
            }
            if (!seen_ids_.insert(id.id->value).second) {
                addError(ecosystem::core::SourceOperation::parse,
                         ecosystem::core::SourceErrorCode::duplicate_identity,
                         "duplicate flatpak installation identity: " + id.id->value, false);
                continue;
            }

            std::string activeCommit = row.active_commit;
            if (is_commit_id(activeCommit, 12)) {
                const QString selector = *installationName == "user"
                    ? QStringLiteral("--user")
                    : *installationName == "system"
                        ? QStringLiteral("--system")
                        : QStringLiteral("--installation=%1").arg(
                              QString::fromStdString(*installationName));
                const QStringList infoArguments{
                    QStringLiteral("info"), QStringLiteral("--show-commit"),
                    QStringLiteral("--arch=%1").arg(QString::fromStdString(row.architecture)),
                    selector, QString::fromStdString(row.app_id),
                    QString::fromStdString(row.branch)
                };
                const ProcessResult info = runner_(QStringLiteral("flatpak"), infoArguments,
                                                   timeout_ms_, max_output_bytes_);
                const std::string exactCommit = trim(info.std_out.toStdString());
                if (info.executable_missing) {
                    addError(ecosystem::core::SourceOperation::discover_instances,
                             ecosystem::core::SourceErrorCode::manager_unavailable,
                             "flatpak CLI not found on PATH", false);
                    activeCommit.clear();
                } else if (!info.started || info.timed_out || info.output_truncated
                           || info.exit_code != 0) {
                    addError(ecosystem::core::SourceOperation::discover_instances,
                             info.output_truncated
                                 ? ecosystem::core::SourceErrorCode::malformed_data
                                 : ecosystem::core::SourceErrorCode::unavailable,
                             "flatpak installed commit query failed", !info.output_truncated);
                    activeCommit.clear();
                } else if (!is_commit_id(exactCommit, 64)) {
                    addError(ecosystem::core::SourceOperation::discover_instances,
                             ecosystem::core::SourceErrorCode::malformed_data,
                             "flatpak installed commit query returned an invalid commit", false);
                    activeCommit.clear();
                } else {
                    activeCommit = exactCommit;
                }
            }

            ecosystem::core::InstalledInstance instance;
            instance.software_id.value = row.app_id;
            instance.instance_id = *id.id;
            instance.version.descriptor.manager = "flatpak";
            instance.version.descriptor.raw = row.version;
            instance.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
            instance.trust_source = ecosystem::core::TrustSource::unknown;
            instance.risk = ecosystem::core::UpdateRisk::unknown;
            instance.identity = identity;
            instance.source_revision = std::move(activeCommit);
            if (!row.runtime_ref.empty()) {
                const auto firstSlash = row.runtime_ref.find('/');
                const auto lastSlash = row.runtime_ref.rfind('/');
                instance.runtime_association.runtime_ref = row.runtime_ref;
                instance.runtime_association.runtime_name = row.runtime_ref.substr(0, firstSlash);
                if (lastSlash != std::string::npos && lastSlash + 1 < row.runtime_ref.size())
                    instance.runtime_association.runtime_version =
                        row.runtime_ref.substr(lastSlash + 1);
                instance.runtime_association.source = "flatpak list --columns=runtime";
            }
            if (!identity.origin.empty() && identity.origin != "local") {
                instance.historical_source.state =
                    ecosystem::core::InstallSourceEvidenceState::manager_metadata_observed;
                instance.historical_source.source_name = identity.origin;
                instance.historical_source.channel = identity.branch;
            }
            result.instances.push_back(std::move(instance));
            if (*installationName != "user" && *installationName != "system")
                discovered_named_installations.insert(*installationName);
        }
    };

    // Retain the existing default user/default system discovery first.
    processQuery(flatpakListArguments);

    // Enumerate configured named system installations read-only. A failure here
    // is reported as partial evidence, but the default query above is retained.
    std::string enumeration_error;
    const auto named_installations = enumerate_flatpak_system_installations(
        system_installations_directory_, enumeration_error);
    if (!enumeration_error.empty()) {
        addError(ecosystem::core::SourceOperation::discover_instances,
                 ecosystem::core::SourceErrorCode::other,
                 enumeration_error, false);
    }

    for (const auto &installation : named_installations) {
        if (discovered_named_installations.find(installation) != discovered_named_installations.end())
            continue;
        QStringList arguments = flatpakListArguments;
        arguments.push_back(
            QStringLiteral("--installation=%1").arg(QString::fromStdString(installation)));
        processQuery(arguments);
    }

    return result;
}

ecosystem::core::ScanSnapshot FlatpakCliAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    return discover_candidates(snapshot_inputs, false);
}

ecosystem::core::ScanSnapshot FlatpakCliAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs,
    bool constrain_query_to_input_refs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.cancellation_token = snapshot_inputs.cancellation_token;

    using namespace ecosystem::core;
    using GroupKey = std::tuple<std::string, std::string, std::string, std::string>;
    using RefKey = std::tuple<std::string, std::string, std::string>;
    struct QueryGroup {
        std::vector<const InstalledInstance *> instances;
    };

    const auto checkedAt = QDateTime::currentDateTimeUtc()
        .toString(Qt::ISODateWithMs).toStdString();
    const auto addError = [&](SourceErrorCode code, const std::string &message,
                              bool retryable) {
        result.state = SnapshotState::partial;
        result.errors.push_back({result.source_id, SourceOperation::discover_candidates,
                                 code, message, retryable});
    };
    const auto evidenceFor = [&](const InstalledInstance &instance) {
        UpdateSourceEvidence evidence;
        evidence.source_name = instance.identity.origin;
        evidence.channel = instance.identity.branch;
        evidence.checked_at_utc = checkedAt;
        evidence.freshness = MetadataFreshness::unknown;
        evidence.remote_ref = "app/" + instance.identity.package_id + "/"
            + instance.identity.architecture + "/" + instance.identity.branch;
        evidence.installation_scope = instance.identity.scope;
        evidence.installation_root = instance.identity.install_root;
        evidence.basis = UpdateSourceEvidenceBasis::current_manager_query;
        // Flatpak does not expose a verifiable source timestamp or cache-hit
        // flag. The ordinary remote query may write summary/index cache data,
        // but does not deploy an application update.
        return evidence;
    };
    const auto cancellationRequested = [&] {
        return result.cancellation_token && result.cancellation_token->is_cancelled();
    };
    std::unordered_set<std::string> cancellationRecorded;
    const auto addCancelledCheck = [&](const InstalledInstance &instance) {
        if (!cancellationRecorded.insert(instance.instance_id.value).second)
            return;
        UpdateCheckResult check{instance.instance_id, UpdateCheckStatus::cancelled,
                                evidenceFor(instance)};
        check.reason = UpdateCheckReason::cancelled;
        check.detail = "检查已取消，未发起后续查询";
        check.request_attempted = false;
        result.update_checks.push_back(std::move(check));
        result.cancelled = true;
        result.state = SnapshotState::partial;
    };
    const auto permissionImpactFor = [&](const InstalledInstance &instance,
                                         const QString &selector,
                                         const std::string &origin,
                                         const std::string &candidateCommit)
        -> std::optional<PermissionMetadataComparison> {
        const QString appId = QString::fromStdString(instance.identity.package_id);
        const QString arch = QString::fromStdString(instance.identity.architecture);
        const QString branch = QString::fromStdString(instance.identity.branch);
        const QStringList installedArguments{
            QStringLiteral("info"), QStringLiteral("--show-metadata"),
            QStringLiteral("--arch=%1").arg(arch), selector, appId, branch
        };
        const ProcessResult installed = runner_(QStringLiteral("flatpak"), installedArguments,
                                                timeout_ms_, max_output_bytes_);
        if (installed.executable_missing || !installed.started || installed.timed_out
            || installed.output_truncated || installed.exit_code != 0) {
            const SourceErrorCode code = installed.executable_missing
                ? SourceErrorCode::manager_unavailable
                : installed.output_truncated ? SourceErrorCode::malformed_data
                                             : SourceErrorCode::unavailable;
            addError(code,
                     installed.executable_missing
                         ? "flatpak CLI not found on PATH"
                         : "Flatpak installed app metadata is unavailable for permission comparison",
                     !installed.executable_missing && !installed.output_truncated);
            return std::nullopt;
        }

        if (cancellationRequested())
            return std::nullopt;
        const QString ref = QStringLiteral("app/%1/%2/%3").arg(appId, arch, branch);
        const QStringList candidateArguments{
            QStringLiteral("remote-info"), QStringLiteral("--show-metadata"),
            QStringLiteral("--commit=%1").arg(QString::fromStdString(candidateCommit)),
            selector, QString::fromStdString(origin), ref
        };
        const ProcessResult candidate = runner_(QStringLiteral("flatpak"), candidateArguments,
                                                timeout_ms_, max_output_bytes_);
        if (candidate.executable_missing || !candidate.started || candidate.timed_out
            || candidate.output_truncated || candidate.exit_code != 0) {
            const SourceErrorCode code = candidate.executable_missing
                ? SourceErrorCode::manager_unavailable
                : candidate.output_truncated ? SourceErrorCode::malformed_data
                                             : SourceErrorCode::unavailable;
            addError(code,
                     candidate.executable_missing
                         ? "flatpak CLI not found on PATH"
                         : "Flatpak candidate app metadata is unavailable for permission comparison",
                     !candidate.executable_missing && !candidate.output_truncated);
            return std::nullopt;
        }
        const PermissionMetadataComparison comparison = compare_flatpak_permission_metadata(
            installed.std_out, candidate.std_out);
        if (!comparison.comparable) {
            addError(SourceErrorCode::malformed_data,
                     "Flatpak app permission metadata could not be compared safely", false);
            return std::nullopt;
        }
        return comparison;
    };

    std::string installationEnumerationError;
    const auto namedInstallations = enumerate_flatpak_system_installations(
        system_installations_directory_, installationEnumerationError);
    if (!installationEnumerationError.empty())
        addError(SourceErrorCode::other, installationEnumerationError, false);

    const auto selectorFor = [&](const InstalledInstance &instance)
        -> std::optional<QString> {
        if (instance.identity.scope == "user")
            return QStringLiteral("--user");
        if (instance.identity.scope != "system" || instance.identity.install_root.empty())
            return std::nullopt;

        const auto defaultRoot = root_resolver_("system");
        if (defaultRoot && *defaultRoot == instance.identity.install_root)
            return QStringLiteral("--system");

        std::optional<QString> selector;
        for (const auto &name : namedInstallations) {
            const auto root = root_resolver_(name);
            if (!root || *root != instance.identity.install_root)
                continue;
            if (selector)
                return std::nullopt;
            selector = QStringLiteral("--installation=%1").arg(QString::fromStdString(name));
        }
        return selector;
    };

    std::map<GroupKey, QueryGroup> groups;
    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager != "flatpak")
            continue;
        if (instance.instance_id.value.empty() || instance.identity.package_id.empty()
            || instance.identity.architecture.empty() || instance.identity.branch.empty()) {
            addError(SourceErrorCode::invalid_identity,
                     "Flatpak candidate check received an incomplete installed identity", false);
            continue;
        }

        const auto selector = selectorFor(instance);
        if (!selector) {
            addError(SourceErrorCode::invalid_identity,
                     "Flatpak installation root does not resolve to one CLI installation", false);
            result.update_checks.push_back({instance.instance_id,
                UpdateCheckStatus::unavailable, evidenceFor(instance)});
            continue;
        }
        if (instance.identity.origin.empty()) {
            addError(SourceErrorCode::invalid_identity,
                     "Flatpak installed ref has no recorded origin remote", false);
            result.update_checks.push_back({instance.instance_id,
                UpdateCheckStatus::unavailable, evidenceFor(instance)});
            continue;
        }

        groups[{instance.identity.scope, instance.identity.install_root,
                instance.identity.origin, selector->toStdString()}]
            .instances.push_back(&instance);
    }

    for (const auto &[key, group] : groups) {
        const auto &[scope, root, origin, selector] = key;
        Q_UNUSED(scope)
        Q_UNUSED(root)

        if (cancellationRequested()) {
            for (const auto *instance : group.instances)
                addCancelledCheck(*instance);
            continue;
        }

        QStringList arguments{
            QStringLiteral("remote-ls"),
            QStringLiteral("--updates"),
            QStringLiteral("--app"),
            QStringLiteral("--columns=application,arch,branch,version,commit,runtime,download-size"),
            QString::fromStdString(selector),
            QString::fromStdString(origin)
        };
        if (constrain_query_to_input_refs) {
            for (const auto *instance : group.instances) {
                arguments.push_back(QStringLiteral("app/%1/%2/%3")
                    .arg(QString::fromStdString(instance->identity.package_id),
                         QString::fromStdString(instance->identity.architecture),
                         QString::fromStdString(instance->identity.branch)));
            }
        }
        const ProcessResult process = runner_(QStringLiteral("flatpak"), arguments,
                                              timeout_ms_, max_output_bytes_);
        if (process.executable_missing) {
            addError(SourceErrorCode::manager_unavailable,
                     "flatpak CLI not found on PATH", false);
            for (const auto *instance : group.instances)
                result.update_checks.push_back({instance->instance_id,
                    UpdateCheckStatus::unavailable, evidenceFor(*instance)});
            continue;
        }
        if (!process.started || process.timed_out || process.output_truncated
            || process.exit_code != 0) {
            const std::string message = !process.started
                ? "flatpak remote update query could not be started"
                : process.timed_out
                    ? "flatpak remote update query timed out"
                    : process.output_truncated
                        ? "flatpak remote update output exceeded the configured byte limit"
                        : "flatpak remote update query exited with status "
                            + std::to_string(process.exit_code);
            addError(process.output_truncated ? SourceErrorCode::malformed_data
                                              : SourceErrorCode::unavailable,
                     message, !process.output_truncated);
            for (const auto *instance : group.instances)
                result.update_checks.push_back({instance->instance_id,
                    UpdateCheckStatus::unavailable, evidenceFor(*instance)});
            continue;
        }

        const UpdateParseResult parsed = parse_flatpak_remote_updates_output(process.std_out);
        if (!parsed.ok) {
            addError(SourceErrorCode::malformed_data,
                     "flatpak remote update output parse failed: " + parsed.error, false);
            for (const auto *instance : group.instances)
                result.update_checks.push_back({instance->instance_id,
                    UpdateCheckStatus::unavailable, evidenceFor(*instance)});
            continue;
        }

        std::map<RefKey, const InstalledInstance *> installedByRef;
        std::unordered_set<std::string> ambiguousIds;
        for (const auto *instance : group.instances) {
            const RefKey refKey{instance->identity.package_id,
                                instance->identity.architecture,
                                instance->identity.branch};
            const auto [it, inserted] = installedByRef.emplace(refKey, instance);
            if (!inserted) {
                ambiguousIds.insert(it->second->instance_id.value);
                ambiguousIds.insert(instance->instance_id.value);
            }
        }

        std::unordered_set<std::string> candidateIds;
        std::unordered_set<std::string> seenUpdateRefs;
        for (const auto &row : parsed.rows) {
            const RefKey refKey{row.app_id, row.architecture, row.branch};
            const auto installed = installedByRef.find(refKey);
            if (installed == installedByRef.end()) {
                if (constrain_query_to_input_refs)
                    continue;
                addError(SourceErrorCode::unmatched_candidate,
                         "Flatpak remote update does not match an installed ref in this snapshot",
                         false);
                continue;
            }
            const InstalledInstance &instance = *installed->second;
            if (ambiguousIds.count(instance.instance_id.value) != 0) {
                addError(SourceErrorCode::duplicate_identity,
                         "Flatpak remote update matches multiple installed refs", false);
                continue;
            }
            if (!seenUpdateRefs.insert(instance.instance_id.value).second) {
                addError(SourceErrorCode::duplicate_identity,
                         "Flatpak remote query returned a duplicate update ref", false);
                continue;
            }
            if (instance.source_revision.empty()) {
                addError(SourceErrorCode::inconsistent_snapshot,
                         "installed Flatpak ref has no active commit for update comparison", false);
                result.update_checks.push_back({instance.instance_id,
                    UpdateCheckStatus::unavailable, evidenceFor(instance)});
                continue;
            }

            UpdateSourceEvidence evidence = evidenceFor(instance);
            std::string candidateCommit = row.commit;
            if (is_commit_id(candidateCommit, 12)) {
                if (cancellationRequested()) {
                    addCancelledCheck(instance);
                    continue;
                }
                const QString ref = QStringLiteral("app/%1/%2/%3")
                    .arg(QString::fromStdString(instance.identity.package_id),
                         QString::fromStdString(instance.identity.architecture),
                         QString::fromStdString(instance.identity.branch));
                const QStringList infoArguments{
                    QStringLiteral("remote-info"), QStringLiteral("--show-commit"),
                    QString::fromStdString(selector),
                    QString::fromStdString(origin), ref
                };
                const ProcessResult info = runner_(QStringLiteral("flatpak"), infoArguments,
                                                   timeout_ms_, max_output_bytes_);
                candidateCommit = trim(info.std_out.toStdString());
                if (info.executable_missing || !info.started || info.timed_out
                    || info.output_truncated || info.exit_code != 0
                    || !is_commit_id(candidateCommit, 64)) {
                    const bool truncated = info.output_truncated;
                    addError(info.executable_missing
                                 ? SourceErrorCode::manager_unavailable
                                 : truncated ? SourceErrorCode::malformed_data
                                             : SourceErrorCode::unavailable,
                             info.executable_missing
                                 ? "flatpak CLI not found on PATH"
                                 : "flatpak remote commit query failed",
                             !info.executable_missing && !truncated);
                    result.update_checks.push_back({instance.instance_id,
                        UpdateCheckStatus::unavailable, std::move(evidence)});
                    continue;
                }
            }
            evidence.metadata_revision = candidateCommit;
            if (candidateCommit == instance.source_revision) {
                result.update_checks.push_back({instance.instance_id,
                    UpdateCheckStatus::observed_revision_matches, std::move(evidence)});
                continue;
            }

            if (cancellationRequested()) {
                addCancelledCheck(instance);
                continue;
            }
            const auto permissionImpact = constrain_query_to_input_refs
                ? permissionImpactFor(instance, QString::fromStdString(selector),
                                      origin, candidateCommit)
                : std::optional<PermissionMetadataComparison>{};
            if (cancellationRequested()) {
                addCancelledCheck(instance);
                continue;
            }

            UpdateCandidate candidate;
            candidate.software_id = instance.software_id;
            candidate.instance_id = instance.instance_id;
            candidate.version.descriptor.manager = "flatpak";
            candidate.version.descriptor.raw = row.version;
            candidate.version.descriptor.scheme = version_id_001::VersionScheme::opaque;
            candidate.trust_source = TrustSource::unknown;
            candidate.risk = UpdateRisk::unknown;
            candidate.source_evidence = std::move(evidence);
            candidate.impact_evidence.runtime_ref = row.runtime_ref;
            if (!row.runtime_ref.empty())
                candidate.impact_evidence.runtime_source =
                    "flatpak remote-ls --columns=runtime";
            candidate.impact_evidence.download_size = row.download_size;
            if (!row.download_size.empty())
                candidate.impact_evidence.download_size_source =
                    "flatpak remote-ls --columns=download-size";
            if (permissionImpact) {
                candidate.impact_evidence.permission_declaration_summary =
                    permissionImpact->summary;
                candidate.impact_evidence.permission_declaration_source =
                    "flatpak info --show-metadata + flatpak remote-info --show-metadata --commit=<candidate>";
            }
            candidateIds.insert(instance.instance_id.value);
            result.candidates.push_back(std::move(candidate));
        }

        for (const auto *instance : group.instances) {
            if (cancellationRecorded.count(instance->instance_id.value) != 0)
                continue;
            if (ambiguousIds.count(instance->instance_id.value) != 0) {
                result.update_checks.push_back({instance->instance_id,
                    UpdateCheckStatus::unavailable, evidenceFor(*instance)});
                continue;
            }
            if (candidateIds.count(instance->instance_id.value) == 0
                && seenUpdateRefs.count(instance->instance_id.value) == 0) {
                result.update_checks.push_back({instance->instance_id,
                    UpdateCheckStatus::no_candidate, evidenceFor(*instance)});
            }
        }
    }

    if (cancellationRequested()) {
        result.cancelled = true;
        result.state = SnapshotState::partial;
    }

    return result;
}

} // namespace ecosystem::inventory::flatpak_cli
