#include "ui/gbacolorpicker.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include <functional>

using namespace poryset;

namespace gbacolorpicker_detail {

// Paints a GbaColor; transparent shows a checkerboard with a "T" badge.
void paintColor(QPainter &p, const QRect &r, GbaColor color, bool badge) {
    if (!color.isTransparent()) {
        p.fillRect(r, QColor(color.toRgb()));
    } else {
        const int cell = qMax(3, qMin(r.width(), r.height()) / 6);
        for (int y = r.top(); y <= r.bottom(); y += cell) {
            for (int x = r.left(); x <= r.right(); x += cell) {
                const bool light = (((x - r.left()) / cell) + ((y - r.top()) / cell)) % 2 == 0;
                p.fillRect(QRect(x, y, cell, cell).intersected(r), light ? QColor(220, 220, 220) : QColor(160, 160, 160));
            }
        }
        if (badge) {
            const int d = qMin(22, qMin(r.width(), r.height()) - 4);
            const QRect badgeRect(r.right() - d - 2, r.top() + 2, d, d);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(color.toRgb()));
            p.drawEllipse(badgeRect);
            QFont f = p.font();
            f.setBold(true);
            f.setPixelSize(qMax(8, d * 2 / 3));
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(badgeRect, Qt::AlignCenter, QStringLiteral("T"));
            p.setRenderHint(QPainter::Antialiasing, false);
        }
    }
    p.setPen(QColor(0, 0, 0, 90));
    p.setBrush(Qt::NoBrush);
    p.drawRect(r.adjusted(0, 0, -1, -1));
}

class Swatch : public QWidget {
public:
    explicit Swatch(QWidget *parent) : QWidget(parent) {
        setMinimumHeight(40);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void setColor(GbaColor c) { m_color = c; update(); }
    QSize sizeHint() const override { return QSize(100, 44); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        paintColor(p, rect(), m_color, true);
    }

private:
    GbaColor m_color;
};

class RecentRow : public QWidget {
public:
    explicit RecentRow(QWidget *parent) : QWidget(parent) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
    }
    std::function<void(GbaColor)> onPicked;

    void setColors(const QVector<GbaColor> &colors) {
        m_colors = colors;
        update();
    }
    QSize sizeHint() const override { return QSize(100, 16); }
    QSize minimumSizeHint() const override { return QSize(40, 12); }

protected:
    QRect slotRect(int i) const {
        const int slot = width() / GbaColorPicker::kMaxRecent;
        return QRect(i * slot, 0, slot - 2, qMin(height(), slot - 2));
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        for (int i = 0; i < GbaColorPicker::kMaxRecent; ++i) {
            const QRect r = slotRect(i);
            if (i < m_colors.size()) {
                paintColor(p, r, m_colors[i], false);
            } else {
                QPen pen(QColor(0, 0, 0, 60));
                pen.setStyle(Qt::DotLine);
                p.setPen(pen);
                p.drawRect(r.adjusted(0, 0, -1, -1));
            }
        }
    }
    void mousePressEvent(QMouseEvent *event) override {
        for (int i = 0; i < m_colors.size(); ++i) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const QPoint pos = event->position().toPoint();
#else
            const QPoint pos = event->pos();
#endif
            if (slotRect(i).contains(pos)) {
                if (onPicked) onPicked(m_colors[i]);
                return;
            }
        }
    }
    bool event(QEvent *e) override {
        if (e->type() == QEvent::ToolTip) {
            setToolTip(m_colors.isEmpty() ? tr("Colors you paint with will appear here.")
                                          : tr("Recently used colors. Click one to pick it."));
        }
        return QWidget::event(e);
    }

private:
    QVector<GbaColor> m_colors;
};

} // namespace gbacolorpicker_detail

using gbacolorpicker_detail::RecentRow;
using gbacolorpicker_detail::Swatch;

// ---------------------------------------------------------------------------

