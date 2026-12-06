#include "Playlist.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTextStream>

#include <algorithm>

namespace cyber {

namespace {

bool looksLikeRemoteUrl(const QString& input) {
    const QUrl url(input);
    // A one-letter scheme is a Windows drive letter, not a protocol.
    return url.isValid() && url.scheme().size() > 1 && !url.host().isEmpty();
}

// Skips macOS AppleDouble forks (._*), hidden files/dirs (.*), and __MACOSX
// folders beneath a scanned root while preserving explicitly passed paths.
bool isIgnoredScanEntry(const QDir& rootDir, const QString& filePath) {
    const QString rel = QDir::cleanPath(rootDir.relativeFilePath(filePath));
    const QStringList parts = rel.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part.startsWith(QLatin1Char('.')) || part == QStringLiteral("__MACOSX")) return true;
    }
    return false;
}

void addEntry(PlaylistScan& scan, const PlaylistEntry& entry) {
    scan.entries << entry.url;
    scan.items << entry;
}

void splitExtInfArtistTitle(const QString& label, QString& artistOut, QString& titleOut) {
    const QString trimmed = label.trimmed();
    const qsizetype sep = trimmed.indexOf(QStringLiteral(" - "));
    if (sep > 0) {
        artistOut = trimmed.left(sep).trimmed();
        titleOut = trimmed.mid(sep + 3).trimmed();
    } else {
        titleOut = trimmed;
    }
}

void parseM3uFile(const QString& filePath, PlaylistScan& scan) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        scan.warnings << QStringLiteral("Cannot read playlist: %1").arg(filePath);
        return;
    }
    const QDir baseDir = QFileInfo(filePath).absoluteDir();
    QTextStream ts(&f);
    QString pendingTitle;
    QString pendingArtist;
    qint64 pendingDurMs = 0;

    while (!ts.atEnd()) {
        const QString line = ts.readLine().trimmed();
        if (line.isEmpty()) continue;
        if (line.startsWith(QStringLiteral("#EXTINF:"), Qt::CaseInsensitive)) {
            pendingTitle.clear();
            pendingArtist.clear();
            pendingDurMs = 0;
            const QString rest = line.mid(8);
            const qsizetype comma = rest.indexOf(QLatin1Char(','));
            if (comma >= 0) {
                bool ok = false;
                const double secs = rest.left(comma).trimmed().toDouble(&ok);
                if (ok && secs > 0.0) pendingDurMs = qint64(secs * 1000.0);
                splitExtInfArtistTitle(rest.mid(comma + 1), pendingArtist, pendingTitle);
            }
            continue;
        }
        if (line.startsWith(QLatin1Char('#'))) continue;

        PlaylistEntry entry;
        entry.titleHint = pendingTitle;
        entry.artistHint = pendingArtist;
        entry.durationHintMs = pendingDurMs;
        pendingTitle.clear();
        pendingArtist.clear();
        pendingDurMs = 0;

        if (looksLikeRemoteUrl(line)) {
            entry.url = QUrl(line);
            addEntry(scan, entry);
        } else {
            const QString expanded = expandUserPath(line);
            const QFileInfo fi(expanded);
            const QString resolved =
                fi.isAbsolute() ? fi.absoluteFilePath() : baseDir.absoluteFilePath(expanded);
            if (QFileInfo::exists(resolved)) {
                entry.url = QUrl::fromLocalFile(resolved);
                addEntry(scan, entry);
            } else {
                scan.warnings << QStringLiteral("Missing in playlist: %1").arg(line);
            }
        }
    }
}

void parsePlsFile(const QString& filePath, PlaylistScan& scan) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        scan.warnings << QStringLiteral("Cannot read playlist: %1").arg(filePath);
        return;
    }
    const QDir baseDir = QFileInfo(filePath).absoluteDir();
    QTextStream ts(&f);
    QMap<int, QString> files;
    QMap<int, QString> titles;
    QMap<int, qint64> lengths;

    while (!ts.atEnd()) {
        const QString line = ts.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) ||
            line.startsWith(QLatin1Char(';')) || line.startsWith(QLatin1Char('[')))
            continue;
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();

        auto parseIndex = [&](const QString& prefix) -> int {
            if (!key.startsWith(prefix, Qt::CaseInsensitive)) return -1;
            bool ok = false;
            const int idx = key.mid(prefix.size()).toInt(&ok);
            return ok && idx > 0 ? idx : -1;
        };

        if (const int idx = parseIndex(QStringLiteral("File")); idx > 0) {
            files.insert(idx, val);
        } else if (const int idx2 = parseIndex(QStringLiteral("Title")); idx2 > 0) {
            titles.insert(idx2, val);
        } else if (const int idx3 = parseIndex(QStringLiteral("Length")); idx3 > 0) {
            bool ok = false;
            const qint64 secs = val.toLongLong(&ok);
            if (ok && secs > 0) lengths.insert(idx3, secs * 1000);
        }
    }

    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const int idx = it.key();
        const QString& target = it.value();
        PlaylistEntry entry;
        if (titles.contains(idx))
            splitExtInfArtistTitle(titles.value(idx), entry.artistHint, entry.titleHint);
        entry.durationHintMs = lengths.value(idx, 0);

        if (looksLikeRemoteUrl(target)) {
            entry.url = QUrl(target);
            addEntry(scan, entry);
        } else {
            const QString expanded = expandUserPath(target);
            const QFileInfo fi(expanded);
            const QString resolved =
                fi.isAbsolute() ? fi.absoluteFilePath() : baseDir.absoluteFilePath(expanded);
            if (QFileInfo::exists(resolved)) {
                entry.url = QUrl::fromLocalFile(resolved);
                addEntry(scan, entry);
            } else {
                scan.warnings << QStringLiteral("Missing in playlist: %1").arg(target);
            }
        }
    }
}

} // namespace

