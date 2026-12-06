#include "TagReader.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace cyber {

namespace {

uint16_t readBE16(const uchar* p) {
    return uint16_t((uint16_t(p[0]) << 8) | uint16_t(p[1]));
}

uint32_t readBE24(const uchar* p) {
    return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | uint32_t(p[2]);
}

uint32_t readBE32(const uchar* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}

uint64_t readBE64(const uchar* p) {
    return (uint64_t(readBE32(p)) << 32) | uint64_t(readBE32(p + 4));
}

uint16_t readLE16(const uchar* p) {
    return uint16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
}

uint32_t readLE32(const uchar* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

uint64_t readLE64(const uchar* p) {
    return uint64_t(readLE32(p)) | (uint64_t(readLE32(p + 4)) << 32);
}

uint32_t readSynchsafe32(const uchar* p) {
    return ((uint32_t(p[0]) & 0x7Fu) << 21) | ((uint32_t(p[1]) & 0x7Fu) << 14) |
           ((uint32_t(p[2]) & 0x7Fu) << 7) | (uint32_t(p[3]) & 0x7Fu);
}

// Decodes 80-bit IEEE 754 extended float (used for AIFF sample rate).
double readExtended80(const uchar* p) {
    const int sign = (p[0] & 0x80) ? -1 : 1;
    const int exponent = ((int(p[0] & 0x7F) << 8) | int(p[1])) - 16383;
    const uint64_t mantissa = readBE64(p + 2);
    if (exponent == -16383 && mantissa == 0) return 0.0;
    return sign * std::ldexp(double(mantissa), exponent - 63);
}

void applyVorbisComment(const QString& keyUpper, const QString& value, TrackMeta& meta) {
    const QString v = value.trimmed();
    if (v.isEmpty()) return;
    if (keyUpper == QStringLiteral("TITLE") && meta.title.isEmpty())
        meta.title = v;
    else if (keyUpper == QStringLiteral("ARTIST") && meta.artist.isEmpty())
        meta.artist = v;
    else if (keyUpper == QStringLiteral("ALBUMARTIST") && meta.artist.isEmpty())
        meta.artist = v;
    else if (keyUpper == QStringLiteral("ALBUM") && meta.album.isEmpty())
        meta.album = v;
    else if ((keyUpper == QStringLiteral("LYRICS") ||
              keyUpper == QStringLiteral("UNSYNCEDLYRICS")) &&
             meta.embeddedLyrics.isEmpty())
        meta.embeddedLyrics = v;
}

void parseVorbisCommentBlock(const uchar* data, qsizetype size, TrackMeta& meta) {
    if (size < 8) return;
    qsizetype pos = 0;
    const uint32_t vendorLen = readLE32(data + pos);
    pos += 4;
    if (pos + qsizetype(vendorLen) + 4 > size) return;
    pos += qsizetype(vendorLen);
    const uint32_t count = readLE32(data + pos);
    pos += 4;
    for (uint32_t i = 0; i < count && pos + 4 <= size; ++i) {
        const uint32_t len = readLE32(data + pos);
        pos += 4;
        if (pos + qsizetype(len) > size) break;
        const QString entry =
            QString::fromUtf8(reinterpret_cast<const char*>(data + pos), qsizetype(len));
        pos += qsizetype(len);
        const qsizetype eq = entry.indexOf(QLatin1Char('='));
        if (eq > 0) applyVorbisComment(entry.left(eq).trimmed().toUpper(), entry.mid(eq + 1), meta);
    }
}

QString decodeId3Text(uchar encoding, const uchar* data, qsizetype len) {
    if (len <= 0) return {};
    auto stripNulls = [](QString s) {
        while (!s.isEmpty() && s.back() == QChar(0))
            s.chop(1);
        return s.trimmed();
    };
    if (encoding == 0) {
        return stripNulls(QString::fromLatin1(reinterpret_cast<const char*>(data), len));
    }
    if (encoding == 3) {
        return stripNulls(QString::fromUtf8(reinterpret_cast<const char*>(data), len));
    }
    if (encoding == 1) {
        if (len >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
            QStringDecoder dec(QStringDecoder::Utf16LE);
            return stripNulls(
                dec(QByteArrayView(reinterpret_cast<const char*>(data + 2), len - 2)));
        }
        if (len >= 2 && data[0] == 0xFE && data[1] == 0xFF) {
            QStringDecoder dec(QStringDecoder::Utf16BE);
            return stripNulls(
                dec(QByteArrayView(reinterpret_cast<const char*>(data + 2), len - 2)));
        }
        QStringDecoder dec(QStringDecoder::Utf16LE);
        return stripNulls(dec(QByteArrayView(reinterpret_cast<const char*>(data), len)));
    }
    if (encoding == 2) {
        QStringDecoder dec(QStringDecoder::Utf16BE);
        return stripNulls(dec(QByteArrayView(reinterpret_cast<const char*>(data), len)));
    }
    return stripNulls(QString::fromUtf8(reinterpret_cast<const char*>(data), len));
}

qsizetype findTerminator(uchar encoding, const uchar* data, qsizetype len) {
    if (encoding == 1 || encoding == 2) {
        for (qsizetype i = 0; i + 1 < len; i += 2)
            if (data[i] == 0 && data[i + 1] == 0) return i + 2;
        return len;
    }
    for (qsizetype i = 0; i < len; ++i)
        if (data[i] == 0) return i + 1;
    return len;
}

// ---------------------------------------------------------------------------
// FLAC
// ---------------------------------------------------------------------------

void parseFlac(QFile& file, TrackMeta& meta, QByteArray* coverOut) {
    file.seek(0);
    const QByteArray magic = file.read(4);
    if (magic != "fLaC") return;
    meta.codec = QStringLiteral("FLAC");

    bool lastBlock = false;
    while (!lastBlock && !file.atEnd()) {
        uchar hdr[4];
        if (file.read(reinterpret_cast<char*>(hdr), 4) != 4) break;
        lastBlock = (hdr[0] & 0x80) != 0;
        const int blockType = hdr[0] & 0x7F;
        const uint32_t blockSize = readBE24(hdr + 1);
        const qint64 nextPos = file.pos() + qint64(blockSize);

        if (blockType == 0 && blockSize >= 34) {
            const QByteArray block = file.read(34);
            if (block.size() >= 34) {
                const auto* p = reinterpret_cast<const uchar*>(block.constData());
                // Bytes 10..17 pack sampleRate (20b), channels-1 (3b), bps-1 (5b), totalSamples
                // (36b)
                const uint32_t sr =
                    (uint32_t(p[10]) << 12) | (uint32_t(p[11]) << 4) | (uint32_t(p[12]) >> 4);
                const int ch = int((p[12] >> 1) & 0x07) + 1;
                const int bps = int(((p[12] & 0x01) << 4) | (p[13] >> 4)) + 1;
                const uint64_t totalSamples =
                    (uint64_t(p[13] & 0x0F) << 32) | uint64_t(readBE32(p + 14));
                meta.sampleRate = int(sr);
                meta.channels = ch;
                meta.bitDepth = bps;
                if (sr > 0 && totalSamples > 0) {
                    meta.durationMs = qint64((double(totalSamples) * 1000.0) / double(sr));
                    if (meta.durationMs > 0) {
                        meta.bitrateKbps =
                            int((double(file.size()) * 8.0) / double(meta.durationMs));
                    }
                }
            }
        } else if (blockType == 4 && blockSize <= 2 * 1024 * 1024) {
            const QByteArray block = file.read(blockSize);
            parseVorbisCommentBlock(reinterpret_cast<const uchar*>(block.constData()), block.size(),
                                    meta);
        } else if (blockType == 6 && blockSize >= 32) {
            meta.hasEmbeddedArt = true;
            if (coverOut && coverOut->isEmpty() && blockSize <= 16 * 1024 * 1024) {
                const QByteArray block = file.read(blockSize);
                const auto* p = reinterpret_cast<const uchar*>(block.constData());
                qsizetype pos = 4; // picture type
                if (pos + 4 <= block.size()) {
                    const uint32_t mimeLen = readBE32(p + pos);
                    pos += 4 + qsizetype(mimeLen);
                }
                if (pos + 4 <= block.size()) {
                    const uint32_t descLen = readBE32(p + pos);
                    pos += 4 + qsizetype(descLen) + 16; // width, height, depth, colors
                }
                if (pos + 4 <= block.size()) {
                    const uint32_t imgLen = readBE32(p + pos);
                    pos += 4;
                    if (pos + qsizetype(imgLen) <= block.size())
                        *coverOut = block.mid(pos, qsizetype(imgLen));
                }
            }
        }
        file.seek(nextPos);
    }
}

// ---------------------------------------------------------------------------
// WAV
// ---------------------------------------------------------------------------

void parseWav(QFile& file, TrackMeta& meta) {
    file.seek(0);
    const QByteArray hdr = file.read(12);
    if (hdr.size() < 12 || hdr.mid(0, 4) != "RIFF" || hdr.mid(8, 4) != "WAVE") return;
    meta.codec = QStringLiteral("PCM WAV");

    uint32_t byteRate = 0;
    uint32_t dataBytes = 0;

    while (!file.atEnd()) {
        const qint64 chunkStart = file.pos();
        uchar chdr[8];
        if (file.read(reinterpret_cast<char*>(chdr), 8) != 8) break;
        const QByteArray id(reinterpret_cast<const char*>(chdr), 4);
        const uint32_t size = readLE32(chdr + 4);
        const qint64 nextPos = file.pos() + qint64(size) + (size & 1u);

        if (id == "fmt " && size >= 16) {
            const QByteArray fmt = file.read(std::min<uint32_t>(size, 64));
            if (fmt.size() >= 16) {
                const auto* p = reinterpret_cast<const uchar*>(fmt.constData());
                meta.channels = readLE16(p + 2);
                meta.sampleRate = int(readLE32(p + 4));
                byteRate = readLE32(p + 8);
                meta.bitDepth = readLE16(p + 14);
                if (byteRate > 0) meta.bitrateKbps = int(byteRate * 8u / 1000u);
            }
        } else if (id == "data") {
            dataBytes = size;
        } else if (id == "LIST" && size >= 4 && size <= 512 * 1024) {
            const QByteArray list = file.read(size);
            if (list.size() >= 4 && list.mid(0, 4) == "INFO") {
                qsizetype pos = 4;
                while (pos + 8 <= list.size()) {
                    const QByteArray subId = list.mid(pos, 4);
                    const uint32_t subLen =
                        readLE32(reinterpret_cast<const uchar*>(list.constData() + pos + 4));
                    pos += 8;
                    if (pos + qsizetype(subLen) > list.size()) break;
                    QString val = QString::fromUtf8(list.constData() + pos, qsizetype(subLen));
                    while (!val.isEmpty() && val.back() == QChar(0))
                        val.chop(1);
                    val = val.trimmed();
                    if (subId == "INAM" && meta.title.isEmpty())
                        meta.title = val;
                    else if (subId == "IART" && meta.artist.isEmpty())
                        meta.artist = val;
                    else if (subId == "IPRD" && meta.album.isEmpty())
                        meta.album = val;
                    pos += qsizetype(subLen) + (subLen & 1u);
                }
            }
        }
        if (nextPos <= chunkStart) break;
        file.seek(nextPos);
    }

    if (byteRate > 0 && dataBytes > 0)
        meta.durationMs = qint64((double(dataBytes) * 1000.0) / double(byteRate));
}

// ---------------------------------------------------------------------------
// AIFF
// ---------------------------------------------------------------------------

void parseAiff(QFile& file, TrackMeta& meta) {
    file.seek(0);
    const QByteArray hdr = file.read(12);
    if (hdr.size() < 12 || hdr.mid(0, 4) != "FORM" ||
        (hdr.mid(8, 4) != "AIFF" && hdr.mid(8, 4) != "AIFC"))
        return;
    meta.codec = QStringLiteral("AIFF");

    while (!file.atEnd()) {
        const qint64 chunkStart = file.pos();
        uchar chdr[8];
        if (file.read(reinterpret_cast<char*>(chdr), 8) != 8) break;
        const QByteArray id(reinterpret_cast<const char*>(chdr), 4);
        const uint32_t size = readBE32(chdr + 4);
        const qint64 nextPos = file.pos() + qint64(size) + (size & 1u);

        if (id == "COMM" && size >= 18) {
            const QByteArray comm = file.read(18);
            if (comm.size() >= 18) {
                const auto* p = reinterpret_cast<const uchar*>(comm.constData());
                meta.channels = readBE16(p);
                const uint32_t frames = readBE32(p + 2);
                meta.bitDepth = readBE16(p + 6);
                const double sr = readExtended80(p + 8);
                if (sr > 0.0) {
                    meta.sampleRate = int(std::lround(sr));
                    meta.durationMs = qint64((double(frames) * 1000.0) / sr);
                    if (meta.bitDepth > 0 && meta.channels > 0)
                        meta.bitrateKbps = int(sr * meta.bitDepth * meta.channels / 1000.0);
                }
            }
        } else if (id == "NAME" && size <= 1024 && meta.title.isEmpty()) {
            meta.title = QString::fromUtf8(file.read(size)).trimmed();
        } else if (id == "AUTH" && size <= 1024 && meta.artist.isEmpty()) {
            meta.artist = QString::fromUtf8(file.read(size)).trimmed();
        }
        if (nextPos <= chunkStart) break;
        file.seek(nextPos);
    }
}

// ---------------------------------------------------------------------------
// MP3 (ID3v2 + ID3v1 + MPEG Frame / Xing / VBRI)
// ---------------------------------------------------------------------------

void parseMp3(QFile& file, TrackMeta& meta, QByteArray* coverOut) {
    file.seek(0);
    meta.codec = QStringLiteral("MP3");
    qint64 audioStart = 0;
    const qint64 fileSize = file.size();

    // 1. ID3v2 header
    const QByteArray id3Hdr = file.read(10);
    if (id3Hdr.size() == 10 && id3Hdr.mid(0, 3) == "ID3") {
        const auto* h = reinterpret_cast<const uchar*>(id3Hdr.constData());
        const int majorVer = h[3];
        const uchar flags = h[5];
        const uint32_t tagSize = readSynchsafe32(h + 6);
        audioStart = 10 + qint64(tagSize) + ((flags & 0x10) ? 10 : 0);

        const qint64 readLen = std::min<qint64>(tagSize, 16 * 1024 * 1024);
        const QByteArray tagData = file.read(readLen);
        const auto* p = reinterpret_cast<const uchar*>(tagData.constData());
        qsizetype pos = 0;

        // Skip optional extended header
        if ((flags & 0x40) && pos + 4 <= tagData.size()) {
            const uint32_t extSize = (majorVer >= 4) ? readSynchsafe32(p + pos) : readBE32(p + pos);
            pos += (majorVer >= 4) ? qsizetype(extSize) : (4 + qsizetype(extSize));
        }

        const qsizetype frameHdrSize = (majorVer == 2) ? 6 : 10;
        while (pos + frameHdrSize <= tagData.size()) {
            if (p[pos] == 0) break; // padding
            QByteArray frameId;
            uint32_t frameSize = 0;
            if (majorVer == 2) {
                frameId = tagData.mid(pos, 3);
                frameSize = readBE24(p + pos + 3);
            } else {
                frameId = tagData.mid(pos, 4);
                frameSize = (majorVer >= 4) ? readSynchsafe32(p + pos + 4) : readBE32(p + pos + 4);
            }
            pos += frameHdrSize;
            if (frameSize == 0 || pos + qsizetype(frameSize) > tagData.size()) break;

            const uchar* fp = p + pos;
            const qsizetype flen = qsizetype(frameSize);

            if ((frameId == "TIT2" || frameId == "TT2") && flen > 1 && meta.title.isEmpty()) {
                meta.title = decodeId3Text(fp[0], fp + 1, flen - 1);
            } else if ((frameId == "TPE1" || frameId == "TP1") && flen > 1 &&
                       meta.artist.isEmpty()) {
                meta.artist = decodeId3Text(fp[0], fp + 1, flen - 1);
            } else if ((frameId == "TPE2" || frameId == "TP2") && flen > 1 &&
                       meta.artist.isEmpty()) {
                meta.artist = decodeId3Text(fp[0], fp + 1, flen - 1);
            } else if ((frameId == "TALB" || frameId == "TAL") && flen > 1 &&
                       meta.album.isEmpty()) {
                meta.album = decodeId3Text(fp[0], fp + 1, flen - 1);
            } else if (frameId == "USLT" && flen > 5 && meta.embeddedLyrics.isEmpty()) {
                const uchar enc = fp[0];
                // Skip 3-byte language + null-terminated content descriptor
                const qsizetype descEnd = 4 + findTerminator(enc, fp + 4, flen - 4);
                if (descEnd < flen)
                    meta.embeddedLyrics = decodeId3Text(enc, fp + descEnd, flen - descEnd);
            } else if ((frameId == "APIC" || frameId == "PIC") && flen > 6) {
                meta.hasEmbeddedArt = true;
                if (coverOut && coverOut->isEmpty()) {
                    const uchar enc = fp[0];
                    qsizetype ap = 1;
                    if (frameId == "PIC") {
                        ap += 3; // 3-byte format
                    } else {
                        ap += findTerminator(0, fp + ap, flen - ap); // MIME
                    }
                    if (ap < flen) ap += 1;                                       // picture type
                    if (ap < flen) ap += findTerminator(enc, fp + ap, flen - ap); // description
                    if (ap < flen)
                        *coverOut = QByteArray(reinterpret_cast<const char*>(fp + ap), flen - ap);
                }
            }
            pos += flen;
        }
    }

    // 2. ID3v1 trailer fallback
    qint64 audioEnd = fileSize;
    if (fileSize >= 128) {
        file.seek(fileSize - 128);
        const QByteArray tail = file.read(128);
        if (tail.size() == 128 && tail.mid(0, 3) == "TAG") {
            audioEnd = fileSize - 128;
            auto v1Str = [&](int off, int len) {
                QString s = QString::fromLatin1(tail.constData() + off, len);
                const qsizetype nul = s.indexOf(QChar(0));
                if (nul >= 0) s.truncate(nul);
                return s.trimmed();
            };
            if (meta.title.isEmpty()) meta.title = v1Str(3, 30);
            if (meta.artist.isEmpty()) meta.artist = v1Str(33, 30);
            if (meta.album.isEmpty()) meta.album = v1Str(63, 30);
        }
    }

    // 3. First valid MPEG audio frame + Xing/VBRI VBR header for duration & bitrate
    file.seek(audioStart);
    const QByteArray probe = file.read(65536);
    const auto* d = reinterpret_cast<const uchar*>(probe.constData());
    const qsizetype n = probe.size();

    static constexpr int kBitratesV1L3[16] = {0,   32,  40,  48,  56,  64,  80,  96,
                                              112, 128, 160, 192, 224, 256, 320, 0};
    static constexpr int kBitratesV2L3[16] = {0,  8,  16, 24,  32,  40,  48,  56,
                                              64, 80, 96, 112, 128, 144, 160, 0};
    static constexpr int kSampleRates[4][4] = {
        {11025, 12000, 8000, 0},  // MPEG 2.5
        {0, 0, 0, 0},             // reserved
        {22050, 24000, 16000, 0}, // MPEG 2
        {44100, 48000, 32000, 0}, // MPEG 1
    };

    for (qsizetype i = 0; i + 4 <= n; ++i) {
        if (d[i] != 0xFF || (d[i + 1] & 0xE0) != 0xE0) continue;
        const int version = (d[i + 1] >> 3) & 0x03;
        const int layer = (d[i + 1] >> 1) & 0x03;
        const int brIdx = (d[i + 2] >> 4) & 0x0F;
        const int srIdx = (d[i + 2] >> 2) & 0x03;
        if (version == 1 || layer == 0 || brIdx == 0 || brIdx == 15 || srIdx == 3) continue;

        const int sr = kSampleRates[version][srIdx];
        const int br = (version == 3) ? kBitratesV1L3[brIdx] : kBitratesV2L3[brIdx];
        if (sr <= 0 || br <= 0) continue;

        const int channelMode = (d[i + 3] >> 6) & 0x03;
        const int channels = (channelMode == 3) ? 1 : 2;
        const int samplesPerFrame = (version == 3) ? 1152 : 576;

        meta.sampleRate = sr;
        meta.channels = channels;
        meta.bitrateKbps = br;

        // Check Xing / Info header
        const qsizetype xingOff =
            i + 4 + ((version == 3) ? (channels == 1 ? 17 : 32) : (channels == 1 ? 9 : 17));
        if (xingOff + 12 <= n && (std::memcmp(d + xingOff, "Xing", 4) == 0 ||
                                  std::memcmp(d + xingOff, "Info", 4) == 0)) {
            const uint32_t xflags = readBE32(d + xingOff + 4);
            if (xflags & 0x01u) {
                const uint32_t totalFrames = readBE32(d + xingOff + 8);
                meta.durationMs =
                    qint64((double(totalFrames) * double(samplesPerFrame) * 1000.0) / double(sr));
                if (meta.durationMs > 0 && audioEnd > audioStart) {
                    meta.bitrateKbps =
                        int((double(audioEnd - audioStart) * 8.0) / double(meta.durationMs));
                }
                break;
            }
        }
        // Check VBRI header
        const qsizetype vbriOff = i + 4 + 32;
        if (vbriOff + 18 <= n && std::memcmp(d + vbriOff, "VBRI", 4) == 0) {
            const uint32_t totalFrames = readBE32(d + vbriOff + 14);
            meta.durationMs =
                qint64((double(totalFrames) * double(samplesPerFrame) * 1000.0) / double(sr));
            if (meta.durationMs > 0 && audioEnd > audioStart) {
                meta.bitrateKbps =
                    int((double(audioEnd - audioStart) * 8.0) / double(meta.durationMs));
            }
            break;
        }
        // CBR duration estimate
        if (audioEnd > audioStart)
            meta.durationMs = qint64((double(audioEnd - audioStart) * 8.0) / double(br));
        break;
    }
}

// ---------------------------------------------------------------------------
// OGG (Vorbis / Opus)
// ---------------------------------------------------------------------------

void parseOgg(QFile& file, TrackMeta& meta) {
    file.seek(0);
    const QByteArray head = file.read(65536);
    if (head.size() < 28 || head.mid(0, 4) != "OggS") return;

    const auto* d = reinterpret_cast<const uchar*>(head.constData());
    const qsizetype n = head.size();
    bool isOpus = false;
    uint16_t preSkip = 0;

    // Walk first few OggS pages to collect identification & comment packets
    qsizetype pos = 0;
    for (int page = 0; page < 4 && pos + 27 <= n; ++page) {
        if (std::memcmp(d + pos, "OggS", 4) != 0) break;
        const int segCount = d[pos + 26];
        if (pos + 27 + segCount > n) break;
        qsizetype bodyLen = 0;
        for (int s = 0; s < segCount; ++s)
            bodyLen += d[pos + 27 + s];
        const qsizetype bodyStart = pos + 27 + segCount;
        if (bodyStart + bodyLen > n) break;

        const uchar* bp = d + bodyStart;
        if (bodyLen >= 30 && bp[0] == 1 && std::memcmp(bp + 1, "vorbis", 6) == 0) {
            meta.codec = QStringLiteral("Vorbis");
            meta.channels = bp[11];
            meta.sampleRate = int(readLE32(bp + 12));
            const uint32_t brNom = readLE32(bp + 20);
            if (brNom > 0 && brNom < 2000000) meta.bitrateKbps = int(brNom / 1000u);
        } else if (bodyLen >= 19 && std::memcmp(bp, "OpusHead", 8) == 0) {
            isOpus = true;
            meta.codec = QStringLiteral("Opus");
            meta.channels = bp[9];
            preSkip = readLE16(bp + 10);
            meta.sampleRate = 48000; // Opus granule clock is always 48 kHz
        } else if (bodyLen >= 15 && bp[0] == 3 && std::memcmp(bp + 1, "vorbis", 6) == 0) {
            parseVorbisCommentBlock(bp + 7, bodyLen - 7, meta);
        } else if (bodyLen >= 16 && std::memcmp(bp, "OpusTags", 8) == 0) {
            parseVorbisCommentBlock(bp + 8, bodyLen - 8, meta);
        }
        pos = bodyStart + bodyLen;
    }

    // Find last OggS page granule position in the tail 64 KiB
    const qint64 tailStart = std::max<qint64>(0, file.size() - 65536);
    file.seek(tailStart);
    const QByteArray tail = file.readAll();
    const auto* td = reinterpret_cast<const uchar*>(tail.constData());
    uint64_t lastGranule = 0;
    for (qsizetype i = tail.size() - 27; i >= 0; --i) {
        if (std::memcmp(td + i, "OggS", 4) == 0) {
            const uint64_t g = readLE64(td + i + 6);
            if (g != 0xFFFFFFFFFFFFFFFFULL && g > 0) {
                lastGranule = g;
                break;
            }
        }
    }
    if (lastGranule > 0 && meta.sampleRate > 0) {
        const uint64_t samples =
            (isOpus && lastGranule > preSkip) ? (lastGranule - preSkip) : lastGranule;
        meta.durationMs = qint64((double(samples) * 1000.0) / double(meta.sampleRate));
        if (meta.bitrateKbps == 0 && meta.durationMs > 0)
            meta.bitrateKbps = int((double(file.size()) * 8.0) / double(meta.durationMs));
    }
}

// ---------------------------------------------------------------------------
// MP4 / M4A
// ---------------------------------------------------------------------------

void parseMp4Ilst(const uchar* data, qsizetype size, TrackMeta& meta, QByteArray* coverOut) {
    qsizetype pos = 0;
    while (pos + 8 <= size) {
        const uint32_t atomSize = readBE32(data + pos);
        if (atomSize < 8 || pos + qsizetype(atomSize) > size) break;
        const QByteArray atomId(reinterpret_cast<const char*>(data + pos + 4), 4);
        // Find nested 'data' sub-atom (starts at +8)
        qsizetype sub = pos + 8;
        while (sub + 16 <= pos + qsizetype(atomSize)) {
            const uint32_t subSize = readBE32(data + sub);
            if (subSize < 16 || sub + qsizetype(subSize) > pos + qsizetype(atomSize)) break;
            if (std::memcmp(data + sub + 4, "data", 4) == 0) {
                const uchar* payload = data + sub + 16;
                const qsizetype payloadLen = qsizetype(subSize) - 16;
                if (atomId == QByteArrayLiteral("\xA9"
                                                "nam") &&
                    meta.title.isEmpty()) {
                    meta.title =
                        QString::fromUtf8(reinterpret_cast<const char*>(payload), payloadLen)
                            .trimmed();
                } else if ((atomId == QByteArrayLiteral("\xA9"
                                                        "ART") ||
                            atomId == "aART") &&
                           meta.artist.isEmpty()) {
                    meta.artist =
                        QString::fromUtf8(reinterpret_cast<const char*>(payload), payloadLen)
                            .trimmed();
                } else if (atomId == QByteArrayLiteral("\xA9"
                                                       "alb") &&
                           meta.album.isEmpty()) {
                    meta.album =
                        QString::fromUtf8(reinterpret_cast<const char*>(payload), payloadLen)
                            .trimmed();
                } else if (atomId == QByteArrayLiteral("\xA9"
                                                       "lyr") &&
                           meta.embeddedLyrics.isEmpty()) {
                    meta.embeddedLyrics =
                        QString::fromUtf8(reinterpret_cast<const char*>(payload), payloadLen)
                            .trimmed();
                } else if (atomId == "covr") {
                    meta.hasEmbeddedArt = true;
                    if (coverOut && coverOut->isEmpty()) {
                        *coverOut = QByteArray(reinterpret_cast<const char*>(payload), payloadLen);
                    }
                }
            }
            sub += qsizetype(subSize);
        }
        pos += qsizetype(atomSize);
    }
}

void walkMp4Boxes(const uchar* data, qsizetype size, TrackMeta& meta, QByteArray* coverOut) {
    qsizetype pos = 0;
    while (pos + 8 <= size) {
        uint64_t boxSize = readBE32(data + pos);
        qsizetype hdrLen = 8;
        if (boxSize == 1 && pos + 16 <= size) {
            boxSize = readBE64(data + pos + 8);
            hdrLen = 16;
        }
        if (boxSize < uint64_t(hdrLen) || pos + qsizetype(boxSize) > size) break;
        const QByteArray id(reinterpret_cast<const char*>(data + pos + 4), 4);
        const uchar* body = data + pos + hdrLen;
        const qsizetype bodyLen = qsizetype(boxSize) - hdrLen;

        if (id == "mvhd" && bodyLen >= 20) {
            const uchar ver = body[0];
            if (ver == 0 && bodyLen >= 20) {
                const uint32_t timescale = readBE32(body + 12);
                const uint32_t duration = readBE32(body + 16);
                if (timescale > 0)
                    meta.durationMs = qint64((double(duration) * 1000.0) / double(timescale));
            } else if (ver == 1 && bodyLen >= 32) {
                const uint32_t timescale = readBE32(body + 20);
                const uint64_t duration = readBE64(body + 24);
                if (timescale > 0)
                    meta.durationMs = qint64((double(duration) * 1000.0) / double(timescale));
            }
        } else if (id == "moov" || id == "udta") {
            walkMp4Boxes(body, bodyLen, meta, coverOut);
        } else if (id == "meta" && bodyLen > 4) {
            // FullBox: 4-byte version/flags precedes child atoms
            walkMp4Boxes(body + 4, bodyLen - 4, meta, coverOut);
        } else if (id == "ilst") {
            parseMp4Ilst(body, bodyLen, meta, coverOut);
        }
        pos += qsizetype(boxSize);
    }
}

void parseMp4(QFile& file, TrackMeta& meta, QByteArray* coverOut) {
    file.seek(0);
    const QByteArray head = file.read(12);
    if (head.size() < 12 || head.mid(4, 4) != "ftyp") return;
    meta.codec = QStringLiteral("AAC / M4A");

    // Scan top-level boxes looking for 'moov'
    file.seek(0);
    while (!file.atEnd()) {
        uchar hdr[8];
        if (file.read(reinterpret_cast<char*>(hdr), 8) != 8) break;
        uint64_t size = readBE32(hdr);
        const QByteArray id(reinterpret_cast<const char*>(hdr + 4), 4);
        qint64 hdrLen = 8;
        if (size == 1) {
            uchar ext[8];
            if (file.read(reinterpret_cast<char*>(ext), 8) != 8) break;
            size = readBE64(ext);
            hdrLen = 16;
        } else if (size == 0) {
            size = uint64_t(file.size() - file.pos() + 8);
        }
        if (size < uint64_t(hdrLen)) break;
        const qint64 bodyLen = qint64(size) - hdrLen;
        if (id == "moov" && bodyLen > 0 && bodyLen <= 16 * 1024 * 1024) {
            const QByteArray moov = file.read(bodyLen);
            walkMp4Boxes(reinterpret_cast<const uchar*>(moov.constData()), moov.size(), meta,
                         coverOut);
            if (meta.durationMs > 0 && meta.bitrateKbps == 0)
                meta.bitrateKbps = int((double(file.size()) * 8.0) / double(meta.durationMs));
            break;
        }
        file.seek(file.pos() + bodyLen);
    }
}

void readInternal(const QString& localPath, TrackMeta& meta, QByteArray* coverOut) {
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly)) return;

