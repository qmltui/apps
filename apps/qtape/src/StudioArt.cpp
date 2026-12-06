#include "StudioArt.h"

#include <QmlTui/Core/Primitives/Color.h>

#include <algorithm>
#include <cmath>

using qmltui::CanvasPainter;

namespace {

constexpr double kInvSqrt2 = 0.7071067811865475;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kRadialMidStop = 0.52;
constexpr double kRadialOuterStop = 0.92;

void repaintParent(qmltui::Item* shape) {
    if (shape->parentItem()) shape->parentItem()->markDirty();
}

uint32_t parseColor(const QString& text, uint32_t fallback) {
    const qmltui::Color c = qmltui::Color::fromString(text);
    return c.isValid() ? c.argb32() : fallback;
}

uint32_t toRgbArgb(uint32_t color) {
    const uint32_t rgb = qmltui::Color::toArgb(color);
    return (rgb & 0x00FFFFFFu) | 0xFF000000u;
}

uint32_t mixRgb(uint32_t from, uint32_t to, double t) {
    const double k = std::clamp(t, 0.0, 1.0);
    const auto ch = [&](int shift) {
        const int a = int((from >> shift) & 0xFFu);
        const int b = int((to >> shift) & 0xFFu);
        return uint32_t(std::clamp(int(std::lround(a + (b - a) * k)), 0, 255)) << shift;
    };
    return 0xFF000000u | ch(16) | ch(8) | ch(0);
}

uint32_t scaleRgb(uint32_t argb, double gain) {
    const double g = std::clamp(gain, 0.0, 1.0);
    const auto ch = [&](int shift) {
        const int v = int((argb >> shift) & 0xFFu);
        return uint32_t(std::clamp(int(std::lround(v * g)), 0, 255)) << shift;
    };
    return 0xFF000000u | ch(16) | ch(8) | ch(0);
}

uint32_t sampleRadialGradient(double normR, uint32_t innerRgb, uint32_t midRgb, uint32_t outerRgb) {
    const double r = std::clamp(normR, 0.0, 1.0);
    if (r <= kRadialMidStop) return mixRgb(innerRgb, midRgb, r / kRadialMidStop);
    if (r >= kRadialOuterStop) return outerRgb;
    return mixRgb(midRgb, outerRgb, (r - kRadialMidStop) / (kRadialOuterStop - kRadialMidStop));
}

bool isSilent(const QList<double>& s, double thresh = 0.004) {
    for (double v : s)
        if (std::abs(v) >= thresh) return false;
    return true;
}

template <typename ColorFn>
void drawRadialLine(CanvasPainter& painter, int x0, int y0, int x1, int y1,
                    ColorFn&& colorAtPixel) {
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        painter.setPixelColorHex(x0, y0, colorAtPixel(x0, y0));
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// VectorscopeTrace (Studio XY Goniometer)
// ---------------------------------------------------------------------------

VectorscopeTrace::VectorscopeTrace(QObject* parent) : qmltui::CanvasShape(parent) {}

void VectorscopeTrace::setLeftSamples(const QList<double>& samples) {
    m_pendingLeft = samples;
    m_haveLeft = true;
    pushFrameIfReady();
    emit samplesChanged();
}

void VectorscopeTrace::setRightSamples(const QList<double>& samples) {
    m_pendingRight = samples;
    m_haveRight = true;
    pushFrameIfReady();
    emit samplesChanged();
}

void VectorscopeTrace::pushFrameIfReady() {
    if (!m_haveLeft || !m_haveRight) return;
    double framePeak = 0.0;
    const int n = int(std::min(m_pendingLeft.size(), m_pendingRight.size()));
    for (int i = 0; i < n; ++i) {
        const double l = std::clamp(m_pendingLeft[i], -1.0, 1.0);
        const double r = std::clamp(m_pendingRight[i], -1.0, 1.0);
        framePeak = std::max(framePeak, std::hypot(l, r));
    }
    if (framePeak >= 0.004) {
        if (m_peakEnvelope <= 0.004)
            m_peakEnvelope = framePeak;
        else {
            const double alpha = framePeak > m_peakEnvelope ? 0.45 : 0.08;
            m_peakEnvelope += (framePeak - m_peakEnvelope) * alpha;
        }
    } else {
        m_peakEnvelope *= 0.85;
    }

    const double frameGain = std::clamp(0.92 / std::max(m_peakEnvelope, 0.25), 1.0, 3.2);

    // Build 64-sector angular stereo envelope around the circle and smooth circularly
    // so the contour forms a clean, organic mastering stereo lobe rather than spiky noise.
    std::array<double, kPolarBins> rawBins{};
    double rawMax = 0.0;
    if (framePeak >= 0.004) {
        for (int i = 0; i < n; ++i) {
            const double l = std::clamp(m_pendingLeft[i], -1.0, 1.0);
            const double r = std::clamp(m_pendingRight[i], -1.0, 1.0);
            const double side = (r - l) * kInvSqrt2 * frameGain;
            const double mid = (l + r) * kInvSqrt2 * frameGain;
            const double mag = std::min(1.0, std::hypot(side, mid));
            if (mag < 0.01) continue;
            double angle = std::atan2(-mid, side);
            if (angle < 0.0) angle += kTwoPi;
            const int bin = int(std::floor(angle * double(kPolarBins) / kTwoPi)) % kPolarBins;
            rawBins[size_t(bin)] = std::max(rawBins[size_t(bin)], mag);
            rawMax = std::max(rawMax, mag);
        }
        // Soft 180-degree AC mirror (preserves exact L/R pan axis while balancing short windows)
        const auto unmirrored = rawBins;
        for (int b = 0; b < kPolarBins; ++b) {
            const int opp = (b + kPolarBins / 2) % kPolarBins;
            rawBins[size_t(opp)] = std::max(rawBins[size_t(opp)], unmirrored[size_t(b)] * 0.55);
        }
    }

    static constexpr double kGauss[5] = {0.12, 0.23, 0.30, 0.23, 0.12};
    auto smoothPass = [](const std::array<double, kPolarBins>& in) {
        std::array<double, kPolarBins> out{};
        for (int b = 0; b < kPolarBins; ++b) {
            double acc = 0.0;
            for (int k = -2; k <= 2; ++k)
                acc += in[size_t((b + k + kPolarBins) % kPolarBins)] * kGauss[k + 2];
            out[size_t(b)] = acc;
        }
        return out;
    };
    auto smoothed = smoothPass(smoothPass(rawBins));
    if (rawMax > 1e-4) {
        double smoothMax = 0.0;
        for (double v : smoothed)
            smoothMax = std::max(smoothMax, v);
        if (smoothMax > 1e-6) {
            const double rescale = rawMax / smoothMax;
            for (double& v : smoothed)
                v = std::min(1.0, v * rescale);
        }
    }

    m_prevPolarEnvelope = m_polarEnvelope;
    const bool firstFrame = m_history.empty();
    for (int b = 0; b < kPolarBins; ++b) {
        if (firstFrame) {
            m_polarEnvelope[size_t(b)] = smoothed[size_t(b)];
        } else {
            const double target = smoothed[size_t(b)];
            const double alpha = target > m_polarEnvelope[size_t(b)] ? 0.55 : 0.18;
            m_polarEnvelope[size_t(b)] += (target - m_polarEnvelope[size_t(b)]) * alpha;
            if (m_polarEnvelope[size_t(b)] < 0.015) m_polarEnvelope[size_t(b)] = 0.0;
        }
    }

    m_history.push_back(Frame{m_pendingLeft, m_pendingRight, frameGain});
    while (int(m_history.size()) > std::max(1, m_depth))
        m_history.pop_front();
    m_haveLeft = m_haveRight = false;
    repaintParent(this);
}

void VectorscopeTrace::setDepth(int depth) {
    const int clamped = std::clamp(depth, 1, 24);
    if (clamped == m_depth) return;
    m_depth = clamped;
    while (int(m_history.size()) > m_depth)
        m_history.pop_front();
    emit depthChanged();
    repaintParent(this);
}

void VectorscopeTrace::setFadeColor(const QString& color) {
    if (m_fadeColor == color) return;
    m_fadeColor = color;
    emit fadeColorChanged();
    repaintParent(this);
}

void VectorscopeTrace::setGridColor(const QString& color) {
    if (m_gridColor == color) return;
    m_gridColor = color;
    emit gridColorChanged();
    repaintParent(this);
}

void VectorscopeTrace::setInnerColor(const QString& color) {
    if (m_innerColor == color) return;
    m_innerColor = color;
    emit paletteChanged();
    repaintParent(this);
}

void VectorscopeTrace::setMidColor(const QString& color) {
    if (m_midColor == color) return;
    m_midColor = color;
    emit paletteChanged();
    repaintParent(this);
}

void VectorscopeTrace::setOuterColor(const QString& color) {
    if (m_outerColor == color) return;
    m_outerColor = color;
    emit paletteChanged();
    repaintParent(this);
}

void VectorscopeTrace::setShowCircle(bool show) {
    if (m_showCircle == show) return;
    m_showCircle = show;
    emit showCircleChanged();
    repaintParent(this);
}

void VectorscopeTrace::draw(CanvasPainter& painter) const {
    const int pw = painter.pixelWidth();
    const int ph = painter.pixelHeight();
    if (pw <= 4 || ph <= 4) return;

    const double cx = (pw - 1) * 0.5;
    const double cy = (ph - 1) * 0.5;
    const double radius = 0.42 * std::min(pw, ph);
    const uint32_t grid = parseColor(m_gridColor, qmltui::Color::fromAnsiIndex(8).argb32());

    // Layer 1: Minimalist precision reticle — smooth continuous 1-dot outer circle,
    // tiny 3-dot inward rim ticks at 45° increments, and a clean single origin dot.
    if (m_showCircle) {
        const int ringSteps = std::max(128, int(std::lround(kTwoPi * radius * 2.0)));
        for (int i = 0; i < ringSteps; ++i) {
            const double angle = (kTwoPi * double(i)) / double(ringSteps);
            const int rx = int(std::lround(cx + std::cos(angle) * radius));
            const int ry = int(std::lround(cy + std::sin(angle) * radius));
            painter.setPixelColorHex(rx, ry, grid);
        }
        for (int k = 0; k < 8; ++k) {
            const double angle = (kTwoPi * double(k)) / 8.0;
            const double cosA = std::cos(angle);
            const double sinA = std::sin(angle);
            for (int d = 1; d <= 3; ++d) {
                const double rr = std::max(0.0, radius - double(d));
                painter.setPixelColorHex(int(std::lround(cx + cosA * rr)),
                                         int(std::lround(cy + sinA * rr)), grid);
            }
        }
    }
    painter.setPixelColorHex(int(std::lround(cx)), int(std::lround(cy)), grid);

    if (m_history.empty()) return;

    const uint32_t fallbackInk = toRgbArgb(resolvedColor(painter));
    const uint32_t innerRgb = toRgbArgb(parseColor(m_innerColor, fallbackInk));
    const uint32_t midRgb =
        toRgbArgb(parseColor(m_midColor, qmltui::Color::fromAnsiIndex(11).argb32()));
    const uint32_t outerRgb =
        toRgbArgb(parseColor(m_outerColor, qmltui::Color::fromAnsiIndex(9).argb32()));
    const int count = int(m_history.size());

    auto radialPixelColor = [&](int px, int py, double brightness) -> uint32_t {
        const double normR =
            radius > 1e-6
                ? std::clamp(std::hypot(double(px) - cx, double(py) - cy) / radius, 0.0, 1.0)
                : 0.0;
        const uint32_t grad = sampleRadialGradient(normR, innerRgb, midRgb, outerRgb);
        return brightness >= 0.999 ? grad : scaleRgb(grad, brightness);
    };

    // Layer 2: Sparse, crisp Lissajous phosphor dots dancing inside the contour
    // (individual dots instead of 512 zig-zag chords so the interior never clogs into bricks).
    int frameIdx = 0;
    for (const Frame& frame : m_history) {
        const int n = int(std::min(frame.left.size(), frame.right.size()));
        if (n < 2 || (isSilent(frame.left) && isSilent(frame.right))) {
            ++frameIdx;
            continue;
        }
        const double t = count > 1 ? double(frameIdx + 1) / count : 1.0;
        const bool isNewest = (frameIdx == count - 1);
        const double brightness = isNewest ? 1.0 : (0.28 + 0.46 * t);
        const int targetDots = isNewest ? 48 : 24;
        const int step = std::max(1, n / targetDots);
        const double frameGain = frame.gain;

        for (int i = 0; i < n; i += step) {
            const double l = std::clamp(frame.left[i], -1.0, 1.0);
            const double r = std::clamp(frame.right[i], -1.0, 1.0);
            double side = (r - l) * kInvSqrt2 * frameGain;
            double mid = (l + r) * kInvSqrt2 * frameGain;
            const double mag = std::hypot(side, mid);
            if (mag > 1.0) {
                side /= mag;
                mid /= mag;
            }
            const int x = int(std::lround(cx + side * radius));
            const int y = int(std::lround(cy - mid * radius));
            painter.setPixelColorHex(x, y, radialPixelColor(x, y, brightness));
        }
        ++frameIdx;
    }

    // Layer 3: Smooth breathing 64-sector polar stereo contour (subtle 1-frame echo + primary
    // ring).
    auto drawPolarContour = [&](const std::array<double, kPolarBins>& env, double brightness) {
        double envMax = 0.0;
        for (double v : env)
            envMax = std::max(envMax, v);
        if (envMax < 0.02) return;

        auto colorFn = [&](int px, int py) { return radialPixelColor(px, py, brightness); };
        int firstX = 0;
        int firstY = 0;
        int prevX = 0;
        int prevY = 0;
        for (int b = 0; b < kPolarBins; ++b) {
            const double angle = (kTwoPi * (double(b) + 0.5)) / double(kPolarBins);
            const double r = std::clamp(env[size_t(b)], 0.0, 1.0) * radius;
            const int x = int(std::lround(cx + std::cos(angle) * r));
            const int y = int(std::lround(cy + std::sin(angle) * r));
            if (b == 0) {
                firstX = prevX = x;
                firstY = prevY = y;
            } else {
                drawRadialLine(painter, prevX, prevY, x, y, colorFn);
                prevX = x;
                prevY = y;
            }
        }
        drawRadialLine(painter, prevX, prevY, firstX, firstY, colorFn);
    };

    if (m_depth > 1) {
        double prevMax = 0.0;
        for (double v : m_prevPolarEnvelope)
            prevMax = std::max(prevMax, v);
        if (prevMax > 0.35) drawPolarContour(m_prevPolarEnvelope, 0.36);
    }
    drawPolarContour(m_polarEnvelope, 1.0);
}

// ---------------------------------------------------------------------------
// SpectrogramTrace (Scrolling Waterfall)
// ---------------------------------------------------------------------------

SpectrogramTrace::SpectrogramTrace(QObject* parent) : qmltui::CanvasShape(parent) {}

void SpectrogramTrace::setBandLevels(const QVariantList& levels) {
    m_lastLevels = levels;
    if (!levels.isEmpty()) {
        std::vector<float> col;
        col.reserve(size_t(levels.size()));
        bool any = false;
        for (const QVariant& v : levels) {
            const float f = float(std::clamp(v.toDouble(), 0.0, 1.0));
            any = any || f > 0.01f;
            col.push_back(f);
        }
        if (any || !m_columns.empty()) {
            m_columns.push_back(std::move(col));
            constexpr size_t kMaxCols = 320;
            while (m_columns.size() > kMaxCols)
                m_columns.pop_front();
        }
    }
    emit bandLevelsChanged();
    repaintParent(this);
}

void SpectrogramTrace::setLowColor(const QString& c) {
    if (m_lowColor == c) return;
    m_lowColor = c;
    emit paletteChanged();
    repaintParent(this);
}

void SpectrogramTrace::setMidColor(const QString& c) {
    if (m_midColor == c) return;
    m_midColor = c;
    emit paletteChanged();
    repaintParent(this);
}

void SpectrogramTrace::setHighColor(const QString& c) {
    if (m_highColor == c) return;
    m_highColor = c;
    emit paletteChanged();
    repaintParent(this);
}

void SpectrogramTrace::setHotColor(const QString& c) {
    if (m_hotColor == c) return;
    m_hotColor = c;
    emit paletteChanged();
    repaintParent(this);
}

void SpectrogramTrace::draw(CanvasPainter& painter) const {
    const int pw = painter.pixelWidth();
    const int ph = painter.pixelHeight();
    if (pw <= 1 || ph <= 1 || m_columns.empty()) return;

    const uint32_t cLow = parseColor(m_lowColor, qmltui::Color::fromAnsiIndex(8).argb32());
    const uint32_t cMid = parseColor(m_midColor, qmltui::Color::fromAnsiIndex(10).argb32());
    const uint32_t cHigh = parseColor(m_highColor, qmltui::Color::fromAnsiIndex(11).argb32());
    const uint32_t cHot = parseColor(m_hotColor, qmltui::Color::fromAnsiIndex(9).argb32());

    // Render newest column on the right edge, advancing 2 pixel columns per history tick.
    const int pxPerTick = 2;
    const int maxVisible = std::max(1, pw / pxPerTick);
    const int total = int(m_columns.size());
    const int drawCount = std::min(total, maxVisible);
    const int startIdx = total - drawCount;
    const int xOrigin = pw - drawCount * pxPerTick;

    for (int i = 0; i < drawCount; ++i) {
        const auto& col = m_columns[size_t(startIdx + i)];
        const int bands = int(col.size());
        if (bands <= 0) continue;
        const int x0 = xOrigin + i * pxPerTick;

        for (int y = 0; y < ph; ++y) {
            // Bottom = low frequency (band 0), Top = high frequency (band N-1)
            const double normY = 1.0 - (double(y) / std::max(1, ph - 1));
            const int b = std::clamp(int(std::floor(normY * bands)), 0, bands - 1);
            const float energy = col[size_t(b)];
            if (energy < 0.08f) continue;

            uint32_t ink = cLow;
            if (energy >= 0.78f)
                ink = cHot;
            else if (energy >= 0.52f)
                ink = cHigh;
            else if (energy >= 0.25f)
                ink = cMid;

            // Ordered stipple on quiet energy so weak noise looks airy instead of solid block
            if (energy < 0.25f && ((x0 + y) & 1) != 0) continue;

            painter.setPixelColorHex(x0, y, ink);
            if (energy >= 0.40f && x0 + 1 < pw) painter.setPixelColorHex(x0 + 1, y, ink);
        }
    }
}

// ---------------------------------------------------------------------------
// TrackWaveformShape (1-Row Braille Full-Track Scrub Bar)
// ---------------------------------------------------------------------------

TrackWaveformShape::TrackWaveformShape(QObject* parent) : qmltui::CanvasShape(parent) {}

void TrackWaveformShape::setEnvelope(const QList<double>& env) {
    m_envelope = env;
    emit envelopeChanged();
    repaintParent(this);
}

void TrackWaveformShape::setProgress(qreal progress) {
    const qreal clamped = std::clamp(progress, 0.0, 1.0);
    if (qFuzzyCompare(m_progress, clamped)) return;
    m_progress = clamped;
    emit progressChanged();
    repaintParent(this);
}

void TrackWaveformShape::setLoopStart(qreal ratio) {
    if (qFuzzyCompare(m_loopStart, ratio)) return;
    m_loopStart = ratio;
    emit loopChanged();
    repaintParent(this);
}

void TrackWaveformShape::setLoopEnd(qreal ratio) {
    if (qFuzzyCompare(m_loopEnd, ratio)) return;
    m_loopEnd = ratio;
    emit loopChanged();
    repaintParent(this);
}

void TrackWaveformShape::setPlayedColor(const QString& color) {
    if (m_playedColor == color) return;
    m_playedColor = color;
    emit styleChanged();
    repaintParent(this);
}

void TrackWaveformShape::setUnplayedColor(const QString& color) {
    if (m_unplayedColor == color) return;
    m_unplayedColor = color;
    emit styleChanged();
    repaintParent(this);
}

void TrackWaveformShape::setLoopColor(const QString& color) {
    if (m_loopColor == color) return;
    m_loopColor = color;
    emit styleChanged();
    repaintParent(this);
}

void TrackWaveformShape::draw(CanvasPainter& painter) const {
    const int pw = painter.pixelWidth();
    const int ph = painter.pixelHeight();
    const int n = int(m_envelope.size());
    if (pw <= 0 || ph <= 0 || n <= 0) return;

    const uint32_t cPlayed = parseColor(m_playedColor, qmltui::Color::fromAnsiIndex(11).argb32());
    const uint32_t cUnplayed =
        parseColor(m_unplayedColor, qmltui::Color::fromAnsiIndex(8).argb32());
    const uint32_t cLoop = parseColor(m_loopColor, qmltui::Color::fromAnsiIndex(10).argb32());

    const int playX = int(std::lround(m_progress * (pw - 1)));
    const bool hasLoop = (m_loopStart >= 0.0 && m_loopEnd > m_loopStart);
    const int loopX0 =
        hasLoop ? int(std::lround(std::clamp(m_loopStart, 0.0, 1.0) * (pw - 1))) : -1;
    const int loopX1 = hasLoop ? int(std::lround(std::clamp(m_loopEnd, 0.0, 1.0) * (pw - 1))) : -1;

    for (int x = 0; x < pw; ++x) {
        const int idx = std::clamp(int((double(x) / std::max(1, pw - 1)) * (n - 1)), 0, n - 1);
        const double amp = std::clamp(m_envelope[idx], 0.0, 1.0);
        const int dots = std::max(1, int(std::lround(amp * ph)));
        const int yTop = std::max(0, (ph - dots) / 2);
        const int yBot = std::min(ph - 1, yTop + dots - 1);

        uint32_t ink = (x <= playX) ? cPlayed : cUnplayed;
        if (hasLoop && x >= loopX0 && x <= loopX1) ink = cLoop;
        if (x == playX) {
            // Crisp vertical playhead tick
            for (int y = 0; y < ph; ++y)
                painter.setPixelColorHex(x, y, cPlayed);
            continue;
        }
        for (int y = yTop; y <= yBot; ++y)
            painter.setPixelColorHex(x, y, ink);
    }
}
