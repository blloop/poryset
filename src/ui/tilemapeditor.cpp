#include "ui/tilemapeditor.h"
#include "ui_tilemapeditor.h"

#include "core/compositor.h"
#include "core/paintops.h"
#include "core/tilesetfile.h"
#include "core/tilesetimage.h"
#include "ui/importwindow.h"
#include "ui/tilemappicker.h"
#include "ui/tilesetsession.h"
#include "ui/viewstate.h"

#include <QAction>
#include <QClipboard>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QUndoCommand>
#include <QUndoGroup>
#include <QUndoStack>

using namespace poryset;

namespace {

quint32 pixelKey(QPoint p) {
    return (static_cast<quint32>(p.y()) << 16) | static_cast<quint32>(p.x() & 0xFFFF);
}

quint32 cellKey(const QPoint &cell) {
    return (static_cast<quint32>(cell.y()) << 8) | static_cast<quint32>(cell.x() & 0xFF);
}

} // namespace

// One change to one metatile's pixels (a pencil stroke, a paste, Clear), undone
// and redone as a single step.
class PaintStrokeCommand : public QUndoCommand {
public:
    struct Change { QPoint pixel; GbaColor before; GbaColor after; };

    // alreadyApplied: the changes are on screen already (a stroke painted live), so
    // the first redo() only records them. Otherwise (paste, Clear) redo() applies them.
    PaintStrokeCommand(TilemapEditor *editor, const QPoint &cell, QVector<Change> changes,
                       bool alreadyApplied = true, const QString &text = QObject::tr("Paint"))
        : QUndoCommand(text), m_editor(editor), m_cell(cell), m_changes(std::move(changes)),
          m_alreadyApplied(alreadyApplied) {}

    void undo() override {
        for (int i = m_changes.size() - 1; i >= 0; --i) {
            m_editor->setPixel(m_cell, m_changes[i].pixel, m_changes[i].before);
        }
        m_editor->metatileChanged(m_cell);
    }
    void redo() override {
        if (m_alreadyApplied) { // the stroke was painted live while dragging
            m_alreadyApplied = false;
            return;
        }
        for (const Change &c : m_changes) {
            m_editor->setPixel(m_cell, c.pixel, c.after);
        }
        m_editor->metatileChanged(m_cell);
    }

private:
    TilemapEditor *m_editor;
    QPoint m_cell;
    QVector<Change> m_changes;
    bool m_alreadyApplied;
};

// ---------------------------------------------------------------------------

