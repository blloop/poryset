#ifndef FILLTABBAR_H
#define FILLTABBAR_H

#include <QTabBar>

// A tab bar whose tabs always share its full width equally and elide their
// text when space is short, so a narrow panel never clips or scrolls tabs.
// Each tab's full name should also be set as its tooltip.
class FillTabBar : public QTabBar {
    Q_OBJECT

public:
    explicit FillTabBar(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent *event) override;
    QSize tabSizeHint(int index) const override;
    QSize minimumTabSizeHint(int index) const override;

private:
    void applyStyleSheet();

    QColor m_textColor;
    QColor m_disabledTextColor;
};

#endif // FILLTABBAR_H
