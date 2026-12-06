#pragma once

#include <QString>
#include <QStringList>

#include <array>

namespace cyber {

constexpr int kEqBandCount = 10;

struct EqPreset {
    QString name;
    float preampDb = 0.f;
    std::array<float, kEqBandCount> gainsDb{};
};

// Pure C++ real-time stereo float PCM DSP stage:
//   Stage 1 (pre-meter): Preamp + 10-band ISO graphic equalizer + true Stereo
//                        Balance + transparent soft-clip safety limiter.
//   Stage 2 (post-meter): Smoothed Master Volume + Mute (zipper-free).
// Splitting the two stages keeps spectrum/VU/LUFS metering readable at low
// listening volumes while making EQ and Balance affect both sound and meters.
class DspProcessor {
public:
    explicit DspProcessor(int sampleRate = 48000);

    void setSampleRate(int rate);
    int sampleRate() const { return m_sampleRate; }

    void setEqEnabled(bool enabled);
    bool eqEnabled() const { return m_eqEnabled; }

    void setPreampDb(float db);
    float preampDb() const { return m_preampDb; }

    void setBandGainDb(int band, float db);
    float bandGainDb(int band) const;
    std::array<float, kEqBandCount> bandGainsDb() const { return m_gainsDb; }

    void applyPreset(int presetIndex);
    int presetIndex() const { return m_presetIndex; }
    QString presetName() const;

    void setBalance(float balance); // -1.0 (left) .. 0.0 (center) .. +1.0 (right)
    float balance() const { return m_balance; }

    void setVolume(float volume); // 0.0 .. 1.0
    float volume() const { return m_volume; }

    void setMuted(bool muted);
    bool muted() const { return m_muted; }

    void resetState();

    // Stage 1: in-place EQ + Preamp + Stereo Balance + soft limiter.
    void processEqAndBalance(float* interleavedStereo, int frameCount);

    // Stage 2: in-place smoothed master volume & mute.
    void applyMasterGain(float* interleavedStereo, int frameCount);

    // Convenience helper running Stage 1 then Stage 2.
    void processInterleaved(float* interleavedStereo, int frameCount);

    static const std::array<double, kEqBandCount>& bandFrequenciesHz();
    static QStringList bandLabels();
    static int presetCount();
    static EqPreset presetAt(int index);

private:
    struct Biquad {
        float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
        float x1L = 0.f, x2L = 0.f, y1L = 0.f, y2L = 0.f;
        float x1R = 0.f, x2R = 0.f, y1R = 0.f, y2R = 0.f;

        void setUnity();
        void designPeaking(double freqHz, double gainDb, double q, double sampleRate);
        void designLowShelf(double freqHz, double gainDb, double q, double sampleRate);
        void designHighShelf(double freqHz, double gainDb, double q, double sampleRate);
        void reset();
        void processFrame(float& l, float& r);
    };

    void redesignBand(int band);
    void redesignAllBands();
    void updateActiveFlag();

    int m_sampleRate = 48000;
    bool m_eqEnabled = true;
    bool m_eqActive = false; // true only when enabled and any gain/preamp != 0
    int m_presetIndex = 0;   // -1 = Custom
    float m_preampDb = 0.f;
    float m_preampLin = 1.f;
    std::array<float, kEqBandCount> m_gainsDb{};
    std::array<Biquad, kEqBandCount> m_filters{};

    float m_balance = 0.f;
    float m_volume = 0.8f;
    bool m_muted = false;

    // Smoothed linear gains (5 ms ramp)
    float m_curLeftBal = 1.f;
    float m_curRightBal = 1.f;
    float m_curMaster = 0.8f;
};

} // namespace cyber
