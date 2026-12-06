#pragma once

#include <QObject>

#if QTAPE_HAVE_MULTIMEDIA
#include <QAudioFormat>
#include <QIODevice>
#include <QMutex>
class QAudioSink;
#endif

#include <vector>

namespace cyber {

// Pull-mode stereo PCM audio sink backed by Qt Multimedia QAudioSink.
// Automatically stays silent/no-op when running headless (QMLTUI_RUNNER_*,
// QT_QPA_PLATFORM=offscreen, or missing output device) or when built without
// Qt Multimedia.
class PcmAudioSink : public QObject {
    Q_OBJECT

public:
    explicit PcmAudioSink(QObject* parent = nullptr);
    ~PcmAudioSink() override;

    bool isHeadlessDisabled() const { return m_headlessDisabled; }
    bool isActive() const;

    void ensureStarted(int sampleRate);
    void writeStereoFloat(const float* interleavedStereo, int frameCount);
    void pause();
    void resume();
    void flush();
    void stop();

private:
    bool m_headlessDisabled = false;
    int m_requestedSampleRate = 0;
    int m_sampleRate = 48000;

#if QTAPE_HAVE_MULTIMEDIA
    class RingDevice : public QIODevice {
    public:
        RingDevice(int sampleRate, bool useInt16, QObject* parent = nullptr);
        void pushStereoFloat(const float* data, int frames);
        void clear();
        qint64 bytesAvailable() const override;

    protected:
        qint64 readData(char* data, qint64 maxSize) override;
        qint64 writeData(const char*, qint64) override { return 0; }

    private:
        mutable QMutex m_mutex;
        std::vector<float> m_ring; // interleaved stereo float samples
        size_t m_readPos = 0;
        size_t m_writePos = 0;
        size_t m_count = 0;
        bool m_useInt16 = false;
    };

    QAudioSink* m_sink = nullptr;
    RingDevice* m_device = nullptr;
    bool m_paused = false;
#endif
};

} // namespace cyber
