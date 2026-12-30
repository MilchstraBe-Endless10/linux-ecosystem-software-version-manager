#include "pacman_update_worker.hpp"

#include <QCoreApplication>

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    const QStringList arguments = application.arguments();
    if (arguments.size() != 3 || arguments.at(1) != QStringLiteral("--socket")
        || arguments.at(2).isEmpty()) {
        return 64;
    }
    return ecosystem::inventory::pacman::run_system_update_worker(arguments.at(2));
}