TilemapEditor::TilemapEditor(Library *library, QWidget *parent)
    : QMainWindow(parent),
      ui(new Ui::TilemapEditor),
      m_library(library),
      m_viewState(new ViewState(this)),
      m_undoGroup(new QUndoGroup(this)) {
    ui->setupUi(this);
    setWindowFlag(Qt::Window, true);

    // Tilemap | editor | color; the editor gets the extra space.
    ui->splitter->setStretchFactor(0, 0);
    ui->splitter->setStretchFactor(1, 1);
    ui->splitter->setStretchFactor(2, 0);
    // The tilemap is always shown at 2×, and its panel is exactly as wide as that.
    ui->tilemapPicker->setScale(2);
    ui->tilemapPicker->setScaleControlsVisible(false);
    const QMargins margins = ui->widget_Manager->layout()->contentsMargins();
    ui->widget_Manager->setFixedWidth(ui->tilemapPicker->preferredWidth() + margins.left() + margins.right());
    ui->splitter->setSizes({ ui->widget_Manager->width(), 520, 170 });
    ui->splitter->setHandleWidth(6);
    ui->splitter->handle(1)->setCursor(Qt::SplitHCursor);
    ui->splitter->handle(2)->setCursor(Qt::SplitHCursor);

    // One metatile at a time, scaled to fill the middle area on black, with a
    // line around every pixel.
    ui->canvasView->setFitToView(true);
    ui->canvasView->setGridSpacing(static_cast<int>(m_viewState->gridMode()));
    ui->canvasView->setHoverOutlineEnabled(true);
    connect(m_viewState, &ViewState::transparentDisplayChanged, this, &TilemapEditor::refreshCanvas);
    connect(m_viewState, &ViewState::gridModeChanged, this, [this](GridMode mode) {
        ui->canvasView->setGridSpacing(static_cast<int>(mode));
    });

    // Position readout of the hovered pixel.
    auto *positionLabel = new QLabel(this);
    positionLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    statusBar()->addPermanentWidget(positionLabel);
    connect(ui->canvasView, &TilesetView::pixelHovered, this, [this, positionLabel](QPoint p) {
        if (!isOpen()) return;
        const GbaColor c = m_working.block(m_current.x(), m_current.y())[p.y() * kMetatileDim + p.x()];
        positionLabel->setText(tr("x %1, y %2  %3").arg(p.x()).arg(p.y())
                                   .arg(c.isTransparent() ? tr("transparent") : c.toHex()));
    });
    connect(ui->canvasView, &TilesetView::hoverLeft, positionLabel, &QLabel::clear);

    // Pencil.
    connect(ui->canvasView, &TilesetView::strokeStarted, this, &TilemapEditor::onStrokeStarted);
    connect(ui->canvasView, &TilesetView::strokeMoved, this, &TilemapEditor::onStrokeMoved);
    connect(ui->canvasView, &TilesetView::strokeEnded, this, &TilemapEditor::onStrokeEnded);

    // Right-click a pixel: pick up its color (transparent included) for painting.
    connect(ui->canvasView, &TilesetView::rightClicked, this, [this](QPoint pixel, Qt::KeyboardModifiers) {
        if (!isOpen() || pixel.x() < 0 || pixel.y() < 0 || pixel.x() >= kMetatileDim || pixel.y() >= kMetatileDim) return;
        const GbaColor color = currentBlock()[pixel.y() * kMetatileDim + pixel.x()];
        ui->colorPicker->setColor(color);
        statusBar()->showMessage(color.isTransparent() ? tr("Picked transparent")
                                                       : tr("Picked %1").arg(color.toHex()), 3000);
    });

    // Undo / redo (the buttons, or Cmd+Z / Cmd+Shift+Z while this window is active),
    // for the metatile on screen: each metatile keeps its own history. The labels
    // stay "Undo" and "Redo" (no "Undo Paint").
    auto *undoAction = new QAction(tr("Undo"), this);
    auto *redoAction = new QAction(tr("Redo"), this);
    undoAction->setObjectName(QStringLiteral("actionUndo"));
    redoAction->setObjectName(QStringLiteral("actionRedo"));
    undoAction->setShortcuts(QKeySequence::Undo);
    redoAction->setShortcuts(QKeySequence::Redo);
    undoAction->setEnabled(false);
    redoAction->setEnabled(false);
    connect(undoAction, &QAction::triggered, m_undoGroup, &QUndoGroup::undo);
    connect(redoAction, &QAction::triggered, m_undoGroup, &QUndoGroup::redo);
    connect(m_undoGroup, &QUndoGroup::canUndoChanged, undoAction, &QAction::setEnabled);
    connect(m_undoGroup, &QUndoGroup::canRedoChanged, redoAction, &QAction::setEnabled);
    addAction(undoAction);
    addAction(redoAction);
    ui->pushButton_Undo->setEnabled(false);
    ui->pushButton_Redo->setEnabled(false);
    ui->pushButton_Undo->setToolTip(tr("Undo (%1)").arg(QKeySequence(QKeySequence::Undo).toString(QKeySequence::NativeText)));
    ui->pushButton_Redo->setToolTip(tr("Redo (%1)").arg(QKeySequence(QKeySequence::Redo).toString(QKeySequence::NativeText)));
    connect(ui->pushButton_Undo, &QPushButton::clicked, undoAction, &QAction::trigger);
    connect(ui->pushButton_Redo, &QPushButton::clicked, redoAction, &QAction::trigger);
    connect(undoAction, &QAction::changed, ui->pushButton_Undo, [this, undoAction] {
        ui->pushButton_Undo->setEnabled(undoAction->isEnabled());
    });
    connect(redoAction, &QAction::changed, ui->pushButton_Redo, [this, redoAction] {
        ui->pushButton_Redo->setEnabled(redoAction->isEnabled());
    });

    // Save (Cmd+S on macOS, Ctrl+S elsewhere): writes the tilemap.
    auto *saveAction = new QAction(tr("Save"), this);
    saveAction->setObjectName(QStringLiteral("actionSave"));
    saveAction->setShortcuts(QKeySequence::Save);
    saveAction->setShortcutContext(Qt::WindowShortcut);
    connect(saveAction, &QAction::triggered, this, [this] {
        if (m_library->isReadOnly()) {
            statusBar()->showMessage(tr("The tilemap is read-only, so nothing can be saved."), 4000);
        } else if (!hasUnsavedChanges()) {
            statusBar()->showMessage(tr("Nothing to save."), 3000);
        } else {
            saveAll();
        }
    });
    addAction(saveAction);

    // Copy (Cmd+C) the open metatile as a 16x16 image; Paste (Cmd+V) an image over it.
    auto *copyAction = new QAction(tr("Copy"), this);
    copyAction->setObjectName(QStringLiteral("actionCopy"));
    copyAction->setShortcuts(QKeySequence::Copy);
    copyAction->setShortcutContext(Qt::WindowShortcut);
    connect(copyAction, &QAction::triggered, this, &TilemapEditor::copyMetatile);
    addAction(copyAction);
    auto *pasteAction = new QAction(tr("Paste"), this);
    pasteAction->setObjectName(QStringLiteral("actionPaste"));
    pasteAction->setShortcuts(QKeySequence::Paste);
    pasteAction->setShortcutContext(Qt::WindowShortcut);
    connect(pasteAction, &QAction::triggered, this, &TilemapEditor::pasteImage);
    addAction(pasteAction);

    connect(ui->pushButton_NewRow, &QPushButton::clicked, this, &TilemapEditor::newRow);
    connect(ui->pushButton_Clear, &QPushButton::clicked, this, &TilemapEditor::clearMetatile);

    // Import: a menu with the two sources.
    auto *importMenu = new QMenu(ui->pushButton_Import);
    QAction *fromTileset = importMenu->addAction(tr("Import from Tileset…"));
    fromTileset->setObjectName(QStringLiteral("actionImportFromTileset"));
    QAction *fromImage = importMenu->addAction(tr("Import from Image…"));
    fromImage->setObjectName(QStringLiteral("actionImportFromImage"));
    connect(fromTileset, &QAction::triggered, this, &TilemapEditor::importFromTileset);
    connect(fromImage, &QAction::triggered, this, [this] { importFromImage(); });
    ui->pushButton_Import->setMenu(importMenu);

    // The tilemap shows the editor's copy, one metatile selected at a time (no
    // region selection), separate from the main window's selection.
    ui->tilemapPicker->setEmptyHint(tr("The tilemap is empty. Click New Row to start."));
    ui->tilemapPicker->setRegionSelectionEnabled(false);
    connect(ui->tilemapPicker, &TilemapPicker::selectionChanged, this, &TilemapEditor::onTilemapSelectionChanged);
    connect(m_library, &Library::changed, this, &TilemapEditor::onLibraryChanged);
    connect(m_viewState, &ViewState::transparentDisplayChanged, ui->tilemapPicker, &TilemapPicker::setTransparentDisplay);

    m_saved = m_library->tilemap();
    m_working = m_saved;
    refreshTilemap();
    updateUi();
}

