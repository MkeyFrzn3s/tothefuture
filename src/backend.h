#pragma once

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QTimer>
#include <QVariantList>

#include "audio.h"
#include "gamepad.h"
#include "highscores.h"
#include "physics.h"

// Coordinates pinball simulation, the 5-chapter "To the Future" story arc,
// progressive scoring/multipliers, audio feedback, and persistent high scores.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString gameState READ gameState NOTIFY stateChanged)
    Q_PROPERTY(double score READ score NOTIFY hudChanged)
    Q_PROPERTY(double highScore READ highScore NOTIFY hudChanged)
    Q_PROPERTY(int ball READ ball NOTIFY hudChanged)
    Q_PROPERTY(int maxBalls READ maxBalls CONSTANT)
    Q_PROPERTY(int extraBalls READ extraBalls NOTIFY hudChanged)
    Q_PROPERTY(int bonusMultiplier READ bonusMultiplier NOTIFY hudChanged)
    Q_PROPERTY(int playfieldMultiplier READ playfieldMultiplier NOTIFY hudChanged)
    Q_PROPERTY(int comboCount READ comboCount NOTIFY hudChanged)
    Q_PROPERTY(int speedMph READ speedMph NOTIFY hudChanged)
    Q_PROPERTY(int storyChapter READ storyChapter NOTIFY hudChanged)
    Q_PROPERTY(int storyLoop READ storyLoop NOTIFY hudChanged)
    Q_PROPERTY(int storyProgress READ storyProgress NOTIFY hudChanged)
    Q_PROPERTY(int storyTarget READ storyTarget NOTIFY hudChanged)
    Q_PROPERTY(QString storyTitle READ storyTitle NOTIFY hudChanged)
    Q_PROPERTY(QString storyObjective READ storyObjective NOTIFY hudChanged)
    Q_PROPERTY(QString timeEra READ timeEra NOTIFY hudChanged)
    Q_PROPERTY(bool eraWarpActive READ eraWarpActive NOTIFY hudChanged)
    Q_PROPERTY(int ballsInPlay READ ballsInPlay NOTIFY hudChanged)
    Q_PROPERTY(bool multiballActive READ multiballActive NOTIFY hudChanged)
    Q_PROPERTY(bool ballSaveActive READ ballSaveActive NOTIFY hudChanged)
    Q_PROPERTY(bool kickbackLit READ kickbackLit NOTIFY hudChanged)
    Q_PROPERTY(bool tilted READ tilted NOTIFY hudChanged)
    Q_PROPERTY(int tiltWarnings READ tiltWarnings NOTIFY hudChanged)
    Q_PROPERTY(bool ballInPlunger READ ballInPlunger NOTIFY hudChanged)
    Q_PROPERTY(bool scientistMeetingActive READ scientistMeetingActive NOTIFY hudChanged)
    Q_PROPERTY(QString bannerTitle READ bannerTitle NOTIFY bannerChanged)
    Q_PROPERTY(QString bannerSubtitle READ bannerSubtitle NOTIFY bannerChanged)
    Q_PROPERTY(bool bannerVisible READ bannerVisible NOTIFY bannerChanged)
    Q_PROPERTY(bool sfxMuted READ sfxMuted NOTIFY audioChanged)
    Q_PROPERTY(bool musicMuted READ musicMuted NOTIFY audioChanged)
    Q_PROPERTY(QString customAudioDir READ customAudioDir CONSTANT)
    Q_PROPERTY(QStringList loadedCustomAudio READ loadedCustomAudio NOTIFY audioChanged)
    Q_PROPERTY(QString audioError READ audioError NOTIFY audioChanged)
    Q_PROPERTY(QVariantList highScores READ highScores NOTIFY highScoresChanged)
    Q_PROPERTY(bool gameActive READ gameActive NOTIFY stateChanged)
    Q_PROPERTY(bool gamepadConnected READ gamepadConnected NOTIFY gamepadChanged)
    Q_PROPERTY(QString gamepadName READ gamepadName NOTIFY gamepadChanged)
    Q_PROPERTY(bool rumbleEnabled READ rumbleEnabled NOTIFY gamepadChanged)
    Q_PROPERTY(bool view3D READ view3D NOTIFY viewChanged)

