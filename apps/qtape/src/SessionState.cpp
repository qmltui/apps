#include "SessionState.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

SessionState::SessionState(QObject* parent) : QObject(parent) {
    const QString cfgDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (!cfgDir.isEmpty()) m_filePath = QDir(cfgDir).filePath(QStringLiteral("qtape.ini"));
}

void SessionState::setEnabled(bool enabled) {
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    emit enabledChanged();
}

void SessionState::setFilePath(const QString& path) {
    if (m_filePath == path) return;
    m_filePath = path;
    emit filePathChanged();
}

QVariantMap SessionState::load() const {
    if (!m_enabled || m_filePath.isEmpty() || !QFileInfo::exists(m_filePath)) return {};

    QSettings settings(m_filePath, QSettings::IniFormat);
    QVariantMap out;
    const QStringList keys = settings.allKeys();
    for (const QString& key : keys)
        out.insert(key, settings.value(key));
    return out;
}

void SessionState::save(const QVariantMap& state) const {
    if (!m_enabled || m_filePath.isEmpty()) return;

    const QFileInfo fi(m_filePath);
    QDir().mkpath(fi.absolutePath());

    QSettings settings(m_filePath, QSettings::IniFormat);
    for (auto it = state.constBegin(); it != state.constEnd(); ++it)
        settings.setValue(it.key(), it.value());
    settings.sync();
}
