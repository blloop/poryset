#include "ui/importwindow.h"

#include "ui/tilesetview.h"

#include <QCloseEvent>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QSplitter>
#include <QStatusBar>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVBoxLayout>

#include <functional>

using namespace poryset;

namespace importwindow_detail {

// The sources, side by side, each with a small label above it. Selection works
// in 16x16 cells and stays inside the source where the drag started.
class SourceView : public QWidget {
public:
    static constexpr int kScale = 2;   // screen pixels per image pixel
    static constexpr int kGap = 24;    // between sources
    static constexpr int kMargin = 12;

    SourceView(const QStringList &labels, const QVector<LayerGrid> &grids, QWidget *parent)
        : QWidget(parent), m_labels(labels), m_grids(grids) {
        setMouseTracking(true);
        setFocusPolicy(Qt::ClickFocus);
        rerender();
    }

    std::function<void()> onSelectionChanged;

    void setTransparentDisplay(TransparentDisplay display) {
        m_display = display;
        rerender();
    }
    int selectedSource() const { return m_selSource; }
    QRect selectedCells() const { return m_selCells; }
    void select(int source, const QRect &cells) {
        if (source < 0 || source >= m_grids.size() || cells.isEmpty()) {
            m_selSource = -1;
            m_selCells = QRect();
        } else {
            m_selSource = source;
            m_selCells = cells.intersected(gridRect(source));
            if (m_selCells.isEmpty()) m_selSource = -1;
        }
        update();
        if (onSelectionChanged) onSelectionChanged();
    }
    LayerGrid selectedBlock() const {
        if (m_selSource < 0) return LayerGrid();
        return Library::region(m_grids[m_selSource], m_selCells);
    }

protected:
    int unit() const { return kMetatileDim * kScale; }
    int labelHeight() const { return fontMetrics().height() + 4; }
    QRect gridRect(int source) const {
        return QRect(0, 0, m_grids[source].widthMetatiles(), m_grids[source].heightMetatiles());
    }
    // Where a source's image is drawn.
    QRect imageRect(int source) const {
        int x = kMargin;
        for (int i = 0; i < source; ++i) x += m_grids[i].widthMetatiles() * unit() + kGap;
        return QRect(x, kMargin + labelHeight(), m_grids[source].widthMetatiles() * unit(),
                     m_grids[source].heightMetatiles() * unit());
    }
    QRect cellsToRect(int source, const QRect &cells) const {
        const QRect img = imageRect(source);
        return QRect(img.x() + cells.x() * unit(), img.y() + cells.y() * unit(), cells.width() * unit(), cells.height() * unit());
    }
    // The source and cell under `pos`; source -1 if none.
    int hit(const QPoint &pos, QPoint *cell) const {
        for (int i = 0; i < m_grids.size(); ++i) {
            const QRect img = imageRect(i);
            if (img.contains(pos)) {
                *cell = QPoint((pos.x() - img.x()) / unit(), (pos.y() - img.y()) / unit());
                return i;
            }
        }
        return -1;
    }