TilemapEditor::~TilemapEditor() {
    // The undo stacks are deleted after this, and a stack clears itself (signalling
    // indexChanged) as it goes. Don't let that reach updateUi() once ui is gone.
    for (QUndoStack *stack : m_stacks) disconnect(stack, nullptr, this, nullptr);
    disconnect(m_undoGroup, nullptr, this, nullptr);
    delete ui;
}

void TilemapEditor::applyPreferences(int gridSpacing, const QColor &gridColor, int pickerScale) {
    // The grid size is set in Preferences (16 or 8 px), shared with the main window.
    m_viewState->setGridMode(gridSpacing == 8 ? GridMode::Grid8 : GridMode::Grid16);
    ui->canvasView->setGridColor(gridColor);
    Q_UNUSED(pickerScale); // the editor's tilemap is always 2× (the main window's follows Preferences)
}

TilemapPicker *TilemapEditor::tilemapPicker() const {
    return ui->tilemapPicker;
}

// ---------------------------------------------------------------------------
// The editor's copy

bool TilemapEditor::isOpen() const {
    return m_current.x() >= 0 && m_current.y() >= 0 && m_current.x() < Library::kColumns
        && m_current.y() < m_working.heightMetatiles();
}

LayerBlock &TilemapEditor::currentBlock() {
    return m_working.block(m_current.x(), m_current.y());
}

bool TilemapEditor::isModified(const QPoint &cell) const {
    return Library::cell(m_working, cell.x(), cell.y()) != Library::cell(m_saved, cell.x(), cell.y());
}

