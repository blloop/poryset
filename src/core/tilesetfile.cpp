#include "core/tilesetfile.h"

#include "core/tilesetscaffold.h"

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QSaveFile>

namespace poryset {
namespace TilesetFile {

namespace {
bool writeAtomically(const QString &path, const QByteArray &bytes, QString *error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        *error = QObject::tr("Could not write \"%1\": %2").arg(QDir::toNativeSeparators(path), file.errorString());
        return false;
    }
    return true;
}
} // namespace

SaveResult save(const QString &folder, const TilesetMap &map) {
    SaveResult result;
    const MetatileGrid pixels = map.toGrid();

    // Encode all three first, so a failure doesn't leave a mix of old and new layers.
    QByteArray pngs[kLayerCount];
    for (int l = 0; l < kLayerCount; ++l) {
        QImage image(pixels.widthPx(), pixels.heightPx(), QImage::Format_RGB32);
        for (int py = 0; py < image.height(); ++py) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(py));
            for (int px = 0; px < image.width(); ++px) {
                line[px] = pixels.pixel(kAllLayers[l], px, py).toRgb();
            }
        }
        QBuffer buffer(&pngs[l]);
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG")) {
            result.error = QObject::tr("Could not encode %1.").arg(QLatin1String(kLayerFileNames[l]));
            return result;
        }
    }
    if (!QDir().mkpath(folder)) {
        result.error = QObject::tr("Could not create the folder \"%1\".").arg(QDir::toNativeSeparators(folder));
        return result;
    }
    for (int l = 0; l < kLayerCount; ++l) {
        if (!writeAtomically(QDir(folder).filePath(QLatin1String(kLayerFileNames[l])), pngs[l], &result.error)) {
            return result;
        }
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
    result.map = TilesetMap::fromGrid(png.grid);
    result.ok = true;
    return result;
}

} // namespace TilesetFile
} // namespace poryset