public:
    explicit Backend(const QString &highScorePath = {}, const QString &customAudioDir = {}, bool enableAudio = true,
                     QObject *parent = nullptr);
    ~Backend() override;

    // Optional play-session JSONL telemetry recorder (dormant unless --record or TOTHEFUTURE_RECORD is set).
    bool enableTelemetry(const QString &filePath);

    QString gameState() const { return m_gameState; }
    double score() const { return static_cast<double>(m_score); }
    double highScore() const { return static_cast<double>(std::max(m_score, m_highScores.topScore())); }
    int ball() const { return m_ball; }
    int maxBalls() const { return 3; }
    int extraBalls() const { return m_extraBalls; }
    int bonusMultiplier() const { return m_bonusMultiplier; }
    int playfieldMultiplier() const { return m_playfieldMultiplier; }
    int comboCount() const { return m_comboCount; }
    int speedMph() const { return static_cast<int>(std::round(m_speedMph)); }
    int storyChapter() const { return m_storyChapter; }
    int storyLoop() const { return m_storyLoop; }
    int storyProgress() const { return m_storyProgress; }
    int storyTarget() const;
    QString storyTitle() const;
    QString storyObjective() const;
    QString timeEra() const { return m_timeEra; }
    QString eraPerkSummary() const;
    bool eraWarpActive() const { return m_eraWarpTimer > 0.0; }
    bool hurryUpActive() const { return m_hurryUpTimer > 0.0; }
    long long hurryUpValue() const { return m_hurryUpValue; }
    int hurryUpTarget() const { return m_hurryUpTarget; } // 0 = Cybertruck Ramp, 1 = Clock Tower Lock
    bool superJackpotLit() const { return m_storyChapter == 5 && m_multiballActive && m_storyProgress >= 3; }
    bool upperShotActive() const { return m_upperShotTimer > 0.0; }
    int ballsInPlay() const { return m_physics.balls().size(); }
    bool multiballActive() const { return m_multiballActive; }
    bool ballSaveActive() const { return m_ballSaveTimer > 0.0; }
    bool kickbackLit() const { return m_physics.kickbackLit(); }
    bool tilted() const { return m_tilted; }
    int tiltWarnings() const { return m_tiltWarnings; }
    bool ballInPlunger() const { return m_physics.hasBallInPlunger(); }
    bool scientistMeetingActive() const { return m_physics.isScientistMeetingActive() && m_physics.balls().size() <= 1; }
    QString scientistBriefingTitle() const;
    QString scientistBriefingLine1() const;
    QString scientistBriefingLine2() const;
    QString scientistBriefingReward() const;
    int labVisits() const { return m_labVisits; }
    long long lastLabBonus() const { return m_lastLabBonus; }
    QString bannerTitle() const { return m_bannerTitle; }
    QString bannerSubtitle() const { return m_bannerSubtitle; }
    bool bannerVisible() const { return m_bannerTimer > 0.0; }
    bool sfxMuted() const { return m_audio.sfxMuted(); }
    bool musicMuted() const { return m_audio.musicMuted(); }
    QString customAudioDir() const { return m_audio.customAudioDir(); }
    QStringList loadedCustomAudio() const { return m_audio.loadedCustomFiles(); }
    QString audioError() const { return m_audio.audioError(); }
    QVariantList highScores() const { return m_highScores.toVariantList(); }
    bool gameActive() const { return m_gameState == "playing" || m_gameState == "paused"; }
    bool gamepadConnected() const { return m_gamepad.isConnected(); }
    QString gamepadName() const { return m_gamepad.deviceName(); }
    bool rumbleEnabled() const { return m_gamepad.rumbleEnabled(); }
    bool view3D() const { return m_view3D; }

    // Visual state read by PlayfieldItem.
    const PinballPhysics &physics() const { return m_physics; }
    PinballPhysics &mutablePhysics() { return m_physics; }
    double lightningFlash() const { return m_lightningFlash; }
    double timeJumpFlash() const { return m_timeJumpFlash; }
    double fluxPulse() const { return m_fluxPulse; }
    int orbitStreak() const { return m_orbitStreak; }
    int cyberRampStreak() const { return m_cyberRampStreak; }
    int portalRampStreak() const { return m_portalRampStreak; }
    int sequenceStep() const { return m_sequenceStep; }
    double sequenceTimer() const { return m_sequenceTimer; }
    int lastShotMph() const { return m_lastShotMph; }
    long long lastSpeedBonus() const { return m_lastSpeedBonus; }
    int lastSpeedChannel() const { return m_lastSpeedChannel; }
    double speedArrowTimer() const { return m_speedArrowTimer; }
    QString dmdClip() const { return m_dmdClip; }
    QString dmdTitle() const { return m_dmdTitle; }
    QString dmdSubtitle() const { return m_dmdSubtitle; }
    double dmdTimer() const { return m_dmdTimer; }
    double dmdDuration() const { return m_dmdDuration; }

    Q_INVOKABLE void startGame();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setLeftFlipper(bool pressed);
    Q_INVOKABLE void setRightFlipper(bool pressed);
    Q_INVOKABLE void setPlungerHeld(bool held);
    Q_INVOKABLE void nudgeLeft();
    Q_INVOKABLE void nudgeRight();
    Q_INVOKABLE void nudgeUp();
    Q_INVOKABLE void nudgeDirection(double dx, double dy);
    Q_INVOKABLE void submitHighScore(const QString &initials);
    Q_INVOKABLE void skipHighScore();
    Q_INVOKABLE void returnToTitle();
    Q_INVOKABLE void toggleSfxMute();
    Q_INVOKABLE void toggleMusicMute();
    Q_INVOKABLE void toggleRumble();
    Q_INVOKABLE void toggleView3D();
    Q_INVOKABLE void setWindowActive(bool active);
    Q_INVOKABLE void reloadCustomAudio();
    Q_INVOKABLE void ensureCustomAudioFolder();

    // Deterministic step helper for unit tests and offscreen harness.
    void stepSimulation(double dt);
    void handlePhysicsEvent(const PhysicsEvent &ev);

