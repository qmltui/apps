#pragma once

#include "DemoSynth.h"
#include "DspProcessor.h"
#include "LyricsModel.h"
#include "PcmAudioSink.h"
#include "Playlist.h"
#include "SpectrumAnalyzer.h"
#include "TagReader.h"
#include "WaveformScanner.h"

#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVector>

#if QTAPE_HAVE_IMAGE
#include <QImage>
#endif

#include <array>
#include <vector>

#if QTAPE_HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioFormat>
#include <QMediaPlayer>
class QAudioBuffer;
class QAudioBufferOutput;
class QAudioSource;
class QIODevice;
#endif

// Central engine for qtape: plays local/stream media files (routed through
// DspProcessor -> PcmAudioSink + SpectrumAnalyzer), captures live audio input
// (loopback/microphone monitor), or synthesizes audible procedural synthwave &
// focus noise. Owns transport, shuffle bag/history, play-next queue, A-B loop,
// 10-band graphic EQ, true stereo balance, studio metering, lyrics, cover art,
// and background metadata/waveform scanning.
class AudioEngine : public QObject {
    Q_OBJECT
    QML_ELEMENT

public:
    enum class Source { Idle, Demo, File, Monitor };
    Q_ENUM(Source)

    enum class RepeatMode { Off, All, One };
    Q_ENUM(RepeatMode)

    enum class SortKey { Title, Artist, Path, Duration };
    Q_ENUM(SortKey)

    Q_PROPERTY(Source source READ source NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool stopped READ stopped NOTIFY playingChanged)
    Q_PROPERTY(bool multimediaAvailable READ multimediaAvailable CONSTANT)
    Q_PROPERTY(bool imageSupportAvailable READ imageSupportAvailable CONSTANT)
    Q_PROPERTY(int bandCount READ bandCount CONSTANT)
    Q_PROPERTY(QStringList bandLabels READ bandLabels CONSTANT)

    // Live Analysis & Studio Metering (notified together once per 33 ms tick)
    Q_PROPERTY(QVariantList bandLevels READ bandLevels NOTIFY levelsChanged)
    Q_PROPERTY(QVariantList peakLevels READ peakLevels NOTIFY levelsChanged)
    Q_PROPERTY(qreal vuLeft READ vuLeft NOTIFY levelsChanged)
    Q_PROPERTY(qreal vuRight READ vuRight NOTIFY levelsChanged)
    Q_PROPERTY(qreal peakLeft READ peakLeft NOTIFY levelsChanged)
    Q_PROPERTY(qreal peakRight READ peakRight NOTIFY levelsChanged)
    Q_PROPERTY(bool clippedLeft READ clippedLeft NOTIFY levelsChanged)
    Q_PROPERTY(bool clippedRight READ clippedRight NOTIFY levelsChanged)
    Q_PROPERTY(qreal momentaryLufs READ momentaryLufs NOTIFY levelsChanged)
    Q_PROPERTY(qreal shortTermLufs READ shortTermLufs NOTIFY levelsChanged)
    Q_PROPERTY(qreal bassEnergy READ bassEnergy NOTIFY levelsChanged)
    Q_PROPERTY(qreal beatPulse READ beatPulse NOTIFY levelsChanged)
    Q_PROPERTY(QList<double> waveformLeft READ waveformLeft NOTIFY levelsChanged)
    Q_PROPERTY(QList<double> waveformRight READ waveformRight NOTIFY levelsChanged)
    Q_PROPERTY(QList<double> waveformMono READ waveformMono NOTIFY levelsChanged)
    Q_PROPERTY(qreal correlation READ correlation NOTIFY levelsChanged)
    Q_PROPERTY(bool scopeTriggered READ scopeTriggered NOTIFY levelsChanged)

    // Oscilloscope Instrument Controls
    Q_PROPERTY(
        qreal scopeLowPassHz READ scopeLowPassHz WRITE setScopeLowPassHz NOTIFY scopeControlChanged)
    Q_PROPERTY(QString scopeLowPassLabel READ scopeLowPassLabel NOTIFY scopeControlChanged)
    Q_PROPERTY(QString scopeTimebaseLabel READ scopeTimebaseLabel NOTIFY scopeControlChanged)
    Q_PROPERTY(bool scopeFrozen READ scopeFrozen WRITE setScopeFrozen NOTIFY scopeControlChanged)
    Q_PROPERTY(bool scopeMidSide READ scopeMidSide WRITE setScopeMidSide NOTIFY scopeControlChanged)

