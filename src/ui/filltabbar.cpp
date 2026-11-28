#include "ui/filltabbar.h"

#include <QApplication>
#include <QEvent>

FillTabBar::FillTabBar(QWidget *parent) : QTabBar(parent) {
    setExpanding(true);
    setElideMode(Qt::ElideRight);
    setUsesScrollButtons(false);
    setDocumentMode(true);
    setDrawBase(true);
    applyStyleSheet();
    // Take whatever width the layout gives; never ask for more.
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
}

void FillTabBar::applyStyleSheet() {
    // A style sheet tab loses the native text color (black even in dark mode), so
    // use the app palette's, like other text. It's read here rather than with
    // palette() in the sheet, which is resolved once and misses later theme changes.
    const QPalette pal = QApplication::palette(this);
    const QColor text = pal.color(QPalette::Active, QPalette::WindowText);
    const QColor disabled = pal.color(QPalette::Disabled, QPalette::WindowText);
    if (text == m_textColor && disabled == m_disabledTextColor) return;
    m_textColor = text;
    m_disabledTextColor = disabled;
    // Native tab styles pad so much that ~46 px tabs (a 100 px panel) show only "…".
    // Tighter padding keeps the labels readable at that width.
    setStyleSheet(QStringLiteral("QTabBar::tab { padding: 4px 3px; min-width: 0px; color: %1; }"
                                 "QTabBar::tab:disabled { color: %2; }")
                      .arg(text.name(QColor::HexArgb), disabled.name(QColor::HexArgb)));
}

void FillTabBar::changeEvent(QEvent *event) {
    QTabBar::changeEvent(event);
    // Light/dark switches arrive as an application palette change.
    if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::PaletteChange) {
        applyStyleSheet();
    }
}

QSize FillTabBar::tabSizeHint(int index) const {
    QSize hint = QTabBar::tabSizeHint(index);
    const int n = count();
    if (n > 0) {
        // Give the last tab the remainder so the tabs exactly fill the bar.
        const int base = width() / n;
        hint.setWidth(index == n - 1 ? width() - base * (n - 1) : base);
    }
    return hint;
}

QSize FillTabBar::minimumTabSizeHint(int index) const {
    return tabSizeHint(index);
}

QSize FillTabBar::sizeHint() const {
    QSize hint = QTabBar::sizeHint();
    hint.setWidth(0);
    return hint;
}

QSize FillTabBar::minimumSizeHint() const {
    QSize hint = QTabBar::minimumSizeHint();
    hint.setWidth(0);
    return hint;
}
