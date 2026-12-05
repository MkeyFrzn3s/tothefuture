#pragma once

#include <QColor>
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

signals:
    void backendChanged();
    void accentChanged();
    void cornerRadiusChanged();

private:
    void ensureStaticCache(int pixelW, int pixelH, double scale, double offsetX, double offsetY,
                           const QColor &accent, const QColor &cyan, const QString &era, bool view3D);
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

    // Pre-rendered static playfield layers (rebuilt only on resize/theme/era change)
    // split into true physical Z-planes:
    //   m_staticCache  = playfield deck & recessed walls (z = 0..7, BELOW all lights & balls)
    //   m_rampsCache   = elevated translucent crystal-glass ramps (z = 0..43, ABOVE deck/lights/ground balls)
    //   m_overlayCache = cabinet rails, front lockbar & tempered cover glass (z = 48, ABOVE everything)
    QImage m_staticCache;
    QImage m_rampsCache;
    QImage m_overlayCache;
    QSize m_cacheSize;
    QColor m_cacheAccent;
    int m_cacheRadius = -1;
    QString m_cacheEra;
    bool m_cacheView3D = false;
};
