#pragma once

#include <QProcessEnvironment>
#include <QSettings>

namespace ecosystem::core {
// The UI stores no URLs or credentials. These opt-ins are independent, local
// to this application and never change system, shell or manager settings.
inline int query_proxy_port(bool manager)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope,
                       QStringLiteral("Cosmos"), QStringLiteral("cosmos-software-version-manager"));
    settings.setFallbacksEnabled(false);
    const auto value = settings.value(manager ? QStringLiteral("Network/managerProxyPort")
                                              : QStringLiteral("Network/releaseProxyPort"), 0).toString();
    bool ok = false;
    const int port = value.toInt(&ok);
    return settings.status() == QSettings::NoError && ok && QString::number(port) == value
            && port >= 0 && port <= 65535 ? port : -1;
}

inline bool apply_query_proxy(QProcessEnvironment &environment)
{
    const int port = query_proxy_port(true);
    if (port <= 0)
        return port == 0;
    const auto endpoint = QStringLiteral("http://127.0.0.1:%1").arg(port);
    // Keep NO_PROXY exclusions. CLI support is implementation-dependent.
    for (const auto &name : {QStringLiteral("http_proxy"), QStringLiteral("HTTP_PROXY"),
                             QStringLiteral("https_proxy"), QStringLiteral("HTTPS_PROXY")})
        environment.insert(name, endpoint);
    return true;
}
} // namespace ecosystem::core
