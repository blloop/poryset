#ifndef TILESETMAP_H
#define TILESETMAP_H

#include "core/metatile.h"

#include <QVector>

namespace poryset {

// What one layer of one tileset cell holds: plain pixels. Placing a metatile
// copies its pixels in; nothing stays linked to the library.
struct MapEntry {
    enum class Type {
        Empty, // transparent
        Raw,   // pixels
    };

    Type type = Type::Empty;
    LayerBlock raw{};
    // The placement (made since the tileset was opened) these pixels came from,
    // so right-click can remove the whole placement. 0 = none. Never saved.
    int instance = 0;

    static MapEntry empty() { return MapEntry(); }
    // Empty if the block is fully transparent.
    static MapEntry fromBlock(const LayerBlock &block, int instance = 0);

    bool operator==(const MapEntry &o) const;
    bool operator!=(const MapEntry &o) const { return !(*this == o); }
};

// A change to one cell layer, with what was there before (for undo).
struct EntryChange {
    int cx = 0;
    int cy = 0;
    Layer layer = Layer::Bottom;
    MapEntry before;
    MapEntry after;
};

// The contents of a tileset: for every cell, the pixels on each of its three layers.
class TilesetMap {
public:
    TilesetMap() = default;
    TilesetMap(int widthMetatiles, int heightMetatiles); // all Empty

    // From PNG pixels.
    static TilesetMap fromGrid(const MetatileGrid &grid);

    int widthMetatiles() const { return m_width; }
    int heightMetatiles() const { return m_height; }
    bool isNull() const { return m_width == 0 || m_height == 0; }
    bool containsCell(int cx, int cy) const { return cx >= 0 && cy >= 0 && cx < m_width && cy < m_height; }

    const MapEntry &entry(int cx, int cy, Layer layer) const;
    void setEntry(int cx, int cy, Layer layer, const MapEntry &entry);

    // Placement instance numbers only ever increase (shared by all layers).
    int takeInstance() { return m_nextInstance++; }

    // Every cell's three layers, as pixels.
    MetatileGrid toGrid() const;

    // Whether a w x h item placed with its top-left at (cx, cy) stays inside.
    bool fits(int cx, int cy, int w, int h) const;

    // Changes that copy `pixels` onto `layer` with their top-left at (cx, cy).
    // Every covered cell layer is replaced, including by the item's empty cells.
    // The other layers are never touched. Empty if it doesn't fit.
    QVector<EntryChange> planPlace(int cx, int cy, Layer layer, const LayerGrid &pixels, int instance) const;
    // Changes that remove the placement under (cx, cy) on `layer`: every cell
    // layer from that placement becomes Empty. Pixels not from a placement made
    // since opening clear just their own cell.
    QVector<EntryChange> planRemoveInstance(int cx, int cy, Layer layer) const;
    // Changes that clear only (cx, cy) on `layer`.
    QVector<EntryChange> planClear(int cx, int cy, Layer layer) const;

    // Applies changes (their `after`), or reverts them (their `before`) when undo is true.
    void apply(const QVector<EntryChange> &changes, bool undo);

    // A copy with a different number of rows: top rows kept, new rows Empty.
    TilesetMap resized(int heightMetatiles) const;
    // Rows at or below `fromRow` that have anything on any layer.
    QVector<int> rowsWithContent(int fromRow) const;

private:
    int index(int cx, int cy) const { return cy * m_width + cx; }

    int m_width = 0;
    int m_height = 0;
    QVector<MapEntry> m_layers[kLayerCount];
    int m_nextInstance = 1;
};

} // namespace poryset

#endif // TILESETMAP_H
