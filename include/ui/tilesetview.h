#ifndef TILESETVIEW_H
#define TILESETVIEW_H

#include <QGraphicsView>
#include <QImage>
#include <QPoint>
#include <QVector>

class QGraphicsPixmapItem;

// Shows a composed tileset image at a whole-number zoom with sharp
// (nearest-neighbor) pixels, draws a pixel grid over it, and reports which
// image pixel the mouse is over.
class TilesetView : public QGraphicsView {
    Q_OBJECT

public:
    explicit TilesetView(QWidget *parent = nullptr);

    void setImage(const QImage &image);
    void clear();

    int zoom() const { return m_zoom; }
    // Applies the zoom. Anchors at the view center unless called while a
    // Ctrl+wheel zoom is in progress, which anchors under the mouse.
    void setZoom(int zoom);

    int gridSpacing() const { return m_gridSpacing; }
    void setGridSpacing(int spacingPx); // 16 or 8
    // 16 px lines use this color; 8 px lines (8x8 mode) use it at half its alpha.
    void setGridColor(const QColor &color);

    // Draws a 1-pixel outline around the pixel under the mouse (for painting).
    void setHoverOutlineEnabled(bool enabled);

    // Fit mode (the Tilemap Editor): the image is scaled by the same amount both
    // ways to fill as much of the view as it can without going past its edges,
    // centered on a black background, with a line around every pixel. The scale
    // follows the view's size; setZoom and Ctrl+wheel zoom are ignored.
    void setFitToView(bool enabled);
    bool fitsToView() const { return m_fit; }
    // Fit mode: where the image is drawn, in viewport pixels.
    QRect fitRect() const;

    // A placement preview drawn over the image: `image` at 60% opacity with its
    // top-left at `topLeft` (image pixels), an outline, and a small tag (e.g. "B").
    // `invalid` draws it red (doesn't fit).
    void setOverlay(const QImage &image, QPoint topLeft, const QColor &outline, const QString &tag, bool invalid);
    void clearOverlay();

    bool hasOverlay() const { return m_overlay.active; }
    QRect overlayRect() const { return m_overlay.active ? QRect(m_overlay.topLeft, m_overlay.image.size()) : QRect(); }

signals:
    // Image pixel under the mouse, only while it is inside the image.
    void pixelHovered(QPoint pixel);
    // The mouse left the image (or the view).
    void hoverLeft();
    // Ctrl+wheel (Cmd+scroll on macOS): +1 zoom in, -1 zoom out per notch.
    void zoomStepRequested(int steps);

    // Left-button strokes, in image pixel coordinates. A stroke starts only on
    // a press inside the image; drag positions may fall outside it.
    void strokeStarted(QPoint pixel);
    void strokeMoved(QPoint pixel);
    void strokeEnded();
    // Right-click on an image pixel.
    void rightClicked(QPoint pixel, Qt::KeyboardModifiers modifiers);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;

private:
    void updateHover(const QPoint &viewPos);
    void applyZoom(int zoom);
    // Fit mode: the viewport x (or y) of each pixel edge, 0..count. Pixels and
    // grid lines are both drawn on these, so they always line up.
    QVector<int> fitEdges(bool vertical) const;
    void drawFit(QPainter *painter);
    QPoint pixelAtViewPos(const QPoint &viewPos) const;

    QGraphicsScene *m_scene;
    QGraphicsPixmapItem *m_pixmapItem = nullptr;
    QImage m_image;
    QSize m_imageSize;
    int m_zoom = 4;
    int m_gridSpacing = 16;
    QColor m_gridColor = QColor(0, 0, 0, 0x80);
    int m_wheelAccumulator = 0;
    bool m_hovering = false;
    bool m_hoverOutline = false;
    QPoint m_hoverPixel;
    bool m_stroking = false;
    bool m_fit = false;
    struct Overlay {
        bool active = false;
        QImage image;
        QPoint topLeft;
        QColor outline;
        QString tag;
        bool invalid = false;
    } m_overlay;
};

#endif // TILESETVIEW_H
