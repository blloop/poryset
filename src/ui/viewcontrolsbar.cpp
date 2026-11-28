#include "ui/viewcontrolsbar.h"

#include "ui/viewstate.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QToolButton>

using namespace poryset;

namespace {
QToolButton *makeToggle(QWidget *parent, const QString &objectName, const QString &text, const QString &tip) {
    auto *button = new QToolButton(parent);
    button->setObjectName(objectName);
    button->setText(text);
    button->setToolTip(tip);
    button->setCheckable(true);
    return button;
}
}

ViewControlsBar::ViewControlsBar(QWidget *parent) : QWidget(parent) {
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(4);

    m_layerButtons[0] = makeToggle(this, QStringLiteral("toolButton_LayerBottom"), tr("Bottom"), tr("Show or hide the Bottom layer"));
    m_layerButtons[1] = makeToggle(this, QStringLiteral("toolButton_LayerMiddle"), tr("Middle"), tr("Show or hide the Middle layer"));
    m_layerButtons[2] = makeToggle(this, QStringLiteral("toolButton_LayerTop"), tr("Top"), tr("Show or hide the Top layer"));
    for (QToolButton *b : m_layerButtons) {
        b->setChecked(true);
        layout->addWidget(b);
    }

    // "Place on: B M T": the layer placements go onto (main window only).
    m_activeGroup = new QWidget(this);
    auto *activeLayout = new QHBoxLayout(m_activeGroup);
    activeLayout->setContentsMargins(12, 0, 0, 0);
    activeLayout->setSpacing(2);
    activeLayout->addWidget(new QLabel(tr("Place on:"), m_activeGroup));
    const char *const shortNames[3] = { "B", "M", "T" };
    const char *const objectNames[3] = { "toolButton_PlaceBottom", "toolButton_PlaceMiddle", "toolButton_PlaceTop" };
    for (int i = 0; i < kLayerCount; ++i) {
        m_activeButtons[i] = makeToggle(m_activeGroup, QLatin1String(objectNames[i]), QLatin1String(shortNames[i]),
                                        tr("Place prefabs on the %1 layer (%2)").arg(layerName(kAllLayers[i])).arg(i + 1));
        m_activeButtons[i]->setAutoExclusive(true);
        activeLayout->addWidget(m_activeButtons[i]);
        const Layer layer = kAllLayers[i];
        connect(m_activeButtons[i], &QToolButton::toggled, this, [this, layer](bool on) {
            if (on && m_state) m_state->setActiveLayer(layer);
        });
    }
    m_activeButtons[0]->setChecked(true);
    m_activeGroup->setVisible(false);
    layout->addWidget(m_activeGroup);

    layout->addStretch(1);

    layout->addWidget(new QLabel(tr("Grid:"), this));
    m_grid16 = makeToggle(this, QStringLiteral("toolButton_Grid16"), tr("16×16"), tr("Grid lines every 16 px (metatile boundaries)"));
    m_grid8 = makeToggle(this, QStringLiteral("toolButton_Grid8"), tr("8×8"), tr("Grid lines every 8 px (tile boundaries)"));
    m_grid16->setAutoExclusive(true);
    m_grid8->setAutoExclusive(true);
    m_grid16->setChecked(true);
    layout->addWidget(m_grid16);
    layout->addWidget(m_grid8);
    layout->addStretch(1);

    layout->addWidget(new QLabel(tr("Zoom:"), this));
    m_zoom = new QComboBox(this);
    m_zoom->setObjectName(QStringLiteral("comboBox_Zoom"));
    for (int z = ViewState::kMinZoom; z <= ViewState::kMaxZoom; ++z) {
        m_zoom->addItem(QStringLiteral("%1%").arg(z * 100), z);
    }
    layout->addWidget(m_zoom);

    // Controls -> state.
    for (int i = 0; i < kLayerCount; ++i) {
        const Layer layer = kAllLayers[i];
        connect(m_layerButtons[i], &QToolButton::toggled, this, [this, layer](bool on) {
            if (m_state) m_state->setLayerVisible(layer, on);
        });
    }
    connect(m_grid16, &QToolButton::toggled, this, [this](bool on) {
        if (on && m_state) m_state->setGridMode(GridMode::Grid16);
    });
    connect(m_grid8, &QToolButton::toggled, this, [this](bool on) {
        if (on && m_state) m_state->setGridMode(GridMode::Grid8);
    });
    connect(m_zoom, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index >= 0 && m_state) m_state->setZoom(m_zoom->itemData(index).toInt());
    });
}

void ViewControlsBar::setViewState(ViewState *state) {
    if (m_state) {
        disconnect(m_state, nullptr, this, nullptr);
    }
    m_state = state;
    if (!m_state) return;
    connect(m_state, &ViewState::layersChanged, this, &ViewControlsBar::syncFromState);
    connect(m_state, &ViewState::gridModeChanged, this, &ViewControlsBar::syncFromState);
    connect(m_state, &ViewState::zoomChanged, this, &ViewControlsBar::syncFromState);
    connect(m_state, &ViewState::activeLayerChanged, this, &ViewControlsBar::syncFromState);
    syncFromState();
}

void ViewControlsBar::syncFromState() {
    if (!m_state) return;
    for (int i = 0; i < kLayerCount; ++i) {
        const QSignalBlocker blocker(m_layerButtons[i]);
        m_layerButtons[i]->setChecked(m_state->isLayerVisible(kAllLayers[i]));
    }
    {
        const QSignalBlocker b1(m_grid16), b2(m_grid8);
        const bool grid16 = m_state->gridMode() == GridMode::Grid16;
        m_grid16->setChecked(grid16);
        m_grid8->setChecked(!grid16);
    }
    {
        const QSignalBlocker blocker(m_zoom);
        m_zoom->setCurrentIndex(m_zoom->findData(m_state->zoom()));
    }
    for (int i = 0; i < kLayerCount; ++i) {
        const QSignalBlocker blocker(m_activeButtons[i]);
        m_activeButtons[i]->setChecked(m_state->activeLayer() == kAllLayers[i]);
    }
}

void ViewControlsBar::setActiveLayerSelectorVisible(bool visible) {
    m_activeGroup->setVisible(visible);
}

void ViewControlsBar::setLayerTogglesVisible(bool visible) {
    for (QToolButton *b : m_layerButtons) {
        b->setVisible(visible);
    }
}
