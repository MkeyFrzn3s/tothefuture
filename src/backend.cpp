#include "backend.h"

#include <QDir>
#include <QLocale>
#include <algorithm>
#include <cmath>

Backend::Backend(const QString &highScorePath, const QString &customAudioDir, bool enableAudio, QObject *parent)
    : QObject(parent),
      m_audio(customAudioDir, enableAudio, this),
      m_gamepad(enableAudio, this),
      m_highScores(highScorePath) {
    connect(&m_gamepad, &GamepadManager::connectionChanged, this, &Backend::gamepadChanged);
    // 120 Hz simulation & gamepad polling halves worst-case input latency (<= 8ms) and
    // unlocks silky 120 FPS on high-refresh displays while Qt coalesces repaints to VSync!
    m_loopTimer.setInterval(8);
    m_loopTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_loopTimer, &QTimer::timeout, this, &Backend::onTick);
    m_frameClock.start();
    m_loopTimer.start();
}

Backend::~Backend() {
    if (m_telemetryFile.isOpen()) {
        m_telemetryStream.flush();
        m_telemetryFile.close();
    }
}

namespace {
const char *telemetryEventName(PhysicsEventType t) {
    switch (t) {
    case PhysicsEventType::BumperHit: return "BumperHit";
    case PhysicsEventType::SlingshotHit: return "SlingshotHit";
    case PhysicsEventType::RolloverHit: return "RolloverHit";
    case PhysicsEventType::DropTargetHit: return "DropTargetHit";
    case PhysicsEventType::DropBankCleared: return "DropBankCleared";
    case PhysicsEventType::StandupTargetHit: return "StandupTargetHit";
    case PhysicsEventType::UpperSectorTargetHit: return "UpperSectorTargetHit";
    case PhysicsEventType::UpperSectorCleared: return "UpperSectorCleared";
    case PhysicsEventType::SpinnerTick: return "SpinnerTick";
    case PhysicsEventType::LeftOrbitPass: return "LeftOrbitPass";
    case PhysicsEventType::RightOrbitPass: return "RightOrbitPass";
    case PhysicsEventType::FullOrbitLoop: return "FullOrbitLoop";
    case PhysicsEventType::CybertruckRampShot: return "CybertruckRampShot";
    case PhysicsEventType::TimePortalRampShot: return "TimePortalRampShot";
    case PhysicsEventType::TimeWarpNodeHit: return "TimeWarpNodeHit";
    case PhysicsEventType::ClockTowerSaucer: return "ClockTowerSaucer";
    case PhysicsEventType::ScientistMeeting: return "ScientistMeeting";
    case PhysicsEventType::ScientistRelease: return "ScientistRelease";
    case PhysicsEventType::KickbackSaved: return "KickbackSaved";
    case PhysicsEventType::WallHit: return "WallHit";
    case PhysicsEventType::FlipperHit: return "FlipperHit";
    case PhysicsEventType::CenterPostHit: return "CenterPostHit";
    case PhysicsEventType::PlungerStrike: return "PlungerStrike";
    case PhysicsEventType::BallLaunched: return "BallLaunched";
    case PhysicsEventType::BallDrained: return "BallDrained";
    }
    return "Unknown";
}
} // namespace

