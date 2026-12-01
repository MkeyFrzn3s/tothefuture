#include "playfielditem.h"

#include "backend.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QtMath>
#include <algorithm>
#include <cmath>

PlayfieldItem::PlayfieldItem(QQuickItem *parent)
    : QQuickPaintedItem(parent),
      m_bgArt(":/art/playfield_bg.jpg") {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
    setOpaquePainting(false);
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

void PlayfieldItem::drawBackgroundArt(QPainter *p, const QColor &accent, const QColor &cyan) const {
    // Deep obsidian cabinet gradient.
    QLinearGradient bg(0, 0, 0, TableMetrics::Height);
    bg.setColorAt(0.0, QColor("#0a0d14"));
    bg.setColorAt(0.5, QColor("#0f131d"));
    bg.setColorAt(1.0, QColor("#080a10"));
    p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), bg);

    // Painted realistic playfield character & Cybertruck artwork, framed cleanly
    // inside the active playfield with soft edge darkening so balls & lamps pop!
    if (!m_bgArt.isNull()) {
        p->save();
        p->setOpacity(0.56);
        const QRectF artRect(18.0, 48.0, 468.0, 840.0);
        p->drawImage(artRect, m_bgArt);
        p->restore();

        // Dark radial vignette keeps the upper rollovers, bumpers, and lower flippers high-contrast.
        QRadialGradient vig(252.0, 520.0, 520.0);
        vig.setColorAt(0.0, QColor(8, 10, 16, 48));
        vig.setColorAt(0.65, QColor(8, 10, 16, 118));
        vig.setColorAt(1.0, QColor(8, 10, 16, 215));
        p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), vig);
    }

    // Dynamic Time Era atmospheric wash (1955 PAST = warm amber; 2085 FUTURE = hyper cyan).
    if (m_backend) {
        const QString era = m_backend->timeEra();
        if (era == "1955") {
            QColor warm("#FF9500");
            warm.setAlpha(m_backend->eraWarpActive() ? 38 : 18);
            p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), warm);
        } else if (era == "2085") {
            QColor fut = cyan;
            fut.setAlpha(m_backend->eraWarpActive() ? 42 : 20);
            p->fillRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), fut);
        }
    }

    // Subtle synth-blueprint perspective grid across the playfield.
    p->save();
    QColor gridCol = accent;
    gridCol.setAlpha(15);
    p->setPen(QPen(gridCol, 1.0));
    for (double y = 100.0; y < 960.0; y += 44.0)
        p->drawLine(QPointF(18.0, y), QPointF(486.0, y));
    for (double x = 52.0; x < 486.0; x += 48.0)
        p->drawLine(QPointF(x, 60.0), QPointF(x, 960.0));
    p->restore();
}

void PlayfieldItem::drawChromePost(QPainter *p, QPointF pos, double radius, const QColor &accent) const {
    p->save();
    // Soft shadow.
    p->setBrush(QColor(0, 0, 0, 140));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(pos.x() + 1.5, pos.y() + 2.0), radius + 1.0, radius + 1.0);

    // Outer rubber sleeve.
    p->setBrush(QColor("#1e2533"));
    p->setPen(QPen(accent.darker(120), 1.3));
    p->drawEllipse(pos, radius, radius);

    // Machined chrome cap bolt.
    QRadialGradient cap(pos.x() - radius * 0.3, pos.y() - radius * 0.3, radius * 1.1);
    cap.setColorAt(0.0, QColor("#ffffff"));
    cap.setColorAt(0.55, QColor("#9fb0c9"));
    cap.setColorAt(1.0, QColor("#364154"));
    p->setBrush(cap);
    p->setPen(Qt::NoPen);
    p->drawEllipse(pos, radius * 0.58, radius * 0.58);
    p->restore();
}

