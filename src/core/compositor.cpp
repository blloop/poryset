#include "core/compositor.h"

namespace poryset {

static QRgb backgroundAt(int x, int y, TransparentDisplay display) {
    if (display == TransparentDisplay::Checkerboard) {
        // 4x4 squares in grid pixel space, so they line up with the 8 px grid.
        const bool light = ((x / 4) + (y / 4)) % 2 == 0;
        return light ? qRgb(204, 204, 204) : qRgb(153, 153, 153);
    }
    return GbaColor::transparent().toRgb();
}

QImage compose(const MetatileGrid &grid, LayerMask mask, TransparentDisplay display) {
    QImage image(grid.widthPx(), grid.heightPx(), QImage::Format_RGB32);
    if (image.isNull()) {
        return image;
    }

    // Top first: the first opaque visible pixel wins.
    const Layer order[kLayerCount] = { Layer::Top, Layer::Middle, Layer::Bottom };

    for (int my = 0; my < grid.heightMetatiles(); ++my) {
        for (int mx = 0; mx < grid.widthMetatiles(); ++mx) {
            const MetatilePixels &metatile = grid.metatile(mx, my);
            for (int y = 0; y < kMetatileDim; ++y) {
                const int py = my * kMetatileDim + y;
                QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(py));
                for (int x = 0; x < kMetatileDim; ++x) {
                    const int px = mx * kMetatileDim + x;
                    QRgb out = 0;
                    bool found = false;
                    for (Layer layer : order) {
                        if (!mask.isVisible(layer)) {
                            continue;
                        }
                        const GbaColor c = metatile.pixel(layer, x, y);
                        if (!c.isTransparent()) {
                            out = c.toRgb();
                            found = true;
                            break;
                        }
                    }
                    line[px] = found ? out : backgroundAt(px, py, display);
                }
            }
        }
    }
    return image;
}

QImage render(const LayerGrid &grid, TransparentDisplay display) {
    QImage image(grid.widthPx(), grid.heightPx(), QImage::Format_RGB32);
    if (image.isNull()) {
        return image;
    }
    for (int py = 0; py < grid.heightPx(); ++py) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(py));
        for (int px = 0; px < grid.widthPx(); ++px) {
            const GbaColor c = grid.pixel(px, py);
            line[px] = c.isTransparent() ? backgroundAt(px, py, display) : c.toRgb();
        }
    }
    return image;
}

} // namespace poryset
