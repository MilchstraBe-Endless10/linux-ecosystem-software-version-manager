#include "qt_software_list_model.hpp"

#include <QString>

namespace ecosystem::core {

QtSoftwareListModel::QtSoftwareListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void QtSoftwareListModel::setRows(const std::vector<SoftwareRowDto> &rows)
{
    beginResetModel();
    rows_ = rows;
    endResetModel();
}

void QtSoftwareListModel::setSnapshot(const CoreSnapshot &snapshot)
{
    setRows(to_software_row_dtos(snapshot));
}

int QtSoftwareListModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return static_cast<int>(rows_.size());
}

QVariant QtSoftwareListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0
        || static_cast<std::size_t>(index.row()) >= rows_.size()) {
        return {};
    }

    const SoftwareRowDto &row = rows_[static_cast<std::size_t>(index.row())];

    switch (role) {
    case SoftwareIdRole:
        return QString::fromStdString(row.software_id);
    case InstanceIdRole:
        return QString::fromStdString(row.instance_id);
    case InstalledVersionRole:
        return QString::fromStdString(row.installed_version);
    case CandidateVersionRole:
        return QString::fromStdString(row.candidate_version);
    case UpdateStatusRole:
        return toString(row.update_status);
    case VersionRelationRole:
        return toString(row.version_relation);
    case CandidateTrustRole:
        return toString(row.candidate_trust);
    case CandidateRiskRole:
        return toString(row.candidate_risk);
    case IconNameRole:
        return QString::fromStdString(row.icon_name);
    case InstalledSourceRevisionRole:
        return QString::fromStdString(row.installed_source_revision);
    case InstalledSourceUriRole:
        return QString::fromStdString(row.installed_source_uri);
    case UpdateSourceRole:
        return QString::fromStdString(row.update_source.source_name);
    case UpdateSourceUriRole:
        return QString::fromStdString(row.update_source.source_uri);
    case UpdateChannelRole:
        return QString::fromStdString(row.update_source.channel);
    case UpdateCheckedAtUtcRole:
        return QString::fromStdString(row.update_source.checked_at_utc);
    case UpdateMetadataRevisionRole:
        return QString::fromStdString(row.update_source.metadata_revision);
    case UpdateFreshnessRole:
        return toString(row.update_source.freshness);
    case UpdateMetadataCachedRole:
        return row.update_source.metadata_cached
            ? QVariant(*row.update_source.metadata_cached) : QVariant{};
    case UpdateRemoteRefRole:
        return QString::fromStdString(row.update_source.remote_ref);
    case UpdateInstallationScopeRole:
        return QString::fromStdString(row.update_source.installation_scope);
    case UpdateInstallationRootRole:
        return QString::fromStdString(row.update_source.installation_root);
    case HistoricalInstallSourceStateRole:
        return toString(row.historical_source.state);
    case HistoricalInstallSourceNameRole:
        return QString::fromStdString(row.historical_source.source_name);
    case HistoricalInstallSourceUriRole:
        return QString::fromStdString(row.historical_source.source_uri);
    case HistoricalInstallSourceChannelRole:
        return QString::fromStdString(row.historical_source.channel);
    case UpdateExecutionAuthorizationRole:
        return toString(row.execution_authorization);
    case UpdateSourceEvidenceBasisRole:
        return toString(row.update_source.basis);
    case UpdateSourceConfigurationKeyRole:
        return QString::fromStdString(row.update_source.configuration_key);
    case UpdateCheckReasonRole:
        return toString(row.update_check_reason);
    case UpdateCheckDetailRole:
        return QString::fromStdString(row.update_check_detail);
    default:
        return {};
    }
}

QHash<int, QByteArray> QtSoftwareListModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[SoftwareIdRole] = "softwareId";
    roles[InstanceIdRole] = "instanceId";
    roles[InstalledVersionRole] = "installedVersion";
    roles[CandidateVersionRole] = "candidateVersion";
    roles[UpdateStatusRole] = "updateStatus";
    roles[VersionRelationRole] = "versionRelation";
    roles[CandidateTrustRole] = "candidateTrust";
    roles[CandidateRiskRole] = "candidateRisk";
    roles[IconNameRole] = "iconName";
    roles[InstalledSourceRevisionRole] = "installedSourceRevision";
    roles[InstalledSourceUriRole] = "installedSourceUri";
    roles[UpdateSourceRole] = "updateSource";
    roles[UpdateSourceUriRole] = "updateSourceUri";
    roles[UpdateChannelRole] = "updateChannel";
    roles[UpdateCheckedAtUtcRole] = "updateCheckedAtUtc";
    roles[UpdateMetadataRevisionRole] = "updateMetadataRevision";
    roles[UpdateFreshnessRole] = "updateFreshness";
    roles[UpdateMetadataCachedRole] = "updateMetadataCached";
    roles[UpdateRemoteRefRole] = "updateRemoteRef";
    roles[UpdateInstallationScopeRole] = "updateInstallationScope";
    roles[UpdateInstallationRootRole] = "updateInstallationRoot";
    roles[HistoricalInstallSourceStateRole] = "historicalInstallSourceState";
    roles[HistoricalInstallSourceNameRole] = "historicalInstallSourceName";
    roles[HistoricalInstallSourceUriRole] = "historicalInstallSourceUri";
    roles[HistoricalInstallSourceChannelRole] = "historicalInstallSourceChannel";
    roles[UpdateExecutionAuthorizationRole] = "updateExecutionAuthorization";
    roles[UpdateSourceEvidenceBasisRole] = "updateSourceEvidenceBasis";
    roles[UpdateSourceConfigurationKeyRole] = "updateSourceConfigurationKey";
    roles[UpdateCheckReasonRole] = "updateCheckReason";
    roles[UpdateCheckDetailRole] = "updateCheckDetail";
    return roles;
}

