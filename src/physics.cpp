#include "physics.h"

#include <QRandomGenerator>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
constexpr double Gravity = 760.0;        // Weighty, readable 6°-inclined heavy steel ball roll
constexpr double MaxBallSpeed = 2050.0;
constexpr double FlipperUpSpeed = 26.5;  // rad/s snappy cushioned solenoid actuation
constexpr double FlipperDownSpeed = 15.5; // rad/s return spring
constexpr int SubSteps = 8;
constexpr double Pi = 3.14159265358979323846;

double degToRad(double deg) { return deg * Pi / 180.0; }

double dot(double ax, double ay, double bx, double by) { return ax * bx + ay * by; }

QPointF samplePolyline(const QVector<QPointF> &pts, double t) {
    if (pts.isEmpty())
        return {};
    if (pts.size() == 1 || t <= 0.0)
        return pts.first();
    if (t >= 1.0)
        return pts.last();

    double total = 0.0;
    QVector<double> segLens;
    segLens.reserve(pts.size() - 1);
    for (int i = 0; i + 1 < pts.size(); ++i) {
        const double len = std::hypot(pts[i + 1].x() - pts[i].x(), pts[i + 1].y() - pts[i].y());
        segLens.append(len);
        total += len;
    }
    double target = t * total;
    for (int i = 0; i < segLens.size(); ++i) {
        if (target <= segLens[i] || i == segLens.size() - 1) {
            const double u = segLens[i] > 1e-6 ? target / segLens[i] : 0.0;
            return {pts[i].x() + (pts[i + 1].x() - pts[i].x()) * u,
                    pts[i].y() + (pts[i + 1].y() - pts[i].y()) * u};
        }
        target -= segLens[i];
    }
    return pts.last();
}
} // namespace

QPointF Flipper::tip() const {
    return {pivot.x() + std::cos(angle) * length, pivot.y() + std::sin(angle) * length};
}

PinballPhysics::PinballPhysics() {
    m_rngState = QRandomGenerator::global()->generate() ^ 0x5EED1985u;
    if (m_rngState == 0u)
        m_rngState = 0x5EED1985u;
    buildGeometry();
    resetTable();
}

double PinballPhysics::randUnit() {
    m_rngState = m_rngState * 1664525u + 1013904223u;
    return static_cast<double>((m_rngState >> 8) & 0xFFFFFFu) / static_cast<double>(0x1000000u);
}

void PinballPhysics::addArcWalls(QPointF center, double rx, double ry, double startDeg, double endDeg, int segments,
                                 double restitution) {
    for (int i = 0; i < segments; ++i) {
        const double t0 = degToRad(startDeg + (endDeg - startDeg) * (static_cast<double>(i) / segments));
        const double t1 = degToRad(startDeg + (endDeg - startDeg) * (static_cast<double>(i + 1) / segments));
        WallSegment seg;
        seg.a = {center.x() + std::cos(t0) * rx, center.y() + std::sin(t0) * ry};
        seg.b = {center.x() + std::cos(t1) * rx, center.y() + std::sin(t1) * ry};
        seg.restitution = restitution;
        m_walls.append(seg);
    }
}

void PinballPhysics::buildGeometry() {
    m_walls.clear();
    m_flippers.clear();
    m_bumpers.clear();
    m_dropTargets.clear();
    m_standupTargets.clear();
    m_rollovers.clear();
    m_rampPath.clear();

    // Outer cabinet arch: smooth brushed stainless-steel ellipse from right plunger wall (524, 240)
    // over the top (271, 20) down to the left wall (18, 240). Low steel restitution (0.28)
    // lets fast balls hug the curved arch cleanly in BOTH clockwise & counter-clockwise loops!
    addArcWalls({271.0, 240.0}, 253.0, 220.0, 0.0, -180.0, 44, 0.28);

    // Left outer wall and right plunger outer wall (heavy solid-steel low bounce).
    m_walls.append({{18.0, 240.0}, {18.0, 842.0}, 0.32});
    m_walls.append({{524.0, 240.0}, {524.0, 982.0}, 0.28});

    // Plunger shooter lane inner divider wall stops cleanly at y = 238 with no
    // overhanging pocket above the one-way gate.
    m_walls.append({{486.0, 982.0}, {486.0, 238.0}, 0.30});

    // One-way gate across top of plunger lane: slopes steeply down-left from the
    // outer arch (518, 178) to the top of the divider (486, 238). Launched balls
    // pass freely upward-left; any ball falling back from the upper-right arch
    // rolls smoothly left off the gate into the main playfield with zero pocket.
    {
        WallSegment gate;
        gate.a = {486.0, 238.0};
        gate.b = {518.0, 178.0};
        gate.restitution = 0.34;
        gate.oneWay = true;
        gate.passNormal = {-0.882, -0.471};
        m_walls.append(gate);
    }

    // Upper-left orbit inner guide separates the 88 MPH Speed Trap lane from
    // the Clock Tower and bridges smoothly into the F-L-X entry divider (164, 104)
    // so clockwise loops never leak out beside the clock: weak shots carry over into
    // F-L-X while strong shots wrap cleanly all the way around the top arch!
    addArcWalls({160.0, 248.0}, 92.0, 118.0, -152.0, -110.0, 10, 0.30);
    m_walls.append({{128.5, 137.1}, {148.0, 121.0}, 0.22});
    m_walls.append({{148.0, 121.0}, {164.0, 104.0}, 0.22});

    // Top-left one-way arch gate (authentic Williams/Stern rollover gate!):
    // Left Orbit flipper shots pass freely up-right into F-L-X, while launched
    // plunger balls traveling right-to-left rebound briskly across the F-L-X
    // Skill Shot lanes & Tesla Bumpers instead of dropping dead into one spot!
    {
        WallSegment topGate;
        topGate.a = {152.0, 45.0};
        topGate.b = {164.0, 104.0};
        topGate.restitution = 0.50;
        topGate.oneWay = true;
        topGate.passNormal = {0.978, -0.210};
        m_walls.append(topGate);
    }

    // Top F-L-X arcade rollover lane dividers following the curved upper arch contour
    // with flared outer entry funnels for graceful arcade ball capture into bumper mayhem!
    m_walls.append({{164.0, 104.0}, {174.0, 122.0}, 0.44});
    m_walls.append({{174.0, 122.0}, {174.0, 162.0}, 0.44});
    m_walls.append({{228.0, 90.0},  {228.0, 158.0}, 0.44});
    m_walls.append({{282.0, 90.0},  {282.0, 158.0}, 0.44});
    m_walls.append({{346.0, 104.0}, {336.0, 122.0}, 0.44});
    m_walls.append({{336.0, 122.0}, {336.0, 162.0}, 0.44});

    m_rollovers = {
        {0, "F", {201.0, 130.0}, 17.0, false, 0.0, 0.0},
        {1, "L", {255.0, 124.0}, 17.0, false, 0.0, 0.0},
        {2, "X", {309.0, 130.0}, 17.0, false, 0.0, 0.0},
    };

    // Lively rubber-ringed top caps on the F/L and L/X divider posts so balls
    // raining down from the top arch bounce unpredictably between F, L, and X!
    m_topPins = {
        {228.0, 90.0},
        {282.0, 90.0},
    };

    // Flanking upper bumper-nest rubber reflector posts keep balls ricocheting
    // wildly between the 3 Tesla Coil bumpers and back UP into the F-L-X lanes,
    // while leaving a clean ~40px Right Orbit Reverse-Loop lane beside WARP!
    m_nestPosts = {
        {166.0, 194.0},
        {360.0, 194.0},
    };

    // Three high-voltage 1.21 GW Tesla Coil pop bumpers in an energetic upper triangle:
    // wide center throat lets upward shots reach F-L-X cleanly, while shifting bumper #2
    // slightly inward opens a shootable Right Orbit lane (x=351..392) beside the WARP ramp!
    m_bumpers = {
        {0, {270.0, 206.0}, 25.0, 640.0, 0.0},
        {1, {214.0, 270.0}, 25.0, 640.0, 0.0},
        {2, {326.0, 270.0}, 25.0, 640.0, 0.0},
    };

    // Clock Tower saucer deflector roof (covers top -158..-48 deg so balls
    // falling straight down from launches glance off into the bumpers/spinner,
    // while intentional upward-left shots from the Upper-Right Flipper lock cleanly!).
    addArcWalls(m_saucerCenter, 29.0, 29.0, -158.0, -48.0, 8, 0.42);

    // Wide-open Left Orbit Highway (x = 18..68 stays unobstructed for bottom-flipper
    // shots straight up into the 88 MPH Speed Trap & F-L-X top dome!) plus compact
    // Cybertruck Steel Ramp mouth & G-P-U bulkhead.
    m_walls.append({{68.0, 338.0}, {114.0, 348.0}, 0.36});
    m_walls.append({{68.0, 338.0}, {68.0, 414.0}, 0.32});
    m_walls.append({{68.0, 414.0}, {104.0, 424.0}, 0.36});
    m_walls.append({{104.0, 424.0}, {168.0, 448.0}, 0.38});

    // Kinetic 1.21 GW Flux Spinner positioned right on the Upper-Right Flipper
    // shot line toward the Clock Tower Lock!
    m_spinner = {};
    m_spinner.a = {144.0, 286.0};
    m_spinner.b = {174.0, 312.0};

    // Elevated crystal-glass Cybertruck Ramp spline: wide, graceful sweeping rollercoaster
    // curve over the upper-left playfield that banks smoothly down into the left inlane!
    m_rampPath = {
        {98.0, 378.0},
        {48.0, 358.0},
        {34.0, 292.0},
        {38.0, 204.0},
        {62.0, 128.0},
        {108.0, 82.0},
        {146.0, 108.0},
        {130.0, 168.0},
        {78.0, 248.0},
        {46.0, 380.0},
        {50.0, 540.0},
        {72.0, 710.0},
    };

    // Second elevated crystal-glass ramp: Time Portal Ramp (right-center shot from
    // bottom-left flipper tip!) — wide sweeping glass arc over the upper-right dome
    // through the Past/Future Time-Warp vortex down onto the upper-right flipper!
    m_portalRampPath = {
        {418.0, 352.0},
        {448.0, 290.0},
        {466.0, 212.0},
        {454.0, 130.0},
        {410.0, 72.0},
        {354.0, 62.0},
        {344.0, 112.0},
        {396.0, 174.0},
        {452.0, 266.0},
        {470.0, 382.0},
    };

    // Silky-smooth zero-bounce curved Upper-Right Flipper feed chute:
    // curves tangentially onto the exact top surface of the upper flipper hub
    // ({446, 455}) so WARP exits & Clockwise Loops glide seamlessly onto the blade
    // with ZERO hopping, letting the player aim all 4 distinct plays cleanly!
    m_walls.append({{486.0, 346.0}, {483.0, 392.0}, 0.02});
    m_walls.append({{483.0, 392.0}, {471.0, 432.0}, 0.02});
    m_walls.append({{471.0, 432.0}, {446.0, 455.0}, 0.02});
    m_walls.append({{452.0, 476.0}, {486.0, 514.0}, 0.32});

    // Left 3-target Flux Drop Bank ("1", "9", "5") angled slightly inward (~10 deg)
    // so deliberate Bottom-Right AND Upper-Right tip cross-shots nail 1-9-5 cleanly
    // while keeping the Left Orbit & Left Outlane Kickback lane wide open (>34 px clear)!
    m_dropTargets = {
        {0, "1", {24.0, 486.0}, {28.0, 514.0}, false, 0.0},
        {1, "9", {28.0, 522.0}, {32.0, 550.0}, false, 0.0},
        {2, "5", {32.0, 558.0}, {36.0, 586.0}, false, 0.0},
    };

    // Standup targets:
    // 0-1: Right "Bully" targets below upper flipper.
    // 2-4: Upper Time Sector "G - P - U" targets along the Time Sector bulkhead,
    //      aimed right at the Upper-Right Flipper!
    m_standupTargets = {
        {0, "B1", {476.0, 548.0}, {476.0, 588.0}, 0.0, 0.0, false, false},
        {1, "B2", {476.0, 600.0}, {476.0, 640.0}, 0.0, 0.0, false, false},
        {2, "G",  {96.0,  424.0}, {116.0, 431.0}, 0.0, 0.0, true,  false},
        {3, "P",  {120.0, 433.0}, {140.0, 440.0}, 0.0, 0.0, true,  false},
        {4, "U",  {144.0, 442.0}, {164.0, 449.0}, 0.0, 0.0, true,  false},
    };

    // Subtle rubber-clad side deflectors above the outlanes: tame wild horizontal
    // bounces while leaving a clean, fair ~29px physical side channel opening!
    m_walls.append({{18.0, 636.0}, {25.0, 662.0}, 0.28});
    m_walls.append({{486.0, 632.0}, {479.0, 658.0}, 0.28});

    // Outlane / Inlane dividers flowing seamlessly into zero-bounce curved stainless-steel
    // inlane chutes aligned TANGENTIALLY (35.35 deg) with the exact top surface of the conic
    // bottom flippers (same silky zero-hop curve geometry as the Upper-Right Flipper feed!)
    // so balls glide smoothly from both channels onto the flippers with ZERO speed-bump!
    m_walls.append({{54.0, 736.0}, {54.0, 780.0}, 0.06});
    m_walls.append({{54.0, 780.0}, {66.0, 804.0}, 0.02});
    m_walls.append({{66.0, 804.0}, {96.0, 833.5}, 0.02});
    m_walls.append({{96.0, 833.5}, {142.0, 866.2}, 0.02});

    m_walls.append({{450.0, 694.0}, {450.0, 780.0}, 0.06});
    m_walls.append({{450.0, 780.0}, {438.0, 804.0}, 0.02});
    m_walls.append({{438.0, 804.0}, {408.0, 833.5}, 0.02});
    m_walls.append({{408.0, 833.5}, {362.0, 866.2}, 0.02});

    // Lower apron walls guiding outlane drains cleanly into the trough.
    m_walls.append({{18.0, 842.0}, {154.0, 938.0}, 0.20});
    m_walls.append({{154.0, 938.0}, {182.0, 996.0}, 0.20});
    m_walls.append({{486.0, 842.0}, {350.0, 938.0}, 0.20});
    m_walls.append({{350.0, 938.0}, {322.0, 996.0}, 0.20});

    // Left Slingshot triangle (calm 0.22 side/bottom skirts so the lower playfield is never bouncy;
    // diagonal face is the active kicker).
    m_walls.append({{92.0, 694.0}, {92.0, 786.0}, 0.22});
    m_walls.append({{92.0, 786.0}, {140.0, 822.0}, 0.22});
    m_walls.append({{92.0, 694.0}, {140.0, 822.0}, 0.36, true, 0});

    // Right Slingshot triangle (calm 0.22 side/bottom skirts; diagonal face is active kicker).
    m_walls.append({{412.0, 694.0}, {412.0, 786.0}, 0.22});
    m_walls.append({{412.0, 786.0}, {364.0, 822.0}, 0.22});
    m_walls.append({{412.0, 694.0}, {364.0, 822.0}, 0.36, true, 1});

    // Conic Pinball Flippers spaced cleanly around the rubber Center Drain Post
    // (27px clear drain gap on either side of the center post for a 23px ball):
    // 0: Bottom-Left, 1: Bottom-Right, 2: Extra Upper-Right.
    Flipper left;
    left.id = 0;
    left.pivot = {144.0, 882.0};
    left.length = 80.0;
    left.baseRadius = 13.8;
    left.tipRadius = 5.6;
    left.restAngle = degToRad(29.5);
    left.activeAngle = degToRad(-30.0);
    left.angle = left.restAngle;

    Flipper right;
    right.id = 1;
    right.pivot = {360.0, 882.0};
    right.length = 80.0;
    right.baseRadius = 13.8;
    right.tipRadius = 5.6;
    right.restAngle = degToRad(150.5);
    right.activeAngle = degToRad(210.0);
    right.angle = right.restAngle;

    Flipper upper;
    upper.id = 2;
    upper.pivot = {452.0, 466.0};
    upper.length = 66.0;
    upper.baseRadius = 12.2;
    upper.tipRadius = 5.2;
    upper.restAngle = degToRad(150.0);
    upper.activeAngle = degToRad(204.0);
    upper.angle = upper.restAngle;

    m_flippers = {left, right, upper};
}

