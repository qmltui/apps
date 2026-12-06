#include "SpectrumAnalyzer.h"

#include <algorithm>
#include <cmath>

namespace cyber {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kSqrt2 = 1.41421356237309504880;
constexpr float kInvSqrt2f = 0.70710678f;
constexpr float kClipThreshold = 0.999f;
} // namespace

SpectrumAnalyzer::SpectrumAnalyzer(int sampleRate)
    : m_sampleRate(sampleRate > 0 ? sampleRate : 48000), m_scratch(kFftSize) {
    for (int n = 0; n < kFftSize; ++n)
        m_window[n] = float(0.5 * (1.0 - std::cos(2.0 * kPi * n / (kFftSize - 1))));
    rebuildBinTable();
    designFilters();
}

void SpectrumAnalyzer::setSampleRate(int rate) {
    if (rate <= 0 || rate == m_sampleRate) return;
    m_sampleRate = rate;
    rebuildBinTable();
    designFilters();
}

void SpectrumAnalyzer::setScopeLowPassHz(double cutoffHz) {
    const double clamped = cutoffHz <= 0.0 ? 0.0 : std::clamp(cutoffHz, 20.0, m_sampleRate * 0.45);
    if (clamped == m_scopeLowPassHz) return;
    m_scopeLowPassHz = clamped;
    if (m_scopeLowPassHz > 0.0) {
        m_lowPassLeft.designLowPass(m_scopeLowPassHz, m_sampleRate);
        m_lowPassRight.designLowPass(m_scopeLowPassHz, m_sampleRate);
    }
}

void SpectrumAnalyzer::setScopeStride(int stride) {
    if (stride <= 1)
        m_scopeStride = 1;
    else if (stride <= 2)
        m_scopeStride = 2;
    else if (stride <= 4)
        m_scopeStride = 4;
    else
        m_scopeStride = 8;
}

double SpectrumAnalyzer::scopeWindowMs() const {
    return (double(kScopePoints) * double(m_scopeStride) * 1000.0) /
           double(std::max(1, m_sampleRate));
}

void SpectrumAnalyzer::setScopeMidSide(bool midSide) {
    m_scopeMidSide = midSide;
}

void SpectrumAnalyzer::designFilters() {
    m_lufsBlockFrames = std::max(1, m_sampleRate / 10); // 100 ms blocks
    if (m_scopeLowPassHz > 0.0) {
        m_lowPassLeft.designLowPass(m_scopeLowPassHz, m_sampleRate);
        m_lowPassRight.designLowPass(m_scopeLowPassHz, m_sampleRate);
    }
    // ITU-R BS.1770-4 K-weighting: Stage 1 pre-filter shelf (+4 dB @ 1681.97 Hz),
    // Stage 2 RLB high-pass (@ 38.135 Hz).
    m_kShelfLeft.designHighShelf(1681.974, 4.0, 0.707175, m_sampleRate);
    m_kShelfRight.designHighShelf(1681.974, 4.0, 0.707175, m_sampleRate);
    m_kHighPassLeft.designHighPass(38.135, 0.500327, m_sampleRate);
    m_kHighPassRight.designHighPass(38.135, 0.500327, m_sampleRate);
}

void SpectrumAnalyzer::Biquad::designLowPass(double cutoffHz, double sampleRate) {
    const double w0 = 2.0 * kPi * std::clamp(cutoffHz, 1.0, sampleRate * 0.45) / sampleRate;
    const double cosw0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * kSqrt2);
    const double a0 = 1.0 + alpha;
    b0 = float((1.0 - cosw0) / 2.0 / a0);
    b1 = float((1.0 - cosw0) / a0);
    b2 = b0;
    a1 = float(-2.0 * cosw0 / a0);
    a2 = float((1.0 - alpha) / a0);
    reset();
}

