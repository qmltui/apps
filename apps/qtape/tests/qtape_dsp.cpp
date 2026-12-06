#include "AudioEngine.h"
#include "DemoSynth.h"
#include "DspProcessor.h"
#include "FileBrowserModel.h"
#include "LyricsModel.h"
#include "Playlist.h"
#include "ScopeArt.h"
#include "SessionState.h"
#include "SpectrumAnalyzer.h"
#include "StudioArt.h"
#include "TagReader.h"
#include "WaveformScanner.h"
#include "WaveformTrace.h"

#include <QDir>
#include <QFile>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <QmlTui/Core/Items/Canvas.h>
#include <QmlTui/Core/Primitives/TextGridBuffer.h>

#include <cmath>
#include <cstdint>

using namespace cyber;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kSqrt2f = 1.41421356f;

std::vector<float> stereoSine(int frames, int rate, double hzLeft, double ampLeft, double hzRight,
                              double ampRight) {
    std::vector<float> data(size_t(frames) * 2);
    for (int n = 0; n < frames; ++n) {
        const double t = double(n) / rate;
        data[size_t(n) * 2] = float(ampLeft * std::sin(2.0 * kPi * hzLeft * t));
        data[size_t(n) * 2 + 1] = float(ampRight * std::sin(2.0 * kPi * hzRight * t));
    }
    return data;
}

int argMax(const std::array<float, kBandCount>& bands) {
    int best = 0;
    for (int b = 1; b < kBandCount; ++b)
        if (bands[b] > bands[best]) best = b;
    return best;
}

bool touch(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write("x") == 1;
}

void appendLE16(QByteArray& b, uint16_t v) {
    b.append(char(v & 0xFF));
    b.append(char((v >> 8) & 0xFF));
}

void appendLE32(QByteArray& b, uint32_t v) {
    b.append(char(v & 0xFF));
    b.append(char((v >> 8) & 0xFF));
    b.append(char((v >> 16) & 0xFF));
    b.append(char((v >> 24) & 0xFF));
}

void appendBE24(QByteArray& b, uint32_t v) {
    b.append(char((v >> 16) & 0xFF));
    b.append(char((v >> 8) & 0xFF));
    b.append(char(v & 0xFF));
}

void appendBE32(QByteArray& b, uint32_t v) {
    b.append(char((v >> 24) & 0xFF));
    b.append(char((v >> 16) & 0xFF));
    b.append(char((v >> 8) & 0xFF));
    b.append(char(v & 0xFF));
}

bool writeSyntheticWav(const QString& path) {
    // 2 seconds of 44100 Hz 16-bit stereo PCM (352800 bytes of silence) + LIST INFO
    QByteArray info;
    info.append("INFO");
    auto addInfo = [&](const char id[4], const QByteArray& val) {
        info.append(id, 4);
        QByteArray z = val + '\0';
        appendLE32(info, uint32_t(z.size()));
        info.append(z);
        if (z.size() & 1) info.append('\0');
    };
    addInfo("INAM", "Tape Drift");
    addInfo("IART", "Analog Lab");
    addInfo("IPRD", "Cassette Vol 1");

    QByteArray fmt;
    appendLE16(fmt, 1);         // PCM
    appendLE16(fmt, 2);         // stereo
    appendLE32(fmt, 44100);     // sample rate
    appendLE32(fmt, 44100 * 4); // byte rate
    appendLE16(fmt, 4);         // block align
    appendLE16(fmt, 16);        // bits per sample

    const uint32_t dataBytes = 44100 * 4 * 2; // 2.0 s

    QByteArray wav;
    wav.append("RIFF");
    appendLE32(wav, uint32_t(4 + 8 + fmt.size() + 8 + info.size() + 8 + dataBytes));
    wav.append("WAVE");
    wav.append("fmt ");
    appendLE32(wav, uint32_t(fmt.size()));
    wav.append(fmt);
    wav.append("LIST");
    appendLE32(wav, uint32_t(info.size()));
    wav.append(info);
    wav.append("data");
    appendLE32(wav, dataBytes);
    wav.append(QByteArray(16, '\0')); // header test only needs chunk length

    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(wav) == wav.size();
}

bool writeSyntheticFlac(const QString& path) {
    QByteArray flac;
    flac.append("fLaC");

    // Block 0: STREAMINFO (34 bytes) — 48000 Hz, 2 ch, 24-bit, 144000 samples (3.0 s)
    QByteArray si(34, '\0');
    const uint32_t sr = 48000;
    const uint32_t chMinus1 = 1;
    const uint32_t bpsMinus1 = 23;
    const uint64_t totalSamples = 144000;
    si[10] = char((sr >> 12) & 0xFF);
    si[11] = char((sr >> 4) & 0xFF);
    si[12] = char(((sr & 0x0F) << 4) | (chMinus1 << 1) | ((bpsMinus1 >> 4) & 0x01));
    si[13] = char(((bpsMinus1 & 0x0F) << 4) | ((totalSamples >> 32) & 0x0F));
    si[14] = char((totalSamples >> 24) & 0xFF);
    si[15] = char((totalSamples >> 16) & 0xFF);
    si[16] = char((totalSamples >> 8) & 0xFF);
    si[17] = char(totalSamples & 0xFF);

    flac.append(char(0x00)); // not last, type 0
    appendBE24(flac, 34);
    flac.append(si);

    // Block 4: VORBIS_COMMENT (last block)
    QByteArray vc;
    const QByteArray vendor = "qtape-test";
    appendLE32(vc, uint32_t(vendor.size()));
    vc.append(vendor);
    const QList<QByteArray> comments = {"TITLE=Midnight Chrome", "ARTIST=Studio Nine",
                                        "ALBUM=Master Reel"};
    appendLE32(vc, uint32_t(comments.size()));
    for (const QByteArray& c : comments) {
        appendLE32(vc, uint32_t(c.size()));
        vc.append(c);
    }
    flac.append(char(0x84)); // last block + type 4
    appendBE24(flac, uint32_t(vc.size()));
    flac.append(vc);

    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(flac) == flac.size();
}

bool writeSyntheticMp3(const QString& path) {
    // ID3v2.3 header with TIT2 + TPE1 + TALB + a valid MPEG1 Layer III 128kbps 44.1kHz stereo frame
    auto makeFrame = [](const char id[4], const QByteArray& utf8) {
        QByteArray payload;
        payload.append(char(3)); // UTF-8
        payload.append(utf8);
        QByteArray out;
        out.append(id, 4);
        appendBE32(out, uint32_t(payload.size()));
        out.append(char(0));
        out.append(char(0));
        out.append(payload);
        return out;
    };
    QByteArray frames = makeFrame("TIT2", "Neon Cassette") + makeFrame("TPE1", "Retro Wave") +
                        makeFrame("TALB", "Drive 88");
    const uint32_t sz = uint32_t(frames.size());

    QByteArray mp3;
    mp3.append("ID3");
    mp3.append(char(3)); // v2.3
    mp3.append(char(0));
    mp3.append(char(0));
    // Synchsafe 32-bit size
    mp3.append(char((sz >> 21) & 0x7F));
    mp3.append(char((sz >> 14) & 0x7F));
    mp3.append(char((sz >> 7) & 0x7F));
    mp3.append(char(sz & 0x7F));
    mp3.append(frames);

    // MPEG1 Layer III, 128 kbps (idx 9), 44100 Hz (idx 0), Stereo (mode 0)
    // Header bytes: 0xFF 0xFB 0x90 0x00, padded to 16000 bytes (~1 second at 128 kbps)
    mp3.append(char(0xFF));
    mp3.append(char(0xFB));
    mp3.append(char(0x90));
    mp3.append(char(0x00));
    mp3.append(QByteArray(16000 - 4, '\0'));

    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(mp3) == mp3.size();
}

bool writeDecodableSilentMp3(const QString& path, int frameCount = 180) {
    // MPEG-1 Layer III, 128 kbps, 44100 Hz, stereo, no padding: each frame is 417 bytes.
    QByteArray frame(417, '\0');
    frame[0] = char(0xFF);
    frame[1] = char(0xFB);
    frame[2] = char(0x90);
    frame[3] = char(0x00);

    QByteArray mp3;
    mp3.reserve(frame.size() * frameCount);
    for (int i = 0; i < frameCount; ++i)
        mp3.append(frame);

    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(mp3) == mp3.size();
}

} // namespace

