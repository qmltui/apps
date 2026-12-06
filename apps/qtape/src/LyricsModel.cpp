#include "LyricsModel.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>

namespace {

QString formatTimestamp(qint64 ms) {
    if (ms < 0) return {};
    const qint64 secs = ms / 1000;
    return QStringLiteral("%1:%2")
        .arg(secs / 60, 2, 10, QLatin1Char('0'))
        .arg(secs % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

LyricsModel::LyricsModel(QObject* parent) : QAbstractListModel(parent) {}

int LyricsModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(m_lines.size());
}

QVariant LyricsModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= int(m_lines.size())) return {};
    const Line& l = m_lines.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case TextRole:
        return l.text;
    case TimeMsRole:
        return l.timeMs;
    case TimeTextRole:
        return formatTimestamp(l.timeMs);
    default:
        return {};
    }
}

QHash<int, QByteArray> LyricsModel::roleNames() const {
    return {
        {TimeMsRole, QByteArrayLiteral("timeMs")},
        {TextRole, QByteArrayLiteral("text")},
        {TimeTextRole, QByteArrayLiteral("timeText")},
    };
}

void LyricsModel::clear() {
    if (m_lines.isEmpty() && m_activeIndex == -1 && m_sourceLabel.isEmpty()) return;
    beginResetModel();
    m_lines.clear();
    m_synced = false;
    m_activeIndex = -1;
    m_sourceLabel.clear();
    endResetModel();
    emit lyricsChanged();
    emit activeIndexChanged();
}

bool LyricsModel::loadFromLrcText(const QString& text, const QString& sourceLabel) {
    static const QRegularExpression kTimeRe(
        QStringLiteral(R"(\[(\d{1,3}):(\d{2})(?:[.:](\d{1,3}))?\])"));
    static const QRegularExpression kOffsetRe(QStringLiteral(R"(^\[offset:\s*([+-]?\d+)\]$)"),
                                              QRegularExpression::CaseInsensitiveOption);

    qint64 offsetMs = 0;
    QVector<Line> timed;
    QVector<Line> plain;

    const QStringList rawLines = text.split(QLatin1Char('\n'));
    for (QString raw : rawLines) {
        raw = raw.trimmed();
        if (raw.isEmpty()) continue;

        const QRegularExpressionMatch offMatch = kOffsetRe.match(raw);
        if (offMatch.hasMatch()) {
            offsetMs = offMatch.captured(1).toLongLong();
            continue;
        }

        // Collect all [mm:ss.xx] tags on this line (supports repeated chorus timestamps)
        QVector<qint64> timestamps;
        qsizetype lastTagEnd = 0;
        auto it = kTimeRe.globalMatch(raw);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const qint64 mins = m.captured(1).toLongLong();
            const qint64 secs = m.captured(2).toLongLong();
            qint64 fracMs = 0;
            const QString frac = m.captured(3);
            if (frac.size() == 1)
                fracMs = frac.toLongLong() * 100;
            else if (frac.size() == 2)
                fracMs = frac.toLongLong() * 10;
            else if (frac.size() == 3)
                fracMs = frac.toLongLong();
            timestamps.append(std::max<qint64>(0, (mins * 60 + secs) * 1000 + fracMs + offsetMs));
            lastTagEnd = m.capturedEnd();
        }

        if (!timestamps.isEmpty()) {
            const QString body = raw.mid(lastTagEnd).trimmed();
            for (qint64 ts : timestamps)
                timed.append(Line{ts, body.isEmpty() ? QStringLiteral("♪") : body});
        } else if (!raw.startsWith(QLatin1Char('[')) || !raw.endsWith(QLatin1Char(']'))) {
            plain.append(Line{-1, raw});
        }
    }

    beginResetModel();
    m_lines.clear();
    m_activeIndex = -1;
    if (!timed.isEmpty()) {
        std::stable_sort(timed.begin(), timed.end(),
                         [](const Line& a, const Line& b) { return a.timeMs < b.timeMs; });
        m_lines = std::move(timed);
        m_synced = true;
    } else if (!plain.isEmpty()) {
        m_lines = std::move(plain);
        m_synced = false;
    }
    m_sourceLabel = m_lines.isEmpty() ? QString() : sourceLabel;
    endResetModel();
    emit lyricsChanged();
    emit activeIndexChanged();
    return !m_lines.isEmpty();
}

bool LyricsModel::loadForAudioFile(const QString& audioLocalPath, const QString& embeddedLyrics) {
    const QFileInfo fi(audioLocalPath);
    if (fi.exists()) {
        const QString lrcPath =
            fi.absoluteDir().filePath(fi.completeBaseName() + QStringLiteral(".lrc"));
        QFile f(lrcPath);
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString content = QString::fromUtf8(f.readAll());
            if (loadFromLrcText(content, QFileInfo(lrcPath).fileName())) return true;
        }
    }
    if (!embeddedLyrics.trimmed().isEmpty())
        return loadFromLrcText(embeddedLyrics, QStringLiteral("Embedded Tag"));

    clear();
    return false;
}

void LyricsModel::loadDemoLyrics(int presetIndex) {
    if (presetIndex == 0) {
        const QString demoLrc =
            QStringLiteral("[00:00.00]♪ Synthwave Runner — Neon Pulse (138 BPM) ♪\n"
                           "[00:04.00]Tape heads spin up on a midnight grid\n"
                           "[00:08.50]Phosphor green lines where the shadows hid\n"
                           "[00:13.00]Twenty-four bands climbing up the rack\n"
                           "[00:17.50]Zero telemetry, pure analog track\n"
                           "[00:22.00]Braille scopes lock on the rising wave\n"
                           "[00:26.50]Ten-band chrome EQ built to misbehave\n"
                           "[00:31.00]♪ Driving bassline · 138 BPM ♪\n"
                           "[00:40.00]Drop a .lrc file beside any song\n"
                           "[00:45.00]Click any lyric line to jump along\n"
                           "[00:52.00]Press 0 for Shade Mode inside tmux split\n"
                           "[00:58.00]Or launch --monitor when the speakers hit\n");
        loadFromLrcText(demoLrc, QStringLiteral("demo_synth.lrc"));
        return;
    }
    clear();
}

void LyricsModel::updatePosition(qint64 positionMs) {
    if (!m_synced || m_lines.isEmpty()) return;
    int nextIdx = -1;
    for (int i = 0; i < int(m_lines.size()); ++i) {
        if (m_lines[i].timeMs <= positionMs)
            nextIdx = i;
        else
            break;
    }
    if (nextIdx == m_activeIndex) return;
    m_activeIndex = nextIdx;
    emit activeIndexChanged();
}

qint64 LyricsModel::timeAt(int index) const {
    if (index < 0 || index >= int(m_lines.size())) return -1;
    return m_lines.at(index).timeMs;
}
