#pragma once

#include <QObject>
#include <QString>
#include <cstdint>

struct SDL_Gamepad;

// Native SDL3 gamepad controller supporting 8BitDo (Pro 3 / Ultimate / Pro 2)
// over 2.4GHz receiver, Bluetooth, or USB: analog L2/R2 triggers for flipper
// strength & speed, right stick down for analog spring plunger, left stick for
// table nudging, and dual-motor haptic rumble.
class GamepadManager : public QObject {
    Q_OBJECT

public:
    struct State {
        double leftTrigger = 0.0;   // 0.0..1.0 analog L2 (or 1.0 if L1 held)
        double rightTrigger = 0.0;  // 0.0..1.0 analog R2 (or 1.0 if R1 held)
        double plungerPull = 0.0;   // 0.0..1.0 from right stick pulled down
        bool plungerJustReleased = false;
        double plungerReleaseStrength = 0.0;
        bool nudgeTriggered = false;
        double nudgeDx = 0.0;       // -1..+1 oriented along left stick push
        double nudgeDy = 0.0;       // -1..+1 oriented along left stick push (up = -1)
        bool startPressed = false;
        bool pausePressed = false;
        bool activeInput = false;
    };

    explicit GamepadManager(bool enabled = true, QObject *parent = nullptr);
    ~GamepadManager() override;

    bool isConnected() const { return m_gamepad != nullptr; }
    QString deviceName() const { return m_deviceName; }
    bool rumbleEnabled() const { return m_rumbleEnabled; }
    void setRumbleEnabled(bool enabled) { m_rumbleEnabled = enabled; }

    State poll();
    void rumble(float lowFreq, float highFreq, uint32_t durationMs);

signals:
    void connectionChanged();

private:
    void openFirstGamepad();
    void closeGamepad();

    bool m_initialized = false;
    bool m_rumbleEnabled = true;
    SDL_Gamepad *m_gamepad = nullptr;
    uint32_t m_instanceId = 0;
    QString m_deviceName;

    // Edge-detection & analog plunger peak tracking.
    double m_plungerPeak = 0.0;
    bool m_plungerWasPulled = false;
    bool m_nudgeLatched = false;
    bool m_prevStart = false;
    bool m_prevSouth = false;
    int m_lastPlungerNotch = 0;
    int m_rescanCounter = 0;
};
