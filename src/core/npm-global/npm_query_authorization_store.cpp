#include "npm_query_authorization_store.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <unistd.h>

namespace ecosystem::inventory::npm_global {
namespace {

constexpr qsizetype max_authorization_file_size = 128 * 1024;
constexpr int max_authorization_count = 256;
constexpr auto npm_source_id = "npm-global";
constexpr auto npm_manager_id = "npm";
constexpr auto npm_query_operation = "npm.view.dist-tags";

QFileDevice::Permissions owner_only_file_permissions()
{
    return QFileDevice::ReadOwner | QFileDevice::WriteOwner;
}

QFileDevice::Permissions group_or_other_permissions()
{
    return QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
        | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
}

bool owned_by_current_user(const QFileInfo &info)
{
    return info.ownerId() == static_cast<uint>(::geteuid());
}

bool private_regular_file(const QFileInfo &info)
{
    const auto permissions = info.permissions();
    return info.isFile() && !info.isSymLink() && owned_by_current_user(info)
        && (permissions & group_or_other_permissions()) == QFileDevice::Permissions{}
        && permissions.testFlag(QFileDevice::ReadOwner)
        && permissions.testFlag(QFileDevice::WriteOwner);
}

bool private_authorization_directory(const QFileInfo &info)
{
    const auto permissions = info.permissions();
    const auto shared_write_permissions = QFileDevice::WriteGroup | QFileDevice::WriteOther;
    return info.isDir() && !info.isSymLink() && owned_by_current_user(info)
        && (permissions & shared_write_permissions) == QFileDevice::Permissions{}
        && permissions.testFlag(QFileDevice::ReadOwner)
        && permissions.testFlag(QFileDevice::WriteOwner)
        && permissions.testFlag(QFileDevice::ExeOwner);
}

bool valid_source_fingerprint(const QString &value)
{
    if (value.size() != 71 || !value.startsWith(QStringLiteral("sha256:")))
        return false;
    for (qsizetype i = 7; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9'))
              || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))))
            return false;
    }
    return true;
}

bool canonical_registry_url(const QString &value)
{
    const QUrl url(value, QUrl::StrictMode);
    return url.isValid()
        && (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https"))
        && !url.host().isEmpty()
        && url.userName().isEmpty()
        && url.password().isEmpty()
        && url.query().isEmpty()
        && url.fragment().isEmpty()
        && url.toString(QUrl::FullyEncoded) == value;
}

QString effective_channel(const ecosystem::core::InstalledInstance &instance)
{
    return QString::fromStdString(instance.identity.channel.empty()
        ? std::string("latest") : instance.identity.channel);
}

} // namespace

NpmQueryAuthorizationStore::NpmQueryAuthorizationStore(QString path, QObject *parent)
    : QObject(parent)
{
    if (path.isEmpty()) {
        const QString configDirectory = QStandardPaths::writableLocation(
            QStandardPaths::AppConfigLocation);
        if (!configDirectory.isEmpty())
            path = QDir(configDirectory).filePath(QStringLiteral("npm-query-authorizations.json"));
    }
    path_ = path.isEmpty() ? QString{} : QFileInfo(path).absoluteFilePath();
    load();
}

std::vector<ecosystem::core::SourceQueryAuthorization>
NpmQueryAuthorizationStore::authorizations() const
{
    return authorizations_;
}

std::optional<ecosystem::core::SourceQueryAuthorization>
NpmQueryAuthorizationStore::authorizationForInstance(const QString &instance_id) const
{
    const auto it = std::find_if(authorizations_.cbegin(), authorizations_.cend(),
        [&](const auto &authorization) {
            return QString::fromStdString(authorization.instance_id) == instance_id;
        });
    if (it == authorizations_.cend())
        return std::nullopt;
    return *it;
}

QString NpmQueryAuthorizationStore::authorizationStatus(const QString &instance_id,
                                                         const QString &package_id,
                                                         const QString &source_uri,
                                                         const QString &channel,
                                                         const QString &source_fingerprint) const
{
    if (!ready_)
        return QStringLiteral("storage_unavailable");
    const auto authorization = authorizationForInstance(instance_id);
    if (!authorization)
        return QStringLiteral("not_authorized");
    const bool matches = authorization->source_id == npm_source_id
        && authorization->package_id == package_id.toStdString()
        && authorization->source_uri == source_uri.toStdString()
        && authorization->channel == channel.toStdString()
        && authorization->operation == npm_query_operation
        && authorization->source_fingerprint == source_fingerprint.toStdString();
    return matches ? QStringLiteral("authorized") : QStringLiteral("stale");
}

