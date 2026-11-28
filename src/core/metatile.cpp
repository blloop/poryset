#include "core/metatile.h"

#include <QByteArray>
#include <QCryptographicHash>

namespace poryset {

QString layerName(Layer layer) {
    switch (layer) {
    case Layer::Bottom: return QStringLiteral("Bottom");
    case Layer::Middle: return QStringLiteral("Middle");
    case Layer::Top:    return QStringLiteral("Top");
    }
    return QString();
}

// ---------------------------------------------------------------------------
// Single-layer blocks

bool isBlockEmpty(const LayerBlock &block) {
    for (GbaColor c : block) {
        if (!c.isTransparent()) return false;
    }
    return true;
}

QString blockHash(const LayerBlock &block) {
    QByteArray bytes;
    bytes.reserve(kPixelsPerLayer * 2);
    for (GbaColor c : block) {
        const quint16 raw = c.raw();
        bytes.append(static_cast<char>(raw & 0xFF));
        bytes.append(static_cast<char>((raw >> 8) & 0xFF));
    }
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().left(16));
}

LayerGrid::LayerGrid(int widthMetatiles, int heightMetatiles)
    : m_width(qMax(0, widthMetatiles)),
      m_height(qMax(0, heightMetatiles)),
      m_blocks(m_width * m_height, LayerBlock{}) {}

const LayerBlock &LayerGrid::block(int mx, int my) const {
    Q_ASSERT(mx >= 0 && mx < m_width && my >= 0 && my < m_height);
    return m_blocks.at(my * m_width + mx);
}

LayerBlock &LayerGrid::block(int mx, int my) {
    Q_ASSERT(mx >= 0 && mx < m_width && my >= 0 && my < m_height);
    return m_blocks[my * m_width + mx];
}

GbaColor LayerGrid::pixel(int px, int py) const {
    return block(px / kMetatileDim, py / kMetatileDim)[(py % kMetatileDim) * kMetatileDim + (px % kMetatileDim)];
}

void LayerGrid::setPixel(int px, int py, GbaColor color) {
    block(px / kMetatileDim, py / kMetatileDim)[(py % kMetatileDim) * kMetatileDim + (px % kMetatileDim)] = color;
}

bool LayerGrid::operator==(const LayerGrid &other) const {
    return m_width == other.m_width && m_height == other.m_height && m_blocks == other.m_blocks;
}

// ---------------------------------------------------------------------------
// MetatilePixels

MetatilePixels::MetatilePixels() : d(new Data) {
    // GbaColor's default constructor is transparent, so the arrays start transparent.
}

GbaColor MetatilePixels::pixel(Layer layer, int x, int y) const {
    Q_ASSERT(x >= 0 && x < kMetatileDim && y >= 0 && y < kMetatileDim);
    return d->layers[static_cast<int>(layer)][y * kMetatileDim + x];
}

void MetatilePixels::setPixel(Layer layer, int x, int y, GbaColor color) {
    Q_ASSERT(x >= 0 && x < kMetatileDim && y >= 0 && y < kMetatileDim);
    d->layers[static_cast<int>(layer)][y * kMetatileDim + x] = color; // detaches
}

const LayerBlock &MetatilePixels::layer(Layer layer) const {
    return d->layers[static_cast<int>(layer)];
}

void MetatilePixels::setLayer(Layer layer, const LayerBlock &block) {
    d->layers[static_cast<int>(layer)] = block; // detaches
}

bool MetatilePixels::isEmpty() const {
    for (const LayerBlock &block : d->layers) {
        for (GbaColor c : block) {
            if (!c.isTransparent()) {
                return false;
            }
        }
    }
    return true;
}

QString MetatilePixels::contentHash() const {
    QByteArray bytes;
    bytes.reserve(kLayerCount * kPixelsPerLayer * 2);
    for (const LayerBlock &block : d->layers) {
        for (GbaColor c : block) {
            const quint16 raw = c.raw();
            bytes.append(static_cast<char>(raw & 0xFF));
            bytes.append(static_cast<char>((raw >> 8) & 0xFF));
        }
    }
    const QByteArray digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    return QString::fromLatin1(digest.toHex().left(16));
}

bool MetatilePixels::operator==(const MetatilePixels &other) const {
    if (d == other.d) {
        return true;
    }
    for (int i = 0; i < kLayerCount; ++i) {
        if (d->layers[i] != other.d->layers[i]) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// MetatileGrid

MetatileGrid::MetatileGrid(int widthMetatiles, int heightMetatiles)
    : m_width(qMax(0, widthMetatiles)),
      m_height(qMax(0, heightMetatiles)),
      m_metatiles(m_width * m_height) {}

const MetatilePixels &MetatileGrid::metatile(int mx, int my) const {
    Q_ASSERT(mx >= 0 && mx < m_width && my >= 0 && my < m_height);
    return m_metatiles.at(my * m_width + mx);
}

MetatilePixels &MetatileGrid::metatile(int mx, int my) {
    Q_ASSERT(mx >= 0 && mx < m_width && my >= 0 && my < m_height);
    return m_metatiles[my * m_width + mx];
}

GbaColor MetatileGrid::pixel(Layer layer, int px, int py) const {
    return metatile(px / kMetatileDim, py / kMetatileDim)
        .pixel(layer, px % kMetatileDim, py % kMetatileDim);
}

void MetatileGrid::setPixel(Layer layer, int px, int py, GbaColor color) {
    metatile(px / kMetatileDim, py / kMetatileDim)
        .setPixel(layer, px % kMetatileDim, py % kMetatileDim, color);
}

bool MetatileGrid::operator==(const MetatileGrid &other) const {
    return m_width == other.m_width
        && m_height == other.m_height
        && m_metatiles == other.m_metatiles;
}

} // namespace poryset
