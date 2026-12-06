#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>

#if QTAPE_HAVE_MULTIMEDIA
#include <QAudioDecoder>
#endif

namespace cyber {

constexpr int kWaveformBins = 256;

// Computes a 256-bin normalized amplitude envelope (0..1) for a local audio
// file so MainDeck can render a full-track Braille waveform scrub bar.
// Uses a direct PCM pass for WAV files and an asynchronous QAudioDecoder for
// compressed formats, with an in-memory LRU cache of the most recent tracks.
class WaveformScanner : public QObject {
    Q_OBJECT

public:
    explicit WaveformScanner(QObject* parent = nullptr);
    ~WaveformScanner() override;

    // Starts scanning url (or immediately emits envelopeReady() on cache hit).
    void scan(const QUrl& url, qint64 knownDurationMs = 0);
    void cancel();

    // Direct pure-C++ WAV scanner (also exposed for unit tests).
    static QList<double> scanWavDirect(const QString& localPath, int bins = kWaveformBins);

signals:
    void envelopeReady(const QUrl& url, const QList<double>& envelope);

private:
    void cacheAndEmit(const QUrl& url, const QList<double>& envelope);

    static constexpr int kMaxCacheEntries = 32;
    QHash<QString, QList<double>> m_cache;
    QStringList m_cacheOrder;
    QUrl m_activeUrl;
    quint64 m_generation = 0;

#if QTAPE_HAVE_MULTIMEDIA
    void startDecoderScan(const QUrl& url, qint64 knownDurationMs);
    void onBufferReady();
    void onDecoderFinished();

    QAudioDecoder* m_decoder = nullptr;
    QList<double> m_rawPeaks;
#endif
};

} // namespace cyber
