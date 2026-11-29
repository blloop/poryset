#ifndef COMPOSITOR_H
#define COMPOSITOR_H

#include "core/metatile.h"

#include <QImage>

namespace poryset {

struct LayerMask {
    bool bottom = true;
    bool middle = true;
    bool top = true;

    bool isVisible(Layer layer) const {
        switch (layer) {
        case Layer::Bottom: return bottom;
        case Layer::Middle: return middle;
        case Layer::Top:    return top;
        }
        return false;
    }
};

// What to show where no visible layer has an opaque pixel.
enum class TransparentDisplay { Magenta, Checkerboard };

// Stacks the visible layers the way the GBA does: for each pixel, the first
// visible layer from Top -> Middle -> Bottom whose color isn't the
// transparency color wins. If none does, the background is shown.
// Returns an RGB32 image the size of the grid.
QImage compose(const MetatileGrid &grid,
               LayerMask mask = LayerMask(),
               TransparentDisplay display = TransparentDisplay::Magenta);

// Renders a single-layer grid (e.g. a library metatile). Transparent pixels show the background.
QImage render(const LayerGrid &grid, TransparentDisplay display = TransparentDisplay::Magenta);

} // namespace poryset

#endif // COMPOSITOR_H
