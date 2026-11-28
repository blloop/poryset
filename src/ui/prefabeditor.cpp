#include "ui/prefabeditor.h"
#include "ui_prefabeditor.h"

#include "core/compositor.h"
#include "core/paintops.h"
#include "ui/librarypicker.h"
#include "ui/newprefabdialog.h"
#include "ui/viewstate.h"

#include <QAction>
#include <QCloseEvent>
#include <QFontDatabase>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QUndoCommand>
#include <QUndoStack>

using namespace poryset;

namespace {
constexpr int kEditorDefaultZoom = 8;

QString shortId(const QUuid &id) {
    return id.toString(QUuid::WithoutBraces).left(8);
}

quint32 pixelKey(QPoint p) {
    return (static_cast<quint32>(p.y()) << 16) | static_cast<quint32>(p.x() & 0xFFFF);
}
} // namespace

// One pencil stroke, undone and redone as a single step.
class PaintStrokeCommand : public QUndoCommand {
public:
    struct Change { QPoint pixel; GbaColor before; GbaColor after; };

    PaintStrokeCommand(PrefabEditor *editor, QVector<Change> changes)
        : QUndoCommand(QObject::tr("Paint")), m_editor(editor), m_changes(std::move(changes)) {}

    void undo() override {
        for (int i = m_changes.size() - 1; i >= 0; --i) {
            m_editor->setDraftPixel(m_changes[i].pixel, m_changes[i].before);
        }
        m_editor->refreshCanvas();
    }
    void redo() override {
        if (m_alreadyApplied) { // the stroke was painted live while dragging
            m_alreadyApplied = false;
            return;
        }
        for (const Change &c : m_changes) {
            m_editor->setDraftPixel(c.pixel, c.after);
        }
        m_editor->refreshCanvas();
    }

private:
    PrefabEditor *m_editor;
    QVector<Change> m_changes;
    bool m_alreadyApplied = true;
};

// ---------------------------------------------------------------------------

