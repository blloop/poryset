#include "ui/tilemapeditor.h"
#include "ui_tilemapeditor.h"

#include "core/compositor.h"
#include "core/paintops.h"
#include "ui/tilemappicker.h"
#include "ui/viewstate.h"

#include <QAction>
#include <QClipboard>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QFontDatabase>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QUndoCommand>
#include <QUndoGroup>
#include <QUndoStack>

using namespace poryset;

namespace {

QString shortId(const QUuid &id) {
    return id.toString(QUuid::WithoutBraces).left(8);
}

quint32 pixelKey(QPoint p) {
    return (static_cast<quint32>(p.y()) << 16) | static_cast<quint32>(p.x() & 0xFFFF);
}

QDateTime nowUtc() {
    QDateTime t = QDateTime::currentDateTimeUtc();
    t.setTime(QTime(t.time().hour(), t.time().minute(), t.time().second()));
    return t;
}

} // namespace

// One pencil stroke on one metatile, undone and redone as a single step.
class PaintStrokeCommand : public QUndoCommand {
public:
    struct Change { QPoint pixel; GbaColor before; GbaColor after; };

    // alreadyApplied: the changes are on screen already (a stroke painted live), so
    // the first redo() only records them. Otherwise (a paste) redo() applies them.
    PaintStrokeCommand(TilemapEditor *editor, const QUuid &id, QVector<Change> changes,
                       bool alreadyApplied = true, const QString &text = QObject::tr("Paint"))
        : QUndoCommand(text), m_editor(editor), m_id(id), m_changes(std::move(changes)),
          m_alreadyApplied(alreadyApplied) {}

    void undo() override {
        for (int i = m_changes.size() - 1; i >= 0; --i) {
            m_editor->setPixel(m_id, m_changes[i].pixel, m_changes[i].before);
        }
        m_editor->metatileChanged(m_id);
    }
    void redo() override {
        if (m_alreadyApplied) { // the stroke was painted live while dragging
            m_alreadyApplied = false;
            return;
        }
        for (const Change &c : m_changes) {
            m_editor->setPixel(m_id, c.pixel, c.after);
        }
        m_editor->metatileChanged(m_id);
    }

private:
    TilemapEditor *m_editor;
    QUuid m_id;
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
    ui->splitter->setSizes({ ui->tilemapPicker->preferredWidth() + 12, 520, 170 }); // 12: the panel's margins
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
        const LibraryMetatile *m = working(m_currentId);
        if (!m) return;
        const GbaColor c = m->pixels[p.y() * kMetatileDim + p.x()];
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
        const LibraryMetatile *m = working(m_currentId);
        if (!m || pixel.x() < 0 || pixel.y() < 0 || pixel.x() >= kMetatileDim || pixel.y() >= kMetatileDim) return;
        const GbaColor color = m->pixels[pixel.y() * kMetatileDim + pixel.x()];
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

