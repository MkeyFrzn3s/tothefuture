#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <cstdint>

#include "audio.h"
#include "backend.h"
#include "highscores.h"
#include "physics.h"
#include "theme.h"
#include "translator.h"

class ToTheFutureTests : public QObject {
    Q_OBJECT

private slots:
    void physicsPlungerLaunchesBallIntoPlayfield() {
        PinballPhysics phys;
        phys.spawnBallInPlunger();
        QVERIFY(phys.hasBallInPlunger());

        phys.setPlungerHeld(true);
        for (int i = 0; i < 45; ++i)
            phys.step(1.0 / 60.0);
        QVERIFY(phys.plungerPull() > 0.7);

        phys.setPlungerHeld(false);
        bool exitedPlunger = false;
        for (int i = 0; i < 120; ++i) {
            const auto events = phys.step(1.0 / 60.0);
            for (const auto &ev : events)
                if (ev.type == PhysicsEventType::BallLaunched)
                    exitedPlunger = true;
        }
        QVERIFY(exitedPlunger);
        QVERIFY(!phys.hasBallInPlunger());
    }

    void physicsFlippersAndUpperFlipperKickBall() {
        PinballPhysics phys;
        // Verify we have bottom-left, bottom-right, and upper-right flippers.
        QCOMPARE(phys.flippers().size(), 3);

        // Place a ball resting just above the upper-right flipper blade.
        PinballBall ball;
        ball.id = 1;
        ball.x = 418.0;
        ball.y = 472.0;
        ball.vx = 0.0;
        ball.vy = 20.0;
        ball.inPlungerLane = false;
        phys.mutableBalls().append(ball);

        phys.setRightFlipper(true);
        bool flipperHit = false;
        double peakUpwardVy = 0.0;
        double peakLeftVx = 0.0;
        for (int i = 0; i < 6; ++i) {
            for (const auto &ev : phys.step(1.0 / 60.0))
                if (ev.type == PhysicsEventType::FlipperHit && ev.elementId == 2)
                    flipperHit = true;
            if (!phys.balls().isEmpty()) {
                peakUpwardVy = std::min(peakUpwardVy, phys.balls().first().vy);
                peakLeftVx = std::min(peakLeftVx, phys.balls().first().vx);
            }
        }

        QVERIFY(flipperHit);
        // Upper-right flipper should kick the ball strongly leftward/upward toward the Cybertruck ramp.
        QVERIFY(peakUpwardVy < -250.0);
        QVERIFY(peakLeftVx < -150.0);
    }

    void physicsAnalogTriggerAndStickPlunger() {
        PinballPhysics phys;
        // Half-squeeze left trigger moves bottom-left flipper partway (for soft catches).
        const double restAngle = phys.flippers()[0].restAngle;
        const double activeAngle = phys.flippers()[0].activeAngle;
        phys.setLeftFlipperAnalog(0.5);
        for (int i = 0; i < 12; ++i)
            phys.step(1.0 / 60.0);
        const double midExpected = 0.5 * (restAngle + activeAngle);
        QVERIFY(std::abs(phys.flippers()[0].angle - midExpected) < 0.08);

        // Right stick pulled down compresses plunger proportionally and launches on release.
        phys.spawnBallInPlunger();
        phys.setPlungerAnalog(0.85);
        QVERIFY(std::abs(phys.plungerPull() - 0.85) < 0.01);
        // Let ball settle onto the pulled striker tip, then release.
        for (int i = 0; i < 30; ++i)
            phys.step(1.0 / 60.0);
        QVERIFY(phys.releasePlunger(0.85));
        for (int i = 0; i < 4; ++i)
            phys.step(1.0 / 60.0);
        QVERIFY(phys.balls().first().vy < -1200.0);
    }

    void physicsPlungerDoesNotLaunchMidAirBall() {
        PinballPhysics phys;
        PinballBall b;
        b.id = 1;
        b.x = TableMetrics::PlungerCenterX;
        b.y = 800.0; // falling in mid-air well above the plunger striker (932)
        b.vy = 120.0;
        b.inPlungerLane = true;
        phys.mutableBalls().append(b);

        // Pulling and releasing the plunger while the ball is in mid-air must NOT launch it!
        phys.setPlungerAnalog(0.9);
        phys.releasePlunger(0.9);
        for (int i = 0; i < 5; ++i)
            phys.step(1.0 / 60.0);
        QVERIFY2(phys.balls().first().vy > 0.0,
                 qPrintable(QString("Mid-air ball was launched prematurely! vy=%1").arg(phys.balls().first().vy)));
    }

    void physicsLongPlungerDoesNotShakeAtBottomAndLaunchesStrong() {
        PinballPhysics phys;
        QVERIFY(TableMetrics::PlungerMaxPull >= 65.0 && TableMetrics::PlungerMaxPull <= 75.0);
        phys.spawnBallInPlunger();

        // Simulate holding gamepad right stick all the way down (100% pull) for 45 frames:
        // plunger head and resting ball must NEVER shake or oscillate against the recoil spring!
        const double expectedBottomY = TableMetrics::PlungerRestY + TableMetrics::PlungerMaxPull;
        double minHeadY = 10000.0, maxHeadY = 0.0;
        for (int i = 0; i < 45; ++i) {
            phys.setPlungerAnalog(1.0);
            phys.step(1.0 / 60.0);
            if (i >= 5) {
                minHeadY = std::min(minHeadY, phys.plungerHeadY());
                maxHeadY = std::max(maxHeadY, phys.plungerHeadY());
            }
        }
        QVERIFY2(std::abs(minHeadY - expectedBottomY) < 0.2 && std::abs(maxHeadY - expectedBottomY) < 0.2,
                 qPrintable(QString("Plunger shook at bottom! range=[%1..%2] expected=%3")
                                .arg(minHeadY).arg(maxHeadY).arg(expectedBottomY)));

        // Releasing from full pull must launch forcefully (vy < -1700 px/s).
        QVERIFY(phys.releasePlunger(1.0));
        double peakUpVy = 0.0;
        for (int i = 0; i < 10; ++i) {
            phys.step(1.0 / 60.0);
            if (!phys.balls().isEmpty())
                peakUpVy = std::min(peakUpVy, phys.balls().first().vy);
        }
        QVERIFY2(peakUpVy < -1700.0, qPrintable(QString("Full launch not strong enough: vy=%1").arg(peakUpVy)));
    }

