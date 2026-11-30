#ifndef TILEMAPPICKER_H
#define TILEMAPPICKER_H

#include "core/compositor.h"
#include "core/library.h"

#include <QPoint>
#include <QRect>
#include <QWidget>

class QLabel;
class QScrollArea;
class QToolButton;

namespace tilemappicker_detail {
class PickerCanvas;
}

// Shows the tilemap image: 8 metatiles wide, as many rows as it has, every cell
// drawn (empty ones show the transparent display). Thumbnails are single-layer
// (metatiles have no layers until they're placed).
//
// Click a metatile to select it, or drag with the left or right mouse button to
// select a rectangle of them; the whole rectangle is highlighted. The selection
// is a rectangle of cell positions.
//
// Used in the main window's context panel (region selection; the selection is
// what gets stamped onto the tileset) and in the Tilemap Editor (one metatile at
// a time, with its own selection).
class TilemapPicker : public QWidget {
    Q_OBJECT

public:
    static constexpr int kColumns = poryset::Library::kColumns;
    static constexpr int kMinScale = 1;
    static constexpr int kMaxScale = 4;
    static constexpr int kDefaultScale = 2;

    explicit TilemapPicker(QWidget *parent = nullptr);

    // Shows the library's tilemap and follows its changes.
    void setLibrary(poryset::Library *library);
    // Shows this grid instead (e.g. the Tilemap Editor's unsaved working copy).
    void setTilemap(const poryset::LayerGrid &tilemap);
    const poryset::LayerGrid &tilemap() const { return m_grid; }
    void setTransparentDisplay(poryset::TransparentDisplay display);
    // Text shown when the tilemap has no rows.
    void setEmptyHint(const QString &hint);

    // On (the default): click or left/right-drag selects a rectangle. Off: only a
    // left click selects, one metatile at a time, the moment the button goes down.
    void setRegionSelectionEnabled(bool enabled);

    // The selected rectangle, in cells (column, row); null when nothing is selected.
    QRect selectionRect() const { return m_selRect; }
    // Selects a rectangle of cells (clamped to the tilemap). Emits selectionChanged if it changed.
    void setSelectionRect(const QRect &cells);
    // The selection's top-left cell; (-1, -1) if nothing is selected.
    QPoint selectedCell() const { return m_selRect.isNull() ? QPoint(-1, -1) : m_selRect.topLeft(); }
    // Selects one cell and scrolls to it. Emits selectionChanged if it changed.
    void setSelectedCell(const QPoint &cell);
    void clearSelection();

    int scale() const { return m_scale; }
    void setScale(int scale); // 1..4: thumbnail pixels per tileset pixel
    // Shows or hides the −/+ thumbnail size buttons (shown by default).
    void setScaleControlsVisible(bool visible);

    // Where a cell is drawn, in the coordinates of the grid (objectName "canvas_Tilemap").
    QRect cellRect(const QPoint &cell) const;
    // The panel width that shows all 8 columns without scrolling sideways.
    int preferredWidth() const;

signals:
    // A click, a finished drag, or clearing changed the selection.
    void selectionChanged();
    // Double-click on a cell.
    void cellActivated(const QPoint &cell);

private:
    void rebuild();
    void applySelection(const QRect &cells, bool notify);

    poryset::Library *m_library = nullptr;
    poryset::LayerGrid m_grid = poryset::LayerGrid(kColumns, 0);
    poryset::TransparentDisplay m_display = poryset::TransparentDisplay::Magenta;
    QRect m_selRect;
    int m_scale = kDefaultScale;

    QScrollArea *m_scrollArea;
    tilemappicker_detail::PickerCanvas *m_canvas;
    QWidget *m_scaleRow;
    QToolButton *m_scaleDown;
    QToolButton *m_scaleUp;
    QLabel *m_scaleLabel;
};

#endif // TILEMAPPICKER_H
