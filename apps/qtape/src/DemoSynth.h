#pragma once

#include "SpectrumAnalyzer.h"

#include <QList>
#include <QString>

#include <array>
#include <cstdint>

namespace cyber {

constexpr int kDemoTrackCount = 6;

struct DemoTrackInfo {
    QString title;
    QString artist;
    int bpm = 138;
    qint64 durationMs = 165000;
    int kbps = 320;
};

// Deterministic procedural synthwave + focus ambient source: 6 built-in tracks
// with distinct BPMs, basslines, arp harmonics, and stereo waveforms.
// Supports both legacy visual-frame stepping (step()) and real-time 48 kHz
// stereo PCM synthesis (renderPcm()) so --demo is genuinely audible through
// QAudioSink, the 10-band EQ, and SpectrumAnalyzer.
class DemoSynth {
public:
    struct Frame {
        std::array<float, kBandCount> bandTargets{};
        float beatPulse = 0.f;
        std::array<float, kScopePoints> scopeLeft{};
        std::array<float, kScopePoints> scopeRight{};
    };

    static int trackCount() { return kDemoTrackCount; }
    static DemoTrackInfo trackInfo(int preset);
    static QList<double> trackEnvelope(int preset, int bins = 256);

    void reset();
    void setTrackPreset(int preset);
    int trackPreset() const { return m_preset; }
    int tickCount() const { return m_tick; }
    void setTickCount(int tick);
    void seekSeconds(double seconds);

    // Legacy deterministic visual frame (used by unit tests).
    Frame step();

    // Real-time stereo float PCM synthesis (interleaved L, R in -1..1).
    void renderPcm(float* interleavedStereo, int frames, int sampleRate = 48000);
    float lastBeatPulse() const { return m_pcmBeatPulse; }

private:
    float nextNoise();

    int m_preset = 0;
    int m_tick = 0;
    int m_beatIndex = -1;
    float m_beatPulse = 0.f;
    double m_synthTime = 0.0;
    double m_wavePhase = 0.0;

    // PCM synthesizer oscillator state
    double m_pcmTime = 0.0;
    double m_bassPhase = 0.0;
    double m_arpPhaseL = 0.0;
    double m_arpPhaseR = 0.0;
    double m_padPhase1 = 0.0;
    double m_padPhase2 = 0.0;
    double m_kickPhase = 0.0;
    float m_brownL = 0.f;
    float m_brownR = 0.f;
    float m_lpBassL = 0.f;
    float m_lpBassR = 0.f;
    float m_pcmBeatPulse = 0.f;
    uint32_t m_rng = 0x12345678u;
};

} // namespace cyber
