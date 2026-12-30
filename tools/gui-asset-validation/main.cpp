#include "asset_validator.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <cstdio>

using namespace gui_asset_qa;

static bool resolveContainedAsset(const QString &manifestPath,
                                 const QString &assetsRoot,
                                 const QString &asset,
                                 QString *resolved,
                                 QString *error) {
    if (asset.isEmpty()) {
        if (error) *error = "asset path is empty";
        return false;
    }
    if (QFileInfo(asset).isAbsolute()) {
        if (error) *error = "asset path must be relative: " + asset;
        return false;
    }

    const QStringList roots = {
        assetsRoot,
        QFileInfo(manifestPath).absolutePath() + "/.."
    };

    for (const QString &root : roots) {
        const QString canonicalRoot = QFileInfo(root).canonicalFilePath();
        if (canonicalRoot.isEmpty()) continue;

        const QString candidate = QDir(root).filePath(asset);
        const QString canonicalCandidate = QFileInfo(candidate).canonicalFilePath();
        if (canonicalCandidate.isEmpty()) continue;

        if (canonicalCandidate == canonicalRoot ||
            canonicalCandidate.startsWith(canonicalRoot + "/")) {
            if (resolved) *resolved = canonicalCandidate;
            return true;
        }
    }

    if (error) *error = "asset file not found or outside allowed roots: " + asset;
    return false;
}

static void usage() {
    std::fprintf(stderr,
        "Usage: gui_asset_qa --image <path> [options]\n"
        "  --width <n> --height <n>\n"
        "  --require-alpha 0|1\n"
        "  --max-transparent-border <n>  (-1 disables)\n"
        "  --min-content-pixels <n>\n"
        "  --alpha-threshold <n>\n"
        "  --source <str> --license <str> --registered-by <str> --registered 0|1\n"
        "Or: gui_asset_qa --manifest <path> [--assets-root <dir>]\n");
}

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();

    QString imagePath;
    AssetSpec spec;
    SourceLicenseRegistration reg;
    reg.explicitlyRegistered = false;

    QString manifestPath;
    QString assetsRoot;

    for (int i = 1; i < args.size(); ++i) {
        const QString a = args[i];
        auto next = [&]() -> QString {
            if (i + 1 < args.size()) return args[++i];
            return QString();
        };
        if (a == "--image") imagePath = next();
        else if (a == "--width") spec.expected.width = next().toInt();
        else if (a == "--height") spec.expected.height = next().toInt();
        else if (a == "--require-alpha") spec.requireAlpha = next().toInt() != 0;
        else if (a == "--max-transparent-border") spec.maxTransparentBorder = next().toInt();
        else if (a == "--min-content-pixels") spec.minContentPixels = next().toInt();
        else if (a == "--alpha-threshold") spec.alphaThreshold = next().toInt();
        else if (a == "--source") reg.source = next();
        else if (a == "--license") reg.license = next();
        else if (a == "--registered-by") reg.registeredBy = next();
        else if (a == "--registered") reg.explicitlyRegistered = next().toInt() != 0;
        else if (a == "--manifest") manifestPath = next();
        else if (a == "--assets-root") assetsRoot = next();
        else if (a == "--help" || a == "-h") { usage(); return 0; }
        else { std::fprintf(stderr, "unknown arg: %s\n", a.toUtf8().constData()); usage(); return 2; }
    }

    if (!manifestPath.isEmpty()) {
        QVector<ManifestEntry> entries;
        QString parseError;
        if (!AssetValidator::parseManifest(manifestPath, entries, parseError)) {
            std::fprintf(stderr, "manifest error: %s\n", parseError.toUtf8().constData());
            return 2;
        }
        if (assetsRoot.isEmpty()) assetsRoot = QFileInfo(manifestPath).absolutePath();
        // Heuristic: assets are usually relative to the directory containing the manifest's
        // parent (e.g. .../10_design_specs/assets_manifest.json -> .../ root). Fall back to
        // manifest dir if no asset resolves.
        int pass = 0, fail = 0;
        for (const ManifestEntry &e : entries) {
            QString resolved;
            QString resolveError;
            const bool resolvedOk = resolveContainedAsset(manifestPath, assetsRoot, e.asset,
                                                          &resolved, &resolveError);
            QImage image = resolvedOk ? QImage(resolved) : QImage();
            AssetSpec es = AssetValidator::specFromManifestEntry(e);
            ValidationResult r = AssetValidator::validate(image, es);
            const bool ok = r.ok && resolvedOk && QFile::exists(resolved);
            if (!resolvedOk) {
                r.addError((resolveError + " (" + resolved + ")").toStdString());
            } else if (!QFile::exists(resolved)) {
                r.addError("asset file not found: " + resolved.toStdString());
            }
            std::printf("asset: %s (%s)\n", e.id.toUtf8().constData(), resolved.toUtf8().constData());
            std::printf("valid: %s\n", r.ok ? "true" : "false");
            for (const auto &err : r.errors) std::printf("error: %s\n", err.c_str());
            for (const auto &w : r.warnings) std::printf("warning: %s\n", w.c_str());
            if (e.fidelity != "screenshot_pixels") {
                std::printf("warning: secondary/conceptual asset (not pixel-identical to approved screenshot)\n");
            }
            if (r.ok) ++pass; else ++fail;
        }
        std::printf("manifest: %s\n", manifestPath.toUtf8().constData());
        std::printf("summary: %d passed, %d failed, %d total\n", pass, fail, (int)entries.size());
        return fail == 0 ? 0 : 1;
    }

    if (imagePath.isEmpty()) { usage(); return 2; }

    QImage image(imagePath);
    int exitCode = 0;
    ValidationResult imageResult = AssetValidator::validate(image, spec);
    std::printf("image: %s\n", imagePath.toUtf8().constData());
    std::printf("valid: %s\n", imageResult.ok ? "true" : "false");
    for (const auto &e : imageResult.errors) std::printf("error: %s\n", e.c_str());
    for (const auto &w : imageResult.warnings) std::printf("warning: %s\n", w.c_str());
    std::printf("contentBounds: %d,%d %dx%d\n",
                imageResult.contentBounds.x(), imageResult.contentBounds.y(),
                imageResult.contentBounds.width(), imageResult.contentBounds.height());
    std::printf("transparentBorders: top=%d bottom=%d left=%d right=%d\n",
                imageResult.transparentBorderTop, imageResult.transparentBorderBottom,
                imageResult.transparentBorderLeft, imageResult.transparentBorderRight);
    if (!imageResult.ok) exitCode = 1;

    bool hasRegInput = !reg.source.isEmpty() || !reg.license.isEmpty() ||
                       !reg.registeredBy.isEmpty() || reg.explicitlyRegistered;
    if (hasRegInput) {
        ValidationResult licResult = AssetValidator::validateSourceLicense(reg);
        std::printf("sourceLicense: %s\n", licResult.ok ? "true" : "false");
        for (const auto &e : licResult.errors) std::printf("error: %s\n", e.c_str());
        if (!licResult.ok) exitCode = 1;
    } else {
        std::printf("sourceLicense: unverified (registration required for release assets)\n");
        exitCode = 1;
    }

    return exitCode;
}