void SpectrumAnalyzer::Biquad::designHighShelf(double freqHz, double gainDb, double q,
                                               double sampleRate) {
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freqHz, 1.0, sampleRate * 0.45) / sampleRate;
    const double cosw0 = std::cos(w0);
    const double sinw0 = std::sin(w0);
    const double alpha = sinw0 / (2.0 * q);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(a) * alpha;
    const double a0 = (a + 1.0) - (a - 1.0) * cosw0 + twoSqrtAAlpha;
    b0 = float((a * ((a + 1.0) + (a - 1.0) * cosw0 + twoSqrtAAlpha)) / a0);
    b1 = float((-2.0 * a * ((a - 1.0) + (a + 1.0) * cosw0)) / a0);
    b2 = float((a * ((a + 1.0) + (a - 1.0) * cosw0 - twoSqrtAAlpha)) / a0);
    a1 = float((2.0 * ((a - 1.0) - (a + 1.0) * cosw0)) / a0);
    a2 = float(((a + 1.0) - (a - 1.0) * cosw0 - twoSqrtAAlpha) / a0);
    reset();
}

void SpectrumAnalyzer::Biquad::designHighPass(double freqHz, double q, double sampleRate) {
    const double w0 = 2.0 * kPi * std::clamp(freqHz, 1.0, sampleRate * 0.45) / sampleRate;
    const double cosw0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = float(((1.0 + cosw0) / 2.0) / a0);
    b1 = float(-(1.0 + cosw0) / a0);
    b2 = b0;
    a1 = float((-2.0 * cosw0) / a0);
    a2 = float((1.0 - alpha) / a0);
    reset();
}

void SpectrumAnalyzer::rebuildBinTable() {
    const double binHz = double(m_sampleRate) / kFftSize;
    for (int b = 0; b <= kBandCount; ++b) {
        const int bin = int(std::lround(bandLowerEdgeHz(b) / binHz));
        m_binEdges[b] = std::clamp(bin, 1, kFftSize / 2 - 1);
    }
    for (int b = 1; b <= kBandCount; ++b)
        m_binEdges[b] = std::min(kFftSize / 2, std::max(m_binEdges[b], m_binEdges[b - 1] + 1));
}

void SpectrumAnalyzer::pushInterleaved(const float* samples, int frameCount, int channels) {
    if (!samples || frameCount <= 0 || channels <= 0) return;
    for (int f = 0; f < frameCount; ++f) {
        const float* frame = samples + qsizetype(f) * channels;
        const float l = frame[0];
        const float r = channels > 1 ? frame[1] : l;
        m_mono[m_writePos] = 0.5f * (l + r);

        float scopeL = l;
        float scopeR = r;
        if (m_scopeLowPassHz > 0.0) {
            scopeL = m_lowPassLeft.process(l);
            scopeR = channels > 1 ? m_lowPassRight.process(r) : scopeL;
        }
        m_left[m_writePos] = scopeL;
        m_right[m_writePos] = scopeR;
        m_scopeMono[m_writePos] = 0.5f * (scopeL + scopeR);
        m_writePos = (m_writePos + 1) % kScopeRingSize;

        m_sumSqLeft += double(l) * l;
        m_sumSqRight += double(r) * r;
        m_sumLeftRight += double(l) * r;

        const float absL = std::abs(l);
        const float absR = std::abs(r);
        m_peakLeft = std::max(m_peakLeft, absL);
        m_peakRight = std::max(m_peakRight, absR);
        if (absL >= kClipThreshold) m_clippedLeft = true;
        if (absR >= kClipThreshold) m_clippedRight = true;

        // K-weighted loudness accumulation (sum of L + R channel mean-square powers)
        const float kl = m_kHighPassLeft.process(m_kShelfLeft.process(l));
        const float kr = channels > 1 ? m_kHighPassRight.process(m_kShelfRight.process(r)) : kl;
        m_lufsAccumPower += double(kl) * kl + double(kr) * kr;
        ++m_lufsAccumFrames;
        if (m_lufsAccumFrames >= m_lufsBlockFrames) {
            m_lufsBlocks[size_t(m_lufsBlockHead)] = m_lufsAccumPower / double(m_lufsAccumFrames);
            m_lufsBlockHead = (m_lufsBlockHead + 1) % kLufsMaxBlocks;
            m_lufsBlockCount = std::min(kLufsMaxBlocks, m_lufsBlockCount + 1);
            m_lufsAccumPower = 0.0;
            m_lufsAccumFrames = 0;
        }
    }
    m_rmsCount += frameCount;
    m_dirty = true;
}

