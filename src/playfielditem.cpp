#include "playfielditem.h"

#include "backend.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QRadialGradient>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
// Catmull-Rom spline subdivision turns angular control polylines into silky
// smooth physical pinball wireform curves and continuous milled channels.
QVector<QPointF> smoothSpline(const QVector<QPointF> &pts, int subdivisions = 8) {
    if (pts.size() < 3)
        return pts;
    QVector<QPointF> out;
    out.reserve((pts.size() - 1) * subdivisions + 1);
    for (int i = 0; i + 1 < pts.size(); ++i) {
        const QPointF p0 = pts[std::max(0, i - 1)];
        const QPointF p1 = pts[i];
        const QPointF p2 = pts[i + 1];
        const QPointF p3 = pts[std::min(static_cast<int>(pts.size()) - 1, i + 2)];
        for (int s = 0; s < subdivisions; ++s) {
            const double t = static_cast<double>(s) / subdivisions;
            const double t2 = t * t;
            const double t3 = t2 * t;
            const double x = 0.5 * ((2.0 * p1.x()) + (-p0.x() + p2.x()) * t +
                                    (2.0 * p0.x() - 5.0 * p1.x() + 4.0 * p2.x() - p3.x()) * t2 +
                                    (-p0.x() + 3.0 * p1.x() - 3.0 * p2.x() + p3.x()) * t3);
            const double y = 0.5 * ((2.0 * p1.y()) + (-p0.y() + p2.y()) * t +
                                    (2.0 * p0.y() - 5.0 * p1.y() + 4.0 * p2.y() - p3.y()) * t2 +
                                    (-p0.y() + 3.0 * p1.y() - 3.0 * p2.y() + p3.y()) * t3);
            out.append({x, y});
        }
    }
    out.append(pts.last());
    return out;
}

// Sweeps a ribbon polygon of half-width `hw` along a smooth polyline so channels
// render as seamless milled surfaces rather than overlapping round-cap strokes.
QPolygonF buildRibbonPolygon(const QVector<QPointF> &pts, double hw) {
    QVector<QPointF> leftSide, rightSide;
    leftSide.reserve(pts.size());
    rightSide.reserve(pts.size());
    for (int i = 0; i < pts.size(); ++i) {
        const QPointF prev = pts[std::max(0, i - 1)];
        const QPointF next = pts[std::min(static_cast<int>(pts.size()) - 1, i + 1)];
        double tx = next.x() - prev.x();
        double ty = next.y() - prev.y();
        const double len = std::hypot(tx, ty);
        if (len > 1e-5) {
            tx /= len;
            ty /= len;
        }
        const double nx = -ty;
        const double ny = tx;
        leftSide.append({pts[i].x() + nx * hw, pts[i].y() + ny * hw});
        rightSide.append({pts[i].x() - nx * hw, pts[i].y() - ny * hw});
    }
    QPolygonF poly;
    poly.reserve(pts.size() * 2);
    for (const auto &p : leftSide)
        poly << p;
    for (int i = rightSide.size() - 1; i >= 0; --i)
        poly << rightSide[i];
    return poly;
}

// Crops a transparent ARGB32_Premultiplied cache image tightly to its non-empty pixels
// so 60-120 FPS compositing skips empty transparent regions completely!
QImage cropNonTransparent(const QImage &src, QPoint &outOffset) {
    outOffset = QPoint(0, 0);
    if (src.isNull() || src.format() != QImage::Format_ARGB32_Premultiplied)
        return src;
    const int w = src.width();
    const int h = src.height();
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; ++y) {
        const auto *row = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(row[x]) != 0) {
                if (x < minX) minX = x;
                if (x > maxX) maxX = x;
                if (y < minY) minY = y;
                if (y > maxY) maxY = y;
            }
        }
    }
    if (maxX < minX || maxY < minY)
        return QImage();
    const QRect bounds(minX, minY, maxX - minX + 1, maxY - minY + 1);
    outOffset = bounds.topLeft();
    return src.copy(bounds);
}
} // namespace

PlayfieldItem::PlayfieldItem(QQuickItem *parent)
    : QQuickPaintedItem(parent),
      m_bgArt(":/art/playfield_bg.jpg"),
      m_slingshotArt(":/art/slingshot_art.jpg") {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
    setOpaquePainting(true);
}

void PlayfieldItem::updateTextureBudget() {
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const int physW = std::max(1, static_cast<int>(std::round(width() * dpr)));
    const int physH = std::max(1, static_cast<int>(std::round(height() * dpr)));
    // Cap software backing texture height at crisp HD (1200px) so rotated 4K portrait
    // monitors never stall CPU/PCIe uploading 7.8M pixels; Qt Quick's GPU compositor
    // scales smoothly to native panel resolution in <0.05ms!
    constexpr int MaxTexHeight = 1200;
    const double shrink = (physH > MaxTexHeight) ? (static_cast<double>(MaxTexHeight) / physH) : 1.0;
    const QSize target(std::max(1, static_cast<int>(std::round(physW * shrink))),
                       std::max(1, static_cast<int>(std::round(physH * shrink))));
    if (textureSize() != target)
        setTextureSize(target);
}

void PlayfieldItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        updateTextureBudget();
}

void PlayfieldItem::itemChange(ItemChange change, const ItemChangeData &value) {
    QQuickPaintedItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange)
        updateTextureBudget();
}

QObject *PlayfieldItem::backendObject() const {
    return m_backend;
}

void PlayfieldItem::setBackendObject(QObject *obj) {
    auto *next = qobject_cast<Backend *>(obj);
    if (m_backend == next)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = next;
    if (m_backend) {
        // Coalesce 120 Hz physics ticks into at most one pending paint per compositor VSync
        // so the GUI thread never contends with Qt Quick's render thread!
        connect(m_backend, &Backend::frameUpdated, this, [this] {
            if (!m_paintQueued) {
                m_paintQueued = true;
                update();
            }
        });
        connect(m_backend, &Backend::viewChanged, this, [this] {
            m_staticCache = QImage();
            m_deckComposedCache = QImage();
            m_paintQueued = true;
            update();
        });
    }
    m_staticCache = QImage();
    m_deckComposedCache = QImage();
    emit backendChanged();
    update();
}

void PlayfieldItem::setAccent(const QColor &color) {
    if (m_accent == color)
        return;
    m_accent = color;
    emit accentChanged();
    update();
}

void PlayfieldItem::setCornerRadius(int radius) {
    if (m_cornerRadius == radius)
        return;
    m_cornerRadius = radius;
    emit cornerRadiusChanged();
    update();
}

void PlayfieldItem::drawChromePost(QPainter *p, QPointF pos, double radius, const QColor &accent) const {
    p->save();
    // Cast shadow onto playfield.
    p->setBrush(QColor(0, 0, 0, 145));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(pos.x() + 1.5, pos.y() + 2.2), radius + 1.2, radius + 1.2);

    // Molded translucent rubber ring around post.
    p->setBrush(QColor("#1c2331"));
    p->setPen(QPen(accent.darker(115), 1.4));
    p->drawEllipse(pos, radius, radius);

    // Machined chrome acorn nut cap.
    QRadialGradient cap(pos.x() - radius * 0.32, pos.y() - radius * 0.32, radius * 1.15);
    cap.setColorAt(0.0, QColor("#ffffff"));
    cap.setColorAt(0.5, QColor("#a5b6cf"));
    cap.setColorAt(1.0, QColor("#323d4f"));
    p->setBrush(cap);
    p->setPen(Qt::NoPen);
    p->drawEllipse(pos, radius * 0.56, radius * 0.56);
    p->restore();
}

void PlayfieldItem::drawCircleInsert(QPainter *p, QPointF center, double radius, const QColor &color,
                                     double litIntensity, const QString &label) const {
    // Authentic flush-mounted polycarbonate pinball light insert lens:
    // dark wood-cutout seam bezel, backlit LED radial glow, curved glass dome glint.
    p->save();
    if (m_affine3D) {
        const QPointF pr = project3D(center.x(), center.y(), 0.0, true);
        const double s = perspectiveScale3D(center.y(), 0.0, true);
        p->translate(pr);
        p->scale(s, s * 0.9945);
        p->translate(-center);
    }
    const double lit = qBound(0.0, litIntensity, 1.0);

    // Subtle light spill onto surrounding playfield clearcoat when lit.
    if (lit > 0.15) {
        QRadialGradient spill(center, radius * 1.9);
        QColor s0 = color;
        s0.setAlphaF(0.38 * lit);
        spill.setColorAt(0.0, s0);
        spill.setColorAt(1.0, Qt::transparent);
        p->setBrush(spill);
        p->setPen(Qt::NoPen);
        p->drawEllipse(center, radius * 1.9, radius * 1.9);
    }

    // Backlit polycarbonate jewel body.
    QRadialGradient lens(center.x() - radius * 0.12, center.y() - radius * 0.12, radius * 1.05);
    if (lit > 0.30) {
        QColor core = QColor::fromRgbF(
            std::min(1.0, color.redF() + 0.55 * lit),
            std::min(1.0, color.greenF() + 0.55 * lit),
            std::min(1.0, color.blueF() + 0.55 * lit),
            0.95);
        QColor rim = color.darker(140);
        rim.setAlphaF(0.88);
        lens.setColorAt(0.0, core);
        lens.setColorAt(0.65, color);
        lens.setColorAt(1.0, rim);
    } else {
        QColor dim = color.darker(320);
        dim.setAlpha(215);
        lens.setColorAt(0.0, dim.lighter(135));
        lens.setColorAt(1.0, QColor(12, 16, 24, 230));
    }

    p->setBrush(lens);
    // Crisp dark wood-cutout seam bezel.
    p->setPen(QPen(QColor("#05070b"), 2.0));
    p->drawEllipse(center, radius, radius);
    // Fine metallic/bevel inner edge.
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(lit > 0.30 ? QColor(255, 255, 255, 160) : QColor(color.red(), color.green(), color.blue(), 105), 0.9));
    p->drawEllipse(center, radius - 1.0, radius - 1.0);

    // Glossy clearcoat dome highlight across top third of lens.
    p->setBrush(QColor(255, 255, 255, static_cast<int>(28 + 38 * lit)));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(center.x(), center.y() - radius * 0.34), radius * 0.58, radius * 0.28);

    if (!label.isEmpty()) {
        QFont f("monospace");
        f.setPixelSize(std::max(9, static_cast<int>(radius * 1.02)));
        f.setBold(true);
        p->setFont(f);
        p->setPen(lit > 0.30 ? QColor("#06080d") : QColor(235, 244, 255, 235));
        p->drawText(QRectF(center.x() - radius, center.y() - radius, radius * 2.0, radius * 2.0),
                    Qt::AlignCenter, label);
    }
    p->restore();
}

void PlayfieldItem::drawPillInsert(QPainter *p, QRectF rect, const QColor &color, double litIntensity,
                                   const QString &label) const {
    p->save();
    if (m_affine3D) {
        const QPointF c = rect.center();
        const QPointF pr = project3D(c.x(), c.y(), 0.0, true);
        const double s = perspectiveScale3D(c.y(), 0.0, true);
        p->translate(pr);
        p->scale(s, s * 0.9945);
        p->translate(-c);
    }
    const double lit = qBound(0.0, litIntensity, 1.0);
    const double r = rect.height() * 0.5;

    if (lit > 0.15) {
        QRadialGradient spill(rect.center(), rect.width() * 0.72);
        QColor s0 = color;
        s0.setAlphaF(0.28 * lit);
        spill.setColorAt(0.0, s0);
        spill.setColorAt(1.0, Qt::transparent);
        p->setBrush(spill);
        p->setPen(Qt::NoPen);
        p->drawEllipse(rect.center(), rect.width() * 0.72, rect.height() * 1.4);
    }

    QLinearGradient fill(rect.topLeft(), rect.bottomLeft());
    if (lit > 0.1) {
        QColor top = color.lighter(135);
        top.setAlpha(static_cast<int>(160 + 80 * lit));
        QColor bot = color.darker(145);
        bot.setAlpha(static_cast<int>(185 + 55 * lit));
        fill.setColorAt(0.0, top);
        fill.setColorAt(1.0, bot);
    } else {
        fill.setColorAt(0.0, QColor(22, 28, 42, 215));
        fill.setColorAt(1.0, QColor(10, 13, 20, 230));
    }

    p->setBrush(fill);
    p->setPen(QPen(QColor("#05070b"), 2.0));
    p->drawRoundedRect(rect, r, r);

    QColor rim = color;
    rim.setAlpha(static_cast<int>(110 + 125 * lit));
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(rim, 1.0));
    p->drawRoundedRect(rect.adjusted(1.0, 1.0, -1.0, -1.0), r - 1.0, r - 1.0);

    // Subtle glass top highlight strip.
    p->setBrush(QColor(255, 255, 255, static_cast<int>(26 + 34 * lit)));
    p->setPen(Qt::NoPen);
    p->drawRoundedRect(QRectF(rect.left() + 4.0, rect.top() + 1.5, rect.width() - 8.0, rect.height() * 0.36),
                       r * 0.4, r * 0.4);

    QFont f("monospace");
    f.setPixelSize(std::max(8, static_cast<int>(rect.height() * 0.56)));
    f.setBold(true);
    p->setFont(f);
    p->setPen(lit > 0.55 ? QColor("#080a10") : QColor(235, 244, 255, 235));
    p->drawText(rect, Qt::AlignCenter, label);
    p->restore();
}

void PlayfieldItem::drawArrowInsert(QPainter *p, QPointF center, double angleDeg, double size,
                                    const QColor &color, double litIntensity, const QString &label) const {
    // Classic Stern/Williams backlit polycarbonate shot-arrow lens insert with
    // recessed wood cutout seam, jewel glow, glass glint, and optional numeral!
    p->save();
    if (m_affine3D) {
        const QPointF pr = project3D(center.x(), center.y(), 0.0, true);
        const double s = perspectiveScale3D(center.y(), 0.0, true);
        p->translate(pr);
        p->scale(s, s * 0.9945);
    } else {
        p->translate(center);
    }
    p->rotate(angleDeg);
    const double lit = qBound(0.0, litIntensity, 1.0);

    QPolygonF tri;
    tri << QPointF(0.0, -size)
        << QPointF(size * 0.78, size * 0.76)
        << QPointF(0.0, size * 0.44)
        << QPointF(-size * 0.78, size * 0.76);

    if (lit > 0.15) {
        QRadialGradient spill(0, 0, size * 1.9);
        QColor s0 = color;
        s0.setAlphaF(0.45 * lit);
        spill.setColorAt(0.0, s0);
        spill.setColorAt(1.0, Qt::transparent);
        p->setBrush(spill);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(0, 0), size * 1.9, size * 1.9);
    }

    QRadialGradient lens(0, -size * 0.1, size * 1.15);
    if (lit > 0.12) {
        lens.setColorAt(0.0, QColor(255, 255, 255, static_cast<int>(195 + 60 * lit)));
        lens.setColorAt(0.55, color);
        lens.setColorAt(1.0, color.darker(155));
    } else {
        lens.setColorAt(0.0, color.darker(300));
        lens.setColorAt(1.0, QColor(12, 16, 24, 225));
    }
    p->setBrush(lens);
    p->setPen(QPen(QColor("#05070b"), 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPolygon(tri);

    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(255, 255, 255, static_cast<int>(75 + 125 * lit)), 0.9,
                   Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPolygon(tri);

    if (!label.isEmpty()) {
        p->rotate(-angleDeg);
        QFont f("monospace");
        f.setPixelSize(std::max(8, static_cast<int>(size * 0.76)));
        f.setBold(true);
        p->setFont(f);
        p->setPen(lit > 0.35 ? QColor("#07090f") : QColor(235, 245, 255, 225));
        p->drawText(QRectF(-size, -size * 0.72, size * 2.0, size * 1.55), Qt::AlignCenter, label);
    }
    p->restore();
}

void PlayfieldItem::drawRubberSlingshot(QPainter *p, QPointF p0, QPointF p1, QPointF p2,
                                        const QColor &accent, double flash, bool mirrored) const {
    // Museum-grade Stern/Williams slingshot assembly:
    // 1. Thick molded ivory-silicone rubber ring stretched tightly around 3 rubber-sleeved posts
    // 2. Warm #555 GI lamp glow bleeding out from beneath the raised acrylic plastic
    // 3. Opaque screen-printed 3mm Lexan slingshot plastic plate (m_slingshotArt) with rounded
    //    corners, clearcoat gloss reflection, luminous cut-acrylic bevel edge, and 3 chrome acorn nuts!
    p->save();

    // Helper: build a smooth rounded-corner path around 3 vertices (p0, p1, p2).
    auto buildRoundedTri = [](QPointF a, QPointF b, QPointF c, double cornerR) {
        const QPointF pts[3] = {a, b, c};
        QPainterPath path;
        for (int i = 0; i < 3; ++i) {
            const QPointF prev = pts[(i + 2) % 3];
            const QPointF curr = pts[i];
            const QPointF next = pts[(i + 1) % 3];
            const double d0 = std::hypot(curr.x() - prev.x(), curr.y() - prev.y());
            const double d1 = std::hypot(next.x() - curr.x(), next.y() - curr.y());
            const double r = std::min({cornerR, d0 * 0.35, d1 * 0.35});
            const QPointF q0 = curr - (curr - prev) * (r / d0);
            const QPointF q1 = curr + (next - curr) * (r / d1);
            if (i == 0)
                path.moveTo(q0);
            else
                path.lineTo(q0);
            path.quadTo(curr, q1);
        }
        path.closeSubpath();
        return path;
    };

    const QPointF centroid((p0.x() + p1.x() + p2.x()) / 3.0, (p0.y() + p1.y() + p2.y()) / 3.0);
    auto expandPt = [&](QPointF pt, double factor) {
        return QPointF(centroid.x() + (pt.x() - centroid.x()) * factor,
                       centroid.y() + (pt.y() - centroid.y()) * factor);
    };

    // 1. Deep cast shadow beneath the entire raised slingshot assembly.
    const QPainterPath rubberPath = buildRoundedTri(p0, p1, p2, 6.5);
    p->save();
    p->translate(3.0, 4.5);
    p->setBrush(QColor(0, 0, 0, 140));
    p->setPen(QPen(QColor(0, 0, 0, 175), 14.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(rubberPath);
    p->restore();

    // 2. Warm under-plastic GI lamp glow spilling onto the playfield & rubber band.
    {
        QRadialGradient gi(centroid, 74.0);
        QColor g0 = flash > 0.08 ? QColor("#fff7cc") : accent;
        g0.setAlphaF(0.28 + 0.56 * flash);
        gi.setColorAt(0.0, g0);
        gi.setColorAt(0.65, QColor(accent.red(), accent.green(), accent.blue(), static_cast<int>(38 + 95 * flash)));
        gi.setColorAt(1.0, Qt::transparent);
        p->setBrush(gi);
        p->setPen(Qt::NoPen);
        p->drawEllipse(centroid, 74.0, 74.0);
    }

    // 3. Thick molded silicone-rubber slingshot ring (dark underside lip + rich ivory rubber body + gloss highlight).
    p->setBrush(QColor("#111622"));
    p->setPen(QPen(QColor("#151b28"), 12.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(rubberPath);

    const QColor siliconeCol = flash > 0.10 ? QColor("#fff6c2") : QColor("#d9e1ec");
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(siliconeCol, 7.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(rubberPath);

    // Molded rounded specular sheen hugging the outer rubber ridge.
    p->setPen(QPen(QColor(255, 255, 255, static_cast<int>(165 + 90 * flash)), 2.0,
                   Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(rubberPath);

    // 4. Raised screen-printed 3mm Lexan slingshot plastic deck bolted above the rubber posts.
    const QPointF c0 = expandPt(p0, 1.04);
    const QPointF c1 = expandPt(p1, 1.04);
    const QPointF c2 = expandPt(p2, 1.04);
    const QPainterPath plasticPath = buildRoundedTri(c0, c1, c2, 9.5);
    const QRectF bounds = plasticPath.boundingRect();

    // Soft shadow of the raised acrylic plate onto the rubber ring below.
    p->save();
    p->translate(1.5, 2.5);
    p->setBrush(QColor(0, 0, 0, 115));
    p->setPen(Qt::NoPen);
    p->drawPath(plasticPath);
    p->restore();

    // Screen-printed artwork clipped cleanly inside the rounded-triangle acrylic plate!
    p->save();
    p->setClipPath(plasticPath);
    if (!m_slingshotArt.isNull()) {
        if (mirrored) {
            p->translate(bounds.center().x(), 0.0);
            p->scale(-1.0, 1.0);
            p->translate(-bounds.center().x(), 0.0);
        }
        p->drawImage(bounds, m_slingshotArt);
    } else {
        p->fillRect(bounds, QColor("#182032"));
    }

    // Backlit #555 GI lamp warmth shining through the translucent acrylic screen-print!
    QRadialGradient underGlow(centroid, 56.0);
    QColor u0 = flash > 0.08 ? QColor("#ffffff") : accent;
    u0.setAlphaF(0.18 + 0.54 * flash);
    underGlow.setColorAt(0.0, u0);
    underGlow.setColorAt(1.0, Qt::transparent);
    p->fillRect(bounds, underGlow);

    // Glossy diagonal acrylic clearcoat reflection across the plastic top surface.
    QLinearGradient gloss(bounds.topLeft(), bounds.bottomRight());
    gloss.setColorAt(0.0, QColor(255, 255, 255, 58));
    gloss.setColorAt(0.35, QColor(255, 255, 255, 10));
    gloss.setColorAt(0.50, QColor(255, 255, 255, 42));
    gloss.setColorAt(0.62, QColor(255, 255, 255, 0));
    gloss.setColorAt(1.0, QColor(0, 0, 0, 38));
    p->fillRect(bounds, gloss);
    p->restore();

    // Cut 3mm translucent polycarbonate edge rim catching GI light.
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor("#090d14"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(plasticPath);
    QColor rimCol = flash > 0.1 ? QColor("#fff7cc") : QColor(210, 232, 255, 215);
    p->setPen(QPen(rimCol, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(plasticPath);

    // 5. Three realistic chrome acorn nuts seated on clear Lexan washers at the bolts.
    for (const QPointF &bolt : {p0, p1, p2}) {
        // Clear plastic protective washer ring.
        p->setBrush(QColor(215, 235, 255, 70));
        p->setPen(QPen(QColor(255, 255, 255, 135), 0.9));
        p->drawEllipse(bolt, 6.4, 6.4);
        // Machined stainless acorn nut.
        QRadialGradient nut(bolt.x() - 1.4, bolt.y() - 1.4, 5.2);
        nut.setColorAt(0.0, QColor("#ffffff"));
        nut.setColorAt(0.45, QColor("#b7c8de"));
        nut.setColorAt(0.85, QColor("#455268"));
        nut.setColorAt(1.0, QColor("#181e2a"));
        p->setBrush(nut);
        p->setPen(QPen(QColor("#0a0d14"), 1.0));
        p->drawEllipse(bolt, 4.1, 4.1);
    }

    p->restore();
}

void PlayfieldItem::drawCenterPost(QPainter *p, const QColor &accent) const {
    if (!m_backend)
        return;
    const auto &phys = m_backend->physics();
    const QPointF pos = phys.centerPostPos();
    const double r = phys.centerPostRadius();
    const double flash = phys.centerPostFlash();

    p->save();
    if (flash > 0.04) {
        QRadialGradient glow(pos, r * 3.0);
        QColor g0 = accent;
        g0.setAlphaF(0.75 * flash);
        glow.setColorAt(0.0, g0);
        glow.setColorAt(1.0, Qt::transparent);
        p->setBrush(glow);
        p->setPen(Qt::NoPen);
        p->drawEllipse(pos, r * 3.0, r * 3.0);
    }

    // Cast shadow onto drain alley.
    p->setBrush(QColor(0, 0, 0, 165));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(pos.x() + 1.5, pos.y() + 2.5), r + 1.5, r + 1.5);

    // Thick molded urethane rubber donut bumper ring.
    QRadialGradient donut(pos.x() - 1.5, pos.y() - 1.5, r * 1.2);
    donut.setColorAt(0.0, flash > 0.15 ? QColor("#ffffff") : accent.lighter(120));
    donut.setColorAt(0.65, accent);
    donut.setColorAt(1.0, QColor("#121722"));
    p->setBrush(donut);
    p->setPen(QPen(QColor("#05070b"), 1.5));
    p->drawEllipse(pos, r, r);

    // Machined hex nut / screw head in center.
    QRadialGradient nut(pos.x() - 1.0, pos.y() - 1.0, r * 0.6);
    nut.setColorAt(0.0, QColor("#ffffff"));
    nut.setColorAt(0.6, QColor("#9cb0cb"));
    nut.setColorAt(1.0, QColor("#2c3648"));
    p->setBrush(nut);
    p->setPen(QPen(QColor("#0a0d14"), 0.9));
    p->drawEllipse(pos, r * 0.48, r * 0.48);
    p->restore();
}

void PlayfieldItem::drawBackgroundArt(QPainter *p, const QColor &accent, const QColor &cyan,
                                      const QString &era) const {
    // Deep obsidian cabinet wood/carbon base.
    QLinearGradient bg(0, 0, 0, TableMetrics::Height);
    bg.setColorAt(0.0, QColor("#090c13"));
    bg.setColorAt(0.5, QColor("#0e121c"));
    bg.setColorAt(1.0, QColor("#07090e"));
    p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), bg);

    // Painted collector-edition character & Cybertruck playfield deck artwork.
    if (!m_bgArt.isNull()) {
        p->save();
        p->setOpacity(0.68);
        const QRectF artRect(12.0, 26.0, 480.0, 886.0);
        p->drawImage(artRect, m_bgArt);
        p->restore();

        // Subtle clearcoat vignette keeps top lanes & bottom flipper zone clean and crisp.
        QRadialGradient vig(252.0, 490.0, 510.0);
        vig.setColorAt(0.0, QColor(8, 10, 16, 28));
        vig.setColorAt(0.68, QColor(8, 10, 16, 108));
        vig.setColorAt(1.0, QColor(7, 9, 14, 210));
        p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), vig);
    }

    // Dynamic Time Era atmospheric wash (1955 PAST = warm amber; 2085 FUTURE = hyper cyan).
    if (era == "1955") {
        QColor warm("#FF9500");
        warm.setAlpha(24);
        p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), warm);
    } else if (era == "2085") {
        QColor fut = cyan;
        fut.setAlpha(26);
        p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), fut);
    }

    // Subtle glass clearcoat diagonal reflection sheen across the cabinet surface.
    QLinearGradient glass(0, 0, TableMetrics::Width, TableMetrics::Height * 0.65);
    glass.setColorAt(0.0, QColor(255, 255, 255, 10));
    glass.setColorAt(0.35, QColor(255, 255, 255, 0));
    glass.setColorAt(0.48, QColor(255, 255, 255, 9));
    glass.setColorAt(0.55, QColor(255, 255, 255, 0));
    glass.setColorAt(1.0, QColor(0, 0, 0, 18));
    p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), glass);
    Q_UNUSED(accent);
}

