#ifndef VIEWCONTROLSBAR_H
#define VIEWCONTROLSBAR_H

#include <QWidget>

class QComboBox;
class QToolButton;
class ViewState;

// The bar above a canvas: Bottom/Middle/Top visibility toggles, the 16x16/8x8
// grid choice and the zoom box. It edits a ViewState and follows its changes,
// so it stays in sync with menus and other controls bound to the same state.
// Used by the main window and the Prefab Editor (each with its own ViewState).
class ViewControlsBar : public QWidget {
    Q_OBJECT

public:
    explicit ViewControlsBar(QWidget *parent = nullptr);

    void setViewState(ViewState *state);

    // Shows or hides the Bottom/Middle/Top toggles. The Prefab Editor hides them,
    // because prefabs are a single layer.
    void setLayerTogglesVisible(bool visible);

    // Shows the "Place on: B M T" active-layer selector (main window). Hidden by default.
    void setActiveLayerSelectorVisible(bool visible);
    ViewState *viewState() const { return m_state; }

private:
    void syncFromState();

    ViewState *m_state = nullptr;
    QToolButton *m_layerButtons[3];
    QWidget *m_activeGroup;
    QToolButton *m_activeButtons[3];
    QToolButton *m_grid16;
    QToolButton *m_grid8;
    QComboBox *m_zoom;
};

#endif // VIEWCONTROLSBAR_H
