#include "project_dependency_audit.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMap>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ecosystem::core {
namespace {

constexpr qint64 kManifestLimitBytes = 2 * 1024 * 1024;
constexpr qint64 kLockLimitBytes = 16 * 1024 * 1024;

class ScopedFd {
public:
    explicit ScopedFd(int fd = -1) : m_fd(fd) {}
    ~ScopedFd()
    {
        if (m_fd >= 0)
            ::close(m_fd);
    }

    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;
    ScopedFd(ScopedFd &&other) noexcept : m_fd(other.m_fd)
    {
        other.m_fd = -1;
    }
    ScopedFd &operator=(ScopedFd &&other) noexcept
    {
        if (this == &other)
            return *this;
        if (m_fd >= 0)
            ::close(m_fd);
        m_fd = other.m_fd;
        other.m_fd = -1;
        return *this;
    }

    int get() const { return m_fd; }

private:
    int m_fd;
};

int openDirectoryWithoutSymlinks(const QString &absolutePath)
{
    const QByteArray encodedPath = QFile::encodeName(absolutePath);
    if (encodedPath.isEmpty() || encodedPath.front() != '/')
        return -1;

    int current = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (current < 0)
        return -1;
    for (const QByteArray &component : encodedPath.split('/')) {
        if (component.isEmpty() || component == ".")
            continue;
        if (component == "..") {
            ::close(current);
            return -1;
        }
        const int next = ::openat(current, component.constData(),
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        ::close(current);
        if (next < 0)
            return -1;
        current = next;
    }
    return current;
}

bool readDirectFile(int rootFd, const QString &name, qint64 sizeLimit,
                    QByteArray *bytes, QString *state, QString *detail)
{
    const QByteArray encodedName = QFile::encodeName(name);
    struct stat observedStat {};
    if (::fstatat(rootFd, encodedName.constData(), &observedStat,
                  AT_SYMLINK_NOFOLLOW) != 0) {
        if (errno == ENOENT) {
            *state = QStringLiteral("missing");
            *detail = QStringLiteral("范围内未找到 %1。未据此推断项目没有依赖。")
                          .arg(name);
            return false;
        }
        *state = QStringLiteral("unavailable");
        *detail = QStringLiteral("无法确认登记根目录内的 %1。")
                      .arg(name);
        return false;
    }
    if (S_ISLNK(observedStat.st_mode)) {
        *state = QStringLiteral("unsafe_path");
        *detail = QStringLiteral("%1 是符号链接；为保持登记根边界，本次未跟随读取。")
                      .arg(name);
        return false;
    }
    if (!S_ISREG(observedStat.st_mode)) {
        *state = QStringLiteral("unavailable");
        *detail = QStringLiteral("%1 不是普通文件。")
                      .arg(name);
        return false;
    }
    if (observedStat.st_size < 0 || observedStat.st_size > sizeLimit) {
        *state = QStringLiteral("too_large");
        *detail = QStringLiteral("%1 超出本地只读解析的大小上限。")
                      .arg(name);
        return false;
    }

    const int openedFd = ::openat(rootFd, encodedName.constData(),
                                  O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    const int openError = errno;
    ScopedFd file(openedFd);
    if (file.get() < 0) {
        *state = openError == ELOOP ? QStringLiteral("unsafe_path")
                                    : QStringLiteral("unavailable");
        *detail = openError == ELOOP
            ? QStringLiteral("%1 在读取前变为符号链接；本次未跟随读取。")
                  .arg(name)
            : QStringLiteral("无法读取登记根目录内的 %1。")
                  .arg(name);
        return false;
    }

    struct stat openedStat {};
    if (::fstat(file.get(), &openedStat) != 0 || !S_ISREG(openedStat.st_mode)
        || openedStat.st_dev != observedStat.st_dev
        || openedStat.st_ino != observedStat.st_ino) {
        *state = QStringLiteral("unavailable");
        *detail = QStringLiteral("%1 在检查期间发生变化；本次未使用该证据。")
                      .arg(name);
        return false;
    }
    if (openedStat.st_size < 0 || openedStat.st_size > sizeLimit) {
        *state = QStringLiteral("too_large");
        *detail = QStringLiteral("%1 超出本地只读解析的大小上限。")
                      .arg(name);
        return false;
    }

    bytes->clear();
    bytes->reserve(static_cast<qsizetype>(openedStat.st_size));
    char chunk[64 * 1024];
    while (true) {
        const ssize_t count = ::read(file.get(), chunk, sizeof(chunk));
        if (count < 0) {
            if (errno == EINTR)
                continue;
            bytes->clear();
            *state = QStringLiteral("unavailable");
            *detail = QStringLiteral("读取登记根目录内的 %1 时发生文件错误。")
                          .arg(name);
            return false;
        }
        if (count == 0)
            break;
        if (bytes->size() > sizeLimit - count) {
            bytes->clear();
            *state = QStringLiteral("too_large");
            *detail = QStringLiteral("%1 超出本地只读解析的大小上限。")
                          .arg(name);
            return false;
        }
        bytes->append(chunk, static_cast<qsizetype>(count));
    }
    *state = QStringLiteral("read");
    *detail = QStringLiteral("仅从登记根目录读取 %1。")
                  .arg(name);
    return true;
}

bool inspectDirectEntry(int rootFd, const QString &name, bool *exists)
{
    const QByteArray encodedName = QFile::encodeName(name);
    struct stat entryStat {};
    if (::fstatat(rootFd, encodedName.constData(), &entryStat,
                  AT_SYMLINK_NOFOLLOW) == 0) {
        *exists = true;
        return true;
    }
    if (errno == ENOENT) {
        *exists = false;
        return true;
    }
    return false;
}

QJsonObject parseObject(const QByteArray &bytes, const QString &name,
                        QString *state, QString *detail);

int openDirectDirectory(int parentFd, const QString &name,
                        QString *state, QString *detail)
{
    const QByteArray encodedName = QFile::encodeName(name);
    struct stat observedStat {};
    if (::fstatat(parentFd, encodedName.constData(), &observedStat,
                  AT_SYMLINK_NOFOLLOW) != 0) {
        *state = errno == ENOENT ? QStringLiteral("missing")
                                 : QStringLiteral("unavailable");
        *detail = errno == ENOENT
            ? QStringLiteral("未在限定位置找到目录 %1。") .arg(name)
            : QStringLiteral("无法确认限定位置中的目录 %1。") .arg(name);
        return -1;
    }
    if (S_ISLNK(observedStat.st_mode)) {
        *state = QStringLiteral("unsafe_path");
        *detail = QStringLiteral("目录 %1 是符号链接；本次未跟随读取。")
                      .arg(name);
        return -1;
    }
    if (!S_ISDIR(observedStat.st_mode)) {
        *state = QStringLiteral("unavailable");
        *detail = QStringLiteral("限定位置中的 %1 不是目录。")
                      .arg(name);
        return -1;
    }

    const int openedFd = ::openat(parentFd, encodedName.constData(),
                                  O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    const int openError = errno;
    if (openedFd < 0) {
        *state = openError == ELOOP ? QStringLiteral("unsafe_path")
            : openError == ENOENT ? QStringLiteral("missing")
                                  : QStringLiteral("unavailable");
        *detail = openError == ELOOP
            ? QStringLiteral("目录 %1 在检查期间变为符号链接；未跟随读取。")
                  .arg(name)
            : openError == ENOENT
                ? QStringLiteral("目录 %1 在检查期间消失。") .arg(name)
                : QStringLiteral("无法打开限定位置中的目录 %1。") .arg(name);
        return -1;
    }

    struct stat openedStat {};
    if (::fstat(openedFd, &openedStat) != 0 || !S_ISDIR(openedStat.st_mode)
        || openedStat.st_dev != observedStat.st_dev
        || openedStat.st_ino != observedStat.st_ino) {
        ::close(openedFd);
        *state = QStringLiteral("unavailable");
        *detail = QStringLiteral("目录 %1 在检查期间发生变化。") .arg(name);
        return -1;
    }
    return openedFd;
}

bool npmPackagePathComponents(const QString &packageName, QStringList *components)
{
    if (packageName.isEmpty() || packageName.size() > 214)
        return false;

    QStringList validationParts;
    QStringList pathParts;
    if (packageName.startsWith(QLatin1Char('@'))) {
        const qsizetype slash = packageName.indexOf(QLatin1Char('/'));
        if (slash <= 1 || slash != packageName.lastIndexOf(QLatin1Char('/'))
            || slash == packageName.size() - 1)
            return false;
        validationParts << packageName.mid(1, slash - 1)
                        << packageName.mid(slash + 1);
        pathParts << packageName.left(slash)
                  << packageName.mid(slash + 1);
    } else {
        if (packageName.contains(QLatin1Char('/'))
            || packageName.contains(QLatin1Char('@')))
            return false;
        validationParts << packageName;
        pathParts << packageName;
    }

    for (const QString &part : validationParts) {
        if (part.isEmpty() || part == QStringLiteral(".")
            || part == QStringLiteral("..")
            || part.startsWith(QLatin1Char('.'))
            || part.startsWith(QLatin1Char('_')))
            return false;
        for (const QChar character : part) {
            const ushort value = character.unicode();
            const bool allowed = (value >= 'a' && value <= 'z')
                || (value >= '0' && value <= '9')
                || value == '.' || value == '_' || value == '-';
            if (!allowed)
                return false;
        }
    }

    *components = QStringList{QStringLiteral("node_modules")};
    components->append(pathParts);
    return true;
}

void setInstallEvidenceUnknown(ProjectDependencyEvidence *dependency,
                               const QString &state, const QString &evidence,
                               const QString &detail)
{
    dependency->installedVersion = QStringLiteral("未知（未取得可核验的本地安装版本）");
    dependency->installedEvidence = evidence;
    dependency->installedEvidenceState = state;
    dependency->installedEvidenceDetail = detail;
}

void readInstalledDependencyVersion(int projectRootFd,
                                    ProjectDependencyEvidence *dependency)
{
    QStringList packageParts;
    if (!npmPackagePathComponents(dependency->name, &packageParts)) {
        setInstallEvidenceUnknown(dependency, QStringLiteral("unsupported_name"),
            QStringLiteral("未访问 node_modules：清单中的依赖名不是受支持的 npm 包名。"),
            QStringLiteral("无法安全构造精确包路径；没有读取任何安装元数据。"));
        return;
    }

    const QString relativeEvidence = packageParts.join(QLatin1Char('/'))
        + QStringLiteral("/package.json");
    QString state;
    QString detail;
    ScopedFd nodeModules(openDirectDirectory(projectRootFd,
        QStringLiteral("node_modules"), &state, &detail));
    if (nodeModules.get() < 0) {
        setInstallEvidenceUnknown(dependency, state, relativeEvidence,
            QStringLiteral("登记根目录的 %1：%2 这只描述目标路径，不证明其他运行上下文中没有该包。")
                .arg(relativeEvidence, detail));
        return;
    }

    int packageParentFd = nodeModules.get();
    ScopedFd scopeDirectory;
    qsizetype packageNameIndex = 1;
    if (dependency->name.startsWith(QLatin1Char('@'))) {
        scopeDirectory = ScopedFd(openDirectDirectory(nodeModules.get(),
            packageParts.at(1), &state, &detail));
        if (scopeDirectory.get() < 0) {
            setInstallEvidenceUnknown(dependency, state, relativeEvidence,
                QStringLiteral("登记根目录的 %1：%2 这只描述目标路径，不证明其他运行上下文中没有该包。")
                    .arg(relativeEvidence, detail));
            return;
        }
        packageParentFd = scopeDirectory.get();
        packageNameIndex = 2;
    }

    ScopedFd packageDirectory(openDirectDirectory(packageParentFd,
        packageParts.at(packageNameIndex), &state, &detail));
    if (packageDirectory.get() < 0) {
        setInstallEvidenceUnknown(dependency, state, relativeEvidence,
            QStringLiteral("登记根目录的 %1：%2 这只描述目标路径，不证明其他运行上下文中没有该包。")
                .arg(relativeEvidence, detail));
        return;
    }

    QByteArray packageBytes;
    if (!readDirectFile(packageDirectory.get(), QStringLiteral("package.json"),
                        kManifestLimitBytes, &packageBytes, &state, &detail)) {
        setInstallEvidenceUnknown(dependency, state, relativeEvidence,
            QStringLiteral("登记根目录的 %1：%2 这只描述目标路径，不证明其他运行上下文中没有该包。")
                .arg(relativeEvidence, detail));
        return;
    }

    QString parseState;
    QString parseDetail;
    const QJsonObject package = parseObject(packageBytes,
        relativeEvidence, &parseState, &parseDetail);
    if (parseState != QStringLiteral("valid")) {
        setInstallEvidenceUnknown(dependency, QStringLiteral("invalid"),
            relativeEvidence,
            QStringLiteral("登记根目录的 %1 无法解析：%2")
                .arg(relativeEvidence, parseDetail));
        return;
    }

    const QJsonValue packageIdentity = package.value(QStringLiteral("name"));
    if (!packageIdentity.isString()
        || packageIdentity.toString() != dependency->name) {
        setInstallEvidenceUnknown(dependency, QStringLiteral("identity_mismatch"),
            relativeEvidence,
            QStringLiteral("%1 的 name 字段与清单直接依赖 %2 不一致或缺失；未猜测别名/链接归属。")
                .arg(relativeEvidence, dependency->name));
        return;
    }

    const QJsonValue packageVersion = package.value(QStringLiteral("version"));
    const QString version = packageVersion.isString()
        ? packageVersion.toString().trimmed() : QString{};
    if (version.isEmpty()) {
        setInstallEvidenceUnknown(dependency, QStringLiteral("invalid_version"),
            relativeEvidence,
            QStringLiteral("%1 的匹配包身份没有可读取的字符串 version。")
                .arg(relativeEvidence));
        return;
    }

    dependency->installedVersion = version;
    dependency->installedEvidence = relativeEvidence;
    dependency->installedEvidenceState = QStringLiteral("valid");
    dependency->installedEvidenceDetail = QStringLiteral(
        "本次从登记根目录的 %1 读取；这不证明 Node 模块解析或进程加载结果。")
            .arg(relativeEvidence);
}

QJsonObject parseObject(const QByteArray &bytes, const QString &name,
                        QString *state, QString *detail)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        *state = QStringLiteral("invalid");
        *detail = QStringLiteral("%1 不是有效 JSON 对象（偏移 %2）。")
                      .arg(name).arg(error.offset);
        return {};
    }
    *state = QStringLiteral("valid");
    *detail = QStringLiteral("%1 JSON 结构可解析。")
                  .arg(name);
    return document.object();
}

QString packageNameFromLockPath(const QString &path)
{
    const QString marker = QStringLiteral("node_modules/");
    const qsizetype index = path.lastIndexOf(marker);
    if (index < 0)
        return {};
    return path.mid(index + marker.size());
}

struct DeclaredDependency {
    QString constraint;
    QStringList kinds;
};

QMap<QString, QString> resolvedDirectVersions(const QJsonObject &lock,
                                               QString *state,
                                               QString *detail)
{
    QMap<QString, QString> versions;
    const QJsonValue lockVersionValue = lock.value(QStringLiteral("lockfileVersion"));
    if (!lockVersionValue.isDouble()) {
        *state = QStringLiteral("unsupported");
        *detail = QStringLiteral("package-lock.json 缺少可验证的 lockfileVersion。 ");
        return versions;
    }
    const int lockVersion = lockVersionValue.toInt(-1);
    if (lockVersion < 1 || lockVersion > 3) {
        *state = QStringLiteral("unsupported");
        *detail = QStringLiteral("package-lock.json 的 lockfileVersion %1 暂不支持。")
                      .arg(lockVersion);
        return versions;
    }

    if (lockVersion >= 2 && lock.value(QStringLiteral("packages")).isObject()) {
        const QJsonObject packages = lock.value(QStringLiteral("packages")).toObject();
        for (auto it = packages.constBegin(); it != packages.constEnd(); ++it) {
            const QString name = packageNameFromLockPath(it.key());
            if (name.isEmpty() || !it.value().isObject())
                continue;
            const QString version = it.value().toObject()
                .value(QStringLiteral("version")).toString().trimmed();
            if (version.isEmpty())
                continue;
            // The last node_modules segment is the package itself. Nested copies
            // are not interchangeable with the root dependency resolution.
            if (it.key() == QStringLiteral("node_modules/") + name)
                versions.insert(name, version);
        }
        *state = QStringLiteral("valid");
        *detail = QStringLiteral("从 package-lock.json 的 packages 根解析项提取锁定版本；未读取 node_modules。 ");
        return versions;
    }

    const QJsonValue dependenciesValue = lock.value(QStringLiteral("dependencies"));
    if (!dependenciesValue.isObject()) {
        *state = QStringLiteral("invalid");
        *detail = QStringLiteral("package-lock.json 缺少可解析的 dependencies 或 packages 对象。 ");
        return versions;
    }
    const QJsonObject dependencies = dependenciesValue.toObject();
    for (auto it = dependencies.constBegin(); it != dependencies.constEnd(); ++it) {
        if (!it.value().isObject())
            continue;
        const QString version = it.value().toObject()
            .value(QStringLiteral("version")).toString().trimmed();
        if (!version.isEmpty())
            versions.insert(it.key(), version);
    }
    *state = QStringLiteral("valid");
    *detail = QStringLiteral("从 package-lock.json 的根 dependencies 项提取锁定版本；未读取 node_modules。 ");
    return versions;
}

} // namespace

ProjectDependencyAuditResult auditNpmProjectReadOnly(
    const QString &projectId, const QString &requestId,
    const QString &projectRoot, const QString &auditedAtUtc)
{
    ProjectDependencyAuditResult result;
    result.projectId = projectId;
    result.requestId = requestId;
    result.projectRoot = projectRoot;
    result.auditedAtUtc = auditedAtUtc;
    result.manifestEvidence = QStringLiteral("package.json");
    result.lockEvidence = QStringLiteral("package-lock.json");

    const QFileInfo rootInfo(projectRoot);
    const QString absoluteRoot = QDir::cleanPath(rootInfo.absoluteFilePath());
    const QString canonicalRoot = rootInfo.canonicalFilePath();
    if (!rootInfo.exists() || !rootInfo.isDir() || !rootInfo.isReadable()) {
        result.state = QStringLiteral("unavailable");
        result.manifestState = QStringLiteral("not_checked");
        result.lockState = QStringLiteral("not_checked");
        result.detail = QStringLiteral("登记项目目录已失效或当前不可读；没有判断为无依赖。 ");
        return result;
    }
    if (rootInfo.isSymLink() || canonicalRoot.isEmpty()
        || canonicalRoot != absoluteRoot) {
        result.state = QStringLiteral("unsafe_path");
        result.manifestState = QStringLiteral("not_checked");
        result.lockState = QStringLiteral("not_checked");
        result.detail = QStringLiteral("登记根目录不是稳定的规范目录路径；为防止符号链接扩大读取范围，本次未读取文件。 ");
        return result;
    }
    result.projectRoot = canonicalRoot;

    ScopedFd rootFd(openDirectoryWithoutSymlinks(canonicalRoot));
    if (rootFd.get() < 0) {
        result.state = QStringLiteral("unavailable");
        result.manifestState = QStringLiteral("not_checked");
        result.lockState = QStringLiteral("not_checked");
        result.detail = QStringLiteral(
            "无法安全打开登记根目录；路径包含不可验证的目录组件或当前不可访问。未读取项目文件。 ");
        return result;
    }

    QByteArray manifestBytes;
    QString manifestReadDetail;
    if (!readDirectFile(rootFd.get(), QStringLiteral("package.json"),
                        kManifestLimitBytes, &manifestBytes,
                        &result.manifestState, &manifestReadDetail)) {
        result.state = result.manifestState == QStringLiteral("missing")
            ? QStringLiteral("unsupported") : QStringLiteral("unavailable");
        result.lockState = QStringLiteral("not_checked");
        result.detail = manifestReadDetail;
        return result;
    }

    QString manifestParseDetail;
    const QJsonObject manifest = parseObject(manifestBytes,
        QStringLiteral("package.json"), &result.manifestState,
        &manifestParseDetail);
    if (result.manifestState != QStringLiteral("valid")) {
        result.state = QStringLiteral("unavailable");
        result.lockState = QStringLiteral("not_checked");
        result.detail = manifestParseDetail;
        return result;
    }

    QMap<QString, DeclaredDependency> declared;
    bool malformedSection = false;
    const QVector<QPair<QString, QString>> sections{
        {QStringLiteral("dependencies"), QStringLiteral("运行时")},
        {QStringLiteral("devDependencies"), QStringLiteral("开发")},
        {QStringLiteral("optionalDependencies"), QStringLiteral("可选")},
        {QStringLiteral("peerDependencies"), QStringLiteral("peer")}
    };
    for (const auto &section : sections) {
        const QJsonValue value = manifest.value(section.first);
        if (value.isUndefined())
            continue;
        if (!value.isObject()) {
            malformedSection = true;
            continue;
        }
        const QJsonObject items = value.toObject();
        for (auto it = items.constBegin(); it != items.constEnd(); ++it) {
            if (!it.value().isString()) {
                malformedSection = true;
                continue;
            }
            DeclaredDependency &dependency = declared[it.key()];
            dependency.constraint = it.value().toString();
            dependency.kinds.push_back(section.second);
        }
    }

    const QStringList lockCandidates{
        QStringLiteral("package-lock.json"), QStringLiteral("npm-shrinkwrap.json"),
        QStringLiteral("pnpm-lock.yaml"), QStringLiteral("yarn.lock"),
        QStringLiteral("bun.lock"), QStringLiteral("bun.lockb"),
        QStringLiteral("uv.lock"), QStringLiteral("Cargo.lock")};
    QStringList presentLockCandidates;
    bool lockCandidateInspectionFailed = false;
    for (const QString &name : lockCandidates) {
        bool exists = false;
        if (!inspectDirectEntry(rootFd.get(), name, &exists)) {
            lockCandidateInspectionFailed = true;
            break;
        }
        if (exists)
            presentLockCandidates.push_back(name);
    }

    QByteArray lockBytes;
    QString lockReadDetail;
    bool lockRead = false;
    if (lockCandidateInspectionFailed) {
        result.lockState = QStringLiteral("unavailable");
        lockReadDetail = QStringLiteral(
            "无法可靠检查登记根目录内的锁文件候选；锁定版本未知。 ");
    } else if (presentLockCandidates.size() > 1) {
        result.lockState = QStringLiteral("conflict");
        lockReadDetail = QStringLiteral(
            "登记根目录存在多个锁文件候选（%1）；未选择或读取其中任一锁文件。")
                .arg(presentLockCandidates.join(QStringLiteral("、")));
    } else if (presentLockCandidates.isEmpty()) {
        result.lockState = QStringLiteral("missing");
        lockReadDetail = QStringLiteral(
            "范围内未找到受支持的 package-lock.json；未据此推断项目没有依赖。");
    } else if (presentLockCandidates.front() != QStringLiteral("package-lock.json")) {
        result.lockState = QStringLiteral("unsupported");
        lockReadDetail = QStringLiteral(
            "检测到 %1，但本轮登记的 npm 审计只解析 package-lock.json；未读取或改写该锁文件。")
                .arg(presentLockCandidates.front());
    } else {
        lockRead = readDirectFile(rootFd.get(),
            QStringLiteral("package-lock.json"), kLockLimitBytes,
            &lockBytes, &result.lockState, &lockReadDetail);
    }
    QMap<QString, QString> lockedVersions;
    if (lockRead) {
        QString lockParseDetail;
        const QJsonObject lock = parseObject(lockBytes,
            QStringLiteral("package-lock.json"), &result.lockState,
            &lockParseDetail);
        if (result.lockState == QStringLiteral("valid"))
            lockedVersions = resolvedDirectVersions(lock, &result.lockState,
                                                     &lockParseDetail);
        lockReadDetail = lockParseDetail;
    }

    for (auto it = declared.cbegin(); it != declared.cend(); ++it) {
        ProjectDependencyEvidence dependency;
        dependency.name = it.key();
        dependency.dependencyKind = it.value().kinds.join(QStringLiteral("、"));
        dependency.declaredConstraint = it.value().constraint;
        dependency.lockedVersion = lockedVersions.value(it.key());
        dependency.lockEvidence = dependency.lockedVersion.isEmpty()
            ? QStringLiteral("package-lock.json 中未找到该直接依赖的根解析项")
            : QStringLiteral("package-lock.json#/packages/node_modules/%1")
                  .arg(it.key());
        dependency.state = dependency.lockedVersion.isEmpty()
            ? QStringLiteral("锁定版本未知") : QStringLiteral("已从锁文件解析");
        readInstalledDependencyVersion(rootFd.get(), &dependency);
        result.dependencies.push_back(std::move(dependency));
    }

    result.lockEvidence = lockReadDetail;
    const bool lockComplete = result.lockState == QStringLiteral("valid")
        && std::all_of(result.dependencies.cbegin(), result.dependencies.cend(),
                       [](const ProjectDependencyEvidence &dependency) {
                           return !dependency.lockedVersion.isEmpty();
                       });
    result.state = (!malformedSection && lockComplete)
        ? QStringLiteral("complete") : QStringLiteral("partial");
    if (malformedSection) {
        result.detail = QStringLiteral(
            "package.json 的部分依赖区不是字符串映射；有效依赖已保留，异常项未猜测。 ");
    } else if (result.lockState == QStringLiteral("missing")) {
        result.detail = QStringLiteral(
            "清单已解析；没有受支持的 package-lock.json，锁定版本未知。未判断为无依赖。 ");
    } else if (result.lockState == QStringLiteral("unsupported")) {
        result.detail = QStringLiteral(
            "清单已解析；锁文件格式或版本不在当前 npm 只读支持范围内，锁定版本未知。 ");
    } else if (result.lockState == QStringLiteral("conflict")) {
        result.detail = QStringLiteral(
            "清单已解析；多个锁文件候选无法证明唯一解析来源，锁定版本未知。 ");
    } else if (result.lockState != QStringLiteral("valid")) {
        result.detail = QStringLiteral(
            "清单已解析；锁文件损坏或不可读，锁定版本未知。 ");
    } else if (!lockComplete) {
        result.detail = QStringLiteral(
            "锁文件可解析，但部分直接依赖没有对应的根解析版本。 ");
    } else {
        result.detail = QStringLiteral(
            "已读取 npm 清单与锁文件中的直接依赖；实际安装版本和上游最新版本未检查。 ");
    }
    return result;
}

} // namespace ecosystem::core
