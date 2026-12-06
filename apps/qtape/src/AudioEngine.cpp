#include "AudioEngine.h"

#include <QFileInfo>
#include <QMetaObject>
#include <QPointer>
#include <QThreadPool>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <utility>

#if QTAPE_HAVE_IMAGE
#include <QColor>
#endif

#if QTAPE_HAVE_MULTIMEDIA
#include <QAudioBuffer>
#include <QAudioBufferOutput>
#include <QAudioSource>
#include <QIODevice>
#include <QMediaDevices>
#include <QMediaMetaData>
#endif

using namespace cyber;

namespace {

constexpr int kTickMs = 33;
constexpr int kDemoSampleRate = 48000;
constexpr float kSqrt2f = 1.41421356f;
constexpr float kBandAttack = 0.6f;
constexpr float kBandRelease = 0.2f;
constexpr float kPeakGravity = 0.02f;
constexpr float kVuAttack = 0.65f;
constexpr float kVuRelease = 0.12f;
constexpr float kScopeFade = 0.8f;
constexpr float kScopeBlend = 0.6f;
constexpr float kIdleThreshold = 0.005f;
constexpr int kMaxStaleTicks = 6;
constexpr size_t kMaxPendingSeconds = 1;
constexpr int kMaxHistoryDepth = 256;
constexpr double kLowPassPresets[] = {0.0, 8000.0, 4000.0, 2000.0, 1000.0, 600.0, 300.0, 150.0};
constexpr int kLowPassPresetCount = int(sizeof(kLowPassPresets) / sizeof(kLowPassPresets[0]));
constexpr int kTimebaseStrides[] = {1, 2, 4, 8};
constexpr int kTimebaseCount = int(sizeof(kTimebaseStrides) / sizeof(kTimebaseStrides[0]));

template <size_t N> QVariantList toVariantList(const std::array<float, N>& values) {
    QVariantList list;
    list.reserve(int(N));
    for (float v : values)
        list.append(double(v));
    return list;
}

template <size_t N> QList<double> toDoubleList(const std::array<float, N>& values) {
    QList<double> list;
    list.reserve(int(N));
    for (float v : values)
        list.append(double(v));
    return list;
}

bool isMonitorDeviceName(const QString& name) {
    const QString lower = name.toLower();
    return lower.contains(QStringLiteral("monitor")) ||
           lower.contains(QStringLiteral("loopback")) ||
           lower.contains(QStringLiteral("stereo mix")) ||
           lower.contains(QStringLiteral("blackhole"));
}

#if QTAPE_HAVE_IMAGE
// Procedurally renders a 64x64 retro cassette-tape album cover for Demo tracks.
QImage paintDemoCassetteArt(int presetIndex) {
    constexpr int W = 64;
    constexpr int H = 64;
    QImage img(W, H, QImage::Format_RGBA8888);

    struct Palette {
        QRgb skyTop, skyBot, shell, stripe, accent;
    };
    static constexpr Palette kPalettes[6] = {
        {qRgb(18, 12, 48), qRgb(74, 18, 86), qRgb(30, 34, 42), qRgb(245, 185, 45),
         qRgb(0, 235, 175)},
        {qRgb(42, 10, 16), qRgb(110, 28, 18), qRgb(32, 30, 30), qRgb(255, 110, 30),
         qRgb(255, 225, 65)},
        {qRgb(8, 18, 32), qRgb(16, 48, 76), qRgb(24, 30, 38), qRgb(45, 180, 255),
         qRgb(235, 65, 200)},
        {qRgb(12, 28, 16), qRgb(24, 72, 34), qRgb(28, 34, 28), qRgb(95, 240, 120),
         qRgb(240, 215, 70)},
        {qRgb(28, 12, 44), qRgb(92, 20, 120), qRgb(36, 32, 44), qRgb(255, 70, 180),
         qRgb(70, 240, 255)},
        {qRgb(34, 24, 18), qRgb(84, 58, 36), qRgb(44, 38, 32), qRgb(235, 185, 125),
         qRgb(150, 215, 195)},
    };
    const Palette& p = kPalettes[std::clamp(presetIndex, 0, 5)];

    for (int y = 0; y < H; ++y) {
        const double t = double(y) / double(H - 1);
        const int r = int(qRed(p.skyTop) + (qRed(p.skyBot) - qRed(p.skyTop)) * t);
        const int g = int(qGreen(p.skyTop) + (qGreen(p.skyBot) - qGreen(p.skyTop)) * t);
        const int b = int(qBlue(p.skyTop) + (qBlue(p.skyBot) - qBlue(p.skyTop)) * t);
        for (int x = 0; x < W; ++x)
            img.setPixel(x, y, qRgb(r, g, b));
    }

    // Cassette shell body (x: 6..57, y: 14..50)
    for (int y = 14; y <= 50; ++y) {
        for (int x = 6; x <= 57; ++x) {
            const bool border = (x == 6 || x == 57 || y == 14 || y == 50);
            img.setPixel(x, y, border ? p.accent : p.shell);
        }
    }
    // Label band (x: 10..53, y: 18..36)
    for (int y = 18; y <= 36; ++y) {
        for (int x = 10; x <= 53; ++x) {
            if (y <= 21)
                img.setPixel(x, y, p.stripe);
            else if (y == 22 || y == 23)
                img.setPixel(x, y, p.accent);
            else
                img.setPixel(x, y, qRgb(235, 232, 224));
        }
    }
    // Dark window + two glowing tape reels (centers at (22, 31) and (42, 31))
    for (int y = 26; y <= 36; ++y)
        for (int x = 16; x <= 47; ++x)
            img.setPixel(x, y, qRgb(16, 18, 24));
    for (int cx : {22, 42}) {
        for (int y = 26; y <= 36; ++y) {
            for (int x = cx - 5; x <= cx + 5; ++x) {
                const int dx = x - cx;
                const int dy = y - 31;
                const int d2 = dx * dx + dy * dy;
                if (d2 <= 4)
                    img.setPixel(x, y, qRgb(16, 18, 24));
                else if (d2 <= 16)
                    img.setPixel(x, y, p.accent);
                else if (d2 <= 23)
                    img.setPixel(x, y, p.stripe);
            }
        }
    }
    // Bottom tape trapezoid
    for (int y = 42; y <= 49; ++y) {
        const int inset = (50 - y) / 2;
        for (int x = 16 + inset; x <= 47 - inset; ++x)
            img.setPixel(x, y, qRgb(18, 20, 26));
    }
    return img;
}
#endif

} // namespace

QString AudioEngine::TrackEntry::effectiveTitle() const {
    if (!meta.title.isEmpty()) return meta.title;
    if (!titleHint.isEmpty()) return titleHint;
    return displayNameFor(url);
}

QString AudioEngine::TrackEntry::effectiveArtist() const {
    if (!meta.artist.isEmpty()) return meta.artist;
    return artistHint;
}

qint64 AudioEngine::TrackEntry::effectiveDurationMs() const {
    if (meta.durationMs > 0) return meta.durationMs;
    return durationHintMs;
}

AudioEngine::AudioEngine(QObject* parent) : QObject(parent), m_lyrics(new LyricsModel(this)) {
    m_timer.setInterval(kTickMs);
    connect(&m_timer, &QTimer::timeout, this, &AudioEngine::tick);
    connect(&m_waveformScanner, &WaveformScanner::envelopeReady, this,
            [this](const QUrl& url, const QList<double>& env) {
                if (m_source == Source::File && m_trackIndex >= 0 &&
                    m_trackIndex < int(m_tracks.size()) && m_tracks[m_trackIndex].url == url) {
                    setTrackWaveform(env);
                }
            });
    syncDspGainControls();
    m_dsp.resetState();
    refreshAudioDevices();
    resetLevels();
    rebuildPlaylistModel();
    setStatus(QStringLiteral(
        "NO SOURCE │ pass audio files, folders, or .m3u/.pls, or press L to browse media"));
}

AudioEngine::~AudioEngine() {
    ++m_scanGeneration;
    ++m_trackGeneration;
    m_waveformScanner.cancel();
    stopSources();
#if QTAPE_HAVE_MULTIMEDIA
    QAudioBufferOutput* oldBuf = std::exchange(m_bufferOutput, nullptr);
    QMediaPlayer* oldPlayer = std::exchange(m_player, nullptr);
    if (oldBuf) oldBuf->disconnect(this);
    if (oldPlayer) {
        oldPlayer->disconnect(this);
        oldPlayer->stop();
        oldPlayer->setAudioBufferOutput(nullptr);
    }
    // Destroy QAudioBufferOutput strictly before QMediaPlayer so Qt Multimedia's
    // ~QAudioBufferOutput() back-pointer never touches a freed QMediaPlayer.
    delete oldBuf;
    delete oldPlayer;
#endif
}

QString AudioEngine::sourceName() const {
    switch (m_source) {
    case Source::File:
        return liveStream() ? QStringLiteral("LIVE") : QStringLiteral("FILE");
    case Source::Demo:
        return QStringLiteral("DEMO");
    case Source::Monitor:
        return QStringLiteral("MON");
    case Source::Idle:
        break;
    }
    return QStringLiteral("IDLE");
}

qint64 AudioEngine::displayPosition() const {
    if (m_source == Source::Demo) return m_demoPositionMs;
    return m_position;
}

qint64 AudioEngine::displayDuration() const {
    if (m_source == Source::Demo) return m_demoDurationMs;
    return m_duration;
}

bool AudioEngine::liveStream() const {
    if (m_source == Source::Monitor) return true;
    if (m_source != Source::File || m_trackIndex < 0 || m_trackIndex >= int(m_tracks.size()))
        return false;
    return m_tracks.at(m_trackIndex).isRemote && !m_seekable && m_duration <= 0;
}

int AudioEngine::currentPlaylistIndex() const {
    if (m_source == Source::File && m_trackIndex >= 0) return m_trackIndex;
    if (m_source == Source::Demo)
        return std::clamp(m_demoTrackIndex, 0, std::max(0, m_demoTrackCount - 1));
    return -1;
}

