#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QVariantMap>

// Persists user preferences and last playback session in an INI file under
// QStandardPaths::AppConfigLocation (qtape.ini). Disabled automatically in
// headless Runner scenarios and when --no-state is passed.
class SessionState : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(QString filePath READ filePath WRITE setFilePath NOTIFY filePathChanged)

public:
    explicit SessionState(QObject* parent = nullptr);

    bool enabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    QString filePath() const { return m_filePath; }
    void setFilePath(const QString& path);

    Q_INVOKABLE QVariantMap load() const;
    Q_INVOKABLE void save(const QVariantMap& state) const;

signals:
    void enabledChanged();
    void filePathChanged();

private:
    bool m_enabled = true;
    QString m_filePath;
};
