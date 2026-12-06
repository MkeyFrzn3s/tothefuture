#pragma once

#include <QPointF>
#include <QString>
#include <QVector>

// Logical portrait playfield dimensions (scales cleanly to fill rotated 9:16 monitors).
struct TableMetrics {
    static constexpr double Width = 540.0;
    static constexpr double Height = 1000.0;
    static constexpr double BallRadius = 11.5;
    static constexpr double PlungerDividerX = 486.0;
    static constexpr double PlungerCenterX = 505.0;
    static constexpr double PlungerRestY = 906.0;
    static constexpr double PlungerMaxPull = 68.0;
    static constexpr double DrainY = 982.0;
};

struct PinballBall {
    int id = 0;
    double x = 0.0;
    double y = 0.0;
    double vx = 0.0;
    double vy = 0.0;
    double omega = 0.0; // rad/s spin around playfield Z-axis (enables true rolling vs sliding on flipper rubber)
    double radius = TableMetrics::BallRadius;
    bool inPlungerLane = true;
    bool onRamp = false;
    int rampId = 0; // 0 = Cybertruck Steel Ramp (left), 1 = Time Portal Ramp (right -> Era Warp!)
    double rampProgress = 0.0;
    int rampNodesAwarded = 0;
    bool lockedInSaucer = false;
    double saucerTimer = 0.0;
    bool lockedInScientistHole = false;
    double scientistAutoReleaseTimer = 0.0; // >0 during multiball so Lab never stalls multiball play
    int lastFlipperId = -1;
    double flipperShotCooldown = 0.0;
    double stuckTimer = 0.0;
    QVector<QPointF> trail;
};

struct WallSegment {
    QPointF a;
    QPointF b;
    double restitution = 0.55;
    bool isSlingshot = false;
    int slingshotId = -1;
    bool oneWay = false;
    // Outward normal for one-way gates: balls moving along this normal pass freely.
    QPointF passNormal{};

    WallSegment() = default;
    WallSegment(QPointF p0, QPointF p1, double rest = 0.55, bool sling = false, int slingId = -1)
        : a(p0), b(p1), restitution(rest), isSlingshot(sling), slingshotId(slingId) {}
};

struct Flipper {
    int id = 0; // 0 = bottom-left, 1 = bottom-right, 2 = upper-right
    QPointF pivot;
    double length = 78.0;
    double baseRadius = 10.0;
    double tipRadius = 7.5;
    double restAngle = 0.0;    // radians
    double activeAngle = 0.0;  // radians
    double angle = 0.0;        // current radians
    double angularVelocity = 0.0;
    double prevAngularVelocity = 0.0;
    bool pressed = false;

    QPointF tip() const;
};

struct PopBumper {
    int id = 0;
    QPointF center;
    double radius = 27.0;
    double kickSpeed = 660.0;
    double flash = 0.0;
};

struct DropTarget {
    int id = 0;
    QString label;
    QPointF a;
    QPointF b;
    bool dropped = false;
    double flash = 0.0;
};

struct StandupTarget {
    int id = 0;
    QString label;
    QPointF a;
    QPointF b;
    double flash = 0.0;
    double cooldown = 0.0;
    bool isUpperSector = false;
    bool lit = false;
};

struct SpinnerGate {
    QPointF a;
    QPointF b;
    double angle = 0.0;       // radians; each pi rotation awards a tick
    double angularVel = 0.0;  // rad/s
    double accumAngle = 0.0;
    double cooldown = 0.0;
    double flash = 0.0;
};

struct RolloverLane {
    int id = 0;
    QString label;
    QPointF center;
    double radius = 17.0;
    bool lit = false;
    double flash = 0.0;
    double cooldown = 0.0;
};

struct SparkParticle {
    double x = 0.0;
    double y = 0.0;
    double vx = 0.0;
    double vy = 0.0;
    double life = 0.0;
    double maxLife = 0.35;
    bool accentColor = true;
};