void PinballPhysics::resetTable() {
    m_balls.clear();
    m_sparks.clear();
    m_leftPressed = false;
    m_rightPressed = false;
    m_leftPressure = 0.0;
    m_rightPressure = 0.0;
    m_leftPower = 1.0;
    m_rightPower = 1.0;
    m_flippersDisabled = false;
    m_plungerHeld = false;
    m_plungerPull = 0.0;
    m_plungerHeadY = TableMetrics::PlungerRestY;
    m_plungerVel = 0.0;
    m_plungerLaunchPower = 0.0;
    m_plungerSnapping = false;
    m_kickbackLit = true;
    m_kickbackFlash = 0.0;
    m_saucerCooldown = 0.0;
    m_saucerGlow = 0.0;
    m_scientistCooldown = 0.0;
    m_scientistGlow = 0.0;
    m_scientistGraceTimer = 0.0;
    m_centerPostFlash = 0.0;
    m_inlaneFlash[0] = m_inlaneFlash[1] = 0.0;
    m_rampGlow = 0.0;
    m_portalRampGlow = 0.0;
    m_portalCooldown = 0.0;
    m_orbitCooldown = 0.0;
    m_rightOrbitCooldown = 0.0;
    m_launchOrbitGrace = 0.0;
    m_lastOrbitSide = 0;
    m_orbitLoopWindow = 0.0;
    m_topArchChaseTimer = 0.0;
    m_topArchChaseDir = 1;
    m_dropBankResetTimer = 0.0;
    m_slingFlash[0] = m_slingFlash[1] = 0.0;
    m_shakeX = m_shakeY = 0.0;

    for (auto &f : m_flippers) {
        f.angle = f.restAngle;
        f.angularVelocity = 0.0;
        f.prevAngularVelocity = 0.0;
        f.pressed = false;
    }
    for (auto &b : m_bumpers)
        b.flash = 0.0;
    for (auto &d : m_dropTargets) {
        d.dropped = false;
        d.flash = 0.0;
    }
    for (auto &s : m_standupTargets) {
        s.flash = 0.0;
        s.cooldown = 0.0;
        s.lit = false;
    }
    m_spinner.angle = 0.0;
    m_spinner.angularVel = 0.0;
    m_spinner.accumAngle = 0.0;
    m_spinner.cooldown = 0.0;
    m_spinner.flash = 0.0;
    resetRollovers();
}

void PinballPhysics::resetRollovers() {
    for (auto &r : m_rollovers) {
        r.lit = false;
        r.flash = 0.0;
        r.cooldown = 0.0;
    }
}

bool PinballPhysics::spotNextDropTarget() {
    for (auto &d : m_dropTargets) {
        if (!d.dropped) {
            d.dropped = true;
            d.flash = 1.0;
            const QPointF mid = (d.a + d.b) * 0.5;
            emitSparks(mid.x(), mid.y(), 12, 240.0, true);
            const bool allDropped = std::all_of(m_dropTargets.begin(), m_dropTargets.end(),
                                                [](const DropTarget &t) { return t.dropped; });
            if (allDropped) {
                m_dropBankResetTimer = 1.6;
                m_kickbackLit = true;
            }
            return true;
        }
    }
    return false;
}

void PinballPhysics::spawnBallInPlunger() {
    PinballBall ball;
    ball.id = m_nextBallId++;
    ball.x = TableMetrics::PlungerCenterX;
    ball.y = TableMetrics::PlungerRestY - ball.radius - 1.0;
    ball.inPlungerLane = true;
    m_balls.append(ball);
}

void PinballPhysics::spawnExtraBallFromSaucer() {
    PinballBall ball;
    ball.id = m_nextBallId++;
    ball.x = m_saucerCenter.x() + 14.0;
    ball.y = m_saucerCenter.y() + 18.0;
    ball.vx = 230.0 + (randUnit() - 0.5) * 90.0;
    ball.vy = 390.0 + randUnit() * 80.0;
    ball.inPlungerLane = false;
    m_balls.append(ball);
    m_saucerCooldown = 1.0;
    m_saucerGlow = 1.0;
    emitSparks(m_saucerCenter.x(), m_saucerCenter.y(), 16, 320.0, true);
}

void PinballPhysics::clearBalls() {
    m_balls.clear();
}

bool PinballPhysics::hasBallInPlunger() const {
    for (const auto &b : m_balls)
        if (b.inPlungerLane && b.x > TableMetrics::PlungerDividerX)
            return true;
    return false;
}

bool PinballPhysics::isScientistMeetingActive() const {
    for (const auto &b : m_balls)
        if (b.lockedInScientistHole)
            return true;
    return false;
}

bool PinballPhysics::releaseScientistMeeting() {
    if (m_scientistGraceTimer > 0.0)
        return false;
    bool released = false;
    for (auto &b : m_balls) {
        if (b.lockedInScientistHole) {
            b.lockedInScientistHole = false;
            // Safely feed the ball cleanly past the left slingshot right onto the center of
            // the lower-left flipper blade (x ~ 170..190 at y=855, never down the center drain!).
            b.x = m_scientistHoleCenter.x() - 12.0;
            b.y = m_scientistHoleCenter.y() + 8.0;
            b.vx = -345.0 + (randUnit() - 0.5) * 20.0;
            b.vy = 135.0 + (randUnit() - 0.5) * 16.0;
            released = true;
        }
    }
    if (released) {
        m_scientistCooldown = 2.0;
        m_scientistGlow = 1.0;
        emitSparks(m_scientistHoleCenter.x(), m_scientistHoleCenter.y(), 16, 260.0, false);
    }
    return released;
}

void PinballPhysics::setLeftFlipper(bool pressed) {
    if (pressed && !m_leftPressed && !m_flippersDisabled)
        cycleRollovers(false);
    m_leftPressed = pressed;
    m_leftPressure = pressed ? 1.0 : 0.0;
    m_leftPower = 1.0;
}