QString AudioEngine::marqueeString() const {
    if (m_source == Source::Idle)
        return QStringLiteral(
            "QTAPE // TERMINAL AUDIO DECK & STUDIO MONITOR *** PRESS L TO BROWSE MEDIA ***");
    if (m_source == Source::Monitor)
        return QStringLiteral("LIVE MONITOR // %1 (%2 kHz %3)  ***  ")
            .arg(m_activeInputDeviceName.isEmpty() ? QStringLiteral("Default Input")
                                                   : m_activeInputDeviceName)
            .arg(sampleRateKhz())
            .arg(m_stereo ? QStringLiteral("STEREO") : QStringLiteral("MONO"));
    const int num = currentPlaylistIndex() + 1;
    const QString artistPart = m_artist.isEmpty() ? QString() : (m_artist + QStringLiteral(" - "));
    const QString albumPart =
        m_album.isEmpty() ? QString() : (QStringLiteral(" [") + m_album + QLatin1Char(']'));
    const QString durPart =
        liveStream()
            ? QStringLiteral(" (LIVE)")
            : (displayDuration() > 0 ? QStringLiteral(" (%1)").arg(formatTime(displayDuration()))
                                     : QString());
    return QStringLiteral("%1. %2%3%4%5  ***  ")
        .arg(std::max(1, num))
        .arg(artistPart, m_title.isEmpty() ? QStringLiteral("Unknown Track") : m_title, albumPart,
             durPart);
}

QString AudioEngine::repeatModeLabel() const {
    switch (m_repeatMode) {
    case RepeatMode::Off:
        return QStringLiteral("OFF");
    case RepeatMode::All:
        return QStringLiteral("ALL");
    case RepeatMode::One:
        return QStringLiteral("ONE");
    }
    return QStringLiteral("OFF");
}

// ---------------------------------------------------------------------------
// Tick: real PCM DSP, metering, scope & lyrics
// ---------------------------------------------------------------------------

void AudioEngine::tick() {
    std::array<float, kBandCount> targets{};
    float vuTargetLeft = 0.f;
    float vuTargetRight = 0.f;
    float peakTargetLeft = 0.f;
    float peakTargetRight = 0.f;
    float momLufsTarget = kLufsFloor;
    float shortLufsTarget = kLufsFloor;
    bool haveWaveform = false;
    bool triggered = false;
    std::array<float, kScopePoints> nextScopeLeft = m_scopeLeft;
    std::array<float, kScopePoints> nextScopeRight = m_scopeRight;

    if (m_source == Source::Idle) {
        m_beatPulse = 0.f;
    } else if (m_source == Source::Demo) {
        if (m_playing) {
            const int framesPerTick =
                std::max(256, int(std::lround(double(kDemoSampleRate) * kTickMs / 1000.0)));
            m_demoPcm.resize(size_t(framesPerTick) * 2);
            m_synth.renderPcm(m_demoPcm.data(), framesPerTick, kDemoSampleRate);
            m_beatPulse = m_synth.lastBeatPulse();

            // Stage 1 (pre-meter): real 10-band EQ + true Stereo Balance + soft limiter
            m_dsp.processEqAndBalance(m_demoPcm.data(), framesPerTick);
            m_analyzer.pushInterleaved(m_demoPcm.data(), framesPerTick, 2);

            // Stage 2 (post-meter): smoothed master volume & mute -> live speakers
            m_dsp.applyMasterGain(m_demoPcm.data(), framesPerTick);
            m_pcmSink.writeStereoFloat(m_demoPcm.data(), framesPerTick);

            m_demoPositionMs += qint64(std::lround(double(kTickMs) * m_playbackRate));
            checkAbLoop();
            if (m_demoDurationMs > 0 && m_demoPositionMs >= m_demoDurationMs) {
                if (m_repeatMode == RepeatMode::One) {
                    loadDemoTrack(m_demoTrackIndex, false);
                    return;
                }
                if (m_repeatMode == RepeatMode::All || m_shuffle || !m_playQueue.isEmpty() ||
                    m_demoTrackIndex + 1 < m_demoTrackCount) {
                    nextTrack();
                    return;
                }
                stop();
                return;
            }
            m_lyrics->updatePosition(m_demoPositionMs);
            emit positionChanged();
        } else {
            m_beatPulse = std::max(0.f, m_beatPulse - 0.12f);
        }
    } else {
        m_beatPulse = 0.f;
        if (m_playing) {
            if (m_source == Source::File) {
                checkAbLoop();
                m_lyrics->updatePosition(m_position);
                const size_t framesPerTick = size_t(m_analyzer.sampleRate()) * kTickMs / 1000;
                const size_t available = (m_pending.size() - m_pendingRead) / 2;
                const size_t take = std::min(available, framesPerTick);
                if (take > 0) {
                    m_analyzer.pushInterleaved(m_pending.data() + m_pendingRead, int(take), 2);
                    m_pendingRead += take * 2;
                    if (m_pendingRead >= m_pending.size()) {
                        m_pending.clear();
                        m_pendingRead = 0;
                    } else if (m_pendingRead > m_pending.size() / 2) {
                        m_pending.erase(m_pending.begin(),
                                        m_pending.begin() + qsizetype(m_pendingRead));
                        m_pendingRead = 0;
                    }
                }
            } else if (m_source == Source::Monitor) {
                m_position += kTickMs;
                emit positionChanged();
            }
        }
    }

    // Shared real FFT / LUFS / Peak / Clip / Scope analysis for Demo, File, and Monitor
    if (m_source != Source::Idle && m_playing) {
        if (m_analyzer.hasNewData()) {
            const Analysis analysis = m_analyzer.analyze();
            m_lastTargets = analysis.bands;
            m_lastVuLeft = std::min(1.f, analysis.rmsLeft * kSqrt2f);
            m_lastVuRight = std::min(1.f, analysis.rmsRight * kSqrt2f);
            m_lastPeakLeft = analysis.peakLeft;
            m_lastPeakRight = analysis.peakRight;
            m_lastMomLufs = analysis.momentaryLufs;
            m_lastShortLufs = analysis.shortTermLufs;
            if (analysis.clippedLeft) m_clippedLeft = true;
            if (analysis.clippedRight) m_clippedRight = true;
            triggered = analysis.scopeTriggered;

            const float blend = m_staleTicks > kMaxStaleTicks ? 1.f : kScopeBlend;
            for (int i = 0; i < kScopePoints; ++i) {
                nextScopeLeft[i] =
                    m_scopeLeft[i] + (analysis.scopeLeft[i] - m_scopeLeft[i]) * blend;
                nextScopeRight[i] =
                    m_scopeRight[i] + (analysis.scopeRight[i] - m_scopeRight[i]) * blend;
            }
            m_staleTicks = 0;
            haveWaveform = true;
        } else {
            ++m_staleTicks;
        }
        if (m_staleTicks <= kMaxStaleTicks) {
            targets = m_lastTargets;
            vuTargetLeft = m_lastVuLeft;
            vuTargetRight = m_lastVuRight;
            peakTargetLeft = m_lastPeakLeft;
            peakTargetRight = m_lastPeakRight;
            momLufsTarget = m_lastMomLufs;
            shortLufsTarget = m_lastShortLufs;
            haveWaveform = haveWaveform || m_staleTicks > 0;
        }
    }

    bool active = false;
    for (int i = 0; i < kBandCount; ++i) {
        const float target = targets[i];
        float& level = m_levels[i];
        const float rate = target > level ? kBandAttack : kBandRelease;
        level += (target - level) * rate;
        if (level < kIdleThreshold) level = 0.f;
        float& peak = m_peaks[i];
        peak = level >= peak ? level : std::max(level, peak - kPeakGravity);
        if (peak < kIdleThreshold) peak = 0.f;
        active = active || level > 0.f || peak > 0.f;
    }

    auto smoothVu = [](float& value, float target) {
        value = target > value ? value * (1.f - kVuAttack) + target * kVuAttack
                               : value * (1.f - kVuRelease) + target * kVuRelease;
        if (value < kIdleThreshold) value = 0.f;
    };
    smoothVu(m_vuLeft, vuTargetLeft);
    smoothVu(m_vuRight, vuTargetRight);
    m_peakLeft = peakTargetLeft >= m_peakLeft ? peakTargetLeft
                                              : std::max(peakTargetLeft, m_peakLeft - 0.015f);
    m_peakRight = peakTargetRight >= m_peakRight ? peakTargetRight
                                                 : std::max(peakTargetRight, m_peakRight - 0.015f);
    if (m_peakLeft < kIdleThreshold) m_peakLeft = 0.f;
    if (m_peakRight < kIdleThreshold) m_peakRight = 0.f;

    if (!m_playing && !active) {
        m_momentaryLufs = kLufsFloor;
        m_shortTermLufs = kLufsFloor;
    } else {
        if (m_momentaryLufs <= kLufsFloor + 1.f && momLufsTarget > kLufsFloor + 1.f)
            m_momentaryLufs = momLufsTarget;
        else
            m_momentaryLufs += (momLufsTarget - m_momentaryLufs) * 0.25f;

        if (m_shortTermLufs <= kLufsFloor + 1.f && shortLufsTarget > kLufsFloor + 1.f)
            m_shortTermLufs = shortLufsTarget;
        else
            m_shortTermLufs += (shortLufsTarget - m_shortTermLufs) * 0.15f;
    }

    m_bassEnergy = std::clamp(m_levels[0] * 0.35f + m_levels[1] * 0.30f + m_levels[2] * 0.20f +
                                  m_levels[3] * 0.15f,
                              0.f, 1.f);
    active = active || m_vuLeft > 0.f || m_vuRight > 0.f || m_peakLeft > 0.f || m_peakRight > 0.f ||
             m_beatPulse > 0.f;

    if (!m_scopeFrozen) {
        m_scopeTriggered = triggered;
        if (haveWaveform) {
            for (int i = 0; i < kScopePoints; ++i) {
                m_scopeLeft[i] = std::clamp(nextScopeLeft[i], -1.f, 1.f);
                m_scopeRight[i] = std::clamp(nextScopeRight[i], -1.f, 1.f);
            }
        } else {
            bool scopeActive = false;
            for (int i = 0; i < kScopePoints; ++i) {
                m_scopeLeft[i] *= kScopeFade;
                m_scopeRight[i] *= kScopeFade;
                if (std::abs(m_scopeLeft[i]) < kIdleThreshold) m_scopeLeft[i] = 0.f;
                if (std::abs(m_scopeRight[i]) < kIdleThreshold) m_scopeRight[i] = 0.f;
                scopeActive = scopeActive || m_scopeLeft[i] != 0.f || m_scopeRight[i] != 0.f;
            }
            active = active || scopeActive;
        }
        m_waveformLeft = toDoubleList(m_scopeLeft);
        m_waveformRight = toDoubleList(m_scopeRight);
        updateMonoAndCorrelation();
    }

    m_bandLevels = toVariantList(m_levels);
    m_peakLevels = toVariantList(m_peaks);
    emit levelsChanged();

    if (!m_playing && !active) m_timer.stop();
}