    void rerender() {
        m_images.clear();
        int width = kMargin, height = 0;
        for (const LayerGrid &g : m_grids) {
            m_images.append(g.isNull() ? QImage() : poryset::render(g, m_display));
            width += g.widthMetatiles() * unit() + kGap;
            height = qMax(height, g.heightMetatiles() * unit());
        }
        setFixedSize(width - kGap + kMargin, kMargin + labelHeight() + height + kMargin);
        update();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Base));
        QFont small = font();
        small.setPointSizeF(small.pointSizeF() * 0.9);
        small.setBold(true);
        p.setFont(small);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        for (int i = 0; i < m_grids.size(); ++i) {
            const QRect img = imageRect(i);
            p.setPen(palette().color(QPalette::Text));
            p.drawText(QRect(img.x(), kMargin, img.width(), labelHeight()), Qt::AlignLeft | Qt::AlignVCenter, m_labels.value(i));
            if (!m_images[i].isNull()) p.drawImage(img, m_images[i]);
            // Faint 16x16 grid, so metatiles are easy to pick out.
            QColor line = Qt::black;
            line.setAlpha(50);
            p.setPen(line);
            for (int x = 0; x <= m_grids[i].widthMetatiles(); ++x) p.drawLine(img.x() + x * unit(), img.top(), img.x() + x * unit(), img.bottom());
            for (int y = 0; y <= m_grids[i].heightMetatiles(); ++y) p.drawLine(img.left(), img.y() + y * unit(), img.right(), img.y() + y * unit());
        }
        // The selection: the same tint, accent border and white inner line as the tilemap.
        const int source = m_dragging ? m_dragSource : m_selSource;
        const QRect cells = m_dragging ? dragCells() : m_selCells;
        if (source >= 0 && !cells.isEmpty()) {
            const QRect r = cellsToRect(source, cells);
            QColor tint = palette().color(QPalette::Highlight);
            tint.setAlpha(60);
            p.fillRect(r, tint);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
            p.setPen(QPen(Qt::white, 1));
            p.drawRect(r.adjusted(2, 2, -3, -3));
        }
        // The metatile under the mouse: a white outline.
        if (m_hoverSource >= 0) {
            const QRect r = cellsToRect(m_hoverSource, QRect(m_hoverCell, QSize(1, 1)));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Qt::white, 2));
            p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
        }
    }

    QRect dragCells() const {
        return QRect(QPoint(qMin(m_anchor.x(), m_current.x()), qMin(m_anchor.y(), m_current.y())),
                     QPoint(qMax(m_anchor.x(), m_current.x()), qMax(m_anchor.y(), m_current.y())));
    }

    static QPoint posOf(QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return event->position().toPoint();
#else
        return event->pos();
#endif
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton && event->button() != Qt::RightButton) return;
        QPoint cell;
        const int source = hit(posOf(event), &cell);
        if (source < 0) return;
        m_dragging = true;
        m_dragButton = event->button();
        m_dragSource = source;
        m_anchor = m_current = cell;
        update();
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        const QPoint pos = posOf(event);
        QPoint cell;
        const int source = hit(pos, &cell);
        if (source != m_hoverSource || cell != m_hoverCell) {
            m_hoverSource = source;
            m_hoverCell = cell;
            update();
        }
        if (m_dragging) {
            // Stay inside the source the drag started in.
            const QRect img = imageRect(m_dragSource);
            const QPoint clamped(qBound(0, (pos.x() - img.x()) / unit(), m_grids[m_dragSource].widthMetatiles() - 1),
                                 qBound(0, (pos.y() - img.y()) / unit(), m_grids[m_dragSource].heightMetatiles() - 1));
            if (clamped != m_current) {
                m_current = clamped;
                update();
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override {
        if (!m_dragging || event->button() != m_dragButton) return;
        m_dragging = false;
        select(m_dragSource, dragCells());
    }

    void leaveEvent(QEvent *) override {
        m_hoverSource = -1;
        update();
    }

    void contextMenuEvent(QContextMenuEvent *event) override {
        event->accept(); // right-drag selects; no menu
    }

private:
    QStringList m_labels;
    QVector<LayerGrid> m_grids;
    QVector<QImage> m_images;
    TransparentDisplay m_display = TransparentDisplay::Magenta;
    int m_selSource = -1;
    QRect m_selCells;
    int m_hoverSource = -1;
    QPoint m_hoverCell;
    bool m_dragging = false;
    Qt::MouseButton m_dragButton = Qt::NoButton;
    int m_dragSource = -1;
    QPoint m_anchor;
    QPoint m_current;
};

} // namespace importwindow_detail

using importwindow_detail::SourceView;

namespace {

// One stamp: the whole tilemap before and after (it's small: 8 columns).
class StampCommand : public QUndoCommand {
public:
    StampCommand(ImportWindow *window, LayerGrid before, LayerGrid after, const QString &text)
        : QUndoCommand(text), m_window(window), m_before(std::move(before)), m_after(std::move(after)) {}
    void undo() override { m_window->setTilemap(m_before); }
    void redo() override { m_window->setTilemap(m_after); }

private:
    ImportWindow *m_window;
    LayerGrid m_before;
    LayerGrid m_after;
};

} // namespace

// ---------------------------------------------------------------------------

