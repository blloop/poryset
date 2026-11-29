#ifndef TILESETSESSION_H
#define TILESETSESSION_H

#include "core/library.h"
#include "core/tilesetfile.h"
#include "core/tilesetmap.h"

#include <QObject>
#include <QSize>
#include <QString>

class QUndoStack;

// The open tileset: its name and folder, its pixels on each layer, and its undo
// history. Placing and removing go through here so every change is one undo step.
// Placing a library item copies its pixels in; later library edits don't change
// the tileset.
class TilesetSession : public QObject {
    Q_OBJECT

public:
    explicit TilesetSession(poryset::Library *library, QObject *parent = nullptr);

    // Starts a session from imported PNG pixels.
    void open(const QString &name, const QString &folderPath, const poryset::MetatileGrid &pngPixels);
    // Starts a session from a loaded tileset folder. It starts modified if the
    // import had to adjust pixels, so the next Save writes them.
    void open(const poryset::TilesetFile::LoadResult &loaded);
    void close();

    // Writes the three PNGs to the tileset's folder.
    bool save(QString *error);
    // Writes them to another folder, which becomes the tileset's folder.
    bool saveAs(const QString &folderPath, const QString &name, QString *error);
    // Changes the height (a multiple of 64 px) as one undoable step.
    bool resize(int heightPx);

    bool isOpen() const { return !m_map.isNull(); }
    QString name() const { return m_name; }
    QString folderPath() const { return m_folderPath; }
    const poryset::TilesetMap &map() const { return m_map; }
    // The pixels of all three layers.
    const poryset::MetatileGrid &pixels() const { return m_pixels; }
    QUndoStack *undoStack() const { return m_undoStack; }
    bool isModified() const;

    // Stamps a tilemap selection onto `layer` with its top-left at (cx, cy), as one
    // undo step. Empty slots in the selection place as transparent. Returns false
    // (and does nothing) if it doesn't fit or the selection is empty.
    bool place(int cx, int cy, poryset::Layer layer, const poryset::MetatileSelection &selection);
    // Removes the placement (made since opening) under (cx, cy) on `layer`, or
    // just that cell's pixels if they aren't from one. False if there was nothing to remove.
    bool removePlacementAt(int cx, int cy, poryset::Layer layer);
    // Clears only (cx, cy) on `layer`. False if it was already empty.
    bool clearCellLayer(int cx, int cy, poryset::Layer layer);


    // Used by the undo commands.
    void applyChanges(const QVector<poryset::EntryChange> &changes, bool undo);

signals:
    // The pixels changed (a placement, an undo, or a resize).
    void contentChanged();
    void modifiedChanged(bool modified);

private:
    void refreshPixels();

    poryset::Library *m_library;
    QUndoStack *m_undoStack;
    QString m_name;
    QString m_folderPath;
    poryset::TilesetMap m_map;
    poryset::MetatileGrid m_pixels;
    bool m_forceModified = false; // the import adjusted pixels that haven't been saved yet
public:
    // Used by the resize command.
    void replaceMap(const poryset::TilesetMap &map);
};

#endif // TILESETSESSION_H