    // 10-Band Real-Time PCM Graphic Equalizer
    Q_PROPERTY(bool eqEnabled READ eqEnabled WRITE setEqEnabled NOTIFY eqChanged)
    Q_PROPERTY(qreal eqPreampDb READ eqPreampDb WRITE setEqPreampDb NOTIFY eqChanged)
    Q_PROPERTY(QVariantList eqBandGains READ eqBandGains NOTIFY eqChanged)
    Q_PROPERTY(QStringList eqBandLabels READ eqBandLabels CONSTANT)
    Q_PROPERTY(int eqPresetIndex READ eqPresetIndex NOTIFY eqChanged)
    Q_PROPERTY(QString eqPresetName READ eqPresetName NOTIFY eqChanged)

    // Lyrics & Album Cover Art
    Q_PROPERTY(LyricsModel* lyrics READ lyrics CONSTANT)
    Q_PROPERTY(bool hasCoverArt READ hasCoverArt NOTIFY coverArtChanged)
    Q_PROPERTY(QString coverArtSourceLabel READ coverArtSourceLabel NOTIFY coverArtChanged)
#if QTAPE_HAVE_IMAGE
    Q_PROPERTY(QImage coverArtImage READ coverArtImage NOTIFY coverArtChanged)
#endif

    // Live Monitor Input Devices
    Q_PROPERTY(
        QStringList audioInputDeviceNames READ audioInputDeviceNames NOTIFY audioDevicesChanged)
    Q_PROPERTY(QString activeInputDeviceName READ activeInputDeviceName NOTIFY sourceChanged)

    // Transport, A-B Loop, Waveform Overview & Telemetry
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(qint64 displayPosition READ displayPosition NOTIFY positionChanged)
    Q_PROPERTY(qint64 displayDuration READ displayDuration NOTIFY durationChanged)
    Q_PROPERTY(bool seekable READ seekable NOTIFY durationChanged)
    Q_PROPERTY(bool liveStream READ liveStream NOTIFY durationChanged)
    Q_PROPERTY(qint64 loopStartMs READ loopStartMs NOTIFY abLoopChanged)
    Q_PROPERTY(qint64 loopEndMs READ loopEndMs NOTIFY abLoopChanged)
    Q_PROPERTY(bool abLoopActive READ abLoopActive NOTIFY abLoopChanged)
    Q_PROPERTY(QList<double> trackWaveform READ trackWaveform NOTIFY trackWaveformChanged)
    Q_PROPERTY(qreal volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
    Q_PROPERTY(qreal balance READ balance WRITE setBalance NOTIFY balanceChanged)
    Q_PROPERTY(
        qreal playbackRate READ playbackRate WRITE setPlaybackRate NOTIFY playbackRateChanged)
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY playbackModeChanged)
    Q_PROPERTY(bool repeat READ repeat WRITE setRepeat NOTIFY playbackModeChanged)
    Q_PROPERTY(RepeatMode repeatMode READ repeatMode WRITE setRepeatMode NOTIFY playbackModeChanged)
    Q_PROPERTY(QString repeatModeLabel READ repeatModeLabel NOTIFY playbackModeChanged)
    Q_PROPERTY(int bitrateKbps READ bitrateKbps NOTIFY trackChanged)
    Q_PROPERTY(int sampleRateKhz READ sampleRateKhz NOTIFY trackChanged)
    Q_PROPERTY(int bitDepth READ bitDepth NOTIFY trackChanged)
    Q_PROPERTY(QString codec READ codec NOTIFY trackChanged)
    Q_PROPERTY(bool stereo READ stereo NOTIFY trackChanged)

