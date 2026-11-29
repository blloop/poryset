#include "ui/tilesetview.h"

#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QWheelEvent>
#include <QtMath>

namespace {
constexpr int kMetatileGridPx = 16;
}

TilesetView::TilesetView(QWidget *parent)
    : QGraphicsView(parent),
      m_scene(new QGraphicsScene(this)) {
    setScene(m_scene);
    setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    setRenderHint(QPainter::SmoothPixmapTransform, false);
    setRenderHint(QPainter::Antialiasing, false);
    setDragMode(QGraphicsView::NoDrag);
    setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setBackgroundBrush(palette().color(QPalette::Dark));
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    setTransform(QTransform::fromScale(m_zoom, m_zoom));
}

void TilesetView::setImage(const QImage &image) {
    m_image = image;
    const QPixmap pixmap = QPixmap::fromImage(image);
    if (!m_pixmapItem) {
        m_pixmapItem = m_scene->addPixmap(pixmap);
        m_pixmapItem->setTransformationMode(Qt::FastTransformation);
        m_pixmapItem->setVisible(!m_fit); // fit mode draws the pixels itself
    } else {
        m_pixmapItem->setPixmap(pixmap);
    }
    if (m_imageSize != image.size()) {
        m_imageSize = image.size();
        m_scene->setSceneRect(QRectF(QPointF(0, 0), QSizeF(m_imageSize)));
    }
    viewport()->update();
}

void TilesetView::clear() {
    m_scene->clear();
    m_pixmapItem = nullptr;
    m_image = QImage();
    m_imageSize = QSize();
    m_scene->setSceneRect(QRectF());
    if (m_hovering) {
        m_hovering = false;
        emit hoverLeft();
    }
}

void TilesetView::setZoom(int zoom) {
    if (m_fit) return; // fit mode picks the zoom
    applyZoom(qBound(1, zoom, 16));
}

void TilesetView::applyZoom(int zoom) {
    if (zoom == m_zoom) {
        return;
    }
    m_zoom = zoom;
    setTransform(QTransform::fromScale(m_zoom, m_zoom));
}

void TilesetView::setFitToView(bool enabled) {
    m_fit = enabled;
    // Fit mode paints in viewport pixels (see drawFit), so the scene isn't scaled
    // or scrolled, and the pixmap item is hidden.
    const Qt::ScrollBarPolicy bars = enabled ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded;
    setHorizontalScrollBarPolicy(bars);
    setVerticalScrollBarPolicy(bars);
    setFrameShape(enabled ? QFrame::NoFrame : QFrame::StyledPanel);
    setBackgroundBrush(enabled ? QBrush(Qt::black) : palette().color(QPalette::Dark));
    if (m_pixmapItem) m_pixmapItem->setVisible(!enabled);
    if (enabled) {
        setTransform(QTransform());
    } else {
        setTransform(QTransform::fromScale(m_zoom, m_zoom));
    }
    viewport()->update();
}

QRect TilesetView::fitRect() const {
    if (!m_fit || m_imageSize.isEmpty()) return QRect();
    const QSize vp = viewport()->size();
    // One scale for both directions: as big as fits, never past an edge, never stretched.
    const qreal scale = qMin(qreal(vp.width()) / m_imageSize.width(), qreal(vp.height()) / m_imageSize.height());
    const int w = qMin(vp.width(), qRound(m_imageSize.width() * scale));
    const int h = qMin(vp.height(), qRound(m_imageSize.height() * scale));
    return QRect((vp.width() - w) / 2, (vp.height() - h) / 2, w, h);
}

QVector<int> TilesetView::fitEdges(bool vertical) const {
    const QRect r = fitRect();
    const int count = vertical ? m_imageSize.height() : m_imageSize.width();
    const int start = vertical ? r.top() : r.left();
    const int length = vertical ? r.height() : r.width();
    QVector<int> edges(count + 1);
    for (int i = 0; i <= count; ++i) {
        edges[i] = start + qRound(qreal(i) * length / count);
    }
    return edges;
}

void TilesetView::resizeEvent(QResizeEvent *event) {
    QGraphicsView::resizeEvent(event);
    if (m_fit) viewport()->update();
}

void TilesetView::setGridColor(const QColor &color) {
    if (color == m_gridColor) return;
    m_gridColor = color;
    viewport()->update();
}

void TilesetView::setGridSpacing(int spacingPx) {
    if (spacingPx == m_gridSpacing) {
        return;
    }
    m_gridSpacing = spacingPx;
    viewport()->update();
}

static QPoint eventPos(QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->position().toPoint();
#else
    return event->pos();
#endif
}

