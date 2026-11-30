#include "core/library.h"

#include "core/tilesetimage.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>

namespace poryset {

Library::Library(const QString &filePath, QObject *parent)
    : QObject(parent),
      m_filePath(filePath) {}

QString Library::defaultFilePath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("tilemap.png"));
}

// ---------------------------------------------------------------------------
// Grid helpers

LayerGrid Library::withRows(const LayerGrid &grid, int rows) {
    LayerGrid out(kColumns, qMax(0, rows));
    const int copy = qMin(rows, grid.heightMetatiles());
    for (int row = 0; row < copy; ++row) {
        for (int col = 0; col < kColumns && col < grid.widthMetatiles(); ++col) {
            out.block(col, row) = grid.block(col, row);
        }
    }
    return out;
}

int Library::usedRows(const LayerGrid &grid) {
    for (int row = grid.heightMetatiles() - 1; row >= 0; --row) {
        for (int col = 0; col < grid.widthMetatiles(); ++col) {
            if (!isBlockEmpty(grid.block(col, row))) return row + 1;
        }
    }
    return 0;
}

LayerBlock Library::cell(const LayerGrid &grid, int col, int row) {
    if (col < 0 || row < 0 || col >= grid.widthMetatiles() || row >= grid.heightMetatiles()) {
        return LayerBlock{};
    }
    return grid.block(col, row);
}

LayerGrid Library::region(const LayerGrid &grid, const QRect &cells) {
    if (cells.isEmpty()) return LayerGrid();
    LayerGrid out(cells.width(), cells.height());
    for (int dy = 0; dy < cells.height(); ++dy) {
        for (int dx = 0; dx < cells.width(); ++dx) {
            out.block(dx, dy) = cell(grid, cells.x() + dx, cells.y() + dy);
        }
    }
    return out;
}

LayerBlock Library::metatile(int col, int row) const {
    return cell(m_tilemap, col, row);
}

LayerGrid Library::region(const QRect &cells) const {
    return region(m_tilemap, cells);
}

// ---------------------------------------------------------------------------
// Saving

bool Library::save(const LayerGrid &tilemap, QString *error) {
    if (m_readOnly) {
        if (error) {
            *error = tr("The tilemap file couldn't be loaded without losing pixels, so it is read-only. "
                        "No changes can be saved.");
        }
        return false;
    }
    const LayerGrid trimmed = withRows(tilemap, usedRows(tilemap));
    if (!writeFile(trimmed, error)) {
        return false;
    }
    m_tilemap = trimmed;
    emit changed();
    return true;
}

bool Library::writeFile(const LayerGrid &trimmed, QString *error) const {
    const QFileInfo info(m_filePath);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error) *error = tr("Could not create the folder \"%1\".").arg(QDir::toNativeSeparators(info.absolutePath()));
        return false;
    }
    // Keep two poryset windows from writing at the same time.
    QLockFile lock(m_filePath + QStringLiteral(".lock"));
    if (!lock.tryLock(2000)) {
        if (error) *error = tr("The tilemap is being saved by another poryset window. Try again.");
        return false;
    }
    // Keep the previous version as tilemap.png.bak.
    if (QFile::exists(m_filePath)) {
        const QString backup = m_filePath + QStringLiteral(".bak");
        QFile::remove(backup);
        QFile::copy(m_filePath, backup);
    }
    if (trimmed.heightMetatiles() == 0) {
        // Nothing in it: no file (an image can't be 0 px tall).
        if (QFile::exists(m_filePath) && !QFile::remove(m_filePath)) {
            if (error) *error = tr("Could not remove \"%1\".").arg(QDir::toNativeSeparators(m_filePath));
            return false;
        }
        return true;
    }

    QImage image(trimmed.widthPx(), trimmed.heightPx(), QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            line[x] = trimmed.pixel(x, y).toRgb(); // transparent is rgb(248,0,248)
        }
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG")) {
        if (error) *error = tr("Could not encode the tilemap image.");
        return false;
    }
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        if (error) *error = tr("Could not write \"%1\": %2").arg(QDir::toNativeSeparators(m_filePath), file.errorString());
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Loading

Library::LoadStatus Library::load() {
    m_tilemap = LayerGrid(kColumns, 0);
    m_loadWarnings.clear();
    m_readOnly = false;

    if (!QFile::exists(m_filePath)) {
        emit changed();
        return LoadStatus::Missing;
    }
    QImageReader reader(m_filePath);
    const QImage image = reader.read();
    if (image.isNull()) {
        const QString reason = reader.errorString();
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        const QString moved = m_filePath + QStringLiteral(".corrupt-") + stamp;
        if (QFile::rename(m_filePath, moved)) {
            m_loadWarnings << tr("The tilemap image couldn't be read (%1). It was moved to \"%2\" and an empty "
                                 "tilemap was started.").arg(reason, QDir::toNativeSeparators(moved));
        } else {
            m_loadWarnings << tr("The tilemap image couldn't be read (%1), and it couldn't be moved aside. "
                                 "The tilemap is read-only until the file is fixed or removed.").arg(reason);
            m_readOnly = true;
        }
        emit changed();
        return LoadStatus::Corrupt;
    }

    LoadStatus status = LoadStatus::Loaded;
    if (image.width() > kColumns * kMetatileDim) {
        m_loadWarnings << tr("The tilemap image is %1 px wide, wider than the %2 px tilemap. Only the first %2 px "
                             "are shown, and it is read-only so the rest isn't lost.")
                              .arg(image.width()).arg(kColumns * kMetatileDim);
        m_readOnly = true;
        status = LoadStatus::ReadOnly;
    }
    // Colors floored to 15-bit, alpha 0 transparent, padded to whole rows.
    m_tilemap = withRows(TilesetImage::toLayerGrid(image, kColumns),
                         (image.height() + kMetatileDim - 1) / kMetatileDim);
    emit changed();
    return status;
}

} // namespace poryset
