#include "asset_validator.hpp"

#include <QColor>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace gui_asset_qa {

void ValidationResult::addError(const std::string &message) {
    errors.push_back(message);
    ok = false;
}

void ValidationResult::addWarning(const std::string &message) {
    warnings.push_back(message);
}

bool AssetValidator::hasAlphaChannel(const QImage &image) {
    if (image.isNull()) return false;
    return image.hasAlphaChannel();
}

QRect AssetValidator::computeContentBounds(const QImage &image, int alphaThreshold) {
    if (image.isNull()) return QRect();
    int minX = image.width(), minY = image.height();
    int maxX = -1, maxY = -1;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > alphaThreshold) {
                if (x < minX) minX = x;
                if (y < minY) minY = y;
                if (x > maxX) maxX = x;
                if (y > maxY) maxY = y;
            }
        }
    }
    if (maxX < 0) return QRect();
    return QRect(minX, minY, maxX - minX + 1, maxY - minY + 1);
}

void AssetValidator::computeTransparentBorders(const QImage &image, int alphaThreshold,
                                              int &top, int &bottom, int &left, int &right) {
    top = bottom = left = right = 0;
    if (image.isNull()) return;
    // top
    for (int y = 0; y < image.height(); ++y) {
        bool allTransparent = true;
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > alphaThreshold) { allTransparent = false; break; }
        }
        if (allTransparent) ++top; else break;
    }
    // bottom
    for (int y = image.height() - 1; y >= 0; --y) {
        bool allTransparent = true;
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) > alphaThreshold) { allTransparent = false; break; }
        }
        if (allTransparent) ++bottom; else break;
    }
    // left
    for (int x = 0; x < image.width(); ++x) {
        bool allTransparent = true;
        for (int y = 0; y < image.height(); ++y) {
            if (qAlpha(image.pixel(x, y)) > alphaThreshold) { allTransparent = false; break; }
        }
        if (allTransparent) ++left; else break;
    }
    // right
    for (int x = image.width() - 1; x >= 0; --x) {
        bool allTransparent = true;
        for (int y = 0; y < image.height(); ++y) {
            if (qAlpha(image.pixel(x, y)) > alphaThreshold) { allTransparent = false; break; }
        }
        if (allTransparent) ++right; else break;
    }
}

ValidationResult AssetValidator::validate(const QImage &image, const AssetSpec &spec) {
    ValidationResult result;
    if (image.isNull()) {
        result.addError("image is null or could not be loaded");
        return result;
    }

    if (spec.expected.width > 0 && image.width() != spec.expected.width) {
        result.addError("width mismatch: expected " + std::to_string(spec.expected.width) +
                        " got " + std::to_string(image.width()));
    }
    if (spec.expected.height > 0 && image.height() != spec.expected.height) {
        result.addError("height mismatch: expected " + std::to_string(spec.expected.height) +
                        " got " + std::to_string(image.height()));
    }

    if (spec.requireAlpha && !hasAlphaChannel(image)) {
        result.addError("alpha channel required but image has no alpha channel");
    }

    computeTransparentBorders(image, spec.alphaThreshold,
                             result.transparentBorderTop, result.transparentBorderBottom,
                             result.transparentBorderLeft, result.transparentBorderRight);

    result.contentBounds = computeContentBounds(image, spec.alphaThreshold);
    if (result.contentBounds.isNull() || result.contentBounds.width() <= 0 ||
        result.contentBounds.height() <= 0) {
        result.addError("no visible content (content bounds empty)");
    } else {
        const int area = result.contentBounds.width() * result.contentBounds.height();
        if (area < spec.minContentPixels) {
            result.addError("content area below minimum: " + std::to_string(area) +
                            " < " + std::to_string(spec.minContentPixels));
        }
        // content bounds must fit inside image
        if (result.contentBounds.right() >= image.width() ||
            result.contentBounds.bottom() >= image.height()) {
            result.addWarning("content bounds touch or exceed image edge");
        }
    }

    if (spec.maxTransparentBorder >= 0) {
        if (result.transparentBorderTop > spec.maxTransparentBorder ||
            result.transparentBorderBottom > spec.maxTransparentBorder ||
            result.transparentBorderLeft > spec.maxTransparentBorder ||
            result.transparentBorderRight > spec.maxTransparentBorder) {
            result.addError("transparent border exceeds maximum allowed");
        }
    }

    if (result.transparentBorderTop > 0 || result.transparentBorderBottom > 0 ||
        result.transparentBorderLeft > 0 || result.transparentBorderRight > 0) {
        result.addWarning("image has transparent border");
    }

    return result;
}