QPoint TilesetView::pixelAtViewPos(const QPoint &viewPos) const {
    if (m_fit) {
        if (m_imageSize.isEmpty()) return QPoint(-1, -1);
        // The pixel whose drawn square contains the point (-1 or count when outside).
        auto find = [](const QVector<int> &edges, int v) {
            if (v < edges.first()) return -1;
            for (int i = 0; i + 1 < edges.size(); ++i) {
                if (v < edges[i + 1]) return i;
            }
            return int(edges.size()) - 1;
        };
        return QPoint(find(fitEdges(false), viewPos.x()), find(fitEdges(true), viewPos.y()));
    }
    const QPointF scenePos = mapToScene(viewPos);
    return QPoint(qFloor(scenePos.x()), qFloor(scenePos.y()));
}

void TilesetView::setHoverOutlineEnabled(bool enabled) {
    m_hoverOutline = enabled;
    viewport()->update();
}

void TilesetView::setOverlay(const QImage &image, QPoint topLeft, const QColor &outline, const QString &tag, bool invalid) {
    m_overlay.active = true;
    m_overlay.image = image;
    m_overlay.topLeft = topLeft;
    m_overlay.outline = outline;
    m_overlay.tag = tag;
    m_overlay.invalid = invalid;
    viewport()->update();
}

void TilesetView::clearOverlay() {
    if (!m_overlay.active) return;
    m_overlay = Overlay();
    viewport()->update();
}

void TilesetView::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::RightButton && m_pixmapItem) {
        const QPoint pixel = pixelAtViewPos(eventPos(event));
        if (QRect(QPoint(0, 0), m_imageSize).contains(pixel)) {
            emit rightClicked(pixel, event->modifiers());
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::LeftButton && m_pixmapItem) {
        const QPoint pixel = pixelAtViewPos(eventPos(event));
        if (QRect(QPoint(0, 0), m_imageSize).contains(pixel)) {
            m_stroking = true;
            emit strokeStarted(pixel);
            event->accept();
            return;
        }
    }
    QGraphicsView::mousePressEvent(event);
}

void TilesetView::mouseMoveEvent(QMouseEvent *event) {
    updateHover(eventPos(event));
    if (m_stroking && (event->buttons() & Qt::LeftButton)) {
        emit strokeMoved(pixelAtViewPos(eventPos(event)));
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void TilesetView::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_stroking) {
        m_stroking = false;
        emit strokeEnded();
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void TilesetView::wheelEvent(QWheelEvent *event) {
    if (m_fit) {
        event->accept(); // the image always fills the view: nothing to zoom or scroll
        return;
    }
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QGraphicsView::wheelEvent(event); // plain wheel scrolls
        return;
    }
    // Accumulate so trackpads (small deltas) zoom one step per notch's worth of scrolling.
    m_wheelAccumulator += event->angleDelta().y();
    const int steps = m_wheelAccumulator / 120;
    if (steps != 0) {
        m_wheelAccumulator -= steps * 120;
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        emit zoomStepRequested(steps); // connected directly, so setZoom runs before the anchor resets
        setTransformationAnchor(QGraphicsView::AnchorViewCenter);
    }
    event->accept();
}

bool TilesetView::viewportEvent(QEvent *event) {
    if (event->type() == QEvent::Leave && m_hovering) {
        m_hovering = false;
        if (m_hoverOutline) viewport()->update();
        emit hoverLeft();
    }
    return QGraphicsView::viewportEvent(event);
}

void TilesetView::drawFit(QPainter *painter) {
    // Everything in viewport pixels, on the same edges: no gaps, no stretching,
    // and every grid line sits exactly between two pixels.
    painter->save();
    painter->resetTransform();
    painter->setRenderHint(QPainter::Antialiasing, false);
    const QVector<int> xs = fitEdges(false);
    const QVector<int> ys = fitEdges(true);
    for (int y = 0; y + 1 < ys.size(); ++y) {
        for (int x = 0; x + 1 < xs.size(); ++x) {
            painter->fillRect(QRect(QPoint(xs[x], ys[y]), QPoint(xs[x + 1] - 1, ys[y + 1] - 1)), m_image.pixelColor(x, y));
        }
    }
    // A line around every pixel; the metatile's border (and the 8 px lines in 8x8
    // mode) use the grid color at full strength.
    QColor strong = m_gridColor;
    strong.setAlpha(255);
    const QPen pixelPen(m_gridColor, 1);
    const QPen strongPen(strong, 1);
    auto isStrong = [this](int i, int count) {
        return i == 0 || i == count || (m_gridSpacing == 8 && i % 8 == 0);
    };
    for (int i = 0; i < xs.size(); ++i) {
        painter->setPen(isStrong(i, xs.size() - 1) ? strongPen : pixelPen);
        const int x = qMin(xs[i], xs.last() - 1);
        painter->drawLine(x, ys.first(), x, ys.last() - 1);
    }
    for (int i = 0; i < ys.size(); ++i) {
        painter->setPen(isStrong(i, ys.size() - 1) ? strongPen : pixelPen);
        const int y = qMin(ys[i], ys.last() - 1);
        painter->drawLine(xs.first(), y, xs.last() - 1, y);
    }
    if (m_hoverOutline && m_hovering) {
        // Black-and-white outline around the pixel under the mouse, visible on any color.
        const QRect r(QPoint(xs[m_hoverPixel.x()], ys[m_hoverPixel.y()]),
                      QPoint(xs[m_hoverPixel.x() + 1] - 1, ys[m_hoverPixel.y() + 1] - 1));
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(Qt::black, 1));
        painter->drawRect(r);
        painter->setPen(QPen(Qt::white, 1));
        painter->drawRect(r.adjusted(1, 1, -1, -1));
    }
    painter->restore();
}

