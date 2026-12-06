#include "WaveformScanner.h"

#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#if QTAPE_HAVE_MULTIMEDIA
#include <QAudioBuffer>
#include <QAudioFormat>
#endif

namespace cyber {

namespace {

uint16_t readLE16(const uchar* p) {
    return uint16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
}

uint32_t readLE32(const uchar* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

QList<double> resamplePeaks(const QList<double>& raw, int bins) {
    if (raw.isEmpty() || bins <= 0) return {};
    QList<double> out(bins, 0.0);
    const int n = int(raw.size());
    double maxVal = 0.0;
    for (int b = 0; b < bins; ++b) {
        const int i0 = int((int64_t(b) * n) / bins);
        const int i1 = std::max(i0 + 1, int((int64_t(b + 1) * n) / bins));
        double peak = 0.0;
        for (int i = i0; i < std::min(n, i1); ++i)
            peak = std::max(peak, raw[i]);
        out[b] = peak;
        maxVal = std::max(maxVal, peak);
    }
    if (maxVal > 1e-6) {
        for (double& v : out)
            v = std::clamp(v / maxVal, 0.05, 1.0);
    }
    return out;
}

} // namespace

WaveformScanner::WaveformScanner(QObject* parent) : QObject(parent) {}

WaveformScanner::~WaveformScanner() {
    cancel();
}

void WaveformScanner::cancel() {
    ++m_generation;
    m_activeUrl.clear();
#if QTAPE_HAVE_MULTIMEDIA
    if (QAudioDecoder* old = std::exchange(m_decoder, nullptr)) {
        old->disconnect(this);
        old->stop();
        old->deleteLater();
    }
    m_rawPeaks.clear();
#endif
}

QList<double> WaveformScanner::scanWavDirect(const QString& localPath, int bins) {
    if (bins <= 0) return {};
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray hdr = file.read(12);
    if (hdr.size() < 12 || hdr.mid(0, 4) != "RIFF" || hdr.mid(8, 4) != "WAVE") return {};

    uint16_t audioFmt = 0;
    uint16_t channels = 0;
    uint16_t bps = 0;
    qint64 dataOffset = -1;
    qint64 dataBytes = 0;

    while (!file.atEnd()) {
        const qint64 chunkStart = file.pos();
        uchar chdr[8];
        if (file.read(reinterpret_cast<char*>(chdr), 8) != 8) break;
        const QByteArray id(reinterpret_cast<const char*>(chdr), 4);
        const uint32_t size = readLE32(chdr + 4);
        const qint64 nextPos = file.pos() + qint64(size) + (size & 1u);

        if (id == "fmt " && size >= 16) {
            const QByteArray fmt = file.read(16);
            if (fmt.size() >= 16) {
                const auto* p = reinterpret_cast<const uchar*>(fmt.constData());
                audioFmt = readLE16(p);
                channels = readLE16(p + 2);
                bps = readLE16(p + 14);
            }
        } else if (id == "data") {
            dataOffset = file.pos();
            dataBytes = std::min<qint64>(size, file.size() - dataOffset);
            break;
        }
        if (nextPos <= chunkStart) break;
        file.seek(nextPos);
    }

    if (dataOffset < 0 || dataBytes <= 0 || channels == 0 || (audioFmt != 1 && audioFmt != 3))
        return {};
    const int bytesPerSample = bps / 8;
    const int frameBytes = bytesPerSample * channels;
    if (frameBytes <= 0 || (bps != 8 && bps != 16 && bps != 24 && bps != 32)) return {};

    const qint64 totalFrames = dataBytes / frameBytes;
    if (totalFrames <= 0) return {};

    QList<double> peaks(bins, 0.0);
    double globalMax = 0.0;

    // Sample up to 64 frames per bin evenly spaced so even multi-GB WAVs finish in <5 ms
    for (int b = 0; b < bins; ++b) {
        const qint64 f0 = (qint64(b) * totalFrames) / bins;
        const qint64 f1 = std::max(f0 + 1, (qint64(b + 1) * totalFrames) / bins);
        const qint64 span = f1 - f0;
        const int probes = int(std::min<qint64>(span, 64));
        const qint64 step = std::max<qint64>(1, span / probes);
        double binPeak = 0.0;

        for (int p = 0; p < probes; ++p) {
            const qint64 frameIdx = f0 + p * step;
            file.seek(dataOffset + frameIdx * frameBytes);
            uchar buf[16];
            if (file.read(reinterpret_cast<char*>(buf), std::min(frameBytes, 16)) < bytesPerSample)
                break;
            double sample = 0.0;
            if (audioFmt == 3 && bps == 32) {
                float fv = 0.f;
                std::memcpy(&fv, buf, sizeof(float));
                sample = std::abs(double(fv));
            } else if (bps == 16) {
                const int16_t sv = int16_t(uint16_t(buf[0]) | (uint16_t(buf[1]) << 8));
                sample = std::abs(double(sv)) / 32768.0;
            } else if (bps == 24) {
                int32_t sv = int32_t(buf[0]) | (int32_t(buf[1]) << 8) | (int32_t(buf[2]) << 16);
                if (sv & 0x800000) sv |= ~0xFFFFFF;
                sample = std::abs(double(sv)) / 8388608.0;
            } else if (bps == 8) {
                sample = std::abs(double(int(buf[0]) - 128)) / 128.0;
            } else if (bps == 32) {
                const int32_t sv = int32_t(readLE32(buf));
                sample = std::abs(double(sv)) / 2147483648.0;
            }
            binPeak = std::max(binPeak, sample);
        }
        peaks[b] = binPeak;
        globalMax = std::max(globalMax, binPeak);
    }

    if (globalMax <= 1e-6) return {};
    for (double& v : peaks)
        v = std::clamp(v / globalMax, 0.05, 1.0);
    return peaks;
}

void WaveformScanner::cacheAndEmit(const QUrl& url, const QList<double>& envelope) {
    if (envelope.isEmpty()) return;
    const QString key = url.toString();
    if (!m_cache.contains(key)) {
        m_cacheOrder.append(key);
        while (m_cacheOrder.size() > kMaxCacheEntries)
            m_cache.remove(m_cacheOrder.takeFirst());
    }
    m_cache.insert(key, envelope);
    emit envelopeReady(url, envelope);
}

void WaveformScanner::scan(const QUrl& url, qint64 knownDurationMs) {
    cancel();
    if (!url.isValid() || !url.isLocalFile()) return;

    const QString key = url.toString();
    if (m_cache.contains(key)) {
        emit envelopeReady(url, m_cache.value(key));
        return;
    }

    m_activeUrl = url;
    const QString localPath = url.toLocalFile();
    const QString ext = QFileInfo(localPath).suffix().toLower();
    if (ext == QStringLiteral("wav")) {
        const quint64 gen = m_generation;
        const QPointer<WaveformScanner> self(this);
        QThreadPool::globalInstance()->start([self, gen, url, localPath]() {
            const QList<double> env = scanWavDirect(localPath, kWaveformBins);
            if (!self || env.isEmpty()) return;
            QMetaObject::invokeMethod(
                self,
                [self, gen, url, env]() {
                    if (!self || self->m_generation != gen) return;
                    self->cacheAndEmit(url, env);
                },
                Qt::QueuedConnection);
        });
        return;
    }

#if QTAPE_HAVE_MULTIMEDIA
    startDecoderScan(url, knownDurationMs);
#else
    Q_UNUSED(knownDurationMs);
#endif
}

#if QTAPE_HAVE_MULTIMEDIA

void WaveformScanner::startDecoderScan(const QUrl& url, qint64 knownDurationMs) {
    Q_UNUSED(knownDurationMs);
    m_rawPeaks.clear();
    m_rawPeaks.reserve(4096);
    const quint64 gen = m_generation;
    auto* decoder = new QAudioDecoder(this);
    m_decoder = decoder;
    QAudioFormat fmt;
    fmt.setSampleRate(8000); // lightweight downsample for fast overview scanning
    fmt.setChannelCount(1);
    fmt.setSampleFormat(QAudioFormat::Float);
    decoder->setAudioFormat(fmt);
    decoder->setSource(url);
    connect(decoder, &QAudioDecoder::bufferReady, this, [this, decoder, gen]() {
        if (m_generation != gen || m_decoder != decoder) return;
        onBufferReady();
    });
    connect(decoder, &QAudioDecoder::finished, this, [this, decoder, gen]() {
        if (m_generation != gen || m_decoder != decoder) return;
        onDecoderFinished();
    });
    connect(decoder, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), this,
            [this, decoder, gen](QAudioDecoder::Error) {
                if (m_generation != gen || m_decoder != decoder) return;
                if (QAudioDecoder* old = std::exchange(m_decoder, nullptr)) {
                    old->disconnect(this);
                    old->deleteLater();
                }
                m_rawPeaks.clear();
            });
    decoder->start();
}

void WaveformScanner::onBufferReady() {
    if (!m_decoder) return;
    while (m_decoder && m_decoder->bufferAvailable()) {
        const QAudioBuffer buf = m_decoder->read();
        if (!buf.isValid()) continue;
        const int frames = int(buf.frameCount());
        const int ch = buf.format().channelCount();
        if (frames <= 0 || ch <= 0) continue;
        double peak = 0.0;
        if (buf.format().sampleFormat() == QAudioFormat::Float) {
            const float* src = buf.constData<float>();
            if (!src) continue;
            const int total = frames * ch;
            for (int i = 0; i < total; i += ch)
                peak = std::max(peak, std::abs(double(src[i])));
        } else {
            const auto* bytes = buf.constData<char>();
            const int bps = buf.format().bytesPerSample();
            if (!bytes || bps <= 0) continue;
            for (int f = 0; f < frames; f += 4)
                peak = std::max(
                    peak,
                    std::abs(double(buf.format().normalizedSampleValue(bytes + f * ch * bps))));
        }
        m_rawPeaks.append(peak);
    }
}

void WaveformScanner::onDecoderFinished() {
    const QUrl doneUrl = m_activeUrl;
    const QList<double> env = resamplePeaks(m_rawPeaks, kWaveformBins);
    m_rawPeaks.clear();
    if (QAudioDecoder* old = std::exchange(m_decoder, nullptr)) {
        old->disconnect(this);
        old->deleteLater();
    }
    if (doneUrl.isValid() && !env.isEmpty()) cacheAndEmit(doneUrl, env);
}

#endif // QTAPE_HAVE_MULTIMEDIA

} // namespace cyber