class TestQTapeDsp : public QObject {
    Q_OBJECT

private slots:
    void bandEdgesAreLogSpaced();
    void labelsFitUnderNarrowBars();
    void fftResolvesBinAlignedCosine();
    void sineIsDetectedInItsBand();
    void rmsFollowsAmplitude();
    void monoIsDuplicatedToBothChannels();
    void scopeWindowIsTriggerAligned();
    void scopeIsLowPassFiltered();
    void silenceIsFloor();
    void demoSynthIsDeterministic();
    void playlistScanFiltersAndSorts();
    void playlistReportsMissingInputs();
    void playlistExpandsTildeAndParsesM3uPls();
    void tagReaderParsesWavFlacAndMp3();
    void fileBrowserListsDirsAndAudio();
    void sessionStateSavesAndRestores();
    void engineRunsDemoAndSettlesWhenPaused();
    void engineRejectsUnavailableSources();
    void engineFormatsTime();
    void engineStepsScopeLowPass();
    void correlationTracksStereoWidth();
    void shapesDrawIntoBrailleCanvas();
    void playlistEditorAndDemoAlbumOperations();
    void transportMuteRepeatShuffleQueueAndSearch();
    void balanceScalesChannels();
    void studioMeteringLufsClipMidSideAndTimebase();
    void abLoopAndWaveformScannerWork();
    void studioShapesDrawIntoBrailleCanvas();
    void dspProcessorEqBalanceLimiterAndBypass();
    void demoSynthRendersAudiblePcm();
    void lyricsModelParsesLrcMultiTimestamps();
    void engineEqLyricsAndCoverArtIntegrate();
    void waveformScannerRapidCancelAndTrackSwitch();
    void playlistSkipsAppleDoubleAndMacOsx();
    void vectorscopeRadialGradientAndCircle();
};

void TestQTapeDsp::bandEdgesAreLogSpaced() {
    QCOMPARE(SpectrumAnalyzer::bandLowerEdgeHz(0), kBandLowHz);
    QVERIFY(std::abs(SpectrumAnalyzer::bandLowerEdgeHz(kBandCount) - kBandHighHz) < 1e-6);

    const double ratio =
        SpectrumAnalyzer::bandLowerEdgeHz(1) / SpectrumAnalyzer::bandLowerEdgeHz(0);
    for (int b = 1; b < kBandCount; ++b) {
        const double r =
            SpectrumAnalyzer::bandLowerEdgeHz(b + 1) / SpectrumAnalyzer::bandLowerEdgeHz(b);
        QVERIFY2(std::abs(r - ratio) < 1e-9, qPrintable(QString::number(r)));
    }

    const int band1k = SpectrumAnalyzer::bandIndexForFrequency(1000.0);
    QVERIFY(band1k >= 10 && band1k <= 12);
    QCOMPARE(SpectrumAnalyzer::bandIndexForFrequency(20.0), -1);
    QCOMPARE(SpectrumAnalyzer::bandIndexForFrequency(40.0), 0);
    QCOMPARE(SpectrumAnalyzer::bandIndexForFrequency(17999.0), kBandCount - 1);
    QCOMPARE(SpectrumAnalyzer::bandIndexForFrequency(18000.0), -1);

    for (int b = 0; b < kBandCount; ++b)
        QCOMPARE(SpectrumAnalyzer::bandIndexForFrequency(SpectrumAnalyzer::bandCenterHz(b)), b);
}

void TestQTapeDsp::labelsFitUnderNarrowBars() {
    const QStringList labels = SpectrumAnalyzer::bandLabels();
    QCOMPARE(labels.size(), kBandCount);
    for (const QString& label : labels) {
        QVERIFY2(label.size() >= 1 && label.size() <= 3, qPrintable(label));
    }
    QCOMPARE(labels.first(), QStringLiteral("45"));
    QVERIFY(labels.last().endsWith(QLatin1Char('k')));
    QCOMPARE(SpectrumAnalyzer::formatFrequencyLabel(1250.0), QStringLiteral("1k3"));
    QCOMPARE(SpectrumAnalyzer::formatFrequencyLabel(2000.0), QStringLiteral("2k"));
    QCOMPARE(SpectrumAnalyzer::formatFrequencyLabel(12408.0), QStringLiteral("12k"));
}

void TestQTapeDsp::fftResolvesBinAlignedCosine() {
    const int n = 64;
    const int bin = 5;
    std::vector<std::complex<float>> data(n);
    for (int i = 0; i < n; ++i)
        data[i] = {float(std::cos(2.0 * kPi * bin * i / n)), 0.f};
    SpectrumAnalyzer::fft(data);

    for (int k = 0; k <= n / 2; ++k) {
        const float mag = std::abs(data[k]);
        if (k == bin)
            QVERIFY2(std::abs(mag - n / 2.f) < 1e-3f, qPrintable(QString::number(mag)));
        else
            QVERIFY2(mag < 1e-3f, qPrintable(QString("bin %1 = %2").arg(k).arg(mag)));
    }
}

void TestQTapeDsp::sineIsDetectedInItsBand() {
    SpectrumAnalyzer analyzer(48000);
    const auto pcm = stereoSine(4096, 48000, 1000.0, 0.5, 1000.0, 0.5);
    analyzer.pushInterleaved(pcm.data(), 4096, 2);
    QVERIFY(analyzer.hasNewData());

    const Analysis a = analyzer.analyze();
    QVERIFY(!analyzer.hasNewData());

    const int expected = SpectrumAnalyzer::bandIndexForFrequency(1000.0);
    QCOMPARE(argMax(a.bands), expected);
    QVERIFY(a.bands[expected] > 0.8f);
    QVERIFY(a.bands[expected - 1] < a.bands[expected]);
    QVERIFY(a.bands[expected + 1] < a.bands[expected]);
    for (int b = 0; b < kBandCount; ++b) {
        if (std::abs(b - expected) >= 3)
            QVERIFY2(a.bands[b] < 0.35f,
                     qPrintable(QString("band %1 = %2").arg(b).arg(a.bands[b])));
    }
    QCOMPARE(a.scopeLeft.size(), size_t(kScopePoints));
}

void TestQTapeDsp::rmsFollowsAmplitude() {
    SpectrumAnalyzer analyzer(48000);
    const auto pcm = stereoSine(48000, 48000, 1000.0, 0.5, 440.0, 0.25);
    analyzer.pushInterleaved(pcm.data(), 48000, 2);
    const Analysis a = analyzer.analyze();

    QVERIFY2(std::abs(a.rmsLeft - 0.5f / kSqrt2f) < 0.01f, qPrintable(QString::number(a.rmsLeft)));
    QVERIFY2(std::abs(a.rmsRight - 0.25f / kSqrt2f) < 0.01f,
             qPrintable(QString::number(a.rmsRight)));

    const Analysis b = analyzer.analyze();
    QCOMPARE(b.rmsLeft, 0.f);
    QCOMPARE(b.rmsRight, 0.f);
}

void TestQTapeDsp::monoIsDuplicatedToBothChannels() {
    SpectrumAnalyzer analyzer(44100);
    std::vector<float> mono(4096);
    for (int n = 0; n < 4096; ++n)
        mono[n] = float(0.3 * std::sin(2.0 * kPi * 200.0 * n / 44100.0));
    analyzer.pushInterleaved(mono.data(), 4096, 1);
    const Analysis a = analyzer.analyze();
    QCOMPARE(a.rmsLeft, a.rmsRight);
    QCOMPARE(a.scopeLeft, a.scopeRight);
    QCOMPARE(argMax(a.bands), SpectrumAnalyzer::bandIndexForFrequency(200.0));
}

void TestQTapeDsp::scopeWindowIsTriggerAligned() {
    SpectrumAnalyzer analyzer(48000);
    const auto pcm = stereoSine(48000, 48000, 100.0, 0.8, 100.0, 0.8);
    std::array<float, kScopePoints> previous{};
    const int chunks[] = {4096, 1337, 2911};
    int offset = 0;
    for (int c = 0; c < 3; ++c) {
        analyzer.pushInterleaved(pcm.data() + size_t(offset) * 2, chunks[c], 2);
        offset += chunks[c];
        const Analysis a = analyzer.analyze();
        QVERIFY(a.scopeTriggered);
        QVERIFY2(std::abs(a.scopeLeft[0]) < 0.02f, qPrintable(QString::number(a.scopeLeft[0])));
        QVERIFY(a.scopeLeft[1] > a.scopeLeft[0]);
        if (c > 0) {
            for (int i = 0; i < kScopePoints; ++i)
                QVERIFY2(std::abs(a.scopeLeft[i] - previous[i]) < 0.02f,
                         qPrintable(
                             QString("i=%1 %2 vs %3").arg(i).arg(a.scopeLeft[i]).arg(previous[i])));
        }
        previous = a.scopeLeft;
    }

    SpectrumAnalyzer quiet(48000);
    std::vector<float> zeros(4096 * 2, 0.f);
    quiet.pushInterleaved(zeros.data(), 4096, 2);
    QVERIFY(!quiet.analyze().scopeTriggered);
}

