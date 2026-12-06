#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QQuickPaintedItem>

class Backend;

// Authentic 1990s Williams/Stern-inspired ColorDMD Dot-Matrix Display.
// Renders glowing discrete plasma/LED pixels showing either the classic arcade
// score/ball/mission readout OR live 60 FPS animated story cutscenes (Cybertruck
// 88 MPH runs, Clock Tower lightning strikes, Time Circuit sequence locks,
// Era Warp wormholes, Radar Speed Traps, and Chapter story vignettes).
class DmdDisplayItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *gameBackend READ backendObject WRITE setBackendObject NOTIFY backendChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY accentChanged)

public:
    explicit DmdDisplayItem(QQuickItem *parent = nullptr);

    QObject *backendObject() const;
    void setBackendObject(QObject *obj);

    QColor accent() const { return m_accent; }
    void setAccent(const QColor &color);

    void paint(QPainter *painter) override;

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;

signals:
    void backendChanged();
    void accentChanged();

private:
    void updateTextureBudget();
    void ensureDotMask(int w, int h);
    void drawScoreboard(QPainter *p, const QRectF &r, const QColor &amber, const QColor &cyan) const;
    void drawScientistBriefing(QPainter *p, const QRectF &r, const QColor &amber, const QColor &cyan) const;
    void drawLabStoryMonitor(QPainter *p, const QRectF &box, int chapter, double animT,
                             const QColor &amber, const QColor &cyan) const;
    void drawCutscene(QPainter *p, const QRectF &r, const QString &clip, double t,
                      const QColor &amber, const QColor &cyan) const;
    void drawMiniCybertruck(QPainter *p, double x, double y, double scale, const QColor &amber,
                            const QColor &cyan, double wheelPhase, bool flames) const;
    void drawMiniClockTower(QPainter *p, double cx, double baseY, double h, const QColor &amber,
                            const QColor &cyan, bool strike, double t) const;
    void drawTopMiniHud(QPainter *p, const QRectF &r, const QColor &amber, const QColor &cyan) const;

    Backend *m_backend = nullptr;
    QColor m_accent{"#FFD60A"};
    QImage m_dotMask;
    QSize m_dotMaskSize;
    QElapsedTimer m_paintThrottle;
};
