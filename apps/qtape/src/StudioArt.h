#pragma once

#include <QmlTui/Core/Items/Canvas.h>

#include <QList>
#include <QQmlEngine>
#include <QVariantList>

#include <array>
#include <deque>
#include <vector>

// Hybrid Studio XY Goniometer / Stereometer for a Braille Canvas.
// Combines a minimalist continuous outer reference circle + compass ticks,
// a smoothly filtered 64-sector polar stereo contour with 1-frame echo,
// and sparse crisp Lissajous phosphor dots — colored by an inside-to-outside
// truecolor RGB radial gradient with hue-preserving persistence.
class VectorscopeTrace : public qmltui::CanvasShape {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(
        QList<double> leftSamples READ leftSamples WRITE setLeftSamples NOTIFY samplesChanged)
    Q_PROPERTY(
        QList<double> rightSamples READ rightSamples WRITE setRightSamples NOTIFY samplesChanged)
    Q_PROPERTY(int depth READ depth WRITE setDepth NOTIFY depthChanged)
    Q_PROPERTY(QString fadeColor READ fadeColor WRITE setFadeColor NOTIFY fadeColorChanged)
    Q_PROPERTY(QString gridColor READ gridColor WRITE setGridColor NOTIFY gridColorChanged)
    Q_PROPERTY(QString innerColor READ innerColor WRITE setInnerColor NOTIFY paletteChanged)
    Q_PROPERTY(QString midColor READ midColor WRITE setMidColor NOTIFY paletteChanged)
    Q_PROPERTY(QString outerColor READ outerColor WRITE setOuterColor NOTIFY paletteChanged)
    Q_PROPERTY(bool showCircle READ showCircle WRITE setShowCircle NOTIFY showCircleChanged)

public:
    explicit VectorscopeTrace(QObject* parent = nullptr);

    QList<double> leftSamples() const { return m_pendingLeft; }
    void setLeftSamples(const QList<double>& samples);
    QList<double> rightSamples() const { return m_pendingRight; }
    void setRightSamples(const QList<double>& samples);
    int depth() const { return m_depth; }
    void setDepth(int depth);
    QString fadeColor() const { return m_fadeColor; }
    void setFadeColor(const QString& color);
    QString gridColor() const { return m_gridColor; }
    void setGridColor(const QString& color);
    QString innerColor() const { return m_innerColor; }
    void setInnerColor(const QString& color);
    QString midColor() const { return m_midColor; }
    void setMidColor(const QString& color);
    QString outerColor() const { return m_outerColor; }
    void setOuterColor(const QString& color);
    bool showCircle() const { return m_showCircle; }
    void setShowCircle(bool show);

    void draw(qmltui::CanvasPainter& painter) const override;

signals:
    void samplesChanged();
    void depthChanged();
    void fadeColorChanged();
    void gridColorChanged();
    void paletteChanged();
    void showCircleChanged();

private:
    struct Frame {
        QList<double> left;
        QList<double> right;
        double gain = 1.0;
    };

    void pushFrameIfReady();

    static constexpr int kPolarBins = 64;

    QList<double> m_pendingLeft;
    QList<double> m_pendingRight;
    bool m_haveLeft = false;
    bool m_haveRight = false;
    std::deque<Frame> m_history;
    std::array<double, kPolarBins> m_polarEnvelope{};
    std::array<double, kPolarBins> m_prevPolarEnvelope{};
    double m_peakEnvelope = 0.0;
    int m_depth = 4;
    QString m_fadeColor = QStringLiteral("ansi:brightblack");
    QString m_gridColor = QStringLiteral("ansi:brightblack");
    QString m_innerColor = QStringLiteral("#00d787");
    QString m_midColor = QStringLiteral("#e6ff2e");
    QString m_outerColor = QStringLiteral("#ff3b30");
    bool m_showCircle = true;
};

