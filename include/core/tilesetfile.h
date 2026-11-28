#ifndef TILESETFILE_H
#define TILESETFILE_H

#include "core/library.h"
#include "core/tilesetimage.h"
#include "core/tilesetmap.h"

#include <QString>
#include <QStringList>

namespace poryset {
namespace TilesetFile {

constexpr int kMappingVersion = 1;

// <folder>/poryset/tileset.json
QString mappingPath(const QString &folder);

struct SaveResult {
    bool ok = false;
    QString error;
    MetatileGrid written; // the pixels written to the three PNGs
};

// Compiles the map (resolved against the library) into bottom.png, middle.png
// and top.png, then writes poryset/tileset.json. Every file is written
// atomically. Links to items no longer in the library are written with their
// last-known pixels and recorded as raw.
SaveResult save(const QString &folder, const TilesetMap &map, const Library &library);

struct LoadResult {
    bool ok = false;
    QString error;
    QString name;
    QString folderPath;
    TilesetMap map;
    ImportReport report;     // what the PNG import had to adjust
    bool hadMapping = false; // poryset/tileset.json existed and was used
    bool readOnly = false;   // the mapping couldn't be used safely; don't overwrite it
    QString readOnlyReason;
    QStringList warnings;
};

// Reads the PNGs (see TilesetImage::loadFolder) and, if present, the mapping.
// With no mapping, every non-empty cell layer is Raw. A cell layer the mapping
// calls empty but whose PNG has pixels is kept as Raw, so nothing is lost.
LoadResult load(const QString &folder);

} // namespace TilesetFile
} // namespace poryset

#endif // TILESETFILE_H