void TestQTapeDsp::scopeIsLowPassFiltered() {
    SpectrumAnalyzer analyzer(48000);
    QCOMPARE(analyzer.scopeLowPassHz(), 0.0);
    std::vector<float> pcm(48000 * 2);
    for (int n = 0; n < 48000; ++n) {
        const double t = double(n) / 48000.0;
        const float v =
            float(0.5 * std::sin(2.0 * kPi * 100.0 * t) + 0.4 * std::sin(2.0 * kPi * 5000.0 * t));
        pcm[size_t(n) * 2] = v;
        pcm[size_t(n) * 2 + 1] = v;
    }
    analyzer.pushInterleaved(pcm.data(), 48000, 2);
    const Analysis raw = analyzer.analyze();
    float rawStep = 0.f;
    for (int i = 1; i < kScopePoints; ++i)
        rawStep = std::max(rawStep, std::abs(raw.scopeLeft[i] - raw.scopeLeft[i - 1]));
    QVERIFY2(rawStep > 0.3f, qPrintable(QString::number(rawStep)));

    analyzer.setScopeLowPassHz(300.0);
    QCOMPARE(analyzer.scopeLowPassHz(), 300.0);
    analyzer.pushInterleaved(pcm.data(), 48000, 2);
    const Analysis a = analyzer.analyze();

    QVERIFY(a.bands[SpectrumAnalyzer::bandIndexForFrequency(100.0)] > 0.7f);
    QVERIFY(a.bands[SpectrumAnalyzer::bandIndexForFrequency(5000.0)] > 0.7f);

    float maxStep = 0.f;
    float peak = 0.f;
    for (int i = 1; i < kScopePoints; ++i) {
        maxStep = std::max(maxStep, std::abs(a.scopeLeft[i] - a.scopeLeft[i - 1]));
        peak = std::max(peak, std::abs(a.scopeLeft[i]));
    }
    QVERIFY2(maxStep < 0.06f, qPrintable(QString::number(maxStep)));
    QVERIFY2(peak > 0.4f && peak < 0.55f, qPrintable(QString::number(peak)));
    QVERIFY(a.scopeTriggered);

    analyzer.setScopeLowPassHz(0.0);
    QCOMPARE(analyzer.scopeLowPassHz(), 0.0);
    analyzer.setScopeLowPassHz(5.0);
    QCOMPARE(analyzer.scopeLowPassHz(), 20.0);
}

void TestQTapeDsp::silenceIsFloor() {
    SpectrumAnalyzer analyzer;
    std::vector<float> zeros(4096 * 2, 0.f);
    analyzer.pushInterleaved(zeros.data(), 4096, 2);
    const Analysis a = analyzer.analyze();
    for (float level : a.bands)
        QCOMPARE(level, 0.f);
    QCOMPARE(a.rmsLeft, 0.f);
    QCOMPARE(a.rmsRight, 0.f);
}

void TestQTapeDsp::demoSynthIsDeterministic() {
    DemoSynth a, b;
    DemoSynth::Frame first = a.step();
    b.step();

    QVERIFY(first.beatPulse > 0.99f);
    QVERIFY(first.bandTargets[0] > 0.5f);

    for (int i = 0; i < 100; ++i) {
        const DemoSynth::Frame fa = a.step();
        const DemoSynth::Frame fb = b.step();
        QCOMPARE(fa.bandTargets, fb.bandTargets);
        QCOMPARE(fa.scopeLeft, fb.scopeLeft);
        QCOMPARE(fa.beatPulse, fb.beatPulse);
        for (float t : fa.bandTargets)
            QVERIFY(t >= 0.03f && t <= 1.f);
        for (int s = 0; s < kScopePoints; ++s)
            QVERIFY(fa.scopeLeft[s] >= -1.f && fa.scopeLeft[s] <= 1.f);
    }

    a.reset();
    QCOMPARE(a.step().bandTargets, first.bandTargets);
}

void TestQTapeDsp::playlistScanFiltersAndSorts() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath("sub"));
    QVERIFY(touch(dir.filePath("b.mp3")));
    QVERIFY(touch(dir.filePath("a.FLAC")));
    QVERIFY(touch(dir.filePath("notes.txt")));
    QVERIFY(touch(dir.filePath("sub/c.ogg")));
    QVERIFY(touch(dir.filePath("weird.xyz")));

    const PlaylistScan scan = collectPlaylist({dir.path(), dir.filePath("weird.xyz")});
    QVERIFY2(scan.warnings.isEmpty(), qPrintable(scan.warnings.join("; ")));
    QCOMPARE(scan.entries.size(), 4);
    QCOMPARE(displayNameFor(scan.entries[0]), QStringLiteral("a"));
    QCOMPARE(displayNameFor(scan.entries[1]), QStringLiteral("b"));
    QCOMPARE(displayNameFor(scan.entries[2]), QStringLiteral("c"));
    QCOMPARE(displayNameFor(scan.entries[3]), QStringLiteral("weird"));
    for (const QUrl& url : scan.entries)
        QVERIFY(url.isLocalFile());
}

void TestQTapeDsp::playlistReportsMissingInputs() {
    const PlaylistScan scan = collectPlaylist({QStringLiteral("/definitely/not/here.mp3"),
                                               QStringLiteral("https://example.com/stream.mp3")});
    QCOMPARE(scan.entries.size(), 1);
    QVERIFY(!scan.entries.first().isLocalFile());
    QCOMPARE(displayNameFor(scan.entries.first()), QStringLiteral("stream.mp3"));
    QCOMPARE(scan.warnings.size(), 1);
    QVERIFY(scan.warnings.first().contains(QStringLiteral("Not found")));

    QTemporaryDir empty;
    const PlaylistScan none = collectPlaylist({empty.path()});
    QVERIFY(none.entries.isEmpty());
    QCOMPARE(none.warnings.size(), 1);
}

void TestQTapeDsp::playlistExpandsTildeAndParsesM3uPls() {
    QCOMPARE(expandUserPath(QStringLiteral("~")), QDir::homePath());
    QCOMPARE(expandUserPath(QStringLiteral("~/Music")),
             QDir::homePath() + QStringLiteral("/Music"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(touch(dir.filePath("track1.flac")));
    QVERIFY(touch(dir.filePath("track2.mp3")));

    // Write .m3u8 with #EXTINF metadata and relative paths + remote URL
    const QString m3uPath = dir.filePath("mix.m3u8");
    {
        QFile f(m3uPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#EXTM3U\n"
                "#EXTINF:185,Neon Pulse - Chrome Drive\n"
                "track1.flac\n"
                "#EXTINF:-1,SomaFM Radio\n"
                "https://ice.example.org/groove.mp3\n");
    }
    const PlaylistScan m3uScan = collectPlaylist({m3uPath});
    QVERIFY2(m3uScan.warnings.isEmpty(), qPrintable(m3uScan.warnings.join("; ")));
    QCOMPARE(m3uScan.items.size(), 2);
    QCOMPARE(m3uScan.items[0].artistHint, QStringLiteral("Neon Pulse"));
    QCOMPARE(m3uScan.items[0].titleHint, QStringLiteral("Chrome Drive"));
    QCOMPARE(m3uScan.items[0].durationHintMs, 185000);
    QVERIFY(!m3uScan.items[1].url.isLocalFile());

    // Round-trip saveM3u8
    const QString savedPath = dir.filePath("saved.m3u8");
    QString err;
    QVERIFY2(saveM3u8(savedPath, m3uScan.items, &err), qPrintable(err));
    const PlaylistScan roundTrip = collectPlaylist({savedPath});
    QCOMPARE(roundTrip.items.size(), 2);
    QCOMPARE(roundTrip.items[0].titleHint, QStringLiteral("Chrome Drive"));

    // Parse .pls
    const QString plsPath = dir.filePath("radio.pls");
    {
        QFile f(plsPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("[playlist]\n"
                "File1=track2.mp3\n"
                "Title1=SubGrid - Tape Loop\n"
                "Length1=120\n"
                "NumberOfEntries=1\n");
    }
    const PlaylistScan plsScan = collectPlaylist({plsPath});
    QCOMPARE(plsScan.items.size(), 1);
    QCOMPARE(plsScan.items[0].artistHint, QStringLiteral("SubGrid"));
    QCOMPARE(plsScan.items[0].titleHint, QStringLiteral("Tape Loop"));
    QCOMPARE(plsScan.items[0].durationHintMs, 120000);
}

void TestQTapeDsp::tagReaderParsesWavFlacAndMp3() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(touch(dir.filePath("cover.jpg")));

    const QString wavPath = dir.filePath("sample.wav");
    QVERIFY(writeSyntheticWav(wavPath));
    const TrackMeta wavMeta = readTrackMeta(wavPath);
    QVERIFY(wavMeta.scanned);
    QCOMPARE(wavMeta.title, QStringLiteral("Tape Drift"));
    QCOMPARE(wavMeta.artist, QStringLiteral("Analog Lab"));
    QCOMPARE(wavMeta.album, QStringLiteral("Cassette Vol 1"));
    QCOMPARE(wavMeta.sampleRate, 44100);
    QCOMPARE(wavMeta.bitDepth, 16);
    QCOMPARE(wavMeta.channels, 2);
    QCOMPARE(wavMeta.durationMs, 2000);
    QCOMPARE(wavMeta.sidecarCoverPath, dir.filePath("cover.jpg"));

    const QString flacPath = dir.filePath("sample.flac");
    QVERIFY(writeSyntheticFlac(flacPath));
    const TrackMeta flacMeta = readTrackMeta(flacPath);
    QCOMPARE(flacMeta.codec, QStringLiteral("FLAC"));
    QCOMPARE(flacMeta.title, QStringLiteral("Midnight Chrome"));
    QCOMPARE(flacMeta.artist, QStringLiteral("Studio Nine"));
    QCOMPARE(flacMeta.album, QStringLiteral("Master Reel"));
    QCOMPARE(flacMeta.sampleRate, 48000);
    QCOMPARE(flacMeta.bitDepth, 24);
    QCOMPARE(flacMeta.channels, 2);
    QCOMPARE(flacMeta.durationMs, 3000);

    const QString mp3Path = dir.filePath("sample.mp3");
    QVERIFY(writeSyntheticMp3(mp3Path));
    const TrackMeta mp3Meta = readTrackMeta(mp3Path);
    QCOMPARE(mp3Meta.codec, QStringLiteral("MP3"));
    QCOMPARE(mp3Meta.title, QStringLiteral("Neon Cassette"));
    QCOMPARE(mp3Meta.artist, QStringLiteral("Retro Wave"));
    QCOMPARE(mp3Meta.album, QStringLiteral("Drive 88"));
    QCOMPARE(mp3Meta.sampleRate, 44100);
    QCOMPARE(mp3Meta.bitrateKbps, 128);
    QVERIFY(mp3Meta.durationMs >= 950 && mp3Meta.durationMs <= 1050);
}

void TestQTapeDsp::fileBrowserListsDirsAndAudio() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath("albums"));
    QVERIFY(touch(dir.filePath("song.flac")));
    QVERIFY(touch(dir.filePath("mix.m3u8")));
    QVERIFY(touch(dir.filePath("readme.txt")));

    FileBrowserModel browser;
    browser.setCurrentPath(dir.path());
    // Expect "..", "albums/", "mix.m3u8", "song.flac" (readme.txt hidden by default)
    QCOMPARE(browser.rowCount(), 4);
    QVERIFY(browser.isParentAt(0));
    QVERIFY(browser.isDirAt(1));
    QCOMPARE(browser.data(browser.index(1), FileBrowserModel::NameRole).toString(),
             QStringLiteral("albums/"));
    QCOMPARE(browser.data(browser.index(2), FileBrowserModel::IsPlaylistRole).toBool(), true);
    QCOMPARE(browser.data(browser.index(3), FileBrowserModel::IsAudioRole).toBool(), true);

    // Entering a directory updates currentPath and returns empty string
    QCOMPARE(browser.activateIndex(1), QString());
    QCOMPARE(browser.currentPath(), dir.filePath("albums"));
    QVERIFY(browser.goUp());
    QCOMPARE(browser.currentPath(), dir.path());

    // Activating an audio file returns its absolute path
    QCOMPARE(browser.activateIndex(3), dir.filePath("song.flac"));
}

