#pragma once

#include <QImage>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <vector>

namespace gui_asset_qa {

struct Dimensions {
    int width = 0;
    int height = 0;
};

struct AssetSpec {
    Dimensions expected{};
    bool requireAlpha = true;
    int maxTransparentBorder = -1;   // -1 disables enforcement
    int minContentPixels = 1;
    int alphaThreshold = 0;           // alpha > threshold counts as content
};

struct SourceLicenseRegistration {
    QString source;
    QString license;
    QString registeredBy;
    bool explicitlyRegistered = false;
};

struct ManifestEntry {
    QString id;
    QString group;
    QString nameZh;
    QString role;
    QString asset;          // path relative to the assets root
    QRect bbox;             // from bbox_px [x1,y1,x2,y2]
    QRect position;         // from position_px {x,y,width,height}
    QString origin;
    QString fidelity;
    QStringList tags;
    QString source;         // for secondary/generated entries
    QString notes;

    int declaredWidth() const {
        if (position.isValid() && position.width() > 0) return position.width();
        return bbox.isValid() ? bbox.width() : 0;
    }
    int declaredHeight() const {
        if (position.isValid() && position.height() > 0) return position.height();
        return bbox.isValid() ? bbox.height() : 0;
    }
};

struct ValidationResult {
    bool ok = true;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    QRect contentBounds;
    int transparentBorderTop = 0;
    int transparentBorderBottom = 0;
    int transparentBorderLeft = 0;
    int transparentBorderRight = 0;

    void addError(const std::string &message);
    void addWarning(const std::string &message);
};

class AssetValidator {
public:
    static ValidationResult validate(const QImage &image, const AssetSpec &spec);
    static ValidationResult validateSourceLicense(const SourceLicenseRegistration &registration);

    // Consume an approved assets_manifest.json. Returns false and sets error on
    // parse/IO failure. Entries from both "entries" and "secondary_generated_assets"
    // are collected; only fields explicitly present in the manifest are used.
    static bool parseManifest(const QString &manifestPath,
                              QVector<ManifestEntry> &entries,
                              QString &error);

    // Build an AssetSpec from a manifest entry using only explicitly declared
    // geometry. Alpha/content-border checks are left at their permissive defaults
    // unless the caller overrides them, because the manifest does not declare them.
    static AssetSpec specFromManifestEntry(const ManifestEntry &entry);

    static bool hasAlphaChannel(const QImage &image);
    static QRect computeContentBounds(const QImage &image, int alphaThreshold = 0);
    static void computeTransparentBorders(const QImage &image, int alphaThreshold,
                                         int &top, int &bottom, int &left, int &right);
};

} // namespace gui_asset_qa
