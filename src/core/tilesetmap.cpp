#include "core/tilesetmap.h"

namespace poryset {

MapEntry MapEntry::fromBlock(const LayerBlock &block, int instance) {
    MapEntry e;
    if (!isBlockEmpty(block)) {
        e.type = Type::Raw;
        e.raw = block;
    }
    e.instance = instance;
    return e;
}

bool MapEntry::operator==(const MapEntry &o) const {
    if (type != o.type || instance != o.instance) return false;
    return type == Type::Empty || raw == o.raw;
}

// ---------------------------------------------------------------------------

TilesetMap::TilesetMap(int widthMetatiles, int heightMetatiles)
    : m_width(qMax(0, widthMetatiles)),
      m_height(qMax(0, heightMetatiles)) {
    for (int l = 0; l < kLayerCount; ++l) {
        m_layers[l] = QVector<MapEntry>(m_width * m_height);
    }
}

TilesetMap TilesetMap::fromGrid(const MetatileGrid &grid) {
    TilesetMap map(grid.widthMetatiles(), grid.heightMetatiles());
    for (int cy = 0; cy < map.m_height; ++cy) {
        for (int cx = 0; cx < map.m_width; ++cx) {
            for (int l = 0; l < kLayerCount; ++l) {
                map.m_layers[l][map.index(cx, cy)] = MapEntry::fromBlock(grid.metatile(cx, cy).layer(kAllLayers[l]));
            }
        }
    }
    return map;
}

const MapEntry &TilesetMap::entry(int cx, int cy, Layer layer) const {
    Q_ASSERT(containsCell(cx, cy));
    return m_layers[static_cast<int>(layer)][index(cx, cy)];
}

void TilesetMap::setEntry(int cx, int cy, Layer layer, const MapEntry &entry) {
    Q_ASSERT(containsCell(cx, cy));
    m_layers[static_cast<int>(layer)][index(cx, cy)] = entry;
}

MetatileGrid TilesetMap::toGrid() const {
    MetatileGrid grid(m_width, m_height);
    for (int cy = 0; cy < m_height; ++cy) {
        for (int cx = 0; cx < m_width; ++cx) {
            MetatilePixels &cell = grid.metatile(cx, cy);
            for (int l = 0; l < kLayerCount; ++l) {
                const MapEntry &e = m_layers[l][index(cx, cy)];
                if (e.type != MapEntry::Type::Raw) continue;
                for (int i = 0; i < kPixelsPerLayer; ++i) {
                    if (!e.raw[i].isTransparent()) {
                        cell.setPixel(kAllLayers[l], i % kMetatileDim, i / kMetatileDim, e.raw[i]);
                    }
                }
            }
        }
    }
    return grid;
}

bool TilesetMap::fits(int cx, int cy, int w, int h) const {
    return cx >= 0 && cy >= 0 && w >= 1 && h >= 1 && cx + w <= m_width && cy + h <= m_height;
}

QVector<EntryChange> TilesetMap::planPlace(int cx, int cy, Layer layer, const LayerGrid &pixels, int instance) const {
    QVector<EntryChange> changes;
    const int w = pixels.widthMetatiles(), h = pixels.heightMetatiles();
    if (pixels.isNull() || !fits(cx, cy, w, h)) {
        return changes;
    }
    for (int dy = 0; dy < h; ++dy) {
        for (int dx = 0; dx < w; ++dx) {
            EntryChange c;
            c.cx = cx + dx;
            c.cy = cy + dy;
            c.layer = layer;
            c.before = entry(c.cx, c.cy, layer);
            c.after = MapEntry::fromBlock(pixels.block(dx, dy), instance);
            changes.append(c);
        }
    }
    return changes;
}

QVector<EntryChange> TilesetMap::planRemoveInstance(int cx, int cy, Layer layer) const {
    if (!containsCell(cx, cy)) return {};
    const MapEntry &target = entry(cx, cy, layer);
    if (target.instance == 0) {
        return planClear(cx, cy, layer);
    }
    QVector<EntryChange> changes;
    bool anyPixels = false;
    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            const MapEntry &e = entry(x, y, layer);
            if (e.instance == target.instance) {
                changes.append({ x, y, layer, e, MapEntry::empty() });
                anyPixels = anyPixels || e.type == MapEntry::Type::Raw;
            }
        }
    }
    // A placement whose cells are all transparent has nothing to remove.
    return anyPixels ? changes : QVector<EntryChange>();
}

QVector<EntryChange> TilesetMap::planClear(int cx, int cy, Layer layer) const {
    if (!containsCell(cx, cy)) return {};
    const MapEntry &e = entry(cx, cy, layer);
    if (e.type == MapEntry::Type::Empty) return {};
    return { EntryChange{ cx, cy, layer, e, MapEntry::empty() } };
}

void TilesetMap::apply(const QVector<EntryChange> &changes, bool undo) {
    if (undo) {
        for (int i = changes.size() - 1; i >= 0; --i) {
            setEntry(changes[i].cx, changes[i].cy, changes[i].layer, changes[i].before);
        }
    } else {
        for (const EntryChange &c : changes) {
            setEntry(c.cx, c.cy, c.layer, c.after);
        }
    }
}

TilesetMap TilesetMap::resized(int heightMetatiles) const {
    TilesetMap out(m_width, heightMetatiles);
    out.m_nextInstance = m_nextInstance;
    const int rows = qMin(m_height, out.m_height);
    for (int l = 0; l < kLayerCount; ++l) {
        for (int i = 0; i < rows * m_width; ++i) {
            out.m_layers[l][i] = m_layers[l][i];
        }
    }
    return out;
}

QVector<int> TilesetMap::rowsWithContent(int fromRow) const {
    QVector<int> rows;
    for (int cy = qMax(0, fromRow); cy < m_height; ++cy) {
        bool any = false;
        for (int cx = 0; cx < m_width && !any; ++cx) {
            for (int l = 0; l < kLayerCount && !any; ++l) {
                any = m_layers[l][index(cx, cy)].type == MapEntry::Type::Raw;
            }
        }
        if (any) rows.append(cy);
    }
    return rows;
}

} // namespace poryset
