#include "ui/librarypicker.h"

#include "ui/filltabbar.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QStackedWidget>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

using namespace poryset;

namespace librarypicker_detail {

struct PickerItem {
    DraftSave::Kind kind = DraftSave::Kind::Metatile;
    QUuid id;
    QImage image;      // 16 px per metatile, single layer
    int widthMetatiles = 1;
    int heightMetatiles = 1;
    QString tooltip;
    QString caption;   // prefabs only
};

// Paints the thumbnails of one tab and handles clicks on them.
class PickerCanvas : public QWidget {
public:
    enum class Mode { Grid, Collage };

    PickerCanvas(Mode mode, QWidget *parent) : QWidget(parent), m_mode(mode) {
        setFocusPolicy(Qt::ClickFocus);
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

    std::function<void(int)> onClicked;    // item index
    std::function<void(int)> onActivated;  // item index (double-click)
    std::function<void()> onEscape;

    void setItems(QVector<PickerItem> items) {
        m_items = std::move(items);
        relayout();
    }
    const QVector<PickerItem> &items() const { return m_items; }

    void setScale(int scale) {
        m_scale = scale;
        relayout();
    }
    void setSelected(DraftSave::Kind kind, const QUuid &id) {
        m_selKind = kind;
        m_selId = id;
        update();
    }
    void setEmptyHint(const QString &hint) {
        m_emptyHint = hint;
        update();
    }
    QRect itemRect(int index) const { return index >= 0 && index < m_rects.size() ? m_rects[index] : QRect(); }
    int indexOf(DraftSave::Kind kind, const QUuid &id) const {
        for (int i = 0; i < m_items.size(); ++i) {
            if (m_items[i].kind == kind && m_items[i].id == id) return i;
        }
        return -1;
    }
    QSize sizeHint() const override { return QSize(100, m_contentHeight); }

protected:
    static constexpr int kMargin = 2;
    static constexpr int kGap = 2;
    static constexpr int kCaptionMinWidth = 160;

    int unit() const { return kMetatileDim * m_scale; }
    bool showCaptions() const { return m_mode == Mode::Collage && width() > kCaptionMinWidth; }

    void relayout() {
        m_rects.clear();
        m_scaledDown.clear();
        const int avail = qMax(unit(), width() - 2 * kMargin);
        int contentHeight = 2 * kMargin;
        if (m_mode == Mode::Grid) {
            // Tight grid: no gaps and no outer margin, as many columns as fit
            // (3 columns of 32 px fill a 100 px panel at 2×).
            const int cell = unit();
            const int cols = qMax(1, width() / cell);
            for (int i = 0; i < m_items.size(); ++i) {
                m_rects.append(QRect((i % cols) * cell, (i / cols) * cell, cell, cell));
                m_scaledDown.append(false);
            }
            const int rows = (m_items.size() + cols - 1) / cols;
            contentHeight = rows * cell;
        } else {
            // Shelf packing at one scale for every prefab; too-wide ones shrink to fit.
            const int captionHeight = showCaptions() ? fontMetrics().height() + 2 : 0;
            int x = kMargin, y = kMargin, rowHeight = 0;
            for (const PickerItem &item : m_items) {
                int w = item.widthMetatiles * unit();
                int h = item.heightMetatiles * unit();
                bool scaled = false;
                if (w > avail) {
                    h = qMax(1, h * avail / w);
                    w = avail;
                    scaled = true;
                }
                if (x > kMargin && x + w > kMargin + avail) {
                    x = kMargin;
                    y += rowHeight + kGap;
                    rowHeight = 0;
                }
                m_rects.append(QRect(x, y, w, h));
                m_scaledDown.append(scaled);
                x += w + kGap;
                rowHeight = qMax(rowHeight, h + captionHeight);
            }
            contentHeight = y + rowHeight + kMargin;
        }
        if (m_items.isEmpty()) {
            contentHeight = 60;
        }
        m_contentHeight = contentHeight;
        setMinimumHeight(contentHeight);
        setMaximumHeight(contentHeight);
        update();
    }

    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        relayout();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Base));
        if (m_items.isEmpty()) {
            p.setPen(palette().color(QPalette::PlaceholderText));
            p.drawText(rect().adjusted(6, 6, -6, -6), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, m_emptyHint);
            return;
        }
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        const bool captions = showCaptions();
        int selected = -1;
        for (int i = 0; i < m_items.size(); ++i) {
            const QRect r = m_rects[i];
            p.drawImage(r, m_items[i].image);
            if (m_scaledDown[i]) {
                // Small corner mark: this prefab was shrunk to fit the panel.
                QPolygon tri;
                tri << QPoint(r.right() - 7, r.bottom()) << QPoint(r.right(), r.bottom()) << QPoint(r.right(), r.bottom() - 7);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, 160));
                p.drawPolygon(tri);
            }
            if (captions) {
                p.setPen(palette().color(QPalette::Text));
                const QRect captionRect(r.left(), r.bottom() + 1, qMax(r.width(), 1), fontMetrics().height());
                p.drawText(captionRect, Qt::AlignLeft | Qt::AlignVCenter,
                           fontMetrics().elidedText(m_items[i].caption, Qt::ElideRight, qMax(r.width(), unit())));
            }
            if (m_items[i].kind == m_selKind && m_items[i].id == m_selId) {
                selected = i;
            }
        }
        if (selected >= 0) {
            // 2 px accent border with a 1 px contrasting inner line.
            const QRect r = m_rects[selected];
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(palette().color(QPalette::Highlight), 2));
            p.drawRect(QRectF(r).adjusted(1, 1, -1, -1));
            p.setPen(QPen(Qt::white, 1));
            p.drawRect(r.adjusted(2, 2, -3, -3));
        }
    }

    int hitTest(const QPoint &pos) const {
        for (int i = 0; i < m_rects.size(); ++i) {
            if (m_rects[i].contains(pos)) return i;
        }
        return -1;
    }

    static QPoint posOf(QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return event->position().toPoint();
#else
        return event->pos();
#endif
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            const int i = hitTest(posOf(event));
            if (i >= 0 && onClicked) onClicked(i);
        }
        QWidget::mousePressEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            const int i = hitTest(posOf(event));
            if (i >= 0 && onActivated) onActivated(i);
        }
    }

    void keyPressEvent(QKeyEvent *event) override {
        if (event->key() == Qt::Key_Escape && onEscape) {
            onEscape();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    bool event(QEvent *e) override {
        if (e->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(e);
            const int i = hitTest(help->pos());
            if (i >= 0) {
                QString tip = m_items[i].tooltip;
                if (m_scaledDown.value(i)) tip += tr("\n(shrunk to fit the panel)");
                QToolTip::showText(help->globalPos(), tip, this, m_rects[i]);
            } else {
                QToolTip::hideText();
                e->ignore();
            }
            return true;
        }
        return QWidget::event(e);
    }

private:
    Mode m_mode;
    QVector<PickerItem> m_items;
    QVector<QRect> m_rects;
    QVector<bool> m_scaledDown;
    int m_scale = LibraryPicker::kDefaultScale;
    int m_contentHeight = 60;
    DraftSave::Kind m_selKind = DraftSave::Kind::Metatile;
    QUuid m_selId;
    QString m_emptyHint;
};

} // namespace librarypicker_detail

