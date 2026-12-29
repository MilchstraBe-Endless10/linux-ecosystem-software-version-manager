#include "asset_validator.hpp"

#include <QtTest/QtTest>
#include <QDir>
#include <QImage>
#include <QProcess>
#include <QTemporaryDir>
#include <unistd.h>

using namespace gui_asset_qa;

class GuiAssetQaTests : public QObject {
    Q_OBJECT
private slots:
    void dimensions_match();
    void dimensions_mismatch();
    void alpha_required_present();
    void alpha_required_missing();
    void content_bounds();
    void transparent_border_enforced();
    void source_license_explicit_required();
    void source_license_valid();
    void cli_missing_provenance_fails();
    void cli_registered_provenance_succeeds();
    void manifest_parse_counts();
    void manifest_cli_validates_dimensions();
    void manifest_cli_missing_asset_fails();
    void manifest_cli_rejects_path_traversal();
    void manifest_cli_rejects_absolute_asset_path();
    void manifest_cli_rejects_symlink_escape();
};

void GuiAssetQaTests::dimensions_match() {
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    AssetSpec spec;
    spec.expected = {4, 3};
    spec.requireAlpha = true;
    spec.maxTransparentBorder = -1;
    auto r = AssetValidator::validate(img, spec);
    QVERIFY(r.ok);
}

void GuiAssetQaTests::dimensions_mismatch() {
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    AssetSpec spec;
    spec.expected = {5, 3};
    auto r = AssetValidator::validate(img, spec);
    QVERIFY(!r.ok);
    QVERIFY(!r.errors.empty());
}

void GuiAssetQaTests::alpha_required_present() {
    QImage img(2, 2, QImage::Format_ARGB32);
    img.fill(Qt::blue);
    AssetSpec spec;
    spec.requireAlpha = true;
    auto r = AssetValidator::validate(img, spec);
    QVERIFY(AssetValidator::hasAlphaChannel(img));
    QVERIFY(r.ok);
}

void GuiAssetQaTests::alpha_required_missing() {
    QImage img(2, 2, QImage::Format_RGB32);
    img.fill(Qt::blue);
    AssetSpec spec;
    spec.requireAlpha = true;
    auto r = AssetValidator::validate(img, spec);
    QVERIFY(!r.ok);
}

void GuiAssetQaTests::content_bounds() {
    QImage img(6, 6, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    // draw a 2x2 red block at (2,2)
    for (int y = 2; y < 4; ++y)
        for (int x = 2; x < 4; ++x)
            img.setPixelColor(x, y, Qt::red);
    AssetSpec spec;
    spec.requireAlpha = true;
    spec.maxTransparentBorder = -1;
    spec.minContentPixels = 1;
    auto r = AssetValidator::validate(img, spec);
    QVERIFY(r.ok);
    QCOMPARE(r.contentBounds, QRect(2, 2, 2, 2));
    QCOMPARE(r.transparentBorderTop, 2);
    QCOMPARE(r.transparentBorderLeft, 2);
}

void GuiAssetQaTests::transparent_border_enforced() {
    QImage img(6, 6, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    for (int y = 2; y < 4; ++y)
        for (int x = 2; x < 4; ++x)
            img.setPixelColor(x, y, Qt::red);
    AssetSpec spec;
    spec.requireAlpha = true;
    spec.maxTransparentBorder = 1; // only 1 px border allowed
    auto r = AssetValidator::validate(img, spec);
    QVERIFY(!r.ok);
}

void GuiAssetQaTests::source_license_explicit_required() {
    SourceLicenseRegistration reg;
    // not explicitly registered
    auto r = AssetValidator::validateSourceLicense(reg);
    QVERIFY(!r.ok);
}

void GuiAssetQaTests::source_license_valid() {
    SourceLicenseRegistration reg;
    reg.source = "V3.0 asset pack";
    reg.license = "internal";
    reg.registeredBy = "qa";
    reg.explicitlyRegistered = true;
    auto r = AssetValidator::validateSourceLicense(reg);
    QVERIFY(r.ok);
}

void GuiAssetQaTests::cli_missing_provenance_fails() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imgPath = dir.path() + "/asset.png";
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(imgPath));

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--image", imgPath});
    QVERIFY(proc.waitForFinished(10000));
    const QString output = QString::fromUtf8(proc.readAllStandardOutput()) +
                           QString::fromUtf8(proc.readAllStandardError());
    QVERIFY2(proc.exitCode() != 0, "CLI must return non-zero when provenance is missing");
    QVERIFY(output.contains("sourceLicense: unverified"));
}

void GuiAssetQaTests::cli_registered_provenance_succeeds() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imgPath = dir.path() + "/asset.png";
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(imgPath));

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--image", imgPath,
                         "--source", "V3.0 asset pack",
                         "--license", "internal",
                         "--registered-by", "qa",
                         "--registered", "1"});
    QVERIFY(proc.waitForFinished(10000));
    const QString output = QString::fromUtf8(proc.readAllStandardOutput()) +
                           QString::fromUtf8(proc.readAllStandardError());
    QCOMPARE(proc.exitCode(), 0);
    QVERIFY(output.contains("sourceLicense: true"));
}