void PinballPhysics::setRightFlipper(bool pressed) {
    if (pressed && !m_rightPressed && !m_flippersDisabled)
        cycleRollovers(true);
    m_rightPressed = pressed;
    m_rightPressure = pressed ? 1.0 : 0.0;
    m_rightPower = 1.0;
}

void PinballPhysics::setLeftFlipperAnalog(double pressure) {
    const double clamped = qBound(0.0, pressure, 1.0);
    const double delta = clamped - m_leftPressure;
    const bool nowActive = clamped > 0.12;
    if (nowActive && !m_leftPressed && !m_flippersDisabled)
        cycleRollovers(false);
    m_leftPressed = nowActive;
    // Fast/deep trigger pulls drive full solenoid snap; gentle partial pulls stay soft for cradling.
    if (delta > 0.0)
        m_leftPower = qBound(0.32, clamped * 0.65 + std::min(1.0, delta * 6.5) * 0.55, 1.15);
    else if (!nowActive)
        m_leftPower = 1.0;
    m_leftPressure = clamped;
}

void PinballPhysics::setRightFlipperAnalog(double pressure) {
    const double clamped = qBound(0.0, pressure, 1.0);
    const double delta = clamped - m_rightPressure;
    const bool nowActive = clamped > 0.12;
    if (nowActive && !m_rightPressed && !m_flippersDisabled)
        cycleRollovers(true);
    m_rightPressed = nowActive;
    if (delta > 0.0)
        m_rightPower = qBound(0.32, clamped * 0.65 + std::min(1.0, delta * 6.5) * 0.55, 1.15);
    else if (!nowActive)
        m_rightPower = 1.0;
    m_rightPressure = clamped;
}

void PinballPhysics::setFlippersDisabled(bool disabled) {
    m_flippersDisabled = disabled;
}

void PinballPhysics::setPlungerAnalog(double pull) {
    if (!m_plungerHeld && !m_plungerSnapping) {
        m_plungerPull = qBound(0.0, pull, 1.0);
        m_plungerHeadY = TableMetrics::PlungerRestY + m_plungerPull * TableMetrics::PlungerMaxPull;
        if (m_plungerPull > 0.001)
            m_plungerVel = 0.0; // prevent recoil spring fighting live analog stick pull at bottom
    }
}

bool PinballPhysics::releasePlunger(double strength) {
    const double power = qBound(0.0, strength, 1.0);
    m_plungerPull = 0.0;
    if (power <= 0.05) {
        m_plungerHeadY = TableMetrics::PlungerRestY;
        m_plungerVel = 0.0;
        m_plungerSnapping = false;
        return false;
    }

    // Begin physical upward spring return of the plunger striker head; a ball
    // is launched ONLY if it physically contacts the rising striker tip!
    // Authentic progressive spring curve with a tactile short-plunge sweet spot:
    //   - Very weak pull (~0.06..0.30): stalls in the shooter lane & returns to plunger.
    //   - Short plunge   (~0.36..0.56): clears the top gate, drops before F-L-X onto right side!
    //   - Strong / full  (~0.62..1.00): climbs over the top arch across F, L, and X!
    m_plungerLaunchPower = power;
    double speed = 560.0;
    if (power <= 0.30) {
        speed = 560.0 + (power / 0.30) * 380.0;              // 560 -> 940 (returns to plunger)
    } else if (power <= 0.56) {
        const double u = (power - 0.30) / 0.26;
        speed = 940.0 + u * 200.0;                           // 940 -> 1140 (smooth short-plunge window!)
    } else {
        const double u = (power - 0.56) / 0.44;
        speed = 1140.0 + u * 820.0;                          // 1140 -> 1960 (full arch -> F-L-X!)
    }
    m_plungerVel = -speed;
    m_plungerSnapping = true;
    return true;
}

void PinballPhysics::setPlungerHeld(bool held) {
    if (held) {
        m_plungerSnapping = false;
        m_plungerVel = 0.0;
    } else if (m_plungerHeld && m_plungerPull > 0.05) {
        releasePlunger(m_plungerPull);
    }
    m_plungerHeld = held;
}

void PinballPhysics::nudge(double dx, double dy) {
    // Stronger directional table shove oriented directly along the stick push
    // (or keyboard direction), with matching cabinet visual jolt.
    m_shakeX = qBound(-14.0, m_shakeX + dx * 12.0, 14.0);
    m_shakeY = qBound(-14.0, m_shakeY + dy * 12.0, 14.0);
    for (auto &ball : m_balls) {
        if (!ball.inPlungerLane && !ball.onRamp && !ball.lockedInSaucer && !ball.lockedInScientistHole) {
            ball.vx += dx * 360.0;
            ball.vy += dy * 340.0;
        }
    }
}

void PinballPhysics::cycleRollovers(bool right) {
    if (m_rollovers.size() < 2)
        return;
    if (right) {
        const bool last = m_rollovers.last().lit;
        for (int i = m_rollovers.size() - 1; i > 0; --i)
            m_rollovers[i].lit = m_rollovers[i - 1].lit;
        m_rollovers[0].lit = last;
    } else {
        const bool first = m_rollovers.first().lit;
        for (int i = 0; i + 1 < m_rollovers.size(); ++i)
            m_rollovers[i].lit = m_rollovers[i + 1].lit;
        m_rollovers.last().lit = first;
    }
}

void PinballPhysics::emitSparks(double x, double y, int count, double baseSpeed, bool accent) {
    for (int i = 0; i < count; ++i) {
        if (m_sparks.size() > 140)
            m_sparks.removeFirst();
        const double ang = randUnit() * 2.0 * Pi;
        const double spd = baseSpeed * (0.35 + randUnit() * 0.9);
        SparkParticle p;
        p.x = x;
        p.y = y;
        p.vx = std::cos(ang) * spd;
        p.vy = std::sin(ang) * spd;
        p.maxLife = 0.18 + randUnit() * 0.24;
        p.life = p.maxLife;
        p.accentColor = accent || (i % 2 == 0);
        m_sparks.append(p);
    }
}

void PinballPhysics::stepFlippers(double dt) {
    // VPX / nFozzy-inspired solenoid ramp-up + EOS (End-Of-Stroke) damping:
    // smooth ~20ms coil acceleration and gentle rubber stop cushioning near full lift,
    // enabling authentic live-catches, drop-catches, tap-passes, and crisp full shots.
    constexpr double CoilAccel = 1550.0;   // rad/s^2 snappy solenoid ramp-up
    constexpr double ReturnAccel = 880.0;  // rad/s^2 crisp mechanical return spring
    constexpr double EosZone = 0.11;       // ~6.3 deg cushioned EOS deceleration zone

    for (auto &f : m_flippers) {
        const double pressure = m_flippersDisabled ? 0.0 : (f.id == 0 ? m_leftPressure : m_rightPressure);
        const double power = f.id == 0 ? m_leftPower : m_rightPower;
        f.pressed = pressure > 0.12;
        f.prevAngularVelocity = f.angularVelocity;

        // Analog target elevation scales smoothly with trigger pressure.
        const double target = f.restAngle + (f.activeAngle - f.restAngle) * pressure;
        const double diff = target - f.angle;
        const double absDiff = std::abs(diff);

        if (absDiff < 1e-4) {
            f.angle = target;
            f.angularVelocity = 0.0;
            continue;
        }

        const bool movingUp = (f.id == 0 && diff < 0.0) || (f.id != 0 && diff > 0.0);
        const double maxSpeed = movingUp ? (FlipperUpSpeed * power) : FlipperDownSpeed;
        // Smooth EOS deceleration in final 6 degrees so live catches cushion naturally.
        const double eosFactor = (movingUp && absDiff < EosZone) ? (0.35 + 0.65 * (absDiff / EosZone)) : 1.0;
        const double desiredVel = (diff > 0.0 ? 1.0 : -1.0) * maxSpeed * eosFactor;
        const double accel = movingUp ? CoilAccel : ReturnAccel;
        const double maxDv = accel * dt;
        const double dv = desiredVel - f.angularVelocity;
        if (std::abs(dv) <= maxDv)
            f.angularVelocity = desiredVel;
        else
            f.angularVelocity += (dv > 0.0 ? maxDv : -maxDv);

        const double prev = f.angle;
        const double next = f.angle + f.angularVelocity * dt;
        // Clamp cleanly at target without overshooting.
        if ((diff > 0.0 && next >= target) || (diff < 0.0 && next <= target)) {
            f.angle = target;
            f.angularVelocity = dt > 1e-6 ? (f.angle - prev) / dt : 0.0;
        } else {
            f.angle = next;
        }
    }
}

