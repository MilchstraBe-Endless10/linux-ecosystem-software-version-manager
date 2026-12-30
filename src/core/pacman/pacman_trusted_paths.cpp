#include "pacman_trusted_paths.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <sys/stat.h>

namespace ecosystem::inventory::pacman {
namespace {

bool root_owned_directory(const QString &path, bool allow_sticky_writable)
{
    const QByteArray encoded = QFile::encodeName(path);
    struct stat info {};
    if (::lstat(encoded.constData(), &info) != 0 || !S_ISDIR(info.st_mode)
        || info.st_uid != 0 || (info.st_mode & (S_IRUSR | S_IXUSR))
            != (S_IRUSR | S_IXUSR))
        return false;
    if ((info.st_mode & (S_IWGRP | S_IWOTH)) == 0)
        return true;
    return allow_sticky_writable && (info.st_mode & S_ISVTX) != 0;
}

bool trusted_parent_directories(const QString &path)
{
    QString current = QDir::cleanPath(path);
    while (true) {
        if (!root_owned_directory(current, current != QLatin1String("/")))
            return false;
        if (current == QLatin1String("/"))
            return true;
        const QString parent = QFileInfo(current).dir().absolutePath();
        if (parent == current || parent.isEmpty())
            return false;
        current = parent;
    }
}

} // namespace

bool trusted_root_directory(const QString &path)
{
    const QString cleaned = QDir::cleanPath(path);
    const QFileInfo info(cleaned);
    return QDir::isAbsolutePath(path) && !info.isSymLink()
        && info.canonicalFilePath() == cleaned && info.isDir()
        && trusted_parent_directories(cleaned)
        && root_owned_directory(cleaned, false);
}

bool trusted_root_regular_file(const QString &path, bool executable)
{
    const QString cleaned = QDir::cleanPath(path);
    const QFileInfo info(cleaned);
    const QByteArray encoded = QFile::encodeName(cleaned);
    struct stat fileInfo {};
    return QDir::isAbsolutePath(path) && !info.isSymLink()
        && info.canonicalFilePath() == cleaned && info.isFile()
        && ::lstat(encoded.constData(), &fileInfo) == 0 && S_ISREG(fileInfo.st_mode)
        && fileInfo.st_uid == 0 && (fileInfo.st_mode & S_IRUSR) != 0
        && (fileInfo.st_mode & (S_IWGRP | S_IWOTH)) == 0
        && (!executable || (fileInfo.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0)
        && trusted_parent_directories(info.dir().absolutePath());
}

bool trusted_root_symlink_to_file(const QString &path, const QString &target,
                                  bool executable)
{
    const QString cleanedTarget = QDir::cleanPath(target);
    const QFileInfo link(path);
    const QByteArray encoded = QFile::encodeName(path);
    struct stat linkInfo {};
    return QDir::isAbsolutePath(path) && QDir::isAbsolutePath(target)
        && link.isSymLink() && ::lstat(encoded.constData(), &linkInfo) == 0
        && S_ISLNK(linkInfo.st_mode) && linkInfo.st_uid == 0
        && link.canonicalFilePath() == cleanedTarget
        && trusted_parent_directories(link.dir().absolutePath())
        && trusted_root_regular_file(cleanedTarget, executable);
}

} // namespace ecosystem::inventory::pacman
