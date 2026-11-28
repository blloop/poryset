#ifndef LIBRARYPICKER_H
#define LIBRARYPICKER_H

#include "core/compositor.h"
#include "core/library.h"

#include <QUuid>
#include <QWidget>

class FillTabBar;
class QLabel;
class QScrollArea;
class QStackedWidget;
class QToolButton;

namespace librarypicker_detail {
class PickerCanvas;
}

// Two tabs for choosing something from the library:
//   Metatiles — a tight grid (no gaps) of every library metatile, newest first;
//   Prefabs   — a collage of every prefab, all drawn at the same pixels per
//               metatile, so bigger prefabs look bigger.
// At most one item is selected across both tabs; it gets a highlight border.
// Thumbnails are single-layer (prefabs and metatiles have no layers).
//
// Used in the main window's context panel and as the Prefab Editor's manager.
class LibraryPicker : public QWidget {
    Q_OBJECT

public:
    static constexpr int kMinScale = 1;
    static constexpr int kMaxScale = 4;
    static constexpr int kDefaultScale = 2;

    explicit LibraryPicker(QWidget *parent = nullptr);

    void setLibrary(poryset::Library *library);
    void setTransparentDisplay(poryset::TransparentDisplay display);
    // Text shown in an empty tab.
    void setEmptyHint(const QString &hint);

    // The selected item; id is null when nothing is selected.
    poryset::DraftSave::Kind selectedKind() const { return m_selKind; }
    QUuid selectedId() const { return m_selId; }
    // Selects an item and shows its tab. Emits selectionChanged if it changed.
    void setSelection(poryset::DraftSave::Kind kind, const QUuid &id);
    void clearSelection();

    int scale() const { return m_scale; }
    void setScale(int scale); // 1..4: thumbnail pixels per tileset pixel

    int currentTab() const; // 0 = Metatiles, 1 = Prefabs

    // Where an item's thumbnail is drawn, in the coordinates of its tab's canvas
    // (objectName "canvas_Metatiles" / "canvas_Prefabs"). Invalid if not shown.
    QRect itemRect(poryset::DraftSave::Kind kind, const QUuid &id) const;
    void setCurrentTab(int index);

signals:
    // A click (or clearing) changed the selection. id is null when nothing is selected.
    void selectionChanged(poryset::DraftSave::Kind kind, const QUuid &id);
    // Double-click on an item.
    void itemActivated(poryset::DraftSave::Kind kind, const QUuid &id);

private:
    void rebuild();
    void applySelection(poryset::DraftSave::Kind kind, const QUuid &id, bool notify);

    poryset::Library *m_library = nullptr;
    poryset::TransparentDisplay m_display = poryset::TransparentDisplay::Magenta;
    poryset::DraftSave::Kind m_selKind = poryset::DraftSave::Kind::Metatile;
    QUuid m_selId;
    int m_scale = kDefaultScale;

    FillTabBar *m_tabs;
    QStackedWidget *m_stack;
    QScrollArea *m_scrollAreas[2];
    librarypicker_detail::PickerCanvas *m_canvases[2]; // 0 = metatiles, 1 = prefabs
    QToolButton *m_scaleDown;
    QToolButton *m_scaleUp;
    QLabel *m_scaleLabel;
};

#endif // LIBRARYPICKER_H