PrefabEditor::PrefabEditor(Library *library, QWidget *parent)
    : QMainWindow(parent),
      ui(new Ui::PrefabEditor),
      m_library(library),
      m_viewState(new ViewState(this, kEditorDefaultZoom)),
      m_undoStack(new QUndoStack(this)) {
    ui->setupUi(this);
    setWindowFlag(Qt::Window, true);

    // Library | editor | color; the editor gets the extra space.
    ui->splitter->setStretchFactor(0, 0);
    ui->splitter->setStretchFactor(1, 1);
    ui->splitter->setStretchFactor(2, 0);
    ui->splitter->setSizes({ 210, 570, 170 });
    ui->splitter->setHandleWidth(6);
    ui->splitter->handle(1)->setCursor(Qt::SplitHCursor);
    ui->splitter->handle(2)->setCursor(Qt::SplitHCursor);

    // The editor's own view settings: its toggles don't affect the main window.
    ui->viewControlsBar->setViewState(m_viewState);
    ui->viewControlsBar->setLayerTogglesVisible(false); // prefabs are a single layer
    ui->canvasView->setZoom(m_viewState->zoom());
    ui->canvasView->setGridSpacing(static_cast<int>(m_viewState->gridMode()));
    ui->canvasView->setHoverOutlineEnabled(true);
    connect(m_viewState, &ViewState::transparentDisplayChanged, this, &PrefabEditor::refreshCanvas);
    connect(m_viewState, &ViewState::gridModeChanged, this, [this](GridMode mode) {
        ui->canvasView->setGridSpacing(static_cast<int>(mode));
    });
    connect(m_viewState, &ViewState::zoomChanged, ui->canvasView, &TilesetView::setZoom);
    connect(ui->canvasView, &TilesetView::zoomStepRequested, this, [this](int steps) {
        m_viewState->setZoom(m_viewState->zoom() + steps);
    });

    // Position readout of the hovered pixel.
    auto *positionLabel = new QLabel(this);
    positionLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    statusBar()->addPermanentWidget(positionLabel);
    connect(ui->canvasView, &TilesetView::pixelHovered, this, [this, positionLabel](QPoint p) {
        if (!m_draft.active) return;
        const GbaColor c = m_draft.grid.pixel(p.x(), p.y());
        positionLabel->setText(tr("x %1, y %2  metatile (%3,%4)  %5")
            .arg(p.x()).arg(p.y()).arg(p.x() / kMetatileDim).arg(p.y() / kMetatileDim)
            .arg(c.isTransparent() ? tr("transparent") : c.toHex()));
    });
    connect(ui->canvasView, &TilesetView::hoverLeft, positionLabel, &QLabel::clear);

    // Pencil.
    connect(ui->canvasView, &TilesetView::strokeStarted, this, &PrefabEditor::onStrokeStarted);
    connect(ui->canvasView, &TilesetView::strokeMoved, this, &PrefabEditor::onStrokeMoved);
    connect(ui->canvasView, &TilesetView::strokeEnded, this, &PrefabEditor::onStrokeEnded);

    // Undo / redo (Cmd+Z / Cmd+Shift+Z while this window is active).
    QAction *undoAction = m_undoStack->createUndoAction(this, tr("Undo"));
    QAction *redoAction = m_undoStack->createRedoAction(this, tr("Redo"));
    undoAction->setShortcuts(QKeySequence::Undo);
    redoAction->setShortcuts(QKeySequence::Redo);
    addAction(undoAction);
    addAction(redoAction);
    ui->toolButton_Undo->setDefaultAction(undoAction);
    ui->toolButton_Redo->setDefaultAction(redoAction);
    connect(m_undoStack, &QUndoStack::cleanChanged, this, &PrefabEditor::updateUi);

    // Save (Cmd+S on macOS, Ctrl+S elsewhere) while this window is active: same as the Save button.
    auto *saveAction = new QAction(tr("Save"), this);
    saveAction->setObjectName(QStringLiteral("actionSave"));
    saveAction->setShortcuts(QKeySequence::Save);
    saveAction->setShortcutContext(Qt::WindowShortcut);
    connect(saveAction, &QAction::triggered, this, [this] {
        if (ui->pushButton_Save->isEnabled()) {
            saveDraft();
        } else if (m_library->isReadOnly()) {
            statusBar()->showMessage(tr("The library is read-only, so nothing can be saved."), 4000);
        } else {
            statusBar()->showMessage(tr("Nothing to save."), 3000);
        }
    });
    addAction(saveAction);
    ui->pushButton_Save->setToolTip(tr("Save to the library (%1)")
        .arg(QKeySequence(QKeySequence::Save).toString(QKeySequence::NativeText)));

    connect(ui->pushButton_New, &QPushButton::clicked, this, &PrefabEditor::newPrefab);
    connect(ui->pushButton_Duplicate, &QPushButton::clicked, this, &PrefabEditor::duplicateSelected);
    connect(ui->pushButton_Rename, &QPushButton::clicked, this, &PrefabEditor::renameSelected);
    connect(ui->pushButton_Delete, &QPushButton::clicked, this, &PrefabEditor::deleteSelected);
    connect(ui->pushButton_Save, &QPushButton::clicked, this, &PrefabEditor::saveDraft);
    connect(ui->pushButton_Revert, &QPushButton::clicked, this, &PrefabEditor::revertDraft);
    connect(ui->pushButton_Edit, &QPushButton::clicked, this, &PrefabEditor::editSelected);
    connect(m_library, &Library::changed, this, &PrefabEditor::onLibraryChanged);

    // Library manager: the same Metatiles | Prefabs picker as the main window.
    // A click selects (for Duplicate/Rename/Delete); double-click or Edit opens it.
    ui->libraryPicker->setEmptyHint(tr("Nothing here yet. Click New… to make a prefab or metatile."));
    ui->libraryPicker->setLibrary(m_library);
    connect(ui->libraryPicker, &LibraryPicker::selectionChanged, this, [this] { updateUi(); });
    connect(ui->libraryPicker, &LibraryPicker::itemActivated, this, &PrefabEditor::openItem);
    connect(m_viewState, &ViewState::transparentDisplayChanged, ui->libraryPicker, &LibraryPicker::setTransparentDisplay);

    clearDraft();
}