public slots:
    void refreshTranslations();

signals:
    void stateChanged();
    void hudChanged();
    void bannerChanged();
    void audioChanged();
    void gamepadChanged();
    void viewChanged();
    void highScoresChanged();
    void frameUpdated();

private:
    void onTick();
    void pollGamepad();
    void awardPoints(long long basePoints, bool applyPlayfieldMult = true);
    bool grantExtraBall();
    void celebrateExtraBall(const QString &reason);
    void showBanner(const QString &title, const QString &subtitle, double seconds = 2.4);
    void triggerDmdClip(const QString &clip, const QString &title, const QString &subtitle, double seconds = 3.0);
    void boostSpeed(double deltaMph);
    bool advanceSequence(int channelId, int shotMph);
    void recordSpeedShot(int channelId, int shotMph, long long speedBonus);
    void advanceStoryProgress(int amount = 1);
    void completeCurrentChapter();
    void startClockTowerMultiball();
    void startMiniMultiball(const QString &reason);
    void startHurryUp();
    bool collectHurryUp(int targetId);
    void spotDropTargetForStory();
    void handleBallDrained();
    void serveNextBall();
    void applyNudge(double dx, double dy);
    bool releaseDocLab(bool rightChoice = false);
    void logTelemetryLine(const QString &jsonLine, bool flushNow = false);
    void logTelemetryInput(const char *what, double val);
    void logTelemetryPhysics(const PhysicsEvent &ev);

    PinballPhysics m_physics;
    AudioEngine m_audio;
    GamepadManager m_gamepad;
    HighScoreStore m_highScores;

    QTimer m_loopTimer;
    QElapsedTimer m_frameClock;

    QString m_gameState = "attract";
    long long m_score = 0;
    long long m_ballBonus = 0;
    long long m_nextExtraBallScore = 1000000;
    int m_ball = 1;
    int m_extraBalls = 0;
    int m_extraBallsEarned = 0;
    int m_bonusMultiplier = 1;
    int m_playfieldMultiplier = 1;
    int m_comboCount = 0;
    double m_comboTimer = 0.0;
    double m_speedMph = 0.0;
    bool m_hit88Announced = false;

    int m_storyChapter = 1; // 1..5
    int m_storyLoop = 1;
    int m_storyProgress = 0;
    QString m_timeEra = "1985";
    double m_eraWarpTimer = 0.0;
    int m_chapter2DropCount = 0;
    int m_chapter2BumperCount = 0;
    bool m_multiballActive = false;
    bool m_clockTowerLocked = false;
    double m_multiballReleaseTimer = 0.0;
    int m_multiballPendingSpawns = 0;

    double m_ballSaveTimer = 0.0;
    double m_skillShotTimer = 0.0;
    double m_nextBallDelay = 0.0;
    int m_labVisits = 0;
    long long m_lastLabBonus = 0;
    QString m_labPerkText;
    int m_gpuClearCount = 0;
    double m_upperShotTimer = 0.0;
    int m_upperLoopStreak = 0;
    double m_hurryUpTimer = 0.0;
    long long m_hurryUpValue = 0;
    int m_hurryUpTarget = 0;

    bool m_tilted = false;
    int m_tiltWarnings = 0;
    double m_tiltCooldown = 0.0;
    double m_nudgeCooldown = 0.0;

    QString m_bannerTitle;
    QString m_bannerSubtitle;
    double m_bannerTimer = 0.0;

    double m_lightningFlash = 0.0;
    double m_timeJumpFlash = 0.0;
    double m_fluxPulse = 0.0;
    int m_orbitStreak = 0;
    int m_cyberRampStreak = 0;
    int m_portalRampStreak = 0;
    int m_sequenceStep = 0;       // 0 = Orbit -> 1 = Cyber Ramp -> 2 = Time Portal Ramp
    int m_sequencesCompleted = 0; // Every 2nd sequence earns Flux Overdrive 2-Ball (once per ball max)
    bool m_miniMultiballUsedThisBall = false;
    double m_sequenceTimer = 0.0;
    int m_lastShotMph = 0;
    long long m_lastSpeedBonus = 0;
    int m_lastSpeedChannel = -1;
    double m_speedArrowTimer = 0.0;

    QString m_dmdClip;
    QString m_dmdTitle;
    QString m_dmdSubtitle;
    double m_dmdTimer = 0.0;
    double m_dmdDuration = 3.0;

    bool m_leftHeld = false;
    bool m_rightHeld = false;
    bool m_padLeftActive = false;
    bool m_padRightActive = false;
    bool m_windowActive = true;
    bool m_view3D = true;

    // Last-emitted HUD snapshot prevents 60 Hz redundant QML binding churn.
    long long m_lastHudScore = -1;
    int m_lastHudSpeed = -1;
    int m_lastHudBall = -1;
    int m_lastHudChapter = -1;
    int m_lastHudProgress = -1;
    bool m_lastHudBallSave = false;
    bool m_lastHudInPlunger = false;
    bool m_lastHudScientistMeeting = false;
    QString m_lastHudEra;

    QFile m_telemetryFile;
    QTextStream m_telemetryStream;
    double m_telemetryTime = 0.0;
    double m_telemetryPosAccum = 0.0;
    double m_telemetryFlushAccum = 0.0;
};
