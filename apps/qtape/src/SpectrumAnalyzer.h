#pragma once

#include <QString>
#include <QStringList>

#include <array>
#include <complex>
#include <vector>

namespace cyber {

constexpr int kBandCount = 24;
constexpr int kFftSize = 2048; // power of two
constexpr int kScopePoints = 512;
constexpr int kScopeRingSize = 8192; // supports up to stride 8 + full trigger search
constexpr int kDefaultScopeStride = 2;
constexpr int kScopeTriggerSearch = 1024;
constexpr double kBandLowHz = 40.0;
constexpr double kBandHighHz = 18000.0;
constexpr double kFloorDb = -60.0; // maps to level 0.0; 0 dBFS maps to 1.0
constexpr float kLufsFloor = -70.0f;

struct Analysis {
    std::array<float, kBandCount> bands{}; // 0..1, dB mapped
    float rmsLeft = 0.f;                   // raw RMS of the frames since the last analyze()
    float rmsRight = 0.f;
    float peakLeft = 0.f; // linear sample peak since last analyze()
    float peakRight = 0.f;
    bool clippedLeft = false; // any sample >= 0.999 since last analyze()
    bool clippedRight = false;
    float momentaryLufs = kLufsFloor;            // 400 ms K-weighted loudness (LUFS)
    float shortTermLufs = kLufsFloor;            // 3.0 s K-weighted loudness (LUFS)
    float correlation = 1.f;                     // normalized L/R correlation, +1 mono, -1 inverted
    std::array<float, kScopePoints> scopeLeft{}; // trigger-aligned window, -1..1 (or M if M/S)
    std::array<float, kScopePoints> scopeRight{}; // -1..1 (or S if M/S)
    bool scopeTriggered = false;                  // a rising zero crossing anchored the window
};

// Pure C++ spectrum, loudness, and oscilloscope analyzer. No Qt Multimedia
// dependency so it can be unit tested and shared across File, Demo, and Monitor.
class SpectrumAnalyzer {
public:
    explicit SpectrumAnalyzer(int sampleRate = 48000);

    void setSampleRate(int rate);
    int sampleRate() const { return m_sampleRate; }

    // Low-pass applied to the scope display path only (the FFT stays unfiltered).
    // 0 disables the filter and shows the raw samples.
    void setScopeLowPassHz(double cutoffHz);
    double scopeLowPassHz() const { return m_scopeLowPassHz; }

    // Decimation stride for the oscilloscope window (1, 2, 4, or 8).
    void setScopeStride(int stride);
    int scopeStride() const { return m_scopeStride; }
    double scopeWindowMs() const;

    // When true, scopeLeft carries Mid (L+R)/sqrt(2) and scopeRight carries Side (L-R)/sqrt(2).
    void setScopeMidSide(bool midSide);
    bool scopeMidSide() const { return m_scopeMidSide; }

    // Interleaved float frames. Mono is duplicated to both channels; more than two
    // channels use the first two.
    void pushInterleaved(const float* samples, int frameCount, int channels);
    bool hasNewData() const { return m_dirty; }
    void clear();

    // Windows and transforms the newest kFftSize mono frames and extracts scope/metering.
    Analysis analyze();

    // Log-spaced band geometry, shared by the QML labels and the unit tests.
    static double bandLowerEdgeHz(int band); // band 0..kBandCount
    static double bandCenterHz(int band);
    static int bandIndexForFrequency(double hz);    // -1 outside [kBandLowHz, kBandHighHz)
    static QString formatFrequencyLabel(double hz); // at most 3 cells: "45", "1k3", "12k"
    static QStringList bandLabels();

    // In-place iterative radix-2 FFT; size must be a power of two.
    static void fft(std::vector<std::complex<float>>& data);

private:
    struct Biquad {
        float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f;
        float x1 = 0.f, x2 = 0.f, y1 = 0.f, y2 = 0.f;
        void designLowPass(double cutoffHz, double sampleRate);
        void designHighShelf(double freqHz, double gainDb, double q, double sampleRate);
        void designHighPass(double freqHz, double q, double sampleRate);
        void reset() { x1 = x2 = y1 = y2 = 0.f; }
        float process(float x) {
            const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = x;
            y2 = y1;
            y1 = y;
            return y;
        }
    };

    void rebuildBinTable();
    void designFilters();
    float computeLufs(int blockCount) const;

    static constexpr int kLufsMaxBlocks = 30; // 30 x 100 ms = 3.0 s short-term window

    int m_sampleRate;
    double m_scopeLowPassHz = 0.0;
    int m_scopeStride = kDefaultScopeStride;
    bool m_scopeMidSide = false;

    std::array<float, kScopeRingSize> m_mono{}; // unfiltered, feeds the FFT
    std::array<float, kScopeRingSize> m_left{}; // scope display path (filtered when enabled)
    std::array<float, kScopeRingSize> m_right{};
    std::array<float, kScopeRingSize> m_scopeMono{}; // scope-path mono, feeds the trigger
    Biquad m_lowPassLeft;
    Biquad m_lowPassRight;
    // ITU-R BS.1770-4 K-weighting two-stage filter per channel
    Biquad m_kShelfLeft;
    Biquad m_kShelfRight;
    Biquad m_kHighPassLeft;
    Biquad m_kHighPassRight;

    int m_writePos = 0;
    bool m_dirty = false;
    double m_sumSqLeft = 0.0;
    double m_sumSqRight = 0.0;
    double m_sumLeftRight = 0.0;
    float m_peakLeft = 0.f;
    float m_peakRight = 0.f;
    bool m_clippedLeft = false;
    bool m_clippedRight = false;
    long long m_rmsCount = 0;

    // 100 ms K-weighted loudness blocks
    int m_lufsBlockFrames = 4800;
    int m_lufsAccumFrames = 0;
    double m_lufsAccumPower = 0.0;
    std::array<double, kLufsMaxBlocks> m_lufsBlocks{};
    int m_lufsBlockHead = 0;
    int m_lufsBlockCount = 0;

    std::array<float, kFftSize> m_window{};
    std::array<int, kBandCount + 1> m_binEdges{};
    std::vector<std::complex<float>> m_scratch;
};

} // namespace cyber
