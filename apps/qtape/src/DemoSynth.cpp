#include "DemoSynth.h"

#include <algorithm>
#include <cmath>

namespace cyber {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

inline double midiToHz(int note) {
    return 440.0 * std::pow(2.0, (double(note) - 69.0) / 12.0);
}

inline float sawWave(double phase) {
    return float(2.0 * (phase - std::floor(phase + 0.5)));
}

inline float squareWave(double phase, double duty = 0.5) {
    const double p = phase - std::floor(phase);
    return p < duty ? 1.f : -1.f;
}

} // namespace

DemoTrackInfo DemoSynth::trackInfo(int preset) {
    switch (std::clamp(preset, 0, kDemoTrackCount - 1)) {
    case 0:
        return {QStringLiteral("Synthwave Runner"), QStringLiteral("Neon Pulse"), 138, 165000, 320};
    case 1:
        return {QStringLiteral("Acid Overdrive"), QStringLiteral("SubGrid"), 145, 118000, 256};
    case 2:
        return {QStringLiteral("Nightcity Sub Protocol"), QStringLiteral("CyberCore"), 110, 200000,
                320};
    case 3:
        return {QStringLiteral("Phosphor Horizon"), QStringLiteral("Demoscene"), 126, 150000, 192};
    case 4:
        return {QStringLiteral("Bitcrushed Pulse"), QStringLiteral("Chiptune Matrix"), 160, 132000,
                320};
    default:
        return {QStringLiteral("Brownian Drift (Focus)"), QStringLiteral("Ambient Lab"), 72, 300000,
                320};
    }
}

QList<double> DemoSynth::trackEnvelope(int preset, int bins) {
    QList<double> env;
    if (bins <= 0) return env;
    env.reserve(bins);
    const int p = std::clamp(preset, 0, kDemoTrackCount - 1);
    if (p == 5) {
        // Gentle flat breathing ambient envelope for Focus Noise
        for (int i = 0; i < bins; ++i) {
            const double t = double(i) / double(std::max(1, bins - 1));
            env.append(0.38 + 0.14 * std::sin(t * kPi * 6.0));
        }
        return env;
    }
    for (int i = 0; i < bins; ++i) {
        const double t = double(i) / double(std::max(1, bins - 1));
        const double fadeIn = std::min(1.0, t * 10.0);
        const double fadeOut = std::min(1.0, (1.0 - t) * 12.0);
        const double macro = 0.55 + 0.35 * std::sin(t * kPi * (2.5 + p * 0.4)) -
                             0.22 * std::exp(-std::pow((t - 0.52) / 0.08, 2.0));
        const double beat = 0.16 * std::abs(std::sin(t * kPi * (28.0 + p * 7.0)));
        const double detail = 0.10 * std::abs(std::cos(t * kPi * (67.0 + p * 11.0)));
        env.append(std::clamp((macro + beat + detail) * fadeIn * fadeOut, 0.08, 1.0));
    }
    return env;
}

void DemoSynth::reset() {
    const int savedPreset = m_preset;
    *this = DemoSynth();
    m_preset = savedPreset;
}

void DemoSynth::setTrackPreset(int preset) {
    m_preset = std::clamp(preset, 0, kDemoTrackCount - 1);
    m_tick = 0;
    m_beatIndex = -1;
    m_beatPulse = 0.f;
    m_synthTime = 0.0;
    m_wavePhase = 0.0;
    m_pcmTime = 0.0;
    m_bassPhase = m_arpPhaseL = m_arpPhaseR = m_padPhase1 = m_padPhase2 = m_kickPhase = 0.0;
    m_brownL = m_brownR = m_lpBassL = m_lpBassR = m_pcmBeatPulse = 0.f;
    m_rng = 0x12345678u ^ uint32_t(m_preset * 2654435761u);
}

void DemoSynth::setTickCount(int tick) {
    m_tick = std::max(0, tick);
    m_synthTime = m_tick * 0.06;
    m_wavePhase = std::fmod(m_tick * 0.18, kTwoPi);
    m_pcmTime = m_tick * 0.033;
}

void DemoSynth::seekSeconds(double seconds) {
    m_pcmTime = std::max(0.0, seconds);
    m_tick = int(m_pcmTime / 0.033);
    m_synthTime = m_tick * 0.06;
    m_wavePhase = std::fmod(m_tick * 0.18, kTwoPi);
}