using librarypicker_detail::PickerCanvas;
using librarypicker_detail::PickerItem;

// ---------------------------------------------------------------------------

LibraryPicker::LibraryPicker(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    m_tabs = new FillTabBar(this);
    m_tabs->setObjectName(QStringLiteral("tabBar_Library"));
    m_tabs->addTab(tr("Metatiles"));
    m_tabs->addTab(tr("Prefabs"));
    m_tabs->setTabToolTip(0, tr("Metatiles"));
    m_tabs->setTabToolTip(1, tr("Prefabs"));
    m_tabs->updateGeometry();
    layout->addWidget(m_tabs);

    m_stack = new QStackedWidget(this);
    const char *const names[2] = { "scrollArea_Metatiles", "scrollArea_Prefabs" };
    for (int i = 0; i < 2; ++i) {
        m_scrollAreas[i] = new QScrollArea(m_stack);
        m_scrollAreas[i]->setObjectName(QLatin1String(names[i]));
        m_scrollAreas[i]->setWidgetResizable(true);
        m_scrollAreas[i]->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scrollAreas[i]->setFrameShape(QFrame::NoFrame);
        m_scrollAreas[i]->setBackgroundRole(QPalette::Base); // fill below the thumbnails too
        m_canvases[i] = new PickerCanvas(i == 0 ? PickerCanvas::Mode::Grid : PickerCanvas::Mode::Collage, m_scrollAreas[i]);
        m_canvases[i]->setObjectName(QLatin1String(i == 0 ? "canvas_Metatiles" : "canvas_Prefabs"));
        m_scrollAreas[i]->setWidget(m_canvases[i]);
        m_stack->addWidget(m_scrollAreas[i]);

        PickerCanvas *canvas = m_canvases[i];
        canvas->onClicked = [this, canvas](int index) {
            const PickerItem &item = canvas->items().at(index);
            applySelection(item.kind, item.id, true);
        };
        canvas->onActivated = [this, canvas](int index) {
            const PickerItem &item = canvas->items().at(index);
            applySelection(item.kind, item.id, true);
            emit itemActivated(item.kind, item.id);
        };
        canvas->onEscape = [this] { clearSelection(); };
    }
    layout->addWidget(m_stack, 1);

    // Thumbnail size, shared by both tabs.
    auto *scaleRow = new QHBoxLayout();
    scaleRow->setSpacing(2);
    m_scaleDown = new QToolButton(this);
    m_scaleDown->setObjectName(QStringLiteral("toolButton_ScaleDown"));
    m_scaleDown->setText(QStringLiteral("−"));
    m_scaleDown->setToolTip(tr("Smaller thumbnails"));
    m_scaleLabel = new QLabel(this);
    m_scaleLabel->setObjectName(QStringLiteral("label_Scale"));
    m_scaleLabel->setAlignment(Qt::AlignCenter);
    m_scaleUp = new QToolButton(this);
    m_scaleUp->setObjectName(QStringLiteral("toolButton_ScaleUp"));
    m_scaleUp->setText(QStringLiteral("+"));
    m_scaleUp->setToolTip(tr("Bigger thumbnails"));
    scaleRow->addWidget(m_scaleDown);
    scaleRow->addWidget(m_scaleLabel, 1);
    scaleRow->addWidget(m_scaleUp);
    layout->addLayout(scaleRow);

    connect(m_tabs, &QTabBar::currentChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_scaleDown, &QToolButton::clicked, this, [this] { setScale(m_scale - 1); });
    connect(m_scaleUp, &QToolButton::clicked, this, [this] { setScale(m_scale + 1); });

    setEmptyHint(tr("Nothing here yet."));
    setScale(kDefaultScale);
}