enum class PhysicsEventType {
    BumperHit,
    SlingshotHit,
    RolloverHit,
    DropTargetHit,
    DropBankCleared,
    StandupTargetHit,
    UpperSectorTargetHit,
    UpperSectorCleared,
    SpinnerTick,
    LeftOrbitPass,
    RightOrbitPass,
    FullOrbitLoop,
    CybertruckRampShot,
    TimePortalRampShot,
    TimeWarpNodeHit,
    ClockTowerSaucer,
    ScientistMeeting,
    ScientistRelease,
    KickbackSaved,
    WallHit,
    FlipperHit,
    CenterPostHit,
    PlungerStrike,
    BallLaunched,
    BallDrained
};

struct PhysicsEvent {
    PhysicsEventType type;
    int elementId = -1;
    double x = 0.0;
    double y = 0.0;
    double speed = 0.0;
};

// Sub-stepped 2D pinball physics simulation (480 Hz effective collision rate).
class PinballPhysics {
public:
    PinballPhysics();

    void resetTable();
    void spawnBallInPlunger();
    void spawnExtraBallFromSaucer();
    void clearBalls();

    void setLeftFlipper(bool pressed);
    void setRightFlipper(bool pressed);
    void setLeftFlipperAnalog(double pressure);
    void setRightFlipperAnalog(double pressure);
    void setFlippersDisabled(bool disabled);
    void setPlungerHeld(bool held);
    void setPlungerAnalog(double pull);
    bool releasePlunger(double strength);
    void setKickbackLit(bool lit) { m_kickbackLit = lit; }
    bool kickbackLit() const { return m_kickbackLit; }
    bool isScientistMeetingActive() const;
    bool releaseScientistMeeting();

    void nudge(double dx, double dy);
    void cycleRollovers(bool right);
    void resetRollovers();
    bool spotNextDropTarget();

    QVector<PhysicsEvent> step(double dt);

    const QVector<PinballBall> &balls() const { return m_balls; }
    const QVector<WallSegment> &walls() const { return m_walls; }
    const QVector<Flipper> &flippers() const { return m_flippers; }
    const QVector<PopBumper> &bumpers() const { return m_bumpers; }
    const QVector<QPointF> &topPins() const { return m_topPins; }
    double topPinRadius() const { return m_topPinRadius; }
    const QVector<DropTarget> &dropTargets() const { return m_dropTargets; }
    const QVector<StandupTarget> &standupTargets() const { return m_standupTargets; }
    const QVector<RolloverLane> &rollovers() const { return m_rollovers; }
    const SpinnerGate &spinner() const { return m_spinner; }
    const QVector<SparkParticle> &sparks() const { return m_sparks; }
    const QVector<QPointF> &rampPath() const { return m_rampPath; }
    const QVector<QPointF> &portalRampPath() const { return m_portalRampPath; }

    double plungerPull() const { return m_plungerPull; }
    double plungerHeadY() const { return m_plungerHeadY; }
    bool hasBallInPlunger() const;
    QPointF saucerCenter() const { return m_saucerCenter; }
    double saucerRadius() const { return m_saucerRadius; }
    QPointF scientistHoleCenter() const { return m_scientistHoleCenter; }
    double scientistHoleRadius() const { return m_scientistHoleRadius; }
    double scientistGlow() const { return m_scientistGlow; }
    const QVector<QPointF> &nestPosts() const { return m_nestPosts; }
    double nestPostRadius() const { return m_nestPostRadius; }
    QPointF centerPostPos() const { return m_centerPostPos; }
    double centerPostRadius() const { return m_centerPostRadius; }
    double centerPostFlash() const { return m_centerPostFlash; }
    double leftInlaneFlash() const { return m_inlaneFlash[0]; }
    double rightInlaneFlash() const { return m_inlaneFlash[1]; }
    double saucerGlow() const { return m_saucerGlow; }
    double rampGlow() const { return m_rampGlow; }
    double portalRampGlow() const { return m_portalRampGlow; }
    double kickbackFlash() const { return m_kickbackFlash; }
    double leftSlingshotFlash() const { return m_slingFlash[0]; }
    double rightSlingshotFlash() const { return m_slingFlash[1]; }
    double topArchChaseTimer() const { return m_topArchChaseTimer; }
    int topArchChaseDir() const { return m_topArchChaseDir; }
    double shakeX() const { return m_shakeX; }
    double shakeY() const { return m_shakeY; }

