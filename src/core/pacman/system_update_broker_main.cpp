#include "system_update_broker.hpp"

#include <QCoreApplication>
#include <QDir>

#include <sys/stat.h>
#include <unistd.h>

using namespace ecosystem::inventory::pacman;

int main(int argc, char **argv)
{
    ::umask(0077);
    if (::getuid() != 0 || ::geteuid() != 0)
        return 77;

    QCoreApplication application(argc, argv);
    const QDBusConnection bus = QDBusConnection::systemBus();
    SystemUpdateBrokerService broker(
        bus, QStringLiteral("/var/lib/cosmos-software-version-manager"),
        production_system_update_broker_preflight,
        [](const SystemUpdateBrokerPeer &peer,
           const SystemUpdateBrokerRequest &request) {
            return make_polkit_system_update_authorization_provider(peer, request);
        });
    QString error;
    if (!broker.registerOnBus(&error))
        return 1;
    return application.exec();
}
