#ifndef TILEMAPPICKER_H
#define TILEMAPPICKER_H

#include "core/compositor.h"
#include "core/library.h"

#include <QRect>
#include <QUuid>
#include <QWidget>

class QLabel;
class QScrollArea;
class QToolButton;

namespace tilemappicker_detail {
class PickerCanvas;
}

// The tilemap: every library metatile in a tight grid with a fixed 8 columns
// (the tileset's width), oldest first, so each metatile keeps its place as new
// ones are added. Thumbnails are single-layer (metatiles have no layers until
// they're placed).
//
// Click a metatile to select it, or drag with the left or right mouse button to
// select a rectangle of them; the whole rectangle is highlighted. The selection
// is what the main window stamps onto the tileset.
//
// Used in the main window's context panel (region selection) and in the Tilemap
// Editor (one metatile at a time, with its own selection).
class TilemapPicker : public QWidget {
    Q_OBJECT

public:
    static constexpr int kColumns = 8;
    static constexpr int kMinScale = 1;
    static constexpr int kMaxScale = 4;
    static constexpr int kDefaultScale = 2;

    explicit TilemapPicker(QWidget *parent = nullptr);

    // Shows the library's metatiles and follows its changes.
    void setLibrary(poryset::Library *library);
    // Shows this list instead (e.g. the Tilemap Editor's unsaved working copy).
    void setMetatiles(const QVector<poryset::LibraryMetatile> &metatiles);
    void setTransparentDisplay(poryset::TransparentDisplay display);
    // Text shown when the library is empty.
    void setEmptyHint(const QString &hint);

    // On (the default): click or left/right-drag selects a rectangle. Off: only a
    // left click selects, one metatile at a time, the moment the button goes down;
    // clicks on empty slots are ignored.
    void setRegionSelectionEnabled(bool enabled);

    // The selected rectangle, in grid cells (column, row); null when nothing is selected.
    QRect selectionRect() const { return m_selRect; }
    // Selects a rectangle of cells (clamped to the grid). Emits selectionChanged if it changed.
    void setSelectionRect(const QRect &cells);
    // The selected metatiles, row-major; empty slots are null ids.
    poryset::MetatileSelection selection() const;
    // The metatile in the selection's top-left cell; null if none.
    QUuid selectedId() const;
    // Every metatile in the selection (empty slots left out).
    QVector<QUuid> selectedIds() const;
    // Selects one metatile and scrolls to it. Emits selectionChanged if it changed.
    void setSelection(const QUuid &id);
    void clearSelection();

    int scale() const { return m_scale; }
    void setScale(int scale); // 1..4: thumbnail pixels per tileset pixel

    // Where a metatile's thumbnail is drawn, in the coordinates of the grid
    // (objectName "canvas_Tilemap"). Invalid if not shown.
    QRect itemRect(const QUuid &id) const;
    // The panel width that shows all 8 columns without scrolling sideways.
    int preferredWidth() const;

signals:
    // A click, a finished drag, or clearing changed the selection.
    void selectionChanged();
    // Double-click on a metatile.
    void itemActivated(const QUuid &id);

private:
    void rebuild();
    void rebuildFrom(const QVector<poryset::LibraryMetatile> &metatiles);
    void applySelection(const QRect &cells, bool notify);
    int rowCount() const;

    poryset::Library *m_library = nullptr;
    QVector<poryset::LibraryMetatile> m_list; // shown when there's no library
    poryset::TransparentDisplay m_display = poryset::TransparentDisplay::Magenta;
    QVector<QUuid> m_ids; // grid order
    QRect m_selRect;
    bool m_regionSelection = true;
    int m_scale = kDefaultScale;

    QScrollArea *m_scrollArea;
    tilemappicker_detail::PickerCanvas *m_canvas;
    QToolButton *m_scaleDown;
    QToolButton *m_scaleUp;
    QLabel *m_scaleLabel;
};

#endif // TILEMAPPICKER_H