// Scrolling time-vs-frequency Spectrogram Waterfall for a Braille or HalfBlock Canvas.
// Each update pushes a new column of 24-band FFT levels (0..1) on the right edge,
// scrolling older history leftward and coloring cells across 4 ANSI intensity tiers.
class SpectrogramTrace : public qmltui::CanvasShape {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList bandLevels READ bandLevels WRITE setBandLevels NOTIFY bandLevelsChanged)
    Q_PROPERTY(QString lowColor READ lowColor WRITE setLowColor NOTIFY paletteChanged)
    Q_PROPERTY(QString midColor READ midColor WRITE setMidColor NOTIFY paletteChanged)
    Q_PROPERTY(QString highColor READ highColor WRITE setHighColor NOTIFY paletteChanged)
    Q_PROPERTY(QString hotColor READ hotColor WRITE setHotColor NOTIFY paletteChanged)

public:
    explicit SpectrogramTrace(QObject* parent = nullptr);

    QVariantList bandLevels() const { return m_lastLevels; }
    void setBandLevels(const QVariantList& levels);

    QString lowColor() const { return m_lowColor; }
    void setLowColor(const QString& c);
    QString midColor() const { return m_midColor; }
    void setMidColor(const QString& c);
    QString highColor() const { return m_highColor; }
    void setHighColor(const QString& c);
    QString hotColor() const { return m_hotColor; }
    void setHotColor(const QString& c);

    void draw(qmltui::CanvasPainter& painter) const override;

signals:
    void bandLevelsChanged();
    void paletteChanged();

private:
    QVariantList m_lastLevels;
    std::deque<std::vector<float>> m_columns;
    QString m_lowColor = QStringLiteral("ansi:brightblack");
    QString m_midColor = QStringLiteral("ansi:brightgreen");
    QString m_highColor = QStringLiteral("ansi:brightyellow");
    QString m_hotColor = QStringLiteral("ansi:brightred");
};

// Full-track 1-row Braille Waveform Scrub Bar shape.
// Plots a 256-bin normalized amplitude envelope (0..1), coloring played bins,
// unplayed bins, playhead cursor, and optional A-B loop range distinctly.
class TrackWaveformShape : public qmltui::CanvasShape {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<double> envelope READ envelope WRITE setEnvelope NOTIFY envelopeChanged)
    Q_PROPERTY(qreal progress READ progress WRITE setProgress NOTIFY progressChanged)
    Q_PROPERTY(qreal loopStart READ loopStart WRITE setLoopStart NOTIFY loopChanged)
    Q_PROPERTY(qreal loopEnd READ loopEnd WRITE setLoopEnd NOTIFY loopChanged)
    Q_PROPERTY(QString playedColor READ playedColor WRITE setPlayedColor NOTIFY styleChanged)
    Q_PROPERTY(QString unplayedColor READ unplayedColor WRITE setUnplayedColor NOTIFY styleChanged)
    Q_PROPERTY(QString loopColor READ loopColor WRITE setLoopColor NOTIFY styleChanged)

public:
    explicit TrackWaveformShape(QObject* parent = nullptr);

    QList<double> envelope() const { return m_envelope; }
    void setEnvelope(const QList<double>& env);

    qreal progress() const { return m_progress; }
    void setProgress(qreal progress);

    qreal loopStart() const { return m_loopStart; }
    void setLoopStart(qreal ratio);
    qreal loopEnd() const { return m_loopEnd; }
    void setLoopEnd(qreal ratio);

    QString playedColor() const { return m_playedColor; }
    void setPlayedColor(const QString& color);
    QString unplayedColor() const { return m_unplayedColor; }
    void setUnplayedColor(const QString& color);
    QString loopColor() const { return m_loopColor; }
    void setLoopColor(const QString& color);

    void draw(qmltui::CanvasPainter& painter) const override;

signals:
    void envelopeChanged();
    void progressChanged();
    void loopChanged();
    void styleChanged();

private:
    QList<double> m_envelope;
    qreal m_progress = 0.0;
    qreal m_loopStart = -1.0;
    qreal m_loopEnd = -1.0;
    QString m_playedColor = QStringLiteral("ansi:brightyellow");
    QString m_unplayedColor = QStringLiteral("ansi:brightblack");
    QString m_loopColor = QStringLiteral("ansi:brightgreen");
};
