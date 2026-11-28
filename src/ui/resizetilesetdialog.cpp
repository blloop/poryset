#include "ui/resizetilesetdialog.h"

#include "core/tilesetscaffold.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

using namespace poryset;

ResizeTilesetDialog::ResizeTilesetDialog(int currentHeightPx, QWidget *parent)
    : QDialog(parent),
      m_currentHeight(currentHeightPx) {
    setWindowTitle(tr("Resize Tileset"));
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();
    form->addRow(tr("Current height"), new QLabel(tr("%1 px").arg(currentHeightPx), this));
    m_spin = new QSpinBox(this);
    m_spin->setObjectName(QStringLiteral("spinBox_Height"));
    m_spin->setRange(kMinHeightPx, kMaxHeightPx);
    m_spin->setSingleStep(kHeightStepPx);
    m_spin->setSuffix(tr(" px"));
    m_spin->setValue(currentHeightPx);
    m_spin->setKeyboardTracking(false);
    form->addRow(tr("New height"), m_spin);
    m_info = new QLabel(this);
    form->addRow(QString(), m_info);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_spin, QOverload<int>::of(&QSpinBox::valueChanged), this, &ResizeTilesetDialog::snap);
    updateInfo();
}

int ResizeTilesetDialog::heightPx() const {
    return m_spin->value();
}

void ResizeTilesetDialog::snap(int value) {
    int snapped = ((value + kHeightStepPx / 2) / kHeightStepPx) * kHeightStepPx;
    snapped = qBound(kMinHeightPx, snapped, kMaxHeightPx);
    if (snapped != value) {
        m_spin->setValue(snapped);
        return;
    }
    updateInfo();
}

void ResizeTilesetDialog::updateInfo() {
    const int h = heightPx();
    QString text = tr("128 × %1 px — %2 metatiles").arg(h).arg(metatileCountForHeight(h));
    if (h < m_currentHeight) {
        text += tr("\nRows below %1 px will be removed (Undo brings them back).").arg(h);
    }
    m_info->setText(text);
}