float DemoSynth::nextNoise() {
    m_rng = m_rng * 1664525u + 1013904223u;
    return (float(m_rng >> 8) * (1.f / 8388608.f)) - 1.f;
}

DemoSynth::Frame DemoSynth::step() {
    const int ticksPerBeat = (m_preset == 0)   ? 13
                             : (m_preset == 1) ? 12
                             : (m_preset == 2) ? 16
                             : (m_preset == 3) ? 14
                             : (m_preset == 4) ? 11
                                               : 25;
    const double timeStep = (m_preset == 0) ? 0.06 : 0.06 * (13.0 / ticksPerBeat);
    const double phaseStep = (m_preset == 0) ? 0.18 : (0.15 + m_preset * 0.04);

    ++m_tick;
    m_synthTime += timeStep;
    m_wavePhase = std::fmod(m_wavePhase + phaseStep, kTwoPi);

    const int beatStep = (m_tick / ticksPerBeat) % 4;
    if (beatStep != m_beatIndex) {
        m_beatIndex = beatStep;
        m_beatPulse = 1.f;
    } else {
        m_beatPulse = std::max(0.f, m_beatPulse - 0.12f);
    }

    const bool isKick = (m_beatIndex == 0 || m_beatIndex == 2);
    const bool isSnare = (m_beatIndex == 1 || m_beatIndex == 3);

    Frame frame;
    frame.beatPulse = m_beatPulse;

    const double bassFreq = (m_preset == 2) ? 2.4 : (m_preset == 1) ? 4.8 : 3.5;
    const double arpFreq = (m_preset == 4) ? 9.5 : (m_preset == 1) ? 7.5 : 6.0;
    const double bassBoost = (m_preset == 2) ? 1.18 : 1.0;
    const double acidBoost = (m_preset == 1) ? 1.22 : 1.0;
    const double chipBoost = (m_preset == 4) ? 1.25 : 1.0;

    for (int i = 0; i < kBandCount; ++i) {
        double base;
        if (i < 6) {
            const double kickEnergy = isKick ? (0.75 - i * 0.08) * m_beatPulse : 0.2;
            const double bassLine = std::abs(std::sin(m_synthTime * bassFreq + i * 0.4)) * 0.45;
            base = (kickEnergy + bassLine) * bassBoost;
        } else if (i < 14) {
            const double snareEnergy = isSnare ? 0.65 * m_beatPulse : 0.15;
            const double arpPhase = std::sin(m_synthTime * arpFreq + i * (0.8 + m_preset * 0.12));
            const double synthArp = arpPhase > 0.3 ? arpPhase * 0.55 : 0.1;
            base = (snareEnergy + synthArp) * acidBoost;
        } else {
            const double hiHat =
                std::abs(std::cos(m_synthTime * (12.0 + m_preset * 1.5) + i)) * 0.4;
            const double air = std::abs(std::sin(m_synthTime * 2.0 + i * 0.5)) * 0.25;
            base = (hiHat + air) * chipBoost;
        }
        frame.bandTargets[i] = float(std::clamp(base, 0.03, 1.0));
    }

    const double harmonicRatio = (m_preset == 0) ? 2.2 : (1.8 + m_preset * 0.5);
    const double cycles = (m_preset == 2) ? 3.0 : (m_preset == 4) ? 6.0 : 4.0;
    for (int i = 0; i < kScopePoints; ++i) {
        const double x = (double(i) / kScopePoints) * cycles * kPi;
        double l =
            std::sin(x + m_wavePhase) + 0.4 * std::sin(x * harmonicRatio - m_wavePhase * 1.4);
        double r = std::sin(x + m_wavePhase + kPi / 2) +
                   0.4 * std::sin(x * harmonicRatio - m_wavePhase * 1.4 + kPi / 2);
        if (m_preset == 4) {
            l = std::round(l * 4.0) / 4.0;
            r = std::round(r * 4.0) / 4.0;
        }
        frame.scopeLeft[i] = float(std::clamp(l / 1.4 * 0.85, -1.0, 1.0));
        frame.scopeRight[i] = float(std::clamp(r / 1.4 * 0.85, -1.0, 1.0));
    }

    return frame;
}