    // Exposed for deterministic tests.
    QVector<PinballBall> &mutableBalls() { return m_balls; }

private:
    void buildGeometry();
    void addArcWalls(QPointF center, double rx, double ry, double startDeg, double endDeg, int segments,
                     double restitution = 0.55);
    void emitSparks(double x, double y, int count, double baseSpeed = 240.0, bool accent = true);

    void stepFlippers(double dt);
    void stepBallPhysics(PinballBall &ball, double dt, QVector<PhysicsEvent> &events);
    void resolveWallCollision(PinballBall &ball, const WallSegment &wall, double dt, QVector<PhysicsEvent> &events);
    void resolveFlipperCollision(PinballBall &ball, const Flipper &flipper, double dt, QVector<PhysicsEvent> &events);
    void resolveBallCollisions();

    QVector<PinballBall> m_balls;
    QVector<WallSegment> m_walls;
    QVector<Flipper> m_flippers;
    QVector<PopBumper> m_bumpers;
    QVector<QPointF> m_topPins;
    double m_topPinRadius = 5.5;
    QVector<QPointF> m_nestPosts;
    double m_nestPostRadius = 6.0;
    QVector<DropTarget> m_dropTargets;
    QVector<StandupTarget> m_standupTargets;
    QVector<RolloverLane> m_rollovers;
    SpinnerGate m_spinner;
    QVector<SparkParticle> m_sparks;
    QVector<QPointF> m_rampPath;
    QVector<QPointF> m_portalRampPath;

    QPointF m_saucerCenter{114.0, 246.0};
    double m_saucerRadius = 25.0;
    QPointF m_scientistHoleCenter{422.0, 566.0};
    double m_scientistHoleRadius = 25.0;
    double m_scientistCooldown = 0.0;
    double m_scientistGlow = 0.0;
    double m_scientistGraceTimer = 0.0;
    QPointF m_centerPostPos{252.0, 948.0};
    double m_centerPostRadius = 5.5;
    double m_centerPostFlash = 0.0;
    double m_inlaneFlash[2] = {0.0, 0.0};
    double m_saucerCooldown = 0.0;
    double m_saucerGlow = 0.0;
    double m_rampGlow = 0.0;
    double m_portalRampGlow = 0.0;
    double m_portalCooldown = 0.0;
    double m_orbitCooldown = 0.0;
    double m_rightOrbitCooldown = 0.0;
    double m_launchOrbitGrace = 0.0;
    int m_lastOrbitSide = 0; // -1 = left, +1 = right
    double m_orbitLoopWindow = 0.0;
    double m_topArchChaseTimer = 0.0;
    int m_topArchChaseDir = 1;
    double m_dropBankResetTimer = 0.0;

    bool m_leftPressed = false;
    bool m_rightPressed = false;
    double m_leftPressure = 0.0;
    double m_rightPressure = 0.0;
    double m_leftPower = 1.0;
    double m_rightPower = 1.0;
    bool m_flippersDisabled = false;
    bool m_plungerHeld = false;
    double m_plungerPull = 0.0;
    double m_plungerHeadY = TableMetrics::PlungerRestY;
    double m_plungerVel = 0.0;
    double m_plungerLaunchPower = 0.0;
    bool m_plungerSnapping = false;
    bool m_kickbackLit = true;
    double m_kickbackFlash = 0.0;
    double m_slingFlash[2] = {0.0, 0.0};
    double m_shakeX = 0.0;
    double m_shakeY = 0.0;
    int m_nextBallId = 1;
    unsigned int m_rngState = 0x5EED1985u;

    double randUnit();
};