void PrefabEditor::applyPreferences(int defaultZoom, const QColor &gridColor, int pickerScale) {
    if (defaultZoom != m_viewState->defaultZoom()) {
        m_viewState->setDefaultZoom(defaultZoom);
        m_viewState->setZoom(defaultZoom);
    }
    ui->canvasView->setGridColor(gridColor);
    ui->libraryPicker->setScale(pickerScale);
}

PrefabEditor::~PrefabEditor() {
    delete ui;
}

bool PrefabEditor::isDraftModified() const {
    return m_draft.active && !m_undoStack->isClean();
}

bool PrefabEditor::needsSavePrompt() const {
    return m_draft.active && (m_draft.isNew || isDraftModified());
}

// ---------------------------------------------------------------------------
// Library manager (the picker on the left)

PrefabEditor::ItemKey PrefabEditor::selectedKey() const {
    return { ui->libraryPicker->selectedKind(), ui->libraryPicker->selectedId() };
}

void PrefabEditor::selectKey(const ItemKey &key) {
    if (key.isNull()) {
        ui->libraryPicker->clearSelection();
    } else {
        ui->libraryPicker->setSelection(key.kind, key.id);
    }
}

void PrefabEditor::openItem(DraftSave::Kind kind, const QUuid &id) {
    if (id.isNull()) return;
    const ItemKey key{ kind, id };
    selectKey(key);
    if (m_draft.active && !m_draft.isNew && m_draft.key() == key) {
        return; // already open
    }
    if (!resolveUnsavedWork(tr("opening"))) {
        return;
    }
    if (!loadItem(key)) {
        clearDraft();
    }
    selectKey(key); // saving the previous draft may have moved the selection
}

void PrefabEditor::editSelected() {
    const ItemKey key = selectedKey();
    if (!key.isNull()) {
        openItem(key.kind, key.id);
    }
}

void PrefabEditor::onLibraryChanged() {
    if (m_draft.active && !m_draft.isNew) {
        const bool exists = m_draft.isMetatile() ? m_library->metatile(m_draft.id) != nullptr
                                                 : m_library->prefab(m_draft.id) != nullptr;
        if (!exists) {
            clearDraft(); // it was deleted
            statusBar()->showMessage(tr("The item being edited was deleted."), 4000);
            return;
        }
        if (!isDraftModified()) {
            loadItem(m_draft.key()); // pick up renames and shared metatile updates
            return;
        }
        if (!m_draft.isMetatile()) {
            m_draft.name = m_library->prefab(m_draft.id)->name; // may have been renamed
        }
    }
    updateUi();
}

// ---------------------------------------------------------------------------
// Draft

bool PrefabEditor::loadItem(const ItemKey &key) {
    Draft draft;
    draft.active = true;
    draft.isNew = false;
    draft.kind = key.kind;
    draft.id = key.id;
    if (key.kind == DraftSave::Kind::Metatile) {
        const LibraryMetatile *m = m_library->metatile(key.id);
        if (!m) return false;
        draft.grid = LayerGrid(1, 1);
        draft.grid.block(0, 0) = m->pixels;
    } else {
        const LibraryPrefab *p = m_library->prefab(key.id);
        if (!p) return false;
        draft.name = p->name;
        draft.grid = m_library->prefabGrid(*p);
        draft.originalCells = p->cells;
    }
    m_stroke = Stroke();
    m_draft = draft;
    m_undoStack->clear();
    refreshCanvas();
    updateUi();
    return true;
}

void PrefabEditor::clearDraft() {
    m_stroke = Stroke();
    m_draft = Draft();
    m_undoStack->clear();
    ui->canvasView->clear();
    updateUi();
}

void PrefabEditor::refreshCanvas() {
    if (!m_draft.active) {
        ui->canvasView->clear();
        return;
    }
    ui->canvasView->setImage(poryset::render(m_draft.grid, m_viewState->transparentDisplay()));
}