    // Track & Playlist
    Q_PROPERTY(int trackIndex READ trackIndex NOTIFY trackChanged)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY trackChanged)
    Q_PROPERTY(int currentPlaylistIndex READ currentPlaylistIndex NOTIFY playlistChanged)
    Q_PROPERTY(int playlistCount READ playlistCount NOTIFY playlistChanged)
    Q_PROPERTY(int queueCount READ queueCount NOTIFY playlistChanged)
    Q_PROPERTY(int selectedTrackIndex READ selectedTrackIndex WRITE setSelectedTrackIndex NOTIFY
                   selectedTrackChanged)
    Q_PROPERTY(QVariantList playlistModel READ playlistModel NOTIFY playlistChanged)
    Q_PROPERTY(QString totalDurationText READ totalDurationText NOTIFY playlistChanged)
    Q_PROPERTY(QString title READ title NOTIFY trackChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY trackChanged)
    Q_PROPERTY(QString album READ album NOTIFY trackChanged)
    Q_PROPERTY(QString marqueeString READ marqueeString NOTIFY trackChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY statusChanged)

    explicit AudioEngine(QObject* parent = nullptr);
    ~AudioEngine() override;

    Source source() const { return m_source; }
    QString sourceName() const;
    bool playing() const { return m_playing; }
    bool stopped() const { return m_stopped; }
    static bool multimediaAvailable() { return QTAPE_HAVE_MULTIMEDIA != 0; }
    static bool imageSupportAvailable() { return QTAPE_HAVE_IMAGE != 0; }
    static int bandCount() { return cyber::kBandCount; }
    static QStringList bandLabels() { return cyber::SpectrumAnalyzer::bandLabels(); }

    QVariantList bandLevels() const { return m_bandLevels; }
    QVariantList peakLevels() const { return m_peakLevels; }
    qreal vuLeft() const { return m_vuLeft; }
    qreal vuRight() const { return m_vuRight; }
    qreal peakLeft() const { return m_peakLeft; }
    qreal peakRight() const { return m_peakRight; }
    bool clippedLeft() const { return m_clippedLeft; }
    bool clippedRight() const { return m_clippedRight; }
    qreal momentaryLufs() const { return m_momentaryLufs; }
    qreal shortTermLufs() const { return m_shortTermLufs; }
    qreal bassEnergy() const { return m_bassEnergy; }
    QList<double> waveformMono() const { return m_waveformMono; }
    qreal correlation() const { return m_correlation; }
    bool scopeTriggered() const { return m_scopeTriggered; }
    qreal beatPulse() const { return m_beatPulse; }
    QList<double> waveformLeft() const { return m_waveformLeft; }
    QList<double> waveformRight() const { return m_waveformRight; }

    qreal scopeLowPassHz() const { return m_analyzer.scopeLowPassHz(); }
    void setScopeLowPassHz(qreal cutoffHz);
    QString scopeLowPassLabel() const;
    QString scopeTimebaseLabel() const;
    bool scopeFrozen() const { return m_scopeFrozen; }
    void setScopeFrozen(bool frozen);
    bool scopeMidSide() const { return m_analyzer.scopeMidSide(); }
    void setScopeMidSide(bool midSide);

    bool eqEnabled() const { return m_dsp.eqEnabled(); }
    void setEqEnabled(bool enabled);
    qreal eqPreampDb() const { return m_dsp.preampDb(); }
    void setEqPreampDb(qreal db);
    QVariantList eqBandGains() const;
    static QStringList eqBandLabels() { return cyber::DspProcessor::bandLabels(); }
    int eqPresetIndex() const { return m_dsp.presetIndex(); }
    QString eqPresetName() const { return m_dsp.presetName(); }

    LyricsModel* lyrics() const { return m_lyrics; }
    bool hasCoverArt() const { return m_hasCoverArt; }
    QString coverArtSourceLabel() const { return m_coverArtSourceLabel; }
#if QTAPE_HAVE_IMAGE
    QImage coverArtImage() const { return m_coverArtImage; }