void SpectrumAnalyzer::clear() {
    m_mono.fill(0.f);
    m_left.fill(0.f);
    m_right.fill(0.f);
    m_scopeMono.fill(0.f);
    m_lowPassLeft.reset();
    m_lowPassRight.reset();
    m_kShelfLeft.reset();
    m_kShelfRight.reset();
    m_kHighPassLeft.reset();
    m_kHighPassRight.reset();
    m_writePos = 0;
    m_sumSqLeft = m_sumSqRight = m_sumLeftRight = 0.0;
    m_peakLeft = m_peakRight = 0.f;
    m_clippedLeft = m_clippedRight = false;
    m_rmsCount = 0;
    m_lufsAccumFrames = 0;
    m_lufsAccumPower = 0.0;
    m_lufsBlocks.fill(0.0);
    m_lufsBlockHead = 0;
    m_lufsBlockCount = 0;
    m_dirty = false;
}

float SpectrumAnalyzer::computeLufs(int blockCount) const {
    const int n = std::min(blockCount, m_lufsBlockCount);
    double sum = 0.0;
    int count = 0;
    for (int i = 0; i < n; ++i) {
        const int idx = (m_lufsBlockHead - 1 - i + kLufsMaxBlocks) % kLufsMaxBlocks;
        sum += m_lufsBlocks[size_t(idx)];
        ++count;
    }
    // Include current in-progress partial block if no full block is ready yet
    if (count == 0 && m_lufsAccumFrames > 0) {
        sum = m_lufsAccumPower / double(m_lufsAccumFrames);
        count = 1;
    }
    if (count == 0) return kLufsFloor;
    const double meanPower = sum / double(count);
    if (meanPower <= 1e-10) return kLufsFloor;
    const double lufs = -0.691 + 10.0 * std::log10(meanPower);
    return float(std::clamp(lufs, double(kLufsFloor), 0.0));
}