QRect LibraryPicker::itemRect(DraftSave::Kind kind, const QUuid &id) const {
    const PickerCanvas *canvas = m_canvases[kind == DraftSave::Kind::Metatile ? 0 : 1];
    return canvas->itemRect(canvas->indexOf(kind, id));
}

void LibraryPicker::setLibrary(Library *library) {
    if (m_library) {
        disconnect(m_library, nullptr, this, nullptr);
    }
    m_library = library;
    if (m_library) {
        connect(m_library, &Library::changed, this, &LibraryPicker::rebuild);
    }
    rebuild();
}

void LibraryPicker::setTransparentDisplay(TransparentDisplay display) {
    if (m_display == display) return;
    m_display = display;
    rebuild();
}

void LibraryPicker::setEmptyHint(const QString &hint) {
    for (PickerCanvas *canvas : m_canvases) {
        canvas->setEmptyHint(hint);
    }
}

void LibraryPicker::setScale(int scale) {
    m_scale = qBound(kMinScale, scale, kMaxScale);
    for (PickerCanvas *canvas : m_canvases) {
        canvas->setScale(m_scale);
    }
    m_scaleLabel->setText(QStringLiteral("%1×").arg(m_scale));
    m_scaleDown->setEnabled(m_scale > kMinScale);
    m_scaleUp->setEnabled(m_scale < kMaxScale);
}

