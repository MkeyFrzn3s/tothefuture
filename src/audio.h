#pragma once

#include <QAudioSink>
#include <QHash>
#include <QIODevice>
#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QVector>
#include <cstdint>
#include <memory>

enum class SoundEffect {
    FlipperUp,
    FlipperDown,
    Bumper,
    Slingshot,
    Rollover,
    DropTarget,
    RampShot,
    SaucerLock,
    Lightning,
    Launch,
    Kickback,
    Tilt,
    Drain,
    ChapterComplete,
    GameOver
};

enum class MusicMode {
    Idle,
    Playing,
    Multiball
};

// Real-time stereo PCM audio mixer with procedural mechanical pinball SFX,
// dynamic 80s synthwave soundtrack, and optional custom audio drop-in overrides
// from ~/.config/tothefuture/audio/ (decoded via ffmpeg when present).
class AudioEngine : public QObject {
    Q_OBJECT

public:
    static constexpr int SampleRate = 44100;

    explicit AudioEngine(const QString &customDir = {}, bool enableOutput = true, QObject *parent = nullptr);
    ~AudioEngine() override;

    void playSfx(SoundEffect sfx, float volume = 0.85f, float pitch = 1.0f);
    void setMusicMode(MusicMode mode);
    void setSfxMuted(bool muted);
    void setMusicMuted(bool muted);
    void setSuspended(bool suspended);
    bool sfxMuted() const { return m_sfxMuted; }
    bool musicMuted() const { return m_musicMuted; }
    bool isSuspended() const { return m_suspended; }

    QString customAudioDir() const { return m_customDir; }
    QStringList loadedCustomFiles() const { return m_loadedCustomFiles; }
    QString audioError() const { return m_audioError; }
    void reloadCustomAudio();

    // Renders stereo float frames into an int16 interleaved buffer (also used by tests).
    void renderFrames(int16_t *outStereo, int frameCount);

private:
    struct ActiveVoice {
        QVector<float> samples; // interleaved stereo
        double cursor = 0.0;
        double rate = 1.0;
        float gain = 1.0f;
    };

    class MixerDevice : public QIODevice {
    public:
        explicit MixerDevice(AudioEngine *engine, QObject *parent = nullptr);
        qint64 readData(char *data, qint64 maxlen) override;
        qint64 writeData(const char *, qint64) override { return 0; }
        qint64 bytesAvailable() const override { return 16384; }

    private:
        AudioEngine *m_engine;
    };

    void synthesizeBuiltInSfx();
    QVector<float> decodeCustomFile(const QString &path) const;
    QString findCustomFile(const QString &stem) const;
    void renderProceduralSynth(float &outL, float &outR);

    QString m_customDir;
    QStringList m_loadedCustomFiles;
    QString m_audioError;

    mutable QMutex m_mutex;
    QHash<int, QVector<float>> m_builtInSfx;
    QHash<int, QVector<float>> m_customSfx;
    QHash<int, QVector<float>> m_customMusic;
    QVector<ActiveVoice> m_voices;

    MusicMode m_musicMode = MusicMode::Idle;
    bool m_sfxMuted = false;
    bool m_musicMuted = false;
    bool m_suspended = false;
    float m_fadeGain = 1.0f;

    double m_customMusicCursor = 0.0;
    double m_synthSampleIndex = 0.0;
    double m_lpStateL = 0.0;
    double m_lpStateR = 0.0;
    unsigned int m_noiseState = 0x12101985u;

    std::unique_ptr<QAudioSink> m_sink;
    std::unique_ptr<MixerDevice> m_device;
};