GbaColorPicker::GbaColorPicker(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    m_swatch = new Swatch(this);
    m_swatch->setObjectName(QStringLiteral("swatch"));
    layout->addWidget(m_swatch);

    m_description = new QLabel(this);
    m_description->setObjectName(QStringLiteral("label_ColorDescription"));
    m_description->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_description);

    m_transparentButton = new QPushButton(tr("Transparent"), this);
    m_transparentButton->setObjectName(QStringLiteral("pushButton_Transparent"));
    m_transparentButton->setCheckable(true);
    m_transparentButton->setToolTip(tr("Use the transparency color, rgb(248,0,248)"));
    layout->addWidget(m_transparentButton);

    // R, G, B rows: label, slider (5-bit steps), spin box.
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(4);
    const char *const names[3] = { "R", "G", "B" };
    const char *const objectSuffix[3] = { "R", "G", "B" };
    for (int i = 0; i < 3; ++i) {
        grid->addWidget(new QLabel(QLatin1String(names[i]), this), i, 0);

        m_sliders[i] = new QSlider(Qt::Horizontal, this);
        m_sliders[i]->setObjectName(QStringLiteral("slider_%1").arg(QLatin1String(objectSuffix[i])));
        m_sliders[i]->setRange(0, 31); // 5-bit units: each step is 8 in 8-bit terms
        m_sliders[i]->setMinimumWidth(30);
        grid->addWidget(m_sliders[i], i, 1);

        m_spins[i] = new QSpinBox(this);
        m_spins[i]->setObjectName(QStringLiteral("spinBox_%1").arg(QLatin1String(objectSuffix[i])));
        m_spins[i]->setKeyboardTracking(false); // only report once typing is finished
        m_spins[i]->setCorrectionMode(QAbstractSpinBox::CorrectToNearestValue);
        m_spins[i]->setAlignment(Qt::AlignRight);
        // Size the box for three digits (0-255) and keep that width in 5-bit mode too,
        // so switching modes never resizes the boxes or shifts the sliders.
        m_spins[i]->setRange(0, 255);
        m_spins[i]->setFixedWidth(m_spins[i]->sizeHint().width());
        grid->addWidget(m_spins[i], i, 2);

        const int channel = i;
        connect(m_sliders[i], &QSlider::valueChanged, this, [this, channel](int v5) {
            channelEdited(channel, v5 << 3);
        });
        connect(m_spins[i], QOverload<int>::of(&QSpinBox::valueChanged), this, [this, channel](int v) {
            channelEdited(channel, m_fiveBit ? (v << 3) : v);
        });
    }
    grid->setColumnStretch(1, 1);
    layout->addLayout(grid);

    m_fiveBitBox = new QCheckBox(tr("5-bit values"), this);
    m_fiveBitBox->setObjectName(QStringLiteral("checkBox_FiveBit"));
    m_fiveBitBox->setToolTip(tr("Show channels as GBA 5-bit values (0-31) instead of 8-bit (0-248)"));
    layout->addWidget(m_fiveBitBox);

    // Hex and More… get a row each so both stay readable in a narrow (~120 px) pane.
    m_hex = new QLineEdit(this);
    m_hex->setObjectName(QStringLiteral("lineEdit_Hex"));
    m_hex->setMaxLength(7);
    m_hex->setToolTip(tr("Hex color. Values are rounded down to 15-bit colors."));
    layout->addWidget(m_hex);
    m_moreButton = new QPushButton(tr("More Colors…"), this);
    m_moreButton->setObjectName(QStringLiteral("pushButton_MoreColors"));
    m_moreButton->setToolTip(tr("Pick from the system color dialog. The result is rounded down to a 15-bit color."));
    layout->addWidget(m_moreButton);

    auto *recentLabel = new QLabel(tr("Recent"), this);
    layout->addWidget(recentLabel);
    m_recentRow = new RecentRow(this);
    m_recentRow->setObjectName(QStringLiteral("recentRow"));
    m_recentRow->onPicked = [this](GbaColor c) { applyColor(c); };
    layout->addWidget(m_recentRow);

    layout->addStretch(1);

    connect(m_transparentButton, &QPushButton::clicked, this, [this](bool) {
        applyColor(GbaColor::transparent()); // also keeps the button pressed if it was already
    });
    connect(m_fiveBitBox, &QCheckBox::toggled, this, &GbaColorPicker::setShowsFiveBit);
    connect(m_hex, &QLineEdit::editingFinished, this, &GbaColorPicker::commitHex);
    connect(m_moreButton, &QPushButton::clicked, this, &GbaColorPicker::openColorDialog);

    setShowsFiveBit(false);
}