int TilemapEditor::unsavedCount() const {
    int count = 0;
    const int rows = qMax(m_working.heightMetatiles(), m_saved.heightMetatiles());
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < Library::kColumns; ++col) {
            if (isModified(QPoint(col, row))) ++count;
        }
    }
    return count;
}

bool TilemapEditor::hasUnsavedChanges() const {
    return unsavedCount() > 0;
}

QUndoStack *TilemapEditor::stackFor(const QPoint &cell) {
    QUndoStack *&stack = m_stacks[cellKey(cell)];
    if (!stack) {
        stack = new QUndoStack(this);
        m_undoGroup->addStack(stack);
        connect(stack, &QUndoStack::indexChanged, this, &TilemapEditor::updateUi);
    }
    return stack;
}

void TilemapEditor::dropStacks() {
    for (QUndoStack *stack : m_stacks) {
        m_undoGroup->removeStack(stack);
        stack->deleteLater();
    }
    m_stacks.clear();
}

// ---------------------------------------------------------------------------
// The tilemap (left)

void TilemapEditor::selectCell(const QPoint &cell) {
    m_selectingInTilemap = true;
    if (cell.x() < 0) {
        ui->tilemapPicker->clearSelection();
    } else {
        ui->tilemapPicker->setSelectedCell(cell);
    }
    m_selectingInTilemap = false;
}

void TilemapEditor::refreshTilemap() {
    m_selectingInTilemap = true; // a rebuild that keeps the selection isn't a click
    ui->tilemapPicker->setTilemap(m_working);
    m_selectingInTilemap = false;
}

void TilemapEditor::openFirstMetatile() {
    if (m_working.heightMetatiles() > 0) {
        openMetatile(QPoint(0, 0));
    } else {
        m_current = QPoint(-1, -1);
        m_undoGroup->setActiveStack(nullptr);
        refreshCanvas();
        selectCell(m_current);
        updateUi();
    }
}

void TilemapEditor::openMetatile(const QPoint &cell) {
    if (cell.x() < 0 || cell.y() < 0 || cell.x() >= Library::kColumns || cell.y() >= m_working.heightMetatiles()) return;
    if (cell != m_current) {
        m_stroke = Stroke();
        m_current = cell;
        m_undoGroup->setActiveStack(stackFor(cell));
        refreshCanvas();
    }
    selectCell(cell);
    updateUi();
}

void TilemapEditor::onTilemapSelectionChanged() {
    if (m_selectingInTilemap) {
        updateUi();
        return;
    }
    const QPoint cell = ui->tilemapPicker->selectedCell();
    if (cell.x() < 0) {
        selectCell(m_current); // cleared (Esc): the selection follows what's open
        return;
    }
    openMetatile(cell); // no prompt: unsaved edits stay in the editor's copy
}

void TilemapEditor::onLibraryChanged() {
    if (m_saving) return; // saveAll() catches up afterwards
    // The file changed (e.g. an import was saved): take it, keeping unsaved edits.
    const LayerGrid saved = m_library->tilemap();
    LayerGrid next = Library::withRows(saved, qMax(saved.heightMetatiles(), m_working.heightMetatiles()));
    for (int row = 0; row < m_working.heightMetatiles(); ++row) {
        for (int col = 0; col < Library::kColumns; ++col) {
            if (isModified(QPoint(col, row))) next.block(col, row) = m_working.block(col, row);
        }
    }
    m_saved = saved;
    m_working = next;
    refreshTilemap();
    if (!isOpen()) {
        openFirstMetatile();
    } else {
        refreshCanvas();
        selectCell(m_current);
    }
    updateUi();
}

void TilemapEditor::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    if (!isOpen()) {
        openFirstMetatile();
    }
}

// ---------------------------------------------------------------------------
// Display

void TilemapEditor::refreshCanvas() {
    if (!isOpen()) {
        ui->canvasView->clear();
        return;
    }
    LayerGrid grid(1, 1);
    grid.block(0, 0) = currentBlock();
    ui->canvasView->setImage(poryset::render(grid, m_viewState->transparentDisplay()));
}

QString TilemapEditor::title(const QPoint &cell) const {
    return tr("Metatile %1 (%2, %3)").arg(cell.y() * Library::kColumns + cell.x()).arg(cell.x()).arg(cell.y());
}

