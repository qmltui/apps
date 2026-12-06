#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>
#include <QString>
#include <QVector>

// Directory listing model for the interactive Load / Browse Media dialog.
// Displays parent navigation (".."), subdirectories, audio files, and playlists
// (.m3u/.m3u8/.pls) without blocking on external tooling.
class FileBrowserModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString currentPath READ currentPath WRITE setCurrentPath NOTIFY currentPathChanged)
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
    Q_PROPERTY(bool showAllFiles READ showAllFiles WRITE setShowAllFiles NOTIFY showAllFilesChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        FullPathRole,
        IsDirRole,
        IsPlaylistRole,
        IsAudioRole,
        SizeTextRole,
    };

    explicit FileBrowserModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString currentPath() const { return m_currentPath; }
    void setCurrentPath(const QString& path);

    QString filterText() const { return m_filterText; }
    void setFilterText(const QString& text);

    bool showAllFiles() const { return m_showAllFiles; }
    void setShowAllFiles(bool show);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool goUp();
    Q_INVOKABLE void jumpToMusicDir();
    Q_INVOKABLE void jumpToHomeDir();
    // If index is a directory, navigates into it and returns an empty string.
    // Otherwise returns the full path of the selected file.
    Q_INVOKABLE QString activateIndex(int index);
    Q_INVOKABLE QString pathAt(int index) const;
    Q_INVOKABLE bool isDirAt(int index) const;
    Q_INVOKABLE bool isParentAt(int index) const;

signals:
    void currentPathChanged();
    void filterTextChanged();
    void showAllFilesChanged();
    void countChanged();

private:
    struct Entry {
        QString name;
        QString fullPath;
        QString sizeText;
        bool isDir = false;
        bool isParent = false;
        bool isPlaylist = false;
        bool isAudio = false;
    };

    void rebuild();

    QString m_currentPath;
    QString m_filterText;
    bool m_showAllFiles = false;
    QVector<Entry> m_entries;
};
