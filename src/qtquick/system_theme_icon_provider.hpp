#pragma once

#include <QCache>
#include <QMutex>
#include <QColor>
#include <QIcon>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QQuickImageProvider>
#include <QRectF>
#include <QRegularExpression>

#include <algorithm>

class SystemThemeIconProvider final : public QQuickImageProvider {
public:
    SystemThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap, ForceAsynchronousImageLoading) {}

    QPixmap requestPixmap(const QString &id, QSize *size,
                          const QSize &requestedSize) override
    {
        const QSize targetSize(
            std::clamp(requestedSize.width() > 0 ? requestedSize.width() : 48, 16, 256),
            std::clamp(requestedSize.height() > 0 ? requestedSize.height() : 48, 16, 256));
        if (size)
            *size = targetSize;

        // QSize, theme and exact icon ID all affect the raster. Bound both memory
        // and entry count even when many different package IDs have no icon.
        const QString key = QIcon::themeName() + QChar(0) + QIcon::themeSearchPaths().join(QChar(0))
            + QChar(0) + id + QChar(0) + QString::number(targetSize.width())
            + 'x' + QString::number(targetSize.height());
        {
            QMutexLocker lock(&mutex);
            if (auto *hit = cache.object(key))
                return *hit;
        }
        const auto pixmap = render(id, targetSize);
        if (!pixmap.isNull() && id.size() <= 132) {
            const int cost = std::max(16, (pixmap.width() * pixmap.height() * 4 + 1023) / 1024);
            QMutexLocker lock(&mutex);
            cache.insert(key, new QPixmap(pixmap), cost);
        }
        return pixmap;
    }