void AudioEngine::resetLevels() {
    m_levels.fill(0.f);
    m_peaks.fill(0.f);
    m_scopeLeft.fill(0.f);
    m_scopeRight.fill(0.f);
    m_vuLeft = m_vuRight = m_peakLeft = m_peakRight = m_bassEnergy = m_beatPulse = 0.f;
    m_clippedLeft = m_clippedRight = false;
    m_momentaryLufs = m_shortTermLufs = kLufsFloor;
    m_scopeTriggered = false;
    m_bandLevels = toVariantList(m_levels);
    m_peakLevels = toVariantList(m_peaks);
    m_waveformLeft = toDoubleList(m_scopeLeft);
    m_waveformRight = toDoubleList(m_scopeRight);
    updateMonoAndCorrelation();
    emit levelsChanged();
}

void AudioEngine::updateMonoAndCorrelation() {
    m_waveformMono.resize(kScopePoints);
    double sumLR = 0.0, sumLL = 0.0, sumRR = 0.0;
    for (int i = 0; i < kScopePoints; ++i) {
        const double l = m_scopeLeft[i];
        const double r = m_scopeRight[i];
        m_waveformMono[i] =
            m_analyzer.scopeMidSide() ? l : std::clamp((l + r) * 0.70710678, -1.0, 1.0);
        sumLR += l * r;
        sumLL += l * l;
        sumRR += r * r;
    }
    const double denom = std::sqrt(sumLL * sumRR);
    const float target = denom > 1e-9 ? float(std::clamp(sumLR / denom, -1.0, 1.0)) : m_correlation;
    m_correlation += (target - m_correlation) * 0.25f;
}

// ---------------------------------------------------------------------------
// State helpers, DSP & EQ Controls
// ---------------------------------------------------------------------------

void AudioEngine::syncDspGainControls() {
    m_dsp.setVolume(float(m_volume));
    m_dsp.setMuted(m_muted);
    m_dsp.setBalance(float(m_balance));
}

void AudioEngine::setEqEnabled(bool enabled) {
    if (m_dsp.eqEnabled() == enabled) return;
    m_dsp.setEqEnabled(enabled);
    emit eqChanged();
}

void AudioEngine::setEqPreampDb(qreal db) {
    const float clamped = float(std::clamp(db, -12.0, 12.0));
    if (std::abs(m_dsp.preampDb() - clamped) < 0.01f) return;
    m_dsp.setPreampDb(clamped);
    emit eqChanged();
}

QVariantList AudioEngine::eqBandGains() const {
    QVariantList out;
    out.reserve(kEqBandCount);
    for (int b = 0; b < kEqBandCount; ++b)
        out.append(double(m_dsp.bandGainDb(b)));
    return out;
}

void AudioEngine::setEqBandGain(int band, qreal db) {
    if (band < 0 || band >= kEqBandCount) return;
    m_dsp.setBandGainDb(band, float(db));
    emit eqChanged();
}

void AudioEngine::adjustEqBandGain(int band, qreal deltaDb) {
    if (band < 0 || band >= kEqBandCount) return;
    setEqBandGain(band, double(m_dsp.bandGainDb(band)) + deltaDb);
}

void AudioEngine::adjustEqPreamp(qreal deltaDb) {
    setEqPreampDb(double(m_dsp.preampDb()) + deltaDb);
}

void AudioEngine::applyEqPreset(int index) {
    m_dsp.applyPreset(index);
    emit eqChanged();
}

void AudioEngine::cycleEqPreset() {
    const int cur = m_dsp.presetIndex();
    const int next = (cur < 0) ? 0 : ((cur + 1) % DspProcessor::presetCount());
    applyEqPreset(next);
}

void AudioEngine::resetEq() {
    applyEqPreset(0);
}

void AudioEngine::loadEqGains(const QVariantList& gains) {
    for (int b = 0; b < std::min(kEqBandCount, int(gains.size())); ++b)
        m_dsp.setBandGainDb(b, float(gains.at(b).toDouble()));
    emit eqChanged();
}

void AudioEngine::clearCoverArt() {
    if (!m_hasCoverArt && m_coverArtSourceLabel.isEmpty()) return;
    m_hasCoverArt = false;
    m_coverArtSourceLabel.clear();
#if QTAPE_HAVE_IMAGE
    m_coverArtImage = QImage();
#endif
    emit coverArtChanged();
}

void AudioEngine::loadDemoCoverArt(int presetIndex) {
#if QTAPE_HAVE_IMAGE
    m_coverArtImage = paintDemoCassetteArt(presetIndex);
    m_hasCoverArt = !m_coverArtImage.isNull();
    m_coverArtSourceLabel = QStringLiteral("Procedural Cassette");
#else
    Q_UNUSED(presetIndex);
    m_hasCoverArt = false;
    m_coverArtSourceLabel = QStringLiteral("ASCII Deck");
#endif
    emit coverArtChanged();
}

void AudioEngine::loadCoverArtForFile(const QString& localPath, const TrackMeta& meta) {
#if QTAPE_HAVE_IMAGE
    QImage loaded;
    QString label;
    if (meta.hasEmbeddedArt || !localPath.isEmpty()) {
        const QByteArray bytes = readEmbeddedCoverBytes(localPath);
        if (!bytes.isEmpty() && loaded.loadFromData(bytes)) label = QStringLiteral("Embedded Tag");
    }
    if (loaded.isNull()) {
        const QString sidecar =
            meta.sidecarCoverPath.isEmpty() ? findSidecarCover(localPath) : meta.sidecarCoverPath;
        if (!sidecar.isEmpty() && loaded.load(sidecar)) label = QFileInfo(sidecar).fileName();
    }
    if (!loaded.isNull()) {
        // Cap decode resolution to keep terminal rendering crisp and memory tiny
        if (loaded.width() > 256 || loaded.height() > 256)
            loaded = loaded.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        m_coverArtImage = loaded;
        m_hasCoverArt = true;
        m_coverArtSourceLabel = label;
        emit coverArtChanged();
        return;
    }
#else
    Q_UNUSED(localPath);
    Q_UNUSED(meta);
#endif
    clearCoverArt();
}

void AudioEngine::setPlaying(bool playing) {
    const bool wasStopped = m_stopped;
    if (playing) m_stopped = false;
    const bool changed = (m_playing != playing) || (wasStopped != m_stopped);
    m_playing = playing;
    if (changed) emit playingChanged();
    if (playing) {
        tick();
        m_timer.start();
    }
}

void AudioEngine::setSource(Source source) {
    if (m_source == source) return;
    m_source = source;
    emit sourceChanged();
    emit durationChanged();
}

void AudioEngine::setStatus(const QString& status) {
    if (m_statusText == status) return;
    m_statusText = status;
    emit statusChanged();
}

void AudioEngine::setError(const QString& error) {
    if (m_errorText == error) return;
    m_errorText = error;
    emit statusChanged();
}

void AudioEngine::clearError() {
    setError(QString());
}

void AudioEngine::setPosition(qint64 position) {
    if (m_position == position) return;
    m_position = position;
    emit positionChanged();
}

void AudioEngine::setDuration(qint64 duration, bool seekable) {
    if (m_duration == duration && m_seekable == seekable) return;
    const bool wasLive = liveStream();
    m_duration = duration;
    m_seekable = seekable;
    emit durationChanged();
    if (wasLive != liveStream()) emit sourceChanged();
}

void AudioEngine::setTrackWaveform(const QList<double>& env) {
    m_trackWaveform = env;
    emit trackWaveformChanged();
}

void AudioEngine::setVolume(qreal volume) {
    const qreal clamped = std::clamp(volume, 0.0, 1.0);
    if (qFuzzyCompare(m_volume, clamped)) return;
    m_volume = clamped;
    syncDspGainControls();
    emit volumeChanged();
}

void AudioEngine::setMuted(bool muted) {
    if (m_muted == muted) return;
    m_muted = muted;
    syncDspGainControls();
    emit volumeChanged();
}

void AudioEngine::adjustVolume(qreal delta) {
    if (m_muted && delta > 0.0) setMuted(false);
    setVolume(m_volume + delta);
}

void AudioEngine::setBalance(qreal balance) {
    const qreal clamped = std::clamp(balance, -1.0, 1.0);
    if (qFuzzyCompare(m_balance, clamped)) return;
    m_balance = clamped;
    syncDspGainControls();
    emit balanceChanged();
}

void AudioEngine::adjustBalance(qreal delta) {
    setBalance(m_balance + delta);
}

void AudioEngine::setPlaybackRate(qreal rate) {
    const qreal clamped = std::round(std::clamp(rate, 0.5, 2.0) * 20.0) / 20.0;
    if (qFuzzyCompare(m_playbackRate, clamped)) return;
    m_playbackRate = clamped;
#if QTAPE_HAVE_MULTIMEDIA
    if (m_player) m_player->setPlaybackRate(m_playbackRate);
#endif
    emit playbackRateChanged();
}

void AudioEngine::adjustPlaybackRate(qreal delta) {
    setPlaybackRate(m_playbackRate + delta);
}

void AudioEngine::setShuffle(bool shuffle) {
    if (m_shuffle == shuffle) return;
    m_shuffle = shuffle;
    m_shuffleBag.clear();
    emit playbackModeChanged();
}

void AudioEngine::setRepeat(bool repeat) {
    setRepeatMode(repeat ? RepeatMode::All : RepeatMode::Off);
}

void AudioEngine::setRepeatMode(RepeatMode mode) {
    if (m_repeatMode == mode) return;
    m_repeatMode = mode;
    emit playbackModeChanged();
}

void AudioEngine::cycleRepeatMode() {
    switch (m_repeatMode) {
    case RepeatMode::Off:
        setRepeatMode(RepeatMode::All);
        break;
    case RepeatMode::All:
        setRepeatMode(RepeatMode::One);
        break;
    case RepeatMode::One:
        setRepeatMode(RepeatMode::Off);
        break;
    }
}

void AudioEngine::setSelectedTrackIndex(int index) {
    const int count = playlistCount();
    const int clamped = count > 0 ? std::clamp(index, 0, count - 1) : 0;
    if (m_selectedTrackIndex == clamped) return;
    m_selectedTrackIndex = clamped;
    emit selectedTrackChanged();
}