bool Backend::enableTelemetry(const QString &filePath) {
    if (m_telemetryFile.isOpen()) {
        m_telemetryStream.flush();
        m_telemetryFile.close();
    }
    m_telemetryFile.setFileName(filePath);
    if (!m_telemetryFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        return false;
    m_telemetryStream.setDevice(&m_telemetryFile);
    m_telemetryTime = 0.0;
    m_telemetryPosAccum = 0.0;
    m_telemetryFlushAccum = 0.0;
    logTelemetryLine(QStringLiteral(R"({"t":0.0,"ev":"session_open","ver":"0.1.0"})"), true);
    return true;
}

void Backend::logTelemetryLine(const QString &jsonLine, bool flushNow) {
    if (!m_telemetryFile.isOpen())
        return;
    m_telemetryStream << jsonLine << '\n';
    if (flushNow)
        m_telemetryStream.flush();
}

void Backend::logTelemetryInput(const char *what, double val) {
    if (!m_telemetryFile.isOpen())
        return;
    logTelemetryLine(QStringLiteral(R"({"t":%1,"ev":"input","what":"%2","val":%3})")
                         .arg(m_telemetryTime, 0, 'f', 3)
                         .arg(QLatin1String(what))
                         .arg(val, 0, 'f', 2));
}

void Backend::logTelemetryPhysics(const PhysicsEvent &ev) {
    if (!m_telemetryFile.isOpen())
        return;
    const bool flush = (ev.type == PhysicsEventType::BallDrained || ev.type == PhysicsEventType::ScientistMeeting);
    logTelemetryLine(
        QStringLiteral(R"({"t":%1,"ev":"phys","type":"%2","id":%3,"x":%4,"y":%5,"spd":%6,"score":%7,"ch":%8,"prog":%9,"era":"%10","ball":%11,"mph":%12,"combo":%13,"save":%14})")
            .arg(m_telemetryTime, 0, 'f', 3)
            .arg(QLatin1String(telemetryEventName(ev.type)))
            .arg(ev.elementId)
            .arg(ev.x, 0, 'f', 1)
            .arg(ev.y, 0, 'f', 1)
            .arg(ev.speed, 0, 'f', 0)
            .arg(m_score)
            .arg(m_storyChapter)
            .arg(m_storyProgress)
            .arg(m_timeEra)
            .arg(m_ball)
            .arg(speedMph())
            .arg(m_comboCount)
            .arg(m_ballSaveTimer > 0.0 ? 1 : 0),
        flush);
}

int Backend::storyTarget() const {
    switch (m_storyChapter) {
    case 1: return 3;  // 3 orbits/ramps -> 88 MPH
    case 2: return 11; // 3 drop targets + 8 bumpers
    case 3: return 4;  // 4 Bully targets or orbits
    case 4: return 3;  // 3 Upper-Flipper Cybertruck ramp shots
    case 5: return 4;  // 3 Multiball Jackpots + 1.21 GW Super Jackpot finish!
    default: return 3;
    }
}

QString Backend::eraPerkSummary() const {
    if (m_timeEra == "1955")
        return tr("2X BUMP & 1-9-5");
    if (m_timeEra == "2085")
        return tr("2X RAMP & UPPER");
    return tr("2X LOOPS & 88 MPH");
}

QString Backend::storyTitle() const {
    switch (m_storyChapter) {
    case 1: return tr("1. Mall Parking Lot");
    case 2: return tr("2. 1955 Town Square");
    case 3: return tr("3. Hover Chase");
    case 4: return tr("4. High School Dance");
    case 5: return tr("5. Clock Tower 1.21 GW");
    default: return tr("To the Future");
    }
}

QString Backend::storyObjective() const {
    switch (m_storyChapter) {
    case 1: return tr("Hit Cybertruck Ramp or Orbits (%1/%2)").arg(m_storyProgress).arg(storyTarget());
    case 2: return tr("1-9-5 Targets (%1/3) • Bumpers (%2/8)").arg(m_chapter2DropCount).arg(m_chapter2BumperCount);
    case 3: return tr("Hit Bully Targets or Orbits (%1/%2)").arg(m_storyProgress).arg(storyTarget());
    case 4: return tr("Upper-Flipper Cyber Ramp (%1/%2)").arg(m_storyProgress).arg(storyTarget());
    case 5:
        if (!m_multiballActive)
            return tr("Hit Clock Tower Lock for 3-Ball Multiball");
        if (m_storyProgress >= 3)
            return tr("SUPER JACKPOT LIT! Shoot Clock Lock or WARP!");
        return tr("Score 1.21 GW Jackpots (%1/3)").arg(m_storyProgress);
    default:
        return {};
    }
}

QString Backend::scientistBriefingTitle() const {
    return tr("DOC'S LAB  •  %1  •  CH.%2").arg(m_timeEra).arg(m_storyChapter);
}

QString Backend::scientistBriefingReward() const {
    if (m_lastLabBonus <= 0)
        return {};
    const QString pts = QLocale().toString(static_cast<qlonglong>(m_lastLabBonus));
    return tr("+%1  •  %2").arg(pts, m_labPerkText);
}

QString Backend::scientistBriefingLine1() const {
    const int beat = std::max(0, m_labVisits - 1) % 3;
    switch (m_storyChapter) {
    case 1:
        if (beat == 0)
            return tr("1985 MALL TEST! HIT 88 MPH TO JUMP BACK TO 1955 (%1/%2)").arg(m_storyProgress).arg(storyTarget());
        if (beat == 1)
            return tr("CHANGE YEARS ANYTIME: SHOOT THE RIGHT 'WARP' RAMP!");
        return tr("RIP TOP ARCH LOOPS (BOTH WAYS!) TO SURGE TO 88 MPH!");
    case 2:
        if (beat == 0)
            return tr("1955 LOU'S CAFE! FIND YOUR PARENTS & POWER THE FLUX (%1/%2)").arg(m_storyProgress).arg(storyTarget());
        if (beat == 1)
            return tr("RECHARGE THE CORE BEFORE GEORGE MISSES LORRAINE!");
        return tr("SWITCH ERAS (1985/1955/2085) VIA THE RIGHT 'WARP' RAMP!");
    case 3:
        if (beat == 0)
            return tr("BIFF'S GANG CHASE! OUTRUN THEM AROUND TOWN SQUARE (%1/%2)").arg(m_storyProgress).arg(storyTarget());
        if (beat == 1)
            return tr("WIN THE HOVERBOARD CHASE TO EARN AN EXTRA BALL!");
        return tr("CHAIN ORBIT -> CYBER RAMP -> WARP FOR +250K & +1X TABLE!");
    case 4:
        if (beat == 0)
            return tr("ENCHANTMENT DANCE! HELP YOUR PARENTS KISS TO SAVE 1985 (%1/%2)").arg(m_storyProgress).arg(storyTarget());
        if (beat == 1)
            return tr("PLAY JOHNNY B. GOODE! NAIL UPPER-FLIPPER CYBER RAMP SHOTS!");
        return tr("FINISH THE DANCE TO UNLOCK THE 10:04 PM CLOCK TOWER!");
    case 5:
        if (!m_multiballActive) {
            if (beat == 0)
                return tr("10:04 PM STORM! SHOOT UPPER-LEFT CLOCK LOCK FOR MULTIBALL!");
            if (beat == 1)
                return tr("WE NEED 1.21 GIGAWATTS TO BLAST HOME TO 2085!");
            return tr("LOCK THE CLOCK TOWER TO UNLEASH 3-BALL LIGHTNING STORM!");
        }
        return tr("1.21 GW MULTIBALL! RIP RAMPS & LOOPS FOR JACKPOTS (%1/%2)").arg(m_storyProgress).arg(storyTarget());
    default:
        return storyObjective().toUpper();
    }
}

QString Backend::scientistBriefingLine2() const {
    const int beat = std::max(0, m_labVisits - 1) % 3;
    switch (m_storyChapter) {
    case 1:
        if (beat == 0)
            return tr("SHOOT LEFT ORBIT, CYBER RAMP, OR RIGHT 'WARP' PORTAL!");
        if (beat == 1)
            return tr("WARP CYCLES 1985 -> 1955 -> 2085 & FEEDS UPPER FLIPPER!");
        return tr("CLOCKWISE LOOPS FEED UPPER FLIPPER • REVERSE HITS F-L-X!");
    case 2:
        if (beat == 0)
            return tr("SMASH 1-9-5 LEFT TARGETS + UPPER TESLA BUMPERS!");
        if (beat == 1)
            return tr("CLEAR 1-9-5 TO RELIGHT KICKBACK • TOP LOOPS FUEL BUMPERS!");
        return tr("HIT G-P-U UPPER TARGETS & F-L-X LANES FOR 8X BONUS!");
    case 3:
        if (beat == 0)
            return tr("HIT RIGHT BULLY TARGETS OR RIP LEFT/RIGHT TOP ORBITS!");
        if (beat == 1)
            return tr("BOTH TOP-ARCH DIRECTIONS SCORE BIG & ADVANCE THE CHASE!");
        return tr("SHOOT RIGHT 'WARP' RAMP TO JUMP BETWEEN 1985, 1955 & 2085!");
    case 4:
        if (beat == 0)
            return tr("SHOOT WARP RAMP -> UPPER FLIPPER -> CYBERTRUCK RAMP!");
        if (beat == 1)
            return tr("CLOCKWISE TOP LOOPS ALSO FEED THE UPPER FLIPPER CLEANLY!");
        return tr("NEED ANOTHER ERA? SHOOT RIGHT 'WARP' RAMP ANYTIME!");
    case 5:
        if (!m_multiballActive)
            return tr("AIM UPPER-RIGHT FLIPPER THROUGH SPINNER INTO CLOCK LOCK!");
        return tr("CYBER RAMP, WARP PORTAL & TOP LOOPS SCORE 500K-750K!");
    default:
        return tr("REACH 88 MPH TO ENGAGE THE FLUX CAPACITOR!");
    }
}

void Backend::startGame() {
    m_physics.resetTable();
    m_score = 0;
    m_ballBonus = 0;
    m_nextExtraBallScore = 1000000;
    m_ball = 1;
    m_extraBalls = 0;
    m_extraBallsEarned = 0;
    m_bonusMultiplier = 1;
    m_playfieldMultiplier = 1;
    m_comboCount = 0;
    m_comboTimer = 0.0;
    m_speedMph = 0.0;
    m_hit88Announced = false;

    m_storyChapter = 1;
    m_storyLoop = 1;
    m_storyProgress = 0;
    m_timeEra = "1985";
    m_eraWarpTimer = 0.0;
    m_chapter2DropCount = 0;
    m_chapter2BumperCount = 0;
    m_multiballActive = false;
    m_clockTowerLocked = false;
    m_multiballPendingSpawns = 0;
    m_multiballReleaseTimer = 0.0;

    m_tilted = false;
    m_tiltWarnings = 0;
    m_tiltCooldown = 0.0;
    m_nudgeCooldown = 0.0;
    m_ballSaveTimer = 0.0;
    m_skillShotTimer = 0.0;
    m_nextBallDelay = 0.0;
    m_labVisits = 0;
    m_lastLabBonus = 0;
    m_labPerkText.clear();
    m_gpuClearCount = 0;
    m_upperShotTimer = 0.0;
    m_upperLoopStreak = 0;
    m_miniMultiballUsedThisBall = false;
    m_hurryUpTimer = 0.0;
    m_hurryUpValue = 0;
    m_hurryUpTarget = 0;
    m_lightningFlash = 0.0;
    m_timeJumpFlash = 0.0;
    m_orbitStreak = 0;
    m_cyberRampStreak = 0;
    m_portalRampStreak = 0;
    m_sequenceStep = 0;
    m_sequencesCompleted = 0;
    m_miniMultiballUsedThisBall = false;
    m_sequenceTimer = 0.0;
    m_lastShotMph = 0;
    m_lastSpeedBonus = 0;
    m_lastSpeedChannel = -1;
    m_speedArrowTimer = 0.0;
    m_dmdClip.clear();
    m_dmdTitle.clear();
    m_dmdSubtitle.clear();
    m_dmdTimer = 0.0;
    m_dmdDuration = 3.0;

    m_gameState = "playing";
    m_physics.spawnBallInPlunger();
    m_audio.setMusicMode(MusicMode::Playing);
    showBanner(tr("TO THE FUTURE"), tr("Hold Space to launch — aim for F-L-X Skill Shot"), 2.8);
    logTelemetryLine(QStringLiteral(R"({"t":%1,"ev":"start"})").arg(m_telemetryTime, 0, 'f', 3), true);

    emit stateChanged();
    emit hudChanged();
    emit frameUpdated();
}

void Backend::togglePause() {
    if (m_gameState == "playing") {
        m_gameState = "paused";
        m_physics.setLeftFlipper(false);
        m_physics.setRightFlipper(false);
        m_physics.setPlungerHeld(false);
        m_audio.setMusicMode(MusicMode::Idle);
        emit stateChanged();
    } else if (m_gameState == "paused") {
        m_gameState = "playing";
        m_frameClock.restart();
        m_audio.setMusicMode(m_multiballActive ? MusicMode::Multiball : MusicMode::Playing);
        emit stateChanged();
    }
}

bool Backend::releaseDocLab(bool rightChoice) {
    if (!m_physics.isScientistMeetingActive())
        return false;
    if (!m_physics.releaseScientistMeeting())
        return false;
    // Grant a brief 2.5s Lab Shield on exit so visiting Doc's Lab is always safe!
    m_ballSaveTimer = std::max(m_ballSaveTimer, 2.5);
    if (rightChoice) {
        // Right Flipper: Tactical Boost — spots a Ch.2/Ch.3 target AND triggers an 88 MPH Hurry-Up!
        if (m_storyChapter == 2 && m_chapter2DropCount < 3) {
            spotDropTargetForStory();
        } else if (m_storyChapter == 3) {
            advanceStoryProgress(1);
        }
        startHurryUp();
        showBanner(tr("DOC'S TACTICAL BOOST!"),
                   tr("Hurry-Up Lit + Lab Shield!"), 2.2);
    } else {
        // Left Flipper: Defensive Safe Perk — relight Kickback or +1x Bonus Multiplier!
        if (!m_physics.kickbackLit()) {
            m_physics.setKickbackLit(true);
            showBanner(tr("DOC'S SAFE PERK!"), tr("Left Kickback Lit + Lab Shield"), 2.0);
        } else if (m_bonusMultiplier < 8) {
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            showBanner(tr("DOC'S SAFE PERK!"), tr("%1x Bonus Multiplier + Lab Shield").arg(m_bonusMultiplier), 2.0);
        }
    }
    m_audio.playSfx(SoundEffect::Launch, 0.72f, rightChoice ? 1.22f : 1.10f);
    m_gamepad.rumble(0.28f, 0.45f, 80);
    logTelemetryInput("doc_release", rightChoice ? 2.0 : 1.0);
    emit hudChanged();
    return true;
}

void Backend::setLeftFlipper(bool pressed) {
    if (m_gameState != "playing")
        return;
    if (pressed && !m_leftHeld && scientistMeetingActive())
        releaseDocLab(false);
    if (pressed != m_leftHeld) {
        m_leftHeld = pressed;
        logTelemetryInput("L_flip", pressed ? 1.0 : 0.0);
        if (!m_tilted)
            m_audio.playSfx(pressed ? SoundEffect::FlipperUp : SoundEffect::FlipperDown, pressed ? 0.72f : 0.35f, 0.98f);
    }
    m_physics.setLeftFlipper(pressed);
    if (pressed && m_frameClock.elapsed() >= 2) {
        // Zero-wait flipper response without triggering back-to-back micro-stutters on rapid taps.
        const double elapsed = static_cast<double>(m_frameClock.restart()) / 1000.0;
        stepSimulation(elapsed);
    }
}

void Backend::setRightFlipper(bool pressed) {
    if (m_gameState != "playing")
        return;
    if (pressed && !m_rightHeld && scientistMeetingActive())
        releaseDocLab(true);
    if (pressed != m_rightHeld) {
        m_rightHeld = pressed;
        logTelemetryInput("R_flip", pressed ? 1.0 : 0.0);
        if (!m_tilted)
            m_audio.playSfx(pressed ? SoundEffect::FlipperUp : SoundEffect::FlipperDown, pressed ? 0.75f : 0.35f, 1.04f);
    }
    m_physics.setRightFlipper(pressed);
    if (pressed && m_frameClock.elapsed() >= 2) {
        const double elapsed = static_cast<double>(m_frameClock.restart()) / 1000.0;
        stepSimulation(elapsed);
    }
}

void Backend::setPlungerHeld(bool held) {
    if (m_gameState != "playing")
        return;
    logTelemetryInput("plunger", held ? 1.0 : m_physics.plungerPull());
    m_physics.setPlungerHeld(held);
}

void Backend::nudgeLeft() { applyNudge(-1.0, -0.35); }
void Backend::nudgeRight() { applyNudge(1.0, -0.35); }
void Backend::nudgeUp() { applyNudge(0.0, -1.0); }
void Backend::nudgeDirection(double dx, double dy) { applyNudge(dx, dy); }

void Backend::applyNudge(double dx, double dy) {
    if (m_gameState != "playing" || m_tilted || m_nudgeCooldown > 0.0)
        return;

    m_nudgeCooldown = 0.25;
    logTelemetryInput("nudge", dx);
    m_physics.nudge(dx, dy);
    m_tiltWarnings++;
    m_tiltCooldown = 7.5;

    if (m_tiltWarnings == 1) {
        m_audio.playSfx(SoundEffect::Slingshot, 0.45f, 0.7f);
        m_gamepad.rumble(0.45f, 0.25f, 95);
        showBanner(tr("NUDGE"), tr("Careful with the Flux Capacitor!"), 1.2);
    } else if (m_tiltWarnings == 2) {
        m_audio.playSfx(SoundEffect::Tilt, 0.65f, 1.15f);
        m_gamepad.rumble(0.70f, 0.40f, 160);
        showBanner(tr("DANGER — TILT WARNING"), tr("One more bump will lock the flippers"), 1.6);
    } else {
        m_tilted = true;
        m_physics.setFlippersDisabled(true);
        m_ballBonus = 0;
        m_audio.playSfx(SoundEffect::Tilt, 0.95f, 0.95f);
        m_gamepad.rumble(0.95f, 0.25f, 380);
        showBanner(tr("TILT!"), tr("Flippers offline — bonus forfeited"), 2.6);
        triggerDmdClip("tilt", tr("TILT!"), tr("FLIPPERS OFFLINE"), 2.6);
    }
    emit hudChanged();
}

void Backend::submitHighScore(const QString &initials) {
    if (m_gameState != "initials")
        return;
    m_highScores.record(initials, m_score, m_storyLoop, m_storyChapter);
    m_gameState = "gameover";
    emit highScoresChanged();
    emit hudChanged();
    emit stateChanged();
}

void Backend::skipHighScore() {
    if (m_gameState != "initials")
        return;
    m_gameState = "gameover";
    emit stateChanged();
}

void Backend::returnToTitle() {
    m_physics.resetTable();
    m_gameState = "attract";
    m_multiballActive = false;
    m_dmdTimer = 0.0;
    m_dmdClip.clear();
    m_audio.setMusicMode(MusicMode::Idle);
    emit stateChanged();
    emit hudChanged();
    emit frameUpdated();
}

void Backend::toggleSfxMute() {
    m_audio.setSfxMuted(!m_audio.sfxMuted());
    emit audioChanged();
}

void Backend::toggleMusicMute() {
    m_audio.setMusicMuted(!m_audio.musicMuted());
    emit audioChanged();
}

void Backend::toggleRumble() {
    m_gamepad.setRumbleEnabled(!m_gamepad.rumbleEnabled());
    if (m_gamepad.rumbleEnabled())
        m_gamepad.rumble(0.35f, 0.45f, 90);
    emit gamepadChanged();
}

void Backend::toggleView3D() {
    m_view3D = !m_view3D;
    emit viewChanged();
    emit frameUpdated();
}

void Backend::setWindowActive(bool active) {
    if (m_windowActive == active)
        return;
    m_windowActive = active;
    // Silence and suspend audio immediately when switching to another workspace,
    // and pause rendering ticks so the app consumes zero CPU in the background.
    m_audio.setSuspended(!active);
    if (!active) {
        m_physics.setLeftFlipper(false);
        m_physics.setRightFlipper(false);
        m_physics.setPlungerHeld(false);
        m_leftHeld = false;
        m_rightHeld = false;
        m_loopTimer.stop();
    } else {
        m_frameClock.restart();
        m_loopTimer.start();
        emit frameUpdated();
    }
}

void Backend::reloadCustomAudio() {
    m_audio.reloadCustomAudio();
    emit audioChanged();
}

void Backend::ensureCustomAudioFolder() {
    QDir().mkpath(m_audio.customAudioDir());
    m_audio.reloadCustomAudio();
    emit audioChanged();
}

void Backend::refreshTranslations() {
    emit hudChanged();
    emit bannerChanged();
}

bool Backend::grantExtraBall() {
    // Arcade-accurate cap: at most 3 extra balls earned per game and 2 stacked,
    // preventing runaway extra-ball loops on high-scoring multiball runs.
    static constexpr int MaxExtraBallsPerGame = 3;
    static constexpr int MaxStackedExtraBalls = 2;
    if (m_extraBallsEarned >= MaxExtraBallsPerGame || m_extraBalls >= MaxStackedExtraBalls)
        return false;
    m_extraBalls++;
    m_extraBallsEarned++;
    return true;
}

void Backend::celebrateExtraBall(const QString &reason) {
    // Unmistakable arcade BIG BANG celebration whenever an Extra Ball is earned!
    m_lightningFlash = 1.0;
    m_timeJumpFlash = 1.0;
    m_audio.playSfx(SoundEffect::Lightning, 0.95f, 1.08f);
    m_audio.playSfx(SoundEffect::ChapterComplete, 1.0f, 1.18f);
    m_gamepad.rumble(1.0f, 1.0f, 480);
    const QString readyTxt = (m_extraBalls > 1)
                                 ? tr("%1 • %2 Extra Balls Ready!").arg(reason).arg(m_extraBalls)
                                 : tr("%1 • Shoot Again After Drain!").arg(reason);
    showBanner(tr("★ EXTRA BALL! ★"), readyTxt, 3.8);
    triggerDmdClip("extraball", tr("★ EXTRA BALL! ★"), tr("SHOOT AGAIN • %1").arg(reason.toUpper()), 4.4);
    emit hudChanged();
}

void Backend::awardPoints(long long basePoints, bool applyPlayfieldMult) {
    if (m_tilted)
        return;
    const int mult = applyPlayfieldMult ? std::max(1, m_playfieldMultiplier) : 1;
    const long long delta = basePoints * mult;
    m_score += delta;
    // Keep end-of-ball bonus rewarding (~15-20% of score) without overshadowing active play!
    m_ballBonus = std::min(750000LL, m_ballBonus + std::max(200LL, basePoints / 12));

    if (m_score >= m_nextExtraBallScore) {
        // Advance past the current score exponentially so one huge jackpot
        // can never re-trigger extra balls on every subsequent bumper hit.
        while (m_score >= m_nextExtraBallScore)
            m_nextExtraBallScore *= 2;
        if (grantExtraBall())
            celebrateExtraBall(tr("Score Milestone"));
    }
}

void Backend::showBanner(const QString &title, const QString &subtitle, double seconds) {
    // Never let routine shot/speed banners immediately clobber an active Extra Ball celebration!
    if (m_bannerTimer > 1.2 && m_bannerTitle.contains("EXTRA BALL") &&
        !title.contains("EXTRA BALL") && !title.contains("TILT") && !title.contains("GAME OVER")) {
        return;
    }
    m_bannerTitle = title;
    m_bannerSubtitle = subtitle;
    m_bannerTimer = seconds;
    emit bannerChanged();
}

void Backend::triggerDmdClip(const QString &clip, const QString &title, const QString &subtitle, double seconds) {
    // Protect the BIG BANG Extra Ball DMD cutscene from being overwritten on the same tick
    // by routine ramp/speed/overdrive/sequence clips!
    if (m_dmdClip == "extraball" && m_dmdTimer > 1.0 && clip != "extraball" && clip != "tilt")
        return;
    m_dmdClip = clip;
    m_dmdTitle = title;
    m_dmdSubtitle = subtitle;
    m_dmdDuration = std::max(0.5, seconds);
    m_dmdTimer = m_dmdDuration;
}

void Backend::boostSpeed(double deltaMph) {
    // 1985 Present Era supercharges 88 MPH buildup by +35%!
    const double scaled = (m_timeEra == "1985") ? (deltaMph * 1.35) : deltaMph;
    m_speedMph = qBound(0.0, m_speedMph + scaled, 88.0);
    if (m_speedMph >= 87.5 && !m_hit88Announced) {
        m_hit88Announced = true;
        m_timeJumpFlash = 1.0;
        awardPoints(50000);
        startHurryUp();
        m_audio.playSfx(SoundEffect::Lightning, 0.9f);
        m_gamepad.rumble(0.85f, 0.90f, 340);
        const QString tgt = (m_hurryUpTarget == 0) ? tr("CYBER RAMP") : tr("CLOCK LOCK");
        showBanner(tr("88 MPH — LIGHTNING HURRY-UP!"), tr("Shoot %1 for up to 1,000,000!").arg(tgt), 2.4);
        triggerDmdClip("launch", tr("88 MPH HURRY-UP!"), tr("SHOOT %1 NOW!").arg(tgt), 2.8);
    }
}

void Backend::startHurryUp() {
    m_hurryUpTimer = 12.0;
    m_hurryUpValue = 1000000LL * m_storyLoop;
    m_hurryUpTarget = 1 - m_hurryUpTarget;
}

bool Backend::collectHurryUp(int targetId) {
    if (m_hurryUpTimer <= 0.0 || m_hurryUpTarget != targetId)
        return false;
    const long long pts = std::max(200000LL, m_hurryUpValue);
    m_hurryUpTimer = 0.0;
    m_hurryUpValue = 0;
    awardPoints(pts, false);
    m_lightningFlash = 0.95;
    m_timeJumpFlash = 0.85;
    m_audio.playSfx(SoundEffect::Lightning, 0.95f);
    m_gamepad.rumble(0.95f, 1.0f, 340);
    const QString ptsStr = QLocale().toString(static_cast<qlonglong>(pts));
    showBanner(tr("HURRY-UP COLLECTED!"), tr("+%1 Lightning Bonus!").arg(ptsStr), 2.5);
    triggerDmdClip("jackpot", tr("HURRY-UP!"), tr("+%1 COLLECTED!").arg(ptsStr), 2.8);
    return true;
}

void Backend::spotDropTargetForStory() {
    m_physics.spotNextDropTarget();
    if (m_storyChapter == 2 && m_chapter2DropCount < 3) {
        m_chapter2DropCount++;
        advanceStoryProgress(1);
    }
}

void Backend::startMiniMultiball(const QString &reason) {
    if (m_multiballActive || m_miniMultiballUsedThisBall || m_physics.balls().size() >= 2)
        return;
    m_miniMultiballUsedThisBall = true;
    m_multiballActive = true;
    m_ballSaveTimer = std::max(m_ballSaveTimer, 8.0);
    m_lightningFlash = 0.90;
    m_multiballPendingSpawns = 1;
    m_multiballReleaseTimer = 0.45;
    m_audio.setMusicMode(MusicMode::Multiball);
    m_audio.playSfx(SoundEffect::Lightning, 0.95f);
    m_gamepad.rumble(0.90f, 0.95f, 360);
    showBanner(tr("FLUX OVERDRIVE 2-BALL!"), reason, 3.0);
    triggerDmdClip("multiball", tr("2-BALL OVERDRIVE!"), reason.toUpper(), 3.2);
}

void Backend::recordSpeedShot(int channelId, int shotMph, long long speedBonus) {
    m_lastShotMph = shotMph;
    m_lastSpeedBonus = speedBonus;
    m_lastSpeedChannel = channelId;
    m_speedArrowTimer = 2.6;
}

bool Backend::advanceSequence(int channelId, int shotMph) {
    // 3-Step Time Circuit Sequence: 0 (Left Orbit) -> 1 (Cybertruck Ramp) -> 2 (Time Portal Ramp)
    if (channelId == m_sequenceStep) {
        m_sequenceStep++;
        if (m_sequenceStep >= 3) {
            m_sequenceStep = 0;
            m_sequenceTimer = 0.0;
            m_sequencesCompleted++;
            const long long seqBonus = 250000LL * m_storyLoop;
            awardPoints(seqBonus, false);
            m_playfieldMultiplier = std::min(6, m_playfieldMultiplier + 1);
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            m_timeJumpFlash = 1.0;
            m_lightningFlash = 0.85;
            m_audio.playSfx(SoundEffect::ChapterComplete, 1.0f, 1.12f);
            m_gamepad.rumble(0.95f, 1.0f, 360);
            const bool triggerOverdrive =
                (m_sequencesCompleted % 2 == 0) && !m_miniMultiballUsedThisBall && !m_multiballActive;
            if (triggerOverdrive) {
                showBanner(tr("TIME SEQUENCE x2 • %1 MPH!").arg(shotMph),
                           tr("+%1 • %2x TABLE • 2-BALL OVERDRIVE!").arg(seqBonus).arg(m_playfieldMultiplier),
                           3.0);
                triggerDmdClip("sequence", tr("SEQUENCE x2 LOCKED!"),
                               tr("+%1 • 2-BALL OVERDRIVE!").arg(seqBonus), 3.4);
                startMiniMultiball(tr("Double Time Sequence Complete!"));
            } else {
                const QString nextHint = m_miniMultiballUsedThisBall
                                             ? tr("+%1 • %2x Table Multiplier!").arg(seqBonus).arg(m_playfieldMultiplier)
                                             : tr("+%1 • %2x Table • 1 More Seq for 2-Ball!").arg(seqBonus).arg(m_playfieldMultiplier);
                showBanner(tr("TIME SEQUENCE COMPLETE • %1 MPH!").arg(shotMph), nextHint, 2.8);
                triggerDmdClip("sequence", tr("SEQUENCE LOCKED!"),
                               tr("+%1 • %2X TABLE!").arg(seqBonus).arg(m_playfieldMultiplier), 3.0);
            }
            return true;
        }
        m_sequenceTimer = 18.0;
        triggerDmdClip("sequence",
                       m_sequenceStep == 1 ? tr("SEQ 1/3 • ORBIT") : tr("SEQ 2/3 • CYBER"),
                       m_sequenceStep == 1 ? tr("NEXT: CYBER RAMP") : tr("NEXT: TIME PORTAL!"), 2.4);
    } else if (channelId == 0 && m_sequenceStep > 0) {
        // Restarting from Left Orbit cleanly arms Step 1 -> Cybertruck Ramp.
        m_sequenceStep = 1;
        m_sequenceTimer = 18.0;
    }
    return false;
}

void Backend::advanceStoryProgress(int amount) {
    m_storyProgress += amount;
    if (m_storyProgress >= storyTarget())
        completeCurrentChapter();
}

void Backend::completeCurrentChapter() {
    m_timeJumpFlash = 1.0;
    m_audio.playSfx(SoundEffect::ChapterComplete, 0.95f);
    m_gamepad.rumble(0.75f, 0.85f, 300);

    switch (m_storyChapter) {
    case 1:
        awardPoints(100000, false);
        m_storyChapter = 2;
        m_storyProgress = 0;
        m_timeEra = "1955";
        m_chapter2DropCount = 0;
        m_chapter2BumperCount = 0;
        showBanner(tr("TIME JUMP TO 1955!"), tr("Chapter 1 Complete • +100,000"), 3.0);
        triggerDmdClip("chapter", tr("ARRIVED: 1955!"), tr("CH.1 COMPLETE • +100,000"), 3.4);
        break;
    case 2:
        awardPoints(150000, false);
        m_playfieldMultiplier = std::min(6, m_storyLoop + 1);
        m_storyChapter = 3;
        m_storyProgress = 0;
        showBanner(tr("FLUX RECHARGED • %1x PLAYFIELD").arg(m_playfieldMultiplier),
                   tr("Chapter 2 Complete • +150,000"), 3.0);
        triggerDmdClip("chapter", tr("FLUX RECHARGED!"), tr("%1x PLAYFIELD • +150,000").arg(m_playfieldMultiplier), 3.4);
        break;
    case 3:
        awardPoints(200000, false);
        m_physics.setKickbackLit(true);
        m_storyChapter = 4;
        m_storyProgress = 0;
        if (grantExtraBall()) {
            celebrateExtraBall(tr("Hover Chase Won • +200,000"));
        } else {
            m_score += 100000;
            showBanner(tr("BULLY DODGED • +100,000!"), tr("Chapter 3 Complete • Max Extra Balls"), 3.0);
            triggerDmdClip("chapter", tr("HOVER CHASE WON!"), tr("+300,000 BONUS"), 3.4);
        }
        break;
    case 4:
        awardPoints(250000, false);
        m_storyChapter = 5;
        m_storyProgress = 0;
        m_clockTowerLocked = false;
        showBanner(tr("CLOCK TOWER LOCK OPEN!"), tr("Shoot Clock Tower Saucer for 1.21 GW Multiball"), 3.2);
        triggerDmdClip("chapter", tr("CLOCK TOWER OPEN!"), tr("SHOOT LOCK FOR MULTIBALL"), 3.6);
        break;
    case 5: {
        const long long superJackpot = 1500000LL * m_storyLoop;
        awardPoints(superJackpot, false);
        m_storyLoop++;
        m_storyChapter = 1;
        m_storyProgress = 0;
        m_timeEra = "2085";
        m_eraWarpTimer = 18.0;
        m_playfieldMultiplier = std::min(6, m_storyLoop);
        m_lightningFlash = 1.0;
        m_audio.playSfx(SoundEffect::Lightning, 1.0f);
        showBanner(tr("BACK TO THE FUTURE — 2085!"),
                   tr("Loop %1 • +%2 Super Jackpot").arg(m_storyLoop).arg(superJackpot), 3.6);
        triggerDmdClip("multiball", tr("FUTURE 2085!"), tr("+%1 SUPER JACKPOT").arg(superJackpot), 3.8);
        break;
    }
    }
    logTelemetryLine(QStringLiteral(R"({"t":%1,"ev":"chapter","ch":%2,"loop":%3,"era":"%4","score":%5})")
                         .arg(m_telemetryTime, 0, 'f', 3)
                         .arg(m_storyChapter)
                         .arg(m_storyLoop)
                         .arg(m_timeEra)
                         .arg(m_score),
                     true);
}

void Backend::startClockTowerMultiball() {
    m_multiballActive = true;
    m_clockTowerLocked = true;
    m_ballSaveTimer = 12.0;
    m_lightningFlash = 1.0;
    m_multiballPendingSpawns = std::max(0, 3 - static_cast<int>(m_physics.balls().size()));
    m_multiballReleaseTimer = 0.55;
    m_audio.setMusicMode(MusicMode::Multiball);
    m_audio.playSfx(SoundEffect::Lightning, 1.0f);
    m_gamepad.rumble(1.0f, 1.0f, 450);
    showBanner(tr("1.21 GIGAWATTS MULTIBALL!"), tr("Shoot Cybertruck Ramp & Orbit for Jackpots!"), 3.4);
    triggerDmdClip("multiball", tr("1.21 GW MULTIBALL!"), tr("3-BALL STORM UNLEASHED!"), 3.8);
}

void Backend::handlePhysicsEvent(const PhysicsEvent &ev) {
    if (m_gameState != "playing")
        return;

    switch (ev.type) {
    case PhysicsEventType::PlungerStrike:
        m_audio.playSfx(SoundEffect::Launch, static_cast<float>(0.55 + 0.40 * ev.speed));
        m_gamepad.rumble(static_cast<float>(0.25 + 0.55 * ev.speed), 0.45f, 110);
        break;

    case PhysicsEventType::BallLaunched:
        m_ballSaveTimer = 10.0;
        m_skillShotTimer = 4.0;
        boostSpeed(18.0);
        triggerDmdClip("launch", tr("LAUNCH!"), tr("AIM FOR F-L-X SKILL SHOT"), 2.3);
        break;

    case PhysicsEventType::BumperHit: {
        const long long pts = (m_timeEra == "1955") ? 15000LL : 7500LL; // 1955 Past: 2x Bumper Frenzy!
        awardPoints(pts);
        boostSpeed(3.0);
        m_audio.playSfx(SoundEffect::Bumper, 0.8f, 0.92f + 0.08f * ev.elementId);
        m_gamepad.rumble(0.42f, 0.72f, 75);
        if (m_storyChapter == 2 && m_chapter2BumperCount < 8) {
            m_chapter2BumperCount++;
            advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::SlingshotHit:
        awardPoints(3500);
        boostSpeed(2.0);
        m_audio.playSfx(SoundEffect::Slingshot, 0.72f, ev.elementId == 0 ? 0.96f : 1.05f);
        m_gamepad.rumble(0.32f, 0.55f, 55);
        break;

    case PhysicsEventType::RolloverHit: {
        m_audio.playSfx(SoundEffect::Rollover, 0.78f, 0.9f + 0.14f * ev.elementId);
        if (m_skillShotTimer > 0.0) {
            m_skillShotTimer = 0.0;
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            awardPoints(35000);
            showBanner(tr("SKILL SHOT!"), tr("+35,000 • %1x Bonus Multiplier").arg(m_bonusMultiplier), 2.0);
            triggerDmdClip("skillshot", tr("SKILL SHOT!"), tr("+35,000 • %1x BONUS").arg(m_bonusMultiplier), 2.5);
        } else {
            awardPoints(8000);
        }

        const auto &lanes = m_physics.rollovers();
        const bool allLit = std::all_of(lanes.begin(), lanes.end(), [](const RolloverLane &r) { return r.lit; });
        if (allLit) {
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            awardPoints(35000);
            m_physics.resetRollovers();
            m_audio.playSfx(SoundEffect::ChapterComplete, 0.7f, 1.15f);
            if (m_timeEra == "1955") {
                spotDropTargetForStory();
                showBanner(tr("1955 F-L-X • %1x BONUS + SPOT 1-9-5!").arg(m_bonusMultiplier), tr("+35,000 Bonus"), 2.2);
            } else {
                showBanner(tr("F-L-X COMPLETE • %1x BONUS").arg(m_bonusMultiplier), tr("+35,000 Bonus"), 2.0);
            }
        }
        break;
    }

    case PhysicsEventType::DropTargetHit: {
        const bool fromUpper = (m_upperShotTimer > 0.0);
        const long long base = (m_timeEra == "1955") ? 36000LL : 18000LL; // 1955 Past: 2x 1-9-5!
        const long long upperBonus = fromUpper ? ((m_timeEra == "2085") ? 120000LL : 60000LL) : 0LL;
        awardPoints(base + upperBonus);
        boostSpeed(6.0);
        m_audio.playSfx(SoundEffect::DropTarget, 0.85f, 0.95f + 0.07f * ev.elementId);
        m_gamepad.rumble(0.30f, 0.52f, 60);
        if (fromUpper) {
            m_upperShotTimer = 0.0;
            showBanner(tr("UPPER-FLIPPER 1-9-5 SNIPE!"), tr("+%1 Cross-Table Shot!").arg(base + upperBonus), 1.8);
        }
        if (m_storyChapter == 2 && m_chapter2DropCount < 3) {
            m_chapter2DropCount++;
            advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::DropBankCleared: {
        const long long pts = (m_timeEra == "1955") ? 120000LL : 60000LL;
        awardPoints(pts);
        m_audio.playSfx(SoundEffect::ChapterComplete, 0.75f, 1.05f);
        m_gamepad.rumble(0.55f, 0.70f, 160);
        showBanner(tr("1-9-5 FLUX COILS CLEARED!"), tr("+%1 • Left Kickback Lit").arg(pts), 2.2);
        break;
    }

    case PhysicsEventType::StandupTargetHit:
        awardPoints(20000);
        boostSpeed(6.0);
        m_audio.playSfx(SoundEffect::DropTarget, 0.8f, 1.18f);
        m_gamepad.rumble(0.28f, 0.48f, 55);
        if (m_storyChapter == 3)
            advanceStoryProgress(1);
        break;

    case PhysicsEventType::UpperSectorTargetHit: {
        const bool fromUpper = (m_upperShotTimer > 0.0);
        const long long pts = (m_timeEra == "2085" ? 50000LL : 25000LL) + (fromUpper ? 40000LL : 0LL);
        awardPoints(pts);
        boostSpeed(7.0);
        m_audio.playSfx(SoundEffect::Rollover, 0.85f, 1.0f + 0.12f * (ev.elementId - 2));
        m_gamepad.rumble(0.32f, 0.58f, 60);
        break;
    }

    case PhysicsEventType::UpperSectorCleared: {
        m_gpuClearCount++;
        m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
        const long long pts = (m_timeEra == "2085") ? 150000LL : 75000LL;
        awardPoints(pts);
        boostSpeed(18.0);
        m_timeJumpFlash = 0.65;
        m_audio.playSfx(SoundEffect::ChapterComplete, 0.88f, 1.12f);
        m_gamepad.rumble(0.65f, 0.82f, 200);
        if (m_storyChapter == 2 && m_chapter2DropCount < 3)
            spotDropTargetForStory();
        else if (m_storyChapter == 4)
            advanceStoryProgress(1);
        if (m_gpuClearCount % 2 == 0) {
            m_playfieldMultiplier = std::min(6, m_playfieldMultiplier + 1);
            const long long superBonus = 150000LL * m_storyLoop;
            awardPoints(superBonus, false);
            showBanner(tr("G-P-U SUPER OVERCLOCK!"),
                       tr("+%1 • %2x Playfield Multiplier!").arg(pts + superBonus).arg(m_playfieldMultiplier), 2.5);
            triggerDmdClip("overdrive", tr("G-P-U OVERCLOCK!"),
                           tr("+%1 • %2X PLAYFIELD!").arg(pts + superBonus).arg(m_playfieldMultiplier), 2.8);
        } else {
            showBanner(tr("G-P-U TIME CORE CLEARED!"),
                       tr("+%1 • %2x Bonus Multiplier").arg(pts).arg(m_bonusMultiplier), 2.2);
        }
        break;
    }

    case PhysicsEventType::SpinnerTick:
        awardPoints(m_timeEra == "2085" ? 10000LL : 5000LL); // 2085 Future: 2x Spinner Overclock!
        boostSpeed(1.5);
        m_audio.playSfx(SoundEffect::Rollover, 0.40f,
                        qBound(0.9f, 1.0f + static_cast<float>(ev.speed) * 0.012f, 1.85f));
        m_gamepad.rumble(0.08f, 0.22f, 22);
        break;

    case PhysicsEventType::LeftOrbitPass: {
        m_comboCount = std::min(5, m_comboCount + 1);
        m_comboTimer = 6.0;
        const bool upperCrossLoop = (m_upperShotTimer > 0.0);
        m_upperShotTimer = 0.0;
        if (upperCrossLoop)
            m_upperLoopStreak = std::min(5, m_upperLoopStreak + 1);
        else
            m_upperLoopStreak = 0;
        const int shotMph = qBound(28, static_cast<int>(std::round(ev.speed * 0.095)), 99);
        const long long speedBonus = (shotMph >= 88) ? (shotMph * 1000LL) : (shotMph * 400LL);
        m_orbitStreak++;
        const bool overdrive = (m_orbitStreak >= 3);
        const int shownStreak = m_orbitStreak;
        if (overdrive)
            m_orbitStreak = 0;

        const long long eraMult = (m_timeEra == "1985") ? 2LL : 1LL; // 1985 Present: 2x Loops & Speed Trap!
        const long long upperPts = upperCrossLoop ? (100000LL * m_upperLoopStreak * (m_timeEra == "2085" ? 2LL : 1LL)) : 0LL;
        const long long basePts = (18000LL * m_comboCount + speedBonus) * eraMult + upperPts;
        const long long overdrivePts = overdrive ? (150000LL * m_storyLoop) : 0LL;
        awardPoints(basePts + overdrivePts);
        recordSpeedShot(0, shotMph, speedBonus);
        if (overdrive) {
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            m_timeJumpFlash = 0.85;
        }
        boostSpeed(20.0 + shotMph * 0.14);
        const bool seqCompleted = advanceSequence(0, shotMph);
        m_audio.playSfx(overdrive || upperCrossLoop ? SoundEffect::ChapterComplete : SoundEffect::RampShot,
                        overdrive || upperCrossLoop ? 0.92f : 0.75f, 0.92f + 0.08f * shownStreak);
        m_gamepad.rumble(overdrive ? 0.78f : 0.45f, overdrive ? 0.92f : 0.65f, overdrive ? 240 : 140);
        if (m_storyChapter == 5 && m_multiballActive && m_storyProgress < 3) {
            const long long jackpot = 500000LL * m_storyLoop;
            awardPoints(jackpot, false);
            m_lightningFlash = 0.85;
            m_audio.playSfx(SoundEffect::Lightning, 0.95f);
            m_gamepad.rumble(1.0f, 0.95f, 360);
            showBanner(tr("1.21 GW JACKPOT!"),
                       tr("+%1 • %2 MPH Orbit Strike").arg(jackpot + speedBonus).arg(shotMph), 2.3);
            triggerDmdClip("jackpot", tr("1.21 GW JACKPOT!"), tr("+%1 • %2 MPH").arg(jackpot + speedBonus).arg(shotMph), 2.8);
            advanceStoryProgress(1);
        } else if (upperCrossLoop && !seqCompleted) {
            showBanner(tr("UPPER CROSS-LOOP x%1 • %2 MPH!").arg(m_upperLoopStreak).arg(shotMph),
                       tr("+%1 • Feeds Right Back to Upper Flipper!").arg(basePts + overdrivePts), 2.2);
            triggerDmdClip("overdrive", tr("UPPER LOOP x%1!").arg(m_upperLoopStreak),
                           tr("+%1 • CHAIN IT AGAIN!").arg(basePts + overdrivePts), 2.5);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        } else if (overdrive && !seqCompleted) {
            showBanner(tr("ORBIT 3/3 OVERDRIVE • %1 MPH!").arg(shotMph),
                       tr("+%1 • %2x Bonus Multiplier").arg(basePts + overdrivePts).arg(m_bonusMultiplier), 2.3);
            triggerDmdClip("overdrive", tr("ORBIT OVERDRIVE!"), tr("+%1 • %2 MPH").arg(basePts + overdrivePts).arg(shotMph), 2.8);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        } else if (!seqCompleted) {
            showBanner(tr("ORBIT %1/3 • %2 MPH • SEQ 1/3").arg(shownStreak).arg(shotMph),
                       tr("+%1 (+%2 Speed) • Next: Cyber Ramp").arg(basePts).arg(speedBonus), 2.0);
            if (shotMph >= 88)
                triggerDmdClip("speed", tr("SPEED TRAP • %1 MPH!").arg(shotMph), tr("+%1 SPEED BONUS").arg(speedBonus), 2.4);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        } else if (m_storyChapter == 1 || m_storyChapter == 3) {
            advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::RightOrbitPass: {
        m_comboCount = std::min(5, m_comboCount + 1);
        m_comboTimer = 6.0;
        const int shotMph = qBound(28, static_cast<int>(std::round(ev.speed * 0.095)), 99);
        const long long speedBonus = (shotMph >= 88) ? (shotMph * 1000LL) : (shotMph * 400LL);
        const long long eraMult = (m_timeEra == "1985") ? 2LL : 1LL;
        const long long pts = (20000LL * m_comboCount + speedBonus) * eraMult;
        awardPoints(pts);
        boostSpeed(18.0 + shotMph * 0.12);
        m_audio.playSfx(SoundEffect::RampShot, 0.80f, 1.10f);
        m_gamepad.rumble(0.42f, 0.62f, 120);
        if (m_storyChapter == 5 && m_multiballActive && m_storyProgress < 3) {
            const long long jackpot = 500000LL * m_storyLoop;
            awardPoints(jackpot, false);
            m_lightningFlash = 0.85;
            m_audio.playSfx(SoundEffect::Lightning, 0.95f);
            m_gamepad.rumble(1.0f, 0.95f, 340);
            showBanner(tr("REVERSE ORBIT JACKPOT!"), tr("+%1 • %2 MPH").arg(jackpot + speedBonus).arg(shotMph), 2.3);
            triggerDmdClip("jackpot", tr("REVERSE JACKPOT!"), tr("+%1 • %2 MPH").arg(jackpot + speedBonus).arg(shotMph), 2.8);
            advanceStoryProgress(1);
        } else {
            showBanner(tr("REVERSE ORBIT • %1 MPH!").arg(shotMph),
                       tr("+%1 • Into F-L-X Bumper Mayhem!").arg(pts), 2.0);
            triggerDmdClip("speed", tr("REVERSE ORBIT • %1 MPH!").arg(shotMph), tr("+%1 • TO F-L-X!").arg(pts), 2.3);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::FullOrbitLoop: {
        m_comboCount = std::min(5, m_comboCount + 1);
        m_comboTimer = 6.5;
        const bool clockwise = (ev.elementId >= 0);
        const int shotMph = qBound(36, static_cast<int>(std::round(ev.speed * 0.105)), 99);
        const long long speedBonus = (shotMph >= 88) ? (shotMph * 1100LL) : (shotMph * 500LL);
        const long long eraMult = (m_timeEra == "1985") ? 2LL : 1LL; // 1985 Present: 2x Full Loops!
        const long long pts = (45000LL * m_comboCount + speedBonus) * eraMult;
        awardPoints(pts);
        m_timeJumpFlash = 0.65;
        boostSpeed(24.0 + shotMph * 0.15);
        m_audio.playSfx(SoundEffect::ChapterComplete, 0.88f, clockwise ? 1.08f : 1.18f);
        m_gamepad.rumble(0.70f, 0.88f, 200);
        if (m_storyChapter == 5 && m_multiballActive && m_storyProgress < 3) {
            const long long jackpot = 500000LL * m_storyLoop;
            awardPoints(jackpot, false);
            m_lightningFlash = 0.95;
            m_audio.playSfx(SoundEffect::Lightning, 1.0f);
            showBanner(tr("1.21 GW FULL LOOP JACKPOT!"),
                       tr("+%1 • %2 MPH Top Arch").arg(jackpot + pts).arg(shotMph), 2.5);
            triggerDmdClip("jackpot", tr("FULL LOOP JACKPOT!"), tr("+%1 • %2 MPH").arg(jackpot + pts).arg(shotMph), 2.9);
            advanceStoryProgress(1);
        } else {
            showBanner(clockwise ? tr("FULL TOP LOOP • %1 MPH!").arg(shotMph)
                                 : tr("REVERSE TOP LOOP • %1 MPH!").arg(shotMph),
                       clockwise ? tr("+%1 • Feeding Upper Flipper!").arg(pts)
                                 : tr("+%1 • Dropping into F-L-X!").arg(pts), 2.3);
            triggerDmdClip("overdrive",
                           clockwise ? tr("FULL ARCH LOOP • %1 MPH!").arg(shotMph)
                                     : tr("REVERSE LOOP • %1 MPH!").arg(shotMph),
                           clockwise ? tr("+%1 • UPPER FLIPPER READY!").arg(pts)
                                     : tr("+%1 • F-L-X MAYHEM!").arg(pts), 2.6);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::CybertruckRampShot: {
        m_comboCount = std::min(5, m_comboCount + 1);
        m_comboTimer = 6.5;
        const bool fromUpper = (m_upperShotTimer > 0.0);
        m_upperShotTimer = 0.0;
        const int shotMph = qBound(28, static_cast<int>(std::round(ev.speed * 0.095)), 99);
        const long long speedBonus = (shotMph >= 88) ? (shotMph * 1000LL) : (shotMph * 400LL);
        m_cyberRampStreak++;
        const bool overdrive = (m_cyberRampStreak >= 3);
        const int shownStreak = m_cyberRampStreak;
        if (overdrive)
            m_cyberRampStreak = 0;

        const long long eraMult = (m_timeEra == "2085") ? 2LL : 1LL; // 2085 Future: 2x Cyber Ramp & Upper Combos!
        const long long upperBonus = fromUpper ? (75000LL * eraMult) : 0LL;
        const long long basePts = (35000LL * m_comboCount + speedBonus) * eraMult + upperBonus;
        const long long overdrivePts = overdrive ? (150000LL * m_storyLoop) : 0LL;
        awardPoints(basePts + overdrivePts);
        recordSpeedShot(1, shotMph, speedBonus);
        if (overdrive) {
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            m_timeJumpFlash = 0.9;
        }
        const bool hurryCollected = collectHurryUp(0);
        boostSpeed(24.0 + shotMph * 0.16);
        const bool seqCompleted = advanceSequence(1, shotMph);
        m_audio.playSfx(overdrive ? SoundEffect::ChapterComplete : SoundEffect::RampShot,
                        0.95f, 0.96f + 0.08f * shownStreak);
        m_gamepad.rumble(overdrive ? 0.88f : 0.68f, overdrive ? 0.96f : 0.88f, overdrive ? 280 : 220);

        if (m_storyChapter == 5 && m_multiballActive && m_storyProgress < 3) {
            const long long jackpot = 500000LL * m_storyLoop;
            awardPoints(jackpot, false);
            m_lightningFlash = 1.0;
            m_audio.playSfx(SoundEffect::Lightning, 1.0f);
            m_gamepad.rumble(1.0f, 1.0f, 400);
            showBanner(tr("CYBERTRUCK JACKPOT!"),
                       tr("+%1 • %2 MPH Surge").arg(jackpot + speedBonus).arg(shotMph), 2.4);
            triggerDmdClip("jackpot", tr("CYBER JACKPOT!"), tr("+%1 • %2 MPH").arg(jackpot + speedBonus).arg(shotMph), 2.8);
            advanceStoryProgress(1);
        } else if (overdrive && !seqCompleted && !hurryCollected) {
            showBanner(tr("CYBER RAMP 3/3 OVERDRIVE • %1 MPH!").arg(shotMph),
                       tr("+%1 • %2x Bonus Multiplier").arg(basePts + overdrivePts).arg(m_bonusMultiplier), 2.4);
            triggerDmdClip("overdrive", tr("CYBER OVERDRIVE!"), tr("+%1 • %2 MPH").arg(basePts + overdrivePts).arg(shotMph), 2.8);
            if (m_storyChapter == 1 || m_storyChapter == 4)
                advanceStoryProgress(1);
        } else if (!seqCompleted && !hurryCollected) {
            showBanner(m_sequenceStep == 2 ? tr("CYBER RAMP %1/3 • %2 MPH • SEQ 2/3").arg(shownStreak).arg(shotMph)
                                           : (fromUpper ? tr("UPPER CYBER COMBO %1/3 • %2 MPH!").arg(shownStreak).arg(shotMph)
                                                        : tr("CYBERTRUCK RAMP %1/3 • %2 MPH").arg(shownStreak).arg(shotMph)),
                       m_sequenceStep == 2 ? tr("+%1 (+%2 Speed) • Next: Time Portal!").arg(basePts).arg(speedBonus)
                                           : tr("+%1 (+%2 Speed Bonus)").arg(basePts).arg(speedBonus),
                       2.1);
            if (m_sequenceStep != 2)
                triggerDmdClip("speed", fromUpper ? tr("UPPER CYBER • %1 MPH!").arg(shotMph) : tr("CYBER RAMP • %1 MPH!").arg(shotMph),
                               tr("+%1 (+%2 SPEED)").arg(basePts).arg(speedBonus), 2.3);
            if (m_storyChapter == 1 || m_storyChapter == 4)
                advanceStoryProgress(1);
        } else if (m_storyChapter == 1 || m_storyChapter == 4) {
            advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::TimePortalRampShot: {
        m_comboCount = std::min(5, m_comboCount + 1);
        m_comboTimer = 7.0;
        m_eraWarpTimer = 15.0;
        m_timeJumpFlash = 0.95;
        const int shotMph = qBound(28, static_cast<int>(std::round(ev.speed * 0.095)), 99);
        const long long speedBonus = (shotMph >= 88) ? (shotMph * 1000LL) : (shotMph * 400LL);
        m_portalRampStreak++;
        const bool overdrive = (m_portalRampStreak >= 3);
        const int shownStreak = m_portalRampStreak;
        if (overdrive)
            m_portalRampStreak = 0;
        recordSpeedShot(2, shotMph, speedBonus);
        boostSpeed(26.0 + shotMph * 0.16);

        // Cycle cleanly across all 3 Back-to-the-Future eras: 1985 -> 1955 -> 2085 -> 1985!
        const QString nextEra = (m_timeEra == "1985") ? QStringLiteral("1955")
                              : (m_timeEra == "1955") ? QStringLiteral("2085")
                                                      : QStringLiteral("1985");
        m_timeEra = nextEra;
        const bool toFuture = (m_timeEra == "2085");
        const bool seqCompleted = advanceSequence(2, shotMph);
        m_audio.playSfx(overdrive ? SoundEffect::ChapterComplete : SoundEffect::RampShot,
                        0.95f, toFuture ? 1.18f : (m_timeEra == "1985" ? 1.02f : 0.88f));
        m_gamepad.rumble(overdrive ? 0.92f : 0.75f, 0.95f, overdrive ? 300 : 260);

        if (m_storyChapter == 5 && m_multiballActive) {
            const long long jackpot = 750000LL * m_storyLoop;
            awardPoints(jackpot + speedBonus, false);
            m_lightningFlash = 1.0;
            m_audio.playSfx(SoundEffect::Lightning, 1.0f);
            m_gamepad.rumble(1.0f, 1.0f, 420);
            showBanner(tr("TIME PORTAL SUPER JACKPOT!"),
                       tr("+%1 • %2 MPH • Era %3").arg(jackpot + speedBonus).arg(shotMph).arg(m_timeEra), 2.6);
            triggerDmdClip("jackpot", tr("SUPER JACKPOT!"), tr("+%1 • ERA %2").arg(jackpot + speedBonus).arg(m_timeEra), 3.0);
            advanceStoryProgress(1);
        } else if (overdrive && !seqCompleted) {
            const long long totalPts = 40000LL * m_comboCount + speedBonus + 150000LL * m_storyLoop;
            awardPoints(totalPts);
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            showBanner(tr("PORTAL 3/3 OVERDRIVE • %1 MPH!").arg(shotMph),
                       tr("+%1 • Era %2 • %3x Bonus").arg(totalPts).arg(m_timeEra).arg(m_bonusMultiplier), 2.5);
            triggerDmdClip("warp", tr("PORTAL OVERDRIVE!"), tr("WARPED TO %1 • %2 MPH").arg(m_timeEra).arg(shotMph), 2.9);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        } else if (!seqCompleted) {
            const long long pts = 40000LL * m_comboCount + speedBonus;
            awardPoints(pts);
            const QString eraLabel = (m_timeEra == "2085") ? tr("2085 FUTURE")
                                   : (m_timeEra == "1955") ? tr("1955 PAST")
                                                           : tr("1985 PRESENT");
            showBanner(tr("%1 %2/3 • %3").arg(eraLabel).arg(shownStreak).arg(eraPerkSummary()),
                       tr("+%1 (+%2 Speed) • Upper Flipper Ready!").arg(pts).arg(speedBonus), 2.3);
            triggerDmdClip("warp", tr("TIME WARP: %1!").arg(m_timeEra),
                           tr("%1 • +%2").arg(eraPerkSummary()).arg(pts), 2.7);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        } else {
            const long long pts = 40000LL * m_comboCount + speedBonus;
            awardPoints(pts);
            if (m_storyChapter == 1 || m_storyChapter == 3)
                advanceStoryProgress(1);
        }
        break;
    }

    case PhysicsEventType::TimeWarpNodeHit:
        awardPoints(12000);
        m_audio.playSfx(SoundEffect::Rollover, 0.82f, 1.05f + 0.16f * ev.elementId);
        m_gamepad.rumble(0.25f, 0.55f, 55);
        break;

    case PhysicsEventType::ClockTowerSaucer: {
        const bool fromUpper = (m_upperShotTimer > 0.0);
        m_upperShotTimer = 0.0;
        m_audio.playSfx(SoundEffect::SaucerLock, 0.9f);
        m_gamepad.rumble(0.55f, 0.60f, 180);
        boostSpeed(18.0);
        const bool hurryCollected = collectHurryUp(1);
        if (m_storyChapter == 5 && !m_multiballActive) {
            awardPoints(75000);
            startClockTowerMultiball();
        } else if (m_storyChapter == 5 && m_multiballActive) {
            const long long jackpot = (m_storyProgress >= 3 ? 750000LL : 500000LL) * m_storyLoop;
            awardPoints(jackpot, false);
            m_lightningFlash = 1.0;
            m_audio.playSfx(SoundEffect::Lightning, 0.95f);
            m_gamepad.rumble(1.0f, 1.0f, 380);
            showBanner(m_storyProgress >= 3 ? tr("1.21 GW SUPER JACKPOT!") : tr("CLOCK TOWER JACKPOT!"),
                       tr("+%1").arg(jackpot), 2.5);
            advanceStoryProgress(1);
        } else if (!hurryCollected) {
            const long long pts = fromUpper ? (m_timeEra == "2085" ? 150000LL : 75000LL) : 35000LL;
            awardPoints(pts);
            showBanner(fromUpper ? tr("UPPER CLOCK TOWER LOCK!") : tr("CLOCK TOWER CHARGE"),
                       tr("+%1 • Flux Capacitor Pulsing").arg(pts), 1.9);
        }
        break;
    }

    case PhysicsEventType::ScientistMeeting: {
        m_labVisits++;
        const long long baseLabPts = 25000LL * std::min(4, m_labVisits);
        awardPoints(baseLabPts);
        m_lastLabBonus = baseLabPts * std::max(1, m_playfieldMultiplier);
        boostSpeed(12.0);
        if (!m_physics.kickbackLit()) {
            m_physics.setKickbackLit(true);
            m_labPerkText = tr("KICKBACK LIT + SHIELD");
        } else if (m_labVisits % 2 == 0 && m_bonusMultiplier < 8) {
            m_bonusMultiplier = std::min(8, m_bonusMultiplier + 1);
            m_labPerkText = tr("%1X BONUS + SHIELD").arg(m_bonusMultiplier);
        } else {
            m_labPerkText = tr("+12 MPH + LAB SHIELD");
        }
        m_audio.playSfx(SoundEffect::SaucerLock, 0.85f, 1.15f);
        m_gamepad.rumble(0.35f, 0.55f, 120);
        if (m_physics.balls().size() > 1) {
            // During multiball, keep action flowing without interrupting the DMD or other balls!
            showBanner(tr("DOC LAB MULTIBALL BONUS!"),
                       tr("+%1 • %2").arg(m_lastLabBonus).arg(m_labPerkText), 2.0);
        } else {
            m_bannerTimer = 0.0;
            emit bannerChanged();
        }
        emit hudChanged();
        break;
    }

    case PhysicsEventType::ScientistRelease:
        m_ballSaveTimer = std::max(m_ballSaveTimer, 2.5);
        m_audio.playSfx(SoundEffect::Launch, 0.72f, 1.12f);
        emit hudChanged();
        break;

    case PhysicsEventType::KickbackSaved: {
        // Modest save penalty for leaking down the left outlane (clamped so score never goes negative).
        constexpr long long KickbackPenalty = 25000LL;
        const long long deducted = std::min(m_score, KickbackPenalty);
        m_score -= deducted;
        m_audio.playSfx(SoundEffect::Kickback, 0.92f);
        m_gamepad.rumble(0.75f, 0.65f, 170);
        const QString sub = deducted > 0
                                ? tr("-%1 Save Penalty • Outlane Deflected")
                                      .arg(QLocale().toString(static_cast<qlonglong>(deducted)))
                                : tr("Outlane Deflected");
        showBanner(tr("FLUX KICKBACK SAVE!"), sub, 2.1);
        emit hudChanged();
        break;
    }

    case PhysicsEventType::FlipperHit:
        if (ev.elementId == 2)
            m_upperShotTimer = 1.65; // Arm Upper-Right Flipper 4-play combo window!
        if (ev.speed > 420.0)
            m_gamepad.rumble(0.14f, 0.30f, 38);
        break;

    case PhysicsEventType::CenterPostHit:
        awardPoints(1500);
        m_audio.playSfx(SoundEffect::Slingshot, 0.45f, 1.35f);
        m_gamepad.rumble(0.24f, 0.42f, 48);
        break;

    case PhysicsEventType::WallHit:
        if (ev.speed > 420.0)
            m_audio.playSfx(SoundEffect::FlipperDown, 0.18f, 1.3f);
        break;

    case PhysicsEventType::BallDrained:
        handleBallDrained();
        break;
    }
}

void Backend::handleBallDrained() {
    // Flux Shield ball-save immediately puts the drained ball back in play
    // (single-use per ball outside Multiball so quick drains can't loop forever).
    if (m_ballSaveTimer > 0.0 && !m_tilted) {
        if (!m_multiballActive)
            m_ballSaveTimer = 0.0;
        m_physics.spawnExtraBallFromSaucer();
        m_audio.playSfx(SoundEffect::Kickback, 0.85f, 1.15f);
        showBanner(tr("FLUX SHIELD SAVED!"), tr("Ball relaunched from Clock Tower"), 2.0);
        return;
    }

    // If multiball drops down to a single ball, exit multiball music smoothly.
    if (m_multiballActive && m_physics.balls().size() <= 1 && m_multiballPendingSpawns == 0) {
        m_multiballActive = false;
        m_audio.setMusicMode(MusicMode::Playing);
    }

    // Wait until the final active ball drains before ending the turn.
    if (!m_physics.balls().isEmpty() || m_multiballPendingSpawns > 0)
        return;

    m_audio.playSfx(SoundEffect::Drain, 0.85f);

    if (!m_tilted && m_ballBonus > 0) {
        const long long totalBonus = m_ballBonus * m_bonusMultiplier;
        m_score += totalBonus;
        showBanner(tr("END OF BALL BONUS"),
                   tr("%1 × %2x = +%3").arg(m_ballBonus).arg(m_bonusMultiplier).arg(totalBonus), 2.2);
    }

    m_nextBallDelay = 1.5;
}

void Backend::serveNextBall() {
    m_tilted = false;
    m_tiltWarnings = 0;
    m_physics.setFlippersDisabled(false);
    m_ballBonus = 0;
    m_bonusMultiplier = 1;
    m_comboCount = 0;
    m_comboTimer = 0.0;
    m_speedMph = 0.0;
    m_hit88Announced = false;
    m_upperShotTimer = 0.0;
    m_upperLoopStreak = 0;
    m_miniMultiballUsedThisBall = false;
    m_hurryUpTimer = 0.0;
    m_hurryUpValue = 0;
    m_physics.resetRollovers();
    m_physics.setKickbackLit(true);

    if (m_extraBalls > 0) {
        m_extraBalls--;
        m_timeJumpFlash = 0.7;
        m_audio.playSfx(SoundEffect::ChapterComplete, 0.80f, 1.15f);
        m_physics.spawnBallInPlunger();
        showBanner(tr("★ SHOOT AGAIN — EXTRA BALL! ★"), tr("Same ball #%1 • Hold Space to launch").arg(m_ball), 2.8);
        triggerDmdClip("extraball", tr("SHOOT AGAIN!"), tr("EXTRA BALL ACTIVE • LAUNCH!"), 3.0);
        emit hudChanged();
        return;
    }

    if (m_ball < maxBalls()) {
        m_ball++;
        m_physics.spawnBallInPlunger();
        showBanner(tr("BALL %1 OF %2").arg(m_ball).arg(maxBalls()), storyTitle(), 2.2);
        emit hudChanged();
        return;
    }

    // Game Over — check if score qualifies for the Top 10 arcade leaderboard.
    logTelemetryLine(QStringLiteral(R"({"t":%1,"ev":"gameover","score":%2,"ch":%3,"loop":%4,"lab":%5,"era":"%6"})")
                         .arg(m_telemetryTime, 0, 'f', 3)
                         .arg(m_score)
                         .arg(m_storyChapter)
                         .arg(m_storyLoop)
                         .arg(m_labVisits)
                         .arg(m_timeEra),
                     true);
    m_audio.setMusicMode(MusicMode::Idle);
    m_audio.playSfx(SoundEffect::GameOver, 0.9f);
    if (m_highScores.qualifies(m_score)) {
        m_gameState = "initials";
        showBanner(tr("NEW HIGH SCORE!"), tr("Enter your 3-letter initials"), 3.0);
    } else {
        m_gameState = "gameover";
        showBanner(tr("GAME OVER"), tr("Press Space to play again"), 3.0);
    }
    emit stateChanged();
    emit hudChanged();
}

void Backend::stepSimulation(double dt) {
    const double clampedDt = qBound(0.0, dt, 0.05);
    m_fluxPulse = std::fmod(m_fluxPulse + clampedDt * (m_multiballActive ? 5.5 : 2.2), 6.2831853);
    m_lightningFlash = std::max(0.0, m_lightningFlash - clampedDt * 2.2);
    m_timeJumpFlash = std::max(0.0, m_timeJumpFlash - clampedDt * 1.8);

    if (m_bannerTimer > 0.0) {
        m_bannerTimer = std::max(0.0, m_bannerTimer - clampedDt);
        if (m_bannerTimer == 0.0)
            emit bannerChanged();
    }

    if (m_gameState != "playing") {
        emit frameUpdated();
        return;
    }

    // Decay timers (paused during a single-ball Scientist Lab Meeting so the player can
    // read Doc's mission instructions on the upper DMD without losing timers — NEVER paused
    // during multiball when other balls are actively rolling!).
    const bool inMeeting = m_physics.isScientistMeetingActive() && m_physics.balls().size() <= 1;
    if (!inMeeting) {
        if (m_ballSaveTimer > 0.0)
            m_ballSaveTimer = std::max(0.0, m_ballSaveTimer - clampedDt);
        if (m_eraWarpTimer > 0.0)
            m_eraWarpTimer = std::max(0.0, m_eraWarpTimer - clampedDt);
        if (m_skillShotTimer > 0.0)
            m_skillShotTimer = std::max(0.0, m_skillShotTimer - clampedDt);
        if (m_comboTimer > 0.0) {
            m_comboTimer = std::max(0.0, m_comboTimer - clampedDt);
            if (m_comboTimer == 0.0)
                m_comboCount = 0;
        }
        if (m_sequenceTimer > 0.0) {
            m_sequenceTimer = std::max(0.0, m_sequenceTimer - clampedDt);
            if (m_sequenceTimer == 0.0)
                m_sequenceStep = 0;
        }
        if (m_speedArrowTimer > 0.0)
            m_speedArrowTimer = std::max(0.0, m_speedArrowTimer - clampedDt);
        if (m_upperShotTimer > 0.0)
            m_upperShotTimer = std::max(0.0, m_upperShotTimer - clampedDt);
        if (m_hurryUpTimer > 0.0) {
            m_hurryUpTimer = std::max(0.0, m_hurryUpTimer - clampedDt);
            const double frac = m_hurryUpTimer / 12.0;
            m_hurryUpValue = static_cast<long long>(std::llround((200000.0 + 800000.0 * frac) * m_storyLoop));
            if (m_hurryUpTimer == 0.0)
                m_hurryUpValue = 0;
        }
        if (m_dmdTimer > 0.0)
            m_dmdTimer = std::max(0.0, m_dmdTimer - clampedDt);
    }
    if (m_nudgeCooldown > 0.0)
        m_nudgeCooldown = std::max(0.0, m_nudgeCooldown - clampedDt);
    if (m_tiltCooldown > 0.0) {
        m_tiltCooldown = std::max(0.0, m_tiltCooldown - clampedDt);
        if (m_tiltCooldown == 0.0 && !m_tilted && m_tiltWarnings > 0)
            m_tiltWarnings--;
    }

    // Gradual Cybertruck speedometer bleed when not actively hitting orbits/ramps.
    if (!inMeeting && m_speedMph > 0.0 && !m_physics.hasBallInPlunger()) {
        m_speedMph = std::max(0.0, m_speedMph - clampedDt * 2.4);
        if (m_speedMph < 70.0)
            m_hit88Announced = false;
    }

    // Staggered Multiball launches from the Clock Tower saucer.
    if (!inMeeting && m_multiballPendingSpawns > 0) {
        m_multiballReleaseTimer -= clampedDt;
        if (m_multiballReleaseTimer <= 0.0) {
            m_physics.spawnExtraBallFromSaucer();
            m_audio.playSfx(SoundEffect::Launch, 0.8f, 1.15f);
            m_multiballPendingSpawns--;
            m_multiballReleaseTimer = 0.65;
        }
    }

    // Delay before serving the next ball so the player can read the end-of-ball bonus.
    if (m_nextBallDelay > 0.0) {
        m_nextBallDelay -= clampedDt;
        if (m_nextBallDelay <= 0.0)
            serveNextBall();
    }

    const auto events = m_physics.step(clampedDt);
    bool hudDirty = !events.isEmpty();
    for (const auto &ev : events) {
        handlePhysicsEvent(ev);
        logTelemetryPhysics(ev);
    }

    if (m_telemetryFile.isOpen()) {
        m_telemetryTime += clampedDt;
        m_telemetryPosAccum += clampedDt;
        m_telemetryFlushAccum += clampedDt;
        if (m_telemetryPosAccum >= 0.083 && !m_physics.balls().isEmpty()) {
            m_telemetryPosAccum = 0.0;
            QString bStr;
            for (int i = 0; i < m_physics.balls().size(); ++i) {
                const auto &b = m_physics.balls()[i];
                if (i > 0)
                    bStr += ',';
                bStr += QStringLiteral("[%1,%2,%3,%4,%5]")
                            .arg(b.x, 0, 'f', 1)
                            .arg(b.y, 0, 'f', 1)
                            .arg(b.vx, 0, 'f', 0)
                            .arg(b.vy, 0, 'f', 0)
                            .arg(b.onRamp ? 1 : 0);
            }
            logTelemetryLine(QStringLiteral(R"({"t":%1,"ev":"pos","balls":[%2],"ch":%3,"era":"%4","doc":%5})")
                                 .arg(m_telemetryTime, 0, 'f', 3)
                                 .arg(bStr)
                                 .arg(m_storyChapter)
                                 .arg(m_timeEra)
                                 .arg(m_physics.isScientistMeetingActive() ? 1 : 0));
        }
        if (m_telemetryFlushAccum >= 1.0) {
            m_telemetryFlushAccum = 0.0;
            m_telemetryStream.flush();
        }
    }

    const int curSpeed = speedMph();
    const bool curBallSave = ballSaveActive();
    const bool curInPlunger = ballInPlunger();
    const bool curMeeting = scientistMeetingActive();
    if (hudDirty || m_score != m_lastHudScore || curSpeed != m_lastHudSpeed || m_ball != m_lastHudBall ||
        m_storyChapter != m_lastHudChapter || m_storyProgress != m_lastHudProgress ||
        curBallSave != m_lastHudBallSave || curInPlunger != m_lastHudInPlunger ||
        curMeeting != m_lastHudScientistMeeting || m_timeEra != m_lastHudEra) {
        m_lastHudScore = m_score;
        m_lastHudSpeed = curSpeed;
        m_lastHudBall = m_ball;
        m_lastHudChapter = m_storyChapter;
        m_lastHudProgress = m_storyProgress;
        m_lastHudBallSave = curBallSave;
        m_lastHudInPlunger = curInPlunger;
        m_lastHudScientistMeeting = curMeeting;
        m_lastHudEra = m_timeEra;
        emit hudChanged();
    }
    emit frameUpdated();
}

void Backend::pollGamepad() {
    const auto pad = m_gamepad.poll();
    if (!m_gamepad.isConnected())
        return;

    if (m_gameState == "attract" || m_gameState == "gameover") {
        if (pad.startPressed)
            startGame();
        return;
    }

    if (m_gameState == "paused") {
        if (pad.pausePressed)
            togglePause();
        return;
    }

    if (m_gameState != "playing")
        return;

    if (pad.pausePressed) {
        togglePause();
        return;
    }

    // Analog triggers drive flipper elevation & speed unless keyboard overrides.
    if (!m_leftHeld) {
        const bool nowLeft = pad.leftTrigger > 0.12;
        if (nowLeft != m_padLeftActive) {
            m_padLeftActive = nowLeft;
            logTelemetryInput("L_flip", nowLeft ? pad.leftTrigger : 0.0);
            if (nowLeft && scientistMeetingActive())
                releaseDocLab(false);
            if (!m_tilted) {
                m_audio.playSfx(nowLeft ? SoundEffect::FlipperUp : SoundEffect::FlipperDown,
                                nowLeft ? static_cast<float>(0.40 + 0.35 * pad.leftTrigger) : 0.32f, 0.98f);
                if (nowLeft)
                    m_gamepad.rumble(0.10f * static_cast<float>(pad.leftTrigger),
                                     0.22f * static_cast<float>(pad.leftTrigger), 28);
            }
        }
        m_physics.setLeftFlipperAnalog(pad.leftTrigger);
    }

    if (!m_rightHeld) {
        const bool nowRight = pad.rightTrigger > 0.12;
        if (nowRight != m_padRightActive) {
            m_padRightActive = nowRight;
            logTelemetryInput("R_flip", nowRight ? pad.rightTrigger : 0.0);
            if (nowRight && scientistMeetingActive())
                releaseDocLab(true);
            if (!m_tilted) {
                m_audio.playSfx(nowRight ? SoundEffect::FlipperUp : SoundEffect::FlipperDown,
                                nowRight ? static_cast<float>(0.42 + 0.35 * pad.rightTrigger) : 0.32f, 1.04f);
                if (nowRight)
                    m_gamepad.rumble(0.10f * static_cast<float>(pad.rightTrigger),
                                     0.22f * static_cast<float>(pad.rightTrigger), 28);
            }
        }
        m_physics.setRightFlipperAnalog(pad.rightTrigger);
    }

    // Right analog stick down pulls the spring plunger; releasing snaps the striker upward!
    if (pad.plungerJustReleased) {
        m_physics.releasePlunger(pad.plungerReleaseStrength);
    } else if (pad.plungerPull > 0.0 || m_physics.hasBallInPlunger()) {
        m_physics.setPlungerAnalog(pad.plungerPull);
    }

    if (pad.nudgeTriggered)
        applyNudge(pad.nudgeDx, pad.nudgeDy);
}

void Backend::onTick() {
    pollGamepad();
    const double dt = static_cast<double>(m_frameClock.restart()) / 1000.0;
    stepSimulation(dt);
}
