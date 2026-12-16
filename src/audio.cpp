#include "audio.h"
#include <QFile>
#include <QJsonArray>
#include <QtEndian>
#include <algorithm>
#include <limits>
#include <cmath>

bool Mixer::reset(QVector<qint16> pcm, const QJsonObject &mapping) {
    voices.fill({});
    keys.fill({});
    releases.fill({});
    fallback = {};
    fallbackRelease = {};
    samples.clear();
    if (pcm.isEmpty() || mapping.size() > 255) return false;
    if (mapping.isEmpty()) {
        if (pcm.size() > 48000) return false;
        fallback = {0, pcm.size()};
    }
    for (auto it = mapping.begin(); it != mapping.end(); ++it) {
        bool valid = false;
        const int key = it.key().toInt(&valid);
        const auto segment = it.value().toArray();
        if (!valid || key < 1 || key >= int(keys.size())
            || (segment.size() != 2 && segment.size() != 4)) return false;
        for (int i = 0; i < segment.size(); i += 2) {
            const qint64 offset = segment[i].toInteger(-1), length = segment[i + 1].toInteger(-1);
            if (offset < 0 || length < 1 || length > 48000 || offset > pcm.size()
                || length > pcm.size() - offset) return false;
            (i == 0 ? keys : releases)[key] = {qsizetype(offset), qsizetype(length)};
        }
        if (!fallback.length) fallback = keys[key];
        if (!fallbackRelease.length) fallbackRelease = releases[key];
    }
    if (keys[30].length) fallback = keys[30];
    if (releases[30].length) fallbackRelease = releases[30];
    samples = std::move(pcm);
    return true;
}

void Mixer::amplify() {
    const auto peak = [this](const Segment &segment) {
        int maximum = 0;
        for (qsizetype i = segment.offset; i < segment.offset + segment.length; ++i)
            maximum = std::max(maximum, std::abs(int(samples[i])));
        return maximum;
    };
    const auto gainFor = [&peak](const Segment &press, const Segment &release) {
        const int maximum = std::max(peak(press), peak(release));
        // Preserve each key's press/release balance and cap noise amplification at +18 dB.
        return maximum ? std::clamp(24576.0f / maximum, 1.0f, 8.0f) : 1.0f;
    };
    for (size_t i = 0; i < keys.size(); ++i)
        keys[i].gain = releases[i].gain = gainFor(keys[i], releases[i]);
    fallback.gain = fallbackRelease.gain = gainFor(fallback, fallbackRelease);
}

bool Mixer::play(unsigned key, bool released) {
    if (samples.isEmpty()) return false;
    const auto &segments = released ? releases : keys;
    const auto segment = key < segments.size() && segments[key].length ? segments[key]
        : (released ? fallbackRelease : fallback);
    if (!segment.length) return false;
    for (auto &voice : voices) {
        if (voice.position >= voice.end) {
            voice = {segment.offset, segment.offset + segment.length, segment.gain};
            return true;
        }
    }
    // shortcut: drop presses beyond eight concurrent voices instead of queuing late audio.
    return false;
}

void Mixer::render(qint16 *output, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        float mixed = 0;
        for (auto &voice : voices)
            if (voice.position < voice.end) mixed += samples[voice.position++] * voice.gain;
        // A zero-lookahead soft knee controls overlapping transients without adding latency.
        if (std::abs(mixed) > 28000) {
            const float excess = std::abs(mixed) - 28000;
            mixed = std::copysign(28000 + 4767 * excess / (4767 + excess), mixed);
        }
        output[i] = qToLittleEndian<qint16>(qBound(-32768, int(mixed), 32767) * volume / 100);
    }
}

QVector<qint16> Mixer::decode(const QByteArray &wav) {
    if (wav.size() < 44 || wav.size() > MaxWavBytes || wav.first(4) != "RIFF"
        || wav.mid(8, 4) != "WAVE") return {};
    bool format = false;
    QVector<qint16> samples;
    for (qsizetype offset = 12; offset + 8 <= wav.size();) {
        const auto length = qFromLittleEndian<quint32>(wav.constData() + offset + 4);
        const auto begin = offset + 8;
        if (length > quint64(wav.size() - begin)) return {};
        if (wav.mid(offset, 4) == "fmt ") {
            if (length < 16) return {};
            const auto *p = wav.constData() + begin;
            format = qFromLittleEndian<quint16>(p) == 1
                && qFromLittleEndian<quint16>(p + 2) == 1
                && qFromLittleEndian<quint32>(p + 4) == 48000
                && qFromLittleEndian<quint16>(p + 12) == 2
                && qFromLittleEndian<quint16>(p + 14) == 16;
        } else if (wav.mid(offset, 4) == "data") {
            if (!format || length % 2 || length == 0) return {};
            samples.resize(length / 2);
            for (qsizetype i = 0; i < samples.size(); ++i)
                samples[i] = qFromLittleEndian<qint16>(wav.constData() + begin + i * 2);
            return samples;
        }
        offset = begin + length + (length & 1);
    }
    return {};
}