bool NpmQueryAuthorizationStore::grantReadOnlyQuery(const QString &instance_id,
                                                     const QString &package_id,
                                                     const QString &source_uri,
                                                     const QString &channel,
                                                     const QString &source_fingerprint)
{
    if (!ready_) {
        storage_status_ = QStringLiteral("授权存储不可用，未保存授权");
        emit changed();
        return false;
    }

    ecosystem::core::SourceQueryAuthorization authorization;
    authorization.source_id = npm_source_id;
    authorization.instance_id = instance_id.toStdString();
    authorization.package_id = package_id.toStdString();
    authorization.source_uri = source_uri.toStdString();
    authorization.channel = channel.toStdString();
    authorization.operation = npm_query_operation;
    authorization.source_fingerprint = source_fingerprint.toStdString();
    if (!validAuthorization(authorization)) {
        storage_status_ = QStringLiteral("授权信息不完整或 Registry URL 不安全，未保存");
        emit changed();
        return false;
    }

    const auto existing = authorizationForInstance(instance_id);
    if (existing && existing->source_id == authorization.source_id
        && existing->package_id == authorization.package_id
        && existing->source_uri == authorization.source_uri
        && existing->channel == authorization.channel
        && existing->operation == authorization.operation
        && existing->source_fingerprint == authorization.source_fingerprint) {
        storage_status_ = QStringLiteral("此安装实例已获准进行只读检查");
        emit changed();
        return true;
    }

    const auto previous = authorizations_;
    authorizations_.erase(std::remove_if(authorizations_.begin(), authorizations_.end(),
        [&](const auto &entry) { return entry.instance_id == authorization.instance_id; }),
        authorizations_.end());
    authorizations_.push_back(std::move(authorization));
    if (!save()) {
        authorizations_ = previous;
        return false;
    }
    ++revision_;
    emit changed();
    return true;
}

bool NpmQueryAuthorizationStore::revoke(const QString &instance_id)
{
    if (!ready_) {
        storage_status_ = QStringLiteral("授权存储不可用，无法撤销");
        emit changed();
        return false;
    }
    const auto previousSize = authorizations_.size();
    authorizations_.erase(std::remove_if(authorizations_.begin(), authorizations_.end(),
        [&](const auto &authorization) {
            return QString::fromStdString(authorization.instance_id) == instance_id;
        }), authorizations_.end());
    if (authorizations_.size() == previousSize)
        return true;
    if (!save())
        return failClosedAfterPersistenceError(QStringLiteral("撤销未能保存"));
    ++revision_;
    emit changed();
    return true;
}

bool NpmQueryAuthorizationStore::reconcile(
    const std::vector<ecosystem::core::InstalledInstance> &instances,
    const std::vector<RegistryAudit> &audits)
{
    if (!ready_ || authorizations_.empty())
        return ready_;

    std::vector<ecosystem::core::SourceQueryAuthorization> retained;
    retained.reserve(authorizations_.size());
    for (const auto &authorization : authorizations_) {
        const auto instance = std::find_if(instances.cbegin(), instances.cend(),
            [&](const auto &candidate) {
                return candidate.instance_id.value == authorization.instance_id;
            });
        if (instance == instances.cend()
            || instance->identity.manager != npm_manager_id
            || instance->identity.package_id != authorization.package_id
            || effective_channel(*instance).toStdString() != authorization.channel) {
            continue;
        }

        const auto audit = std::find_if(audits.cbegin(), audits.cend(),
            [&](const RegistryAudit &candidate) {
                return candidate.instance_id.value == authorization.instance_id;
            });
        if (audit != audits.cend()) {
            if (audit->state == RegistryAuditState::unsafe
                || audit->state == RegistryAuditState::invalid_identity) {
                continue;
            }
            if (audit->query_eligible
                && (audit->source_evidence.source_uri != authorization.source_uri
                    || audit->source_evidence.channel != authorization.channel
                    || audit->source_fingerprint != authorization.source_fingerprint)) {
                continue;
            }
        }
        retained.push_back(authorization);
    }

    if (retained.size() == authorizations_.size())
        return true;
    authorizations_ = std::move(retained);
    if (!save())
        return failClosedAfterPersistenceError(QStringLiteral("配置变化后的授权失效未能保存"));
    ++revision_;
    emit changed();
    return true;
}