Analysis SpectrumAnalyzer::analyze() {
    Analysis out;

    // 1. Unroll the newest kFftSize mono frames oldest to newest and apply Hann window.
    const int fftStart = (m_writePos - kFftSize + kScopeRingSize) % kScopeRingSize;
    for (int i = 0; i < kFftSize; ++i) {
        const int idx = (fftStart + i) % kScopeRingSize;
        m_scratch[i] = {m_mono[idx] * m_window[i], 0.f};
    }
    fft(m_scratch);

    // 2. Band levels
    const double norm = 4.0 / kFftSize;
    for (int b = 0; b < kBandCount; ++b) {
        double amp = 0.0;
        for (int k = m_binEdges[b]; k < m_binEdges[b + 1]; ++k)
            amp = std::max(amp, std::abs(m_scratch[k]) * norm);
        const double db = 20.0 * std::log10(std::max(amp, 1e-6));
        out.bands[b] = float(std::clamp((db - kFloorDb) / -kFloorDb, 0.0, 1.0));
    }

    // 3. RMS, peak, clip, correlation, and K-weighted loudness
    if (m_rmsCount > 0) {
        out.rmsLeft = float(std::sqrt(m_sumSqLeft / double(m_rmsCount)));
        out.rmsRight = float(std::sqrt(m_sumSqRight / double(m_rmsCount)));
        const double denom = std::sqrt(m_sumSqLeft * m_sumSqRight);
        if (denom > 1e-12) out.correlation = float(std::clamp(m_sumLeftRight / denom, -1.0, 1.0));
    }
    out.peakLeft = std::min(1.f, m_peakLeft);
    out.peakRight = std::min(1.f, m_peakRight);
    out.clippedLeft = m_clippedLeft;
    out.clippedRight = m_clippedRight;
    out.momentaryLufs = computeLufs(4);  // 400 ms
    out.shortTermLufs = computeLufs(30); // 3.0 s

    m_sumSqLeft = m_sumSqRight = m_sumLeftRight = 0.0;
    m_peakLeft = m_peakRight = 0.f;
    m_clippedLeft = m_clippedRight = false;
    m_rmsCount = 0;

    // 4. Trigger-aligned scope window with configurable stride and optional Mid/Side
    const int span = kScopePoints * m_scopeStride;
    const int maxTriggerSearch = std::min(kScopeTriggerSearch, kScopeRingSize - span - 2);
    auto ringAt = [this](int offsetFromNewest) {
        return (m_writePos - 1 - offsetFromNewest + kScopeRingSize * 2) % kScopeRingSize;
    };
    int start = span - 1;
    for (int back = 0; back < maxTriggerSearch; ++back) {
        const int candidate = start + back;
        const float now = m_scopeMono[ringAt(candidate)];
        const float before = m_scopeMono[ringAt(candidate + 1)];
        if (before < 0.f && now >= 0.f) {
            start = candidate;
            out.scopeTriggered = true;
            break;
        }
    }
    for (int i = 0; i < kScopePoints; ++i) {
        const int idx = ringAt(start - i * m_scopeStride);
        const float l = std::clamp(m_left[idx], -1.f, 1.f);
        const float r = std::clamp(m_right[idx], -1.f, 1.f);
        if (m_scopeMidSide) {
            out.scopeLeft[i] = std::clamp((l + r) * kInvSqrt2f, -1.f, 1.f);
            out.scopeRight[i] = std::clamp((l - r) * kInvSqrt2f, -1.f, 1.f);
        } else {
            out.scopeLeft[i] = l;
            out.scopeRight[i] = r;
        }
    }

    m_dirty = false;
    return out;
}

double SpectrumAnalyzer::bandLowerEdgeHz(int band) {
    const int b = std::clamp(band, 0, kBandCount);
    return kBandLowHz * std::pow(kBandHighHz / kBandLowHz, double(b) / kBandCount);
}

double SpectrumAnalyzer::bandCenterHz(int band) {
    return std::sqrt(bandLowerEdgeHz(band) * bandLowerEdgeHz(band + 1));
}

int SpectrumAnalyzer::bandIndexForFrequency(double hz) {
    if (hz < kBandLowHz || hz >= kBandHighHz) return -1;
    const double pos = kBandCount * std::log(hz / kBandLowHz) / std::log(kBandHighHz / kBandLowHz);
    return std::clamp(int(std::floor(pos)), 0, kBandCount - 1);
}

QString SpectrumAnalyzer::formatFrequencyLabel(double hz) {
    if (hz < 1000.0) return QString::number(int(std::lround(hz)));
    if (hz < 10000.0) {
        const int tenths = int(std::lround(hz / 100.0));
        const int k = tenths / 10;
        const int d = tenths % 10;
        return d ? QStringLiteral("%1k%2").arg(k).arg(d) : QStringLiteral("%1k").arg(k);
    }
    return QStringLiteral("%1k").arg(int(std::lround(hz / 1000.0)));
}

QStringList SpectrumAnalyzer::bandLabels() {
    QStringList labels;
    labels.reserve(kBandCount);
    for (int b = 0; b < kBandCount; ++b)
        labels << formatFrequencyLabel(bandCenterHz(b));
    return labels;
}

void SpectrumAnalyzer::fft(std::vector<std::complex<float>>& a) {
    const int n = int(a.size());
    if (n <= 1 || (n & (n - 1)) != 0) return;

    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }

    for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / len;
        const std::complex<float> wlen(float(std::cos(ang)), float(std::sin(ang)));
        for (int i = 0; i < n; i += len) {
            std::complex<float> w(1.f, 0.f);
            for (int k = 0; k < len / 2; ++k) {
                const std::complex<float> u = a[i + k];
                const std::complex<float> v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

} // namespace cyber