bool Audio::start(const QString &path, const QJsonObject &mapping) {
    stop();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > Mixer::MaxWavBytes) {
        loadError = "Cannot read sound. Select another sound and try again.";
        return false;
    }
    auto samples = Mixer::decode(file.readAll());
    if (!mixer.reset(std::move(samples), mapping)) {
        loadError = "Invalid sound or key mapping: expected mapped 48 kHz mono 16-bit PCM WAV.";
        return false;
    }
    mixer.amplify();
    loop = pa_threaded_mainloop_new();
    if (!loop) { loadError = "Cannot create audio event loop."; return false; }
    context = pa_context_new(pa_threaded_mainloop_get_api(loop), "Omonkey");
    if (!context) { loadError = "Cannot create audio connection."; return false; }
    pa_context_set_state_callback(context, contextChanged, this);
    if (pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0) {
        failure = pa_context_errno(context);
        return false;
    }
    if (pa_threaded_mainloop_start(loop) < 0) {
        loadError = "Cannot start audio event loop.";
        return false;
    }
    running = true;
    return true;
}

void Audio::stop() {
    if (running) pa_threaded_mainloop_stop(loop);
    running = false;
    if (stream) {
        pa_stream_set_state_callback(stream, nullptr, nullptr);
        pa_stream_set_write_callback(stream, nullptr, nullptr);
        pa_stream_disconnect(stream);
        pa_stream_unref(stream);
        stream = nullptr;
    }
    if (context) {
        pa_context_set_state_callback(context, nullptr, nullptr);
        pa_context_disconnect(context);
        pa_context_unref(context);
        context = nullptr;
    }
    if (loop) { pa_threaded_mainloop_free(loop); loop = nullptr; }
    isReady = false;
    pendingPreview = false;
    failure = 0;
    loadError.clear();
}

void Audio::fail(int code) {
    isReady = false;
    if (!failure.exchange(code)) emit healthChanged();
}

void Audio::contextChanged(pa_context *context, void *data) {
    auto *audio = static_cast<Audio *>(data);
    const auto state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY) {
        const pa_sample_spec format{PA_SAMPLE_S16LE, 48000, 1};
        audio->stream = pa_stream_new(context, "Keyboard feedback", &format, nullptr);
        if (!audio->stream) { audio->fail(pa_context_errno(context)); return; }
        pa_stream_set_state_callback(audio->stream, streamChanged, audio);
        pa_stream_set_write_callback(audio->stream, write, audio);
        // Request a 10 ms overall target; the server and hardware decide actual latency.
        const pa_buffer_attr buffer{4096, 960, 0, 240, uint32_t(-1)};
        pa_cvolume volume;
        pa_cvolume_set(&volume, 1, pa_sw_volume_from_linear(0.35));
        if (pa_stream_connect_playback(audio->stream, nullptr, &buffer,
                                       PA_STREAM_ADJUST_LATENCY, &volume, nullptr) < 0)
            audio->fail(pa_context_errno(context));
    } else if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
        audio->fail(PA_ERR_CONNECTIONTERMINATED);
    }
}

void Audio::streamChanged(pa_stream *stream, void *data) {
    auto *audio = static_cast<Audio *>(data);
    const auto state = pa_stream_get_state(stream);
    if (state == PA_STREAM_FAILED || state == PA_STREAM_TERMINATED)
        audio->fail(PA_ERR_BADSTATE);
    else if (state == PA_STREAM_READY && !audio->outputFailed()) {
        audio->isReady = true;
        emit audio->healthChanged();
    }
}

void Audio::write(pa_stream *stream, size_t bytes, void *data) {
    auto *audio = static_cast<Audio *>(data);
    if (audio->pendingPreview.exchange(false)) audio->mixer.play();
    while (bytes >= 2) {
        void *buffer = nullptr;
        size_t count = std::min(bytes, size_t(4096));
        if (pa_stream_begin_write(stream, &buffer, &count) < 0 || !buffer) {
            audio->fail(PA_ERR_IO);
            return;
        }
        count -= count % 2;
        if (!count) { pa_stream_cancel_write(stream); return; }
        audio->mixer.render(static_cast<qint16 *>(buffer), count / 2);
        if (pa_stream_write(stream, buffer, count, nullptr, 0, PA_SEEK_RELATIVE) < 0) {
            audio->fail(PA_ERR_IO);
            return;
        }
        bytes -= count;
    }
}

void Audio::setVolume(int percent) {
    if (running) pa_threaded_mainloop_lock(loop);
    mixer.volume = qBound(0, percent, 100);
    if (running) pa_threaded_mainloop_unlock(loop);
}

void Audio::play(unsigned key, bool released, bool preview) {
    if (!loop || !running) return;
    pa_threaded_mainloop_lock(loop);
    if (isReady) mixer.play(key, released);
    else if (preview) pendingPreview = true;
    pa_threaded_mainloop_unlock(loop);
}

QString Audio::error() const {
    if (!loadError.isEmpty()) return loadError;
    const auto code = failure.load();
    return code ? QString("Audio output failed: %1. Check PipeWire/PulseAudio and toggle Omonkey off/on.")
                      .arg(QString::fromUtf8(pa_strerror(code))) : QString();
}