void TestQTapeDsp::sessionStateSavesAndRestores() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    SessionState state;
    state.setFilePath(dir.filePath("qtape.ini"));
    state.save({{QStringLiteral("volume"), 0.65},
                {QStringLiteral("skinIndex"), 3},
                {QStringLiteral("shadeMode"), true}});

    const QVariantMap loaded = state.load();
    QVERIFY(std::abs(loaded.value(QStringLiteral("volume")).toDouble() - 0.65) < 1e-6);
    QCOMPARE(loaded.value(QStringLiteral("skinIndex")).toInt(), 3);
    QCOMPARE(loaded.value(QStringLiteral("shadeMode")).toBool(), true);

    state.setEnabled(false);
    QVERIFY(state.load().isEmpty());
}

void TestQTapeDsp::engineRunsDemoAndSettlesWhenPaused() {
    AudioEngine engine;
    QCOMPARE(engine.source(), AudioEngine::Source::Idle);
    QCOMPARE(engine.sourceName(), QStringLiteral("IDLE"));
    QVERIFY(!engine.playing());
    QVERIFY(engine.statusText().contains(QStringLiteral("press L")));
    {
        QSignalSpy idle(&engine, &AudioEngine::levelsChanged);
        engine.play();
        QTest::qWait(200);
        QCOMPARE(idle.count(), 0);
        QVERIFY(!engine.playing());
    }

    engine.useDemo();
    QCOMPARE(engine.source(), AudioEngine::Source::Demo);
    QCOMPARE(engine.sourceName(), QStringLiteral("DEMO"));
    QVERIFY(engine.playing());
    QCOMPARE(engine.bandCount(), kBandCount);
    QCOMPARE(engine.bandLabels().size(), kBandCount);
    QCOMPARE(engine.bandLevels().size(), kBandCount);
    QCOMPARE(engine.waveformLeft().size(), kScopePoints);

    QSignalSpy levels(&engine, &AudioEngine::levelsChanged);
    QTRY_VERIFY_WITH_TIMEOUT(levels.count() >= 3, 1000);

    bool anyLevel = false;
    for (const QVariant& v : engine.bandLevels())
        anyLevel = anyLevel || v.toDouble() > 0.0;
    QVERIFY(anyLevel);

    engine.pause();
    QVERIFY(!engine.playing());
    QTest::qWait(2500);
    const int settled = levels.count();
    QTest::qWait(300);
    QCOMPARE(levels.count(), settled);
    for (const QVariant& v : engine.bandLevels())
        QCOMPARE(v.toDouble(), 0.0);
    QCOMPARE(engine.vuLeft(), 0.0);

    engine.play();
    QVERIFY(engine.playing());
    QTRY_VERIFY_WITH_TIMEOUT(levels.count() > settled + 2, 1000);
}

void TestQTapeDsp::engineRejectsUnavailableSources() {
    AudioEngine engine;
    engine.loadPlaylist({});
    QCOMPARE(engine.source(), AudioEngine::Source::Idle);
    QVERIFY(!engine.errorText().isEmpty());
    QCOMPARE(engine.trackCount(), 0);

    engine.useDemo();
    QVERIFY(engine.errorText().isEmpty());

    engine.next();
    engine.previous();
    engine.seek(5000);
    QCOMPARE(engine.source(), AudioEngine::Source::Demo);
    QCOMPARE(engine.position(), 0);

    engine.setVolume(1.7);
    QCOMPARE(engine.volume(), 1.0);
    engine.adjustVolume(-0.25);
    QCOMPARE(engine.volume(), 0.75);
}

void TestQTapeDsp::engineStepsScopeLowPass() {
    AudioEngine engine;
    QCOMPARE(engine.scopeLowPassHz(), 0.0);
    QCOMPARE(engine.scopeLowPassLabel(), QStringLiteral("off"));
    engine.stepScopeLowPass(1);
    QCOMPARE(engine.scopeLowPassLabel(), QStringLiteral("off"));
    engine.stepScopeLowPass(-1);
    QCOMPARE(engine.scopeLowPassHz(), 8000.0);
    QCOMPARE(engine.scopeLowPassLabel(), QStringLiteral("8 kHz"));
    for (int i = 0; i < 5; ++i)
        engine.stepScopeLowPass(-1);
    QCOMPARE(engine.scopeLowPassHz(), 300.0);
    QCOMPARE(engine.scopeLowPassLabel(), QStringLiteral("300 Hz"));
    engine.stepScopeLowPass(-1);
    engine.stepScopeLowPass(-1);
    QCOMPARE(engine.scopeLowPassHz(), 150.0);
    engine.setScopeLowPassHz(0.0);
    QCOMPARE(engine.scopeLowPassLabel(), QStringLiteral("off"));
}

void TestQTapeDsp::engineFormatsTime() {
    QCOMPARE(AudioEngine::formatTime(0), QStringLiteral("00:00"));
    QCOMPARE(AudioEngine::formatTime(6000), QStringLiteral("00:06"));
    QCOMPARE(AudioEngine::formatTime(61999), QStringLiteral("01:01"));
    QCOMPARE(AudioEngine::formatTime(3723000), QStringLiteral("1:02:03"));
    QCOMPARE(AudioEngine::formatTime(-5), QStringLiteral("00:00"));
}

void TestQTapeDsp::correlationTracksStereoWidth() {
    SpectrumAnalyzer analyzer(48000);
    const auto mono = stereoSine(4096, 48000, 440.0, 0.5, 440.0, 0.5);
    analyzer.pushInterleaved(mono.data(), 4096, 2);
    QVERIFY(analyzer.analyze().correlation > 0.99f);

    const auto wide = stereoSine(4096, 48000, 440.0, 0.5, 1000.0, 0.5);
    analyzer.pushInterleaved(wide.data(), 4096, 2);
    QVERIFY(std::abs(analyzer.analyze().correlation) < 0.2f);

    std::vector<float> inverted = mono;
    for (size_t i = 1; i < inverted.size(); i += 2)
        inverted[i] = -inverted[i];
    analyzer.pushInterleaved(inverted.data(), 4096, 2);
    QVERIFY(analyzer.analyze().correlation < -0.99f);
}

namespace {

std::vector<bool> paintedColumns(qmltui::Canvas& canvas, qmltui::TextGridBuffer& buf) {
    buf.resize(canvas.width(), canvas.height());
    const qmltui::ClipRect clip{0, 0, canvas.width(), canvas.height()};
    canvas.paint(buf, 0, 0, clip);
    std::vector<bool> columns(size_t(canvas.width()), false);
    for (int y = 0; y < canvas.height(); ++y)
        for (int x = 0; x < canvas.width(); ++x)
            if (buf.cellAt(x, y).character().toByteArray() != QByteArray(" ") &&
                !buf.cellAt(x, y).character().toByteArray().isEmpty())
                columns[size_t(x)] = true;
    return columns;
}

} // namespace

