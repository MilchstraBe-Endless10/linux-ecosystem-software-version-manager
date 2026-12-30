#pragma once

#include "npm_global_adapter.hpp"

#include <QObject>
#include <QString>
#include <optional>
#include <vector>

namespace ecosystem::inventory::npm_global {

struct NpmAuthorizationFileResult {
    bool valid = false;
    bool exists = false;
    bool legacy_schema = false;
    std::vector<ecosystem::core::SourceQueryAuthorization> authorizations;
    QString error;
};

class NpmQueryAuthorizationStore final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString storageStatus READ storageStatus NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit NpmQueryAuthorizationStore(QString path = {}, QObject *parent = nullptr);

    bool ready() const { return ready_; }
    QString storageStatus() const { return storage_status_; }
    int revision() const { return revision_; }
    std::vector<ecosystem::core::SourceQueryAuthorization> authorizations() const;
    std::optional<ecosystem::core::SourceQueryAuthorization> authorizationForInstance(
        const QString &instance_id) const;

    Q_INVOKABLE QString authorizationStatus(const QString &instance_id,
                                            const QString &package_id,
                                            const QString &source_uri,
                                            const QString &channel,
                                            const QString &source_fingerprint) const;
    Q_INVOKABLE bool grantReadOnlyQuery(const QString &instance_id,
                                        const QString &package_id,
                                        const QString &source_uri,
                                        const QString &channel,
                                        const QString &source_fingerprint);
    Q_INVOKABLE bool revoke(const QString &instance_id);

    bool reconcile(const std::vector<ecosystem::core::InstalledInstance> &instances,
                   const std::vector<RegistryAudit> &audits);

    static NpmAuthorizationFileResult readAuthorizationFile(const QString &path);

signals:
    void changed();

private:
    bool load();
    bool save();
    bool failClosedAfterPersistenceError(const QString &operation);
    static bool validAuthorization(const ecosystem::core::SourceQueryAuthorization &authorization);

    QString path_;
    QString storage_status_;
    std::vector<ecosystem::core::SourceQueryAuthorization> authorizations_;
    bool ready_ = false;
    int revision_ = 0;
};

} // namespace ecosystem::inventory::npm_global
