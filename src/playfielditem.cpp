#include "playfielditem.h"

#include "backend.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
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
} // namespace

PlayfieldItem::PlayfieldItem(QQuickItem *parent)
    : QQuickPaintedItem(parent),
      m_bgArt(":/art/playfield_bg.jpg") {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
    setOpaquePainting(true);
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
    if (m_backend)
        connect(m_backend, &Backend::frameUpdated, this, [this] { update(); });
    m_staticCache = QImage();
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
    // Renders all ball channels as smooth, transparent etched crystal glass
    // floating cleanly over the painted playfield artwork — zero opaque black
    // bars, zero dotted lines, and seamless curved joins.
    p->save();

    auto drawGlassChannel = [&](const QVector<QPointF> &rawPts, double halfWidth, const QColor &tint) {
        const auto pts = smoothSpline(rawPts, 8);
        const QPolygonF glassBody = buildRibbonPolygon(pts, halfWidth);
        const QPolygonF glassGlint = buildRibbonPolygon(pts, halfWidth * 0.36);

        // Soft translucent crystal-glass channel tint (artwork remains visible underneath!).
        QColor bodyCol = tint;
        bodyCol.setAlpha(22);
        p->setPen(Qt::NoPen);
        p->setBrush(bodyCol);
        p->drawPolygon(glassBody);

        // Delicate glossy specular highlight down the smooth curved glass surface.
        p->setBrush(QColor(255, 255, 255, 18));
        p->drawPolygon(glassGlint);
    };

    // 1. Shooter lane: transparent frosted-glass trough on the right edge.
    {
        QRectF chute(487.0, 238.0, 36.0, 746.0);
        QLinearGradient sg(chute.left(), 0, chute.right(), 0);
        sg.setColorAt(0.0, QColor(200, 230, 255, 36));
        sg.setColorAt(0.25, QColor(220, 240, 255, 16));
        sg.setColorAt(0.55, QColor(255, 255, 255, 28));
        sg.setColorAt(1.0, QColor(180, 215, 255, 34));
        p->setBrush(sg);
        p->setPen(Qt::NoPen);
        p->drawRect(chute);
    }

    // 2. Top arch & Left Orbit 88 MPH glass channel.
    {
        QVector<QPointF> archPts;
        for (int i = 0; i <= 32; ++i) {
            const double deg = -180.0 * (static_cast<double>(i) / 32.0);
            const double rad = deg * M_PI / 180.0;
            archPts.append({271.0 + std::cos(rad) * 235.0, 240.0 + std::sin(rad) * 203.0});
        }
        archPts.append({36.0, 290.0});
        archPts.append({36.0, 326.0});
        drawGlassChannel(archPts, 17.5, cyan);
    }

    // 3. Top F-L-X Rollover glass troughs (clear beveled acrylic pockets).
    for (double lx : {201.0, 255.0, 309.0}) {
        QRectF groove(lx - 22.0, 94.0, 44.0, 68.0);
        QLinearGradient lg(groove.left(), 0, groove.right(), 0);
        lg.setColorAt(0.0, QColor(220, 240, 255, 32));
        lg.setColorAt(0.5, QColor(255, 255, 255, 16));
        lg.setColorAt(1.0, QColor(220, 240, 255, 32));
        p->setBrush(lg);
        p->setPen(QPen(QColor(255, 255, 255, 58), 1.0));
        p->drawRoundedRect(groove, 14.0, 14.0);
    }

    // 4. Upper-Right Flipper smooth glass feed chute.
    drawGlassChannel({{480.0, 344.0}, {468.0, 402.0}, {455.0, 452.0}}, 14.0, cyan);

    // 5. Left & Right Outlane + Inlane transparent glass chutes aligned cleanly with rails.
    drawGlassChannel({{36.0, 738.0}, {36.0, 838.0}, {100.0, 888.0}, {164.0, 934.0}}, 16.5, accent);
    drawGlassChannel({{468.0, 698.0}, {468.0, 838.0}, {404.0, 888.0}, {340.0, 934.0}}, 16.5, QColor("#a8c8f0"));
    drawGlassChannel({{73.0, 718.0}, {73.0, 790.0}, {108.0, 822.0}, {146.0, 856.0}}, 16.5, accent);
    drawGlassChannel({{431.0, 718.0}, {431.0, 790.0}, {396.0, 822.0}, {358.0, 856.0}}, 16.5, accent);

    // Translucent smoked-glass cabinet apron wings beneath the flippers.
    QPolygonF apronL({{18, 844}, {162, 940}, {190, 998}, {18, 998}});
    QPolygonF apronR({{486, 844}, {342, 940}, {314, 998}, {486, 998}});
    QLinearGradient apronGrad(0, 844, 0, 998);
    apronGrad.setColorAt(0.0, QColor(24, 32, 48, 130));
    apronGrad.setColorAt(1.0, QColor(8, 10, 16, 195));
    p->setBrush(apronGrad);
    p->setPen(QPen(QColor(220, 240, 255, 72), 1.2));
    p->drawPolygon(apronL);
    p->drawPolygon(apronR);

    p->restore();
}