void TilemapEditor::updateUi() {
    const bool readOnly = m_library->isReadOnly();
    const bool open = isOpen();
    const int unsaved = unsavedCount();

    ui->label_ReadOnlyBanner->setVisible(readOnly);
    if (!open) {
        ui->label_Header->setText(tr("The tilemap is empty. Click New Row to start."));
    } else {
        QString header = QStringLiteral("<b>%1</b>").arg(title(m_current).toHtmlEscaped());
        if (isModified(m_current)) header += tr(" <i>(edited)</i>");
        ui->label_Header->setText(header);
    }
    // [*]: macOS shows the unsaved dot in the close button; elsewhere it's a "*".
    setWindowTitle(tr("Tilemap Editor[*]"));
    setWindowModified(unsaved > 0);

    ui->pushButton_NewRow->setEnabled(!readOnly);
    ui->pushButton_Clear->setEnabled(!readOnly && open && !isBlockEmpty(m_working.block(m_current.x(), m_current.y())));
    ui->pushButton_Import->setEnabled(!readOnly);

    if (unsaved == 0) {
        ui->label_DraftNote->clear();
    } else {
        ui->label_DraftNote->setText(unsaved == 1 ? tr("1 metatile has unsaved changes.")
                                                  : tr("%1 metatiles have unsaved changes.").arg(unsaved));
    }
    updateCanvasCursor();
}

void TilemapEditor::updateCanvasCursor() {
    const bool canPaint = isOpen() && !m_library->isReadOnly();
    ui->canvasView->viewport()->setCursor(canPaint ? Qt::CrossCursor : Qt::ForbiddenCursor);
}

// ---------------------------------------------------------------------------
// Painting

void TilemapEditor::setPixel(const QPoint &cell, QPoint pixel, GbaColor color) {
    if (cell.x() < 0 || cell.y() < 0 || cell.x() >= Library::kColumns || cell.y() >= m_working.heightMetatiles()) return;
    if (pixel.x() >= 0 && pixel.y() >= 0 && pixel.x() < kMetatileDim && pixel.y() < kMetatileDim) {
        m_working.block(cell.x(), cell.y())[pixel.y() * kMetatileDim + pixel.x()] = color;
    }
}

void TilemapEditor::metatileChanged(const QPoint &cell) {
    if (cell == m_current) refreshCanvas();
    refreshTilemap(); // the thumbnail shows the edit
    updateUi();
}

void TilemapEditor::onStrokeStarted(QPoint pixel) {
    if (!isOpen()) {
        return;
    }
    if (m_library->isReadOnly()) {
        statusBar()->showMessage(tr("The tilemap is read-only, so nothing can be painted."), 4000);
        return;
    }
    m_stroke = Stroke();
    m_stroke.active = true;
    m_stroke.color = ui->colorPicker->color();
    m_stroke.last = pixel;
    paintPixel(pixel);
    refreshCanvas();
}

void TilemapEditor::onStrokeMoved(QPoint pixel) {
    if (!m_stroke.active || pixel == m_stroke.last) {
        return;
    }
    for (const QPoint &p : linePixels(m_stroke.last, pixel)) {
        paintPixel(p); // fills the gap between mouse samples
    }
    m_stroke.last = pixel;
    refreshCanvas();
}

void TilemapEditor::onStrokeEnded() {
    if (!m_stroke.active) {
        return;
    }
    const Stroke stroke = m_stroke;
    m_stroke = Stroke();
    if (stroke.order.isEmpty()) {
        return; // nothing changed: no undo step
    }
    QVector<PaintStrokeCommand::Change> changes;
    changes.reserve(stroke.order.size());
    for (const QPoint &p : stroke.order) {
        changes.append({ p, stroke.before.value(pixelKey(p)), stroke.color });
    }
    stackFor(m_current)->push(new PaintStrokeCommand(this, m_current, changes)); // already painted; push records it
    ui->colorPicker->noteUsed(stroke.color);
    metatileChanged(m_current);
}

void TilemapEditor::paintPixel(QPoint pixel) {
    if (!isOpen() || pixel.x() < 0 || pixel.y() < 0 || pixel.x() >= kMetatileDim || pixel.y() >= kMetatileDim) {
        return; // dragging outside the canvas
    }
    GbaColor &target = currentBlock()[pixel.y() * kMetatileDim + pixel.x()];
    if (target == m_stroke.color) {
        return;
    }
    const quint32 key = pixelKey(pixel);
    if (!m_stroke.before.contains(key)) {
        m_stroke.before.insert(key, target);
        m_stroke.order.append(pixel);
    }
    target = m_stroke.color;
}

