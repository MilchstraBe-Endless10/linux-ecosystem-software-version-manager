#include <QtQuickTest>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QCoreApplication>
#include <QColor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QAbstractListModel>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QHash>
#include <QSet>
#include <QImage>
#include <QDebug>
#include <QTimer>
#include <QTemporaryDir>
#include <QProcess>
#include <QThread>
#include <QUrl>
#include <QVariantMap>
#include <QVector>
#include <QTest>
#include <QStringList>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <memory>

#include "pacman_update_plan.hpp"
#include "pacman_update_execution.hpp"
#include "pacman_update_worker.hpp"
#include "../src/qtquick/system_theme_icon_provider.hpp"

namespace {
} // namespace

class FixtureInventoryModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QVariantList inventoryFilterCounts READ inventoryFilterCounts NOTIFY inventoryChanged)
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY inventoryChanged)
    Q_PROPERTY(int recordCount READ recordCount NOTIFY inventoryChanged)
    Q_PROPERTY(int observedUpdateCandidateCount READ observedUpdateCandidateCount NOTIFY inventoryChanged)
    Q_PROPERTY(int unresolvedUpdateCheckCount READ unresolvedUpdateCheckCount NOTIFY inventoryChanged)
    Q_PROPERTY(int updateCandidateFilterCount READ updateCandidateFilterCount NOTIFY inventoryChanged)
    Q_PROPERTY(int cliToolFilterCount READ cliToolFilterCount NOTIFY inventoryChanged)
    Q_PROPERTY(int systemPackageFilterCount READ systemPackageFilterCount NOTIFY inventoryChanged)
    Q_PROPERTY(int displayTotal READ visibleCount NOTIFY inventoryChanged)
    Q_PROPERTY(int packageCount READ packageCount CONSTANT)
    Q_PROPERTY(int desktopEntryCount READ desktopEntryCount CONSTANT)
    Q_PROPERTY(int desktopSoftwareCount READ desktopSoftwareCount CONSTANT)
    Q_PROPERTY(int matchedLauncherCount READ matchedLauncherCount CONSTANT)
    Q_PROPERTY(int flatpakInstanceCount READ flatpakInstanceCount CONSTANT)
    Q_PROPERTY(int rpmInstanceCount READ rpmInstanceCount CONSTANT)
    Q_PROPERTY(int dpkgInstanceCount READ dpkgInstanceCount CONSTANT)
    Q_PROPERTY(int npmGlobalPackageCount READ npmGlobalPackageCount CONSTANT)
    Q_PROPERTY(int pnpmGlobalPackageCount READ pnpmGlobalPackageCount CONSTANT)
    Q_PROPERTY(int bunGlobalPackageCount READ bunGlobalPackageCount CONSTANT)
    Q_PROPERTY(int pipxInstanceCount READ pipxInstanceCount CONSTANT)
    Q_PROPERTY(int miseInstanceCount READ miseInstanceCount CONSTANT)
    Q_PROPERTY(int uvInstanceCount READ uvInstanceCount NOTIFY inventoryChanged)
    Q_PROPERTY(int sourceErrorCount READ sourceErrorCount NOTIFY inventoryChanged)
    Q_PROPERTY(int sourceUnavailableCount READ sourceUnavailableCount NOTIFY inventoryChanged)
    Q_PROPERTY(int sourceNotInstalledCount READ sourceNotInstalledCount NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap systemHealth READ systemHealth NOTIFY inventoryChanged)
    Q_PROPERTY(int buildTimeMs READ buildTimeMs CONSTANT)
    Q_PROPERTY(int filterMode READ filterMode WRITE setFilterMode NOTIFY inventoryChanged)
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY inventoryChanged)
    Q_PROPERTY(QString scanStatus READ scanStatus CONSTANT)
    Q_PROPERTY(bool scanRunning READ scanRunning NOTIFY inventoryChanged)
    Q_PROPERTY(int releaseProxyPort MEMBER fixturePort NOTIFY inventoryChanged)
    Q_PROPERTY(bool scanUpdateCheckRequested READ scanUpdateCheckRequested NOTIFY inventoryChanged)
    Q_PROPERTY(bool scanCancelRequested READ scanCancelRequested NOTIFY inventoryChanged)
    Q_PROPERTY(QString completedRunId READ completedRunId NOTIFY inventoryChanged)
    Q_PROPERTY(QString agentCliInventoryCountLabel READ agentCliInventoryCountLabel NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList agentCliInstances READ agentCliInstances NOTIFY inventoryChanged)
    Q_PROPERTY(QString agentCliStatus READ agentCliStatus NOTIFY inventoryChanged)
    Q_PROPERTY(bool agentCliAutoUpdateEnabled READ agentCliAutoUpdateEnabled CONSTANT)
    Q_PROPERTY(QString agentCliAutoUpdateStatus READ agentCliAutoUpdateStatus CONSTANT)
    Q_PROPERTY(bool agentCliAutoUpdateBusy READ agentCliAutoUpdateBusy CONSTANT)
    Q_PROPERTY(QVariantList agentCliUpdateRecords READ agentCliUpdateRecords CONSTANT)
    Q_PROPERTY(QString agentCliPathContextLabel READ agentCliPathContextLabel NOTIFY inventoryChanged)
    Q_PROPERTY(QString sourceCenterStatus READ sourceCenterStatus CONSTANT)
    Q_PROPERTY(QString sourceAdapterEnablementStatus READ sourceAdapterEnablementStatus CONSTANT)
    Q_PROPERTY(QVariantList sourceAdapterItems READ sourceAdapterItems CONSTANT)
    Q_PROPERTY(QVariantList sourceEvidenceItems READ sourceEvidenceItems CONSTANT)
    Q_PROPERTY(bool sourceAdapterRecheckBusy READ sourceAdapterRecheckBusy CONSTANT)
    Q_PROPERTY(QVariantMap pacmanUpdatePlan READ pacmanUpdatePlan NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap aurDelegatedUpdatePlan READ aurDelegatedUpdatePlan NOTIFY inventoryChanged)
    Q_PROPERTY(QString aurDelegatedUpdateStatus READ aurDelegatedUpdateStatus NOTIFY inventoryChanged)
    Q_PROPERTY(int aurDelegatedExecuteCallCount READ aurDelegatedExecuteCallCount NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap desktopUpdatePlan READ desktopUpdatePlan NOTIFY inventoryChanged)
    Q_PROPERTY(QString desktopUpdateStatus READ desktopUpdateStatus NOTIFY inventoryChanged)
    Q_PROPERTY(bool desktopUpdateCheckBusy READ desktopUpdateCheckBusy NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap appImageReplacePreview READ appImageReplacePreview NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap appImageReplacePending READ appImageReplacePending NOTIFY inventoryChanged)
    Q_PROPERTY(QString appImageReplaceStatus READ appImageReplaceStatus NOTIFY inventoryChanged)
    Q_PROPERTY(bool appImageReplaceBusy READ appImageReplaceBusy NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList appImageReplaceRecords READ appImageReplaceRecords NOTIFY inventoryChanged)
    Q_PROPERTY(int desktopUpdateCheckCallCount READ desktopUpdateCheckCallCount NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap unifiedTaskQueue READ unifiedTaskQueue NOTIFY inventoryChanged)
    Q_PROPERTY(QString unifiedTaskQueueStatus READ unifiedTaskQueueStatus NOTIFY inventoryChanged)
    Q_PROPERTY(int unifiedTaskQueuePauseCallCount READ unifiedTaskQueuePauseCallCount NOTIFY inventoryChanged)
    Q_PROPERTY(int unifiedTaskQueueCancelCallCount READ unifiedTaskQueueCancelCallCount NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap recoveryDiagnostics READ recoveryDiagnostics NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList recoveryDiagnosticSubjects READ recoveryDiagnosticSubjects NOTIFY inventoryChanged)
    Q_PROPERTY(int recoveryDiagnosticSelectCallCount READ recoveryDiagnosticSelectCallCount NOTIFY inventoryChanged)
    Q_PROPERTY(bool pacmanAdapterEnabled READ pacmanAdapterEnabled CONSTANT)
    Q_PROPERTY(QVariantMap pacmanPreflight READ pacmanPreflight NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap pacmanUpdateConfirmation READ pacmanUpdateConfirmation NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap pacmanUpdateExecution READ pacmanUpdateExecution NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap pacmanUpdateVerification READ pacmanUpdateVerification NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList batchUpdateChoices READ batchUpdateChoices NOTIFY inventoryChanged)
    Q_PROPERTY(QStringList batchUpdateSelection READ batchUpdateSelection NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap batchUpdateVisibleSelectionState READ batchUpdateVisibleSelectionState NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList pacmanUpdateHistory READ pacmanUpdateHistory CONSTANT)
    Q_PROPERTY(int pacmanUpdateHistoryCount READ pacmanUpdateHistoryCount CONSTANT)
    Q_PROPERTY(int pacmanUpdateHistoryTotalCount READ pacmanUpdateHistoryTotalCount CONSTANT)
    Q_PROPERTY(QVariantMap pacmanHistoryRetentionSettings READ pacmanHistoryRetentionSettings CONSTANT)
    Q_PROPERTY(QVariantMap pacmanUpdateHistoryFilters READ pacmanUpdateHistoryFilters CONSTANT)
    Q_PROPERTY(QVariantMap pacmanHistoryFilterOptions READ pacmanHistoryFilterOptions CONSTANT)
    Q_PROPERTY(QString pacmanHistoryFilterStatus READ pacmanHistoryFilterStatus CONSTANT)
    Q_PROPERTY(QString pacmanHistoryPersistenceStatus READ pacmanHistoryPersistenceStatus CONSTANT)
    Q_PROPERTY(QVariantMap updateCheckPolicySettings READ updateCheckPolicySettings NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList updateCheckPolicyCategories READ updateCheckPolicyCategories NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList updateCheckPolicySources READ updateCheckPolicySources NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList updateCheckPolicyItems READ updateCheckPolicyItems NOTIFY inventoryChanged)
    Q_PROPERTY(QString updateCheckPolicyStatus READ updateCheckPolicyStatus NOTIFY inventoryChanged)
    Q_PROPERTY(QString checkScheduleStatus READ checkScheduleStatus NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList notificationHistory READ notificationHistory CONSTANT)
    Q_PROPERTY(int notificationHistoryCount READ notificationHistoryCount CONSTANT)
    Q_PROPERTY(int notificationHistoryTotalCount READ notificationHistoryTotalCount CONSTANT)
    Q_PROPERTY(int notificationUnreadCount READ notificationUnreadCount CONSTANT)
    Q_PROPERTY(int notificationPendingCount READ notificationPendingCount CONSTANT)
    Q_PROPERTY(QString notificationHistoryStatus READ notificationHistoryStatus CONSTANT)
    Q_PROPERTY(QVariantMap notificationHistoryFilters READ notificationHistoryFilters CONSTANT)
    Q_PROPERTY(int notificationHistoryRetentionDays READ notificationHistoryRetentionDays CONSTANT)
    Q_PROPERTY(bool desktopNotificationsEnabled READ desktopNotificationsEnabled NOTIFY inventoryChanged)
    Q_PROPERTY(bool doNotDisturbEnabled READ doNotDisturbEnabled NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantList desktopNotificationRules READ desktopNotificationRules NOTIFY inventoryChanged)
    Q_PROPERTY(QString desktopNotificationStatus READ desktopNotificationStatus NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap notificationDigestSettings READ notificationDigestSettings NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap notificationDigestPreview READ notificationDigestPreview NOTIFY inventoryChanged)
    Q_PROPERTY(QString notificationDigestStatus READ notificationDigestStatus NOTIFY inventoryChanged)
    Q_PROPERTY(QString notificationDigestDeliveryState READ notificationDigestDeliveryState NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap autoUpdateWhitelist READ autoUpdateWhitelist NOTIFY inventoryChanged)
    Q_PROPERTY(QString autoUpdateWhitelistStatus READ autoUpdateWhitelistStatus NOTIFY inventoryChanged)
    Q_PROPERTY(int pacmanPreflightCallCount READ pacmanPreflightCallCount CONSTANT)
    Q_PROPERTY(int pacmanConfirmationCallCount READ pacmanConfirmationCallCount CONSTANT)
    Q_PROPERTY(int updateExecutionCallCount READ updateExecutionCallCount CONSTANT)
    Q_PROPERTY(int fakeExecutionCallCount READ fakeExecutionCallCount CONSTANT)
    Q_PROPERTY(int manualCheckRequestCount READ manualCheckRequestCount NOTIFY inventoryChanged)
    Q_PROPERTY(QVariantMap fakeExecutionCommand READ fakeExecutionCommand NOTIFY inventoryChanged)
    Q_PROPERTY(QString sourceErrorSummary READ sourceErrorSummary CONSTANT)
    Q_PROPERTY(QString sourceUnavailableSummary READ sourceUnavailableSummary CONSTANT)
    Q_PROPERTY(QString sourceNotInstalledSummary READ sourceNotInstalledSummary CONSTANT)
    Q_PROPERTY(QStringList localScanDiagnosticLines READ localScanDiagnosticLines NOTIFY inventoryChanged)
    Q_PROPERTY(QString flatpakStatus READ sourceStatus CONSTANT)
    Q_PROPERTY(QString rpmStatus READ sourceStatus CONSTANT)
    Q_PROPERTY(QString miseStatus READ sourceStatus CONSTANT)
    Q_PROPERTY(bool stressTest READ stressTest CONSTANT)
    Q_PROPERTY(bool visualReference READ visualReference NOTIFY inventoryChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending NOTIFY inventoryChanged)
    Q_PROPERTY(int uvModelResetCount READ uvModelResetCount NOTIFY inventoryChanged)

