#ifndef VIEWSTATE_H
#define VIEWSTATE_H

#include "core/compositor.h"
#include "core/metatile.h"

#include <QObject>

enum class GridMode { Grid16 = 16, Grid8 = 8 };

// The display settings of one canvas: which layers are shown, the grid size,
// the zoom and how fully transparent pixels are drawn. The main window has one;
// the Prefab Editor will get its own so its toggles don't affect the main view.
class ViewState : public QObject {
    Q_OBJECT

public:
    static constexpr int kMinZoom = 1;
    static constexpr int kMaxZoom = 16;
    static constexpr int kDefaultZoom = 4;

    explicit ViewState(QObject *parent = nullptr, int initialZoom = kDefaultZoom)
        : QObject(parent), m_zoom(qBound(kMinZoom, initialZoom, kMaxZoom)), m_defaultZoom(m_zoom) {}

    // The zoom this view starts at and returns to on Reset Zoom.
    int defaultZoom() const { return m_defaultZoom; }
    void setDefaultZoom(int zoom) { m_defaultZoom = qBound(kMinZoom, zoom, kMaxZoom); }

    poryset::LayerMask layers() const { return m_layers; }
    bool isLayerVisible(poryset::Layer layer) const { return m_layers.isVisible(layer); }
    void setLayerVisible(poryset::Layer layer, bool visible);

    GridMode gridMode() const { return m_gridMode; }
    void setGridMode(GridMode mode);

    int zoom() const { return m_zoom; }
    void setZoom(int zoom); // clamped to kMinZoom..kMaxZoom

    // The layer placements go onto (main window only).
    poryset::Layer activeLayer() const { return m_activeLayer; }
    void setActiveLayer(poryset::Layer layer);

    poryset::TransparentDisplay transparentDisplay() const { return m_display; }
    void setTransparentDisplay(poryset::TransparentDisplay display);

signals:
    void layersChanged();
    void gridModeChanged(GridMode mode);
    void zoomChanged(int zoom);
    void activeLayerChanged(poryset::Layer layer);
    void transparentDisplayChanged(poryset::TransparentDisplay display);

private:
    poryset::LayerMask m_layers;
    GridMode m_gridMode = GridMode::Grid16;
    int m_zoom = kDefaultZoom;
    int m_defaultZoom = kDefaultZoom;
    poryset::TransparentDisplay m_display = poryset::TransparentDisplay::Magenta;
    poryset::Layer m_activeLayer = poryset::Layer::Bottom;
};

#endif // VIEWSTATE_H