void AudioEngine::setScopeLowPassHz(qreal cutoffHz) {
    const double before = m_analyzer.scopeLowPassHz();
    m_analyzer.setScopeLowPassHz(cutoffHz);
    if (m_analyzer.scopeLowPassHz() != before) emit scopeControlChanged();
}

void AudioEngine::stepScopeLowPass(int direction) {
    const double current = m_analyzer.scopeLowPassHz();
    int index = 0;
    for (int i = 0; i < kLowPassPresetCount; ++i)
        if (std::abs(kLowPassPresets[i] - current) < std::abs(kLowPassPresets[index] - current))
            index = i;
    index = std::clamp(index - direction, 0, kLowPassPresetCount - 1);
    setScopeLowPassHz(kLowPassPresets[index]);
}

QString AudioEngine::scopeLowPassLabel() const {
    const double hz = m_analyzer.scopeLowPassHz();
    if (hz <= 0.0) return QStringLiteral("off");
    if (hz >= 1000.0) return QStringLiteral("%1 kHz").arg(hz / 1000.0, 0, 'g', 3);
    return QStringLiteral("%1 Hz").arg(int(std::lround(hz)));
}

void AudioEngine::stepScopeTimebase(int direction) {
    const int cur = m_analyzer.scopeStride();
    int idx = 1;
    for (int i = 0; i < kTimebaseCount; ++i)
        if (kTimebaseStrides[i] == cur) idx = i;
    idx = std::clamp(idx + direction, 0, kTimebaseCount - 1);
    if (kTimebaseStrides[idx] == cur) return;
    m_analyzer.setScopeStride(kTimebaseStrides[idx]);
    emit scopeControlChanged();
}

QString AudioEngine::scopeTimebaseLabel() const {
    return QStringLiteral("%1ms").arg(int(std::lround(m_analyzer.scopeWindowMs())));
}

void AudioEngine::setScopeFrozen(bool frozen) {
    if (m_scopeFrozen == frozen) return;
    m_scopeFrozen = frozen;
    emit scopeControlChanged();
}

void AudioEngine::setScopeMidSide(bool midSide) {
    if (m_analyzer.scopeMidSide() == midSide) return;
    m_analyzer.setScopeMidSide(midSide);
    emit scopeControlChanged();
}

void AudioEngine::clearClip() {
    if (!m_clippedLeft && !m_clippedRight) return;
    m_clippedLeft = m_clippedRight = false;
    emit levelsChanged();
}

void AudioEngine::setLoopPointA() {
    if (m_source == Source::Idle || m_source == Source::Monitor || liveStream()) return;
    const qint64 pos = std::max<qint64>(0, displayPosition());
    m_loopStartMs = pos;
    if (m_loopEndMs >= 0 && m_loopEndMs <= m_loopStartMs) m_loopEndMs = -1;
    emit abLoopChanged();
}

void AudioEngine::setLoopPointB() {
    if (m_source == Source::Idle || m_source == Source::Monitor || liveStream()) return;
    const qint64 pos = std::max<qint64>(0, displayPosition());
    if (m_loopStartMs < 0) m_loopStartMs = 0;
    if (pos > m_loopStartMs + 200) {
        m_loopEndMs = pos;
        emit abLoopChanged();
    }
}

void AudioEngine::clearAbLoop() {
    if (m_loopStartMs < 0 && m_loopEndMs < 0) return;
    m_loopStartMs = -1;
    m_loopEndMs = -1;
    emit abLoopChanged();
}

void AudioEngine::checkAbLoop() {
    if (!abLoopActive()) return;
    if (displayPosition() >= m_loopEndMs) seekToMs(m_loopStartMs);
}

QString AudioEngine::formatTime(qint64 ms) {
    const qint64 totalSeconds = std::max<qint64>(0, ms) / 1000;
    const qint64 hours = totalSeconds / 3600;
    const qint64 minutes = (totalSeconds / 60) % 60;
    const qint64 seconds = totalSeconds % 60;
    const QString mmss = QStringLiteral("%1:%2")
                             .arg(minutes, 2, 10, QLatin1Char('0'))
                             .arg(seconds, 2, 10, QLatin1Char('0'));
    return hours > 0 ? QStringLiteral("%1:%2").arg(hours).arg(mmss) : mmss;
}

// ---------------------------------------------------------------------------
// Live Audio Input Monitor (QAudioSource — loopback / microphone)
// ---------------------------------------------------------------------------

void AudioEngine::refreshAudioDevices() {
    m_inputDeviceNames.clear();
#if QTAPE_HAVE_MULTIMEDIA
    QList<QAudioDevice> raw = QMediaDevices::audioInputs();
    std::stable_sort(raw.begin(), raw.end(), [](const QAudioDevice& a, const QAudioDevice& b) {
        const bool aMon = isMonitorDeviceName(a.description());
        const bool bMon = isMonitorDeviceName(b.description());
        if (aMon != bMon) return aMon;
        return a.isDefault() && !b.isDefault();
    });
    m_inputDevices = raw;
    for (const QAudioDevice& dev : m_inputDevices)
        m_inputDeviceNames.append(dev.description());
#endif
    emit audioDevicesChanged();
}

void AudioEngine::useMonitor(int deviceIndex) {
#if QTAPE_HAVE_MULTIMEDIA
    refreshAudioDevices();
    if (m_inputDevices.isEmpty()) {
        setError(QStringLiteral("No audio input or loopback devices found"));
        return;
    }
    const int idx =
        (deviceIndex >= 0 && deviceIndex < int(m_inputDevices.size())) ? deviceIndex : 0;
    const QAudioDevice device = m_inputDevices.at(idx);

    stopSources();
    clearAbLoop();
    setTrackWaveform({});
    m_lyrics->clear();
    clearCoverArt();

    QAudioFormat fmt;
    fmt.setSampleRate(48000);
    fmt.setChannelCount(2);
    fmt.setSampleFormat(QAudioFormat::Float);
    if (!device.isFormatSupported(fmt)) {
        fmt = device.preferredFormat();
        if (fmt.sampleRate() <= 0) fmt.setSampleRate(48000);
        if (fmt.channelCount() <= 0) fmt.setChannelCount(2);
    }

    m_monitorDeviceIndex = idx;
    m_activeInputDeviceName = device.description();
    m_monitorFormat = fmt;
    m_analyzer.setSampleRate(fmt.sampleRate());
    m_analyzer.clear();
    m_stereo = fmt.channelCount() > 1;
    m_bitrateKbps = int(fmt.sampleRate() * fmt.channelCount() * fmt.bytesPerSample() * 8 / 1000);
    m_bitDepth = fmt.bytesPerSample() * 8;
    m_codec = QStringLiteral("PCM MON");
    m_title = m_activeInputDeviceName;
    m_artist = QStringLiteral("Live Input");
    m_album.clear();

    m_monitorSource = new QAudioSource(device, fmt, this);
    m_monitorIo = m_monitorSource->start();
    if (!m_monitorIo) {
        stopMonitor();
        setError(QStringLiteral("Cannot open input device: %1").arg(device.description()));
        return;
    }
    connect(m_monitorIo, &QIODevice::readyRead, this, &AudioEngine::readMonitorDevice);

    setSource(Source::Monitor);
    clearError();
    setStatus(QStringLiteral("MON │ %1 │ %2kHz")
                  .arg(m_activeInputDeviceName)
                  .arg(fmt.sampleRate() / 1000));
    emit trackChanged();
    setPlaying(true);
#else
    Q_UNUSED(deviceIndex);
    setError(QStringLiteral("Qt Multimedia not available; live monitor disabled"));
#endif
}

void AudioEngine::useMonitorByName(const QString& substring) {
#if QTAPE_HAVE_MULTIMEDIA
    refreshAudioDevices();
    if (substring.trimmed().isEmpty()) {
        useMonitor(0);
        return;
    }
    const QString needle = substring.trimmed().toLower();
    for (int i = 0; i < int(m_inputDevices.size()); ++i) {
        if (m_inputDevices[i].description().toLower().contains(needle)) {
            useMonitor(i);
            return;
        }
    }
    useMonitor(0);
#else
    Q_UNUSED(substring);
    setError(QStringLiteral("Qt Multimedia not available; live monitor disabled"));
#endif
}

void AudioEngine::cycleMonitorDevice() {
#if QTAPE_HAVE_MULTIMEDIA
    refreshAudioDevices();
    if (m_inputDevices.isEmpty()) {
        setError(QStringLiteral("No audio input devices found"));
        return;
    }
    const int next = (m_source == Source::Monitor)
                         ? ((m_monitorDeviceIndex + 1) % int(m_inputDevices.size()))
                         : 0;
    useMonitor(next);
#else
    setError(QStringLiteral("Qt Multimedia not available; live monitor disabled"));
#endif
}

void AudioEngine::stopMonitor() {
#if QTAPE_HAVE_MULTIMEDIA
    if (QIODevice* oldIo = std::exchange(m_monitorIo, nullptr)) oldIo->disconnect(this);
    if (QAudioSource* oldSrc = std::exchange(m_monitorSource, nullptr)) {
        oldSrc->disconnect(this);
        oldSrc->stop();
        oldSrc->deleteLater();
    }
#endif
}

#if QTAPE_HAVE_MULTIMEDIA
void AudioEngine::readMonitorDevice() {
    if (!m_monitorIo || m_source != Source::Monitor) return;
    const QByteArray bytes = m_monitorIo->readAll();
    const int ch = std::max(1, m_monitorFormat.channelCount());
    const int bps = std::max(1, m_monitorFormat.bytesPerSample());
    const int frameBytes = ch * bps;
    const int frames = int(bytes.size()) / frameBytes;
    if (frames <= 0) return;

    m_convert.resize(size_t(frames) * 2);
    if (m_monitorFormat.sampleFormat() == QAudioFormat::Float) {
        const auto* src = reinterpret_cast<const float*>(bytes.constData());
        for (int f = 0; f < frames; ++f) {
            const float* frame = src + qsizetype(f) * ch;
            m_convert[size_t(f) * 2] = frame[0];
            m_convert[size_t(f) * 2 + 1] = ch > 1 ? frame[1] : frame[0];
        }
    } else {
        const char* src = bytes.constData();
        for (int f = 0; f < frames; ++f) {
            const char* frame = src + qsizetype(f) * frameBytes;
            const float l = m_monitorFormat.normalizedSampleValue(frame);
            const float r = ch > 1 ? m_monitorFormat.normalizedSampleValue(frame + bps) : l;
            m_convert[size_t(f) * 2] = l;
            m_convert[size_t(f) * 2 + 1] = r;
        }
    }
    // Strictly bypass PcmAudioSink to prevent acoustic feedback loops.
    m_analyzer.pushInterleaved(m_convert.data(), frames, 2);
}
#endif