QStringList audioFileExtensions() {
    return {QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("wav"),
            QStringLiteral("ogg"), QStringLiteral("oga"),  QStringLiteral("opus"),
            QStringLiteral("m4a"), QStringLiteral("m4b"),  QStringLiteral("aac"),
            QStringLiteral("wma"), QStringLiteral("aiff"), QStringLiteral("aif"),
            QStringLiteral("wv"),  QStringLiteral("ape"),  QStringLiteral("mpc")};
}

QStringList playlistFileExtensions() {
    return {QStringLiteral("m3u"), QStringLiteral("m3u8"), QStringLiteral("pls")};
}

QString expandUserPath(const QString& input) {
    QString trimmed = input.trimmed();
    if (trimmed.isEmpty()) return trimmed;
    if (trimmed.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
        const QUrl url(trimmed);
        if (url.isLocalFile()) return url.toLocalFile();
    }
    if (trimmed == QStringLiteral("~")) return QDir::homePath();
    if (trimmed.startsWith(QStringLiteral("~/")) || trimmed.startsWith(QStringLiteral("~\\")))
        return QDir::homePath() + trimmed.mid(1);
    return trimmed;
}

PlaylistScan collectPlaylist(const QStringList& inputs) {
    PlaylistScan scan;
    const QStringList extensions = audioFileExtensions();
    const QStringList playlistExts = playlistFileExtensions();

    for (const QString& rawInput : inputs) {
        const QString trimmed = rawInput.trimmed();
        if (trimmed.isEmpty()) continue;

        if (looksLikeRemoteUrl(trimmed) &&
            !trimmed.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
            addEntry(scan, PlaylistEntry{QUrl(trimmed), {}, {}, 0});
            continue;
        }

        const QString expanded = expandUserPath(trimmed);
        const QFileInfo info(expanded);
        if (info.isDir()) {
            QStringList files;
            const QDir rootDir(info.absoluteFilePath());
            QDirIterator it(info.absoluteFilePath(), QDir::Files | QDir::Readable,
                            QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                if (isIgnoredScanEntry(rootDir, path)) continue;
                if (extensions.contains(QFileInfo(path).suffix().toLower())) files << path;
            }
            std::sort(files.begin(), files.end());
            if (files.isEmpty())
                scan.warnings << QStringLiteral("No audio files in %1").arg(trimmed);
            for (const QString& path : files)
                addEntry(scan, PlaylistEntry{QUrl::fromLocalFile(path), {}, {}, 0});
        } else if (info.isFile()) {
            const QString ext = info.suffix().toLower();
            if (playlistExts.contains(ext)) {
                if (ext == QStringLiteral("pls"))
                    parsePlsFile(info.absoluteFilePath(), scan);
                else
                    parseM3uFile(info.absoluteFilePath(), scan);
            } else {
                addEntry(scan,
                         PlaylistEntry{QUrl::fromLocalFile(info.absoluteFilePath()), {}, {}, 0});
            }
        } else {
            scan.warnings << QStringLiteral("Not found: %1").arg(trimmed);
        }
    }
    return scan;
}

bool saveM3u8(const QString& filePath, const QList<PlaylistEntry>& items, QString* errorOut) {
    const QString expanded = expandUserPath(filePath);
    if (expanded.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Empty playlist path");
        return false;
    }
    QFile f(expanded);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        if (errorOut)
            *errorOut = QStringLiteral("Cannot write %1: %2").arg(expanded, f.errorString());
        return false;
    }
    QTextStream ts(&f);
    ts << "#EXTM3U\n";
    for (const PlaylistEntry& item : items) {
        const qint64 secs = item.durationHintMs > 0 ? (item.durationHintMs / 1000) : -1;
        QString label;
        if (!item.artistHint.isEmpty() && !item.titleHint.isEmpty())
            label = item.artistHint + QStringLiteral(" - ") + item.titleHint;
        else if (!item.titleHint.isEmpty())
            label = item.titleHint;
        else
            label = displayNameFor(item.url);
        ts << "#EXTINF:" << secs << "," << label << "\n";
        ts << (item.url.isLocalFile() ? item.url.toLocalFile() : item.url.toString()) << "\n";
    }
    return true;
}

QString displayNameFor(const QUrl& url) {
    if (url.isLocalFile()) return QFileInfo(url.toLocalFile()).completeBaseName();
    const QString name = url.fileName();
    return name.isEmpty() ? url.toDisplayString() : name;
}

} // namespace cyber
