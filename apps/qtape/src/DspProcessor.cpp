#include "DspProcessor.h"

#include <algorithm>
#include <cmath>

namespace cyber {

namespace {

constexpr double kPi = 3.14159265358979323846;

inline float softLimit(float x) {
    constexpr float kKnee = 0.90f;
    constexpr float kHead = 0.10f;
    const float a = std::abs(x);
    if (a <= kKnee) return x;
    const float limited = kKnee + kHead * std::tanh((a - kKnee) / kHead);
    return x < 0.f ? -limited : limited;
}

} // namespace

const std::array<double, kEqBandCount>& DspProcessor::bandFrequenciesHz() {
    static const std::array<double, kEqBandCount> kFreqs = {
        60.0, 170.0, 310.0, 600.0, 1000.0, 3000.0, 6000.0, 12000.0, 14000.0, 16000.0};
    return kFreqs;
}

QStringList DspProcessor::bandLabels() {
    return {QStringLiteral("60"),  QStringLiteral("170"), QStringLiteral("310"),
            QStringLiteral("600"), QStringLiteral("1k"),  QStringLiteral("3k"),
            QStringLiteral("6k"),  QStringLiteral("12k"), QStringLiteral("14k"),
            QStringLiteral("16k")};
}

int DspProcessor::presetCount() {
    return 7;
}

EqPreset DspProcessor::presetAt(int index) {
    switch (std::clamp(index, 0, presetCount() - 1)) {
    case 0:
        return {QStringLiteral("FLAT"), 0.f, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}};
    case 1:
        return {QStringLiteral("ROCK"),
                -2.f,
                {4.5f, 3.0f, -1.5f, -2.5f, -1.0f, 2.0f, 4.5f, 5.5f, 5.5f, 5.0f}};
    case 2:
        return {QStringLiteral("ELECTRONIC"),
                -2.f,
                {5.5f, 4.0f, 1.0f, -1.5f, -1.0f, 1.5f, 3.0f, 4.5f, 5.0f, 4.5f}};
    case 3:
        return {QStringLiteral("JAZZ"),
                -1.f,
                {2.5f, 1.5f, 0.5f, 1.5f, -1.0f, -1.0f, 0.5f, 2.0f, 3.0f, 3.5f}};
    case 4:
        return {QStringLiteral("VOCAL"),
                -1.f,
                {-2.0f, -1.5f, 1.0f, 3.5f, 4.5f, 3.5f, 1.5f, 0.0f, -1.0f, -1.5f}};
    case 5:
        return {QStringLiteral("BASS BOOST"),
                -3.f,
                {7.0f, 5.5f, 3.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.5f, 1.0f, 1.0f}};
    default:
        return {QStringLiteral("LATE NIGHT"),
                -1.f,
                {3.0f, 2.0f, 0.0f, -1.0f, 1.0f, 2.0f, 0.0f, -2.5f, -4.0f, -5.0f}};
    }
}

void DspProcessor::Biquad::setUnity() {
    b0 = 1.f;
    b1 = b2 = a1 = a2 = 0.f;
}

void DspProcessor::Biquad::reset() {
    x1L = x2L = y1L = y2L = 0.f;
    x1R = x2R = y1R = y2R = 0.f;
}

void DspProcessor::Biquad::designPeaking(double freqHz, double gainDb, double q,
                                         double sampleRate) {
    if (std::abs(gainDb) < 0.05) {
        setUnity();
        return;
    }
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freqHz, 20.0, sampleRate * 0.45) / sampleRate;
    const double cosw0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double a0 = 1.0 + alpha / a;
    b0 = float((1.0 + alpha * a) / a0);
    b1 = float((-2.0 * cosw0) / a0);
    b2 = float((1.0 - alpha * a) / a0);
    a1 = float((-2.0 * cosw0) / a0);
    a2 = float((1.0 - alpha / a) / a0);
}

