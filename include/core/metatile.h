#ifndef METATILE_H
#define METATILE_H

#include "core/gbacolor.h"

#include <QSharedData>
#include <QSharedDataPointer>
#include <QString>
#include <QVector>

#include <array>

namespace poryset {

enum class Layer : int { Bottom = 0, Middle = 1, Top = 2 };
constexpr int kLayerCount = 3;
constexpr Layer kAllLayers[kLayerCount] = { Layer::Bottom, Layer::Middle, Layer::Top };

constexpr int kMetatileDim = 16;                            // pixels per side
constexpr int kPixelsPerLayer = kMetatileDim * kMetatileDim; // 256

QString layerName(Layer layer); // "Bottom", "Middle", "Top"

// One 16x16 block of a single layer: 256 colors in row-major order.
// This is what the library stores as a "metatile", and what prefabs are made of.
// Value-initialized blocks (LayerBlock{}) are fully transparent.
using LayerBlock = std::array<GbaColor, kPixelsPerLayer>;

// True when every pixel is transparent.
bool isBlockEmpty(const LayerBlock &block);
// First 16 lowercase hex characters of SHA-256 over the 256 raw values
// (row-major, little-endian). Equal pixels give equal hashes.
QString blockHash(const LayerBlock &block);

// The pixels of one 16x16 tileset position: a Bottom, Middle and Top block
// (porymap calls this stack a "metatile"). Implicitly shared: copies are cheap
// and detach on write.
class MetatilePixels {
public:
    MetatilePixels(); // all layers transparent

    GbaColor pixel(Layer layer, int x, int y) const;
    void setPixel(Layer layer, int x, int y, GbaColor color);

    const LayerBlock &layer(Layer layer) const;
    void setLayer(Layer layer, const LayerBlock &block); // replaces one whole layer

    // True when every pixel of every layer is transparent.
    bool isEmpty() const;

    // First 16 lowercase hex characters of SHA-256 over the 768 raw values
    // (Bottom, Middle, Top; row-major; little-endian). Equal pixels give equal hashes.
    QString contentHash() const;

    bool operator==(const MetatilePixels &other) const;
    bool operator!=(const MetatilePixels &other) const { return !(*this == other); }

private:
    struct Data : public QSharedData {
        LayerBlock layers[kLayerCount];
    };
    QSharedDataPointer<Data> d;
};

// A width x height grid of single-layer 16x16 blocks, row-major: a prefab's
// pixels. Prefabs have no Bottom/Middle/Top; the layer is chosen when the prefab
// is placed in a tileset.
class LayerGrid {
public:
    LayerGrid() = default;
    LayerGrid(int widthMetatiles, int heightMetatiles); // all transparent

    int widthMetatiles() const { return m_width; }
    int heightMetatiles() const { return m_height; }
    int widthPx() const { return m_width * kMetatileDim; }
    int heightPx() const { return m_height * kMetatileDim; }
    bool isNull() const { return m_width == 0 || m_height == 0; }
    bool containsPx(int px, int py) const {
        return px >= 0 && py >= 0 && px < widthPx() && py < heightPx();
    }

    const LayerBlock &block(int mx, int my) const;
    LayerBlock &block(int mx, int my);

    GbaColor pixel(int px, int py) const;
    void setPixel(int px, int py, GbaColor color);

    bool operator==(const LayerGrid &other) const;

private:
    int m_width = 0;
    int m_height = 0;
    QVector<LayerBlock> m_blocks;
};

// A width x height grid of three-layer tileset positions, row-major: a
// tileset's pixels (Bottom/Middle/Top per 16x16 position).
class MetatileGrid {
public:
    MetatileGrid() = default;
    MetatileGrid(int widthMetatiles, int heightMetatiles); // all empty

    int widthMetatiles() const { return m_width; }
    int heightMetatiles() const { return m_height; }
    int widthPx() const { return m_width * kMetatileDim; }
    int heightPx() const { return m_height * kMetatileDim; }
    bool isNull() const { return m_width == 0 || m_height == 0; }

    bool containsPx(int px, int py) const {
        return px >= 0 && py >= 0 && px < widthPx() && py < heightPx();
    }

    const MetatilePixels &metatile(int mx, int my) const;
    MetatilePixels &metatile(int mx, int my);

    // Pixel access in grid pixel coordinates. Must be inside the grid.
    GbaColor pixel(Layer layer, int px, int py) const;
    void setPixel(Layer layer, int px, int py, GbaColor color);

    bool operator==(const MetatileGrid &other) const;

private:
    int m_width = 0;
    int m_height = 0;
    QVector<MetatilePixels> m_metatiles;
};

} // namespace poryset

#endif // METATILE_H
