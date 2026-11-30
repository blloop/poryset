#ifndef IMPORTWINDOW_H
#define IMPORTWINDOW_H

#include "core/compositor.h"
#include "core/library.h"

#include <QMainWindow>
#include <QRect>
#include <QStringList>
#include <QVector>

class QLabel;
class QUndoStack;
class TilesetView;

namespace importwindow_detail {
class SourceView;
}

// The Import window (Tilemap Editor > Import): sources on the left, the tilemap
// on the right.
//
// The sources are one or more labelled images shown side by side: the three
// layers of a tileset (Bottom, Middle, Top), or one image file. Hovering shows
// a white outline on a metatile; clicking selects it, and dragging with the left
// or right button selects a rectangle of metatiles within one source.
//
// The tilemap scrolls on past its last row, so a block can be stamped anywhere.
// Hovering it previews the stamp; clicking stamps it (one undo step each). File >
// Save (Cmd+S) writes the tilemap file; closing with unsaved stamps asks first.
class ImportWindow : public QMainWindow {
    Q_OBJECT

public:
    // Empty rows shown below the tilemap's content, so there's always room to stamp.
    static constexpr int kExtraRows = 16;

    ImportWindow(poryset::Library *library, const QStringList &labels, const QVector<poryset::LayerGrid> &sources,
                 QWidget *parent = nullptr);

    void setTransparentDisplay(poryset::TransparentDisplay display);

    // The selected source (-1: none) and rectangle of cells in it.
    int selectedSource() const;
    QRect selectedCells() const;
    void selectCells(int source, const QRect &cells);
    // The selected block of metatiles; null if nothing is selected.
    poryset::LayerGrid selectedBlock() const;

    // Stamps the selected block with its top-left at a tilemap cell. False if
    // nothing is selected or it would stick out past the right edge.
    bool stampAt(const QPoint &cell);

    // The tilemap with the stamps so far (not saved yet).
    const poryset::LayerGrid &tilemap() const { return m_working; }
    // How many rows the tilemap view shows (content plus kExtraRows).
    int rowsShown() const;
    bool hasUnsavedChanges() const;
    // Writes the tilemap file. False (after telling the user) if it couldn't.
    bool save();
    QUndoStack *undoStack() const { return m_undoStack; }

    // Used by the undo commands.
    void setTilemap(const poryset::LayerGrid &tilemap);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void refreshTilemap();
    void updatePreview();
    void updateUi();

    poryset::Library *m_library;
    poryset::LayerGrid m_working;
    poryset::TransparentDisplay m_display = poryset::TransparentDisplay::Magenta;
    importwindow_detail::SourceView *m_sources;
    TilesetView *m_tilemapView;
    QLabel *m_hint;
    QUndoStack *m_undoStack;
    bool m_hovering = false;
    QPoint m_hoverCell;
};

#endif // IMPORTWINDOW_H
