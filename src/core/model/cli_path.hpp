#pragma once

#include "core_model.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMap>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <vector>

namespace ecosystem::core {

enum class CliPathState {
    context_missing,
    hit,
    not_found,
    uncertain
};

struct CliExecutableOwner {
    std::string instance_id;
    std::string manager;
    std::string install_root;
    std::vector<ExecutableCommandEvidence> commands;
};

struct CliPathHit {
    QString path;
    QString canonical_target;
    int path_index = -1;
    bool symlink = false;
    QStringList owner_instance_ids;
};

struct CliPathResolution {
    CliPathState state = CliPathState::context_missing;
    QString reason;
    CliPathHit first_hit;
    std::vector<CliPathHit> hits;
    bool search_complete = false;
    bool conflict = false;
};

struct NodeExecutableMetadata {
    ExecutableMetadataState state = ExecutableMetadataState::unknown;
    std::vector<ExecutableCommandEvidence> commands;
    QString detail;
};

inline bool is_valid_cli_command_name(const QString &command)
{
    if (command.isEmpty() || command == QStringLiteral(".")
        || command == QStringLiteral("..") || command.contains(QLatin1Char('/'))
        || command.contains(QLatin1Char('\\')))
        return false;
    for (const QChar character : command) {
        const ushort value = character.unicode();
        const bool valid = (value >= 'a' && value <= 'z')
            || (value >= 'A' && value <= 'Z')
            || (value >= '0' && value <= '9')
            || character == QLatin1Char('.') || character == QLatin1Char('_')
            || character == QLatin1Char('+') || character == QLatin1Char('-');
        if (!valid)
            return false;
    }
    return true;
}

inline QString clean_absolute_path(const QString &path, const QString &workingDirectory)
{
    if (path.isEmpty())
        return {};
    const QString absolute = QDir::isAbsolutePath(path)
        ? path : QDir(workingDirectory).absoluteFilePath(path);
    return QDir::cleanPath(absolute);
}

inline QString canonical_or_clean_path(const QString &path, const QString &workingDirectory)
{
    const QString absolute = clean_absolute_path(path, workingDirectory);
    if (absolute.isEmpty())
        return {};
    const QString canonical = QFileInfo(absolute).canonicalFilePath();
    return canonical.isEmpty() ? absolute : canonical;
}

inline bool path_is_within(const QString &path, const QString &root)
{
    if (path.isEmpty() || root.isEmpty())
        return false;
    const QString prefix = root.endsWith(QDir::separator())
        ? root : root + QDir::separator();
    return path.startsWith(prefix);
}

inline QStringList cli_path_owners(const QString &canonicalTarget,
                                   const QString &command,
                                   const QString &workingDirectory,
                                   const std::vector<CliExecutableOwner> &owners)
{
    QStringList result;
    for (const CliExecutableOwner &owner : owners) {
        if (owner.instance_id.empty())
            continue;
        bool matched = false;
        for (const ExecutableCommandEvidence &entry : owner.commands) {
            if (QString::fromStdString(entry.command) != command)
                continue;
            if (!entry.path.empty()) {
                const QString declaredTarget = canonical_or_clean_path(
                    QString::fromStdString(entry.path), workingDirectory);
                if (declaredTarget == canonicalTarget)
                    matched = true;
            } else if (owner.manager == "pipx" && !owner.install_root.empty()) {
                // pipx lists the exposed app names but not each symlink target;
                // the exact venv root plus command entry is the available owner evidence.
                const QString venvRoot = canonical_or_clean_path(
                    QString::fromStdString(owner.install_root), workingDirectory);
                if (path_is_within(canonicalTarget, venvRoot))
                    matched = true;
            }
        }
        if (matched)
            result.push_back(QString::fromStdString(owner.instance_id));
    }
    result.removeDuplicates();
    return result;
}

// Resolves a command by inspecting only the supplied PATH and filesystem. It
// never launches a command or claims to represent a login/interactive shell.
inline CliPathResolution resolve_cli_path(const QString &command,
                                          const QString &pathValue,
                                          const QString &workingDirectory,
                                          const std::vector<CliExecutableOwner> &owners)
{
    CliPathResolution result;
    if (!is_valid_cli_command_name(command)) {
        result.state = CliPathState::uncertain;
        result.reason = QStringLiteral("命令名缺少可信元数据或格式无效。");
        return result;
    }
    if (pathValue.isEmpty() || workingDirectory.isEmpty()) {
        result.state = CliPathState::context_missing;
        result.reason = QStringLiteral("没有可核验的应用进程 PATH 上下文。");
        return result;
    }

    const QStringList pathDirectories = pathValue.split(QDir::listSeparator(), Qt::KeepEmptyParts);
    bool uncertainBeforeFirstHit = false;
    bool uncertainAnywhere = false;
    QString uncertaintyReason;
    for (qsizetype index = 0; index < pathDirectories.size(); ++index) {
        const QString component = pathDirectories.at(index);
        const QString directory = component.isEmpty()
            ? QDir(workingDirectory).absolutePath()
            : clean_absolute_path(component, workingDirectory);
        if (directory.isEmpty()) {
            uncertainAnywhere = true;
            if (result.hits.empty())
                uncertainBeforeFirstHit = true;
            continue;
        }
        const QFileInfo directoryInfo(directory);
        if (!directoryInfo.exists())
            continue;
        if (!directoryInfo.isDir() || !directoryInfo.isExecutable()) {
            uncertainAnywhere = true;
            if (result.hits.empty())
                uncertainBeforeFirstHit = true;
            continue;
        }

        const QString path = QDir(directory).filePath(command);
        const QFileInfo fileInfo(path);
        if (!fileInfo.exists() && !fileInfo.isSymLink())
            continue;
        if (fileInfo.isSymLink() && fileInfo.canonicalFilePath().isEmpty()) {
            uncertainAnywhere = true;
            if (result.hits.empty())
                uncertainBeforeFirstHit = true;
            if (uncertaintyReason.isEmpty())
                uncertaintyReason = QStringLiteral("PATH 中存在失效或无法解析的符号链接；不能确认首个命令命中。");
            continue;
        }
        if (!fileInfo.isFile() || !fileInfo.isExecutable())
            continue;
        const QString canonicalTarget = fileInfo.canonicalFilePath();
        if (canonicalTarget.isEmpty()) {
            uncertainAnywhere = true;
            if (result.hits.empty())
                uncertainBeforeFirstHit = true;
            continue;
        }

        const QString absoluteHit = clean_absolute_path(path, workingDirectory);
        const bool alreadyRecorded = std::any_of(result.hits.cbegin(), result.hits.cend(),
            [&](const CliPathHit &hit) { return hit.path == absoluteHit; });
        if (alreadyRecorded)
            continue;

        CliPathHit hit;
        hit.path = absoluteHit;
        hit.canonical_target = canonicalTarget;
        hit.path_index = static_cast<int>(index);
        hit.symlink = fileInfo.isSymLink();
        hit.owner_instance_ids = cli_path_owners(canonicalTarget, command,
                                                 workingDirectory, owners);
        result.hits.push_back(std::move(hit));
    }

    result.search_complete = !uncertainAnywhere;
    if (result.hits.empty()) {
        result.state = uncertainAnywhere ? CliPathState::uncertain : CliPathState::not_found;
        result.reason = uncertainAnywhere
            ? (uncertaintyReason.isEmpty()
                ? QStringLiteral("PATH 中存在无法检查的前置目录或路径项；不能确认首个命中。")
                : uncertaintyReason)
            : QStringLiteral("命令在已知 PATH 上下文中没有可执行命中。");
        return result;
    }

    result.first_hit = result.hits.front();
    result.conflict = result.hits.size() > 1
        || result.first_hit.owner_instance_ids.size() > 1;
    if (uncertainBeforeFirstHit) {
        result.state = CliPathState::uncertain;
        result.reason = uncertaintyReason.isEmpty()
            ? QStringLiteral("前序 PATH 目录无法检查；后续命中不能证明实际首个命令。")
            : uncertaintyReason;
    } else {
        result.state = CliPathState::hit;
        result.reason = result.first_hit.owner_instance_ids.isEmpty()
            ? QStringLiteral("首个可执行命令已知，但无法按管理器证据关联到安装实例。")
            : result.conflict
                ? QStringLiteral("已命中首个命令，同时发现多个路径或实例冲突。")
                : QStringLiteral("已命中首个可执行命令并按管理器元数据关联实例。");
    }
    return result;
}

inline NodeExecutableMetadata read_node_executable_metadata(const QString &installRoot,
                                                             const QString &packageName)
{
    NodeExecutableMetadata result;
    const QString package = packageName.trimmed();
    const QStringList parts = package.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    const QRegularExpression packagePartPattern(QStringLiteral("^[A-Za-z0-9._+-]+$"));
    const bool singlePart = parts.size() == 1 && packagePartPattern.match(parts.front()).hasMatch();
    const bool scoped = parts.size() == 2
        && parts.front().startsWith(QLatin1Char('@'))
        && packagePartPattern.match(parts.front().mid(1)).hasMatch()
        && packagePartPattern.match(parts.back()).hasMatch();
    const bool validPackage = !package.isEmpty() && !package.startsWith(QLatin1Char('-'))
        && (singlePart || scoped);
    if (!validPackage || installRoot.isEmpty()) {
        result.state = ExecutableMetadataState::unavailable;
        result.detail = QStringLiteral("安装身份不足以定位安全的 Node 包元数据。");
        return result;
    }

    const QString canonicalRoot = QFileInfo(installRoot).canonicalFilePath();
    if (canonicalRoot.isEmpty() || !QFileInfo(canonicalRoot).isDir())
        return result;
    const QString packageDirectory = QDir(canonicalRoot).filePath(package);
    const QString canonicalPackage = QFileInfo(packageDirectory).canonicalFilePath();
    if (canonicalPackage.isEmpty() || !path_is_within(canonicalPackage, canonicalRoot))
        return result;
    const QString manifestPath = QDir(canonicalPackage).filePath(QStringLiteral("package.json"));
    const QFileInfo manifestInfo(manifestPath);
    if (!manifestInfo.exists() || !manifestInfo.isFile() || !manifestInfo.isReadable()
        || manifestInfo.size() <= 0 || manifestInfo.size() > 1024 * 1024) {
        result.state = ExecutableMetadataState::unavailable;
        result.detail = QStringLiteral("Node 包命令元数据不可读或超过大小限制。");
        return result;
    }
    const QString canonicalManifest = manifestInfo.canonicalFilePath();
    if (!path_is_within(canonicalManifest, canonicalPackage)) {
        result.state = ExecutableMetadataState::unavailable;
        result.detail = QStringLiteral("Node 包清单指向安装包目录之外。");
        return result;
    }

    QFile manifest(canonicalManifest);
    if (!manifest.open(QIODevice::ReadOnly)) {
        result.state = ExecutableMetadataState::unavailable;
        result.detail = QStringLiteral("Node 包命令元数据读取失败。");
        return result;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        result.state = ExecutableMetadataState::unavailable;
        result.detail = QStringLiteral("Node 包清单格式无法验证。");
        return result;
    }

    const QJsonValue binValue = document.object().value(QStringLiteral("bin"));
    result.state = ExecutableMetadataState::observed;
    if (binValue.isUndefined() || binValue.isNull()) {
        result.detail = QStringLiteral("包清单未声明命令入口。");
        return result;
    }

    QMap<QString, QString> bins;
    if (binValue.isString()) {
        QString defaultCommand = parts.back();
        if (defaultCommand.startsWith(QLatin1Char('@')))
            defaultCommand.clear();
        bins.insert(defaultCommand, binValue.toString());
    } else if (binValue.isObject()) {
        const QJsonObject object = binValue.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!it.value().isString()) {
                result.state = ExecutableMetadataState::unavailable;
                result.commands.clear();
                result.detail = QStringLiteral("Node 包命令映射包含非字符串路径。");
                return result;
            }
            bins.insert(it.key(), it.value().toString());
        }
    } else {
        result.state = ExecutableMetadataState::unavailable;
        result.detail = QStringLiteral("Node 包命令字段格式无法验证。");
        return result;
    }

    for (auto it = bins.cbegin(); it != bins.cend(); ++it) {
        const QString target = it.value().trimmed();
        if (!is_valid_cli_command_name(it.key()) || target.isEmpty()
            || QDir::isAbsolutePath(target)) {
            result.state = ExecutableMetadataState::unavailable;
            result.commands.clear();
            result.detail = QStringLiteral("Node 包命令名称或路径不安全。");
            return result;
        }
        const QString relative = QDir::cleanPath(target);
        if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../"))) {
            result.state = ExecutableMetadataState::unavailable;
            result.commands.clear();
            result.detail = QStringLiteral("Node 包命令路径逃逸安装目录。");
            return result;
        }
        result.commands.push_back({it.key().toStdString(),
            QDir(canonicalPackage).filePath(relative).toStdString(),
            "package.json bin"});
    }
    result.detail = result.commands.empty()
        ? QStringLiteral("包清单没有有效命令入口。")
        : QStringLiteral("命令入口来自该安装包的 package.json bin 字段。");
    return result;
}

} // namespace ecosystem::core