#endif

    QStringList audioInputDeviceNames() const { return m_inputDeviceNames; }
    QString activeInputDeviceName() const { return m_activeInputDeviceName; }

    qint64 position() const { return m_position; }
    qint64 duration() const { return m_duration; }
    qint64 displayPosition() const;
    qint64 displayDuration() const;
    bool seekable() const { return m_seekable; }
    bool liveStream() const;
    qint64 loopStartMs() const { return m_loopStartMs; }
    qint64 loopEndMs() const { return m_loopEndMs; }
    bool abLoopActive() const { return m_loopStartMs >= 0 && m_loopEndMs > m_loopStartMs; }
    QList<double> trackWaveform() const { return m_trackWaveform; }
    qreal volume() const { return m_volume; }
    void setVolume(qreal volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);
    qreal balance() const { return m_balance; }
    void setBalance(qreal balance);
    qreal playbackRate() const { return m_playbackRate; }
    void setPlaybackRate(qreal rate);
    bool shuffle() const { return m_shuffle; }
    void setShuffle(bool shuffle);
    bool repeat() const { return m_repeatMode != RepeatMode::Off; }
    void setRepeat(bool repeat);
    RepeatMode repeatMode() const { return m_repeatMode; }
    void setRepeatMode(RepeatMode mode);
    QString repeatModeLabel() const;
    int bitrateKbps() const { return m_bitrateKbps; }
    int sampleRateKhz() const { return std::max(1, m_analyzer.sampleRate() / 1000); }
    int bitDepth() const { return m_bitDepth; }
    QString codec() const { return m_codec; }
    bool stereo() const { return m_stereo; }

    int trackIndex() const { return m_trackIndex; }
    int trackCount() const { return int(m_tracks.size()); }
    int currentPlaylistIndex() const;
    int playlistCount() const { return int(m_playlistModel.size()); }
    int queueCount() const { return int(m_playQueue.size()); }
    int selectedTrackIndex() const { return m_selectedTrackIndex; }
    void setSelectedTrackIndex(int index);
    QVariantList playlistModel() const { return m_playlistModel; }
    QString totalDurationText() const { return m_totalDurationText; }
    QString title() const { return m_title; }
    QString artist() const { return m_artist; }
    QString album() const { return m_album; }
    QString marqueeString() const;
    QString statusText() const { return m_statusText; }
    QString errorText() const { return m_errorText; }

    // Core & Transport Invokables
    Q_INVOKABLE void loadPlaylist(const QStringList& inputs);
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void togglePlayback();
    Q_INVOKABLE void toggleMute() { setMuted(!m_muted); }
    Q_INVOKABLE void seek(qint64 deltaMs);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void adjustVolume(qreal delta);
    Q_INVOKABLE void adjustBalance(qreal delta);
    Q_INVOKABLE void adjustPlaybackRate(qreal delta);
    Q_INVOKABLE void resetPlaybackRate() { setPlaybackRate(1.0); }
    Q_INVOKABLE void useDemo();
    Q_INVOKABLE void useFile();
    Q_INVOKABLE void refreshAudioDevices();
    Q_INVOKABLE void useMonitor(int deviceIndex = -1);
    Q_INVOKABLE void useMonitorByName(const QString& substring);
    Q_INVOKABLE void cycleMonitorDevice();

    // 10-Band EQ Invokables
    Q_INVOKABLE void toggleEq() { setEqEnabled(!eqEnabled()); }
    Q_INVOKABLE void setEqBandGain(int band, qreal db);
    Q_INVOKABLE void adjustEqBandGain(int band, qreal deltaDb);
    Q_INVOKABLE void adjustEqPreamp(qreal deltaDb);
    Q_INVOKABLE void applyEqPreset(int index);
    Q_INVOKABLE void cycleEqPreset();
    Q_INVOKABLE void resetEq();
    Q_INVOKABLE void loadEqGains(const QVariantList& gains);

    // Studio Oscilloscope, Metering & A-B Loop Invokables
    Q_INVOKABLE void stepScopeLowPass(int direction);
    Q_INVOKABLE void stepScopeTimebase(int direction);
    Q_INVOKABLE void toggleScopeFreeze() { setScopeFrozen(!m_scopeFrozen); }
    Q_INVOKABLE void toggleScopeMidSide() { setScopeMidSide(!scopeMidSide()); }
    Q_INVOKABLE void clearClip();
    Q_INVOKABLE void setLoopPointA();
    Q_INVOKABLE void setLoopPointB();
    Q_INVOKABLE void clearAbLoop();
    Q_INVOKABLE static QString formatTime(qint64 ms);

    // Playlist, Queue, Search & Persistence Invokables
    Q_INVOKABLE void nextTrack();
    Q_INVOKABLE void previousTrack();
    Q_INVOKABLE void seekTrack(qint64 deltaMs);
    Q_INVOKABLE void seekToMs(qint64 positionMs);
    Q_INVOKABLE void seekToRatio(qreal ratio);
    Q_INVOKABLE void toggleShuffle() { setShuffle(!m_shuffle); }
    Q_INVOKABLE void toggleRepeat() { setRepeat(!repeat()); }
    Q_INVOKABLE void cycleRepeatMode();
    Q_INVOKABLE void playTrackAt(int index);
    Q_INVOKABLE void playSelectedTrack();
    Q_INVOKABLE void enqueueTrackAt(int index);
    Q_INVOKABLE void enqueueSelectedTrack();
    Q_INVOKABLE void clearQueue();
    Q_INVOKABLE bool moveTrack(int fromIndex, int toIndex);
    Q_INVOKABLE bool moveSelectedTrack(int delta);
    Q_INVOKABLE void sortPlaylist(int sortKey);
    Q_INVOKABLE void moveSelection(int delta);
    Q_INVOKABLE void removeTrackAt(int index);
    Q_INVOKABLE void removeSelectedTrack();
    Q_INVOKABLE void clearPlaylist();
    Q_INVOKABLE void appendPlaylistInputs(const QStringList& inputs);
    Q_INVOKABLE void loadDemoAlbum();
    Q_INVOKABLE QVariantList searchPlaylist(const QString& query) const;
    Q_INVOKABLE bool savePlaylistToFile(const QString& path);
    Q_INVOKABLE QStringList playlistPaths() const;

