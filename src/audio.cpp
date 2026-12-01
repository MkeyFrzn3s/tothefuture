#include "audio.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QDir>
#include <QFileInfo>
#include <QMediaDevices>
#include <QProcess>
#include <QStandardPaths>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace {
constexpr double TwoPi = 6.28318530717958647692;

// Precomputed 128-note MIDI frequency table eliminates 260k+ std::pow() calls/sec
// inside the real-time audio callback.
const std::array<float, 128> &midiTable() {
    static const std::array<float, 128> table = [] {
        std::array<float, 128> t{};
        for (int i = 0; i < 128; ++i)
            t[i] = static_cast<float>(440.0 * std::pow(2.0, (i - 69.0) / 12.0));
        return t;
    }();
    return table;
}

inline float midiToHz(double midi) {
    const int idx = qBound(0, static_cast<int>(midi + 0.5), 127);
    return midiTable()[idx];
}

float softClip(float x) {
    return std::tanh(x);
}

QVector<float> makeMonoToStereo(const QVector<float> &mono) {
    QVector<float> stereo;
    stereo.resize(mono.size() * 2);
    for (int i = 0; i < mono.size(); ++i) {
        stereo[i * 2] = mono[i];
        stereo[i * 2 + 1] = mono[i];
    }
    return stereo;
}
} // namespace

AudioEngine::MixerDevice::MixerDevice(AudioEngine *engine, QObject *parent)
    : QIODevice(parent), m_engine(engine) {}

qint64 AudioEngine::MixerDevice::readData(char *data, qint64 maxlen) {
    const int frameBytes = 4; // 2 channels * int16_t
    const int frames = static_cast<int>(maxlen / frameBytes);
    if (frames <= 0)
        return 0;
    m_engine->renderFrames(reinterpret_cast<int16_t *>(data), frames);
    return static_cast<qint64>(frames) * frameBytes;
}

AudioEngine::AudioEngine(const QString &customDir, bool enableOutput, QObject *parent)
    : QObject(parent),
      m_customDir(customDir.isEmpty() ? QDir::homePath() + "/.config/tothefuture/audio" : customDir) {
    synthesizeBuiltInSfx();
    reloadCustomAudio();

    if (!enableOutput || qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen")
        return;

    const QAudioDevice deviceInfo = QMediaDevices::defaultAudioOutput();
    if (deviceInfo.isNull()) {
        m_audioError = tr("No audio output device detected.");
        return;
    }

    QAudioFormat format;
    format.setSampleRate(SampleRate);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Int16);

    m_sink = std::make_unique<QAudioSink>(deviceInfo, format);
    // 16 KB stereo buffer (~93 ms) prevents audio underrun crackles under heavy load.
    m_sink->setBufferSize(16384);
    m_device = std::make_unique<MixerDevice>(this);
    m_device->open(QIODevice::ReadOnly);
    m_sink->start(m_device.get());
}

AudioEngine::~AudioEngine() {
    if (m_sink)
        m_sink->stop();
}

