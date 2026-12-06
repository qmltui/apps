#pragma once

#include <QByteArray>
#include <QString>

namespace cyber {

// Lightweight metadata and technical stream properties extracted from a local
// audio file header without spawning a media player or decoding the full file.
struct TrackMeta {
    QString title;
    QString artist;
    QString album;
    QString codec;
    QString embeddedLyrics;
    QString sidecarCoverPath;
    qint64 durationMs = 0;
    int bitrateKbps = 0;
    int sampleRate = 0;
    int bitDepth = 0;
    int channels = 0;
    bool hasEmbeddedArt = false;
    bool scanned = false;
};

// Reads tags, stream info, duration, and sidecar cover path from localPath.
// Pure C++ implementation supporting FLAC, MP3 (ID3v2/v1 + Xing/VBRI/CBR),
// WAV, AIFF, OGG (Vorbis/Opus), and MP4/M4A.
TrackMeta readTrackMeta(const QString& localPath);

// Extracts raw embedded cover image bytes (JPEG/PNG/etc.) when present in the
// file's tags (FLAC PICTURE, ID3v2 APIC, MP4 covr). Empty if none found.
QByteArray readEmbeddedCoverBytes(const QString& localPath);

// Looks for common cover image filenames (cover, folder, front, album) beside
// localPath and returns the first readable match, or an empty string.
QString findSidecarCover(const QString& localPath);

} // namespace cyber
