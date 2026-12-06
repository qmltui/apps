#include "FileBrowserModel.h"

#include "Playlist.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

namespace {

QString formatFileSize(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 K").arg(double(bytes) / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024LL * 1024LL)
        return QStringLiteral("%1 M").arg(double(bytes) / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 G").arg(double(bytes) / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
}

} // namespace

FileBrowserModel::FileBrowserModel(QObject* parent) : QAbstractListModel(parent) {
    const QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (!music.isEmpty() && QFileInfo::exists(music))
        m_currentPath = QDir(music).absolutePath();
    else
        m_currentPath = QDir::homePath();
    rebuild();
}

int FileBrowserModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant FileBrowserModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= int(m_entries.size())) return {};
    const Entry& e = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return e.name;
    case FullPathRole:
        return e.fullPath;
    case IsDirRole:
        return e.isDir;
    case IsPlaylistRole:
        return e.isPlaylist;
    case IsAudioRole:
        return e.isAudio;
    case SizeTextRole:
        return e.sizeText;
    default:
        return {};
    }
}

QHash<int, QByteArray> FileBrowserModel::roleNames() const {
    return {
        {NameRole, QByteArrayLiteral("name")},
        {FullPathRole, QByteArrayLiteral("fullPath")},
        {IsDirRole, QByteArrayLiteral("isDir")},
        {IsPlaylistRole, QByteArrayLiteral("isPlaylist")},
        {IsAudioRole, QByteArrayLiteral("isAudio")},
        {SizeTextRole, QByteArrayLiteral("sizeText")},
    };
}

void FileBrowserModel::setCurrentPath(const QString& path) {
    const QString expanded = cyber::expandUserPath(path);
    const QFileInfo fi(expanded);
    if (!fi.exists() || !fi.isDir()) return;
    const QString canonical = QDir(fi.absoluteFilePath()).absolutePath();
    if (canonical == m_currentPath) return;
    m_currentPath = canonical;
    rebuild();
    emit currentPathChanged();
}

void FileBrowserModel::setFilterText(const QString& text) {
    if (m_filterText == text) return;
    m_filterText = text;
    rebuild();
    emit filterTextChanged();
}

void FileBrowserModel::setShowAllFiles(bool show) {
    if (m_showAllFiles == show) return;
    m_showAllFiles = show;
    rebuild();
    emit showAllFilesChanged();
}

void FileBrowserModel::refresh() {
    rebuild();
}

bool FileBrowserModel::goUp() {
    QDir dir(m_currentPath);
    if (!dir.cdUp()) return false;
    setCurrentPath(dir.absolutePath());
    return true;
}

void FileBrowserModel::jumpToMusicDir() {
    const QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (!music.isEmpty() && QFileInfo::exists(music))
        setCurrentPath(music);
    else
        setCurrentPath(QDir::homePath());
}

void FileBrowserModel::jumpToHomeDir() {
    setCurrentPath(QDir::homePath());
}

QString FileBrowserModel::activateIndex(int index) {
    if (index < 0 || index >= int(m_entries.size())) return {};
    const Entry entry = m_entries.at(index);
    if (entry.isParent) {
        goUp();
        return {};
    }
    if (entry.isDir) {
        setCurrentPath(entry.fullPath);
        return {};
    }
    return entry.fullPath;
}

QString FileBrowserModel::pathAt(int index) const {
    if (index < 0 || index >= int(m_entries.size())) return {};
    return m_entries.at(index).fullPath;
}

bool FileBrowserModel::isDirAt(int index) const {
    if (index < 0 || index >= int(m_entries.size())) return false;
    return m_entries.at(index).isDir;
}

bool FileBrowserModel::isParentAt(int index) const {
    if (index < 0 || index >= int(m_entries.size())) return false;
    return m_entries.at(index).isParent;
}

void FileBrowserModel::rebuild() {
    beginResetModel();
    m_entries.clear();

    QDir dir(m_currentPath);
    const QStringList audioExts = cyber::audioFileExtensions();
    const QStringList playlistExts = cyber::playlistFileExtensions();
    const QString needle = m_filterText.trimmed().toLower();

    QDir parentDir = dir;
    if (parentDir.cdUp()) {
        Entry up;
        up.name = QStringLiteral("..");
        up.fullPath = parentDir.absolutePath();
        up.sizeText = QStringLiteral("<UP>");
        up.isDir = true;
        up.isParent = true;
        m_entries.append(up);
    }

    const QFileInfoList infos =
        dir.entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::Readable,
                          QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

    for (const QFileInfo& fi : infos) {
        const QString name = fi.fileName();
        if (name.startsWith(QLatin1Char('.'))) continue;
        if (!m_showAllFiles && fi.isDir() && name == QStringLiteral("__MACOSX")) continue;
        if (!needle.isEmpty() && !name.toLower().contains(needle)) continue;

        if (fi.isDir()) {
            Entry e;
            e.name = name + QLatin1Char('/');
            e.fullPath = fi.absoluteFilePath();
            e.sizeText = QStringLiteral("<DIR>");
            e.isDir = true;
            m_entries.append(e);
            continue;
        }

        const QString ext = fi.suffix().toLower();
        const bool isAudio = audioExts.contains(ext);
        const bool isPl = playlistExts.contains(ext);
        if (!m_showAllFiles && !isAudio && !isPl) continue;

        Entry e;
        e.name = name;
        e.fullPath = fi.absoluteFilePath();
        e.sizeText = isPl ? QStringLiteral("<PLS>") : formatFileSize(fi.size());
        e.isAudio = isAudio;
        e.isPlaylist = isPl;
        m_entries.append(e);
    }

    endResetModel();
    emit countChanged();
}
