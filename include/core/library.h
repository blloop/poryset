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

constexpr int kPrefabMaxWidth = 8;   // metatiles (the tileset width)
constexpr int kPrefabMaxHeight = 64; // metatiles
constexpr int kPrefabMaxNameLength = 64;

// A library metatile: one 16x16 block of a single layer (256 pixels).
struct LibraryMetatile {
    QUuid id;
    LayerBlock pixels;
    // Made on purpose as a single 1x1 metatile (not only extracted from a prefab).
    // Changing it from inside a prefab then counts as a shared change.
    bool standalone = false;
    QDateTime created;
    QDateTime modified;
};

struct LibraryPrefab {
    QUuid id;
    QString name;
    int width = 1;  // metatiles
    int height = 1; // metatiles
    QVector<std::optional<QUuid>> cells; // row-major, width * height; nullopt = empty metatile
    QDateTime created;
    QDateTime modified;
};

// A prefab or metatile being edited, ready to be saved into the library.
struct DraftSave {
    enum class Kind { Prefab, Metatile };
    Kind kind = Kind::Prefab;
    QUuid id;          // the existing prefab/metatile; null when it's new
    QString name;      // prefabs only
    LayerGrid grid;    // the painted pixels (1x1 for a metatile)
    // Prefabs only: the cells' metatile ids as they were when the draft was
    // loaded (empty for a new prefab). Used to update metatiles in place.
    QVector<std::optional<QUuid>> originalCells;
};

// A metatile that a save would change in place although other prefabs use it.
struct SharedMetatileChange {
    QUuid metatileId;
    QStringList otherPrefabNames;
    bool standalone = false; // it's also a standalone metatile
};

// What to do with a changed metatile that other prefabs also use.
enum class SharedEditPolicy {
    UpdateEverywhere, // keep the metatile and change its pixels for everyone
    OnlyThisPrefab,   // give this prefab its own new metatile instead
};

struct DraftSaveResult {
    bool ok = false;
    QString error;
    QUuid id;                     // the saved prefab or metatile
    bool matchedExisting = false; // a new metatile was identical to this existing one; nothing was added
    int createdMetatiles = 0;
    int updatedMetatiles = 0;
};

// The machine-wide store of metatiles and prefabs, saved as JSON.
// Every change is written to disk straight away; if the write fails, the
// change is not applied.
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

    const QVector<LibraryMetatile> &metatiles() const { return m_state.metatiles; }
    const QVector<LibraryPrefab> &prefabs() const { return m_state.prefabs; }
    const LibraryMetatile *metatile(const QUuid &id) const;
    const LibraryPrefab *prefab(const QUuid &id) const;
    QVector<QUuid> prefabsUsingMetatile(const QUuid &metatileId) const;

    // The prefab's pixels as a single-layer grid; empty cells are transparent.
    LayerGrid prefabGrid(const LibraryPrefab &prefab) const;

    // Empty string if `name` is acceptable for a prefab (ignoring the prefab `ignoreId`).
    QString validatePrefabName(const QString &name, const QUuid &ignoreId = QUuid()) const;

    // Mutations. Each saves to disk; on failure returns false/nullopt, sets *error
    // and leaves the library unchanged.
    std::optional<QUuid> addPrefab(LibraryPrefab prefab, QString *error = nullptr);
    bool updatePrefab(const LibraryPrefab &prefab, QString *error = nullptr);
    bool renamePrefab(const QUuid &id, const QString &newName, QString *error = nullptr);
    std::optional<QUuid> duplicatePrefab(const QUuid &id, QString *error = nullptr);
    // Removes the prefab only; its metatiles are kept.
    bool removePrefab(const QUuid &id, QString *error = nullptr);
    // Refused while any prefab uses the metatile (the error names them).
    bool removeMetatile(const QUuid &id, QString *error = nullptr);

    // A metatile with exactly these pixels, if the library has one.
    std::optional<QUuid> findMetatile(const LayerBlock &pixels) const;

    // The shared metatiles that saving `draft` would change in place. If this
    // isn't empty, ask the user which SharedEditPolicy to use.
    QVector<SharedMetatileChange> sharedChanges(const DraftSave &draft) const;

    // Saves a painted prefab or metatile:
    // - each non-empty cell becomes a metatile, reusing one with identical pixels;
    // - a changed cell keeps its metatile and updates it in place when every cell
    //   using it changed the same way and no other prefab uses it (or `policy`
    //   is UpdateEverywhere); otherwise it gets a different metatile;
    // - a new 1x1 metatile identical to an existing one isn't added
    //   (matchedExisting is set and id is the existing one).
    DraftSaveResult saveDraft(const DraftSave &draft, SharedEditPolicy policy = SharedEditPolicy::OnlyThisPrefab);

signals:
    void changed();

private:
    struct State {
        QVector<LibraryMetatile> metatiles;
        QVector<LibraryPrefab> prefabs;
    };

    bool commit(const State &next, QString *error);
    bool writeFile(const State &state, QString *error) const;
    bool checkWritable(QString *error) const;
    QString validatePrefab(const LibraryPrefab &prefab, const State &state) const;
    QString uniqueCopyName(const QString &name) const;

    // For a prefab draft: the in-place updates allowed under `policy`, and the
    // shared ones that need the user's choice.
    struct CellPlan {
        QVector<std::optional<QUuid>> keep;   // per cell: reuse this id as is
        QHash<QUuid, LayerBlock> inPlace; // metatile id -> new pixels
        QVector<SharedMetatileChange> shared;
    };
    CellPlan planPrefabCells(const DraftSave &draft, SharedEditPolicy policy) const;

    QString m_filePath;
    State m_state;
    QStringList m_loadWarnings;
    bool m_readOnly = false;
};

} // namespace poryset

#endif // LIBRARY_H
