#include "ui/tilemappicker.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <functional>

using namespace poryset;

namespace tilemappicker_detail {

struct PickerItem {
    QUuid id;
    QImage image; // 16x16, single layer
    QString tooltip;
};

// Paints the tilemap grid and handles clicks and drag-selection on it.
class PickerCanvas : public QWidget {
public:
    explicit PickerCanvas(QWidget *parent) : QWidget(parent) {
        setFocusPolicy(Qt::ClickFocus);
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    std::function<void(const QRect &)> onSelecting; // while dragging (cells)
    std::function<void(const QRect &)> onSelected;  // press without drag, or drag finished (cells)
    std::function<void(int)> onActivated;           // item index (double-click)
    std::function<void()> onEscape;

    void setItems(QVector<PickerItem> items) {
        m_items = std::move(items);
        relayout();
    }
    const QVector<PickerItem> &items() const { return m_items; }

    void setScale(int scale) {
        m_scale = scale;
        relayout();
    }
    void setSelection(const QRect &cells) {
        m_selection = cells;
        update();
    }
    void setEmptyHint(const QString &hint) {
        m_emptyHint = hint;
        update();
    }
    void setRegionSelection(bool enabled) { m_regionSelection = enabled; }
    int unit() const { return kMetatileDim * m_scale; }
    int rows() const { return (m_items.size() + TilemapPicker::kColumns - 1) / TilemapPicker::kColumns; }
    QRect cellRect(int col, int row) const { return QRect(col * unit(), row * unit(), unit(), unit()); }
    QRect itemRect(int index) const {
        if (index < 0 || index >= m_items.size()) return QRect();
        return cellRect(index % TilemapPicker::kColumns, index / TilemapPicker::kColumns);
    }
    int indexOf(const QUuid &id) const {
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items[i].id == id) return i;
        }
        return -1;
    }

protected:
    void relayout() {
        const int w = TilemapPicker::kColumns * unit();
        const int h = m_items.isEmpty() ? 60 : rows() * unit();
        setFixedSize(w, h);
        update();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Base));
        if (m_items.isEmpty()) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect().adjusted(6, 6, -6, -6), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_emptyHint);
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        for (int i = 0; i < m_items.size(); ++i) {
            p.drawImage(itemRect(i), m_items[i].image);
        }
        if (!m_selection.isNull()) {
            // The whole selected rectangle: a light tint plus a 2 px accent border
            // with a 1 px contrasting inner line.
            const QRect r(m_selection.x() * unit(), m_selection.y() * unit(),
                          m_selection.width() * unit(), m_selection.height() * unit());
            QColor tint = palette().color(QPalette::Highlight);
            tint.setAlpha(60);
            p.fillRect(r, tint);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
            p.setPen(QPen(Qt::white, 1));
            p.drawRect(r.adjusted(2, 2, -3, -3));
        }
    }

    // The grid cell under `pos`, clamped into the grid; invalid if the grid is empty.
    QPoint cellAt(const QPoint &pos, bool clamp) const {
        if (m_items.isEmpty()) return QPoint(-1, -1);
        int col = pos.x() < 0 ? -1 : pos.x() / unit();
        int row = pos.y() < 0 ? -1 : pos.y() / unit();
        if (clamp) {
            col = qBound(0, col, TilemapPicker::kColumns - 1);
            row = qBound(0, row, rows() - 1);
        } else if (col < 0 || row < 0 || col >= TilemapPicker::kColumns || row >= rows()) {
            return QPoint(-1, -1);
        }
        return QPoint(col, row);
    }

    // The cells between the drag's start and `to`, in any direction. (Not
    // QRect(a, b).normalized(): its corners are inclusive, so dragging back by one
    // cell gives a zero size that normalized() leaves empty.)
    QRect dragRect(const QPoint &to) const {
        return QRect(QPoint(qMin(m_anchor.x(), to.x()), qMin(m_anchor.y(), to.y())),
                     QPoint(qMax(m_anchor.x(), to.x()), qMax(m_anchor.y(), to.y())));
    }

    static QPoint posOf(QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return event->position().toPoint();
#else
        return event->pos();
#endif
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (!m_regionSelection) {
            // One metatile, selected on press. Empty slots don't change the selection.
            if (event->button() == Qt::LeftButton) {
                const QPoint cell = cellAt(posOf(event), false);
                const int i = cell.x() < 0 ? -1 : cell.y() * TilemapPicker::kColumns + cell.x();
                if (i >= 0 && i < m_items.size() && onSelected) onSelected(QRect(cell, QSize(1, 1)));
            }
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton) {
            const QPoint cell = cellAt(posOf(event), false);
            if (cell.x() >= 0) {
                m_dragButton = event->button();
                m_anchor = cell;
                m_current = cell;
                if (onSelecting) onSelecting(dragRect(cell));
            }
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (m_dragButton != Qt::NoButton) {
            const QPoint cell = cellAt(posOf(event), true);
            if (cell != m_current) {
                m_current = cell;
                if (onSelecting) onSelecting(dragRect(cell));
            }
        }
        QWidget::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == m_dragButton && m_dragButton != Qt::NoButton) {
            m_dragButton = Qt::NoButton;
            if (onSelected) onSelected(dragRect(m_current));
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            const QPoint cell = cellAt(posOf(event), false);
            const int i = cell.x() < 0 ? -1 : cell.y() * TilemapPicker::kColumns + cell.x();
            if (i >= 0 && i < m_items.size() && onActivated) onActivated(i);
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override {
        event->accept(); // right-drag selects; no menu
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape && onEscape) {
            onEscape();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    bool event(QEvent *e) override {
        if (e->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(e);
            const QPoint cell = cellAt(help->pos(), false);
            const int i = cell.x() < 0 ? -1 : cell.y() * TilemapPicker::kColumns + cell.x();
            if (i >= 0 && i < m_items.size()) {
                QToolTip::showText(help->globalPos(), m_items[i].tooltip, this, itemRect(i));
            } else {
                QToolTip::hideText();
                e->ignore();
            }
            return true;
        }
        return QWidget::event(e);
    }

private:
    QVector<PickerItem> m_items;
    int m_scale = TilemapPicker::kDefaultScale;
    QRect m_selection;
    QString m_emptyHint;
    bool m_regionSelection = true;
    Qt::MouseButton m_dragButton = Qt::NoButton;
    QPoint m_anchor;
    QPoint m_current;
};

} // namespace tilemappicker_detail

using tilemappicker_detail::PickerCanvas;
using tilemappicker_detail::PickerItem;

// ---------------------------------------------------------------------------

TilemapPicker::TilemapPicker(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setObjectName(QStringLiteral("scrollArea_Tilemap"));
    m_scrollArea->setWidgetResizable(false);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded); // the panel may be narrower than 8 columns
    m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setBackgroundRole(QPalette::Base); // fill below and beside the grid too
    m_canvas = new PickerCanvas(m_scrollArea);
    m_canvas->setObjectName(QStringLiteral("canvas_Tilemap"));
    m_scrollArea->setWidget(m_canvas);
    layout->addWidget(m_scrollArea, 1);

    m_canvas->onSelecting = [this](const QRect &cells) {
        m_canvas->setSelection(cells); // highlight while dragging; selectionChanged comes on release
    };
    m_canvas->onSelected = [this](const QRect &cells) {
        applySelection(cells, true);
    };
    m_canvas->onActivated = [this](int index) {
        const QUuid id = m_ids.value(index);
        applySelection(QRect(index % kColumns, index / kColumns, 1, 1), true);
        emit itemActivated(id);
    };
    m_canvas->onEscape = [this] { clearSelection(); };

    // Thumbnail size.
    auto *scaleRow = new QHBoxLayout();
    scaleRow->setSpacing(2);
    m_scaleDown = new QToolButton(this);
    m_scaleDown->setObjectName(QStringLiteral("toolButton_ScaleDown"));
    m_scaleDown->setText(QStringLiteral("−"));
    m_scaleDown->setToolTip(tr("Smaller thumbnails"));
    m_scaleLabel = new QLabel(this);
    m_scaleLabel->setObjectName(QStringLiteral("label_Scale"));
    m_scaleLabel->setAlignment(Qt::AlignCenter);
    m_scaleUp = new QToolButton(this);
    m_scaleUp->setObjectName(QStringLiteral("toolButton_ScaleUp"));
    m_scaleUp->setText(QStringLiteral("+"));
    m_scaleUp->setToolTip(tr("Bigger thumbnails"));
    scaleRow->addWidget(m_scaleDown);
    scaleRow->addWidget(m_scaleLabel, 1);
    scaleRow->addWidget(m_scaleUp);
    layout->addLayout(scaleRow);

    connect(m_scaleDown, &QToolButton::clicked, this, [this] { setScale(m_scale - 1); });
    connect(m_scaleUp, &QToolButton::clicked, this, [this] { setScale(m_scale + 1); });

    setEmptyHint(tr("The tilemap is empty."));
    setScale(kDefaultScale);
}

