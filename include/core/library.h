#ifndef LIBRARY_H
#define LIBRARY_H

#include "core/metatile.h"

#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>

namespace poryset {

// The tilemap: one machine-wide PNG, 8 metatiles (128 px) wide, holding every
// metatile you've made. A metatile is a 16x16 cell, identified by its position;
// a fully transparent cell is empty. Transparent pixels are stored as
// rgb(248,0,248), like the tileset layers.
//
// Saving writes the whole image at once (keeping the previous file as .bak) and
// trims empty rows off the bottom, so the file is only as tall as it needs to be.
class Library : public QObject {
    Q_OBJECT

public:
    static constexpr int kColumns = 8;

    enum class LoadStatus {
        Loaded,   // read successfully (possibly adjusted; see loadWarnings)
        Missing,  // no file yet: an empty tilemap
        Corrupt,  // unreadable: moved to tilemap.png.corrupt-<timestamp>, empty tilemap
        ReadOnly, // too wide to load without losing pixels: shown, but never saved over
    };

    explicit Library(const QString &filePath, QObject *parent = nullptr);

    // <AppDataLocation>/tilemap.png
    static QString defaultFilePath();

    QString filePath() const { return m_filePath; }

    LoadStatus load();
    // Problems found by the last load(), for showing to the user.
    QStringList loadWarnings() const { return m_loadWarnings; }
    bool isReadOnly() const { return m_readOnly; }

    // The whole tilemap (kColumns wide; rows() may be 0).
    const LayerGrid &tilemap() const { return m_tilemap; }
    int rows() const { return m_tilemap.heightMetatiles(); }
    // One cell; transparent outside the tilemap.
    LayerBlock metatile(int col, int row) const;
    // A rectangle of cells; cells outside the tilemap are transparent. A null
    // grid for an empty rectangle.
    LayerGrid region(const QRect &cells) const;

    // Replaces the tilemap and writes it, trimmed to its last non-empty row (an
    // empty tilemap removes the file). On failure returns false, sets *error and
    // leaves the tilemap unchanged.
    bool save(const LayerGrid &tilemap, QString *error = nullptr);

    // Helpers for kColumns-wide grids.
    static LayerGrid withRows(const LayerGrid &grid, int rows); // cut, or padded with empty rows
    static int usedRows(const LayerGrid &grid);                 // up to the last non-empty row
    static LayerBlock cell(const LayerGrid &grid, int col, int row); // transparent outside
    static LayerGrid region(const LayerGrid &grid, const QRect &cells);

signals:
    void changed();

private:
    bool writeFile(const LayerGrid &trimmed, QString *error) const;

    QString m_filePath;
    LayerGrid m_tilemap = LayerGrid(kColumns, 0);
    QStringList m_loadWarnings;
    bool m_readOnly = false;
};

} // namespace poryset

#endif // LIBRARY_H
