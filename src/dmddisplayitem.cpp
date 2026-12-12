#include "dmddisplayitem.h"

#include "backend.h"

#include <QLinearGradient>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

DmdDisplayItem::DmdDisplayItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
    setOpaquePainting(true);
    m_paintThrottle.start();
}

void DmdDisplayItem::updateTextureBudget() {
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const int physW = std::max(1, static_cast<int>(std::round(width() * dpr)));
    const int physH = std::max(1, static_cast<int>(std::round(height() * dpr)));
    // Cap DMD software backing texture to crisp arcade HD (<= 1280x240) so large
    // briefing fonts stay razor-sharp while 4K portrait never wastes CPU!
    constexpr int MaxDmdW = 1280;
    constexpr int MaxDmdH = 240;
    const double shrink = std::min(1.0, std::min(static_cast<double>(MaxDmdW) / physW,
                                                 static_cast<double>(MaxDmdH) / physH));
    const QSize target(std::max(1, static_cast<int>(std::round(physW * shrink))),
                       std::max(1, static_cast<int>(std::round(physH * shrink))));
    if (textureSize() != target)
        setTextureSize(target);
}

void DmdDisplayItem::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        updateTextureBudget();
}

void DmdDisplayItem::itemChange(ItemChange change, const ItemChangeData &value) {
    QQuickPaintedItem::itemChange(change, value);
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange)
        updateTextureBudget();
}

QObject *DmdDisplayItem::backendObject() const {
    return m_backend;
}

void DmdDisplayItem::setBackendObject(QObject *obj) {
    auto *next = qobject_cast<Backend *>(obj);
    if (m_backend == next)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = next;
    if (m_backend) {
        // Throttle routine animation ticks to ~30 Hz (authentic arcade DMD cadence) while
        // HUD/state changes repaint immediately with zero delay!
        connect(m_backend, &Backend::frameUpdated, this, [this] {
            if (m_paintThrottle.elapsed() >= 33) {
                m_paintThrottle.restart();
                update();
            }
        });
        connect(m_backend, &Backend::hudChanged, this, [this] {
            m_paintThrottle.restart();
            update();
        });
        connect(m_backend, &Backend::stateChanged, this, [this] {
            m_paintThrottle.restart();
            update();
        });
    }
    emit backendChanged();
    update();
}

void DmdDisplayItem::setAccent(const QColor &color) {
    if (m_accent == color)
        return;
    m_accent = color;
    emit accentChanged();
    update();
}

void DmdDisplayItem::ensureDotMask(int w, int h) {
    const QSize sz(w, h);
    if (!m_dotMask.isNull() && m_dotMaskSize == sz)
        return;

    // Pre-bake a crisp 1990s dot-matrix LED aperture grille + glass vignette
    // once on resize so 60 FPS blitting adds virtually zero CPU overhead!
    m_dotMask = QImage(sz, QImage::Format_ARGB32_Premultiplied);
    m_dotMask.fill(Qt::transparent);

    QPainter mp(&m_dotMask);
    // Subtle dark pixel-gap scanlines & vertical dot dividers (3px pitch) — gentle enough
    // that large briefing text stays razor-sharp and easy to read!
    mp.setPen(QColor(5, 7, 12, 82));
    for (int y = 0; y < h; y += 3)
        mp.drawLine(0, y, w, y);
    mp.setPen(QColor(5, 7, 12, 54));
    for (int x = 0; x < w; x += 3)
        mp.drawLine(x, 0, x, h);

    // Recessed tinted glass diagonal sheen + dark inner bezel shadow.
    QLinearGradient glare(0, 0, w * 0.65, h);
    glare.setColorAt(0.0, QColor(255, 255, 255, 24));
    glare.setColorAt(0.32, QColor(255, 255, 255, 4));
    glare.setColorAt(0.50, QColor(255, 255, 255, 0));
    glare.setColorAt(1.0, QColor(0, 0, 0, 52));
    mp.fillRect(QRect(0, 0, w, h), glare);

    mp.setBrush(Qt::NoBrush);
    mp.setPen(QPen(QColor(0, 0, 0, 185), 4.0));
    mp.drawRect(QRectF(1.0, 1.0, w - 2.0, h - 2.0));

    m_dotMaskSize = sz;
}