signals:
    void sourceChanged();
    void playingChanged();
    void levelsChanged();
    void scopeControlChanged();
    void eqChanged();
    void coverArtChanged();
    void audioDevicesChanged();
    void positionChanged();
    void durationChanged();
    void abLoopChanged();
    void trackWaveformChanged();
    void volumeChanged();
    void balanceChanged();
    void playbackRateChanged();
    void playbackModeChanged();
    void trackChanged();
    void playlistChanged();
    void selectedTrackChanged();
    void statusChanged();

private:
    struct TrackEntry {
        QUrl url;
        QString titleHint;
        QString artistHint;
        qint64 durationHintMs = 0;
        cyber::TrackMeta meta;
        bool isRemote = false;

        QString effectiveTitle() const;
        QString effectiveArtist() const;
        qint64 effectiveDurationMs() const;
    };

    void tick();
    void setPlaying(bool playing);
    void setSource(Source source);
    void setStatus(const QString& status);
    void setError(const QString& error);
    void clearError();
    void resetLevels();
    void updateMonoAndCorrelation();
    void stopSources();
    void stopMonitor();
    void loadTrack(int index, bool recordHistory = false);
    void loadDemoTrack(int presetIndex, bool recordHistory = false);
    void loadCoverArtForFile(const QString& localPath, const cyber::TrackMeta& meta);
    void loadDemoCoverArt(int presetIndex);
    void clearCoverArt();
    void rebuildPlaylistModel();
    void setPosition(qint64 position);
    void setDuration(qint64 duration, bool seekable);
    void setTrackWaveform(const QList<double>& env);
    void checkAbLoop();
    void startBackgroundMetadataScan(int startIndex);
    void syncDspGainControls();
    int activeItemCount() const;
    int drawNextShuffleIndex(int count, int current);
    void refillShuffleBag(int count, int exclude);
    void pushHistory(int index);

    cyber::SpectrumAnalyzer m_analyzer;
    cyber::DspProcessor m_dsp;
    cyber::PcmAudioSink m_pcmSink;
    cyber::DemoSynth m_synth;
    cyber::WaveformScanner m_waveformScanner;
    LyricsModel* m_lyrics = nullptr;
    QTimer m_timer;

    Source m_source = Source::Idle;
    bool m_playing = false;
    bool m_stopped = true;

    std::array<float, cyber::kBandCount> m_levels{};
    std::array<float, cyber::kBandCount> m_peaks{};
    std::array<float, cyber::kScopePoints> m_scopeLeft{};
    std::array<float, cyber::kScopePoints> m_scopeRight{};
    float m_vuLeft = 0.f;
    float m_vuRight = 0.f;
    float m_peakLeft = 0.f;
    float m_peakRight = 0.f;
    bool m_clippedLeft = false;
    bool m_clippedRight = false;
    float m_momentaryLufs = cyber::kLufsFloor;
    float m_shortTermLufs = cyber::kLufsFloor;
    float m_bassEnergy = 0.f;
    float m_beatPulse = 0.f;
    bool m_scopeTriggered = false;
    bool m_scopeFrozen = false;
    QVariantList m_bandLevels;
    QVariantList m_peakLevels;
    QList<double> m_waveformLeft;
    QList<double> m_waveformRight;
    QList<double> m_waveformMono;
    QList<double> m_trackWaveform;
    float m_correlation = 1.f;

    // Cover Art
    bool m_hasCoverArt = false;
    QString m_coverArtSourceLabel;
