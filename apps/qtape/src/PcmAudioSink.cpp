#include "PcmAudioSink.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

#if QTAPE_HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioSink>
#include <QMediaDevices>
#include <QMutexLocker>
#endif

namespace cyber {

namespace {

bool detectHeadlessEnvironment() {
    if (qEnvironmentVariableIsSet("QMLTUI_RUNNER_SCRIPT") ||
        qEnvironmentVariableIsSet("QMLTUI_RUNNER_EVAL") ||
        qEnvironmentVariableIsSet("QMLTUI_RUNNER_CAPTURE_AFTER_MS")) {
        return !qEnvironmentVariableIsSet("QMLTUI_RUNNER_LIVE");
    }
    if (qEnvironmentVariable("QT_QPA_PLATFORM")
            .compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0) {
        return true;
    }
    if (qEnvironmentVariableIsSet("QTAPE_SILENT_SINK")) return true;
    return false;
}

} // namespace

#if QTAPE_HAVE_MULTIMEDIA

PcmAudioSink::RingDevice::RingDevice(int sampleRate, bool useInt16, QObject* parent)
    : QIODevice(parent), m_useInt16(useInt16) {
    // 400 ms stereo float ring buffer (~38400 floats at 48 kHz)
    const size_t capacitySamples = size_t(std::max(8000, sampleRate)) * 2 * 4 / 10;
    m_ring.resize(capacitySamples, 0.f);
    open(QIODevice::ReadOnly);
}

void PcmAudioSink::RingDevice::pushStereoFloat(const float* data, int frames) {
    if (!data || frames <= 0 || m_ring.empty()) return;
    const size_t incoming = size_t(frames) * 2;
    const size_t cap = m_ring.size();
    QMutexLocker lock(&m_mutex);

    // If incoming exceeds remaining space, drop oldest samples to keep latency tight
    if (incoming >= cap) {
        const size_t skip = incoming - cap;
        std::memcpy(m_ring.data(), data + skip, cap * sizeof(float));
        m_readPos = 0;
        m_writePos = 0;
        m_count = cap;
        return;
    }
    const size_t freeSpace = cap - m_count;
    if (incoming > freeSpace) {
        const size_t drop = incoming - freeSpace;
        m_readPos = (m_readPos + drop) % cap;
        m_count -= drop;
    }
    const size_t first = std::min(incoming, cap - m_writePos);
    std::memcpy(m_ring.data() + m_writePos, data, first * sizeof(float));
    if (incoming > first)
        std::memcpy(m_ring.data(), data + first, (incoming - first) * sizeof(float));
    m_writePos = (m_writePos + incoming) % cap;
    m_count += incoming;
}

void PcmAudioSink::RingDevice::clear() {
    QMutexLocker lock(&m_mutex);
    m_readPos = m_writePos = m_count = 0;
}

qint64 PcmAudioSink::RingDevice::bytesAvailable() const {
    const qint64 bytesPerSample = m_useInt16 ? 2 : 4;
    QMutexLocker lock(&m_mutex);
    // Report at least one chunk available so pull-mode QAudioSink stays continuously clocked
    return std::max<qint64>(qint64(m_count) * bytesPerSample, 4096);
}

qint64 PcmAudioSink::RingDevice::readData(char* data, qint64 maxSize) {
    if (!data || maxSize <= 0) return 0;
    const int bytesPerSample = m_useInt16 ? 2 : 4;
    const size_t wantedSamples = size_t(maxSize / bytesPerSample) & ~size_t(1); // stereo-aligned
    if (wantedSamples == 0) return 0;

    QMutexLocker lock(&m_mutex);
    const size_t available = std::min(wantedSamples, m_count);
    const size_t cap = m_ring.size();

    if (!m_useInt16) {
        auto* out = reinterpret_cast<float*>(data);
        for (size_t i = 0; i < available; ++i) {
            out[i] = m_ring[m_readPos];
            m_readPos = (m_readPos + 1) % cap;
        }
        m_count -= available;
        if (available < wantedSamples)
            std::memset(out + available, 0, (wantedSamples - available) * sizeof(float));
    } else {
        auto* out = reinterpret_cast<int16_t*>(data);
        for (size_t i = 0; i < available; ++i) {
            const float s = std::clamp(m_ring[m_readPos], -1.f, 1.f);
            out[i] = int16_t(std::lround(s * 32767.f));
            m_readPos = (m_readPos + 1) % cap;
        }
        m_count -= available;
        if (available < wantedSamples)
            std::memset(out + available, 0, (wantedSamples - available) * sizeof(int16_t));
    }
    return qint64(wantedSamples) * bytesPerSample;
}

#endif // QTAPE_HAVE_MULTIMEDIA

PcmAudioSink::PcmAudioSink(QObject* parent)
    : QObject(parent), m_headlessDisabled(detectHeadlessEnvironment()) {}

PcmAudioSink::~PcmAudioSink() {
    stop();
}

bool PcmAudioSink::isActive() const {
#if QTAPE_HAVE_MULTIMEDIA
    return m_sink != nullptr && !m_paused;
#else
    return false;
#endif
}

void PcmAudioSink::ensureStarted(int sampleRate) {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_headlessDisabled) return;
    const int sr = sampleRate > 0 ? sampleRate : 48000;
    if (m_sink && m_requestedSampleRate == sr) {
        if (m_paused) resume();
        return;
    }
    stop();

