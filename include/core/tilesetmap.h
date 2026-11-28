#ifndef TILESETMAP_H
#define TILESETMAP_H

#include "core/library.h"
#include "core/metatile.h"

#include <QUuid>
#include <QVector>

namespace poryset {

// What one layer of one tileset cell holds.
struct MapEntry {
    enum class Type {
        Empty,    // transparent
        Raw,      // pixels from an imported PNG, not linked to the library
        Metatile, // a library metatile
        Prefab,   // one cell (dx, dy) of a library prefab
    };

    Type type = Type::Empty;
    // Raw: the pixels. Metatile / Prefab: the pixels it last showed (from the PNG
    // when opened, or as last saved), kept so a link to a deleted library item
    // doesn't lose its pixels. Not part of equality for links.
    LayerBlock raw{};
    QUuid ref;         // Metatile / Prefab: the library id
    int dx = 0;        // Prefab: which cell of the prefab
    int dy = 0;
    int instance = 0;  // Metatile / Prefab: the placement this cell layer belongs to
    // Metatile / Prefab: true if this link was loaded from the mapping file or
    // written by the last Save; false for a placement made since. Only links that
    // are on disk can be "out of date". Not part of equality.
    bool onDisk = false;

    static MapEntry empty() { return MapEntry(); }
    static MapEntry rawBlock(const LayerBlock &block);
    static MapEntry metatileLink(const QUuid &id, int instance);
    static MapEntry prefabLink(const QUuid &id, int dx, int dy, int instance);

    bool isLink() const { return type == Type::Metatile || type == Type::Prefab; }
    bool operator==(const MapEntry &o) const;
    bool operator!=(const MapEntry &o) const { return !(*this == o); }
};

// How a linked cell layer compares with the library and the PNG on disk (part 10).
enum class LinkState {
    None,             // not a link (Empty or Raw)
    UpToDate,         // the PNG already shows what Save would write (or the link is new and unsaved)
    OutOfDate,        // the library item was edited since the last Save
    ExternallyEdited, // the PNG was changed outside poryset since the last Save
    Detached,         // the linked prefab or metatile was deleted from the library
};

// A change to one cell layer, with what was there before (for undo).
struct EntryChange {
    int cx = 0;
    int cy = 0;
    Layer layer = Layer::Bottom;
    MapEntry before;
    MapEntry after;
};

// The location-based mapping of a tileset: for every cell and each of its three
// layers, an Empty / Raw / Metatile / Prefab entry. Links are resolved against
// the library, so library edits show up wherever the item is placed.
class TilesetMap {
public:
    TilesetMap() = default;
    TilesetMap(int widthMetatiles, int heightMetatiles); // all Empty

    // From imported PNG pixels: non-empty blocks become Raw, the rest Empty.
    static TilesetMap fromGrid(const MetatileGrid &grid);

    int widthMetatiles() const { return m_width; }
    int heightMetatiles() const { return m_height; }
    bool isNull() const { return m_width == 0 || m_height == 0; }
    bool containsCell(int cx, int cy) const { return cx >= 0 && cy >= 0 && cx < m_width && cy < m_height; }

    const MapEntry &entry(int cx, int cy, Layer layer) const;
    void setEntry(int cx, int cy, Layer layer, const MapEntry &entry);

    // Placement instance numbers only ever increase (shared by all layers).
    int nextInstance() const { return m_nextInstance; }
    void setNextInstance(int next) { m_nextInstance = qMax(1, next); }
    int takeInstance() { return m_nextInstance++; }

    // The pixels a cell layer shows. A link to something no longer in the
    // library shows its last-known pixels and sets *detached.
    LayerBlock resolve(int cx, int cy, Layer layer, const Library &library, bool *detached = nullptr) const;
    // Every cell's three layers, resolved.
    MetatileGrid resolveAll(const Library &library) const;

    // Whether a w x h item placed with its top-left at (cx, cy) stays inside.
    bool fits(int cx, int cy, int w, int h) const;

    // Changes that place an item (w x h cells) at (cx, cy) on one layer: every
    // covered cell layer gets a link with `instance`, including empty prefab cells.
    // The other layers are never touched. Empty if it doesn't fit.
    QVector<EntryChange> planPlace(int cx, int cy, Layer layer, DraftSave::Kind kind, const QUuid &id,
                                   int w, int h, int instance) const;
    // Changes that remove the placement under (cx, cy) on `layer`: every cell
    // layer still holding that instance becomes Empty. A Raw entry clears just itself.
    QVector<EntryChange> planRemoveInstance(int cx, int cy, Layer layer) const;
    // Changes that clear only (cx, cy) on `layer`.
    QVector<EntryChange> planClear(int cx, int cy, Layer layer) const;

    // Applies changes (their `after`), or reverts them (their `before`) when undo is true.
    void apply(const QVector<EntryChange> &changes, bool undo);

    // A copy with a different number of rows: top rows kept, new rows Empty.
    TilesetMap resized(int heightMetatiles) const;
    // Rows at or below `fromRow` that have anything on any layer.
    QVector<int> rowsWithContent(int fromRow) const;

    // blockHash() of what was written for each cell layer at the last Save
    // (empty if never saved). Used to spot PNGs edited outside poryset.
    QString savedHash(int cx, int cy, Layer layer) const;
    void setSavedHash(int cx, int cy, Layer layer, const QString &hash);
    // blockHash() of each cell layer's 16x16 block in the PNG on disk (when opened,
    // or as last written).
    QString pngHash(int cx, int cy, Layer layer) const;
    void setPngHash(int cx, int cy, Layer layer, const QString &hash);
    // After a Save: every link remembers the pixels just written and is on disk.
    void rememberResolved(const MetatileGrid &resolved);

    LinkState linkState(int cx, int cy, Layer layer, const Library &library) const;
    // "Use library version" for an externally edited cell layer: treat the PNG as
    // the saved state, so the link shows as out of date until the next Save.
    void acceptPngAsSaved(int cx, int cy, Layer layer);

    bool operator==(const TilesetMap &o) const;

private:
    int index(int cx, int cy) const { return cy * m_width + cx; }

    int m_width = 0;
    int m_height = 0;
    QVector<MapEntry> m_layers[kLayerCount];
    QVector<QString> m_savedHashes[kLayerCount];
    QVector<QString> m_pngHashes[kLayerCount];
    int m_nextInstance = 1;
};

} // namespace poryset

#endif // TILESETMAP_H