ValidationResult AssetValidator::validateSourceLicense(const SourceLicenseRegistration &registration) {
    ValidationResult result;
    if (!registration.explicitlyRegistered) {
        result.addError("source/license not explicitly registered");
        return result;
    }
    if (registration.source.trimmed().isEmpty()) {
        result.addError("source is empty");
    }
    if (registration.license.trimmed().isEmpty()) {
        result.addError("license is empty");
    }
    if (registration.registeredBy.trimmed().isEmpty()) {
        result.addError("registeredBy is empty");
    }
    return result;
}

bool AssetValidator::parseManifest(const QString &manifestPath,
                                  QVector<ManifestEntry> &entries,
                                  QString &error) {
    entries.clear();
    QFile f(manifestPath);
    if (!f.open(QIODevice::ReadOnly)) {
        error = "cannot open manifest: " + manifestPath;
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        error = "invalid JSON in manifest: " + pe.errorString();
        return false;
    }
    const QJsonObject root = doc.object();

    auto parseOne = [&](const QJsonObject &o) {
        ManifestEntry e;
        e.id = o.value("id").toString();
        e.group = o.value("group").toString();
        e.nameZh = o.value("name_zh").toString();
        e.role = o.value("role").toString();
        e.asset = o.value("asset").toString();
        e.origin = o.value("origin").toString();
        e.fidelity = o.value("fidelity").toString();
        e.source = o.value("source").toString();
        e.notes = o.value("notes").toString();
        const QJsonArray tags = o.value("tags").toArray();
        for (const QJsonValue &v : tags) e.tags.append(v.toString());

        const QJsonArray bbox = o.value("bbox_px").toArray();
        if (bbox.size() == 4) {
            const int x1 = bbox[0].toInt();
            const int y1 = bbox[1].toInt();
            const int x2 = bbox[2].toInt();
            const int y2 = bbox[3].toInt();
            e.bbox = QRect(x1, y1, x2 - x1, y2 - y1);
        }
        const QJsonObject pos = o.value("position_px").toObject();
        if (!pos.isEmpty()) {
            e.position = QRect(pos.value("x").toInt(),
                               pos.value("y").toInt(),
                               pos.value("width").toInt(),
                               pos.value("height").toInt());
        }
        if (e.id.isEmpty()) e.id = e.asset;
        entries.append(e);
    };

    const QJsonArray primary = root.value("entries").toArray();
    for (const QJsonValue &v : primary) {
        if (v.isObject()) parseOne(v.toObject());
    }
    const QJsonArray secondary = root.value("secondary_generated_assets").toArray();
    for (const QJsonValue &v : secondary) {
        if (v.isObject()) parseOne(v.toObject());
    }

    if (entries.isEmpty()) {
        error = "manifest contains no entries";
        return false;
    }
    return true;
}

AssetSpec AssetValidator::specFromManifestEntry(const ManifestEntry &entry) {
    AssetSpec spec;
    spec.expected.width = entry.declaredWidth();
    spec.expected.height = entry.declaredHeight();
    spec.requireAlpha = false;
    spec.maxTransparentBorder = -1;
    spec.minContentPixels = 1;
    spec.alphaThreshold = 0;
    return spec;
}

} // namespace gui_asset_qa