void PinballPhysics::resolveWallCollision(PinballBall &ball, const WallSegment &wall, double dt,
                                          QVector<PhysicsEvent> &events) {
    const double abx = wall.b.x() - wall.a.x();
    const double aby = wall.b.y() - wall.a.y();
    const double lenSq = abx * abx + aby * aby;
    if (lenSq < 1e-6)
        return;

    const double t = qBound(0.0, ((ball.x - wall.a.x()) * abx + (ball.y - wall.a.y()) * aby) / lenSq, 1.0);
    const double cx = wall.a.x() + abx * t;
    const double cy = wall.a.y() + aby * t;
    const double dx = ball.x - cx;
    const double dy = ball.y - cy;
    const double distSq = dx * dx + dy * dy;
    const double minDist = ball.radius + 2.0;

    if (distSq >= minDist * minDist || distSq < 1e-9)
        return;

    // One-way gates allow balls traveling in the pass direction to slip straight through.
    if (wall.oneWay) {
        if (dot(ball.vx, ball.vy, wall.passNormal.x(), wall.passNormal.y()) > 0.0) {
            // Top-left spring-wire flapper gate adds subtle realistic wire-flap drag on
            // clockwise loops so weak/medium shots lose just enough speed to drop into
            // F-L-X while strong shots still blast all the way around the top arch!
            if (ball.y < 115.0 && ball.x < 190.0 && ball.vx > 120.0) {
                const double dragFactor = std::pow(0.962, dt * 60.0 * 4.0);
                ball.vx *= dragFactor;
                ball.vy *= dragFactor;
            }
            return;
        }
    }

    const double dist = std::sqrt(distSq);
    const double nx = dx / dist;
    const double ny = dy / dist;

    // Separate ball out of wall overlap.
    ball.x += nx * (minDist - dist);
    ball.y += ny * (minDist - dist);

    const double vn = ball.vx * nx + ball.vy * ny;
    if (vn < 0.0) {
        const double impactSpeed = -vn;
        if (wall.isSlingshot && impactSpeed > 115.0) {
            // Controlled slingshot solenoid kicks crisply UP into the mid-playfield without
            // making the lower playfield feel hyper-bouncy!
            const double kick = std::max(320.0, impactSpeed * 0.90);
            ball.vx += nx * (impactSpeed * 0.56 + kick * 0.58);
            ball.vy += ny * (impactSpeed * 0.72 + kick * 0.76) - 145.0;
            if (wall.slingshotId >= 0 && wall.slingshotId < 2)
                m_slingFlash[wall.slingshotId] = 1.0;
            emitSparks(cx, cy, 10, 240.0, true);
            events.append({PhysicsEventType::SlingshotHit, wall.slingshotId, cx, cy, impactSpeed});
        } else {
            double effRest = wall.restitution;
            // Flexible spring-wire one-way gate at the top arch: absorbs varying
            // horizontal momentum and scatters high-speed launches across F, L, and X!
            const bool isTopWireGate = wall.oneWay && ball.y < 130.0 && ball.x < 200.0 && impactSpeed > 150.0;
            // Plunger-lane one-way gate damper: absorbs violent clockwise rebounds from
            // fast top-arch loops and guides balls cleanly down the right wall onto the
            // Upper-Right Flipper feed rail instead of bouncing them into the center drain!
            const bool isPlungerGateFeed = wall.oneWay && ball.x > 460.0 && ball.y > 140.0 && ball.y < 255.0 && impactSpeed > 110.0;
            if (isTopWireGate)
                effRest = 0.14 + randUnit() * 0.58;
            else if (isPlungerGateFeed)
                effRest = 0.08;

            ball.vx -= (1.0 + effRest) * vn * nx;
            ball.vy -= (1.0 + effRest) * vn * ny;
            // Time-scaled low rolling friction keeps inlanes and rails silky fast
            // and couples ball spin naturally into wall contact.
            const double tx = -ny;
            const double ty = nx;
            const double vt = ball.vx * tx + ball.vy * ty;
            const double friction = std::min(0.06, 0.25 * dt);
            ball.vx -= vt * friction * tx;
            ball.vy -= vt * friction * ty;
            // Sync spin smoothly toward rolling along the wall (prevents artificial spin spikes).
            const double targetOmega = vt / ball.radius;
            ball.omega += (targetOmega - ball.omega) * std::min(0.25, 3.5 * dt);
            // Prevent balls from ever balancing dead-center atop a vertical post tip.
            if (std::abs(nx) < 0.06 && ny < -0.94 && std::abs(ball.vx) < 28.0)
                ball.vx += (ball.x >= cx ? 38.0 : -38.0);
            if (isTopWireGate) {
                // Balanced 3-lane wire-flapper arc scatter: rebounding balls span evenly
                // across F (soft), L (mid), and X (lively) into Tesla Bumper mayhem
                // without skewing heavily into F or overshooting past X!
                // Ballistically balanced wire-flapper scatter: rebounding balls arc
                // cleanly into F (~201), L (~255), and X (~309) with equal 1/3 probability
                // and zero overshoot past the X divider!
                const double r = randUnit();
                const double jitter = (randUnit() - 0.5) * 18.0;
                if (r < 0.333) {
                    ball.vx = 105.0 + jitter;
                    ball.vy = 45.0 + jitter * 0.5;
                } else if (r < 0.667) {
                    ball.vx = 222.0 + jitter;
                    ball.vy = -58.0 + jitter * 0.5;
                } else {
                    ball.vx = 298.0 + jitter;
                    ball.vy = -112.0 + jitter * 0.5;
                }
            } else if (isPlungerGateFeed) {
                // Channel clockwise top-arch loops smoothly down the right wall
                // straight onto the Upper-Right Flipper feed chute without hopping!
                ball.vx = qBound(-42.0, ball.vx, -10.0);
                ball.vy = qBound(190.0, std::max(ball.vy, impactSpeed * 0.45), 310.0);
            } else if (std::abs(wall.a.x() - 18.0) < 1.0 && std::abs(wall.b.x() - 18.0) < 1.0 &&
                       ball.y > 235.0 && ball.y < 335.0 && impactSpeed > 260.0 && ball.vy < -80.0) {
                // Beveled stainless-steel Left Orbit Bank Curve: channels fast Upper-Right
                // Flipper cross-shots smoothly UP the Left Orbit into repeatable Clockwise Loops!
                const double bankSpd = std::max(980.0, std::hypot(ball.vx, ball.vy) * 1.15);
                ball.vx = qBound(-30.0, ball.vx * 0.10, 28.0);
                ball.vy = -bankSpd;
            }
            if (impactSpeed > 260.0) {
                emitSparks(cx, cy, 4, 140.0, false);
                events.append({PhysicsEventType::WallHit, -1, cx, cy, impactSpeed});
            }
        }
    }
}

void PinballPhysics::resolveFlipperCollision(PinballBall &ball, const Flipper &flipper, double dt,
                                             QVector<PhysicsEvent> &events) {
    // On the Upper-Right Flipper (id == 2), shots fire across the sweeping arc of the
    // rising blade — prevent the tip from catching up 20ms later and clobbering early aim!
    if (flipper.id == 2 && ball.flipperShotCooldown > 0.0 && ball.lastFlipperId == flipper.id)
        return;

    const QPointF tip = flipper.tip();
    const double abx = tip.x() - flipper.pivot.x();
    const double aby = tip.y() - flipper.pivot.y();
    const double lenSq = abx * abx + aby * aby;
    const double t = qBound(0.0, ((ball.x - flipper.pivot.x()) * abx + (ball.y - flipper.pivot.y()) * aby) / lenSq, 1.0);

    const double cx = flipper.pivot.x() + abx * t;
    const double cy = flipper.pivot.y() + aby * t;
    const double flipperRadius = flipper.baseRadius + (flipper.tipRadius - flipper.baseRadius) * t;
    const double dx = ball.x - cx;
    const double dy = ball.y - cy;
    const double distSq = dx * dx + dy * dy;
    const double minDist = ball.radius + flipperRadius;

    if (distSq >= minDist * minDist || distSq < 1e-9)
        return;

    const double dist = std::sqrt(distSq);
    const double nx = dx / dist;
    const double ny = dy / dist;

    ball.x += nx * (minDist - dist);
    ball.y += ny * (minDist - dist);

    // Compute exact surface velocity of the rotating conic flipper blade.
    const double rx = cx - flipper.pivot.x();
    const double ry = cy - flipper.pivot.y();
    const double surfVx = -flipper.angularVelocity * ry;
    const double surfVy = flipper.angularVelocity * rx;

    const double relVx = ball.vx - surfVx;
    const double relVy = ball.vy - surfVy;
    const double relVn = relVx * nx + relVy * ny;

    if (relVn < 0.0) {
        const bool swingingUp = (flipper.id == 0 && flipper.angularVelocity < -1.5) ||
                                (flipper.id != 0 && flipper.angularVelocity > 1.5);

        if (swingingUp) {
            // Real pinball aiming: letting the ball roll out to the conic tip (t -> 1)
            // sharply angles the shot toward the opposite upper side / ramps, while
            // hitting near the base (t -> 0) fires tighter up the near side.
            double shotDeg = -90.0;
            if (flipper.id == 0)
                shotDeg = -90.0 + 30.0 * t; // base: center (-90), mid: Right Orbit (-79..-74), outer: WARP (-73..-68), tip: DOC LAB (-67..-60)
            else if (flipper.id == 1)
                shotDeg = -88.0 - 40.0 * t; // base: center (-88), mid: Clock Lock (-106), outer: Left Orbit (-118), tip: 1-9-5 (-128)
            else
                shotDeg = -137.5 - 39.0 * t; // upper-right 4-play fan: Early Spinner/Clock Lock, Early-Mid Cross-Loop, Mid Cyber Ramp, Late G-P-U & 1-9-5

            const double shotRad = degToRad(shotDeg);
            double powerScale = qBound(0.42, std::abs(flipper.angularVelocity) / FlipperUpSpeed, 1.25);
            if (flipper.id == 2) {
                // Full solenoid stroke power for the Upper-Right Flipper so balls rolling
                // smoothly on the rubber always receive crisp full-power aim (never a 42% lob!).
                const double eosRem = std::abs(flipper.activeAngle - flipper.angle);
                const double eosScale = (eosRem < 0.14) ? (0.48 + 0.52 * (eosRem / 0.14)) : 1.0;
                powerScale = qBound(0.45, m_rightPower * eosScale, 1.20);
            }
            const double leverage = 0.78 + 0.48 * t;
            const double speed = (900.0 + 470.0 * leverage) * powerScale;

            // Blend 80% precision conic-tip aim with 20% rubber-cushioned reflected physics
            // so clean shots climb all the way into the upper Time Sector & F-L-X lanes!
            const double rawImpulse = -1.42 * relVn;
            double physVx = ball.vx + rawImpulse * nx + surfVx * 0.24;
            const double physVy = ball.vy + rawImpulse * ny + surfVy * 0.24;
            // Prevent early flips right at the round bottom-flipper hub cheek from kicking
            // an inlane ball backwards into the channel!
            if (flipper.id == 0 && t < 0.08 && nx < -0.20)
                physVx = std::max(0.0, physVx);
            else if (flipper.id == 1 && t < 0.08 && nx > 0.20)
                physVx = std::min(0.0, physVx);

            ball.vx = std::cos(shotRad) * speed * 0.80 + physVx * 0.20;
            ball.vy = std::sin(shotRad) * speed * 0.80 + physVy * 0.20;

            // Impart natural rolling spin from the conic rubber bat sweep.
            const double tx = -ny;
            const double ty = nx;
            ball.omega = ((ball.vx - surfVx) * tx + (ball.vy - surfVy) * ty) / ball.radius;
            if (flipper.id == 2) {
                ball.lastFlipperId = flipper.id;
                ball.flipperShotCooldown = 0.055;
            }

            emitSparks(cx, cy, 8, 220.0, true);
            events.append({PhysicsEventType::FlipperHit, flipper.id, cx, cy, std::hypot(ball.vx, ball.vy)});
        } else {
            // Authentic heavy-steel pinball flipper rubber — crisp bounce (matches Upper Flipper
            // feel) + silky curved-hub flow onto lifted bottom flippers with ZERO fake acceleration:
            //
            // 1. Curved-hub channel transition onto a lifted bottom flipper: ONLY triggers on the
            //    single angled transition impact (impactSpeed > 45 px/s, NEVER repeatedly while
            //    rolling!) and aligns velocity tangentially along the exact conic top surface at
            //    90% of incoming speed (strictly decelerating!). Pure gravity then produces true
            //    pinball roll arcs:
            //      - Low speed  -> rolls to middle of lifted flipper and returns to rest
            //      - Mid speed  -> rolls to the tip and returns to rest
            //      - High speed -> rolls cleanly over the lifted flipper tip into play!
            // 2. Standard passive rubber bounce everywhere else (0.0 below 90 px/s, peak 0.46 at
            //    520 px/s) preserving the exact Upper Flipper & lower flipper rubber feel!
            const double preVx = ball.vx;
            const double preVy = ball.vy;
            const double preSpeed = std::hypot(preVx, preVy);
            const double impactSpeed = -relVn;
            const double upDirX = std::cos(flipper.angle);
            const bool liftedBottom = flipper.pressed &&
                                      std::abs(flipper.activeAngle - flipper.angle) < 0.22 &&
                                      (flipper.id == 0 || flipper.id == 1);
            const double taper = std::atan2(flipper.baseRadius - flipper.tipRadius, flipper.length);
            const double surfAngle = (flipper.id == 0) ? (flipper.angle + taper) : (flipper.angle - taper);
            const double surfX = std::cos(surfAngle);
            const double surfY = std::sin(surfAngle);
            const double preDotSurf = preSpeed > 1e-6 ? ((preVx * surfX + preVy * surfY) / preSpeed) : 1.0;
            // Inlane-to-hub collar guard: on a real table the steel inlane guide sits flush
            // over the back cheek of the round bottom-flipper hub, so a ball coming down the
            // channel NEVER bounces backwards off the round hub cheek!
            const bool backHubCheekHit = (flipper.id == 0 || flipper.id == 1) && t <= 0.08 &&
                                         impactSpeed > 30.0 && ny < 0.18 &&
                                         (flipper.id == 0 ? (nx < 0.08) : (nx > -0.08)) &&
                                         (preVx * upDirX >= -40.0);
            // Trigger ONCE on the angled channel-to-lifted-flipper hub turn (preDotSurf < 0.80),
            // NEVER repeatedly once the ball is already aligned and rolling along the blade!
            const bool channelFlowOntoLifted = liftedBottom && t < 0.42 &&
                                               impactSpeed > 45.0 && preDotSurf < 0.80 &&
                                               (preVx * upDirX > 30.0) && preSpeed > 120.0;

            if (channelFlowOntoLifted) {
                // Real ~59 deg curved-hub deflection preserves ~52% of incoming speed cleanly along
                // the raised conic top surface (strictly passive, never accelerates!):
                //   - Low speed  -> rolls to middle of lifted flipper & returns to rest
                //   - Mid speed  -> rolls to tip of lifted flipper & returns to rest
                //   - High speed -> runs cleanly over the lifted flipper tip into play!
                const double flowSpeed = preSpeed * 0.52;
                ball.vx = surfX * flowSpeed;
                ball.vy = surfY * flowSpeed;
                const double tx = -ny;
                const double ty = nx;
                ball.omega = (ball.vx * tx + ball.vy * ty) / ball.radius;
            } else if (backHubCheekHit) {
                // Smooth flush steel-collar deflection: glide forward onto the top of the flipper
                // blade instead of rebounding backwards up the inlane channel!
                const double glideSpeed = preSpeed * (liftedBottom ? 0.52 : 0.78);
                ball.vx = surfX * glideSpeed;
                ball.vy = surfY * glideSpeed;
                const double tx = -ny;
                const double ty = nx;
                ball.omega = (ball.vx * tx + ball.vy * ty) / ball.radius;
            } else {
                double restitution = 0.0;
                if (impactSpeed >= 520.0) {
                    restitution = 0.48;
                } else if (impactSpeed >= 220.0) {
                    const double u = (impactSpeed - 220.0) / 300.0;
                    restitution = 0.14 + 0.34 * u;
                } else if (impactSpeed >= 90.0) {
                    const double u = (impactSpeed - 90.0) / 130.0;
                    restitution = 0.14 * u * u;
                } else {
                    restitution = 0.0;
                }

                const double jn = -(1.0 + restitution) * relVn; // >= 0
                ball.vx += jn * nx;
                ball.vy += jn * ny;

                // Low-drag heavy-steel rolling inertia along vulcanized flipper rubber.
                const double tx = -ny;
                const double ty = nx;
                const double relVt = relVx * tx + relVy * ty;
                const double slip = relVt - ball.omega * ball.radius;
                const double mu = 0.18;
                const double maxJt = mu * jn;
                const double jt = qBound(-maxJt, -(2.0 / 7.0) * slip, maxJt);

                ball.vx += jt * tx;
                ball.vy += jt * ty;
                ball.omega -= (2.5 / ball.radius) * jt;

                const double rollDamp = std::min(0.008, (flipper.pressed ? 0.05 : 0.04) * dt);
                const double newVt = (ball.vx - surfVx) * tx + (ball.vy - surfVy) * ty;
                ball.vx -= newVt * rollDamp * tx;
                ball.vy -= newVt * rollDamp * ty;
                ball.omega *= (1.0 - rollDamp);

                if (impactSpeed > 280.0) {
                    emitSparks(cx, cy, 4, 150.0, false);
                    events.append({PhysicsEventType::WallHit, -1, cx, cy, impactSpeed});
                }
            }
        }
    }
}