#if QTAPE_HAVE_IMAGE
    QImage m_coverArtImage;
#endif

    // A-B Loop
    qint64 m_loopStartMs = -1;
    qint64 m_loopEndMs = -1;

    // Monitor Devices
    QStringList m_inputDeviceNames;
    QString m_activeInputDeviceName;
    int m_monitorDeviceIndex = -1;

    // Playlist, Queue, Shuffle Bag & Metadata
    QVector<TrackEntry> m_tracks;
    QVector<int> m_playQueue;
    QVector<int> m_shuffleBag;
    QVector<int> m_playHistory;
    quint64 m_scanGeneration = 0;
    quint64 m_trackGeneration = 0;
    int m_trackIndex = -1;
    int m_demoTrackIndex = 0;
    int m_demoTrackCount = cyber::kDemoTrackCount;
    int m_selectedTrackIndex = 0;
    int m_failedInARow = 0;
    uint32_t m_shuffleSeed = 0x9E3779B9u;
    QVariantList m_playlistModel;
    QString m_totalDurationText = QStringLiteral("00:00");
    QString m_title;
    QString m_artist;
    QString m_album;
    QString m_codec;
    int m_bitDepth = 0;
    QString m_statusText;
    QString m_errorText;
    qint64 m_position = 0;
    qint64 m_duration = 0;
    qint64 m_demoPositionMs = 0;
    qint64 m_demoDurationMs = 165000;
    bool m_seekable = false;
    qreal m_volume = 0.8;
    bool m_muted = false;
    qreal m_balance = 0.0;
    qreal m_playbackRate = 1.0;
    bool m_shuffle = false;
    RepeatMode m_repeatMode = RepeatMode::All;
    int m_bitrateKbps = 320;
    bool m_stereo = true;

#if QTAPE_HAVE_MULTIMEDIA
    void ensurePlayer();
    void ingestBuffer(const QAudioBuffer& buffer);
    void onMediaStatus(QMediaPlayer::MediaStatus status);
    void onPlayerError(QMediaPlayer::Error error, const QString& message);
    void onMetaData();
    void readMonitorDevice();

    QMediaPlayer* m_player = nullptr;
    QAudioBufferOutput* m_bufferOutput = nullptr;
    QList<QAudioDevice> m_inputDevices;
    QAudioSource* m_monitorSource = nullptr;
    QIODevice* m_monitorIo = nullptr;
    QAudioFormat m_monitorFormat;
    std::vector<float> m_convert;
    int m_buffersForTrack = 0;
#endif

    void enqueuePcm(const float* interleavedStereo, int frames);
    std::vector<float> m_pending;
    std::vector<float> m_demoPcm;
    size_t m_pendingRead = 0;
    int m_staleTicks = 0;
    std::array<float, cyber::kBandCount> m_lastTargets{};
    float m_lastVuLeft = 0.f;
    float m_lastVuRight = 0.f;
    float m_lastPeakLeft = 0.f;
    float m_lastPeakRight = 0.f;
    float m_lastMomLufs = cyber::kLufsFloor;
    float m_lastShortLufs = cyber::kLufsFloor;
};