void PlayfieldItem::drawTimeSectorStatic(QPainter *p, const QColor &accent, const QColor &cyan,
                                         const QString &era) const {
    p->save();
    const QColor sectorCol = era == "1955" ? QColor("#FF9500")
                           : era == "2085" ? cyan
                                           : accent;

    // Smooth translucent glowing glass light-bar across the center Flux Gate (zero dotted lines!).
    QLinearGradient gateGrad(194.0, 452.0, 354.0, 452.0);
    QColor gMid = sectorCol;
    gMid.setAlpha(120);
    gateGrad.setColorAt(0.0, Qt::transparent);
    gateGrad.setColorAt(0.25, gMid);
    gateGrad.setColorAt(0.5, QColor(255, 255, 255, 165));
    gateGrad.setColorAt(0.75, gMid);
    gateGrad.setColorAt(1.0, Qt::transparent);
    p->setPen(QPen(QBrush(gateGrad), 2.5, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(QPointF(194.0, 452.0), QPointF(354.0, 452.0));

    QFont tf("monospace");
    tf.setPixelSize(8);
    tf.setBold(true);
    p->setFont(tf);
    QColor labelCol = sectorCol;
    labelCol.setAlpha(215);
    p->setPen(labelCol);
    p->drawText(QRectF(196.0, 412.0, 156.0, 14.0), Qt::AlignCenter,
                QString("TIME SECTOR  •  %1").arg(era));
    p->restore();
}

void PlayfieldItem::drawHabitrail(QPainter *p, const QVector<QPointF> &rawPts, const QColor &railTint,
                                  const QColor &glowColor, double glow) const {
    if (rawPts.size() < 2)
        return;

    // Sculpted transparent crystal-glass ramp chute (smooth Catmull-Rom curve,
    // clear glass body, refracted frosted-glass edges, and curved white glass sheen —
    // zero ladder cross-rungs and zero opaque fills).
    const auto pts = smoothSpline(rawPts, 10);
    const double halfTrack = 10.5;
    QVector<QPointF> leftPts, rightPts, sheenPts;
    leftPts.reserve(pts.size());
    rightPts.reserve(pts.size());
    sheenPts.reserve(pts.size());

    QPainterPath centerPath, leftRail, rightRail, sheenPath;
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
        leftPts.append({pts[i].x() + nx * halfTrack, pts[i].y() + ny * halfTrack});
        rightPts.append({pts[i].x() - nx * halfTrack, pts[i].y() - ny * halfTrack});
        sheenPts.append({pts[i].x() + nx * (halfTrack * 0.42), pts[i].y() + ny * (halfTrack * 0.42)});
        if (i == 0) {
            centerPath.moveTo(pts[i]);
            leftRail.moveTo(leftPts[i]);
            rightRail.moveTo(rightPts[i]);
            sheenPath.moveTo(sheenPts[i]);
        } else {
            centerPath.lineTo(pts[i]);
            leftRail.lineTo(leftPts[i]);
            rightRail.lineTo(rightPts[i]);
            sheenPath.lineTo(sheenPts[i]);
        }
    }

    p->save();
    p->setBrush(Qt::NoBrush);

    // 1. Soft translucent glass shadow hovering above the playfield.
    p->save();
    p->translate(6.0, 10.0);
    p->setPen(QPen(QColor(0, 0, 0, 56), 23.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(centerPath);
    p->restore();

    // 2. Crystal-clear glass chute interior (swept ribbon polygon for zero stroke artifacts).
    const QPolygonF glassRibbon = buildRibbonPolygon(pts, halfTrack);
    QColor glassBody = glow > 0.1 ? glowColor : QColor(210, 238, 255);
    glassBody.setAlphaF(0.11 + 0.22 * glow);
    p->setPen(Qt::NoPen);
    p->setBrush(glassBody);
    p->drawPolygon(glassRibbon);

    // 3. Soft glossy light-refraction band curving smoothly inside the clear glass.
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor(255, 255, 255, static_cast<int>(28 + 45 * glow)), 5.0,
                   Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(sheenPath);

    // 4. Translucent refracted glass sidewalls (soft tinted bloom + frosted rim + white glint).
    QColor edgeBloom = glow > 0.1 ? glowColor : railTint;
    edgeBloom.setAlphaF(0.28 + 0.45 * glow);
    QColor edgeGlass = glow > 0.1 ? glowColor.lighter(125) : railTint;
    edgeGlass.setAlphaF(0.55 + 0.40 * glow);
    for (const auto &rail : {leftRail, rightRail}) {
        p->setPen(QPen(edgeBloom, 5.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(rail);
        p->setPen(QPen(edgeGlass, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(rail);
        p->setPen(QPen(QColor(255, 255, 255, 225), 0.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(rail);
    }
    p->restore();
}

void PlayfieldItem::drawStaticRailsAndPosts(QPainter *p, const QColor &accent) const {
    if (!m_backend)
        return;
    const auto &phys = m_backend->physics();
    p->save();

    // Merge contiguous wall segments into continuous QPainterPaths so corners
    // join smoothly with zero mismatched ends, rendered as translucent etched glass walls!
    QVector<QPainterPath> mergedPaths;
    QPointF lastEnd(-9999.0, -9999.0);
    for (const auto &wall : phys.walls()) {
        if (wall.oneWay) {
            // Smooth translucent hinged glass one-way flap (no dashed line!).
            p->setPen(QPen(QColor(185, 225, 255, 75), 5.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(wall.a, wall.b);
            p->setPen(QPen(QColor(255, 255, 255, 190), 1.3, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(wall.a, wall.b);
            drawChromePost(p, wall.a, 4.5, accent);
            lastEnd = {-9999.0, -9999.0};
            continue;
        }
        if (wall.isSlingshot) {
            lastEnd = {-9999.0, -9999.0};
            continue;
        }

        const bool connected = std::hypot(wall.a.x() - lastEnd.x(), wall.a.y() - lastEnd.y()) < 1.5;
        if (connected && !mergedPaths.isEmpty()) {
            mergedPaths.last().lineTo(wall.b);
        } else {
            QPainterPath path;
            path.moveTo(wall.a);
            path.lineTo(wall.b);
            mergedPaths.append(path);
        }
        lastEnd = wall.b;
    }

    p->setBrush(Qt::NoBrush);
    for (const auto &path : mergedPaths) {
        // Subtle cast shadow under the glass rail.
        p->save();
        p->translate(1.5, 2.2);
        p->setPen(QPen(QColor(0, 0, 0, 85), 6.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
        p->restore();

        // Translucent frosted crystal-glass wall body.
        p->setPen(QPen(QColor(170, 212, 255, 78), 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);

        // Crisp liquid-glass white specular rim running cleanly along the joined curve.
        p->setPen(QPen(QColor(240, 250, 255, 200), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
    }

    // Bolted chrome posts with clear glass/rubber sleeves on lane tips & slingshot corners.
    for (const QPointF &post : QVector<QPointF>{
             {174, 102}, {228, 92}, {282, 92}, {336, 102},
             {174, 160}, {228, 160}, {282, 160}, {336, 160},
             {54, 736}, {450, 694},
             {92, 694}, {92, 786}, {148, 822},
             {412, 694}, {412, 786}, {356, 822},
             {188, 458}, {108, 344}}) {
        drawChromePost(p, post, 5.0, accent);
    }
    p->restore();
}

void PlayfieldItem::ensureStaticCache(int pixelW, int pixelH, double scale, double offsetX, double offsetY,
                                      const QColor &accent, const QColor &cyan, const QString &era) {
    const QSize targetSize(pixelW, pixelH);
    if (!m_staticCache.isNull() && m_cacheSize == targetSize && m_cacheAccent == accent &&
        m_cacheRadius == m_cornerRadius && m_cacheEra == era) {
        return;
    }

    m_staticCache = QImage(targetSize, QImage::Format_ARGB32_Premultiplied);
    m_staticCache.fill(QColor("#0b0c10"));

    QPainter cp(&m_staticCache);
    cp.setRenderHint(QPainter::Antialiasing, true);
    cp.setRenderHint(QPainter::SmoothPixmapTransform, true);
    cp.translate(offsetX, offsetY);
    cp.scale(scale, scale);

    QPainterPath clipPath;
    clipPath.addRoundedRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), m_cornerRadius, m_cornerRadius);
    cp.setClipPath(clipPath);

    drawBackgroundArt(&cp, accent, cyan, era);
    drawBallChannels(&cp, accent, cyan);
    drawTimeSectorStatic(&cp, accent, cyan, era);
    drawStaticRailsAndPosts(&cp, accent);

    if (m_backend) {
        const auto &phys = m_backend->physics();
        // Pre-render the base smooth chrome habitrail wireforms into the static cache!
        drawHabitrail(&cp, phys.rampPath(), QColor("#b8c8df"), accent, 0.05);
        const QColor portalCol = era == "1955" ? QColor("#FF9500") : cyan;
        drawHabitrail(&cp, phys.portalRampPath(), portalCol.lighter(115), portalCol, 0.08);
    }

    // Crisp outer cabinet border in Omarchy accent.
    QColor frameCol = accent;
    frameCol.setAlpha(120);
    cp.setBrush(Qt::NoBrush);
    cp.setPen(QPen(frameCol, 2.0));
    cp.drawRoundedRect(QRectF(1.0, 1.0, TableMetrics::Width - 2.0, TableMetrics::Height - 2.0),
                       m_cornerRadius, m_cornerRadius);

    m_cacheSize = targetSize;
    m_cacheAccent = accent;
    m_cacheRadius = m_cornerRadius;
    m_cacheEra = era;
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
    p->restore();
}

void PlayfieldItem::drawRampDynamic(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const double glow = m_backend->physics().rampGlow();
    const bool chapterHighlight = (m_backend->storyChapter() == 1 || m_backend->storyChapter() == 4 ||
                                   (m_backend->storyChapter() == 5 && m_backend->multiballActive()));
    const double pulse = chapterHighlight ? (0.4 + 0.4 * std::sin(m_backend->fluxPulse() * 2.0)) : 0.15;

    // Only re-stroke the habitrail glow when a ball actively lights it up!
    if (glow > 0.08)
        drawHabitrail(p, m_backend->physics().rampPath(), accent, accent, glow);

    p->save();
    QColor arrowCol = chapterHighlight ? accent : cyan;
    arrowCol.setAlphaF(0.55 + 0.45 * std::max(glow, pulse));
    p->setBrush(arrowCol);
    p->setPen(Qt::NoPen);
    QPolygonF arrow;
    arrow << QPointF(108.0, 378.0) << QPointF(126.0, 368.0) << QPointF(122.0, 378.0) << QPointF(126.0, 388.0);
    p->drawPolygon(arrow);

    QFont rf("monospace");
    rf.setPixelSize(9);
    rf.setBold(true);
    p->setFont(rf);
    p->setPen(arrowCol);
    p->drawText(QRectF(128.0, 368.0, 82.0, 20.0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("CYBER RAMP"));
    p->restore();
}

void PlayfieldItem::drawPortalRampDynamic(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const double glow = m_backend->physics().portalRampGlow();
    const double pulse = 0.35 + 0.35 * std::sin(m_backend->fluxPulse() * 2.2);
    const QColor portalCol = m_backend->timeEra() == "1955" ? QColor("#FF9500") : cyan;

    if (glow > 0.08)
        drawHabitrail(p, m_backend->physics().portalRampPath(), portalCol.lighter(120), portalCol, glow);

    p->save();
    const QPointF vortex(386.0, 102.0);
    QRadialGradient vg(vortex, 32.0);
    QColor v0 = portalCol;
    v0.setAlphaF(0.32 + 0.42 * std::max(glow, pulse));
    vg.setColorAt(0.0, v0);
    vg.setColorAt(1.0, Qt::transparent);
    p->setBrush(vg);
    p->setPen(Qt::NoPen);
    p->drawEllipse(vortex, 32.0, 32.0);

    p->save();
    p->translate(vortex);
    p->rotate(m_backend->fluxPulse() * 57.3);
    // Smooth translucent rotating glass plasma arcs (zero dashed/dotted rings!).
    QColor ringCol = portalCol;
    ringCol.setAlpha(150);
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

    QFont vf("monospace");
    vf.setPixelSize(8);
    vf.setBold(true);
    p->setFont(vf);
    p->setPen(QColor("#FFFFFF"));
    p->drawText(QRectF(vortex.x() - 24, vortex.y() - 7, 48, 14), Qt::AlignCenter,
                m_backend->timeEra() == "1955" ? QStringLiteral("2085") : QStringLiteral("1955"));

    QColor arrowCol = glow > 0.05 ? QColor("#FFFFFF") : portalCol;
    arrowCol.setAlphaF(0.55 + 0.45 * pulse);
    p->setBrush(arrowCol);
    p->setPen(Qt::NoPen);
    QPolygonF arrow;
    arrow << QPointF(406.0, 348.0) << QPointF(394.0, 366.0) << QPointF(406.0, 362.0) << QPointF(418.0, 366.0);
    p->drawPolygon(arrow);

    QFont pf("monospace");
    pf.setPixelSize(8);
    pf.setBold(true);
    p->setFont(pf);
    p->setPen(arrowCol);
    p->drawText(QRectF(362.0, 368.0, 92.0, 16.0), Qt::AlignCenter, QStringLiteral("TIME PORTAL"));
    p->restore();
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

    p->save();
    QFont sf("monospace");
    sf.setPixelSize(8);
    sf.setBold(true);
    p->setFont(sf);
    p->setPen(sp.flash > 0.1 ? QColor("#ffffff") : cyan);
    p->drawText(QRectF(mid.x() - 32, mid.y() + 14, 64, 12), Qt::AlignCenter, QStringLiteral("SPINNER"));
    p->restore();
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

    p->setBrush(f.pressed ? accent.lighter(120) : accent);
    p->setPen(QPen(QColor("#ffffff"), 1.3));
    p->drawPath(body);

    const double ir0 = r0 * 0.68;
    const double ir1 = r1 * 0.55;
    QPainterPath core;
    core.moveTo(0.0, -ir0);
    core.lineTo(len - 2.0, -ir1);
    core.arcTo(QRectF(len - 2.0 - ir1, -ir1, ir1 * 2.0, ir1 * 2.0), 90.0, -180.0);
    core.lineTo(0.0, ir0);
    core.arcTo(QRectF(-ir0, -ir0, ir0 * 2.0, ir0 * 2.0), -90.0, -180.0);
    core.closeSubpath();

    p->setBrush(QColor("#141925"));
    p->setPen(Qt::NoPen);
    p->drawPath(core);

    p->setBrush(QColor("#dce6f5"));
    p->setPen(QPen(QColor("#0a0c12"), 1.2));
    p->drawEllipse(QPointF(0.0, 0.0), 5.5, 5.5);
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

void PlayfieldItem::paint(QPainter *p) {
    const int w = static_cast<int>(std::round(width()));
    const int h = static_cast<int>(std::round(height()));
    if (w <= 2 || h <= 2)
        return;

    const QColor accent = m_accent.isValid() ? m_accent : QColor("#FFD60A");
    const QColor cyan("#38E8FF");
    const QString era = m_backend ? m_backend->timeEra() : QStringLiteral("1985");

    const double scale = std::min(static_cast<double>(w) / TableMetrics::Width,
                                  static_cast<double>(h) / TableMetrics::Height);
    const double tableW = TableMetrics::Width * scale;
    const double tableH = TableMetrics::Height * scale;
    const double offsetX = (w - tableW) * 0.5;
    const double offsetY = (h - tableH) * 0.5;

    // 1. Blit pre-rendered static playfield cache at exact 1:1 pixel ratio (<0.5ms!).
    ensureStaticCache(w, h, scale, offsetX, offsetY, accent, cyan, era);

    const double shakePxX = m_backend ? m_backend->physics().shakeX() * scale : 0.0;
    const double shakePxY = m_backend ? m_backend->physics().shakeY() * scale : 0.0;
    if (std::abs(shakePxX) > 0.2 || std::abs(shakePxY) > 0.2)
        p->fillRect(QRect(0, 0, w, h), QColor("#0b0c10"));
    p->drawImage(QPointF(shakePxX, shakePxY), m_staticCache);

    if (!m_backend)
        return;

    // 2. Render ONLY dynamic moving/glowing game elements on top!
    p->setRenderHint(QPainter::Antialiasing, true);
    p->save();
    p->translate(offsetX + shakePxX, offsetY + shakePxY);
    p->scale(scale, scale);

    const auto &phys = m_backend->physics();
    drawFluxCore(p, accent, cyan);
    drawCybertruckOverlay(p, accent, cyan, m_backend->speedMph());

    // Left Outlane Flux Kickback indicator.
    {
        const bool lit = phys.kickbackLit();
        const double flash = phys.kickbackFlash();
        QColor kc = lit || flash > 0.05 ? accent : QColor("#2a3242");
        kc.setAlphaF(lit ? 0.88 : (flash > 0.05 ? flash : 0.35));
        p->setBrush(kc);
        p->setPen(QPen(lit ? QColor("#ffffff") : QColor("#455066"), 1.2));
        QPolygonF chev;
        chev << QPointF(36.0, 774.0) << QPointF(26.0, 796.0) << QPointF(46.0, 796.0);
        p->drawPolygon(chev);
    }

    // Top F-L-X Rollover lane lamps.
    QFont laneFont("monospace");
    laneFont.setPixelSize(13);
    laneFont.setBold(true);
    p->setFont(laneFont);
    for (const auto &lane : phys.rollovers()) {
        const bool lit = lane.lit;
        p->setBrush(lit ? accent : QColor("#181e2b"));
        p->setPen(QPen(lit ? QColor("#ffffff") : accent.darker(150), 1.6));
        p->drawEllipse(lane.center, 15.0, 15.0);
        p->setPen(lit ? QColor("#090b10") : accent);
        p->drawText(QRectF(lane.center.x() - 15, lane.center.y() - 15, 30, 30), Qt::AlignCenter, lane.label);
    }

    // Clock Tower Lock Saucer (10:04 clock dial).
    {
        const QPointF sc = phys.saucerCenter();
        const double sr = phys.saucerRadius();
        const bool urgent = m_backend->storyChapter() == 5 && !m_backend->multiballActive();
        const double pulse = urgent ? (0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 3.0)) : phys.saucerGlow();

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

        QFont cf("monospace");
        cf.setPixelSize(8);
        cf.setBold(true);
        p->setFont(cf);
        p->setPen(urgent ? cyan : accent);
        p->drawText(QRectF(sc.x() - 36, sc.y() + sr + 3, 72, 13), Qt::AlignCenter, QStringLiteral("CLOCK LOCK"));
    }

    // Slingshot active elastic bands & glossy decks.
    auto drawSling = [&](QPolygonF tri, QPointF a, QPointF b, double flash) {
        QColor fill = accent;
        fill.setAlphaF(0.18 + 0.48 * flash);
        p->setBrush(fill);
        p->setPen(QPen(accent.darker(130), 1.0));
        p->drawPolygon(tri);

        QColor sc = flash > 0.05 ? QColor("#ffffff") : accent;
        p->setPen(QPen(sc, 5.0 + flash * 2.5, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(a, b);
    };
    drawSling(QPolygonF({{92, 694}, {92, 786}, {148, 822}}), {92, 694}, {148, 822}, phys.leftSlingshotFlash());
    drawSling(QPolygonF({{412, 694}, {412, 786}, {356, 822}}), {412, 694}, {356, 822}, phys.rightSlingshotFlash());

    // 3 Tesla Coil Pop Bumpers.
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

    // Left 1-9-5 Flux Drop Targets.
    QFont tgtFont("monospace");
    tgtFont.setPixelSize(10);
    tgtFont.setBold(true);
    p->setFont(tgtFont);
    for (const auto &d : phys.dropTargets()) {
        QColor col = d.dropped ? QColor("#2a3242") : (d.flash > 0.1 ? QColor("#ffffff") : accent);
        p->setPen(QPen(col, d.dropped ? 3.0 : 7.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(d.a, d.b);
        const QPointF mid = (d.a + d.b) * 0.5;
        p->setPen(d.dropped ? QColor("#4d5970") : accent);
        p->drawText(QRectF(mid.x() + 10, mid.y() - 8, 16, 16), Qt::AlignCenter, d.label);
    }

    // Right Bully targets + Upper Time Sector G-P-U targets.
    for (const auto &s : phys.standupTargets()) {
        if (s.isUpperSector) {
            const QColor col = s.flash > 0.1 ? QColor("#ffffff") : (s.lit ? accent : cyan);
            p->setPen(QPen(col, 6.5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(s.a, s.b);
            const QPointF mid = (s.a + s.b) * 0.5;
            QFont uf("monospace");
            uf.setPixelSize(9);
            uf.setBold(true);
            p->setFont(uf);
            p->setPen(s.lit ? accent : QColor("#dbe8ff"));
            p->drawText(QRectF(mid.x() - 8, mid.y() - 18, 16, 13), Qt::AlignCenter, s.label);
        } else {
            QColor col = s.flash > 0.1 ? QColor("#ffffff") : (m_backend->storyChapter() == 3 ? cyan : accent);
            p->setPen(QPen(col, 6.5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(s.a, s.b);
        }
    }

    drawSpinner(p, accent, cyan);

    // Spring Plunger assembly in right shooter lane (tracks physical striker position).
    {
        const double pull = phys.plungerPull();
        const double headY = phys.plungerHeadY();
        const double bottomY = 994.0;
        p->setPen(QPen(QColor("#8e9bb4"), 2.2));
        const int coils = 8;
        for (int i = 0; i < coils; ++i) {
            const double y0 = headY + 6.0 + (bottomY - headY - 6.0) * (static_cast<double>(i) / coils);
            const double y1 = headY + 6.0 + (bottomY - headY - 6.0) * (static_cast<double>(i + 1) / coils);
            const double x0 = (i % 2 == 0) ? 495.0 : 515.0;
            const double x1 = (i % 2 == 0) ? 515.0 : 495.0;
            p->drawLine(QPointF(x0, y0), QPointF(x1, y1));
        }
        p->setBrush(pull > 0.05 ? accent : QColor("#cfd9e8"));
        p->setPen(QPen(QColor("#ffffff"), 1.0));
        p->drawRoundedRect(QRectF(492.0, headY, 26.0, 9.0), 2.0, 2.0);
    }

    drawRampDynamic(p, accent, cyan);
    drawPortalRampDynamic(p, accent, cyan);

    for (const auto &ball : phys.balls())
        if (!ball.onRamp)
            drawBall(p, ball, accent);

    for (const auto &f : phys.flippers())
        drawFlipper(p, f, accent);

    for (const auto &ball : phys.balls())
        if (ball.onRamp)
            drawBall(p, ball, accent);

    for (const auto &sp : phys.sparks()) {
        const double alpha = qBound(0.0, sp.life / sp.maxLife, 1.0);
        QColor sc = sp.accentColor ? accent : cyan;
        sc.setAlphaF(alpha);
        p->setBrush(sc);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(sp.x, sp.y), 2.5 * alpha + 0.8, 2.5 * alpha + 0.8);
    }

    drawLightningOverlay(p, accent, cyan);
    p->restore();
}
