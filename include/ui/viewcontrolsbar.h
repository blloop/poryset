#ifndef VIEWCONTROLSBAR_H
#define VIEWCONTROLSBAR_H

#include <QWidget>

class QComboBox;
class QToolButton;
class ViewState;

// The bar above a canvas: Bottom/Middle/Top visibility toggles and the zoom box
// (the grid size is set in Preferences). It edits a ViewState and follows its
// changes, so it stays in sync with menus and other controls bound to the same state.
// Used by the main window and the Tilemap Editor (each with its own ViewState).
class ViewControlsBar : public QWidget {
    Q_OBJECT

public:
    explicit ViewControlsBar(QWidget *parent = nullptr);

    void setViewState(ViewState *state);

    // Shows or hides the Bottom/Middle/Top toggles. The Tilemap Editor hides them,
    // because library metatiles are a single layer.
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
    QComboBox *m_zoom;
};

#endif // VIEWCONTROLSBAR_H
