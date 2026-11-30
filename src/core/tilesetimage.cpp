#include "core/tilesetimage.h"

#include "core/tilesetscaffold.h"

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>

namespace poryset {
namespace TilesetImage {

static TilesetLoadResult failure(const QString &error) {
    TilesetLoadResult result;
    result.ok = false;
    result.error = error;
    return result;
}

TilesetLoadResult loadFolder(const QString &folderPath) {
    const QFileInfo folderInfo(folderPath);
    if (!folderInfo.isDir()) {
        return failure(QStringLiteral("\"%1\" is not a folder.")
            .arg(QDir::toNativeSeparators(folderInfo.absoluteFilePath())));
    }
    const QDir dir(folderInfo.absoluteFilePath());

    // Read all three layers.
    QImage images[kLayerCount];
    for (int i = 0; i < kLayerCount; ++i) {
        const QString fileName = QString::fromLatin1(kLayerFileNames[i]);
        const QString filePath = dir.filePath(fileName);
        if (!QFileInfo::exists(filePath)) {
            return failure(QStringLiteral("Missing layer file: %1").arg(fileName));
        }
        QImageReader reader(filePath);
        QImage image = reader.read();
        if (image.isNull()) {
            return failure(QStringLiteral("Could not read %1: %2").arg(fileName, reader.errorString()));
        }
        // Converts indexed/grayscale/RGB images to a common format we can read pixel by pixel.
        images[i] = image.convertToFormat(QImage::Format_ARGB32);
    }

    // Validate sizes.
    for (int i = 0; i < kLayerCount; ++i) {
        if (images[i].width() != kTilesetWidthPx) {
            return failure(QStringLiteral("%1 is %2 px wide. Layer images must be exactly %3 px wide.")
                .arg(QString::fromLatin1(kLayerFileNames[i])).arg(images[i].width()).arg(kTilesetWidthPx));
        }
    }
    const int sourceHeight = images[0].height();
    if (images[1].height() != sourceHeight || images[2].height() != sourceHeight) {
        return failure(QStringLiteral("The layer heights differ: %1 %2 px, %3 %4 px, %5 %6 px. All three must match.")
            .arg(QString::fromLatin1(kLayerFileNames[0])).arg(images[0].height())
            .arg(QString::fromLatin1(kLayerFileNames[1])).arg(images[1].height())
            .arg(QString::fromLatin1(kLayerFileNames[2])).arg(images[2].height()));
    }
    if (sourceHeight % kMetatileDim != 0) {
        return failure(QStringLiteral("The layer images are %1 px tall. The height must be a multiple of %2 px.")
            .arg(sourceHeight).arg(kMetatileDim));
    }
    if (sourceHeight > kMaxHeightPx) {
        return failure(QStringLiteral("The layer images are %1 px tall. The maximum is %2 px.")
            .arg(sourceHeight).arg(kMaxHeightPx));
    }

    TilesetLoadResult result;

    // Pad up to the next multiple of 64 (poryset's own rule).
    int height = sourceHeight;
    if (height < kMinHeightPx || height % kHeightStepPx != 0) {
        height = qMax(kMinHeightPx, ((height + kHeightStepPx - 1) / kHeightStepPx) * kHeightStepPx);
        result.report.paddedFromHeightPx = sourceHeight;
    }

    // Convert every pixel. Rows below sourceHeight stay transparent.
    result.grid = MetatileGrid(kMetatilesPerRow, height / kMetatileDim);
    for (int i = 0; i < kLayerCount; ++i) {
        const Layer layer = kAllLayers[i];
        const QImage &image = images[i];
        for (int y = 0; y < sourceHeight; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < kTilesetWidthPx; ++x) {
                const ImportedPixel p = importRgba(line[x]);
                if (p.quantized) ++result.report.quantizedPixels;
                if (p.alphaZero) ++result.report.alphaZeroPixels;
                if (p.partialAlpha) ++result.report.partialAlphaPixels;
                if (!p.color.isTransparent()) {
                    result.grid.setPixel(layer, x, y, p.color);
                }
            }
        }
    }

    result.ok = true;
    result.folderPath = dir.absolutePath();
    result.name = folderInfo.fileName();
    return result;
}

LayerGrid toLayerGrid(const QImage &image, int minColumns) {
    if (image.isNull() || image.width() == 0 || image.height() == 0) return LayerGrid();
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    const int cols = qMax(minColumns, (argb.width() + kMetatileDim - 1) / kMetatileDim);
    const int rows = (argb.height() + kMetatileDim - 1) / kMetatileDim;
    LayerGrid grid(cols, rows);
    for (int y = 0; y < argb.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(argb.constScanLine(y));
        for (int x = 0; x < argb.width() && x < cols * kMetatileDim; ++x) {
            const ImportedPixel p = importRgba(line[x]);
            if (!p.color.isTransparent()) grid.setPixel(x, y, p.color);
        }
    }
    return grid;
}

} // namespace TilesetImage
} // namespace poryset
