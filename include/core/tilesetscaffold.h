#pragma once
#ifndef TILESETSCAFFOLD_H
#define TILESETSCAFFOLD_H

#include <QtGlobal>
#include <QString>

namespace poryset {

constexpr int kTilesetWidthPx   = 128;  // 8 metatiles
constexpr int kMetatileSizePx   = 16;
constexpr int kMetatilesPerRow  = kTilesetWidthPx / kMetatileSizePx;
constexpr int kHeightStepPx     = 64;   // 4 metatile rows (poryset's own rule)
constexpr int kMinHeightPx      = 64;
constexpr int kMaxHeightPx      = 4096;
constexpr int kDefaultHeightPx  = 256;
constexpr int kHeightWarningPx  = 1024; // 512 metatiles: usual Emerald primary/secondary limit
constexpr int kMaxNameLength    = 64;

// File names of the three layer images, in Bottom/Middle/Top order.
extern const char *const kLayerFileNames[3];

struct ScaffoldResult {
    bool ok = false;
    QString folderPath;  // set on success
    QString error;       // set on failure
};

// Name rules: 1..kMaxNameLength characters from [A-Za-z0-9_-].
bool isValidTilesetName(const QString &name);

// Height rules: kMinHeightPx..kMaxHeightPx and a multiple of kHeightStepPx.
bool isValidTilesetHeight(int heightPx);

// Number of 16x16 metatiles in a tileset of the given height.
int metatileCountForHeight(int heightPx);

// ~/Documents/poryset/tilesets (platform equivalent).
QString defaultTilesetsRoot();

// Checks that a tileset named `name` can be written to <parentDir>/<name>/: the
// name is valid and the folder doesn't exist or is empty. Returns an error
// message, or an empty string if it's fine.
QString checkTilesetTarget(const QString &parentDir, const QString &name);

// Creates <parentDir>/<name>/ and writes bottom.png, middle.png and top.png,
// each kTilesetWidthPx x heightPx and filled with the transparency color
// rgb(248,0,248).
// Validates everything itself. On failure nothing is left behind that this
// call created.
ScaffoldResult createBlankTileset(const QString &parentDir, const QString &name, int heightPx);

} // namespace poryset

#endif // TILESETSCAFFOLD_H