void DspProcessor::Biquad::designLowShelf(double freqHz, double gainDb, double q,
                                          double sampleRate) {
    if (std::abs(gainDb) < 0.05) {
        setUnity();
        return;
    }
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freqHz, 20.0, sampleRate * 0.45) / sampleRate;
    const double cosw0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(a) * alpha;
    const double a0 = (a + 1.0) + (a - 1.0) * cosw0 + twoSqrtAAlpha;
    b0 = float((a * ((a + 1.0) - (a - 1.0) * cosw0 + twoSqrtAAlpha)) / a0);
    b1 = float((2.0 * a * ((a - 1.0) - (a + 1.0) * cosw0)) / a0);
    b2 = float((a * ((a + 1.0) - (a - 1.0) * cosw0 - twoSqrtAAlpha)) / a0);
    a1 = float((-2.0 * ((a - 1.0) + (a + 1.0) * cosw0)) / a0);
    a2 = float(((a + 1.0) + (a - 1.0) * cosw0 - twoSqrtAAlpha) / a0);
}

void DspProcessor::Biquad::designHighShelf(double freqHz, double gainDb, double q,
                                           double sampleRate) {
    if (std::abs(gainDb) < 0.05) {
        setUnity();
        return;
    }
    const double a = std::pow(10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * std::clamp(freqHz, 20.0, sampleRate * 0.45) / sampleRate;
    const double cosw0 = std::cos(w0);
    const double alpha = std::sin(w0) / (2.0 * q);
    const double twoSqrtAAlpha = 2.0 * std::sqrt(a) * alpha;
    const double a0 = (a + 1.0) - (a - 1.0) * cosw0 + twoSqrtAAlpha;
    b0 = float((a * ((a + 1.0) + (a - 1.0) * cosw0 + twoSqrtAAlpha)) / a0);
    b1 = float((-2.0 * a * ((a - 1.0) + (a + 1.0) * cosw0)) / a0);
    b2 = float((a * ((a + 1.0) + (a - 1.0) * cosw0 - twoSqrtAAlpha)) / a0);
    a1 = float((2.0 * ((a - 1.0) - (a + 1.0) * cosw0)) / a0);
    a2 = float(((a + 1.0) - (a - 1.0) * cosw0 - twoSqrtAAlpha) / a0);
}

void DspProcessor::Biquad::processFrame(float& l, float& r) {
    const float yl = b0 * l + b1 * x1L + b2 * x2L - a1 * y1L - a2 * y2L;
    x2L = x1L;
    x1L = l;
    y2L = y1L;
    y1L = yl;
    l = yl;

    const float yr = b0 * r + b1 * x1R + b2 * x2R - a1 * y1R - a2 * y2R;
    x2R = x1R;
    x1R = r;
    y2R = y1R;
    y1R = yr;
    r = yr;
}

DspProcessor::DspProcessor(int sampleRate) : m_sampleRate(sampleRate > 0 ? sampleRate : 48000) {
    redesignAllBands();
}

void DspProcessor::setSampleRate(int rate) {
    if (rate <= 0 || rate == m_sampleRate) return;
    m_sampleRate = rate;
    redesignAllBands();
    resetState();
}

void DspProcessor::setEqEnabled(bool enabled) {
    m_eqEnabled = enabled;
    updateActiveFlag();
}

void DspProcessor::setPreampDb(float db) {
    m_preampDb = std::clamp(db, -12.f, 12.f);
    m_preampLin = float(std::pow(10.0, double(m_preampDb) / 20.0));
    m_presetIndex = -1;
    updateActiveFlag();
}

void DspProcessor::setBandGainDb(int band, float db) {
    if (band < 0 || band >= kEqBandCount) return;
    m_gainsDb[size_t(band)] = std::clamp(db, -12.f, 12.f);
    m_presetIndex = -1;
    redesignBand(band);
    updateActiveFlag();
}

float DspProcessor::bandGainDb(int band) const {
    if (band < 0 || band >= kEqBandCount) return 0.f;
    return m_gainsDb[size_t(band)];
}

void DspProcessor::applyPreset(int presetIndex) {
    const int idx = std::clamp(presetIndex, 0, presetCount() - 1);
    const EqPreset p = presetAt(idx);
    m_presetIndex = idx;
    m_preampDb = p.preampDb;
    m_preampLin = float(std::pow(10.0, double(m_preampDb) / 20.0));
    m_gainsDb = p.gainsDb;
    redesignAllBands();
    updateActiveFlag();
}

QString DspProcessor::presetName() const {
    if (m_presetIndex < 0 || m_presetIndex >= presetCount()) return QStringLiteral("CUSTOM");
    return presetAt(m_presetIndex).name;
}

void DspProcessor::setBalance(float balance) {
    m_balance = std::clamp(balance, -1.f, 1.f);
}

void DspProcessor::setVolume(float volume) {
    m_volume = std::clamp(volume, 0.f, 1.f);
}

void DspProcessor::setMuted(bool muted) {
    m_muted = muted;
}

void DspProcessor::resetState() {
    for (Biquad& f : m_filters)
        f.reset();
    m_curLeftBal = m_balance > 0.f ? (1.f - m_balance) : 1.f;
    m_curRightBal = m_balance < 0.f ? (1.f + m_balance) : 1.f;
    m_curMaster = m_muted ? 0.f : m_volume;
}

void DspProcessor::redesignBand(int band) {
    const double freq = bandFrequenciesHz()[size_t(band)];
    const double gain = double(m_gainsDb[size_t(band)]);
    if (band == 0)
        m_filters[size_t(band)].designLowShelf(freq, gain, 0.7071, m_sampleRate);
    else if (band == kEqBandCount - 1)
        m_filters[size_t(band)].designHighShelf(freq, gain, 0.7071, m_sampleRate);
    else
        m_filters[size_t(band)].designPeaking(freq, gain, 1.4142, m_sampleRate);
}

void DspProcessor::redesignAllBands() {
    for (int b = 0; b < kEqBandCount; ++b)
        redesignBand(b);
}

void DspProcessor::updateActiveFlag() {
    if (!m_eqEnabled) {
        m_eqActive = false;
        return;
    }
    bool any = std::abs(m_preampDb) >= 0.05f;
    for (float g : m_gainsDb)
        any = any || (std::abs(g) >= 0.05f);
    m_eqActive = any;
}

void DspProcessor::processEqAndBalance(float* interleavedStereo, int frameCount) {
    if (!interleavedStereo || frameCount <= 0) return;

    const float targetL = m_balance > 0.f ? (1.f - m_balance) : 1.f;
    const float targetR = m_balance < 0.f ? (1.f + m_balance) : 1.f;
    const float alpha = 1.f / std::max(1.f, float(m_sampleRate) * 0.005f); // ~5 ms ramp

    for (int f = 0; f < frameCount; ++f) {
        float l = interleavedStereo[size_t(f) * 2];
        float r = interleavedStereo[size_t(f) * 2 + 1];

        if (m_eqActive) {
            l *= m_preampLin;
            r *= m_preampLin;
            for (int b = 0; b < kEqBandCount; ++b) {
                if (std::abs(m_gainsDb[size_t(b)]) >= 0.05f)
                    m_filters[size_t(b)].processFrame(l, r);
            }
        }

        m_curLeftBal += (targetL - m_curLeftBal) * alpha;
        m_curRightBal += (targetR - m_curRightBal) * alpha;
        l *= m_curLeftBal;
        r *= m_curRightBal;

        interleavedStereo[size_t(f) * 2] = softLimit(l);
        interleavedStereo[size_t(f) * 2 + 1] = softLimit(r);
    }
}

void DspProcessor::applyMasterGain(float* interleavedStereo, int frameCount) {
    if (!interleavedStereo || frameCount <= 0) return;

    const float targetGain = m_muted ? 0.f : m_volume;
    const float alpha = 1.f / std::max(1.f, float(m_sampleRate) * 0.005f);

    for (int f = 0; f < frameCount; ++f) {
        m_curMaster += (targetGain - m_curMaster) * alpha;
        interleavedStereo[size_t(f) * 2] *= m_curMaster;
        interleavedStereo[size_t(f) * 2 + 1] *= m_curMaster;
    }
}

void DspProcessor::processInterleaved(float* interleavedStereo, int frameCount) {
    processEqAndBalance(interleavedStereo, frameCount);
    applyMasterGain(interleavedStereo, frameCount);
}

} // namespace cyber
