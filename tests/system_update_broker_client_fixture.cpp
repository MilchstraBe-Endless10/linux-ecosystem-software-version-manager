#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QStringList>
#include <QVariantMap>

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const QStringList arguments = application.arguments();
    if (arguments.size() != 6 || !QDBusConnection::sessionBus().isConnected())
        return 64;

    QDBusInterface broker(
        QStringLiteral("org.cosmos.SoftwareVersionManager1"),
        QStringLiteral("/org/cosmos/SoftwareVersionManager1"),
        QStringLiteral("org.cosmos.SoftwareVersionManager1"),
        QDBusConnection::sessionBus());
    const QDBusReply<QVariantMap> reply = broker.call(
        QStringLiteral("StartSystemUpdate"), arguments.at(1), arguments.at(2),
        arguments.at(3), arguments.at(4), arguments.at(5));
    return reply.isValid() ? 0 : 1;
}