// ---------------------------------------------------------------------------
// Actions

void TilemapEditor::newRow() {
    const int row = m_working.heightMetatiles();
    m_working = Library::withRows(m_working, row + 1);
    refreshTilemap();
    openMetatile(QPoint(0, row));
}

void TilemapEditor::clearMetatile() {
    if (!isOpen()) return;
    QVector<PaintStrokeCommand::Change> changes;
    const LayerBlock &block = currentBlock();
    for (int i = 0; i < kPixelsPerLayer; ++i) {
        if (!block[i].isTransparent()) {
            changes.append({ QPoint(i % kMetatileDim, i / kMetatileDim), block[i], GbaColor::transparent() });
        }
    }
    if (changes.isEmpty()) return;
    m_stroke = Stroke();
    stackFor(m_current)->push(new PaintStrokeCommand(this, m_current, changes, false, tr("Clear")));
    statusBar()->showMessage(tr("Cleared %1.").arg(title(m_current)), 3000);
}

void TilemapEditor::copyMetatile() {
    if (!isOpen()) return;
    // Transparent pixels as rgb(248,0,248), as in poryset's PNGs, so pasting it back is exact.
    QImage image(kMetatileDim, kMetatileDim, QImage::Format_RGB32);
    const LayerBlock &block = currentBlock();
    for (int i = 0; i < kPixelsPerLayer; ++i) {
        image.setPixel(i % kMetatileDim, i / kMetatileDim, block[i].toRgb());
    }
    QGuiApplication::clipboard()->setImage(image);
    statusBar()->showMessage(tr("Copied %1.").arg(title(m_current)), 3000);
}

void TilemapEditor::pasteImage() {
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data || !data->hasImage()) return; // not an image: nothing to do, no message
    const QImage image = qvariant_cast<QImage>(data->imageData()).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull() || !isOpen()) return;
    if (m_library->isReadOnly()) {
        statusBar()->showMessage(tr("The tilemap is read-only, so nothing can be pasted."), 4000);
        return;
    }
    // The image's top-left 16x16 pixels; anything it doesn't cover is transparent.
    // Colors are rounded down to 15-bit; fully transparent pixels are transparent.
    QVector<PaintStrokeCommand::Change> changes;
    const LayerBlock &block = currentBlock();
    for (int y = 0; y < kMetatileDim; ++y) {
        for (int x = 0; x < kMetatileDim; ++x) {
            GbaColor color = GbaColor::transparent();
            if (x < image.width() && y < image.height()) {
                const QRgb rgb = image.pixel(x, y);
                if (qAlpha(rgb) != 0) color = GbaColor::fromRgb(rgb);
            }
            const GbaColor before = block[y * kMetatileDim + x];
            if (before != color) changes.append({ QPoint(x, y), before, color });
        }
    }
    m_stroke = Stroke();
    if (changes.isEmpty()) {
        statusBar()->showMessage(tr("Pasted (no change)."), 3000);
        return;
    }
    stackFor(m_current)->push(new PaintStrokeCommand(this, m_current, changes, false, tr("Paste")));
    statusBar()->showMessage(tr("Pasted a %1×%2 image.").arg(image.width()).arg(image.height()), 3000);
}

bool TilemapEditor::saveAll() {
    m_saving = true;
    QString error;
    const bool ok = m_library->save(m_working, &error);
    m_saving = false;
    if (!ok) {
        QMessageBox::warning(this, tr("Could Not Save"), error);
        return false;
    }
    // The file is only as tall as it needs to be; so is the tilemap shown here.
    m_saved = m_library->tilemap();
    m_working = m_saved;
    refreshTilemap();
    if (!isOpen()) {
        openFirstMetatile();
    } else {
        refreshCanvas();
        selectCell(m_current);
    }
    updateUi();
    statusBar()->showMessage(tr("Saved the tilemap."), 5000);
    return true;
}

void TilemapEditor::discardAll() {
    m_working = m_saved;
    dropStacks();
    m_stroke = Stroke();
    refreshTilemap();
    if (isOpen()) {
        const QPoint cell = m_current;
        m_current = QPoint(-1, -1);
        openMetatile(cell);
    } else {
        openFirstMetatile();
    }
}