void DmdDisplayItem::drawMiniCybertruck(QPainter *p, double x, double y, double s, const QColor &amber,
                                        const QColor &cyan, double wheelPhase, bool flames) const {
    p->save();
    p->translate(x, y);

    // Blazing twin fire tire tracks behind the Cybertruck!
    if (flames) {
        QLinearGradient fg(-85.0 * s, 0.0, -4.0 * s, 0.0);
        fg.setColorAt(0.0, Qt::transparent);
        fg.setColorAt(0.55, QColor(255, 110, 0, 210));
        fg.setColorAt(1.0, QColor(255, 240, 130, 255));
        p->setPen(QPen(QBrush(fg), 3.4 * s, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(-82.0 * s, 8.5 * s), QPointF(-6.0 * s, 8.5 * s));
        p->setPen(QPen(QBrush(fg), 2.2 * s, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(-68.0 * s, 4.5 * s), QPointF(-10.0 * s, 4.5 * s));
    }

    // Iconic stainless-steel polygonal Cybertruck wedge silhouette.
    QPolygonF body;
    body << QPointF(-24.0 * s, 4.0 * s)
         << QPointF(-21.0 * s, -5.0 * s)
         << QPointF(-3.0 * s, -12.5 * s)
         << QPointF(16.0 * s, -4.5 * s)
         << QPointF(24.0 * s, -1.5 * s)
         << QPointF(24.0 * s, 5.5 * s)
         << QPointF(-24.0 * s, 5.5 * s);

    QLinearGradient bg(0, -13.0 * s, 0, 6.0 * s);
    bg.setColorAt(0.0, QColor("#eef5ff"));
    bg.setColorAt(0.5, QColor("#9cb2cc"));
    bg.setColorAt(1.0, QColor("#435268"));
    p->setBrush(bg);
    p->setPen(QPen(amber, 1.3 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawPolygon(body);

    // Tinted cyber window wedge.
    QPolygonF win;
    win << QPointF(-12.0 * s, -4.5 * s)
        << QPointF(-2.5 * s, -10.0 * s)
        << QPointF(10.5 * s, -4.5 * s);
    p->setBrush(QColor("#111926"));
    p->setPen(QPen(cyan, 0.9 * s));
    p->drawPolygon(win);

    // Bright LED front lightbar & red/orange rear lightbar.
    p->setPen(QPen(QColor("#ffffff"), 2.2 * s, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(QPointF(21.5 * s, -2.0 * s), QPointF(25.5 * s, -1.5 * s));
    p->setPen(QPen(QColor("#ff4422"), 2.0 * s, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(QPointF(-23.5 * s, -2.5 * s), QPointF(-20.0 * s, -2.5 * s));

    // Spinning spoked wheels.
    for (double wx : {-13.5 * s, 13.5 * s}) {
        p->setBrush(QColor("#0a0e16"));
        p->setPen(QPen(QColor("#cfdcf0"), 1.6 * s));
        p->drawEllipse(QPointF(wx, 6.2 * s), 5.0 * s, 5.0 * s);
        const double ca = std::cos(wheelPhase) * 3.5 * s;
        const double sa = std::sin(wheelPhase) * 3.5 * s;
        p->setPen(QPen(amber, 1.1 * s));
        p->drawLine(QPointF(wx - ca, 6.2 * s - sa), QPointF(wx + ca, 6.2 * s + sa));
    }
    p->restore();
}

void DmdDisplayItem::drawMiniClockTower(QPainter *p, double cx, double baseY, double h, const QColor &amber,
                                        const QColor &cyan, bool strike, double t) const {
    p->save();
    // Gothic Clock Tower silhouette with glowing 10:04 clock face.
    const double w = h * 0.48;
    p->setBrush(QColor("#1b2434"));
    p->setPen(QPen(amber.darker(115), 1.3));
    p->drawRect(QRectF(cx - w * 0.5, baseY - h * 0.65, w, h * 0.65));

    // Pointed spire roof.
    QPolygonF roof;
    roof << QPointF(cx, baseY - h)
         << QPointF(cx + w * 0.62, baseY - h * 0.65)
         << QPointF(cx - w * 0.62, baseY - h * 0.65);
    p->drawPolygon(roof);

    // Glowing clock dial frozen at 10:04.
    const QPointF dial(cx, baseY - h * 0.42);
    const double dr = w * 0.30;
    p->setBrush(strike ? QColor("#ffffff") : amber);
    p->setPen(QPen(QColor("#090c14"), 1.1));
    p->drawEllipse(dial, dr, dr);
    p->setPen(QPen(QColor("#090c14"), 1.3, Qt::SolidLine, Qt::RoundCap));
    p->drawLine(dial, dial + QPointF(-dr * 0.55, -dr * 0.35));
    p->drawLine(dial, dial + QPointF(dr * 0.28, -dr * 0.72));

    // Jagged plasma lightning bolt striking the spire!
    if (strike) {
        const double jitter = std::sin(t * 52.0) * 6.0;
        QPolygonF bolt;
        bolt << QPointF(cx - 26.0 + jitter, baseY - h - 18.0)
             << QPointF(cx - 8.0 - jitter * 0.5, baseY - h - 7.0)
             << QPointF(cx + 9.0 + jitter * 0.4, baseY - h - 11.0)
             << QPointF(cx, baseY - h);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(cyan, 4.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolyline(bolt);
        p->setPen(QPen(QColor("#ffffff"), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolyline(bolt);
    }
    p->restore();
}

void DmdDisplayItem::drawTopMiniHud(QPainter *p, const QRectF &r, const QColor &amber, const QColor &cyan) const {
    if (!m_backend)
        return;
    // Always keep live Score & Ball count crisply readable in the top corners
    // during animated DMD cutscenes (authentic 90s Williams WPC / ColorDMD style!).
    p->save();
    p->fillRect(QRectF(r.left(), r.top(), r.width(), 17.0), QColor(6, 9, 14, 190));

    QFont f("monospace");
    f.setPixelSize(11);
    f.setBold(true);
    p->setFont(f);

    const QString scoreStr = QLocale().toString(static_cast<qlonglong>(std::llround(m_backend->score())));
    p->setPen(amber);
    p->drawText(QRectF(r.left() + 8.0, r.top() + 1.0, r.width() * 0.5, 15.0),
                Qt::AlignLeft | Qt::AlignVCenter, scoreStr);

    const int ballsAfter = std::max(0, m_backend->maxBalls() - m_backend->ball()) + m_backend->extraBalls();
    const QString ballStr = m_backend->extraBalls() > 0
                                ? QString("BALL %1/%2  ★ +%3 EXTRA").arg(m_backend->ball()).arg(m_backend->maxBalls()).arg(m_backend->extraBalls())
                                : (ballsAfter == 0
                                       ? QString("BALL %1/%2 • LAST BALL").arg(m_backend->ball()).arg(m_backend->maxBalls())
                                       : QString("BALL %1/%2 • %3 LEFT").arg(m_backend->ball()).arg(m_backend->maxBalls()).arg(ballsAfter));
    p->setPen(m_backend->extraBalls() > 0 ? amber.lighter(115) : cyan);
    p->drawText(QRectF(r.right() - 210.0, r.top() + 1.0, 202.0, 15.0),
                Qt::AlignRight | Qt::AlignVCenter, ballStr);
    p->restore();
}

void DmdDisplayItem::drawScoreboard(QPainter *p, const QRectF &r, const QColor &amber, const QColor &cyan) const {
    if (!m_backend)
        return;

    const double pulse = 0.5 + 0.5 * std::sin(m_backend->fluxPulse() * 2.4);
    const QColor plasmaOrange("#FF9B1A");
    const QColor eraCol = m_backend->timeEra() == "2085" ? cyan
                        : m_backend->timeEra() == "1955" ? plasmaOrange
                                                         : amber;

    p->save();

    // Subtle glowing plasma phosphor ambient wash behind main score.
    QRadialGradient glow(r.left() + r.width() * 0.28, r.top() + r.height() * 0.42, r.width() * 0.36);
    QColor g0 = amber;
    g0.setAlpha(46);
    glow.setColorAt(0.0, g0);
    glow.setColorAt(1.0, Qt::transparent);
    p->fillRect(r, glow);

    // 1. Massive glowing Arcade Plasma Score Digits (left side).
    const QString scoreStr = QLocale().toString(static_cast<qlonglong>(std::llround(m_backend->score())));
    QFont scoreFont("monospace");
    scoreFont.setPixelSize(scoreStr.size() > 9 ? 26 : 31);
    scoreFont.setBold(true);
    p->setFont(scoreFont);
    const QRectF scoreRect(r.left() + 10.0, r.top() + 4.0, r.width() * 0.56, 38.0);
    // Warm phosphor bloom layer + bright LED core.
    p->setPen(QColor(plasmaOrange.red(), plasmaOrange.green(), plasmaOrange.blue(), 115));
    p->drawText(scoreRect.translated(1.0, 1.5), Qt::AlignLeft | Qt::AlignVCenter, scoreStr);
    p->setPen(amber.lighter(115));
    p->drawText(scoreRect, Qt::AlignLeft | Qt::AlignVCenter, scoreStr);

    // High score sub-line right below giant score.
    QFont tinyFont("monospace");
    tinyFont.setPixelSize(10);
    tinyFont.setBold(true);
    p->setFont(tinyFont);
    const QString hiStr = QLocale().toString(static_cast<qlonglong>(std::llround(m_backend->highScore())));
    p->setPen(QColor("#8ea3bf"));
    p->drawText(QRectF(r.left() + 12.0, r.top() + 42.0, r.width() * 0.64, 14.0),
                Qt::AlignLeft | Qt::AlignVCenter,
                QString("HI %1  •  %2x BONUS  •  %3").arg(hiStr).arg(m_backend->bonusMultiplier()).arg(m_backend->eraPerkSummary()));

    // 2. Right Arcade Cluster: Unmistakable Ball-Remaining Counter + Glowing Ball Rack + Era/MPH!
    const double rightX = r.right() - 10.0;
    const int curBall = m_backend->ball();
    const int maxBalls = m_backend->maxBalls();
    const int extra = m_backend->extraBalls();
    const int ballsAfter = std::max(0, maxBalls - curBall) + extra;

    // Top-right visual steel pinball rack (3 standard ball slots + glowing gold Extra Ball orbs!).
    const int totalSlots = maxBalls + extra;
    const double slotSpacing = 17.5;
    const double rackW = totalSlots * slotSpacing + 10.0;
    const QRectF rackBox(rightX - rackW, r.top() + 5.0, rackW, 21.0);
    p->setBrush(QColor("#0a0f1a"));
    p->setPen(QPen(extra > 0 ? amber : QColor("#364866"), extra > 0 ? 1.4 : 1.0));
    p->drawRoundedRect(rackBox, 10.5, 10.5);

    for (int i = 0; i < maxBalls; ++i) {
        const double bx = rackBox.left() + 13.5 + i * slotSpacing;
        const double by = rackBox.center().y();
        const bool remaining = (i + 1) >= curBall;
        const bool active = (i + 1) == curBall;
        if (remaining) {
            if (active) {
                QColor halo = amber;
                halo.setAlpha(static_cast<int>(65 + 75 * pulse));
                p->setBrush(halo);
                p->setPen(Qt::NoPen);
                p->drawEllipse(QPointF(bx, by), 8.2, 8.2);
            }
            QRadialGradient bg(bx - 1.8, by - 1.8, 7.2);
            bg.setColorAt(0.0, QColor("#ffffff"));
            bg.setColorAt(0.45, active ? amber : QColor("#cde2f8"));
            bg.setColorAt(1.0, active ? plasmaOrange.darker(135) : QColor("#3a4c66"));
            p->setBrush(bg);
            p->setPen(QPen(active ? QColor("#ffffff") : QColor("#8ea7c4"), 1.0));
        } else {
            p->setBrush(QColor("#111722"));
            p->setPen(QPen(QColor("#2c384e"), 1.0));
        }
        p->drawEllipse(QPointF(bx, by), 6.0, 6.0);
    }

    // Distinct blazing golden Extra Ball orbs right beside the 3 standard balls!
    for (int e = 0; e < extra; ++e) {
        const double bx = rackBox.left() + 13.5 + (maxBalls + e) * slotSpacing;
        const double by = rackBox.center().y();
        QColor halo = QColor("#FF9500");
        halo.setAlpha(static_cast<int>(90 + 110 * pulse));
        p->setBrush(halo);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(bx, by), 8.6, 8.6);

        QRadialGradient eg(bx - 1.6, by - 1.6, 7.2);
        eg.setColorAt(0.0, QColor("#ffffff"));
        eg.setColorAt(0.45, QColor("#FFE047"));
        eg.setColorAt(1.0, QColor("#FF6B00"));
        p->setBrush(eg);
        p->setPen(QPen(QColor("#ffffff"), 1.2));
        p->drawEllipse(QPointF(bx, by), 6.2, 6.2);
    }

    // Crisp unmistakable Ball Counter + Remaining/Extra Badge right next to the steel ball rack!
    QFont ballFont("monospace");
    ballFont.setPixelSize(12);
    ballFont.setBold(true);
    p->setFont(ballFont);
    const QString ballMain = QString("BALL %1/%2").arg(curBall).arg(maxBalls);
    const QRectF ballTextRect(rackBox.left() - 86.0, r.top() + 5.0, 80.0, 21.0);
    p->setPen(QColor("#eef6ff"));
    p->drawText(ballTextRect, Qt::AlignRight | Qt::AlignVCenter, ballMain);

    // Remaining-balls / Extra-ball status pill directly below the ball rack!
    const double statusY = r.top() + 30.0;
    const bool lastBall = (ballsAfter == 0);
    const QColor statusCol = (extra > 0) ? QColor("#FFD60A")
                           : (lastBall ? QColor("#FF6B00") : cyan);
    const QString statusTxt = (extra > 0)
                                  ? QString("★ +%1 EXTRA • %2 LEFT").arg(extra).arg(ballsAfter)
                                  : (lastBall ? QStringLiteral("LAST BALL!")
                                              : QString("%1 BALL%2 LEFT").arg(ballsAfter).arg(ballsAfter == 1 ? "" : "S"));
    QFont statusFont("monospace");
    statusFont.setPixelSize(11);
    statusFont.setBold(true);
    p->setFont(statusFont);
    const double statusW = std::max(108.0, QFontMetricsF(statusFont).horizontalAdvance(statusTxt) + 16.0);
    const QRectF statusBox(rightX - statusW, statusY, statusW, 18.0);
    p->setBrush(QColor(statusCol.red(), statusCol.green(), statusCol.blue(),
                       (extra > 0 || lastBall) ? static_cast<int>(42 + 48 * pulse) : 28));
    p->setPen(QPen(statusCol, (extra > 0 || lastBall) ? 1.5 : 1.1));
    p->drawRoundedRect(statusBox, 3.5, 3.5);
    p->setPen((extra > 0 && pulse > 0.5) ? QColor("#ffffff") : statusCol.lighter(122));
    p->drawText(statusBox, Qt::AlignCenter, statusTxt);

    // Era + Playfield Multiplier + Live MPH LED readout pills (clean row below status pill!).
    p->setFont(tinyFont);
    const double pillY = (r.height() >= 105.0) ? (r.top() + 53.0) : (r.top() + 50.0);
    auto drawLedBadge = [&](const QRectF &box, const QColor &col, const QString &text, bool lit) {
        p->setBrush(lit ? QColor(col.red(), col.green(), col.blue(), 42) : QColor("#121722"));
        p->setPen(QPen(col, 1.2));
        p->drawRoundedRect(box, 3.0, 3.0);
        p->setPen(lit ? col.lighter(125) : col);
        p->drawText(box, Qt::AlignCenter, text);
    };

    const int mph = m_backend->speedMph();
    const QColor mphCol = mph >= 88 ? QColor("#FF6B00") : (mph >= 60 ? amber : cyan);
    drawLedBadge(QRectF(rightX - 58.0, pillY, 58.0, 17.0), mphCol, QString("%1 MPH").arg(mph), mph >= 60);
    drawLedBadge(QRectF(rightX - 108.0, pillY, 45.0, 17.0), eraCol, m_backend->timeEra(), true);
    if (m_backend->playfieldMultiplier() > 1) {
        drawLedBadge(QRectF(rightX - 144.0, pillY, 31.0, 17.0), plasmaOrange,
                     QString("%1X").arg(m_backend->playfieldMultiplier()), true);
    }

    // 3. Bottom Arcade Story Mission Bar (with animated progress meter!).
    const QRectF barRect(r.left() + 8.0, r.bottom() - 23.0, r.width() - 16.0, 18.0);
    p->setBrush(QColor(12, 16, 26, 220));
    p->setPen(QPen(QColor(amber.red(), amber.green(), amber.blue(), 95), 1.0));
    p->drawRoundedRect(barRect, 3.0, 3.0);

    const double frac = m_backend->storyTarget() > 0
                            ? qBound(0.0, static_cast<double>(m_backend->storyProgress()) / m_backend->storyTarget(), 1.0)
                            : 0.0;
    if (frac > 0.01) {
        QLinearGradient pg(barRect.left(), 0.0, barRect.right(), 0.0);
        pg.setColorAt(0.0, QColor(amber.red(), amber.green(), amber.blue(), 70));
        pg.setColorAt(1.0, QColor(cyan.red(), cyan.green(), cyan.blue(), 95));
        p->setBrush(pg);
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(QRectF(barRect.left() + 1.0, barRect.top() + 1.0,
                                  (barRect.width() - 2.0) * frac, barRect.height() - 2.0),
                           2.0, 2.0);
    }

    QFont missionFont("monospace");
    missionFont.setPixelSize(10);
    missionFont.setBold(true);
    p->setFont(missionFont);
    QString missionText;
    QColor missionCol("#e6effc");
    if (m_backend->ballInPlunger()) {
        missionText = QString("▶ %1").arg(tr("HOLD SPACE / PULL STICK TO LAUNCH"));
        missionCol = pulse > 0.45 ? amber : QColor("#ffffff");
    } else if (m_backend->hurryUpActive()) {
        const QString hv = QLocale().toString(static_cast<qlonglong>(m_backend->hurryUpValue()));
        const QString tgt = (m_backend->hurryUpTarget() == 0) ? tr("CYBER RAMP") : tr("CLOCK LOCK");
        missionText = QString("⚡ HURRY-UP: %1  ->  SHOOT %2!").arg(hv, tgt);
        missionCol = pulse > 0.45 ? QColor("#FF9B1A") : QColor("#ffffff");
    } else {
        missionText = QString("%1  •  %2").arg(m_backend->storyTitle().toUpper(), m_backend->storyObjective());
    }
    p->setPen(missionCol);
    p->drawText(barRect.adjusted(6.0, 0.0, -6.0, 0.0), Qt::AlignVCenter | Qt::AlignLeft, missionText);

    p->restore();
}

void DmdDisplayItem::drawCutscene(QPainter *p, const QRectF &r, const QString &clip, double t,
                                  const QColor &amber, const QColor &cyan) const {
    if (!m_backend)
        return;

    const QColor plasmaOrange("#FF7A00");
    p->save();

    // Animated retro-arcade cutscene canvas (leaves top 17px clear for mini Score/Ball HUD!).
    const QRectF stage(r.left(), r.top() + 16.0, r.width(), r.height() - 16.0);
    const double cx = stage.center().x();
    const double cy = stage.center().y();

    if (clip == "launch" || clip == "skillshot") {
        // Animated synthwave grid road + Cybertruck blasting across with twin tire flames!
        p->setPen(QPen(QColor(cyan.red(), cyan.green(), cyan.blue(), 75), 1.0));
        const double horizonY = stage.top() + 26.0;
        p->drawLine(QPointF(stage.left(), horizonY), QPointF(stage.right(), horizonY));
        for (int i = -4; i <= 4; ++i) {
            const double bx = cx + i * 56.0;
            p->drawLine(QPointF(cx + i * 16.0, horizonY), QPointF(bx, stage.bottom()));
        }
        const double truckX = stage.left() - 30.0 + (stage.width() + 80.0) * std::min(1.0, t * 1.15);
        drawMiniCybertruck(p, truckX, stage.bottom() - 16.0, 1.25, amber, cyan, t * 32.0, true);
    } else if (clip == "speed") {
        // Highway Radar Speed-Trap pulsing concentric arcs + streaking pinball + racing chevrons!
        const QPointF radar(stage.left() + 34.0, cy + 4.0);
        for (int i = 0; i < 4; ++i) {
            const double rad = std::fmod(t * 140.0 + i * 24.0, 96.0);
            QColor rc = cyan;
            rc.setAlphaF(qBound(0.0, 1.0 - rad / 96.0, 1.0));
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(rc, 2.0));
            p->drawArc(QRectF(radar.x() - rad, radar.y() - rad, rad * 2.0, rad * 2.0), -50 * 16, 100 * 16);
        }
        // Rushing speed chevrons across background.
        for (int i = 0; i < 6; ++i) {
            const double ax = stage.left() + std::fmod(t * 360.0 + i * 74.0, stage.width() + 40.0) - 20.0;
            QPolygonF ch;
            ch << QPointF(ax + 12.0, cy) << QPointF(ax, cy - 11.0) << QPointF(ax + 5.0, cy) << QPointF(ax, cy + 11.0);
            p->setBrush(QColor(plasmaOrange.red(), plasmaOrange.green(), plasmaOrange.blue(), 110));
            p->setPen(Qt::NoPen);
            p->drawPolygon(ch);
        }
        // Streaking steel ball leaving plasma trail.
        const double bx = stage.left() + std::fmod(t * 520.0, stage.width() + 30.0);
        QLinearGradient tg(bx - 70.0, 0.0, bx, 0.0);
        tg.setColorAt(0.0, Qt::transparent);
        tg.setColorAt(1.0, amber);
        p->setPen(QPen(QBrush(tg), 8.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(bx - 70.0, cy + 10.0), QPointF(bx, cy + 10.0));
        p->setBrush(QColor("#ffffff"));
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(bx, cy + 10.0), 5.5, 5.5);
    } else if (clip == "sequence") {
        // Authentic 3-Row Back-to-the-Future Time Circuit LED displays locking in!
        const QString rows[3] = {QStringLiteral("OCT 26 1985  •  ORBIT"),
                                 QStringLiteral("NOV 05 1955  •  CYBER"),
                                 QStringLiteral("OCT 21 2085  •  PORTAL")};
        const QColor cols[3] = {plasmaOrange, QColor("#38FF7A"), amber};
        const int activeStep = m_backend->sequenceStep(); // 0 after completion means all 3 locked!
        const int litCount = (activeStep == 0) ? 3 : activeStep;
        QFont rf("monospace");
        rf.setPixelSize(10);
        rf.setBold(true);
        p->setFont(rf);
        for (int i = 0; i < 3; ++i) {
            const QRectF rowBox(stage.left() + 14.0, stage.top() + 4.0 + i * 20.0, 174.0, 17.0);
            const bool locked = (i < litCount) && (t > i * 0.14);
            p->setBrush(locked ? QColor(cols[i].red(), cols[i].green(), cols[i].blue(), 46) : QColor("#101520"));
            p->setPen(QPen(locked ? cols[i] : QColor("#2c374c"), 1.3));
            p->drawRoundedRect(rowBox, 3.0, 3.0);
            p->setPen(locked ? cols[i].lighter(125) : QColor("#4d5d78"));
            p->drawText(rowBox, Qt::AlignCenter, rows[i]);
        }
        // Crackling electric arc into the title area on the right.
        if (litCount == 3) {
            p->setPen(QPen(cyan, 2.2));
            const double j = std::sin(t * 48.0) * 8.0;
            p->drawLine(QPointF(stage.left() + 190.0, cy), QPointF(stage.left() + 216.0, cy + j));
            p->drawLine(QPointF(stage.left() + 216.0, cy + j), QPointF(stage.left() + 242.0, cy - j * 0.6));
        }
    } else if (clip == "warp") {
        // Swirling time-vortex wormhole + Cybertruck warping through space-time!
        const QPointF vc(stage.left() + 72.0, cy);
        for (int i = 0; i < 5; ++i) {
            const double rad = 10.0 + i * 9.0;
            QColor wc = (i % 2 == 0) ? cyan : plasmaOrange;
            wc.setAlpha(185 - i * 24);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(wc, 2.2, Qt::SolidLine, Qt::RoundCap));
            const int startAng = static_cast<int>((t * 280.0 + i * 55.0) * 16.0);
            p->drawArc(QRectF(vc.x() - rad, vc.y() - rad * 0.72, rad * 2.0, rad * 1.44), startAng, 200 * 16);
        }
        const double truckScale = std::max(0.35, 1.15 - t * 0.65);
        drawMiniCybertruck(p, vc.x() + (1.0 - t) * 45.0, vc.y() + 4.0, truckScale, amber, cyan, t * 40.0, true);
    } else if (clip == "multiball" || clip == "jackpot") {
        // Gothic Clock Tower blasted by repeated 1.21 GW lightning strikes + 3 bouncing arcade pinballs!
        const bool flash = std::sin(t * 36.0) > -0.15;
        drawMiniClockTower(p, stage.left() + 56.0, stage.bottom() - 3.0, stage.height() - 10.0,
                           amber, cyan, flash, t);
        // 3 lively chrome steel balls bouncing across the DMD stage!
        for (int b = 0; b < 3; ++b) {
            const double bx = stage.left() + 98.0 + std::abs(std::sin(t * (2.6 + b * 0.7) + b * 1.4)) * (stage.width() - 122.0);
            const double by = stage.bottom() - 8.0 - std::abs(std::sin(t * (5.2 + b * 0.9) + b)) * (stage.height() - 24.0);
            p->setBrush(b == 1 ? amber : QColor("#eef5ff"));
            p->setPen(QPen(cyan, 1.2));
            p->drawEllipse(QPointF(bx, by), 5.5, 5.5);
        }
    } else if (clip == "chapter") {
        // Story Chapter Vignettes tailored to each of the 5 narrative chapters!
        const int ch = m_backend->storyChapter();
        if (ch == 2) {
            // Chapter 1 -> 2: Arrived in 1955 Town Square — Clock Tower + Cybertruck!
            drawMiniClockTower(p, stage.left() + 46.0, stage.bottom() - 3.0, stage.height() - 10.0,
                               amber, cyan, false, t);
            drawMiniCybertruck(p, stage.left() + 70.0 + t * 85.0, stage.bottom() - 14.0, 1.05, amber, cyan, t * 26.0, true);
        } else if (ch == 3) {
            // Chapter 2 -> 3: Flux Recharged — Pulsing Y-Core radiating neon rings!
            const QPointF fc(stage.left() + 62.0, cy);
            for (int i = 0; i < 3; ++i) {
                const double rad = std::fmod(t * 75.0 + i * 20.0, 56.0);
                QColor rc = amber;
                rc.setAlphaF(1.0 - rad / 56.0);
                p->setBrush(Qt::NoBrush);
                p->setPen(QPen(rc, 2.0));
                p->drawEllipse(fc, rad, rad * 0.75);
            }
            p->setPen(QPen(QColor("#ffffff"), 3.2, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(fc, fc + QPointF(-15.0, -13.0));
            p->drawLine(fc, fc + QPointF(15.0, -13.0));
            p->drawLine(fc, fc + QPointF(0.0, 18.0));
        } else if (ch == 4) {
            // Chapter 3 -> 4: Hoverboard Chase victory — glowing hoverboard banking over wave!
            const double hx = stage.left() + 30.0 + t * 115.0;
            const double hy = cy + std::sin(t * 10.0) * 8.0;
            p->setPen(QPen(QColor("#ff3ea5"), 4.5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(hx - 20.0, hy + 8.0), QPointF(hx + 20.0, hy + 4.0));
            p->setPen(QPen(cyan, 2.5, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(hx - 14.0, hy + 13.0), QPointF(hx + 12.0, hy + 10.0));
        } else {
            // Chapter 4 -> 5 / Loop Complete: Storm Clock Tower + Electric Guitar Starburst!
            drawMiniClockTower(p, stage.left() + 54.0, stage.bottom() - 3.0, stage.height() - 10.0,
                               amber, cyan, true, t);
            drawMiniCybertruck(p, stage.left() + 92.0 + t * 70.0, stage.bottom() - 14.0, 1.0, amber, cyan, t * 34.0, true);
        }
    } else if (clip == "tilt") {
        // Swinging Tilt Pendulum slamming into the alarm ring!
        const QPointF pivot(stage.left() + 64.0, stage.top() + 4.0);
        const double ang = std::sin(t * 24.0) * 0.55;
        const QPointF bob(pivot.x() + std::sin(ang) * 44.0, pivot.y() + std::cos(ang) * 44.0);
        p->setPen(QPen(QColor("#ff3b30"), 2.4));
        p->drawLine(pivot, bob);
        p->setBrush(QColor("#ff3b30"));
        p->drawEllipse(bob, 6.5, 6.5);
    } else if (clip == "extraball") {
        // FULL-STAGE BIG BANG EXTRA BALL CELEBRATION!
        // 1. Rotating golden/orange starburst rays sweeping across the entire DMD!
        const QPointF burstCenter(stage.left() + 64.0, cy);
        const int rays = 16;
        for (int i = 0; i < rays; ++i) {
            const double ang0 = t * 1.65 + (i * 2.0 * M_PI) / rays;
            const double ang1 = ang0 + (M_PI / rays) * 0.72;
            const double rayLen = stage.width() * 0.95;
            QPolygonF wedge;
            wedge << burstCenter
                  << QPointF(burstCenter.x() + std::cos(ang0) * rayLen, burstCenter.y() + std::sin(ang0) * rayLen)
                  << QPointF(burstCenter.x() + std::cos(ang1) * rayLen, burstCenter.y() + std::sin(ang1) * rayLen);
            QColor rayCol = (i % 2 == 0) ? QColor("#FFD60A") : plasmaOrange;
            rayCol.setAlpha(46);
            p->setBrush(rayCol);
            p->setPen(Qt::NoPen);
            p->drawPolygon(wedge);
        }

        // 2. Expanding supernova shockwave rings + flying firework sparks!
        for (int i = 0; i < 4; ++i) {
            const double rad = std::fmod(t * 210.0 + i * 42.0, 165.0);
            QColor rc = (i % 2 == 0) ? QColor("#FFD60A") : cyan;
            rc.setAlphaF(qBound(0.0, 1.0 - rad / 165.0, 1.0));
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(rc, 2.8));
            p->drawEllipse(burstCenter, rad, rad * 0.72);
        }
        for (int s = 0; s < 14; ++s) {
            const double ang = s * (2.0 * M_PI / 14.0) + 0.25;
            const double dist = std::fmod(t * (170.0 + (s % 3) * 45.0) + s * 17.0, 145.0);
            const double px = burstCenter.x() + std::cos(ang) * dist;
            const double py = burstCenter.y() + std::sin(ang) * dist * 0.62;
            QColor sc = (s % 3 == 0) ? QColor("#ffffff") : ((s % 3 == 1) ? QColor("#FFD60A") : cyan);
            sc.setAlphaF(qBound(0.0, 1.0 - dist / 145.0, 1.0));
            p->setBrush(sc);
            p->setPen(Qt::NoPen);
            p->drawEllipse(QPointF(px, py), 3.0, 3.0);
        }

        // 3. Oversized gleaming 3D Chrome Extra Pinball popping in with golden aura!
        const double pop = (t < 0.16) ? (0.45 + 0.85 * (t / 0.16)) : (1.0 + 0.08 * std::sin(t * 18.0));
        const double br = 19.0 * pop;
        QRadialGradient aura(burstCenter, br * 1.9);
        aura.setColorAt(0.0, QColor(255, 224, 71, 215));
        aura.setColorAt(0.55, QColor(255, 122, 0, 110));
        aura.setColorAt(1.0, Qt::transparent);
        p->setBrush(aura);
        p->setPen(Qt::NoPen);
        p->drawEllipse(burstCenter, br * 1.9, br * 1.9);

        QRadialGradient ballG(burstCenter.x() - br * 0.35, burstCenter.y() - br * 0.35, br * 1.25);
        ballG.setColorAt(0.0, QColor("#ffffff"));
        ballG.setColorAt(0.38, QColor("#FFE875"));
        ballG.setColorAt(0.75, QColor("#FF9B1A"));
        ballG.setColorAt(1.0, QColor("#662800"));
        p->setBrush(ballG);
        p->setPen(QPen(QColor("#ffffff"), 1.8));
        p->drawEllipse(burstCenter, br, br);

        QFont bf("monospace");
        bf.setPixelSize(11);
        bf.setBold(true);
        p->setFont(bf);
        p->setPen(QColor("#1a0c00"));
        p->drawText(QRectF(burstCenter.x() - br, burstCenter.y() - 9.0, br * 2.0, 18.0),
                    Qt::AlignCenter, QStringLiteral("+1"));

        // 4. Initial white-gold BIG BANG flash!
        if (t < 0.16) {
            QColor bang("#FFF4B8");
            bang.setAlphaF((1.0 - t / 0.16) * 0.72);
            p->fillRect(stage, bang);
        }
    } else {
        // "overdrive": Expanding Flux Y-Core Starburst!
        const QPointF fc(stage.left() + 64.0, cy);
        for (int i = 0; i < 4; ++i) {
            const double rad = std::fmod(t * 95.0 + i * 18.0, 68.0);
            QColor rc = (i % 2 == 0) ? amber : cyan;
            rc.setAlphaF(qBound(0.0, 1.0 - rad / 68.0, 1.0));
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(rc, 2.2));
            p->drawEllipse(fc, rad, rad * 0.72);
        }
        p->setPen(QPen(amber, 5.5, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(fc, fc + QPointF(-15.0, -13.0));
        p->drawLine(fc, fc + QPointF(15.0, -13.0));
        p->drawLine(fc, fc + QPointF(0.0, 18.0));
        p->setPen(QPen(QColor("#ffffff"), 2.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(fc, fc + QPointF(-15.0, -13.0));
        p->drawLine(fc, fc + QPointF(15.0, -13.0));
        p->drawLine(fc, fc + QPointF(0.0, 18.0));
    }

    // Bold glowing arcade marquee headline & reward subtitle over right/center of cutscene!
    const QRectF textBox(clip == "sequence" ? stage.left() + 196.0 : stage.left() + 106.0,
                         stage.top() + 6.0,
                         clip == "sequence" ? stage.width() - 204.0 : stage.width() - 114.0,
                         stage.height() - 10.0);

    // Subtle dark backing scrim behind cutscene headline for crisp readability.
    p->setBrush(QColor(6, 9, 14, 155));
    p->setPen(Qt::NoPen);
    p->drawRoundedRect(textBox.adjusted(-4.0, 0.0, 2.0, 0.0), 4.0, 4.0);

    const bool isExtraBang = (clip == "extraball");
    const bool blink = std::sin(t * (isExtraBang ? 22.0 : 16.0)) > -0.35;
    QFont hf("monospace");
    hf.setPixelSize(isExtraBang ? 21 : (m_backend->dmdTitle().size() > 22 ? 13 : 16));
    hf.setBold(true);
    p->setFont(hf);
    const QColor headCol = (clip == "tilt") ? QColor("#ff453a")
                         : isExtraBang ? (blink ? QColor("#FFD60A") : QColor("#ffffff"))
                         : (clip == "warp" || clip == "multiball") ? (blink ? cyan : QColor("#ffffff"))
                                                                   : (blink ? amber : QColor("#ffffff"));
    const double headH = isExtraBang ? 32.0 : 24.0;
    const double headTop = isExtraBang ? (textBox.center().y() - 25.0) : (textBox.top() + 4.0);
    p->setPen(QColor(headCol.red(), headCol.green(), headCol.blue(), isExtraBang ? 155 : 110));
    p->drawText(QRectF(textBox.left() + 1.0, headTop + 1.5, textBox.width(), headH),
                Qt::AlignCenter, m_backend->dmdTitle());
    p->setPen(headCol);
    p->drawText(QRectF(textBox.left(), headTop, textBox.width(), headH),
                Qt::AlignCenter, m_backend->dmdTitle());

    QFont sf("monospace");
    sf.setPixelSize(isExtraBang ? 13 : 11);
    sf.setBold(true);
    p->setFont(sf);
    p->setPen(isExtraBang ? cyan.lighter(120) : QColor("#e8f2ff"));
    p->drawText(QRectF(textBox.left(), headTop + headH + 1.0, textBox.width(), 22.0),
                Qt::AlignCenter, m_backend->dmdSubtitle());

    drawTopMiniHud(p, r, amber, cyan);
    p->restore();
}

void DmdDisplayItem::drawLabStoryMonitor(QPainter *p, const QRectF &box, int chapter, double animT,
                                         const QColor &amber, const QColor &cyan) const {
    p->save();
    p->setBrush(QColor("#070b14"));
    p->setPen(QPen(QColor(cyan.red(), cyan.green(), cyan.blue(), 170), 1.3));
    p->drawRoundedRect(box, 4.0, 4.0);

    QPainterPath clip;
    clip.addRoundedRect(box.adjusted(1.5, 1.5, -1.5, -1.5), 3.0, 3.0);
    p->setClipPath(clip);

    const double cx = box.center().x();
    const double cy = box.center().y();
    const double cycle = std::fmod(animT * 0.42, 1.0);

    // Subtle oscilloscope gridlines inside the Lab story monitor.
    p->setPen(QPen(QColor(cyan.red(), cyan.green(), cyan.blue(), 26), 0.8));
    p->drawLine(QPointF(box.left(), cy), QPointF(box.right(), cy));
    p->drawLine(QPointF(cx, box.top()), QPointF(cx, box.bottom()));

    if (chapter == 1) {
        // Chapter 1: 1985 Twin Pines Mall — Cybertruck tearing across synthwave asphalt at 88 MPH!
        const double horizonY = box.top() + box.height() * 0.42;
        p->setPen(QPen(QColor(cyan.red(), cyan.green(), cyan.blue(), 70), 0.9));
        p->drawLine(QPointF(box.left(), horizonY), QPointF(box.right(), horizonY));
        for (int i = -3; i <= 3; ++i)
            p->drawLine(QPointF(cx + i * 9.0, horizonY), QPointF(cx + i * 32.0, box.bottom()));
        const double tx = box.left() - 18.0 + (box.width() + 46.0) * cycle;
        drawMiniCybertruck(p, tx, box.bottom() - 16.0, 0.86, amber, cyan, animT * 18.0, true);
        QFont f("monospace");
        f.setPixelSize(8);
        f.setBold(true);
        p->setFont(f);
        p->setPen(amber);
        p->drawText(QRectF(box.left() + 4.0, box.top() + 3.0, box.width() - 8.0, 11.0),
                    Qt::AlignCenter, QStringLiteral("88 MPH TEST"));
    } else if (chapter == 2) {
        // Chapter 2: 1955 Lou's Cafe & Town Square — Clock Tower + pulsing Flux Y-Core rings!
        drawMiniClockTower(p, box.left() + 24.0, box.bottom() - 4.0, box.height() - 14.0, amber, cyan, false, animT);
        const QPointF fc(box.right() - 34.0, cy + 2.0);
        for (int i = 0; i < 3; ++i) {
            const double rad = std::fmod(animT * 24.0 + i * 11.0, 32.0);
            QColor rc = amber;
            rc.setAlphaF(qBound(0.0, 1.0 - rad / 32.0, 1.0));
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(rc, 1.6));
            p->drawEllipse(fc, rad, rad * 0.82);
        }
        p->setPen(QPen(QColor("#ffffff"), 2.4, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(fc, fc + QPointF(-9.0, -8.0));
        p->drawLine(fc, fc + QPointF(9.0, -8.0));
        p->drawLine(fc, fc + QPointF(0.0, 11.0));
        QFont f("monospace");
        f.setPixelSize(8);
        f.setBold(true);
        p->setFont(f);
        p->setPen(QColor("#FF9B1A"));
        p->drawText(QRectF(box.left() + 4.0, box.top() + 3.0, box.width() - 8.0, 11.0),
                    Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("1955 CAFE"));
    } else if (chapter == 3) {
        // Chapter 3: Biff's Hoverboard Chase — neon hoverboard weaving over speed-wave chevrons!
        for (int i = 0; i < 4; ++i) {
            const double ax = box.right() - std::fmod(animT * 62.0 + i * 32.0, box.width() + 24.0);
            QPolygonF ch;
            ch << QPointF(ax + 7.0, cy + 4.0) << QPointF(ax, cy - 5.0) << QPointF(ax + 3.0, cy + 4.0) << QPointF(ax, cy + 13.0);
            p->setBrush(QColor(255, 130, 0, 115));
            p->setPen(Qt::NoPen);
            p->drawPolygon(ch);
        }
        const double hx = box.left() + 18.0 + (box.width() - 36.0) * (0.5 + 0.45 * std::sin(animT * 1.9));
        const double hy = cy + 3.0 + std::sin(animT * 5.2) * 7.0;
        p->setPen(QPen(QColor("#ff3ea5"), 4.2, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(hx - 16.0, hy + 2.0), QPointF(hx + 16.0, hy - 2.0));
        p->setPen(QPen(cyan, 2.2, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(hx - 11.0, hy + 7.0), QPointF(hx + 10.0, hy + 4.0));
        p->setBrush(amber);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(hx, hy - 8.0), 4.2, 4.2);
        QFont f("monospace");
        f.setPixelSize(8);
        f.setBold(true);
        p->setFont(f);
        p->setPen(QColor("#ff66c4"));
        p->drawText(QRectF(box.left() + 4.0, box.top() + 3.0, box.width() - 8.0, 11.0),
                    Qt::AlignCenter, QStringLiteral("HOVER CHASE"));
    } else if (chapter == 4) {
        // Chapter 4: Enchantment Under the Sea Dance — pulsing soundwave rings + guitar/starburst!
        const QPointF sc(cx, cy + 4.0);
        for (int i = 0; i < 4; ++i) {
            const double rad = std::fmod(animT * 26.0 + i * 10.0, 42.0);
            QColor rc = (i % 2 == 0) ? cyan : amber;
            rc.setAlphaF(qBound(0.0, 1.0 - rad / 42.0, 1.0));
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(rc, 1.7));
            p->drawEllipse(sc, rad, rad * 0.62);
        }
        // Stylized electric guitar bolt silhouette rocking to the beat.
        const double tilt = std::sin(animT * 5.0) * 6.0;
        p->setPen(QPen(amber, 3.0, Qt::SolidLine, Qt::RoundCap));
        p->drawLine(QPointF(cx - 18.0, cy + 12.0 + tilt * 0.3), QPointF(cx + 18.0, cy - 8.0 - tilt * 0.3));
        p->setBrush(QColor("#ff4d4d"));
        p->setPen(QPen(QColor("#ffffff"), 1.0));
        p->drawEllipse(QPointF(cx - 12.0, cy + 8.0 + tilt * 0.2), 7.5, 5.5);
        QFont f("monospace");
        f.setPixelSize(8);
        f.setBold(true);
        p->setFont(f);
        p->setPen(amber);
        p->drawText(QRectF(box.left() + 4.0, box.top() + 3.0, box.width() - 8.0, 11.0),
                    Qt::AlignCenter, QStringLiteral("SEA DANCE"));
    } else {
        // Chapter 5: 10:04 PM Clock Tower Storm — live lightning strikes + 3 orbiting steel balls!
        const bool strike = std::sin(animT * 8.5) > -0.1;
        drawMiniClockTower(p, cx - 18.0, box.bottom() - 3.0, box.height() - 12.0, amber, cyan, strike, animT);
        for (int b = 0; b < 3; ++b) {
            const double ang = animT * 2.8 + b * 2.094;
            const double bx = cx + 22.0 + std::cos(ang) * 18.0;
            const double by = cy + 4.0 + std::sin(ang) * 16.0;
            p->setBrush(b == 0 ? amber : QColor("#eef6ff"));
            p->setPen(QPen(cyan, 1.0));
            p->drawEllipse(QPointF(bx, by), 4.0, 4.0);
        }
        QFont f("monospace");
        f.setPixelSize(8);
        f.setBold(true);
        p->setFont(f);
        p->setPen(strike ? QColor("#ffffff") : cyan);
        p->drawText(QRectF(box.left() + 4.0, box.top() + 3.0, box.width() - 8.0, 11.0),
                    Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("10:04 PM"));
    }

    p->restore();
}

void DmdDisplayItem::drawScientistBriefing(QPainter *p, const QRectF &r, const QColor &amber, const QColor &cyan) const {
    if (!m_backend)
        return;

    const double animT = m_backend->fluxPulse();
    const double pulse = 0.5 + 0.5 * std::sin(animT * 3.2);
    const QColor eraCol = m_backend->timeEra() == "2085" ? cyan
                        : m_backend->timeEra() == "1955" ? QColor("#FF9B1A")
                                                         : amber;
    p->save();

    // Subtle cyan lab-console phosphor glow behind the scientist portrait.
    QRadialGradient bg(r.left() + 44.0, r.center().y(), 72.0);
    QColor g0 = cyan;
    g0.setAlpha(static_cast<int>(45 + 35 * pulse));
    bg.setColorAt(0.0, g0);
    bg.setColorAt(1.0, Qt::transparent);
    p->fillRect(r, bg);

    // 1. Left retro-DMD Scientist ("Doc") portrait frame with spiky hair, goggles & live Era badge!
    const QRectF frame(r.left() + 5.0, r.top() + 5.0, 64.0, r.height() - 10.0);
    p->setBrush(QColor("#0a101b"));
    p->setPen(QPen(cyan, 1.4));
    p->drawRoundedRect(frame, 4.0, 4.0);

    const double sx = frame.center().x();
    const double sy = frame.center().y() - 3.0;

    // Wild spiky white scientist hair radiating around head.
    p->setPen(QPen(QColor("#eef6ff"), 2.2, Qt::SolidLine, Qt::RoundCap));
    for (int i = -4; i <= 4; ++i) {
        const double ang = -M_PI * 0.5 + i * 0.34;
        const double rIn = 10.0;
        const double rOut = 19.0 + (std::abs(i) % 2 == 0 ? 3.2 : 0.0);
        p->drawLine(QPointF(sx + std::cos(ang) * rIn, sy - 4.0 + std::sin(ang) * rIn),
                    QPointF(sx + std::cos(ang) * rOut, sy - 4.0 + std::sin(ang) * rOut));
    }

    // Lab coat collar & shoulders.
    QPainterPath coat;
    coat.moveTo(sx - 18.0, frame.bottom() - 14.0);
    coat.lineTo(sx - 11.0, sy + 10.0);
    coat.lineTo(sx + 11.0, sy + 10.0);
    coat.lineTo(sx + 18.0, frame.bottom() - 14.0);
    coat.closeSubpath();
    p->setBrush(QColor("#d5e2f2"));
    p->setPen(QPen(QColor("#384a64"), 1.0));
    p->drawPath(coat);

    // Head silhouette.
    p->setBrush(QColor("#e8b892"));
    p->setPen(QPen(QColor("#1c2432"), 1.0));
    p->drawEllipse(QPointF(sx, sy - 2.0), 10.5, 12.2);

    // Glowing cyan/amber lab goggles over eyes!
    p->setPen(QPen(QColor("#3a4a62"), 1.8));
    p->drawLine(QPointF(sx - 11.0, sy - 5.0), QPointF(sx + 11.0, sy - 5.0));
    p->setBrush(pulse > 0.5 ? cyan : amber);
    p->setPen(QPen(QColor("#eef6ff"), 1.1));
    p->drawEllipse(QPointF(sx - 4.4, sy - 5.0), 3.9, 3.3);
    p->drawEllipse(QPointF(sx + 4.4, sy - 5.0), 3.9, 3.3);

    // Animated talking mouth.
    p->setBrush(QColor("#1a1f2c"));
    p->setPen(Qt::NoPen);
    p->drawEllipse(QPointF(sx, sy + 4.8), 3.4, 1.3 + 1.4 * pulse);

    // Crisp live Era Year pill pinned at bottom of Doc's monitor frame.
    const QRectF eraBox(frame.left() + 4.0, frame.bottom() - 14.0, frame.width() - 8.0, 11.5);
    p->setBrush(QColor(eraCol.red(), eraCol.green(), eraCol.blue(), 42));
    p->setPen(QPen(eraCol, 1.0));
    p->drawRoundedRect(eraBox, 2.5, 2.5);
    QFont eraF("monospace");
    eraF.setPixelSize(8);
    eraF.setBold(true);
    p->setFont(eraF);
    p->setPen(eraCol.lighter(125));
    p->drawText(eraBox, Qt::AlignCenter, QString("ERA %1").arg(m_backend->timeEra()));

    // 2. Right Animated Story Monitor (only shown when wide enough to keep center text spacious!).
    const bool showMonitor = r.width() >= 540.0;
    const double monW = showMonitor ? qBound(96.0, r.width() * 0.18, 122.0) : 0.0;
    if (showMonitor) {
        const QRectF monBox(r.right() - monW - 5.0, r.top() + 5.0, monW, r.height() - 10.0);
        drawLabStoryMonitor(p, monBox, m_backend->storyChapter(), animT, amber, cyan);
    }

    // 3. Center Story Briefing & Lab Reward Readout + Flipper Choice Bar — scaled generously
    //    for effortless readability at a glance on both landscape and rotated portrait screens!
    const double textRight = showMonitor ? (r.right() - monW - 12.0) : (r.right() - 8.0);
    const QRectF textArea(frame.right() + 9.0, r.top() + 4.0, std::max(140.0, textRight - frame.right() - 9.0), r.height() - 8.0);
    const double H = textArea.height();

    const int titlePx  = qBound(11, static_cast<int>(std::round(H * 0.125)), 16);
    const int rewardPx = qBound(10, static_cast<int>(std::round(H * 0.112)), 14);
    const int bodyPx   = qBound(13, static_cast<int>(std::round(H * 0.155)), 19);
    const int tipPx    = qBound(12, static_cast<int>(std::round(H * 0.140)), 17);
    const int choicePx = qBound(11, static_cast<int>(std::round(H * 0.118)), 15);

    const double headerH = std::max(16.0, H * 0.19);
    const double choiceH = std::max(18.0, H * 0.21);
    const double midTop = textArea.top() + headerH + 2.0;
    const double midH = std::max(34.0, H - headerH - choiceH - 5.0);
    const double line1H = midH * 0.52;
    const double line2H = midH - line1H;

    // Header row: Chapter/Era title on left + glowing Lab Bonus/Perk pill on right!
    QFont titleF("sans-serif");
    titleF.setPixelSize(titlePx);
    titleF.setBold(true);
    p->setFont(titleF);
    p->setPen(amber);
    const QString rewardStr = m_backend->scientistBriefingReward();
    const double titleW = rewardStr.isEmpty() ? textArea.width() : textArea.width() * 0.46;
    p->drawText(QRectF(textArea.left(), textArea.top(), titleW, headerH),
                Qt::AlignLeft | Qt::AlignVCenter, m_backend->scientistBriefingTitle());

    if (!rewardStr.isEmpty()) {
        const QRectF rewBox(textArea.left() + titleW + 4.0, textArea.top(), textArea.width() - titleW - 4.0, headerH);
        p->setBrush(QColor(56, 255, 138, 42));
        p->setPen(QPen(QColor("#38FF8A"), 1.2));
        p->drawRoundedRect(rewBox, 3.0, 3.0);
        QFont rewF("sans-serif");
        rewF.setPixelSize(rewardPx);
        rewF.setBold(true);
        p->setFont(rewF);
        p->setPen(QColor("#9EFFC7"));
        p->drawText(rewBox.adjusted(4.0, 0.0, -4.0, 0.0), Qt::AlignCenter, rewardStr);
    }

    // Story narrative beat (Line 1 — large crisp white sans-serif bold, auto-fit to prevent vertical crowding).
    const QString line1Text = m_backend->scientistBriefingLine1();
    const QString line2Text = m_backend->scientistBriefingLine2();
    auto fitFont = [&](int startPx, int minPx, const QString &text, double maxW, double maxH) {
        QFont f("sans-serif");
        f.setBold(true);
        for (int px = startPx; px >= minPx; --px) {
            f.setPixelSize(px);
            const QRectF br = QFontMetricsF(f).boundingRect(QRectF(0.0, 0.0, maxW, maxH * 2.0),
                                                            Qt::AlignLeft | Qt::TextWordWrap, text);
            if (br.height() <= maxH - 2.0)
                return f;
        }
        f.setPixelSize(minPx);
        return f;
    };

    const QFont bodyF = fitFont(bodyPx, 11, line1Text, textArea.width(), line1H);
    p->setFont(bodyF);
    p->setPen(QColor("#ffffff"));
    p->drawText(QRectF(textArea.left(), midTop, textArea.width(), line1H - 1.0),
                Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, line1Text);

    // Actionable shot / year-change tip (Line 2 — large bright cyan sans-serif bold).
    const QFont tipF = fitFont(tipPx, 10, line2Text, textArea.width(), line2H);
    p->setFont(tipF);
    p->setPen(cyan.lighter(115));
    p->drawText(QRectF(textArea.left(), midTop + line1H + 1.0, textArea.width(), line2H - 1.0),
                Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, line2Text);

    // Interactive Two-Flipper Choice Bar (Left Flipper = Safe Perk, Right Flipper = Tactical Boost!).
    const double gap = 6.0;
    const double halfW = (textArea.width() - gap) * 0.5;
    const QRectF leftChoice(textArea.left(), textArea.bottom() - choiceH, halfW, choiceH);
    const QRectF rightChoice(leftChoice.right() + gap, textArea.bottom() - choiceH, halfW, choiceH);

    QFont choiceF("sans-serif");
    choiceF.setPixelSize(choicePx);
    choiceF.setBold(true);
    p->setFont(choiceF);

    p->setBrush(QColor(amber.red(), amber.green(), amber.blue(), static_cast<int>(36 + 38 * pulse)));
    p->setPen(QPen(amber, 1.3));
    p->drawRoundedRect(leftChoice, 3.5, 3.5);
    p->setPen(pulse > 0.45 ? QColor("#ffffff") : amber.lighter(120));
    p->drawText(leftChoice, Qt::AlignCenter, QStringLiteral("◀ L: KICKBACK / +1X"));

    p->setBrush(QColor(cyan.red(), cyan.green(), cyan.blue(), static_cast<int>(36 + 38 * (1.0 - pulse))));
    p->setPen(QPen(cyan, 1.3));
    p->drawRoundedRect(rightChoice, 3.5, 3.5);
    p->setPen(pulse <= 0.45 ? QColor("#ffffff") : cyan.lighter(120));
    p->drawText(rightChoice, Qt::AlignCenter, QStringLiteral("R: HURRY-UP / SPOT ▶"));

    p->restore();
}

void DmdDisplayItem::paint(QPainter *p) {
    const int w = static_cast<int>(std::round(width()));
    const int h = static_cast<int>(std::round(height()));
    if (w <= 4 || h <= 4)
        return;

    const QRectF r(0.0, 0.0, w, h);
    const QColor amber = m_accent.isValid() ? m_accent : QColor("#FFD60A");
    const QColor cyan("#38E8FF");

    // Deep pitch-black plasma glass backing.
    p->fillRect(r, QColor("#06080d"));

    if (m_backend) {
        if (m_backend->scientistMeetingActive()) {
            drawScientistBriefing(p, r, amber, cyan);
        } else {
            const double dmdTimer = m_backend->dmdTimer();
            const double dmdDur = std::max(0.2, m_backend->dmdDuration());
            if (dmdTimer > 0.01 && !m_backend->dmdClip().isEmpty()) {
                const double t = qBound(0.0, 1.0 - dmdTimer / dmdDur, 1.0);
                // Smooth arcade wipe-in / wipe-out transition.
                const double alpha = qBound(0.0, std::min(t / 0.08, dmdTimer / 0.25), 1.0);
                p->save();
                p->setOpacity(alpha);
                drawCutscene(p, r, m_backend->dmdClip(), t, amber, cyan);
                p->restore();
            } else {
                drawScoreboard(p, r, amber, cyan);
            }
        }
    }

    // Blit pre-cached dot-matrix LED grid & tinted glass glare at exact 1:1 device pixels (<0.1ms!).
    const QTransform baseXf = p->transform();
    const int devW = std::max(1, static_cast<int>(std::round(w * std::max(0.1, baseXf.m11()))));
    const int devH = std::max(1, static_cast<int>(std::round(h * std::max(0.1, baseXf.m22()))));
    ensureDotMask(devW, devH);
    p->save();
    p->setTransform(QTransform::fromTranslate(baseXf.dx(), baseXf.dy()));
    p->drawImage(0, 0, m_dotMask);
    p->restore();
}
