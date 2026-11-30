#include "ui/tilemappicker.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <functional>

using namespace poryset;

namespace tilemappicker_detail {

// Paints the tilemap and handles clicks and drag-selection on it.
class PickerCanvas : public QWidget {
public:
    explicit PickerCanvas(QWidget *parent) : QWidget(parent) {
        setFocusPolicy(Qt::ClickFocus);
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    std::function<void(const QRect &)> onSelecting; // while dragging (cells)
    std::function<void(const QRect &)> onSelected;  // press without drag, or drag finished (cells)
    std::function<void(const QPoint &)> onActivated; // double-click (cell)
    std::function<void()> onEscape;

    void setImage(const QImage &image, int rows) {
        m_image = image;
        m_rows = rows;
        relayout();
    }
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
    QRect cellRect(const QPoint &cell) const {
        if (cell.x() < 0 || cell.y() < 0 || cell.x() >= TilemapPicker::kColumns || cell.y() >= m_rows) return QRect();
        return QRect(cell.x() * unit(), cell.y() * unit(), unit(), unit());
    }

protected:
    void relayout() {
        setFixedSize(TilemapPicker::kColumns * unit(), m_rows == 0 ? 60 : m_rows * unit());
        update();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Base));
        if (m_rows == 0) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect().adjusted(6, 6, -6, -6), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_emptyHint);
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(QRect(0, 0, TilemapPicker::kColumns * unit(), m_rows * unit()), m_image);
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

    // The cell under `pos`, clamped into the tilemap; (-1, -1) if it's empty or (not clamping) outside.
    QPoint cellAt(const QPoint &pos, bool clamp) const {
        if (m_rows == 0) return QPoint(-1, -1);
        int col = pos.x() < 0 ? -1 : pos.x() / unit();
        int row = pos.y() < 0 ? -1 : pos.y() / unit();
        if (clamp) {
            col = qBound(0, col, TilemapPicker::kColumns - 1);
            row = qBound(0, row, m_rows - 1);
        } else if (col < 0 || row < 0 || col >= TilemapPicker::kColumns || row >= m_rows) {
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
            // One metatile, selected on press.
            if (event->button() == Qt::LeftButton) {
                const QPoint cell = cellAt(posOf(event), false);
                if (cell.x() >= 0 && onSelected) onSelected(QRect(cell, QSize(1, 1)));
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
            if (cell.x() >= 0 && onActivated) onActivated(cell);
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
            if (cell.x() >= 0) {
                const int index = cell.y() * TilemapPicker::kColumns + cell.x();
                QToolTip::showText(help->globalPos(), tr("Metatile %1 (%2, %3)").arg(index).arg(cell.x()).arg(cell.y()),
                                   this, cellRect(cell));
            } else {
                QToolTip::hideText();
                e->ignore();
            }
            return true;
        }
        return QWidget::event(e);
    }

private:
    QImage m_image;
    int m_rows = 0;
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
    m_canvas->onActivated = [this](const QPoint &cell) {
        applySelection(QRect(cell, QSize(1, 1)), true);
        emit cellActivated(cell);
    };
    m_canvas->onEscape = [this] { clearSelection(); };

    // Thumbnail size.
    m_scaleRow = new QWidget(this);
    auto *scaleRow = new QHBoxLayout(m_scaleRow);
    scaleRow->setContentsMargins(0, 0, 0, 0);
    scaleRow->setSpacing(2);
    m_scaleDown = new QToolButton(m_scaleRow);
    m_scaleDown->setObjectName(QStringLiteral("toolButton_ScaleDown"));
    m_scaleDown->setText(QStringLiteral("−"));
    m_scaleDown->setToolTip(tr("Smaller thumbnails"));
    m_scaleLabel = new QLabel(m_scaleRow);
    m_scaleLabel->setObjectName(QStringLiteral("label_Scale"));
    m_scaleLabel->setAlignment(Qt::AlignCenter);
    m_scaleUp = new QToolButton(m_scaleRow);
    m_scaleUp->setObjectName(QStringLiteral("toolButton_ScaleUp"));
    m_scaleUp->setText(QStringLiteral("+"));
    m_scaleUp->setToolTip(tr("Bigger thumbnails"));
    scaleRow->addWidget(m_scaleDown);
    scaleRow->addWidget(m_scaleLabel, 1);
    scaleRow->addWidget(m_scaleUp);
    layout->addWidget(m_scaleRow);

    connect(m_scaleDown, &QToolButton::clicked, this, [this] { setScale(m_scale - 1); });
    connect(m_scaleUp, &QToolButton::clicked, this, [this] { setScale(m_scale + 1); });

    setEmptyHint(tr("The tilemap is empty."));
    setScale(kDefaultScale);
    rebuild();
}

QRect TilemapPicker::cellRect(const QPoint &cell) const {
    return m_canvas->cellRect(cell);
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
        connect(m_library, &Library::changed, this, [this] {
            m_grid = m_library->tilemap();
            rebuild();
        });
        m_grid = m_library->tilemap();
    }
    rebuild();
}

void TilemapPicker::setTilemap(const LayerGrid &tilemap) {
    if (m_library) {
        disconnect(m_library, nullptr, this, nullptr);
        m_library = nullptr;
    }
    m_grid = Library::withRows(tilemap, tilemap.heightMetatiles());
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

void TilemapPicker::setScaleControlsVisible(bool visible) {
    m_scaleRow->setVisible(visible);
}

void TilemapPicker::setSelectionRect(const QRect &cells) {
    applySelection(cells, true);
}

void TilemapPicker::setSelectedCell(const QPoint &cell) {
    applySelection(QRect(cell, QSize(1, 1)), true);
    const QRect r = cellRect(cell);
    if (r.isValid()) {
        m_scrollArea->ensureVisible(r.center().x(), r.center().y(), r.width() / 2 + 4, r.height() / 2 + 4);
    }
}

void TilemapPicker::clearSelection() {
    applySelection(QRect(), true);
}

void TilemapPicker::applySelection(const QRect &cells, bool notify) {
    QRect next = cells.isNull() ? QRect() : cells.intersected(QRect(0, 0, kColumns, m_grid.heightMetatiles()));
    if (next.isEmpty()) next = QRect();
    const bool changed = next != m_selRect;
    m_selRect = next;
    m_canvas->setSelection(next);
    if (changed && notify) {
        emit selectionChanged();
    }
}

void TilemapPicker::rebuild() {
    const int rows = m_grid.heightMetatiles();
    m_canvas->setImage(rows > 0 ? poryset::render(m_grid, m_display) : QImage(), rows);
    // Cells keep their places, so the selection stays (trimmed to the tilemap).
    const QRect before = m_selRect;
    applySelection(before, false);
    if (!before.isNull()) {
        emit selectionChanged(); // the selected pixels may have changed even if the rectangle didn't
    }
}
