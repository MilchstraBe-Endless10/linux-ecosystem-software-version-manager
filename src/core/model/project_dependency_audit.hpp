#pragma once

#include <QVector>
#include <QString>

namespace ecosystem::core {

struct ProjectDependencyEvidence {
    QString name;
    QString dependencyKind;
    QString declaredConstraint;
    QString lockedVersion;
    QString lockEvidence;
    QString installedVersion = QStringLiteral("未知（本次未取得本地安装证据）");
    QString installedEvidence;
    QString installedEvidenceState = QStringLiteral("not_checked");
    QString installedEvidenceDetail;
    QString latestVersion = QStringLiteral("未知（未联网检查）");
    QString state;
};

struct ProjectDependencyAuditResult {
    QString projectId;
    QString requestId;
    QString projectRoot;
    QString auditedAtUtc;
    QString state;
    QString manifestState;
    QString lockState;
    QString manifestEvidence;
    QString lockEvidence;
    QString detail;
    QVector<ProjectDependencyEvidence> dependencies;
};

// Reads the manifest and lockfile directly beneath the explicit project root,
// plus direct dependencies' package.json files at their exact node_modules
// paths. It never enumerates node_modules, follows symlinks, starts a process,
// or performs a network request.
ProjectDependencyAuditResult auditNpmProjectReadOnly(
    const QString &projectId, const QString &requestId,
    const QString &projectRoot, const QString &auditedAtUtc);

} // namespace ecosystem::core