void TestQTapeDsp::shapesDrawIntoBrailleCanvas() {
    qmltui::Canvas canvas;
    canvas.setRenderMode(qmltui::Canvas::RenderMode::Braille);
    canvas.setWidth(40);
    canvas.setHeight(10);
    canvas.setColor(qmltui::Color("white"));

    QList<double> sine(kScopePoints);
    for (int i = 0; i < kScopePoints; ++i)
        sine[i] = 0.8 * std::sin(2.0 * kPi * 3.0 * i / kScopePoints);

    auto* trace = new WaveformTrace(&canvas);
    trace->setParentItem(&canvas);
    trace->setSamples(sine);
    qmltui::TextGridBuffer buf;
    auto cols = paintedColumns(canvas, buf);
    QVERIFY(cols.front());
    QVERIFY(cols.back());
    trace->setVisible(false);

    auto* silentTrace = new WaveformTrace(&canvas);
    silentTrace->setParentItem(&canvas);
    silentTrace->setSamples(QList<double>(kScopePoints, 0.0));
    cols = paintedColumns(canvas, buf);
    QVERIFY(std::none_of(cols.begin(), cols.end(), [](bool b) { return b; }));
    silentTrace->setVisible(false);

    auto* glow = new PersistenceTrace(&canvas);
    glow->setParentItem(&canvas);
    glow->setDepth(4);
    for (int k = 0; k < 6; ++k)
        glow->setSamples(sine);
    cols = paintedColumns(canvas, buf);
    QVERIFY(cols.front() && cols.back());
    glow->setVisible(false);

    auto* radial = new RadialScopeTrace(&canvas);
    radial->setParentItem(&canvas);
    radial->setDepth(1);
    radial->setSamples(QList<double>(kScopePoints, 0.0));
    cols = paintedColumns(canvas, buf);
    QVERIFY(std::none_of(cols.begin(), cols.end(), [](bool b) { return b; }));

    radial->setBassEnergy(0.0);
    radial->setSamples(sine);
    cols = paintedColumns(canvas, buf);
    int spanLowBass = 0;
    for (bool b : cols)
        if (b) ++spanLowBass;
    QVERIFY(spanLowBass > 0);

    radial->setBassEnergy(1.0);
    radial->setSamples(sine);
    cols = paintedColumns(canvas, buf);
    int spanHighBass = 0;
    for (bool b : cols)
        if (b) ++spanHighBass;
    QVERIFY2(spanHighBass > spanLowBass,
             qPrintable(QString("low=%1 high=%2").arg(spanLowBass).arg(spanHighBass)));
}

void TestQTapeDsp::playlistEditorAndDemoAlbumOperations() {
    AudioEngine engine;
    engine.loadDemoAlbum();
    QCOMPARE(engine.source(), AudioEngine::Source::Demo);
    QCOMPARE(engine.playlistCount(), cyber::kDemoTrackCount);
    QCOMPARE(engine.currentPlaylistIndex(), 0);
    QCOMPARE(engine.title(), QStringLiteral("Synthwave Runner"));
    QVERIFY(!engine.stopped());

    engine.playTrackAt(2);
    QCOMPARE(engine.currentPlaylistIndex(), 2);
    QCOMPARE(engine.title(), QStringLiteral("Nightcity Sub Protocol"));

    engine.nextTrack();
    QCOMPARE(engine.currentPlaylistIndex(), 3);
    engine.previousTrack();
    QCOMPARE(engine.currentPlaylistIndex(), 2);

    engine.seekTrack(15000);
    QVERIFY(engine.displayPosition() >= 15000);
    engine.stop();
    QVERIFY(engine.stopped());
    QVERIFY(!engine.playing());
    QCOMPARE(engine.displayPosition(), 0);

    QVERIFY(!engine.shuffle());
    engine.toggleShuffle();
    QVERIFY(engine.shuffle());
    QCOMPARE(engine.repeatMode(), AudioEngine::RepeatMode::All);
    engine.cycleRepeatMode();
    QCOMPARE(engine.repeatMode(), AudioEngine::RepeatMode::One);
    engine.cycleRepeatMode();
    QCOMPARE(engine.repeatMode(), AudioEngine::RepeatMode::Off);
    engine.cycleRepeatMode();
    QCOMPARE(engine.repeatMode(), AudioEngine::RepeatMode::All);

    engine.removeTrackAt(4);
    QCOMPARE(engine.playlistCount(), cyber::kDemoTrackCount - 1);
}

void TestQTapeDsp::transportMuteRepeatShuffleQueueAndSearch() {
    AudioEngine engine;
    engine.loadDemoAlbum();

    // Mute preserves volume level
    engine.setVolume(0.75);
    engine.toggleMute();
    QVERIFY(engine.muted());
    QCOMPARE(engine.volume(), 0.75);
    engine.adjustVolume(0.05);
    QVERIFY(!engine.muted());
    QVERIFY(std::abs(engine.volume() - 0.80) < 1e-6);

    // Playback speed clamps to 0.5..2.0
    engine.adjustPlaybackRate(0.25);
    QVERIFY(std::abs(engine.playbackRate() - 1.25) < 1e-6);
    engine.resetPlaybackRate();
    QCOMPARE(engine.playbackRate(), 1.0);

    // Play-Next Queue takes priority over sequential order
    engine.enqueueTrackAt(4);
    engine.enqueueTrackAt(2);
    QCOMPARE(engine.queueCount(), 2);
    engine.nextTrack();
    QCOMPARE(engine.currentPlaylistIndex(), 4);
    QCOMPARE(engine.queueCount(), 1);
    engine.nextTrack();
    QCOMPARE(engine.currentPlaylistIndex(), 2);
    QCOMPARE(engine.queueCount(), 0);

    // Shuffle bag visits all remaining tracks without immediate repeats, and Back pops history
    engine.loadDemoAlbum();
    engine.setShuffle(true);
    QSet<int> visited;
    visited.insert(engine.currentPlaylistIndex());
    int beforeLast = engine.currentPlaylistIndex();
    for (int i = 1; i < kDemoTrackCount; ++i) {
        beforeLast = engine.currentPlaylistIndex();
        engine.nextTrack();
        visited.insert(engine.currentPlaylistIndex());
    }
    QCOMPARE(visited.size(), kDemoTrackCount);
    // Ensure previousTrack() returns to the previous shuffled track
    engine.seekToMs(0);
    engine.previousTrack();
    QCOMPARE(engine.currentPlaylistIndex(), beforeLast);

    // Jump-to-File search matches across artist/title
    const QVariantList matches = engine.searchPlaylist(QStringLiteral("demoscene phosphor"));
    QCOMPARE(matches.size(), 1);
    QCOMPARE(matches.first().toMap().value(QStringLiteral("index")).toInt(), 3);
}

void TestQTapeDsp::balanceScalesChannels() {
    AudioEngine rightOnly;
    rightOnly.setBalance(1.0);
    rightOnly.useDemo();
    QCOMPARE(rightOnly.vuLeft(), 0.0);
    QVERIFY(rightOnly.vuRight() > 0.0);

    AudioEngine leftOnly;
    leftOnly.setBalance(-1.0);
    leftOnly.useDemo();
    QVERIFY(leftOnly.vuLeft() > 0.0);
    QCOMPARE(leftOnly.vuRight(), 0.0);
}

