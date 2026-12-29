#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

namespace ecosystem::core {

// Returns true when PATH (or an explicit path) contains an entry with this
// name, even if the entry is not executable. This lets process adapters keep
// “manager absent” separate from “present but unable to start”.
inline bool program_path_entry_exists(const QString &program, const QString &pathValue)
{
    if (program.isEmpty())
        return false;

    const auto entryExists = [](const QString &path) {
        const QFileInfo info(path);
        return info.exists() || info.isSymLink();
    };

    if (QDir::isAbsolutePath(program) || program.contains(QDir::separator()))
        return entryExists(program);
    if (pathValue.isEmpty())
        return false;

    const QStringList directories = pathValue.split(QDir::listSeparator(), Qt::KeepEmptyParts);
    for (const QString &directory : directories) {
        const QString base = directory.isEmpty() ? QDir::currentPath() : directory;
        if (entryExists(QDir(base).filePath(program)))
            return true;
    }
    return false;
}

} // namespace ecosystem::core
