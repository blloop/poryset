#ifndef PAINTOPS_H
#define PAINTOPS_H

#include <QPoint>
#include <QVector>

namespace poryset {

// Every pixel on the straight line from a to b (Bresenham), including both
// ends, in order from a to b. Used so fast mouse drags paint without gaps.
QVector<QPoint> linePixels(QPoint a, QPoint b);

} // namespace poryset

#endif // PAINTOPS_H
