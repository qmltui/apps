#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>
#include <QString>
#include <QVector>

// Offline synchronized lyrics model parsing standard .lrc sidecar files (or
// embedded USLT/LYRICS text). Tracks the active line index against playback
// position and supports click-to-seek via timeAt().
class LyricsModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool hasLyrics READ hasLyrics NOTIFY lyricsChanged)
    Q_PROPERTY(bool synced READ synced NOTIFY lyricsChanged)
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY activeIndexChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY lyricsChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY lyricsChanged)

public:
    enum Roles {
        TimeMsRole = Qt::UserRole + 1,
        TextRole,
        TimeTextRole,
    };

    explicit LyricsModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    bool hasLyrics() const { return !m_lines.isEmpty(); }
    bool synced() const { return m_synced; }
    int activeIndex() const { return m_activeIndex; }
    QString sourceLabel() const { return m_sourceLabel; }

    void clear();
    bool loadFromLrcText(const QString& text, const QString& sourceLabel);
    bool loadForAudioFile(const QString& audioLocalPath, const QString& embeddedLyrics = {});
    void loadDemoLyrics(int presetIndex);
    void updatePosition(qint64 positionMs);

    Q_INVOKABLE qint64 timeAt(int index) const;

signals:
    void lyricsChanged();
    void activeIndexChanged();

private:
    struct Line {
        qint64 timeMs = -1;
        QString text;
    };

    QVector<Line> m_lines;
    bool m_synced = false;
    int m_activeIndex = -1;
    QString m_sourceLabel;
};
