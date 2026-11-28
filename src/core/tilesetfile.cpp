#include "core/tilesetfile.h"

#include "core/tilesetscaffold.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace poryset {
namespace TilesetFile {

namespace {
const QString kFormat = QStringLiteral("poryset-tileset");
const char *const kLayerKeys[kLayerCount] = { "bottom", "middle", "top" };

bool writeAtomically(const QString &path, const QByteArray &bytes, QString *error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QObject::tr("Could not write \"%1\": %2").arg(QDir::toNativeSeparators(path), file.errorString());
        return false;
    }
    return true;
}
} // namespace

QString mappingPath(const QString &folder) {
    return QDir(folder).filePath(QStringLiteral("poryset/tileset.json"));
}

SaveResult save(const QString &folder, const TilesetMap &map, const Library &library) {
    SaveResult result;
    const int w = map.widthMetatiles(), h = map.heightMetatiles();

    // 1. Resolve every cell layer.
    result.written = map.resolveAll(library);

    // 2. Render the three layers (transparent pixels as rgb(248,0,248)) and encode them.
    QByteArray pngs[kLayerCount];
    for (int l = 0; l < kLayerCount; ++l) {
        QImage image(w * kMetatileDim, h * kMetatileDim, QImage::Format_RGB32);
        for (int py = 0; py < image.height(); ++py) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(py));
            for (int px = 0; px < image.width(); ++px) {
                line[px] = result.written.pixel(kAllLayers[l], px, py).toRgb();
            }
        }
        QBuffer buffer(&pngs[l]);
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG")) {
            result.error = QObject::tr("Could not encode %1.").arg(QLatin1String(kLayerFileNames[l]));
            return result;
        }
    }

    // 3. Build the mapping.
    QJsonObject layers;
    for (int l = 0; l < kLayerCount; ++l) {
        QJsonArray cells, hashes;
        for (int cy = 0; cy < h; ++cy) {
            for (int cx = 0; cx < w; ++cx) {
                const Layer layer = kAllLayers[l];
                const MapEntry &e = map.entry(cx, cy, layer);
                bool detached = false;
                map.resolve(cx, cy, layer, library, &detached);
                QJsonValue cell; // null = empty
                if (e.type == MapEntry::Type::Raw || (e.isLink() && detached)) {
                    cell = QJsonObject{ { QStringLiteral("raw"), true } };
                } else if (e.type == MapEntry::Type::Metatile) {
                    cell = QJsonObject{ { QStringLiteral("metatile"), e.ref.toString() },
                                        { QStringLiteral("inst"), e.instance } };
                } else if (e.type == MapEntry::Type::Prefab) {
                    cell = QJsonObject{ { QStringLiteral("prefab"), e.ref.toString() },
                                        { QStringLiteral("dx"), e.dx }, { QStringLiteral("dy"), e.dy },
                                        { QStringLiteral("inst"), e.instance } };
                }
                cells.append(cell);
                hashes.append(blockHash(result.written.metatile(cx, cy).layer(layer)));
            }
        }
        layers.insert(QLatin1String(kLayerKeys[l]),
                      QJsonObject{ { QStringLiteral("cells"), cells }, { QStringLiteral("savedHashes"), hashes } });
    }
    QJsonObject root{
        { QStringLiteral("format"), kFormat },
        { QStringLiteral("version"), kMappingVersion },
        { QStringLiteral("widthMetatiles"), w },
        { QStringLiteral("heightMetatiles"), h },
        { QStringLiteral("nextInstance"), map.nextInstance() },
        { QStringLiteral("layers"), layers },
    };
    const QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Indented);

    // 4. Write: the three PNGs, then the mapping.
    const QString mappingDir = QDir(folder).filePath(QStringLiteral("poryset"));
    if (!QDir().mkpath(mappingDir)) {
        result.error = QObject::tr("Could not create the folder \"%1\".").arg(QDir::toNativeSeparators(mappingDir));
        return result;
    }
    for (int l = 0; l < kLayerCount; ++l) {
        if (!writeAtomically(QDir(folder).filePath(QLatin1String(kLayerFileNames[l])), pngs[l], &result.error)) {
            return result;
        }
    }
    if (!writeAtomically(mappingPath(folder), json, &result.error)) {
        return result;
    }
    result.ok = true;
    return result;
}