void TestQTapeDsp::studioMeteringLufsClipMidSideAndTimebase() {
    // 1. EBU R128 K-weighted LUFS on a stereo 1 kHz sine at -14 dBFS RMS per channel
    //    (each channel amplitude = 10^(-14/20) * sqrt(2) ~= 0.282, two channels sum -> ~ -11.7
    //    LUFS)
    SpectrumAnalyzer analyzer(48000);
    const double amp = std::pow(10.0, -14.0 / 20.0) * std::sqrt(2.0);
    const auto pcm = stereoSine(24000, 48000, 1000.0, amp, 1000.0, amp); // 500 ms
    analyzer.pushInterleaved(pcm.data(), 24000, 2);
    const Analysis a = analyzer.analyze();
    QVERIFY2(a.momentaryLufs > -13.5f && a.momentaryLufs < -10.0f,
             qPrintable(QString::number(a.momentaryLufs)));
    QVERIFY(!a.clippedLeft);
    QVERIFY(!a.clippedRight);
    QVERIFY(a.peakLeft > 0.25f && a.peakLeft < 0.32f);

    // 2. Clipping detection on full-scale impulse
    std::vector<float> clipBuf(1024 * 2, 0.f);
    clipBuf[100] = 1.0f; // left clip
    clipBuf[101] = 0.2f; // right ok
    analyzer.pushInterleaved(clipBuf.data(), 1024, 2);
    const Analysis clipA = analyzer.analyze();
    QVERIFY(clipA.clippedLeft);
    QVERIFY(!clipA.clippedRight);

    // 3. Mid/Side transform on identical L=R mono signal puts energy in Mid and ~0 in Side
    analyzer.setScopeMidSide(true);
    const auto mono = stereoSine(4096, 48000, 220.0, 0.5, 220.0, 0.5);
    analyzer.pushInterleaved(mono.data(), 4096, 2);
    const Analysis ms = analyzer.analyze();
    float maxMid = 0.f, maxSide = 0.f;
    for (int i = 0; i < kScopePoints; ++i) {
        maxMid = std::max(maxMid, std::abs(ms.scopeLeft[i]));
        maxSide = std::max(maxSide, std::abs(ms.scopeRight[i]));
    }
    QVERIFY(maxMid > 0.6f);
    QVERIFY(maxSide < 0.01f);

    // 4. Timebase stepping updates window duration
    AudioEngine engine;
    const QString initialTb = engine.scopeTimebaseLabel();
    engine.stepScopeTimebase(1);
    QVERIFY(engine.scopeTimebaseLabel() != initialTb);
    engine.stepScopeTimebase(-1);
    QCOMPARE(engine.scopeTimebaseLabel(), initialTb);

    // 5. Scope Freeze holds waveform snapshot even while engine ticks
    engine.useDemo();
    QTest::qWait(80);
    engine.toggleScopeFreeze();
    QVERIFY(engine.scopeFrozen());
    const QList<double> frozenWave = engine.waveformLeft();
    QTest::qWait(100);
    QCOMPARE(engine.waveformLeft(), frozenWave);
    engine.toggleScopeFreeze();
    QVERIFY(!engine.scopeFrozen());
}

void TestQTapeDsp::abLoopAndWaveformScannerWork() {
    // 1. A-B loop wraps position back to A when playback reaches B
    AudioEngine engine;
    engine.useDemo();
    QCOMPARE(engine.trackWaveform().size(), kWaveformBins);

    engine.seekToMs(10000);
    engine.setLoopPointA();
    QCOMPARE(engine.loopStartMs(), 10000);
    QVERIFY(!engine.abLoopActive());

    engine.seekToMs(10500);
    engine.setLoopPointB();
    QVERIFY(engine.abLoopActive());
    QCOMPARE(engine.loopEndMs(), 10500);

    // Wait > 600 ms so demo advances past 10500 ms and wraps back to ~10000 ms
    QTest::qWait(650);
    QVERIFY2(engine.displayPosition() >= 10000 && engine.displayPosition() <= 10600,
             qPrintable(QString::number(engine.displayPosition())));

    engine.clearAbLoop();
    QVERIFY(!engine.abLoopActive());
    QCOMPARE(engine.loopStartMs(), -1);

    // 2. Direct WAV waveform envelope scanner on a real PCM WAV fixture
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString wavPath = dir.filePath("tone.wav");
    {
        // Write 8000 frames of 16-bit mono 44.1 kHz with quiet first half & loud second half
        QByteArray pcm;
        const int frames = 8000;
        pcm.reserve(frames * 2);
        for (int i = 0; i < frames; ++i) {
            const double amp = (i < frames / 2) ? 0.2 : 0.9;
            const int16_t s = int16_t(amp * 32000.0 * std::sin(2.0 * kPi * 440.0 * i / 44100.0));
            appendLE16(pcm, uint16_t(s));
        }
        QByteArray fmt;
        appendLE16(fmt, 1);
        appendLE16(fmt, 1);
        appendLE32(fmt, 44100);
        appendLE32(fmt, 44100 * 2);
        appendLE16(fmt, 2);
        appendLE16(fmt, 16);

        QByteArray wav;
        wav.append("RIFF");
        appendLE32(wav, uint32_t(4 + 8 + fmt.size() + 8 + pcm.size()));
        wav.append("WAVE");
        wav.append("fmt ");
        appendLE32(wav, uint32_t(fmt.size()));
        wav.append(fmt);
        wav.append("data");
        appendLE32(wav, uint32_t(pcm.size()));
        wav.append(pcm);
        QFile f(wavPath);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(wav) == wav.size());
    }
    const QList<double> env = WaveformScanner::scanWavDirect(wavPath, 64);
    QCOMPARE(env.size(), 64);
    // Second half bins should be clearly louder than first half bins
    double sumFirst = 0.0, sumSecond = 0.0;
    for (int i = 0; i < 32; ++i)
        sumFirst += env[i];
    for (int i = 32; i < 64; ++i)
        sumSecond += env[i];
    QVERIFY2(sumSecond > sumFirst * 2.0,
             qPrintable(QString("first=%1 second=%2").arg(sumFirst).arg(sumSecond)));
}

void TestQTapeDsp::studioShapesDrawIntoBrailleCanvas() {
    qmltui::Canvas canvas;
    canvas.setRenderMode(qmltui::Canvas::RenderMode::Braille);
    canvas.setWidth(40);
    canvas.setHeight(10);
    canvas.setColor(qmltui::Color("white"));

    QList<double> left(kScopePoints), right(kScopePoints);
    for (int i = 0; i < kScopePoints; ++i) {
        left[i] = 0.7 * std::sin(2.0 * kPi * 3.0 * i / kScopePoints);
        right[i] = 0.7 * std::cos(2.0 * kPi * 3.0 * i / kScopePoints);
    }

    qmltui::TextGridBuffer buf;

    // 1. VectorscopeTrace
    auto* xy = new VectorscopeTrace(&canvas);
    xy->setParentItem(&canvas);
    xy->setLeftSamples(left);
    xy->setRightSamples(right);
    auto cols = paintedColumns(canvas, buf);
    QVERIFY(std::any_of(cols.begin(), cols.end(), [](bool b) { return b; }));
    xy->setVisible(false);

    // 2. SpectrogramTrace
    auto* spec = new SpectrogramTrace(&canvas);
    spec->setParentItem(&canvas);
    QVariantList bands;
    for (int b = 0; b < kBandCount; ++b)
        bands.append(0.75);
    for (int t = 0; t < 10; ++t)
        spec->setBandLevels(bands);
    cols = paintedColumns(canvas, buf);
    QVERIFY(cols.back()); // newest column draws at right edge
    spec->setVisible(false);

    // 3. TrackWaveformShape on a 1-row Braille canvas
    canvas.setHeight(1);
    auto* wf = new TrackWaveformShape(&canvas);
    wf->setParentItem(&canvas);
    wf->setEnvelope(DemoSynth::trackEnvelope(0, 64));
    wf->setProgress(0.4);
    wf->setLoopStart(0.2);
    wf->setLoopEnd(0.6);
    cols = paintedColumns(canvas, buf);
    QVERIFY(cols.front() && cols.back());
}

void TestQTapeDsp::dspProcessorEqBalanceLimiterAndBypass() {
    // 1. 10-band EQ boosts 1 kHz cleanly while leaving 100 Hz nearly untouched
    DspProcessor dsp(48000);
    dsp.setBalance(0.f);
    dsp.setBandGainDb(4, 12.f); // band 4 = 1000 Hz, +12 dB
    dsp.resetState();

    auto tone1k = stereoSine(8192, 48000, 1000.0, 0.15, 1000.0, 0.15);
    auto tone100 = stereoSine(8192, 48000, 100.0, 0.15, 100.0, 0.15);

    SpectrumAnalyzer aBase(48000), aBoosted(48000);
    aBase.pushInterleaved(tone1k.data(), 8192, 2);
    const float rmsBefore1k = aBase.analyze().rmsLeft;

    dsp.processEqAndBalance(tone1k.data(), 8192);
    aBoosted.pushInterleaved(tone1k.data(), 8192, 2);
    const float rmsAfter1k = aBoosted.analyze().rmsLeft;
    // +12 dB ~= 4x linear amplitude (allow settling margin -> > 3.0x)
    QVERIFY2(rmsAfter1k > rmsBefore1k * 3.0f,
             qPrintable(QString("before=%1 after=%2").arg(rmsBefore1k).arg(rmsAfter1k)));

    dsp.resetState();
    SpectrumAnalyzer aLowBefore(48000), aLowAfter(48000);
    aLowBefore.pushInterleaved(tone100.data(), 8192, 2);
    const float rmsBefore100 = aLowBefore.analyze().rmsLeft;
    dsp.processEqAndBalance(tone100.data(), 8192);
    aLowAfter.pushInterleaved(tone100.data(), 8192, 2);
    const float rmsAfter100 = aLowAfter.analyze().rmsLeft;
    QVERIFY2(std::abs(rmsAfter100 - rmsBefore100) < 0.03f,
             qPrintable(QString("100Hz before=%1 after=%2").arg(rmsBefore100).arg(rmsAfter100)));

    // 2. Bypass returns exact unity (no EQ gain)
    dsp.setEqEnabled(false);
    auto bypassTone = stereoSine(2048, 48000, 1000.0, 0.2, 1000.0, 0.2);
    const auto orig = bypassTone;
    dsp.processEqAndBalance(bypassTone.data(), 2048);
    for (size_t i = 0; i < orig.size(); ++i)
        QVERIFY(std::abs(bypassTone[i] - orig[i]) < 1e-5f);

    // 3. Real Stereo Balance attenuates left when panned full right
    dsp.setBalance(1.0f);
    dsp.resetState();
    auto panBuf = stereoSine(2048, 48000, 440.0, 0.5, 440.0, 0.5);
    dsp.processEqAndBalance(panBuf.data(), 2048);
    float maxL = 0.f, maxR = 0.f;
    for (int f = 0; f < 2048; ++f) {
        maxL = std::max(maxL, std::abs(panBuf[size_t(f) * 2]));
        maxR = std::max(maxR, std::abs(panBuf[size_t(f) * 2 + 1]));
    }
    QVERIFY(maxL < 1e-5f);
    QVERIFY(maxR > 0.45f);

    // 4. Soft-clip safety limiter keeps hot boosted signal strictly < 1.0
    dsp.setBalance(0.f);
    dsp.setEqEnabled(true);
    dsp.setPreampDb(12.f);
    dsp.resetState();
    auto hot = stereoSine(2048, 48000, 1000.0, 0.8, 1000.0, 0.8);
    dsp.processEqAndBalance(hot.data(), 2048);
    for (float s : hot)
        QVERIFY2(std::abs(s) <= 1.0f, qPrintable(QString::number(s)));

    // 5. Master mute zeroes output cleanly
    dsp.setMuted(true);
    dsp.resetState();
    dsp.applyMasterGain(hot.data(), 2048);
    for (float s : hot)
        QCOMPARE(s, 0.f);
}

