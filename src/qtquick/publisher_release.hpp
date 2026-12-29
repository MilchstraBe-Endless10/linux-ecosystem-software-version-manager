#pragma once

#include "core_model.hpp"

#include <QRegularExpression>
#include <QString>
#include <QUrl>

inline QString publisherRepository(const ecosystem::core::InstalledInstance &instance)
{
    const auto &identity = instance.identity;
    if (identity.manager == "mise") {
        if (instance.upstream_identity_state == ecosystem::core::UpstreamIdentityState::verified
            && instance.upstream_identity.starts_with("github:"))
            return QString::fromStdString(instance.upstream_identity.substr(7));
    } else if (identity.manager == "npm" || identity.manager == "pnpm" || identity.manager == "bun") {
        if (identity.package_id == "@anthropic-ai/claude-code")
            return QStringLiteral("anthropics/claude-code");
        if (identity.package_id == "@openai/codex")
            return QStringLiteral("openai/codex");
        if (identity.package_id == "@mnemon-dev/mnemon")
            return QStringLiteral("mnemon-dev/mnemon");
        if (identity.package_id == "@veyralux/zamak")
            return QStringLiteral("VeyraLux/Zamak");
    }
    return {};
}

inline QString publisherReleaseVersion(const QString &repository, const QUrl &target)
{
    if (target.scheme() != QLatin1String("https") || target.host() != QLatin1String("github.com")
        || target.port() != -1 || !target.userInfo().isEmpty() || target.hasQuery() || target.hasFragment())
        return {};
    const bool codex = repository == QLatin1String("openai/codex");
    if (!codex && repository != QLatin1String("anthropics/claude-code")
        && repository != QLatin1String("mnemon-dev/mnemon") && repository != QLatin1String("VeyraLux/Zamak"))
        return {};
    const QString tagPrefix = codex ? QStringLiteral("rust-v") : QStringLiteral("v");
    const QString prefix = QLatin1Char('/') + repository + QStringLiteral("/releases/tag/") + tagPrefix;
    const QString path = target.path(QUrl::FullyEncoded);
    if (!path.startsWith(prefix))
        return {};
    const QString version = path.mid(prefix.size());
    static const QRegularExpression stableVersion(QStringLiteral("\\A[0-9]{1,8}\\.[0-9]{1,8}\\.[0-9]{1,8}\\z"));
    return stableVersion.match(version).hasMatch() ? version : QString{};
}