// ---------------------------------------------------------------------------
// Import

bool TilemapEditor::readyToImport() {
    if (m_library->isReadOnly()) {
        QMessageBox::warning(this, tr("Can't Import"), tr("The tilemap is read-only, so nothing can be imported."));
        return false;
    }
    if (!hasUnsavedChanges()) return true;
    // Import saves straight to the tilemap file, so the editor's changes go first.
    QMessageBox box(QMessageBox::Question, tr("Unsaved Changes"),
                    tr("Save the Tilemap Editor's changes before importing?"),
                    QMessageBox::Save | QMessageBox::Cancel, this);
    box.setDefaultButton(QMessageBox::Save);
    return box.exec() == QMessageBox::Save && saveAll();
}

void TilemapEditor::importFromTileset() {
    if (!readyToImport()) return;
    MetatileGrid grid;
    QString name;
    if (m_session && m_session->isOpen()) {
        grid = m_session->pixels();
        name = m_session->name();
    } else {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Choose a Tileset to Import From"));
        if (folder.isEmpty()) return;
        const TilesetFile::LoadResult loaded = TilesetFile::load(folder);
        if (!loaded.ok) {
            QMessageBox::warning(this, tr("Could Not Open Tileset"), loaded.error);
            return;
        }
        grid = loaded.map.toGrid();
        name = loaded.name;
    }
    QVector<LayerGrid> layers;
    QStringList labels;
    for (Layer layer : kAllLayers) {
        LayerGrid g(grid.widthMetatiles(), grid.heightMetatiles());
        for (int cy = 0; cy < grid.heightMetatiles(); ++cy) {
            for (int cx = 0; cx < grid.widthMetatiles(); ++cx) {
                g.block(cx, cy) = grid.metatile(cx, cy).layer(layer);
            }
        }
        layers.append(g);
        labels.append(layerName(layer));
    }
    openImport(tr("Import from Tileset — %1").arg(name), labels, layers);
}

void TilemapEditor::importFromImage(const QString &givenPath) {
    if (!readyToImport()) return;
    QString path = givenPath;
    if (path.isEmpty()) {
        path = QFileDialog::getOpenFileName(this, tr("Choose an Image to Import From"), QString(),
                                            tr("Images (*.png *.bmp *.gif *.jpg *.jpeg)"));
        if (path.isEmpty()) return;
    }
    QImageReader reader(path);
    const QImage image = reader.read();
    if (image.isNull()) {
        QMessageBox::warning(this, tr("Could Not Open Image"),
                             tr("\"%1\" couldn't be read: %2").arg(QFileInfo(path).fileName(), reader.errorString()));
        return;
    }
    // Colors rounded down to 15-bit, alpha 0 transparent, padded to whole 16x16 cells.
    openImport(tr("Import from Image — %1").arg(QFileInfo(path).fileName()),
               { QFileInfo(path).fileName() }, { TilesetImage::toLayerGrid(image) });
}

void TilemapEditor::openImport(const QString &windowTitle, const QStringList &labels, const QVector<LayerGrid> &sources) {
    auto *window = new ImportWindow(m_library, labels, sources, this);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(windowTitle + QStringLiteral("[*]"));
    window->setTransparentDisplay(m_viewState->transparentDisplay());
    window->setWindowModality(Qt::WindowModal); // the tilemap can't change underneath it
    window->show();
}

void TilemapEditor::closeEvent(QCloseEvent *event) {
    if (hasUnsavedChanges()) {
        const int count = unsavedCount();
        QMessageBox box(QMessageBox::Question, tr("Unsaved Changes"),
                        count == 1 ? tr("Save the changes to 1 metatile before closing the Tilemap Editor?")
                                   : tr("Save the changes to %1 metatiles before closing the Tilemap Editor?").arg(count),
                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
        box.setDefaultButton(QMessageBox::Save);
        if (m_library->isReadOnly()) {
            box.button(QMessageBox::Save)->setEnabled(false);
        }
        switch (box.exec()) {
        case QMessageBox::Save:
            if (!saveAll()) {
                event->ignore();
                return;
            }
            break;
        case QMessageBox::Discard:
            discardAll();
            break;
        default:
            event->ignore();
            return;
        }
    }
    QMainWindow::closeEvent(event);
}