// ---------------------------------------------------------------------------
// Shuffle Bag & History Helpers
// ---------------------------------------------------------------------------

int AudioEngine::activeItemCount() const {
    return !m_tracks.isEmpty() ? int(m_tracks.size()) : m_demoTrackCount;
}

void AudioEngine::refillShuffleBag(int count, int exclude) {
    m_shuffleBag.clear();
    if (count <= 0) return;
    m_shuffleBag.reserve(count);
    for (int i = 0; i < count; ++i) {
        if (count > 1 && i == exclude) continue;
        m_shuffleBag.append(i);
    }
    for (int i = int(m_shuffleBag.size()) - 1; i > 0; --i) {
        m_shuffleSeed = m_shuffleSeed * 1664525u + 1013904223u;
        const int j = int((m_shuffleSeed >> 8) % uint32_t(i + 1));
        std::swap(m_shuffleBag[i], m_shuffleBag[j]);
    }
}

int AudioEngine::drawNextShuffleIndex(int count, int current) {
    if (count <= 1) return 0;
    while (!m_shuffleBag.isEmpty()) {
        const int candidate = m_shuffleBag.takeFirst();
        if (candidate >= 0 && candidate < count && candidate != current) return candidate;
    }
    refillShuffleBag(count, current);
    return m_shuffleBag.isEmpty() ? 0 : m_shuffleBag.takeFirst();
}

void AudioEngine::pushHistory(int index) {
    if (index < 0) return;
    if (!m_playHistory.isEmpty() && m_playHistory.back() == index) return;
    m_playHistory.append(index);
    if (m_playHistory.size() > kMaxHistoryDepth) m_playHistory.removeFirst();
}

// ---------------------------------------------------------------------------
// Transport
// ---------------------------------------------------------------------------

void AudioEngine::play() {
    if (m_source == Source::Idle) return;
#if QTAPE_HAVE_MULTIMEDIA
    if (m_source == Source::File && m_player) {
        m_pcmSink.resume();
        m_player->play();
        setPlaying(true);
        return;
    }
    if (m_source == Source::Monitor && m_monitorSource) {
        m_monitorSource->resume();
        setPlaying(true);
        return;
    }
#endif
    if (m_source == Source::Demo) m_pcmSink.ensureStarted(kDemoSampleRate);
    setPlaying(true);
}

void AudioEngine::pause() {
    const bool stoppedChanged = m_stopped;
    m_stopped = false;
#if QTAPE_HAVE_MULTIMEDIA
    if (m_source == Source::File && m_player) m_player->pause();
    if (m_source == Source::Monitor && m_monitorSource) m_monitorSource->suspend();
#endif
    m_pcmSink.pause();
    setPlaying(false);
    if (stoppedChanged) emit playingChanged();
}

void AudioEngine::stop() {
    const bool stoppedChanged = !m_stopped;
    m_stopped = true;
#if QTAPE_HAVE_MULTIMEDIA
    if (m_source == Source::File && m_player) {
        m_player->stop();
        setPosition(0);
    }
    if (m_source == Source::Monitor) {
        stopMonitor();
        setPosition(0);
    }
#endif
    m_pcmSink.flush();
    m_pcmSink.pause();
    if (m_source == Source::Demo) {
        m_demoPositionMs = 0;
        m_synth.setTrackPreset(m_demoTrackIndex);
        m_lyrics->updatePosition(0);
        emit positionChanged();
    }
    setPlaying(false);
    if (stoppedChanged) emit playingChanged();
}

void AudioEngine::togglePlayback() {
    if (m_playing)
        pause();
    else
        play();
}

void AudioEngine::seek(qint64 deltaMs) {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_source != Source::File || !m_player || !m_seekable) return;
    seekToMs(m_player->position() + deltaMs);
#else
    Q_UNUSED(deltaMs);
#endif
}

void AudioEngine::seekTrack(qint64 deltaMs) {
    if (m_source == Source::Demo) {
        seekToMs(m_demoPositionMs + deltaMs);
        return;
    }
    seek(deltaMs);
}

void AudioEngine::seekToMs(qint64 positionMs) {
    if (m_source == Source::Demo) {
        m_demoPositionMs = std::clamp<qint64>(positionMs, 0, std::max<qint64>(0, m_demoDurationMs));
        m_synth.seekSeconds(double(m_demoPositionMs) / 1000.0);
        m_pcmSink.flush();
        m_lyrics->updatePosition(m_demoPositionMs);
        emit positionChanged();
        return;
    }
#if QTAPE_HAVE_MULTIMEDIA
    if (m_source == Source::File && m_player && m_seekable) {
        const qint64 target = std::clamp<qint64>(positionMs, 0, std::max<qint64>(0, m_duration));
        m_pending.clear();
        m_pendingRead = 0;
        m_pcmSink.flush();
        m_player->setPosition(target);
        setPosition(target);
        m_lyrics->updatePosition(target);
    }
#endif
}

void AudioEngine::seekToRatio(qreal ratio) {
    const qreal clamped = std::clamp(ratio, 0.0, 1.0);
    if (m_source == Source::Demo && m_demoDurationMs > 0) {
        seekToMs(qint64(clamped * m_demoDurationMs));
        return;
    }
#if QTAPE_HAVE_MULTIMEDIA
    if (m_source == Source::File && m_player && m_seekable && m_duration > 0)
        seekToMs(qint64(clamped * m_duration));
#endif
}

void AudioEngine::next() {
    if (m_tracks.isEmpty()) return;
    if (m_source != Source::File) {
        useFile();
        return;
    }
    loadTrack((m_trackIndex + 1) % int(m_tracks.size()), true);
}

void AudioEngine::previous() {
    if (m_tracks.isEmpty()) return;
    if (m_source != Source::File) {
        useFile();
        return;
    }
    loadTrack((m_trackIndex - 1 + int(m_tracks.size())) % int(m_tracks.size()), false);
}

void AudioEngine::nextTrack() {
    if (m_source == Source::Monitor) {
        cycleMonitorDevice();
        return;
    }
    const int count = activeItemCount();
    if (count <= 0) return;

    while (!m_playQueue.isEmpty()) {
        const int queued = m_playQueue.takeFirst();
        if (queued >= 0 && queued < count) {
            if (!m_tracks.isEmpty()) {
                if (m_source != Source::File) {
                    m_trackIndex = queued;
                    useFile();
                } else {
                    loadTrack(queued, true);
                }
            } else {
                loadDemoTrack(queued, true);
            }
            return;
        }
    }

    if (!m_tracks.isEmpty()) {
        if (m_source != Source::File) {
            useFile();
            return;
        }
        const int nextIdx =
            m_shuffle ? drawNextShuffleIndex(count, m_trackIndex) : ((m_trackIndex + 1) % count);
        loadTrack(nextIdx, true);
        return;
    }

    if (m_source == Source::Demo && m_demoTrackCount > 0) {
        const int nextIdx = m_shuffle ? drawNextShuffleIndex(m_demoTrackCount, m_demoTrackIndex)
                                      : ((m_demoTrackIndex + 1) % m_demoTrackCount);
        loadDemoTrack(nextIdx, true);
    }
}

void AudioEngine::previousTrack() {
    if (m_source == Source::Monitor) {
        cycleMonitorDevice();
        return;
    }
    const int count = activeItemCount();
    if (count <= 0) return;

    if (m_playing && displayPosition() > 3000 && (m_source == Source::Demo || m_seekable)) {
        seekToMs(0);
        return;
    }

    while (!m_playHistory.isEmpty()) {
        const int prev = m_playHistory.takeLast();
        if (prev >= 0 && prev < count && prev != currentPlaylistIndex()) {
            if (!m_tracks.isEmpty())
                loadTrack(prev, false);
            else
                loadDemoTrack(prev, false);
            return;
        }
    }

    if (!m_tracks.isEmpty()) {
        previous();
        return;
    }
    if (m_source == Source::Demo && m_demoTrackCount > 0)
        loadDemoTrack((m_demoTrackIndex - 1 + m_demoTrackCount) % m_demoTrackCount, false);
}

// ---------------------------------------------------------------------------
// Playlist Editor, Queue, Reorder, Sort, Search & Background Tag Scan
// ---------------------------------------------------------------------------

void AudioEngine::rebuildPlaylistModel() {
    m_playlistModel.clear();
    qint64 totalMs = 0;

    auto queuePositionFor = [this](int idx) -> int {
        const qsizetype pos = m_playQueue.indexOf(idx);
        return pos >= 0 ? int(pos + 1) : 0;
    };

    if (!m_tracks.isEmpty()) {
        for (int i = 0; i < int(m_tracks.size()); ++i) {
            const TrackEntry& entry = m_tracks.at(i);
            const bool isCurrent = (m_source == Source::File && i == m_trackIndex);
            const QString name = isCurrent && !m_title.isEmpty() ? m_title : entry.effectiveTitle();
            const QString art =
                isCurrent && !m_artist.isEmpty() ? m_artist : entry.effectiveArtist();
            const qint64 dur =
                (isCurrent && m_duration > 0) ? m_duration : entry.effectiveDurationMs();
            totalMs += dur;

            QVariantMap item;
            item.insert(QStringLiteral("index"), i);
            item.insert(QStringLiteral("number"), i + 1);
            item.insert(QStringLiteral("title"), name);
            item.insert(QStringLiteral("artist"), art);
            item.insert(QStringLiteral("album"), entry.meta.album);
            item.insert(QStringLiteral("codec"), entry.meta.codec);
            item.insert(QStringLiteral("displayTitle"),
                        art.isEmpty() ? name : (art + QStringLiteral(" - ") + name));
            item.insert(QStringLiteral("durationMs"), dur);
            item.insert(QStringLiteral("durationText"),
                        entry.isRemote && dur <= 0
                            ? QStringLiteral("LIVE")
                            : (dur > 0 ? formatTime(dur) : QStringLiteral("--:--")));
            item.insert(QStringLiteral("current"), isCurrent);
            item.insert(QStringLiteral("queuePos"), queuePositionFor(i));
            item.insert(QStringLiteral("sourceType"),
                        entry.isRemote ? QStringLiteral("LIVE") : QStringLiteral("FILE"));
            m_playlistModel.append(item);
        }
    } else {
        for (int i = 0; i < m_demoTrackCount; ++i) {
            const DemoTrackInfo info = DemoSynth::trackInfo(i);
            const bool isCurrent = (m_source == Source::Demo && i == m_demoTrackIndex);
            totalMs += info.durationMs;

            QVariantMap item;
            item.insert(QStringLiteral("index"), i);
            item.insert(QStringLiteral("number"), i + 1);
            item.insert(QStringLiteral("title"), info.title);
            item.insert(QStringLiteral("artist"), info.artist);
            item.insert(QStringLiteral("album"), QStringLiteral("QTape Synth Sessions"));
            item.insert(QStringLiteral("codec"), QStringLiteral("SYNTH"));
            item.insert(QStringLiteral("displayTitle"),
                        info.artist + QStringLiteral(" - ") + info.title);
            item.insert(QStringLiteral("durationMs"), info.durationMs);
            item.insert(QStringLiteral("durationText"), formatTime(info.durationMs));
            item.insert(QStringLiteral("current"), isCurrent);
            item.insert(QStringLiteral("queuePos"), queuePositionFor(i));
            item.insert(QStringLiteral("sourceType"), QStringLiteral("SYNTH"));
            m_playlistModel.append(item);
        }
    }

    m_totalDurationText = formatTime(totalMs);
    if (m_selectedTrackIndex >= int(m_playlistModel.size()))
        m_selectedTrackIndex = std::max(0, int(m_playlistModel.size()) - 1);
    emit playlistChanged();
}

