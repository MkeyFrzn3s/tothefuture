#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QQuickPaintedItem>

class Backend;

// Renders the portrait Omarchy cyber-arcade pinball playfield with live accent
// lighting, stainless-steel Cybertruck & Flux Y-Core artwork, ramps, flippers,
// spring plunger, chrome balls, and electric spark effects.
class PlayfieldItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *gameBackend READ backendObject WRITE setBackendObject NOTIFY backendChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)
    Q_PROPERTY(int cornerRadius READ cornerRadius WRITE setCornerRadius NOTIFY cornerRadiusChanged)

public:
    explicit PlayfieldItem(QQuickItem *parent = nullptr);

    QObject *backendObject() const;
    void setBackendObject(QObject *obj);

    QColor accent() const { return m_accent; }
    void setAccent(const QColor &color);

    int cornerRadius() const { return m_cornerRadius; }
    void setCornerRadius(int radius);

    void paint(QPainter *painter) override;

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;

signals:
    void backendChanged();
    void accentChanged();
    void cornerRadiusChanged();

private:
    void updateTextureBudget();
    void ensureStaticCache(int pixelW, int pixelH, double scaleX, double scaleY, double offsetX, double offsetY,
                           const QColor &accent, const QColor &cyan, const QString &era, bool view3D);
    void paintDeckLedsLayer(QPainter *p, double scaleX, double scaleY, double offsetX, double offsetY,
                            const QColor &accent, const QColor &cyan, bool view3D) const;
    quint64 computeDeckStateHash() const;
    void drawFlipper3D(QPainter *p, const struct Flipper &f, const QColor &accent) const;
    void drawSlingshotFlash3D(QPainter *p, QPointF p0, QPointF p1, QPointF p2,
                              const QColor &accent, double flash) const;
    QPointF project3D(double x, double y, double z, bool view3D) const;
    double perspectiveScale3D(double y, double z, bool view3D) const;
    QTransform planeTransform(double z, bool view3D) const;
    void drawCabinet3DBackground(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawCabinet3DForeground(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawHabitrail3D(QPainter *p, const QVector<QPointF> &pts, const QColor &railTint,
                         const QColor &glowColor, double glow) const;
    void drawRampFireTracks(QPainter *p, const QVector<QPointF> &pts, double maxU, double intensity,
                            bool view3D) const;
    void drawBackgroundArt(QPainter *p, const QColor &accent, const QColor &cyan, const QString &era) const;
    void drawBallChannels(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawCabinetAndApron(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawChannelEntrancesStatic(QPainter *p, const QColor &accent, const QColor &cyan, const QString &era) const;
    void drawTimeSectorStatic(QPainter *p, const QColor &accent, const QColor &cyan, const QString &era) const;
    void drawStaticRailsAndPosts(QPainter *p, const QColor &accent) const;
    void drawCybertruckOverlay(QPainter *p, const QColor &accent, const QColor &cyan, int speedMph) const;
    void drawSequenceAndSpeedArrows(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawFluxCore(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawHabitrail(QPainter *p, const QVector<QPointF> &pts, const QColor &railTint,
                       const QColor &glowColor, double glow) const;
    void drawRampDynamic(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawPortalRampDynamic(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawSpinner(QPainter *p, const QColor &accent, const QColor &cyan) const;
    void drawChromePost(QPainter *p, QPointF pos, double radius, const QColor &accent) const;
    void drawCircleInsert(QPainter *p, QPointF center, double radius, const QColor &color,
                          double litIntensity, const QString &label = {}) const;
    void drawPillInsert(QPainter *p, QRectF rect, const QColor &color, double litIntensity,
                        const QString &label) const;
    void drawArrowInsert(QPainter *p, QPointF center, double angleDeg, double size,
                         const QColor &color, double litIntensity, const QString &label = {}) const;
    void drawRubberSlingshot(QPainter *p, QPointF p0, QPointF p1, QPointF p2,
                             const QColor &accent, double flash, bool mirrored) const;
    void drawCenterPost(QPainter *p, const QColor &accent) const;
    void drawFlipper(QPainter *p, const struct Flipper &f, const QColor &accent) const;
    void drawBall(QPainter *p, const struct PinballBall &b, const QColor &accent) const;
    void drawLightningOverlay(QPainter *p, const QColor &accent, const QColor &cyan) const;

    Backend *m_backend = nullptr;
    QColor m_accent{"#FFD60A"};
    int m_cornerRadius = 0;
    QImage m_bgArt;
    QImage m_slingshotArt;

    // Pre-rendered static playfield layers at exact 1:1 device pixels (rebuilt only on resize/theme/era change)
    // split into tight-cropped physical Z-planes to eliminate per-frame CPU scaling & empty-pixel alpha blending:
    //   m_staticCache         = opaque deck, walls, GI pools, static 3D slingshots & center post (CompositionMode_Source!)
    //   m_rampsCache          = tightly cropped translucent crystal-glass ramps
    //   m_cyberRampGlowCache  = tightly cropped glowing Cybertruck Ramp highlight (blitted with opacity = rampGlow)
    //   m_portalRampGlowCache = tightly cropped glowing Time Portal Ramp highlight (blitted with opacity = portalRampGlow)
    //   m_overlayLeft/Right/Bottom = tight edge strips for 3D chrome rails & front lockbar (skips 80% empty center!)
    QImage m_staticCache;
    QImage m_deckComposedCache;
    quint64 m_deckStateHash = 0;
    QElapsedTimer m_deckLedTimer;
    bool m_paintQueued = false;
    QImage m_leftRampCache;
    QPoint m_leftRampOffset;
    QImage m_rightRampCache;
    QPoint m_rightRampOffset;
    QImage m_cyberRampGlowCache;
    QPoint m_cyberRampGlowOffset;
    QImage m_portalRampGlowCache;
    QPoint m_portalRampGlowOffset;
    QImage m_overlayCache;
    QImage m_overlayLeft;
    QImage m_overlayRight;
    QImage m_overlayBottom;
    QPoint m_overlayLeftOffset;
    QPoint m_overlayRightOffset;
    QPoint m_overlayBottomOffset;
    QVector<QPointF> m_rampFireSpline;
    QSize m_cacheSize;
    QColor m_cacheAccent;
    int m_cacheRadius = -1;
    QString m_cacheEra;
    bool m_cacheView3D = false;
    mutable bool m_affine3D = false;
};