int LibraryPicker::currentTab() const {
    return m_tabs->currentIndex();
}

void LibraryPicker::setCurrentTab(int index) {
    m_tabs->setCurrentIndex(index);
}

void LibraryPicker::setSelection(DraftSave::Kind kind, const QUuid &id) {
    applySelection(kind, id, true);
    if (!id.isNull()) {
        setCurrentTab(kind == DraftSave::Kind::Metatile ? 0 : 1);
        PickerCanvas *canvas = m_canvases[kind == DraftSave::Kind::Metatile ? 0 : 1];
        const QRect r = canvas->itemRect(canvas->indexOf(kind, id));
        if (r.isValid()) {
            m_scrollAreas[kind == DraftSave::Kind::Metatile ? 0 : 1]->ensureVisible(r.center().x(), r.center().y(), r.width() / 2 + 4, r.height() / 2 + 4);
        }
    }
}

void LibraryPicker::clearSelection() {
    applySelection(m_selKind, QUuid(), true);
}

void LibraryPicker::applySelection(DraftSave::Kind kind, const QUuid &id, bool notify) {
    const bool changed = id != m_selId || (!id.isNull() && kind != m_selKind);
    m_selKind = kind;
    m_selId = id;
    for (PickerCanvas *canvas : m_canvases) {
        canvas->setSelected(kind, id);
    }
    if (changed && notify) {
        emit selectionChanged(kind, id);
    }
}

void LibraryPicker::rebuild() {
    QVector<PickerItem> metatiles, prefabs;
    if (m_library) {
        // Metatiles, newest first. Library order is creation order, so reversing it first
        // keeps later entries first when two have the same timestamp (saved in the same second).
        QVector<const LibraryMetatile *> ordered;
        for (const LibraryMetatile &m : m_library->metatiles()) ordered.append(&m);
        std::reverse(ordered.begin(), ordered.end());
        std::stable_sort(ordered.begin(), ordered.end(), [](const LibraryMetatile *a, const LibraryMetatile *b) {
            return a->created > b->created;
        });
        for (const LibraryMetatile *m : ordered) {
            LayerGrid grid(1, 1);
            grid.block(0, 0) = m->pixels;
            PickerItem item;
            item.kind = DraftSave::Kind::Metatile;
            item.id = m->id;
            item.image = poryset::render(grid, m_display);
            QStringList users;
            for (const QUuid &u : m_library->prefabsUsingMetatile(m->id)) {
                if (const LibraryPrefab *p = m_library->prefab(u)) users << p->name;
            }
            QStringList lines;
            lines << tr("Metatile %1").arg(m->id.toString(QUuid::WithoutBraces).left(8));
            if (!users.isEmpty()) lines << tr("Used by: %1").arg(users.join(QStringLiteral(", ")));
            if (m->standalone || users.isEmpty()) lines << tr("Standalone");
            item.tooltip = lines.join(QLatin1Char('\n'));
            metatiles.append(item);
        }
        for (const LibraryPrefab &p : m_library->prefabs()) {
            PickerItem item;
            item.kind = DraftSave::Kind::Prefab;
            item.id = p.id;
            item.image = poryset::render(m_library->prefabGrid(p), m_display);
            item.widthMetatiles = p.width;
            item.heightMetatiles = p.height;
            item.caption = p.name;
            item.tooltip = tr("%1 — %2×%3").arg(p.name).arg(p.width).arg(p.height);
            prefabs.append(item);
        }
    }
    m_canvases[0]->setItems(metatiles);
    m_canvases[1]->setItems(prefabs);

    // Drop the selection if its item is gone.
    if (!m_selId.isNull()) {
        const bool exists = m_selKind == DraftSave::Kind::Metatile
            ? (m_library && m_library->metatile(m_selId))
            : (m_library && m_library->prefab(m_selId));
        if (!exists) {
            applySelection(m_selKind, QUuid(), true);
        }
    }
}
