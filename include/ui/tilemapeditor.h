#ifndef TILEMAPEDITOR_H
#define TILEMAPEDITOR_H

#include "core/library.h"
#include "core/metatile.h"

#include <QHash>
#include <QMainWindow>
#include <QPoint>

class QUndoGroup;
class QUndoStack;
class TilemapPicker;
class TilesetSession;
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
// The editor works on its own copy of the tilemap. Painting, Clear and New row
// change only that copy, so you can move between metatiles freely; the tilemap
// shows the edits as you make them. Cmd+S writes the tilemap, and closing the
// window asks what to do with unsaved changes. Import opens the Import window,
// which stamps metatiles from a tileset or an image straight into the tilemap file.
//
// Metatiles are a single layer. Which tileset layer they go on is chosen when
// they're placed, not here.
class TilemapEditor : public QMainWindow {
    Q_OBJECT

public:
    explicit TilemapEditor(poryset::Library *library, QWidget *parent = nullptr);
    ~TilemapEditor() override;

    // The main window's tileset, for Import from Tileset (may be null or closed).
    void setTilesetSession(TilesetSession *session) { m_session = session; }

    // The editor's tilemap. Its selection is its own (the metatile being edited),
    // separate from the main window's.
    TilemapPicker *tilemapPicker() const;

    // Shows a metatile (by cell) for editing and selects it.
    void openMetatile(const QPoint &cell);
    QPoint openCell() const { return m_current; }
    // The editor's copy of the tilemap (may have more rows than the file).
    const poryset::LayerGrid &workingTilemap() const { return m_working; }

    // Preferences that affect the editor: grid size and color, and thumbnail size.
    void applyPreferences(int gridSpacing, const QColor &gridColor, int pickerScale);

    // True if the editor's copy differs from the tilemap file.
    bool hasUnsavedChanges() const;
    // How many metatiles have unsaved changes.
    int unsavedCount() const;
    // Writes the tilemap. False (after telling the user) if it couldn't.
    bool saveAll();
    // Throws away every unsaved change.
    void discardAll();

    // Import window (for tests): opens it on a tileset or on an image file.
    void importFromTileset();
    void importFromImage(const QString &path = QString());

protected:
    void showEvent(QShowEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void newRow();
    void clearMetatile();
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

    bool isOpen() const;
    bool isModified(const QPoint &cell) const;
    // Before importing: the editor's own changes must be saved first. False if the user cancels.
    bool readyToImport();
    void openImport(const QString &title, const QStringList &labels, const QVector<poryset::LayerGrid> &sources);
    // The undo history of one metatile (created on first use).
    QUndoStack *stackFor(const QPoint &cell);
    void dropStacks();

    // Selects `cell` in the tilemap (invalid: nothing) without treating it as a click.
    void selectCell(const QPoint &cell);
    void openFirstMetatile();
    void refreshTilemap();
    void refreshCanvas();
    void updateUi();
    void updateCanvasCursor();
    QString title(const QPoint &cell) const;
    poryset::LayerBlock &currentBlock();
    void paintPixel(QPoint pixel);
    // Sets one pixel of a metatile in the editor's copy (painting and undo/redo).
    void setPixel(const QPoint &cell, QPoint pixel, poryset::GbaColor color);
    // After a metatile's pixels changed: redraw it.
    void metatileChanged(const QPoint &cell);
    void copyMetatile();
    void pasteImage();

    Ui::TilemapEditor *ui;
    poryset::Library *m_library;
    TilesetSession *m_session = nullptr;
    ViewState *m_viewState;
    QUndoGroup *m_undoGroup;
    QHash<quint32, QUndoStack *> m_stacks; // by cell
    poryset::LayerGrid m_working;           // the editor's copy (8 wide)
    poryset::LayerGrid m_saved;             // the tilemap file as of the last load/save
    QPoint m_current{-1, -1};               // the metatile shown in the middle
    Stroke m_stroke;
    bool m_selectingInTilemap = false; // selectCell() is changing the tilemap's selection
    bool m_saving = false;             // saveAll() is writing the tilemap
};

#endif // TILEMAPEDITOR_H
