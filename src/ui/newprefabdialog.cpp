#include "ui/newprefabdialog.h"
#include "ui_newprefabdialog.h"

#include "core/library.h"

#include <QPushButton>

using namespace poryset;

NewPrefabDialog::NewPrefabDialog(const Library *library, QWidget *parent)
    : QDialog(parent),
      ui(new Ui::NewPrefabDialog),
      m_library(library) {
    ui->setupUi(this);
    ui->lineEdit_Name->setMaxLength(kPrefabMaxNameLength);
    ui->spinBox_Width->setRange(1, kPrefabMaxWidth);
    ui->spinBox_Height->setRange(1, kPrefabMaxHeight);
    ui->spinBox_Width->setValue(2);
    ui->spinBox_Height->setValue(2);

    connect(ui->lineEdit_Name, &QLineEdit::textChanged, this, &NewPrefabDialog::updateState);
    connect(ui->spinBox_Width, QOverload<int>::of(&QSpinBox::valueChanged), this, &NewPrefabDialog::updateState);
    connect(ui->spinBox_Height, QOverload<int>::of(&QSpinBox::valueChanged), this, &NewPrefabDialog::updateState);
    updateState();
    ui->lineEdit_Name->setFocus();
}

NewPrefabDialog::~NewPrefabDialog() {
    delete ui;
}

QString NewPrefabDialog::name() const {
    return isMetatile() ? QString() : ui->lineEdit_Name->text().trimmed();
}

int NewPrefabDialog::widthMetatiles() const {
    return ui->spinBox_Width->value();
}

int NewPrefabDialog::heightMetatiles() const {
    return ui->spinBox_Height->value();
}

bool NewPrefabDialog::isMetatile() const {
    return widthMetatiles() == 1 && heightMetatiles() == 1;
}

void NewPrefabDialog::updateState() {
    const int w = widthMetatiles(), h = heightMetatiles();
    const bool metatile = isMetatile();

    setWindowTitle(metatile ? tr("New Metatile") : tr("New Prefab"));
    ui->label_Kind->setText(metatile
        ? tr("<b>New metatile</b> — a single 16×16 metatile. Metatiles don't have names.")
        : tr("<b>New prefab</b> — a group of metatiles placed together."));
    ui->lineEdit_Name->setEnabled(!metatile);
    ui->label_SizeInfo->setText(tr("%1 × %2 metatiles — %3 × %4 px")
        .arg(w).arg(h).arg(w * kMetatileDim).arg(h * kMetatileDim));

    QString problem;
    if (!metatile && m_library) {
        problem = m_library->validatePrefabName(ui->lineEdit_Name->text());
    }
    ui->label_Validation->setText(problem);
    ui->label_Validation->setVisible(!problem.isEmpty());
    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty());
}
