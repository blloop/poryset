#ifndef TILESETSESSION_H
#define TILESETSESSION_H

#include "core/library.h"
#include "core/tilesetfile.h"
#include "core/tilesetmap.h"

#include <QObject>
#include <QSize>
#include <QString>

class QUndoStack;

// The open tileset: its name and folder, its placement map, the pixels that map
// resolves to, and its undo history. Placing and removing go through here so
// every change is one undo step.
class TilesetSession : public QObject {
    Q_OBJECT

public:
    explicit TilesetSession(poryset::Library *library, QObject *parent = nullptr);

    // Starts a session from imported PNG pixels (every non-empty block is Raw).
    void open(const QString &name, const QString &folderPath, const poryset::MetatileGrid &pngPixels);
    // Starts a session from a loaded tileset folder (PNGs plus mapping). It starts
    // modified if the import had to adjust pixels, so the next Save writes them.
    void open(const poryset::TilesetFile::LoadResult &loaded);
    void close();

    // Writes the PNGs and poryset/tileset.json to the tileset's folder.
    bool save(QString *error);
    // Writes them to another folder, which becomes the tileset's folder.
    bool saveAs(const QString &folderPath, const QString &name, QString *error);
    // Changes the height (a multiple of 64 px) as one undoable step.
    bool resize(int heightPx);

    // The mapping on disk couldn't be used, so Save is refused (Save As works).
    bool isReadOnly() const { return m_readOnly; }
    QString readOnlyReason() const { return m_readOnlyReason; }

    bool isOpen() const { return !m_map.isNull(); }
    QString name() const { return m_name; }
    QString folderPath() const { return m_folderPath; }
    const poryset::TilesetMap &map() const { return m_map; }
    const poryset::MetatileGrid &resolved() const { return m_resolved; }
    QUndoStack *undoStack() const { return m_undoStack; }
    bool isModified() const;

    // Places a library item with its top-left at (cx, cy) on `layer`. Returns
    // false (and does nothing) if it doesn't fit or the item is gone.
    bool place(int cx, int cy, poryset::Layer layer, poryset::DraftSave::Kind kind, const QUuid &id);
    // Removes the placement under (cx, cy) on `layer`. False if there was nothing to remove.
    bool removePlacementAt(int cx, int cy, poryset::Layer layer);
    // Clears only (cx, cy) on `layer`. False if it was already empty.
    bool clearCellLayer(int cx, int cy, poryset::Layer layer);

    // The size (in cells) of a library item, or an invalid size if it's gone.
    QSize itemSize(poryset::DraftSave::Kind kind, const QUuid &id) const;
    // A library item's pixels.
    poryset::LayerGrid itemPixels(poryset::DraftSave::Kind kind, const QUuid &id) const;

    // Short description of what a cell layer holds, e.g. `Prefab "Garden" (1,0) #7`,
    // plus its link state when that needs attention (e.g. " — out of date").
    QString describe(int cx, int cy, poryset::Layer layer) const;

    // Link states (part 10), worked out whenever the resolved pixels change.
    struct LinkStats {
        int outOfDate = 0;
        int externallyEdited = 0;
        int detached = 0;
    };
    LinkStats linkStats() const { return m_stats; }
    poryset::LinkState linkState(int cx, int cy, poryset::Layer layer) const;

    // For cell layers changed outside poryset: turn them into raw pixels as they are
    // in the PNG (one undoable step)...
    void keepExternalEdits();
    // ...or keep the links, so the next Save writes the library version over them.
    void useLibraryVersion();

    // Used by the undo commands.
    void applyChanges(const QVector<poryset::EntryChange> &changes, bool undo);

signals:
    // The resolved pixels changed (a placement, an undo, or a library edit).
    void contentChanged();
    void modifiedChanged(bool modified);

private:
    void reresolve();
    void setForceModified(bool on);

    poryset::Library *m_library;
    QUndoStack *m_undoStack;
    QString m_name;
    QString m_folderPath;
    poryset::TilesetMap m_map;
    poryset::MetatileGrid m_resolved;
    bool m_readOnly = false;
    QString m_readOnlyReason;
    bool m_forceModified = false; // e.g. the import adjusted pixels that haven't been saved yet
    LinkStats m_stats;
public:
    // Used by the resize command.
    void replaceMap(const poryset::TilesetMap &map);
};

#endif // TILESETSESSION_H