void AudioEngine::startBackgroundMetadataScan(int startIndex) {
    if (startIndex < 0 || startIndex >= int(m_tracks.size())) return;

    struct Job {
        int index = 0;
        QString localPath;
    };
    QVector<Job> jobs;
    jobs.reserve(int(m_tracks.size()) - startIndex);
    for (int i = startIndex; i < int(m_tracks.size()); ++i) {
        const TrackEntry& e = m_tracks.at(i);
        if (!e.meta.scanned && e.url.isLocalFile()) jobs.append(Job{i, e.url.toLocalFile()});
    }
    if (jobs.isEmpty()) return;

    const quint64 generation = m_scanGeneration;
    const QPointer<AudioEngine> self(this);

    QThreadPool::globalInstance()->start([self, generation, jobs = std::move(jobs)]() {
        constexpr int kBatchSize = 24;
        QVector<QPair<int, TrackMeta>> batch;
        batch.reserve(kBatchSize);

        auto flush = [&]() {
            if (batch.isEmpty() || !self) return;
            auto payload = std::move(batch);
            batch.clear();
            batch.reserve(kBatchSize);
            QMetaObject::invokeMethod(
                self,
                [self, generation, payload = std::move(payload)]() {
                    if (!self || self->m_scanGeneration != generation) return;
                    bool currentUpdated = false;
                    for (const auto& pair : payload) {
                        const int idx = pair.first;
                        if (idx < 0 || idx >= int(self->m_tracks.size())) continue;
                        self->m_tracks[idx].meta = pair.second;
                        if (self->m_source == Source::File && idx == self->m_trackIndex) {
                            const TrackMeta& m = pair.second;
                            if (!m.title.isEmpty() &&
                                self->m_title == displayNameFor(self->m_tracks[idx].url)) {
                                self->m_title = m.title;
                                currentUpdated = true;
                            }
                            if (!m.artist.isEmpty() && self->m_artist.isEmpty()) {
                                self->m_artist = m.artist;
                                currentUpdated = true;
                            }
                            if (!m.album.isEmpty() && self->m_album.isEmpty()) {
                                self->m_album = m.album;
                                currentUpdated = true;
                            }
                            if (!m.codec.isEmpty() && self->m_codec.isEmpty()) {
                                self->m_codec = m.codec;
                                currentUpdated = true;
                            }
                            if (m.bitDepth > 0 && self->m_bitDepth == 0) {
                                self->m_bitDepth = m.bitDepth;
                                currentUpdated = true;
                            }
                            if (m.bitrateKbps > 0 && self->m_bitrateKbps == 0) {
                                self->m_bitrateKbps = m.bitrateKbps;
                                currentUpdated = true;
                            }
                            if (self->m_tracks[idx].url.isLocalFile()) {
                                if (!self->m_hasCoverArt)
                                    self->loadCoverArtForFile(self->m_tracks[idx].url.toLocalFile(),
                                                              m);
                                if (!self->m_lyrics->hasLyrics() && !m.embeddedLyrics.isEmpty())
                                    self->m_lyrics->loadForAudioFile(
                                        self->m_tracks[idx].url.toLocalFile(), m.embeddedLyrics);
                            }
                        }
                    }
                    self->rebuildPlaylistModel();
                    if (currentUpdated) emit self->trackChanged();
                },
                Qt::QueuedConnection);
        };

        for (const Job& job : jobs) {
            if (!self) return;
            batch.append({job.index, readTrackMeta(job.localPath)});
            if (batch.size() >= kBatchSize) flush();
        }
        flush();
    });
}

void AudioEngine::loadDemoTrack(int presetIndex, bool recordHistory) {
    if (m_demoTrackCount <= 0) m_demoTrackCount = kDemoTrackCount;
    if (recordHistory && m_source == Source::Demo && m_demoTrackIndex >= 0)
        pushHistory(m_demoTrackIndex);
    clearAbLoop();
    m_demoTrackIndex = std::clamp(presetIndex, 0, m_demoTrackCount - 1);
    m_selectedTrackIndex = m_demoTrackIndex;
    const DemoTrackInfo info = DemoSynth::trackInfo(m_demoTrackIndex);
    m_title = info.title;
    m_artist = info.artist;
    m_album = QStringLiteral("QTape Synth Sessions");
    m_codec = QStringLiteral("SYNTH");
    m_bitDepth = 24;
    m_bitrateKbps = info.kbps;
    m_stereo = true;
    m_demoPositionMs = 0;
    m_demoDurationMs = info.durationMs;
    m_synth.setTrackPreset(m_demoTrackIndex);
    m_analyzer.setSampleRate(kDemoSampleRate);
    m_analyzer.clear();
    m_dsp.setSampleRate(kDemoSampleRate);
    m_dsp.resetState();
    m_pcmSink.flush();
    m_pcmSink.ensureStarted(kDemoSampleRate);
    m_clippedLeft = m_clippedRight = false;
    setTrackWaveform(DemoSynth::trackEnvelope(m_demoTrackIndex, kWaveformBins));
    m_lyrics->loadDemoLyrics(m_demoTrackIndex);
    m_lyrics->updatePosition(0);
    loadDemoCoverArt(m_demoTrackIndex);
    setSource(Source::Demo);
    clearError();
    setStatus(QStringLiteral("DEMO │ %1 │ %2 BPM").arg(info.title.toUpper()).arg(info.bpm));
    rebuildPlaylistModel();
    emit trackChanged();
    emit durationChanged();
    emit positionChanged();
    emit selectedTrackChanged();
    setPlaying(true);
}

void AudioEngine::playTrackAt(int index) {
    if (!m_tracks.isEmpty()) {
        if (index < 0 || index >= int(m_tracks.size())) return;
        m_selectedTrackIndex = index;
        emit selectedTrackChanged();
        if (m_source != Source::File) {
            m_trackIndex = index;
            useFile();
        } else {
            loadTrack(index, true);
        }
        return;
    }
    if (index >= 0 && index < m_demoTrackCount) {
        stopSources();
        loadDemoTrack(index, true);
    }
}

void AudioEngine::playSelectedTrack() {
    playTrackAt(m_selectedTrackIndex);
}

void AudioEngine::enqueueTrackAt(int index) {
    const int count = activeItemCount();
    if (index < 0 || index >= count) return;
    if (!m_playQueue.contains(index))
        m_playQueue.append(index);
    else
        m_playQueue.removeAll(index);
    rebuildPlaylistModel();
}

void AudioEngine::enqueueSelectedTrack() {
    enqueueTrackAt(m_selectedTrackIndex);
}

void AudioEngine::clearQueue() {
    if (m_playQueue.isEmpty()) return;
    m_playQueue.clear();
    rebuildPlaylistModel();
}

bool AudioEngine::moveTrack(int fromIndex, int toIndex) {
    if (m_tracks.isEmpty()) return false;
    const int count = int(m_tracks.size());
    if (fromIndex < 0 || fromIndex >= count || toIndex < 0 || toIndex >= count ||
        fromIndex == toIndex)
        return false;

    const TrackEntry moved = m_tracks.takeAt(fromIndex);
    m_tracks.insert(toIndex, moved);

    auto remapIndex = [&](int idx) -> int {
        if (idx == fromIndex) return toIndex;
        if (fromIndex < toIndex && idx > fromIndex && idx <= toIndex) return idx - 1;
        if (fromIndex > toIndex && idx >= toIndex && idx < fromIndex) return idx + 1;
        return idx;
    };

    if (m_trackIndex >= 0) m_trackIndex = remapIndex(m_trackIndex);
    m_selectedTrackIndex = remapIndex(m_selectedTrackIndex);
    for (int& q : m_playQueue)
        q = remapIndex(q);
    for (int& h : m_playHistory)
        h = remapIndex(h);
    m_shuffleBag.clear();

    rebuildPlaylistModel();
    emit selectedTrackChanged();
    emit trackChanged();
    return true;
}

bool AudioEngine::moveSelectedTrack(int delta) {
    return moveTrack(m_selectedTrackIndex, m_selectedTrackIndex + delta);
}