    const QString ext = QFileInfo(localPath).suffix().toLower();
    const QByteArray magic = file.read(12);
    file.seek(0);

    if (magic.startsWith("fLaC") || ext == QStringLiteral("flac")) {
        parseFlac(file, meta, coverOut);
    } else if (magic.size() >= 12 && magic.mid(0, 4) == "RIFF" && magic.mid(8, 4) == "WAVE") {
        parseWav(file, meta);
    } else if (magic.size() >= 12 && magic.mid(0, 4) == "FORM" &&
               (magic.mid(8, 4) == "AIFF" || magic.mid(8, 4) == "AIFC")) {
        parseAiff(file, meta);
    } else if (magic.startsWith("OggS") || ext == QStringLiteral("ogg") ||
               ext == QStringLiteral("oga") || ext == QStringLiteral("opus")) {
        parseOgg(file, meta);
    } else if ((magic.size() >= 8 && magic.mid(4, 4) == "ftyp") || ext == QStringLiteral("m4a") ||
               ext == QStringLiteral("m4b") || ext == QStringLiteral("mp4")) {
        parseMp4(file, meta, coverOut);
    } else if (ext == QStringLiteral("mp3") || magic.startsWith("ID3") ||
               (magic.size() >= 2 && uchar(magic[0]) == 0xFF && (uchar(magic[1]) & 0xE0) == 0xE0)) {
        parseMp3(file, meta, coverOut);
    }
    meta.scanned = true;
}

} // namespace

