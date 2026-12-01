#include "gamepad.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace {
constexpr double TriggerDeadzone = 0.04;
constexpr double PlungerDeadzone = 0.10;
constexpr double NudgeThreshold = 0.58;
constexpr double NudgeRelease = 0.28;

double normalizeTrigger(Sint16 raw) {
    const double v = static_cast<double>(raw) / 32767.0;
    if (v <= TriggerDeadzone)
        return 0.0;
    return qBound(0.0, (v - TriggerDeadzone) / (1.0 - TriggerDeadzone), 1.0);
}

double normalizeAxis(Sint16 raw) {
    return qBound(-1.0, static_cast<double>(raw) / 32767.0, 1.0);
}
} // namespace

GamepadManager::GamepadManager(bool enabled, QObject *parent) : QObject(parent) {
    if (!enabled || qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen")
        return;

    // Keep joystick events working even when Qt owns the Wayland window focus.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        m_initialized = true;
        openFirstGamepad();
    }
}

GamepadManager::~GamepadManager() {
    closeGamepad();
    if (m_initialized)
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

void GamepadManager::openFirstGamepad() {
    if (m_gamepad)
        return;

    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    if (ids) {
        for (int i = 0; i < count; ++i) {
            SDL_Gamepad *pad = SDL_OpenGamepad(ids[i]);
            if (pad) {
                m_gamepad = pad;
                m_instanceId = ids[i];
                const char *name = SDL_GetGamepadName(pad);
                m_deviceName = name ? QString::fromUtf8(name) : QStringLiteral("Gamepad");
                emit connectionChanged();
                break;
            }
        }
        SDL_free(ids);
    }
}

void GamepadManager::closeGamepad() {
    if (m_gamepad) {
        SDL_CloseGamepad(m_gamepad);
        m_gamepad = nullptr;
        m_instanceId = 0;
        m_deviceName.clear();
        m_plungerPeak = 0.0;
        m_plungerWasPulled = false;
        emit connectionChanged();
    }
}

void GamepadManager::rumble(float lowFreq, float highFreq, uint32_t durationMs) {
    if (!m_gamepad || !m_rumbleEnabled || durationMs == 0)
        return;
    const auto lo = static_cast<uint16_t>(qBound(0.0f, lowFreq, 1.0f) * 65535.0f);
    const auto hi = static_cast<uint16_t>(qBound(0.0f, highFreq, 1.0f) * 65535.0f);
    SDL_RumbleGamepad(m_gamepad, lo, hi, durationMs);
}

GamepadManager::State GamepadManager::poll() {
    State st;
    if (!m_initialized)
        return st;

    SDL_UpdateGamepads();
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_EVENT_GAMEPAD_ADDED) {
            if (!m_gamepad)
                openFirstGamepad();
        } else if (ev.type == SDL_EVENT_GAMEPAD_REMOVED) {
            if (m_gamepad && ev.gdevice.which == m_instanceId) {
                closeGamepad();
                openFirstGamepad();
            }
        }
    }

    // Periodic hotplug rescan when idle catches controllers waking from sleep.
    if (!m_gamepad) {
        if (++m_rescanCounter >= 45) {
            m_rescanCounter = 0;
            openFirstGamepad();
        }
        if (!m_gamepad)
            return st;
    }

    // Analog triggers L2 & R2 give continuous strength/speed control; L1 & R1
    // act as instant full-power digital alternatives.
    const double l2 = normalizeTrigger(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    const double r2 = normalizeTrigger(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    const bool l1 = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    const bool r1 = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);

    st.leftTrigger = l1 ? 1.0 : l2;
    st.rightTrigger = r1 ? 1.0 : r2;

    // Right analog stick pushed DOWN (+Y) smoothly pulls back the spring plunger.
    // Releasing the stick back toward center launches with the peak tension held!
    const double rightY = normalizeAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_RIGHTY));
    const double pull = rightY > PlungerDeadzone
                            ? qBound(0.0, (rightY - PlungerDeadzone) / (1.0 - PlungerDeadzone), 1.0)
                            : 0.0;
    st.plungerPull = pull;

    if (pull > 0.06) {
        m_plungerWasPulled = true;
        if (pull > m_plungerPeak)
            m_plungerPeak = pull;
        // Tactile spring-tension ticks at 40%, 75%, and 95% pull.
        const int notch = pull >= 0.95 ? 3 : (pull >= 0.75 ? 2 : (pull >= 0.40 ? 1 : 0));
        if (notch > m_lastPlungerNotch) {
            rumble(0.08f * notch, 0.14f * notch, 24);
            m_lastPlungerNotch = notch;
        }
    } else if (m_plungerWasPulled) {
        st.plungerJustReleased = true;
        st.plungerReleaseStrength = m_plungerPeak;
        m_plungerPeak = 0.0;
        m_plungerWasPulled = false;
        m_lastPlungerNotch = 0;
    }

    // Left stick push in any direction (or D-pad) nudges the table in that exact
    // direction; stronger stick pushes deliver a harder shove.
    const double leftX = normalizeAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_LEFTX));
    const double leftY = normalizeAxis(SDL_GetGamepadAxis(m_gamepad, SDL_GAMEPAD_AXIS_LEFTY));
    const bool dpadL = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    const bool dpadR = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    const bool dpadU = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP);
    const bool dpadD = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN);

    double nx = leftX;
    double ny = leftY;
    if (dpadL || dpadR || dpadU || dpadD) {
        nx = (dpadR ? 1.0 : 0.0) - (dpadL ? 1.0 : 0.0);
        ny = (dpadD ? 1.0 : 0.0) - (dpadU ? 1.0 : 0.0);
    }

    const double mag = std::hypot(nx, ny);
    if (mag >= NudgeThreshold && !m_nudgeLatched) {
        const double clampedMag = qBound(0.75, mag, 1.15);
        st.nudgeTriggered = true;
        st.nudgeDx = (nx / mag) * clampedMag;
        st.nudgeDy = (ny / mag) * clampedMag;
        m_nudgeLatched = true;
    } else if (mag < NudgeRelease) {
        m_nudgeLatched = false;
    }

    // Start / South button starts game or pauses.
    const bool startNow = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_START);
    const bool southNow = SDL_GetGamepadButton(m_gamepad, SDL_GAMEPAD_BUTTON_SOUTH);
    if (startNow && !m_prevStart) {
        st.startPressed = true;
        st.pausePressed = true;
    }
    if (southNow && !m_prevSouth)
        st.startPressed = true;
    m_prevStart = startNow;
    m_prevSouth = southNow;

    st.activeInput = st.leftTrigger > 0.0 || st.rightTrigger > 0.0 || st.plungerPull > 0.0 ||
                     st.plungerJustReleased || st.nudgeTriggered || st.startPressed;
    return st;
}