NpmAuthorizationFileResult NpmQueryAuthorizationStore::readAuthorizationFile(
    const QString &path)
{
    NpmAuthorizationFileResult result;
    const QFileInfo info(path);
    result.exists = info.exists();
    if (!result.exists) {
        result.valid = true;
        return result;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > max_authorization_file_size) {
        result.error = QStringLiteral("npm authorization file is unavailable or exceeds 128 KiB");
        return result;
    }
    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        result.error = QStringLiteral("npm authorization file must contain a JSON object");
        return result;
    }
    const QJsonObject root = document.object();
    if (root.size() != 2 || !root.value(QStringLiteral("schema_version")).isDouble()
        || !root.value(QStringLiteral("authorizations")).isArray()) {
        result.error = QStringLiteral("npm authorization file has an unsupported schema");
        return result;
    }
    const int schemaVersion = root.value(QStringLiteral("schema_version")).toInt(-1);
    if (schemaVersion == 1) {
        result.legacy_schema = true;
        result.error = QStringLiteral(
            "legacy npm authorizations lack a source fingerprint and must be reapproved");
        return result;
    }
    if (schemaVersion != 2) {
        result.error = QStringLiteral("npm authorization file has an unsupported schema");
        return result;
    }

    const QJsonArray entries = root.value(QStringLiteral("authorizations")).toArray();
    if (entries.size() > max_authorization_count) {
        result.error = QStringLiteral("npm authorization file has too many entries");
        return result;
    }
    const QSet<QString> expected_keys{
        QStringLiteral("source_id"), QStringLiteral("instance_id"),
        QStringLiteral("package_id"), QStringLiteral("source_uri"),
        QStringLiteral("channel"), QStringLiteral("operation"),
        QStringLiteral("source_fingerprint")};
    QSet<QString> seen_instances;
    for (const QJsonValue &entry_value : entries) {
        if (!entry_value.isObject()) {
            result.error = QStringLiteral("each npm authorization must be an object");
            return result;
        }
        const QJsonObject entry = entry_value.toObject();
        QSet<QString> actual_keys;
        for (auto it = entry.begin(); it != entry.end(); ++it)
            actual_keys.insert(it.key());
        if (actual_keys != expected_keys) {
            result.error = QStringLiteral("npm authorization entries must contain only the seven binding fields");
            return result;
        }

        ecosystem::core::SourceQueryAuthorization authorization;
        const auto read_string = [&](const QString &key, std::string &target) {
            const QJsonValue value = entry.value(key);
            if (!value.isString())
                return false;
            const QString text = value.toString();
            if (text.isEmpty() || text != text.trimmed())
                return false;
            target = text.toStdString();
            return true;
        };
        if (!read_string(QStringLiteral("source_id"), authorization.source_id)
            || !read_string(QStringLiteral("instance_id"), authorization.instance_id)
            || !read_string(QStringLiteral("package_id"), authorization.package_id)
            || !read_string(QStringLiteral("source_uri"), authorization.source_uri)
            || !read_string(QStringLiteral("channel"), authorization.channel)
            || !read_string(QStringLiteral("operation"), authorization.operation)
            || !read_string(QStringLiteral("source_fingerprint"), authorization.source_fingerprint)
            || !validAuthorization(authorization)) {
            result.error = QStringLiteral("npm authorization contains an empty, unsafe, or unsupported binding");
            return result;
        }
        const QString instance_id = QString::fromStdString(authorization.instance_id);
        if (seen_instances.contains(instance_id)) {
            result.error = QStringLiteral("npm authorization file contains a duplicate instance ID");
            return result;
        }
        seen_instances.insert(instance_id);
        result.authorizations.push_back(std::move(authorization));
    }
    result.valid = true;
    return result;
}

bool NpmQueryAuthorizationStore::load()
{
    if (path_.isEmpty()) {
        storage_status_ = QStringLiteral("无法确定本机授权存储位置");
        return false;
    }
    const QFileInfo info(path_);
    if (!info.exists()) {
        storage_status_ = QStringLiteral("尚无已保存的 npm 只读检查授权");
        return ready_ = true;
    }
    if (!private_authorization_directory(QFileInfo(info.absolutePath()))) {
        storage_status_ = QStringLiteral("授权目录所有者或写权限不安全，已拒绝读取");
        return false;
    }
    if (!private_regular_file(info)) {
        storage_status_ = QStringLiteral("授权文件权限或所有者不安全，已拒绝读取");
        return false;
    }
    const auto parsed = readAuthorizationFile(path_);
    if (parsed.legacy_schema) {
        if (QFile::remove(path_)) {
            storage_status_ = QStringLiteral("旧授权缺少来源指纹，已撤销并要求重新批准");
            return ready_ = true;
        }
        storage_status_ = QStringLiteral("旧授权缺少来源指纹且无法清除，查询保持关闭");
        return false;
    }
    if (!parsed.valid) {
        storage_status_ = QStringLiteral("授权文件无效，已拒绝读取：") + parsed.error;
        return false;
    }
    authorizations_ = parsed.authorizations;
    storage_status_ = QStringLiteral("已加载 %1 个实例的只读检查授权").arg(authorizations_.size());
    return ready_ = true;
}