    void physicsUpperCornersNeverTrapBalls() {
        // Test every upper-left, upper-right, gate, saucer, fin, and ramp-mouth spot:
        // each ball must escape cleanly within 2.5s (before ball-search even activates).
        const QVector<QPointF> dropPoints = {
            {492.0, 175.0}, // top-right directly above one-way gate
            {465.0, 150.0}, // top-right arch curve
            {430.0, 115.0}, // upper-right playfield
            {45.0, 210.0},  // top-left orbit entry
            {76.0, 155.0},  // upper-left arch
            {84.0, 215.0},  // gap between orbit guide & Clock Tower hood
            {114.0, 200.0}, // directly atop Clock Tower hood
            {65.0, 385.0},  // inside Cybertruck ramp mouth at low speed
            {145.0, 412.0}, // directly atop new Time Sector G-P-U bulkhead
            {174.0, 76.0},  // directly atop F-lane divider fin
            {228.0, 72.0},  // directly atop L-lane divider fin
            {282.0, 72.0},  // directly atop X-lane divider fin
        };

        for (const QPointF &pt : dropPoints) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = pt.x();
            b.y = pt.y();
            b.vx = 0.0;
            b.vy = 0.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            double maxYReached = pt.y();
            bool escaped = false;
            for (int i = 0; i < 150; ++i) { // 2.5s
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty()) {
                    escaped = true;
                    break;
                }
                const auto &cur = phys.balls().first();
                maxYReached = std::max(maxYReached, cur.y);
                if (maxYReached > pt.y() + 90.0 || cur.onRamp) {
                    escaped = true;
                    break;
                }
            }
            QVERIFY2(escaped, qPrintable(QString("Ball trapped near (%1, %2)").arg(pt.x()).arg(pt.y())));
        }
    }

    void physicsDirectionalNudgeFollowsStickVector() {
        PinballPhysics phys;
        PinballBall b;
        b.id = 1;
        b.x = 252.0;
        b.y = 520.0;
        b.inPlungerLane = false;
        phys.mutableBalls().append(b);

        // Push left stick diagonally up-right (+0.707, -0.707): ball must accelerate up-right strongly!
        phys.nudge(0.707, -0.707);
        QVERIFY(phys.balls().first().vx > 200.0);
        QVERIFY(phys.balls().first().vy < -200.0);
        QVERIFY(phys.shakeX() > 5.0);
        QVERIFY(phys.shakeY() < -5.0);
    }

    void physicsKickbackClearsIntoCenterPlayfield() {
        PinballPhysics phys;
        phys.setKickbackLit(true);
        PinballBall b;
        b.id = 1;
        b.x = 36.0;
        b.y = 720.0;
        b.vy = 220.0;
        b.inPlungerLane = false;
        phys.mutableBalls().append(b);

        bool kicked = false;
        bool returnedToLeftOutlane = false;
        double peakCenterX = 0.0;
        double minY = 1000.0;
        for (int i = 0; i < 90; ++i) {
            for (const auto &ev : phys.step(1.0 / 60.0))
                if (ev.type == PhysicsEventType::KickbackSaved)
                    kicked = true;
            if (!phys.balls().isEmpty()) {
                const auto &cur = phys.balls().first();
                peakCenterX = std::max(peakCenterX, cur.x);
                minY = std::min(minY, cur.y);
                if (kicked && i > 18 && cur.x < 54.0 && cur.y > 720.0)
                    returnedToLeftOutlane = true;
            }
        }
        QVERIFY(kicked);
        // Must clear the outlane divider & Time Sector bulkhead cleanly into the center/upper playfield
        // and NEVER bounce right back into the same left outlane!
        QVERIFY2(peakCenterX > 200.0 && minY < 450.0,
                 qPrintable(QString("Kickback blocked: peakX=%1 minY=%2").arg(peakCenterX).arg(minY)));
        QVERIFY2(!returnedToLeftOutlane, "Kickback bounced back into the same left outlane!");
    }

    void physicsConicFlipperTipAimingChangesShotAngle() {
        auto shootAtOffset = [](double offsetX, double offsetY) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 144.0 + offsetX;
            b.y = 882.0 + offsetY;
            b.vy = 40.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            phys.setLeftFlipper(true);
            for (int i = 0; i < 4; ++i)
                phys.step(1.0 / 60.0);
            return phys.balls().isEmpty() ? QPointF() : QPointF(phys.balls().first().vx, phys.balls().first().vy);
        };

        // Base hit (near pivot) shoots tighter/leftward; extremity tip hit angles sharply rightward!
        const QPointF baseVel = shootAtOffset(18.0, -4.0);
        const QPointF tipVel = shootAtOffset(66.0, 22.0);
        QVERIFY(baseVel.y() < -300.0);
        QVERIFY(tipVel.y() < -300.0);
        QVERIFY2(tipVel.x() > baseVel.x() + 250.0,
                 qPrintable(QString("Expected tip aim (%1) much further right than base (%2)").arg(tipVel.x()).arg(baseVel.x())));
    }

    void physicsCenterPostBouncesCenterBallAndAllowsSideDrain() {
        PinballPhysics phys;
        // Center post sits deep in the drain throat (lower than the flipper tips) so it never feels overly generous.
        QVERIFY(phys.centerPostPos().y() >= 944.0);
        QVERIFY(phys.centerPostRadius() <= 6.0);

        PinballBall b;
        b.id = 1;
        b.x = 252.0;
        b.y = 895.0;
        b.vy = 320.0;
        b.inPlungerLane = false;
        phys.mutableBalls().append(b);

        bool postHit = false;
        double minVy = 320.0;
        for (int i = 0; i < 24; ++i) {
            for (const auto &ev : phys.step(1.0 / 60.0))
                if (ev.type == PhysicsEventType::CenterPostHit)
                    postHit = true;
            if (!phys.balls().isEmpty())
                minVy = std::min(minVy, phys.balls().first().vy);
        }
        QVERIFY(postHit);
        // Dead-center drain ball must bounce upward off the rubber center post!
        QVERIFY(minVy < -150.0);

        // Slightly off-center ball (x = 234) heading through the gap beside the post must drain cleanly.
        phys.clearBalls();
        PinballBall drain;
        drain.id = 2;
        drain.x = 234.0;
        drain.y = 895.0;
        drain.vy = 260.0;
        drain.inPlungerLane = false;
        phys.mutableBalls().append(drain);

        bool drained = false;
        for (int i = 0; i < 60; ++i) {
            for (const auto &ev : phys.step(1.0 / 60.0))
                if (ev.type == PhysicsEventType::BallDrained)
                    drained = true;
        }
        QVERIFY(drained);
    }

    void channelStreakAndSpeedReward() {
        QTemporaryDir dir;
        Backend slowBackend(dir.filePath("s1.json"), dir.path(), false);
        Backend fastBackend(dir.filePath("s2.json"), dir.path(), false);
        slowBackend.startGame();
        fastBackend.startGame();

        // Faster shot speed on the exact same channel must award a substantially higher score!
        slowBackend.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 48, 220, 320.0});
        fastBackend.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 48, 220, 960.0});
        QVERIFY2(fastBackend.score() > slowBackend.score() + 40000,
                 qPrintable(QString("Fast=%1 Slow=%2").arg(fastBackend.score()).arg(slowBackend.score())));

        // 1 -> 2 -> 3 progressive streak awards 3/3 Overdrive (+150k + bonus multiplier) and resets streak to 0!
        QCOMPARE(fastBackend.orbitStreak(), 1);
        const int prevMult = fastBackend.bonusMultiplier();
        fastBackend.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 48, 220, 720.0});
        QCOMPARE(fastBackend.orbitStreak(), 2);
        const double beforeOverdrive = fastBackend.score();
        fastBackend.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 48, 220, 950.0});
        QCOMPARE(fastBackend.orbitStreak(), 0);
        QCOMPARE(fastBackend.bonusMultiplier(), prevMult + 1);
        QVERIFY(fastBackend.score() >= beforeOverdrive + 250000);
        QVERIFY(fastBackend.speedArrowTimer() > 2.0);
        QVERIFY(fastBackend.lastShotMph() >= 88);
    }

    void timeCircuitSequenceComboAwardsMegaBonus() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("seq.json"), dir.path(), false);
        backend.startGame();
        QCOMPARE(backend.sequenceStep(), 0);

        // Step 1: Left Orbit arms Cybertruck Ramp next and plays DMD sequence clip!
        backend.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 48, 220, 780.0});
        QCOMPARE(backend.sequenceStep(), 1);
        QVERIFY(backend.sequenceTimer() > 15.0);
        QCOMPARE(backend.dmdClip(), QString("sequence"));

        // Step 2: Cybertruck Ramp arms Time Portal Ramp next!
        backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 96, 378, 860.0});
        QCOMPARE(backend.sequenceStep(), 2);
        QCOMPARE(backend.dmdClip(), QString("sequence"));

        // Step 3: Time Portal Ramp completes the 3-step Time Sequence (+250k + table/bonus multipliers)!
        const int prevTableMult = backend.playfieldMultiplier();
        const int prevBonusMult = backend.bonusMultiplier();
        const double beforeSeq = backend.score();
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 940.0});
        QCOMPARE(backend.sequenceStep(), 0);
        QCOMPARE(backend.playfieldMultiplier(), prevTableMult + 1);
        QCOMPARE(backend.bonusMultiplier(), prevBonusMult + 1);
        QVERIFY(backend.score() >= beforeSeq + 300000);
        QVERIFY(backend.dmdClip() == "sequence" || backend.dmdClip() == "chapter" || backend.dmdClip() == "extraball");
        QVERIFY(backend.dmdTimer() > 2.5);
    }

    void physicsLaunchReachesTopLanesWithoutAlwaysLockingClock() {
        int clockLocks = 0;
        int rolloverOrBumperHits = 0;
        QString diag;
        const double pulls[4] = {0.55, 0.72, 0.88, 1.00};
        for (double pull : pulls) {
            PinballPhysics phys;
            phys.spawnBallInPlunger();
            phys.setPlungerAnalog(pull);
            // Let the ball physically settle down onto the retracted plunger rubber tip.
            for (int s = 0; s < 30; ++s)
                phys.step(1.0 / 60.0);
            phys.releasePlunger(pull);
            bool hitClock = false;
            bool hitTopAction = false;
            double minX = 540.0, minY = 1000.0;
            for (int f = 0; f < 130; ++f) {
                for (const auto &ev : phys.step(1.0 / 60.0)) {
                    if (ev.type == PhysicsEventType::ClockTowerSaucer && !hitTopAction)
                        hitClock = true;
                    if (ev.type == PhysicsEventType::RolloverHit || ev.type == PhysicsEventType::BumperHit)
                        hitTopAction = true;
                }
                if (!phys.balls().isEmpty()) {
                    minX = std::min(minX, phys.balls().first().x);
                    minY = std::min(minY, phys.balls().first().y);
                }
            }
            diag += QString("[p=%1 minX=%2 minY=%3 top=%4 clk=%5] ")
                        .arg(pull, 0, 'f', 2).arg(minX, 0, 'f', 0).arg(minY, 0, 'f', 0)
                        .arg(hitTopAction).arg(hitClock);
            if (hitClock)
                clockLocks++;
            if (hitTopAction)
                rolloverOrBumperHits++;
        }
        QVERIFY2(rolloverOrBumperHits >= 2,
                 qPrintable(QString("Expected launches to hit top F-L-X/bumpers (%1/4): %2").arg(rolloverOrBumperHits).arg(diag)));
        QVERIFY2(clockLocks <= 1,
                 qPrintable(QString("Too many launches fell straight into Clock Tower (%1/4): %2").arg(clockLocks).arg(diag)));
    }

    void physicsLaunchStrengthAndTopRandomness() {
        // Repeated full-power launches must carry brisk upward velocity and scatter across
        // multiple top lanes instead of repeating the exact same deterministic path.
        bool laneHit[3] = {false, false, false};
        double minLaunchVy = 0.0;
        for (int trial = 0; trial < 18; ++trial) {
            PinballPhysics phys;
            phys.spawnBallInPlunger();
            phys.setPlungerAnalog(1.0);
            for (int s = 0; s < 30; ++s)
                phys.step(1.0 / 60.0);
            phys.releasePlunger(1.0);
            for (int f = 0; f < 160; ++f) {
                for (const auto &ev : phys.step(1.0 / 60.0)) {
                    if (ev.type == PhysicsEventType::RolloverHit && ev.elementId >= 0 && ev.elementId < 3)
                        laneHit[ev.elementId] = true;
                }
                if (f == 2 && !phys.balls().isEmpty())
                    minLaunchVy = std::min(minLaunchVy, phys.balls().first().vy);
            }
        }
        QVERIFY2(minLaunchVy < -1500.0, qPrintable(QString("Full launch too weak: vy=%1").arg(minLaunchVy)));
        const int distinctLanes = (laneHit[0] ? 1 : 0) + (laneHit[1] ? 1 : 0) + (laneHit[2] ? 1 : 0);
        QVERIFY2(distinctLanes >= 2,
                 qPrintable(QString("Repeated full launches were too deterministic (F=%1 L=%2 X=%3)")
                                .arg(laneHit[0]).arg(laneHit[1]).arg(laneHit[2])));
    }

    void physicsUpperTableAccessibleFromBottomFlippers() {
        // 1. Right-flipper outer shot rips cleanly up the open Left Orbit into the top arch & F-L-X!
        {
            PinballPhysics phys;
            const auto &f = phys.flippers()[1];
            const double frac = 0.75;
            PinballBall b;
            b.id = 1;
            b.x = f.pivot.x() + std::cos(f.restAngle) * f.length * frac;
            b.y = f.pivot.y() + std::sin(f.restAngle) * f.length * frac -
                  (f.baseRadius + (f.tipRadius - f.baseRadius) * frac + b.radius) + 1.0;
            b.vy = 60.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            phys.setRightFlipper(true);

            bool orbitPass = false;
            double minY = 1000.0;
            for (int k = 0; k < 120; ++k) {
                for (const auto &ev : phys.step(1.0 / 60.0))
                    if (ev.type == PhysicsEventType::LeftOrbitPass)
                        orbitPass = true;
                if (!phys.balls().isEmpty())
                    minY = std::min(minY, phys.balls().first().y);
            }
            QVERIFY2(orbitPass, qPrintable(QString("Right flipper tip shot did not reach Left Orbit (minY=%1)").arg(minY)));
            QVERIFY2(minY < 180.0, qPrintable(QString("Left Orbit shot did not climb to upper arch (minY=%1)").arg(minY)));
        }

        // 2. Left-flipper mid shot climbs briskly into the upper Time Sector (y < 280).
        {
            PinballPhysics phys;
            const auto &f = phys.flippers()[0];
            const double frac = 0.35;
            PinballBall b;
            b.id = 1;
            b.x = f.pivot.x() + std::cos(f.restAngle) * f.length * frac;
            b.y = f.pivot.y() + std::sin(f.restAngle) * f.length * frac -
                  (f.baseRadius + (f.tipRadius - f.baseRadius) * frac + b.radius) + 1.0;
            b.vy = 60.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            phys.setLeftFlipper(true);

            double minY = 1000.0;
            for (int k = 0; k < 120; ++k) {
                phys.step(1.0 / 60.0);
                if (!phys.balls().isEmpty())
                    minY = std::min(minY, phys.balls().first().y);
            }
            QVERIFY2(minY < 280.0, qPrintable(QString("Bottom-left center shot failed to reach upper sector (minY=%1)").arg(minY)));
        }
    }

    void scientistMeetingHolePausesBallAndResumesOnFlipper() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("doc.json"), dir.path(), false);
        backend.startGame();
        // Arm a sequence timer so we can verify timers freeze during the briefing!
        backend.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 44, 220, 760.0});
        QVERIFY(backend.sequenceTimer() > 15.0);

        backend.mutablePhysics().clearBalls();
        const QPointF hole = backend.physics().scientistHoleCenter();
        PinballBall b;
        b.id = 1;
        b.x = hole.x();
        b.y = hole.y() - 10.0;
        b.vy = 180.0;
        b.inPlungerLane = false;
        backend.mutablePhysics().mutableBalls().append(b);

        // Step into the hole and wait > 2 seconds: ball must stay paused and timer frozen!
        for (int i = 0; i < 15; ++i)
            backend.stepSimulation(1.0 / 60.0);
        QVERIFY(backend.scientistMeetingActive());
        const double timerAtEntry = backend.sequenceTimer();

        for (int i = 0; i < 130; ++i) // >2.1 seconds reading time
            backend.stepSimulation(1.0 / 60.0);
        QVERIFY(backend.scientistMeetingActive());
        QVERIFY(std::abs(backend.sequenceTimer() - timerAtEntry) < 0.05);
        QVERIFY(!backend.scientistBriefingLine1().isEmpty());

        // Moving either flipper resumes immediately and kicks the ball back into play!
        backend.setLeftFlipper(true);
        QVERIFY(!backend.scientistMeetingActive());
        QVERIFY(!backend.physics().balls().isEmpty());
        QVERIFY(backend.physics().balls().first().vx < -100.0);
        QVERIFY(backend.physics().balls().first().vy > 100.0);
        // Safe Lab Shield must engage on exit!
        QVERIFY(backend.ballSaveActive());
    }

    void docLabAwardsProgressivePointsCyclesStoryTipsAndFeedsLeftFlipperSafely() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("doclab.json"), dir.path(), false);
        backend.startGame();

        // Simulate 3 separate visits to Doc's Lab in Chapter 1:
        // must award progressive points (+25k, +50k, +75k), never repeat the same tip twice in a row,
        // and clearly explain how to change years using the WARP ramp!
        QStringList seenLine1;
        bool mentionedWarp = false;
        long long prevScore = 0;
        for (int visit = 1; visit <= 3; ++visit) {
            backend.handlePhysicsEvent({PhysicsEventType::ScientistMeeting, 0, 422, 566, 0.0});
            const long long curScore = static_cast<long long>(std::llround(backend.score()));
            QVERIFY2(curScore >= prevScore + 25000 * visit,
                     qPrintable(QString("Visit %1 expected >= +%2, got delta=%3")
                                    .arg(visit).arg(25000 * visit).arg(curScore - prevScore)));
            prevScore = curScore;
            const QString l1 = backend.scientistBriefingLine1();
            const QString l2 = backend.scientistBriefingLine2();
            QVERIFY(!seenLine1.contains(l1));
            seenLine1.append(l1);
            if (l1.contains("WARP", Qt::CaseInsensitive) || l2.contains("WARP", Qt::CaseInsensitive))
                mentionedWarp = true;
            QVERIFY(!backend.scientistBriefingReward().isEmpty());
        }
        QVERIFY2(mentionedWarp, "Doc's Lab briefings never explained how to change years via WARP!");

        // Verify Time Portal Ramp cycles across all 3 eras:
        // Shots 1-3 complete Chapter 1 (jumping to 1955 for Ch.2), then subsequent WARP
        // shots cycle cleanly through 1955 -> 2085 -> 1985 -> 1955!
        QCOMPARE(backend.timeEra(), QString("1985"));
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 800.0});
        QCOMPARE(backend.timeEra(), QString("1955"));
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 800.0});
        QCOMPARE(backend.timeEra(), QString("2085"));
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 800.0});
        QCOMPARE(backend.storyChapter(), 2); // Ch.1 completed -> arrived in 1955!
        QCOMPARE(backend.timeEra(), QString("1955"));
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 800.0});
        QCOMPARE(backend.timeEra(), QString("2085"));
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 800.0});
        QCOMPARE(backend.timeEra(), QString("1985"));
        backend.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 404, 354, 800.0});
        QCOMPARE(backend.timeEra(), QString("1955"));

        // Verify physical Doc Lab release ejects cleanly onto the left flipper blade (NEVER center drain!).
        PinballPhysics phys;
        PinballBall b;
        b.id = 1;
        b.x = phys.scientistHoleCenter().x();
        b.y = phys.scientistHoleCenter().y();
        b.lockedInScientistHole = true;
        b.inPlungerLane = false;
        phys.mutableBalls().append(b);
        QVERIFY(phys.releaseScientistMeeting());

        double xAtFlipperBand = -1.0;
        for (int i = 0; i < 90; ++i) {
            phys.step(1.0 / 60.0);
            if (!phys.balls().isEmpty()) {
                const auto &cur = phys.balls().first();
                if (xAtFlipperBand < 0.0 && cur.y >= 855.0)
                    xAtFlipperBand = cur.x;
            }
        }
        QVERIFY2(xAtFlipperBand > 110.0 && xAtFlipperBand < 215.0,
                 qPrintable(QString("Doc Lab exit missed left flipper safety zone! x@855=%1").arg(xAtFlipperBand)));
    }

    void physicsBidirectionalTopOrbitsScoreAndAvoidCenterDrain() {
        // 1. Clockwise (Left -> Top Arch -> Right): must fire LeftOrbitPass + FullOrbitLoop,
        //    light top-arch chase LEDs clockwise, score big, and channel down right side toward upper flipper!
        {
            QTemporaryDir dir;
            Backend backend(dir.filePath("orb_cw.json"), dir.path(), false);
            backend.startGame();
            backend.mutablePhysics().clearBalls();

            PinballBall cw;
            cw.id = 1;
            cw.x = 42.0;
            cw.y = 260.0;
            cw.vx = -20.0;
            cw.vy = -1250.0;
            cw.inPlungerLane = false;
            backend.mutablePhysics().mutableBalls().append(cw);

            bool fedRightUpperFlipper = false;
            bool chaseActivated = false;
            for (int i = 0; i < 150; ++i) {
                backend.stepSimulation(1.0 / 60.0);
                if (backend.physics().topArchChaseTimer() > 0.5 && backend.physics().topArchChaseDir() > 0)
                    chaseActivated = true;
                if (!backend.physics().balls().isEmpty()) {
                    const auto &cur = backend.physics().balls().first();
                    if (cur.x > 400.0 && cur.y > 350.0 && cur.y < 485.0)
                        fedRightUpperFlipper = true;
                }
            }
            QVERIFY2(chaseActivated, "Clockwise top orbit did not activate top-arch chase LEDs!");
            QVERIFY2(backend.score() >= 100000,
                     qPrintable(QString("Clockwise top loop scored too little: %1").arg(backend.score())));
            QVERIFY2(fedRightUpperFlipper, "Fast clockwise top loop failed to feed the Upper-Right Flipper zone!");
        }

        // 2. Counter-Clockwise (Right -> Top Arch -> Left/F-L-X): must fire RightOrbitPass + FullOrbitLoop,
        //    light top-arch chase LEDs counter-clockwise, score big, and drop into F-L-X / Bumpers!
        {
            QTemporaryDir dir;
            Backend backend(dir.filePath("orb_ccw.json"), dir.path(), false);
            backend.startGame();
            backend.mutablePhysics().clearBalls();

            PinballBall ccw;
            ccw.id = 1;
            ccw.x = 468.0;
            ccw.y = 260.0;
            ccw.vx = -120.0;
            ccw.vy = -1050.0;
            ccw.inPlungerLane = false;
            backend.mutablePhysics().mutableBalls().append(ccw);

            bool chaseActivated = false;
            bool enteredUpperAction = false;
            for (int i = 0; i < 150; ++i) {
                backend.stepSimulation(1.0 / 60.0);
                if (backend.physics().topArchChaseTimer() > 0.5 && backend.physics().topArchChaseDir() < 0)
                    chaseActivated = true;
                if (!backend.physics().balls().isEmpty()) {
                    const auto &cur = backend.physics().balls().first();
                    if (cur.x > 165.0 && cur.x < 355.0 && cur.y > 100.0 && cur.y < 310.0)
                        enteredUpperAction = true;
                }
            }
            QVERIFY2(chaseActivated, "Counter-clockwise top orbit did not activate reverse top-arch chase LEDs!");
            QVERIFY2(backend.score() >= 90000,
                     qPrintable(QString("Counter-clockwise top loop scored too little: %1").arg(backend.score())));
            QVERIFY2(enteredUpperAction, "Counter-clockwise top orbit did not drop into F-L-X / Tesla Bumpers!");
        }
    }

    void physicsWarpRampExitFeedsBottomLeftFlipperWithoutSdtm() {
        // Unflipped exits from the WARP Time Portal Ramp must carry off the upper-right
        // flipper safely onto the bottom-left flipper (0 SDTM center drains!).
        int safeLeftFlip = 0;
        int sdtmDrains = 0;
        for (int trial = 0; trial < 15; ++trial) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 418.0;
            b.y = 374.0;
            b.vx = 35.0;
            b.vy = -560.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            bool touchedLeftFlipper = false;
            bool drained = false;
            double drainX = 0.0;
            for (int f = 0; f < 220; ++f) {
                for (const auto &ev : phys.step(1.0 / 60.0)) {
                    if (ev.type == PhysicsEventType::BallDrained) {
                        drained = true;
                        drainX = ev.x;
                    }
                }
                if (!phys.balls().isEmpty()) {
                    const auto &cur = phys.balls().first();
                    if (!cur.onRamp && cur.y > 855.0 && cur.y < 925.0 && cur.x >= 132.0 && cur.x <= 216.0)
                        touchedLeftFlipper = true;
                }
                if (drained)
                    break;
            }
            if (touchedLeftFlipper)
                safeLeftFlip++;
            else if (drained && drainX >= 210.0 && drainX <= 295.0)
                sdtmDrains++;
        }
        QCOMPARE(sdtmDrains, 0);
        QVERIFY2(safeLeftFlip >= 13,
                 qPrintable(QString("Expected unflipped WARP exits to feed bottom-left flipper, got %1/15").arg(safeLeftFlip)));
    }

    void physicsBottomLeftFlipperCanShootRightOrbitReverseLoop() {
        // Sweeping mid-blade timings on the Bottom-Left Flipper must cleanly thread the
        // Right Orbit channel between Bumper #2 and the WARP ramp and complete a CCW Full Loop!
        bool hitRightOrbit = false;
        bool completedCcwLoop = false;
        for (int s = 0; s < 16; ++s) {
            const double frac = 0.25 + 0.03 * s;
            PinballPhysics phys;
            const auto &f = phys.flippers()[0];
            PinballBall b;
            b.id = 1;
            b.x = f.pivot.x() + std::cos(f.restAngle) * f.length * frac;
            b.y = f.pivot.y() + std::sin(f.restAngle) * f.length * frac -
                  (f.baseRadius + (f.tipRadius - f.baseRadius) * frac + b.radius) + 1.5;
            b.vy = 50.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            phys.setLeftFlipper(true);

            for (int k = 0; k < 140; ++k) {
                for (const auto &ev : phys.step(1.0 / 60.0)) {
                    if (ev.type == PhysicsEventType::RightOrbitPass)
                        hitRightOrbit = true;
                    if (ev.type == PhysicsEventType::FullOrbitLoop && ev.elementId < 0)
                        completedCcwLoop = true;
                }
            }
        }
        QVERIFY2(hitRightOrbit, "Bottom-Left Flipper sweep never reached Right Orbit!");
        QVERIFY2(completedCcwLoop, "Bottom-Left Flipper Right Orbit shot never completed a Counter-Clockwise Full Top Loop!");
    }

    void physicsFlipperRubberBouncesFastBallAndRollsSlowBall() {
        auto distAboveFlipper = [](const PinballBall &b, const Flipper &f) {
            const QPointF tip = f.tip();
            const double abx = tip.x() - f.pivot.x();
            const double aby = tip.y() - f.pivot.y();
            const double t = qBound(0.0, ((b.x - f.pivot.x()) * abx + (b.y - f.pivot.y()) * aby) / (abx * abx + aby * aby), 1.0);
            const double cx = f.pivot.x() + abx * t;
            const double cy = f.pivot.y() + aby * t;
            const double r = f.baseRadius + (f.tipRadius - f.baseRadius) * t;
            return std::hypot(b.x - cx, b.y - cy) - (b.radius + r);
        };

        // 1. High-speed ball slamming onto an already-raised flipper MUST rebound
        //    off the vulcanized rubber instead of stopping dead on impact!
        {
            PinballPhysics phys;
            phys.setLeftFlipper(true);
            for (int i = 0; i < 15; ++i)
                phys.step(1.0 / 60.0); // flipper fully raised & stationary

            const auto &f = phys.flippers()[0];
            PinballBall fast;
            fast.id = 1;
            fast.x = f.pivot.x() + std::cos(f.angle) * (f.length * 0.55);
            fast.y = f.pivot.y() + std::sin(f.angle) * (f.length * 0.55) - 28.0;
            fast.vx = 0.0;
            fast.vy = 620.0;
            fast.inPlungerLane = false;
            phys.mutableBalls().append(fast);

            double minVy = 620.0;
            double peakReboundSpeed = 0.0;
            double maxGap = 0.0;
            for (int i = 0; i < 18; ++i) {
                phys.step(1.0 / 60.0);
                if (!phys.balls().isEmpty()) {
                    const auto &cur = phys.balls().first();
                    if (i > 3)
                        maxGap = std::max(maxGap, distAboveFlipper(cur, phys.flippers()[0]));
                    if (cur.vy < 0.0) {
                        minVy = std::min(minVy, cur.vy);
                        peakReboundSpeed = std::max(peakReboundSpeed, std::hypot(cur.vx, cur.vy));
                    }
                }
            }
            QVERIFY2(minVy < -100.0 && peakReboundSpeed > 320.0 && maxGap > 12.0,
                     qPrintable(QString("Fast ball stuck to raised flipper rubber! minVy=%1 spd=%2 gap=%3")
                                    .arg(minVy).arg(peakReboundSpeed).arg(maxGap)));
        }

        // 2. Low-speed ball landing on a raised flipper must hug the rubber with minimal
        //    bounce and roll smoothly along the sloped blade into the pivot cradle!
        {
            PinballPhysics phys;
            phys.setLeftFlipper(true);
            for (int i = 0; i < 15; ++i)
                phys.step(1.0 / 60.0);

            const auto &f = phys.flippers()[0];
            PinballBall slow;
            slow.id = 2;
            slow.x = f.pivot.x() + std::cos(f.angle) * (f.length * 0.72);
            slow.y = f.pivot.y() + std::sin(f.angle) * (f.length * 0.72) - 22.0;
            slow.vx = 0.0;
            slow.vy = 150.0;
            slow.inPlungerLane = false;
            phys.mutableBalls().append(slow);

            double maxBounceGap = 0.0;
            double maxRollDist = 0.0;
            const double startX = slow.x;
            for (int i = 0; i < 60; ++i) {
                phys.step(1.0 / 60.0);
                if (!phys.balls().isEmpty()) {
                    const auto &cur = phys.balls().first();
                    if (i > 4)
                        maxBounceGap = std::max(maxBounceGap, distAboveFlipper(cur, phys.flippers()[0]));
                    maxRollDist = std::max(maxRollDist, std::abs(cur.x - startX));
                }
            }
            QVERIFY2(maxBounceGap < 5.0,
                     qPrintable(QString("Slow ball bounced too much on flipper rubber: gap=%1px").arg(maxBounceGap)));
            QVERIFY2(maxRollDist > 35.0,
                     qPrintable(QString("Slow ball failed to roll smoothly along flipper: rollDist=%1px").arg(maxRollDist)));
        }

        // 3. High-speed inlane ball hitting an already-lifted flipper must carry with heavy steel
        //    inertia up and off the raised blade instead of dead-stopping in the cradle!
        {
            PinballPhysics phys;
            phys.setLeftFlipper(true);
            for (int i = 0; i < 15; ++i)
                phys.step(1.0 / 60.0);

            PinballBall fastInlane;
            fastInlane.id = 3;
            fastInlane.x = 72.0;
            fastInlane.y = 740.0;
            fastInlane.vx = 0.0;
            fastInlane.vy = 560.0;
            fastInlane.inPlungerLane = false;
            phys.mutableBalls().append(fastInlane);

            double maxX = 0.0;
            double minYAfterHit = 1000.0;
            bool reachedFlipper = false;
            for (int i = 0; i < 90; ++i) {
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty())
                    break;
                const auto &cur = phys.balls().first();
                if (cur.x > 130.0 && cur.y > 830.0)
                    reachedFlipper = true;
                if (reachedFlipper) {
                    maxX = std::max(maxX, cur.x);
                    minYAfterHit = std::min(minYAfterHit, cur.y);
                }
            }
            QVERIFY2(reachedFlipper && maxX > 205.0,
                     qPrintable(QString("High-speed inlane ball dead-stopped on lifted flipper! maxX=%1 minY=%2")
                                    .arg(maxX).arg(minYAfterHit)));
        }
    }

    void rampsDoNotVacuumSuckSlowOrGlancingBalls() {
        // Slow glancing ball near the right WARP ramp mouth must NOT get vacuum-sucked onto the ramp.
        {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 434.0;
            b.y = 374.0;
            b.vx = 85.0;
            b.vy = -175.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            bool sucked = false;
            for (int i = 0; i < 20; ++i) {
                for (const auto &ev : phys.step(1.0 / 60.0))
                    if (ev.type == PhysicsEventType::TimePortalRampShot)
                        sucked = true;
            }
            QVERIFY2(!sucked, "WARP ramp vacuum-sucked a slow glancing ball!");
        }

        // Slow stray ball near the Cybertruck Ramp mouth must NOT get vacuum-sucked onto the ramp.
        {
            PinballPhysics phys;
            PinballBall b;
            b.id = 2;
            b.x = 112.0;
            b.y = 378.0;
            b.vx = -120.0;
            b.vy = 40.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            bool sucked = false;
            for (int i = 0; i < 20; ++i) {
                for (const auto &ev : phys.step(1.0 / 60.0))
                    if (ev.type == PhysicsEventType::CybertruckRampShot)
                        sucked = true;
            }
            QVERIFY2(!sucked, "Cybertruck ramp vacuum-sucked a slow stray ball!");
        }
    }

    void physicsUpperBumperMayhemStaysLively() {
        // Dropping balls out of F, L, and X into the Tesla Coil bumper nest must
        // ignite chaotic multi-hit bouncing across the upper dome (avg >= 3 hits/drop).
        int totalBumperHits = 0;
        const double laneXs[3] = {201.0, 255.0, 309.0};
        for (double lx : laneXs) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = lx;
            b.y = 140.0;
            b.vx = 0.0;
            b.vy = 210.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            for (int i = 0; i < 160; ++i) {
                for (const auto &ev : phys.step(1.0 / 60.0))
                    if (ev.type == PhysicsEventType::BumperHit)
                        totalBumperHits++;
            }
        }
        QVERIFY2(totalBumperHits >= 9,
                 qPrintable(QString("Expected energetic upper bumper mayhem (>=9 hits across F/L/X), got %1").arg(totalBumperHits)));
    }

    void physicsSideOutlanesRemainFairlyOpen() {
        // Right outlane ball falling cleanly down x=468 should pass into the right outlane without being blocked!
        PinballPhysics phys;
        PinballBall b;
        b.id = 1;
        b.x = 468.0;
        b.y = 610.0;
        b.vy = 260.0;
        b.inPlungerLane = false;
        phys.mutableBalls().append(b);

        bool enteredRightOutlane = false;
        for (int f = 0; f < 60; ++f) {
            phys.step(1.0 / 60.0);
            if (!phys.balls().isEmpty() && phys.balls().first().x > 450.0 && phys.balls().first().y > 720.0)
                enteredRightOutlane = true;
        }
        QVERIFY2(enteredRightOutlane, "Right side outlane channel is too closed!");
    }

    void physicsInlaneSlidesSmoothlyWithoutSticking() {
        PinballPhysics phys;
        PinballBall b;
        b.id = 1;
        b.x = 72.0;
        b.y = 795.0;
        b.vx = 0.0;
        b.vy = 140.0;
        b.inPlungerLane = false;
        phys.mutableBalls().append(b);

        double maxSpeed = 0.0;
        for (int i = 0; i < 60; ++i) {
            phys.step(1.0 / 60.0);
            if (!phys.balls().isEmpty())
                maxSpeed = std::max(maxSpeed, std::hypot(phys.balls().first().vx, phys.balls().first().vy));
        }
        // Ball should accelerate briskly down the inlane & conic flipper (> 340 px/s).
        QVERIFY2(maxSpeed > 340.0, qPrintable(QString("Inlane felt sticky: maxSpeed=%1").arg(maxSpeed)));
    }

    void physicsTimePortalRampWarpsEraAndFeedsUpperFlipper() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.path(), false);
        backend.startGame();
        QCOMPARE(backend.timeEra(), QString("1985"));

        backend.mutablePhysics().clearBalls();
        PinballBall b;
        b.id = 1;
        b.x = 406.0;
        b.y = 376.0;
        b.vx = 40.0;
        b.vy = -520.0;
        b.inPlungerLane = false;
        backend.mutablePhysics().mutableBalls().append(b);

        for (int i = 0; i < 90; ++i)
            backend.stepSimulation(1.0 / 60.0);

        // Should have warped from 1985 -> 1955 PAST, scored ramp + 3 vortex nodes, and exited near upper-right flipper!
        QCOMPARE(backend.timeEra(), QString("1955"));
        QVERIFY(backend.eraWarpActive());
        QVERIFY(backend.score() >= 76000);
        QVERIFY(!backend.physics().balls().isEmpty());
        QVERIFY(backend.physics().balls().first().x > 380.0);
    }

    void physicsUpperSpinnerAndGpuBankScore() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.path(), false);
        backend.startGame();

        // Rip a ball through the 1.21 GW Flux Spinner toward the Clock Tower Lock!
        backend.mutablePhysics().clearBalls();
        PinballBall b;
        b.id = 1;
        b.x = 185.0;
        b.y = 325.0;
        b.vx = -520.0;
        b.vy = -440.0;
        b.inPlungerLane = false;
        backend.mutablePhysics().mutableBalls().append(b);

        for (int i = 0; i < 45; ++i)
            backend.stepSimulation(1.0 / 60.0);
        // Spinner should have fired multiple rapid ticks and racked up points.
        QVERIFY2(backend.score() >= 10000,
                 qPrintable(QString("Expected spinner ticks to score, got %1").arg(backend.score())));

        // Completing G-P-U Upper Time Sector targets triggers Overclock + Bonus Multiplier!
        const int prevMult = backend.bonusMultiplier();
        backend.handlePhysicsEvent({PhysicsEventType::UpperSectorTargetHit, 2, 118, 424, 400});
        backend.handlePhysicsEvent({PhysicsEventType::UpperSectorTargetHit, 3, 146, 433, 400});
        backend.handlePhysicsEvent({PhysicsEventType::UpperSectorTargetHit, 4, 174, 442, 400});
        backend.handlePhysicsEvent({PhysicsEventType::UpperSectorCleared, -1, 146, 434, 0});
        QCOMPARE(backend.bonusMultiplier(), prevMult + 1);
    }

    void physicsBumperAndBallCollision() {
        PinballPhysics phys;
        const QPointF bCenter = phys.bumpers().first().center;

        PinballBall b1;
        b1.id = 1;
        b1.x = bCenter.x();
        b1.y = bCenter.y() + 36.0;
        b1.vy = -220.0;
        b1.inPlungerLane = false;
        phys.mutableBalls().append(b1);

        bool bumperHit = false;
        for (int i = 0; i < 10; ++i) {
            for (const auto &ev : phys.step(1.0 / 60.0))
                if (ev.type == PhysicsEventType::BumperHit)
                    bumperHit = true;
        }
        QVERIFY(bumperHit);
        QVERIFY(phys.balls().first().vy > 300.0);

        // Test elastic ball-to-ball collision for multiball.
        phys.clearBalls();
        PinballBall left;
        left.id = 2;
        left.x = 220.0;
        left.y = 520.0;
        left.vx = 300.0;
        left.inPlungerLane = false;

        PinballBall right;
        right.id = 3;
        right.x = 248.0;
        right.y = 520.0;
        right.vx = -300.0;
        right.inPlungerLane = false;

        phys.mutableBalls().append(left);
        phys.mutableBalls().append(right);
        for (int i = 0; i < 6; ++i)
            phys.step(1.0 / 60.0);
        QVERIFY(phys.balls()[0].vx < 0.0);
        QVERIFY(phys.balls()[1].vx > 0.0);
    }

    void storyProgressionCompletesAllFiveChaptersAndLoops() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.path(), false);
        backend.startGame();
        QCOMPARE(backend.storyChapter(), 1);
        QCOMPARE(backend.storyLoop(), 1);

        // Chapter 1: 3 Cybertruck ramp/orbit shots -> Chapter 2 (1955 Town Square).
        for (int i = 0; i < 3; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 90, 378, 500});
        QCOMPARE(backend.storyChapter(), 2);
        QVERIFY(backend.score() >= 100000);

        // Chapter 2: 3 Flux drop targets + 8 Tesla bumpers -> Chapter 3 (Hover Chase) & 2x table.
        for (int i = 0; i < 3; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::DropTargetHit, i, 40, 500, 400});
        for (int i = 0; i < 8; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::BumperHit, i % 3, 280, 260, 650});
        QCOMPARE(backend.storyChapter(), 3);
        QCOMPARE(backend.playfieldMultiplier(), 2);

        // Chapter 3: 4 Bully targets/orbits -> Chapter 4 (High School Dance) + Extra Ball.
        const int prevExtra = backend.extraBalls();
        for (int i = 0; i < 4; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::StandupTargetHit, i % 2, 476, 560, 400});
        QCOMPARE(backend.storyChapter(), 4);
        QVERIFY(backend.extraBalls() > prevExtra);

        // Chapter 4: 3 Upper-flipper Cybertruck ramp shots -> Chapter 5 (Clock Tower 1.21 GW).
        for (int i = 0; i < 3; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 90, 378, 600});
        QCOMPARE(backend.storyChapter(), 5);
        QVERIFY(!backend.multiballActive());

        // Chapter 5: Clock Tower Saucer unleashes 3-Ball Multiball; 3 Jackpots light
        // the 1.21 GW Super Jackpot at Clock Lock / WARP, finishing Loop 1 -> Loop 2!
        backend.handlePhysicsEvent({PhysicsEventType::ClockTowerSaucer, 0, 114, 246, 300});
        QVERIFY(backend.multiballActive());
        for (int i = 0; i < 3; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 90, 378, 650});
        QVERIFY(backend.superJackpotLit());
        backend.handlePhysicsEvent({PhysicsEventType::ClockTowerSaucer, 0, 114, 246, 300});
        QCOMPARE(backend.storyLoop(), 2);
        QCOMPARE(backend.storyChapter(), 1);
        QVERIFY(backend.score() > 3500000);
    }

    void eraPerksHurryUpMiniMultiballAndLabChoice() {
        QTemporaryDir dir;
        Backend b1985(dir.filePath("e85.json"), dir.path(), false);
        Backend b1955(dir.filePath("e55.json"), dir.path(), false);
        Backend b2085(dir.filePath("e2k.json"), dir.path(), false);
        b1985.startGame();
        b1955.startGame();
        b2085.startGame();

        // Warp b1955 -> 1955 and b2085 -> 2085.
        b1955.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 418, 352, 700});
        QCOMPARE(b1955.timeEra(), QString("1955"));
        b2085.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 418, 352, 700});
        b2085.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 418, 352, 700});
        QCOMPARE(b2085.timeEra(), QString("2085"));

        // 1955 doubles Bumper hits vs 1985.
        const double pre85 = b1985.score();
        const double pre55 = b1955.score();
        b1985.handlePhysicsEvent({PhysicsEventType::BumperHit, 0, 274, 216, 640});
        b1955.handlePhysicsEvent({PhysicsEventType::BumperHit, 0, 274, 216, 640});
        QVERIFY2((b1955.score() - pre55) >= 2.0 * (b1985.score() - pre85) - 1.0,
                 "1955 Era did not double Bumper scoring!");

        // 2085 doubles Spinner ticks vs 1985.
        const double sp85 = b1985.score();
        const double sp2k = b2085.score();
        b1985.handlePhysicsEvent({PhysicsEventType::SpinnerTick, 0, 159, 299, 40});
        b2085.handlePhysicsEvent({PhysicsEventType::SpinnerTick, 0, 159, 299, 40});
        QVERIFY2((b2085.score() - sp2k) >= 2.0 * (b1985.score() - sp85) - 1.0,
                 "2085 Era did not double Spinner scoring!");

        // Interactive Doc's Lab Right-Flipper choice triggers an immediate Hurry-Up!
        b1985.mutablePhysics().clearBalls();
        PinballBall labBall;
        labBall.id = 1;
        labBall.x = b1985.physics().scientistHoleCenter().x();
        labBall.y = b1985.physics().scientistHoleCenter().y();
        labBall.lockedInScientistHole = true;
        labBall.inPlungerLane = false;
        b1985.mutablePhysics().mutableBalls().append(labBall);
        QVERIFY(b1985.scientistMeetingActive());
        b1985.setRightFlipper(true);
        QVERIFY(!b1985.scientistMeetingActive());
        QVERIFY(b1985.hurryUpActive());
        QVERIFY(b1985.hurryUpValue() >= 900000);
        const double beforeCollect = b1985.score();
        if (b1985.hurryUpTarget() == 0)
            b1985.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 98, 378, 700});
        else
            b1985.handlePhysicsEvent({PhysicsEventType::ClockTowerSaucer, 0, 114, 246, 400});
        QVERIFY(!b1985.hurryUpActive());
        QVERIFY(b1985.score() >= beforeCollect + 900000);

        // Time Sequence 1-2-3 requires 2 completions for Flux Overdrive 2-Ball Mini-Multiball
        // (and is capped to once per ball; G-P-U clears never spam multiball!).
        Backend seqB(dir.filePath("seq2b.json"), dir.path(), false);
        seqB.startGame();
        seqB.handlePhysicsEvent({PhysicsEventType::UpperSectorCleared, -1, 146, 434, 0});
        seqB.handlePhysicsEvent({PhysicsEventType::UpperSectorCleared, -1, 146, 434, 0});
        QVERIFY2(!seqB.multiballActive(), "G-P-U clears should boost multiplier, not spam multiball!");

        // First Time Sequence 1-2-3: big bonus + multiplier, no multiball yet.
        seqB.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 44, 210, 760});
        seqB.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 98, 378, 820});
        seqB.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 418, 352, 860});
        QVERIFY2(!seqB.multiballActive(), "Single Time Sequence should not immediately spam multiball!");

        // Second Time Sequence 1-2-3: earns Flux Overdrive 2-Ball Mini-Multiball!
        seqB.handlePhysicsEvent({PhysicsEventType::LeftOrbitPass, 0, 44, 210, 760});
        seqB.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 98, 378, 820});
        seqB.handlePhysicsEvent({PhysicsEventType::TimePortalRampShot, 1, 418, 352, 860});
        QVERIFY2(seqB.multiballActive(), "Double Time Sequence should trigger Flux Overdrive 2-Ball!");
    }

    void docLabNeverPausesOtherBallsDuringMultiball() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("lab_mb.json"), dir.path(), false);
        backend.startGame();
        backend.mutablePhysics().clearBalls();

        // Ball 1 captured in Doc's Lab; Ball 2 rolling freely in mid-playfield.
        PinballBall b1;
        b1.id = 1;
        b1.x = backend.physics().scientistHoleCenter().x();
        b1.y = backend.physics().scientistHoleCenter().y();
        b1.vx = 0.0;
        b1.vy = 0.0;
        b1.lockedInScientistHole = true;
        b1.scientistAutoReleaseTimer = 0.75;
        b1.inPlungerLane = false;

        PinballBall b2;
        b2.id = 2;
        b2.x = 240.0;
        b2.y = 420.0;
        b2.vx = -120.0;
        b2.vy = 180.0;
        b2.inPlungerLane = false;

        backend.mutablePhysics().mutableBalls().append(b1);
        backend.mutablePhysics().mutableBalls().append(b2);

        // During multiball, DMD must NOT enter briefing pause and Ball 2 must keep rolling!
        QVERIFY(!backend.scientistMeetingActive());
        const double startX2 = b2.x;
        const double startY2 = b2.y;
        for (int i = 0; i < 18; ++i) // 0.30s
            backend.stepSimulation(1.0 / 60.0);

        QVERIFY2(backend.physics().balls().size() == 2, "Both multiballs must remain active!");
        const auto &curB2 = backend.physics().balls()[1];
        const double moved2 = std::hypot(curB2.x - startX2, curB2.y - startY2);
        QVERIFY2(moved2 > 60.0,
                 qPrintable(QString("Doc Lab froze other ball during multiball! moved=%1px").arg(moved2)));

        // After ~0.9s total, Ball 1 must auto-kick cleanly out of Doc's Lab without needing a flipper press!
        for (int i = 0; i < 42; ++i) // +0.70s = 1.00s total
            backend.stepSimulation(1.0 / 60.0);
        QVERIFY(!backend.physics().isScientistMeetingActive());
    }

    void bottomLeftFlipperHitsDocLabComfortably() {
        int docLabHits = 0;
        for (int ms = 420; ms <= 880; ms += 10) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 72.0;
            b.y = 716.0;
            b.vx = 0.0;
            b.vy = 340.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            double elapsed = 0.0;
            bool flipped = false;
            bool hitLab = false;
            for (int step = 0; step < 300 && !hitLab; ++step) {
                const double dt = 1.0 / 120.0;
                elapsed += dt;
                if (!flipped && elapsed >= ms / 1000.0) {
                    phys.setLeftFlipper(true);
                    flipped = true;
                }
                for (const auto &ev : phys.step(dt)) {
                    if (ev.type == PhysicsEventType::ScientistMeeting)
                        hitLab = true;
                }
            }
            if (hitLab)
                docLabHits++;
        }
        QVERIFY2(docLabHits >= 4,
                 qPrintable(QString("Doc Lab window too tight from bottom-left flipper: %1 timings").arg(docLabHits)));
    }

    void physicsUpperFlipperReachesAllFourPlays() {
        // 1. Verify natural WARP ramp exit glides smoothly along the Upper-Right Flipper
        //    with zero hopping (maxGap < 3.0px) and feeds the bottom-left flipper safely when unflipped!
        {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 418.0;
            b.y = 352.0;
            b.onRamp = true;
            b.rampId = 1;
            b.rampProgress = 0.99;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            const auto &uf = phys.flippers()[2];
            const QPointF tip = uf.tip();
            const double abx = tip.x() - uf.pivot.x();
            const double aby = tip.y() - uf.pivot.y();
            const double lenSq = abx * abx + aby * aby;
            double maxGap = 0.0;
            double xAtBottom = -1.0;

            for (int f = 0; f < 180; ++f) {
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty())
                    break;
                const auto &cur = phys.balls().first();
                if (cur.onRamp)
                    continue;
                const double rawT = ((cur.x - uf.pivot.x()) * abx + (cur.y - uf.pivot.y()) * aby) / lenSq;
                if (rawT >= 0.05 && rawT <= 0.95 && cur.y < 520.0) {
                    const double cx = uf.pivot.x() + abx * rawT;
                    const double cy = uf.pivot.y() + aby * rawT;
                    const double fRad = uf.baseRadius + (uf.tipRadius - uf.baseRadius) * rawT;
                    const double gap = std::hypot(cur.x - cx, cur.y - cy) - (cur.radius + fRad);
                    maxGap = std::max(maxGap, gap);
                }
                if (xAtBottom < 0.0 && cur.y >= 855.0)
                    xAtBottom = cur.x;
            }
            QVERIFY2(maxGap < 3.0,
                     qPrintable(QString("Ball hopped over upper-right flipper! maxGap=%1px").arg(maxGap)));
            QVERIFY2(xAtBottom > 120.0 && xAtBottom < 225.0,
                     qPrintable(QString("Unflipped WARP exit missed bottom-left flipper! x@855=%1").arg(xAtBottom)));
        }

        // 2. Sweep real human flip timings on natural WARP ramp exit: all 4 plays must be cleanly reachable!
        bool hitClockLock = false;
        bool hitCrossLoop = false;
        bool hitCyberRamp = false;
        bool hitGpuOrDrops = false;
        for (int ms = 290; ms <= 560; ms += 10) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 418.0;
            b.y = 352.0;
            b.onRamp = true;
            b.rampId = 1;
            b.rampProgress = 0.99;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            bool exited = false;
            double sinceExit = 0.0;
            bool flipped = false;
            bool hitFlipper = false;
            for (int step = 0; step < 360; ++step) {
                const double dt = 1.0 / 120.0;
                if (exited)
                    sinceExit += dt;
                if (exited && !flipped && sinceExit >= ms / 1000.0) {
                    phys.setRightFlipper(true);
                    flipped = true;
                }
                const auto evs = phys.step(dt);
                if (!phys.balls().isEmpty() && !phys.balls().first().onRamp && !exited)
                    exited = true;
                for (const auto &ev : evs) {
                    if (ev.type == PhysicsEventType::FlipperHit && ev.elementId == 2)
                        hitFlipper = true;
                    if (!hitFlipper)
                        continue;
                    if (ev.type == PhysicsEventType::ClockTowerSaucer)
                        hitClockLock = true;
                    if (ev.type == PhysicsEventType::LeftOrbitPass)
                        hitCrossLoop = true;
                    if (ev.type == PhysicsEventType::CybertruckRampShot)
                        hitCyberRamp = true;
                    if (ev.type == PhysicsEventType::UpperSectorTargetHit || ev.type == PhysicsEventType::DropTargetHit)
                        hitGpuOrDrops = true;
                }
            }
        }
        QVERIFY2(hitClockLock, "Upper-Right Flipper natural WARP feed missed Clock Tower Lock!");
        QVERIFY2(hitCrossLoop, "Upper-Right Flipper natural WARP feed missed Left Orbit Cross-Loop!");
        QVERIFY2(hitCyberRamp, "Upper-Right Flipper natural WARP feed missed Cybertruck Ramp!");
        QVERIFY2(hitGpuOrDrops, "Upper-Right Flipper natural WARP feed missed G-P-U / angled 1-9-5 Drop Targets!");
    }

    void extraBallsAreStrictlyCappedAndGameEndsCleanly() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.path(), false);
        backend.startGame();

        // Trigger massive scoring across dozens of hits & jackpots: extra balls must never spiral.
        for (int i = 0; i < 40; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 90, 378, 650});
        QVERIFY2(backend.extraBalls() <= 2,
                 qPrintable(QString("Too many stacked extra balls: %1").arg(backend.extraBalls())));

        // Drain every ball (max 3 standard + at most 3 earned extra balls = 6 total turns).
        int turns = 0;
        while (backend.gameState() == "playing" && turns < 12) {
            // Clear any active balls & fire BallDrained past the ball-save window.
            backend.mutablePhysics().clearBalls();
            backend.handlePhysicsEvent({PhysicsEventType::BallDrained, 1, 252, 990, 0});
            // Advance 2.0s to pass the 1.5s end-of-ball delay.
            for (int f = 0; f < 50; ++f)
                backend.stepSimulation(0.04);
            turns++;
        }
        QVERIFY2(backend.gameState() == "initials" || backend.gameState() == "gameover",
                 qPrintable(QString("Game never ended after %1 turns; state=%2").arg(turns).arg(backend.gameState())));
        QVERIFY(turns <= 7);
    }

    void nudgeAndTiltLocksFlippers() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.path(), false);
        backend.startGame();

        backend.nudgeLeft();
        QCOMPARE(backend.tiltWarnings(), 1);
        QVERIFY(!backend.tilted());

        for (int i = 0; i < 8; ++i)
            backend.stepSimulation(0.04);
        backend.nudgeRight();
        QCOMPARE(backend.tiltWarnings(), 2);
        QVERIFY(!backend.tilted());

        for (int i = 0; i < 8; ++i)
            backend.stepSimulation(0.04);
        backend.nudgeLeft();
        QVERIFY(backend.tilted());
    }

    void highScoreStorePersistsAtomically() {
        QTemporaryDir dir;
        const QString path = dir.filePath("highscores.json");

        {
            HighScoreStore store(path);
            QVERIFY(store.qualifies(2500000));
            const int rank = store.record("l3o", 2500000, 2, 5, "2026-12-01");
            QCOMPARE(rank, 0);
        }

        HighScoreStore reloaded(path);
        QCOMPARE(reloaded.topScore(), 2500000LL);
        QCOMPARE(reloaded.entries().first().initials, QString("L3O"));
        QCOMPARE(reloaded.entries().first().loop, 2);
    }

    void audioEngineSynthesizesElectroJazzAndSfx() {
        QTemporaryDir dir;
        AudioEngine audio(dir.path(), false);
        audio.setMusicMode(MusicMode::Playing);
        audio.playSfx(SoundEffect::Bumper, 0.9f);

        QVector<int16_t> buf(4096 * 2, 0);
        audio.renderFrames(buf.data(), 4096);
        double energy = 0.0;
        for (int16_t s : buf)
            energy += std::abs(static_cast<double>(s));
        QVERIFY(energy > 100000.0);

        audio.setMusicMode(MusicMode::Multiball);
        audio.renderFrames(buf.data(), 4096);
        double mbEnergy = 0.0;
        for (int16_t s : buf)
            mbEnergy += std::abs(static_cast<double>(s));
        QVERIFY(mbEnergy > 100000.0);

        // Moving to another workspace suspends audio completely (zero output).
        audio.setSuspended(true);
        audio.playSfx(SoundEffect::Lightning, 1.0f);
        audio.renderFrames(buf.data(), 4096);
        double suspendedEnergy = 0.0;
        for (int16_t s : buf)
            suspendedEnergy += std::abs(static_cast<double>(s));
        QCOMPARE(suspendedEnergy, 0.0);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write("accent = \"#112233\"\n");
        colors.close();

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void themeFollowsHyprlandRounding() {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json"), command = dir.filePath("hyprctl");
        auto writeFile = [](const QString &path, const QByteArray &data) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(writeFile(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n"));
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(writeFile(response, "{\"int\":0}"));

        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        QVERIFY(writeFile(response, "{\"int\":6}"));
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "To the Future").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "pt-BR\n");
        write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
        write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "ru\n");
        write(dir.path() + "/en.json", R"({"%n balls": {"one": "%n ball", "other": "%n balls"}})");
        write(dir.path() + "/ru.json", R"({"%n balls": {"one": "%n шар", "few": "%n шара", "many": "%n шаров", "other": "%n шара"}})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n balls", nullptr, 21), QString("%n шар"));
        QCOMPARE(translator.translate("Main", "%n balls", nullptr, 22), QString("%n шара"));
        QCOMPARE(translator.translate("Main", "%n balls", nullptr, 25), QString("%n шаров"));
        QCOMPARE(Translator::pluralCategory("ar", 11), QString("many"));
        QCOMPARE(Translator::pluralCategory("ja", 1), QString("other"));
    }

    void highSpeedBallsRunOverLiftedFlipperInsteadOfStopping() {
        auto distToFlipper = [](const PinballBall &b, const Flipper &f) {
            const QPointF tip = f.tip();
            const double abx = tip.x() - f.pivot.x();
            const double aby = tip.y() - f.pivot.y();
            const double t = qBound(0.0, ((b.x - f.pivot.x()) * abx + (b.y - f.pivot.y()) * aby) / (abx * abx + aby * aby), 1.0);
            const double cx = f.pivot.x() + abx * t;
            const double cy = f.pivot.y() + aby * t;
            const double r = f.baseRadius + (f.tipRadius - f.baseRadius) * t;
            return std::hypot(b.x - cx, b.y - cy) - (b.radius + r);
        };

        // 1. Curved zero-bounce inlane -> DOWN flipper must glide smoothly with ZERO hop & ZERO fake accel!
        for (bool rightSide : {false, true}) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = rightSide ? 432.0 : 72.0;
            b.y = 716.0;
            b.vx = 0.0;
            b.vy = 340.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            const auto &fl = phys.flippers()[rightSide ? 1 : 0];
            double prevSpd = 340.0;
            double maxFakeAccel = 0.0;
            double maxBladeHop = 0.0;
            bool touchedBlade = false;
            for (int f = 0; f < 45; ++f) {
                const double oldY = phys.balls().first().y;
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty())
                    break;
                const auto &c = phys.balls().first();
                const double spd = std::hypot(c.vx, c.vy);
                const double dy = std::max(0.0, c.y - oldY);
                const double maxPassive = std::sqrt(prevSpd * prevSpd + 2.0 * 1120.0 * dy) + 6.0;
                if (spd > maxPassive)
                    maxFakeAccel = std::max(maxFakeAccel, spd - maxPassive);
                prevSpd = spd;

                const double gap = distToFlipper(c, fl);
                const bool overBlade = rightSide ? (c.x < 352.0 && c.x > 290.0) : (c.x > 152.0 && c.x < 214.0);
                if (overBlade) {
                    if (gap < 1.5)
                        touchedBlade = true;
                    if (touchedBlade)
                        maxBladeHop = std::max(maxBladeHop, std::max(0.0, gap));
                }
            }
            QVERIFY2(touchedBlade && maxBladeHop < 3.5,
                     qPrintable(QString("Inlane->down flipper bumped! side=%1 hop=%2").arg(rightSide).arg(maxBladeHop)));
            QVERIFY2(maxFakeAccel < 1.0,
                     qPrintable(QString("Inlane->down flipper artificially accelerated! jump=%1").arg(maxFakeAccel)));
        }

        // 2. High-speed channel ball -> LIFTED flipper flows smoothly up & over the tip with ZERO fake accel!
        for (bool rightSide : {false, true}) {
            PinballPhysics phys;
            if (rightSide)
                phys.setRightFlipper(true);
            else
                phys.setLeftFlipper(true);
            for (int i = 0; i < 15; ++i)
                phys.step(1.0 / 60.0);

            PinballBall b;
            b.id = 1;
            b.x = rightSide ? 432.0 : 72.0;
            b.y = 716.0;
            b.vx = 0.0;
            b.vy = 340.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            const auto &fl = phys.flippers()[rightSide ? 1 : 0];
            double prevSpd = 340.0;
            double maxFakeAccel = 0.0;
            double maxBladeHop = 0.0;
            bool touchedBlade = false;
            bool clearedTip = false;
            for (int f = 0; f < 55; ++f) {
                const double oldY = phys.balls().first().y;
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty())
                    break;
                const auto &c = phys.balls().first();
                const double spd = std::hypot(c.vx, c.vy);
                const double dy = std::max(0.0, c.y - oldY);
                const double maxPassive = std::sqrt(prevSpd * prevSpd + 2.0 * 1120.0 * dy) + 6.0;
                if (spd > maxPassive)
                    maxFakeAccel = std::max(maxFakeAccel, spd - maxPassive);
                prevSpd = spd;

                const double gap = distToFlipper(c, fl);
                const bool overBlade = rightSide ? (c.x < 355.0 && c.x > 292.0) : (c.x > 149.0 && c.x < 212.0);
                if (overBlade) {
                    if (gap < 1.5)
                        touchedBlade = true;
                    if (touchedBlade)
                        maxBladeHop = std::max(maxBladeHop, std::max(0.0, gap));
                }
                if (!rightSide && c.x > 224.0)
                    clearedTip = true;
                if (rightSide && c.x < 280.0)
                    clearedTip = true;
            }
            QVERIFY2(touchedBlade && clearedTip && maxBladeHop < 3.5,
                     qPrintable(QString("Fast inlane ball failed smooth flow over lifted flipper! side=%1 tip=%2 hop=%3")
                                    .arg(rightSide).arg(clearedTip).arg(maxBladeHop)));
            QVERIFY2(maxFakeAccel < 1.0,
                     qPrintable(QString("Lifted flipper artificially accelerated ball! jump=%1").arg(maxFakeAccel)));
        }

        // 3. Real pinball 3-tier roll arcs along a LIFTED flipper (zero fake accel!):
        //    - Low speed  -> rolls to middle of lifted flipper (t ~ 0.45..0.68) and returns to rest
        //    - Mid speed  -> rolls to tip of lifted flipper (t ~ 0.78..1.05) and returns to rest
        //    - High speed -> runs cleanly over the lifted flipper tip into play!
        auto probeInlaneSpeed = [&](double inSpd) {
            PinballPhysics phys;
            phys.setLeftFlipper(true);
            for (int i = 0; i < 15; ++i)
                phys.step(1.0 / 60.0);
            const double ang = 35.35 * M_PI / 180.0;
            PinballBall b;
            b.id = 2;
            b.x = 125.8;
            b.y = 838.1;
            b.vx = std::cos(ang) * inSpd;
            b.vy = std::sin(ang) * inSpd;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            const auto &fl = phys.flippers()[0];
            const QPointF tip = fl.tip();
            const double abx = tip.x() - fl.pivot.x();
            const double aby = tip.y() - fl.pivot.y();
            const double lenSq = abx * abx + aby * aby;

            double maxT = 0.0;
            bool ranOver = false;
            bool returnedToRest = false;
            int restFrames = 0;
            for (int f = 0; f < 140; ++f) {
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty())
                    break;
                const auto &c = phys.balls().first();
                const double t = ((c.x - fl.pivot.x()) * abx + (c.y - fl.pivot.y()) * aby) / lenSq;
                if (c.x > 140.0)
                    maxT = std::max(maxT, t);
                if (c.x > 224.0)
                    ranOver = true;
                if (c.x > 135.0 && t < 0.25 && std::hypot(c.vx, c.vy) < 35.0)
                    restFrames++;
                else
                    restFrames = 0;
                if (restFrames >= 10)
                    returnedToRest = true;
            }
            return std::tuple{maxT, ranOver, returnedToRest};
        };

        {
            const auto [lowT, lowOver, lowRest] = probeInlaneSpeed(180.0);
            QVERIFY2(!lowOver && lowRest && lowT >= 0.40 && lowT <= 0.70,
                     qPrintable(QString("Low speed should roll to middle & rest! maxT=%1 over=%2 rest=%3")
                                    .arg(lowT).arg(lowOver).arg(lowRest)));

            const auto [midT, midOver, midRest] = probeInlaneSpeed(320.0);
            QVERIFY2(!midOver && midRest && midT >= 0.78 && midT <= 1.05,
                     qPrintable(QString("Mid speed should roll to tip & rest! maxT=%1 over=%2 rest=%3")
                                    .arg(midT).arg(midOver).arg(midRest)));

            const auto [hiT, hiOver, hiRest] = probeInlaneSpeed(460.0);
            QVERIFY2(hiOver && hiT > 1.20,
                     qPrintable(QString("High speed should run over lifted flipper! maxT=%1 over=%2 rest=%3")
                                    .arg(hiT).arg(hiOver).arg(hiRest)));
        }
    }

    void extraBallTriggersBigBangCelebration() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.filePath("audio"), false);
        backend.startGame();
        QCOMPARE(backend.extraBalls(), 0);

        // Push score past the 1,000,000 extra-ball milestone via ramp/jackpot events.
        for (int i = 0; i < 40 && backend.extraBalls() == 0; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 88.0, 380.0, 900.0});

        QCOMPARE(backend.extraBalls(), 1);
        QCOMPARE(backend.dmdClip(), QString("extraball"));
        QVERIFY(backend.dmdTimer() >= 4.0);
        QVERIFY(backend.lightningFlash() > 0.8);
        QVERIFY(backend.timeJumpFlash() > 0.8);
        QVERIFY(backend.bannerTitle().contains("EXTRA BALL"));
    }

    void kickbackSaveAppliesModestScorePenaltyAndClampsAtZero() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("scores.json"), dir.filePath("audio"), false);
        backend.startGame();

        // 1. Score at 0 must clamp cleanly at 0 (never negative!).
        backend.handlePhysicsEvent({PhysicsEventType::KickbackSaved, 0, 36.0, 815.0, 400.0});
        QCOMPARE(backend.score(), 0.0);

        // 2. Earn some points, then trigger left-channel Kickback Save -> modest -25,000 penalty!
        for (int i = 0; i < 3; ++i)
            backend.handlePhysicsEvent({PhysicsEventType::CybertruckRampShot, 0, 88.0, 380.0, 720.0});
        const double before = backend.score();
        QVERIFY(before >= 60000.0);
        backend.handlePhysicsEvent({PhysicsEventType::KickbackSaved, 0, 36.0, 815.0, 400.0});
        QCOMPARE(backend.score(), before - 25000.0);
        QVERIFY(backend.bannerSubtitle().contains("Save Penalty"));
    }

    void plungerWeakReturnsShortPlungeDropsBeforeFlxAndFullReachesFlx() {
        auto launchAndObserve = [](double pull) {
            PinballPhysics phys;
            phys.spawnBallInPlunger();
            phys.setPlungerAnalog(pull);
            for (int s = 0; s < 30; ++s)
                phys.step(1.0 / 60.0);
            phys.releasePlunger(pull);
            bool exited = false, hitFlx = false;
            for (int f = 0; f < 220; ++f) {
                for (const auto &ev : phys.step(1.0 / 60.0)) {
                    if (ev.type == PhysicsEventType::BallLaunched)
                        exited = true;
                    if (ev.type == PhysicsEventType::RolloverHit)
                        hitFlx = true;
                }
            }
            return std::tuple{exited, hitFlx, phys.hasBallInPlunger()};
        };

        // 1. Very weak pull must NOT leave the shooter lane — it falls back onto the plunger.
        {
            const auto [exited, hitFlx, stillInLane] = launchAndObserve(0.22);
            QVERIFY2(!exited && !hitFlx && stillInLane,
                     qPrintable(QString("Weak pull (22%) escaped shooter lane! exited=%1 inLane=%2")
                                    .arg(exited).arg(stillInLane)));
        }

        // 2. Short plunge (~48%) clears the shooter gate but drops before reaching F-L-X.
        {
            const auto [exited, hitFlx, stillInLane] = launchAndObserve(0.48);
            QVERIFY2(exited && !hitFlx && !stillInLane,
                     qPrintable(QString("Short plunge (48%) did not drop before F-L-X! exited=%1 flx=%2")
                                    .arg(exited).arg(hitFlx)));
        }

        // 3. Strong pull (~85%) climbs over the top arch into F-L-X.
        {
            const auto [exited, hitFlx, stillInLane] = launchAndObserve(0.85);
            QVERIFY2(exited && hitFlx && !stillInLane,
                     qPrintable(QString("Strong plunge (85%) failed to reach F-L-X! exited=%1 flx=%2")
                                    .arg(exited).arg(hitFlx)));
        }
    }

    void clockwiseOrbitWeakDropsIntoFlxAndStrongLoopsAround() {
        auto runClockwise = [](double vy0) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = 38.0;
            b.y = 280.0;
            b.vx = 0.0;
            b.vy = vy0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);
            bool hitFlx = false, fullLoop = false;
            for (int f = 0; f < 160; ++f) {
                for (const auto &ev : phys.step(1.0 / 60.0)) {
                    if (ev.type == PhysicsEventType::RolloverHit)
                        hitFlx = true;
                    if (ev.type == PhysicsEventType::FullOrbitLoop)
                        fullLoop = true;
                }
            }
            return std::pair{hitFlx, fullLoop};
        };

        // Weak clockwise orbit passes over the closed clock bridge and drops into F-L-X.
        const auto [weakFlx, weakLoop] = runClockwise(-720.0);
        QVERIFY2(weakFlx && !weakLoop,
                 qPrintable(QString("Weak clockwise loop should drop into F-L-X! flx=%1 loop=%2")
                                .arg(weakFlx).arg(weakLoop)));

        // Strong clockwise orbit has enough speed to wrap all the way around.
        const auto [strongFlx, strongLoop] = runClockwise(-1100.0);
        QVERIFY2(strongLoop && !strongFlx,
                 qPrintable(QString("Strong clockwise loop should complete full loop! flx=%1 loop=%2")
                                .arg(strongFlx).arg(strongLoop)));
    }

    void inlaneBallNeverBouncesBackwardOffFlipperHub() {
        for (bool rightSide : {false, true}) {
            PinballPhysics phys;
            PinballBall b;
            b.id = 1;
            b.x = rightSide ? 364.0 : 140.0;
            b.y = 832.0;
            b.vx = rightSide ? -60.0 : 60.0;
            b.vy = 480.0;
            b.inPlungerLane = false;
            phys.mutableBalls().append(b);

            bool bouncedBack = false;
            for (int f = 0; f < 16; ++f) {
                phys.step(1.0 / 60.0);
                if (phys.balls().isEmpty())
                    break;
                const auto &c = phys.balls().first();
                if (!rightSide && c.vx < -10.0)
                    bouncedBack = true;
                if (rightSide && c.vx > 10.0)
                    bouncedBack = true;
            }
            QVERIFY2(!bouncedBack,
                     qPrintable(QString("Inlane ball bounced backwards off flipper hub! side=%1").arg(rightSide)));
        }
    }

private:
    static void write(const QString &path, const QByteArray &contents) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }
};

QTEST_MAIN(ToTheFutureTests)
#include "tothefuture_tests.moc"
