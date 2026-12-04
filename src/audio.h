#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <QJsonObject>
#include <array>
#include <atomic>
#include <pulse/pulseaudio.h>

struct Mixer {
    static constexpr qint64 MaxWavBytes = 16 * 1024 * 1024;
    struct Segment { qsizetype offset = 0; qsizetype length = 0; float gain = 1; };
    struct Voice { qsizetype position = 0; qsizetype end = 0; float gain = 1; };
    QVector<qint16> samples;
    std::array<Segment, 256> keys{};
    std::array<Segment, 256> releases{};
    std::array<Voice, 8> voices{};
    Segment fallback;
    Segment fallbackRelease;
    int volume = 100;
    bool reset(QVector<qint16> pcm, const QJsonObject &mapping = {});
    void amplify();
    bool play(unsigned key = 30, bool released = false);
    void render(qint16 *output, size_t count);
    static QVector<qint16> decode(const QByteArray &wav);
};

class Audio final {
public:
    ~Audio() { stop(); }
    bool start(const QString &path, const QJsonObject &mapping = {});
    void stop();
    void play(unsigned key = 30, bool released = false, bool preview = false);
    void setVolume(int percent);
    bool active() const { return loop != nullptr; }
    bool ready() const { return isReady.load(); }
    QString error() const;
private:
    static void contextChanged(pa_context *, void *);
    static void streamChanged(pa_stream *, void *);
    static void write(pa_stream *, size_t, void *);
    pa_threaded_mainloop *loop = nullptr;
    pa_context *context = nullptr;
    pa_stream *stream = nullptr;
    bool running = false;
    std::atomic<bool> isReady{false};
    std::atomic<bool> pendingPreview{false};
    std::atomic<int> failure{0};
    QString loadError;
    Mixer mixer;
};