    // Save (Cmd+S on macOS, Ctrl+S elsewhere): writes every unsaved change to the library.
    auto *saveAction = new QAction(tr("Save"), this);
    saveAction->setObjectName(QStringLiteral("actionSave"));
    saveAction->setShortcuts(QKeySequence::Save);
    saveAction->setShortcutContext(Qt::WindowShortcut);
    connect(saveAction, &QAction::triggered, this, [this] {
        if (m_library->isReadOnly()) {
            statusBar()->showMessage(tr("The library is read-only, so nothing can be saved."), 4000);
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

    connect(ui->pushButton_New, &QPushButton::clicked, this, &TilemapEditor::newMetatile);
    connect(ui->pushButton_Delete, &QPushButton::clicked, this, &TilemapEditor::deleteSelected);

    // The tilemap shows the editor's copy, one metatile selected at a time (no
    // region selection), separate from the main window's selection.
    ui->tilemapPicker->setEmptyHint(tr("Nothing here yet. Click New to make a metatile."));
    ui->tilemapPicker->setRegionSelectionEnabled(false);
    connect(ui->tilemapPicker, &TilemapPicker::selectionChanged, this, &TilemapEditor::onTilemapSelectionChanged);
    connect(m_library, &Library::changed, this, &TilemapEditor::onLibraryChanged);
    connect(m_viewState, &ViewState::transparentDisplayChanged, ui->tilemapPicker, &TilemapPicker::setTransparentDisplay);

    syncFromLibrary();
    refreshTilemap();
    updateUi();
}

TilemapEditor::~TilemapEditor() {
    delete ui;
}

void TilemapEditor::applyPreferences(int gridSpacing, const QColor &gridColor, int pickerScale) {
    // The grid size is set in Preferences (16 or 8 px), shared with the main window.
    m_viewState->setGridMode(gridSpacing == 8 ? GridMode::Grid8 : GridMode::Grid16);
    ui->canvasView->setGridColor(gridColor);
    ui->tilemapPicker->setScale(pickerScale);
}

TilemapPicker *TilemapEditor::tilemapPicker() const {
    return ui->tilemapPicker;
}

// ---------------------------------------------------------------------------
// The editor's copy

LibraryMetatile *TilemapEditor::working(const QUuid &id) {
    for (LibraryMetatile &m : m_working) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

const LibraryMetatile *TilemapEditor::working(const QUuid &id) const {
    for (const LibraryMetatile &m : m_working) {
        if (m.id == id) return &m;
    }
    return nullptr;
}

bool TilemapEditor::isModified(const QUuid &id) const {
    const LibraryMetatile *m = working(id);
    if (!m) return false;
    if (isNew(id)) return !isBlockEmpty(m->pixels); // a blank new one has nothing to save
    const LibraryMetatile *saved = m_library->metatile(id);
    return saved && saved->pixels != m->pixels;
}

int TilemapEditor::unsavedCount() const {
    int count = 0;
    for (const LibraryMetatile &m : m_working) {
        if (isModified(m.id)) ++count;
    }
    return count;
}

bool TilemapEditor::hasUnsavedChanges() const {
    for (const LibraryMetatile &m : m_working) {
        if (isModified(m.id)) return true;
    }
    return false;
}

void TilemapEditor::syncFromLibrary() {
    QVector<LibraryMetatile> next;
    for (const LibraryMetatile &m : m_library->metatiles()) {
        const LibraryMetatile *mine = working(m.id);
        next.append(mine && !isNew(m.id) ? *mine : m); // keep unsaved edits
        m_newIds.remove(m.id);                          // it's in the library now
    }
    for (const LibraryMetatile &m : m_working) {
        if (isNew(m.id)) next.append(m); // new ones stay at the end
    }
    // Forget the history of metatiles that are gone.
    for (const LibraryMetatile &m : m_working) {
        bool kept = false;
        for (const LibraryMetatile &n : next) {
            if (n.id == m.id) { kept = true; break; }
        }
        if (!kept) dropStack(m.id);
    }
    m_working = next;
}

QUndoStack *TilemapEditor::stackFor(const QUuid &id) {
    QUndoStack *&stack = m_stacks[id];
    if (!stack) {
        stack = new QUndoStack(this);
        m_undoGroup->addStack(stack);
        connect(stack, &QUndoStack::indexChanged, this, &TilemapEditor::updateUi);
    }
    return stack;
}

void TilemapEditor::dropStack(const QUuid &id) {
    if (QUndoStack *stack = m_stacks.take(id)) {
        m_undoGroup->removeStack(stack);
        stack->deleteLater();
    }
}

// ---------------------------------------------------------------------------
// The tilemap (left)

void TilemapEditor::selectId(const QUuid &id) {
    m_selectingInTilemap = true;
    if (id.isNull()) {
        ui->tilemapPicker->clearSelection();
    } else {
        ui->tilemapPicker->setSelection(id);
    }
    m_selectingInTilemap = false;
}

void TilemapEditor::refreshTilemap() {
    m_selectingInTilemap = true; // a rebuild that keeps the selection isn't a click
    ui->tilemapPicker->setMetatiles(m_working);
    m_selectingInTilemap = false;
}

void TilemapEditor::openFirstMetatile() {
    if (!m_working.isEmpty()) {
        openMetatile(m_working.first().id);
    } else {
        m_currentId = QUuid();
        refreshCanvas();
        updateUi();
    }
}

void TilemapEditor::openMetatile(const QUuid &id) {
    if (!working(id)) return;
    if (id != m_currentId) {
        m_stroke = Stroke();
        m_currentId = id;
        m_undoGroup->setActiveStack(stackFor(id));
        refreshCanvas();
    }
    selectId(id);
    updateUi();
}

void TilemapEditor::onTilemapSelectionChanged() {
    if (m_selectingInTilemap) {
        updateUi();
        return;
    }
    const QUuid id = ui->tilemapPicker->selectedId();
    if (id.isNull()) {
        selectId(m_currentId); // cleared (Esc): the selection follows what's open
        return;
    }
    openMetatile(id); // no prompt: unsaved edits stay in the editor's copy
}

void TilemapEditor::onLibraryChanged() {
    if (m_saving) return; // saveAll() catches up afterwards
    syncFromLibrary();
    refreshTilemap();
    if (!working(m_currentId)) {
        openFirstMetatile(); // e.g. after deleting the open one
    } else {
        refreshCanvas();
        selectId(m_currentId);
    }
    updateUi();
}

void TilemapEditor::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    if (m_currentId.isNull() || !working(m_currentId)) {
        openFirstMetatile();
    }
}

// ---------------------------------------------------------------------------
// Display

void TilemapEditor::refreshCanvas() {
    const LibraryMetatile *m = working(m_currentId);
    if (!m) {
        ui->canvasView->clear();
        return;
    }
    LayerGrid grid(1, 1);
    grid.block(0, 0) = m->pixels;
    ui->canvasView->setImage(poryset::render(grid, m_viewState->transparentDisplay()));
}

QString TilemapEditor::title(const QUuid &id) const {
    return isNew(id) ? tr("New metatile") : tr("Metatile %1").arg(shortId(id));
}

void TilemapEditor::updateUi() {
    const bool readOnly = m_library->isReadOnly();
    const bool open = working(m_currentId) != nullptr;
    const int unsaved = unsavedCount();

    ui->label_ReadOnlyBanner->setVisible(readOnly);
    if (!open) {
        ui->label_Header->setText(tr("The tilemap is empty. Click New to make a metatile."));
    } else {
        QString header = QStringLiteral("<b>%1</b>").arg(title(m_currentId).toHtmlEscaped());
        if (isModified(m_currentId)) header += tr(" <i>(edited)</i>");
        ui->label_Header->setText(header);
    }
    // [*]: macOS shows the unsaved dot in the close button; elsewhere it's a "*".
    setWindowTitle(tr("Tilemap Editor[*]"));
    setWindowModified(unsaved > 0);

    ui->pushButton_New->setEnabled(!readOnly);
    ui->pushButton_Delete->setEnabled(!readOnly && open);

    if (unsaved == 0) {
        ui->label_DraftNote->clear();
    } else {
        ui->label_DraftNote->setText(unsaved == 1 ? tr("1 metatile has unsaved changes.")
                                                  : tr("%1 metatiles have unsaved changes.").arg(unsaved));
    }
    updateCanvasCursor();
}

void TilemapEditor::updateCanvasCursor() {
    const bool canPaint = working(m_currentId) && !m_library->isReadOnly();
    ui->canvasView->viewport()->setCursor(canPaint ? Qt::CrossCursor : Qt::ForbiddenCursor);
}

// ---------------------------------------------------------------------------
// Painting

void TilemapEditor::setPixel(const QUuid &id, QPoint pixel, GbaColor color) {
    LibraryMetatile *m = working(id);
    if (m && pixel.x() >= 0 && pixel.y() >= 0 && pixel.x() < kMetatileDim && pixel.y() < kMetatileDim) {
        m->pixels[pixel.y() * kMetatileDim + pixel.x()] = color;
    }
}

void TilemapEditor::metatileChanged(const QUuid &id) {
    if (id == m_currentId) refreshCanvas();
    refreshTilemap(); // the thumbnail shows the edit
    updateUi();
}

void TilemapEditor::onStrokeStarted(QPoint pixel) {
    if (!working(m_currentId)) {
        return;
    }
    if (m_library->isReadOnly()) {
        statusBar()->showMessage(tr("The library is read-only, so nothing can be painted."), 4000);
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
    stackFor(m_currentId)->push(new PaintStrokeCommand(this, m_currentId, changes)); // already painted; push records it
    ui->colorPicker->noteUsed(stroke.color);
    metatileChanged(m_currentId);
}

void TilemapEditor::paintPixel(QPoint pixel) {
    LibraryMetatile *m = working(m_currentId);
    if (!m || pixel.x() < 0 || pixel.y() < 0 || pixel.x() >= kMetatileDim || pixel.y() >= kMetatileDim) {
        return; // dragging outside the canvas
    }
    GbaColor &target = m->pixels[pixel.y() * kMetatileDim + pixel.x()];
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

void TilemapEditor::copyMetatile() {
    const LibraryMetatile *m = working(m_currentId);
    if (!m) return;
    // Transparent pixels as rgb(248,0,248), as in poryset's PNGs, so pasting it back is exact.
    QImage image(kMetatileDim, kMetatileDim, QImage::Format_RGB32);
    for (int i = 0; i < kPixelsPerLayer; ++i) {
        image.setPixel(i % kMetatileDim, i / kMetatileDim, m->pixels[i].toRgb());
    }
    QGuiApplication::clipboard()->setImage(image);
    statusBar()->showMessage(tr("Copied %1.").arg(title(m_currentId)), 3000);
}

void TilemapEditor::pasteImage() {
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data || !data->hasImage()) return; // not an image: nothing to do, no message
    const QImage image = qvariant_cast<QImage>(data->imageData()).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull()) return;
    const LibraryMetatile *m = working(m_currentId);
    if (!m) return;
    if (m_library->isReadOnly()) {
        statusBar()->showMessage(tr("The library is read-only, so nothing can be pasted."), 4000);
        return;
    }
    // The image's top-left 16x16 pixels; anything it doesn't cover is transparent.
    // Colors are rounded down to 15-bit; fully transparent pixels are transparent.
    QVector<PaintStrokeCommand::Change> changes;
    for (int y = 0; y < kMetatileDim; ++y) {
        for (int x = 0; x < kMetatileDim; ++x) {
            GbaColor color = GbaColor::transparent();
            if (x < image.width() && y < image.height()) {
                const QRgb rgb = image.pixel(x, y);
                if (qAlpha(rgb) != 0) color = GbaColor::fromRgb(rgb);
            }
            const GbaColor before = m->pixels[y * kMetatileDim + x];
            if (before != color) changes.append({ QPoint(x, y), before, color });
        }
    }
    m_stroke = Stroke();
    if (changes.isEmpty()) {
        statusBar()->showMessage(tr("Pasted (no change)."), 3000);
        return;
    }
    stackFor(m_currentId)->push(new PaintStrokeCommand(this, m_currentId, changes, false, tr("Paste")));
    statusBar()->showMessage(tr("Pasted a %1×%2 image.").arg(image.width()).arg(image.height()), 3000);
}

void TilemapEditor::newMetatile() {
    LibraryMetatile m;
    m.id = QUuid::createUuid();
    m.pixels = LayerBlock{};
    m.created = m.modified = nowUtc();
    m_working.append(m);
    m_newIds.insert(m.id);
    refreshTilemap();
    openMetatile(m.id);
}

bool TilemapEditor::saveAll() {
    QVector<LibraryMetatile> changed;
    QVector<QUuid> blankNew;
    for (const LibraryMetatile &m : m_working) {
        if (isModified(m.id)) {
            changed.append(m);
        } else if (isNew(m.id)) {
            blankNew.append(m.id); // nothing painted: nothing to save
        }
    }
    m_saving = true;
    const MetatileBatchResult result = m_library->saveMetatiles(changed);
    m_saving = false;
    if (!result.ok) {
        QMessageBox::warning(this, tr("Could Not Save"), result.error);
        return false;
    }
    // New metatiles identical to one already in the library weren't added: use that one.
    for (auto it = result.merged.cbegin(); it != result.merged.cend(); ++it) {
        for (int i = 0; i < m_working.size(); ++i) {
            if (m_working[i].id == it.key()) { m_working.removeAt(i); break; }
        }
        m_newIds.remove(it.key());
        dropStack(it.key());
        if (m_currentId == it.key()) m_currentId = it.value();
    }
    for (const QUuid &id : blankNew) {
        for (int i = 0; i < m_working.size(); ++i) {
            if (m_working[i].id == id) { m_working.removeAt(i); break; }
        }
        m_newIds.remove(id);
        dropStack(id);
    }
    syncFromLibrary(); // everything saved now matches the library
    refreshTilemap();
    if (!working(m_currentId)) {
        openFirstMetatile();
    } else {
        m_undoGroup->setActiveStack(stackFor(m_currentId));
        refreshCanvas();
        selectId(m_currentId);
    }
    updateUi();
    const int saved = result.added + result.updated;
    statusBar()->showMessage(saved == 1 ? tr("Saved 1 metatile.") : tr("Saved %1 metatiles.").arg(saved), 5000);
    if (!result.merged.isEmpty()) {
        QMessageBox::information(this, tr("Metatile Already Exists"),
                                 result.merged.size() == 1
                                     ? tr("A new metatile was identical to one already in the library, so it wasn't "
                                          "added again.")
                                     : tr("%1 new metatiles were identical to ones already in the library, so they "
                                          "weren't added again.").arg(result.merged.size()));
    }
    return true;
}

void TilemapEditor::discardAll() {
    m_working.clear();
    m_newIds.clear();
    for (const QUuid &id : m_stacks.keys()) dropStack(id);
    m_stroke = Stroke();
    syncFromLibrary();
    refreshTilemap();
    if (working(m_currentId)) {
        const QUuid id = m_currentId;
        m_currentId = QUuid();
        openMetatile(id);
    } else {
        openFirstMetatile();
    }
}

void TilemapEditor::deleteSelected() {
    const QUuid id = m_currentId;
    if (!working(id)) return;
    if (isNew(id)) {
        // Not in the library yet: just drop it.
        for (int i = 0; i < m_working.size(); ++i) {
            if (m_working[i].id == id) { m_working.removeAt(i); break; }
        }
        m_newIds.remove(id);
        dropStack(id);
        refreshTilemap();
        openFirstMetatile();
        return;
    }
    const auto answer = QMessageBox::question(
        this, tr("Delete Metatile?"),
        tr("Delete metatile %1 from the library? This can't be undone.").arg(shortId(id))
            + QStringLiteral("\n\n") + tr("Tilesets you've placed it in aren't changed."),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;
    QString error;
    if (!m_library->removeMetatile(id, &error)) { // onLibraryChanged() opens another one
        QMessageBox::warning(this, tr("Could Not Delete Metatile"), error);
    }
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