LoadResult load(const QString &folder) {
    LoadResult result;
    const TilesetLoadResult png = TilesetImage::loadFolder(folder);
    if (!png.ok) {
        result.error = png.error;
        return result;
    }
    result.name = png.name;
    result.folderPath = png.folderPath;
    result.report = png.report;
    result.map = TilesetMap::fromGrid(png.grid); // everything Raw until the mapping says otherwise

    QFile file(mappingPath(result.folderPath));
    if (!file.exists()) {
        result.ok = true;
        return result;
    }
    auto readOnly = [&result](const QString &reason) {
        result.readOnly = true;
        result.readOnlyReason = reason;
        result.ok = true;
        return result;
    };
    if (!file.open(QIODevice::ReadOnly)) {
        return readOnly(QObject::tr("poryset/tileset.json couldn't be read: %1").arg(file.errorString()));
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QJsonObject root = doc.object();
    if (!doc.isObject() || root.value(QStringLiteral("format")).toString() != kFormat) {
        return readOnly(QObject::tr("poryset/tileset.json isn't a poryset mapping file."));
    }
    const int version = root.value(QStringLiteral("version")).toInt();
    if (version != kMappingVersion) {
        return readOnly(QObject::tr("poryset/tileset.json has format version %1, which this poryset doesn't know.").arg(version));
    }
    const int w = root.value(QStringLiteral("widthMetatiles")).toInt();
    const int h = root.value(QStringLiteral("heightMetatiles")).toInt();
    if (w != result.map.widthMetatiles() || h != result.map.heightMetatiles()) {
        return readOnly(QObject::tr("poryset/tileset.json is for a %1×%2 tileset, but the PNGs are %3×%4 metatiles.")
                            .arg(w).arg(h).arg(result.map.widthMetatiles()).arg(result.map.heightMetatiles()));
    }

    const QJsonObject layers = root.value(QStringLiteral("layers")).toObject();
    int maxInstance = 0, keptRaw = 0, damaged = 0;
    for (int l = 0; l < kLayerCount; ++l) {
        const Layer layer = kAllLayers[l];
        const QJsonObject layerJson = layers.value(QLatin1String(kLayerKeys[l])).toObject();
        const QJsonArray cells = layerJson.value(QStringLiteral("cells")).toArray();
        const QJsonArray hashes = layerJson.value(QStringLiteral("savedHashes")).toArray();
        for (int i = 0; i < w * h; ++i) {
            const int cx = i % w, cy = i / w;
            const LayerBlock pngBlock = png.grid.metatile(cx, cy).layer(layer);
            result.map.setSavedHash(cx, cy, layer, hashes.at(i).toString());
            result.map.setPngHash(cx, cy, layer, blockHash(pngBlock));
            const QJsonValue cell = cells.at(i);
            MapEntry entry;
            if (cell.isNull() || cell.isUndefined()) {
                if (!isBlockEmpty(pngBlock)) {
                    entry = MapEntry::rawBlock(pngBlock); // pixels the mapping didn't know about: keep them
                    ++keptRaw;
                }
            } else {
                const QJsonObject o = cell.toObject();
                const int inst = o.value(QStringLiteral("inst")).toInt();
                if (o.value(QStringLiteral("raw")).toBool()) {
                    if (!isBlockEmpty(pngBlock)) entry = MapEntry::rawBlock(pngBlock);
                } else if (o.contains(QStringLiteral("metatile"))) {
                    entry = MapEntry::metatileLink(QUuid::fromString(o.value(QStringLiteral("metatile")).toString()), inst);
                } else if (o.contains(QStringLiteral("prefab"))) {
                    entry = MapEntry::prefabLink(QUuid::fromString(o.value(QStringLiteral("prefab")).toString()),
                                                 o.value(QStringLiteral("dx")).toInt(), o.value(QStringLiteral("dy")).toInt(), inst);
                }
                if (entry.isLink()) {
                    if (entry.ref.isNull() || inst <= 0) {
                        entry = isBlockEmpty(pngBlock) ? MapEntry::empty() : MapEntry::rawBlock(pngBlock);
                        ++damaged;
                    } else {
                        entry.raw = pngBlock; // last-known pixels
                        entry.onDisk = true;
                        maxInstance = qMax(maxInstance, inst);
                    }
                }
            }
            result.map.setEntry(cx, cy, layer, entry);
        }
    }
    result.map.setNextInstance(qMax(root.value(QStringLiteral("nextInstance")).toInt(1), maxInstance + 1));
    if (keptRaw) {
        result.warnings << QObject::tr("%n cell layer(s) had pixels in the PNGs that the mapping didn't know about. "
                                       "They were kept as raw pixels.", nullptr, keptRaw);
    }
    if (damaged) {
        result.warnings << QObject::tr("%n damaged mapping entr(ies) were replaced by the PNG pixels.", nullptr, damaged);
    }
    result.hadMapping = true;
    result.ok = true;
    return result;
}

} // namespace TilesetFile
} // namespace poryset
