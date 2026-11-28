#include "ui/viewstate.h"

using namespace poryset;

void ViewState::setLayerVisible(Layer layer, bool visible) {
    if (m_layers.isVisible(layer) == visible) {
        return;
    }
    switch (layer) {
    case Layer::Bottom: m_layers.bottom = visible; break;
    case Layer::Middle: m_layers.middle = visible; break;
    case Layer::Top:    m_layers.top = visible; break;
    }
    emit layersChanged();
}

void ViewState::setGridMode(GridMode mode) {
    if (m_gridMode == mode) {
        return;
    }
    m_gridMode = mode;
    emit gridModeChanged(mode);
}

void ViewState::setZoom(int zoom) {
    zoom = qBound(kMinZoom, zoom, kMaxZoom);
    if (m_zoom == zoom) {
        return;
    }
    m_zoom = zoom;
    emit zoomChanged(zoom);
}

void ViewState::setTransparentDisplay(TransparentDisplay display) {
    if (m_display == display) {
        return;
    }
    m_display = display;
    emit transparentDisplayChanged(display);
}


void ViewState::setActiveLayer(Layer layer) {
    if (m_activeLayer == layer) {
        return;
    }
    m_activeLayer = layer;
    emit activeLayerChanged(layer);
}