bool NpmQueryAuthorizationStore::save()
{
    const QFileInfo path_info(path_);
    const QString directory_path = path_info.absolutePath();
    if (!QDir().mkpath(directory_path)) {
        storage_status_ = QStringLiteral("无法创建本机授权目录，未保存授权");
        return false;
    }
    const QFileInfo directory_info(directory_path);
    if (!private_authorization_directory(directory_info)) {
        storage_status_ = QStringLiteral("本机授权目录的所有者或写入权限不安全，未保存授权");
        return false;
    }
    if (path_info.exists() && !private_regular_file(path_info)) {
        storage_status_ = QStringLiteral("现有授权文件权限或所有者不安全，未覆盖");
        return false;
    }

    QJsonArray entries;
    for (const auto &authorization : authorizations_) {
        entries.append(QJsonObject{
            {QStringLiteral("source_id"), QString::fromStdString(authorization.source_id)},
            {QStringLiteral("instance_id"), QString::fromStdString(authorization.instance_id)},
            {QStringLiteral("package_id"), QString::fromStdString(authorization.package_id)},
            {QStringLiteral("source_uri"), QString::fromStdString(authorization.source_uri)},
            {QStringLiteral("channel"), QString::fromStdString(authorization.channel)},
            {QStringLiteral("operation"), QString::fromStdString(authorization.operation)},
            {QStringLiteral("source_fingerprint"), QString::fromStdString(authorization.source_fingerprint)}});
    }
    const QJsonObject root{
        {QStringLiteral("schema_version"), 2},
        {QStringLiteral("authorizations"), entries}};
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Compact);

    QSaveFile file(path_);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)
        || !file.setPermissions(owner_only_file_permissions())
        || file.write(data) != data.size()
        || !file.commit()) {
        file.cancelWriting();
        storage_status_ = QStringLiteral("无法安全保存本机授权文件");
        return false;
    }
    if (!private_regular_file(QFileInfo(path_))) {
        storage_status_ = QStringLiteral("保存后的授权文件权限不安全");
        return false;
    }
    storage_status_ = authorizations_.empty()
        ? QStringLiteral("本机授权已撤销并保存")
        : QStringLiteral("已保存 %1 个实例的只读检查授权").arg(authorizations_.size());
    ready_ = true;
    return true;
}

bool NpmQueryAuthorizationStore::failClosedAfterPersistenceError(const QString &operation)
{
    authorizations_.clear();
    const bool oldFileRemoved = !QFileInfo(path_).exists() || QFile::remove(path_);
    ready_ = oldFileRemoved;
    storage_status_ = oldFileRemoved
        ? operation + QStringLiteral("；已清除全部本机授权")
        : operation + QStringLiteral("；无法移除旧文件，本次运行已关闭全部 npm 查询");
    emit changed();
    return oldFileRemoved;
}

bool NpmQueryAuthorizationStore::validAuthorization(
    const ecosystem::core::SourceQueryAuthorization &authorization)
{
    const QString instance_id = QString::fromStdString(authorization.instance_id);
    const QString package_id = QString::fromStdString(authorization.package_id);
    const QString source_uri = QString::fromStdString(authorization.source_uri);
    const QString channel = QString::fromStdString(authorization.channel);
    const QString source_fingerprint = QString::fromStdString(authorization.source_fingerprint);
    return authorization.source_id == npm_source_id
        && authorization.operation == npm_query_operation
        && !instance_id.isEmpty() && instance_id == instance_id.trimmed()
        && !package_id.isEmpty() && package_id == package_id.trimmed()
        && !channel.isEmpty() && channel == channel.trimmed()
        && canonical_registry_url(source_uri)
        && valid_source_fingerprint(source_fingerprint);
}

} // namespace ecosystem::inventory::npm_global
