#include "core/tilesetscaffold.h"

#include "core/gbacolor.h"

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>

namespace poryset {

const char *const kLayerFileNames[3] = { "bottom.png", "middle.png", "top.png" };

bool isValidTilesetName(const QString &name) {
    static const QRegularExpression re(
        QStringLiteral("^[A-Za-z0-9_-]{1,%1}$").arg(kMaxNameLength));
    return re.match(name).hasMatch();
}

bool isValidTilesetHeight(int heightPx) {
    return heightPx >= kMinHeightPx
        && heightPx <= kMaxHeightPx
        && heightPx % kHeightStepPx == 0;
}

int metatileCountForHeight(int heightPx) {
    return kMetatilesPerRow * (heightPx / kMetatileSizePx);
}

QString defaultTilesetsRoot() {
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(docs).filePath(QStringLiteral("poryset/tilesets"));
}

QString checkTilesetTarget(const QString &parentDir, const QString &name) {
    if (!isValidTilesetName(name)) {
        return QStringLiteral("Invalid tileset name \"%1\". Use 1-%2 letters, digits, '_' or '-'.")
            .arg(name).arg(kMaxNameLength);
    }
    if (parentDir.trimmed().isEmpty()) {
        return QStringLiteral("No location was chosen.");
    }
    const QString target = QDir(QDir::cleanPath(QDir(parentDir).absolutePath())).filePath(name);
    const QFileInfo info(target);
    if (info.exists()) {
        if (!info.isDir()) {
            return QStringLiteral("\"%1\" already exists and is not a folder.").arg(target);
        }
        if (!QDir(target).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            return QStringLiteral("The folder \"%1\" already exists and is not empty.").arg(target);
        }
    }
    return QString();
}

static ScaffoldResult failure(const QString &error) {
    ScaffoldResult result;
    result.ok = false;
    result.error = error;
    return result;
}

ScaffoldResult createBlankTileset(const QString &parentDir, const QString &name, int heightPx) {
    if (!isValidTilesetName(name)) {
        return failure(QStringLiteral(
            "Invalid tileset name \"%1\". Use 1-%2 letters, digits, '_' or '-'.")
            .arg(name).arg(kMaxNameLength));
    }
    if (!isValidTilesetHeight(heightPx)) {
        return failure(QStringLiteral(
            "Invalid height %1 px. It must be %2-%3 px and a multiple of %4.")
            .arg(heightPx).arg(kMinHeightPx).arg(kMaxHeightPx).arg(kHeightStepPx));
    }
    if (parentDir.trimmed().isEmpty()) {
        return failure(QStringLiteral("No location was chosen."));
    }

    const QString parentPath = QDir::cleanPath(QDir(parentDir).absolutePath());
    const QString targetPath = QDir(parentPath).filePath(name);

    // The target must not exist, or must be an empty folder.
    const QFileInfo targetInfo(targetPath);
    bool targetExisted = targetInfo.exists();
    if (targetExisted) {
        if (!targetInfo.isDir()) {
            return failure(QStringLiteral("\"%1\" already exists and is not a folder.").arg(targetPath));
        }
        if (!QDir(targetPath).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
            return failure(QStringLiteral("The folder \"%1\" already exists and is not empty.").arg(targetPath));
        }
    }

    // Render and encode the image once; all three layers are identical.
    QImage image(kTilesetWidthPx, heightPx, QImage::Format_RGB32);
    if (image.isNull()) {
        return failure(QStringLiteral("Could not allocate a %1x%2 image.").arg(kTilesetWidthPx).arg(heightPx));
    }
    image.fill(GbaColor::transparent().toRgb());

    QByteArray pngBytes;
    {
        QBuffer buffer(&pngBytes);
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "PNG")) {
            return failure(QStringLiteral("Could not encode the PNG image."));
        }
    }

    // Create the folders (the parent may not exist yet, e.g. the default location).
    if (!QDir().mkpath(targetPath)) {
        return failure(QStringLiteral("Could not create the folder \"%1\".").arg(targetPath));
    }

    // Write each layer atomically. On failure, remove what this call created.
    QStringList written;
    for (const char *fileName : kLayerFileNames) {
        const QString filePath = QDir(targetPath).filePath(QString::fromLatin1(fileName));
        QSaveFile file(filePath);
        bool ok = file.open(QIODevice::WriteOnly)
               && file.write(pngBytes) == pngBytes.size()
               && file.commit();
        if (!ok) {
            const QString reason = file.errorString();
            for (const QString &path : written) {
                QFile::remove(path);
            }
            if (!targetExisted) {
                QDir().rmdir(targetPath);
            }
            return failure(QStringLiteral("Could not write \"%1\": %2").arg(filePath, reason));
        }
        written.append(filePath);
    }

    ScaffoldResult result;
    result.ok = true;
    result.folderPath = targetPath;
    return result;
}

} // namespace poryset
