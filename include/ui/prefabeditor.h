#ifndef PREFABEDITOR_H
#define PREFABEDITOR_H

#include "core/library.h"
#include "core/metatile.h"

#include <QHash>
#include <QMainWindow>
#include <QPoint>
#include <QUuid>
#include <QVector>

class QUndoStack;
class ViewState;
class PaintStrokeCommand;

namespace Ui {
class PrefabEditor;
}

// The Prefab Editor window: the library list on the left, the draft being
// edited in the middle (painted with a pencil) and the color picker on the
// right. Non-modal; one per main window.
//
// Prefabs and metatiles are a single layer. Which tileset layer they go on is
// chosen when they're placed, not here.
//
// A "draft" is a working copy of a prefab or metatile. Painting changes only
// the draft (with its own undo history); Save writes it to the library, turning
// each cell into a metatile and reusing metatiles with identical pixels.
class PrefabEditor : public QMainWindow {
    Q_OBJECT

public:
    explicit PrefabEditor(poryset::Library *library, QWidget *parent = nullptr);
    ~PrefabEditor() override;

    // Opens a library prefab or metatile for editing (asking first if the current
    // draft has unsaved work) and selects it in the manager.
    void openItem(poryset::DraftSave::Kind kind, const QUuid &id);

    // Preferences that affect the editor: its default zoom, grid color and thumbnail size.
    void applyPreferences(int defaultZoom, const QColor &gridColor, int pickerScale);

    // True when closing or switching away would lose work (a new draft, or edits).
    bool needsSavePrompt() const;
    bool isDraftModified() const;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void newPrefab();
    bool saveDraft();
    void revertDraft();
    void duplicateSelected();
    void renameSelected();
    void deleteSelected();
    void editSelected();
    void onLibraryChanged();

    void onStrokeStarted(QPoint pixel);
    void onStrokeMoved(QPoint pixel);
    void onStrokeEnded();

private:
    friend class PaintStrokeCommand;

    struct ItemKey {
        poryset::DraftSave::Kind kind = poryset::DraftSave::Kind::Prefab;
        QUuid id;
        bool isNull() const { return id.isNull(); }
        bool operator==(const ItemKey &o) const { return kind == o.kind && id == o.id; }
    };

    struct Draft {
        bool active = false;
        bool isNew = false;    // not in the library yet
        poryset::DraftSave::Kind kind = poryset::DraftSave::Kind::Prefab;
        QUuid id;              // library id when !isNew
        QString name;          // prefabs only
        poryset::LayerGrid grid; // single layer: prefabs have no Bottom/Middle/Top
        QVector<std::optional<QUuid>> originalCells; // prefabs: cell ids when loaded
        bool isMetatile() const { return kind == poryset::DraftSave::Kind::Metatile; }
        ItemKey key() const { return { kind, id }; }
    };

    struct Stroke {
        bool active = false;
        poryset::GbaColor color;
        QPoint last;
        QVector<QPoint> order;                    // touched pixels, first-touch order
        QHash<quint32, poryset::GbaColor> before; // original color of each touched pixel
    };

    ItemKey selectedKey() const;
    void selectKey(const ItemKey &key);
    bool loadItem(const ItemKey &key); // false if it no longer exists
    void clearDraft();
    void refreshCanvas();
    void updateUi();
    void updateCanvasCursor();
    QString draftTitle() const;
    // Save / Discard / Cancel before losing work. Returns true if it's fine to continue.
    bool resolveUnsavedWork(const QString &action);
    void paintPixel(QPoint pixel);
    void setDraftPixel(QPoint pixel, poryset::GbaColor color);

    Ui::PrefabEditor *ui;
    poryset::Library *m_library;
    ViewState *m_viewState;
    QUndoStack *m_undoStack;
    Draft m_draft;
    Stroke m_stroke;
};

#endif // PREFABEDITOR_H