QString PrefabEditor::draftTitle() const {
    if (m_draft.isMetatile()) {
        return m_draft.isNew ? tr("New metatile") : tr("Metatile %1").arg(shortId(m_draft.id));
    }
    return m_draft.name;
}

void PrefabEditor::updateUi() {
    const bool readOnly = m_library->isReadOnly();
    const bool modified = isDraftModified();
    const ItemKey sel = selectedKey();
    const bool prefabSelected = !sel.isNull() && sel.kind == DraftSave::Kind::Prefab;

    ui->label_ReadOnlyBanner->setVisible(readOnly);
    if (!m_draft.active) {
        ui->label_Header->setText(tr("Nothing open. Double-click an item on the left, or click New…"));
        setWindowTitle(tr("Prefab Editor"));
    } else {
        QString header = QStringLiteral("<b>%1</b> — %2×%3")
            .arg(draftTitle().toHtmlEscaped()).arg(m_draft.grid.widthMetatiles()).arg(m_draft.grid.heightMetatiles());
        if (m_draft.isNew) {
            header += tr(" <i>(not saved)</i>");
        } else if (modified) {
            header += tr(" <i>(modified)</i>");
        }
        ui->label_Header->setText(header);
        setWindowTitle(tr("Prefab Editor — %1%2").arg(draftTitle(), needsSavePrompt() ? QStringLiteral("*") : QString()));
    }

    ui->pushButton_New->setEnabled(!readOnly);
    ui->pushButton_Edit->setEnabled(!sel.isNull());
    ui->pushButton_Duplicate->setEnabled(!readOnly && prefabSelected);
    ui->pushButton_Rename->setEnabled(!readOnly && prefabSelected);
    ui->pushButton_Delete->setEnabled(!readOnly && !sel.isNull());
    ui->pushButton_Save->setEnabled(!readOnly && needsSavePrompt());
    ui->pushButton_Revert->setEnabled(m_draft.active && modified);

    if (!m_draft.active) {
        ui->label_DraftNote->clear();
    } else if (m_draft.isNew) {
        ui->label_DraftNote->setText(tr("Not in the library yet."));
    } else if (modified) {
        ui->label_DraftNote->setText(tr("Unsaved changes."));
    } else {
        ui->label_DraftNote->clear();
    }
    updateCanvasCursor();
}

void PrefabEditor::updateCanvasCursor() {
    const bool canPaint = m_draft.active && !m_library->isReadOnly();
    ui->canvasView->viewport()->setCursor(canPaint ? Qt::CrossCursor : Qt::ForbiddenCursor);
}