void PlayfieldItem::drawBallChannels(QPainter *p, const QColor &accent, const QColor &cyan) const {
    // Renders recessed 3D metallic pinball channels (shooter trough, upper arch
    // speed-trap orbit, F-L-X rollover grooves, left/right inlane & outlane chutes,
    // and upper-flipper feed channel) so tracks look like physical table grooves.
    p->save();

    auto drawGroove = [&](const QPainterPath &path, double width, const QColor &sheen) {
        // Outer metallic bevel lip.
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(QColor("#2b3446"), width + 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
        // Deep recessed brushed-steel channel bed.
        p->setPen(QPen(QColor("#0a0d14"), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
        // Subtle metallic center reflection ridge along the rolling floor.
        QColor centerCol = sheen;
        centerCol.setAlpha(46);
        p->setPen(QPen(centerCol, width * 0.34, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(path);
    };

    // 1. Plunger shooter lane trough (right side).
    {
        QPainterPath shooter;
        shooter.moveTo(505.0, 982.0);
        shooter.lineTo(505.0, 232.0);
        drawGroove(shooter, 32.0, QColor("#9fb0c9"));
    }

    // 2. Top arch & Left Orbit 88 MPH Speed-Trap channel.
    {
        QPainterPath orbit;
        for (int i = 0; i <= 36; ++i) {
            const double deg = -180.0 * (static_cast<double>(i) / 36.0);
            const double rad = deg * M_PI / 180.0;
            const QPointF pt(271.0 + std::cos(rad) * 234.0, 240.0 + std::sin(rad) * 202.0);
            if (i == 0)
                orbit.moveTo(pt);
            else
                orbit.lineTo(pt);
        }
        orbit.lineTo(37.0, 328.0);
        drawGroove(orbit, 32.0, cyan);
    }

    // 3. Top F-L-X Rollover channel grooves.
    for (double lx : {201.0, 255.0, 309.0}) {
        QPainterPath lane;
        lane.moveTo(lx, 96.0);
        lane.lineTo(lx, 162.0);
        drawGroove(lane, 38.0, accent);
    }

    // 4. Upper-Right Flipper feed channel.
    {
        QPainterPath upperFeed;
        upperFeed.moveTo(476.0, 344.0);
        upperFeed.lineTo(458.0, 428.0);
        upperFeed.lineTo(446.0, 456.0);
        drawGroove(upperFeed, 26.0, cyan);
    }

    // 5. Left & Right Outlane chutes.
    {
        QPainterPath leftOut;
        leftOut.moveTo(36.0, 728.0);
        leftOut.lineTo(36.0, 842.0);
        leftOut.lineTo(166.0, 932.0);
        drawGroove(leftOut, 30.0, accent);

        QPainterPath rightOut;
        rightOut.moveTo(468.0, 692.0);
        rightOut.lineTo(468.0, 842.0);
        rightOut.lineTo(338.0, 932.0);
        drawGroove(rightOut, 30.0, QColor("#8a9ab5"));
    }

    // 6. Left & Right Inlane chutes feeding cleanly onto the conic flippers.
    {
        QPainterPath leftIn;
        leftIn.moveTo(73.0, 710.0);
        leftIn.lineTo(73.0, 796.0);
        leftIn.lineTo(148.0, 856.0);
        drawGroove(leftIn, 32.0, accent);

        QPainterPath rightIn;
        rightIn.moveTo(431.0, 710.0);
        rightIn.lineTo(431.0, 796.0);
        rightIn.lineTo(356.0, 856.0);
        drawGroove(rightIn, 32.0, accent);
    }

    // Recessed dark center drain apron pocket beneath the bottom flippers.
    QPolygonF apronL({{18, 844}, {162, 940}, {190, 998}, {18, 998}});
    QPolygonF apronR({{486, 844}, {342, 940}, {314, 998}, {486, 998}});
    QLinearGradient apronGrad(0, 844, 0, 998);
    apronGrad.setColorAt(0.0, QColor("#151a26"));
    apronGrad.setColorAt(1.0, QColor("#090b10"));
    p->setBrush(apronGrad);
    p->setPen(QPen(QColor("#2c364a"), 1.2));
    p->drawPolygon(apronL);
    p->drawPolygon(apronR);

    p->restore();
}

void PlayfieldItem::drawTimeSector(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;

    // Visually encloses the upper chamber ("TIME SECTOR") with a subtle recessed
    // metallic boundary plate, era-tinted rim lighting, and a central Flux Gate
    // portal separating the Upper Time Sector from the Lower Cybertruck playfield.
    p->save();
    const QColor sectorCol = m_backend->timeEra() == "1955" ? QColor("#FF9500")
                           : m_backend->timeEra() == "2085" ? cyan
                                                            : accent;

    // Translucent upper region atmospheric plate.
    QPainterPath upperZone;
    upperZone.moveTo(18.0, 408.0);
    upperZone.lineTo(18.0, 240.0);
    for (int i = 0; i <= 24; ++i) {
        const double deg = -180.0 + 180.0 * (static_cast<double>(i) / 24.0);
        const double rad = deg * M_PI / 180.0;
        upperZone.lineTo(271.0 + std::cos(rad) * 215.0, 240.0 + std::sin(rad) * 185.0);
    }
    upperZone.lineTo(486.0, 346.0);
    upperZone.lineTo(452.0, 466.0);
    upperZone.lineTo(356.0, 452.0);
    upperZone.lineTo(188.0, 450.0);
    upperZone.lineTo(100.0, 422.0);
    upperZone.closeSubpath();

    QColor plateFill = sectorCol;
    plateFill.setAlpha(14);
    p->setBrush(plateFill);
    QColor plateRim = sectorCol;
    plateRim.setAlpha(72);
    p->setPen(QPen(plateRim, 1.4, Qt::DashLine));
    p->drawPath(upperZone);

    // Metallic Time Sector Bulkhead trim along (18, 408) -> (100, 422) -> (188, 458).
    QPainterPath bulkhead;
    bulkhead.moveTo(18.0, 408.0);
    bulkhead.lineTo(100.0, 422.0);
    bulkhead.lineTo(188.0, 458.0);
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(QColor("#0a0c12"), 10.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(bulkhead);
    p->setPen(QPen(QColor("#52607a"), 6.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(bulkhead);
    p->setPen(QPen(sectorCol, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(bulkhead);

    // Glowing Flux Gate threshold markers across the center opening (194..352).
    const double pulse = 0.45 + 0.45 * std::sin(m_backend->fluxPulse() * 2.0);
    QColor gateCol = sectorCol;
    gateCol.setAlphaF(0.28 + 0.35 * pulse);
    p->setPen(QPen(gateCol, 2.0, Qt::DotLine));
    p->drawLine(QPointF(196.0, 452.0), QPointF(352.0, 452.0));

    // Engraved "TIME SECTOR" badge on the bulkhead entrance.
    QFont tf("monospace");
    tf.setPixelSize(8);
    tf.setBold(true);
    p->setFont(tf);
    QColor labelCol = sectorCol;
    labelCol.setAlpha(205);
    p->setPen(labelCol);
    p->drawText(QRectF(196.0, 412.0, 156.0, 14.0), Qt::AlignCenter,
                QString("TIME SECTOR  •  %1").arg(m_backend->timeEra()));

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

    // Overhead chrome spinner mounting wire & twin posts.
    p->setPen(QPen(QColor("#8ea2bd"), 2.0));
    p->drawLine(QPointF(-halfW, 0.0), QPointF(halfW, 0.0));

    // Perspective-foreshortened spinning steel blade (cos(angle) gives 3D flip!).
    const double projH = std::max(2.0, std::abs(std::cos(sp.angle)) * 11.0);
    QColor bladeCol = sp.flash > 0.1 ? QColor("#FFFFFF") : (sp.angularVel > 5.0 ? cyan : QColor("#b8c7dc"));
    QLinearGradient bladeGrad(0, -projH, 0, projH);
    bladeGrad.setColorAt(0.0, bladeCol.lighter(125));
    bladeGrad.setColorAt(0.5, bladeCol);
    bladeGrad.setColorAt(1.0, QColor("#364154"));
    p->setBrush(bladeGrad);
    p->setPen(QPen(sp.flash > 0.1 ? accent : QColor("#eef4ff"), 1.2));
    p->drawRoundedRect(QRectF(-halfW + 3.0, -projH, (halfW - 3.0) * 2.0, projH * 2.0), 2.0, 2.0);

    // Mini lightning stripe across spinner plate.
    if (projH > 4.5) {
        p->setPen(QPen(accent, 1.5));
        p->drawLine(QPointF(-halfW + 6.0, 0.0), QPointF(halfW - 6.0, 0.0));
    }

    p->restore();

    drawChromePost(p, sp.a, 4.5, accent);
    drawChromePost(p, sp.b, 4.5, accent);

    // Compact callout label.
    p->save();
    QFont sf("monospace");
    sf.setPixelSize(8);
    sf.setBold(true);
    p->setFont(sf);
    p->setPen(sp.flash > 0.1 ? QColor("#ffffff") : cyan);
    p->drawText(QRectF(mid.x() - 32, mid.y() + 14, 64, 12), Qt::AlignCenter, QStringLiteral("SPINNER"));
    p->restore();
}

void PlayfieldItem::drawFluxCore(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;

    const QPointF center(252.0, 488.0);
    const double pulse = 0.55 + 0.45 * std::sin(m_backend->fluxPulse());
    const int chapter = m_backend->storyChapter();

    p->save();
    // Outer ambient flux glow.
    QRadialGradient glow(center, 96.0);
    QColor g0 = m_backend->multiballActive() ? cyan : accent;
    g0.setAlphaF(0.20 + 0.14 * pulse);
    glow.setColorAt(0.0, g0);
    glow.setColorAt(1.0, Qt::transparent);
    p->setBrush(glow);
    p->setPen(Qt::NoPen);
    p->drawEllipse(center, 96.0, 96.0);

    // Octagonal Flux Capacitor housing.
    QPainterPath oct;
    for (int i = 0; i < 8; ++i) {
        const double a = (i * 45.0 + 22.5) * M_PI / 180.0;
        const QPointF pt(center.x() + std::cos(a) * 56.0, center.y() + std::sin(a) * 56.0);
        if (i == 0)
            oct.moveTo(pt);
        else
            oct.lineTo(pt);
    }
    oct.closeSubpath();
    p->setBrush(QColor("#141824"));
    QColor border = accent;
    border.setAlpha(155);
    p->setPen(QPen(border, 2.0));
    p->drawPath(oct);

    // Iconic Y-shaped Flux Capacitor plasma channels.
    const QPointF topLeft(center.x() - 28.0, center.y() - 24.0);
    const QPointF topRight(center.x() + 28.0, center.y() - 24.0);
    const QPointF bottom(center.x(), center.y() + 34.0);

    QColor beamOuter = accent;
    beamOuter.setAlphaF(0.35 + 0.45 * pulse);
    p->setPen(QPen(beamOuter, 8.0, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(topLeft, center);
    p->drawLine(topRight, center);
    p->drawLine(bottom, center);

    QColor beamCore = QColor("#FFFFFF");
    beamCore.setAlphaF(0.65 + 0.35 * pulse);
    p->setPen(QPen(beamCore, 2.5, Qt::SolidLine, Qt::RoundCap));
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
        const QPointF pt(center.x() + std::cos(rad) * 76.0, center.y() + std::sin(rad) * 76.0);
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

    // Story Loop badge inside top of Flux Core.
    if (m_backend->storyLoop() > 1) {
        QFont loopFont("monospace");
        loopFont.setPixelSize(10);
        loopFont.setBold(true);
        p->setFont(loopFont);
        p->setPen(accent);
        p->drawText(QRectF(center.x() - 40, center.y() - 46, 80, 16), Qt::AlignCenter,
                    QString("LOOP %1").arg(m_backend->storyLoop()));
    }
    p->restore();
}

void PlayfieldItem::drawCybertruckArt(QPainter *p, const QColor &accent, const QColor &cyan, int speedMph) const {
    // Inlaid Playfield Digital Time Circuits & Speedometer ("00 -> 88 MPH") +
    // electric tire trails under the painted Cybertruck artwork.
    const double cx = 252.0;
    const double cy = 720.0;
    const double charge = qBound(0.0, speedMph / 88.0, 1.0);

    p->save();

    // Glowing twin tire tracks when speed builds up (flame/electric trails at 88 MPH).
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

    // Fallback vector Cybertruck if artwork failed to load.
    if (m_bgArt.isNull()) {
        QPolygonF body;
        body << QPointF(cx - 76.0, cy - 26.0)
             << QPointF(cx - 70.0, cy - 44.0)
             << QPointF(cx - 6.0, cy - 70.0)
             << QPointF(cx + 76.0, cy - 50.0)
             << QPointF(cx + 78.0, cy - 26.0);
        p->setBrush(QColor("#3c4658"));
        p->setPen(QPen(accent, 1.8));
        p->drawPolygon(body);
    }

    // Inlaid Playfield Digital Time-Circuits Speedometer ("00 -> 88 MPH" + Active Era).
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

    // "FLUX SHIELD" Ball Save insert between the bottom flippers.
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

void PlayfieldItem::drawHabitrail(QPainter *p, const QVector<QPointF> &pts, const QColor &railTint,
                                  const QColor &glowColor, double glow) const {
    if (pts.size() < 2)
        return;

    // Build parallel left/right chrome wireform rails offset +-9.5px from centerline,
    // plus cast shadow underneath and structural cross-rungs like a real habitrail ramp!
    QPainterPath centerPath, leftRail, rightRail;
    const double halfTrack = 9.5;
    QVector<QPointF> leftPts, rightPts;
    leftPts.reserve(pts.size());
    rightPts.reserve(pts.size());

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
        if (i == 0) {
            centerPath.moveTo(pts[i]);
            leftRail.moveTo(leftPts[i]);
            rightRail.moveTo(rightPts[i]);
        } else {
            centerPath.lineTo(pts[i]);
            leftRail.lineTo(leftPts[i]);
            rightRail.lineTo(rightPts[i]);
        }
    }

    p->save();
    p->setBrush(Qt::NoBrush);

    // 1. Cast drop shadow on playfield below so the wireform clearly floats elevated.
    p->save();
    p->translate(7.0, 11.0);
    p->setPen(QPen(QColor(0, 0, 0, 105), 22.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(centerPath);
    p->restore();

    // 2. Translucent tinted plexiglass / brushed-steel ramp floor bed.
    QColor bed = glowColor;
    bed.setAlphaF(0.11 + 0.22 * glow);
    p->setPen(QPen(bed, 19.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPath(centerPath);

    // 3. Structural wireform cross-rungs / U-brackets along the track.
    QColor rungCol = railTint;
    rungCol.setAlpha(155);
    p->setPen(QPen(rungCol, 2.0, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i + 1 < pts.size(); ++i) {
        const double segLen = std::hypot(pts[i + 1].x() - pts[i].x(), pts[i + 1].y() - pts[i].y());
        const int rungs = std::max(1, static_cast<int>(segLen / 34.0));
        for (int r = 0; r < rungs; ++r) {
            const double u = static_cast<double>(r) / rungs;
            const QPointF pL = leftPts[i] + (leftPts[i + 1] - leftPts[i]) * u;
            const QPointF pR = rightPts[i] + (rightPts[i + 1] - rightPts[i]) * u;
            p->drawLine(pL, pR);
        }
    }

    // 4. Twin 3D chrome cylindrical wire rails (dark backing + metallic body + bright glint).
    const QColor bodyCol = glow > 0.08 ? glowColor : railTint;
    for (const auto &rail : {leftRail, rightRail}) {
        p->setPen(QPen(QColor("#141a26"), 4.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(rail);
        p->setPen(QPen(bodyCol, 2.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(rail);
        p->setPen(QPen(QColor(255, 255, 255, 190), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPath(rail);
    }

    p->restore();
}

void PlayfieldItem::drawRamp(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const auto &pts = m_backend->physics().rampPath();
    if (pts.size() < 2)
        return;

    const double glow = m_backend->physics().rampGlow();
    const bool chapterHighlight = (m_backend->storyChapter() == 1 || m_backend->storyChapter() == 4 ||
                                   (m_backend->storyChapter() == 5 && m_backend->multiballActive()));
    const double pulse = chapterHighlight ? (0.4 + 0.4 * std::sin(m_backend->fluxPulse() * 2.0)) : 0.15;

    drawHabitrail(p, pts, QColor("#b4c4db"), accent, std::max(glow, pulse * 0.45));

    p->save();
    // Animated entry chevron at the Cybertruck Ramp mouth (pointing left-up from upper flipper).
    QColor arrowCol = chapterHighlight ? accent : cyan;
    arrowCol.setAlphaF(0.55 + 0.45 * std::max(glow, pulse));
    p->setBrush(arrowCol);
    p->setPen(Qt::NoPen);
    QPolygonF arrow;
    arrow << QPointF(108.0, 378.0) << QPointF(126.0, 368.0) << QPointF(122.0, 378.0) << QPointF(126.0, 388.0);
    p->drawPolygon(arrow);

    // Ramp callout label.
    QFont rf("monospace");
    rf.setPixelSize(9);
    rf.setBold(true);
    p->setFont(rf);
    p->setPen(arrowCol);
    p->drawText(QRectF(128.0, 368.0, 82.0, 20.0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("CYBER RAMP"));
    p->restore();
}

void PlayfieldItem::drawPortalRamp(QPainter *p, const QColor &accent, const QColor &cyan) const {
    if (!m_backend)
        return;
    const auto &pts = m_backend->physics().portalRampPath();
    if (pts.size() < 2)
        return;

    const double glow = m_backend->physics().portalRampGlow();
    const double pulse = 0.35 + 0.35 * std::sin(m_backend->fluxPulse() * 2.2);
    const QColor portalCol = m_backend->timeEra() == "1955" ? QColor("#FF9500") : cyan;

    drawHabitrail(p, pts, portalCol.lighter(115), portalCol, std::max(glow, pulse * 0.45));

    p->save();
    // Rotating Time-Warp Vortex Portal ring at upper-right summit (386, 102).
    const QPointF vortex(386.0, 102.0);
    QRadialGradient vg(vortex, 34.0);
    QColor v0 = portalCol;
    v0.setAlphaF(0.32 + 0.42 * std::max(glow, pulse));
    vg.setColorAt(0.0, v0);
    vg.setColorAt(1.0, Qt::transparent);
    p->setBrush(vg);
    p->setPen(Qt::NoPen);
    p->drawEllipse(vortex, 34.0, 34.0);

    p->save();
    p->translate(vortex);
    p->rotate(m_backend->fluxPulse() * 57.3);
    p->setPen(QPen(portalCol, 2.0, Qt::DashLine));
    p->setBrush(Qt::NoBrush);
    p->drawEllipse(QPointF(0, 0), 21.0, 21.0);
    p->setPen(QPen(accent, 1.6, Qt::DotLine));
    p->drawEllipse(QPointF(0, 0), 13.0, 13.0);
    p->restore();

    QFont vf("monospace");
    vf.setPixelSize(8);
    vf.setBold(true);
    p->setFont(vf);
    p->setPen(QColor("#FFFFFF"));
    p->drawText(QRectF(vortex.x() - 24, vortex.y() - 7, 48, 14), Qt::AlignCenter,
                m_backend->timeEra() == "1955" ? QStringLiteral("2085") : QStringLiteral("1955"));

    // Entry chevron & label at right-center mouth (aimed from bottom-left flipper tip!).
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

void PlayfieldItem::drawFlipper(QPainter *p, const Flipper &f, const QColor &accent) const {
    p->save();
    p->translate(f.pivot);
    p->rotate(f.angle * 180.0 / M_PI);

    // Sleek conic pinball bat: wide circular hub tapering sharply to a pointed tip.
    const double r0 = f.baseRadius;
    const double r1 = f.tipRadius;
    const double len = f.length;

    // Subtle drop shadow underneath flipper.
    QPainterPath shadow;
    shadow.moveTo(0.0, -r0);
    shadow.lineTo(len, -r1);
    shadow.arcTo(QRectF(len - r1, -r1, r1 * 2.0, r1 * 2.0), 90.0, -180.0);
    shadow.lineTo(0.0, r0);
    shadow.arcTo(QRectF(-r0, -r0, r0 * 2.0, r0 * 2.0), -90.0, -180.0);
    shadow.closeSubpath();

    p->save();
    p->translate(2.0, 3.0);
    p->setBrush(QColor(0, 0, 0, 130));
    p->setPen(Qt::NoPen);
    p->drawPath(shadow);
    p->restore();

    // Outer neon rubber band in live Omarchy accent.
    QLinearGradient rubber(0, -r0, 0, r0);
    rubber.setColorAt(0.0, f.pressed ? accent.lighter(130) : accent.lighter(112));
    rubber.setColorAt(0.5, accent);
    rubber.setColorAt(1.0, accent.darker(140));
    p->setBrush(rubber);
    p->setPen(QPen(QColor("#ffffff"), 1.3));
    p->drawPath(shadow);

    // Inner conic brushed-chrome core matching the exact taper.
    const double ir0 = r0 * 0.68;
    const double ir1 = r1 * 0.55;
    QPainterPath core;
    core.moveTo(0.0, -ir0);
    core.lineTo(len - 2.0, -ir1);
    core.arcTo(QRectF(len - 2.0 - ir1, -ir1, ir1 * 2.0, ir1 * 2.0), 90.0, -180.0);
    core.lineTo(0.0, ir0);
    core.arcTo(QRectF(-ir0, -ir0, ir0 * 2.0, ir0 * 2.0), -90.0, -180.0);
    core.closeSubpath();

    QLinearGradient chrome(0, -ir0, 0, ir0);
    chrome.setColorAt(0.0, QColor("#2a3242"));
    chrome.setColorAt(0.4, QColor("#121620"));
    chrome.setColorAt(1.0, QColor("#090b10"));
    p->setBrush(chrome);
    p->setPen(Qt::NoPen);
    p->drawPath(core);

    // Machined metallic pivot bolt with specular glint.
    QRadialGradient hub(-1.5, -1.5, 6.0);
    hub.setColorAt(0.0, QColor("#ffffff"));
    hub.setColorAt(0.6, QColor("#a8b6cc"));
    hub.setColorAt(1.0, QColor("#3c4658"));
    p->setBrush(hub);
    p->setPen(QPen(QColor("#0a0c12"), 1.2));
    p->drawEllipse(QPointF(0.0, 0.0), 5.5, 5.5);

    p->restore();
}

void PlayfieldItem::drawBall(QPainter *p, const PinballBall &b, const QColor &accent) const {
    p->save();

    // Neon motion trail.
    if (b.trail.size() >= 2) {
        for (int i = 1; i < b.trail.size(); ++i) {
            const double alpha = (1.0 - static_cast<double>(i) / b.trail.size()) * (b.onRamp ? 0.55 : 0.28);
            QColor tc = b.onRamp ? accent : QColor("#7CE8FF");
            tc.setAlphaF(alpha);
            p->setPen(QPen(tc, b.radius * (1.2 - 0.8 * i / b.trail.size()), Qt::SolidLine, Qt::RoundCap));
            p->drawLine(b.trail[i - 1], b.trail[i]);
        }
    }

    // Soft drop shadow on the playfield.
    p->setBrush(QColor(0, 0, 0, b.onRamp ? 95 : 135));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(b.x + (b.onRamp ? 6.0 : 2.5), b.y + (b.onRamp ? 8.0 : 3.5)), b.radius, b.radius);

    // Chrome steel sphere with live Omarchy accent reflection.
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

        // Jagged 1.21 GW lightning bolt from top of Clock Tower down to the Flux Core!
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
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setRenderHint(QPainter::SmoothPixmapTransform, true);

    const double w = width();
    const double h = height();
    if (w <= 2.0 || h <= 2.0)
        return;

    const QColor accent = m_accent.isValid() ? m_accent : QColor("#FFD60A");
    const QColor cyan("#38E8FF");

    // Uniform aspect-ratio transform so the vertical table fills rotated monitors cleanly.
    const double scale = std::min(w / TableMetrics::Width, h / TableMetrics::Height);
    const double tableW = TableMetrics::Width * scale;
    const double tableH = TableMetrics::Height * scale;
    const double offsetX = (w - tableW) * 0.5;
    const double offsetY = (h - tableH) * 0.5;

    p->save();
    p->translate(offsetX, offsetY);
    p->scale(scale, scale);

    // Clip cabinet to Hyprland-matched corner rounding.
    QPainterPath clipPath;
    clipPath.addRoundedRect(QRectF(0, 0, TableMetrics::Width, TableMetrics::Height), m_cornerRadius, m_cornerRadius);
    p->setClipPath(clipPath);

    if (m_backend)
        p->translate(m_backend->physics().shakeX(), m_backend->physics().shakeY());

    drawBackgroundArt(p, accent, cyan);
    drawBallChannels(p, accent, cyan);

    if (m_backend) {
        const auto &phys = m_backend->physics();
        drawTimeSector(p, accent, cyan);
        drawFluxCore(p, accent, cyan);
        drawCybertruckArt(p, accent, cyan, m_backend->speedMph());

        // Left Outlane Flux Kickback indicator.
        {
            const bool lit = phys.kickbackLit();
            const double flash = phys.kickbackFlash();
            QColor kc = lit || flash > 0.05 ? accent : QColor("#2a3242");
            kc.setAlphaF(lit ? 0.85 : (flash > 0.05 ? flash : 0.35));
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
            QColor fill = lit ? accent : QColor("#181e2b");
            p->setBrush(fill);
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

            QRadialGradient sg(sc, sr * 1.9);
            QColor scCol = urgent ? cyan : accent;
            scCol.setAlphaF(0.25 + 0.55 * pulse);
            sg.setColorAt(0.0, scCol);
            sg.setColorAt(1.0, Qt::transparent);
            p->setBrush(sg);
            p->setPen(Qt::NoPen);
            p->drawEllipse(sc, sr * 1.9, sr * 1.9);

            p->setBrush(QColor("#0a0c12"));
            p->setPen(QPen(urgent ? cyan : accent, 2.5));
            p->drawEllipse(sc, sr, sr);

            // 10:04 clock hands inside the saucer!
            p->setPen(QPen(QColor("#ffffff"), 2.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(sc, QPointF(sc.x() - 7.0, sc.y() - 5.0)); // hour hand ~10
            p->drawLine(sc, QPointF(sc.x() + 4.0, sc.y() - 10.0)); // minute hand ~04

            QFont cf("monospace");
            cf.setPixelSize(8);
            cf.setBold(true);
            p->setFont(cf);
            p->setPen(urgent ? cyan : accent);
            p->drawText(QRectF(sc.x() - 36, sc.y() + sr + 3, 72, 13), Qt::AlignCenter, QStringLiteral("CLOCK LOCK"));
        }

        // Static walls, 3D raised metallic guide rails, and slingshot faces.
        for (const auto &wall : phys.walls()) {
            if (wall.oneWay) {
                // Physical wire one-way gate with hinge pin.
                p->setPen(QPen(QColor("#8ea2bd"), 2.2, Qt::DashLine));
                p->drawLine(wall.a, wall.b);
                drawChromePost(p, wall.a, 4.5, accent);
                continue;
            }
            if (wall.isSlingshot) {
                const double sf = wall.slingshotId == 0 ? phys.leftSlingshotFlash() : phys.rightSlingshotFlash();
                QColor sc = sf > 0.05 ? QColor("#ffffff") : accent;
                p->setPen(QPen(QColor(0, 0, 0, 140), 7.5, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(QPointF(wall.a.x() + 1.5, wall.a.y() + 2.0), QPointF(wall.b.x() + 1.5, wall.b.y() + 2.0));
                p->setPen(QPen(sc, 5.2 + sf * 2.5, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(wall.a, wall.b);
                p->setPen(QPen(QColor("#ffffff"), 1.2, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(wall.a, wall.b);
            } else {
                // Raised 3D brushed-steel rail (shadow + steel body + bright specular top).
                p->setPen(QPen(QColor(0, 0, 0, 130), 6.4, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(QPointF(wall.a.x() + 1.5, wall.a.y() + 2.0), QPointF(wall.b.x() + 1.5, wall.b.y() + 2.0));
                p->setPen(QPen(QColor("#3c485e"), 4.8, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(wall.a, wall.b);
                p->setPen(QPen(QColor("#b8c8df"), 1.6, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(wall.a, wall.b);
            }
        }

        // Bolted chrome posts with rubber sleeves on key lane divider tips & slingshot corners.
        for (const QPointF &post : QVector<QPointF>{
                 {174, 102}, {228, 92}, {282, 92}, {336, 102},
                 {174, 160}, {228, 160}, {282, 160}, {336, 160},
                 {54, 736}, {450, 694},
                 {92, 694}, {92, 786}, {148, 822},
                 {412, 694}, {412, 786}, {356, 822},
                 {188, 458}, {108, 344}}) {
            drawChromePost(p, post, 5.0, accent);
        }

        // Slingshot inner glossy plastic decks.
        auto drawSlingBody = [&](QPolygonF tri, double flash) {
            QLinearGradient sg(tri[0], tri[2]);
            QColor c0 = accent;
            c0.setAlphaF(0.22 + 0.50 * flash);
            QColor c1("#141a26");
            c1.setAlphaF(0.82);
            sg.setColorAt(0.0, c0);
            sg.setColorAt(1.0, c1);
            p->setBrush(sg);
            p->setPen(QPen(accent.darker(130), 1.2));
            p->drawPolygon(tri);
        };
        drawSlingBody(QPolygonF({{92, 694}, {92, 786}, {148, 822}}), phys.leftSlingshotFlash());
        drawSlingBody(QPolygonF({{412, 694}, {412, 786}, {356, 822}}), phys.rightSlingshotFlash());

        // 3 Tesla Coil Pop Bumpers.
        for (const auto &b : phys.bumpers()) {
            const double r = b.radius + b.flash * 4.0;
            QRadialGradient bg(b.center, r * 1.55);
            QColor glow = b.flash > 0.05 ? QColor("#ffffff") : accent;
            glow.setAlphaF(0.22 + 0.55 * b.flash);
            bg.setColorAt(0.0, glow);
            bg.setColorAt(1.0, Qt::transparent);
            p->setBrush(bg);
            p->setPen(Qt::NoPen);
            p->drawEllipse(b.center, r * 1.55, r * 1.55);

            p->setBrush(b.flash > 0.2 ? accent : QColor("#181e2c"));
            p->setPen(QPen(b.flash > 0.2 ? QColor("#ffffff") : accent, 3.0));
            p->drawEllipse(b.center, r, r);

            p->setBrush(QColor("#0d111a"));
            p->setPen(QPen(cyan, 1.5));
            p->drawEllipse(b.center, r * 0.52, r * 0.52);

            // Mini lightning bolt symbol inside each Tesla bumper.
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

        // Standup targets: Right Bully targets + Upper Time Sector G-P-U targets!
        for (const auto &s : phys.standupTargets()) {
            if (s.isUpperSector) {
                const QColor col = s.flash > 0.1 ? QColor("#ffffff") : (s.lit ? accent : cyan);
                p->setPen(QPen(QColor("#0a0c12"), 10.0, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(s.a, s.b);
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

        // Kinetic 1.21 GW Flux Spinner in the Upper Time Sector.
        drawSpinner(p, accent, cyan);

        // Spring Plunger assembly in right shooter lane.
        {
            const double pull = phys.plungerPull();
            const double headY = TableMetrics::PlungerRestY + pull * TableMetrics::PlungerMaxPull;
            const double bottomY = 994.0;

            // Spring coils.
            p->setPen(QPen(QColor("#8e9bb4"), 2.2));
            const int coils = 8;
            for (int i = 0; i < coils; ++i) {
                const double y0 = headY + 6.0 + (bottomY - headY - 6.0) * (static_cast<double>(i) / coils);
                const double y1 = headY + 6.0 + (bottomY - headY - 6.0) * (static_cast<double>(i + 1) / coils);
                const double x0 = (i % 2 == 0) ? 495.0 : 515.0;
                const double x1 = (i % 2 == 0) ? 515.0 : 495.0;
                p->drawLine(QPointF(x0, y0), QPointF(x1, y1));
            }
            // Plunger striker tip.
            p->setBrush(pull > 0.05 ? accent : QColor("#cfd9e8"));
            p->setPen(QPen(QColor("#ffffff"), 1.0));
            p->drawRoundedRect(QRectF(492.0, headY, 26.0, 9.0), 2.0, 2.0);
        }

        // Elevated Cybertruck Steel Ramp (left) & Time Portal Ramp (right -> Era Warp!).
        drawRamp(p, accent, cyan);
        drawPortalRamp(p, accent, cyan);

        // Balls on playfield (below ramp) first, then flippers, then elevated ramp balls.
        for (const auto &ball : phys.balls())
            if (!ball.onRamp)
                drawBall(p, ball, accent);

        for (const auto &f : phys.flippers())
            drawFlipper(p, f, accent);

        for (const auto &ball : phys.balls())
            if (ball.onRamp)
                drawBall(p, ball, accent);

        // Impact spark particles.
        for (const auto &sp : phys.sparks()) {
            const double alpha = qBound(0.0, sp.life / sp.maxLife, 1.0);
            QColor sc = sp.accentColor ? accent : cyan;
            sc.setAlphaF(alpha);
            p->setBrush(sc);
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(sp.x, sp.y), 2.5 * alpha + 0.8, 2.5 * alpha + 0.8);
        }

        drawLightningOverlay(p, accent, cyan);
    }

    // Crisp outer cabinet border in Omarchy accent.
    QColor frameCol = accent;
    frameCol.setAlpha(110);
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(frameCol, 2.0));
    p->drawRoundedRect(QRectF(1.0, 1.0, TableMetrics::Width - 2.0, TableMetrics::Height - 2.0),
                       m_cornerRadius, m_cornerRadius);

    p->restore();
}