void DemoSynth::renderPcm(float* interleavedStereo, int frames, int sampleRate) {
    if (!interleavedStereo || frames <= 0 || sampleRate <= 0) return;

    const double dt = 1.0 / double(sampleRate);
    const DemoTrackInfo info = trackInfo(m_preset);
    const double bpm = double(info.bpm);
    const double beatsPerSec = bpm / 60.0;

    // Track 5: Brownian Drift — warm stereo brown noise + gentle harmonic analog drone
    if (m_preset == 5) {
        for (int f = 0; f < frames; ++f) {
            const float wnL = nextNoise();
            const float wnR = nextNoise();
            m_brownL = std::clamp(m_brownL * 0.992f + wnL * 0.045f, -0.8f, 0.8f);
            m_brownR = std::clamp(m_brownR * 0.992f + wnR * 0.045f, -0.8f, 0.8f);

            m_padPhase1 += 55.0 * dt;
            m_padPhase2 += 82.41 * dt;
            if (m_padPhase1 >= 1.0) m_padPhase1 -= 1.0;
            if (m_padPhase2 >= 1.0) m_padPhase2 -= 1.0;

            const float swell = float(0.5 + 0.5 * std::sin(m_pcmTime * 0.25));
            const float droneL = float(std::sin(kTwoPi * m_padPhase1)) * 0.14f +
                                 float(std::sin(kTwoPi * m_padPhase2)) * (0.06f * swell);
            const float droneR = float(std::sin(kTwoPi * m_padPhase1 + 0.4)) * 0.14f +
                                 float(std::cos(kTwoPi * m_padPhase2)) * (0.06f * swell);

            interleavedStereo[size_t(f) * 2] = std::clamp(m_brownL * 0.45f + droneL, -0.85f, 0.85f);
            interleavedStereo[size_t(f) * 2 + 1] =
                std::clamp(m_brownR * 0.45f + droneR, -0.85f, 0.85f);
            m_pcmTime += dt;
        }
        m_pcmBeatPulse = float(0.35 + 0.25 * std::sin(m_pcmTime * 1.2));
        return;
    }

    // Musical chord & arp patterns per preset (MIDI note numbers)
    static constexpr int kBassRoots[5][4] = {
        {45, 41, 48, 43}, // 0: Am - F - C - G (Synthwave Runner)
        {38, 38, 41, 43}, // 1: Dm acid groove (Acid Overdrive)
        {36, 39, 43, 41}, // 2: Cm dark sub (Nightcity Sub Protocol)
        {48, 45, 41, 43}, // 3: C - Am - F - G (Phosphor Horizon)
        {52, 48, 50, 47}, // 4: Em chiptune (Bitcrushed Pulse)
    };
    static constexpr int kArpOffsets[8] = {0, 7, 12, 15, 19, 15, 12, 7};

    const int pIdx = std::clamp(m_preset, 0, 4);

    for (int f = 0; f < frames; ++f) {
        const double beatPos = m_pcmTime * beatsPerSec;
        const int beatInt = int(std::floor(beatPos));
        const double beatFrac = beatPos - double(beatInt);
        const int step16 = int(std::floor(beatPos * 4.0));
        const double step16Frac = (beatPos * 4.0) - double(step16);
        const int bar = (beatInt / 4) % 4;
        const int rootMidi = kBassRoots[pIdx][bar];

        // 1. Kick drum (4-on-the-floor with exponential pitch drop)
        const bool kickBeat = (pIdx == 2) ? ((beatInt % 4) == 0 || (beatInt % 4) == 2) : true;
        float kick = 0.f;
        if (kickBeat && beatFrac < 0.35) {
            const double kickEnv = std::exp(-beatFrac * 14.0);
            const double kickHz = 44.0 + 115.0 * std::exp(-beatFrac * 26.0);
            m_kickPhase += kickHz * dt;
            kick = float(std::sin(kTwoPi * m_kickPhase) * kickEnv * 0.52);
        } else if (beatFrac < 0.002) {
            m_kickPhase = 0.0;
        }

        // 2. Snare on beats 2 & 4 + 16th hi-hats
        float snare = 0.f;
        if ((beatInt % 2) == 1 && beatFrac < 0.28) {
            const float env = float(std::exp(-beatFrac * 18.0));
            snare = (nextNoise() * 0.7f + float(std::sin(kTwoPi * 190.0 * beatFrac)) * 0.3f) * env *
                    0.26f;
        }
        const float hatEnv = float(std::exp(-step16Frac * 28.0));
        const float hat = nextNoise() * hatEnv * ((step16 & 1) ? 0.11f : 0.05f);

        // 3. Driving bassline (filtered saw/acid pulse)
        const double bassHz = midiToHz(rootMidi + ((step16 % 8 == 6) ? 12 : 0));
        m_bassPhase += bassHz * dt;
        if (m_bassPhase >= 1.0) m_bassPhase -= 1.0;
        const float rawBass = (pIdx == 4) ? squareWave(m_bassPhase, 0.5) : sawWave(m_bassPhase);
        const float bassCutoff = (pIdx == 1) ? float(0.06 + 0.24 * std::exp(-step16Frac * 6.0))
                                             : float(0.08 + 0.12 * std::exp(-step16Frac * 4.0));
        m_lpBassL += (rawBass - m_lpBassL) * bassCutoff;
        m_lpBassR += (rawBass * 0.96f - m_lpBassR) * (bassCutoff * 0.92f);
        const float bassEnv = float(0.35 + 0.65 * std::exp(-step16Frac * 3.5));

        // 4. Stereo detuned arpeggio / lead
        const int arpNote = rootMidi + 12 + kArpOffsets[step16 % 8];
        const double arpHz = midiToHz(arpNote);
        m_arpPhaseL += arpHz * 0.997 * dt;
        m_arpPhaseR += arpHz * 1.003 * dt;
        if (m_arpPhaseL >= 1.0) m_arpPhaseL -= 1.0;
        if (m_arpPhaseR >= 1.0) m_arpPhaseR -= 1.0;
        const float arpEnv = float(std::exp(-step16Frac * (pIdx == 3 ? 3.0 : 5.5)));
        float arpL =
            (pIdx == 4)
                ? squareWave(m_arpPhaseL, 0.25)
                : (0.65f * sawWave(m_arpPhaseL) + 0.35f * float(std::sin(kTwoPi * m_arpPhaseL)));
        float arpR =
            (pIdx == 4)
                ? squareWave(m_arpPhaseR, 0.25)
                : (0.65f * sawWave(m_arpPhaseR) + 0.35f * float(std::sin(kTwoPi * m_arpPhaseR)));
        arpL *= arpEnv * 0.18f;
        arpR *= arpEnv * 0.18f;

        // 5. Lush stereo synth pad (root + minor/major third + fifth)
        const double padHz1 = midiToHz(rootMidi + 12);
        const double padHz2 = midiToHz(rootMidi + 19);
        m_padPhase1 += padHz1 * dt;
        m_padPhase2 += padHz2 * dt;
        if (m_padPhase1 >= 1.0) m_padPhase1 -= 1.0;
        if (m_padPhase2 >= 1.0) m_padPhase2 -= 1.0;
        const float padL = float(std::sin(kTwoPi * m_padPhase1) * 0.10 +
                                 std::sin(kTwoPi * m_padPhase2 + 0.7) * 0.07);
        const float padR = float(std::sin(kTwoPi * m_padPhase1 + 1.1) * 0.10 +
                                 std::sin(kTwoPi * m_padPhase2) * 0.07);

        // Stereo pan shimmer for arp and hi-hat
        const float pan = float(0.5 + 0.35 * std::sin(beatPos * 0.75));
        float outL = kick + snare * 0.9f + hat * (1.2f - pan) + m_lpBassL * bassEnv * 0.36f +
                     arpL * (1.15f - 0.5f * pan) + padL;
        float outR = kick + snare * 1.05f + hat * (0.2f + pan) + m_lpBassR * bassEnv * 0.36f +
                     arpR * (0.65f + 0.5f * pan) + padR;

        if (pIdx == 4) {
            // Subtle chiptune bitcrush
            outL = std::round(outL * 16.f) / 16.f;
            outR = std::round(outR * 16.f) / 16.f;
        }

        interleavedStereo[size_t(f) * 2] = std::clamp(outL * 0.75f, -0.95f, 0.95f);
        interleavedStereo[size_t(f) * 2 + 1] = std::clamp(outR * 0.75f, -0.95f, 0.95f);
        m_pcmTime += dt;
    }

    const double beatPosNow = m_pcmTime * beatsPerSec;
    const double fracNow = beatPosNow - std::floor(beatPosNow);
    m_pcmBeatPulse = float(std::exp(-fracNow * 6.0));
}

} // namespace cyber
