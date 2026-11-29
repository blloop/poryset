#ifndef TILESETFILE_H
#define TILESETFILE_H

#include "core/tilesetimage.h"
#include "core/tilesetmap.h"

#include <QString>

namespace poryset {
namespace TilesetFile {

struct SaveResult {
    bool ok = false;
    QString error;
};

// Writes the map into bottom.png, middle.png and top.png (transparent pixels as
// rgb(248,0,248)). Each file is written atomically. Nothing else is written.
SaveResult save(const QString &folder, const TilesetMap &map);

struct LoadResult {
    bool ok = false;
    QString error;
    QString name;
    QString folderPath;
    TilesetMap map;
    ImportReport report; // what the PNG import had to adjust
};

// Reads the three PNGs (see TilesetImage::loadFolder).
LoadResult load(const QString &folder);

} // namespace TilesetFile
} // namespace poryset

#endif // TILESETFILE_H