int TilemapPicker::rowCount() const {
    return (m_ids.size() + kColumns - 1) / kColumns;
}

QRect TilemapPicker::itemRect(const QUuid &id) const {
    return m_canvas->itemRect(m_canvas->indexOf(id));
}

int TilemapPicker::preferredWidth() const {
    return kColumns * kMetatileDim * m_scale + style()->pixelMetric(QStyle::PM_ScrollBarExtent) + 2;
}

void TilemapPicker::setLibrary(Library *library) {
    if (m_library) {
        disconnect(m_library, nullptr, this, nullptr);
    }
    m_library = library;
    if (m_library) {
        connect(m_library, &Library::changed, this, &TilemapPicker::rebuild);
    }
    rebuild();
}

void TilemapPicker::setMetatiles(const QVector<LibraryMetatile> &metatiles) {
    if (m_library) {
        disconnect(m_library, nullptr, this, nullptr);
        m_library = nullptr;
    }
    m_list = metatiles;
    rebuild();
}

void TilemapPicker::setTransparentDisplay(TransparentDisplay display) {
    if (m_display == display) return;
    m_display = display;
    rebuild();
}

void TilemapPicker::setEmptyHint(const QString &hint) {
    m_canvas->setEmptyHint(hint);
}

void TilemapPicker::setRegionSelectionEnabled(bool enabled) {
    m_regionSelection = enabled;
    m_canvas->setRegionSelection(enabled);
    if (!enabled && !m_selRect.isNull() && (m_selRect.width() > 1 || m_selRect.height() > 1)) {
        applySelection(QRect(m_selRect.topLeft(), QSize(1, 1)), true);
    }
}