void GbaColorPicker::setColor(GbaColor color) {
    applyColor(color);
}

void GbaColorPicker::applyColor(GbaColor color) {
    const bool changed = color != m_color;
    m_color = color;
    syncControls(); // even when unchanged, so e.g. a typed 67 is shown as 64
    if (changed) {
        emit colorChanged(m_color);
    }
}

void GbaColorPicker::channelEdited(int channel, int value8) {
    int rgb[3] = { m_color.r8(), m_color.g8(), m_color.b8() };
    rgb[channel] = value8;
    applyColor(GbaColor::fromRgb8(rgb[0], rgb[1], rgb[2]));
}

void GbaColorPicker::commitHex() {
    const std::optional<GbaColor> parsed = GbaColor::fromHex(m_hex->text());
    if (parsed) {
        applyColor(*parsed);
    } else {
        syncControls(); // invalid text: show the current color again
    }
}

void GbaColorPicker::acceptDialogColor(const QColor &color) {
    if (color.isValid()) {
        applyColor(GbaColor::fromRgb8(color.red(), color.green(), color.blue()));
    }
}

void GbaColorPicker::openColorDialog() {
    const QColor chosen = QColorDialog::getColor(QColor(m_color.toRgb()), this, tr("Choose a Color"));
    acceptDialogColor(chosen);
}

void GbaColorPicker::noteUsed(GbaColor color) {
    m_recent.removeAll(color);
    m_recent.prepend(color);
    while (m_recent.size() > kMaxRecent) {
        m_recent.removeLast();
    }
    m_recentRow->setColors(m_recent);
}

void GbaColorPicker::setShowsFiveBit(bool fiveBit) {
    m_fiveBit = fiveBit;
    for (QSpinBox *spin : m_spins) {
        const QSignalBlocker blocker(spin);
        if (fiveBit) {
            spin->setRange(0, 31);
            spin->setSingleStep(1);
        } else {
            // Accept the full 0-255 range so typing e.g. "255" isn't cut off at "25";
            // the value is rounded down to a multiple of 8 when editing finishes.
            spin->setRange(0, 255);
            spin->setSingleStep(8);
        }
    }
    {
        const QSignalBlocker blocker(m_fiveBitBox);
        m_fiveBitBox->setChecked(fiveBit);
    }
    syncControls();
}

void GbaColorPicker::syncControls() {
    const int v8[3] = { m_color.r8(), m_color.g8(), m_color.b8() };
    const int v5[3] = { m_color.r5(), m_color.g5(), m_color.b5() };
    for (int i = 0; i < 3; ++i) {
        const QSignalBlocker b1(m_sliders[i]), b2(m_spins[i]);
        m_sliders[i]->setValue(v5[i]);
        m_spins[i]->setValue(m_fiveBit ? v5[i] : v8[i]);
    }
    {
        const QSignalBlocker blocker(m_hex);
        m_hex->setText(m_color.toHex());
    }
    {
        const QSignalBlocker blocker(m_transparentButton);
        m_transparentButton->setChecked(m_color.isTransparent());
    }
    m_swatch->setColor(m_color);
    m_description->setText(m_color.isTransparent()
        ? tr("Transparent")
        : QStringLiteral("%1, %2, %3").arg(m_color.r8()).arg(m_color.g8()).arg(m_color.b8()));
}
