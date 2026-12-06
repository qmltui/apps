#pragma once

#include <QList>
#include <QStringList>
#include <QUrl>

namespace cyber {

// Single playlist entry with optional title/artist/duration hints parsed from
// .m3u / .m3u8 / .pls playlist files.
struct PlaylistEntry {
    QUrl url;
    QString titleHint;
    QString artistHint;
    qint64 durationHintMs = 0;
};

struct PlaylistScan {
    QList<QUrl> entries;
    QList<PlaylistEntry> items;
    QStringList warnings;
};

// Extensions (lower case, without dot) accepted when scanning directories.
QStringList audioFileExtensions();

// Playlist file extensions (.m3u, .m3u8, .pls) expanded automatically.
QStringList playlistFileExtensions();

// Expands a leading ~ or ~/ using QDir::homePath() and normalizes file:// URLs.
QString expandUserPath(const QString& input);

// Expands files, directories (recursively, sorted by path), .m3u/.m3u8/.pls
// playlists, and remote URLs into a flat, ordered playlist. Files passed
// explicitly are kept regardless of extension; unreadable inputs produce a
// warning instead.
PlaylistScan collectPlaylist(const QStringList& inputs);

// Saves a playlist to UTF-8 Extended M3U (.m3u8). Returns true on success.
bool saveM3u8(const QString& filePath, const QList<PlaylistEntry>& items,
              QString* errorOut = nullptr);

// Display name for a playlist entry: file base name, or the URL's last path segment.
QString displayNameFor(const QUrl& url);

} // namespace cyber