void PinballPhysics::resolveBallCollisions() {
    for (int i = 0; i < m_balls.size(); ++i) {
        if (m_balls[i].onRamp || m_balls[i].lockedInSaucer || m_balls[i].lockedInScientistHole)
            continue;
        for (int j = i + 1; j < m_balls.size(); ++j) {
            if (m_balls[j].onRamp || m_balls[j].lockedInSaucer || m_balls[j].lockedInScientistHole)
                continue;
            const double dx = m_balls[j].x - m_balls[i].x;
            const double dy = m_balls[j].y - m_balls[i].y;
            const double minDist = m_balls[i].radius + m_balls[j].radius;
            const double distSq = dx * dx + dy * dy;
            if (distSq >= minDist * minDist || distSq < 1e-9)
                continue;

            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            const double overlap = 0.5 * (minDist - dist);
            m_balls[i].x -= nx * overlap;
            m_balls[i].y -= ny * overlap;
            m_balls[j].x += nx * overlap;
            m_balls[j].y += ny * overlap;

            const double rvx = m_balls[j].vx - m_balls[i].vx;
            const double rvy = m_balls[j].vy - m_balls[i].vy;
            const double vn = rvx * nx + rvy * ny;
            if (vn < 0.0) {
                const double jImpulse = -0.94 * vn;
                m_balls[i].vx -= jImpulse * nx;
                m_balls[i].vy -= jImpulse * ny;
                m_balls[j].vx += jImpulse * nx;
                m_balls[j].vy += jImpulse * ny;
                emitSparks(0.5 * (m_balls[i].x + m_balls[j].x), 0.5 * (m_balls[i].y + m_balls[j].y), 6, 180.0, false);
            }
        }
    }
}

