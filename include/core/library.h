#ifndef LIBRARY_H
#define LIBRARY_H

#include "core/metatile.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUuid>
#include <QVector>

#include <optional>

namespace poryset {

// A library metatile: one 16x16 block of a single layer (256 pixels).
struct LibraryMetatile {
    QUuid id;
    LayerBlock pixels;
    QDateTime created;
    QDateTime modified;
};

// A rectangle of metatiles chosen in the tilemap, row-major (width x height). A
// null id is an empty slot past the last metatile; it places as transparent.
struct MetatileSelection {
    int width = 0;
    int height = 0;
    QVector<QUuid> ids;
    bool isEmpty() const { return width <= 0 || height <= 0; }
};

struct MetatileBatchResult {
    bool ok = false;
    QString error;
    int added = 0;
    int updated = 0;
    // New metatiles identical to one already in the library: not added; maps the
    // new id to the existing one.
    QHash<QUuid, QUuid> merged;
};

struct MetatileSaveResult {
    bool ok = false;
    QString error;
    QUuid id;                     // the saved metatile
    bool matchedExisting = false; // a new metatile was identical to this existing one; nothing was added
};

// The machine-wide store of metatiles, saved as JSON. Every change is written to
// disk straight away; if the write fails, the change is not applied.
class Library : public QObject {
    Q_OBJECT

public:
    enum class LoadStatus {
        Loaded,       // read successfully (possibly with warnings)
        Missing,      // no file yet: empty library
        Corrupt,      // unreadable: renamed to library.json.corrupt-<timestamp>, empty library
        NewerVersion, // written by a newer poryset: loaded best-effort, read-only
    };

    static constexpr int kFormatVersion = 1;

    explicit Library(const QString &filePath, QObject *parent = nullptr);

    // <AppDataLocation>/library.json
    static QString defaultFilePath();

    QString filePath() const { return m_filePath; }

    LoadStatus load();
    // Problems found by the last load(), for showing to the user.
    QStringList loadWarnings() const { return m_loadWarnings; }
    bool isReadOnly() const { return m_readOnly; }

    const QVector<LibraryMetatile> &metatiles() const { return m_metatiles; }
    const LibraryMetatile *metatile(const QUuid &id) const;
    // A metatile with exactly these pixels, if the library has one.
    std::optional<QUuid> findMetatile(const LayerBlock &pixels) const;
    // The selection's pixels; empty slots and missing metatiles are transparent.
    // A null grid if the selection is empty.
    LayerGrid selectionGrid(const MetatileSelection &selection) const;

    // Saves a painted metatile. With a null `id` it's added, unless an identical
    // metatile already exists (then matchedExisting is set and id is that one).
    // Otherwise the metatile `id` gets the new pixels. Fully transparent pixels
    // are refused.
    MetatileSaveResult saveMetatile(const QUuid &id, const LayerBlock &pixels);
    // Saves several metatiles in one write: each one whose id is in the library gets
    // the new pixels, and the others are added with their ids (unless identical to
    // one already there; see MetatileBatchResult::merged). Refused as a whole if any
    // of them is fully transparent.
    MetatileBatchResult saveMetatiles(const QVector<LibraryMetatile> &metatiles);
    bool removeMetatile(const QUuid &id, QString *error = nullptr);

signals:
    void changed();

private:
    bool commit(const QVector<LibraryMetatile> &next, QString *error);
    bool writeFile(const QVector<LibraryMetatile> &metatiles, QString *error) const;
    bool checkWritable(QString *error) const;

    QString m_filePath;
    QVector<LibraryMetatile> m_metatiles;
    QStringList m_loadWarnings;
    bool m_readOnly = false;
};

} // namespace poryset

#endif // LIBRARY_H
