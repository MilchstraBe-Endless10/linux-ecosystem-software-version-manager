#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QEventLoop>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <iostream>
#include <memory>

#ifndef WORKBENCH_LAYOUT_PERSISTENCE_PROBE
#error WORKBENCH_LAYOUT_PERSISTENCE_PROBE must point to the QML test probe
#endif

namespace {

int runPhase(const QString &phase)
{
    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("persistenceMode"), phase);

    QQmlComponent component(
        &engine,
        QUrl::fromLocalFile(QString::fromUtf8(WORKBENCH_LAYOUT_PERSISTENCE_PROBE)));
    std::unique_ptr<QObject> root(component.create());
    if (!root) {
        for (const auto &error : component.errors())
            qCritical().noquote() << error.toString();
        return 10;
    }

    QEventLoop settingsReady;
    QTimer::singleShot(50, &settingsReady, &QEventLoop::quit);
    settingsReady.exec();
    if (!QMetaObject::invokeMethod(root.get(), "runPhase", Qt::DirectConnection)) {
        qCritical() << "Could not execute QML persistence phase" << phase;
        return 14;
    }

    QEventLoop settingsFlush;
    QTimer::singleShot(50, &settingsFlush, &QEventLoop::quit);
    settingsFlush.exec();

    const int exitCode = root->property("exitCode").toInt();
    root.reset();
    return exitCode;
}

int runChild(const QString &phase, const QProcessEnvironment &environment)
{
    QProcess child;
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--phase"), phase});
    if (!child.waitForStarted(5000)) {
        qCritical().noquote() << "Could not start layout persistence phase:" << phase
                              << child.errorString();
        return 11;
    }
    if (!child.waitForFinished(10000)) {
        child.kill();
        child.waitForFinished(1000);
        qCritical().noquote() << "Layout persistence phase timed out:" << phase;
        return 12;
    }
    if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) {
        qCritical().noquote() << "Layout persistence phase failed:" << phase
                              << "exit=" << child.exitCode()
                              << child.readAllStandardError()
                              << child.readAllStandardOutput();
        return 13;
    }
    return 0;
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("CosmosTests"));
    QCoreApplication::setOrganizationDomain(QStringLiteral("tests.cosmos.invalid"));
    QCoreApplication::setApplicationName(QStringLiteral("workbench_layout_persistence_tests"));

    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.size() == 3 && arguments.at(1) == QStringLiteral("--phase"))
        return runPhase(arguments.at(2));

    QTemporaryDir isolatedSettings;
    if (!isolatedSettings.isValid()) {
        qCritical() << "Could not create isolated settings directory";
        return 2;
    }

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), isolatedSettings.path());

    const int saveResult = runChild(QStringLiteral("save"), environment);
    if (saveResult != 0)
        return saveResult;

    const int verifyResult = runChild(QStringLiteral("verify"), environment);
    if (verifyResult != 0)
        return verifyResult;

    qInfo() << "WB3 layout survived save and restore in separate processes";
    return 0;
}