void TestQTapeDsp::demoSynthRendersAudiblePcm() {
    for (int p = 0; p < kDemoTrackCount; ++p) {
        DemoSynth a, b;
        a.setTrackPreset(p);
        b.setTrackPreset(p);
        std::vector<float> pcmA(4096 * 2, 0.f);
        std::vector<float> pcmB(4096 * 2, 0.f);
        a.renderPcm(pcmA.data(), 4096, 48000);
        b.renderPcm(pcmB.data(), 4096, 48000);
        QCOMPARE(pcmA, pcmB); // deterministic

        float peak = 0.f;
        for (float s : pcmA) {
            QVERIFY(std::isfinite(s));
            QVERIFY(std::abs(s) <= 1.0f);
            peak = std::max(peak, std::abs(s));
        }
        QVERIFY2(peak > 0.05f, qPrintable(QString("preset %1 peak=%2").arg(p).arg(peak)));
    }
}

void TestQTapeDsp::lyricsModelParsesLrcMultiTimestamps() {
    LyricsModel model;
    const QString lrc = QStringLiteral("[ti:Test Track]\n"
                                       "[offset:500]\n"
                                       "[00:02.00][00:12.00]Chorus Hook\n"
                                       "[00:06.50]Middle Verse\n");
    QVERIFY(model.loadFromLrcText(lrc, QStringLiteral("test.lrc")));
    QVERIFY(model.hasLyrics());
    QVERIFY(model.synced());
    QCOMPARE(model.rowCount(), 3);
    // Chronologically sorted with +500 ms offset applied: 2500, 7000, 12500
    QCOMPARE(model.timeAt(0), 2500);
    QCOMPARE(model.data(model.index(0), LyricsModel::TextRole).toString(),
             QStringLiteral("Chorus Hook"));
    QCOMPARE(model.timeAt(1), 7000);
    QCOMPARE(model.data(model.index(1), LyricsModel::TextRole).toString(),
             QStringLiteral("Middle Verse"));
    QCOMPARE(model.timeAt(2), 12500);

    model.updatePosition(1000);
    QCOMPARE(model.activeIndex(), -1);
    model.updatePosition(7500);
    QCOMPARE(model.activeIndex(), 1);
    model.updatePosition(15000);
    QCOMPARE(model.activeIndex(), 2);

    // Sidecar .lrc discovery beside an audio file
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(touch(dir.filePath("song.flac")));
    {
        QFile f(dir.filePath("song.lrc"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("[00:01.00]Hello from sidecar\n");
    }
    QVERIFY(model.loadForAudioFile(dir.filePath("song.flac")));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.sourceLabel(), QStringLiteral("song.lrc"));
}

void TestQTapeDsp::engineEqLyricsAndCoverArtIntegrate() {
    AudioEngine engine;
    engine.useDemo();
    QCOMPARE(engine.eqPresetName(), QStringLiteral("FLAT"));
    QVERIFY(engine.eqEnabled());
    engine.cycleEqPreset();
    QCOMPARE(engine.eqPresetName(), QStringLiteral("ROCK"));
    engine.setEqBandGain(0, 8.0);
    QCOMPARE(engine.eqPresetName(), QStringLiteral("CUSTOM"));
    QCOMPARE(engine.eqBandGains().at(0).toDouble(), 8.0);
    engine.resetEq();
    QCOMPARE(engine.eqPresetName(), QStringLiteral("FLAT"));

    // Track 0 has demo synced lyrics and cover art (when QmlTui::Image is enabled)
    QVERIFY(engine.lyrics()->hasLyrics());
    QVERIFY(engine.lyrics()->synced());
    if (AudioEngine::imageSupportAvailable()) QVERIFY(engine.hasCoverArt());
}

void TestQTapeDsp::waveformScannerRapidCancelAndTrackSwitch() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString trackA = dir.filePath(QStringLiteral("track_a.mp3"));
    const QString trackB = dir.filePath(QStringLiteral("track_b.mp3"));
    const QString corrupt = dir.filePath(QStringLiteral("corrupt.mp3"));
    QVERIFY(writeDecodableSilentMp3(trackA, 200));
    QVERIFY(writeDecodableSilentMp3(trackB, 200));
    {
        QFile f(corrupt);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not valid mp3 audio data");
    }

    // 1. Rapid scan/cancel/destroy while QAudioDecoder is active must never SIGSEGV.
    {
        WaveformScanner scanner;
        for (int i = 0; i < 6; ++i) {
            scanner.scan(QUrl::fromLocalFile(trackA));
            QTest::qWait(5);
            scanner.scan(QUrl::fromLocalFile(trackB));
            scanner.cancel();
            scanner.scan(QUrl::fromLocalFile(corrupt));
            QTest::qWait(5);
            scanner.scan(QUrl::fromLocalFile(trackA));
        }
        // Destroy scanner while an active MP3 scan is still running.
    }
    QTest::qWait(40);

    // 2. Rapid track changes and teardown on AudioEngine with real local MP3 files.
    if (!AudioEngine::multimediaAvailable()) return;

    const bool hadSilent = qEnvironmentVariableIsSet("QTAPE_SILENT_SINK");
    const QByteArray prevSilent = qgetenv("QTAPE_SILENT_SINK");
    qputenv("QTAPE_SILENT_SINK", "1");

    {
        AudioEngine engine;
        engine.loadPlaylist({trackA, trackB, corrupt});
        QCOMPARE(engine.source(), AudioEngine::Source::File);
        QCOMPARE(engine.playlistCount(), 3);
        QCOMPARE(engine.currentPlaylistIndex(), 0);

        QTest::qWait(20);
        engine.nextTrack();
        QCOMPARE(engine.currentPlaylistIndex(), 1);
        QVERIFY(engine.errorText().isEmpty());

        QTest::qWait(20);
        engine.previousTrack();
        QCOMPARE(engine.currentPlaylistIndex(), 0);

        // Switch onto a corrupt file, then manually switch back to track 1 before auto-skip fires.
        engine.playTrackAt(2);
        QTest::qWait(30);
        engine.playTrackAt(1);
        QCOMPARE(engine.currentPlaylistIndex(), 1);
        QVERIFY(engine.errorText().isEmpty());

        // Rapid switching right before destruction (mirrors exit-during-scan crash).
        engine.nextTrack();
        engine.playTrackAt(0);
    }
    QTest::qWait(40);

    if (hadSilent)
        qputenv("QTAPE_SILENT_SINK", prevSilent);
    else
        qunsetenv("QTAPE_SILENT_SINK");
}