void GuiAssetQaTests::manifest_parse_counts() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imgPath = dir.path() + "/a.png";
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(imgPath));

    const QString manifestPath = dir.path() + "/m.json";
    QFile mf(manifestPath);
    QVERIFY(mf.open(QIODevice::WriteOnly));
    const char *json = R"({"entries":[{"id":"a","asset":"a.png","bbox_px":[0,0,4,3],"position_px":{"x":0,"y":0,"width":4,"height":3}}],"secondary_generated_assets":[]})";
    mf.write(json);
    mf.close();

    QVector<ManifestEntry> entries;
    QString err;
    QVERIFY(AssetValidator::parseManifest(manifestPath, entries, err));
    QCOMPARE(entries.size(), 1);
    QCOMPARE(entries[0].declaredWidth(), 4);
    QCOMPARE(entries[0].declaredHeight(), 3);
}

void GuiAssetQaTests::manifest_cli_validates_dimensions() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imgPath = dir.path() + "/a.png";
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(imgPath));

    const QString manifestPath = dir.path() + "/m.json";
    QFile mf(manifestPath);
    QVERIFY(mf.open(QIODevice::WriteOnly));
    const char *json = R"({"entries":[{"id":"a","asset":"a.png","bbox_px":[0,0,4,3],"position_px":{"x":0,"y":0,"width":4,"height":3}}]})";
    mf.write(json);
    mf.close();

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--manifest", manifestPath, "--assets-root", dir.path()});
    QVERIFY(proc.waitForFinished(10000));
    const QString output = QString::fromUtf8(proc.readAllStandardOutput()) +
                          QString::fromUtf8(proc.readAllStandardError());
    QCOMPARE(proc.exitCode(), 0);
    QVERIFY(output.contains("passed, 0 failed"));
}

void GuiAssetQaTests::manifest_cli_missing_asset_fails() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString manifestPath = dir.path() + "/m.json";
    QFile mf(manifestPath);
    QVERIFY(mf.open(QIODevice::WriteOnly));
    const char *json = R"({"entries":[{"id":"missing","asset":"nope.png","bbox_px":[0,0,4,3],"position_px":{"x":0,"y":0,"width":4,"height":3}}]})";
    mf.write(json);
    mf.close();

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--manifest", manifestPath, "--assets-root", dir.path()});
    QVERIFY(proc.waitForFinished(10000));
    QVERIFY(proc.exitCode() != 0);
}

void GuiAssetQaTests::manifest_cli_rejects_path_traversal() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString assetsRoot = QDir(dir.path()).filePath("root/assets");
    QVERIFY(QDir().mkpath(assetsRoot));
    const QString outsidePath = QDir(dir.path()).filePath("outside-traversal.png");
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(outsidePath));

    const QString manifestPath = QDir(assetsRoot).filePath("m.json");
    QFile mf(manifestPath);
    QVERIFY(mf.open(QIODevice::WriteOnly));
    mf.write(R"({"entries":[{"id":"escape","asset":"../../outside-traversal.png","bbox_px":[0,0,4,3],"position_px":{"x":0,"y":0,"width":4,"height":3}}]})");
    mf.close();

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--manifest", manifestPath, "--assets-root", assetsRoot});
    QVERIFY(proc.waitForFinished(10000));
    QVERIFY(proc.exitCode() != 0);
}

void GuiAssetQaTests::manifest_cli_rejects_absolute_asset_path() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString assetsRoot = QDir(dir.path()).filePath("root/assets");
    QVERIFY(QDir().mkpath(assetsRoot));
    const QString outsidePath = QDir(dir.path()).filePath("outside-absolute.png");
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(outsidePath));

    const QString manifestPath = QDir(assetsRoot).filePath("m.json");
    QFile mf(manifestPath);
    QVERIFY(mf.open(QIODevice::WriteOnly));
    const QString json = QString(R"({"entries":[{"id":"escape","asset":"%1","bbox_px":[0,0,4,3],"position_px":{"x":0,"y":0,"width":4,"height":3}}])").arg(outsidePath);
    mf.write(json.toUtf8());
    mf.close();

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--manifest", manifestPath, "--assets-root", assetsRoot});
    QVERIFY(proc.waitForFinished(10000));
    QVERIFY(proc.exitCode() != 0);
}

void GuiAssetQaTests::manifest_cli_rejects_symlink_escape() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString assetsRoot = QDir(dir.path()).filePath("root/assets");
    QVERIFY(QDir().mkpath(assetsRoot));
    const QString outsidePath = QDir(dir.path()).filePath("outside-symlink.png");
    const QString linkPath = QDir(assetsRoot).filePath("escape.png");
    QImage img(4, 3, QImage::Format_ARGB32);
    img.fill(Qt::red);
    QVERIFY(img.save(outsidePath));
    QFile::remove(linkPath);
    QVERIFY(symlink(outsidePath.toUtf8().constData(), linkPath.toUtf8().constData()) == 0);

    const QString manifestPath = QDir(assetsRoot).filePath("m.json");
    QFile mf(manifestPath);
    QVERIFY(mf.open(QIODevice::WriteOnly));
    mf.write(R"({"entries":[{"id":"escape","asset":"escape.png","bbox_px":[0,0,4,3],"position_px":{"x":0,"y":0,"width":4,"height":3}}]})");
    mf.close();

    const QString appPath = QCoreApplication::applicationDirPath() + "/gui_asset_qa";
    QProcess proc;
    proc.start(appPath, {"--manifest", manifestPath, "--assets-root", assetsRoot});
    QVERIFY(proc.waitForFinished(10000));
    QVERIFY(proc.exitCode() != 0);
}

QTEST_MAIN(GuiAssetQaTests)
#include "tests.moc"