void PinballPhysics::stepBallPhysics(PinballBall &ball, double dt, QVector<PhysicsEvent> &events) {
    if (ball.flipperShotCooldown > 0.0)
        ball.flipperShotCooldown = std::max(0.0, ball.flipperShotCooldown - dt);

    // 1. Elevated ramp animations:
    //    rampId 0 = Cybertruck Steel Ramp (left -> left inlane)
    //    rampId 1 = Time Portal Ramp (right -> Past/Future Era Warp Vortex -> upper-right flipper!)
    if (ball.onRamp) {
        const auto &path = (ball.rampId == 1) ? m_portalRampPath : m_rampPath;
        const double speed = (ball.rampId == 1) ? 0.92 : 1.15;
        ball.rampProgress += dt * speed;
        const QPointF p = samplePolyline(path, ball.rampProgress);
        ball.vx = (p.x() - ball.x) / std::max(dt, 1e-5);
        ball.vy = (p.y() - ball.y) / std::max(dt, 1e-5);
        ball.x = p.x();
        ball.y = p.y();

        if (ball.rampId == 0)
            m_rampGlow = 1.0;
        else
            m_portalRampGlow = 1.0;

        // Trigger 3 rapid Era Energy Nodes as the ball loops through the Time-Warp Vortex!
        if (ball.rampId == 1) {
            const int nodeStage = ball.rampProgress >= 0.68 ? 3 : (ball.rampProgress >= 0.48 ? 2 : (ball.rampProgress >= 0.28 ? 1 : 0));
            if (nodeStage > ball.rampNodesAwarded) {
                ball.rampNodesAwarded = nodeStage;
                m_portalRampGlow = 1.0;
                emitSparks(ball.x, ball.y, 12, 280.0, true);
                events.append({PhysicsEventType::TimeWarpNodeHit, nodeStage - 1, ball.x, ball.y, 700.0});
            }
        }

        if (ball.rampProgress >= 1.0) {
            const int finishedRamp = ball.rampId;
            ball.onRamp = false;
            ball.rampProgress = 0.0;
            ball.rampNodesAwarded = 0;
            if (finishedRamp == 1) {
                // Glide tangentially down the zero-bounce upper-right feed chute so the ball
                // rolls smoothly along the ENTIRE upper flipper blade (zero hop!) for true
                // 4-play timing, while carrying safely to the bottom-left flipper if unflipped!
                ball.x = 470.0;
                ball.y = 382.0;
                ball.vx = -12.0;
                ball.vy = 165.0;
                m_portalCooldown = 1.2;
            } else {
                ball.x = 72.0;
                ball.y = 716.0;
                ball.vx = 0.0;
                ball.vy = 340.0;
            }
            emitSparks(ball.x, ball.y, 12, 220.0, true);
        }
        return;
    }

    // 2. Clock Tower Saucer hold & kickout.
    if (ball.lockedInSaucer) {
        ball.x += (m_saucerCenter.x() - ball.x) * std::min(1.0, dt * 18.0);
        ball.y += (m_saucerCenter.y() - ball.y) * std::min(1.0, dt * 18.0);
        ball.vx = 0.0;
        ball.vy = 0.0;
        ball.saucerTimer -= dt;
        if (ball.saucerTimer <= 0.0) {
            ball.lockedInSaucer = false;
            ball.vx = 255.0 + (randUnit() - 0.5) * 70.0;
            ball.vy = 415.0 + randUnit() * 65.0;
            m_saucerCooldown = 1.1;
            emitSparks(m_saucerCenter.x(), m_saucerCenter.y(), 16, 300.0, true);
        }
        return;
    }

    // 2b. Scientist Meeting Hole hold — in single-ball play, pauses until the player
    //     chooses a Left/Right Lab perk; during multiball, holds briefly (0.75s) and
    //     auto-releases onto the left flipper without EVER freezing other balls!
    if (ball.lockedInScientistHole) {
        ball.x += (m_scientistHoleCenter.x() - ball.x) * std::min(1.0, dt * 18.0);
        ball.y += (m_scientistHoleCenter.y() - ball.y) * std::min(1.0, dt * 18.0);
        ball.vx = 0.0;
        ball.vy = 0.0;
        if (m_balls.size() > 1) {
            if (ball.scientistAutoReleaseTimer <= 0.0)
                ball.scientistAutoReleaseTimer = 0.75;
            ball.scientistAutoReleaseTimer -= dt;
            if (ball.scientistAutoReleaseTimer <= 0.0) {
                ball.lockedInScientistHole = false;
                ball.scientistAutoReleaseTimer = 0.0;
                ball.x = m_scientistHoleCenter.x() - 12.0;
                ball.y = m_scientistHoleCenter.y() + 8.0;
                ball.vx = -345.0 + (randUnit() - 0.5) * 20.0;
                ball.vy = 135.0 + (randUnit() - 0.5) * 16.0;
                m_scientistCooldown = 2.0;
                m_scientistGlow = 0.0;
                emitSparks(m_scientistHoleCenter.x(), m_scientistHoleCenter.y(), 16, 260.0, true);
                events.append({PhysicsEventType::ScientistRelease, 0,
                               m_scientistHoleCenter.x(), m_scientistHoleCenter.y(), 370.0});
            }
        }
        return;
    }

    // 3. Standard gravity + heavy waxed-playfield steel-ball rolling inertia.
    ball.vy += Gravity * dt;
    const double drag = std::pow(0.9996, dt * 60.0);
    ball.vx *= drag;
    ball.vy *= drag;
    ball.omega *= std::pow(0.992, dt * 60.0);

    // Clamp max velocity so the simulation stays realistic and stable.
    const double speed = std::hypot(ball.vx, ball.vy);
    if (speed > MaxBallSpeed) {
        const double scale = MaxBallSpeed / speed;
        ball.vx *= scale;
        ball.vy *= scale;
    }

    ball.x += ball.vx * dt;
    ball.y += ball.vy * dt;

    // 4. Physical plunger striker contact & launch state tracking.
    // Balls in the shooter lane ONLY get launched when physically contacting the
    // rising striker head — falling balls higher up in the lane are unaffected.
    if (ball.x > TableMetrics::PlungerDividerX) {
        const double contactY = m_plungerHeadY;
        if (ball.y + ball.radius >= contactY) {
            ball.y = contactY - ball.radius;
            if (m_plungerSnapping && m_plungerVel < -120.0) {
                // Realistic mechanical spring-release speed & power-scaled variance:
                // weak & short pulls stay accurate, while strong/full plunges keep
                // lively mechanical scatter across F, L, and X skill-shot lanes.
                const double jitterSpan = (m_plungerLaunchPower < 0.58)
                                              ? 28.0
                                              : (60.0 + (m_plungerLaunchPower - 0.58) * 440.0);
                ball.vy = m_plungerVel + (randUnit() - 0.5) * jitterSpan;
                ball.vx = (randUnit() - 0.5) * (14.0 + m_plungerLaunchPower * 36.0);
                emitSparks(ball.x, contactY, 10, 220.0, true);
                events.append({PhysicsEventType::PlungerStrike, ball.id, ball.x, contactY, m_plungerLaunchPower});
                // Striker transfers its momentum into the ball and recoils slightly.
                m_plungerHeadY = TableMetrics::PlungerRestY + 4.0;
                m_plungerVel = 180.0;
                m_plungerSnapping = false;
            } else if (ball.vy > 0.0) {
                // Smoothly settle ball onto the rubber striker tip with zero bottom jitter.
                ball.vy = (ball.vy < 55.0) ? 0.0 : -ball.vy * 0.14;
                ball.vx *= 0.85;
            }
        }
    } else if (ball.inPlungerLane) {
        ball.inPlungerLane = false;
        m_launchOrbitGrace = 1.15;
        events.append({PhysicsEventType::BallLaunched, ball.id, ball.x, ball.y, std::hypot(ball.vx, ball.vy)});
    }

    // 5. Static walls & slingshots.
    for (const auto &wall : m_walls)
        resolveWallCollision(ball, wall, dt, events);

    // 6. Flippers (bottom-left, bottom-right, extra upper-right).
    for (const auto &flipper : m_flippers)
        resolveFlipperCollision(ball, flipper, dt, events);

    // 7. Tesla Coil Pop Bumpers — high-voltage arcade mayhem in the upper nest!
    for (int bi = 0; bi < m_bumpers.size(); ++bi) {
        auto &bumper = m_bumpers[bi];
        const double dx = ball.x - bumper.center.x();
        const double dy = ball.y - bumper.center.y();
        const double minDist = ball.radius + bumper.radius;
        const double distSq = dx * dx + dy * dy;
        if (distSq < minDist * minDist && distSq > 1e-9) {
            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            ball.x = bumper.center.x() + nx * minDist;
            ball.y = bumper.center.y() + ny * minDist;
            const double outSpeed = std::max(bumper.kickSpeed, std::hypot(ball.vx, ball.vy) * 0.96);

            // In the upper nest (side/top hits), steer part of the solenoid impulse
            // toward a neighboring Tesla bumper or upward into F-L-X so the ball
            // pinballs wildly across the upper dome for genuine arcade mayhem!
            double dirX = nx;
            double dirY = ny;
            if (ny < 0.72 && m_bumpers.size() >= 3) {
                const int otherA = (bi == 0) ? 1 : 0;
                const int otherB = (bi == 2) ? 1 : 2;
                const QPointF candA = m_bumpers[otherA].center;
                const QPointF candB = m_bumpers[otherB].center;
                auto unitTo = [&](QPointF tgt) -> QPointF {
                    const double tx = tgt.x() - ball.x;
                    const double ty = tgt.y() - ball.y;
                    const double l = std::hypot(tx, ty);
                    return l > 1e-5 ? QPointF(tx / l, ty / l) : QPointF(nx, ny);
                };
                const QPointF uA = unitTo(candA);
                const QPointF uB = unitTo(candB);
                const double dotA = uA.x() * nx + uA.y() * ny;
                const double dotB = uB.x() * nx + uB.y() * ny;
                QPointF chosen(0.0, 0.0);
                if (dotA > -0.10 && dotB > -0.10)
                    chosen = (randUnit() < 0.5) ? uA : uB;
                else if (dotA > -0.10)
                    chosen = uA;
                else if (dotB > -0.10)
                    chosen = uB;
                if (chosen.x() != 0.0 || chosen.y() != 0.0) {
                    dirX = nx * 0.25 + chosen.x() * 0.75;
                    dirY = ny * 0.25 + chosen.y() * 0.75;
                }
            }
            const double dLen = std::hypot(dirX, dirY);
            if (dLen > 1e-5) {
                dirX /= dLen;
                dirY /= dLen;
            }
            // Gently steer dead-center straight-down bumper kicks slightly toward the
            // left or right flipper rather than firing lasers straight down the middle gap!
            if (dirY > 0.88 && std::abs(dirX) < 0.28) {
                const double deflect = (dirX >= 0.0 ? 0.30 : -0.30);
                const double dc = std::cos(deflect);
                const double ds = std::sin(deflect);
                const double rx = dirX * dc - dirY * ds;
                const double ry = dirX * ds + dirY * dc;
                dirX = rx;
                dirY = ry;
            }
            const double jitter = (randUnit() - 0.5) * 0.36;
            const double c = std::cos(jitter);
            const double s = std::sin(jitter);
            ball.vx = (dirX * c - dirY * s) * outSpeed;
            ball.vy = (dirX * s + dirY * c) * outSpeed;
            bumper.flash = 1.0;
            emitSparks(bumper.center.x() + nx * bumper.radius, bumper.center.y() + ny * bumper.radius, 15, 340.0, true);
            events.append({PhysicsEventType::BumperHit, bumper.id, bumper.center.x(), bumper.center.y(), outSpeed});
        }
    }

    // 7a2. Flanking upper bumper-nest rubber reflector posts — ricochet balls back into
    //      the Tesla Coil bumpers & up into F-L-X for exhilarating upper-table mayhem!
    for (const QPointF &post : m_nestPosts) {
        const double dx = ball.x - post.x();
        const double dy = ball.y - post.y();
        const double minDist = ball.radius + m_nestPostRadius;
        const double distSq = dx * dx + dy * dy;
        if (distSq < minDist * minDist && distSq > 1e-9) {
            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            ball.x = post.x() + nx * minDist;
            ball.y = post.y() + ny * minDist;
            const double vn = ball.vx * nx + ball.vy * ny;
            if (vn < 0.0) {
                const double impact = -vn;
                const double kick = std::max(460.0, impact * 1.15);
                ball.vx = ball.vx - 1.85 * vn * nx + nx * (kick * 0.28);
                ball.vy = ball.vy - 1.85 * vn * ny + ny * (kick * 0.28) - 90.0;
                if (std::abs(nx) < 0.08 && ny < -0.92 && std::abs(ball.vx) < 40.0)
                    ball.vx += (ball.x >= post.x() ? 75.0 : -75.0);
                emitSparks(post.x() + nx * m_nestPostRadius, post.y() + ny * m_nestPostRadius, 8, 220.0, true);
                events.append({PhysicsEventType::WallHit, -1, post.x(), post.y(), impact});
            }
        }
    }

    // 7a. Upper-arch rubber skill-shot deflector pins (scatter launches & top shots
    // organically across F, L, and X with lively rubber rebound and slight spin jitter).
    for (const QPointF &pin : m_topPins) {
        const double dx = ball.x - pin.x();
        const double dy = ball.y - pin.y();
        const double minDist = ball.radius + m_topPinRadius;
        const double distSq = dx * dx + dy * dy;
        if (distSq < minDist * minDist && distSq > 1e-9) {
            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            ball.x = pin.x() + nx * minDist;
            ball.y = pin.y() + ny * minDist;
            const double vn = ball.vx * nx + ball.vy * ny;
            if (vn < 0.0) {
                const double impact = -vn;
                ball.vx -= 1.68 * vn * nx;
                ball.vy -= 1.68 * vn * ny;
                // Slight spin scatter off the rounded rubber sleeve so identical launches diverge naturally.
                const double jitter = (randUnit() - 0.5) * 0.32;
                const double c = std::cos(jitter);
                const double s = std::sin(jitter);
                const double nvx = ball.vx * c - ball.vy * s;
                const double nvy = ball.vx * s + ball.vy * c;
                ball.vx = nvx;
                ball.vy = nvy;
                if (std::abs(nx) < 0.08 && ny < -0.92 && std::abs(ball.vx) < 35.0)
                    ball.vx += (ball.x >= pin.x() ? 65.0 : -65.0);
                if (impact > 110.0) {
                    emitSparks(pin.x() + nx * m_topPinRadius, pin.y() + ny * m_topPinRadius, 5, 160.0, false);
                    events.append({PhysicsEventType::WallHit, -1, pin.x(), pin.y(), impact});
                }
            }
        }
    }

    // 7b. Center Rubber Drain Post between the bottom flippers — saves dead-center
    // drains with an authentic lively rubber bounce back toward the flippers!
    {
        const double dx = ball.x - m_centerPostPos.x();
        const double dy = ball.y - m_centerPostPos.y();
        const double minDist = ball.radius + m_centerPostRadius;
        const double distSq = dx * dx + dy * dy;
        if (distSq < minDist * minDist && distSq > 1e-9) {
            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            ball.x = m_centerPostPos.x() + nx * minDist;
            ball.y = m_centerPostPos.y() + ny * minDist;
            const double vn = ball.vx * nx + ball.vy * ny;
            if (vn < 0.0) {
                const double impact = -vn;
                ball.vx -= 1.52 * vn * nx;
                ball.vy -= 1.52 * vn * ny;
                // Slight horizontal nudge if hitting dead-top so a slow ball never balances on the post.
                if (std::abs(nx) < 0.08 && ny < -0.92 && std::abs(ball.vx) < 35.0)
                    ball.vx += (ball.x >= m_centerPostPos.x() ? 55.0 : -55.0);
                m_centerPostFlash = 1.0;
                if (impact > 90.0) {
                    emitSparks(m_centerPostPos.x() + nx * m_centerPostRadius,
                               m_centerPostPos.y() + ny * m_centerPostRadius, 8, 200.0, true);
                    events.append({PhysicsEventType::CenterPostHit, 0, m_centerPostPos.x(), m_centerPostPos.y(), impact});
                }
            }
        }
    }

    // 7c. Left & Right Inlane lens illumination as ball rolls cleanly down to flippers.
    if (ball.x > 55.0 && ball.x < 92.0 && ball.y > 740.0 && ball.y < 800.0)
        m_inlaneFlash[0] = 1.0;
    if (ball.x > 412.0 && ball.x < 449.0 && ball.y > 740.0 && ball.y < 800.0)
        m_inlaneFlash[1] = 1.0;

    // 8. Flux Drop Targets ("1", "9", "5").
    for (auto &target : m_dropTargets) {
        if (target.dropped)
            continue;
        const double abx = target.b.x() - target.a.x();
        const double aby = target.b.y() - target.a.y();
        const double lenSq = abx * abx + aby * aby;
        const double t = qBound(0.0, ((ball.x - target.a.x()) * abx + (ball.y - target.a.y()) * aby) / lenSq, 1.0);
        const double cx = target.a.x() + abx * t;
        const double cy = target.a.y() + aby * t;
        const double dx = ball.x - cx;
        const double dy = ball.y - cy;
        const double minDist = ball.radius + 5.0;
        const double distSq = dx * dx + dy * dy;
        if (distSq < minDist * minDist && distSq > 1e-9) {
            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            ball.x += nx * (minDist - dist);
            ball.y += ny * (minDist - dist);
            const double vn = ball.vx * nx + ball.vy * ny;
            if (vn < 0.0) {
                ball.vx -= 1.35 * vn * nx;
                ball.vy -= 1.35 * vn * ny;
            }
            target.dropped = true;
            target.flash = 1.0;
            emitSparks(cx, cy, 10, 260.0, true);
            events.append({PhysicsEventType::DropTargetHit, target.id, cx, cy, std::hypot(ball.vx, ball.vy)});

            const bool allDropped = std::all_of(m_dropTargets.begin(), m_dropTargets.end(),
                                                [](const DropTarget &d) { return d.dropped; });
            if (allDropped) {
                m_dropBankResetTimer = 1.6;
                m_kickbackLit = true;
                events.append({PhysicsEventType::DropBankCleared, -1, cx, cy, 0.0});
            }
        }
    }

    // 9. Right Standup Targets (Bully targets).
    for (auto &target : m_standupTargets) {
        const double abx = target.b.x() - target.a.x();
        const double aby = target.b.y() - target.a.y();
        const double lenSq = abx * abx + aby * aby;
        const double t = qBound(0.0, ((ball.x - target.a.x()) * abx + (ball.y - target.a.y()) * aby) / lenSq, 1.0);
        const double cx = target.a.x() + abx * t;
        const double cy = target.a.y() + aby * t;
        const double dx = ball.x - cx;
        const double dy = ball.y - cy;
        const double minDist = ball.radius + 5.0;
        const double distSq = dx * dx + dy * dy;
        if (distSq < minDist * minDist && distSq > 1e-9) {
            const double dist = std::sqrt(distSq);
            const double nx = dx / dist;
            const double ny = dy / dist;
            ball.x += nx * (minDist - dist);
            ball.y += ny * (minDist - dist);
            const double vn = ball.vx * nx + ball.vy * ny;
            if (vn < 0.0) {
                ball.vx -= 1.40 * vn * nx;
                ball.vy -= 1.40 * vn * ny;
            }
            if (target.cooldown <= 0.0) {
                target.cooldown = 0.22;
                target.flash = 1.0;
                emitSparks(cx, cy, 8, 230.0, true);
                if (target.isUpperSector) {
                    target.lit = true;
                    events.append({PhysicsEventType::UpperSectorTargetHit, target.id, cx, cy,
                                   std::hypot(ball.vx, ball.vy)});
                    bool allUpperLit = true;
                    for (const auto &u : m_standupTargets)
                        if (u.isUpperSector && !u.lit)
                            allUpperLit = false;
                    if (allUpperLit) {
                        for (auto &u : m_standupTargets)
                            if (u.isUpperSector) {
                                u.lit = false;
                                u.flash = 1.0;
                            }
                        emitSparks(146.0, 434.0, 18, 320.0, false);
                        events.append({PhysicsEventType::UpperSectorCleared, -1, 146.0, 434.0, 0.0});
                    }
                } else {
                    events.append({PhysicsEventType::StandupTargetHit, target.id, cx, cy, std::hypot(ball.vx, ball.vy)});
                }
            }
        }
    }

    // 9b. Kinetic 1.21 GW Flux Spinner pass-through sensor (never blocks balls).
    if (m_spinner.cooldown <= 0.0) {
        const QPointF mid = (m_spinner.a + m_spinner.b) * 0.5;
        const double dist = std::hypot(ball.x - mid.x(), ball.y - mid.y());
        const double spd = std::hypot(ball.vx, ball.vy);
        if (dist < 22.0 && spd > 120.0) {
            m_spinner.angularVel = std::min(75.0, m_spinner.angularVel + spd * 0.065);
            m_spinner.flash = 1.0;
            m_spinner.cooldown = 0.18;
            emitSparks(mid.x(), mid.y(), 6, 200.0, false);
        }
    }

    // 10. Top F-L-X Rollover sensors.
    for (auto &lane : m_rollovers) {
        if (lane.cooldown > 0.0)
            continue;
        const double dist = std::hypot(ball.x - lane.center.x(), ball.y - lane.center.y());
        if (dist < lane.radius) {
            lane.lit = true;
            lane.flash = 1.0;
            lane.cooldown = 0.45;
            events.append({PhysicsEventType::RolloverHit, lane.id, lane.center.x(), lane.center.y(),
                           std::hypot(ball.vx, ball.vy)});
        }
    }

    // 11. Left Orbit 88 MPH Speed Trap sensor (also arms Clockwise Top-Arch Full Loop!).
    {
        const double spd = std::hypot(ball.vx, ball.vy);
        if (m_orbitCooldown <= 0.0 && ball.x < 72.0 && ball.y > 168.0 && ball.y < 238.0 && spd > 220.0) {
            m_orbitCooldown = 0.85;
            emitSparks(ball.x, ball.y, 10, 240.0, true);
            events.append({PhysicsEventType::LeftOrbitPass, 0, ball.x, ball.y, spd});
            if (ball.vy < -80.0) {
                m_lastOrbitSide = -1;
                m_orbitLoopWindow = 2.0;
                m_topArchChaseDir = 1;
                m_topArchChaseTimer = 1.5;
            } else if (m_lastOrbitSide == 1 && m_orbitLoopWindow > 0.0) {
                m_lastOrbitSide = 0;
                m_orbitLoopWindow = 0.0;
                m_topArchChaseDir = -1;
                m_topArchChaseTimer = 1.65;
                emitSparks(ball.x, ball.y, 14, 280.0, false);
                events.append({PhysicsEventType::FullOrbitLoop, -1, ball.x, ball.y, spd});
            }
        }

        // 11b. Right Orbit & Bidirectional Top-Arch Full Loop sensors!
        //      Rewards balls whipping around the upper arch in BOTH directions:
        //      - Clockwise (Left -> Top -> Right): completes Full Loop + feeds Upper-Right Flipper!
        //      - Counter-Clockwise (Right -> Top -> F-L-X): scores Right Orbit + Full Loop into Bumper Mayhem!
        if (m_launchOrbitGrace <= 0.0 && spd > 185.0 &&
            ball.x > 362.0 && ball.x < 486.0 && ball.y > 115.0 && ball.y < 265.0) {
            if (m_lastOrbitSide == -1 && m_orbitLoopWindow > 0.0) {
                // Completed a full Clockwise (Left -> Right) Top-Arch Loop!
                m_lastOrbitSide = 0;
                m_orbitLoopWindow = 0.0;
                m_rightOrbitCooldown = 0.85;
                m_topArchChaseDir = 1;
                m_topArchChaseTimer = 1.65;
                emitSparks(ball.x, ball.y, 14, 280.0, true);
                events.append({PhysicsEventType::FullOrbitLoop, 1, ball.x, ball.y, spd});
            } else if (m_rightOrbitCooldown <= 0.0 && (ball.vy < -105.0 || ball.vx < -140.0)) {
                // Entered upper arch Counter-Clockwise (Right -> Left)!
                m_rightOrbitCooldown = 0.85;
                m_lastOrbitSide = 1;
                m_orbitLoopWindow = 2.0;
                m_topArchChaseDir = -1;
                m_topArchChaseTimer = 1.5;
                emitSparks(ball.x, ball.y, 12, 260.0, false);
                events.append({PhysicsEventType::RightOrbitPass, 1, ball.x, ball.y, spd});
            }
        } else if (m_lastOrbitSide == 1 && m_orbitLoopWindow > 0.0 &&
                   ball.x < 235.0 && ball.y < 155.0) {
            // Counter-Clockwise (Right -> Top-Left) loop swept past the top arch apex into F-L-X!
            m_lastOrbitSide = 0;
            m_orbitLoopWindow = 0.0;
            m_topArchChaseDir = -1;
            m_topArchChaseTimer = 1.65;
            emitSparks(ball.x, ball.y, 14, 280.0, false);
            events.append({PhysicsEventType::FullOrbitLoop, -1, ball.x, ball.y, spd});
        }
    }

    // 12. Cybertruck Steel Ramp entrance: crisp steel flap requiring committed left-ward
    //     shot momentum (no vacuum-sucking of slow or stray balls!).
    if (ball.x > 68.0 && ball.x < 108.0 && ball.y > 362.0 && ball.y < 396.0 &&
        ball.vx < -280.0 && std::abs(ball.vy) < std::abs(ball.vx) * 0.85) {
        ball.onRamp = true;
        ball.rampId = 0;
        ball.rampProgress = 0.0;
        ball.rampNodesAwarded = 0;
        m_rampGlow = 1.0;
        emitSparks(ball.x, ball.y, 18, 340.0, true);
        events.append({PhysicsEventType::CybertruckRampShot, 0, ball.x, ball.y, std::hypot(ball.vx, ball.vy)});
        return;
    }

    // 12b. Time Portal ("WARP") Ramp entrance: tight realistic mouth requiring genuine upward
    //      climbing speed & alignment into the steel flap (no vacuum-sucking of glances!).
    if (m_portalCooldown <= 0.0 && ball.x > 400.0 && ball.x < 436.0 && ball.y > 334.0 && ball.y < 372.0 &&
        ball.vy < -340.0 && std::abs(ball.vx) < std::abs(ball.vy) * 0.95) {
        ball.onRamp = true;
        ball.rampId = 1;
        ball.rampProgress = 0.0;
        ball.rampNodesAwarded = 0;
        m_portalRampGlow = 1.0;
        emitSparks(ball.x, ball.y, 20, 360.0, false);
        events.append({PhysicsEventType::TimePortalRampShot, 1, ball.x, ball.y, std::hypot(ball.vx, ball.vy)});
        return;
    }

    // 13. Clock Tower Saucer / Lock Hole (recessed steel hood catches crisp upper-flipper snipes!).
    if (m_saucerCooldown <= 0.0) {
        const double dist = std::hypot(ball.x - m_saucerCenter.x(), ball.y - m_saucerCenter.y());
        if (dist < m_saucerRadius && std::hypot(ball.vx, ball.vy) < 1450.0) {
            ball.lockedInSaucer = true;
            ball.saucerTimer = 0.65;
            m_saucerGlow = 1.0;
            emitSparks(m_saucerCenter.x(), m_saucerCenter.y(), 16, 280.0, true);
            events.append({PhysicsEventType::ClockTowerSaucer, 0, m_saucerCenter.x(), m_saucerCenter.y(),
                           std::hypot(ball.vx, ball.vy)});
            return;
        }
    }

    // 13b. Scientist Meeting Hole below the upper-right flipper ("DOC LAB") —
    //      generous magnetic scoop bevel makes visiting Doc easy & inviting, pausing the ball
    //      so the player can read Doc's story briefing on the upper DMD until moving a flipper!
    if (m_scientistCooldown <= 0.0) {
        const double dx = m_scientistHoleCenter.x() - ball.x;
        const double dy = m_scientistHoleCenter.y() - ball.y;
        const double dist = std::hypot(dx, dy);
        const double spd = std::hypot(ball.vx, ball.vy);
        if (dist < m_scientistHoleRadius && spd < 1550.0) {
            ball.lockedInScientistHole = true;
            ball.scientistAutoReleaseTimer = (m_balls.size() > 1) ? 0.75 : 0.0;
            ball.vx = 0.0;
            ball.vy = 0.0;
            m_scientistGlow = 1.0;
            m_scientistGraceTimer = 0.22;
            emitSparks(m_scientistHoleCenter.x(), m_scientistHoleCenter.y(), 16, 240.0, false);
            events.append({PhysicsEventType::ScientistMeeting, 0, m_scientistHoleCenter.x(), m_scientistHoleCenter.y(), 0.0});
            return;
        }
        // Subtle recessed scoop lip gently funnels nearby shots cleanly into Doc's Lab!
        if (dist > 1e-4 && dist < m_scientistHoleRadius + 20.0 && spd < 1050.0) {
            const double pull = 880.0 * (1.0 - (dist - m_scientistHoleRadius) / 20.0);
            ball.vx += (dx / dist) * pull * dt;
            ball.vy += (dy / dist) * pull * dt;
        }
    }

    // 14. Left Outlane Flux Kickback — fires cleanly diagonally up-right past the
    // outlane divider and RIGHT THROUGH the open center Flux Gate (x=194..354) into
    // the Tesla Coil Bumpers so it NEVER rebounds off the left bulkhead back into
    // the same left outlane!
    if (m_kickbackLit && ball.x < 52.0 && ball.y > 746.0 && ball.y < 818.0 && ball.vy > 0.0) {
        ball.x = 36.0;
        ball.y = 730.0;
        ball.vy = -885.0 + (randUnit() - 0.5) * 45.0;
        ball.vx = 475.0 + (randUnit() - 0.5) * 40.0;
        m_kickbackLit = false;
        m_kickbackFlash = 1.0;
        emitSparks(36.0, 756.0, 18, 320.0, true);
        events.append({PhysicsEventType::KickbackSaved, 0, 36.0, 756.0, 1005.0});
    }
}

