#ifndef GBACOLORPICKER_H
#define GBACOLORPICKER_H

#include "core/gbacolor.h"

#include <QVector>
#include <QWidget>

class QCheckBox;
class QColor;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;

namespace gbacolorpicker_detail {
class Swatch;
class RecentRow;
}

// A color picker that can only hold a valid 15-bit GBA color.
//
// Every way of entering a color (sliders, spin boxes, hex text, the system
// color dialog, recent swatches) goes through GbaColor, so channels are always
// rounded down to multiples of 8. rgb(248,0,248) is the transparency color.
class GbaColorPicker : public QWidget {
    Q_OBJECT

public:
    static constexpr int kMaxRecent = 8;

    explicit GbaColorPicker(QWidget *parent = nullptr);

    poryset::GbaColor color() const { return m_color; }
    void setColor(poryset::GbaColor color);

    // Records a color that was painted with, for the Recent row (newest first,
    // no duplicates, at most kMaxRecent).
    void noteUsed(poryset::GbaColor color);
    QVector<poryset::GbaColor> recentColors() const { return m_recent; }

    bool showsFiveBit() const { return m_fiveBit; }
    void setShowsFiveBit(bool fiveBit);

    // Takes a color from the system color dialog, rounding it down.
    void acceptDialogColor(const QColor &color);

signals:
    // Emitted only when the color actually changes.
    void colorChanged(poryset::GbaColor color);

private:
    void applyColor(poryset::GbaColor color); // always re-syncs the controls
    void syncControls();
    void channelEdited(int channel, int value8);
    void commitHex();
    void openColorDialog();

    poryset::GbaColor m_color = poryset::GbaColor::fromRgb8(0, 0, 0);
    QVector<poryset::GbaColor> m_recent;
    bool m_fiveBit = false;

    gbacolorpicker_detail::Swatch *m_swatch;
    QLabel *m_description;
    QPushButton *m_transparentButton;
    QSlider *m_sliders[3];
    QSpinBox *m_spins[3];
    QCheckBox *m_fiveBitBox;
    QLineEdit *m_hex;
    QPushButton *m_moreButton;
    gbacolorpicker_detail::RecentRow *m_recentRow;
};

#endif // GBACOLORPICKER_H
