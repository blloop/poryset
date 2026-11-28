#include "core/tilesetmap.h"

namespace poryset {

MapEntry MapEntry::rawBlock(const LayerBlock &block) {
    MapEntry e;
    e.type = Type::Raw;
    e.raw = block;
    return e;
}

MapEntry MapEntry::metatileLink(const QUuid &id, int instance) {
    MapEntry e;
    e.type = Type::Metatile;
    e.ref = id;
    e.instance = instance;
    return e;
}

MapEntry MapEntry::prefabLink(const QUuid &id, int dx, int dy, int instance) {
    MapEntry e;
    e.type = Type::Prefab;
    e.ref = id;
    e.dx = dx;
    e.dy = dy;
    e.instance = instance;
    return e;
}

bool MapEntry::operator==(const MapEntry &o) const {
    if (type != o.type) return false;
    switch (type) {
    case Type::Empty:    return true;
    case Type::Raw:      return raw == o.raw;
    case Type::Metatile: return ref == o.ref && instance == o.instance;
    case Type::Prefab:   return ref == o.ref && dx == o.dx && dy == o.dy && instance == o.instance;
    }
    return false;
}

// ---------------------------------------------------------------------------

TilesetMap::TilesetMap(int widthMetatiles, int heightMetatiles)
    : m_width(qMax(0, widthMetatiles)),
      m_height(qMax(0, heightMetatiles)) {
    for (int l = 0; l < kLayerCount; ++l) {
        m_layers[l] = QVector<MapEntry>(m_width * m_height);
        m_savedHashes[l] = QVector<QString>(m_width * m_height);
        m_pngHashes[l] = QVector<QString>(m_width * m_height);
    }
}

TilesetMap TilesetMap::fromGrid(const MetatileGrid &grid) {
    TilesetMap map(grid.widthMetatiles(), grid.heightMetatiles());
    for (int cy = 0; cy < map.m_height; ++cy) {
        for (int cx = 0; cx < map.m_width; ++cx) {
            for (int l = 0; l < kLayerCount; ++l) {
                const LayerBlock &block = grid.metatile(cx, cy).layer(kAllLayers[l]);
                if (!isBlockEmpty(block)) {
                    map.m_layers[l][map.index(cx, cy)] = MapEntry::rawBlock(block);
                }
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

LayerBlock TilesetMap::resolve(int cx, int cy, Layer layer, const Library &library, bool *detached) const {
    if (detached) *detached = false;
    const MapEntry &e = entry(cx, cy, layer);
    switch (e.type) {
    case MapEntry::Type::Empty:
        return LayerBlock{};
    case MapEntry::Type::Raw:
        return e.raw;
    case MapEntry::Type::Metatile:
        if (const LibraryMetatile *m = library.metatile(e.ref)) {
            return m->pixels;
        }
        break;
    case MapEntry::Type::Prefab:
        if (const LibraryPrefab *p = library.prefab(e.ref)) {
            if (e.dx >= 0 && e.dy >= 0 && e.dx < p->width && e.dy < p->height) {
                const auto &cell = p->cells.value(e.dy * p->width + e.dx);
                if (!cell) {
                    return LayerBlock{}; // an empty cell of the prefab
                }
                if (const LibraryMetatile *m = library.metatile(*cell)) {
                    return m->pixels;
                }
            }
        }
        break;
    }
    if (detached) *detached = true; // linked item no longer in the library (part 10)
    return e.raw;                   // its last-known pixels
}

MetatileGrid TilesetMap::resolveAll(const Library &library) const {
    MetatileGrid grid(m_width, m_height);
    for (int cy = 0; cy < m_height; ++cy) {
        for (int cx = 0; cx < m_width; ++cx) {
            MetatilePixels &cell = grid.metatile(cx, cy);
            for (int l = 0; l < kLayerCount; ++l) {
                const LayerBlock block = resolve(cx, cy, kAllLayers[l], library);
                for (int i = 0; i < kPixelsPerLayer; ++i) {
                    if (!block[i].isTransparent()) {
                        cell.setPixel(kAllLayers[l], i % kMetatileDim, i / kMetatileDim, block[i]);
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

QVector<EntryChange> TilesetMap::planPlace(int cx, int cy, Layer layer, DraftSave::Kind kind, const QUuid &id,
                                           int w, int h, int instance) const {
    QVector<EntryChange> changes;
    if (id.isNull() || !fits(cx, cy, w, h)) {
        return changes;
    }
    for (int dy = 0; dy < h; ++dy) {
        for (int dx = 0; dx < w; ++dx) {
            EntryChange c;
            c.cx = cx + dx;
            c.cy = cy + dy;
            c.layer = layer;
            c.before = entry(c.cx, c.cy, layer);
            c.after = kind == DraftSave::Kind::Metatile ? MapEntry::metatileLink(id, instance)
                                                        : MapEntry::prefabLink(id, dx, dy, instance);
            changes.append(c);
        }
    }
    return changes;
}

QVector<EntryChange> TilesetMap::planRemoveInstance(int cx, int cy, Layer layer) const {
    if (!containsCell(cx, cy)) return {};
    const MapEntry &target = entry(cx, cy, layer);
    if (!target.isLink()) {
        return planClear(cx, cy, layer); // Raw clears just itself; Empty does nothing
    }
    QVector<EntryChange> changes;
    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            const MapEntry &e = entry(x, y, layer);
            if (e.isLink() && e.instance == target.instance) {
                changes.append({ x, y, layer, e, MapEntry::empty() });
            }
        }
    }
    return changes;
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
            out.m_savedHashes[l][i] = m_savedHashes[l][i];
            out.m_pngHashes[l][i] = m_pngHashes[l][i];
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
                const MapEntry &e = m_layers[l][index(cx, cy)];
                any = e.isLink() || (e.type == MapEntry::Type::Raw && !isBlockEmpty(e.raw));
            }
        }
        if (any) rows.append(cy);
    }
    return rows;
}

QString TilesetMap::savedHash(int cx, int cy, Layer layer) const {
    return m_savedHashes[static_cast<int>(layer)].value(index(cx, cy));
}

void TilesetMap::setSavedHash(int cx, int cy, Layer layer, const QString &hash) {
    m_savedHashes[static_cast<int>(layer)][index(cx, cy)] = hash;
}

QString TilesetMap::pngHash(int cx, int cy, Layer layer) const {
    return m_pngHashes[static_cast<int>(layer)].value(index(cx, cy));
}

void TilesetMap::setPngHash(int cx, int cy, Layer layer, const QString &hash) {
    m_pngHashes[static_cast<int>(layer)][index(cx, cy)] = hash;
}

void TilesetMap::rememberResolved(const MetatileGrid &resolved) {
    for (int cy = 0; cy < m_height; ++cy) {
        for (int cx = 0; cx < m_width; ++cx) {
            for (int l = 0; l < kLayerCount; ++l) {
                MapEntry &e = m_layers[l][index(cx, cy)];
                const LayerBlock &block = resolved.metatile(cx, cy).layer(kAllLayers[l]);
                if (e.isLink()) {
                    e.raw = block;
                    e.onDisk = true;
                }
                const QString hash = blockHash(block);
                m_savedHashes[l][index(cx, cy)] = hash;
                m_pngHashes[l][index(cx, cy)] = hash;
            }
        }
    }
}

LinkState TilesetMap::linkState(int cx, int cy, Layer layer, const Library &library) const {
    const MapEntry &e = entry(cx, cy, layer);
    if (!e.isLink()) return LinkState::None;
    bool detached = false;
    const LayerBlock resolved = resolve(cx, cy, layer, library, &detached);
    if (detached) return LinkState::Detached;
    if (!e.onDisk) return LinkState::UpToDate; // placed since the last Save; the * already says so
    const QString saved = savedHash(cx, cy, layer);
    const QString png = pngHash(cx, cy, layer);
    if (!saved.isEmpty() && !png.isEmpty() && png != saved) return LinkState::ExternallyEdited;
    if (!png.isEmpty() && blockHash(resolved) != png) return LinkState::OutOfDate;
    return LinkState::UpToDate;
}

void TilesetMap::acceptPngAsSaved(int cx, int cy, Layer layer) {
    setSavedHash(cx, cy, layer, pngHash(cx, cy, layer));
}

bool TilesetMap::operator==(const TilesetMap &o) const {
    if (m_width != o.m_width || m_height != o.m_height || m_nextInstance != o.m_nextInstance) return false;
    for (int l = 0; l < kLayerCount; ++l) {
        if (m_layers[l] != o.m_layers[l]) return false;
    }
    return true;
}

} // namespace poryset