void PlayfieldItem::drawBallChannels(QPainter *p, const QColor &accent, const QColor &cyan) const {
    Q_UNUSED(accent);
    // Smooth recessed clearcoat playfield ball tracks — subtle dark wall-edge
    // ambient occlusion + silky transparent glass specular reflection so the
    // channels read as real physical tracks over the painted playfield art!
    p->save();

    auto drawPhysicalTrack = [&](const QVector<QPointF> &rawPts, double halfWidth, const QColor &tint) {
        const auto pts = smoothSpline(rawPts, 8);
        const QPolygonF outerGroove = buildRibbonPolygon(pts, halfWidth + 1.5);
        const QPolygonF innerTrack = buildRibbonPolygon(pts, halfWidth * 0.85);
        const QPolygonF glassGlint = buildRibbonPolygon(pts, halfWidth * 0.30);

        // Soft recessed shadow hugging the channel walls.
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(0, 0, 0, 48));
        p->drawPolygon(outerGroove);

        // Subtle tinted clearcoat track floor (painted art remains clearly visible).
        QColor bodyCol = tint;
        bodyCol.setAlpha(24);
        p->setBrush(bodyCol);
        p->drawPolygon(innerTrack);

        // Curved white clearcoat sheen along the rolling centerline.
        p->setBrush(QColor(255, 255, 255, 22));
        p->drawPolygon(glassGlint);
    };

    // 1. Shooter lane: brushed metal & recessed milled steel launching trough.
    {
        QRectF chute(488.0, 238.0, 35.0, 756.0);
        QLinearGradient sg(chute.left(), 0, chute.right(), 0);
        sg.setColorAt(0.0, QColor(8, 11, 18, 210));
        sg.setColorAt(0.18, QColor(24, 32, 46, 175));
        sg.setColorAt(0.52, QColor(42, 54, 74, 155));
        sg.setColorAt(0.84, QColor(20, 26, 38, 180));
        sg.setColorAt(1.0, QColor(6, 9, 14, 215));
        p->setBrush(sg);
        p->setPen(Qt::NoPen);
        p->drawRect(chute);

        // Brushed steel centerline ball wear-track inside shooter trough.
        p->setBrush(QColor(210, 230, 255, 24));
        p->drawRect(QRectF(501.0, 244.0, 8.0, 742.0));

        // Precision etched Skill-Shot Plunger Pull Calibration Scale along shooter lane!
        for (int i = 0; i <= 10; ++i) {
            const double ty = TableMetrics::PlungerRestY + (TableMetrics::PlungerMaxPull * i) / 10.0;
            const bool major = (i == 0 || i == 5 || i == 7 || i == 10);
            const double tickW = major ? 7.5 : 4.0;
            QColor tc = (i == 7) ? QColor("#38E8FF") : (i == 10 ? QColor("#FF9500") : QColor(200, 222, 250, major ? 150 : 75));
            p->setPen(QPen(tc, major ? 1.4 : 0.9, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(489.5, ty), QPointF(489.5 + tickW, ty));
            p->drawLine(QPointF(521.5 - tickW, ty), QPointF(521.5, ty));
        }
    }

    // 2. Top arch & Left Orbit 88 MPH physical curved channel.
    {
        QVector<QPointF> archPts;
        for (int i = 0; i <= 32; ++i) {
            const double deg = -180.0 * (static_cast<double>(i) / 32.0);
            const double rad = deg * M_PI / 180.0;
            archPts.append({271.0 + std::cos(rad) * 235.0, 240.0 + std::sin(rad) * 203.0});
        }
        archPts.append({36.0, 290.0});
        archPts.append({38.0, 370.0});
        archPts.append({40.0, 446.0});
        drawPhysicalTrack(archPts, 17.5, cyan);
    }

    // 3. Top F-L-X Arcade Rollover curved dome channels (gracefully following the upper arch!).
    {
        const QPointF laneCenters[3] = {{201.0, 130.0}, {255.0, 124.0}, {309.0, 130.0}};
        for (int i = 0; i < 3; ++i) {
            const double cx = laneCenters[i].x();
            const double topY = (i == 1) ? 88.0 : 96.0;
            QPainterPath pocket;
            pocket.addRoundedRect(QRectF(cx - 21.0, topY, 42.0, 68.0), 18.0, 18.0);
            QLinearGradient lg(cx - 21.0, 0.0, cx + 21.0, 0.0);
            lg.setColorAt(0.0, QColor(0, 0, 0, 72));
            lg.setColorAt(0.28, QColor(215, 238, 255, 24));
            lg.setColorAt(0.5, QColor(255, 255, 255, 18));
            lg.setColorAt(0.72, QColor(215, 238, 255, 24));
            lg.setColorAt(1.0, QColor(0, 0, 0, 72));
            p->setBrush(lg);
            p->setPen(Qt::NoPen);
            p->drawPath(pocket);
        }

        // Elegant curved arcade inner-arch chrome guide band sweeping above the F-L-X lanes.
        QPainterPath domeTrim;
        domeTrim.arcMoveTo(QRectF(271.0 - 208.0, 240.0 - 182.0, 416.0, 364.0), 140.0);
        domeTrim.arcTo(QRectF(271.0 - 208.0, 240.0 - 182.0, 416.0, 364.0), 140.0, -100.0);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor(180, 225, 255, 48), 5.0, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(domeTrim);
        p->setPen(QPen(QColor(255, 255, 255, 95), 1.2, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(domeTrim);
    }

    // 4. Upper-Right Flipper feed channel & Lower Left/Right Inlane + Outlane recessed tracks.
    drawPhysicalTrack({{480.0, 344.0}, {475.0, 396.0}, {463.0, 432.0}, {445.0, 452.0}}, 13.5, cyan);
    drawPhysicalTrack({{73.0, 728.0}, {73.0, 796.0}, {136.0, 856.0}}, 14.5, QColor("#a5c8ff"));
    drawPhysicalTrack({{431.0, 704.0}, {431.0, 796.0}, {368.0, 856.0}}, 14.5, QColor("#a5c8ff"));
    drawPhysicalTrack({{36.0, 738.0}, {36.0, 838.0}, {154.0, 926.0}}, 13.0, QColor("#ffae55"));
    drawPhysicalTrack({{468.0, 704.0}, {468.0, 838.0}, {350.0, 926.0}}, 13.0, QColor("#ffae55"));

    p->restore();
}

void PlayfieldItem::drawCabinetAndApron(QPainter *p, const QColor &accent, const QColor &cyan) const {
    // Solid physical pinball cabinet side-blades, upper wood/metal arch surround,
    // milled shooter-lane divider wall, and heavy-gauge brushed-metal lower apron
    // with authentic miniature instruction/rule cards — zero wireframe outline look!
    p->save();

    // 1. Solid outer cabinet body surrounding the playfield cutout.
    QPainterPath fullCabinet;
    fullCabinet.addRect(QRectF(0.0, 0.0, TableMetrics::Width, TableMetrics::Height));

    QPainterPath playfieldCutout;
    playfieldCutout.moveTo(18.0, 1000.0);
    playfieldCutout.lineTo(18.0, 240.0);
    playfieldCutout.arcTo(QRectF(271.0 - 253.0, 240.0 - 220.0, 506.0, 440.0), 180.0, -180.0);
    playfieldCutout.lineTo(524.0, 1000.0);
    playfieldCutout.closeSubpath();

    const QPainterPath cabinetShell = fullCabinet.subtracted(playfieldCutout);

    // Cast shadow from the tall cabinet side-blades & arch inward onto the playfield clearcoat!
    p->save();
    p->setClipPath(playfieldCutout);
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(0, 0, 0, 130), 14.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(playfieldCutout);
    p->setPen(QPen(QColor(0, 0, 0, 70), 24.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(playfieldCutout);
    p->restore();

    // Anodized dark brushed-gunmetal aluminum cabinet shell.
    QLinearGradient shellGrad(0.0, 0.0, TableMetrics::Width, 0.0);
    shellGrad.setColorAt(0.0, QColor("#121722"));
    shellGrad.setColorAt(0.04, QColor("#2a3446"));
    shellGrad.setColorAt(0.50, QColor("#181f2c"));
    shellGrad.setColorAt(0.96, QColor("#2a3446"));
    shellGrad.setColorAt(1.0, QColor("#101520"));
    p->setBrush(shellGrad);
    p->setPen(Qt::NoPen);
    p->drawPath(cabinetShell);

    // Subtle upper arch brushed metallic sheen in the header corners.
    QLinearGradient topSheen(0.0, 0.0, 0.0, 240.0);
    topSheen.setColorAt(0.0, QColor(255, 255, 255, 26));
    topSheen.setColorAt(0.5, QColor(255, 255, 255, 4));
    topSheen.setColorAt(1.0, QColor(0, 0, 0, 35));
    p->save();
    p->setClipPath(cabinetShell);
    p->fillRect(QRectF(0.0, 0.0, TableMetrics::Width, 240.0), topSheen);
    p->restore();

    // Machined brushed-stainless inner side-blade lip along the exact playfield boundary!
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor("#070a10"), 4.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(playfieldCutout);
    p->setPen(QPen(QColor("#8aa0bc"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(playfieldCutout);
    p->setPen(QPen(QColor(240, 248, 255, 210), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(playfieldCutout);

    // Machined hex cabinet rail screws recessed along left & right aluminum siderails.
    for (double sy : {280.0, 440.0, 600.0, 760.0, 920.0}) {
        for (double sx : {9.0, 532.0}) {
            p->setBrush(QColor("#0a0e16"));
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(sx, sy), 3.4, 3.4);
            QRadialGradient bolt(sx - 0.8, sy - 0.8, 3.0);
            bolt.setColorAt(0.0, QColor("#dce7f7"));
            bolt.setColorAt(0.6, QColor("#5d6f89"));
            bolt.setColorAt(1.0, QColor("#1b2230"));
            p->setBrush(bolt);
            p->drawEllipse(QPointF(sx, sy), 2.3, 2.3);
        }
    }

    // 2. Solid milled steel Shooter-Lane Divider Wall (x = 482..490, y = 238..1000).
    {
        QRectF divShadow(480.0, 240.0, 14.0, 760.0);
        p->setBrush(QColor(0, 0, 0, 115));
        p->setPen(Qt::NoPen);
        p->drawRect(divShadow);

        QRectF divBar(482.5, 238.0, 7.0, 762.0);
        QLinearGradient dg(divBar.left(), 0.0, divBar.right(), 0.0);
        dg.setColorAt(0.0, QColor("#2c374b"));
        dg.setColorAt(0.32, QColor("#b8cce3"));
        dg.setColorAt(0.55, QColor("#eef6ff"));
        dg.setColorAt(0.85, QColor("#56667f"));
        dg.setColorAt(1.0, QColor("#181f2c"));
        p->setBrush(dg);
        p->setPen(QPen(QColor("#07090f"), 1.0));
        p->drawRect(divBar);
        drawChromePost(p, {486.0, 238.0}, 5.4, accent);
    }

    // 3. Heavy-Gauge Sculpted Brushed-Metal Lower Apron (with recessed instruction cards!).
    const QPolygonF apronL({{0.0, 842.0}, {18.0, 842.0}, {154.0, 938.0}, {182.0, 1000.0}, {0.0, 1000.0}});
    const QPolygonF apronR({{486.0, 842.0}, {350.0, 938.0}, {322.0, 1000.0}, {486.0, 1000.0}});

    // Cast shadow above the apron lip onto the outlanes & drain alley.
    p->save();
    p->translate(0.0, -3.5);
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(0, 0, 0, 145), 9.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPolyline(QPolygonF({{18.0, 842.0}, {154.0, 938.0}, {182.0, 1000.0}}));
    p->drawPolyline(QPolygonF({{486.0, 842.0}, {350.0, 938.0}, {322.0, 1000.0}}));
    p->restore();

    // Powder-coated brushed dark steel apron body.
    QLinearGradient apronGrad(0.0, 842.0, 0.0, 1000.0);
    apronGrad.setColorAt(0.0, QColor("#252e3f"));
    apronGrad.setColorAt(0.28, QColor("#161c28"));
    apronGrad.setColorAt(0.75, QColor("#0e131c"));
    apronGrad.setColorAt(1.0, QColor("#080b11"));
    p->setBrush(apronGrad);
    p->setPen(Qt::NoPen);
    p->drawPolygon(apronL);
    p->drawPolygon(apronR);

    // Subtle accent LED piping recessed beneath the beveled apron rim.
    QColor pipeCol = accent;
    pipeCol.setAlpha(155);
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(pipeCol, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPolyline(QPolygonF({{18.0, 849.0}, {148.0, 941.0}, {174.0, 998.0}}));
    p->drawPolyline(QPolygonF({{486.0, 849.0}, {356.0, 941.0}, {330.0, 998.0}}));

    // Heavy beveled stainless-steel apron top trim rail.
    for (const QPolygonF &trim : {
             QPolygonF({{18.0, 842.0}, {154.0, 938.0}, {182.0, 1000.0}}),
             QPolygonF({{486.0, 842.0}, {350.0, 938.0}, {322.0, 1000.0}})}) {
        p->setPen(QPen(QColor("#06080d"), 6.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolyline(trim);
        p->setPen(QPen(QColor("#9cb2cc"), 3.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolyline(trim);
        p->setPen(QPen(QColor(255, 255, 255, 230), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolyline(trim);
    }

    // Authentic recessed miniature arcade instruction cards on Left & Right apron wings!
    auto drawApronCard = [&](const QRectF &card, const QString &hdr, const QString &line1, const QString &line2,
                             const QColor &hdrCol) {
        p->save();
        p->setBrush(QColor("#0a0e16"));
        p->setPen(QPen(QColor("#4c5d78"), 1.3));
        p->drawRoundedRect(card, 3.0, 3.0);

        QRectF hdrRect(card.left() + 2.0, card.top() + 2.0, card.width() - 4.0, 11.0);
        p->setBrush(hdrCol.darker(150));
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(hdrRect, 2.0, 2.0);

        QFont hf("monospace");
        hf.setPixelSize(7);
        hf.setBold(true);
        p->setFont(hf);
        p->setPen(QColor("#ffffff"));
        p->drawText(hdrRect, Qt::AlignCenter, hdr);

        QFont bf("monospace");
        bf.setPixelSize(6);
        p->setFont(bf);
        p->setPen(QColor("#c4d4eb"));
        p->drawText(QRectF(card.left() + 3.0, card.top() + 14.0, card.width() - 6.0, 9.0), Qt::AlignCenter, line1);
        p->drawText(QRectF(card.left() + 3.0, card.top() + 23.0, card.width() - 6.0, 9.0), Qt::AlignCenter, line2);

        // Acrylic card window gloss.
        QLinearGradient cg(card.topLeft(), card.bottomRight());
        cg.setColorAt(0.0, QColor(255, 255, 255, 32));
        cg.setColorAt(0.5, QColor(255, 255, 255, 0));
        cg.setColorAt(1.0, QColor(255, 255, 255, 18));
        p->setBrush(cg);
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(card, 3.0, 3.0);
        p->restore();
    };

    drawApronCard(QRectF(24.0, 944.0, 114.0, 36.0), QStringLiteral("TO THE FUTURE"),
                  QStringLiteral("1-2-3 SHOTS: OVERDRIVE"), QStringLiteral("88+ MPH: SPEED BONUS"), accent);
    drawApronCard(QRectF(366.0, 944.0, 114.0, 36.0), QStringLiteral("1.21 GIGAWATTS"),
                  QStringLiteral("PORTAL RAMP: ERA WARP"), QStringLiteral("CLOCK LOCK: MULTIBALL"), cyan);

    p->restore();
}

void PlayfieldItem::drawChannelEntrancesStatic(QPainter *p, const QColor &accent, const QColor &cyan,
                                               const QString &era) const {
    // Authentic pinball ramp & orbit entrance hardware:
    // riveted stainless-steel entry flaps flush to the playfield + flared
    // translucent polycarbonate entry brackets bolted to chrome posts!
    p->save();

    auto drawRivetedFlap = [&](const QPolygonF &flapPoly, const QVector<QPointF> &rivets, const QColor &tint) {
        // Cast shadow under leading flap lip.
        p->save();
        p->translate(1.5, 2.0);
        p->setBrush(QColor(0, 0, 0, 110));
        p->setPen(Qt::NoPen);
        p->drawPolygon(flapPoly);
        p->restore();

        // Brushed stainless-steel sheet metal flap.
        const QRectF r = flapPoly.boundingRect();
        QLinearGradient fg(r.topLeft(), r.bottomRight());
        fg.setColorAt(0.0, QColor("#d5e2f2"));
        fg.setColorAt(0.35, QColor("#7e92ad"));
        fg.setColorAt(0.62, QColor("#eaf3ff"));
        fg.setColorAt(1.0, QColor("#45546b"));
        p->setBrush(fg);
        p->setPen(QPen(QColor("#111722"), 1.3));
        p->drawPolygon(flapPoly);

        // Subtle colored acrylic reflection across flap.
        QColor wash = tint;
        wash.setAlpha(45);
        p->setBrush(wash);
        p->setPen(Qt::NoPen);
        p->drawPolygon(flapPoly);

        // Three precision flush steel rivets anchoring the ramp flap!
        for (const QPointF &rv : rivets) {
            p->setBrush(QColor("#1a2230"));
            p->setPen(Qt::NoPen);
            p->drawEllipse(rv, 2.5, 2.5);
            p->setBrush(QColor("#eef5ff"));
            p->drawEllipse(QPointF(rv.x() - 0.5, rv.y() - 0.5), 1.3, 1.3);
        }
    };

    // 1. Cybertruck Steel Ramp Entrance (mouth (108,344) .. (100,422)):
    //    Riveted steel ramp flap + flared amber/steel acrylic entrance hood.
    drawRivetedFlap(
        QPolygonF({{96.0, 349.0}, {116.0, 354.0}, {111.0, 414.0}, {93.0, 416.0}}),
        {{106.0, 362.0}, {104.0, 384.0}, {102.0, 405.0}},
        accent);

    // Flared translucent polycarbonate entrance arch & bolted chrome guide posts.
    {
        QPainterPath arch;
        arch.moveTo(112.0, 348.0);
        arch.quadTo(96.0, 386.0, 104.0, 424.0);
        p->setBrush(Qt::NoBrush);
        QColor glow = accent;
        glow.setAlpha(155);
        p->setPen(QPen(glow, 6.0, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(arch);
        p->setPen(QPen(QColor("#eef6ff"), 2.0, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(arch);
        drawChromePost(p, {112.0, 348.0}, 5.8, accent);
        drawChromePost(p, {104.0, 424.0}, 5.8, accent);
    }

    // 2. Time Portal Ramp Entrance (mouth (392,358) .. (448,344), leaving clean Right Orbit lane beside Bumper #2!):
    const QColor portalCol = era == "1955" ? QColor("#FF9500") : cyan;
    drawRivetedFlap(
        QPolygonF({{394.0, 354.0}, {445.0, 341.0}, {449.0, 358.0}, {400.0, 370.0}}),
        {{407.0, 360.0}, {421.0, 356.0}, {436.0, 351.0}},
        portalCol);

    // Flared steel + cyan acrylic side cheek brackets flanking the Time Portal mouth!
    {
        QPainterPath portalArch;
        portalArch.moveTo(392.0, 358.0);
        portalArch.quadTo(418.0, 336.0, 448.0, 344.0);
        QColor glow = portalCol;
        glow.setAlpha(170);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(glow, 6.0, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(portalArch);
        p->setPen(QPen(QColor("#eef6ff"), 2.0, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(portalArch);
        drawChromePost(p, {392.0, 358.0}, 5.4, portalCol);
        drawChromePost(p, {448.0, 344.0}, 5.4, portalCol);
    }

    // 3. Open Left Orbit 88 MPH Channel Entry plate along the left highway (x = 18..68).
    drawRivetedFlap(
        QPolygonF({{21.0, 412.0}, {65.0, 415.0}, {64.0, 426.0}, {21.0, 423.0}}),
        {{30.0, 418.0}, {43.0, 419.0}, {56.0, 420.0}},
        cyan);
    drawChromePost(p, {68.0, 338.0}, 5.2, cyan);
    drawChromePost(p, {68.0, 414.0}, 5.2, cyan);

    p->restore();
}

void PlayfieldItem::drawTimeSectorStatic(QPainter *p, const QColor &accent, const QColor &cyan,
                                         const QString &era) const {
    p->save();
    const QColor sectorCol = era == "1955" ? QColor("#FF9500")
                           : era == "2085" ? cyan
                                           : accent;

    // Smooth translucent glowing glass light-bar across the widened center Flux Gate.
    QLinearGradient gateGrad(174.0, 448.0, 364.0, 448.0);
    QColor gMid = sectorCol;
    gMid.setAlpha(120);
    gateGrad.setColorAt(0.0, Qt::transparent);
    gateGrad.setColorAt(0.25, gMid);
    gateGrad.setColorAt(0.5, QColor(255, 255, 255, 165));
    gateGrad.setColorAt(0.75, gMid);
    gateGrad.setColorAt(1.0, Qt::transparent);
    p->setPen(QPen(QBrush(gateGrad), 2.5, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(QPointF(174.0, 448.0), QPointF(364.0, 448.0));

    // Recessed polycarbonate pill lens for the Time Sector era indicator (no bare floating text!).
    drawPillInsert(p, QRectF(204.0, 408.0, 140.0, 18.0), sectorCol, 0.35,
                   QString("TIME SECTOR • %1").arg(era));
    p->restore();
}

void PlayfieldItem::drawHabitrail(QPainter *p, const QVector<QPointF> &rawPts, const QColor &railTint,
                                  const QColor &glowColor, double glow) const {
    if (rawPts.size() < 2)
        return;

    // 3D Elevated Molded Crystal-Glass Pinball Ramp hovering cleanly OVER the
    // normal playfield desk:
    //  - Height-varying separated cast shadow on the playfield deck below
    //  - Machined stainless-steel riser stanchion posts bolted to the playfield
    //  - Clear Lexan/glass U-channel floor with caustic light-refraction band
    //  - Raised vertical translucent glass sidewalls (base edge + lifted top rim)
    //  - Illuminated overhead acrylic optical gate arches along the ramp!
    const auto pts = smoothSpline(rawPts, 10);
    const int n = pts.size();
    const double halfTrack = 11.0;

    QVector<QPointF> shadowPts, leftBase, rightBase, leftTop, rightTop, sheenPts, normals;
    shadowPts.reserve(n);
    leftBase.reserve(n);
    rightBase.reserve(n);
    leftTop.reserve(n);
    rightTop.reserve(n);
    sheenPts.reserve(n);
    normals.reserve(n);

    QPainterPath shadowPath, leftBasePath, rightBasePath, leftTopPath, rightTopPath, sheenPath;
    for (int i = 0; i < n; ++i) {
        const double u = static_cast<double>(i) / std::max(1, n - 1);
        // Smooth arch elevation profile: 0 at playfield entry/exit, 1.0 at high bridge.
        const double elev = std::sin(u * M_PI);

        const QPointF prev = pts[std::max(0, i - 1)];
        const QPointF next = pts[std::min(n - 1, i + 1)];
        double tx = next.x() - prev.x();
        double ty = next.y() - prev.y();
        const double len = std::hypot(tx, ty);
        if (len > 1e-5) {
            tx /= len;
            ty /= len;
        }
        const double nx = -ty;
        const double ny = tx;
        normals.append({nx, ny});

        // Perspective shadow detaches down-right as the glass ramp rises over the desk!
        const QPointF sh(pts[i].x() + 3.0 + 13.0 * elev, pts[i].y() + 4.0 + 19.0 * elev);
        shadowPts.append(sh);

        const double wallLiftY = -4.2 * elev;
        const QPointF lb(pts[i].x() + nx * halfTrack, pts[i].y() + ny * halfTrack);
        const QPointF rb(pts[i].x() - nx * halfTrack, pts[i].y() - ny * halfTrack);
        const QPointF lt(lb.x(), lb.y() + wallLiftY);
        const QPointF rt(rb.x(), rb.y() + wallLiftY);
        const QPointF sp(pts[i].x() + nx * (halfTrack * 0.34), pts[i].y() + ny * (halfTrack * 0.34) + wallLiftY * 0.35);

        leftBase.append(lb);
        rightBase.append(rb);
        leftTop.append(lt);
        rightTop.append(rt);
        sheenPts.append(sp);

        if (i == 0) {
            shadowPath.moveTo(sh);
            leftBasePath.moveTo(lb);
            rightBasePath.moveTo(rb);
            leftTopPath.moveTo(lt);
            rightTopPath.moveTo(rt);
            sheenPath.moveTo(sp);
        } else {
            shadowPath.lineTo(sh);
            leftBasePath.lineTo(lb);
            rightBasePath.lineTo(rb);
            leftTopPath.lineTo(lt);
            rightTopPath.lineTo(rt);
            sheenPath.lineTo(sp);
        }
    }

    p->save();

    // 1. Detached soft translucent cast shadow on the playfield deck below!
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(0, 0, 0, 62), 24.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(shadowPath);
    p->setPen(QPen(QColor(0, 0, 0, 38), 32.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(shadowPath);

    // 2. Machined stainless-steel riser stanchion posts bolted to the playfield deck,
    //    physically holding the clear glass ramp high above the table!
    for (double frac : {0.26, 0.50, 0.74}) {
        const int idx = qBound(1, static_cast<int>(std::round(frac * (n - 1))), n - 2);
        const QPointF deckFoot = shadowPts[idx];
        const QPointF rampUnder = pts[idx];
        // Deck mounting flange & screw.
        p->setBrush(QColor("#1a2230"));
        p->setPen(QPen(QColor("#8aa0bc"), 1.0));
        p->drawEllipse(deckFoot, 4.6, 4.6);
        // Brushed chrome vertical riser column connecting deck to glass ramp underside.
        p->setPen(QPen(QColor("#0a0e16"), 5.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(deckFoot, rampUnder);
        p->setPen(QPen(QColor("#a8bdd6"), 2.6, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(deckFoot, rampUnder);
        p->setPen(QPen(QColor("#ffffff"), 0.9, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(deckFoot, rampUnder);
        // Stainless underside support cradle clamping the glass trough.
        const QPointF nm = normals[idx];
        const QPointF cA(rampUnder.x() + nm.x() * (halfTrack + 1.0), rampUnder.y() + nm.y() * (halfTrack + 1.0));
        const QPointF cB(rampUnder.x() - nm.x() * (halfTrack + 1.0), rampUnder.y() - nm.y() * (halfTrack + 1.0));
        p->setPen(QPen(QColor("#7e94b0"), 3.2, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(cA, cB);
    }

    // 3. Crystal-clear glass floor interior (artwork remains richly visible right through the glass!).
    const QPolygonF glassRibbon = buildRibbonPolygon(pts, halfTrack);
    QColor glassBody = glow > 0.12 ? glowColor : QColor(200, 236, 255);
    glassBody.setAlphaF(0.13 + 0.20 * glow);
    p->setPen(Qt::NoPen);
    p->setBrush(glassBody);
    p->drawPolygon(glassRibbon);

    // Curved specular glass-refraction band gliding down the transparent chute floor.
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(255, 255, 255, static_cast<int>(38 + 52 * glow)), 5.2,
                   Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(sheenPath);

    // 4. Raised 3D vertical translucent glass sidewalls (polygon strip between base edge & lifted top rim!).
    auto drawGlassSidewall = [&](const QVector<QPointF> &base, const QVector<QPointF> &top,
                                 const QPainterPath &baseP, const QPainterPath &topP) {
        QPolygonF pane;
        pane.reserve(n * 2);
        for (int i = 0; i < n; ++i)
            pane << base[i];
        for (int i = n - 1; i >= 0; --i)
            pane << top[i];
        QColor paneCol = glow > 0.12 ? glowColor : QColor(195, 234, 255);
        paneCol.setAlphaF(0.18 + 0.22 * glow);
        p->setPen(Qt::NoPen);
        p->setBrush(paneCol);
        p->drawPolygon(pane);

        // Lower refracted glass base seam.
        QColor baseCol = glow > 0.12 ? glowColor : railTint;
        baseCol.setAlphaF(0.38 + 0.35 * glow);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(baseCol, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(baseP);

        // Elevated polished top acrylic rim catching bright specular glare!
        QColor rimBloom = glow > 0.12 ? glowColor : railTint;
        rimBloom.setAlphaF(0.32 + 0.45 * glow);
        p->setPen(QPen(rimBloom, 4.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(topP);
        QColor rimCore = glow > 0.12 ? glowColor.lighter(130) : QColor("#dcf0ff");
        rimCore.setAlphaF(0.72 + 0.25 * glow);
        p->setPen(QPen(rimCore, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(topP);
        p->setPen(QPen(QColor(255, 255, 255, 240), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(topP);
    };

    drawGlassSidewall(leftBase, leftTop, leftBasePath, leftTopPath);
    drawGlassSidewall(rightBase, rightTop, rightBasePath, rightTopPath);

    // 5. Overhead illuminated optical speed-gate arches bridging across the elevated glass chute!
    for (double frac : {0.34, 0.64}) {
        const int idx = qBound(2, static_cast<int>(std::round(frac * (n - 1))), n - 3);
        const QPointF pL = leftTop[idx];
        const QPointF pR = rightTop[idx];
        const QPointF mid = (pL + pR) * 0.5 + QPointF(0.0, -7.5);
        QPainterPath gateArch;
        gateArch.moveTo(pL);
        gateArch.quadTo(mid, pR);

        QColor gateGlow = glow > 0.12 ? glowColor : railTint;
        gateGlow.setAlphaF(0.45 + 0.50 * glow);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(gateGlow, 5.2, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(gateArch);
        p->setPen(QPen(QColor("#eaf5ff"), 1.8, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(gateArch);

        // Twin glowing optical sensor diodes on each side of the glass arch!
        p->setBrush(glow > 0.12 ? QColor("#ffffff") : glowColor);
        p->setPen(QPen(QColor("#0a0e16"), 0.8));
        p->drawEllipse(pL, 2.4, 2.4);
        p->drawEllipse(pR, 2.4, 2.4);
    }

    p->restore();
}

void PlayfieldItem::drawStaticRailsAndPosts(QPainter *p, const QColor &accent) const {
    if (!m_backend)
        return;
    const auto &phys = m_backend->physics();
    p->save();

    // Helper: detect outer cabinet walls, shooter divider, and apron walls
    // (now rendered as solid machined cabinet architecture in drawCabinetAndApron!).
    auto isCabinetWall = [](const WallSegment &w) {
        // Outer top elliptical arch (271, 240), rx=253, ry=220, y <= 242.
        const auto onArch = [](QPointF pt) {
            if (pt.y() > 243.0)
                return false;
            const double nx = (pt.x() - 271.0) / 253.0;
            const double ny = (pt.y() - 240.0) / 220.0;
            return std::abs(nx * nx + ny * ny - 1.0) < 0.05;
        };
        if (onArch(w.a) && onArch(w.b))
            return true;
        // Left outer wall, right plunger outer wall, shooter divider wall.
        if (std::abs(w.a.x() - 18.0) < 1.0 && std::abs(w.b.x() - 18.0) < 1.0)
            return true;
        if (std::abs(w.a.x() - 524.0) < 1.0 && std::abs(w.b.x() - 524.0) < 1.0)
            return true;
        if (std::abs(w.a.x() - 486.0) < 1.0 && std::abs(w.b.x() - 486.0) < 1.0)
            return true;
        // Lower apron diagonal walls (y >= 840 and endpoints on apron).
        if ((w.a == QPointF(18, 842) && w.b == QPointF(154, 938)) ||
            (w.a == QPointF(154, 938) && w.b == QPointF(182, 996)) ||
            (w.a == QPointF(486, 842) && w.b == QPointF(350, 938)) ||
            (w.a == QPointF(350, 938) && w.b == QPointF(322, 996)))
            return true;
        // Top F-L-X curved arcade rollover divider fins (rendered as sculpted molded acrylic fins below!).
        if ((w.a == QPointF(164, 104) && w.b == QPointF(174, 122)) ||
            (w.a == QPointF(174, 122) && w.b == QPointF(174, 162)) ||
            (w.a == QPointF(228, 90)  && w.b == QPointF(228, 158)) ||
            (w.a == QPointF(282, 90)  && w.b == QPointF(282, 158)) ||
            (w.a == QPointF(346, 104) && w.b == QPointF(336, 122)) ||
            (w.a == QPointF(336, 122) && w.b == QPointF(336, 162)))
            return true;
        // Side rubber outlane deflectors (rendered as molded silicone rubber bumpers below!).
        if ((w.a == QPointF(18, 636) && w.b == QPointF(25, 662)) ||
            (w.a == QPointF(486, 632) && w.b == QPointF(479, 658)))
            return true;
        return false;
    };

    // Merge contiguous interior channel walls & guides and render them as
    // solid beveled machined stainless-steel channel housings (not thin wires!).
    QVector<QVector<QPointF>> polylines;
    QPointF lastEnd(-9999.0, -9999.0);
    for (const auto &wall : phys.walls()) {
        if (wall.oneWay) {
            // Spring-loaded chrome wire one-way flapper gate at top of shooter lane.
            p->setPen(QPen(QColor(0, 0, 0, 120), 6.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(wall.a + QPointF(1.5, 2.0), wall.b + QPointF(1.5, 2.0));
            p->setPen(QPen(QColor("#8aa0bc"), 4.2, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(wall.a, wall.b);
            p->setPen(QPen(QColor("#ffffff"), 1.5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(wall.a, wall.b);
            drawChromePost(p, wall.a, 4.8, accent);
            drawChromePost(p, wall.b, 4.2, accent);
            lastEnd = {-9999.0, -9999.0};
            continue;
        }
        // Skip slingshot segments (rendered dynamically) and outer cabinet walls.
        const bool isLeftSling = (wall.a == QPointF(92, 694) && wall.b == QPointF(92, 786)) ||
                                 (wall.a == QPointF(92, 786) && wall.b == QPointF(140, 822));
        const bool isRightSling = (wall.a == QPointF(412, 694) && wall.b == QPointF(412, 786)) ||
                                  (wall.a == QPointF(412, 786) && wall.b == QPointF(364, 822));
        if (wall.isSlingshot || isLeftSling || isRightSling || isCabinetWall(wall)) {
            lastEnd = {-9999.0, -9999.0};
            continue;
        }

        const bool connected = std::hypot(wall.a.x() - lastEnd.x(), wall.a.y() - lastEnd.y()) < 1.5;
        if (connected && !polylines.isEmpty()) {
            polylines.last().append(wall.b);
        } else {
            polylines.append({wall.a, wall.b});
        }
        lastEnd = wall.b;
    }

    p->setBrush(Qt::NoBrush);
    for (const auto &poly : polylines) {
        QPainterPath path;
        path.moveTo(poly.first());
        for (int i = 1; i + 1 < poly.size(); ++i) {
            const QPointF pPrev = poly[i - 1];
            const QPointF pCurr = poly[i];
            const QPointF pNext = poly[i + 1];
            const double d0 = std::hypot(pCurr.x() - pPrev.x(), pCurr.y() - pPrev.y());
            const double d1 = std::hypot(pNext.x() - pCurr.x(), pNext.y() - pCurr.y());
            const double r = std::min({14.0, d0 * 0.4, d1 * 0.4});
            if (r > 3.0) {
                const QPointF q0 = pCurr - (pCurr - pPrev) * (r / d0);
                const QPointF q1 = pCurr + (pNext - pCurr) * (r / d1);
                path.lineTo(q0);
                path.quadTo(pCurr, q1);
            } else {
                path.lineTo(pCurr);
            }
        }
        path.lineTo(poly.last());

        // Deep physical shadow under solid channel wall.
        p->save();
        p->translate(2.5, 3.6);
        p->setPen(QPen(QColor(0, 0, 0, 150), 11.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
        p->restore();

        // Solid dark powder-coated metal base flange.
        p->setPen(QPen(QColor("#141a26"), 9.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);

        // Brushed machined stainless-steel structural wall body.
        p->setPen(QPen(QColor("#788ea9"), 6.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);

        // Bright beveled metallic top chamfer.
        p->setPen(QPen(QColor("#d8e6f7"), 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);

        // Specular razor highlight.
        p->setPen(QPen(QColor(255, 255, 255, 235), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
    }

    // Sculpted curved translucent arcade F-L-X rollover lane divider fins!
    auto drawCurvedArcadeFin = [&](const QPainterPath &finPath, QPointF pTop, QPointF pBot) {
        p->save();
        p->translate(2.0, 3.0);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor(0, 0, 0, 140), 12.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(finPath);
        p->restore();

        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor("#111722"), 11.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(finPath);
        p->setPen(QPen(accent.lighter(110), 7.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(finPath);
        p->setPen(QPen(QColor("#f0f7ff"), 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(finPath);

        drawChromePost(p, pTop, 4.9, accent);
        drawChromePost(p, pBot, 4.9, accent);
    };

    {
        QPainterPath f0, f1, f2, f3;
        f0.moveTo(164.0, 104.0);
        f0.quadTo(174.0, 120.0, 174.0, 162.0);
        drawCurvedArcadeFin(f0, {164.0, 104.0}, {174.0, 162.0});

        f1.moveTo(228.0, 90.0);
        f1.lineTo(228.0, 158.0);
        drawCurvedArcadeFin(f1, {228.0, 90.0}, {228.0, 158.0});

        f2.moveTo(282.0, 90.0);
        f2.lineTo(282.0, 158.0);
        drawCurvedArcadeFin(f2, {282.0, 90.0}, {282.0, 158.0});

        f3.moveTo(346.0, 104.0);
        f3.quadTo(336.0, 120.0, 336.0, 162.0);
        drawCurvedArcadeFin(f3, {346.0, 104.0}, {336.0, 162.0});
    }

    // Molded ivory-silicone side-outlane guard deflectors (subtle bump, fair ~29px opening!).
    for (const QPair<QPointF, QPointF> &def : QVector<QPair<QPointF, QPointF>>{
             {{18.0, 636.0}, {25.0, 662.0}},
             {{486.0, 632.0}, {479.0, 658.0}}}) {
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor(0, 0, 0, 145), 9.5, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(def.first + QPointF(1.5, 2.0), def.second + QPointF(1.5, 2.0));
        p->setPen(QPen(QColor("#141a26"), 8.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(def.first, def.second);
        p->setPen(QPen(QColor("#dce4ef"), 5.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(def.first, def.second);
        p->setPen(QPen(QColor("#ffffff"), 1.3, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(def.first, def.second);
        drawChromePost(p, def.second, 3.9, accent);
    }

    // Bolted chrome posts on inlane divider tips, Time Sector corners, and upper bumper-nest reflectors.
    for (const QPointF &post : QVector<QPointF>{
             {54, 736}, {54, 793}, {450, 694}, {450, 793},
             {168, 448}, {471, 432}}) {
        drawChromePost(p, post, 5.2, accent);
    }
    for (const QPointF &nest : phys.nestPosts())
        drawChromePost(p, nest, phys.nestPostRadius(), QColor("#38E8FF"));
    p->restore();
}

QPointF PlayfieldItem::project3D(double x, double y, double z, bool view3D) const {
    if (!view3D)
        return {x, y};
    // True 3D pinhole perspective projection for a classic 6-degree upward-inclined
    // pinball playfield viewed from a standing player's viewpoint at the lockbar!
    // Standing eye pitch (~15°) MINUS the 6° upward backbox slope = 9° effective pitch
    // (top of the playfield rises UP toward the player rather than sinking away).
    constexpr double sinA = 0.15643447; // sin(9 deg)
    constexpr double cosA = 0.98768834; // cos(9 deg)
    constexpr double focal = 2150.0;
    constexpr double camDist = 2280.0;

    const double wx = x - 270.0;
    const double wy = 500.0 - y;
    const double camY = wy * cosA + z * sinA;
    const double camZ = camDist + wy * sinA - z * cosA;
    const double invZ = focal / std::max(200.0, camZ);
    return {270.0 + wx * invZ, 500.0 - camY * invZ};
}

double PlayfieldItem::perspectiveScale3D(double y, double z, bool view3D) const {
    if (!view3D)
        return 1.0;
    constexpr double sinA = 0.15643447; // sin(9 deg)
    constexpr double cosA = 0.98768834; // cos(9 deg)
    constexpr double focal = 2150.0;
    constexpr double camDist = 2280.0;
    const double wy = 500.0 - y;
    const double camZ = camDist + wy * sinA - z * cosA;
    return focal / std::max(200.0, camZ);
}

QTransform PlayfieldItem::planeTransform(double z, bool view3D) const {
    if (!view3D)
        return QTransform();
    const QPolygonF src({{0.0, 0.0}, {TableMetrics::Width, 0.0},
                         {TableMetrics::Width, TableMetrics::Height}, {0.0, TableMetrics::Height}});
    const QPolygonF dst({project3D(0.0, 0.0, z, true),
                         project3D(TableMetrics::Width, 0.0, z, true),
                         project3D(TableMetrics::Width, TableMetrics::Height, z, true),
                         project3D(0.0, TableMetrics::Height, z, true)});
    QTransform xf;
    QTransform::quadToQuad(src, dst, xf);
    return xf;
}

void PlayfieldItem::drawCabinet3DBackground(QPainter *p, const QColor &accent, const QColor &cyan) const {
    // Grounded arcade cabinet floor shadow + recessed 3D dark brushed-metal
    // backbox lower bulkhead facing the player at y = 0, z = 0..50!
    p->save();

    // Soft grounded shadow halo beneath the entire 6°-inclined cabinet footprint.
    const QPolygonF foot({project3D(-22.0, -8.0, -4.0, true),
                          project3D(562.0, -8.0, -4.0, true),
                          project3D(572.0, 1026.0, -4.0, true),
                          project3D(-32.0, 1026.0, -4.0, true)});
    p->setBrush(QColor(0, 0, 0, 155));
    p->setPen(Qt::NoPen);
    p->drawPolygon(foot);

    // 3D Backbox Lower Panel (vertical face rising at y = 0 from z = 0 to z = 54).
    const QPointF bl = project3D(0.0, 0.0, 0.0, true);
    const QPointF br = project3D(540.0, 0.0, 0.0, true);
    const QPointF tr = project3D(540.0, 0.0, 54.0, true);
    const QPointF tl = project3D(0.0, 0.0, 54.0, true);

    QLinearGradient backGrad(tl.x(), tl.y(), tl.x(), bl.y());
    backGrad.setColorAt(0.0, QColor("#242d3e"));
    backGrad.setColorAt(0.45, QColor("#141a26"));
    backGrad.setColorAt(1.0, QColor("#090c13"));
    p->setBrush(backGrad);
    p->setPen(QPen(QColor("#05070b"), 1.5));
    p->drawPolygon(QPolygonF({tl, tr, br, bl}));

    // Glowing recessed neon back-wall accent tube under the backbox lip!
    QLinearGradient neon(tl.x() + 26.0, tl.y(), tr.x() - 26.0, tr.y());
    neon.setColorAt(0.0, Qt::transparent);
    neon.setColorAt(0.25, cyan);
    neon.setColorAt(0.50, accent);
    neon.setColorAt(0.75, cyan);
    neon.setColorAt(1.0, Qt::transparent);
    p->setPen(QPen(QBrush(neon), 3.0, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(project3D(36.0, 0.0, 44.0, true), project3D(504.0, 0.0, 44.0, true));

    // Machined brushed-chrome top cabinet trim edge.
    p->setPen(QPen(QColor("#9cb2cc"), 2.4, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(tl, tr);
    p->setPen(QPen(QColor(255, 255, 255, 200), 0.9));
    p->drawLine(tl, tr);

    p->restore();
}

void PlayfieldItem::drawCabinet3DForeground(QPainter *p, const QColor &accent, const QColor &cyan) const {
    // True 3D recessed inner mirrored sideblades, thick exterior brushed-stainless
    // side rails, front brushed-chrome Lockbar, and subtle tempered cover-glass reflection!
    p->save();
    constexpr double wallH = 48.0;

    // 1. Left & Right Recessed 3D Inner Cabinet Sideblades (rising from z=0 playfield edge to z=48 glass rail!).
    const QPolygonF innerLeft({project3D(0.0, 0.0, 0.0, true),
                               project3D(0.0, 1000.0, 0.0, true),
                               project3D(0.0, 1000.0, wallH, true),
                               project3D(0.0, 0.0, wallH, true)});
    const QPolygonF innerRight({project3D(540.0, 0.0, 0.0, true),
                                project3D(540.0, 1000.0, 0.0, true),
                                project3D(540.0, 1000.0, wallH, true),
                                project3D(540.0, 0.0, wallH, true)});

    // Mirror-anodized inner sideblades reflecting playfield neon!
    QLinearGradient bladeL(innerLeft[3], innerLeft[0]);
    bladeL.setColorAt(0.0, QColor("#293447"));
    bladeL.setColorAt(0.35, QColor(cyan.red(), cyan.green(), cyan.blue(), 46));
    bladeL.setColorAt(0.72, QColor("#121824"));
    bladeL.setColorAt(1.0, QColor("#080b12"));
    p->setBrush(bladeL);
    p->setPen(QPen(QColor("#05070c"), 1.2));
    p->drawPolygon(innerLeft);

    QLinearGradient bladeR(innerRight[3], innerRight[0]);
    bladeR.setColorAt(0.0, QColor("#293447"));
    bladeR.setColorAt(0.35, QColor(accent.red(), accent.green(), accent.blue(), 44));
    bladeR.setColorAt(0.72, QColor("#121824"));
    bladeR.setColorAt(1.0, QColor("#080b12"));
    p->setBrush(bladeR);
    p->drawPolygon(innerRight);

    // 2. Outer 3D Cabinet Side Cheeks (sloping cleanly down outside the chrome side rails!).
    const QPolygonF cheekL({project3D(-14.0, 0.0, wallH, true),
                            project3D(-14.0, 1000.0, wallH, true),
                            project3D(-18.0, 1018.0, 0.0, true),
                            project3D(-16.0, 0.0, 0.0, true)});
    const QPolygonF cheekR({project3D(554.0, 0.0, wallH, true),
                            project3D(554.0, 1000.0, wallH, true),
                            project3D(558.0, 1018.0, 0.0, true),
                            project3D(556.0, 0.0, 0.0, true)});
    QLinearGradient woodGrad(0.0, 100.0, 0.0, 980.0);
    woodGrad.setColorAt(0.0, QColor("#161b26"));
    woodGrad.setColorAt(0.5, QColor("#10141e"));
    woodGrad.setColorAt(1.0, QColor("#090c12"));
    p->setBrush(woodGrad);
    p->setPen(QPen(QColor("#05070b"), 1.2));
    p->drawPolygon(cheekL);
    p->drawPolygon(cheekR);

    // 3. Thick Brushed Stainless-Steel Top Side Rails (z = wallH, running full length of the 6° cabinet!).
    const QPolygonF railL({project3D(-14.0, 0.0, wallH, true),
                           project3D(0.0, 0.0, wallH, true),
                           project3D(0.0, 1000.0, wallH, true),
                           project3D(-14.0, 1000.0, wallH, true)});
    const QPolygonF railR({project3D(540.0, 0.0, wallH, true),
                           project3D(554.0, 0.0, wallH, true),
                           project3D(554.0, 1000.0, wallH, true),
                           project3D(540.0, 1000.0, wallH, true)});

    QLinearGradient railGradL(railL[0].x(), 0.0, railL[1].x(), 0.0);
    railGradL.setColorAt(0.0, QColor("#45546b"));
    railGradL.setColorAt(0.42, QColor("#d5e3f4"));
    railGradL.setColorAt(0.75, QColor("#8ea4be"));
    railGradL.setColorAt(1.0, QColor("#2c374b"));
    p->setBrush(railGradL);
    p->setPen(QPen(QColor("#090d14"), 1.1));
    p->drawPolygon(railL);

    QLinearGradient railGradR(railR[0].x(), 0.0, railR[1].x(), 0.0);
    railGradR.setColorAt(0.0, QColor("#2c374b"));
    railGradR.setColorAt(0.28, QColor("#8ea4be"));
    railGradR.setColorAt(0.62, QColor("#d5e3f4"));
    railGradR.setColorAt(1.0, QColor("#45546b"));
    p->setBrush(railGradR);
    p->drawPolygon(railR);

    // Glowing Omarchy accent pinstripe recessed along the outer side rail edges!
    QColor pinCol = accent;
    pinCol.setAlpha(155);
    p->setPen(QPen(pinCol, 1.5, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(project3D(-14.0, 10.0, wallH, true), project3D(-14.0, 996.0, wallH, true));
    p->drawLine(project3D(554.0, 10.0, wallH, true), project3D(554.0, 996.0, wallH, true));

    // 4. Iconic Thick Brushed Stainless-Steel Front Lockbar (beveled forward for 9° camera readability).
    const QPolygonF lockTop({project3D(-16.0, 996.0, wallH + 2.0, true),
                             project3D(556.0, 996.0, wallH + 2.0, true),
                             project3D(558.0, 1018.0, wallH - 6.0, true),
                             project3D(-18.0, 1018.0, wallH - 6.0, true)});
    const QPolygonF lockFront({project3D(-18.0, 1018.0, wallH - 6.0, true),
                               project3D(558.0, 1018.0, wallH - 6.0, true),
                               project3D(558.0, 1038.0, 6.0, true),
                               project3D(-18.0, 1038.0, 6.0, true)});

    QLinearGradient lbTop(0.0, lockTop[0].y(), 0.0, lockTop[2].y());
    lbTop.setColorAt(0.0, QColor("#7c91ab"));
    lbTop.setColorAt(0.35, QColor("#edf5ff"));
    lbTop.setColorAt(0.75, QColor("#9cb2cb"));
    lbTop.setColorAt(1.0, QColor("#4a5a72"));
    p->setBrush(lbTop);
    p->setPen(QPen(QColor("#0a0e16"), 1.3));
    p->drawPolygon(lockTop);

    QLinearGradient lbFront(0.0, lockFront[0].y(), 0.0, lockFront[2].y());
    lbFront.setColorAt(0.0, QColor("#364459"));
    lbFront.setColorAt(0.4, QColor("#1b2332"));
    lbFront.setColorAt(1.0, QColor("#090d14"));
    p->setBrush(lbFront);
    p->drawPolygon(lockFront);

    // Subtle engraved "6° PITCH • TO THE FUTURE" badge centered on the brushed lockbar front!
    const QRectF lbBadge(lockFront[0].x() + (lockFront[1].x() - lockFront[0].x()) * 0.5 - 86.0,
                         (lockFront[0].y() + lockFront[2].y()) * 0.5 - 6.0, 172.0, 12.0);
    QFont lf("monospace");
    lf.setPixelSize(8);
    lf.setBold(true);
    p->setFont(lf);
    p->setPen(QColor(accent.red(), accent.green(), accent.blue(), 195));
    p->drawText(lbBadge, Qt::AlignCenter, QStringLiteral("6° INCLINE  •  TO THE FUTURE"));

    // 5. Subtle Tempered Cover-Glass Specular Glare across the 3D top glass plane (z = wallH)!
    const QPolygonF glassPlane({project3D(0.0, 0.0, wallH, true),
                                project3D(540.0, 0.0, wallH, true),
                                project3D(540.0, 996.0, wallH, true),
                                project3D(0.0, 996.0, wallH, true)});
    p->save();
    QPainterPath gp;
    gp.addPolygon(glassPlane);
    p->setClipPath(gp);
    QLinearGradient glare(glassPlane[0], glassPlane[2]);
    glare.setColorAt(0.0, QColor(255, 255, 255, 16));
    glare.setColorAt(0.24, QColor(255, 255, 255, 2));
    glare.setColorAt(0.42, QColor(255, 255, 255, 14));
    glare.setColorAt(0.48, QColor(255, 255, 255, 0));
    glare.setColorAt(1.0, QColor(0, 0, 0, 10));
    p->fillPath(gp, glare);
    p->restore();

    p->restore();
}

void PlayfieldItem::drawHabitrail3D(QPainter *p, const QVector<QPointF> &rawPts, const QColor &railTint,
                                    const QColor &glowColor, double glow) const {
    if (rawPts.size() < 2)
        return;

    // True 3D perspective elevated crystal-glass ramp!
    // Every spline station is projected directly at real 3D height z = 44 * sin(pi * u),
    // with vertical chrome riser stanchions standing from z=0 to z=elev and raised
    // vertical glass sidewalls rising from z to z+12!
    const auto pts = smoothSpline(rawPts, 10);
    const int n = pts.size();
    const double halfTrack = 11.0;

    QVector<QPointF> deckShadow, center3D, leftFloor, rightFloor, leftRim, rightRim, sheenPts, deckFoot;
    deckShadow.reserve(n);
    center3D.reserve(n);
    leftFloor.reserve(n);
    rightFloor.reserve(n);
    leftRim.reserve(n);
    rightRim.reserve(n);
    sheenPts.reserve(n);
    deckFoot.reserve(n);

    QPainterPath shadowPath, leftBasePath, rightBasePath, leftTopPath, rightTopPath, sheenPath;
    for (int i = 0; i < n; ++i) {
        const double u = static_cast<double>(i) / std::max(1, n - 1);
        const double elev = std::sin(u * M_PI);
        const double z = 34.0 * elev;
        const double rimZ = z + 9.0;

        const QPointF prev = pts[std::max(0, i - 1)];
        const QPointF next = pts[std::min(n - 1, i + 1)];
        double tx = next.x() - prev.x();
        double ty = next.y() - prev.y();
        const double len = std::hypot(tx, ty);
        if (len > 1e-5) {
            tx /= len;
            ty /= len;
        }
        const double nx = -ty;
        const double ny = tx;

        const QPointF sh = project3D(pts[i].x() + 6.0 * elev, pts[i].y() + 8.0 * elev, 0.0, true);
        const QPointF foot = project3D(pts[i].x(), pts[i].y(), 0.0, true);
        const QPointF ctr = project3D(pts[i].x(), pts[i].y(), z, true);
        const QPointF lf = project3D(pts[i].x() + nx * halfTrack, pts[i].y() + ny * halfTrack, z, true);
        const QPointF rf = project3D(pts[i].x() - nx * halfTrack, pts[i].y() - ny * halfTrack, z, true);
        const QPointF lr = project3D(pts[i].x() + nx * halfTrack, pts[i].y() + ny * halfTrack, rimZ, true);
        const QPointF rr = project3D(pts[i].x() - nx * halfTrack, pts[i].y() - ny * halfTrack, rimZ, true);
        const QPointF sp = project3D(pts[i].x() + nx * (halfTrack * 0.34), pts[i].y() + ny * (halfTrack * 0.34), z + 2.0, true);

        deckShadow.append(sh);
        deckFoot.append(foot);
        center3D.append(ctr);
        leftFloor.append(lf);
        rightFloor.append(rf);
        leftRim.append(lr);
        rightRim.append(rr);
        sheenPts.append(sp);

        if (i == 0) {
            shadowPath.moveTo(sh);
            leftBasePath.moveTo(lf);
            rightBasePath.moveTo(rf);
            leftTopPath.moveTo(lr);
            rightTopPath.moveTo(rr);
            sheenPath.moveTo(sp);
        } else {
            shadowPath.lineTo(sh);
            leftBasePath.lineTo(lf);
            rightBasePath.lineTo(rf);
            leftTopPath.lineTo(lr);
            rightTopPath.lineTo(rr);
            sheenPath.lineTo(sp);
        }
    }

    p->save();

    // 1. Cast shadow directly on the z = 0 inclined playfield deck below!
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(0, 0, 0, 62), 21.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(shadowPath);

    // 2. Vertical machined stainless-steel riser stanchions standing from z=0 up to the ramp underside!
    for (double frac : {0.24, 0.50, 0.76}) {
        const int idx = qBound(1, static_cast<int>(std::round(frac * (n - 1))), n - 2);
        p->setBrush(QColor("#182030"));
        p->setPen(QPen(QColor("#8aa0bc"), 1.0));
        p->drawEllipse(deckFoot[idx], 4.4, 3.6);

        p->setPen(QPen(QColor("#090d14"), 4.8, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(deckFoot[idx], center3D[idx]);
        p->setPen(QPen(QColor("#b0c4dc"), 2.4, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(deckFoot[idx], center3D[idx]);
        p->setPen(QPen(QColor("#ffffff"), 0.8, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(deckFoot[idx], center3D[idx]);

        // Underside stainless mounting bracket cradle.
        p->setPen(QPen(QColor("#7f96b2"), 2.8, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(leftFloor[idx], rightFloor[idx]);
    }

    // 3. Crystal-clear glass floor polygon.
    QPolygonF floorPoly;
    floorPoly.reserve(n * 2);
    for (int i = 0; i < n; ++i)
        floorPoly << leftFloor[i];
    for (int i = n - 1; i >= 0; --i)
        floorPoly << rightFloor[i];
    QColor glassBody = glow > 0.12 ? glowColor : QColor(200, 236, 255);
    glassBody.setAlphaF(0.14 + 0.22 * glow);
    p->setPen(Qt::NoPen);
    p->setBrush(glassBody);
    p->drawPolygon(floorPoly);

    // Curved specular refraction band along the clear glass floor.
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(255, 255, 255, static_cast<int>(40 + 52 * glow)), 4.6,
                   Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(sheenPath);

    // 4. Vertical 3D transparent glass sidewalls rising from z to z+11!
    auto drawSidewall3D = [&](const QVector<QPointF> &base, const QVector<QPointF> &top,
                              const QPainterPath &baseP, const QPainterPath &topP) {
        QPolygonF pane;
        pane.reserve(n * 2);
        for (int i = 0; i < n; ++i)
            pane << base[i];
        for (int i = n - 1; i >= 0; --i)
            pane << top[i];
        QColor paneCol = glow > 0.12 ? glowColor : QColor(195, 235, 255);
        paneCol.setAlphaF(0.20 + 0.22 * glow);
        p->setPen(Qt::NoPen);
        p->setBrush(paneCol);
        p->drawPolygon(pane);

        QColor baseCol = glow > 0.12 ? glowColor : railTint;
        baseCol.setAlphaF(0.40 + 0.35 * glow);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(baseCol, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(baseP);

        QColor rimBloom = glow > 0.12 ? glowColor : railTint;
        rimBloom.setAlphaF(0.32 + 0.45 * glow);
        p->setPen(QPen(rimBloom, 4.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(topP);
        QColor rimCore = glow > 0.12 ? glowColor.lighter(130) : QColor("#dcf0ff");
        rimCore.setAlphaF(0.76 + 0.22 * glow);
        p->setPen(QPen(rimCore, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(topP);
        p->setPen(QPen(QColor(255, 255, 255, 240), 0.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(topP);
    };
    drawSidewall3D(leftFloor, leftRim, leftBasePath, leftTopPath);
    drawSidewall3D(rightFloor, rightRim, rightBasePath, rightTopPath);

    // 5. Overhead 3D illuminated optical speed-gate arches bridging over the elevated glass ramp!
    for (double frac : {0.34, 0.64}) {
        const int idx = qBound(2, static_cast<int>(std::round(frac * (n - 1))), n - 3);
        const double u = static_cast<double>(idx) / std::max(1, n - 1);
        const double zApex = 34.0 * std::sin(u * M_PI) + 20.0;
        const QPointF pL = leftRim[idx];
        const QPointF pR = rightRim[idx];
        const QPointF apex = project3D(pts[idx].x(), pts[idx].y(), zApex, true);

        QPainterPath gateArch;
        gateArch.moveTo(pL);
        gateArch.quadTo(apex, pR);
        QColor gateGlow = glow > 0.12 ? glowColor : railTint;
        gateGlow.setAlphaF(0.45 + 0.50 * glow);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(gateGlow, 4.8, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(gateArch);
        p->setPen(QPen(QColor("#eef6ff"), 1.6, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(gateArch);

        p->setBrush(glow > 0.12 ? QColor("#ffffff") : glowColor);
        p->setPen(QPen(QColor("#0a0e16"), 0.8));
        p->drawEllipse(pL, 2.3, 2.3);
        p->drawEllipse(pR, 2.3, 2.3);
    }

    p->restore();
}

void PlayfieldItem::drawRampFireTracks(QPainter *p, const QVector<QPointF> &rawPts, double maxU, double intensity,
                                       bool view3D) const {
    if (rawPts.size() < 2 || intensity <= 0.02 || maxU <= 0.02)
        return;

    // Iconic Back-to-the-Future twin blazing fire tire tracks burning right down
    // the elevated crystal-glass ramp chute behind the ball (and lingering as flames!).
    const QVector<QPointF> &pts = (!m_rampFireSpline.isEmpty() && m_backend && &rawPts == &m_backend->physics().rampPath())
                                      ? m_rampFireSpline
                                      : smoothSpline(rawPts, 8);
    const int n = pts.size();
    const int endIdx = qBound(2, static_cast<int>(std::ceil(qBound(0.0, maxU, 1.0) * (n - 1))), n - 1);
    const double trackHalfSep = 4.6;
    const double pulse = m_backend ? m_backend->fluxPulse() : 0.0;

    QPainterPath leftTrack, rightTrack;
    QVector<QPointF> lPts, rPts;
    lPts.reserve(endIdx + 1);
    rPts.reserve(endIdx + 1);

    for (int i = 0; i <= endIdx; ++i) {
        const double u = static_cast<double>(i) / std::max(1, n - 1);
        const double elev = std::sin(u * M_PI);
        const double z = 34.0 * elev + 3.0;

        const QPointF prev = pts[std::max(0, i - 1)];
        const QPointF next = pts[std::min(n - 1, i + 1)];
        double tx = next.x() - prev.x();
        double ty = next.y() - prev.y();
        const double len = std::hypot(tx, ty);
        if (len > 1e-5) {
            tx /= len;
            ty /= len;
        }
        const double nx = -ty;
        const double ny = tx;

        const double jitter = std::sin(pulse * 12.0 + i * 1.15) * 0.65;
        const QPointF lp = project3D(pts[i].x() + nx * (trackHalfSep + jitter),
                                     pts[i].y() + ny * (trackHalfSep + jitter), z, view3D);
        const QPointF rp = project3D(pts[i].x() - nx * (trackHalfSep - jitter),
                                     pts[i].y() - ny * (trackHalfSep - jitter), z, view3D);
        lPts.append(lp);
        rPts.append(rp);
        if (i == 0) {
            leftTrack.moveTo(lp);
            rightTrack.moveTo(rp);
        } else {
            leftTrack.lineTo(lp);
            rightTrack.lineTo(rp);
        }
    }

    p->save();
    p->setBrush(Qt::NoBrush);

    // 1. Wide red-orange flame heat bloom across both tracks.
    QColor bloom(255, 58, 0, static_cast<int>(105 * intensity));
    p->setPen(QPen(bloom, 7.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(leftTrack);
    p->drawPath(rightTrack);

    // 2. Twin molten orange fire ribbons.
    QColor flame(255, 132, 0, static_cast<int>(225 * intensity));
    p->setPen(QPen(flame, 3.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(leftTrack);
    p->drawPath(rightTrack);

    // 3. White-hot incandescent yellow cores.
    QColor core(255, 244, 168, static_cast<int>(240 * intensity));
    p->setPen(QPen(core, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(leftTrack);
    p->drawPath(rightTrack);

    // 4. Flickering upward flame tongues along the burning twin tracks!
    for (int i = 2; i < endIdx; i += 4) {
        const double flick = 0.5 + 0.5 * std::sin(pulse * 16.0 + i * 2.1);
        const double h = (4.5 + 6.5 * flick) * intensity;
        for (const QPointF &base : {lPts[i], rPts[i]}) {
            const double sway = std::cos(pulse * 14.0 + i * 1.7) * 2.2;
            const QPointF tip(base.x() + sway, base.y() - h);
            p->setPen(QPen(QColor(255, 110, 0, static_cast<int>(185 * intensity)), 2.8, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(base, tip);
            p->setPen(QPen(QColor(255, 240, 150, static_cast<int>(215 * intensity)), 1.1, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(base, QPointF(base.x() + sway * 0.55, base.y() - h * 0.58));
        }
    }

    p->restore();
}

void PlayfieldItem::ensureStaticCache(int pixelW, int pixelH, double scaleX, double scaleY, double offsetX, double offsetY,
                                      const QColor &accent, const QColor &cyan, const QString &era, bool view3D) {
    const QSize targetSize(pixelW, pixelH);
    if (!m_staticCache.isNull() && m_cacheSize == targetSize && m_cacheAccent == accent &&
        m_cacheRadius == m_cornerRadius && m_cacheEra == era && m_cacheView3D == view3D) {
        return;
    }

    m_staticCache = QImage(targetSize, QImage::Format_ARGB32_Premultiplied);
    m_staticCache.fill(QColor("#090b10"));
    m_deckComposedCache = QImage();
    QImage fullLeftRamp(targetSize, QImage::Format_ARGB32_Premultiplied);
    fullLeftRamp.fill(Qt::transparent);
    QImage fullRightRamp(targetSize, QImage::Format_ARGB32_Premultiplied);
    fullRightRamp.fill(Qt::transparent);
    QImage fullCyberGlow(targetSize, QImage::Format_ARGB32_Premultiplied);
    fullCyberGlow.fill(Qt::transparent);
    QImage fullPortalGlow(targetSize, QImage::Format_ARGB32_Premultiplied);
    fullPortalGlow.fill(Qt::transparent);
    m_overlayCache = QImage(targetSize, QImage::Format_ARGB32_Premultiplied);
    m_overlayCache.fill(Qt::transparent);
    m_overlayLeft = QImage();
    m_overlayRight = QImage();
    m_overlayBottom = QImage();

    QPainter cp(&m_staticCache);
    cp.setRenderHint(QPainter::Antialiasing, true);
    cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
    cp.translate(offsetX, offsetY);
    cp.scale(scaleX, scaleY);

    QPainter lrp(&fullLeftRamp);
    lrp.setRenderHint(QPainter::Antialiasing, true);
    lrp.setRenderHint(QPainter::SmoothPixmapTransform, true);
    lrp.translate(offsetX, offsetY);
    lrp.scale(scaleX, scaleY);

    QPainter rrp(&fullRightRamp);
    rrp.setRenderHint(QPainter::Antialiasing, true);
    rrp.setRenderHint(QPainter::SmoothPixmapTransform, true);
    rrp.translate(offsetX, offsetY);
    rrp.scale(scaleX, scaleY);

    QPainter op(&m_overlayCache);
    op.setRenderHint(QPainter::Antialiasing, true);
    op.setRenderHint(QPainter::SmoothPixmapTransform, true);
    op.translate(offsetX, offsetY);
    op.scale(scaleX, scaleY);

    const bool savedAffine = m_affine3D;
    m_affine3D = false;

    if (view3D) {
        // 1. Studio floor shadow & 3D recessed backbox bulkhead behind the 6° inclined deck.
        drawCabinet3DBackground(&cp, accent, cyan);

        // 2. Render the full z=0 playfield artwork & channels into an affine backing image first,
        //    then perspective-project it at full opacity (1.0) so Qt's raster projective warper
        //    preserves 100% of the painted character art, Cybertruck, and clearcoat vignettes!
        const int deckW = std::max(540, static_cast<int>(std::round(TableMetrics::Width * scaleX * 1.12)));
        const int deckH = std::max(1000, static_cast<int>(std::round(TableMetrics::Height * scaleY * 1.12)));
        QImage deckImg(deckW, deckH, QImage::Format_ARGB32_Premultiplied);
        deckImg.fill(QColor("#090c13"));
        {
            QPainter dp(&deckImg);
            dp.setRenderHint(QPainter::Antialiasing, true);
            dp.setRenderHint(QPainter::SmoothPixmapTransform, true);
            dp.scale(static_cast<double>(deckW) / TableMetrics::Width,
                     static_cast<double>(deckH) / TableMetrics::Height);
            drawBackgroundArt(&dp, accent, cyan, era);
            drawBallChannels(&dp, accent, cyan);
            drawTimeSectorStatic(&dp, accent, cyan, era);
            drawCabinetAndApron(&dp, accent, cyan);
            drawStaticRailsAndPosts(&dp, accent);
            drawChannelEntrancesStatic(&dp, accent, cyan, era);

            // Bake era-reactive General Illumination (GI) arcade lamp pools directly into deckImg!
            const QColor giTop = (era == "1955") ? QColor("#FF9B24")
                               : (era == "2085") ? QColor("#2AE8FF")
                                                 : accent;
            const QColor giLow = (era == "1955") ? QColor("#FFC466")
                               : (era == "2085") ? QColor("#FF48B8")
                                                 : cyan;
            auto bakeGiPool = [&](QPointF c, double rad, const QColor &col, double alpha) {
                QRadialGradient g(c, rad);
                QColor c0 = col;
                c0.setAlphaF(alpha);
                g.setColorAt(0.0, c0);
                g.setColorAt(1.0, Qt::transparent);
                dp.setBrush(g);
                dp.setPen(Qt::NoPen);
                dp.drawEllipse(c, rad, rad);
            };
            bakeGiPool({274.0, 244.0}, 155.0, giTop, 0.13);
            bakeGiPool({104.0, 765.0}, 105.0, giLow, 0.11);
            bakeGiPool({400.0, 765.0}, 105.0, giTop, 0.11);
        }

        cp.save();
        cp.setTransform(planeTransform(0.0, true), true);
        cp.drawImage(QRectF(0.0, 0.0, TableMetrics::Width, TableMetrics::Height), deckImg);
        cp.restore();

        // 3. Subtle 3D vertical extrusion cap on interior stainless walls & F-L-X fins at z=7!
        cp.save();
        cp.setOpacity(0.85);
        cp.setTransform(planeTransform(7.0, true), true);
        drawStaticRailsAndPosts(&cp, accent);
        cp.restore();

        // 3b. Bake static 3D Slingshots (z=7 & z=15 with artwork!) & Center Rubber Drain Post (z=0 & z=12)
        //     into m_staticCache so per-frame paint skips 4 heavy projective textured polygon draws!
        cp.save();
        cp.setTransform(planeTransform(7.0, true), true);
        drawRubberSlingshot(&cp, {92, 694}, {92, 786}, {140, 822}, accent, 0.0, false);
        drawRubberSlingshot(&cp, {412, 694}, {412, 786}, {364, 822}, accent, 0.0, true);
        cp.restore();
        cp.save();
        cp.setTransform(planeTransform(15.0, true), true);
        drawRubberSlingshot(&cp, {92, 694}, {92, 786}, {140, 822}, accent, 0.0, false);
        drawRubberSlingshot(&cp, {412, 694}, {412, 786}, {364, 822}, accent, 0.0, true);
        cp.restore();
        if (m_backend) {
            cp.save();
            cp.setTransform(planeTransform(0.0, true), true);
            drawCenterPost(&cp, accent);
            cp.restore();
            cp.save();
            cp.setTransform(planeTransform(12.0, true), true);
            drawCenterPost(&cp, accent);
            cp.restore();
        }

        // 4. Elevated 3D crystal-glass ramps + pre-baked glowing ramp highlights (eliminates per-frame
        //    120-segment spline & stanchion rasterization when a ramp glows!).
        if (m_backend) {
            const auto &phys = m_backend->physics();
            m_rampFireSpline = smoothSpline(phys.rampPath(), 8);
            drawHabitrail3D(&lrp, phys.rampPath(), QColor("#b8c8df"), accent, 0.06);
            const QColor portalCol = era == "1955" ? QColor("#FF9500") : cyan;
            drawHabitrail3D(&rrp, phys.portalRampPath(), portalCol.lighter(115), portalCol, 0.10);

            QPainter cgp(&fullCyberGlow);
            cgp.setRenderHint(QPainter::Antialiasing, true);
            cgp.translate(offsetX, offsetY);
            cgp.scale(scaleX, scaleY);
            drawHabitrail3D(&cgp, phys.rampPath(), accent, accent, 1.0);

            QPainter pgp(&fullPortalGlow);
            pgp.setRenderHint(QPainter::Antialiasing, true);
            pgp.translate(offsetX, offsetY);
            pgp.scale(scaleX, scaleY);
            drawHabitrail3D(&pgp, phys.portalRampPath(), portalCol.lighter(120), portalCol, 1.0);
        }

        // 5. Recessed 3D inner sideblades, brushed chrome side rails & front Lockbar baked into
        //    m_overlayCache (split into 3 tight edge strips so Layer D skips 80% empty center!).
        drawCabinet3DForeground(&op, accent, cyan);
    } else {
        QPainterPath clipPath;
        clipPath.addRoundedRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), m_cornerRadius, m_cornerRadius);
        cp.setClipPath(clipPath);
        lrp.setClipPath(clipPath);
        rrp.setClipPath(clipPath);
        op.setClipPath(clipPath);

        drawBackgroundArt(&cp, accent, cyan, era);
        drawBallChannels(&cp, accent, cyan);
        drawTimeSectorStatic(&cp, accent, cyan, era);
        drawCabinetAndApron(&cp, accent, cyan);
        drawStaticRailsAndPosts(&cp, accent);
        drawChannelEntrancesStatic(&cp, accent, cyan, era);

        if (m_backend) {
            const auto &phys = m_backend->physics();
            m_rampFireSpline = smoothSpline(phys.rampPath(), 8);
            drawHabitrail(&lrp, phys.rampPath(), QColor("#b8c8df"), accent, 0.05);
            const QColor portalCol = era == "1955" ? QColor("#FF9500") : cyan;
            drawHabitrail(&rrp, phys.portalRampPath(), portalCol.lighter(115), portalCol, 0.08);

            QPainter cgp(&fullCyberGlow);
            cgp.setRenderHint(QPainter::Antialiasing, true);
            cgp.translate(offsetX, offsetY);
            cgp.scale(scaleX, scaleY);
            drawHabitrail(&cgp, phys.rampPath(), accent, accent, 1.0);

            QPainter pgp(&fullPortalGlow);
            pgp.setRenderHint(QPainter::Antialiasing, true);
            pgp.translate(offsetX, offsetY);
            pgp.scale(scaleX, scaleY);
            drawHabitrail(&pgp, phys.portalRampPath(), portalCol.lighter(120), portalCol, 1.0);
        }

        QColor frameCol = accent;
        frameCol.setAlpha(135);
        op.setBrush(Qt::NoBrush);
        op.setPen(QPen(frameCol, 2.0));
        op.drawRoundedRect(QRectF(1.0, 1.0, TableMetrics::Width - 2.0, TableMetrics::Height - 2.0),
                           m_cornerRadius, m_cornerRadius);
    }
    cp.end();
    lrp.end();
    rrp.end();
    op.end();
    m_affine3D = savedAffine;

    // Crop each ramp independently so Layer C skips 65% empty center playfield every frame!
    m_leftRampCache = cropNonTransparent(fullLeftRamp, m_leftRampOffset);
    m_rightRampCache = cropNonTransparent(fullRightRamp, m_rightRampOffset);
    m_cyberRampGlowCache = cropNonTransparent(fullCyberGlow, m_cyberRampGlowOffset);
    m_portalRampGlowCache = cropNonTransparent(fullPortalGlow, m_portalRampGlowOffset);

    if (view3D) {
        // Split 3D chrome side rails & bottom lockbar into 3 tight edge strips so Layer D
        // skips blending the empty center 80% of the viewport every frame!
        const int sideW = std::min(pixelW / 4, static_cast<int>(std::ceil(offsetX + 24.0 * scaleX)));
        const int rightStart = std::max(sideW, static_cast<int>(std::floor(offsetX + 518.0 * scaleX)));
        const int botStart = std::max(0, static_cast<int>(std::floor(offsetY + 950.0 * scaleY)));
        if (sideW > 0 && botStart > 0) {
            m_overlayLeft = m_overlayCache.copy(0, 0, sideW, botStart);
            m_overlayLeftOffset = QPoint(0, 0);
        }
        if (rightStart < pixelW && botStart > 0) {
            m_overlayRight = m_overlayCache.copy(rightStart, 0, pixelW - rightStart, botStart);
            m_overlayRightOffset = QPoint(rightStart, 0);
        }
        if (botStart < pixelH) {
            m_overlayBottom = m_overlayCache.copy(0, botStart, pixelW, pixelH - botStart);
            m_overlayBottomOffset = QPoint(0, botStart);
        }
    }

    m_cacheSize = targetSize;
    m_cacheAccent = accent;
    m_cacheRadius = m_cornerRadius;
    m_cacheEra = era;
    m_cacheView3D = view3D;
}

void PlayfieldItem::drawFluxCore(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;

    const QPointF center(252.0, 488.0);
    const double pulse = 0.55 + 0.45 * std::sin(m_backend->fluxPulse());
    const int chapter = m_backend->storyChapter();

    p->save();
    QRadialGradient glow(center, 92.0);
    QColor g0 = m_backend->multiballActive() ? cyan : accent;
    g0.setAlphaF(0.18 + 0.14 * pulse);
    glow.setColorAt(0.0, g0);
    glow.setColorAt(1.0, Qt::transparent);
    p->setBrush(glow);
    p->setPen(Qt::NoPen);
    p->drawEllipse(center, 92.0, 92.0);

    // Octagonal Flux Capacitor housing.
    QPainterPath oct;
    for (int i = 0; i < 8; ++i) {
        const double a = (i * 45.0 + 22.5) * M_PI / 180.0;
        const QPointF pt(center.x() + std::cos(a) * 54.0, center.y() + std::sin(a) * 54.0);
        if (i == 0)
            oct.moveTo(pt);
        else
            oct.lineTo(pt);
    }
    oct.closeSubpath();
    p->setBrush(QColor(16, 20, 32, 215));
    QColor border = accent;
    border.setAlpha(165);
    p->setPen(QPen(border, 2.0));
    p->drawPath(oct);

    // Y-shaped Flux Capacitor plasma channels.
    const QPointF topLeft(center.x() - 26.0, center.y() - 22.0);
    const QPointF topRight(center.x() + 26.0, center.y() - 22.0);
    const QPointF bottom(center.x(), center.y() + 32.0);

    QColor beamOuter = accent;
    beamOuter.setAlphaF(0.35 + 0.45 * pulse);
    p->setPen(QPen(beamOuter, 7.5, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(topLeft, center);
    p->drawLine(topRight, center);
    p->drawLine(bottom, center);

    QColor beamCore = QColor("#FFFFFF");
    beamCore.setAlphaF(0.65 + 0.35 * pulse);
    p->setPen(QPen(beamCore, 2.4, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(topLeft, center);
    p->drawLine(topRight, center);
    p->drawLine(bottom, center);

    // 5 Chapter progress insert LEDs curving beneath the Flux Core.
    QFont ledFont("monospace");
    ledFont.setPixelSize(11);
    ledFont.setBold(true);
    p->setFont(ledFont);
    for (int i = 1; i <= 5; ++i) {
        const double angleDeg = 148.0 - (i - 1) * 29.0;
        const double rad = angleDeg * M_PI / 180.0;
        const QPointF pt(center.x() + std::cos(rad) * 74.0, center.y() + std::sin(rad) * 74.0);
        const bool completed = i < chapter;
        const bool active = i == chapter;
        QColor fill = completed ? accent : (active ? cyan : QColor("#1c2230"));
        if (active)
            fill.setAlphaF(0.55 + 0.45 * pulse);
        p->setBrush(fill);
        p->setPen(QPen(active || completed ? QColor("#FFFFFF") : QColor("#384257"), 1.4));
        p->drawEllipse(pt, 11.0, 11.0);
        p->setPen(completed || active ? QColor("#090b10") : QColor("#8e9bb4"));
        p->drawText(QRectF(pt.x() - 11.0, pt.y() - 11.0, 22.0, 22.0), Qt::AlignCenter, QString::number(i));
    }

    if (m_backend->storyLoop() > 1) {
        QFont loopFont("monospace");
        loopFont.setPixelSize(10);
        loopFont.setBold(true);
        p->setFont(loopFont);
        p->setPen(accent);
        p->drawText(QRectF(center.x() - 40, center.y() - 44, 80, 16), Qt::AlignCenter,
                    QString("LOOP %1").arg(m_backend->storyLoop()));
    }
    p->restore();
}

void PlayfieldItem::drawCybertruckOverlay(QPainter *p, const QColor &accent, const QColor &cyan, int speedMph) const {
    const double cx = 252.0;
    const double cy = 720.0;
    const double charge = qBound(0.0, speedMph / 88.0, 1.0);

    p->save();
    if (charge > 0.10) {
        QLinearGradient trailGrad(cx, cy + 16.0, cx, cy + 110.0);
        QColor t0 = speedMph >= 88 ? QColor("#FF9500") : accent;
        t0.setAlphaF(0.65 * charge);
        QColor t1 = cyan;
        t1.setAlphaF(0.0);
        trailGrad.setColorAt(0.0, t0);
        trailGrad.setColorAt(1.0, t1);
        p->setPen(QPen(QBrush(trailGrad), 5.0 + 3.5 * charge, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(cx - 42.0, cy + 16.0), QPointF(cx - 58.0, cy + 104.0));
        p->drawLine(QPointF(cx + 42.0, cy + 16.0), QPointF(cx + 58.0, cy + 104.0));
    }

    QRectF speedBox(cx - 76.0, cy + 28.0, 152.0, 26.0);
    p->setBrush(QColor("#dd0a0d14"));
    const QColor eraCol = (m_backend && m_backend->timeEra() == "2085") ? cyan
                        : (m_backend && m_backend->timeEra() == "1955") ? QColor("#FF9500")
                                                                        : accent;
    p->setPen(QPen(speedMph >= 88 ? QColor("#FF9500") : eraCol, 1.8));
    p->drawRoundedRect(speedBox, 4.0, 4.0);

    QFont spdFont("monospace");
    spdFont.setPixelSize(13);
    spdFont.setBold(true);
    p->setFont(spdFont);
    const QString eraStr = m_backend ? m_backend->timeEra() : QStringLiteral("1985");
    p->setPen(speedMph >= 88 ? QColor("#FF9500") : eraCol);
    p->drawText(speedBox, Qt::AlignCenter,
                QString("%1  •  %2 MPH").arg(eraStr).arg(speedMph, 2, 10, QLatin1Char('0')));

    // Twin flanking glowing Speed-Reward Arrow Chevrons (1=30+, 2=60+, 3=88+ MPH)!
    {
        const int effMph = (m_backend && m_backend->speedArrowTimer() > 0.0)
                               ? std::max(speedMph, m_backend->lastShotMph())
                               : speedMph;
        const int tiersLit = effMph >= 88 ? 3 : (effMph >= 60 ? 2 : (effMph >= 30 ? 1 : 0));
        const double surge = (m_backend && m_backend->speedArrowTimer() > 0.0)
                                 ? (0.55 + 0.45 * std::sin(m_backend->fluxPulse() * 5.0))
                                 : 0.0;
        const QColor tierCols[3] = {QColor("#38E8FF"), accent, QColor("#FF6B00")};
        for (double sx : {cx - 90.0, cx + 90.0}) {
            for (int t = 0; t < 3; ++t) {
                const double sy = (cy + 49.0) - t * 7.5;
                const bool lit = (t < tiersLit);
                QPolygonF chev;
                chev << QPointF(sx, sy - 4.2)
                     << QPointF(sx + 6.5, sy + 1.8)
                     << QPointF(sx + 4.0, sy + 1.8)
                     << QPointF(sx, sy - 1.6)
                     << QPointF(sx - 4.0, sy + 1.8)
                     << QPointF(sx - 6.5, sy + 1.8);
                QColor col = lit ? tierCols[t] : QColor("#242e42");
                if (lit && surge > 0.0)
                    col = col.lighter(static_cast<int>(100 + 35 * surge));
                p->setBrush(col);
                p->setPen(QPen(lit ? QColor("#ffffff") : QColor("#0c1018"), lit ? 0.8 : 0.6));
                p->drawPolygon(chev);
            }
        }
    }

    if (m_backend && m_backend->ballSaveActive()) {
        const double blink = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 3.0);
        QColor shieldCol = cyan;
        shieldCol.setAlphaF(0.45 + 0.55 * blink);
        QRectF shieldRect(cx - 50.0, 816.0, 100.0, 22.0);
        p->setBrush(QColor("#e00d131d"));
        p->setPen(QPen(shieldCol, 2.0));
        p->drawRoundedRect(shieldRect, 4.0, 4.0);
        QFont sf("monospace");
        sf.setPixelSize(10);
        sf.setBold(true);
        p->setFont(sf);
        p->setPen(shieldCol);
        p->drawText(shieldRect, Qt::AlignCenter, QStringLiteral("FLUX SHIELD"));
    }

    // Classic lower-center flush backlit "EXTRA BALL" (Shoot Again) playfield jewel insert
    // cleanly positioned between the flippers so you ALWAYS see when an Extra Ball is ready!
    if (m_backend) {
        const int eb = m_backend->extraBalls();
        const double pulse = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 4.2);
        const QRectF ebRect(cx - 54.0, 845.0, 108.0, 19.0);
        const QColor ebCol = eb > 0 ? QColor("#FF9B1A") : QColor("#4d5c78");
        const double lit = eb > 0 ? (0.68 + 0.32 * pulse) : 0.14;
        const QString ebText = eb > 1 ? QString("EXTRA BALL ×%1").arg(eb) : QStringLiteral("EXTRA BALL");
        drawPillInsert(p, ebRect, ebCol, lit, ebText);
    }
    p->restore();
}

void PlayfieldItem::drawSequenceAndSpeedArrows(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;

    p->save();
    const double pulse = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 3.0);

    // 1. Curved Top Arcade Bonus Multiplier Jewel Arc (2X - 3X - 4X - 6X - 8X)
    //    curving gracefully right beneath the F-L-X lanes (always unobstructed!).
    {
        const int mults[5] = {2, 3, 4, 6, 8};
        const double anglesDeg[5] = {112.0, 101.0, 90.0, 79.0, 68.0};
        const int curMult = m_backend->bonusMultiplier();
        for (int i = 0; i < 5; ++i) {
            const double rad = anglesDeg[i] * M_PI / 180.0;
            const QPointF pt(255.0 + std::cos(rad) * 144.0, 42.0 + std::sin(rad) * 144.0);
            const bool active = curMult >= mults[i];
            const QColor col = (i >= 3) ? QColor("#FF9500") : (i >= 1 ? accent : cyan);
            drawCircleInsert(p, pt, 8.8, col, active ? 1.0 : 0.16, QString("%1X").arg(mults[i]));
        }
    }

    // 2. Time Circuit 3-Step Sequence Bar (1 ORB -> 2 RAMP -> 3 WARP) cleanly below speedometer!
    {
        const int step = m_backend->sequenceStep(); // 0=Orbit, 1=CyberRamp, 2=PortalRamp
        const QString labels[3] = {QStringLiteral("1 ORB"), QStringLiteral("2 RAMP"), QStringLiteral("3 WARP")};
        const double startX = 152.0;
        const double y = 782.0;
        const double w = 56.0;
        const double h = 15.0;
        const double gap = 16.0;

        for (int i = 0; i < 3; ++i) {
            const QRectF r(startX + i * (w + gap), y, w, h);
            const bool completed = (i < step);
            const bool activeTarget = (i == step);
            const double lit = completed ? 1.0 : (activeTarget ? (0.40 + 0.55 * pulse) : 0.12);
            const QColor col = completed ? accent : (activeTarget ? cyan : QColor("#5c6d8a"));
            drawPillInsert(p, r, col, lit, labels[i]);

            // Glowing mini sequence arrow between step pills!
            if (i < 2) {
                const double ax = r.right() + gap * 0.5;
                const double ay = y + h * 0.5;
                const QPointF ap = m_affine3D ? project3D(ax, ay, 0.0, true) : QPointF(ax, ay);
                const double as = m_affine3D ? perspectiveScale3D(ay, 0.0, true) : 1.0;
                QPolygonF tri;
                tri << QPointF(ap.x() + 4.5 * as, ap.y())
                    << QPointF(ap.x() - 3.0 * as, ap.y() - 4.0 * as)
                    << QPointF(ap.x() - 3.0 * as, ap.y() + 4.0 * as);
                p->setBrush(completed ? accent : QColor(120, 145, 180, 140));
                p->setPen(Qt::NoPen);
                p->drawPolygon(tri);
            }
        }

        // Animated glowing directional SEQUENCE beacon chevron pointing right into the active next shot!
        if (step >= 0 && step <= 2) {
            const QPointF beaconPos[3] = {{64.0, 326.0}, {154.0, 352.0}, {374.0, 444.0}};
            const double beaconAng[3] = {-12.0, -62.0, 18.0};
            const double bounce = (step > 0 ? 4.0 : 2.5) * std::sin(m_backend->fluxPulse() * 4.5);
            const double rad = (beaconAng[step] - 90.0) * M_PI / 180.0;
            const QPointF pos = beaconPos[step] + QPointF(std::cos(rad) * bounce, std::sin(rad) * bounce);
            const QColor bCol = (step == 0) ? cyan : QColor("#FF9500");
            const double bLit = (step > 0) ? (0.65 + 0.35 * pulse) : (0.35 + 0.45 * pulse);
            drawArrowInsert(p, pos, beaconAng[step], step > 0 ? 11.5 : 8.5, bCol, bLit);
        }
    }

    // 3. Animated Speed-Reward Arrow Callout rising at the clocked channel mouth!
    const double speedTimer = m_backend->speedArrowTimer();
    const int ch = m_backend->lastSpeedChannel();
    if (speedTimer > 0.01 && ch >= 0 && ch <= 2) {
        const double fade = qBound(0.0, speedTimer / 0.55, 1.0);
        const double rise = (2.6 - speedTimer) * 9.0;
        const QPointF anchors[3] = {{116.0, 210.0}, {168.0, 332.0}, {356.0, 322.0}};
        const QPointF pos(anchors[ch].x(), anchors[ch].y() - rise);
        const int mph = m_backend->lastShotMph();
        const QColor spdCol = mph >= 88 ? QColor("#FF6B00") : (mph >= 60 ? accent : cyan);

        p->save();
        if (m_affine3D) {
            const QPointF pr = project3D(pos.x(), pos.y(), 0.0, true);
            const double s = perspectiveScale3D(pos.y(), 0.0, true);
            p->translate(pr);
            p->scale(s, s * 0.9945);
            p->translate(-pos);
        }
        p->setOpacity(fade);
        // Triple rising glowing speed arrows above the speed badge!
        for (int a = 0; a < 3; ++a) {
            const double ay = pos.y() - 16.0 - a * 5.5;
            QPolygonF chev;
            chev << QPointF(pos.x(), ay - 4.0)
                 << QPointF(pos.x() + 7.0, ay + 2.0)
                 << QPointF(pos.x() + 4.0, ay + 2.0)
                 << QPointF(pos.x(), ay - 1.5)
                 << QPointF(pos.x() - 4.0, ay + 2.0)
                 << QPointF(pos.x() - 7.0, ay + 2.0);
            QColor c = spdCol;
            c.setAlphaF(0.45 + 0.55 * ((a == 2 || mph >= 88) ? 1.0 : 0.7));
            p->setBrush(c);
            p->setPen(Qt::NoPen);
            p->drawPolygon(chev);
        }

        const QRectF badge(pos.x() - 48.0, pos.y() - 10.0, 96.0, 20.0);
        p->setBrush(QColor(8, 12, 20, 225));
        p->setPen(QPen(spdCol, 1.6));
        p->drawRoundedRect(badge, 4.0, 4.0);

        QFont sf("monospace");
        sf.setPixelSize(9);
        sf.setBold(true);
        p->setFont(sf);
        p->setPen(spdCol.lighter(120));
        p->drawText(badge, Qt::AlignCenter,
                    QString("%1 MPH +%2K").arg(mph).arg(m_backend->lastSpeedBonus() / 1000));
        p->restore();
    }

    p->restore();
}

void PlayfieldItem::drawRampDynamic(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const double glow = m_backend->physics().rampGlow();
    const bool chapterHighlight = (m_backend->storyChapter() == 1 || m_backend->storyChapter() == 4 ||
                                   (m_backend->storyChapter() == 5 && m_backend->multiballActive()));
    const int streak = m_backend->cyberRampStreak();
    const double wave = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 2.6);

    // 3 sequential glowing 1-2-3 polycarbonate chevron lenses leading into
    // the riveted Cybertruck Ramp flap — positioned cleanly left of the hero portrait!
    const QPointF pts[3] = {{138.0, 360.0}, {121.0, 370.0}, {104.0, 380.0}};
    for (int i = 0; i < 3; ++i) {
        const bool earned = (i < streak);
        const bool nextTarget = (i == streak);
        const double lit = earned ? 1.0
                                  : std::max(glow, nextTarget ? (0.35 + 0.60 * wave)
                                                              : (chapterHighlight ? 0.22 : 0.10));
        const QColor col = earned ? accent : (chapterHighlight ? accent : cyan);
        drawArrowInsert(p, pts[i], -62.0, 9.2, col, lit, QString::number(i + 1));
    }
}

void PlayfieldItem::drawPortalRampDynamic(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const double glow = m_backend->physics().portalRampGlow();
    const double pulse = 0.4 + 0.45 * std::sin(m_backend->fluxPulse() * 2.4);
    const double lit = std::max(glow, pulse);
    const QColor portalCol = m_backend->timeEra() == "1955" ? QColor("#FF9500") : cyan;
    const int streak = m_backend->portalRampStreak();
    const double wave = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 2.6 + 1.1);

    p->save();
    const QPointF vortex(386.0, 102.0);
    QRadialGradient vg(vortex, 32.0);
    QColor v0 = portalCol;
    v0.setAlphaF(0.32 + 0.42 * lit);
    vg.setColorAt(0.0, v0);
    vg.setColorAt(1.0, Qt::transparent);
    p->setBrush(vg);
    p->setPen(Qt::NoPen);
    p->drawEllipse(vortex, 32.0, 32.0);

    p->save();
    p->translate(vortex);
    p->rotate(m_backend->fluxPulse() * 57.3);
    QColor ringCol = portalCol;
    ringCol.setAlpha(155);
    p->setPen(QPen(ringCol, 2.2, Qt::SolidLine, Qt::RoundCap));
    p->setBrush(Qt::NoBrush);
    p->drawArc(QRectF(-21, -21, 42, 42), 0, 120 * 16);
    p->drawArc(QRectF(-21, -21, 42, 42), 180 * 16, 120 * 16);
    QColor innerArc = accent;
    innerArc.setAlpha(185);
    p->setPen(QPen(innerArc, 1.8, Qt::SolidLine, Qt::RoundCap));
    p->drawArc(QRectF(-14, -14, 28, 28), 60 * 16, 110 * 16);
    p->drawArc(QRectF(-14, -14, 28, 28), 240 * 16, 110 * 16);
    p->restore();

    // Recessed circular jewel lens inside the vortex showing destination era.
    const QString nextEraCode = (m_backend->timeEra() == "1985") ? QStringLiteral("55")
                              : (m_backend->timeEra() == "1955") ? QStringLiteral("2K")
                                                                 : QStringLiteral("85");
    drawCircleInsert(p, vortex, 12.0, portalCol, 0.55 + 0.45 * glow, nextEraCode);
    p->restore();

    // 3 sequential glowing 1-2-3 polycarbonate chevron lenses leading cleanly up
    // to the riveted Time Portal Ramp flap + overhead WARP illuminated arch pill!
    const QPointF pts[3] = {{398.0, 428.0}, {408.0, 401.0}, {418.0, 375.0}};
    for (int i = 0; i < 3; ++i) {
        const bool earned = (i < streak);
        const bool nextTarget = (i == streak);
        const double aLit = earned ? 1.0 : std::max(glow, nextTarget ? (0.38 + 0.58 * wave) : 0.14);
        drawArrowInsert(p, pts[i], 18.0, 9.5, earned ? accent : portalCol, aLit, QString::number(i + 1));
    }
    drawPillInsert(p, QRectF(392.0, 326.0, 56.0, 14.0), portalCol, lit * 0.90, QStringLiteral("WARP"));
    // Subtle glowing cyan chevron marking the shootable Right Orbit Reverse-Loop lane beside WARP!
    drawArrowInsert(p, {368.0, 338.0}, 16.0, 8.5, cyan, 0.30 + 0.50 * wave);
}

void PlayfieldItem::drawSpinner(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const auto &sp = m_backend->physics().spinner();
    const QPointF mid = (sp.a + sp.b) * 0.5;
    const double dx = sp.b.x() - sp.a.x();
    const double dy = sp.b.y() - sp.a.y();
    const double angleDeg = std::atan2(dy, dx) * 180.0 / M_PI;
    const double halfW = std::hypot(dx, dy) * 0.5;

    p->save();
    p->translate(mid);
    p->rotate(angleDeg);
    p->setPen(QPen(QColor("#8ea2bd"), 2.0));
    p->drawLine(QPointF(-halfW, 0.0), QPointF(halfW, 0.0));

    const double projH = std::max(2.0, std::abs(std::cos(sp.angle)) * 11.0);
    QColor bladeCol = sp.flash > 0.1 ? QColor("#FFFFFF") : (sp.angularVel > 5.0 ? cyan : QColor("#b8c7dc"));
    p->setBrush(bladeCol);
    p->setPen(QPen(sp.flash > 0.1 ? accent : QColor("#eef4ff"), 1.2));
    p->drawRoundedRect(QRectF(-halfW + 3.0, -projH, (halfW - 3.0) * 2.0, projH * 2.0), 2.0, 2.0);
    if (projH > 4.5) {
        p->setPen(QPen(accent, 1.5));
        p->drawLine(QPointF(-halfW + 6.0, 0.0), QPointF(halfW - 6.0, 0.0));
    }
    p->restore();

    drawChromePost(p, sp.a, 4.5, accent);
    drawChromePost(p, sp.b, 4.5, accent);
    drawPillInsert(p, QRectF(mid.x() - 28.0, mid.y() + 14.0, 56.0, 14.0), cyan,
                   sp.angularVel > 2.0 ? 0.95 : 0.30, QStringLiteral("SPIN"));
}

void PlayfieldItem::drawFlipper(QPainter *p, const Flipper &f, const QColor &accent) const {
    p->save();
    p->translate(f.pivot);
    p->rotate(f.angle * 180.0 / M_PI);

    const double r0 = f.baseRadius;
    const double r1 = f.tipRadius;
    const double len = f.length;

    QPainterPath body;
    body.moveTo(0.0, -r0);
    body.lineTo(len, -r1);
    body.arcTo(QRectF(len - r1, -r1, r1 * 2.0, r1 * 2.0), 90.0, -180.0);
    body.lineTo(0.0, r0);
    body.arcTo(QRectF(-r0, -r0, r0 * 2.0, r0 * 2.0), -90.0, -180.0);
    body.closeSubpath();

    p->save();
    p->translate(2.0, 3.0);
    p->setBrush(QColor(0, 0, 0, 125));
    p->setPen(Qt::NoPen);
    p->drawPath(body);
    p->restore();

    // Thick molded vulcanized rubber flipper sleeve wrapping the bat!
    QLinearGradient rubGrad(0.0, -r0, 0.0, r0);
    const QColor rubCol = f.pressed ? accent.lighter(125) : accent;
    rubGrad.setColorAt(0.0, rubCol.lighter(118));
    rubGrad.setColorAt(0.45, rubCol);
    rubGrad.setColorAt(1.0, rubCol.darker(145));
    p->setBrush(rubGrad);
    p->setPen(QPen(QColor("#0a0e16"), 1.6));
    p->drawPath(body);

    // Glossy molded rubber edge sheen along the thick outer band.
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(255, 255, 255, 195), 1.3));
    p->drawPath(body);

    // Sleek dark-nylon molded inner flipper bat seated inside the thick rubber band!
    const double ir0 = r0 * 0.56;
    const double ir1 = r1 * 0.42;
    QPainterPath core;
    core.moveTo(0.0, -ir0);
    core.lineTo(len - 4.0, -ir1);
    core.arcTo(QRectF(len - 4.0 - ir1, -ir1, ir1 * 2.0, ir1 * 2.0), 90.0, -180.0);
    core.lineTo(0.0, ir0);
    core.arcTo(QRectF(-ir0, -ir0, ir0 * 2.0, ir0 * 2.0), -90.0, -180.0);
    core.closeSubpath();

    p->setBrush(QColor("#141925"));
    p->setPen(QPen(QColor("#2c374c"), 1.0));
    p->drawPath(core);

    p->setBrush(QColor("#dce6f5"));
    p->setPen(QPen(QColor("#0a0c12"), 1.2));
    p->drawEllipse(QPointF(0.0, 0.0), 5.2, 5.2);
    p->restore();
}

void PlayfieldItem::drawBall(QPainter *p, const PinballBall &b, const QColor &accent) const {
    p->save();
    if (b.trail.size() >= 2) {
        for (int i = 1; i < b.trail.size(); ++i) {
            const double alpha = (1.0 - static_cast<double>(i) / b.trail.size()) * (b.onRamp ? 0.55 : 0.28);
            QColor tc = b.onRamp ? accent : QColor("#7CE8FF");
            tc.setAlphaF(alpha);
            p->setPen(QPen(tc, b.radius * (1.2 - 0.8 * i / b.trail.size()), Qt::SolidLine, Qt::RoundCap));
            p->drawLine(b.trail[i - 1], b.trail[i]);
        }
    }

    p->setBrush(QColor(0, 0, 0, b.onRamp ? 95 : 135));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(b.x + (b.onRamp ? 6.0 : 2.5), b.y + (b.onRamp ? 8.0 : 3.5)), b.radius, b.radius);

    QRadialGradient sphere(b.x - b.radius * 0.35, b.y - b.radius * 0.35, b.radius * 1.45);
    sphere.setColorAt(0.0, QColor("#FFFFFF"));
    sphere.setColorAt(0.35, QColor("#CFD9E8"));
    sphere.setColorAt(0.75, QColor("#536075"));
    sphere.setColorAt(1.0, accent.darker(175));
    p->setBrush(sphere);
    p->setPen(QPen(QColor("#FFFFFF"), 0.8));
    p->drawEllipse(QPointF(b.x, b.y), b.radius, b.radius);
    p->restore();
}

void PlayfieldItem::drawLightningOverlay(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;

    const double flash = m_backend->lightningFlash();
    const double tj = m_backend->timeJumpFlash();
    if (flash <= 0.01 && tj <= 0.01)
        return;

    p->save();
    if (tj > 0.01) {
        QColor wash = accent;
        wash.setAlphaF(0.22 * tj);
        p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), wash);
    }

    if (flash > 0.01) {
        QColor bg = cyan;
        bg.setAlphaF(0.24 * flash);
        p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), bg);

        QVector<QPointF> bolt = {
            {114.0, 22.0}, {132.0, 88.0}, {104.0, 146.0}, {140.0, 204.0},
            {114.0, 246.0}, {182.0, 355.0}, {158.0, 398.0}, {252.0, 488.0},
        };
        QColor outer = cyan;
        outer.setAlphaF(0.85 * flash);
        p->setPen(QPen(outer, 9.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (int i = 1; i < bolt.size(); ++i)
            p->drawLine(bolt[i - 1], bolt[i]);

        QColor core = QColor("#FFFFFF");
        core.setAlphaF(flash);
        p->setPen(QPen(core, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (int i = 1; i < bolt.size(); ++i)
            p->drawLine(bolt[i - 1], bolt[i]);
    }
    p->restore();
}

void PlayfieldItem::drawFlipper3D(QPainter *p, const Flipper &f, const QColor &accent) const {
    // Fast affine 3D extruded flipper (zero TxProject software fallback!):
    // 1) Dark extruded base silhouette at z = 4
    // 2) Full detailed molded rubber & nylon flipper bat at z = 12
    const double r0 = f.baseRadius;
    const double r1 = f.tipRadius;
    const double len = f.length;

    QPainterPath body;
    body.moveTo(0.0, -r0);
    body.lineTo(len, -r1);
    body.arcTo(QRectF(len - r1, -r1, r1 * 2.0, r1 * 2.0), 90.0, -180.0);
    body.lineTo(0.0, r0);
    body.arcTo(QRectF(-r0, -r0, r0 * 2.0, r0 * 2.0), -90.0, -180.0);
    body.closeSubpath();

    // Base shadow + dark 3D vertical extrusion skirt at z = 4.
    {
        const QPointF pBase = project3D(f.pivot.x(), f.pivot.y(), 4.0, true);
        const double sBase = perspectiveScale3D(f.pivot.y(), 4.0, true);
        p->save();
        p->translate(pBase);
        p->scale(sBase, sBase * 0.9945);
        p->rotate(f.angle * 180.0 / M_PI);
        p->save();
        p->translate(2.0, 3.5);
        p->setBrush(QColor(0, 0, 0, 125));
        p->setPen(Qt::NoPen);
        p->drawPath(body);
        p->restore();
        p->setBrush(accent.darker(185));
        p->setPen(QPen(QColor("#0a0e16"), 1.4));
        p->drawPath(body);
        p->restore();
    }

    // Crisp raised top flipper cap at z = 12 (drawFlipper translates +pivot & rotates once).
    {
        const QPointF pTop = project3D(f.pivot.x(), f.pivot.y(), 12.0, true);
        const double sTop = perspectiveScale3D(f.pivot.y(), 12.0, true);
        p->save();
        p->translate(pTop);
        p->scale(sTop, sTop * 0.9945);
        p->translate(-f.pivot);
        drawFlipper(p, f, accent);
        p->restore();
    }
}

void PlayfieldItem::drawSlingshotFlash3D(QPainter *p, QPointF p0, QPointF p1, QPointF p2,
                                         const QColor &accent, double flash) const {
    if (flash <= 0.02)
        return;
    const QPointF q0 = project3D(p0.x(), p0.y(), 15.0, true);
    const QPointF q1 = project3D(p1.x(), p1.y(), 15.0, true);
    const QPointF q2 = project3D(p2.x(), p2.y(), 15.0, true);
    QPolygonF tri;
    tri << q0 << q1 << q2;
    p->save();
    QColor fill = accent;
    fill.setAlphaF(0.45 * flash);
    p->setBrush(fill);
    p->setPen(QPen(QColor(255, 255, 255, static_cast<int>(230 * flash)), 4.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPolygon(tri);
    p->restore();
}

quint64 PlayfieldItem::computeDeckStateHash() const {
    if (!m_backend)
        return 0;
    const auto &phys = m_backend->physics();
    quint64 h = 14695981039346656037ULL;
    auto mix = [&](quint64 v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(static_cast<quint64>(m_backend->speedMph()));
    mix(static_cast<quint64>(m_backend->storyChapter()));
    mix(static_cast<quint64>(m_backend->storyLoop()));
    mix(static_cast<quint64>(m_backend->storyProgress()));
    mix(static_cast<quint64>(m_backend->multiballActive() ? 1 : 0));
    mix(static_cast<quint64>(m_backend->ballSaveActive() ? 1 : 0));
    mix(static_cast<quint64>(m_backend->extraBalls()));
    mix(static_cast<quint64>(m_backend->hurryUpActive() ? 1 : 0));
    mix(static_cast<quint64>(m_backend->hurryUpTarget()));
    mix(static_cast<quint64>(m_backend->sequenceStep()));
    mix(static_cast<quint64>(m_backend->orbitStreak()));
    mix(static_cast<quint64>(m_backend->cyberRampStreak()));
    mix(static_cast<quint64>(m_backend->portalRampStreak()));
    mix(static_cast<quint64>(m_backend->bonusMultiplier()));
    mix(static_cast<quint64>(m_backend->scientistMeetingActive() ? 1 : 0));
    mix(static_cast<quint64>(phys.kickbackLit() ? 1 : 0));
    mix(static_cast<quint64>(m_backend->speedArrowTimer() > 0.01 ? 1 : 0));
    mix(static_cast<quint64>(phys.topArchChaseTimer() > 0.01 ? 1 : 0));
    quint64 bits = 0;
    int bit = 0;
    for (const auto &r : phys.rollovers())
        bits |= (r.lit ? (1ULL << bit) : 0ULL), ++bit;
    for (const auto &d : phys.dropTargets())
        bits |= (d.dropped ? (1ULL << bit) : 0ULL), ++bit;
    for (const auto &s : phys.standupTargets())
        bits |= (s.lit ? (1ULL << bit) : 0ULL), ++bit;
    for (const auto &b : phys.balls()) {
        if (!b.inPlungerLane && !b.onRamp && b.x > 375.0 && b.y > 335.0 && b.y < 515.0) {
            bits |= (1ULL << 30);
            break;
        }
    }
    mix(bits);
    return h;
}

void PlayfieldItem::paintDeckLedsLayer(QPainter *p, double scaleX, double scaleY, double offsetX, double offsetY,
                                       const QColor &accent, const QColor &cyan, bool view3D) const {
    if (!m_backend)
        return;
    const auto &phys = m_backend->physics();

    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->translate(offsetX, offsetY);
    p->scale(scaleX, scaleY);

    auto withDeckAnchor = [&](QPointF anchor, auto &&fn) {
        p->save();
        const bool prev = m_affine3D;
        m_affine3D = false;
        if (view3D) {
            const QPointF pr = project3D(anchor.x(), anchor.y(), 0.0, true);
            const double s = perspectiveScale3D(anchor.y(), 0.0, true);
            p->translate(pr);
            p->scale(s, s * 0.9945);
            p->translate(-anchor);
        }
        fn();
        m_affine3D = prev;
        p->restore();
    };

    m_affine3D = view3D;

    // Animated Bidirectional Top-Arch Orbit Chase LEDs (7 jewel inserts curving over the upper dome)!
    {
        const double chaseTimer = phys.topArchChaseTimer();
        const int chaseDir = phys.topArchChaseDir();
        const double phase = m_backend->fluxPulse() * (chaseTimer > 0.01 ? 5.2 : 1.2);
        for (int i = 0; i < 7; ++i) {
            const double deg = -152.0 + i * (124.0 / 6.0);
            const double rad = deg * M_PI / 180.0;
            const QPointF pt(271.0 + std::cos(rad) * 224.0, 240.0 + std::sin(rad) * 192.0);
            double lit = 0.16;
            QColor ledCol = (i % 2 == 0) ? cyan : accent;
            if (chaseTimer > 0.01) {
                const double waveIdx = std::fmod(chaseDir > 0 ? phase * 2.2 : (7.0 - std::fmod(phase * 2.2, 7.0)), 7.0);
                double d = std::abs(static_cast<double>(i) - waveIdx);
                d = std::min(d, 7.0 - d);
                lit = qBound(0.18, 1.0 - d * 0.42, 1.0);
                ledCol = (chaseDir > 0) ? accent : cyan;
            } else if (m_backend->multiballActive()) {
                lit = 0.35 + 0.65 * (0.5 + 0.5 * std::sin(phase * 3.0 + i * 0.9));
            } else {
                lit = 0.14 + 0.16 * (0.5 + 0.5 * std::sin(phase + i * 0.85));
            }
            drawCircleInsert(p, pt, 6.2, ledCol, lit);
        }
    }

    withDeckAnchor({252.0, 488.0}, [&] { drawFluxCore(p, accent, cyan); });
    withDeckAnchor({252.0, 745.0}, [&] { drawCybertruckOverlay(p, accent, cyan, m_backend->speedMph()); });
    drawSequenceAndSpeedArrows(p, accent, cyan);

    // Left Outlane Kickback & Left/Right Inlane glowing polycarbonate lens inserts!
    drawArrowInsert(p, {36.0, 782.0}, 0.0, 11.0, accent,
                    phys.kickbackLit() ? (0.65 + 0.35 * std::sin(m_backend->fluxPulse() * 2.5)) : phys.kickbackFlash());
    drawCircleInsert(p, {73.0, 766.0}, 10.5, accent, std::max(0.22, phys.leftInlaneFlash()));
    drawCircleInsert(p, {431.0, 766.0}, 10.5, accent, std::max(0.22, phys.rightInlaneFlash()));

    // Left Orbit Speed-Trap progressive 1-2-3 arrow lens inserts + bright F-L-X entry signposts!
    const double orbitWave = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 2.6);
    const int orbitStreak = m_backend->orbitStreak();
    const QPointF orbitPts[3] = {{58.0, 306.0}, {52.0, 274.0}, {54.0, 242.0}};
    const double orbitAngles[3] = {-8.0, 2.0, 15.0};
    for (int i = 0; i < 3; ++i) {
        const bool earned = (i < orbitStreak);
        const bool nextTarget = (i == orbitStreak);
        const double lit = earned ? 1.0 : (nextTarget ? (0.35 + 0.60 * orbitWave) : 0.14);
        drawArrowInsert(p, orbitPts[i], orbitAngles[i], 9.2, earned ? accent : cyan, lit, QString::number(i + 1));
    }

    // Clear animated F-L-X Highway Signpost Arrows:
    {
        const double flxWave0 = 0.35 + 0.65 * (0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 3.0));
        const double flxWave1 = 0.35 + 0.65 * (0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 3.0 - 1.1));
        drawArrowInsert(p, {44.0, 456.0}, -3.0, 9.6, cyan, flxWave0);
        drawArrowInsert(p, {42.0, 392.0}, -2.0, 9.6, cyan, flxWave1);
        drawPillInsert(p, QRectF(23.0, 469.0, 42.0, 13.0), cyan, flxWave0 * 0.9, QStringLiteral("F-L-X"));

        drawArrowInsert(p, {274.0, 442.0}, 0.0, 9.0, accent, flxWave0);
        drawArrowInsert(p, {274.0, 384.0}, 0.0, 9.4, cyan, flxWave1);

        bool ballNearUpper = false;
        for (const auto &b : phys.balls()) {
            if (!b.inPlungerLane && !b.onRamp && b.x > 375.0 && b.y > 335.0 && b.y < 515.0) {
                ballNearUpper = true;
                break;
            }
        }
        const double loopLit = ballNearUpper ? 1.0 : (0.32 + 0.50 * flxWave0);
        drawArrowInsert(p, {88.0, 316.0}, -54.0, 9.2, cyan, loopLit);
        drawPillInsert(p, QRectF(72.0, 297.0, 40.0, 11.5), cyan, loopLit * 0.85, QStringLiteral("LOOP"));
    }

    // 88 MPH Lightning Hurry-Up flush-mounted polycarbonate ring inserts built directly into the playfield wood!
    {
        const bool hurryOn = m_backend->hurryUpActive();
        const int hurryTgt = m_backend->hurryUpTarget();
        const double hp = hurryOn ? (0.55 + 0.45 * std::sin(m_backend->fluxPulse() * 5.0)) : 0.0;

        auto drawTableRingInsert = [&](QPointF center, double innerR, double outerR, bool active) {
            withDeckAnchor(center, [&] {
                p->save();
                const double midR = 0.5 * (innerR + outerR);
                const double ringW = outerR - innerR;

                if (active) {
                    QRadialGradient spill(center, outerR * 1.65);
                    spill.setColorAt(0.0, Qt::transparent);
                    spill.setColorAt(innerR / (outerR * 1.65), QColor(255, 118, 0, static_cast<int>(115 * hp)));
                    spill.setColorAt(outerR / (outerR * 1.65), QColor(255, 100, 0, static_cast<int>(85 * hp)));
                    spill.setColorAt(1.0, Qt::transparent);
                    p->setBrush(spill);
                    p->setPen(Qt::NoPen);
                    p->drawEllipse(center, outerR * 1.65, outerR * 1.65);
                }

                p->setBrush(Qt::NoBrush);
                p->setPen(QPen(QColor("#05070b"), ringW + 3.2));
                p->drawEllipse(center, midR, midR);

                if (active) {
                    QRadialGradient ringGrad(center, outerR);
                    const double stopIn = qBound(0.0, innerR / outerR, 0.95);
                    const double stopMid = qBound(stopIn + 0.02, midR / outerR, 0.98);
                    ringGrad.setColorAt(stopIn, QColor(215, 78, 0, 235));
                    ringGrad.setColorAt(stopMid, QColor(255, static_cast<int>(170 + 65 * hp), static_cast<int>(55 + 95 * hp), 250));
                    ringGrad.setColorAt(1.0, QColor(195, 68, 0, 235));
                    p->setPen(QPen(QBrush(ringGrad), ringW));
                } else {
                    p->setPen(QPen(QColor(46, 26, 12, 205), ringW));
                }
                p->drawEllipse(center, midR, midR);

                p->setPen(QPen(QColor(10, 12, 18, active ? 130 : 185), 1.25));
                for (int i = 0; i < 8; ++i) {
                    const double a = (i * 45.0 + 22.5) * M_PI / 180.0;
                    p->drawLine(QPointF(center.x() + std::cos(a) * (innerR - 0.5),
                                        center.y() + std::sin(a) * (innerR - 0.5)),
                                QPointF(center.x() + std::cos(a) * (outerR + 0.5),
                                        center.y() + std::sin(a) * (outerR + 0.5)));
                }

                p->setPen(QPen(active ? QColor(255, 225, 165, static_cast<int>(130 + 90 * hp))
                                      : QColor(125, 78, 36, 95), 0.9));
                p->drawEllipse(center, outerR - 0.5, outerR - 0.5);
                p->drawEllipse(center, innerR + 0.5, innerR + 0.5);

                p->setPen(QPen(QColor(255, 255, 255, active ? static_cast<int>(95 + 70 * hp) : 34),
                               1.3, Qt::SolidLine, Qt::RoundCap));
                p->drawArc(QRectF(center.x() - midR, center.y() - midR, midR * 2.0, midR * 2.0),
                           40 * 16, 100 * 16);

                if (active) {
                    const QPointF pillPos = (hurryTgt == 1)
                                                ? QPointF(center.x() + 12.0, center.y() - outerR - 14.0)
                                                : QPointF(center.x() + 48.0, center.y() - 6.0);
                    drawPillInsert(p, QRectF(pillPos.x() - 32.0, pillPos.y() - 6.25, 64.0, 12.5),
                                   QColor("#FF7A00"), 0.72 + 0.28 * hp, QStringLiteral("HURRY UP"));
                }
                p->restore();
            });
        };

        drawTableRingInsert(phys.saucerCenter(), phys.saucerRadius() + 1.5, phys.saucerRadius() + 7.5,
                            hurryOn && hurryTgt == 1);
        drawTableRingInsert({108.0, 380.0}, 19.5, 25.5, hurryOn && hurryTgt == 0);
    }

    // Top F-L-X Rollover backlit jewel lens inserts!
    for (const auto &lane : phys.rollovers())
        drawCircleInsert(p, lane.center, 15.0, accent, lane.lit ? 1.0 : (0.15 + lane.flash * 0.8), lane.label);

    // Clock Tower Saucer (10:04 illuminated dial + CLOCK pill insert).
    {
        const QPointF sc = phys.saucerCenter();
        const double sr = phys.saucerRadius();
        const bool urgent = (m_backend->storyChapter() == 5 && !m_backend->multiballActive()) ||
                            m_backend->superJackpotLit();
        const double pulse = urgent ? (0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 3.8)) : phys.saucerGlow();

        withDeckAnchor(sc, [&] {
            if (pulse > 0.02 || urgent) {
                QRadialGradient sg(sc, sr * 1.9);
                QColor scCol = urgent ? cyan : accent;
                scCol.setAlphaF(0.25 + 0.55 * pulse);
                sg.setColorAt(0.0, scCol);
                sg.setColorAt(1.0, Qt::transparent);
                p->setBrush(sg);
                p->setPen(Qt::NoPen);
                p->drawEllipse(sc, sr * 1.9, sr * 1.9);
            }

            p->setBrush(QColor("#0a0c12"));
            p->setPen(QPen(urgent ? cyan : accent, 2.5));
            p->drawEllipse(sc, sr, sr);

            p->setPen(QPen(QColor("#ffffff"), 2.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(sc, QPointF(sc.x() - 7.0, sc.y() - 5.0));
            p->drawLine(sc, QPointF(sc.x() + 4.0, sc.y() - 10.0));

            drawPillInsert(p, QRectF(sc.x() - 32.0, sc.y() + sr + 6.0, 64.0, 14.0),
                           urgent ? cyan : accent, urgent ? (0.5 + 0.5 * pulse) : (0.28 + phys.saucerGlow() * 0.7),
                           m_backend->superJackpotLit() ? QStringLiteral("SUPER JP") : QStringLiteral("CLOCK"));
        });
    }

    // Scientist Meeting Hole ("DOC LAB").
    {
        const QPointF hc = phys.scientistHoleCenter();
        const double hr = phys.scientistHoleRadius();
        const bool meeting = m_backend->scientistMeetingActive();
        const double pulse = meeting ? (0.65 + 0.35 * std::sin(m_backend->fluxPulse() * 4.0))
                                     : std::max(0.28 + 0.20 * std::sin(m_backend->fluxPulse() * 2.2), phys.scientistGlow());

        withDeckAnchor(hc, [&] {
            QRadialGradient hg(hc, hr * 1.95);
            QColor hCol = meeting ? accent : cyan;
            hCol.setAlphaF(0.22 + 0.58 * pulse);
            hg.setColorAt(0.0, hCol);
            hg.setColorAt(1.0, Qt::transparent);
            p->setBrush(hg);
            p->setPen(Qt::NoPen);
            p->drawEllipse(hc, hr * 1.95, hr * 1.95);

            p->setBrush(QColor("#070a11"));
            p->setPen(QPen(meeting ? accent : cyan, 2.6));
            p->drawEllipse(hc, hr, hr);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(QColor("#d5e5f7"), 1.0));
            p->drawEllipse(hc, hr - 2.2, hr - 2.2);

            p->setBrush(meeting ? accent : cyan);
            p->setPen(QPen(QColor("#ffffff"), 1.0));
            p->drawEllipse(QPointF(hc.x() - 4.8, hc.y() - 0.5), 3.6, 3.2);
            p->drawEllipse(QPointF(hc.x() + 4.8, hc.y() - 0.5), 3.6, 3.2);
            p->setPen(QPen(QColor("#dce8f8"), 1.4));
            p->drawLine(QPointF(hc.x() - 1.2, hc.y() - 0.5), QPointF(hc.x() + 1.2, hc.y() - 0.5));

            drawArrowInsert(p, {hc.x() - 34.0, hc.y() + 14.0}, 52.0, 7.5, meeting ? accent : cyan,
                            meeting ? 1.0 : (0.30 + 0.45 * pulse));

            drawPillInsert(p, QRectF(hc.x() - 31.0, hc.y() + hr + 4.0, 62.0, 13.5),
                           meeting ? accent : cyan, meeting ? 1.0 : (0.35 + 0.55 * phys.scientistGlow()),
                           QStringLiteral("DOC LAB"));
        });
    }

    // Target backlit jewel lenses flush on playfield deck.
    for (const auto &d : phys.dropTargets()) {
        const QPointF mid = (d.a + d.b) * 0.5;
        drawCircleInsert(p, {mid.x() + 20.0, mid.y()}, 9.5, accent,
                         d.dropped ? 0.08 : (0.62 + 0.38 * d.flash), d.label);
    }
    for (const auto &s : phys.standupTargets()) {
        const QPointF mid = (s.a + s.b) * 0.5;
        if (s.isUpperSector) {
            drawCircleInsert(p, {mid.x() + 5.0, mid.y() - 14.0}, 9.5, s.lit ? accent : cyan,
                             s.lit ? 1.0 : (0.28 + s.flash * 0.7), s.label);
        } else {
            drawCircleInsert(p, {mid.x() - 18.0, mid.y()}, 8.0, m_backend->storyChapter() == 3 ? cyan : accent,
                             m_backend->storyChapter() == 3 ? (0.6 + 0.4 * s.flash) : (0.2 + s.flash * 0.8));
        }
    }

    if (!view3D) {
        drawRampDynamic(p, accent, cyan);
        drawPortalRampDynamic(p, accent, cyan);
    } else {
        const double rGlow = phys.rampGlow();
        const bool chHi = (m_backend->storyChapter() == 1 || m_backend->storyChapter() == 4 ||
                           (m_backend->storyChapter() == 5 && m_backend->multiballActive()));
        const int cStreak = m_backend->cyberRampStreak();
        const double wave = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 2.6);
        const QPointF cPts[3] = {{138.0, 360.0}, {121.0, 370.0}, {104.0, 380.0}};
        for (int i = 0; i < 3; ++i) {
            const bool earned = (i < cStreak);
            const bool nextT = (i == cStreak);
            const double lit = earned ? 1.0 : std::max(rGlow, nextT ? (0.35 + 0.60 * wave) : (chHi ? 0.22 : 0.10));
            drawArrowInsert(p, cPts[i], -62.0, 9.2, earned ? accent : (chHi ? accent : cyan), lit, QString::number(i + 1));
        }

        const double pGlow = phys.portalRampGlow();
        const double pPulse = 0.4 + 0.45 * std::sin(m_backend->fluxPulse() * 2.4);
        const QColor portalCol = m_backend->timeEra() == "1955" ? QColor("#FF9500") : cyan;
        const int pStreak = m_backend->portalRampStreak();
        const double pWave = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 2.6 + 1.1);
        const QPointF pPts[3] = {{398.0, 428.0}, {408.0, 401.0}, {418.0, 375.0}};
        for (int i = 0; i < 3; ++i) {
            const bool earned = (i < pStreak);
            const bool nextT = (i == pStreak);
            const double aLit = earned ? 1.0 : std::max(pGlow, nextT ? (0.38 + 0.58 * pWave) : 0.14);
            drawArrowInsert(p, pPts[i], 18.0, 9.5, earned ? accent : portalCol, aLit, QString::number(i + 1));
        }
        drawPillInsert(p, QRectF(392.0, 326.0, 56.0, 14.0), portalCol, std::max(pGlow, pPulse) * 0.90, QStringLiteral("WARP"));
        drawArrowInsert(p, {368.0, 338.0}, 16.0, 8.5, cyan, 0.30 + 0.50 * pWave);
        const QString nextEraCode = (m_backend->timeEra() == "1985") ? QStringLiteral("55")
                                  : (m_backend->timeEra() == "1955") ? QStringLiteral("2K")
                                                                     : QStringLiteral("85");
        drawCircleInsert(p, {386.0, 102.0}, 12.0, portalCol, 0.55 + 0.45 * pGlow, nextEraCode);
    }

    m_affine3D = false;
    p->restore();
}

void PlayfieldItem::paint(QPainter *p) {
    m_paintQueued = false;
    const int w = static_cast<int>(std::round(width()));
    const int h = static_cast<int>(std::round(height()));
    if (w <= 2 || h <= 2)
        return;

    const QColor accent = m_accent.isValid() ? m_accent : QColor("#FFD60A");
    const QColor cyan("#38E8FF");
    const QString era = m_backend ? m_backend->timeEra() : QStringLiteral("1985");
    const bool view3D = m_backend ? m_backend->view3D() : true;

    // Fit entire 3D 6°-inclined cabinet (including chrome side rails & front lockbar)
    // cleanly inside the viewport with zero clipping, or exact 540x1000 in 2D mode.
    double scale = 1.0;
    double offsetX = 0.0;
    double offsetY = 0.0;
    if (view3D) {
        constexpr double minX = -26.0;
        constexpr double maxX = 566.0;
        constexpr double minY = 28.0;
        constexpr double maxY = 1026.0;
        const double spanW = maxX - minX;
        const double spanH = maxY - minY;
        scale = std::min(static_cast<double>(w) / spanW, static_cast<double>(h) / spanH);
        offsetX = (w - spanW * scale) * 0.5 - minX * scale;
        offsetY = (h - spanH * scale) * 0.5 - minY * scale;
    } else {
        scale = std::min(static_cast<double>(w) / TableMetrics::Width,
                         static_cast<double>(h) / TableMetrics::Height);
        offsetX = (w - TableMetrics::Width * scale) * 0.5;
        offsetY = (h - TableMetrics::Height * scale) * 0.5;
    }

    // Build & blit all static caches at EXACT 1:1 device pixels of the painter's backing buffer
    // (zero CPU bilinear scaling on HiDPI / 4K portrait monitors, pure SIMD memcpy for deck cache!).
    const QTransform baseTransform = p->transform();
    const double devScaleX = std::max(0.1, baseTransform.m11());
    const double devScaleY = std::max(0.1, baseTransform.m22());
    const int devW = std::max(1, static_cast<int>(std::round(w * devScaleX)));
    const int devH = std::max(1, static_cast<int>(std::round(h * devScaleY)));
    const QTransform devIdentity = QTransform::fromTranslate(baseTransform.dx(), baseTransform.dy());

    ensureStaticCache(devW, devH, scale * devScaleX, scale * devScaleY,
                      offsetX * devScaleX, offsetY * devScaleY, accent, cyan, era, view3D);

    const double shakePxX = m_backend ? m_backend->physics().shakeX() * scale : 0.0;
    const double shakePxY = m_backend ? m_backend->physics().shakeY() * scale : 0.0;
    const int shakeDevX = static_cast<int>(std::round(shakePxX * devScaleX));
    const int shakeDevY = static_cast<int>(std::round(shakePxY * devScaleY));

    if (!m_backend) {
        p->save();
        p->setTransform(devIdentity);
        p->setCompositionMode(QPainter::CompositionMode_Source);
        p->drawImage(0, 0, m_staticCache);
        p->restore();
        return;
    }

    // Refresh composed deck+LEDs cache immediately on any state change or every 48ms (~21 Hz
    // breathing LED glow), so 3 out of 4 frames skip rasterizing all 53 flush deck inserts
    // while balls, flippers, bumpers, plunger, spinner & sparks stay locked at 60-120 FPS!
    const quint64 curHash = computeDeckStateHash();
    const bool needDeckRefresh = m_deckComposedCache.isNull() ||
                                 m_deckComposedCache.size() != m_staticCache.size() ||
                                 curHash != m_deckStateHash ||
                                 !m_deckLedTimer.isValid() ||
                                 m_deckLedTimer.elapsed() >= 48;
    if (needDeckRefresh) {
        if (m_deckComposedCache.size() != m_staticCache.size())
            m_deckComposedCache = QImage(m_staticCache.size(), QImage::Format_ARGB32_Premultiplied);
        {
            QPainter dp(&m_deckComposedCache);
            dp.setCompositionMode(QPainter::CompositionMode_Source);
            dp.drawImage(0, 0, m_staticCache);
            dp.setCompositionMode(QPainter::CompositionMode_SourceOver);
            paintDeckLedsLayer(&dp, scale * devScaleX, scale * devScaleY,
                               offsetX * devScaleX, offsetY * devScaleY, accent, cyan, view3D);
        }
        m_deckStateHash = curHash;
        m_deckLedTimer.restart();
    }

    {
        p->save();
        p->setTransform(devIdentity);
        p->setCompositionMode(QPainter::CompositionMode_Source);
        if (shakeDevX != 0 || shakeDevY != 0)
            p->fillRect(QRect(0, 0, devW, devH), QColor("#090b10"));
        p->drawImage(shakeDevX, shakeDevY, m_deckComposedCache);
        p->restore();
    }

    // 2. Render full-framerate (60-120 FPS) moving hardware: Plunger, Spinner, Targets, Bumpers, Balls, Flippers!
    p->setRenderHint(QPainter::Antialiasing, true);
    p->save();
    p->translate(offsetX + shakePxX, offsetY + shakePxY);
    p->scale(scale, scale);

    const auto &phys = m_backend->physics();

    auto withDeckAnchor = [&](QPointF anchor, auto &&fn) {
        p->save();
        const bool prev = m_affine3D;
        m_affine3D = false;
        if (view3D) {
            const QPointF pr = project3D(anchor.x(), anchor.y(), 0.0, true);
            const double s = perspectiveScale3D(anchor.y(), 0.0, true);
            p->translate(pr);
            p->scale(s, s * 0.9945);
            p->translate(-anchor);
        }
        fn();
        m_affine3D = prev;
        p->restore();
    };

    p->save();
    m_affine3D = view3D;

    // Center Rubber Drain Post + Slingshots in 2D mode, plus live Spring Plunger & Flux Spinner.
    if (!view3D) {
        drawRubberSlingshot(p, {92, 694}, {92, 786}, {140, 822}, accent, phys.leftSlingshotFlash(), false);
        drawRubberSlingshot(p, {412, 694}, {412, 786}, {364, 822}, accent, phys.rightSlingshotFlash(), true);
        drawCenterPost(p, accent);
    }

    // Spring Plunger assembly in right shooter lane (tracks physical striker position).
    withDeckAnchor({TableMetrics::PlungerCenterX, 945.0}, [&] {
        const double pull = phys.plungerPull();
        const double headY = phys.plungerHeadY();
        const double cx = TableMetrics::PlungerCenterX;
        const double bushingY = 988.0;
        const double washerY = headY + 12.0;
        const double springTop = washerY + 2.5;
        const double springBot = bushingY - 2.0;
        const int coils = 11;

        p->save();
        p->setBrush(QColor(0, 0, 0, 125));
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(QRectF(cx - 8.0 + 2.0, headY + 3.0, 16.0, bushingY - headY), 4.0, 4.0);

        if (springBot > springTop + 4.0) {
            const double pitch = (springBot - springTop) / coils;
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(QColor("#2c3648"), 2.4, Qt::SolidLine, Qt::RoundCap));
            for (int i = 0; i < coils; ++i) {
                const double y0 = springTop + i * pitch;
                const double y1 = y0 + pitch * 0.5;
                p->drawLine(QPointF(cx + 8.5, y0), QPointF(cx - 8.5, y1));
            }
        }

        const QRectF rodRect(cx - 3.6, headY + 8.0, 7.2, 998.0 - (headY + 8.0));
        QLinearGradient rodGrad(rodRect.left(), 0.0, rodRect.right(), 0.0);
        rodGrad.setColorAt(0.0, QColor("#2a3548"));
        rodGrad.setColorAt(0.32, QColor("#f2f7ff"));
        rodGrad.setColorAt(0.62, QColor("#8ea4bf"));
        rodGrad.setColorAt(1.0, QColor("#1b2330"));
        p->setBrush(rodGrad);
        p->setPen(QPen(QColor("#0a0e16"), 0.8));
        p->drawRect(rodRect);

        if (springBot > springTop + 4.0) {
            const double pitch = (springBot - springTop) / coils;
            const QColor coilBody = pull > 0.75 ? QColor("#ffd470") : QColor("#b4c6dc");
            p->setBrush(Qt::NoBrush);
            for (int i = 0; i < coils; ++i) {
                const double y0 = springTop + (i + 0.5) * pitch;
                const double y1 = springTop + (i + 1.0) * pitch;
                p->setPen(QPen(QColor("#111722"), 3.6, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(QPointF(cx - 8.5, y0), QPointF(cx + 8.5, y1));
                p->setPen(QPen(coilBody, 2.2, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(QPointF(cx - 8.5, y0), QPointF(cx + 8.5, y1));
                p->setPen(QPen(QColor("#ffffff"), 0.8, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(QPointF(cx - 6.5, y0 + pitch * 0.10), QPointF(cx + 4.5, y1 - pitch * 0.14));
            }
        }

        const QRectF washer(cx - 9.5, washerY - 1.5, 19.0, 3.2);
        QLinearGradient wg(washer.left(), 0.0, washer.right(), 0.0);
        wg.setColorAt(0.0, QColor("#45546a"));
        wg.setColorAt(0.4, QColor("#eef5ff"));
        wg.setColorAt(1.0, QColor("#2a3548"));
        p->setBrush(wg);
        p->setPen(QPen(QColor("#090d14"), 0.9));
        p->drawRoundedRect(washer, 1.2, 1.2);

        QPainterPath tipPath;
        tipPath.moveTo(cx - 6.8, washerY - 1.5);
        tipPath.lineTo(cx - 5.4, headY + 3.2);
        tipPath.quadTo(cx, headY - 1.5, cx + 5.4, headY + 3.2);
        tipPath.lineTo(cx + 6.8, washerY - 1.5);
        tipPath.closeSubpath();

        QLinearGradient tipGrad(cx - 7.0, 0.0, cx + 7.0, 0.0);
        tipGrad.setColorAt(0.0, QColor("#0d1118"));
        tipGrad.setColorAt(0.35, QColor("#3e4a5e"));
        tipGrad.setColorAt(0.68, QColor("#1b2230"));
        tipGrad.setColorAt(1.0, QColor("#080a0f"));
        p->setBrush(tipGrad);
        p->setPen(QPen(pull > 0.08 ? accent : QColor("#5c6d88"), 1.0));
        p->drawPath(tipPath);

        p->setBrush(QColor(255, 255, 255, 95));
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(cx - 1.5, headY + 3.5), 2.0, 1.2);

        p->setBrush(QColor("#8aa0bc"));
        p->setPen(QPen(QColor("#090d14"), 0.9));
        p->drawRoundedRect(QRectF(cx - 10.5, bushingY - 2.0, 21.0, 3.0), 1.0, 1.0);

        const QRectF flange(489.0, bushingY + 1.0, 32.0, 11.0);
        QLinearGradient flg(flange.left(), 0.0, flange.right(), 0.0);
        flg.setColorAt(0.0, QColor("#252f40"));
        flg.setColorAt(0.35, QColor("#7e94b0"));
        flg.setColorAt(0.55, QColor("#b8cde4"));
        flg.setColorAt(1.0, QColor("#1b2230"));
        p->setBrush(flg);
        p->setPen(QPen(QColor("#070a10"), 1.1));
        p->drawRoundedRect(flange, 2.5, 2.5);
        for (double bx : {493.5, 516.5}) {
            p->setBrush(QColor("#dce6f5"));
            p->setPen(QPen(QColor("#0a0e16"), 0.8));
            p->drawEllipse(QPointF(bx, bushingY + 6.5), 2.1, 2.1);
        }
        p->restore();
    });

    {
        const auto &sp = phys.spinner();
        withDeckAnchor((sp.a + sp.b) * 0.5, [&] { drawSpinner(p, accent, cyan); });
    }
    m_affine3D = false;
    p->restore(); // End Layer A

    // --- LAYER B: 3D Extruded Hardware (Bumpers, Targets, Slingshots, Flippers, Center Post, Balls) ---
    if (view3D) {
        // 1. 3D Extruded Drop Targets (1-9-5) & Standup Targets (G-P-U, B1-B2) standing up from z=0 to z=16!
        auto drawExtrudedTarget = [&](QPointF a, QPointF b, const QColor &col, double hZ) {
            const QPointF a0 = project3D(a.x(), a.y(), 0.0, true);
            const QPointF b0 = project3D(b.x(), b.y(), 0.0, true);
            const QPointF a1 = project3D(a.x(), a.y(), hZ, true);
            const QPointF b1 = project3D(b.x(), b.y(), hZ, true);
            p->setBrush(col.darker(155));
            p->setPen(QPen(QColor("#080c14"), 1.0));
            p->drawPolygon(QPolygonF({a0, b0, b1, a1}));
            p->setPen(QPen(col.lighter(115), 4.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(a1, b1);
            p->setPen(QPen(QColor("#ffffff"), 1.1, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(a1, b1);
        };
        for (const auto &d : phys.dropTargets()) {
            const QColor col = d.dropped ? QColor("#2a3242") : (d.flash > 0.1 ? QColor("#ffffff") : accent);
            drawExtrudedTarget(d.a, d.b, col, d.dropped ? 2.5 : 15.0);
        }
        for (const auto &s : phys.standupTargets()) {
            const QColor col = s.isUpperSector
                                   ? (s.flash > 0.1 ? QColor("#ffffff") : (s.lit ? accent : cyan))
                                   : (s.flash > 0.1 ? QColor("#ffffff") : (m_backend->storyChapter() == 3 ? cyan : accent));
            drawExtrudedTarget(s.a, s.b, col, 16.0);
        }

        // 2. 3D Cylindrical Tesla Coil Pop Bumpers (deck shadow + vertical glowing coil skirt + raised cap at z=24!).
        for (const auto &b : phys.bumpers()) {
            const double r = b.radius + b.flash * 3.5;
            const QPointF base = project3D(b.center.x(), b.center.y(), 0.0, true);
            const QPointF top = project3D(b.center.x(), b.center.y(), 24.0, true);
            const double sBase = perspectiveScale3D(b.center.y(), 0.0, true);
            const double sTop = perspectiveScale3D(b.center.y(), 24.0, true);
            const double rxB = r * sBase;
            const double ryB = r * sBase * 0.97;
            const double rxT = r * sTop;
            const double ryT = r * sTop * 0.97;

            // Playfield glow & cast shadow.
            p->setBrush(QColor(0, 0, 0, 145));
            p->setPen(Qt::NoPen);
            p->drawEllipse(base + QPointF(3.0, 4.0), rxB * 1.12, ryB * 1.12);
            if (b.flash > 0.02) {
                QRadialGradient bg(base, rxB * 1.8);
                QColor glow = b.flash > 0.15 ? QColor("#ffffff") : accent;
                glow.setAlphaF(0.28 + 0.55 * b.flash);
                bg.setColorAt(0.0, glow);
                bg.setColorAt(1.0, Qt::transparent);
                p->setBrush(bg);
                p->drawEllipse(base, rxB * 1.8, ryB * 1.8);
            }

            // Brushed chrome lower bumper skirt + extruded translucent glowing coil cylinder!
            p->setBrush(QColor("#2c374c"));
            p->setPen(QPen(QColor("#8ea5c2"), 1.5));
            p->drawEllipse(base, rxB * 1.04, ryB * 1.04);

            QLinearGradient cyl(top.x() - rxT, 0.0, top.x() + rxT, 0.0);
            cyl.setColorAt(0.0, QColor("#121826"));
            cyl.setColorAt(0.30, b.flash > 0.15 ? QColor("#ffffff") : accent);
            cyl.setColorAt(0.55, cyan.darker(110));
            cyl.setColorAt(1.0, QColor("#0d121e"));
            QPolygonF skirt;
            skirt << QPointF(base.x() - rxB * 0.88, base.y())
                  << QPointF(base.x() + rxB * 0.88, base.y())
                  << QPointF(top.x() + rxT * 0.96, top.y())
                  << QPointF(top.x() - rxT * 0.96, top.y());
            p->setBrush(cyl);
            p->setPen(Qt::NoPen);
            p->drawPolygon(skirt);

            // Raised 3D Pop Bumper Dome Cap at z = 24!
            QRadialGradient capGrad(top.x() - rxT * 0.25, top.y() - ryT * 0.25, rxT * 1.2);
            capGrad.setColorAt(0.0, b.flash > 0.2 ? QColor("#ffffff") : QColor("#2a354b"));
            capGrad.setColorAt(0.7, b.flash > 0.2 ? accent : QColor("#161d2b"));
            capGrad.setColorAt(1.0, QColor("#0a0e17"));
            p->setBrush(capGrad);
            p->setPen(QPen(b.flash > 0.2 ? QColor("#ffffff") : accent, 2.8));
            p->drawEllipse(top, rxT, ryT);

            p->setBrush(QColor("#0d111a"));
            p->setPen(QPen(cyan, 1.5));
            p->drawEllipse(top, rxT * 0.52, ryT * 0.52);

            // Glowing lightning bolt emblem on top dome cap.
            p->setPen(QPen(b.flash > 0.15 ? QColor("#ffffff") : accent, 2.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(top + QPointF(2.0, -6.5), top + QPointF(-3.0, 0.8));
            p->drawLine(top + QPointF(-3.0, 0.8), top + QPointF(3.0, 0.8));
            p->drawLine(top + QPointF(3.0, 0.8), top + QPointF(-2.0, 6.5));
        }

        // 3. Static 3D Slingshots (z=7 & z=15) are pre-baked in m_staticCache;
        //    draw lightweight glowing rim highlight ONLY while actively kicked!
        if (phys.leftSlingshotFlash() > 0.02)
            drawSlingshotFlash3D(p, {92, 694}, {92, 786}, {140, 822}, accent, phys.leftSlingshotFlash());
        if (phys.rightSlingshotFlash() > 0.02)
            drawSlingshotFlash3D(p, {412, 694}, {412, 786}, {364, 822}, accent, phys.rightSlingshotFlash());

        // 4. Static 3D Center Rubber Drain Post is pre-baked in m_staticCache;
        //    draw lightweight hit-flash glow ONLY when struck!
        if (phys.centerPostFlash() > 0.02) {
            const QPointF cp = project3D(phys.centerPostPos().x(), phys.centerPostPos().y(), 12.0, true);
            const double r = phys.centerPostRadius() * perspectiveScale3D(phys.centerPostPos().y(), 12.0, true);
            QColor glow = accent;
            glow.setAlphaF(0.85 * phys.centerPostFlash());
            p->setBrush(glow);
            p->setPen(QPen(QColor("#ffffff"), 1.6));
            p->drawEllipse(cp, r * 1.45, r * 1.45);
        }

        // 5. Helper: true 3D perspective-scaled Chrome Steel Pinball!
        auto drawBall3D = [&](const PinballBall &b) {
            const double rampZ = b.onRamp ? (34.0 * std::sin(qBound(0.0, b.rampProgress, 1.0) * M_PI) + 4.0) : 0.0;
            const double ballZ = b.radius + rampZ;
            const QPointF shPos = project3D(b.x + 3.0 + rampZ * 0.16, b.y + 3.5 + rampZ * 0.14, 0.0, true);
            const double sSh = perspectiveScale3D(b.y, 0.0, true);
            const QPointF pos = project3D(b.x, b.y, ballZ, true);
            const double sBall = perspectiveScale3D(b.y, ballZ, true);
            const double rr = b.radius * sBall;

            p->save();
            // Crisp motion trail in 3D space (twin fire tire tracks ignite exclusively on the Cybertruck Ramp!).
            if (b.trail.size() >= 2) {
                const bool onCyberRamp = b.onRamp && b.rampId == 0;
                for (int i = 1; i < b.trail.size(); ++i) {
                    const double frac = 1.0 - static_cast<double>(i) / b.trail.size();
                    const QPointF p0 = b.trail[i - 1];
                    const QPointF p1 = b.trail[i];
                    const double alpha = frac * (b.onRamp ? 0.52 : 0.30);
                    QColor tc = onCyberRamp ? QColor("#FF8C00") : QColor("#7CE8FF");
                    tc.setAlphaF(alpha);
                    const QPointF tp0 = project3D(p0.x(), p0.y(), ballZ, true);
                    const QPointF tp1 = project3D(p1.x(), p1.y(), ballZ, true);
                    p->setPen(QPen(tc, rr * (1.15 - 0.75 * i / b.trail.size()), Qt::SolidLine, Qt::RoundCap));
                    p->drawLine(tp0, tp1);
                }
            }

            // Grounded shadow + glossy clearcoat playfield reflection glint on z=0 deck!
            if (!b.onRamp) {
                QRadialGradient deckRefl(project3D(b.x, b.y + 4.0, 0.0, true), b.radius * sSh * 1.45);
                QColor rc = (era == "1955") ? QColor("#FFC870") : cyan;
                rc.setAlpha(46);
                deckRefl.setColorAt(0.0, rc);
                deckRefl.setColorAt(1.0, Qt::transparent);
                p->setBrush(deckRefl);
                p->setPen(Qt::NoPen);
                p->drawEllipse(project3D(b.x, b.y + 4.0, 0.0, true), b.radius * sSh * 1.45, b.radius * sSh * 1.15);
            }
            p->setBrush(QColor(0, 0, 0, b.onRamp ? 88 : 145));
            p->setPen(Qt::NoPen);
            p->drawEllipse(shPos, b.radius * sSh * 1.06, b.radius * sSh * 0.92);

            // Mirror-chrome steel sphere with crisp studio overhead reflection + era rim bounce!
            QRadialGradient sphere(pos.x() - rr * 0.34, pos.y() - rr * 0.36, rr * 1.45);
            sphere.setColorAt(0.0, QColor("#FFFFFF"));
            sphere.setColorAt(0.28, QColor("#E4EEFC"));
            sphere.setColorAt(0.66, QColor("#4B5B73"));
            sphere.setColorAt(0.88, QColor("#1F2A3B"));
            sphere.setColorAt(1.0, (era == "2085" ? cyan : accent).darker(145));
            p->setBrush(sphere);
            p->setPen(QPen(QColor("#FFFFFF"), 0.85));
            p->drawEllipse(pos, rr, rr);

            // Secondary lower-right arcade neon rim glint on polished chrome sphere.
            QColor rimCol = (era == "1955") ? QColor("#FFAA38") : cyan;
            rimCol.setAlpha(155);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(rimCol, 1.15, Qt::SolidLine, Qt::RoundCap));
            p->drawArc(QRectF(pos.x() - rr * 0.78, pos.y() - rr * 0.78, rr * 1.56, rr * 1.56), -75 * 16, 65 * 16);
            p->restore();
        };

        // Ground-level balls (roll cleanly UNDER the elevated glass ramps!).
        for (const auto &ball : phys.balls())
            if (!ball.onRamp)
                drawBall3D(ball);

        // 6. Fast Affine 3D Extruded Conic Flippers (zero TxProject software fallback!).
        for (const auto &f : phys.flippers())
            drawFlipper3D(p, f, accent);

        // 7. Ground-level 3D electric spark particles.
        for (const auto &sp : phys.sparks()) {
            const double alpha = qBound(0.0, sp.life / sp.maxLife, 1.0);
            const QPointF sPos = project3D(sp.x, sp.y, 14.0, true);
            QColor sc = sp.accentColor ? accent : cyan;
            sc.setAlphaF(alpha);
            p->setBrush(sc);
            p->setPen(Qt::NoPen);
            p->drawEllipse(sPos, 2.5 * alpha + 0.8, 2.5 * alpha + 0.8);
        }

        // --- LAYER C: Two Separate Tightly-Cropped Elevated 3D Ramps + Pre-Baked Glows (1:1 device pixels!) ---
        {
            p->save();
            p->setTransform(devIdentity);
            if (!m_leftRampCache.isNull())
                p->drawImage(m_leftRampOffset.x() + shakeDevX, m_leftRampOffset.y() + shakeDevY, m_leftRampCache);
            if (!m_rightRampCache.isNull())
                p->drawImage(m_rightRampOffset.x() + shakeDevX, m_rightRampOffset.y() + shakeDevY, m_rightRampCache);
            if (phys.rampGlow() > 0.08 && !m_cyberRampGlowCache.isNull()) {
                p->setOpacity(qBound(0.0, phys.rampGlow(), 1.0));
                p->drawImage(m_cyberRampGlowOffset.x() + shakeDevX, m_cyberRampGlowOffset.y() + shakeDevY,
                             m_cyberRampGlowCache);
            }
            if (phys.portalRampGlow() > 0.08 && !m_portalRampGlowCache.isNull()) {
                p->setOpacity(qBound(0.0, phys.portalRampGlow(), 1.0));
                p->drawImage(m_portalRampGlowOffset.x() + shakeDevX, m_portalRampGlowOffset.y() + shakeDevY,
                             m_portalRampGlowCache);
            }
            p->restore();
        }

        // Iconic Twin Fire Tire Tracks ignite exclusively when a ball rides the Cybertruck Ramp!
        {
            double cyberFireU = 0.0;
            bool ballOnCyber = false;
            for (const auto &ball : phys.balls()) {
                if (ball.onRamp && ball.rampId == 0) {
                    ballOnCyber = true;
                    cyberFireU = std::max(cyberFireU, ball.rampProgress);
                }
            }
            if (ballOnCyber)
                drawRampFireTracks(p, phys.rampPath(), cyberFireU, 1.0, true);
            else if (phys.rampGlow() > 0.05)
                drawRampFireTracks(p, phys.rampPath(), 1.0, phys.rampGlow(), true);
        }

        // Elevated ramp balls flying INSIDE/OVER the 3D crystal-glass chutes!
        for (const auto &ball : phys.balls())
            if (ball.onRamp)
                drawBall3D(ball);

        // Lightning & Time Jump flashes mapped cleanly onto the 3D cabinet plane (only active on flashes!).
        if (m_backend->lightningFlash() > 0.01 || m_backend->timeJumpFlash() > 0.01) {
            p->save();
            p->setTransform(planeTransform(24.0, true), true);
            drawLightningOverlay(p, accent, cyan);
            p->restore();
        }

        // --- LAYER D: Tight 3-Strip 3D Chrome Rails & Front Lockbar (skips 80% empty center!) ---
        p->save();
        p->setTransform(devIdentity);
        if (!m_overlayLeft.isNull())
            p->drawImage(m_overlayLeftOffset.x() + shakeDevX, m_overlayLeftOffset.y() + shakeDevY, m_overlayLeft);
        if (!m_overlayRight.isNull())
            p->drawImage(m_overlayRightOffset.x() + shakeDevX, m_overlayRightOffset.y() + shakeDevY, m_overlayRight);
        if (!m_overlayBottom.isNull())
            p->drawImage(m_overlayBottomOffset.x() + shakeDevX, m_overlayBottomOffset.y() + shakeDevY, m_overlayBottom);
        p->restore();
    } else {
        // Classic 2D flat top-down rendering (when toggled with V / 2D button):
        // same true Z-order (deck LEDs -> targets/bumpers/ground balls -> elevated ramps -> ramp balls -> frame)!
        for (const auto &b : phys.bumpers()) {
            const double r = b.radius + b.flash * 4.0;
            if (b.flash > 0.02) {
                QRadialGradient bg(b.center, r * 1.55);
                QColor glow = b.flash > 0.15 ? QColor("#ffffff") : accent;
                glow.setAlphaF(0.25 + 0.55 * b.flash);
                bg.setColorAt(0.0, glow);
                bg.setColorAt(1.0, Qt::transparent);
                p->setBrush(bg);
                p->setPen(Qt::NoPen);
                p->drawEllipse(b.center, r * 1.55, r * 1.55);
            }
            p->setBrush(b.flash > 0.2 ? accent : QColor("#181e2c"));
            p->setPen(QPen(b.flash > 0.2 ? QColor("#ffffff") : accent, 3.0));
            p->drawEllipse(b.center, r, r);
            p->setBrush(QColor("#0d111a"));
            p->setPen(QPen(cyan, 1.5));
            p->drawEllipse(b.center, r * 0.52, r * 0.52);
            p->setPen(QPen(b.flash > 0.15 ? QColor("#ffffff") : accent, 2.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(b.center.x() + 2, b.center.y() - 7), QPointF(b.center.x() - 3, b.center.y() + 1));
            p->drawLine(QPointF(b.center.x() - 3, b.center.y() + 1), QPointF(b.center.x() + 3, b.center.y() + 1));
            p->drawLine(QPointF(b.center.x() + 3, b.center.y() + 1), QPointF(b.center.x() - 2, b.center.y() + 7));
        }
        for (const auto &d : phys.dropTargets()) {
            QColor col = d.dropped ? QColor("#2a3242") : (d.flash > 0.1 ? QColor("#ffffff") : accent);
            p->setPen(QPen(col, d.dropped ? 3.0 : 7.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(d.a, d.b);
        }
        for (const auto &s : phys.standupTargets()) {
            const QColor col = s.isUpperSector
                                   ? (s.flash > 0.1 ? QColor("#ffffff") : (s.lit ? accent : cyan))
                                   : (s.flash > 0.1 ? QColor("#ffffff") : (m_backend->storyChapter() == 3 ? cyan : accent));
            p->setPen(QPen(col, 6.5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(s.a, s.b);
        }
        for (const auto &ball : phys.balls())
            if (!ball.onRamp)
                drawBall(p, ball, accent);
        for (const auto &f : phys.flippers())
            drawFlipper(p, f, accent);
        for (const auto &sp : phys.sparks()) {
            const double alpha = qBound(0.0, sp.life / sp.maxLife, 1.0);
            QColor sc = sp.accentColor ? accent : cyan;
            sc.setAlphaF(alpha);
            p->setBrush(sc);
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(sp.x, sp.y), 2.5 * alpha + 0.8, 2.5 * alpha + 0.8);
        }

        // Elevated glass ramps ABOVE deck LEDs, targets & ground balls in 2D mode too (2-split 1:1 device pixels)!
        {
            p->save();
            p->setTransform(devIdentity);
            if (!m_leftRampCache.isNull())
                p->drawImage(m_leftRampOffset.x() + shakeDevX, m_leftRampOffset.y() + shakeDevY, m_leftRampCache);
            if (!m_rightRampCache.isNull())
                p->drawImage(m_rightRampOffset.x() + shakeDevX, m_rightRampOffset.y() + shakeDevY, m_rightRampCache);
            if (phys.rampGlow() > 0.08 && !m_cyberRampGlowCache.isNull()) {
                p->setOpacity(qBound(0.0, phys.rampGlow(), 1.0));
                p->drawImage(m_cyberRampGlowOffset.x() + shakeDevX, m_cyberRampGlowOffset.y() + shakeDevY,
                             m_cyberRampGlowCache);
            }
            if (phys.portalRampGlow() > 0.08 && !m_portalRampGlowCache.isNull()) {
                p->setOpacity(qBound(0.0, phys.portalRampGlow(), 1.0));
                p->drawImage(m_portalRampGlowOffset.x() + shakeDevX, m_portalRampGlowOffset.y() + shakeDevY,
                             m_portalRampGlowCache);
            }
            p->restore();
        }
        {
            double cyberFireU = 0.0;
            bool ballOnCyber = false;
            for (const auto &ball : phys.balls()) {
                if (ball.onRamp && ball.rampId == 0) {
                    ballOnCyber = true;
                    cyberFireU = std::max(cyberFireU, ball.rampProgress);
                }
            }
            if (ballOnCyber)
                drawRampFireTracks(p, phys.rampPath(), cyberFireU, 1.0, false);
            else if (phys.rampGlow() > 0.05)
                drawRampFireTracks(p, phys.rampPath(), 1.0, phys.rampGlow(), false);
        }
        for (const auto &ball : phys.balls())
            if (ball.onRamp)
                drawBall(p, ball, accent);

        drawLightningOverlay(p, accent, cyan);
        p->save();
        p->setTransform(devIdentity);
        p->drawImage(shakeDevX, shakeDevY, m_overlayCache);
        p->restore();
    }

    p->restore();
}