void TilemapPicker::setScale(int scale) {
    m_scale = qBound(kMinScale, scale, kMaxScale);
    m_canvas->setScale(m_scale);
    m_scaleLabel->setText(QStringLiteral("%1×").arg(m_scale));
    m_scaleDown->setEnabled(m_scale > kMinScale);
    m_scaleUp->setEnabled(m_scale < kMaxScale);
}

MetatileSelection TilemapPicker::selection() const {
    MetatileSelection sel;
    if (m_selRect.isNull()) return sel;
    sel.width = m_selRect.width();
    sel.height = m_selRect.height();
    for (int row = m_selRect.top(); row <= m_selRect.bottom(); ++row) {
        for (int col = m_selRect.left(); col <= m_selRect.right(); ++col) {
            sel.ids.append(m_ids.value(row * kColumns + col)); // null past the last metatile
        }
    }
    return sel;
}

QUuid TilemapPicker::selectedId() const {
    if (m_selRect.isNull()) return QUuid();
    return m_ids.value(m_selRect.top() * kColumns + m_selRect.left());
}

QVector<QUuid> TilemapPicker::selectedIds() const {
    QVector<QUuid> ids;
    for (const QUuid &id : selection().ids) {
        if (!id.isNull()) ids.append(id);
    }
    return ids;
}

void TilemapPicker::setSelectionRect(const QRect &cells) {
    applySelection(cells, true);
}

void TilemapPicker::setSelection(const QUuid &id) {
    const int index = m_ids.indexOf(id);
    if (index < 0) {
        clearSelection();
        return;
    }
    applySelection(QRect(index % kColumns, index / kColumns, 1, 1), true);
    const QRect r = itemRect(id);
    m_scrollArea->ensureVisible(r.center().x(), r.center().y(), r.width() / 2 + 4, r.height() / 2 + 4);
}

void TilemapPicker::clearSelection() {
    applySelection(QRect(), true);
}

void TilemapPicker::applySelection(const QRect &cells, bool notify) {
    QRect next = cells.normalized().intersected(QRect(0, 0, kColumns, rowCount()));
    if (next.isEmpty()) next = QRect();
    // Nothing but empty slots past the last metatile: nothing to select.
    if (!next.isNull()) {
        bool any = false;
        for (int row = next.top(); row <= next.bottom() && !any; ++row) {
            for (int col = next.left(); col <= next.right() && !any; ++col) {
                any = row * kColumns + col < m_ids.size();
            }
        }
        if (!any) next = QRect();
    }
    const bool changed = next != m_selRect;
    m_selRect = next;
    m_canvas->setSelection(next);
    if (changed && notify) {
        emit selectionChanged();
    }
}

void TilemapPicker::rebuild() {
    rebuildFrom(m_library ? m_library->metatiles() : m_list);
}

void TilemapPicker::rebuildFrom(const QVector<LibraryMetatile> &metatiles) {
    const QUuid selectedBefore = selectedId();
    QVector<PickerItem> items;
    m_ids.clear();
    {
        // Oldest first (library order), so metatiles keep their places as new ones are added.
        for (const LibraryMetatile &m : metatiles) {
            LayerGrid grid(1, 1);
            grid.block(0, 0) = m.pixels;
            PickerItem item;
            item.id = m.id;
            item.image = poryset::render(grid, m_display);
            item.tooltip = tr("Metatile %1").arg(m.id.toString(QUuid::WithoutBraces).left(8));
            items.append(item);
            m_ids.append(m.id);
        }
    }
    m_canvas->setItems(items);

    if (!m_regionSelection) {
        // One metatile at a time: keep that metatile selected wherever it is now,
        // or select nothing if it's gone. (Keeping the cell would quietly select
        // whatever moved into it.)
        const int index = selectedBefore.isNull() ? -1 : m_ids.indexOf(selectedBefore);
        applySelection(index < 0 ? QRect() : QRect(index % kColumns, index / kColumns, 1, 1), true);
        return;
    }
    // Keep the selection where it is (its metatiles may have changed), trimmed to the grid.
    const QRect before = m_selRect;
    applySelection(before, false);
    if (!before.isNull()) {
        emit selectionChanged(); // the selected pixels may differ even if the rectangle didn't
    }
}