public:
    enum Role {
        SoftwareIdRole = Qt::UserRole + 1,
        InstanceIdRole,
        DisplayNameRole,
        CategoryRole,
        CurrentVersionRole,
        LatestVersionRole,
        SourceRole,
        InstancesRole,
        StatusRole,
        UpdateStatusRole,
        RiskRole,
        IconNameRole,
        DescriptionRole,
        ScopeRole,
        DetailLineRole,
        IdentityManagerRole,
        IdentityScopeRole,
        InstallRootRole,
        IdentityPackageIdRole,
        ChannelRole,
        QualifierRole,
        ArchitectureRole,
        BranchRole,
        OriginRole,
        UpdateCheckedAtUtcRole,
        ProductCategoryRole
    };

    FixtureInventoryModel()
    {
        rows_ = {
            record("claude-code", "npm:user:claude-code", "Claude Code", "AI Agent CLI", "1.0.28", "npm 全局", "用户级"),
            record("claude-code", "mise:project:claude-code", "Claude Code", "AI Agent CLI", "1.0.21", "mise（复用）", "项目级"),
            record("claude-code", "official:system:claude-code", "Claude Code", "AI Agent CLI", "1.0.32", "官方包（手动）", "系统级"),
            record("cursor", "desktop:cursor", "Cursor", "桌面应用", "0.45.1", "官方包", "系统级"),
            record("python", "pacman:python", "Python", "开发工具", "3.11.8", "系统包", "系统级")
        };
        instances_ = {
            instance("npm:user:claude-code", "npm 全局", "1.0.28", "1.0.32", "可更新", "用户级", "npm"),
            instance("mise:project:claude-code", "mise（复用）", "1.0.21", "未检查", "需手动确认", "项目级", "mise"),
            instance("official:system:claude-code", "官方包（手动）", "1.0.32", "未检查", "最新", "系统级", "manual")
        };
        resetAgentCliFixture();
        update_check_policy_settings_ = {
            {QStringLiteral("paused"), false},
            {QStringLiteral("storageReady"), true},
            {QStringLiteral("storageStatus"), QStringLiteral("隔离 UI 交互夹具策略已加载。")},
            {QStringLiteral("globalHasOverride"), false},
            {QStringLiteral("globalEnabled"), true},
            {QStringLiteral("globalIntervalSeconds"), QString{}},
            {QStringLiteral("factorySystemIntervalSeconds"), QStringLiteral("86400")},
            {QStringLiteral("factoryOtherIntervalSeconds"), QStringLiteral("259200")},
            {QStringLiteral("backgroundChecksEnabled"), false},
            {QStringLiteral("automaticUpdatesEnabled"), false}
        };
        for (const auto &category : std::array<std::pair<const char *, const char *>, 9>{
                 std::pair{"system", "系统包与内核"}, std::pair{"agent", "AI Agent"},
                 std::pair{"cli", "CLI 工具"}, std::pair{"developer_tool", "开发工具"},
                 std::pair{"flatpak", "Flatpak 应用"}, std::pair{"appimage", "AppImage"},
                 std::pair{"standalone", "独立桌面软件"},
                 std::pair{"manual", "手动登记软件"},
                 std::pair{"uncategorized", "未分类"}}) {
            const bool system = QString::fromLatin1(category.first) == QStringLiteral("system");
            update_check_policy_categories_.push_back(QVariantMap{
                {QStringLiteral("id"), QString::fromLatin1(category.first)},
                {QStringLiteral("label"), QString::fromUtf8(category.second)},
                {QStringLiteral("factoryIntervalSeconds"), system ? QStringLiteral("86400")
                                                                   : QStringLiteral("259200")},
                {QStringLiteral("hasOverride"), false},
                {QStringLiteral("overrideEnabled"), true},
                {QStringLiteral("overrideIntervalSeconds"), QString{}},
                {QStringLiteral("effectiveEnabled"), true},
                {QStringLiteral("effectiveIntervalSeconds"), system ? QStringLiteral("86400")
                                                                      : QStringLiteral("259200")},
                {QStringLiteral("inheritedFrom"), QStringLiteral("factory")}});
        }
        for (const QVariantMap &row : rows_) {
            const QString name = row.value(QStringLiteral("displayName")).toString();
            const QString id = row.value(QStringLiteral("instanceId")).toString();
            const QString manager = row.value(QStringLiteral("identityManager")).toString();
            const QString scope = row.value(QStringLiteral("scope")).toString();
            update_check_policy_items_.push_back(QVariantMap{
                {QStringLiteral("instanceId"), id},
                {QStringLiteral("displayName"), name},
                {QStringLiteral("selectionLabel"), name + QStringLiteral(" · ") + manager
                    + QStringLiteral(" · ") + scope},
                {QStringLiteral("manager"), manager},
                {QStringLiteral("scope"), scope},
                {QStringLiteral("categoryId"), QStringLiteral("uncategorized")},
                {QStringLiteral("categoryLabel"), QStringLiteral("未分类")},
                {QStringLiteral("sourceKey"), QString{}},
                {QStringLiteral("sourceLabel"), QStringLiteral("来源待核实")},
                {QStringLiteral("effectiveEnabled"), true},
                {QStringLiteral("effectiveIntervalSeconds"), QStringLiteral("259200")},
                {QStringLiteral("hasOverride"), false},
                {QStringLiteral("overrideEnabled"), true},
                {QStringLiteral("overrideIntervalSeconds"), QString{}},
                {QStringLiteral("inheritedFrom"), QStringLiteral("factory")},
                {QStringLiteral("decision"), QStringLiteral("来源待核实")}});
        }
        roleNames_ = {
            {SoftwareIdRole, "softwareId"}, {InstanceIdRole, "instanceId"},
            {DisplayNameRole, "displayName"}, {CategoryRole, "category"},
            {CurrentVersionRole, "currentVersion"}, {LatestVersionRole, "latestVersion"},
            {SourceRole, "source"}, {InstancesRole, "instances"}, {StatusRole, "status"},
            {UpdateStatusRole, "updateStatus"},
            {RiskRole, "risk"}, {IconNameRole, "iconName"}, {DescriptionRole, "description"},
            {ScopeRole, "scope"}, {DetailLineRole, "detailLine"},
            {IdentityManagerRole, "identityManager"}, {IdentityScopeRole, "identityScope"},
            {InstallRootRole, "installRoot"}, {IdentityPackageIdRole, "identityPackageId"},
            {ChannelRole, "channel"}, {QualifierRole, "qualifier"},
            {ArchitectureRole, "architecture"}, {BranchRole, "branch"}, {OriginRole, "origin"},
            {UpdateCheckedAtUtcRole, "updateCheckedAtUtc"},
            {ProductCategoryRole, "productCategory"}
        };
        baseline_rows_ = rows_;
        baseline_instances_ = instances_;
    }

    ~FixtureInventoryModel() override
    {
        stopPacmanBrokerFixtureForTest();
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : visibleCount();
    }
    int recordCount() const { return rows_.size(); }
    bool matchesHomepageFilter(const QVariantMap &row, int filter) const
    {
        if (filter == 2)
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("桌面应用");
        if (filter == 12)
            return row.value(QStringLiteral("coreUpdateStatus")).toString()
                == QStringLiteral("candidate");
        if (filter == 13)
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("CLI 工具");
        if (filter == 14)
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("系统包与内核");
        if (filter == 15)
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("AI Agent");
        if (filter == 16)
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("开发工具");
        return true;
    }
    int visibleCount() const
    {
        if (filterMode_ != 2 && filterMode_ != 12 && filterMode_ != 13
            && filterMode_ != 14 && filterMode_ != 15 && filterMode_ != 16)
            return rows_.size();
        return static_cast<int>(std::count_if(rows_.cbegin(), rows_.cend(),
            [this](const QVariantMap &row) { return matchesHomepageFilter(row, filterMode_); }));
    }
    int sourceRowForVisibleIndex(int visibleIndex) const
    {
        if (visibleIndex < 0 || visibleIndex >= visibleCount())
            return -1;
        if (filterMode_ != 2 && filterMode_ != 12 && filterMode_ != 13
            && filterMode_ != 14 && filterMode_ != 15 && filterMode_ != 16)
            return visibleIndex;
        int matchingIndex = 0;
        for (int row = 0; row < rows_.size(); ++row) {
            if (!matchesHomepageFilter(rows_.at(row), filterMode_))
                continue;
            if (matchingIndex++ == visibleIndex)
                return row;
        }
        return -1;
    }
    int observedUpdateCandidateCount() const
    {
        int count = 0;
        for (const QVariantMap &row : rows_) {
            if (row.value(QStringLiteral("coreUpdateStatus")).toString()
                == QStringLiteral("candidate"))
                ++count;
        }
        return count;
    }
    int unresolvedUpdateCheckCount() const
    {
        int count = 0;
        for (const QVariantMap &row : rows_) {
            const QString status = row.value(QStringLiteral("coreUpdateStatus")).toString();
            if (status != QStringLiteral("candidate")
                && status != QStringLiteral("no_candidate")
                && status != QStringLiteral("up_to_date")
                && status != QStringLiteral("observed_revision_matches"))
                ++count;
        }
        return count;
    }
    int updateCandidateFilterCount() const { return observedUpdateCandidateCount(); }
    int cliToolFilterCount() const
    {
        return static_cast<int>(std::count_if(rows_.cbegin(), rows_.cend(), [](const auto &row) {
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("CLI 工具");
        }));
    }
    int systemPackageFilterCount() const
    {
        return static_cast<int>(std::count_if(rows_.cbegin(), rows_.cend(), [](const auto &row) {
            return row.value(QStringLiteral("productCategory")).toString()
                == QStringLiteral("系统包与内核");
        }));
    }
    int packageCount() const { return rows_.size(); }
    int desktopEntryCount() const { return 2; }
    int desktopSoftwareCount() const { return 1; }
    int matchedLauncherCount() const { return 1; }
    int flatpakInstanceCount() const { return 0; }
    int rpmInstanceCount() const { return 0; }
    int dpkgInstanceCount() const { return 0; }
    int npmGlobalPackageCount() const { return 3; }
    int pnpmGlobalPackageCount() const { return 0; }
    int bunGlobalPackageCount() const { return 0; }
    int pipxInstanceCount() const { return 0; }
    int miseInstanceCount() const { return 1; }
    Q_INVOKABLE QString managerInventoryCountLabel(const QString &manager) const
    {
        const QString key = manager.trimmed().toLower();
        if (key == QStringLiteral("npm")) return QStringLiteral("3");
        if (key == QStringLiteral("pnpm")) return QStringLiteral("0");
        if (key == QStringLiteral("uv")) return QStringLiteral("0");
        if (key == QStringLiteral("mise")) return QStringLiteral("1");
        return QStringLiteral("未知");
    }
    QVariantList inventoryFilterCounts() const
    {
        QVariantList counts;
        for (int mode = 0; mode <= 16; ++mode)
            counts.append(inventoryFilterCount(mode));
        return counts;
    }
    Q_INVOKABLE int inventoryFilterCount(int mode) const
    {
        int count = 0;
        for (const QVariantMap &row : rows_) {
            const QString softwareId = row.value(QStringLiteral("softwareId")).toString();
            const QString category = row.value(QStringLiteral("category")).toString();
            const QString productCategory = row.value(QStringLiteral("productCategory")).toString();
            const QString updateStatus = row.value(QStringLiteral("updateStatus")).toString();
            switch (mode) {
            case 0: ++count; break;
            case 1: if (softwareId.startsWith(QStringLiteral("pacman:"))) ++count; break;
            case 2: if (category.startsWith(QStringLiteral("桌面应用"))) ++count; break;
            case 3: if (softwareId.startsWith(QStringLiteral("npm:"))) ++count; break;
            case 12: if (updateStatus == QStringLiteral("candidate")) ++count; break;
            case 13: if (productCategory == QStringLiteral("cli")) ++count; break;
            case 14: if (productCategory == QStringLiteral("system")) ++count; break;
            case 15: if (productCategory == QStringLiteral("agent")) ++count; break;
            case 16: if (productCategory == QStringLiteral("developer_tool")) ++count; break;
            default: break;
            }
        }
        return count;
    }
    int uvInstanceCount() const
    {
        int count = 0;
        for (const QVariantMap &row : rows_) {
            if (row.value(QStringLiteral("identityManager")).toString() == QStringLiteral("uv"))
                ++count;
        }
        return count;
    }
    int sourceErrorCount() const { return source_error_count_; }
    int sourceUnavailableCount() const { return source_unavailable_count_; }
    int sourceNotInstalledCount() const { return 0; }
    QVariantMap systemHealth() const
    {
        const bool hasScan = !completed_run_id_.isEmpty();
        QVariantList checks;
        int passed = 0;
        const auto addCheck = [&](const QString &id, const QString &label, bool ok) {
            if (ok)
                ++passed;
            checks.push_back(QVariantMap{
                {QStringLiteral("id"), id}, {QStringLiteral("label"), label},
                {QStringLiteral("passed"), ok}});
        };
        addCheck(QStringLiteral("pacman"), QStringLiteral("pacman 清单"), hasScan);
        addCheck(QStringLiteral("npm"), QStringLiteral("npm 全局"), hasScan);
        addCheck(QStringLiteral("pnpm"), QStringLiteral("pnpm 全局"), hasScan);
        addCheck(QStringLiteral("bun"), QStringLiteral("Bun 全局"), hasScan);
        addCheck(QStringLiteral("uv"), QStringLiteral("uv 工具"), hasScan);
        addCheck(QStringLiteral("mise"), QStringLiteral("mise 工具"), hasScan);
        addCheck(QStringLiteral("desktop"), QStringLiteral("桌面入口"), hasScan);
        addCheck(QStringLiteral("storage"), QStringLiteral("存储空间"), true);
        addCheck(QStringLiteral("last_scan"), QStringLiteral("最后检查"), hasScan);
        const int total = checks.size();
        const int score = total > 0 ? qRound(100.0 * passed / total) : 0;
        return {
            {QStringLiteral("score"), score},
            {QStringLiteral("passed"), passed},
            {QStringLiteral("total"), total},
            {QStringLiteral("checks"), checks},
            {QStringLiteral("hasScan"), hasScan},
            {QStringLiteral("sourcesOk"), hasScan && source_error_count_ == 0
                && source_unavailable_count_ == 0},
            {QStringLiteral("sourceErrorCount"), source_error_count_},
            {QStringLiteral("sourceUnavailableCount"), source_unavailable_count_},
            {QStringLiteral("sourceNotInstalledCount"), 0},
            {QStringLiteral("storageOk"), true},
            {QStringLiteral("storageFreeBytes"), qint64(138) * 1024 * 1024 * 1024},
            {QStringLiteral("storageTotalBytes"), qint64(464) * 1024 * 1024 * 1024},
            {QStringLiteral("storageFreePercent"), 30},
            {QStringLiteral("lastScanMs"), hasScan
                ? QDateTime::currentMSecsSinceEpoch() - 120000 : qint64(0)},
            {QStringLiteral("scanRunning"), scan_running_}
        };
    }
    int buildTimeMs() const { return 1; }
    int filterMode() const { return filterMode_; }
    QString searchText() const { return searchText_; }
    QString scanStatus() const { return QStringLiteral("测试夹具"); }
    Q_PROPERTY(int managerProxyPort MEMBER managerFixturePort NOTIFY inventoryChanged)
    int managerFixturePort = 0;
    Q_INVOKABLE bool saveManagerProxyPort(int port) {
        if (port < 0 || port > 65535) return false;
        managerFixturePort = port;
        emit inventoryChanged();
        return true;
    }
    int fixturePort = 0;
    Q_INVOKABLE bool saveReleaseProxyPort(int port) {
        if (port < 0 || port > 65535) return false;
        fixturePort = port;
        emit inventoryChanged();
        return true;
    }
    bool scanRunning() const { return scan_running_; }
    bool scanUpdateCheckRequested() const { return scan_update_requested_; }
    bool scanCancelRequested() const { return scan_cancel_requested_; }
    QString completedRunId() const { return completed_run_id_; }
    QString agentCliInventoryCountLabel() const { return agent_cli_inventory_count_label_; }
    QVariantList agentCliInstances() const
    {
        ++agent_cli_instances_read_count_;
        return agent_cli_instances_;
    }
    Q_INVOKABLE int agentCliInstancesReadCountForTest() const
    {
        return agent_cli_instances_read_count_;
    }
    QString agentCliStatus() const { return QStringLiteral("测试模型中的 Agent/CLI 实例夹具。"); }
    bool agentCliAutoUpdateEnabled() const { return false; }
    QString agentCliAutoUpdateStatus() const { return QStringLiteral("测试模型未启用自动更新。"); }
    bool agentCliAutoUpdateBusy() const { return false; }
    QVariantList agentCliUpdateRecords() const { return {}; }
    Q_INVOKABLE bool setAgentCliAutoUpdateEnabled(bool) { return false; }
    Q_INVOKABLE QVariantMap runAgentCliAutoUpdateNow() { return {}; }
    Q_INVOKABLE QVariantMap updateAgentCliInstanceNow(const QString &) { return {}; }
    QString agentCliPathContextLabel() const { return QStringLiteral("隔离 PATH 夹具；不代表用户 Shell"); }
    QString sourceCenterStatus() const { return QStringLiteral("离屏 QML 夹具未提供来源扫描证据"); }
    QVariantList sourceAdapterItems() const { return {}; }
    QVariantList sourceEvidenceItems() const { return {}; }
    bool sourceAdapterRecheckBusy() const { return false; }
    QVariantMap pacmanUpdatePlan() const { return pacman_update_plan_; }
    QVariantMap aurDelegatedUpdatePlan() const { return aur_delegated_update_plan_; }
    QString aurDelegatedUpdateStatus() const { return aur_delegated_update_status_; }
    int aurDelegatedExecuteCallCount() const { return aur_delegated_execute_call_count_; }
    Q_INVOKABLE void selectAurPlanInstance(const QString &instanceId)
    {
        if (aur_selected_instance_id_ == instanceId)
            return;
        aur_selected_instance_id_ = instanceId;
        aur_delegated_update_plan_.clear();
        emit inventoryChanged();
    }
    Q_INVOKABLE QVariantMap generateAurDelegatedUpdatePlanForSelectedInstance()
    {
        if (aur_delegated_update_plan_.isEmpty()) {
            aur_delegated_update_plan_ = {
                {QStringLiteral("state"), QStringLiteral("blocked")},
                {QStringLiteral("stateLabel"), QStringLiteral("没有可用 AUR 候选")},
                {QStringLiteral("reason"), QStringLiteral("当前快照没有 AUR 候选。")},
                {QStringLiteral("executionAvailable"), false},
                {QStringLiteral("executionBlockedReason"), QStringLiteral("当前快照没有 AUR 候选。")},
                {QStringLiteral("instanceId"), aur_selected_instance_id_}};
        }
        emit inventoryChanged();
        return aur_delegated_update_plan_;
    }
    Q_INVOKABLE QVariantMap executeAurDelegatedUpdateForSelectedInstance()
    {
        if (!aur_delegated_update_plan_.value(QStringLiteral("executionAvailable")).toBool())
            return {{QStringLiteral("started"), false}};
        ++aur_delegated_execute_call_count_;
        aur_delegated_update_status_ =
            QStringLiteral("已委托 yay 在终端中更新 fixture-pkg；请在终端审阅 PKGBUILD 并确认。");
        emit inventoryChanged();
        return {{QStringLiteral("started"), true}};
    }
    Q_INVOKABLE int installAurDelegatedPlanRowForTest()
    {
        beginResetModel();
        QVariantMap row = record(QStringLiteral("fixture-aur-package"),
                                 QStringLiteral("pacman-system-fixture"),
                                 QStringLiteral("fixture-aur-package"),
                                 QStringLiteral("系统包与内核"), QStringLiteral("1.0-1"),
                                 QStringLiteral("系统包"), QStringLiteral("系统级"));
        row.insert(QStringLiteral("identityManager"), QStringLiteral("pacman"));
        row.insert(QStringLiteral("identityPackageId"), QStringLiteral("fixture-aur-package"));
        row.insert(QStringLiteral("coreUpdateStatus"), QStringLiteral("candidate"));
        row.insert(QStringLiteral("updateStatus"), QStringLiteral("可更新"));
        row.insert(QStringLiteral("latestVersion"), QStringLiteral("2.0-1"));
        row.insert(QStringLiteral("status"), QStringLiteral("可更新"));
        rows_ = {row};
        instances_ = {row};
        filterMode_ = 0;
        endResetModel();
        emit inventoryChanged();
        return 0;
    }
    Q_INVOKABLE void setAurDelegatedUpdatePlanForTest(bool available)
    {
        aur_delegated_update_plan_ = {
            {QStringLiteral("state"), available ? QStringLiteral("preview_incomplete")
                                                : QStringLiteral("blocked")},
            {QStringLiteral("stateLabel"), available
                ? QStringLiteral("可委托 helper 更新 · 需终端交互审阅")
                : QStringLiteral("没有可用 AUR 候选")},
            {QStringLiteral("reasonCode"), available
                ? QStringLiteral("delegated_helper_interactive")
                : QStringLiteral("candidate_absent")},
            {QStringLiteral("reason"), available
                ? QStringLiteral("委托 yay 在终端中交互更新；需审阅 PKGBUILD。")
                : QStringLiteral("当前快照没有 AUR 候选。")},
            {QStringLiteral("executionAvailable"), available},
            {QStringLiteral("instanceId"), aur_selected_instance_id_},
            {QStringLiteral("packageId"), available ? QStringLiteral("fixture-pkg") : QString{}},
            {QStringLiteral("scope"), available ? QStringLiteral("system") : QString{}},
            {QStringLiteral("installedVersion"), available ? QStringLiteral("1.0-1") : QString{}},
            {QStringLiteral("targetVersion"), available ? QStringLiteral("2.0-1") : QString{}},
            {QStringLiteral("helper"), available ? QStringLiteral("yay") : QString{}},
            {QStringLiteral("helperPath"), available ? QStringLiteral("/usr/bin/yay") : QString{}},
            {QStringLiteral("terminal"), available ? QStringLiteral("foot") : QString{}},
            {QStringLiteral("terminalPath"), available ? QStringLiteral("/usr/bin/foot") : QString{}},
            {QStringLiteral("commandLabel"), available
                ? QStringLiteral("yay -S --aur fixture-pkg") : QString{}},
            {QStringLiteral("launchCommandLabel"), available
                ? QStringLiteral("foot -H /usr/bin/yay -S --aur fixture-pkg") : QString{}},
            {QStringLiteral("sourceUri"), available
                ? QStringLiteral("https://aur.archlinux.org/packages/fixture-pkg") : QString{}},
            {QStringLiteral("pkgbuildUrl"), available
                ? QStringLiteral("https://aur.archlinux.org/cgit/aur.git/tree/PKGBUILD?h=fixture-pkg")
                : QString{}},
            {QStringLiteral("checkedAtUtc"), available
                ? QStringLiteral("2026-12-29T10:00:00Z") : QString{}},
            {QStringLiteral("candidateFreshness"), QStringLiteral("unknown")},
            {QStringLiteral("executionBlockedReason"), available
                ? QString{} : QStringLiteral("当前快照没有 AUR 候选。")},
            {QStringLiteral("delegatedByOmarchy"), false}};
        emit inventoryChanged();
    }
    QVariantMap desktopUpdatePlan() const { return desktop_update_plan_; }
    QString desktopUpdateStatus() const { return desktop_update_status_; }
    bool desktopUpdateCheckBusy() const { return false; }
    int desktopUpdateCheckCallCount() const { return desktop_update_check_call_count_; }
    QVariantMap appImageReplacePreview() const { return app_image_replace_preview_; }
    QVariantMap appImageReplacePending() const { return app_image_replace_pending_; }
    QString appImageReplaceStatus() const { return app_image_replace_status_; }
    bool appImageReplaceBusy() const { return app_image_replace_busy_; }
    QVariantList appImageReplaceRecords() const { return app_image_replace_records_; }
    Q_INVOKABLE int appImagePrepareCallCountForTest() const
    {
        return app_image_prepare_calls_;
    }
    Q_INVOKABLE int appImageConfirmCallCountForTest() const
    {
        return app_image_confirm_calls_;
    }
    Q_INVOKABLE int appImageRollbackCallCountForTest() const
    {
        return app_image_rollback_calls_;
    }
    Q_INVOKABLE void setAppImageReplacePlanForTest(bool ready)
    {
        if (desktop_update_plan_.isEmpty()
            || desktop_update_plan_.value(QStringLiteral("sourceKind")).toString().isEmpty()) {
            setDesktopUpdatePlanForTest(true);
        }
        desktop_update_plan_.insert(QStringLiteral("appImagePath"),
            QStringLiteral("/home/fixture/Applications/Fixture-1.0.0-x86_64.AppImage"));
        const QString sha256 = QStringLiteral(
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
        app_image_replace_preview_ = {
            {QStringLiteral("state"), ready ? QStringLiteral("ready") : QStringLiteral("blocked")},
            {QStringLiteral("stateLabel"), ready
                ? QStringLiteral("可准备安全替换（需显式确认）")
                : QStringLiteral("尚无候选检查记录")},
            {QStringLiteral("reason"), ready
                ? QStringLiteral("已找到候选检查记录与资产 SHA-256；准备后仍需显式确认才会下载并替换。")
                : QStringLiteral("请先完成只读检查并确认候选新版本（检查记录需含资产 SHA-256 摘要）。")},
            {QStringLiteral("canPrepare"), ready},
            {QStringLiteral("requiresConfirmation"), true},
            {QStringLiteral("instanceId"), desktop_selected_instance_id_},
            {QStringLiteral("displayName"), QStringLiteral("Fixture AppImage")},
            {QStringLiteral("targetPath"),
             QStringLiteral("/home/fixture/Applications/Fixture-1.0.0-x86_64.AppImage")},
            {QStringLiteral("installedVersion"), QStringLiteral("1.0.0")},
            {QStringLiteral("latestVersion"), ready ? QStringLiteral("2.0.0") : QString{}},
            {QStringLiteral("latestTag"), ready ? QStringLiteral("v2.0.0") : QString{}},
            {QStringLiteral("sourceKind"), QStringLiteral("appimage-gh-releases-zsync")},
            {QStringLiteral("sourceKindLabel"),
             QStringLiteral("AppImage .upd_info · gh-releases-zsync (latest)")},
            {QStringLiteral("sourceTarget"), QStringLiteral("fixture/app")},
            {QStringLiteral("assetPattern"), QStringLiteral("Fixture-*-x86_64.AppImage")},
            {QStringLiteral("assetName"), ready
                ? QStringLiteral("Fixture-2.0.0-x86_64.AppImage") : QString{}},
            {QStringLiteral("assetSize"), ready ? qlonglong(123456) : qlonglong(0)},
            {QStringLiteral("assetSizeLabel"), ready
                ? QStringLiteral("123456 字节") : QString{}},
            {QStringLiteral("assetSha256"), ready ? sha256 : QString{}},
            {QStringLiteral("downloadUrl"), ready
                ? QStringLiteral("https://github.com/fixture/app/releases/download/v2.0.0/Fixture-2.0.0-x86_64.AppImage")
                : QString{}},
            {QStringLiteral("checkId"), ready ? QStringLiteral("desktop-check-fixture") : QString{}},
            {QStringLiteral("notice"), QStringLiteral(
                "安全替换仅针对用户级、已验证 .upd_info 的 AppImage：需先有候选新版本的只读检查记录（含资产 SHA-256 摘要）；下载后校验大小 / SHA-256 / .upd_info 同源，原子替换并保留旧版备份；新文件权限 0700（不继承旧权限）；不执行 AppImage、不授予 B3 自动更新、不绕过系统级人工确认。")},
            {QStringLiteral("permissionNotice"), QStringLiteral(
                "新文件权限固定为 0700，不继承旧文件的权限位或扩展属性；旧版备份保留在同一目录，可显式回滚。")},
            {QStringLiteral("backupNotice"), QStringLiteral(
                "替换前先备份旧版；替换失败自动恢复旧版，成功后保留备份以便按哈希核验回滚。")},
            {QStringLiteral("systemBoundaryNotice"), QStringLiteral(
                "系统目录、root 拥有或父目录允许组/其他用户写入的目标会被阻止，需系统级人工确认，不由 GUI 替换。")}};
        app_image_replace_pending_.clear();
        emit inventoryChanged();
    }
    Q_INVOKABLE QVariantMap prepareAppImageReplacement()
    {
        ++app_image_prepare_calls_;
        if (!app_image_replace_preview_.value(QStringLiteral("canPrepare")).toBool()) {
            app_image_replace_pending_.clear();
            app_image_replace_status_ = QStringLiteral("未准备安全替换 · %1")
                .arg(app_image_replace_preview_.value(QStringLiteral("reason")).toString());
            emit inventoryChanged();
            return {{QStringLiteral("prepared"), false},
                    {QStringLiteral("detail"), app_image_replace_status_}};
        }
        app_image_replace_pending_ = app_image_replace_preview_;
        app_image_replace_status_ = QStringLiteral(
            "已准备安全替换计划，等待显式确认（尚未下载、校验或替换文件）。");
        emit inventoryChanged();
        return {{QStringLiteral("prepared"), true},
                {QStringLiteral("detail"), app_image_replace_status_}};
    }
    Q_INVOKABLE QVariantMap cancelAppImageReplacement()
    {
        app_image_replace_pending_.clear();
        app_image_replace_status_ = QStringLiteral("已取消待确认的 AppImage 安全替换。");
        emit inventoryChanged();
        return {{QStringLiteral("cancelled"), true},
                {QStringLiteral("detail"), app_image_replace_status_}};
    }
    Q_INVOKABLE QVariantMap confirmAppImageReplacement()
    {
        ++app_image_confirm_calls_;
        if (app_image_replace_pending_.isEmpty()
            || !app_image_replace_preview_.value(QStringLiteral("canPrepare")).toBool()) {
            app_image_replace_status_ = QStringLiteral("未开始安全替换 · 尚未准备安全替换计划。");
            emit inventoryChanged();
            return {{QStringLiteral("started"), false},
                    {QStringLiteral("detail"), app_image_replace_status_}};
        }
        const QVariantMap pending = app_image_replace_pending_;
        QVariantMap record{
            {QStringLiteral("replacementId"), QStringLiteral("appimage-replace-fixture-1")},
            {QStringLiteral("instanceId"), pending.value(QStringLiteral("instanceId"))},
            {QStringLiteral("checkId"), pending.value(QStringLiteral("checkId"))},
            {QStringLiteral("displayName"), pending.value(QStringLiteral("displayName"))},
            {QStringLiteral("targetPath"), pending.value(QStringLiteral("targetPath"))},
            {QStringLiteral("backupPath"),
             QStringLiteral("/home/fixture/Applications/.Fixture-1.0.0-x86_64.AppImage.cosmos-backup-fixture")},
            {QStringLiteral("sourceKind"), pending.value(QStringLiteral("sourceKind"))},
            {QStringLiteral("sourceKindLabel"), pending.value(QStringLiteral("sourceKindLabel"))},
            {QStringLiteral("sourceTarget"), pending.value(QStringLiteral("sourceTarget"))},
            {QStringLiteral("assetPattern"), pending.value(QStringLiteral("assetPattern"))},
            {QStringLiteral("assetName"), pending.value(QStringLiteral("assetName"))},
            {QStringLiteral("assetSize"), pending.value(QStringLiteral("assetSize"))},
            {QStringLiteral("assetSha256"), pending.value(QStringLiteral("assetSha256"))},
            {QStringLiteral("downloadUrl"), pending.value(QStringLiteral("downloadUrl"))},
            {QStringLiteral("installedVersion"), pending.value(QStringLiteral("installedVersion"))},
            {QStringLiteral("latestVersion"), pending.value(QStringLiteral("latestVersion"))},
            {QStringLiteral("latestTag"), pending.value(QStringLiteral("latestTag"))},
            {QStringLiteral("oldSha256"), QString(64, QLatin1Char('0'))},
            {QStringLiteral("newSha256"), pending.value(QStringLiteral("assetSha256"))},
            {QStringLiteral("oldSize"), 100},
            {QStringLiteral("newSize"), pending.value(QStringLiteral("assetSize"))},
            {QStringLiteral("newMode"), QStringLiteral("0700")},
            {QStringLiteral("verifiedByHash"), true},
            {QStringLiteral("verifiedByUpdinfo"), true},
            {QStringLiteral("state"), QStringLiteral("replaced")},
            {QStringLiteral("detail"), QStringLiteral(
                "已下载并校验大小、SHA-256 与 .upd_info 同源，原子替换成功；新文件权限 0700；旧版备份保留，可按哈希核验显式回滚。")},
            {QStringLiteral("startedAtUtc"), QStringLiteral("2026-12-29T13:50:00.000Z")},
            {QStringLiteral("finishedAtUtc"), QStringLiteral("2026-12-29T13:50:05.000Z")},
            {QStringLiteral("backupAvailable"), true},
            {QStringLiteral("rollbackAvailable"), true},
            {QStringLiteral("readOnly"), false}};
        app_image_replace_records_.prepend(record);
        app_image_replace_pending_.clear();
        app_image_replace_status_ = QStringLiteral(
            "已安全替换 AppImage：Fixture AppImage · 1.0.0 → 2.0.0 · SHA-256 / .upd_info 校验通过；旧版备份保留，可显式回滚。");
        emit inventoryChanged();
        return {{QStringLiteral("started"), true},
                {QStringLiteral("detail"), app_image_replace_status_}};
    }
    Q_INVOKABLE QVariantMap rollbackAppImageReplacement(const QString &replacementId)
    {
        ++app_image_rollback_calls_;
        for (int i = 0; i < app_image_replace_records_.size(); ++i) {
            QVariantMap record = app_image_replace_records_.at(i).toMap();
            if (record.value(QStringLiteral("replacementId")).toString() != replacementId)
                continue;
            record.insert(QStringLiteral("state"), QStringLiteral("rolled_back"));
            record.insert(QStringLiteral("backupAvailable"), false);
            record.insert(QStringLiteral("rollbackAvailable"), false);
            record.insert(QStringLiteral("detail"), QStringLiteral(
                "已按替换记录哈希核验并恢复旧版；当前目标为旧版备份内容，权限 0700。"));
            app_image_replace_records_[i] = record;
            app_image_replace_status_ = QStringLiteral(
                "已回滚 AppImage 到旧版并核验哈希：Fixture AppImage");
            emit inventoryChanged();
            return {{QStringLiteral("restored"), true},
                    {QStringLiteral("detail"), app_image_replace_status_}};
        }
        return {{QStringLiteral("restored"), false},
                {QStringLiteral("detail"), QStringLiteral("未找到对应的 AppImage 替换记录。")}};
    }
    Q_INVOKABLE void selectDesktopUpdatePlanInstance(const QString &instanceId)
    {
        if (desktop_selected_instance_id_ == instanceId)
            return;
        desktop_selected_instance_id_ = instanceId;
        desktop_update_plan_.clear();
        emit inventoryChanged();
    }
    Q_INVOKABLE QVariantMap generateDesktopUpdatePlanForSelectedInstance()
    {
        if (desktop_update_plan_.isEmpty()) {
            desktop_update_plan_ = {
                {QStringLiteral("state"), QStringLiteral("blocked")},
                {QStringLiteral("stateLabel"), QStringLiteral("尚未生成桌面入口只读检查计划")},
                {QStringLiteral("reason"), QStringLiteral("计划只基于当前扫描结果。")},
                {QStringLiteral("canCheck"), false},
                {QStringLiteral("checkBlockedReason"), QStringLiteral("当前测试夹具未设置可检查的桌面更新源。")},
                {QStringLiteral("instanceId"), desktop_selected_instance_id_},
                {QStringLiteral("readOnlyNotice"), QStringLiteral(
                    "只读检查：仅查询 GitHub Releases latest 元数据；不下载资产、不替换文件、不执行 AppImage 或安装程序。")}};
        }
        emit inventoryChanged();
        return desktop_update_plan_;
    }
    Q_INVOKABLE QVariantMap checkDesktopUpdateSourceForSelectedInstance()
    {
        if (!desktop_update_plan_.value(QStringLiteral("canCheck")).toBool())
            return {{QStringLiteral("started"), false}};
        ++desktop_update_check_call_count_;
        desktop_update_status_ = QStringLiteral("只读检查 · 发现新版本：发现新版本 2.0.0（已装 1.0.0）。");
        emit inventoryChanged();
        return {{QStringLiteral("started"), true}};
    }
    Q_INVOKABLE int installDesktopUpdateSourceRowForTest()
    {
        beginResetModel();
        QVariantMap row = record(QStringLiteral("desktop:fixture.desktop"),
                                 QStringLiteral("desktop:fixture.desktop"),
                                 QStringLiteral("Fixture AppImage"),
                                 QStringLiteral("桌面应用入口"), QStringLiteral("1.0.0"),
                                 QStringLiteral("AppImage · GitHub Releases (fixture/app)"),
                                 QStringLiteral("用户级入口"));
        row.insert(QStringLiteral("identityManager"), QStringLiteral("xdg-desktop"));
        row.insert(QStringLiteral("identityScope"), QStringLiteral("user"));
        row.insert(QStringLiteral("identityPackageId"), QStringLiteral("fixture.desktop"));
        rows_ = {row};
        instances_ = {row};
        filterMode_ = 0;
        endResetModel();
        emit inventoryChanged();
        return 0;
    }
    Q_INVOKABLE void setDesktopUpdatePlanForTest(bool canCheck)
    {
        desktop_update_plan_ = {
            {QStringLiteral("state"), canCheck ? QStringLiteral("ready") : QStringLiteral("blocked")},
            {QStringLiteral("stateLabel"), canCheck
                ? QStringLiteral("可只读检查 GitHub Releases latest")
                : QStringLiteral("不可执行只读检查")},
            {QStringLiteral("reason"), canCheck
                ? QString{} : QStringLiteral("网页应用，无本地更新源")},
            {QStringLiteral("checkBlockedReason"), canCheck
                ? QString{} : QStringLiteral("网页应用，无本地更新源")},
            {QStringLiteral("canCheck"), canCheck},
            {QStringLiteral("instanceId"), desktop_selected_instance_id_},
            {QStringLiteral("displayName"), QStringLiteral("Fixture AppImage")},
            {QStringLiteral("installedVersion"), QStringLiteral("1.0.0")},
            {QStringLiteral("sourceKind"), QStringLiteral("appimage-gh-releases-zsync")},
            {QStringLiteral("sourceKindLabel"),
             QStringLiteral("AppImage .upd_info · gh-releases-zsync (latest)")},
            {QStringLiteral("sourceTarget"), canCheck ? QStringLiteral("fixture/app") : QString{}},
            {QStringLiteral("assetPattern"), canCheck
                ? QStringLiteral("Fixture-*-x86_64.AppImage") : QString{}},
            {QStringLiteral("apiUrl"), canCheck
                ? QStringLiteral("https://api.github.com/repos/fixture/app/releases/latest") : QString{}},
            {QStringLiteral("detail"), canCheck
                ? QStringLiteral("gh-releases-zsync · latest 通道")
                : QStringLiteral("网页应用，无本地更新源")},
            {QStringLiteral("readOnlyNotice"), QStringLiteral(
                "只读检查：仅查询 GitHub Releases latest 元数据；不下载资产、不替换文件、不执行 AppImage 或安装程序。")}};
        emit inventoryChanged();
    }
    QVariantMap recoveryDiagnostics() const { return recovery_diagnostics_; }
    QVariantList recoveryDiagnosticSubjects() const { return recovery_subjects_; }
    int recoveryDiagnosticSelectCallCount() const { return recovery_select_calls_; }
    Q_INVOKABLE QVariantMap selectRecoveryDiagnosticSubject(const QString &subjectId)
    {
        ++recovery_select_calls_;
        if (!subjectId.isEmpty()
            && subjectId != recovery_diagnostics_.value(QStringLiteral("subjectId")).toString()) {
            if (!recovery_second_diagnostics_.isEmpty()
                && recovery_second_diagnostics_.value(QStringLiteral("subjectId")).toString()
                    == subjectId) {
                recovery_diagnostics_ = recovery_second_diagnostics_;
                emit inventoryChanged();
                return recovery_diagnostics_;
            }
            return {{QStringLiteral("ok"), false},
                    {QStringLiteral("detail"), QStringLiteral("未找到该诊断对象；未更改只读诊断选择。")}};
        }
        emit inventoryChanged();
        return recovery_diagnostics_;
    }
    Q_INVOKABLE void setRecoveryDiagnosticsForTest(bool withFault)
    {
        recovery_select_calls_ = 0;
        if (!withFault) {
            recovery_subjects_.clear();
            recovery_second_diagnostics_.clear();
            recovery_diagnostics_ = {
                {QStringLiteral("ok"), true},
                {QStringLiteral("readOnly"), true},
                {QStringLiteral("autoRollback"), false},
                {QStringLiteral("hasExecutableRecovery"), false},
                {QStringLiteral("kind"), QStringLiteral("none")},
                {QStringLiteral("kindLabel"), QStringLiteral("当前无待处理故障")},
                {QStringLiteral("subjectId"), QString{}},
                {QStringLiteral("subjectCount"), 0},
                {QStringLiteral("taskId"), QString{}},
                {QStringLiteral("knownFacts"), QVariantList{QStringLiteral("当前没有待核实、失败或需人工介入的任务记录。")}},
                {QStringLiteral("uncertainties"), QVariantList{QStringLiteral("未发现故障记录不等于系统绝对健康。")}},
                {QStringLiteral("potentialImpacts"), QVariantList{QStringLiteral("只读诊断不改变系统状态。")}},
                {QStringLiteral("actions"), QVariantList{QVariantMap{
                    {QStringLiteral("title"), QStringLiteral("查看任务历史与脱敏诊断")},
                    {QStringLiteral("confirmedFact"), QStringLiteral("当前没有待处理的故障记录。")},
                    {QStringLiteral("diagnosticBasis"), QStringLiteral("任务队列与来源检查均未报告失败。")},
                    {QStringLiteral("impactScope"), QStringLiteral("仅打开只读任务历史与诊断导出。")},
                    {QStringLiteral("riskLevel"), QStringLiteral("low")},
                    {QStringLiteral("riskLabel"), QStringLiteral("低")},
                    {QStringLiteral("changesSystem"), false},
                    {QStringLiteral("requiresAdmin"), false},
                    {QStringLiteral("executable"), false},
                    {QStringLiteral("guidance"), QStringLiteral("可导出脱敏诊断；不执行软件事务。")}}}},
                {QStringLiteral("logLines"), QVariantList{}},
                {QStringLiteral("notice"), QStringLiteral(
                    "只读诊断：不会自动回滚、不会重放写入、不会清除包锁或强杀进程；可执行操作均为人工指导，不提供未经验证的恢复按钮。")}};
            emit inventoryChanged();
            return;
        }
        recovery_subjects_ = QVariantList{
            QVariantMap{
                {QStringLiteral("subjectId"), QStringLiteral("task-unknown")},
                {QStringLiteral("kind"), QStringLiteral("interrupted_state_unknown")},
                {QStringLiteral("kindLabel"), QStringLiteral("状态待核实（安装中断 / 异常退出）")},
                {QStringLiteral("stateLabel"), QStringLiteral("状态待核实")},
                {QStringLiteral("title"), QStringLiteral("Fixture CLI 2.0.0 → 3.0.0")},
                {QStringLiteral("manager"), QStringLiteral("task_queue")},
                {QStringLiteral("sourceLabel"), QStringLiteral("统一任务队列 · 安装写入")},
                {QStringLiteral("target"), QStringLiteral("npm:fixture-cli")},
                {QStringLiteral("updatedAtUtc"), QStringLiteral("2026-12-29T12:00:00Z")}},
            QVariantMap{
                {QStringLiteral("subjectId"), QStringLiteral("task-failed")},
                {QStringLiteral("kind"), QStringLiteral("write_failed")},
                {QStringLiteral("kindLabel"), QStringLiteral("写入失败（不自动重试）")},
                {QStringLiteral("stateLabel"), QStringLiteral("失败")},
                {QStringLiteral("title"), QStringLiteral("Fixture CLI 1.0.0 → 2.0.0")},
                {QStringLiteral("manager"), QStringLiteral("task_queue")},
                {QStringLiteral("sourceLabel"), QStringLiteral("统一任务队列 · 安装写入")},
                {QStringLiteral("target"), QStringLiteral("npm:fixture-cli")},
                {QStringLiteral("updatedAtUtc"), QStringLiteral("2026-12-29T11:00:00Z")}}};
        recovery_diagnostics_ = {
            {QStringLiteral("ok"), true},
            {QStringLiteral("readOnly"), true},
            {QStringLiteral("autoRollback"), false},
            {QStringLiteral("hasExecutableRecovery"), false},
            {QStringLiteral("kind"), QStringLiteral("interrupted_state_unknown")},
            {QStringLiteral("kindLabel"), QStringLiteral("状态待核实（安装中断 / 异常退出）")},
            {QStringLiteral("subjectId"), QStringLiteral("task-unknown")},
            {QStringLiteral("subjectCount"), 2},
            {QStringLiteral("taskId"), QStringLiteral("task-unknown")},
            {QStringLiteral("manager"), QStringLiteral("统一任务队列 · 安装写入")},
            {QStringLiteral("sourceLabel"), QStringLiteral("统一任务队列 · 安装写入")},
            {QStringLiteral("target"), QStringLiteral("npm:fixture-cli")},
            {QStringLiteral("title"), QStringLiteral("Fixture CLI 2.0.0 → 3.0.0")},
            {QStringLiteral("stateLabel"), QStringLiteral("状态待核实")},
            {QStringLiteral("updatedAtUtc"), QStringLiteral("2026-12-29T12:00:00Z")},
            {QStringLiteral("knownFacts"), QVariantList{
                QStringLiteral("任务 ID：task-unknown"),
                QStringLiteral("当前状态：状态待核实")}},
            {QStringLiteral("uncertainties"), QVariantList{
                QStringLiteral("包数据库与实际安装状态尚未重新扫描核实。")}},
            {QStringLiteral("potentialImpacts"), QVariantList{
                QStringLiteral("盲目续装、重复执行写入或自动回滚可能造成重复写入。")}},
            {QStringLiteral("actions"), QVariantList{QVariantMap{
                {QStringLiteral("title"), QStringLiteral("只读重新扫描核验包数据库与实例")},
                {QStringLiteral("confirmedFact"), QStringLiteral("任务状态待核实，不能确认写入是否完成。")},
                {QStringLiteral("diagnosticBasis"), QStringLiteral("任务状态与故障阶段（执行阶段状态待核实）。")},
                {QStringLiteral("impactScope"), QStringLiteral("只读查询，不写入、不重放事务、不自动回滚。")},
                {QStringLiteral("riskLevel"), QStringLiteral("low")},
                {QStringLiteral("riskLabel"), QStringLiteral("低")},
                {QStringLiteral("changesSystem"), false},
                {QStringLiteral("requiresAdmin"), false},
                {QStringLiteral("executable"), false},
                {QStringLiteral("guidance"), QStringLiteral("在应用内重新扫描核验；核实前禁止自动重试。")}}}},
            {QStringLiteral("logLines"), QVariantList{
                QStringLiteral("line-a"), QStringLiteral("line-b")}},
            {QStringLiteral("notice"), QStringLiteral(
                "只读诊断：不会自动回滚、不会重放写入、不会清除包锁或强杀进程；可执行操作均为人工指导，不提供未经验证的恢复按钮。")}};
        recovery_second_diagnostics_ = {
            {QStringLiteral("ok"), true},
            {QStringLiteral("readOnly"), true},
            {QStringLiteral("autoRollback"), false},
            {QStringLiteral("hasExecutableRecovery"), false},
            {QStringLiteral("kind"), QStringLiteral("write_failed")},
            {QStringLiteral("kindLabel"), QStringLiteral("写入失败（不自动重试）")},
            {QStringLiteral("subjectId"), QStringLiteral("task-failed")},
            {QStringLiteral("subjectCount"), 2},
            {QStringLiteral("taskId"), QStringLiteral("task-failed")},
            {QStringLiteral("manager"), QStringLiteral("统一任务队列 · 安装写入")},
            {QStringLiteral("sourceLabel"), QStringLiteral("统一任务队列 · 安装写入")},
            {QStringLiteral("target"), QStringLiteral("npm:fixture-cli")},
            {QStringLiteral("title"), QStringLiteral("Fixture CLI 1.0.0 → 2.0.0")},
            {QStringLiteral("stateLabel"), QStringLiteral("失败")},
            {QStringLiteral("updatedAtUtc"), QStringLiteral("2026-12-29T11:00:00Z")},
            {QStringLiteral("knownFacts"), QVariantList{
                QStringLiteral("任务 ID：task-failed"),
                QStringLiteral("写入尝试：是（不自动重试写入）")}},
            {QStringLiteral("uncertainties"), QVariantList{
                QStringLiteral("是否已发生部分写入或钩子副作用需重新扫描核验。")}},
            {QStringLiteral("potentialImpacts"), QVariantList{
                QStringLiteral("自动重试写入可能造成重复写入；本应用禁止写入自动重试。")}},
            {QStringLiteral("actions"), QVariantList{QVariantMap{
                {QStringLiteral("title"), QStringLiteral("重新执行写入前重新授权")},
                {QStringLiteral("confirmedFact"), QStringLiteral("写入失败不自动重试（自动重试次数为 0）。")},
                {QStringLiteral("diagnosticBasis"), QStringLiteral("写入任务策略与失败记录。")},
                {QStringLiteral("impactScope"), QStringLiteral("重新执行写入会重新预检并可能改变系统。")},
                {QStringLiteral("riskLevel"), QStringLiteral("medium")},
                {QStringLiteral("riskLabel"), QStringLiteral("中")},
                {QStringLiteral("changesSystem"), true},
                {QStringLiteral("requiresAdmin"), true},
                {QStringLiteral("executable"), false},
                {QStringLiteral("guidance"), QStringLiteral("由用户重新发起并批准新的更新计划。")}}}},
            {QStringLiteral("logLines"), QVariantList{QStringLiteral("line-failed")}},
            {QStringLiteral("notice"), QStringLiteral(
                "只读诊断：不会自动回滚、不会重放写入、不会清除包锁或强杀进程；可执行操作均为人工指导，不提供未经验证的恢复按钮。")}};
        emit inventoryChanged();
    }
    QVariantMap unifiedTaskQueue() const { return unified_task_queue_; }
    QString unifiedTaskQueueStatus() const { return unified_task_queue_status_; }
    int unifiedTaskQueuePauseCallCount() const { return unified_queue_pause_calls_; }
    int unifiedTaskQueueCancelCallCount() const { return unified_queue_cancel_calls_; }
    Q_INVOKABLE QVariantMap setUnifiedTaskQueuePaused(bool paused)
    {
        ++unified_queue_pause_calls_;
        unified_task_queue_.insert(QStringLiteral("paused"), paused);
        unified_task_queue_.insert(QStringLiteral("stateLabel"),
            paused ? QStringLiteral("已暂停派发") : QStringLiteral("正常派发"));
        unified_task_queue_status_ = paused
            ? QStringLiteral("统一任务队列已暂停派发：不会启动新的自动更新、自动只读检查或待派发重试；正在执行的任务继续。")
            : QStringLiteral("统一任务队列已恢复派发：排队任务已重新核验，继续派发。");
        emit inventoryChanged();
        return {{QStringLiteral("ok"), true}, {QStringLiteral("paused"), paused},
                {QStringLiteral("detail"), unified_task_queue_status_}};
    }
    Q_INVOKABLE QVariantMap cancelUnifiedTaskQueueTask(const QString &taskId)
    {
        ++unified_queue_cancel_calls_;
        QVariantList tasks = unified_task_queue_.value(QStringLiteral("tasks")).toList();
        for (int index = 0; index < tasks.size(); ++index) {
            QVariantMap task = tasks.at(index).toMap();
            if (task.value(QStringLiteral("taskId")).toString() != taskId)
                continue;
            if (!task.value(QStringLiteral("cancellable")).toBool()) {
                return {{QStringLiteral("cancelled"), false},
                        {QStringLiteral("reason"), QStringLiteral("not_safe_to_cancel")},
                        {QStringLiteral("detail"),
                         task.value(QStringLiteral("cancelBlockedReason")).toString()}};
            }
            task.insert(QStringLiteral("state"), QStringLiteral("cancelled"));
            task.insert(QStringLiteral("stateLabel"), QStringLiteral("已取消"));
            task.insert(QStringLiteral("cancellable"), false);
            task.insert(QStringLiteral("cancelBlockedReason"), QStringLiteral("任务已结束。"));
            tasks[index] = task;
            unified_task_queue_.insert(QStringLiteral("tasks"), tasks);
            unified_task_queue_status_ = QStringLiteral("已取消排队任务「%1」：保留审计记录，未启动写入。")
                .arg(task.value(QStringLiteral("title")).toString());
            emit inventoryChanged();
            return {{QStringLiteral("cancelled"), true},
                    {QStringLiteral("reason"), QStringLiteral("cancelled_queued")},
                    {QStringLiteral("detail"), unified_task_queue_status_}};
        }
        return {{QStringLiteral("cancelled"), false},
                {QStringLiteral("reason"), QStringLiteral("unknown_task")}};
    }
    Q_INVOKABLE void setUnifiedTaskQueueForTest(bool paused, bool withTasks)
    {
        QVariantList tasks;
        if (withTasks) {
            tasks.push_back(QVariantMap{
                {QStringLiteral("taskId"), QStringLiteral("task-1")},
                {QStringLiteral("kind"), QStringLiteral("install_write")},
                {QStringLiteral("kindLabel"), QStringLiteral("安装写入")},
                {QStringLiteral("title"), QStringLiteral("Fixture CLI 1.0.0 → 2.0.0")},
                {QStringLiteral("target"), QStringLiteral("npm:fixture-cli")},
                {QStringLiteral("state"), QStringLiteral("queued")},
                {QStringLiteral("stateLabel"), QStringLiteral("排队中")},
                {QStringLiteral("attempts"), 0},
                {QStringLiteral("maxAttempts"), 1},
                {QStringLiteral("detail"), QStringLiteral("npm install -g fixture-cli@2.0.0")},
                {QStringLiteral("cancellable"), true},
                {QStringLiteral("cancelBlockedReason"), QString{}}});
            tasks.push_back(QVariantMap{
                {QStringLiteral("taskId"), QStringLiteral("task-2")},
                {QStringLiteral("kind"), QStringLiteral("install_write")},
                {QStringLiteral("kindLabel"), QStringLiteral("安装写入")},
                {QStringLiteral("title"), QStringLiteral("Fixture CLI 2.0.0 → 3.0.0")},
                {QStringLiteral("target"), QStringLiteral("npm:fixture-cli-2")},
                {QStringLiteral("state"), QStringLiteral("running")},
                {QStringLiteral("stateLabel"), QStringLiteral("执行中")},
                {QStringLiteral("attempts"), 1},
                {QStringLiteral("maxAttempts"), 1},
                {QStringLiteral("detail"), QStringLiteral("正在执行第 1/1 次尝试")},
                {QStringLiteral("cancellable"), false},
                {QStringLiteral("cancelBlockedReason"),
                 QStringLiteral("安装写入/验证阶段不能安全取消；不会强杀进程或回滚。")}});
        }
        unified_task_queue_ = {
            {QStringLiteral("paused"), paused},
            {QStringLiteral("stateLabel"), paused
                ? QStringLiteral("已暂停派发") : QStringLiteral("正常派发")},
            {QStringLiteral("retryBudget"), QVariantMap{
                {QStringLiteral("readOnlyExtra"), 3},
                {QStringLiteral("downloadExtra"), 2},
                {QStringLiteral("installExtra"), 0},
                {QStringLiteral("readOnlyMaxAttempts"), 4},
                {QStringLiteral("downloadMaxAttempts"), 3},
                {QStringLiteral("installMaxAttempts"), 1},
                {QStringLiteral("scheduledReadOnlyMaxAttempts"), 4}}},
            {QStringLiteral("counts"), QVariantMap{
                {QStringLiteral("queued"), withTasks ? 1 : 0},
                {QStringLiteral("running"), withTasks ? 1 : 0},
                {QStringLiteral("verifying"), 0},
                {QStringLiteral("waitingRetry"), 0},
                {QStringLiteral("succeeded"), 0},
                {QStringLiteral("failed"), 0},
                {QStringLiteral("cancelled"), 0},
                {QStringLiteral("blocked"), 0},
                {QStringLiteral("stateUnknown"), 0}}},
            {QStringLiteral("tasks"), tasks},
            {QStringLiteral("readOnlyQueuedCount"), 0},
            {QStringLiteral("checkScheduleStatus"), QStringLiteral("尚无到期检查")},
            {QStringLiteral("status"), unified_task_queue_status_},
            {QStringLiteral("persistenceStatus"), QStringLiteral("隔离 QML 夹具未持久化")}};
        unified_task_queue_status_ = paused
            ? QStringLiteral("统一任务队列已暂停派发：不会启动新的自动更新、自动只读检查或待派发重试；正在执行的任务继续。")
            : QStringLiteral("统一任务队列空闲");
        emit inventoryChanged();
    }
    QVariantMap pacmanPreflight() const { return pacman_preflight_; }
    QVariantMap pacmanUpdateConfirmation() const { return pacman_update_confirmation_; }
    QVariantMap pacmanUpdateExecution() const { return pacman_update_execution_; }
    QVariantMap pacmanUpdateVerification() const { return pacman_update_verification_; }
    mutable int batchReadCount = 0;
    Q_INVOKABLE int batchReadsForTest() const { return batchReadCount; }
    QVariantList batchUpdateChoices() const
    {
        ++batchReadCount;
        QVariantList choices;
        for (const QVariantMap &row : rows_) {
            const QString instanceId = row.value(QStringLiteral("instanceId")).toString();
            choices.push_back(QVariantMap{
                {QStringLiteral("instanceId"), instanceId},
                {QStringLiteral("selectable"), !instanceId.isEmpty()},
                {QStringLiteral("selected"), batch_update_selection_.contains(instanceId)}});
        }
        return choices;
    }
    QStringList batchUpdateSelection() const { return batch_update_selection_; }
    QVariantMap batchUpdateVisibleSelectionState() const
    {
        int selectedCount = 0;
        for (const QVariantMap &row : rows_) {
            if (batch_update_selection_.contains(
                    row.value(QStringLiteral("instanceId")).toString()))
                ++selectedCount;
        }
        const int total = rows_.size();
        return {{QStringLiteral("ambiguousIds"), QStringList{}},
                {QStringLiteral("selectableCount"), total},
                {QStringLiteral("selectedCount"), selectedCount},
                {QStringLiteral("skippedCount"), 0},
                {QStringLiteral("allSelected"), total > 0 && selectedCount == total},
                {QStringLiteral("partiallySelected"), selectedCount > 0 && selectedCount < total},
                {QStringLiteral("canSelect"), total > 0 && !scan_running_}};
    }
    QVariantList pacmanUpdateHistory() const { return {}; }
    int pacmanUpdateHistoryCount() const { return 0; }
    int pacmanUpdateHistoryTotalCount() const { return 0; }
    QVariantMap pacmanHistoryRetentionSettings() const
    {
        return {{QStringLiteral("taskSummaryRetentionDays"), 180},
                {QStringLiteral("diagnosticRetentionDays"), 30},
                {QStringLiteral("diagnosticCapacityBytes"), 1073741824LL}};
    }
    QVariantMap pacmanUpdateHistoryFilters() const
    {
        return {{QStringLiteral("instanceId"), QString{}}, {QStringLiteral("source"), QString{}},
                {QStringLiteral("phase"), QString{}}, {QStringLiteral("errorType"), QString{}},
                {QStringLiteral("date"), QString{}},
                {QStringLiteral("requiresReboot"), QStringLiteral("all")},
                {QStringLiteral("needsUserIntervention"), QStringLiteral("all")}};
    }
    QVariantMap pacmanHistoryFilterOptions() const
    {
        return {{QStringLiteral("instances"), QVariantList{}},
                {QStringLiteral("sources"), QVariantList{}},
                {QStringLiteral("phases"), QVariantList{}},
                {QStringLiteral("errorTypes"), QVariantList{}},
                {QStringLiteral("boolean"), QVariantList{}}};
    }
    QString pacmanHistoryFilterStatus() const { return {}; }
    QString pacmanHistoryPersistenceStatus() const
    {
        return QStringLiteral("QML 交互夹具不提供持久任务历史。");
    }
    QVariantMap updateCheckPolicySettings() const { return update_check_policy_settings_; }
    QVariantList updateCheckPolicyCategories() const { return update_check_policy_categories_; }
    QVariantList updateCheckPolicySources() const { return update_check_policy_sources_; }
    QVariantList updateCheckPolicyItems() const
    {
        ++update_check_policy_items_read_count_;
        return update_check_policy_items_;
    }
    Q_INVOKABLE int updateCheckPolicyItemsReadCountForTest() const
    {
        return update_check_policy_items_read_count_;
    }
    Q_INVOKABLE void resetUpdateCheckPolicyItemsReadCountForTest()
    {
        update_check_policy_items_read_count_ = 0;
        batchReadCount = 0;
    }
    QString updateCheckPolicyStatus() const { return update_check_policy_status_; }
    QString checkScheduleStatus() const { return check_schedule_status_; }
    QVariantList notificationHistory() const { return {}; }
    int notificationHistoryCount() const { return 0; }
    int notificationHistoryTotalCount() const { return 0; }
    int notificationUnreadCount() const { return 0; }
    int notificationPendingCount() const { return 0; }
    QString notificationHistoryStatus() const
    {
        return QStringLiteral("QML 交互夹具不提供持久通知历史。");
    }
    QVariantMap notificationHistoryFilters() const { return {}; }
    int notificationHistoryRetentionDays() const { return 90; }
    Q_INVOKABLE bool setPacmanUpdateHistoryFilters(const QVariantMap &) { return true; }
    Q_INVOKABLE bool clearPacmanUpdateHistoryFilters() { return true; }
    Q_INVOKABLE bool setPacmanHistoryRetentionSettings(const QVariantMap &) { return true; }
    Q_INVOKABLE bool setNotificationHistoryFilters(const QVariantMap &) { return true; }
    Q_INVOKABLE bool clearNotificationHistoryFilters() { return true; }
    Q_INVOKABLE bool markNotificationRead(const QString &, bool = true) { return true; }
    Q_INVOKABLE bool setNotificationHistoryRetentionDays(int) { return true; }
    bool desktopNotificationsEnabled() const { return false; }
    bool doNotDisturbEnabled() const { return true; }
    QVariantList desktopNotificationRules() const { return {}; }
    QString desktopNotificationStatus() const
    {
        return QStringLiteral("QML 交互夹具不提供桌面通知设置。");
    }
    Q_INVOKABLE bool setDesktopNotificationsEnabled(bool) { return true; }
    Q_INVOKABLE bool setDoNotDisturbEnabled(bool) { return true; }
    Q_INVOKABLE bool setDesktopNotificationRule(const QString &, const QString &,
                                                const QString &, const QString &,
                                                const QString &) { return true; }
    Q_INVOKABLE bool removeDesktopNotificationRule(const QString &, const QString &,
                                                   const QString &, const QString &)
    {
        return true;
    }
    QVariantMap notificationDigestSettings() const { return notification_digest_settings_; }
    QVariantMap notificationDigestPreview() const { return notification_digest_preview_; }
    QString notificationDigestStatus() const { return notification_digest_status_; }
    QString notificationDigestDeliveryState() const
    {
        return notification_digest_delivery_state_;
    }
    Q_INVOKABLE int notificationDigestSaveCallCountForTest() const
    {
        return notification_digest_save_calls_;
    }
    Q_INVOKABLE int notificationDigestGenerateCallCountForTest() const
    {
        return notification_digest_generate_calls_;
    }
    Q_INVOKABLE int notificationDigestCopyCallCountForTest() const
    {
        return notification_digest_copy_calls_;
    }
    Q_INVOKABLE bool setNotificationDigestEnabled(bool enabled)
    {
        if (!notification_digest_settings_.value(QStringLiteral("storageReady")).toBool()
            || notification_digest_settings_.value(QStringLiteral("invalid")).toBool()) {
            notification_digest_status_ = QStringLiteral(
                "摘要设置存储不可用或已损坏；摘要开关未更改。");
            emit inventoryChanged();
            return false;
        }
        notification_digest_settings_.insert(QStringLiteral("enabled"), enabled);
        ++notification_digest_save_calls_;
        notification_digest_status_ = enabled
            ? QStringLiteral("更新摘要已开启（%1）；仅在应用运行时检查到期并生成只读摘要；不改变后台检查 C2、自动更新或系统配置。")
                .arg(notification_digest_settings_.value(
                    QStringLiteral("scheduleLabel")).toString())
            : QStringLiteral("更新摘要已关闭；不会生成新的定时摘要。");
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool saveNotificationDigestSchedule(const QString &period,
                                                    int minuteOfDay,
                                                    int weekdayMask)
    {
        if (period != QStringLiteral("daily") && period != QStringLiteral("weekly")) {
            notification_digest_status_ = QStringLiteral(
                "摘要周期无效；只支持每日或每周，现有设置未更改。");
            emit inventoryChanged();
            return false;
        }
        if (minuteOfDay < 0 || minuteOfDay >= 24 * 60
            || weekdayMask < 1 || weekdayMask > 127) {
            notification_digest_status_ = QStringLiteral(
                "摘要计划无效；设置未更改。");
            emit inventoryChanged();
            return false;
        }
        static const char *const weekdayLabels[] = {
            "周一", "周二", "周三", "周四", "周五", "周六", "周日"};
        QStringList labels;
        int singleWeekday = -1;
        for (int bit = 0; bit < 7; ++bit) {
            if ((weekdayMask & (1 << bit)) == 0)
                continue;
            labels.append(QString::fromUtf8(weekdayLabels[bit]));
            if (weekdayMask == (1 << bit))
                singleWeekday = bit;
        }
        const QString periodLabel = period == QStringLiteral("weekly")
            ? QStringLiteral("每周") : QStringLiteral("每日");
        const QString timeText = QStringLiteral("%1:%2")
            .arg(minuteOfDay / 60, 2, 10, QLatin1Char('0'))
            .arg(minuteOfDay % 60, 2, 10, QLatin1Char('0'));
        const QString scheduleLabel = period == QStringLiteral("weekly")
            ? QStringLiteral("每%1 %2").arg(labels.join(QStringLiteral("、")), timeText)
            : QStringLiteral("每日 %1").arg(timeText);
        notification_digest_settings_.insert(QStringLiteral("period"), period);
        notification_digest_settings_.insert(QStringLiteral("periodLabel"), periodLabel);
        notification_digest_settings_.insert(QStringLiteral("minuteOfDay"), minuteOfDay);
        notification_digest_settings_.insert(QStringLiteral("hour"), minuteOfDay / 60);
        notification_digest_settings_.insert(QStringLiteral("minute"), minuteOfDay % 60);
        notification_digest_settings_.insert(QStringLiteral("timeText"), timeText);
        notification_digest_settings_.insert(QStringLiteral("weekdayMask"), weekdayMask);
        notification_digest_settings_.insert(QStringLiteral("weekdayIndex"), singleWeekday);
        notification_digest_settings_.insert(QStringLiteral("weekdayLabel"),
                                             labels.join(QStringLiteral("、")));
        notification_digest_settings_.insert(QStringLiteral("scheduleLabel"), scheduleLabel);
        notification_digest_preview_.insert(QStringLiteral("period"), period);
        notification_digest_preview_.insert(QStringLiteral("periodLabel"), periodLabel);
        ++notification_digest_save_calls_;
        notification_digest_status_ = notification_digest_settings_
            .value(QStringLiteral("enabled")).toBool()
            ? QStringLiteral("摘要计划已保存：%1（已开启；仅在应用运行时检查到期；不改变后台检查 C2）。")
                .arg(scheduleLabel)
            : QStringLiteral("摘要计划已保存：%1（当前仍关闭；开启后才会按计划生成）。")
                .arg(scheduleLabel);
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool generateNotificationDigestNow()
    {
        ++notification_digest_generate_calls_;
        if (!notification_digest_settings_.value(QStringLiteral("storageReady")).toBool()
            || notification_digest_settings_.value(QStringLiteral("invalid")).toBool()) {
            notification_digest_status_ = QStringLiteral(
                "摘要设置存储不可用或已损坏；未生成摘要。");
            emit inventoryChanged();
            return false;
        }
        notification_digest_settings_.insert(QStringLiteral("lastGeneratedAtUtc"),
                                             QStringLiteral("2026-12-29T09:00:00.000Z"));
        notification_digest_settings_.insert(QStringLiteral("lastGeneratedLabel"),
                                             QStringLiteral("2026-12-29 09:00"));
        notification_digest_settings_.insert(QStringLiteral("lastDigestTitle"),
            notification_digest_preview_.value(QStringLiteral("title")).toString());
        notification_digest_settings_.insert(QStringLiteral("lastDigestBody"),
            notification_digest_preview_.value(QStringLiteral("body")).toString());
        notification_digest_settings_.insert(QStringLiteral("lastDigestHadContent"),
            notification_digest_preview_.value(QStringLiteral("hasContent")).toBool());
        notification_digest_delivery_state_ = QStringLiteral("suppressed_dnd");
        notification_digest_status_ = QStringLiteral(
            "已手动生成%1摘要：待处理更新实例 2 个、完整系统升级事务 1 个、操作失败 1 项、来源异常 1 项。免打扰已开启；摘要仅保存在应用内。")
            .arg(notification_digest_settings_.value(
                QStringLiteral("periodLabel")).toString());
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE QVariantMap copyNotificationDigestPreview()
    {
        ++notification_digest_copy_calls_;
        return {{QStringLiteral("success"), true},
                {QStringLiteral("message"), QStringLiteral("已复制只读摘要文本。")}};
    }
    QVariantMap autoUpdateWhitelist() const { return auto_update_whitelist_; }
    QString autoUpdateWhitelistStatus() const
    {
        return auto_update_whitelist_.value(QStringLiteral("status")).toString();
    }
    Q_INVOKABLE int autoUpdateWhitelistMutationCountForTest() const
    {
        return auto_update_whitelist_mutations_;
    }
    Q_INVOKABLE bool setAutoUpdateWhitelistEnabled(bool enabled)
    {
        if (!auto_update_whitelist_.value(QStringLiteral("storageReady")).toBool()
            || auto_update_whitelist_.value(QStringLiteral("invalid")).toBool())
            return false;
        auto_update_whitelist_.insert(QStringLiteral("enabled"), enabled);
        recomputeAutoUpdateWhitelistState();
        auto_update_whitelist_.insert(QStringLiteral("status"), enabled
            ? QStringLiteral("B3 高级自动更新已开启（白名单 %1 项）；仅合格实例可自动更新；不改变后台检查 C2、不预存 root 权限。")
                .arg(auto_update_whitelist_.value(QStringLiteral("whitelistedCount")).toInt())
            : QStringLiteral("B3 高级自动更新已关闭；不会自动执行任何更新。"));
        ++auto_update_whitelist_mutations_;
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool addAutoUpdateWhitelistEntry(const QString &instanceId,
                                                 const QString &versionPolicy)
    {
        QVariantList candidates = auto_update_whitelist_.value(QStringLiteral("candidates")).toList();
        for (const QVariant &value : candidates) {
            const QVariantMap candidate = value.toMap();
            if (candidate.value(QStringLiteral("instanceId")).toString() != instanceId)
                continue;
            if (!candidate.value(QStringLiteral("addable")).toBool())
                return false;
            const QString manager = candidate.value(QStringLiteral("manager")).toString();
            const QString scope = candidate.value(QStringLiteral("scope")).toString();
            const QString packageId = candidate.value(QStringLiteral("packageId")).toString();
            QVariantList entries = auto_update_whitelist_.value(QStringLiteral("entries")).toList();
            for (const QVariant &existing : entries) {
                if (existing.toMap().value(QStringLiteral("instanceId")).toString() == instanceId)
                    return false;
            }
            const QString policy = versionPolicy == QStringLiteral("patch")
                ? QStringLiteral("patch") : QStringLiteral("minor");
            entries.push_back(QVariantMap{
                {QStringLiteral("entryId"), manager + QStringLiteral("|") + scope
                    + QStringLiteral("|") + instanceId + QStringLiteral("|") + packageId},
                {QStringLiteral("instanceId"), instanceId},
                {QStringLiteral("displayName"), candidate.value(QStringLiteral("displayName"))},
                {QStringLiteral("manager"), manager},
                {QStringLiteral("scope"), scope},
                {QStringLiteral("packageId"), packageId},
                {QStringLiteral("sourceId"), candidate.value(QStringLiteral("sourceId"))},
                {QStringLiteral("sourceIdentityId"), candidate.value(QStringLiteral("sourceIdentityId"))},
                {QStringLiteral("versionPolicy"), policy},
                {QStringLiteral("versionPolicyLabel"), policy == QStringLiteral("patch")
                    ? QStringLiteral("仅补丁更新") : QStringLiteral("次版本与补丁更新")},
                {QStringLiteral("paused"), false},
                {QStringLiteral("addedAtUtc"), QStringLiteral("2026-12-29T12:00:00.000Z")},
                {QStringLiteral("lastAttemptAtUtc"), QString{}},
                {QStringLiteral("lastResult"), QString{}},
                {QStringLiteral("lastDetail"), QString{}}});
            auto_update_whitelist_.insert(QStringLiteral("entries"), entries);
            recomputeAutoUpdateWhitelistState();
            auto_update_whitelist_.insert(QStringLiteral("status"), QStringLiteral(
                "已加入 B3 白名单：%1（%2 · 用户级 scope · %3）；仅授权该精确实例，不授权其他管理器、系统更新或完整系统升级。")
                .arg(candidate.value(QStringLiteral("displayName")).toString(), manager,
                     policy == QStringLiteral("patch") ? QStringLiteral("仅补丁更新")
                                                       : QStringLiteral("次版本与补丁更新")));
            ++auto_update_whitelist_mutations_;
            emit inventoryChanged();
            return true;
        }
        return false;
    }
    Q_INVOKABLE bool setAutoUpdateWhitelistEntryPaused(const QString &entryId, bool paused)
    {
        QVariantList entries = auto_update_whitelist_.value(QStringLiteral("entries")).toList();
        for (QVariant &value : entries) {
            QVariantMap entry = value.toMap();
            if (entry.value(QStringLiteral("entryId")).toString() != entryId)
                continue;
            entry.insert(QStringLiteral("paused"), paused);
            value = entry;
            auto_update_whitelist_.insert(QStringLiteral("entries"), entries);
            recomputeAutoUpdateWhitelistState();
            auto_update_whitelist_.insert(QStringLiteral("status"), paused
                ? QStringLiteral("白名单项已暂停；不会自动更新该实例，恢复后可再次参与自动更新。")
                : QStringLiteral("白名单项已恢复；仍需通过到期检查与预检才会自动更新。"));
            ++auto_update_whitelist_mutations_;
            emit inventoryChanged();
            return true;
        }
        return false;
    }
    Q_INVOKABLE bool setAutoUpdateWhitelistEntryPolicy(const QString &entryId,
                                                       const QString &versionPolicy)
    {
        if (versionPolicy != QStringLiteral("patch") && versionPolicy != QStringLiteral("minor"))
            return false;
        QVariantList entries = auto_update_whitelist_.value(QStringLiteral("entries")).toList();
        for (QVariant &value : entries) {
            QVariantMap entry = value.toMap();
            if (entry.value(QStringLiteral("entryId")).toString() != entryId)
                continue;
            entry.insert(QStringLiteral("versionPolicy"), versionPolicy);
            entry.insert(QStringLiteral("versionPolicyLabel"), versionPolicy == QStringLiteral("patch")
                ? QStringLiteral("仅补丁更新") : QStringLiteral("次版本与补丁更新"));
            value = entry;
            auto_update_whitelist_.insert(QStringLiteral("entries"), entries);
            recomputeAutoUpdateWhitelistState();
            auto_update_whitelist_.insert(QStringLiteral("status"),
                QStringLiteral("白名单项版本策略已更新为：%1。").arg(
                    versionPolicy == QStringLiteral("patch") ? QStringLiteral("仅补丁更新")
                                                             : QStringLiteral("次版本与补丁更新")));
            ++auto_update_whitelist_mutations_;
            emit inventoryChanged();
            return true;
        }
        return false;
    }
    Q_INVOKABLE bool removeAutoUpdateWhitelistEntry(const QString &entryId)
    {
        QVariantList entries = auto_update_whitelist_.value(QStringLiteral("entries")).toList();
        for (int i = 0; i < entries.size(); ++i) {
            if (entries.at(i).toMap().value(QStringLiteral("entryId")).toString() != entryId)
                continue;
            entries.removeAt(i);
            auto_update_whitelist_.insert(QStringLiteral("entries"), entries);
            recomputeAutoUpdateWhitelistState();
            auto_update_whitelist_.insert(QStringLiteral("status"),
                QStringLiteral("已移除 B3 白名单项；不会卸载已安装软件。"));
            ++auto_update_whitelist_mutations_;
            emit inventoryChanged();
            return true;
        }
        return false;
    }
    void recomputeAutoUpdateWhitelistState()
    {
        const bool enabled = auto_update_whitelist_.value(QStringLiteral("enabled")).toBool();
        const QVariantList entries = auto_update_whitelist_.value(QStringLiteral("entries")).toList();
        QVariantList candidates = auto_update_whitelist_.value(QStringLiteral("candidates")).toList();
        int eligible = 0;
        int paused = 0;
        int blocked = 0;
        for (QVariant &value : candidates) {
            QVariantMap candidate = value.toMap();
            if (candidate.value(QStringLiteral("blocked")).toBool())
                ++blocked;
            const QString instanceId = candidate.value(QStringLiteral("instanceId")).toString();
            const QString manager = candidate.value(QStringLiteral("manager")).toString();
            const QString scope = candidate.value(QStringLiteral("scope")).toString();
            const QString packageId = candidate.value(QStringLiteral("packageId")).toString();
            const QString expectedId = manager + QStringLiteral("|") + scope + QStringLiteral("|")
                + instanceId + QStringLiteral("|") + packageId;
            bool found = false;
            bool entryPaused = false;
            for (const QVariant &entryValue : entries) {
                const QVariantMap entry = entryValue.toMap();
                if (entry.value(QStringLiteral("entryId")).toString() == expectedId) {
                    found = true;
                    entryPaused = entry.value(QStringLiteral("paused")).toBool();
                    break;
                }
            }
            candidate.insert(QStringLiteral("whitelisted"), found);
            candidate.insert(QStringLiteral("entryPaused"), entryPaused);
            QString decision;
            QString label;
            QString reason;
            if (found && entryPaused) {
                decision = QStringLiteral("paused");
                label = QStringLiteral("白名单项已暂停（未执行）");
                reason = QStringLiteral("白名单项已暂停；删除规则不会卸载软件。");
                ++paused;
            } else if (!enabled) {
                decision = QStringLiteral("disabled");
                label = QStringLiteral("B3 总开关关闭（未执行）");
                reason = QStringLiteral("B3 高级自动更新总开关默认关闭；未执行自动更新。");
            } else if (!found) {
                decision = QStringLiteral("rule_not_matched");
                label = QStringLiteral("规则不匹配（未执行）");
                reason = QStringLiteral("实例/管理器/scope/包名未命中白名单（B3 不按显示名匹配）。");
            } else if (!candidate.value(QStringLiteral("addable")).toBool()) {
                decision = QStringLiteral("blocked_high_risk");
                label = QStringLiteral("因高风险被阻止（未执行）");
                reason = candidate.value(QStringLiteral("addableReason")).toString();
            } else {
                decision = QStringLiteral("eligible");
                label = QStringLiteral("符合自动更新条件");
                reason = QStringLiteral("符合 B3 白名单与安全边界，可进入自动更新队列。");
                ++eligible;
            }
            candidate.insert(QStringLiteral("decision"), decision);
            candidate.insert(QStringLiteral("decisionLabel"), label);
            candidate.insert(QStringLiteral("reason"), reason);
            candidate.insert(QStringLiteral("eligible"), decision == QStringLiteral("eligible"));
            value = candidate;
        }
        int entryPausedCount = 0;
        for (const QVariant &entryValue : entries) {
            if (entryValue.toMap().value(QStringLiteral("paused")).toBool())
                ++entryPausedCount;
        }
        auto_update_whitelist_.insert(QStringLiteral("candidates"), candidates);
        auto_update_whitelist_.insert(QStringLiteral("whitelistedCount"), entries.size());
        auto_update_whitelist_.insert(QStringLiteral("eligibleCount"), eligible);
        auto_update_whitelist_.insert(QStringLiteral("blockedCount"), blocked);
        auto_update_whitelist_.insert(QStringLiteral("pausedCount"), entryPausedCount);
    }
    Q_INVOKABLE bool setUpdateCheckPolicyRule(const QString &level, const QString &key,
                                               bool enabled, const QVariant &intervalHours)
    {
        if (level == QStringLiteral("global")) {
            update_check_policy_settings_.insert(QStringLiteral("globalHasOverride"), true);
            update_check_policy_settings_.insert(QStringLiteral("globalEnabled"), enabled);
            update_check_policy_settings_.insert(QStringLiteral("globalIntervalSeconds"),
                enabled ? QString::number(intervalHours.toLongLong() * 3600) : QStringLiteral("0"));
        } else if (level == QStringLiteral("category")) {
            for (QVariant &value : update_check_policy_categories_) {
                QVariantMap rule = value.toMap();
                if (rule.value(QStringLiteral("id")).toString() != key)
                    continue;
                rule.insert(QStringLiteral("hasOverride"), true);
                rule.insert(QStringLiteral("overrideEnabled"), enabled);
                rule.insert(QStringLiteral("overrideIntervalSeconds"),
                    enabled ? QString::number(intervalHours.toLongLong() * 3600) : QStringLiteral("0"));
                rule.insert(QStringLiteral("effectiveEnabled"), enabled);
                rule.insert(QStringLiteral("effectiveIntervalSeconds"),
                    enabled ? QString::number(intervalHours.toLongLong() * 3600) : QString{});
                rule.insert(QStringLiteral("inheritedFrom"), QStringLiteral("category"));
                value = rule;
            }
        }
        update_check_policy_status_ = QStringLiteral("隔离 UI 夹具：规则已保存。");
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool clearUpdateCheckPolicyRule(const QString &level, const QString &key)
    {
        if (level == QStringLiteral("global")) {
            update_check_policy_settings_.insert(QStringLiteral("globalHasOverride"), false);
            update_check_policy_settings_.insert(QStringLiteral("globalIntervalSeconds"), QString{});
        } else if (level == QStringLiteral("category")) {
            for (QVariant &value : update_check_policy_categories_) {
                QVariantMap rule = value.toMap();
                if (rule.value(QStringLiteral("id")).toString() != key)
                    continue;
                rule.insert(QStringLiteral("hasOverride"), false);
                rule.insert(QStringLiteral("overrideIntervalSeconds"), QString{});
                rule.insert(QStringLiteral("effectiveIntervalSeconds"),
                    rule.value(QStringLiteral("factoryIntervalSeconds")));
                rule.insert(QStringLiteral("inheritedFrom"), QStringLiteral("factory"));
                value = rule;
            }
        }
        update_check_policy_status_ = QStringLiteral("隔离 UI 夹具：已恢复继承。");
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool setUpdateCheckPolicyPaused(bool paused)
    {
        update_check_policy_settings_.insert(QStringLiteral("paused"), paused);
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool restoreUpdateCheckPolicyDefaults()
    {
        update_check_policy_settings_.insert(QStringLiteral("globalHasOverride"), false);
        update_check_policy_settings_.insert(QStringLiteral("paused"), false);
        for (QVariant &value : update_check_policy_categories_) {
            QVariantMap rule = value.toMap();
            rule.insert(QStringLiteral("hasOverride"), false);
            rule.insert(QStringLiteral("effectiveIntervalSeconds"),
                rule.value(QStringLiteral("factoryIntervalSeconds")));
            rule.insert(QStringLiteral("inheritedFrom"), QStringLiteral("factory"));
            value = rule;
        }
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE void checkForUpdates() { ++manual_check_request_count_; emit inventoryChanged(); }
    int manualCheckRequestCount() const { return manual_check_request_count_; }
    Q_INVOKABLE bool setRowUpdateEvidenceForTest(int row, const QString &status,
                                                  const QString &candidateStatus,
                                                  const QString &candidateVersion)
    {
        if (row < 0 || row >= rows_.size())
            return false;
        rows_[row].insert(QStringLiteral("status"), status);
        rows_[row].insert(QStringLiteral("coreUpdateStatus"), candidateStatus);
        rows_[row].insert(QStringLiteral("updateStatus"), candidateStatus);
        rows_[row].insert(QStringLiteral("latestVersion"), candidateVersion);
        const QModelIndex changed = index(row, 0);
        emit dataChanged(changed, changed,
                         {StatusRole, UpdateStatusRole, LatestVersionRole});
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool setDisplayNameForTest(int row, const QString &displayName)
    {
        if (row < 0 || row >= rows_.size())
            return false;
        rows_[row].insert(QStringLiteral("displayName"), displayName);
        const QModelIndex changed = index(row, 0);
        emit dataChanged(changed, changed, {DisplayNameRole});
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool setDetailLineForTest(int row, const QString &detailLine)
    {
        if (row < 0 || row >= rows_.size())
            return false;
        const QString softwareId = rows_.at(row).value(QStringLiteral("softwareId")).toString();
        rows_[row].insert(QStringLiteral("detailLine"), detailLine);
        for (QVariantMap &instanceRow : instances_) {
            if (instanceRow.value(QStringLiteral("softwareId")).toString() == softwareId)
                instanceRow.insert(QStringLiteral("detailLine"), detailLine);
        }
        const QModelIndex changed = index(row, 0);
        emit dataChanged(changed, changed, {DetailLineRole});
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE bool recheckSourceAdapter(const QString &) { return false; }
    Q_INVOKABLE bool cancelSourceAdapterRecheck(const QString &) { return false; }
    int pacmanPreflightCallCount() const { return pacman_preflight_call_count_; }
    int pacmanConfirmationCallCount() const { return pacman_confirmation_call_count_; }
    int updateExecutionCallCount() const { return 0; }
    int fakeExecutionCallCount() const { return fake_execution_call_count_; }
    QVariantMap fakeExecutionCommand() const { return fake_execution_command_; }
    QString sourceErrorSummary() const { return {}; }
    QString sourceUnavailableSummary() const { return {}; }
    QString sourceNotInstalledSummary() const { return {}; }
    QStringList localScanDiagnosticLines() const { return local_scan_diagnostic_lines_; }
    Q_INVOKABLE void setLocalScanDiagnosticLinesForTest(const QStringList &value)
    {
        local_scan_diagnostic_lines_ = value;
        emit inventoryChanged();
    }
    QString sourceStatus() const { return QStringLiteral("测试夹具"); }
    QString sourceAdapterEnablementStatus() const { return QStringLiteral("测试夹具：启停状态已知。"); }
    bool pacmanAdapterEnabled() const { return true; }
    bool stressTest() const { return false; }
    bool visualReference() const { return visualReference_; }
    bool sortDescending() const { return sort_descending_; }
    int uvModelResetCount() const { return uv_model_reset_count_; }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= visibleCount())
            return {};
        const int sourceRow = sourceRowForVisibleIndex(index.row());
        return sourceRow < 0 ? QVariant{}
            : rows_.at(sourceRow).value(QString::fromLatin1(roleNames_.value(role)));
    }
    QHash<int, QByteArray> roleNames() const override { return roleNames_; }
    Q_INVOKABLE QVariantMap recordAt(int row) const
    {
        const int sourceRow = sourceRowForVisibleIndex(row);
        return sourceRow >= 0 ? rows_.at(sourceRow) : QVariantMap{};
    }
    // Mirror the SoftwareModel single-call helpers the QML layer now uses
    // (the per-row recordAt() loops in the QML handlers were the 0.6-0.9s
    // boundary-churn hot spot).
    Q_INVOKABLE int visibleRowForInstance(const QString &instanceId) const
    {
        if (instanceId.isEmpty())
            return -1;
        for (int row = 0; row < visibleCount(); ++row) {
            if (recordAt(row).value(QStringLiteral("instanceId")).toString()
                == instanceId)
                return row;
        }
        return -1;
    }
    Q_INVOKABLE int observedCandidateCount() const
    {
        int count = 0;
        for (int row = 0; row < visibleCount(); ++row) {
            if (recordAt(row).value(QStringLiteral("coreUpdateStatus"))
                .toString() == QStringLiteral("candidate"))
                ++count;
        }
        return count;
    }
    Q_INVOKABLE int distinctManagerCount() const
    {
        QSet<QString> managers;
        for (int row = 0; row < visibleCount(); ++row) {
            const QString manager = recordAt(row)
                .value(QStringLiteral("identityManager")).toString();
            if (!manager.isEmpty())
                managers.insert(manager);
        }
        return managers.size();
    }
    Q_INVOKABLE bool setUpdateCheckedAtForTest(const QString &instanceId,
                                                const QString &checkedAtUtc)
    {
        for (int row = 0; row < rows_.size(); ++row) {
            if (rows_.at(row).value(QStringLiteral("instanceId")).toString() != instanceId)
                continue;
            rows_[row].insert(QStringLiteral("updateCheckedAtUtc"), checkedAtUtc);
            const QModelIndex changed = index(row, 0);
            emit dataChanged(changed, changed, {UpdateCheckedAtUtcRole});
            emit inventoryChanged();
            return true;
        }
        return false;
    }
    Q_INVOKABLE QVariantList instancesForSoftwareId(const QString &softwareId) const
    {
        if (softwareId == QStringLiteral("claude-code")) {
            QVariantList result;
            for (int i = 0; i < instanceCount_; ++i)
                result.push_back(instances_.at(i));
            return result;
        }
        QVariantList result;
        for (const QVariantMap &row : rows_) {
            if (row.value(QStringLiteral("softwareId")).toString() == softwareId)
                result.push_back(row);
        }
        return result;
    }
    Q_INVOKABLE void setInstanceCountForTest(int count)
    {
        const int nextCount = qBound(1, count, 3);
        if (instanceCount_ == nextCount)
            return;
        instanceCount_ = nextCount;
        emit inventoryChanged();
    }
    Q_INVOKABLE void resetPacmanForTest()
    {
        pacman_update_plan_ = {
            {QStringLiteral("state"), QStringLiteral("not_checked")},
            {QStringLiteral("runId"), QString{}},
            {QStringLiteral("planFingerprint"), QString{}},
            {QStringLiteral("installedCount"), 0},
            {QStringLiteral("checkedCount"), 0},
            {QStringLiteral("candidateCount"), 0},
            {QStringLiteral("unavailableCount"), 0},
            {QStringLiteral("cancelledCount"), 0},
            {QStringLiteral("incompleteCount"), 0},
            {QStringLiteral("sourceErrorCount"), 0},
            {QStringLiteral("candidates"), QVariantList{}},
            {QStringLiteral("transactionScope"), QStringLiteral("full_system")},
            {QStringLiteral("executionAvailable"), false}
        };
        pacman_preflight_ = {
            {QStringLiteral("state"), QStringLiteral("not_run")},
            {QStringLiteral("runId"), QString{}},
            {QStringLiteral("preflightId"), QString{}},
            {QStringLiteral("blockedCount"), 0},
            {QStringLiteral("unknownCount"), 0},
            {QStringLiteral("executionAvailable"), false},
            {QStringLiteral("executionRoute"), QStringLiteral("unknown")},
            {QStringLiteral("executionProgram"), QString{}},
            {QStringLiteral("checks"), QVariantList{}}
        };
        pacman_update_confirmation_ = {
            {QStringLiteral("state"), QStringLiteral("not_confirmed")},
            {QStringLiteral("executionAuthorizationGranted"), false},
            {QStringLiteral("detail"), QStringLiteral("尚未确认本次事务。")}
        };
        resetPacmanExecutionForTest();
        pacman_update_verification_ = {
            {QStringLiteral("state"), QStringLiteral("not_started")},
            {QStringLiteral("packages"), QVariantList{}}
        };
        pacman_preflight_call_count_ = 0;
        pacman_confirmation_call_count_ = 0;
        fake_execution_call_count_ = 0;
        fake_executor_enabled_ = false;
        fake_executor_succeeds_ = true;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setPacmanUpdatePlanForTest()
    {
        const QVariantList candidates{
            QVariantMap{{QStringLiteral("instanceId"), QStringLiteral("pacman-system-bash")},
                        {QStringLiteral("packageId"), QStringLiteral("bash")},
                        {QStringLiteral("installedVersion"), QStringLiteral("5.2.21-1")},
                        {QStringLiteral("candidateVersion"), QStringLiteral("5.3-2")},
                        {QStringLiteral("risk"), QStringLiteral("unknown")},
                        {QStringLiteral("sourceName"), QStringLiteral("omarchy")},
                        {QStringLiteral("channel"), QStringLiteral("stable")},
                        {QStringLiteral("checkedAtUtc"), QStringLiteral("2026-11-05T12:00:00Z")}},
            QVariantMap{{QStringLiteral("instanceId"), QStringLiteral("pacman-system-python")},
                        {QStringLiteral("packageId"), QStringLiteral("python")},
                        {QStringLiteral("installedVersion"), QStringLiteral("3.13.7-1")},
                        {QStringLiteral("candidateVersion"), QStringLiteral("3.13.8-1")},
                        {QStringLiteral("risk"), QStringLiteral("unknown")},
                        {QStringLiteral("sourceName"), QStringLiteral("extra")},
                        {QStringLiteral("channel"), QStringLiteral("stable")},
                        {QStringLiteral("checkedAtUtc"), QStringLiteral("2026-11-05T12:00:00Z")}}
        };
        pacman_update_plan_ = {
            {QStringLiteral("state"), QStringLiteral("candidate_preview")},
            {QStringLiteral("runId"), QStringLiteral("pacman-plan-fixture-run")},
            {QStringLiteral("planFingerprint"), QStringLiteral("pacman-plan-fixture-fingerprint")},
            {QStringLiteral("installedCount"), 5},
            {QStringLiteral("checkedCount"), 3},
            {QStringLiteral("candidateCount"), candidates.size()},
            {QStringLiteral("unavailableCount"), 1},
            {QStringLiteral("cancelledCount"), 0},
            {QStringLiteral("incompleteCount"), 1},
            {QStringLiteral("sourceErrorCount"), 2},
            {QStringLiteral("candidates"), candidates},
            {QStringLiteral("transactionScope"), QStringLiteral("full_system")},
            {QStringLiteral("executionAvailable"), false}
        };
        emit inventoryChanged();
    }
    Q_INVOKABLE bool runPacmanPreflight(const QString &expectedRunId)
    {
        if (expectedRunId.isEmpty()
            || expectedRunId != pacman_update_plan_.value(QStringLiteral("runId")).toString())
            return false;
        ++pacman_preflight_call_count_;
        pacman_preflight_ = {
            {QStringLiteral("state"), QStringLiteral("blocked")},
            {QStringLiteral("runId"), expectedRunId},
            {QStringLiteral("preflightId"), QStringLiteral("pacman-preflight-fixture-id")},
            {QStringLiteral("blockedCount"), 2},
            {QStringLiteral("unknownCount"), 6},
            {QStringLiteral("executionAvailable"), false},
            {QStringLiteral("checks"), QVariantList{
                QVariantMap{{QStringLiteral("label"), QStringLiteral("事务计划")},
                            {QStringLiteral("status"), QStringLiteral("passed")},
                            {QStringLiteral("detail"), QStringLiteral("与当前运行一致")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("候选来源证据")},
                            {QStringLiteral("status"), QStringLiteral("passed")},
                            {QStringLiteral("detail"), QStringLiteral("当前 pacman 查询身份一致")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("历史安装来源")},
                            {QStringLiteral("status"), QStringLiteral("unknown")},
                            {QStringLiteral("detail"), QStringLiteral("历史来源未确认")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("发行版版本与通道")},
                            {QStringLiteral("status"), QStringLiteral("unknown")},
                            {QStringLiteral("detail"), QStringLiteral("版本/通道待核实")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("来源与网络时效")},
                            {QStringLiteral("status"), QStringLiteral("unknown")},
                            {QStringLiteral("detail"), QStringLiteral("未访问外部来源")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("pacman 进程快照")},
                            {QStringLiteral("status"), QStringLiteral("unknown")},
                            {QStringLiteral("detail"), QStringLiteral("本次可见进程快照未发现 pacman；Omarchy 流程仍待核实")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Omarchy 运行锁")},
                            {QStringLiteral("status"), QStringLiteral("unknown")},
                            {QStringLiteral("detail"), QStringLiteral("当前未识别 Omarchy 更新管线及其锁")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("恢复快照")},
                            {QStringLiteral("status"), QStringLiteral("unknown")},
                            {QStringLiteral("detail"), QStringLiteral("恢复路径未验证")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("人工介入阶段")},
                            {QStringLiteral("status"), QStringLiteral("blocked")},
                            {QStringLiteral("detail"), QStringLiteral("需要用户审阅")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("更新执行器")},
                            {QStringLiteral("status"), QStringLiteral("blocked")},
                            {QStringLiteral("detail"), QStringLiteral("执行器尚未实现")}}
            }}
        };
        emit inventoryChanged();
        return true;
    }
    Q_INVOKABLE void setPacmanReadyConfirmationForTest()
    {
        setPacmanUpdatePlanForTest();
        pacman_update_plan_.insert(QStringLiteral("checkedCount"), 5);
        pacman_update_plan_.insert(QStringLiteral("unavailableCount"), 0);
        pacman_update_plan_.insert(QStringLiteral("cancelledCount"), 0);
        pacman_update_plan_.insert(QStringLiteral("incompleteCount"), 0);
        pacman_update_plan_.insert(QStringLiteral("sourceErrorCount"), 0);
        pacman_update_plan_.insert(QStringLiteral("planFingerprint"),
                                   QStringLiteral("pacman-plan-ready-fingerprint"));
        pacman_preflight_ = {
            {QStringLiteral("state"), QStringLiteral("ready")},
            {QStringLiteral("runId"), QStringLiteral("pacman-plan-fixture-run")},
            {QStringLiteral("preflightId"), QStringLiteral("pacman-preflight-ready-id")},
            {QStringLiteral("blockedCount"), 0},
            {QStringLiteral("unknownCount"), 0},
            {QStringLiteral("executionAvailable"), true},
            {QStringLiteral("executionRoute"), QStringLiteral("omarchy_standard")},
            {QStringLiteral("executionProgram"), QStringLiteral("/usr/bin/omarchy-update")},
            {QStringLiteral("checks"), QVariantList{
                QVariantMap{{QStringLiteral("label"), QStringLiteral("事务计划")},
                            {QStringLiteral("status"), QStringLiteral("passed")},
                            {QStringLiteral("detail"), QStringLiteral("完整")}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("数据库锁")},
                            {QStringLiteral("status"), QStringLiteral("passed")},
                            {QStringLiteral("detail"), QStringLiteral("未发现锁")}}
            }}
        };
        pacman_update_confirmation_ = {
            {QStringLiteral("state"), QStringLiteral("not_confirmed")},
            {QStringLiteral("executionAuthorizationGranted"), false},
            {QStringLiteral("detail"), QStringLiteral("尚未确认本次事务。")}
        };
        resetPacmanExecutionForTest();
        fake_execution_call_count_ = 0;
        fake_executor_enabled_ = false;
        fake_executor_succeeds_ = true;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setPacmanProcessFixtureForTest()
    {
        setPacmanReadyConfirmationForTest();
        fake_executor_enabled_ = false;
        ecosystem::inventory::pacman::SystemUpdateExecutablePolicy policy;
        policy.omarchy_programs = {QString::fromUtf8(PACMAN_PROCESS_FIXTURE).toStdString()};
        policy.require_root_owned = false;
        pacman_process_policy_ = policy;
        pacman_worker_runtime_ = std::make_unique<QTemporaryDir>();
        pacman_worker_client_ = std::make_unique<
            ecosystem::inventory::pacman::SystemUpdateWorkerClient>(
                QString::fromUtf8(PACMAN_WORKER_FIXTURE), pacman_worker_runtime_->path(),
                QStringLiteral("fixture-only-task-capability"));
        pacman_process_fixture_enabled_ = true;
        pacman_preflight_.insert(QStringLiteral("executionProgram"),
                                 QString::fromUtf8(PACMAN_PROCESS_FIXTURE));
        emit inventoryChanged();
    }

    Q_INVOKABLE bool setPacmanBrokerFixtureForTest()
    {
        return startPacmanBrokerFixtureForTest(QStringLiteral("allow"),
                                               QStringLiteral("pass"));
    }
    Q_INVOKABLE bool setPacmanBrokerFixtureOutcomeForTest(
        const QString &authorization, const QString &preflight)
    {
        return startPacmanBrokerFixtureForTest(authorization, preflight);
    }
    Q_INVOKABLE void crashPacmanBrokerFixtureForTest()
    {
        if (!pacman_broker_process_
            || pacman_broker_process_->state() == QProcess::NotRunning)
            return;
        pacman_broker_process_->kill();
        pacman_broker_process_->waitForFinished(2000);
    }
    Q_INVOKABLE bool processFixtureRunningForTest(qint64 pid) const
    {
        if (pid <= 1)
            return false;
        QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
        if (!stat.open(QIODevice::ReadOnly))
            return false;
        const QByteArray contents = stat.readAll();
        const qsizetype closeParen = contents.lastIndexOf(')');
        if (closeParen < 0 || closeParen + 2 >= contents.size())
            return true;
        const char state = contents.at(closeParen + 2);
        return state != 'Z' && state != 'X';
    }

private:
    bool startPacmanBrokerFixtureForTest(const QString &authorization,
                                         const QString &preflight)
    {
        if ((authorization != QStringLiteral("allow")
             && authorization != QStringLiteral("deny"))
            || (preflight != QStringLiteral("pass")
                && preflight != QStringLiteral("unknown")))
            return false;
        setPacmanReadyConfirmationForTest();
        pacman_update_plan_.insert(QStringLiteral("planFingerprint"), QString(64, QLatin1Char('a')));
        pacman_broker_runtime_ = std::make_unique<QTemporaryDir>();
        if (!pacman_broker_runtime_->isValid())
            return false;
        pacman_broker_process_ = std::make_unique<QProcess>();
        pacman_broker_process_->setProgram(QString::fromUtf8(PACMAN_BROKER_FIXTURE));
        pacman_broker_process_->setArguments({QStringLiteral("--state-dir"),
            pacman_broker_runtime_->path(), QStringLiteral("--authorization"),
            authorization, QStringLiteral("--preflight"), preflight,
            QStringLiteral("--qt-fixture")});
        pacman_broker_process_->start();
        if (!pacman_broker_process_->waitForStarted(3000)) {
            pacman_broker_process_.reset();
            pacman_broker_runtime_.reset();
            return false;
        }

        QDBusConnection bus = QDBusConnection::sessionBus();
        QDBusConnectionInterface *interface = bus.interface();
        if (!bus.isConnected() || !interface) {
            stopPacmanBrokerFixtureForTest();
            return false;
        }
        QElapsedTimer timer;
        timer.start();
        bool registered = false;
        while (timer.elapsed() < 3000 && pacman_broker_process_->state() != QProcess::NotRunning) {
            const QDBusReply<bool> reply = interface->isServiceRegistered(
                QStringLiteral("org.cosmos.SoftwareVersionManager1"));
            if (reply.isValid() && reply.value()) {
                registered = true;
                break;
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(20);
        }
        if (!registered) {
            stopPacmanBrokerFixtureForTest();
            return false;
        }
        pacman_broker_fixture_enabled_ = true;
        emit inventoryChanged();
        return true;
    }

public:

    Q_INVOKABLE void stopPacmanBrokerFixtureForTest()
    {
        pacman_broker_fixture_enabled_ = false;
        if (pacman_broker_process_) {
            if (pacman_broker_process_->state() != QProcess::NotRunning) {
                pacman_broker_process_->terminate();
                if (!pacman_broker_process_->waitForFinished(1000)) {
                    pacman_broker_process_->kill();
                    pacman_broker_process_->waitForFinished(1000);
                }
            }
            pacman_broker_process_.reset();
        }
        pacman_broker_runtime_.reset();
    }

    Q_INVOKABLE QString pacmanBrokerFixtureStateForTest() const
    {
        if (!pacman_broker_runtime_)
            return {};
        QFile file(pacman_broker_runtime_->filePath(QStringLiteral("transactions.json")));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        if (!document.isArray() || document.array().size() != 1)
            return {};
        return document.array().first().toObject().value(QStringLiteral("state")).toString();
    }

    Q_INVOKABLE int pacmanBrokerFixtureEntryCountForTest() const
    {
        if (!pacman_broker_runtime_)
            return 0;
        QFile file(pacman_broker_runtime_->filePath(QStringLiteral("transactions.json")));
        if (!file.open(QIODevice::ReadOnly))
            return 0;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        return document.isArray() ? document.array().size() : 0;
    }

    Q_INVOKABLE int pacmanBrokerFixtureAuthorizationCountForTest() const
    {
        if (!pacman_broker_runtime_)
            return 0;
        QFile file(pacman_broker_runtime_->filePath(QStringLiteral("authorization-calls")));
        if (!file.open(QIODevice::ReadOnly))
            return 0;
        return file.readAll().count('\n');
    }

    Q_INVOKABLE bool sendPacmanUpdateExecutionInput(const QString &line)
    {
        return (pacman_process_fixture_enabled_ || pacman_broker_fixture_enabled_)
            && pacman_worker_client_
            && pacman_update_execution_.value(QStringLiteral("state")).toString()
                == QStringLiteral("running")
            && pacman_update_execution_.value(QStringLiteral("interactionAvailable")).toBool()
            && pacman_worker_client_->sendInputLine(line);
    }
    Q_INVOKABLE void setPacmanFakeExecutorForTest(bool succeeds)
    {
        fake_executor_enabled_ = true;
        fake_executor_succeeds_ = succeeds;
    }
    Q_INVOKABLE void setPacmanVerificationForTest(const QVariantMap &verification)
    {
        pacman_update_verification_ = verification;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setPacmanUnknownPreflightForTest()
    {
        pacman_preflight_.insert(QStringLiteral("unknownCount"), 1);
        pacman_preflight_.insert(QStringLiteral("executionAvailable"), false);
        pacman_preflight_.insert(QStringLiteral("checks"), QVariantList{
            QVariantMap{{QStringLiteral("label"), QStringLiteral("事务计划")},
                        {QStringLiteral("status"), QStringLiteral("passed")},
                        {QStringLiteral("detail"), QStringLiteral("完整")}},
            QVariantMap{{QStringLiteral("label"), QStringLiteral("恢复条件")},
                        {QStringLiteral("status"), QStringLiteral("unknown")},
                        {QStringLiteral("detail"), QStringLiteral("恢复条件待核实")}}
        });
        emit inventoryChanged();
    }
    Q_INVOKABLE QVariantMap decidePacmanUpdateConfirmation(
        const QString &expectedRunId, const QString &expectedPlanFingerprint,
        const QString &expectedPreflightId, const QString &decision)
    {
        ++pacman_confirmation_call_count_;
        using namespace ecosystem::inventory::pacman;

        SystemUpdatePlan plan;
        plan.state = pacman_update_plan_.value(QStringLiteral("state")).toString()
                == QStringLiteral("candidate_preview")
            ? SystemUpdatePlanState::candidate_preview : SystemUpdatePlanState::partial;
        plan.installed_count = static_cast<std::size_t>(
            pacman_update_plan_.value(QStringLiteral("installedCount")).toInt());
        plan.checked_count = static_cast<std::size_t>(
            pacman_update_plan_.value(QStringLiteral("checkedCount")).toInt());
        plan.unavailable_count = static_cast<std::size_t>(
            pacman_update_plan_.value(QStringLiteral("unavailableCount")).toInt());
        plan.cancelled_count = static_cast<std::size_t>(
            pacman_update_plan_.value(QStringLiteral("cancelledCount")).toInt());
        plan.incomplete_count = static_cast<std::size_t>(
            pacman_update_plan_.value(QStringLiteral("incompleteCount")).toInt());
        plan.source_error_count = static_cast<std::size_t>(
            pacman_update_plan_.value(QStringLiteral("sourceErrorCount")).toInt());
        const int candidateCount = pacman_update_plan_
            .value(QStringLiteral("candidateCount")).toInt();
        plan.candidate_records.resize(candidateCount > 0
            ? static_cast<std::size_t>(candidateCount) : 0);

        SystemUpdatePreflight preflight;
        preflight.blocked_count = static_cast<std::size_t>(
            pacman_preflight_.value(QStringLiteral("blockedCount")).toInt());
        preflight.unknown_count = static_cast<std::size_t>(
            pacman_preflight_.value(QStringLiteral("unknownCount")).toInt());
        preflight.execution_available = pacman_preflight_
            .value(QStringLiteral("executionAvailable")).toBool();
        const QString route = pacman_preflight_
            .value(QStringLiteral("executionRoute")).toString();
        preflight.update_route = route == QStringLiteral("omarchy_standard")
            ? SystemUpdateRoute::omarchy_standard
            : route == QStringLiteral("pacman_full_system")
                ? SystemUpdateRoute::pacman_full_system : SystemUpdateRoute::unknown;
        preflight.update_route_program = pacman_preflight_
            .value(QStringLiteral("executionProgram")).toString().toStdString();
        for (const QVariant &value : pacman_preflight_
                 .value(QStringLiteral("checks")).toList()) {
            const QVariantMap check = value.toMap();
            const QString status = check.value(QStringLiteral("status")).toString();
            const auto coreStatus = status == QStringLiteral("passed")
                ? PreflightCheckStatus::passed
                : status == QStringLiteral("blocked")
                    ? PreflightCheckStatus::blocked : PreflightCheckStatus::unknown;
            preflight.checks.push_back({{}, coreStatus, {}});
        }

        SystemUpdateConfirmationIdentity identity;
        identity.scan_running = scan_running_;
        identity.expected_run_id = expectedRunId.toStdString();
        identity.current_run_id = pacman_update_plan_
            .value(QStringLiteral("runId")).toString().toStdString();
        identity.expected_plan_fingerprint = expectedPlanFingerprint.toStdString();
        identity.current_plan_fingerprint = pacman_update_plan_
            .value(QStringLiteral("planFingerprint")).toString().toStdString();
        identity.expected_preflight_id = expectedPreflightId.toStdString();
        const bool preflightRunMatches = pacman_preflight_
            .value(QStringLiteral("runId")).toString()
            == pacman_update_plan_.value(QStringLiteral("runId")).toString();
        identity.current_preflight_id = preflightRunMatches
            ? pacman_preflight_.value(QStringLiteral("preflightId")).toString().toStdString()
            : std::string{};

        SystemUpdateConfirmationDecision typedDecision;
        if (decision == QStringLiteral("confirm"))
            typedDecision = SystemUpdateConfirmationDecision::confirm;
        else if (decision == QStringLiteral("reject"))
            typedDecision = SystemUpdateConfirmationDecision::reject;
        else if (decision == QStringLiteral("cancel"))
            typedDecision = SystemUpdateConfirmationDecision::cancel;
        else
            return {{QStringLiteral("state"), QStringLiteral("blocked")},
                    {QStringLiteral("executionAuthorizationGranted"), false},
                    {QStringLiteral("detail"), QStringLiteral("确认决定无效。")}};

        const SystemUpdateConfirmation result = decide_system_update_confirmation(
            plan, preflight, identity, typedDecision);
        QString state;
        switch (result.state) {
        case SystemUpdateConfirmationState::confirmed: state = QStringLiteral("confirmed"); break;
        case SystemUpdateConfirmationState::rejected: state = QStringLiteral("rejected"); break;
        case SystemUpdateConfirmationState::cancelled: state = QStringLiteral("cancelled"); break;
        case SystemUpdateConfirmationState::blocked: state = QStringLiteral("blocked"); break;
        case SystemUpdateConfirmationState::stale: state = QStringLiteral("stale"); break;
        }
        const bool authorized = result.execution_authorized;
        pacman_update_confirmation_ = {
            {QStringLiteral("state"), state},
            {QStringLiteral("runId"), expectedRunId},
            {QStringLiteral("planFingerprint"), expectedPlanFingerprint},
            {QStringLiteral("preflightId"), expectedPreflightId},
            {QStringLiteral("executionAuthorizationGranted"), authorized},
            {QStringLiteral("executionAuthorization"), authorized
                 ? QStringLiteral("granted") : QStringLiteral("not_granted")},
            {QStringLiteral("detail"), QString::fromStdString(result.detail)}
        };
        if (result.execution_authorized) {
            const SystemUpdateExecutionAuthorization authorization{
                true, identity.current_run_id, identity.current_plan_fingerprint,
                identity.current_preflight_id};
            const auto observer = [this](const SystemUpdateExecutionResult &execution) {
                pacman_update_execution_ = pacmanExecutionMap(execution,
                    pacman_process_fixture_enabled_ || pacman_broker_fixture_enabled_
                        || fake_executor_enabled_);
                emit inventoryChanged();
            };
            const bool alreadyStarted = same_system_update_transaction_already_started(
                pacmanExecutionResultFromMap(pacman_update_execution_), identity);

            if (pacman_process_fixture_enabled_) {
                const auto preparation = prepare_confirmed_system_update(
                    plan, preflight, identity, authorization, alreadyStarted,
                    pacman_process_policy_);
                const auto execution = pacman_worker_client_->start(preparation, observer);
                pacman_update_execution_ = pacmanExecutionMap(execution, true);
            } else if (fake_executor_enabled_) {
                const auto fakeExecutor = SystemUpdateExecutor([this](const SystemUpdateCommand &command,
                                               const SystemUpdateExecutorOutput &output) {
                      ++fake_execution_call_count_;
                      QString routeName = QStringLiteral("unknown");
                      if (command.route == SystemUpdateRoute::omarchy_standard)
                          routeName = QStringLiteral("omarchy_standard");
                      else if (command.route == SystemUpdateRoute::pacman_full_system)
                          routeName = QStringLiteral("pacman_full_system");
                      QStringList arguments;
                      for (const std::string &argument : command.arguments)
                          arguments.push_back(QString::fromStdString(argument));
                      fake_execution_command_ = {
                          {QStringLiteral("route"), routeName},
                          {QStringLiteral("program"), QString::fromStdString(command.program)},
                          {QStringLiteral("arguments"), arguments},
                          {QStringLiteral("requiresPrivilege"), command.requires_privilege}
                      };
                      output("FAKE: full-system transaction started");
                      if (fake_executor_succeeds_)
                          output("FAKE: package results recorded");
                      return SystemUpdateExecutorResult{
                          true, fake_executor_succeeds_,
                          fake_executor_succeeds_ ? "fake completed" : "fake exit status 1"};
                });
                const auto execution = execute_confirmed_system_update(
                    plan, preflight, identity, authorization, fakeExecutor, observer,
                    alreadyStarted);
                pacman_update_execution_ = pacmanExecutionMap(execution, true);
            } else {
                const std::string testProgram =
                    QString::fromUtf8(PACMAN_PROCESS_FIXTURE).toStdString();
                pacman_process_policy_ = {};
                pacman_process_policy_.omarchy_programs = {testProgram};
                pacman_process_policy_.require_root_owned = false;
                preflight.update_route_program = testProgram;
                pacman_worker_runtime_ = std::make_unique<QTemporaryDir>();
                // Keep the no-Broker path isolated from a host-installed system
                // Broker; the session-bus test worker reports unavailable when
                // no fixture service is registered.
                pacman_worker_client_ = std::make_unique<SystemUpdateWorkerClient>(
                    QString::fromUtf8(PACMAN_WORKER_BROKER_TEST),
                    pacman_worker_runtime_->path());
                const auto preparation = prepare_confirmed_system_update(
                    plan, preflight, identity, authorization, alreadyStarted,
                    pacman_process_policy_);
                const auto execution = pacman_worker_client_->start(preparation, observer);
                pacman_update_execution_ = pacmanExecutionMap(
                    execution, pacman_broker_fixture_enabled_);
            }
        } else {
            const QString executionState = result.state == SystemUpdateConfirmationState::stale
                ? QStringLiteral("stale")
                : result.state == SystemUpdateConfirmationState::blocked
                    ? QStringLiteral("blocked") : QStringLiteral("not_started");
            pacman_update_execution_ = {
                {QStringLiteral("state"), executionState},
                {QStringLiteral("executorAvailable"), false},
                {QStringLiteral("runId"), QString::fromStdString(identity.current_run_id)},
                {QStringLiteral("planFingerprint"),
                 QString::fromStdString(identity.current_plan_fingerprint)},
                {QStringLiteral("preflightId"),
                 QString::fromStdString(identity.current_preflight_id)},
                {QStringLiteral("output"), QStringList{}},
                {QStringLiteral("detail"), QString::fromStdString(result.detail)},
                {QStringLiteral("simulated"), fake_executor_enabled_}
            };
        }
        emit inventoryChanged();
        return pacman_update_confirmation_;
    }
    Q_INVOKABLE void changePacmanPlanFingerprintForTest(const QString &fingerprint)
    {
        pacman_update_plan_.insert(QStringLiteral("planFingerprint"), fingerprint);
        emit inventoryChanged();
    }
    Q_INVOKABLE void changePacmanPreflightIdForTest(const QString &preflightId)
    {
        pacman_preflight_.insert(QStringLiteral("preflightId"), preflightId);
        emit inventoryChanged();
    }
    Q_INVOKABLE int addMiseFixtureForTest(bool duplicate = false, bool missingSource = false)
    {
        QVariantMap row = record(QStringLiteral("mise:uv"), QStringLiteral("mise:user:uv:0.13.0"),
                                 QStringLiteral("uv"), QStringLiteral("mise 工具"),
                                 QStringLiteral("0.13.0"), QStringLiteral("mise"),
                                 QStringLiteral("mise 管理"));
        row.insert(QStringLiteral("identityManager"), QStringLiteral("mise"));
        row.insert(QStringLiteral("identityPackageId"), QStringLiteral("uv"));
        row.insert(QStringLiteral("installRoot"), QStringLiteral("/fixture/mise/uv/0.13.0"));
        row.insert(QStringLiteral("channel"), QStringLiteral("latest"));
        row.insert(QStringLiteral("origin"), missingSource
                   ? QString{} : QStringLiteral("type=mise.toml,path=/fixture/config.toml"));
        row.insert(QStringLiteral("detailLine"), QStringLiteral("mise · /fixture/mise/uv/0.13.0 · 请求 latest"));
        const int firstIndex = rows_.size();
        beginInsertRows({}, firstIndex, firstIndex + (duplicate ? 1 : 0));
        rows_.push_back(row);
        if (duplicate) {
            row.insert(QStringLiteral("instanceId"), QStringLiteral("mise:user:uv:0.12.0"));
            row.insert(QStringLiteral("currentVersion"), QStringLiteral("0.12.0"));
            row.insert(QStringLiteral("installRoot"), QStringLiteral("/fixture/mise/uv/0.12.0"));
            rows_.push_back(row);
        }
        endInsertRows();
        emit inventoryChanged();
        return firstIndex;
    }
    Q_INVOKABLE void clearMiseFixturesForTest()
    {
        for (int index = rows_.size() - 1; index >= 0; --index) {
            if (rows_.at(index).value(QStringLiteral("identityManager")).toString()
                != QStringLiteral("mise"))
                continue;
            beginRemoveRows({}, index, index);
            rows_.removeAt(index);
            endRemoveRows();
        }
        requestedMiseTools_.clear();
        miseCheckCallCount_ = 0;
        scan_running_ = false;
        scan_update_requested_ = false;
        scan_cancel_requested_ = false;
        emit inventoryChanged();
    }
    Q_INVOKABLE bool checkMiseInstanceForUpdates(const QString &instanceId)
    {
        if (scan_running_)
            return false;
        int selectedIndex = -1;
        QString toolName;
        for (int index = 0; index < rows_.size(); ++index) {
            const QVariantMap &row = rows_.at(index);
            if (row.value(QStringLiteral("instanceId")).toString() != instanceId
                || row.value(QStringLiteral("identityManager")).toString() != QStringLiteral("mise"))
                continue;
            if (selectedIndex >= 0)
                return false;
            selectedIndex = index;
            toolName = row.value(QStringLiteral("identityPackageId")).toString();
        }
        if (selectedIndex < 0 || toolName.isEmpty() || toolName.startsWith(QLatin1Char('-'))
            || rows_.at(selectedIndex).value(QStringLiteral("origin")).toString().isEmpty()
            || rows_.at(selectedIndex).value(QStringLiteral("channel")).toString().isEmpty()
            || rows_.at(selectedIndex).value(QStringLiteral("currentVersion")).toString().isEmpty())
            return false;
        ++miseCheckCallCount_;
        requestedMiseTools_ = {toolName};
        scan_running_ = true;
        scan_update_requested_ = true;
        scan_cancel_requested_ = false;
        emit inventoryChanged();
        QTimer::singleShot(0, this, [this, selectedIndex] {
            rows_[selectedIndex].insert(QStringLiteral("latestVersion"), QStringLiteral("0.13.6"));
            rows_[selectedIndex].insert(QStringLiteral("status"), QStringLiteral("可更新"));
            rows_[selectedIndex].insert(QStringLiteral("coreUpdateStatus"), QStringLiteral("candidate"));
            rows_[selectedIndex].insert(QStringLiteral("updateSource"),
                                        QStringLiteral("mise configured tool source"));
            rows_[selectedIndex].insert(QStringLiteral("updateSourceUri"),
                                        QStringLiteral("https://github.com/astral-sh/uv/releases/tag/0.13.6"));
            rows_[selectedIndex].insert(QStringLiteral("updateFreshness"), QStringLiteral("unknown"));
            scan_running_ = false;
            scan_update_requested_ = false;
            emit inventoryChanged();
        });
        return true;
    }
    Q_INVOKABLE QStringList miseToolsRequestedForTest() const { return requestedMiseTools_; }
    Q_INVOKABLE int miseCheckCallCountForTest() const { return miseCheckCallCount_; }
    Q_INVOKABLE int addUvFixtureForTest(bool duplicate = false, bool pinned = false)
    {
        QVariantMap row = record(QStringLiteral("uv:browser-use"),
                                 QStringLiteral("uv:user:browser-use:0.13.11"),
                                 QStringLiteral("browser-use"), QStringLiteral("uv 工具"),
                                 QStringLiteral("0.13.11"), QStringLiteral("uv tool"),
                                 QStringLiteral("用户级 · uv"));
        row.insert(QStringLiteral("identityManager"), QStringLiteral("uv"));
        row.insert(QStringLiteral("identityPackageId"), QStringLiteral("browser-use"));
        row.insert(QStringLiteral("installRoot"), QStringLiteral("/fixture/uv/tools/browser-use"));
        row.insert(QStringLiteral("installedVersionSpecifier"),
                   pinned ? QStringLiteral("==0.13.11") : QString{});
        row.insert(QStringLiteral("detailLine"), QStringLiteral("uv tool · /fixture/uv/tools/browser-use"));
        const int firstIndex = rows_.size();
        beginInsertRows({}, firstIndex, firstIndex + (duplicate ? 1 : 0));
        rows_.push_back(row);
        if (duplicate) {
            row.insert(QStringLiteral("instanceId"), QStringLiteral("uv:user:browser-use:other"));
            row.insert(QStringLiteral("currentVersion"), QStringLiteral("0.13.10"));
            row.insert(QStringLiteral("installRoot"), QStringLiteral("/fixture/uv/tools/browser-use-other"));
            rows_.push_back(row);
        }
        endInsertRows();
        emit inventoryChanged();
        return firstIndex;
    }
    Q_INVOKABLE void clearUvFixturesForTest()
    {
        for (int index = rows_.size() - 1; index >= 0; --index) {
            if (!rows_.at(index).value(QStringLiteral("instanceId")).toString()
                     .startsWith(QStringLiteral("uv:"))
                && !rows_.at(index).value(QStringLiteral("softwareId")).toString()
                     .startsWith(QStringLiteral("uv:")))
                continue;
            beginRemoveRows({}, index, index);
            rows_.removeAt(index);
            endRemoveRows();
        }
        requestedUvTools_.clear();
        uvCheckEntryCount_ = 0;
        uvCheckCallCount_ = 0;
        uv_model_reset_count_ = 0;
        scan_running_ = false;
        scan_update_requested_ = false;
        scan_cancel_requested_ = false;
        emit inventoryChanged();
    }
    Q_INVOKABLE void refreshUvRowsForTest()
    {
        int selectedRow = -1;
        for (int index = 0; index < rows_.size(); ++index) {
            if (rows_.at(index).value(QStringLiteral("identityManager")).toString()
                == QStringLiteral("uv")) {
                selectedRow = index;
                break;
            }
        }
        if (selectedRow < 0)
            return;
        beginResetModel();
        rows_.move(selectedRow, 0);
        endResetModel();
        ++uv_model_reset_count_;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setUvFixtureManagerForTest(const QString &manager)
    {
        for (int index = 0; index < rows_.size(); ++index) {
            if (!rows_.at(index).value(QStringLiteral("instanceId")).toString()
                     .startsWith(QStringLiteral("uv:")))
                continue;
            rows_[index].insert(QStringLiteral("identityManager"), manager);
            const QModelIndex changed = this->index(index, 0);
            emit dataChanged(changed, changed, {IdentityManagerRole});
            emit inventoryChanged();
            return;
        }
    }
    Q_INVOKABLE void setUvFixtureInstanceIdForTest(const QString &instanceId)
    {
        for (int index = 0; index < rows_.size(); ++index) {
            if (!rows_.at(index).value(QStringLiteral("instanceId")).toString()
                     .startsWith(QStringLiteral("uv:")))
                continue;
            rows_[index].insert(QStringLiteral("instanceId"), instanceId);
            const QModelIndex changed = this->index(index, 0);
            emit dataChanged(changed, changed, {InstanceIdRole});
            emit inventoryChanged();
            return;
        }
    }
    Q_INVOKABLE bool checkUvInstanceForUpdates(const QString &instanceId)
    {
        ++uvCheckEntryCount_;
        if (scan_running_)
            return false;
        int selectedIndex = -1;
        QString toolName;
        for (int index = 0; index < rows_.size(); ++index) {
            const QVariantMap &row = rows_.at(index);
            if (row.value(QStringLiteral("instanceId")).toString() != instanceId
                || row.value(QStringLiteral("identityManager")).toString() != QStringLiteral("uv"))
                continue;
            if (selectedIndex >= 0)
                return false;
            selectedIndex = index;
            toolName = row.value(QStringLiteral("identityPackageId")).toString();
        }
        if (selectedIndex < 0 || toolName.isEmpty() || toolName.startsWith(QLatin1Char('-'))
            || rows_.at(selectedIndex).value(QStringLiteral("installRoot")).toString().isEmpty()
            || rows_.at(selectedIndex).value(QStringLiteral("currentVersion")).toString().isEmpty()
            || !rows_.at(selectedIndex).value(QStringLiteral("installedVersionSpecifier")).toString().isEmpty())
            return false;
        ++uvCheckCallCount_;
        requestedUvTools_ = {toolName};
        scan_running_ = true;
        scan_update_requested_ = true;
        scan_cancel_requested_ = false;
        emit inventoryChanged();
        QTimer::singleShot(0, this, [this, instanceId] {
            for (QVariantMap &row : rows_) {
                if (row.value(QStringLiteral("instanceId")).toString() != instanceId)
                    continue;
                row.insert(QStringLiteral("latestVersion"), QStringLiteral("0.13.14"));
                row.insert(QStringLiteral("status"), QStringLiteral("可更新"));
                row.insert(QStringLiteral("coreUpdateStatus"), QStringLiteral("candidate"));
                row.insert(QStringLiteral("updateSource"), QStringLiteral("PyPI"));
                row.insert(QStringLiteral("updateSourceUri"),
                           QStringLiteral("https://pypi.org/simple"));
                row.insert(QStringLiteral("updateCheckedAtUtc"),
                           QStringLiteral("2026-11-04T09:15:00.000Z"));
                row.insert(QStringLiteral("updateFreshness"), QStringLiteral("unknown"));
                row.insert(QStringLiteral("historicalInstallSourceState"), QStringLiteral("unknown"));
                break;
            }
            scan_running_ = false;
            scan_update_requested_ = false;
            emit inventoryChanged();
        });
        return true;
    }
    Q_INVOKABLE QStringList uvToolsRequestedForTest() const { return requestedUvTools_; }
    Q_INVOKABLE int uvCheckEntryCountForTest() const { return uvCheckEntryCount_; }
    Q_INVOKABLE int uvCheckCallCountForTest() const { return uvCheckCallCount_; }
    Q_INVOKABLE int uvFakeRunnerCallCountForTest() const { return uvCheckCallCount_; }
    Q_INVOKABLE void setScanRunningForTest(bool value)
    {
        if (scan_running_ == value)
            return;
        scan_running_ = value;
        scan_update_requested_ = value;
        scan_cancel_requested_ = false;
        emit inventoryChanged();
    }
    Q_INVOKABLE void resetAgentCliForTest()
    {
        resetAgentCliFixture();
        agent_cli_inventory_count_label_ = QStringLiteral("未知");
        agent_cli_instances_read_count_ = 0;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setAgentCliInventoryCountLabelForTest(const QString &value)
    {
        agent_cli_inventory_count_label_ = value;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setCompletedRunIdForTest(const QString &value)
    {
        if (completed_run_id_ == value)
            return;
        completed_run_id_ = value;
        emit inventoryChanged();
    }
    Q_INVOKABLE void installEmptyOverviewInventoryForTest(int errors, int unavailable)
    {
        beginResetModel();
        rows_.clear();
        source_error_count_ = errors;
        source_unavailable_count_ = unavailable;
        endResetModel();
        emit inventoryChanged();
    }
    Q_INVOKABLE void cancelUpdateChecks()
    {
        if (!scan_running_ || !scan_update_requested_ || scan_cancel_requested_)
            return;
        scan_cancel_requested_ = true;
        emit inventoryChanged();
    }
    Q_INVOKABLE void setVisualReferenceForTest(bool value)
    {
        if (visualReference_ == value)
            return;
        visualReference_ = value;
        emit inventoryChanged();
    }
    Q_INVOKABLE QVariantMap setBatchUpdateInstanceSelected(const QString &instanceId,
                                                           bool selected)
    {
        if (scan_running_ || instanceId.isEmpty())
            return {{QStringLiteral("accepted"), false},
                    {QStringLiteral("changed"), false}};
        int matches = 0;
        for (const QVariantMap &row : rows_) {
            if (row.value(QStringLiteral("instanceId")).toString() == instanceId)
                ++matches;
        }
        if (matches != 1)
            return {{QStringLiteral("accepted"), false},
                    {QStringLiteral("changed"), false}};
        const bool hadSelection = batch_update_selection_.contains(instanceId);
        if (hadSelection != selected) {
            if (selected)
                batch_update_selection_.push_back(instanceId);
            else
                batch_update_selection_.removeAll(instanceId);
            batch_update_selection_.removeDuplicates();
            batch_update_selection_.sort();
            emit inventoryChanged();
        }
        return {{QStringLiteral("accepted"), true},
                {QStringLiteral("changed"), hadSelection != selected},
                {QStringLiteral("selection"), batch_update_selection_}};
    }
    Q_INVOKABLE QVariantMap setBatchUpdateVisibleInstancesSelected(bool selected)
    {
        if (scan_running_)
            return {{QStringLiteral("accepted"), false},
                    {QStringLiteral("changed"), false}};
        QStringList nextSelection = batch_update_selection_;
        for (const QVariantMap &row : rows_) {
            const QString instanceId = row.value(QStringLiteral("instanceId")).toString();
            if (selected && !nextSelection.contains(instanceId))
                nextSelection.push_back(instanceId);
            if (!selected)
                nextSelection.removeAll(instanceId);
        }
        nextSelection.removeDuplicates();
        nextSelection.sort();
        const bool changed = nextSelection != batch_update_selection_;
        batch_update_selection_ = nextSelection;
        if (changed)
            emit inventoryChanged();
        return {{QStringLiteral("accepted"), true},
                {QStringLiteral("changed"), changed},
                {QStringLiteral("selection"), batch_update_selection_}};
    }
    Q_INVOKABLE void clearBatchUpdateSelectionForTest()
    {
        if (batch_update_selection_.isEmpty())
            return;
        batch_update_selection_.clear();
        emit inventoryChanged();
    }
    Q_INVOKABLE void setFilterMode(int value)
    {
        if (filterMode_ == value)
            return;
        beginResetModel();
        filterMode_ = value;
        endResetModel();
        emit inventoryChanged();
    }

    Q_INVOKABLE QVariantMap installHomepageCategoryFixtureForE2e()
    {
        const auto row = [](const QString &softwareId, const QString &instanceId,
                            const QString &name, const QString &category,
                            const QString &productCategory, const QString &source,
                            const QString &updateStatus) {
            return QVariantMap{
                {QStringLiteral("softwareId"), softwareId},
                {QStringLiteral("instanceId"), instanceId},
                {QStringLiteral("displayName"), name},
                {QStringLiteral("category"), category},
                {QStringLiteral("productCategory"), productCategory},
                {QStringLiteral("currentVersion"), QStringLiteral("1.0.0")},
                {QStringLiteral("latestVersion"), updateStatus == QStringLiteral("candidate")
                    ? QStringLiteral("1.1.0") : QStringLiteral("未检查")},
                {QStringLiteral("source"), source},
                {QStringLiteral("instances"), QStringLiteral("1 个隔离实例")},
                {QStringLiteral("status"), updateStatus == QStringLiteral("candidate")
                    ? QStringLiteral("有更新候选") : QStringLiteral("状态未知")},
                {QStringLiteral("coreUpdateStatus"), updateStatus},
                {QStringLiteral("updateStatus"), updateStatus},
                {QStringLiteral("risk"), QStringLiteral("未知")},
                {QStringLiteral("iconName"), QStringLiteral("application-x-executable")},
                {QStringLiteral("updateCheckedAtUtc"), QString{}},
                {QStringLiteral("detailLine"), QString{}},
                {QStringLiteral("scope"), QStringLiteral("隔离测试")},
                {QStringLiteral("description"), QStringLiteral("仅用于首页类别离屏验收")}};
        };
        beginResetModel();
        rows_ = {
            row(QStringLiteral("npm:fixture-cli"), QStringLiteral("fixture:npm:cli"),
                QStringLiteral("fixture-cli"), QStringLiteral("npm 全局包"),
                QStringLiteral("CLI 工具"), QStringLiteral("npm"),
                QStringLiteral("candidate")),
            row(QStringLiteral("pacman:fixture-system-package"),
                QStringLiteral("fixture:pacman:system"),
                QStringLiteral("fixture-system-package"), QStringLiteral("系统软件包"),
                QStringLiteral("系统包与内核"), QStringLiteral("pacman"),
                QStringLiteral("no_candidate")),
            row(QStringLiteral("npm:fixture-library"), QStringLiteral("fixture:npm:unknown"),
                QStringLiteral("fixture-library"), QStringLiteral("npm 全局包"),
                QStringLiteral("未分类"), QStringLiteral("npm"), QStringLiteral("unknown")),
            row(QStringLiteral("desktop:fixture.desktop"), QStringLiteral("fixture:desktop"),
                QStringLiteral("fixture.desktop"), QStringLiteral("桌面应用入口"),
                QStringLiteral("桌面应用"), QStringLiteral("XDG Desktop"),
                QStringLiteral("unknown"))};
        filterMode_ = 0;
        visualReference_ = false;
        endResetModel();
        emit inventoryChanged();
        return {{QStringLiteral("candidateCount"), updateCandidateFilterCount()},
                {QStringLiteral("cliCount"), cliToolFilterCount()},
                {QStringLiteral("systemCount"), systemPackageFilterCount()},
                {QStringLiteral("desktopCount"), desktopSoftwareCount()}};
    }
    Q_INVOKABLE void restoreDefaultHomepageFixtureForE2e()
    {
        beginResetModel();
        rows_ = baseline_rows_;
        instances_ = baseline_instances_;
        filterMode_ = 0;
        searchText_.clear();
        source_error_count_ = 0;
        source_unavailable_count_ = 0;
        visualReference_ = false;
        endResetModel();
        emit inventoryChanged();
    }
    Q_INVOKABLE void setSearchText(const QString &value) { searchText_ = value; emit inventoryChanged(); }
    Q_INVOKABLE void toggleSortOrder()
    {
        beginResetModel();
        sort_descending_ = !sort_descending_;
        std::reverse(rows_.begin(), rows_.end());
        endResetModel();
        emit inventoryChanged();
    }

signals:
    void inventoryChanged();

private:
    void resetAgentCliFixture()
    {
        const QVariantMap npmCommand{
            {QStringLiteral("command"), QStringLiteral("claude")},
            {QStringLiteral("pathState"), QStringLiteral("hit")},
            {QStringLiteral("pathReason"), QStringLiteral("隔离 PATH 首个命中来自 npm 实例。")},
            {QStringLiteral("resolvedPath"), QStringLiteral("/fixture/npm/bin/claude")},
            {QStringLiteral("canonicalTarget"), QStringLiteral("/fixture/npm/cli.js")},
            {QStringLiteral("pathOrder"), 1},
            {QStringLiteral("symlink"), true},
            {QStringLiteral("ownerInstanceIds"), QVariantList{QStringLiteral("npm:user:claude-code")}},
            {QStringLiteral("ownedByThisInstance"), true},
            {QStringLiteral("conflict"), true},
            {QStringLiteral("searchComplete"), true},
            {QStringLiteral("effectiveVersion"), QStringLiteral("未探测；没有执行 CLI 命令")},
            {QStringLiteral("competingHits"), QVariantList{
                 QVariantMap{{QStringLiteral("path"), QStringLiteral("/fixture/npm/bin/claude")},
                             {QStringLiteral("pathOrder"), 1},
                             {QStringLiteral("ownerInstanceIds"), QVariantList{QStringLiteral("npm:user:claude-code")}}},
                 QVariantMap{{QStringLiteral("path"), QStringLiteral("/fixture/mise/bin/claude")},
                             {QStringLiteral("pathOrder"), 2},
                             {QStringLiteral("ownerInstanceIds"), QVariantList{QStringLiteral("mise:project:claude-code")}}}}}
        };
        const QVariantMap miseCommand{
            {QStringLiteral("command"), QStringLiteral("claude")},
            {QStringLiteral("pathState"), QStringLiteral("hit")},
            {QStringLiteral("pathReason"), QStringLiteral("隔离 PATH 首个命中由其他实例提供。")},
            {QStringLiteral("resolvedPath"), QStringLiteral("/fixture/npm/bin/claude")},
            {QStringLiteral("canonicalTarget"), QStringLiteral("/fixture/npm/cli.js")},
            {QStringLiteral("pathOrder"), 1},
            {QStringLiteral("symlink"), true},
            {QStringLiteral("ownerInstanceIds"), QVariantList{QStringLiteral("npm:user:claude-code")}},
            {QStringLiteral("ownedByThisInstance"), false},
            {QStringLiteral("conflict"), true},
            {QStringLiteral("searchComplete"), true},
            {QStringLiteral("effectiveVersion"), QStringLiteral("未探测；没有执行 CLI 命令")},
            {QStringLiteral("competingHits"), npmCommand.value(QStringLiteral("competingHits"))}
        };
        agent_cli_instances_ = {
            QVariantMap{
                {QStringLiteral("instanceId"), QStringLiteral("npm:user:claude-code")},
                {QStringLiteral("softwareId"), QStringLiteral("claude-code")},
                {QStringLiteral("displayName"), QStringLiteral("Claude Code")},
                {QStringLiteral("manager"), QStringLiteral("npm")},
                {QStringLiteral("managerPackageId"), QStringLiteral("claude-code")},
                {QStringLiteral("category"), QStringLiteral("npm 全局包")},
                {QStringLiteral("classification"), QStringLiteral("CLI 命令入口已观察；Agent 类型未知。")},
                {QStringLiteral("installedVersion"), QStringLiteral("1.0.28")},
                {QStringLiteral("candidateVersion"), QStringLiteral("1.0.32")},
                {QStringLiteral("candidateStatus"), QStringLiteral("candidate")},
                {QStringLiteral("upstreamLatestVersion"), QStringLiteral("未检查")},
                {QStringLiteral("channel"), QStringLiteral("latest")},
                {QStringLiteral("updateSource"), QStringLiteral("当前 npm Registry 查询")},
                {QStringLiteral("updateSourceUri"), QStringLiteral("https://registry.invalid/")},
                {QStringLiteral("scope"), QStringLiteral("用户级")},
                {QStringLiteral("managerInstallRoot"), QStringLiteral("/fixture/npm/node_modules")},
                {QStringLiteral("historicalInstallSourceState"), QStringLiteral("unknown")},
                {QStringLiteral("historicalInstallSourceLabel"), QStringLiteral("历史安装来源未知")},
                {QStringLiteral("historicalInstallSourceUri"), QString{}},
                {QStringLiteral("runtimeAssociation"), QStringLiteral("待核实")},
                {QStringLiteral("executableMetadataState"), QStringLiteral("observed")},
                {QStringLiteral("executableMetadataDetail"), QStringLiteral("package.json bin")},
                {QStringLiteral("commands"), QVariantList{npmCommand}}
            },
            QVariantMap{
                {QStringLiteral("instanceId"), QStringLiteral("mise:project:claude-code")},
                {QStringLiteral("softwareId"), QStringLiteral("claude-code")},
                {QStringLiteral("displayName"), QStringLiteral("Claude Code")},
                {QStringLiteral("manager"), QStringLiteral("mise")},
                {QStringLiteral("managerPackageId"), QStringLiteral("claude-code")},
                {QStringLiteral("category"), QStringLiteral("mise 工具")},
                {QStringLiteral("classification"), QStringLiteral("CLI 命令入口已观察；Agent 类型未知。")},
                {QStringLiteral("installedVersion"), QStringLiteral("1.0.21")},
                {QStringLiteral("candidateVersion"), QString{}},
                {QStringLiteral("candidateStatus"), QStringLiteral("unknown")},
                {QStringLiteral("upstreamLatestVersion"), QStringLiteral("未检查")},
                {QStringLiteral("channel"), QString{}},
                {QStringLiteral("updateSource"), QString{}},
                {QStringLiteral("updateSourceUri"), QString{}},
                {QStringLiteral("scope"), QStringLiteral("项目级")},
                {QStringLiteral("managerInstallRoot"), QStringLiteral("/fixture/mise/installs/claude-code")},
                {QStringLiteral("historicalInstallSourceState"), QStringLiteral("unknown")},
                {QStringLiteral("historicalInstallSourceLabel"), QStringLiteral("历史安装来源未知")},
                {QStringLiteral("historicalInstallSourceUri"), QString{}},
                {QStringLiteral("runtimeAssociation"), QStringLiteral("待核实")},
                {QStringLiteral("executableMetadataState"), QStringLiteral("observed")},
                {QStringLiteral("executableMetadataDetail"), QStringLiteral("隔离命令元数据")},
                {QStringLiteral("commands"), QVariantList{miseCommand}}
            }
        };
    }

    static QVariantMap pacmanExecutionMap(
        const ecosystem::inventory::pacman::SystemUpdateExecutionResult &execution,
        bool simulated)
    {
        using ecosystem::inventory::pacman::SystemUpdateExecutionState;
        QString state;
        switch (execution.state) {
        case SystemUpdateExecutionState::not_started: state = QStringLiteral("not_started"); break;
        case SystemUpdateExecutionState::ready: state = QStringLiteral("ready"); break;
        case SystemUpdateExecutionState::stale: state = QStringLiteral("stale"); break;
        case SystemUpdateExecutionState::blocked: state = QStringLiteral("blocked"); break;
        case SystemUpdateExecutionState::starting: state = QStringLiteral("starting"); break;
        case SystemUpdateExecutionState::running: state = QStringLiteral("running"); break;
        case SystemUpdateExecutionState::succeeded: state = QStringLiteral("succeeded"); break;
        case SystemUpdateExecutionState::failed: state = QStringLiteral("failed"); break;
        case SystemUpdateExecutionState::cancelled: state = QStringLiteral("cancelled"); break;
        case SystemUpdateExecutionState::outcome_unknown: state = QStringLiteral("outcome_unknown"); break;
        }
        QStringList output;
        for (const std::string &line : execution.output)
            output.push_back(QString::fromStdString(line));
        return {
            {QStringLiteral("state"), state},
            {QStringLiteral("executorAvailable"), execution.executor_available},
            {QStringLiteral("runId"), QString::fromStdString(execution.run_id)},
            {QStringLiteral("planFingerprint"),
             QString::fromStdString(execution.plan_fingerprint)},
            {QStringLiteral("preflightId"), QString::fromStdString(execution.preflight_id)},
            {QStringLiteral("output"), output},
            {QStringLiteral("detail"), QString::fromStdString(execution.detail)},
            {QStringLiteral("permissionState"), QString::fromStdString(execution.permission_state)},
            {QStringLiteral("interactionAvailable"), execution.interaction_available},
            {QStringLiteral("brokerPreflightStatus"),
             QString::fromStdString(execution.broker_preflight_status)},
            {QStringLiteral("brokerPreflightDetail"),
             QString::fromStdString(execution.broker_preflight_detail)},
            {QStringLiteral("brokerPreflightCheckedAtUtc"),
             QString::fromStdString(execution.broker_preflight_checked_at_utc)},
            {QStringLiteral("brokerPreflightEvidenceDigest"),
             QString::fromStdString(execution.broker_preflight_evidence_digest)},
            {QStringLiteral("brokerPreflightBlockedCount"),
             static_cast<qulonglong>(execution.broker_preflight_blocked_count)},
            {QStringLiteral("brokerPreflightUnknownCount"),
             static_cast<qulonglong>(execution.broker_preflight_unknown_count)},
            {QStringLiteral("simulated"), simulated}
        };
    }
    static ecosystem::inventory::pacman::SystemUpdateExecutionResult
    pacmanExecutionResultFromMap(const QVariantMap &map)
    {
        using namespace ecosystem::inventory::pacman;
        SystemUpdateExecutionResult result;
        const QString state = map.value(QStringLiteral("state")).toString();
        if (state == QStringLiteral("starting")) result.state = SystemUpdateExecutionState::starting;
        else if (state == QStringLiteral("running")) result.state = SystemUpdateExecutionState::running;
        else if (state == QStringLiteral("succeeded")) result.state = SystemUpdateExecutionState::succeeded;
        else if (state == QStringLiteral("failed")) result.state = SystemUpdateExecutionState::failed;
        else if (state == QStringLiteral("blocked")) result.state = SystemUpdateExecutionState::blocked;
        else if (state == QStringLiteral("outcome_unknown")) result.state = SystemUpdateExecutionState::outcome_unknown;
        else if (state == QStringLiteral("stale")) result.state = SystemUpdateExecutionState::stale;
        else if (state == QStringLiteral("ready")) result.state = SystemUpdateExecutionState::ready;
        result.run_id = map.value(QStringLiteral("runId")).toString().toStdString();
        result.plan_fingerprint = map.value(QStringLiteral("planFingerprint")).toString().toStdString();
        result.preflight_id = map.value(QStringLiteral("preflightId")).toString().toStdString();
        return result;
    }
    void resetPacmanExecutionForTest()
    {
        stopPacmanBrokerFixtureForTest();
        pacman_worker_client_.reset();
        pacman_worker_runtime_.reset();
        pacman_process_fixture_enabled_ = false;
        pacman_update_execution_ = {
            {QStringLiteral("state"), QStringLiteral("not_started")},
            {QStringLiteral("executorAvailable"), false},
            {QStringLiteral("runId"), QString{}},
            {QStringLiteral("planFingerprint"), QString{}},
            {QStringLiteral("preflightId"), QString{}},
            {QStringLiteral("output"), QStringList{}},
            {QStringLiteral("detail"), QStringLiteral("尚未确认事务。")},
            {QStringLiteral("permissionState"), QStringLiteral("not_requested")},
            {QStringLiteral("interactionAvailable"), false},
            {QStringLiteral("brokerPreflightStatus"), QStringLiteral("not_checked")},
            {QStringLiteral("brokerPreflightDetail"), QString{}},
            {QStringLiteral("brokerPreflightCheckedAtUtc"), QString{}},
            {QStringLiteral("brokerPreflightEvidenceDigest"), QString{}},
            {QStringLiteral("brokerPreflightBlockedCount"), 0},
            {QStringLiteral("brokerPreflightUnknownCount"), 0},
            {QStringLiteral("simulated"), true}
        };
        fake_execution_command_.clear();
    }

    static QVariantMap record(const QString &softwareId, const QString &instanceId,
                              const QString &name, const QString &category,
                              const QString &version, const QString &source,
                              const QString &scope)
    {
        return {{"softwareId", softwareId}, {"instanceId", instanceId},
                {"displayName", name}, {"category", category},
                {"productCategory", category},
                {"currentVersion", version}, {"latestVersion", QStringLiteral("未检查")},
                {"source", source}, {"instances", QStringLiteral("1 个实例")},
                {"status", QStringLiteral("未检查")}, {"risk", QStringLiteral("未知")},
                {"updateStatus", QStringLiteral("unknown")},
                {"iconName", QStringLiteral("application-x-executable")},
                {"coreUpdateStatus", QStringLiteral("unknown")},
                {"installedVersionSpecifier", QString{}},
                {"installedSourceRevision", QString{}}, {"installedSourceUri", QString{}},
                {"historicalInstallSourceState", QStringLiteral("unknown")},
                {"updateSource", QString{}}, {"updateSourceUri", QString{}},
                {"updateChannel", QString{}}, {"updateCheckedAtUtc", QString{}},
                {"updateMetadataRevision", QString{}},
                {"updateFreshness", QStringLiteral("unknown")},
                {"updateMetadataCacheState", QStringLiteral("未知")},
                {"description", QStringLiteral("合成 UI 测试记录")}, {"scope", scope},
                {"detailLine", QStringLiteral("测试路径")},
                {"identityManager", source == QStringLiteral("npm 全局")
                    ? QStringLiteral("npm-global") : source},
                {"identityScope", scope}, {"installRoot", QStringLiteral("/fixture")},
                {"identityPackageId", softwareId}, {"channel", QStringLiteral("stable")},
                {"querySourceUri", source == QStringLiteral("npm 全局")
                    ? QStringLiteral("https://registry.npmjs.org/") : QString{}},
                {"queryChannel", source == QStringLiteral("npm 全局")
                    ? QStringLiteral("latest") : QString{}},
                {"querySourceFingerprint", source == QStringLiteral("npm 全局")
                    ? QStringLiteral("sha256:1111111111111111111111111111111111111111111111111111111111111111")
                    : QString{}},
                {"queryEligible", source == QStringLiteral("npm 全局")},
                {"qualifier", QString{}}, {"architecture", QStringLiteral("x86_64")},
                {"branch", QStringLiteral("stable")}, {"origin", QStringLiteral("fixture")}};
    }
    static QVariantMap instance(const QString &id, const QString &source,
                                const QString &version, const QString &latest,
                                const QString &status, const QString &scope,
                                const QString &managerId)
    {
        QVariantMap row{
            {"softwareId", QStringLiteral("claude-code")}, {"instanceId", id},
            {"displayName", QStringLiteral("Claude Code")}, {"source", source},
            {"currentVersion", version}, {"latestVersion", latest}, {"status", status},
            {"scope", scope}, {"iconName", QStringLiteral("application-x-executable")},
            {"identityManager", managerId},
            {"coreUpdateStatus", status == QStringLiteral("可更新")
                                    ? QStringLiteral("candidate")
                                    : (status == QStringLiteral("最新")
                                           ? QStringLiteral("up_to_date")
                                           : QStringLiteral("unknown"))},
            {"installedSourceRevision", QString{}}, {"installedSourceUri", QString{}},
            {"updateSource", QString{}}, {"updateSourceUri", QString{}},
            {"updateChannel", QString{}}, {"updateCheckedAtUtc", QString{}},
            {"updateMetadataRevision", QString{}},
            {"updateFreshness", QStringLiteral("unknown")},
            {"updateMetadataCacheState", QStringLiteral("未知")},
            {"detailLine", QStringLiteral("合成安装实例")}
        };
        if (id.startsWith(QStringLiteral("npm:"))) {
            row.insert("installedSourceRevision", QStringLiteral("fixture-integrity"));
            row.insert("installedSourceUri", QStringLiteral(
                "https://registry.npmjs.org/claude-code/-/claude-code-1.0.28.tgz"));
            row.insert("updateSource", QStringLiteral("registry.npmjs.org"));
            row.insert("updateSourceUri", QStringLiteral("https://registry.npmjs.org/"));
            row.insert("updateChannel", QStringLiteral("latest"));
            row.insert("updateCheckedAtUtc", QStringLiteral("2026-11-01T12:00:00.000Z"));
            row.insert("updateMetadataRevision", QStringLiteral("fixture-packument"));
            row.insert("updateMetadataCacheState", QStringLiteral("是"));
        }
        return row;
    }

    QVector<QVariantMap> rows_;
    QVector<QVariantMap> instances_;
    QVector<QVariantMap> baseline_rows_;
    QVector<QVariantMap> baseline_instances_;
    QVariantList agent_cli_instances_;
    QString agent_cli_inventory_count_label_ = QStringLiteral("未知");
    mutable int agent_cli_instances_read_count_ = 0;
    QHash<int, QByteArray> roleNames_;
    int instanceCount_ = 3;
    int filterMode_ = 0;
    bool sort_descending_ = false;
    bool scan_running_ = false;
    bool scan_update_requested_ = false;
    bool scan_cancel_requested_ = false;
    int source_error_count_ = 0;
    int source_unavailable_count_ = 0;
    QString completed_run_id_;
    QStringList local_scan_diagnostic_lines_;
    bool visualReference_ = false;
    QString searchText_;
    QStringList batch_update_selection_;
    QStringList requestedMiseTools_;
    int miseCheckCallCount_ = 0;
    QStringList requestedUvTools_;
    int uvCheckEntryCount_ = 0;
    int uvCheckCallCount_ = 0;
    int uv_model_reset_count_ = 0;
    QVariantMap pacman_update_plan_{{QStringLiteral("state"), QStringLiteral("not_checked")},
                                   {QStringLiteral("runId"), QString{}},
                                   {QStringLiteral("planFingerprint"), QString{}},
                                   {QStringLiteral("installedCount"), 0},
                                   {QStringLiteral("checkedCount"), 0},
                                   {QStringLiteral("candidateCount"), 0},
                                   {QStringLiteral("unavailableCount"), 0},
                                   {QStringLiteral("cancelledCount"), 0},
                                   {QStringLiteral("incompleteCount"), 0},
                                   {QStringLiteral("sourceErrorCount"), 0},
                                   {QStringLiteral("candidates"), QVariantList{}},
                                   {QStringLiteral("transactionScope"), QStringLiteral("full_system")},
                                   {QStringLiteral("executionAvailable"), false}};
    QVariantMap aur_delegated_update_plan_;
    QString aur_delegated_update_status_ = QStringLiteral("尚未委托 AUR helper 更新");
    QString aur_selected_instance_id_;
    int aur_delegated_execute_call_count_ = 0;
    QVariantMap desktop_update_plan_;
    QString desktop_update_status_ = QStringLiteral("尚未检查桌面入口更新源");
    QString desktop_selected_instance_id_;
    int desktop_update_check_call_count_ = 0;
    QVariantMap app_image_replace_preview_;
    QVariantMap app_image_replace_pending_;
    QString app_image_replace_status_ = QStringLiteral("尚未准备 AppImage 安全替换");
    bool app_image_replace_busy_ = false;
    QVariantList app_image_replace_records_;
    int app_image_prepare_calls_ = 0;
    int app_image_confirm_calls_ = 0;
    int app_image_rollback_calls_ = 0;
    QVariantMap unified_task_queue_;
    QString unified_task_queue_status_ = QStringLiteral("统一任务队列空闲");
    int unified_queue_pause_calls_ = 0;
    int unified_queue_cancel_calls_ = 0;
    QVariantMap recovery_diagnostics_;
    QVariantMap recovery_second_diagnostics_;
    QVariantList recovery_subjects_;
    int recovery_select_calls_ = 0;
    QVariantMap notification_digest_settings_{
        {QStringLiteral("enabled"), false},
        {QStringLiteral("period"), QStringLiteral("daily")},
        {QStringLiteral("periodLabel"), QStringLiteral("每日")},
        {QStringLiteral("minuteOfDay"), 540},
        {QStringLiteral("hour"), 9},
        {QStringLiteral("minute"), 0},
        {QStringLiteral("timeText"), QStringLiteral("09:00")},
        {QStringLiteral("weekdayMask"), 1},
        {QStringLiteral("weekdayIndex"), 0},
        {QStringLiteral("weekdayLabel"), QStringLiteral("周一")},
        {QStringLiteral("scheduleLabel"), QStringLiteral("每日 09:00")},
        {QStringLiteral("timeZoneId"), QString{}},
        {QStringLiteral("localTimeZoneId"), QStringLiteral("UTC")},
        {QStringLiteral("lastGeneratedAtUtc"), QString{}},
        {QStringLiteral("lastGeneratedLabel"), QStringLiteral("尚未生成")},
        {QStringLiteral("lastDigestTitle"), QString{}},
        {QStringLiteral("lastDigestBody"), QString{}},
        {QStringLiteral("lastDigestHadContent"), false},
        {QStringLiteral("storageReady"), true},
        {QStringLiteral("invalid"), false},
        {QStringLiteral("deliveryState"), QStringLiteral("not_attempted")},
        {QStringLiteral("status"), QStringLiteral(
            "更新摘要默认关闭；可选择每日或每周，在应用运行时生成只读摘要。")},
        {QStringLiteral("notice"), QStringLiteral(
            "可选日报/周报，默认关闭；仅在应用运行时按计划生成只读摘要，不执行更新、不触发后台检查 C2、不改变自动更新或系统配置。")}};
    QVariantMap notification_digest_preview_{
        {QStringLiteral("hasContent"), true},
        {QStringLiteral("due"), false},
        {QStringLiteral("period"), QStringLiteral("daily")},
        {QStringLiteral("periodLabel"), QStringLiteral("每日")},
        {QStringLiteral("title"), QStringLiteral("每日更新摘要 · 2026-12-29")},
        {QStringLiteral("body"), QStringLiteral(
            "待处理更新实例：2 个\n完整系统升级事务：1 个\n操作失败：1 项\n来源异常：1 项\n未读通知：2 条\n统计窗口（最近 24 小时）：事件 4 条，已解决 1 条\n统计口径：待处理更新实例按实例去重；完整系统升级事务按事务去重（不按软件包计数）；操作失败与来源异常分开统计。\n只读汇总：不执行更新、不触发后台检查、不改变自动检查或自动更新设置。")},
        {QStringLiteral("lines"), QVariantList{
            QStringLiteral("待处理更新实例：2 个"),
            QStringLiteral("完整系统升级事务：1 个"),
            QStringLiteral("操作失败：1 项"),
            QStringLiteral("来源异常：1 项")}},
        {QStringLiteral("windowStartUtc"), QStringLiteral("2026-12-28T09:00:00.000Z")},
        {QStringLiteral("generatedAtUtc"), QStringLiteral("2026-12-29T09:00:00.000Z")},
        {QStringLiteral("timeZoneId"), QStringLiteral("UTC")},
        {QStringLiteral("detail"), QStringLiteral("今日摘要已生成。")},
        {QStringLiteral("pendingUpdateInstances"), 2},
        {QStringLiteral("systemUpdateTransactions"), 1},
        {QStringLiteral("operationFailures"), 1},
        {QStringLiteral("sourceIssues"), 1},
        {QStringLiteral("unreadEvents"), 2},
        {QStringLiteral("resolvedInWindow"), 1},
        {QStringLiteral("eventsInWindow"), 4},
        {QStringLiteral("counts"), QVariantMap{
            {QStringLiteral("pendingUpdateInstances"), 2},
            {QStringLiteral("systemUpdateTransactions"), 1},
            {QStringLiteral("operationFailures"), 1},
            {QStringLiteral("sourceIssues"), 1},
            {QStringLiteral("unreadEvents"), 2},
            {QStringLiteral("resolvedInWindow"), 1},
            {QStringLiteral("eventsInWindow"), 4}}}};
    QString notification_digest_status_ = QStringLiteral(
        "更新摘要默认关闭；可选择每日或每周，在应用运行时生成只读摘要。");
    QString notification_digest_delivery_state_ = QStringLiteral("not_attempted");
    int notification_digest_save_calls_ = 0;
    int notification_digest_generate_calls_ = 0;
    int notification_digest_copy_calls_ = 0;
    QVariantMap auto_update_whitelist_{
        {QStringLiteral("enabled"), false},
        {QStringLiteral("storageReady"), true},
        {QStringLiteral("invalid"), false},
        {QStringLiteral("status"), QStringLiteral("B3 高级自动更新默认关闭；白名单不授权任何自动更新。")},
        {QStringLiteral("notice"), QStringLiteral(
            "B3 高级自动更新默认关闭；仅白名单中精确绑定安装实例 + 管理器 + 用户级 scope + 已验证来源身份的实例可自动更新。系统包、内核/基础包/驱动、完整系统升级、Omarchy/AUR 构建、Flatpak/AppImage（资格标准待产品确认）、语言运行时、固定版本、项目依赖及来源变化均不进入无人值守；开启 B3 不改变后台检查 C2，也不预存 root 权限。删除白名单不会卸载软件。")},
        {QStringLiteral("whitelistedCount"), 0},
        {QStringLiteral("eligibleCount"), 0},
        {QStringLiteral("blockedCount"), 1},
        {QStringLiteral("pausedCount"), 0},
        {QStringLiteral("entries"), QVariantList{}},
        {QStringLiteral("candidates"), QVariantList{
            QVariantMap{
                {QStringLiteral("instanceId"), QStringLiteral("npm:fixture-cli")},
                {QStringLiteral("displayName"), QStringLiteral("fixture-cli")},
                {QStringLiteral("manager"), QStringLiteral("npm")},
                {QStringLiteral("scope"), QStringLiteral("user")},
                {QStringLiteral("packageId"), QStringLiteral("fixture-cli")},
                {QStringLiteral("installedVersion"), QStringLiteral("1.0.0")},
                {QStringLiteral("candidateVersion"), QStringLiteral("1.0.1")},
                {QStringLiteral("sourceId"), QStringLiteral("npm-global")},
                {QStringLiteral("sourceIdentityId"), QStringLiteral("query:fixture")},
                {QStringLiteral("sourceVerified"), true},
                {QStringLiteral("decision"), QStringLiteral("disabled")},
                {QStringLiteral("decisionLabel"), QStringLiteral("B3 总开关关闭（未执行）")},
                {QStringLiteral("reason"), QStringLiteral("B3 高级自动更新总开关默认关闭；未执行自动更新。")},
                {QStringLiteral("entryId"), QString{}},
                {QStringLiteral("whitelisted"), false},
                {QStringLiteral("entryPaused"), false},
                {QStringLiteral("addable"), true},
                {QStringLiteral("addableReason"), QString{}},
                {QStringLiteral("eligible"), false},
                {QStringLiteral("blocked"), false}},
            QVariantMap{
                {QStringLiteral("instanceId"), QStringLiteral("npm:fixture-system")},
                {QStringLiteral("displayName"), QStringLiteral("fixture-system")},
                {QStringLiteral("manager"), QStringLiteral("npm")},
                {QStringLiteral("scope"), QStringLiteral("system")},
                {QStringLiteral("packageId"), QStringLiteral("fixture-system")},
                {QStringLiteral("installedVersion"), QStringLiteral("2.0.0")},
                {QStringLiteral("candidateVersion"), QStringLiteral("2.0.1")},
                {QStringLiteral("sourceId"), QStringLiteral("npm-global")},
                {QStringLiteral("sourceIdentityId"), QStringLiteral("query:system")},
                {QStringLiteral("sourceVerified"), true},
                {QStringLiteral("decision"), QStringLiteral("disabled")},
                {QStringLiteral("decisionLabel"), QStringLiteral("B3 总开关关闭（未执行）")},
                {QStringLiteral("reason"), QStringLiteral("B3 高级自动更新总开关默认关闭；未执行自动更新。")},
                {QStringLiteral("entryId"), QString{}},
                {QStringLiteral("whitelisted"), false},
                {QStringLiteral("entryPaused"), false},
                {QStringLiteral("addable"), false},
                {QStringLiteral("addableReason"), QStringLiteral("仅用户级安装实例可以加入 B3 白名单。")},
                {QStringLiteral("eligible"), false},
                {QStringLiteral("blocked"), true}}}}};
    int auto_update_whitelist_mutations_ = 0;
    QVariantMap pacman_preflight_{{QStringLiteral("state"), QStringLiteral("not_run")},
                                  {QStringLiteral("runId"), QString{}},
                                  {QStringLiteral("preflightId"), QString{}},
                                  {QStringLiteral("blockedCount"), 0},
                                  {QStringLiteral("unknownCount"), 0},
                                  {QStringLiteral("executionAvailable"), false},
                                  {QStringLiteral("executionRoute"), QStringLiteral("unknown")},
                                  {QStringLiteral("executionProgram"), QString{}},
                                  {QStringLiteral("checks"), QVariantList{}}};
    QVariantMap pacman_update_confirmation_{{QStringLiteral("state"), QStringLiteral("not_confirmed")},
                                            {QStringLiteral("executionAuthorizationGranted"), false},
                                            {QStringLiteral("detail"), QStringLiteral("尚未确认本次事务。")}};
    QVariantMap pacman_update_execution_{{QStringLiteral("state"), QStringLiteral("not_started")},
                                         {QStringLiteral("executorAvailable"), false},
                                         {QStringLiteral("runId"), QString{}},
                                         {QStringLiteral("planFingerprint"), QString{}},
                                         {QStringLiteral("preflightId"), QString{}},
                                         {QStringLiteral("output"), QStringList{}},
                                         {QStringLiteral("detail"), QStringLiteral("尚未确认事务。")},
                                         {QStringLiteral("simulated"), true}};
    QVariantMap pacman_update_verification_{{QStringLiteral("state"), QStringLiteral("not_started")},
                                            {QStringLiteral("packages"), QVariantList{}}};
    int pacman_preflight_call_count_ = 0;
    int pacman_confirmation_call_count_ = 0;
    int fake_execution_call_count_ = 0;
    int manual_check_request_count_ = 0;
    QVariantMap update_check_policy_settings_;
    QVariantList update_check_policy_categories_;
    QVariantList update_check_policy_sources_;
    QVariantList update_check_policy_items_;
    mutable int update_check_policy_items_read_count_ = 0;
    QString update_check_policy_status_ = QStringLiteral("隔离 UI 交互夹具策略已加载。");
    QString check_schedule_status_ = QStringLiteral("离屏 UI 夹具未运行检查调度。");
    bool fake_executor_enabled_ = false;
    bool fake_executor_succeeds_ = true;
    bool pacman_process_fixture_enabled_ = false;
    bool pacman_broker_fixture_enabled_ = false;
    ecosystem::inventory::pacman::SystemUpdateExecutablePolicy pacman_process_policy_;
    std::unique_ptr<QTemporaryDir> pacman_worker_runtime_;
    std::unique_ptr<QTemporaryDir> pacman_broker_runtime_;
    std::unique_ptr<QProcess> pacman_broker_process_;
    std::unique_ptr<ecosystem::inventory::pacman::SystemUpdateWorkerClient>
        pacman_worker_client_;
    QVariantMap fake_execution_command_;
};

static QQuickItem *topmostItemAt(QQuickItem *parent, const QPointF &position)
{
    if (!parent)
        return nullptr;
    auto children = parent->childItems();
    std::stable_sort(children.begin(), children.end(),
                     [](QQuickItem *left, QQuickItem *right) {
                         return left->z() < right->z();
                     });
    for (auto child = children.crbegin(); child != children.crend(); ++child) {
        QQuickItem *item = *child;
        if (!item || !item->isVisible())
            continue;
        const QPointF itemPosition = item->mapFromItem(parent, position);
        if (!item->contains(itemPosition))
            continue;
        if (QQuickItem *hit = topmostItemAt(item, itemPosition))
            return hit;
    }
    if (parent->inherits("QQuickOverlay")) {
        // A modeless tooltip makes Overlay cover the window geometrically,
        // while Qt still delivers clicks outside the tooltip to the controls
        // below. Preserve any actual child hit, and preserve an empty modal
        // overlay even when the Dialog intentionally has no visual dimmer.
        bool visibleModal = false;
        if (QQuickWindow *window = parent->window()) {
            const auto objects = window->findChildren<QObject *>();
            for (QObject *object : objects) {
                const QVariant modal = object->property("modal");
                const QVariant visible = object->property("visible");
                if (modal.metaType().id() == QMetaType::Bool
                    && visible.metaType().id() == QMetaType::Bool
                    && modal.toBool() && visible.toBool()) {
                    visibleModal = true;
                    break;
                }
            }
        }
        if (!visibleModal)
            return nullptr;
    }
    return parent;
}

class PointerInputDriver final : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    Q_INVOKABLE QVariantMap geometryFor(QQuickItem *item) const
    {
        QVariantMap result;
        if (!item || !item->window()) {
            result.insert(QStringLiteral("valid"), false);
            return result;
        }

        QQuickWindow *window = item->window();
        const QPointF itemCenter(item->width() / 2.0, item->height() / 2.0);
        const QPointF windowCenter = item->mapToItem(window->contentItem(), itemCenter);
        QQuickItem *deepest = topmostItemAt(window->contentItem(), windowCenter);

        bool hitIsTargetOrChild = false;
        QStringList hitPath;
        for (QQuickItem *ancestor = deepest; ancestor; ancestor = ancestor->parentItem()) {
            hitPath.push_back(QStringLiteral("%1[name=%2,z=%3,rect=%4,%5 %6x%7]")
                .arg(QString::fromLatin1(ancestor->metaObject()->className()),
                     ancestor->objectName().isEmpty() ? QStringLiteral("<unnamed>")
                                                      : ancestor->objectName())
                .arg(ancestor->z())
                .arg(ancestor->x()).arg(ancestor->y())
                .arg(ancestor->width()).arg(ancestor->height()));
            if (ancestor == item) {
                hitIsTargetOrChild = true;
                break;
            }
        }

        result.insert(QStringLiteral("valid"), true);
        result.insert(QStringLiteral("visible"), item->isVisible());
        result.insert(QStringLiteral("enabled"), item->isEnabled());
        result.insert(QStringLiteral("windowWidth"), window->width());
        result.insert(QStringLiteral("windowHeight"), window->height());
        result.insert(QStringLiteral("windowObjectName"), window->objectName());
        result.insert(QStringLiteral("devicePixelRatio"), window->devicePixelRatio());
        result.insert(QStringLiteral("itemX"), item->mapToItem(window->contentItem(), 0, 0).x());
        result.insert(QStringLiteral("itemY"), item->mapToItem(window->contentItem(), 0, 0).y());
        result.insert(QStringLiteral("itemWidth"), item->width());
        result.insert(QStringLiteral("itemHeight"), item->height());
        result.insert(QStringLiteral("centerWindowX"), windowCenter.x());
        result.insert(QStringLiteral("centerWindowY"), windowCenter.y());
        result.insert(QStringLiteral("deepestHitObjectName"), deepest->objectName());
        result.insert(QStringLiteral("deepestHitType"), QString::fromLatin1(deepest->metaObject()->className()));
        result.insert(QStringLiteral("hitPath"), hitPath.join(QStringLiteral(" <- ")));
        QStringList targetPath;
        for (QQuickItem *ancestor = item; ancestor; ancestor = ancestor->parentItem()) {
            const QPointF origin = ancestor->mapToItem(window->contentItem(), 0, 0);
            targetPath.push_back(QStringLiteral("%1[name=%2,rect=%3,%4 %5x%6]")
                .arg(QString::fromLatin1(ancestor->metaObject()->className()),
                     ancestor->objectName().isEmpty() ? QStringLiteral("<unnamed>")
                                                      : ancestor->objectName())
                .arg(origin.x()).arg(origin.y())
                .arg(ancestor->width()).arg(ancestor->height()));
        }
        result.insert(QStringLiteral("targetPath"), targetPath.join(QStringLiteral(" <- ")));
        result.insert(QStringLiteral("targetOwnsHit"), hitIsTargetOrChild);
        result.insert(QStringLiteral("windowExposed"), window->isExposed());
        result.insert(QStringLiteral("windowActive"), window->isActive());
        return result;
    }

    Q_INVOKABLE QVariantMap clickItemCenter(QQuickItem *item)
    {
        QVariantMap result = geometryFor(item);
        if (!item || !result.value(QStringLiteral("valid")).toBool()
            || !result.value(QStringLiteral("visible")).toBool()
            || !result.value(QStringLiteral("enabled")).toBool()
            || !result.value(QStringLiteral("targetOwnsHit")).toBool()) {
            result.insert(QStringLiteral("eventSent"), false);
            return result;
        }

        // QTest takes QWindow-local logical coordinates. Re-map immediately before
        // dispatch so a Wayland configure/layout change cannot reuse an old point.
        QQuickWindow *window = item->window();
        const QPointF itemCenter(item->width() / 2.0, item->height() / 2.0);
        const QPoint position = item->mapToItem(window->contentItem(), itemCenter).toPoint();
        qInfo().noquote() << QStringLiteral(
            "[UV_POINTER_INPUT] window=%1 windowLocalLogical=(%2,%3) dpr=%4 itemLocalCenter=(%5,%6) itemOriginWindowLogical=(%7,%8) hit=%9/%10")
            .arg(window->objectName()).arg(position.x()).arg(position.y())
            .arg(window->devicePixelRatio())
            .arg(itemCenter.x()).arg(itemCenter.y())
            .arg(item->mapToItem(window->contentItem(), 0, 0).x())
            .arg(item->mapToItem(window->contentItem(), 0, 0).y())
            .arg(result.value(QStringLiteral("deepestHitObjectName")).toString())
            .arg(result.value(QStringLiteral("deepestHitType")).toString());
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, position, 0);
        result.insert(QStringLiteral("eventSent"), true);
        result.insert(QStringLiteral("eventWindowX"), position.x());
        result.insert(QStringLiteral("eventWindowY"), position.y());
        return result;
    }

    Q_INVOKABLE void reportGeometryTransition(const QVariantMap &before,
                                              const QVariantMap &after,
                                              const QString &selectedInstanceId,
                                              int modelRows,
                                              int modelResetGeneration) const
    {
        qInfo().noquote() << QStringLiteral(
            "[UV_POINTER_GEOMETRY] instance=%1 rows=%2 resetGeneration=%3 beforeWindow=%4x%5 dpr=%6 itemOriginWindowLogical=(%7,%8) centerWindowLogical=(%9,%10); afterWindow=%11x%12 dpr=%13 itemOriginWindowLogical=(%14,%15) centerWindowLogical=(%16,%17) hit=%18/%19")
            .arg(selectedInstanceId).arg(modelRows).arg(modelResetGeneration)
            .arg(before.value(QStringLiteral("windowWidth")).toInt())
            .arg(before.value(QStringLiteral("windowHeight")).toInt())
            .arg(before.value(QStringLiteral("devicePixelRatio")).toDouble())
            .arg(before.value(QStringLiteral("itemX")).toDouble())
            .arg(before.value(QStringLiteral("itemY")).toDouble())
            .arg(before.value(QStringLiteral("centerWindowX")).toDouble())
            .arg(before.value(QStringLiteral("centerWindowY")).toDouble())
            .arg(after.value(QStringLiteral("windowWidth")).toInt())
            .arg(after.value(QStringLiteral("windowHeight")).toInt())
            .arg(after.value(QStringLiteral("devicePixelRatio")).toDouble())
            .arg(after.value(QStringLiteral("itemX")).toDouble())
            .arg(after.value(QStringLiteral("itemY")).toDouble())
            .arg(after.value(QStringLiteral("centerWindowX")).toDouble())
            .arg(after.value(QStringLiteral("centerWindowY")).toDouble())
            .arg(after.value(QStringLiteral("deepestHitObjectName")).toString())
            .arg(after.value(QStringLiteral("deepestHitType")).toString());
    }
};

class FixtureNpmAuthorizationStore final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready CONSTANT)
    Q_PROPERTY(QString storageStatus READ storageStatus CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    bool ready() const { return true; }
    QString storageStatus() const { return QStringLiteral("测试授权存储"); }
    int revision() const { return revision_; }

    Q_INVOKABLE QString authorizationStatus(const QString &, const QString &,
                                            const QString &, const QString &,
                                            const QString &) const
    {
        return authorized_ ? QStringLiteral("authorized") : QStringLiteral("not_authorized");
    }
    Q_INVOKABLE bool grantReadOnlyQuery(const QString &, const QString &,
                                        const QString &, const QString &,
                                        const QString &)
    {
        authorized_ = true;
        ++revision_;
        emit changed();
        return true;
    }
    Q_INVOKABLE bool revoke(const QString &)
    {
        authorized_ = false;
        ++revision_;
        emit changed();
        return true;
    }
    Q_INVOKABLE void setAuthorizedForTest(bool value)
    {
        if (authorized_ == value)
            return;
        authorized_ = value;
        ++revision_;
        emit changed();
    }

signals:
    void changed();

private:
    int revision_ = 0;
    bool authorized_ = false;
};

class WindowRenderProbe final : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;

    // Read only this process's window. Map logical positions using the actual
    // grab dimensions rather than QtTest's DPR-sensitive item crop.
    Q_INVOKABLE QVariantMap capture(QQuickWindow *window, double x, double y,
                                   const QString &fileName)
    {
        if (!window || !window->isVisible() || window->width() <= 0 || window->height() <= 0
            || !std::isfinite(x) || !std::isfinite(y)
            || x < 0 || y < 0 || x >= window->width() || y >= window->height())
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("invalid_window_or_point")}};
        const QImage image = window->grabWindow();
        if (image.isNull())
            return {{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("empty_grab")}};
        const int px = std::clamp(int(std::floor(x * image.width() / window->width())), 0, image.width() - 1);
        const int py = std::clamp(int(std::floor(y * image.height() / window->height())), 0, image.height() - 1);
        const QColor color = image.pixelColor(px, py);
        QVariantMap result {
            {QStringLiteral("ok"), true}, {QStringLiteral("saved"), false},
            {QStringLiteral("physicalWidth"), image.width()}, {QStringLiteral("physicalHeight"), image.height()},
            {QStringLiteral("logicalWidth"), window->width()}, {QStringLiteral("logicalHeight"), window->height()},
            {QStringLiteral("pixelX"), px}, {QStringLiteral("pixelY"), py},
            {QStringLiteral("red"), color.redF()}, {QStringLiteral("green"), color.greenF()},
            {QStringLiteral("blue"), color.blueF()}, {QStringLiteral("color"), color.name()}
        };
        const QString directory = qEnvironmentVariable("COSMOS_UI_CAPTURE_DIR");
        if (!directory.isEmpty() && !fileName.isEmpty()) {
            if (QFileInfo(fileName).fileName() != fileName || fileName.contains(QLatin1Char('\\'))
                || fileName == QStringLiteral(".") || fileName == QStringLiteral("..")) {
                result[QStringLiteral("ok")] = false;
                result[QStringLiteral("error")] = QStringLiteral("invalid_capture_name");
                return result;
            }
            QFile file(QDir(directory).filePath(fileName));
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                result[QStringLiteral("ok")] = false;
                result[QStringLiteral("error")] = QStringLiteral("capture_target_unavailable");
                return result;
            }
            file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
            const bool saved = image.save(&file, "PNG");
            file.close();
            result[QStringLiteral("saved")] = saved;
            result[QStringLiteral("ok")] = saved;
            if (!saved)
                result[QStringLiteral("error")] = QStringLiteral("capture_write_failed");
        }
        return result;
    }

    // Sample only this test process's rendered window. Calibrated shape tests
    // place an opaque background behind the real production glyph, so colors
    // between the two endpoints demonstrate actual edge coverage, not merely
    // an antialiasing property or a renderer enum.
    Q_INVOKABLE QVariantMap twoColorCoverage(QQuickWindow *window,
                                             double x, double y,
                                             double width, double height,
                                             const QColor &foreground,
                                             const QColor &background)
    {
        if (!window || !window->isVisible() || !std::isfinite(x) || !std::isfinite(y)
            || !std::isfinite(width) || !std::isfinite(height)
            || x < 0 || y < 0 || width <= 0 || height <= 0
            || x + width > window->width() || y + height > window->height()
            || !foreground.isValid() || !background.isValid())
            return {{QStringLiteral("ok"), false}};
        const QImage image = window->grabWindow();
        if (image.isNull())
            return {{QStringLiteral("ok"), false}};
        const double scaleX = double(image.width()) / window->width();
        const double scaleY = double(image.height()) / window->height();
        const int left = std::clamp(int(std::floor(x * scaleX)), 0, image.width() - 1);
        const int top = std::clamp(int(std::floor(y * scaleY)), 0, image.height() - 1);
        const int right = std::clamp(int(std::ceil((x + width) * scaleX)), left + 1, image.width());
        const int bottom = std::clamp(int(std::ceil((y + height) * scaleY)), top + 1, image.height());
        const auto near = [](const QColor &a, const QColor &b) {
            // Allow the small endpoint readback difference also measured with
            // opaque calibration rectangles; do not count dithering as AA.
            return std::abs(a.red() - b.red()) <= 3
                && std::abs(a.green() - b.green()) <= 3
                && std::abs(a.blue() - b.blue()) <= 3;
        };
        int foregroundPixels = 0;
        int backgroundPixels = 0;
        int intermediatePixels = 0;
        for (int py = top; py < bottom; ++py) {
            for (int px = left; px < right; ++px) {
                const QColor pixel = image.pixelColor(px, py);
                if (near(pixel, background))
                    ++backgroundPixels;
                else if (near(pixel, foreground))
                    ++foregroundPixels;
                else
                    ++intermediatePixels;
            }
        }
        return {{QStringLiteral("ok"), true},
                {QStringLiteral("foregroundPixels"), foregroundPixels},
                {QStringLiteral("backgroundPixels"), backgroundPixels},
                {QStringLiteral("intermediatePixels"), intermediatePixels},
                {QStringLiteral("pixelCount"), (right - left) * (bottom - top)}};
    }

};

class QuickTestSetup : public QObject
{
    Q_OBJECT

public slots:
    void applicationAvailable()
    {
        QCoreApplication::setOrganizationName(QStringLiteral("CosmosTests"));
        QCoreApplication::setOrganizationDomain(QStringLiteral("tests.cosmos.invalid"));
        QCoreApplication::setApplicationName(QStringLiteral("workbench_interaction_tests"));
    }

    void qmlEngineAvailable(QQmlEngine *engine)
    {
        engine->rootContext()->setContextProperty(QStringLiteral("softwareModel"),
                                                   new FixtureInventoryModel);
        engine->rootContext()->setContextProperty(QStringLiteral("npmAuthorizationStore"),
                                                   new FixtureNpmAuthorizationStore);
        engine->rootContext()->setContextProperty(QStringLiteral("pointerInputDriver"),
                                                   new PointerInputDriver(engine));
        engine->rootContext()->setContextProperty(QStringLiteral("windowRenderProbe"),
                                                   new WindowRenderProbe(engine));
        engine->rootContext()->setContextProperty(QStringLiteral("uiCaptureDirectory"),
            qEnvironmentVariable("COSMOS_UI_CAPTURE_DIR"));
        engine->rootContext()->setContextProperty(QStringLiteral("appStressMode"), false);
        engine->rootContext()->setContextProperty(QStringLiteral("appStressScroll"), false);
        engine->rootContext()->setContextProperty(QStringLiteral("appReducedMotion"), true);
        engine->rootContext()->setContextProperty(QStringLiteral("appBackdropBlurEnabled"), false);
        engine->rootContext()->setContextProperty(QStringLiteral("appCompareMode"), false);
        engine->rootContext()->setContextProperty(QStringLiteral("appGridViewMode"), false);
        const QString assetPath = QDir(QStringLiteral(COSMOS_WORKSPACE_ROOT)).filePath(
            QStringLiteral("Linux全生态版本管理中心_定稿视觉素材库_V3.0"));
        engine->rootContext()->setContextProperty(QStringLiteral("assetRoot"),
            QUrl::fromLocalFile(assetPath + QLatin1Char('/')).toString());
        engine->addImageProvider(QStringLiteral("theme-icons"), new SystemThemeIconProvider);
    }
};

#ifdef COSMOS_UV_NATIVE_ACCEPTANCE
static QQuickItem *findVisualItem(QQuickItem *root, const QString &objectName)
{
    if (!root)
        return nullptr;
    if (root->objectName() == objectName)
        return root;
    for (QQuickItem *child : root->childItems()) {
        if (QQuickItem *found = findVisualItem(child, objectName))
            return found;
    }
    return nullptr;
}

static int runUvNativeAcceptance(QQuickWindow *window,
                                 FixtureInventoryModel &model,
                                 PointerInputDriver &pointerDriver,
                                 const QString &targetId)
{
    const QString platformName = QGuiApplication::platformName();
    const bool wayland = platformName == QStringLiteral("wayland");
    const bool platformAllowed = wayland || platformName == QStringLiteral("offscreen");
    const auto allWindows = QGuiApplication::allWindows();
    const int visibleWindows = static_cast<int>(std::count_if(
        allWindows.cbegin(), allWindows.cend(),
        [](QWindow *candidate) { return candidate && candidate->isVisible(); }));
    const QVariantMap selected = window->property("selectedRecord").toMap();
    int targetMatches = 0;
    for (int row = 0; row < model.visibleCount(); ++row) {
        if (model.recordAt(row).value(QStringLiteral("instanceId")).toString() == targetId)
            ++targetMatches;
    }
    const QString readyLine = QStringLiteral(
        "[UV_NATIVE] platform=%1 visible_windows=%2 rows=%3 model_reset_generation=%4 selected_id=%5 target_matches=%6 window=%7 %8x%9 dpr=%10")
        .arg(platformName).arg(visibleWindows).arg(model.visibleCount())
        .arg(model.uvModelResetCount())
        .arg(selected.value(QStringLiteral("instanceId")).toString())
        .arg(targetMatches).arg(window->objectName())
        .arg(window->width()).arg(window->height()).arg(window->devicePixelRatio());
    std::fprintf(stderr, "%s\n", qPrintable(readyLine));
    std::fflush(stderr);

    if (!platformAllowed || visibleWindows != 1 || model.visibleCount() != 6
        || model.uvModelResetCount() != 1 || targetMatches != 1
        || selected.value(QStringLiteral("instanceId")).toString() != targetId
        || selected.value(QStringLiteral("identityManager")).toString() != QStringLiteral("uv")
        || selected.value(QStringLiteral("identityPackageId")).toString() != QStringLiteral("browser-use")) {
        std::fprintf(stderr,
            "UV precondition failed: wayland=%d visible_windows=%d rows=%d resets=%d target_matches=%d selected_id=%s manager=%s package=%s\n",
            wayland, visibleWindows, model.visibleCount(), model.uvModelResetCount(), targetMatches,
            qPrintable(selected.value(QStringLiteral("instanceId")).toString()),
            qPrintable(selected.value(QStringLiteral("identityManager")).toString()),
            qPrintable(selected.value(QStringLiteral("identityPackageId")).toString()));
        std::fflush(stderr);
        return 3;
    }

    QQuickItem *button = findVisualItem(window->contentItem(),
                                        QStringLiteral("uvCheckSingleInstanceButton"));
    if (!button) {
        std::fprintf(stderr, "UV check button was not found; no pointer event was sent.\n");
        std::fflush(stderr);
        return 3;
    }

    QElapsedTimer readinessTimer;
    readinessTimer.start();
    QVariantMap previousGeometry;
    QVariantMap readyGeometry;
    int stableSamples = 0;
    while (readinessTimer.elapsed() < 4000 && stableSamples < 2) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        const QVariantMap current = pointerDriver.geometryFor(button);
        const bool windowReady = QGuiApplication::platformName() == QStringLiteral("wayland")
            ? window->isExposed() : window->isVisible();
        const bool valid = windowReady && button->isVisible() && button->isEnabled()
            && current.value(QStringLiteral("targetOwnsHit")).toBool()
            && window->property("selectedRecord").toMap()
                .value(QStringLiteral("instanceId")).toString() == targetId;
        const bool sameGeometry = !previousGeometry.isEmpty()
            && current.value(QStringLiteral("windowWidth")) == previousGeometry.value(QStringLiteral("windowWidth"))
            && current.value(QStringLiteral("windowHeight")) == previousGeometry.value(QStringLiteral("windowHeight"))
            && current.value(QStringLiteral("devicePixelRatio")) == previousGeometry.value(QStringLiteral("devicePixelRatio"))
            && std::abs(current.value(QStringLiteral("itemX")).toDouble()
                        - previousGeometry.value(QStringLiteral("itemX")).toDouble()) < 0.01
            && std::abs(current.value(QStringLiteral("itemY")).toDouble()
                        - previousGeometry.value(QStringLiteral("itemY")).toDouble()) < 0.01
            && current.value(QStringLiteral("itemWidth")) == previousGeometry.value(QStringLiteral("itemWidth"))
            && current.value(QStringLiteral("itemHeight")) == previousGeometry.value(QStringLiteral("itemHeight"));
        stableSamples = valid && sameGeometry ? stableSamples + 1 : 0;
        previousGeometry = current;
        readyGeometry = current;
        if (stableSamples < 2)
            QTest::qWait(40);
    }

    if (stableSamples < 2 || !readyGeometry.value(QStringLiteral("targetOwnsHit")).toBool()) {
        std::fprintf(stderr,
            "UV readiness/hit-test failed; no pointer event was sent. hit=%d visible=%d enabled=%d window=%dx%d item_origin=(%.2f,%.2f) item_size=%.2fx%.2f center=(%.2f,%.2f) deepest=%s/%s hit_path=%s target_path=%s\n",
            readyGeometry.value(QStringLiteral("targetOwnsHit")).toBool(),
            button->isVisible(), button->isEnabled(), window->width(), window->height(),
            readyGeometry.value(QStringLiteral("itemX")).toDouble(),
            readyGeometry.value(QStringLiteral("itemY")).toDouble(),
            readyGeometry.value(QStringLiteral("itemWidth")).toDouble(),
            readyGeometry.value(QStringLiteral("itemHeight")).toDouble(),
            readyGeometry.value(QStringLiteral("centerWindowX")).toDouble(),
            readyGeometry.value(QStringLiteral("centerWindowY")).toDouble(),
            qPrintable(readyGeometry.value(QStringLiteral("deepestHitObjectName")).toString()),
            qPrintable(readyGeometry.value(QStringLiteral("deepestHitType")).toString()),
            qPrintable(readyGeometry.value(QStringLiteral("hitPath")).toString()),
            qPrintable(readyGeometry.value(QStringLiteral("targetPath")).toString()));
        std::fflush(stderr);
        return 3;
    }
    const QString readyPath = readyGeometry.value(QStringLiteral("hitPath")).toString();
    std::fprintf(stderr,
        "[UV_NATIVE_READY] visible=%d enabled=%d window=%dx%d dpr=%.3f item_origin_window=(%.2f,%.2f) item_local_center=(%.2f,%.2f) window_local_center=(%.2f,%.2f) hit=%d hit_path=%s\n",
        button->isVisible(), button->isEnabled(), window->width(), window->height(),
        window->devicePixelRatio(), readyGeometry.value(QStringLiteral("itemX")).toDouble(),
        readyGeometry.value(QStringLiteral("itemY")).toDouble(),
        readyGeometry.value(QStringLiteral("itemWidth")).toDouble() / 2.0,
        readyGeometry.value(QStringLiteral("itemHeight")).toDouble() / 2.0,
        readyGeometry.value(QStringLiteral("centerWindowX")).toDouble(),
        readyGeometry.value(QStringLiteral("centerWindowY")).toDouble(),
        readyGeometry.value(QStringLiteral("targetOwnsHit")).toBool(), qPrintable(readyPath));
    std::fflush(stderr);

    QSignalSpy clicked(button, SIGNAL(clicked()));
    if (!clicked.isValid()) {
        std::fprintf(stderr, "Could not observe Button.clicked; no pointer event was sent.\n");
        std::fflush(stderr);
        return 3;
    }
    const QVariantMap dispatch = pointerDriver.clickItemCenter(button);
    if (!dispatch.value(QStringLiteral("eventSent")).toBool()) {
        std::fprintf(stderr, "Fresh QWindow hit-test refused input; no click was sent.\n");
        std::fflush(stderr);
        return 3;
    }
    std::fprintf(stderr,
        "[UV_NATIVE_INPUT] event_sent=1 window_local_logical=(%d,%d) item_center_window=(%.2f,%.2f) dpr=%.3f\n",
        dispatch.value(QStringLiteral("eventWindowX")).toInt(),
        dispatch.value(QStringLiteral("eventWindowY")).toInt(),
        dispatch.value(QStringLiteral("centerWindowX")).toDouble(),
        dispatch.value(QStringLiteral("centerWindowY")).toDouble(),
        dispatch.value(QStringLiteral("devicePixelRatio")).toDouble());
    std::fflush(stderr);

    QElapsedTimer resultTimer;
    resultTimer.start();
    QVariantMap targetRecord;
    while (resultTimer.elapsed() < 2000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        targetRecord = model.recordAt(0);
        if (model.uvCheckEntryCountForTest() == 1
            && model.uvFakeRunnerCallCountForTest() == 1
            && targetRecord.value(QStringLiteral("coreUpdateStatus")).toString()
                == QStringLiteral("candidate"))
            break;
        QTest::qWait(20);
    }

    const QString resultText = findVisualItem(window->contentItem(), QStringLiteral("uvUpdateCheckState"))
        ? findVisualItem(window->contentItem(), QStringLiteral("uvUpdateCheckState"))
              ->property("text").toString() : QString{};
    const QString sourceText = findVisualItem(window->contentItem(), QStringLiteral("uvUpdateSource"))
        ? findVisualItem(window->contentItem(), QStringLiteral("uvUpdateSource"))
              ->property("text").toString() : QString{};
    const bool resultOk = clicked.count() == 1
        && model.uvCheckEntryCountForTest() == 1
        && model.uvFakeRunnerCallCountForTest() == 1
        && targetRecord.value(QStringLiteral("instanceId")).toString() == targetId
        && targetRecord.value(QStringLiteral("currentVersion")).toString() == QStringLiteral("0.13.11")
        && targetRecord.value(QStringLiteral("latestVersion")).toString() == QStringLiteral("0.13.14")
        && targetRecord.value(QStringLiteral("coreUpdateStatus")).toString() == QStringLiteral("candidate")
        && targetRecord.value(QStringLiteral("updateSourceUri")).toString() == QStringLiteral("https://pypi.org/simple")
        && resultText.contains(QStringLiteral("0.13.14"))
        && resultText.contains(QStringLiteral("PyPI"))
        && sourceText.contains(QStringLiteral("https://pypi.org/simple"));

    std::fprintf(stderr,
        "[UV_NATIVE_RESULT] click_signal=%d check_entry=%d fake_runner=%d candidate=%s source=%s freshness=%s result_text=%s\n",
        int(clicked.count()), model.uvCheckEntryCountForTest(), model.uvFakeRunnerCallCountForTest(),
        qPrintable(targetRecord.value(QStringLiteral("latestVersion")).toString()),
        qPrintable(targetRecord.value(QStringLiteral("updateSourceUri")).toString()),
        qPrintable(targetRecord.value(QStringLiteral("updateFreshness")).toString()),
        qPrintable(resultText));
    std::fflush(stderr);
    return resultOk ? 0 : 1;
}

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("CosmosTests"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("tests.cosmos.invalid"));
    QCoreApplication::setApplicationName(QStringLiteral("uv_single_window_wayland_acceptance"));
    const QString platformName = QGuiApplication::platformName();
    const bool offscreenDiagnostic = app.arguments().contains(QStringLiteral("--offscreen-diagnostic"));
    if (platformName != QStringLiteral("wayland")
        && !(offscreenDiagnostic && platformName == QStringLiteral("offscreen"))) {
        qCritical() << "Refusing UV acceptance outside Wayland; only the explicit offscreen diagnostic is allowed."
                    << platformName;
        return 2;
    }

    FixtureInventoryModel softwareModel;
    FixtureNpmAuthorizationStore authorizationStore;
    PointerInputDriver pointerDriver;
    softwareModel.setInstanceCountForTest(3);
    const int targetRow = softwareModel.addUvFixtureForTest(false, false);
    softwareModel.refreshUvRowsForTest();
    const QString targetId = QStringLiteral("uv:user:browser-use:0.13.11");
    if (targetRow != 5 || softwareModel.visibleCount() != 6
        || softwareModel.recordAt(0).value(QStringLiteral("instanceId")).toString() != targetId) {
        qCritical() << "Local UV fixture construction failed before creating Main.";
        return 2;
    }

    QQmlApplicationEngine engine;
    QQmlContext *context = engine.rootContext();
    context->setContextProperty(QStringLiteral("softwareModel"), &softwareModel);
    context->setContextProperty(QStringLiteral("npmAuthorizationStore"), &authorizationStore);
    context->setContextProperty(QStringLiteral("pointerInputDriver"), &pointerDriver);
    context->setContextProperty(QStringLiteral("appStressMode"), false);
    context->setContextProperty(QStringLiteral("appStressScroll"), false);
    context->setContextProperty(QStringLiteral("appReducedMotion"), true);
    context->setContextProperty(QStringLiteral("appBackdropBlurEnabled"), false);
    context->setContextProperty(QStringLiteral("appCompareMode"), false);
    context->setContextProperty(QStringLiteral("appGridViewMode"), false);
    const QString workspaceRoot = QStringLiteral(COSMOS_WORKSPACE_ROOT);
    const QString assetPath = QDir(workspaceRoot).filePath(
        QStringLiteral("Linux全生态版本管理中心_定稿视觉素材库_V3.0"));
    context->setContextProperty(QStringLiteral("assetRoot"),
        QUrl::fromLocalFile(assetPath + QLatin1Char('/')).toString());
    engine.addImageProvider(QStringLiteral("theme-icons"), new SystemThemeIconProvider);
    const QString mainQmlPath = QDir(workspaceRoot).filePath(QStringLiteral("src/qtquick/Main.qml"));
    engine.load(QUrl::fromLocalFile(mainQmlPath));
    if (engine.rootObjects().size() != 1) {
        qCritical() << "Expected exactly one Main root before mapping the native test window.";
        return 2;
    }
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window) {
        qCritical() << "Main root is not a QQuickWindow.";
        return 2;
    }
    window->setObjectName(QStringLiteral("uvNativeAcceptanceMain"));
    QSize requestedSize(1672, 941);
    const int sizeOption = app.arguments().indexOf(QStringLiteral("--size"));
    if (sizeOption >= 0 && sizeOption + 1 < app.arguments().size()) {
        const QStringList dimensions = app.arguments().at(sizeOption + 1).split(QLatin1Char('x'));
        bool widthOk = false;
        bool heightOk = false;
        if (dimensions.size() != 2) {
            qCritical() << "--size must be WIDTHxHEIGHT.";
            return 2;
        }
        const int width = dimensions[0].toInt(&widthOk);
        const int height = dimensions[1].toInt(&heightOk);
        if (!widthOk || !heightOk || width < 1 || height < 1) {
            qCritical() << "--size must contain positive integer dimensions.";
            return 2;
        }
        requestedSize = QSize(width, height);
    }
    window->resize(requestedSize);
    window->show();
    if (!offscreenDiagnostic) {
        window->requestActivate();
        if (!QTest::qWaitForWindowExposed(window, 4000)) {
            qCritical() << "The single Main test window was not exposed.";
            return 3;
        }
    }
    return runUvNativeAcceptance(window, softwareModel, pointerDriver, targetId);
}
#else
QUICK_TEST_MAIN_WITH_SETUP(workbench_interaction_tests, QuickTestSetup)
#endif

#include "qtquick_test_main.moc"