void TilesetView::drawForeground(QPainter *painter, const QRectF &rect) {
    if (!m_pixmapItem || m_imageSize.isEmpty()) {
        return;
    }
    if (m_fit) {
        drawFit(painter);
        return;
    }
    if (m_overlay.active) {
        // Placement preview: translucent item, outline, and a layer tag in screen pixels.
        painter->save();
        painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
        const QRectF r(m_overlay.topLeft, QSizeF(m_overlay.image.size()));
        painter->setOpacity(0.6);
        painter->drawImage(r, m_overlay.image);
        painter->setOpacity(1.0);
        if (m_overlay.invalid) {
            painter->fillRect(r, QColor(220, 0, 0, 90));
        }
        QPen pen(m_overlay.invalid ? QColor(220, 0, 0) : m_overlay.outline, 2);
        pen.setCosmetic(true);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(r);
        if (!m_overlay.tag.isEmpty()) {
            const QPointF corner = painter->worldTransform().map(r.topLeft());
            painter->resetTransform();
            QFont f = painter->font();
            f.setBold(true);
            f.setPixelSize(11);
            painter->setFont(f);
            const QRectF tagRect(corner + QPointF(2, 2), QSizeF(14, 14));
            painter->fillRect(tagRect, m_overlay.invalid ? QColor(220, 0, 0) : m_overlay.outline);
            painter->setPen(Qt::white);
            painter->drawText(tagRect, Qt::AlignCenter, m_overlay.tag);
        }
        painter->restore();
    }
    if (m_hoverOutline && m_hovering) {
        // Black-and-white outline around the pixel under the mouse, visible on any color.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        QPen outer(Qt::black, 0);
        outer.setCosmetic(true);
        painter->setPen(outer);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(QRectF(m_hoverPixel, QSizeF(1, 1)));
        const qreal inset = 1.0 / qMax(1, m_zoom);
        QPen inner(Qt::white, 0);
        inner.setCosmetic(true);
        painter->setPen(inner);
        painter->drawRect(QRectF(m_hoverPixel, QSizeF(1, 1)).adjusted(inset, inset, -inset, -inset));
        painter->restore();
    }
    const QRectF imageRect(QPointF(0, 0), QSizeF(m_imageSize));
    const QRectF area = rect.intersected(imageRect);
    if (area.isEmpty()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);

    // Lines are on pixel boundaries in scene coordinates; width 0 = cosmetic
    // (one device pixel regardless of zoom).
    const int first = qMax(0, qFloor(area.left() / m_gridSpacing) * m_gridSpacing);
    const int lastX = qMin(m_imageSize.width(), qCeil(area.right()));
    const int firstY = qMax(0, qFloor(area.top() / m_gridSpacing) * m_gridSpacing);
    const int lastY = qMin(m_imageSize.height(), qCeil(area.bottom()));

    QColor minorColor = m_gridColor;
    minorColor.setAlpha(m_gridColor.alpha() / 2);
    QPen major(m_gridColor, 0);
    QPen minor(minorColor, 0);
    major.setCosmetic(true);
    minor.setCosmetic(true);

    for (int x = first; x <= lastX; x += m_gridSpacing) {
        painter->setPen(x % kMetatileGridPx == 0 ? major : minor);
        painter->drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
    }
    for (int y = firstY; y <= lastY; y += m_gridSpacing) {
        painter->setPen(y % kMetatileGridPx == 0 ? major : minor);
        painter->drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    }
    painter->restore();
}

void TilesetView::updateHover(const QPoint &viewPos) {
    const QPoint pixel = pixelAtViewPos(viewPos);
    const bool inside = m_pixmapItem
        && pixel.x() >= 0 && pixel.y() >= 0
        && pixel.x() < m_imageSize.width() && pixel.y() < m_imageSize.height();
    if (inside) {
        const bool moved = !m_hovering || pixel != m_hoverPixel;
        m_hovering = true;
        m_hoverPixel = pixel;
        if (moved && m_hoverOutline) viewport()->update();
        emit pixelHovered(pixel);
    } else if (m_hovering) {
        m_hovering = false;
        if (m_hoverOutline) viewport()->update();
        emit hoverLeft();
    }
}
