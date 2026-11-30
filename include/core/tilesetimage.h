#ifndef TILESETIMAGE_H
#define TILESETIMAGE_H

#include "core/metatile.h"

#include <QString>

namespace poryset {

// What the importer had to change to make the PNGs valid 15-bit tileset art.
struct ImportReport {
    int quantizedPixels = 0;    // channels floored to a multiple of 8
    int alphaZeroPixels = 0;    // alpha 0, turned into transparent
    int partialAlphaPixels = 0; // 0 < alpha < 255, treated as opaque
    int paddedFromHeightPx = 0; // non-zero if the height was padded up to a multiple of 64

    bool changedAnything() const {
        return quantizedPixels || alphaZeroPixels || partialAlphaPixels || paddedFromHeightPx;
    }
};

struct TilesetLoadResult {
    bool ok = false;
    QString error;      // set when ok == false
    QString name;       // the folder's base name
    QString folderPath; // absolute
    MetatileGrid grid;  // 8 metatiles wide
    ImportReport report;
};

namespace TilesetImage {

// Reads bottom.png, middle.png and top.png from a tileset folder.
// Errors (nothing is loaded): a missing or unreadable layer file, a width other
// than 128, layer heights that differ, a height that isn't a multiple of 16,
// or a height over 4096.
// Normalization (reported): colors are floored, alpha 0 becomes transparent,
// and a height that isn't a multiple of 64 is padded with transparent rows.
TilesetLoadResult loadFolder(const QString &folderPath);

// Any image as 15-bit 16x16 cells: colors floored, alpha 0 transparent, and the
// size padded with transparent pixels up to whole cells (at least `minColumns`
// cells wide). A null grid for a null or empty image.
LayerGrid toLayerGrid(const QImage &image, int minColumns = 0);

} // namespace TilesetImage

} // namespace poryset

#endif // TILESETIMAGE_H