private:
    QMutex mutex;
    QCache<QString, QPixmap> cache{4096}; // KiB, at most 256 entries
    static QPixmap render(const QString &id, const QSize &targetSize)
    {
        static const QRegularExpression safeName(
            QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$"));
        const bool genericPackageGlyph = id == QStringLiteral("package-x-generic");
        QString themeLookupId = id;
        bool pacmanMarkWhenMissing = false;
        if (id.startsWith(QStringLiteral("pkg:"))) {
            themeLookupId = id.mid(4);
            pacmanMarkWhenMissing = true; // pacman package without a desktop icon:
                                          // try the theme, otherwise draw the source mark.
        }
        if (!genericPackageGlyph && !pacmanMarkWhenMissing && safeName.match(id).hasMatch()) {
            const QIcon themeIcon = QIcon::fromTheme(id);
            const QPixmap pixmap = themeIcon.pixmap(targetSize);
            if (!pixmap.isNull())
                return pixmap;
        }
        if (pacmanMarkWhenMissing && safeName.match(themeLookupId).hasMatch()) {
            const QIcon themeIcon = QIcon::fromTheme(themeLookupId);
            const QPixmap pixmap = themeIcon.pixmap(targetSize);
            if (!pixmap.isNull())
                return pixmap;
        }

        QPixmap fallback(targetSize);
        fallback.fill(Qt::transparent);
        QPainter painter(&fallback);
        painter.setRenderHint(QPainter::Antialiasing);
        QLinearGradient gradient(0, 0, targetSize.width(), targetSize.height());
        gradient.setColorAt(0.0, QColor(QStringLiteral("#6e61f5")));
        gradient.setColorAt(1.0, QColor(QStringLiteral("#48bdd5")));
        painter.setBrush(gradient);
        painter.setPen(Qt::NoPen);
        painter.drawRoundedRect(QRectF(1, 1, targetSize.width() - 2,
                                       targetSize.height() - 2),
                                targetSize.width() * 0.22,
                                targetSize.height() * 0.22);
        const qreal cx = targetSize.width() * 0.5;
        const qreal cy = targetSize.height() * 0.5;
        QPen pen(QColor(QStringLiteral("#ffffff")));
        pen.setWidthF(std::max(1.4, targetSize.width() * 0.055));
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);

        if (id == QStringLiteral("package-x-generic")) {
            const qreal left = targetSize.width() * 0.24;
            const qreal right = targetSize.width() * 0.76;
            const qreal top = targetSize.height() * 0.24;
            const qreal shoulder = targetSize.height() * 0.39;
            const qreal center = targetSize.height() * 0.53;
            const qreal bottom = targetSize.height() * 0.77;

            QPainterPath topFace;
            topFace.moveTo(cx, top);
            topFace.lineTo(right, shoulder);
            topFace.lineTo(cx, center);
            topFace.lineTo(left, shoulder);
            topFace.closeSubpath();
            painter.setBrush(QColor(255, 255, 255, 48));
            painter.drawPath(topFace);

            QPainterPath leftFace;
            leftFace.moveTo(left, shoulder);
            leftFace.lineTo(cx, center);
            leftFace.lineTo(cx, bottom);
            leftFace.lineTo(left, targetSize.height() * 0.63);
            leftFace.closeSubpath();
            painter.setBrush(QColor(255, 255, 255, 30));
            painter.drawPath(leftFace);

            QPainterPath rightFace;
            rightFace.moveTo(right, shoulder);
            rightFace.lineTo(cx, center);
            rightFace.lineTo(cx, bottom);
            rightFace.lineTo(right, targetSize.height() * 0.63);
            rightFace.closeSubpath();
            painter.setBrush(QColor(255, 255, 255, 16));
            painter.drawPath(rightFace);

            painter.setBrush(Qt::NoBrush);
            painter.drawLine(QPointF(cx, center), QPointF(cx, bottom));
        } else if (pacmanMarkWhenMissing) {
            // Arch-style mark for pacman-managed packages that ship no icon of
            // their own. This is a source-identity glyph, not a package icon.
            const qreal s = targetSize.width();
            const qreal px = cx;
            const qreal py = cy + targetSize.height() * 0.04;
            pen.setWidthF(std::max(2.0, s * 0.07));
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawLine(QPointF(px - s * 0.30, py + s * 0.27),
                             QPointF(px, py - s * 0.31));
            painter.drawLine(QPointF(px, py - s * 0.31),
                             QPointF(px + s * 0.30, py + s * 0.27));
            painter.drawLine(QPointF(px - s * 0.17, py + s * 0.27),
                             QPointF(px, py - s * 0.035));
            painter.drawLine(QPointF(px, py - s * 0.035),
                             QPointF(px + s * 0.17, py + s * 0.27));
            painter.drawLine(QPointF(px - s * 0.17, py + s * 0.27),
                             QPointF(px - s * 0.10, py + s * 0.075));
            painter.drawLine(QPointF(px - s * 0.10, py + s * 0.075),
                             QPointF(px + s * 0.10, py + s * 0.075));
            painter.drawLine(QPointF(px + s * 0.10, py + s * 0.075),
                             QPointF(px + s * 0.17, py + s * 0.27));
            painter.setBrush(QColor(QStringLiteral("#ffffff")));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(QPointF(px, py - s * 0.31), s * 0.035, s * 0.035);
        } else if (id == QStringLiteral("utilities-system-monitor")
                   || id == QStringLiteral("utilities-system-monitoring")) {
            const QRectF screen(targetSize.width() * 0.18,
                                targetSize.height() * 0.20,
                                targetSize.width() * 0.64,
                                targetSize.height() * 0.50);
            painter.setBrush(QColor(255, 255, 255, 28));
            painter.drawRoundedRect(screen,
                                    targetSize.width() * 0.06,
                                    targetSize.width() * 0.06);
            painter.setBrush(Qt::NoBrush);
            QPainterPath graph;
            graph.moveTo(targetSize.width() * 0.27, targetSize.height() * 0.54);
            graph.lineTo(targetSize.width() * 0.39, targetSize.height() * 0.54);
            graph.lineTo(targetSize.width() * 0.48, targetSize.height() * 0.39);
            graph.lineTo(targetSize.width() * 0.58, targetSize.height() * 0.58);
            graph.lineTo(targetSize.width() * 0.68, targetSize.height() * 0.45);
            graph.lineTo(targetSize.width() * 0.74, targetSize.height() * 0.45);
            painter.drawPath(graph);
            painter.drawLine(QPointF(cx, targetSize.height() * 0.71),
                             QPointF(cx, targetSize.height() * 0.80));
            painter.drawLine(QPointF(targetSize.width() * 0.36,
                                     targetSize.height() * 0.81),
                             QPointF(targetSize.width() * 0.64,
                                     targetSize.height() * 0.81));
        } else if (id == QStringLiteral("utilities-terminal")
                   || id == QStringLiteral("terminal")) {
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(targetSize.width() * 0.20,
                                           targetSize.height() * 0.23,
                                           targetSize.width() * 0.60,
                                           targetSize.height() * 0.54),
                                    targetSize.width() * 0.07,
                                    targetSize.height() * 0.07);
            painter.drawLine(QPointF(cx - targetSize.width() * 0.16,
                                     cy - targetSize.height() * 0.06),
                             QPointF(cx - targetSize.width() * 0.03, cy));
            painter.drawLine(QPointF(cx - targetSize.width() * 0.03, cy),
                             QPointF(cx - targetSize.width() * 0.16,
                                     cy + targetSize.height() * 0.06));
            painter.drawLine(QPointF(cx + targetSize.width() * 0.02,
                                     cy + targetSize.height() * 0.08),
                             QPointF(cx + targetSize.width() * 0.16,
                                     cy + targetSize.height() * 0.08));
        } else {
            painter.setBrush(QColor(255, 255, 255, 36));
            painter.drawRoundedRect(QRectF(targetSize.width() * 0.23,
                                           targetSize.height() * 0.23,
                                           targetSize.width() * 0.54,
                                           targetSize.height() * 0.54),
                                    targetSize.width() * 0.08,
                                    targetSize.height() * 0.08);
            painter.setBrush(Qt::NoBrush);
            painter.drawLine(QPointF(targetSize.width() * 0.23,
                                     targetSize.height() * 0.39),
                             QPointF(targetSize.width() * 0.77,
                                     targetSize.height() * 0.39));
            const qreal dotY = targetSize.height() * 0.31;
            for (int dot = 0; dot < 3; ++dot) {
                const qreal dotX = targetSize.width() * (0.32 + dot * 0.11);
                painter.drawPoint(QPointF(dotX, dotY));
            }
        }
        return fallback;
    }
};