ImportWindow::ImportWindow(Library *library, const QStringList &labels, const QVector<LayerGrid> &sources, QWidget *parent)
    : QMainWindow(parent),
      m_library(library),
      m_working(library->tilemap()),
      m_undoStack(new QUndoStack(this)) {
    setWindowFlag(Qt::Window, true);
    resize(1240, 760);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName(QStringLiteral("splitter_Import"));
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(6);

    // Left: the sources.
    auto *left = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(6, 6, 6, 6);
    auto *leftTitle = new QLabel(tr("<b>Select metatiles</b>"), left);
    leftLayout->addWidget(leftTitle);
    auto *scroll = new QScrollArea(left);
    scroll->setObjectName(QStringLiteral("scrollArea_Sources"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setBackgroundRole(QPalette::Base);
    m_sources = new SourceView(labels, sources, scroll);
    m_sources->setObjectName(QStringLiteral("sourceView"));
    scroll->setWidget(m_sources);
    leftLayout->addWidget(scroll, 1);

    // Right: the tilemap.
    auto *right = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(6, 6, 6, 6);
    rightLayout->addWidget(new QLabel(tr("<b>Tilemap</b>"), right));
    m_tilemapView = new TilesetView(right);
    m_tilemapView->setObjectName(QStringLiteral("tilemapView"));
    m_tilemapView->setZoom(2); // Ctrl+wheel zooms
    m_tilemapView->setGridSpacing(16);
    rightLayout->addWidget(m_tilemapView, 1);

    splitter->addWidget(left);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 0);
    splitter->setSizes({ 900, 128 * 2 + 60 }); // room for a tileset's three layers side by side
    splitter->handle(1)->setCursor(Qt::SplitHCursor);
    setCentralWidget(splitter);

    m_hint = new QLabel(this);
    statusBar()->addWidget(m_hint, 1);

    // File > Save / Close, Edit > Undo / Redo.
    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    QAction *saveAction = fileMenu->addAction(tr("&Save"));
    saveAction->setObjectName(QStringLiteral("actionSave"));
    saveAction->setShortcuts(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, [this] {
        if (hasUnsavedChanges()) save();
        else statusBar()->showMessage(tr("Nothing to save."), 3000);
    });
    QAction *closeAction = fileMenu->addAction(tr("&Close"));
    closeAction->setShortcuts(QKeySequence::Close);
    connect(closeAction, &QAction::triggered, this, &QWidget::close);
    QMenu *editMenu = menuBar()->addMenu(tr("&Edit"));
    QAction *undo = editMenu->addAction(tr("&Undo"));
    QAction *redo = editMenu->addAction(tr("&Redo"));
    undo->setObjectName(QStringLiteral("actionUndo"));
    redo->setObjectName(QStringLiteral("actionRedo"));
    undo->setShortcuts(QKeySequence::Undo);
    redo->setShortcuts(QKeySequence::Redo);
    undo->setEnabled(false);
    redo->setEnabled(false);
    connect(undo, &QAction::triggered, m_undoStack, &QUndoStack::undo);
    connect(redo, &QAction::triggered, m_undoStack, &QUndoStack::redo);
    connect(m_undoStack, &QUndoStack::canUndoChanged, undo, &QAction::setEnabled);
    connect(m_undoStack, &QUndoStack::canRedoChanged, redo, &QAction::setEnabled);
    connect(m_undoStack, &QUndoStack::cleanChanged, this, &ImportWindow::updateUi);

    // Hover previews the stamp; a click stamps it.
    m_sources->onSelectionChanged = [this] {
        updatePreview();
        updateUi();
    };
    connect(m_tilemapView, &TilesetView::pixelHovered, this, [this](QPoint pixel) {
        m_hovering = true;
        m_hoverCell = QPoint(pixel.x() / kMetatileDim, pixel.y() / kMetatileDim);
        updatePreview();
    });
    connect(m_tilemapView, &TilesetView::hoverLeft, this, [this] {
        m_hovering = false;
        updatePreview();
    });
    connect(m_tilemapView, &TilesetView::strokeStarted, this, [this](QPoint pixel) {
        const QPoint cell(pixel.x() / kMetatileDim, pixel.y() / kMetatileDim);
        if (m_sources->selectedSource() < 0) {
            statusBar()->showMessage(tr("Select metatiles on the left first."), 3000);
        } else if (!stampAt(cell)) {
            statusBar()->showMessage(tr("Doesn't fit here: the tilemap is 8 metatiles wide."), 3000);
        }
    });
    connect(m_tilemapView, &TilesetView::zoomStepRequested, this, [this](int steps) {
        m_tilemapView->setZoom(m_tilemapView->zoom() + steps);
    });

    refreshTilemap();
    updateUi();
}

void ImportWindow::setTransparentDisplay(TransparentDisplay display) {
    m_display = display;
    m_sources->setTransparentDisplay(display);
    refreshTilemap();
}

int ImportWindow::selectedSource() const {
    return m_sources->selectedSource();
}

QRect ImportWindow::selectedCells() const {
    return m_sources->selectedCells();
}

void ImportWindow::selectCells(int source, const QRect &cells) {
    m_sources->select(source, cells);
}

LayerGrid ImportWindow::selectedBlock() const {
    return m_sources->selectedBlock();
}

int ImportWindow::rowsShown() const {
    return Library::usedRows(m_working) + kExtraRows;
}

bool ImportWindow::hasUnsavedChanges() const {
    const LayerGrid &saved = m_library->tilemap();
    const int rows = qMax(m_working.heightMetatiles(), saved.heightMetatiles());
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < Library::kColumns; ++col) {
            if (Library::cell(m_working, col, row) != Library::cell(saved, col, row)) return true;
        }
    }
    return false;
}

