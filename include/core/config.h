#ifndef CONFIG_H
#define CONFIG_H

#include <QString>
#include <QStringList>

namespace poryset {

// App settings in a porymap-style text file: one `key=value` per line, `#`
// starts a comment. Lines this version doesn't know are kept when saving.
class Config {
public:
    explicit Config(const QString &filePath);

    // <AppDataLocation>/poryset.cfg
    static QString defaultFilePath();
    QString filePath() const { return m_filePath; }

    bool load();        // a missing file is fine (all defaults)
    bool save() const;  // atomic

    QString value(const QString &key, const QString &defaultValue = QString()) const;
    void setValue(const QString &key, const QString &value);
    int intValue(const QString &key, int defaultValue) const;

    // Lists are stored joined with ';'.
    QStringList list(const QString &key) const;
    void setList(const QString &key, const QStringList &values);

    // Recent tilesets: newest first, no duplicates, at most kMaxRecent.
    static constexpr int kMaxRecent = 10;
    QStringList recentTilesets() const;
    void addRecentTileset(const QString &folderPath);
    void removeRecentTileset(const QString &folderPath);
    void clearRecentTilesets();

private:
    QString m_filePath;
    QStringList m_lines; // the file's lines, in order (comments and unknown keys included)
};

} // namespace poryset

#endif // CONFIG_H