QString findSidecarCover(const QString& localPath) {
    const QFileInfo fi(localPath);
    if (!fi.exists()) return {};
    const QDir dir = fi.absoluteDir();
    static const QStringList kBaseNames = {QStringLiteral("cover"), QStringLiteral("folder"),
                                           QStringLiteral("front"), QStringLiteral("album")};
    static const QStringList kExts = {QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                      QStringLiteral("png"), QStringLiteral("webp")};
    for (const QString& base : kBaseNames) {
        for (const QString& ext : kExts) {
            const QString candidate = dir.filePath(base + QLatin1Char('.') + ext);
            if (QFileInfo::exists(candidate)) return candidate;
        }
    }
    // Case-insensitive match (e.g. Cover.JPG, Folder.png)
    const QStringList entries = dir.entryList(QDir::Files | QDir::Readable);
    for (const QString& name : entries) {
        const QFileInfo entryInfo(name);
        if (kBaseNames.contains(entryInfo.completeBaseName().toLower()) &&
            kExts.contains(entryInfo.suffix().toLower())) {
            return dir.filePath(name);
        }
    }
    return {};
}

TrackMeta readTrackMeta(const QString& localPath) {
    TrackMeta meta;
    readInternal(localPath, meta, nullptr);
    meta.sidecarCoverPath = findSidecarCover(localPath);
    return meta;
}

QByteArray readEmbeddedCoverBytes(const QString& localPath) {
    TrackMeta meta;
    QByteArray bytes;
    readInternal(localPath, meta, &bytes);
    return bytes;
}

} // namespace cyber
