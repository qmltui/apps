#pragma once

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#ifdef Q_OS_WIN
#include <io.h>
#include <sys/stat.h>
#define QTAPE_DUP _dup
#define QTAPE_DUP2 _dup2
#define QTAPE_CLOSE _close
#else
#include <unistd.h>
#define QTAPE_DUP dup
#define QTAPE_DUP2 dup2
#define QTAPE_CLOSE close
#endif

// Command-line handling shared by the production and the Runner-linked executable.
struct StartupOptions {
    QStringList inputs; // files, directories, playlists, or URLs
    bool demo = false;
    bool idle = false; // test binary only: skip its default demo source
    bool shade = false;
    bool noState = false;
    bool monitor = false;
    QString monitorDevice;
    qreal volume = -1.0; // negative means "use saved session volume or default 0.8"
    QString skin;
};

inline StartupOptions parseStartupOptions(const QCoreApplication& app) {
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "qtape: zero-telemetry terminal audio player, live monitor, and studio visualizer.\n"
        "Pass audio files, folders, .m3u/.pls playlists, or stream URLs; use --demo for the "
        "built-in synth album or --monitor for live audio input."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("media"),
                                 QStringLiteral("Audio files, folders, playlists, or URLs"),
                                 QStringLiteral("[media...]"));
    const QCommandLineOption demoOption(
        QStringLiteral("demo"),
        QStringLiteral("Start with the built-in procedural synthwave album"));
    QCommandLineOption idleOption(QStringLiteral("idle"),
                                  QStringLiteral("Start without any source"));
    idleOption.setFlags(QCommandLineOption::HiddenFromHelp);
    const QCommandLineOption shadeOption(
        QStringLiteral("shade"),
        QStringLiteral("Launch in 3-row Shade Mode (compact strip for tmux / zellij)"));
    const QCommandLineOption noStateOption(
        QStringLiteral("no-state"),
        QStringLiteral("Do not read or write persistent session state (qtape.ini)"));
    const QCommandLineOption monitorOption(
        QStringLiteral("monitor"),
        QStringLiteral("Start in live audio monitor mode (system loopback / microphone)"));
    const QCommandLineOption monitorDeviceOption(
        QStringLiteral("device"),
        QStringLiteral("Audio input device substring to match with --monitor"),
        QStringLiteral("name"));
    const QCommandLineOption volumeOption(QStringLiteral("volume"),
                                          QStringLiteral("Initial playback volume in percent"),
                                          QStringLiteral("percent"));
    const QCommandLineOption skinOption(
        QStringLiteral("skin"), QStringLiteral("Initial ANSI skin (classic, amber, neon, tape)"),
        QStringLiteral("name"));

    parser.addOptions({demoOption, shadeOption, noStateOption, monitorOption, monitorDeviceOption,
                       volumeOption, skinOption, idleOption});
    parser.process(app);

    StartupOptions options;
    options.inputs = parser.positionalArguments();
    options.demo = parser.isSet(demoOption);
    options.idle = parser.isSet(idleOption);
    options.shade = parser.isSet(shadeOption);
    options.noState = parser.isSet(noStateOption);
    options.monitor = parser.isSet(monitorOption) || parser.isSet(monitorDeviceOption);
    options.monitorDevice = parser.value(monitorDeviceOption).trimmed();
    options.skin = parser.value(skinOption).trimmed().toLower();
    if (parser.isSet(volumeOption)) {
        bool ok = false;
        const int percent = parser.value(volumeOption).toInt(&ok);
        if (ok) options.volume = std::clamp(percent, 0, 100) / 100.0;
    }
    return options;
}

inline QVariantMap toVariantMap(const StartupOptions& options) {
    return {
        {QStringLiteral("inputs"), options.inputs},
        {QStringLiteral("demo"), options.demo},
        {QStringLiteral("idle"), options.idle},
        {QStringLiteral("shade"), options.shade},
        {QStringLiteral("noState"), options.noState},
        {QStringLiteral("monitor"), options.monitor},
        {QStringLiteral("monitorDevice"), options.monitorDevice},
        {QStringLiteral("volume"), options.volume},
        {QStringLiteral("skin"), options.skin},
    };
}

// Third-party libraries used by Qt Multimedia (libav, PipeWire, PulseAudio) print
// straight to the stderr file descriptor, bypassing Qt logging and therefore QmlTui's
// message buffering. Any such line would corrupt the alternate-screen frame, so the
// descriptor is parked in a log file while the UI runs and restored afterwards.
class StderrRedirect {
public:
    explicit StderrRedirect(const QString& logPath) : m_path(logPath) {
        std::fflush(stderr);
#ifdef Q_OS_WIN
        const int fd = _wopen(reinterpret_cast<const wchar_t*>(m_path.utf16()),
                              _O_WRONLY | _O_CREAT | _O_TRUNC, _S_IREAD | _S_IWRITE);
#else
        const int fd =
            ::open(QFile::encodeName(m_path).constData(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
#endif
        if (fd < 0) return;
        if (fd != 2) {
            m_saved = QTAPE_DUP(2);
            QTAPE_DUP2(fd, 2);
            QTAPE_CLOSE(fd);
        }
    }

    ~StderrRedirect() {
        if (m_saved < 0) return;
        std::fflush(stderr);
        QTAPE_DUP2(m_saved, 2);
        QTAPE_CLOSE(m_saved);
        const qint64 size = QFileInfo(m_path).size();
        if (size > 0)
            std::fprintf(stderr, "qtape: %lld bytes of library diagnostics in %s\n",
                         static_cast<long long>(size), qPrintable(m_path));
        else
            QFile::remove(m_path);
    }

    StderrRedirect(const StderrRedirect&) = delete;
    StderrRedirect& operator=(const StderrRedirect&) = delete;

    static QString defaultLogPath(const QString& appName) {
        return QDir::temp().filePath(appName + QStringLiteral(".log"));
    }

private:
    QString m_path;
    int m_saved = -1;
};