QString QtSoftwareListModel::toString(UpdateStatus status)
{
    switch (status) {
    case UpdateStatus::unknown:
        return QStringLiteral("unknown");
    case UpdateStatus::candidate:
        return QStringLiteral("candidate");
    case UpdateStatus::no_candidate:
        return QStringLiteral("no_candidate");
    case UpdateStatus::observed_revision_matches:
        return QStringLiteral("observed_revision_matches");
    case UpdateStatus::up_to_date:
        return QStringLiteral("up_to_date");
    case UpdateStatus::unavailable:
        return QStringLiteral("unavailable");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(VersionRelation relation)
{
    switch (relation) {
    case VersionRelation::unknown:
        return QStringLiteral("unknown");
    case VersionRelation::less:
        return QStringLiteral("less");
    case VersionRelation::equal:
        return QStringLiteral("equal");
    case VersionRelation::greater:
        return QStringLiteral("greater");
    case VersionRelation::incomparable:
        return QStringLiteral("incomparable");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(TrustSource source)
{
    switch (source) {
    case TrustSource::unknown:
        return QStringLiteral("unknown");
    case TrustSource::official:
        return QStringLiteral("official");
    case TrustSource::vendor:
        return QStringLiteral("vendor");
    case TrustSource::community:
        return QStringLiteral("community");
    case TrustSource::local:
        return QStringLiteral("local");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(UpdateRisk risk)
{
    switch (risk) {
    case UpdateRisk::unknown:
        return QStringLiteral("unknown");
    case UpdateRisk::low:
        return QStringLiteral("low");
    case UpdateRisk::medium:
        return QStringLiteral("medium");
    case UpdateRisk::high:
        return QStringLiteral("high");
    case UpdateRisk::critical:
        return QStringLiteral("critical");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(MetadataFreshness freshness)
{
    switch (freshness) {
    case MetadataFreshness::unknown:
        return QStringLiteral("unknown");
    case MetadataFreshness::fresh:
        return QStringLiteral("fresh");
    case MetadataFreshness::stale:
        return QStringLiteral("stale");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(InstallSourceEvidenceState state)
{
    switch (state) {
    case InstallSourceEvidenceState::unknown:
        return QStringLiteral("unknown");
    case InstallSourceEvidenceState::manager_metadata_observed:
        return QStringLiteral("manager_metadata_observed");
    case InstallSourceEvidenceState::user_confirmed:
        return QStringLiteral("user_confirmed");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(UpdateExecutionAuthorization authorization)
{
    switch (authorization) {
    case UpdateExecutionAuthorization::not_granted:
        return QStringLiteral("not_granted");
    case UpdateExecutionAuthorization::granted:
        return QStringLiteral("granted");
    }
    return QStringLiteral("not_granted");
}

QString QtSoftwareListModel::toString(UpdateSourceEvidenceBasis basis)
{
    switch (basis) {
    case UpdateSourceEvidenceBasis::unknown:
        return QStringLiteral("unknown");
    case UpdateSourceEvidenceBasis::install_metadata:
        return QStringLiteral("install_metadata");
    case UpdateSourceEvidenceBasis::current_manager_configuration:
        return QStringLiteral("current_manager_configuration");
    case UpdateSourceEvidenceBasis::current_manager_query:
        return QStringLiteral("current_manager_query");
    case UpdateSourceEvidenceBasis::user_confirmed:
        return QStringLiteral("user_confirmed");
    }
    return QStringLiteral("unknown");
}

QString QtSoftwareListModel::toString(UpdateCheckReason reason)
{
    switch (reason) {
    case UpdateCheckReason::unspecified:
        return QStringLiteral("unspecified");
    case UpdateCheckReason::foreign_package_outside_sync_databases:
        return QStringLiteral("foreign_package_outside_sync_databases");
    case UpdateCheckReason::cancelled:
        return QStringLiteral("cancelled");
    case UpdateCheckReason::not_authorized:
        return QStringLiteral("not_authorized");
    case UpdateCheckReason::not_attempted:
        return QStringLiteral("not_attempted");
    case UpdateCheckReason::failed:
        return QStringLiteral("failed");
    case UpdateCheckReason::source_stale:
        return QStringLiteral("source_stale");
    }
    return QStringLiteral("unspecified");
}

} // namespace ecosystem::core
