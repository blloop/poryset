#ifndef TILEMAPEDITOR_H
#define TILEMAPEDITOR_H

#include "core/library.h"
#include "core/metatile.h"

#include <QHash>
#include <QMainWindow>
#include <QPoint>
#include <QSet>
#include <QUuid>
#include <QVector>

class QUndoGroup;
class QUndoStack;
class TilemapPicker;
class ViewState;
class PaintStrokeCommand;

namespace Ui {
class TilemapEditor;
}

// The Tilemap Editor window: the tilemap on the left, the metatile being edited
// in the middle (painted with a pencil, scaled to fill the space) and the color
// picker on the right. Clicking a metatile in the tilemap opens it; the first one
// is open when the window appears. Non-modal; one per main window.
//
// The editor works on its own copy of the library's metatiles. Painting, and New,
// change only that copy, so you can move between metatiles freely; the tilemap
// shows the edits as you make them. Cmd+S writes every change to the library at
// once, and closing the window asks what to do with unsaved changes. Delete
// removes a metatile from the library straight away (after asking).
//
// Metatiles are a single layer. Which tileset layer they go on is chosen when
// they're placed, not here.
class TilemapEditor : public QMainWindow {
    Q_OBJECT

public:
    explicit TilemapEditor(poryset::Library *library, QWidget *parent = nullptr);
    ~TilemapEditor() override;

    // The editor's tilemap. Its selection is its own (the metatile being edited),
    // separate from the main window's.
    TilemapPicker *tilemapPicker() const;

    // Shows a metatile from the editor's copy for editing and selects it.
    void openMetatile(const QUuid &id);
    QUuid openMetatileId() const { return m_currentId; }

    // Preferences that affect the editor: grid size and color, and thumbnail size.
    void applyPreferences(int gridSpacing, const QColor &gridColor, int pickerScale);

    // True if the editor's copy differs from the library: an edited metatile, or a
    // new one with something painted in it.
    bool hasUnsavedChanges() const;
    // How many metatiles have unsaved changes.
    int unsavedCount() const;
    // Writes every change to the library. False (after telling the user) if it couldn't.
    bool saveAll();
    // Throws away every unsaved change.
    void discardAll();

protected:
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void newMetatile();
    void deleteSelected();
    // Cmd+C: the open metatile, as a 16x16 image, to the clipboard.
    void copyMetatile();
    // Cmd+V: overwrites the open metatile with the clipboard image's top-left 16x16
    // pixels (transparent where the image is smaller), as one undo step. Does
    // nothing if the clipboard holds no image.
    void pasteImage();
    void onLibraryChanged();
    // A click in the tilemap: open that metatile straight away.
    void onTilemapSelectionChanged();

    void onStrokeStarted(QPoint pixel);
    void onStrokeMoved(QPoint pixel);
    void onStrokeEnded();

private:
    friend class PaintStrokeCommand;

    struct Stroke {
        bool active = false;
        poryset::GbaColor color;
        QPoint last;
        QVector<QPoint> order;                    // touched pixels, first-touch order
        QHash<quint32, poryset::GbaColor> before; // original color of each touched pixel
    };

    // The editor's copy of a metatile, or null.
    poryset::LibraryMetatile *working(const QUuid &id);
    const poryset::LibraryMetatile *working(const QUuid &id) const;
    bool isNew(const QUuid &id) const { return m_newIds.contains(id); }
    bool isModified(const QUuid &id) const;
    // Rebuilds the editor's copy from the library, keeping unsaved edits and new
    // metatiles (dropping those whose metatile was deleted).
    void syncFromLibrary();
    // The undo history of one metatile (created on first use).
    QUndoStack *stackFor(const QUuid &id);
    void dropStack(const QUuid &id);

    // Selects `id` in the tilemap (null: nothing) without treating it as a click.
    void selectId(const QUuid &id);
    void openFirstMetatile();
    void refreshTilemap();
    void refreshCanvas();
    void updateUi();
    void updateCanvasCursor();
    QString title(const QUuid &id) const;
    void paintPixel(QPoint pixel);
    // Sets one pixel of a metatile in the editor's copy (painting and undo/redo).
    void setPixel(const QUuid &id, QPoint pixel, poryset::GbaColor color);
    // After a metatile's pixels changed: redraw it.
    void metatileChanged(const QUuid &id);

    Ui::TilemapEditor *ui;
    poryset::Library *m_library;
    ViewState *m_viewState;
    QUndoGroup *m_undoGroup;
    QHash<QUuid, QUndoStack *> m_stacks;
    QVector<poryset::LibraryMetatile> m_working; // library order, then new ones
    QSet<QUuid> m_newIds;                        // in m_working but not in the library yet
    QUuid m_currentId;                           // the metatile shown in the middle
    Stroke m_stroke;
    bool m_selectingInTilemap = false; // selectId() is changing the tilemap's selection
    bool m_saving = false;             // saveAll() is writing to the library
};

#endif // TILEMAPEDITOR_H
