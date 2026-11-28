#include "core/config.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>

namespace poryset {

namespace {
const QString kRecentKey = QStringLiteral("recent_tilesets");

// "key=value" -> key (trimmed); empty for comments, blank and malformed lines.
QString keyOf(const QString &line) {
    const QString trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) return QString();
    const int eq = trimmed.indexOf(QLatin1Char('='));
    if (eq <= 0) return QString();
    return trimmed.left(eq).trimmed();
}
}

Config::Config(const QString &filePath) : m_filePath(filePath) {}

QString Config::defaultFilePath() {
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("poryset.cfg"));
}

bool Config::load() {
    m_lines.clear();
    QFile file(m_filePath);
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    QTextStream in(&file);
    while (!in.atEnd()) {
        m_lines << in.readLine();
    }
    return true;
}

bool Config::save() const {
    QDir().mkpath(QFileInfo(m_filePath).absolutePath());
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    QTextStream out(&file);
    for (const QString &line : m_lines) {
        out << line << '\n';
    }
    out.flush();
    return file.commit();
}

QString Config::value(const QString &key, const QString &defaultValue) const {
    for (const QString &line : m_lines) {
        if (keyOf(line) == key) {
            return line.mid(line.indexOf(QLatin1Char('=')) + 1).trimmed();
        }
    }
    return defaultValue;
}

void Config::setValue(const QString &key, const QString &value) {
    const QString line = key + QLatin1Char('=') + value;
    for (QString &existing : m_lines) {
        if (keyOf(existing) == key) {
            existing = line;
            return;
        }
    }
    m_lines << line;
}

int Config::intValue(const QString &key, int defaultValue) const {
    bool ok = false;
    const int v = value(key).toInt(&ok);
    return ok ? v : defaultValue;
}

QStringList Config::list(const QString &key) const {
    return value(key).split(QLatin1Char(';'), Qt::SkipEmptyParts);
}

void Config::setList(const QString &key, const QStringList &values) {
    setValue(key, values.join(QLatin1Char(';')));
}

QStringList Config::recentTilesets() const {
    return list(kRecentKey);
}

void Config::addRecentTileset(const QString &folderPath) {
    QStringList recent = recentTilesets();
    recent.removeAll(folderPath);
    recent.prepend(folderPath);
    while (recent.size() > kMaxRecent) recent.removeLast();
    setList(kRecentKey, recent);
}

void Config::removeRecentTileset(const QString &folderPath) {
    QStringList recent = recentTilesets();
    recent.removeAll(folderPath);
    setList(kRecentKey, recent);
}

void Config::clearRecentTilesets() {
    setList(kRecentKey, {});
}

} // namespace poryset
