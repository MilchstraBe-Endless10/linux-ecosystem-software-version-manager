#include "system_update_broker.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QThread>
#include <QUuid>

#include <set>

#ifndef PACMAN_PROCESS_FIXTURE_PATH
#error "The test broker must use the isolated process fixture."
#endif

using namespace ecosystem::inventory::pacman;

namespace {

class FixtureAuthorizationProvider final
    : public SystemUpdateTaskAuthorizationProvider {
public:
    FixtureAuthorizationProvider(QString stateDirectory, bool grant, int delayMs)
        : m_stateDirectory(std::move(stateDirectory)), m_grant(grant),
          m_delayMs(delayMs)
    {}

    SystemUpdateTaskAuthorizationGrant request(
        const SystemUpdateTaskBinding &binding) override
    {
        QFile counter(QDir(m_stateDirectory).filePath(QStringLiteral("authorization-calls")));
        if (counter.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream stream(&counter);
            stream << "call\n";
        }
        if (m_delayMs > 0)
            QThread::msleep(static_cast<unsigned long>(m_delayMs));
        if (!m_grant)
            return {SystemUpdateTaskAuthorizationStatus::denied, {}, {}, {},
                    "isolated authorization fixture denied the task"};
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        return {SystemUpdateTaskAuthorizationStatus::granted, id.toStdString(),
                system_update_task_binding_digest(binding),
                std::chrono::steady_clock::now() + std::chrono::seconds(20),
                "isolated authorization fixture granted one task"};
    }

    bool consume(const SystemUpdateTaskBinding &binding,
                 const SystemUpdateTaskAuthorizationGrant &grant) override
    {
        return grant.status == SystemUpdateTaskAuthorizationStatus::granted
            && grant.binding_digest == system_update_task_binding_digest(binding)
            && grant.expires_at > std::chrono::steady_clock::now()
            && m_consumed.insert(grant.grant_id).second;
    }

private:
    QString m_stateDirectory;
    bool m_grant = false;
    int m_delayMs = 0;
    std::set<std::string> m_consumed;
};

QString argumentValue(const QStringList &arguments, const QString &name)
{
    const int index = arguments.indexOf(name);
    return index >= 0 && index + 1 < arguments.size() ? arguments.at(index + 1) : QString{};
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const QStringList arguments = application.arguments();
    const bool strictQtIdentity = arguments.size() == 8
        && arguments.at(7) == QStringLiteral("--qt-fixture");
    if ((arguments.size() != 7 && arguments.size() != 9 && !strictQtIdentity)
        || arguments.at(1) != QStringLiteral("--state-dir")
        || arguments.at(3) != QStringLiteral("--authorization")
        || arguments.at(5) != QStringLiteral("--preflight"))
        return 64;
    const QString stateDirectory = argumentValue(arguments, QStringLiteral("--state-dir"));
    const QString authorization = argumentValue(arguments, QStringLiteral("--authorization"));
    const QString preflight = argumentValue(arguments, QStringLiteral("--preflight"));
    bool delayValid = true;
    const int authorizationDelayMs = arguments.size() == 9
        ? argumentValue(arguments, QStringLiteral("--authorization-delay-ms")).toInt(&delayValid)
        : 0;
    if (stateDirectory.isEmpty()
        || (authorization != QStringLiteral("allow")
            && authorization != QStringLiteral("deny"))
        || (preflight != QStringLiteral("pass")
            && preflight != QStringLiteral("unknown"))
        || !delayValid || authorizationDelayMs < 0 || authorizationDelayMs > 3000
        || (arguments.size() == 9
            && arguments.at(7) != QStringLiteral("--authorization-delay-ms")))
        return 64;

    const auto verify = [preflight, strictQtIdentity](const SystemUpdateBrokerRequest &request) {
        const QString checkedAt = QDateTime::currentDateTimeUtc()
            .toString(Qt::ISODateWithMs);
        const QString evidenceDigest = QString::fromLatin1(QCryptographicHash::hash(
            (request.run_id + QLatin1Char('|') + request.plan_fingerprint + QLatin1Char('|')
             + request.preflight_id + QLatin1Char('|') + request.route + QLatin1Char('|')
             + checkedAt).toUtf8(), QCryptographicHash::Sha256).toHex());
        if (preflight == QStringLiteral("unknown"))
            return SystemUpdateBrokerPreflight{PreflightCheckStatus::unknown,
                QStringLiteral("isolated fixture reports preflight unknown"), 0, 1,
                checkedAt, evidenceDigest};
        if ((request.route != QStringLiteral("pacman_full_system")
             && request.route != QStringLiteral("omarchy_standard"))
            || request.run_id.isEmpty() || request.plan_fingerprint.size() != 64
            || request.preflight_id.isEmpty()
            || (strictQtIdentity
                && (request.run_id != QStringLiteral("pacman-plan-fixture-run")
                    || request.plan_fingerprint != QString(64, QLatin1Char('a'))
                    || request.preflight_id != QStringLiteral("pacman-preflight-ready-id")
                    || request.route != QStringLiteral("omarchy_standard")))) {
            return SystemUpdateBrokerPreflight{PreflightCheckStatus::blocked,
                QStringLiteral("isolated fixture identity mismatch"), 1, 0,
                checkedAt, evidenceDigest};
        }
        return SystemUpdateBrokerPreflight{PreflightCheckStatus::passed,
            QStringLiteral("isolated fixture preflight passed"), 0, 0,
            checkedAt, evidenceDigest};
    };
    const bool grant = authorization == QStringLiteral("allow");
    const auto authorizationFactory = [stateDirectory, grant, authorizationDelayMs](
        const SystemUpdateBrokerPeer &, const SystemUpdateBrokerRequest &) {
        return std::make_shared<FixtureAuthorizationProvider>(
            stateDirectory, grant, authorizationDelayMs);
    };
    SystemUpdateExecutablePolicy policy;
    policy.pacman_programs = {PACMAN_PROCESS_FIXTURE_PATH};
    policy.omarchy_programs = {PACMAN_PROCESS_FIXTURE_PATH};
    policy.require_root_owned = false;

    SystemUpdateBrokerService broker(QDBusConnection::sessionBus(), stateDirectory,
                                     verify, authorizationFactory, policy);
    QString error;
    if (!broker.registerOnBus(&error))
        return 1;
    return application.exec();
}
