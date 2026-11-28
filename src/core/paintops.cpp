#include "core/paintops.h"

#include <cstdlib>

namespace poryset {

QVector<QPoint> linePixels(QPoint a, QPoint b) {
    QVector<QPoint> points;
    int x0 = a.x(), y0 = a.y();
    const int x1 = b.x(), y1 = b.y();
    const int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    const int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    points.reserve(qMax(dx, -dy) + 1);
    for (;;) {
        points.append(QPoint(x0, y0));
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    return points;
}

} // namespace poryset