    const QAudioDevice dev = QMediaDevices::defaultAudioOutput();
    if (dev.isNull()) return;

    QAudioFormat fmt;
    fmt.setSampleRate(sr);
    fmt.setChannelCount(2);
    fmt.setSampleFormat(QAudioFormat::Float);
    bool useInt16 = false;
    if (!dev.isFormatSupported(fmt)) {
        fmt.setSampleFormat(QAudioFormat::Int16);
        useInt16 = true;
        if (!dev.isFormatSupported(fmt)) {
            fmt = dev.preferredFormat();
            useInt16 = (fmt.sampleFormat() == QAudioFormat::Int16);
        }
    }

    m_requestedSampleRate = sr;
    m_sampleRate = fmt.sampleRate() > 0 ? fmt.sampleRate() : sr;
    m_device = new RingDevice(m_sampleRate, useInt16, this);
    m_sink = new QAudioSink(dev, fmt, this);
    m_sink->setBufferSize(m_sampleRate * 2 * (useInt16 ? 2 : 4) / 10); // ~100 ms hardware buffer
    m_paused = false;
    m_sink->start(m_device);
#else
    Q_UNUSED(sampleRate);
#endif
}

void PcmAudioSink::writeStereoFloat(const float* interleavedStereo, int frameCount) {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_headlessDisabled || !m_device || !interleavedStereo || frameCount <= 0) return;
    m_device->pushStereoFloat(interleavedStereo, frameCount);
#else
    Q_UNUSED(interleavedStereo);
    Q_UNUSED(frameCount);
#endif
}

void PcmAudioSink::pause() {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_sink && !m_paused) {
        m_sink->suspend();
        m_paused = true;
    }
#endif
}

void PcmAudioSink::resume() {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_sink && m_paused) {
        m_sink->resume();
        m_paused = false;
    }
#endif
}

void PcmAudioSink::flush() {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_device) m_device->clear();
#endif
}

void PcmAudioSink::stop() {
#if QTAPE_HAVE_MULTIMEDIA
    QAudioSink* oldSink = std::exchange(m_sink, nullptr);
    RingDevice* oldDevice = std::exchange(m_device, nullptr);
    m_paused = false;
    m_requestedSampleRate = 0;
    if (oldSink) {
        oldSink->stop();
        delete oldSink;
    }
    if (oldDevice) {
        oldDevice->close();
        delete oldDevice;
    }
#endif
}

} // namespace cyber