void AudioEngine::synthesizeBuiltInSfx() {
    const double sr = SampleRate;
    unsigned int rng = 0x881985u;
    auto randSigned = [&rng]() -> float {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<float>((rng >> 8) & 0xFFFFu) / 32768.0f - 1.0f;
    };

    // FlipperUp: punchy solenoid thump + mechanical snap.
    {
        const int n = static_cast<int>(sr * 0.09);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double env = std::exp(-t * 48.0);
            const double thump = std::sin(TwoPi * (145.0 - 75.0 * t * 10.0) * t) * 0.85;
            const double click = (t < 0.012 ? randSigned() * std::exp(-t * 240.0) * 0.7 : 0.0);
            m[i] = softClip(static_cast<float>((thump + click) * env));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::FlipperUp), makeMonoToStereo(m));
    }

    // FlipperDown: softer return click.
    {
        const int n = static_cast<int>(sr * 0.055);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double env = std::exp(-t * 68.0);
            const double thud = std::sin(TwoPi * 96.0 * t) * 0.45;
            const double click = (t < 0.008 ? randSigned() * 0.35 : 0.0);
            m[i] = static_cast<float>((thud + click) * env);
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::FlipperDown), makeMonoToStereo(m));
    }

    // Bumper: Tesla coil pop + resonant harmonic ping.
    {
        const int n = static_cast<int>(sr * 0.16);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double pop = std::sin(TwoPi * (260.0 * std::exp(-t * 14.0) + 90.0) * t) * std::exp(-t * 28.0);
            const double ping = std::sin(TwoPi * 880.0 * t) * std::exp(-t * 18.0) * 0.42;
            const double zap = (t < 0.025 ? randSigned() * std::exp(-t * 130.0) * 0.4 : 0.0);
            m[i] = softClip(static_cast<float>(pop * 0.9 + ping + zap));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Bumper), makeMonoToStereo(m));
    }

    // Slingshot: snappy rubber band rebound + solenoid kick.
    {
        const int n = static_cast<int>(sr * 0.12);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double env = std::exp(-t * 34.0);
            const double tone = std::sin(TwoPi * (320.0 + 180.0 * std::exp(-t * 24.0)) * t);
            const double snap = randSigned() * std::exp(-t * 180.0) * 0.55;
            m[i] = softClip(static_cast<float>((tone * 0.72 + snap) * env));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Slingshot), makeMonoToStereo(m));
    }

    // Rollover: bright 80s FM chime.
    {
        const int n = static_cast<int>(sr * 0.22);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double env = std::exp(-t * 14.0);
            const double mod = std::sin(TwoPi * 1174.66 * t) * 1.4 * std::exp(-t * 18.0);
            const double s = std::sin(TwoPi * 587.33 * t + mod) * 0.65 + std::sin(TwoPi * 1760.0 * t) * 0.2;
            m[i] = static_cast<float>(s * env);
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Rollover), makeMonoToStereo(m));
    }

    // DropTarget: crisp plastic/steel drop + synth chirp.
    {
        const int n = static_cast<int>(sr * 0.18);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double click = randSigned() * std::exp(-t * 160.0) * 0.65;
            const double freq = 720.0 * std::exp(-t * 6.0) + 220.0;
            const double tone = std::sin(TwoPi * freq * t) * std::exp(-t * 16.0) * 0.65;
            m[i] = softClip(static_cast<float>(click + tone));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::DropTarget), makeMonoToStereo(m));
    }

    // RampShot: Cybertruck 88 MPH turbo rise + heroic fifth chord.
    {
        const int n = static_cast<int>(sr * 0.65);
        QVector<float> stereo(n * 2);
        double phase = 0.0;
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double env = std::min(1.0, t * 20.0) * std::exp(-std::max(0.0, t - 0.25) * 4.5);
            const double f = 220.0 + 660.0 * (t / 0.65);
            phase += TwoPi * f / sr;
            const double turbine = (std::sin(phase) * 0.55 + std::sin(phase * 1.5) * 0.35 + std::sin(phase * 2.0) * 0.2);
            const double whoosh = randSigned() * 0.14 * std::sin(3.14159 * t / 0.65);
            const float vL = softClip(static_cast<float>((turbine + whoosh) * env * 0.8));
            const float vR = softClip(static_cast<float>((turbine * 0.92 - whoosh) * env * 0.8));
            stereo[i * 2] = vL;
            stereo[i * 2 + 1] = vR;
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::RampShot), stereo);
    }

    // SaucerLock: flux capacitor rising hum.
    {
        const int n = static_cast<int>(sr * 0.55);
        QVector<float> m(n);
        double p = 0.0;
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double f = 180.0 + 780.0 * (t * t / 0.3);
            p += TwoPi * f / sr;
            const double pulse = 0.5 + 0.5 * std::sin(TwoPi * 16.0 * t);
            const double env = std::min(1.0, t * 18.0) * std::exp(-std::max(0.0, t - 0.35) * 8.0);
            m[i] = softClip(static_cast<float>(std::sin(p) * (0.55 + 0.45 * pulse) * env * 0.8));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::SaucerLock), makeMonoToStereo(m));
    }

    // Lightning: 1.21 GW thunder crack + electric discharge.
    {
        const int n = static_cast<int>(sr * 0.72);
        QVector<float> stereo(n * 2);
        double lp = 0.0;
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double raw = randSigned();
            lp = lp * 0.92 + raw * 0.08;
            const double crack = raw * std::exp(-t * 16.0) * 0.9;
            const double rumble = lp * std::exp(-t * 2.8) * 1.6;
            const double arc = std::sin(TwoPi * (120.0 + 80.0 * std::sin(TwoPi * 35.0 * t)) * t) *
                               std::exp(-t * 5.0) * 0.45;
            stereo[i * 2] = softClip(static_cast<float>((crack + rumble + arc) * 0.85));
            stereo[i * 2 + 1] = softClip(static_cast<float>((crack * 0.85 + rumble - arc * 0.7) * 0.85));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Lightning), stereo);
    }

    // Launch: spring plunger twang.
    {
        const int n = static_cast<int>(sr * 0.24);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double f = 140.0 + 380.0 * t;
            const double env = std::exp(-t * 11.0);
            m[i] = softClip(static_cast<float>((std::sin(TwoPi * f * t) * 0.75 + randSigned() * 0.25 * std::exp(-t * 30.0)) * env));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Launch), makeMonoToStereo(m));
    }

    // Kickback: laser-solenoid save blast.
    {
        const int n = static_cast<int>(sr * 0.28);
        QVector<float> m(n);
        double p = 0.0;
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double f = 920.0 * std::exp(-t * 8.0) + 140.0;
            p += TwoPi * f / sr;
            m[i] = softClip(static_cast<float>(std::sin(p) * std::exp(-t * 7.5) * 0.9));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Kickback), makeMonoToStereo(m));
    }

    // Tilt: harsh dual-tone arcade buzzer.
    {
        const int n = static_cast<int>(sr * 0.45);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double env = std::exp(-t * 3.5);
            const double s1 = std::sin(TwoPi * 112.0 * t) > 0 ? 0.5 : -0.5;
            const double s2 = std::sin(TwoPi * 149.0 * t) > 0 ? 0.4 : -0.4;
            m[i] = static_cast<float>((s1 + s2) * env * 0.6);
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Tilt), makeMonoToStereo(m));
    }

    // Drain: descending power-down synth.
    {
        const int n = static_cast<int>(sr * 0.48);
        QVector<float> m(n);
        double p = 0.0;
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const double f = 360.0 * std::exp(-t * 3.6) + 55.0;
            p += TwoPi * f / sr;
            m[i] = softClip(static_cast<float>((std::sin(p) + 0.35 * std::sin(p * 2.0)) * std::exp(-t * 3.0) * 0.65));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::Drain), makeMonoToStereo(m));
    }

    // ChapterComplete: jazzy electronic "Also sprach Zarathustra" major-9th fanfare (C5 - G5 - C6 - E6/B5).
    {
        const double notes[5] = {523.25, 783.99, 1046.50, 1318.51, 987.77};
        const double starts[5] = {0.0, 0.14, 0.28, 0.40, 0.40};
        const int n = static_cast<int>(sr * 0.92);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            double sum = 0.0;
            for (int k = 0; k < 5; ++k) {
                if (t >= starts[k]) {
                    const double dt = t - starts[k];
                    const double env = std::min(1.0, dt * 65.0) * std::exp(-dt * 3.4);
                    // Warm electric-brass + Rhodes bell overtone.
                    sum += (std::sin(TwoPi * notes[k] * dt) * 0.55 +
                            std::sin(TwoPi * notes[k] * 2.0 * dt) * 0.28 * std::exp(-dt * 6.0) +
                            std::sin(TwoPi * notes[k] * 3.0 * dt) * 0.12 * std::exp(-dt * 9.0)) *
                           env;
                }
            }
            m[i] = softClip(static_cast<float>(sum * 0.52));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::ChapterComplete), makeMonoToStereo(m));
    }

    // GameOver: dramatic retro chord cadence.
    {
        const double notes[3] = {293.66, 261.63, 220.0};
        const int n = static_cast<int>(sr * 0.95);
        QVector<float> m(n);
        for (int i = 0; i < n; ++i) {
            const double t = i / sr;
            const int idx = std::min(2, static_cast<int>(t / 0.26));
            const double dt = t - idx * 0.26;
            const double env = std::min(1.0, dt * 40.0) * std::exp(-dt * 3.2);
            const double f = notes[idx];
            m[i] = softClip(static_cast<float>((std::sin(TwoPi * f * dt) + 0.5 * std::sin(TwoPi * f * 1.5 * dt)) * env * 0.5));
        }
        m_builtInSfx.insert(static_cast<int>(SoundEffect::GameOver), makeMonoToStereo(m));
    }
}