bool ImportWindow::stampAt(const QPoint &cell) {
    const LayerGrid block = selectedBlock();
    if (block.isNull() || cell.x() < 0 || cell.y() < 0 || cell.x() + block.widthMetatiles() > Library::kColumns) {
        return false;
    }
    LayerGrid after = Library::withRows(m_working, qMax(m_working.heightMetatiles(), cell.y() + block.heightMetatiles()));
    for (int dy = 0; dy < block.heightMetatiles(); ++dy) {
        for (int dx = 0; dx < block.widthMetatiles(); ++dx) {
            after.block(cell.x() + dx, cell.y() + dy) = block.block(dx, dy);
        }
    }
    const int w = block.widthMetatiles(), h = block.heightMetatiles();
    m_undoStack->push(new StampCommand(this, m_working, after,
                                       w == 1 && h == 1 ? tr("Stamp metatile") : tr("Stamp %1×%2 metatiles").arg(w).arg(h)));
    return true;
}

void ImportWindow::setTilemap(const LayerGrid &tilemap) {
    m_working = tilemap;
    refreshTilemap();
    updateUi();
}

bool ImportWindow::save() {
    QString error;
    if (!m_library->save(m_working, &error)) {
        QMessageBox::warning(this, tr("Could Not Save"), error);
        return false;
    }
    m_working = m_library->tilemap();
    m_undoStack->setClean();
    refreshTilemap();
    updateUi();
    statusBar()->showMessage(tr("Saved the tilemap."), 4000);
    return true;
}

void ImportWindow::refreshTilemap() {
    // Always some empty rows below the content, so the tilemap seems to go on forever.
    const LayerGrid shown = Library::withRows(m_working, rowsShown());
    m_tilemapView->setImage(poryset::render(shown, m_display));
    updatePreview();
}

void ImportWindow::updatePreview() {
    const LayerGrid block = selectedBlock();
    if (!m_hovering || block.isNull()) {
        m_tilemapView->clearOverlay();
        return;
    }
    const bool fits = m_hoverCell.x() + block.widthMetatiles() <= Library::kColumns;
    m_tilemapView->setOverlay(poryset::render(block, m_display),
                              QPoint(m_hoverCell.x() * kMetatileDim, m_hoverCell.y() * kMetatileDim),
                              palette().color(QPalette::Highlight), QString(), !fits);
}

void ImportWindow::updateUi() {
    setWindowModified(hasUnsavedChanges());
    if (m_sources->selectedSource() < 0) {
        m_hint->setText(tr("Click or drag on the left to select metatiles, then click in the tilemap to stamp them."));
    } else {
        const QRect cells = m_sources->selectedCells();
        m_hint->setText(tr("%1×%2 selected. Click in the tilemap to stamp it.").arg(cells.width()).arg(cells.height()));
    }
}

void ImportWindow::closeEvent(QCloseEvent *event) {
    if (hasUnsavedChanges()) {
        QMessageBox box(QMessageBox::Question, tr("Unsaved Changes"),
                        tr("Save the imported metatiles to the tilemap before closing?"),
                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
        box.setDefaultButton(QMessageBox::Save);
        switch (box.exec()) {
        case QMessageBox::Save:
            if (!save()) {
                event->ignore();
                return;
            }
            break;
        case QMessageBox::Discard:
            break;
        default:
            event->ignore();
            return;
        }
    }
    QMainWindow::closeEvent(event);
}