QVector<PhysicsEvent> PinballPhysics::step(double dt) {
    QVector<PhysicsEvent> events;
    const double clampedDt = qBound(0.0, dt, 0.033);
    if (clampedDt <= 0.0)
        return events;

    // Spring plunger compression while Space is held, or damped spring recoil settle
    // ONLY when neither Spacebar nor analog stick is actively pulling the plunger!
    if (m_plungerHeld) {
        m_plungerPull = std::min(1.0, m_plungerPull + clampedDt * 0.95);
        m_plungerHeadY = TableMetrics::PlungerRestY + m_plungerPull * TableMetrics::PlungerMaxPull;
        m_plungerVel = 0.0;
    } else if (!m_plungerSnapping && m_plungerPull <= 0.001 &&
               (std::abs(m_plungerHeadY - TableMetrics::PlungerRestY) > 0.1 || std::abs(m_plungerVel) > 1.0)) {
        const double disp = m_plungerHeadY - TableMetrics::PlungerRestY;
        m_plungerVel += (-320.0 * disp - 20.0 * m_plungerVel) * clampedDt;
        m_plungerHeadY = qBound(TableMetrics::PlungerRestY - 5.0, m_plungerHeadY + m_plungerVel * clampedDt,
                                TableMetrics::PlungerRestY + TableMetrics::PlungerMaxPull);
        if (std::abs(m_plungerHeadY - TableMetrics::PlungerRestY) < 0.15 && std::abs(m_plungerVel) < 4.0) {
            m_plungerHeadY = TableMetrics::PlungerRestY;
            m_plungerVel = 0.0;
        }
    }

    // Decay visual flashes, cooldowns, and cabinet nudge shake.
    const double flashDecay = clampedDt * 3.8;
    for (auto &b : m_bumpers)
        b.flash = std::max(0.0, b.flash - flashDecay);
    for (auto &d : m_dropTargets)
        d.flash = std::max(0.0, d.flash - flashDecay);
    for (auto &s : m_standupTargets) {
        s.flash = std::max(0.0, s.flash - flashDecay);
        s.cooldown = std::max(0.0, s.cooldown - clampedDt);
    }
    for (auto &r : m_rollovers) {
        r.flash = std::max(0.0, r.flash - flashDecay);
        r.cooldown = std::max(0.0, r.cooldown - clampedDt);
    }
    m_saucerCooldown = std::max(0.0, m_saucerCooldown - clampedDt);
    m_saucerGlow = std::max(0.0, m_saucerGlow - clampedDt * 1.6);
    m_scientistCooldown = std::max(0.0, m_scientistCooldown - clampedDt);
    m_scientistGraceTimer = std::max(0.0, m_scientistGraceTimer - clampedDt);
    m_scientistGlow = isScientistMeetingActive() ? 1.0 : std::max(0.0, m_scientistGlow - clampedDt * 1.4);
    m_centerPostFlash = std::max(0.0, m_centerPostFlash - flashDecay);
    m_inlaneFlash[0] = std::max(0.0, m_inlaneFlash[0] - clampedDt * 2.4);
    m_inlaneFlash[1] = std::max(0.0, m_inlaneFlash[1] - clampedDt * 2.4);
    m_rampGlow = std::max(0.0, m_rampGlow - clampedDt * 0.85);
    m_portalRampGlow = std::max(0.0, m_portalRampGlow - clampedDt * 0.85);
    m_portalCooldown = std::max(0.0, m_portalCooldown - clampedDt);
    m_orbitCooldown = std::max(0.0, m_orbitCooldown - clampedDt);
    m_rightOrbitCooldown = std::max(0.0, m_rightOrbitCooldown - clampedDt);
    m_launchOrbitGrace = std::max(0.0, m_launchOrbitGrace - clampedDt);
    if (m_orbitLoopWindow > 0.0) {
        m_orbitLoopWindow = std::max(0.0, m_orbitLoopWindow - clampedDt);
        if (m_orbitLoopWindow == 0.0)
            m_lastOrbitSide = 0;
    }
    m_topArchChaseTimer = std::max(0.0, m_topArchChaseTimer - clampedDt);
    m_spinner.cooldown = std::max(0.0, m_spinner.cooldown - clampedDt);
    m_spinner.flash = std::max(0.0, m_spinner.flash - flashDecay);
    if (m_spinner.angularVel > 0.2) {
        const double deltaAngle = m_spinner.angularVel * clampedDt;
        m_spinner.angle = std::fmod(m_spinner.angle + deltaAngle, 2.0 * Pi);
        m_spinner.accumAngle += deltaAngle;
        m_spinner.angularVel *= std::pow(0.32, clampedDt); // realistic low-friction bearing spin-down
        while (m_spinner.accumAngle >= Pi) {
            m_spinner.accumAngle -= Pi;
            m_spinner.flash = std::max(m_spinner.flash, 0.75);
            const QPointF mid = (m_spinner.a + m_spinner.b) * 0.5;
            events.append({PhysicsEventType::SpinnerTick, 0, mid.x(), mid.y(), m_spinner.angularVel});
        }
    } else {
        m_spinner.angularVel = 0.0;
    }
    m_kickbackFlash = std::max(0.0, m_kickbackFlash - clampedDt * 2.2);
    m_slingFlash[0] = std::max(0.0, m_slingFlash[0] - flashDecay);
    m_slingFlash[1] = std::max(0.0, m_slingFlash[1] - flashDecay);

    const double shakeDecay = std::pow(0.002, clampedDt);
    m_shakeX *= shakeDecay;
    m_shakeY *= shakeDecay;

    if (m_dropBankResetTimer > 0.0) {
        m_dropBankResetTimer -= clampedDt;
        if (m_dropBankResetTimer <= 0.0) {
            for (auto &d : m_dropTargets) {
                d.dropped = false;
                d.flash = 0.7;
            }
        }
    }

    // Sub-stepped physics loop prevents ball tunneling at high speeds.
    const double subDt = clampedDt / SubSteps;
    for (int stepIdx = 0; stepIdx < SubSteps; ++stepIdx) {
        // Advance snapping plunger striker head physically upward toward rest position.
        if (m_plungerSnapping) {
            m_plungerHeadY += m_plungerVel * subDt;
            if (m_plungerHeadY <= TableMetrics::PlungerRestY) {
                m_plungerHeadY = TableMetrics::PlungerRestY;
                // Keep one final sub-step of contact impulse at restY if ball rests right on it,
                // then finish the snap on the next sub-step after balls resolve.
            }
        }
        stepFlippers(subDt);
        // Always step every ball — Doc's Lab holds only the captured ball and must
        // NEVER freeze other active balls during multiball!
        for (auto &ball : m_balls)
            stepBallPhysics(ball, subDt, events);
        if (m_plungerSnapping && m_plungerHeadY <= TableMetrics::PlungerRestY) {
            m_plungerSnapping = false;
            m_plungerVel = 0.0;
        }
        resolveBallCollisions();
    }

    // Update trails, anti-stuck ball search, and drain detection.
    for (int i = m_balls.size() - 1; i >= 0; --i) {
        auto &ball = m_balls[i];
        ball.trail.prepend({ball.x, ball.y});
        if (ball.trail.size() > 14)
            ball.trail.removeLast();

        // Anti-stuck ball search (never triggers in plunger lane, scientist meeting, or cradling on a raised flipper).
        const bool heldOnFlipper = (m_leftPressed || m_rightPressed) && ball.y > 820.0;
        if (!ball.inPlungerLane && !ball.onRamp && !ball.lockedInSaucer && !ball.lockedInScientistHole && !heldOnFlipper &&
            std::hypot(ball.vx, ball.vy) < 18.0) {
            ball.stuckTimer += clampedDt;
            if (ball.stuckTimer > 3.2) {
                ball.vx += (ball.x < 252.0 ? 180.0 : -180.0);
                ball.vy -= 260.0;
                ball.stuckTimer = 0.0;
            }
        } else {
            ball.stuckTimer = 0.0;
        }

        if (!ball.inPlungerLane && !ball.onRamp && ball.y > TableMetrics::DrainY) {
            events.append({PhysicsEventType::BallDrained, ball.id, ball.x, ball.y, 0.0});
            m_balls.removeAt(i);
        }
    }

    // Advance spark particles.
    for (int i = m_sparks.size() - 1; i >= 0; --i) {
        auto &p = m_sparks[i];
        p.x += p.vx * clampedDt;
        p.y += p.vy * clampedDt;
        p.vy += 280.0 * clampedDt;
        p.life -= clampedDt;
        if (p.life <= 0.0)
            m_sparks.removeAt(i);
    }

    return events;
}
