#include "../src/qtquick/system_theme_icon_provider.hpp"

#include <QGuiApplication>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

class IconThemeRestore final
{
public:
    IconThemeRestore()
        : themeName(QIcon::themeName()), searchPaths(QIcon::themeSearchPaths())
    {
    }

    ~IconThemeRestore()
    {
        QIcon::setThemeSearchPaths(searchPaths);
        QIcon::setThemeName(themeName);
    }

private:
    QString themeName;
    QStringList searchPaths;
};

class SystemThemeIconProviderTests final : public QObject
{
    Q_OBJECT

private slots:
    void boundedRasterCacheSeparatesSizeAndEvictsColdKeys()
    {
        SystemThemeIconProvider provider;
        auto icon = [&](int id, int size = 48) {
            return provider.requestPixmap(QStringLiteral("cosmos-missing-%1").arg(id),
                                          nullptr, QSize(size, size));
        };
        const auto first = icon(0);
        QCOMPARE(first.cacheKey(), icon(0).cacheKey());
        QCOMPARE(icon(0, 96).width(), 96);
        for (int i = 1; i <= 257; ++i)
            QVERIFY(!icon(i).isNull());
        QVERIFY(first.cacheKey() != icon(0).cacheKey());
    }

    void fallbackGlyphsReflectEvidenceKind()
    {
        const IconThemeRestore restore;
        QIcon::setThemeSearchPaths({QStringLiteral("/cosmos-test-theme-does-not-exist")});
        QIcon::setThemeName(QStringLiteral("cosmos-test-theme-does-not-exist"));

        SystemThemeIconProvider provider;
        QSize outputSize;
        const QPixmap package = provider.requestPixmap(
            QStringLiteral("package-x-generic"), &outputSize, QSize(64, 64));
        QCOMPARE(outputSize, QSize(64, 64));
        QVERIFY(!package.isNull());

        const QPixmap terminal = provider.requestPixmap(
            QStringLiteral("utilities-terminal"), &outputSize, QSize(64, 64));
        const QPixmap monitor = provider.requestPixmap(
            QStringLiteral("utilities-system-monitor"), &outputSize, QSize(64, 64));
        const QPixmap application = provider.requestPixmap(
            QStringLiteral("application-x-executable"), &outputSize, QSize(64, 64));

        QVERIFY(!terminal.isNull());
        QVERIFY(!monitor.isNull());
        QVERIFY(!application.isNull());
        QVERIFY(package.toImage() != terminal.toImage());
        QVERIFY(package.toImage() != application.toImage());
        QVERIFY(terminal.toImage() != application.toImage());
        QVERIFY(monitor.toImage() != application.toImage());
        QVERIFY(monitor.toImage() != terminal.toImage());

    }

    void genericPackageGlyphIsIndependentOfDesktopTheme()
    {
        const IconThemeRestore restore;
        QTemporaryDir temporaryDirectory;
        QVERIFY(temporaryDirectory.isValid());

        const QString themeRoot = temporaryDirectory.path() + QStringLiteral("/icons/CosmosTest");
        QVERIFY(QDir().mkpath(themeRoot + QStringLiteral("/64x64/mimetypes")));

        QFile themeIndex(themeRoot + QStringLiteral("/index.theme"));
        QVERIFY(themeIndex.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray themeDefinition =
            "[Icon Theme]\n"
            "Name=CosmosTest\n"
            "Directories=64x64/mimetypes\n\n"
            "[64x64/mimetypes]\n"
            "Size=64\n"
            "Type=Fixed\n"
            "Context=MimeTypes\n";
        QCOMPARE(themeIndex.write(themeDefinition), qint64(themeDefinition.size()));
        themeIndex.close();

        QImage themePackageIcon(64, 64, QImage::Format_ARGB32_Premultiplied);
        themePackageIcon.fill(QColor(QStringLiteral("#ff00c8")));
        const QString themeIconPath = themeRoot
            + QStringLiteral("/64x64/mimetypes/package-x-generic.png");
        QVERIFY(themePackageIcon.save(themeIconPath));

        QIcon::setThemeSearchPaths({temporaryDirectory.path() + QStringLiteral("/icons")});
        QIcon::setThemeName(QStringLiteral("CosmosTest"));
        const QPixmap themedPackage = QIcon::fromTheme(QStringLiteral("package-x-generic"))
                                          .pixmap(QSize(64, 64));
        QVERIFY(!themedPackage.isNull());
        QCOMPARE(themedPackage.toImage().pixelColor(32, 32), QColor(QStringLiteral("#ff00c8")));

        SystemThemeIconProvider provider;
        QSize outputSize;
        const QPixmap package = provider.requestPixmap(
            QStringLiteral("package-x-generic"), &outputSize, QSize(64, 64));
        QCOMPARE(outputSize, QSize(64, 64));
        QVERIFY(!package.isNull());
        QVERIFY(package.toImage() != themedPackage.toImage());
        QVERIFY(package.toImage().pixelColor(32, 32) != QColor(QStringLiteral("#ff00c8")));

    }
};

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    SystemThemeIconProviderTests tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "system_theme_icon_provider_tests.moc"