void TestQTapeDsp::playlistSkipsAppleDoubleAndMacOsx() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString root = dir.filePath(QStringLiteral("Music"));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/Album/__MACOSX")));
    QVERIFY(QDir().mkpath(root + QStringLiteral("/.Trash")));
    QVERIFY(touch(root + QStringLiteral("/Album/Track01.mp3")));
    QVERIFY(touch(root + QStringLiteral("/Album/Track02.flac")));
    QVERIFY(touch(root + QStringLiteral("/Album/__MACOSX/._Track01.mp3")));
    QVERIFY(touch(root + QStringLiteral("/Album/__MACOSX/Track01.mp3")));
    QVERIFY(touch(root + QStringLiteral("/Album/.hidden.mp3")));
    QVERIFY(touch(root + QStringLiteral("/.Trash/deleted.mp3")));

    const PlaylistScan scan = collectPlaylist({root});
    QCOMPARE(scan.entries.size(), 2);
    QCOMPARE(QFileInfo(scan.entries[0].toLocalFile()).fileName(), QStringLiteral("Track01.mp3"));
    QCOMPARE(QFileInfo(scan.entries[1].toLocalFile()).fileName(), QStringLiteral("Track02.flac"));

    // An explicitly passed dot-prefixed root directory still loads normal tracks inside it.
    const QString hiddenRoot = dir.filePath(QStringLiteral(".local_music"));
    QVERIFY(QDir().mkpath(hiddenRoot));
    QVERIFY(touch(hiddenRoot + QStringLiteral("/Song.mp3")));
    const PlaylistScan hiddenScan = collectPlaylist({hiddenRoot});
    QCOMPARE(hiddenScan.entries.size(), 1);
    QCOMPARE(QFileInfo(hiddenScan.entries[0].toLocalFile()).fileName(), QStringLiteral("Song.mp3"));

    // FileBrowserModel hides __MACOSX and dot-prefixed entries by default.
    FileBrowserModel browser;
    browser.setCurrentPath(root + QStringLiteral("/Album"));
    QStringList names;
    for (int r = 0; r < browser.rowCount(); ++r)
        names << browser.data(browser.index(r), FileBrowserModel::NameRole).toString();
    QVERIFY(names.contains(QStringLiteral("Track01.mp3")));
    QVERIFY(names.contains(QStringLiteral("Track02.flac")));
    QVERIFY(!names.contains(QStringLiteral("__MACOSX/")));
    QVERIFY(!names.contains(QStringLiteral(".hidden.mp3")));
}

void TestQTapeDsp::vectorscopeRadialGradientAndCircle() {
    qmltui::Canvas canvas;
    canvas.setRenderMode(qmltui::Canvas::RenderMode::Braille);
    canvas.setWidth(40);
    canvas.setHeight(20); // 80x80 Braille dots -> cx=39.5, cy=39.5, radius=33.6
    canvas.setColor(qmltui::Color("white"));

    auto* xy = new VectorscopeTrace(&canvas);
    xy->setParentItem(&canvas);
    xy->setInnerColor(QStringLiteral("#0000ff"));
    xy->setMidColor(QStringLiteral("#00ff00"));
    xy->setOuterColor(QStringLiteral("#ff0000"));
    xy->setGridColor(QStringLiteral("ansi:brightblack"));

    const double cx = (canvas.pixelWidth() - 1) * 0.5;
    const double cy = (canvas.pixelHeight() - 1) * 0.5;
    const double radius = 0.42 * std::min(canvas.pixelWidth(), canvas.pixelHeight());

    // 1. Continuous outer reference circle draws at off-axis r=1.0 when showCircle is enabled,
    //    while the interior between center and rim stays cleanly open (no interior cross-lines).
    const double testAngle = kPi / 8.0; // 22.5 deg
    const int ringCellX = int(std::lround(cx + std::cos(testAngle) * radius)) / 2;
    const int ringCellY = int(std::lround(cy + std::sin(testAngle) * radius)) / 4;
    const int midAxisCellX = int(std::lround(cx + 0.5 * radius)) / 2;
    const int midAxisCellY = int(std::lround(cy)) / 4;

    auto isPainted = [](const qmltui::TextGridBuffer& b, int x, int y) {
        const QByteArray ch = b.cellAt(x, y).character().toByteArray();
        return !ch.isEmpty() && ch != QByteArray(" ");
    };
    auto anyCellPaintedAround = [&](const qmltui::TextGridBuffer& b, int cxCell, int cyCell) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (isPainted(b, cxCell + dx, cyCell + dy)) return true;
        return false;
    };

    qmltui::TextGridBuffer buf;
    xy->setShowCircle(false);
    paintedColumns(canvas, buf);
    QVERIFY(!anyCellPaintedAround(buf, ringCellX, ringCellY));

    xy->setShowCircle(true);
    paintedColumns(canvas, buf);
    QVERIFY(anyCellPaintedAround(buf, ringCellX, ringCellY));
    QVERIFY(!isPainted(buf, midAxisCellX, midAxisCellY));

    // 2. Radial gradient: center (blue) -> mid ring (green) -> outer rim (red)
    //    verified with a stereo sweep containing quiet, mid, and full-scale samples.
    xy->setDepth(1);
    QList<double> sweepL(64), sweepR(64);
    for (int i = 0; i < 64; ++i) {
        // Sweep radially along the left horizontal axis (side = -mag, mid = 0): L = +a, R = -a
        const double a = (double(i) / 63.0) * 0.68; // mag = sqrt(2) * a -> 0 .. 0.96
        sweepL[i] = a;
        sweepR[i] = -a;
    }
    xy->setLeftSamples(sweepL);
    xy->setRightSamples(sweepR);
    paintedColumns(canvas, buf);

    auto rgbOf = [&](int px, int py) {
        return qmltui::Color::toArgb(buf.cellAt(px / 2, py / 4).fgColor);
    };
    const uint32_t centerRgb = rgbOf(int(std::lround(cx - 0.04 * radius)), int(std::lround(cy)));
    const uint32_t midRgb = rgbOf(int(std::lround(cx - 0.52 * radius)), int(std::lround(cy)));
    const uint32_t outerRgb = rgbOf(int(std::lround(cx - 0.95 * radius)), int(std::lround(cy)));

    QVERIFY2((centerRgb & 0xFFu) > 190 && ((centerRgb >> 16) & 0xFFu) < 45,
             qPrintable(QString::number(centerRgb, 16)));
    QVERIFY2(((midRgb >> 8) & 0xFFu) > 190 && ((midRgb >> 16) & 0xFFu) < 60 &&
                 (midRgb & 0xFFu) < 60,
             qPrintable(QString::number(midRgb, 16)));
    QVERIFY2(((outerRgb >> 16) & 0xFFu) > 220 && ((outerRgb >> 8) & 0xFFu) < 40 &&
                 (outerRgb & 0xFFu) < 40,
             qPrintable(QString::number(outerRgb, 16)));

    // 3. Anti-blob crispness: a dense 512-sample stereo wave must NOT saturate into solid ⣿ bricks.
    QList<double> denseL(kScopePoints), denseR(kScopePoints);
    for (int i = 0; i < kScopePoints; ++i) {
        denseL[i] = 0.65 * std::sin(2.0 * kPi * 7.0 * i / kScopePoints);
        denseR[i] = 0.65 * std::sin(2.0 * kPi * 7.0 * i / kScopePoints + 0.9);
    }
    xy->setDepth(4);
    for (int f = 0; f < 4; ++f) {
        xy->setLeftSamples(denseL);
        xy->setRightSamples(denseR);
    }
    paintedColumns(canvas, buf);
    int paintedCells = 0;
    int fullBrickCells = 0;
    const QByteArray fullBraille = QStringLiteral("⣿").toUtf8();
    for (int y = 0; y < canvas.height(); ++y) {
        for (int x = 0; x < canvas.width(); ++x) {
            const QByteArray ch = buf.cellAt(x, y).character().toByteArray();
            if (!ch.isEmpty() && ch != QByteArray(" ")) {
                ++paintedCells;
                if (ch == fullBraille) ++fullBrickCells;
            }
        }
    }
    QVERIFY(paintedCells > 30);
    QVERIFY2(fullBrickCells * 100 < paintedCells * 15,
             qPrintable(QString("fullBricks=%1 painted=%2").arg(fullBrickCells).arg(paintedCells)));

    // 4. Older persistence dots stay dimmer than the newest frame while preserving radial hue.
    auto* xyTrail = new VectorscopeTrace(&canvas);
    xyTrail->setParentItem(&canvas);
    xyTrail->setInnerColor(QStringLiteral("#0000ff"));
    xyTrail->setMidColor(QStringLiteral("#00ff00"));
    xyTrail->setOuterColor(QStringLiteral("#ff0000"));
    xyTrail->setGridColor(QStringLiteral("ansi:brightblack"));
    xyTrail->setDepth(4);
    xy->setVisible(false);

    QList<double> rightRimL(16, -0.68);
    QList<double> rightRimR(16, 0.68); // side = +0.96, mid = 0
    xyTrail->setLeftSamples(rightRimL);
    xyTrail->setRightSamples(rightRimR);
    QList<double> quiet(16, 0.03);
    xyTrail->setLeftSamples(quiet);
    xyTrail->setRightSamples(quiet);
    xyTrail->setLeftSamples(quiet);
    xyTrail->setRightSamples(quiet);
    paintedColumns(canvas, buf);

    const uint32_t trailRgb = rgbOf(int(std::lround(cx + 0.96 * radius)), int(std::lround(cy)));
    const int tr = int((trailRgb >> 16) & 0xFFu);
    const int tg = int((trailRgb >> 8) & 0xFFu);
    const int tb = int(trailRgb & 0xFFu);
    QVERIFY2(tr >= 60 && tr <= 215 && tr > tg * 3 && tr > tb * 3,
             qPrintable(QString("trailRgb=#%1").arg(trailRgb, 8, 16, QLatin1Char('0'))));
}

QTEST_GUILESS_MAIN(TestQTapeDsp)
#include "qtape_dsp.moc"