void AudioEngine::sortPlaylist(int sortKey) {
    if (m_tracks.size() < 2) return;
    const QUrl currentUrl = (m_trackIndex >= 0 && m_trackIndex < int(m_tracks.size()))
                                ? m_tracks[m_trackIndex].url
                                : QUrl();
    const QUrl selectedUrl =
        (m_selectedTrackIndex >= 0 && m_selectedTrackIndex < int(m_tracks.size()))
            ? m_tracks[m_selectedTrackIndex].url
            : QUrl();

    const SortKey key = static_cast<SortKey>(std::clamp(sortKey, 0, 3));
    std::stable_sort(
        m_tracks.begin(), m_tracks.end(), [key](const TrackEntry& a, const TrackEntry& b) {
            switch (key) {
            case SortKey::Title:
                return a.effectiveTitle().compare(b.effectiveTitle(), Qt::CaseInsensitive) < 0;
            case SortKey::Artist: {
                const int cmp =
                    a.effectiveArtist().compare(b.effectiveArtist(), Qt::CaseInsensitive);
                if (cmp != 0) return cmp < 0;
                return a.effectiveTitle().compare(b.effectiveTitle(), Qt::CaseInsensitive) < 0;
            }
            case SortKey::Duration:
                return a.effectiveDurationMs() < b.effectiveDurationMs();
            case SortKey::Path:
            default:
                return a.url.toString().compare(b.url.toString(), Qt::CaseInsensitive) < 0;
            }
        });

    if (currentUrl.isValid()) {
        for (int i = 0; i < int(m_tracks.size()); ++i) {
            if (m_tracks[i].url == currentUrl) {
                m_trackIndex = i;
                break;
            }
        }
    }
    if (selectedUrl.isValid()) {
        for (int i = 0; i < int(m_tracks.size()); ++i) {
            if (m_tracks[i].url == selectedUrl) {
                m_selectedTrackIndex = i;
                break;
            }
        }
    }
    m_playQueue.clear();
    m_shuffleBag.clear();
    m_playHistory.clear();
    rebuildPlaylistModel();
    emit selectedTrackChanged();
    emit trackChanged();
}

void AudioEngine::moveSelection(int delta) {
    const int count = playlistCount();
    if (count <= 0) return;
    setSelectedTrackIndex(std::clamp(m_selectedTrackIndex + delta, 0, count - 1));
}

void AudioEngine::removeTrackAt(int index) {
    if (!m_tracks.isEmpty()) {
        if (index < 0 || index >= int(m_tracks.size())) return;
        ++m_scanGeneration;
        m_tracks.removeAt(index);

        m_playQueue.removeAll(index);
        for (int& q : m_playQueue)
            if (q > index) --q;
        m_playHistory.removeAll(index);
        for (int& h : m_playHistory)
            if (h > index) --h;
        m_shuffleBag.clear();

        if (m_tracks.isEmpty()) {
            stopSources();
            setSource(Source::Idle);
            m_trackIndex = -1;
            rebuildPlaylistModel();
            emit trackChanged();
            return;
        }
        if (index < m_trackIndex) {
            --m_trackIndex;
        } else if (index == m_trackIndex) {
            loadTrack(std::min(m_trackIndex, int(m_tracks.size()) - 1), false);
            return;
        }
        rebuildPlaylistModel();
        emit trackChanged();
        return;
    }
    if (m_demoTrackCount > 1 && index >= 0 && index < m_demoTrackCount) {
        --m_demoTrackCount;
        m_playQueue.removeAll(index);
        m_shuffleBag.clear();
        if (m_demoTrackIndex >= m_demoTrackCount) m_demoTrackIndex = m_demoTrackCount - 1;
        rebuildPlaylistModel();
        emit trackChanged();
    }
}

void AudioEngine::removeSelectedTrack() {
    removeTrackAt(m_selectedTrackIndex);
}

void AudioEngine::clearPlaylist() {
    ++m_scanGeneration;
    m_tracks.clear();
    m_playQueue.clear();
    m_shuffleBag.clear();
    m_playHistory.clear();
    m_trackIndex = -1;
    m_demoTrackCount = 0;
    clearAbLoop();
    setTrackWaveform({});
    m_lyrics->clear();
    clearCoverArt();
    stopSources();
    setSource(Source::Idle);
    m_title.clear();
    m_artist.clear();
    m_album.clear();
    m_codec.clear();
    m_bitDepth = 0;
    rebuildPlaylistModel();
    setStatus(QStringLiteral("PLAYLIST CLEARED │ press L to browse media or load the Synth Album"));
    emit trackChanged();
}

void AudioEngine::appendPlaylistInputs(const QStringList& inputs) {
    const PlaylistScan scan = collectPlaylist(inputs);
    if (!multimediaAvailable()) {
        setError(QStringLiteral(
            "Qt Multimedia not available in this build; using procedural Demo Album"));
        return;
    }
    if (scan.items.isEmpty()) {
        setError(scan.warnings.isEmpty() ? QStringLiteral("No playable files found in path")
                                         : scan.warnings.join(QStringLiteral(" · ")));
        return;
    }
    const bool wasEmpty = m_tracks.isEmpty();
    const int startIdx = int(m_tracks.size());
    for (const PlaylistEntry& pe : scan.items) {
        TrackEntry te;
        te.url = pe.url;
        te.titleHint = pe.titleHint;
        te.artistHint = pe.artistHint;
        te.durationHintMs = pe.durationHintMs;
        te.isRemote = !pe.url.isLocalFile();
        m_tracks.append(te);
    }
    m_shuffleBag.clear();
    if (!scan.warnings.isEmpty())
        setError(scan.warnings.join(QStringLiteral(" · ")));
    else
        clearError();
    rebuildPlaylistModel();
    startBackgroundMetadataScan(startIdx);
    emit trackChanged();
    if (wasEmpty || m_source != Source::File) useFile();
}

void AudioEngine::loadDemoAlbum() {
    ++m_scanGeneration;
    m_tracks.clear();
    m_playQueue.clear();
    m_shuffleBag.clear();
    m_playHistory.clear();
    m_trackIndex = -1;
    m_demoTrackCount = kDemoTrackCount;
    useDemo();
}

QVariantList AudioEngine::searchPlaylist(const QString& query) const {
    const QString trimmed = query.trimmed().toLower();
    if (trimmed.isEmpty()) return m_playlistModel;

    const QStringList tokens = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QVariantList prefixMatches;
    QVariantList otherMatches;

    for (const QVariant& v : m_playlistModel) {
        const QVariantMap item = v.toMap();
        const QString title = item.value(QStringLiteral("title")).toString().toLower();
        const QString artist = item.value(QStringLiteral("artist")).toString().toLower();
        const QString album = item.value(QStringLiteral("album")).toString().toLower();
        const QString display = item.value(QStringLiteral("displayTitle")).toString().toLower();
        const QString haystack = display + QLatin1Char(' ') + album;

        bool allMatch = true;
        for (const QString& tok : tokens) {
            if (!haystack.contains(tok)) {
                allMatch = false;
                break;
            }
        }
        if (!allMatch) continue;

        if (title.startsWith(tokens.first()) || artist.startsWith(tokens.first()))
            prefixMatches.append(item);
        else
            otherMatches.append(item);
    }

    prefixMatches.append(otherMatches);
    return prefixMatches;
}

bool AudioEngine::savePlaylistToFile(const QString& path) {
    if (m_tracks.isEmpty()) {
        setError(QStringLiteral("No file playlist to save (demo album is procedural)"));
        return false;
    }
    QList<PlaylistEntry> items;
    items.reserve(m_tracks.size());
    for (const TrackEntry& t : m_tracks) {
        items.append(
            PlaylistEntry{t.url, t.effectiveTitle(), t.effectiveArtist(), t.effectiveDurationMs()});
    }
    QString err;
    if (!saveM3u8(path, items, &err)) {
        setError(err);
        return false;
    }
    clearError();
    setStatus(QStringLiteral("SAVED │ %1 tracks -> %2").arg(items.size()).arg(path));
    return true;
}

QStringList AudioEngine::playlistPaths() const {
    QStringList out;
    out.reserve(m_tracks.size());
    for (const TrackEntry& t : m_tracks)
        out.append(t.url.isLocalFile() ? t.url.toLocalFile() : t.url.toString());
    return out;
}

// ---------------------------------------------------------------------------
// Sources
// ---------------------------------------------------------------------------

void AudioEngine::useDemo() {
    stopSources();
    if (m_demoTrackCount <= 0) m_demoTrackCount = kDemoTrackCount;
    m_playQueue.clear();
    m_shuffleBag.clear();
    m_playHistory.clear();
    loadDemoTrack(0, false);
}

void AudioEngine::loadPlaylist(const QStringList& inputs) {
    const PlaylistScan scan = collectPlaylist(inputs);
    if (!multimediaAvailable()) {
        setError(QStringLiteral(
            "Qt Multimedia not available in this build; use --demo for the showcase"));
        return;
    }
    if (scan.items.isEmpty()) {
        setError(scan.warnings.isEmpty() ? QStringLiteral("No playable files given")
                                         : scan.warnings.join(QStringLiteral(" · ")));
        return;
    }
    ++m_scanGeneration;
    m_tracks.clear();
    m_playQueue.clear();
    m_shuffleBag.clear();
    m_playHistory.clear();
    m_tracks.reserve(scan.items.size());
    for (const PlaylistEntry& pe : scan.items) {
        TrackEntry te;
        te.url = pe.url;
        te.titleHint = pe.titleHint;
        te.artistHint = pe.artistHint;
        te.durationHintMs = pe.durationHintMs;
        te.isRemote = !pe.url.isLocalFile();
        m_tracks.append(te);
    }
    m_trackIndex = 0;
    m_failedInARow = 0;
    if (!scan.warnings.isEmpty())
        setError(scan.warnings.join(QStringLiteral(" · ")));
    else
        clearError();
    rebuildPlaylistModel();
    startBackgroundMetadataScan(0);
    useFile();
}

void AudioEngine::useFile() {
#if QTAPE_HAVE_MULTIMEDIA
    if (m_tracks.isEmpty()) {
        setError(QStringLiteral("No playlist loaded"));
        return;
    }
    stopSources();
    ensurePlayer();
    m_analyzer.setSampleRate(48000);
    m_analyzer.clear();
    setSource(Source::File);
    loadTrack(m_trackIndex < 0 ? 0 : m_trackIndex, false);
#else
    setError(QStringLiteral("Qt Multimedia not available in this build"));
#endif
}

void AudioEngine::stopSources() {
    ++m_trackGeneration;
    stopMonitor();
    m_waveformScanner.cancel();
    m_pcmSink.stop();
    m_pending.clear();
    m_pendingRead = 0;
    m_staleTicks = kMaxStaleTicks + 1;
    m_lastTargets.fill(0.f);
    m_lastVuLeft = m_lastVuRight = m_lastPeakLeft = m_lastPeakRight = 0.f;
    m_lastMomLufs = m_lastShortLufs = kLufsFloor;
    resetLevels();
#if QTAPE_HAVE_MULTIMEDIA
    if (m_player) m_player->stop();
#endif
    setPosition(0);
    setDuration(0, false);
}