QString AudioEngine::findCustomFile(const QString &stem) const {
    static const QStringList exts = {"wav", "ogg", "mp3", "flac", "m4a"};
    for (const auto &ext : exts) {
        const QString path = m_customDir + "/" + stem + "." + ext;
        if (QFileInfo::exists(path))
            return path;
    }
    return {};
}

QVector<float> AudioEngine::decodeCustomFile(const QString &path) const {
    const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
    if (ffmpeg.isEmpty())
        return {};

    QProcess proc;
    proc.start(ffmpeg, {"-v", "error", "-i", path, "-f", "s16le", "-ac", "2", "-ar",
                        QString::number(SampleRate), "pipe:1"});
    if (!proc.waitForFinished(8000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0)
        return {};

    const QByteArray raw = proc.readAllStandardOutput();
    const int sampleCount = raw.size() / static_cast<int>(sizeof(int16_t));
    QVector<float> out(sampleCount);
    const auto *pcm = reinterpret_cast<const int16_t *>(raw.constData());
    for (int i = 0; i < sampleCount; ++i)
        out[i] = static_cast<float>(pcm[i]) / 32768.0f;
    return out;
}

void AudioEngine::reloadCustomAudio() {
    QHash<int, QVector<float>> customSfx;
    QHash<int, QVector<float>> customMusic;
    QStringList loaded;

    const QDir dir(m_customDir);
    if (dir.exists()) {
        const QPair<MusicMode, QString> musicSlots[] = {
            {MusicMode::Idle, "music_idle"},
            {MusicMode::Playing, "music_play"},
            {MusicMode::Multiball, "music_multiball"},
        };
        for (const auto &slot : musicSlots) {
            const QString path = findCustomFile(slot.second);
            if (!path.isEmpty()) {
                auto data = decodeCustomFile(path);
                if (!data.isEmpty()) {
                    customMusic.insert(static_cast<int>(slot.first), std::move(data));
                    loaded.append(QFileInfo(path).fileName());
                }
            }
        }

        const QPair<SoundEffect, QString> sfxSlots[] = {
            {SoundEffect::FlipperUp, "sfx_flipper"},
            {SoundEffect::Bumper, "sfx_bumper"},
            {SoundEffect::Slingshot, "sfx_slingshot"},
            {SoundEffect::Rollover, "sfx_rollover"},
            {SoundEffect::DropTarget, "sfx_target"},
            {SoundEffect::RampShot, "sfx_ramp"},
            {SoundEffect::SaucerLock, "sfx_saucer"},
            {SoundEffect::Lightning, "sfx_lightning"},
            {SoundEffect::Launch, "sfx_launch"},
            {SoundEffect::Kickback, "sfx_kickback"},
            {SoundEffect::Tilt, "sfx_tilt"},
            {SoundEffect::Drain, "sfx_drain"},
            {SoundEffect::ChapterComplete, "sfx_fanfare"},
            {SoundEffect::GameOver, "sfx_gameover"},
        };
        for (const auto &slot : sfxSlots) {
            const QString path = findCustomFile(slot.second);
            if (!path.isEmpty()) {
                auto data = decodeCustomFile(path);
                if (!data.isEmpty()) {
                    customSfx.insert(static_cast<int>(slot.first), std::move(data));
                    loaded.append(QFileInfo(path).fileName());
                }
            }
        }
    }

    QMutexLocker lock(&m_mutex);
    m_customSfx = std::move(customSfx);
    m_customMusic = std::move(customMusic);
    m_loadedCustomFiles = loaded;
    m_customMusicCursor = 0.0;
}

void AudioEngine::playSfx(SoundEffect sfx, float volume, float pitch) {
    QMutexLocker lock(&m_mutex);
    if (m_sfxMuted)
        return;

    const int key = static_cast<int>(sfx);
    const auto &bank = m_customSfx.contains(key) ? m_customSfx : m_builtInSfx;
    const auto it = bank.constFind(key);
    if (it == bank.constEnd() || it.value().isEmpty())
        return;

    if (m_voices.size() > 20)
        m_voices.removeFirst();

    ActiveVoice voice;
    voice.samples = it.value();
    voice.cursor = 0.0;
    voice.rate = qBound(0.5, static_cast<double>(pitch), 2.0);
    voice.gain = qBound(0.0f, volume, 1.5f);
    m_voices.append(std::move(voice));
}

void AudioEngine::setMusicMode(MusicMode mode) {
    QMutexLocker lock(&m_mutex);
    if (m_musicMode != mode) {
        m_musicMode = mode;
        m_customMusicCursor = 0.0;
    }
}

void AudioEngine::setSfxMuted(bool muted) {
    QMutexLocker lock(&m_mutex);
    m_sfxMuted = muted;
}

void AudioEngine::setMusicMuted(bool muted) {
    QMutexLocker lock(&m_mutex);
    m_musicMuted = muted;
}

void AudioEngine::setSuspended(bool suspended) {
    {
        QMutexLocker lock(&m_mutex);
        if (m_suspended == suspended)
            return;
        m_suspended = suspended;
        if (suspended) {
            m_voices.clear();
            m_fadeGain = 0.0f;
        }
    }
    if (!m_sink)
        return;
    if (suspended)
        m_sink->suspend();
    else
        m_sink->resume();
}

void AudioEngine::renderProceduralSynth(float &outL, float &outR) {
    // Jazzy electronic reimagining of classic "future & opera" themes (public domain):
    // - Idle / Playing: Nu-jazz electro groove on Strauss's "Also sprach Zarathustra"
    //   (Rhodes 9th chords with the iconic Cmaj/Cmin shift, swung walking synth bass,
    //   brushed electro ride cymbal, and muted-brass synth lead).
    // - Multiball: High-voltage electro-jazz fusion riff on Wagner's "Ride of the Valkyries"
    //   (galloping opera brass motif over double-time swung drums & acid-jazz bass).
    const double bpm = m_musicMode == MusicMode::Multiball ? 148.0
                     : m_musicMode == MusicMode::Playing   ? 118.0
                                                           : 94.0;
    const double t = m_synthSampleIndex / static_cast<double>(SampleRate);
    const double beatsPerSec = bpm / 60.0;
    const double beatPos = t * beatsPerSec;
    const int beatInt = static_cast<int>(beatPos);
    const double beatFrac = beatPos - beatInt;

    // Jazz swing grid: split each beat at 0.62 instead of 0.50 for authentic bounce.
    const bool secondHalf = beatFrac >= 0.62;
    const int swungEighth = beatInt * 2 + (secondHalf ? 1 : 0);
    const double subFrac = secondHalf ? (beatFrac - 0.62) / 0.38 : beatFrac / 0.62;
    const int bar = (beatInt / 4) % 4;
    const int eighthInBar = swungEighth % 8;

    double rawL = 0.0;
    double rawR = 0.0;

    m_noiseState = m_noiseState * 1664525u + 1013904223u;
    const double noise = static_cast<double>((m_noiseState >> 8) & 0xFFFFu) / 32768.0 - 1.0;

    if (m_musicMode != MusicMode::Multiball) {
        // 4-bar jazzy Zarathustra progression: Cmaj9 -> Cmin9 -> F13 -> G7#9
        static const double chords[4][4] = {
            {60.0, 64.0, 67.0, 74.0}, // Cmaj9 (Dawn major)
            {60.0, 63.0, 67.0, 70.0}, // Cmin9 (Zarathustra minor shift)
            {65.0, 69.0, 72.0, 76.0}, // Fmaj7/13
            {62.0, 65.0, 70.0, 75.0}, // G7#9 turnaround
        };
        // Walking electronic jazz bass (4 quarter notes per bar, 16 beats cycle).
        static const double walkBass[16] = {
            36, 43, 40, 39, // C2 - G2 - E2 - Eb2 (alluding to the C-G-C-E/Eb motif)
            36, 39, 43, 46, // C2 - Eb2 - G2 - Bb2
            41, 45, 48, 46, // F2 - A2 - C3 - Bb2
            43, 41, 39, 38, // G2 - F2 - Eb2 - D2 -> resolves to C2
        };
        // Jazzy Zarathustra synth-brass lead (32 swung eighths = 4 bars).
        static const double leadLine[32] = {
            60, 0, 67, 0, 72, 72, 0, 76,   // C - G - C - E!
            75, 0, 72, 70, 67, 0, 63, 0,   // Eb! - C - Bb - G - Eb (blue jazz answer)
            65, 0, 72, 0, 77, 0, 76, 72,   // F - C - F - E - C
            74, 0, 75, 74, 70, 67, 0, 0,   // D - Eb - D - Bb - G
        };

        // 1. Warm Rhodes electric piano comping on syncopated jazz hits (beats 0, 3, 5).
        const bool compHit = (eighthInBar == 0 || eighthInBar == 3 || eighthInBar == 6);
        const double compEnv = compHit ? (std::min(1.0, subFrac * 24.0) * std::exp(-subFrac * 3.2)) : 0.0;
        double rhodesL = 0.0, rhodesR = 0.0;
        if (compEnv > 0.002) {
            const double tremolo = 0.85 + 0.15 * std::sin(TwoPi * 4.5 * t);
            for (int c = 0; c < 4; ++c) {
                const double hz = midiToHz(chords[bar][c]);
                // Classic Rhodes bell tine (FM-like 7x harmonic decay) + warm fundamental.
                const double tine = std::sin(TwoPi * hz * 7.0 * t) * 0.14 * std::exp(-subFrac * 14.0);
                const double tone = std::sin(TwoPi * hz * t) + 0.22 * std::sin(TwoPi * hz * 2.0 * t) + tine;
                const double pan = 0.25 + 0.18 * c;
                rhodesL += tone * (1.0 - pan);
                rhodesR += tone * pan;
            }
            const double gain = (m_musicMode == MusicMode::Idle ? 0.075 : 0.095) * compEnv * tremolo;
            rawL += rhodesL * gain;
            rawR += rhodesR * gain;
        }

        // 2. Plucky walking analog synth bass (warm saw + sub-sine).
        const double bassHz = midiToHz(walkBass[beatInt % 16]);
        const double bassEnv = std::min(1.0, beatFrac * 30.0) * std::exp(-beatFrac * 2.9);
        const double bassSaw = 2.0 * std::fmod(t * bassHz, 1.0) - 1.0;
        const double bassSub = std::sin(TwoPi * bassHz * t);
        const double bass = (bassSub * 0.65 + bassSaw * 0.35) * bassEnv *
                            (m_musicMode == MusicMode::Idle ? 0.18 : 0.26);
        rawL += bass;
        rawR += bass;

        // 3. Electronic muted-brass / synth lead playing the Zarathustra jazz riff.
        if (m_musicMode == MusicMode::Playing) {
            const double note = leadLine[swungEighth % 32];
            if (note > 0.0) {
                const double hz = midiToHz(note);
                const double vib = 1.0 + 0.004 * std::sin(TwoPi * 5.6 * t);
                const double env = std::min(1.0, subFrac * 18.0) * std::exp(-subFrac * 2.2);
                const double saw = 2.0 * std::fmod(t * hz * vib, 1.0) - 1.0;
                const double sig = (std::sin(TwoPi * hz * vib * t) * 0.55 + saw * 0.35 +
                                    std::sin(TwoPi * hz * 2.0 * vib * t) * 0.15) *
                                   env * 0.15;
                rawL += sig * 0.92;
                rawR += sig * 1.08;
            }
        }

        // 4. Electro-jazz swung drums: classic ride pattern (1, 2, 2-and, 3, 4, 4-and),
        // tight electronic kick, and crisp brushed rimshot on 2 & 4.
        const double secInSub = subFrac / (beatsPerSec * 2.0);
        const bool rideHit = (eighthInBar == 0 || eighthInBar == 2 || eighthInBar == 3 ||
                              eighthInBar == 4 || eighthInBar == 6 || eighthInBar == 7);
        if (rideHit) {
            const double metallic = std::sin(TwoPi * 3140.0 * t) * std::sin(TwoPi * 4720.0 * t) + noise * 0.45;
            const double rideGain = (m_musicMode == MusicMode::Idle ? 0.032 : 0.052);
            const double ride = metallic * std::exp(-secInSub * 42.0) * rideGain;
            rawL += ride * 0.75;
            rawR += ride * 1.25;
        }
        if (m_musicMode == MusicMode::Playing) {
            if (eighthInBar == 0 || eighthInBar == 5) {
                const double kFreq = 115.0 * std::exp(-secInSub * 32.0) + 46.0;
                const double kick = std::sin(TwoPi * kFreq * secInSub) * std::exp(-secInSub * 15.0) * 0.27;
                rawL += kick;
                rawR += kick;
            }
            if (eighthInBar == 2 || eighthInBar == 6) {
                const double rim = (std::sin(TwoPi * 420.0 * secInSub) * 0.4 + noise * 0.6) *
                                   std::exp(-secInSub * 34.0) * 0.14;
                rawL += rim * 1.1;
                rawR += rim * 0.9;
            }
        }
    } else {
        // Clock Tower 1.21 GW Multiball: Electro-jazz fusion "Ride of the Valkyries" (Wagner opera)!
        // Famous heroic galloping motif in E minor: B4-E5-G5-E5 / B4-G5-B5-D6
        static const double valkyrieLead[32] = {
            71, 0, 76, 71, 76, 79, 0, 76,
            79, 76, 79, 83, 0, 79, 83, 0,
            79, 0, 83, 79, 83, 86, 0, 83,
            86, 83, 81, 79, 76, 0, 74, 0,
        };
        static const double valkBass[4] = {40.0, 43.0, 47.0, 38.0}; // E2 - G2 - B2 - D2

        const double bassHz = midiToHz(valkBass[bar]);
        const double bEnv = std::exp(-subFrac * 4.2);
        const double bass = (std::sin(TwoPi * bassHz * t) * 0.55 + (2.0 * std::fmod(t * bassHz, 1.0) - 1.0) * 0.45) *
                            bEnv * 0.27;

        // Electric jazz-fusion synth-brass lead.
        double lead = 0.0;
        const double note = valkyrieLead[swungEighth % 32];
        if (note > 0.0) {
            const double hz = midiToHz(note);
            const double env = std::min(1.0, subFrac * 24.0) * std::exp(-subFrac * 2.5);
            const double saw1 = 2.0 * std::fmod(t * hz, 1.0) - 1.0;
            const double saw2 = 2.0 * std::fmod(t * hz * 1.005, 1.0) - 1.0;
            lead = (saw1 * 0.45 + saw2 * 0.35 + std::sin(TwoPi * hz * 0.5 * t) * 0.3) * env * 0.19;
        }

        // High-energy double-time electronic drums & ride.
        const double secInSub = subFrac / (beatsPerSec * 2.0);
        double drums = 0.0;
        if (eighthInBar % 2 == 0) {
            const double kFreq = 132.0 * std::exp(-secInSub * 38.0) + 46.0;
            drums += std::sin(TwoPi * kFreq * secInSub) * std::exp(-secInSub * 16.0) * 0.30;
        }
        if (eighthInBar == 2 || eighthInBar == 6) {
            drums += noise * std::exp(-secInSub * 24.0) * 0.18;
        } else {
            drums += noise * std::exp(-secInSub * 65.0) * 0.055;
        }

        rawL = bass + lead * 1.06 + drums;
        rawR = bass + lead * 0.94 + drums;
    }

    // Warm resonant low-pass filter gives the electronic jazz instruments velvet polish.
    const double alpha = m_musicMode == MusicMode::Multiball ? 0.46 : 0.34;
    m_lpStateL += alpha * (rawL - m_lpStateL);
    m_lpStateR += alpha * (rawR - m_lpStateR);

    outL = static_cast<float>(m_lpStateL * 0.74);
    outR = static_cast<float>(m_lpStateR * 0.74);
    m_synthSampleIndex += 1.0;
}

void AudioEngine::renderFrames(int16_t *outStereo, int frameCount) {
    QMutexLocker lock(&m_mutex);

    if (m_suspended) {
        std::memset(outStereo, 0, static_cast<size_t>(frameCount) * 2 * sizeof(int16_t));
        return;
    }

    const int modeKey = static_cast<int>(m_musicMode);
    const auto customTrackIt = m_customMusic.constFind(modeKey);
    const bool useCustomMusic = !m_musicMuted && customTrackIt != m_customMusic.constEnd() && !customTrackIt.value().isEmpty();

    for (int i = 0; i < frameCount; ++i) {
        // Gentle click-free fade-in when resuming from another workspace.
        if (m_fadeGain < 1.0f)
            m_fadeGain = std::min(1.0f, m_fadeGain + 0.0012f);

        float mixL = 0.0f;
        float mixR = 0.0f;

        // 1. Background music (either user's dropped-in track or built-in procedural synthwave).
        if (!m_musicMuted) {
            if (useCustomMusic) {
                const auto &track = customTrackIt.value();
                const int totalFrames = track.size() / 2;
                const int idx = static_cast<int>(m_customMusicCursor) % totalFrames;
                mixL += track[idx * 2] * 0.45f;
                mixR += track[idx * 2 + 1] * 0.45f;
                m_customMusicCursor += 1.0;
                if (m_customMusicCursor >= totalFrames)
                    m_customMusicCursor -= totalFrames;
            } else {
                float synthL = 0.0f, synthR = 0.0f;
                renderProceduralSynth(synthL, synthR);
                mixL += synthL;
                mixR += synthR;
            }
        }

        // 2. Active SFX voices.
        for (int v = m_voices.size() - 1; v >= 0; --v) {
            auto &voice = m_voices[v];
            const int totalFrames = voice.samples.size() / 2;
            const int idx = static_cast<int>(voice.cursor);
            if (idx >= totalFrames) {
                m_voices.removeAt(v);
                continue;
            }
            mixL += voice.samples[idx * 2] * voice.gain;
            mixR += voice.samples[idx * 2 + 1] * voice.gain;
            voice.cursor += voice.rate;
        }

        const float clampedL = softClip(mixL) * m_fadeGain;
        const float clampedR = softClip(mixR) * m_fadeGain;
        outStereo[i * 2] = static_cast<int16_t>(qBound(-32767.0f, clampedL * 32767.0f, 32767.0f));
        outStereo[i * 2 + 1] = static_cast<int16_t>(qBound(-32767.0f, clampedR * 32767.0f, 32767.0f));
    }
}