bool PrefabEditor::resolveUnsavedWork(const QString &action) {
    Q_UNUSED(action);
    if (!needsSavePrompt()) {
        return true;
    }
    const QString what = m_draft.isNew ? (m_draft.isMetatile() ? tr("the new metatile") : tr("the new prefab \"%1\"").arg(m_draft.name))
                                       : (m_draft.isMetatile() ? tr("metatile %1").arg(shortId(m_draft.id)) : tr("\"%1\"").arg(m_draft.name));
    QMessageBox box(QMessageBox::Question, tr("Unsaved Changes"),
                    tr("Save changes to %1 before continuing?").arg(what),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setDefaultButton(QMessageBox::Save);
    if (m_library->isReadOnly()) {
        box.button(QMessageBox::Save)->setEnabled(false);
    }
    switch (box.exec()) {
    case QMessageBox::Save:
        return saveDraft();
    case QMessageBox::Discard:
        clearDraft();
        return true;
    default:
        return false;
    }
}

// ---------------------------------------------------------------------------
// Painting

void PrefabEditor::setDraftPixel(QPoint pixel, GbaColor color) {
    if (m_draft.active && m_draft.grid.containsPx(pixel.x(), pixel.y())) {
        m_draft.grid.setPixel(pixel.x(), pixel.y(), color);
    }
}

void PrefabEditor::onStrokeStarted(QPoint pixel) {
    if (!m_draft.active) {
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

void PrefabEditor::onStrokeMoved(QPoint pixel) {
    if (!m_stroke.active || pixel == m_stroke.last) {
        return;
    }
    for (const QPoint &p : linePixels(m_stroke.last, pixel)) {
        paintPixel(p); // fills the gap between mouse samples
    }
    m_stroke.last = pixel;
    refreshCanvas();
}

void PrefabEditor::onStrokeEnded() {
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
    m_undoStack->push(new PaintStrokeCommand(this, changes)); // already painted; push only records it
    ui->colorPicker->noteUsed(stroke.color);
    updateUi();
}

void PrefabEditor::paintPixel(QPoint pixel) {
    if (!m_draft.grid.containsPx(pixel.x(), pixel.y())) {
        return; // dragging outside the canvas
    }
    const GbaColor old = m_draft.grid.pixel(pixel.x(), pixel.y());
    if (old == m_stroke.color) {
        return;
    }
    const quint32 key = pixelKey(pixel);
    if (!m_stroke.before.contains(key)) {
        m_stroke.before.insert(key, old);
        m_stroke.order.append(pixel);
    }
    m_draft.grid.setPixel(pixel.x(), pixel.y(), m_stroke.color);
}

// ---------------------------------------------------------------------------
// Actions

void PrefabEditor::newPrefab() {
    if (!resolveUnsavedWork(tr("creating a new prefab"))) {
        return;
    }
    NewPrefabDialog dialog(m_library, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    ui->libraryPicker->clearSelection();
    Draft draft;
    draft.active = true;
    draft.isNew = true;
    draft.kind = dialog.isMetatile() ? DraftSave::Kind::Metatile : DraftSave::Kind::Prefab;
    draft.name = dialog.name();
    draft.grid = LayerGrid(dialog.widthMetatiles(), dialog.heightMetatiles());
    m_stroke = Stroke();
    m_draft = draft;
    m_undoStack->clear();
    refreshCanvas();
    updateUi();
}

bool PrefabEditor::saveDraft() {
    if (!m_draft.active) {
        return false;
    }
    DraftSave request;
    request.kind = m_draft.kind;
    request.id = m_draft.isNew ? QUuid() : m_draft.id;
    request.name = m_draft.name;
    request.grid = m_draft.grid;
    request.originalCells = m_draft.originalCells;

    // A changed metatile that other prefabs also use: ask how to apply the change.
    SharedEditPolicy policy = SharedEditPolicy::OnlyThisPrefab;
    const QVector<SharedMetatileChange> shared = m_library->sharedChanges(request);
    if (!shared.isEmpty()) {
        QStringList names;
        int standaloneCount = 0;
        for (const SharedMetatileChange &c : shared) {
            for (const QString &n : c.otherPrefabNames) {
                if (!names.contains(QStringLiteral("\"%1\"").arg(n))) names << QStringLiteral("\"%1\"").arg(n);
            }
            if (c.standalone) ++standaloneCount;
        }
        if (standaloneCount) {
            names << tr("on its own as a standalone metatile");
        }
        QMessageBox box(QMessageBox::Question, tr("Shared Metatiles Changed"),
                        tr("You changed %n metatile(s) that are also used elsewhere: %1.",
                           nullptr, shared.size()).arg(names.join(QStringLiteral(", "))),
                        QMessageBox::NoButton, this);
        box.setInformativeText(tr("Update Everywhere changes them wherever they're used. "
                                  "Only This Prefab gives this prefab its own copies and leaves the originals alone."));
        QPushButton *everywhere = box.addButton(tr("Update Everywhere"), QMessageBox::AcceptRole);
        QPushButton *onlyThis = box.addButton(tr("Only This Prefab"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(onlyThis);
        box.exec();
        if (box.clickedButton() == everywhere) {
            policy = SharedEditPolicy::UpdateEverywhere;
        } else if (box.clickedButton() != onlyThis) {
            return false; // cancelled
        }
    }

    const DraftSaveResult result = m_library->saveDraft(request, policy);
    if (!result.ok) {
        QMessageBox::warning(this, tr("Could Not Save"), result.error);
        return false;
    }

    const ItemKey saved{ m_draft.kind, result.id };
    if (result.matchedExisting) {
        QMessageBox::information(this, tr("Metatile Already Exists"),
                                 tr("This metatile already exists in the library (metatile %1), so nothing new "
                                    "was added. It's now selected.").arg(shortId(result.id)));
    }
    loadItem(saved);
    selectKey(saved);
    updateUi();

    QString message = tr("Saved %1.").arg(draftTitle());
    if (result.createdMetatiles || result.updatedMetatiles) {
        message += QLatin1Char(' ') + tr("New metatiles: %1. Updated: %2.").arg(result.createdMetatiles).arg(result.updatedMetatiles);
    }
    statusBar()->showMessage(message, 6000);
    return true;
}

void PrefabEditor::revertDraft() {
    if (!m_draft.active) return;
    if (m_draft.isNew) {
        m_draft.grid = LayerGrid(m_draft.grid.widthMetatiles(), m_draft.grid.heightMetatiles());
        m_undoStack->clear();
        refreshCanvas();
        updateUi();
    } else {
        loadItem(m_draft.key());
    }
}

void PrefabEditor::duplicateSelected() {
    const ItemKey key = selectedKey();
    if (key.isNull() || key.kind != DraftSave::Kind::Prefab) return;
    if (!resolveUnsavedWork(tr("duplicating"))) return;
    QString error;
    const std::optional<QUuid> copy = m_library->duplicatePrefab(key.id, &error);
    if (!copy) {
        QMessageBox::warning(this, tr("Could Not Duplicate Prefab"), error);
        return;
    }
    const ItemKey copyKey{ DraftSave::Kind::Prefab, *copy };
    selectKey(copyKey);
    loadItem(copyKey);
}

void PrefabEditor::renameSelected() {
    const ItemKey key = selectedKey();
    const LibraryPrefab *p = key.kind == DraftSave::Kind::Prefab ? m_library->prefab(key.id) : nullptr;
    if (!p) return;

    QString name = p->name;
    for (;;) {
        bool ok = false;
        name = QInputDialog::getText(this, tr("Rename Prefab"), tr("New name:"), QLineEdit::Normal, name, &ok);
        if (!ok) return;
        QString error;
        if (m_library->renamePrefab(key.id, name, &error)) {
            return;
        }
        QMessageBox::warning(this, tr("Could Not Rename Prefab"), error);
    }
}

void PrefabEditor::deleteSelected() {
    const ItemKey key = selectedKey();
    if (key.isNull()) return;
    QString error;

    if (key.kind == DraftSave::Kind::Metatile) {
        if (!m_library->metatile(key.id)) return;
        if (!m_library->prefabsUsingMetatile(key.id).isEmpty()) {
            m_library->removeMetatile(key.id, &error); // fails and explains which prefabs use it
            QMessageBox::warning(this, tr("Can't Delete Metatile"), error);
            return;
        }
        const auto answer = QMessageBox::question(
            this, tr("Delete Metatile?"),
            tr("Delete metatile %1? This can't be undone.\n\n"
               "Tilesets that use it will keep its last saved pixels.").arg(shortId(key.id)),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) return;
        if (!m_library->removeMetatile(key.id, &error)) {
            QMessageBox::warning(this, tr("Could Not Delete Metatile"), error);
        }
        return;
    }

    const LibraryPrefab *p = m_library->prefab(key.id);
    if (!p) return;
    const auto answer = QMessageBox::question(
        this, tr("Delete Prefab?"),
        tr("Delete the prefab \"%1\"? This can't be undone.\n\n"
           "Tilesets that use this prefab will keep its last saved pixels. "
           "Its metatiles stay in the library.").arg(p->name),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes) return;
    if (!m_library->removePrefab(key.id, &error)) {
        QMessageBox::warning(this, tr("Could Not Delete Prefab"), error);
    }
}

void PrefabEditor::closeEvent(QCloseEvent *event) {
    if (!resolveUnsavedWork(tr("closing"))) {
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}