void AudioEngine::loadTrack(int index, bool recordHistory) {
#if QTAPE_HAVE_MULTIMEDIA
    if (!m_player || m_tracks.isEmpty()) return;
    if (recordHistory && m_source == Source::File && m_trackIndex >= 0 && m_trackIndex != index)
        pushHistory(m_trackIndex);
    const quint64 trackGen = ++m_trackGeneration;
    clearAbLoop();
    clearError();
    setPosition(0);
    m_trackIndex = std::clamp(index, 0, int(m_tracks.size()) - 1);
    m_selectedTrackIndex = m_trackIndex;
    const TrackEntry& entry = m_tracks.at(m_trackIndex);
    m_title = entry.effectiveTitle();
    m_artist = entry.effectiveArtist();
    m_album = entry.meta.album;
    m_codec = entry.meta.codec;
    m_bitDepth = entry.meta.bitDepth;
    m_bitrateKbps = entry.meta.bitrateKbps;
    m_buffersForTrack = 0;
    m_clippedLeft = m_clippedRight = false;
    m_pending.clear();
    m_pendingRead = 0;
    m_analyzer.clear();
    m_dsp.resetState();
    m_pcmSink.flush();
    setTrackWaveform({});
    if (entry.url.isLocalFile()) {
        const QString lp = entry.url.toLocalFile();
        m_waveformScanner.scan(entry.url, entry.effectiveDurationMs());
        m_lyrics->loadForAudioFile(lp, entry.meta.embeddedLyrics);
        loadCoverArtForFile(lp, entry.meta);
    } else {
        m_lyrics->clear();
        clearCoverArt();
    }
    setDuration(entry.effectiveDurationMs(), !entry.isRemote);
    rebuildPlaylistModel();
    emit trackChanged();
    emit selectedTrackChanged();
    setStatus(QStringLiteral("%1 │ TRACK %2/%3")
                  .arg(entry.isRemote ? QStringLiteral("LIVE") : QStringLiteral("FILE"))
                  .arg(m_trackIndex + 1)
                  .arg(m_tracks.size()));

    m_player->setSource(entry.url);
    m_player->setPlaybackRate(m_playbackRate);
    m_player->play();
    setPlaying(true);

    QTimer::singleShot(1500, this, [this, trackGen, index = m_trackIndex] {
        if (m_trackGeneration == trackGen && m_source == Source::File && m_trackIndex == index &&
            m_playing && m_buffersForTrack == 0 && m_errorText.isEmpty())
            setError(QStringLiteral(
                "No audio data received: audio device busy (another player running?) "
                "or Qt Multimedia FFmpeg backend missing"));
    });
#else
    Q_UNUSED(index);
    Q_UNUSED(recordHistory);
#endif
}

void AudioEngine::enqueuePcm(const float* interleavedStereo, int frames) {
    if (!interleavedStereo || frames <= 0) return;
    m_pending.insert(m_pending.end(), interleavedStereo, interleavedStereo + size_t(frames) * 2);
    const size_t maxPending = size_t(m_analyzer.sampleRate()) * kMaxPendingSeconds * 2;
    if (m_pending.size() - m_pendingRead > maxPending) {
        m_pending.erase(m_pending.begin(), m_pending.end() - qsizetype(maxPending));
        m_pendingRead = 0;
    }
}

// ---------------------------------------------------------------------------
// Qt Multimedia integration (QMediaPlayer -> QAudioBufferOutput -> DSP -> Sink)
// ---------------------------------------------------------------------------

#if QTAPE_HAVE_MULTIMEDIA

void AudioEngine::ensurePlayer() {
    if (m_player) return;
    QAudioFormat format;
    format.setSampleRate(48000);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    // Construct QAudioBufferOutput before QMediaPlayer so QObject child teardown
    // also destroys the output strictly before the player.
    m_bufferOutput = new QAudioBufferOutput(format, this);
    m_player = new QMediaPlayer(this);
    // Bypass QMediaPlayer's built-in QAudioOutput so all audio flows through
    // DspProcessor (10-band EQ + true Stereo Balance + Volume/Mute) into PcmAudioSink.
    m_player->setAudioOutput(nullptr);
    m_player->setAudioBufferOutput(m_bufferOutput);

    connect(m_bufferOutput, &QAudioBufferOutput::audioBufferReceived, this,
            &AudioEngine::ingestBuffer);
    connect(m_player, &QMediaPlayer::positionChanged, this, &AudioEngine::setPosition);
    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        setDuration(d, m_player->isSeekable());
        if (m_trackIndex >= 0 && m_trackIndex < int(m_tracks.size()) && d > 0)
            m_tracks[m_trackIndex].meta.durationMs = d;
        rebuildPlaylistModel();
    });
    connect(m_player, &QMediaPlayer::seekableChanged, this,
            [this](bool s) { setDuration(m_player->duration(), s); });
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, &AudioEngine::onMediaStatus);
    connect(m_player, &QMediaPlayer::errorOccurred, this, &AudioEngine::onPlayerError);
    connect(m_player, &QMediaPlayer::metaDataChanged, this, &AudioEngine::onMetaData);
}

void AudioEngine::ingestBuffer(const QAudioBuffer& buffer) {
    if (m_source != Source::File || m_stopped || !buffer.isValid()) return;
    const QAudioFormat format = buffer.format();
    const int channels = format.channelCount();
    const int frames = int(buffer.frameCount());
    if (channels <= 0 || frames <= 0) return;
    ++m_buffersForTrack;
    m_failedInARow = 0;

    const int sr = format.sampleRate() > 0 ? format.sampleRate() : 48000;
    m_analyzer.setSampleRate(sr);
    m_dsp.setSampleRate(sr);
    m_stereo = channels > 1;

    m_convert.resize(size_t(frames) * 2);
    if (format.sampleFormat() == QAudioFormat::Float) {
        const float* src = buffer.constData<float>();
        if (!src) return;
        for (int f = 0; f < frames; ++f) {
            const float* frame = src + qsizetype(f) * channels;
            m_convert[size_t(f) * 2] = frame[0];
            m_convert[size_t(f) * 2 + 1] = channels > 1 ? frame[1] : frame[0];
        }
    } else {
        const auto* bytes = buffer.constData<char>();
        const int bytesPerSample = format.bytesPerSample();
        if (!bytes || bytesPerSample <= 0) return;
        for (int f = 0; f < frames; ++f) {
            const char* frame = bytes + qsizetype(f) * channels * bytesPerSample;
            const float left = format.normalizedSampleValue(frame);
            const float right =
                channels > 1 ? format.normalizedSampleValue(frame + bytesPerSample) : left;
            m_convert[size_t(f) * 2] = left;
            m_convert[size_t(f) * 2 + 1] = right;
        }
    }

    // Stage 1: EQ + true Stereo Balance + soft limiter -> tap for SpectrumAnalyzer
    m_dsp.processEqAndBalance(m_convert.data(), frames);
    enqueuePcm(m_convert.data(), frames);

    // Stage 2: Smoothed Master Volume + Mute -> pull-mode QAudioSink
    m_dsp.applyMasterGain(m_convert.data(), frames);
    m_pcmSink.ensureStarted(sr);
    m_pcmSink.writeStereoFloat(m_convert.data(), frames);
}

void AudioEngine::onMediaStatus(QMediaPlayer::MediaStatus status) {
    if (status == QMediaPlayer::EndOfMedia && m_source == Source::File) {
        if (m_repeatMode == RepeatMode::One) {
            loadTrack(m_trackIndex, false);
            return;
        }
        if (m_repeatMode == RepeatMode::Off && !m_shuffle && m_playQueue.isEmpty() &&
            m_trackIndex + 1 >= int(m_tracks.size())) {
            stop();
            return;
        }
        nextTrack();
    }
}

void AudioEngine::onPlayerError(QMediaPlayer::Error error, const QString& message) {
    if (error == QMediaPlayer::NoError || m_source != Source::File) return;
    setError(QStringLiteral("ERROR │ %1 │ %2").arg(m_title, message.trimmed()));
    ++m_failedInARow;
    if (m_failedInARow >= int(m_tracks.size())) {
        pause();
        return;
    }
    const quint64 trackGen = m_trackGeneration;
    QTimer::singleShot(1500, this, [this, trackGen] {
        if (m_trackGeneration == trackGen && m_source == Source::File && !m_errorText.isEmpty())
            nextTrack();
    });
}

void AudioEngine::onMetaData() {
    if (!m_player || m_trackIndex < 0 || m_trackIndex >= int(m_tracks.size())) return;
    const QMediaMetaData meta = m_player->metaData();
    const QString title = meta.stringValue(QMediaMetaData::Title).trimmed();
    QString artist = meta.stringValue(QMediaMetaData::ContributingArtist).trimmed();
    if (artist.isEmpty()) artist = meta.stringValue(QMediaMetaData::AlbumArtist).trimmed();
    if (artist.isEmpty()) artist = meta.stringValue(QMediaMetaData::Author).trimmed();
    const QString album = meta.stringValue(QMediaMetaData::AlbumTitle).trimmed();
    const int br = meta.value(QMediaMetaData::AudioBitRate).toInt();
    if (br > 0) m_bitrateKbps = std::max(1, br / 1000);
    const QString codec = meta.stringValue(QMediaMetaData::AudioCodec).trimmed();
    if (!codec.isEmpty()) m_codec = codec;

#if QTAPE_HAVE_IMAGE
    if (!m_hasCoverArt) {
        const QVariant artVar = meta.value(QMediaMetaData::CoverArtImage);
        if (artVar.canConvert<QImage>()) {
            QImage img = artVar.value<QImage>();
            if (!img.isNull()) {
                if (img.width() > 256 || img.height() > 256)
                    img = img.scaled(256, 256, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                m_coverArtImage = img;
                m_hasCoverArt = true;
                m_coverArtSourceLabel = QStringLiteral("Stream Cover");
                emit coverArtChanged();
            }
        }
    }
#endif

    TrackEntry& entry = m_tracks[m_trackIndex];
    if (!title.isEmpty()) entry.meta.title = title;
    if (!artist.isEmpty()) entry.meta.artist = artist;
    if (!album.isEmpty()) entry.meta.album = album;

    const QString newTitle = title.isEmpty() ? entry.effectiveTitle() : title;
    const QString newArtist = artist.isEmpty() ? entry.effectiveArtist() : artist;
    const QString newAlbum = album.isEmpty() ? entry.meta.album : album;
    if (newTitle == m_title && newArtist == m_artist && newAlbum == m_album) return;
    m_title = newTitle;
    m_artist = newArtist;
    m_album = newAlbum;
    rebuildPlaylistModel();
    emit trackChanged();
}

#endif // QTAPE_HAVE_MULTIMEDIA
