#include "ui/newtilesetdialog.h"
#include "ui_newtilesetdialog.h"

#include "core/tilesetscaffold.h"

#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>

using namespace poryset;

NewTilesetDialog::NewTilesetDialog(QWidget *parent)
    : QDialog(parent),
      ui(new Ui::NewTilesetDialog) {
    ui->setupUi(this);

    ui->lineEdit_Name->setMaxLength(kMaxNameLength);
    ui->lineEdit_Location->setText(QDir::toNativeSeparators(defaultTilesetsRoot()));

    ui->spinBox_Height->setRange(kMinHeightPx, kMaxHeightPx);
    ui->spinBox_Height->setSingleStep(kHeightStepPx);
    ui->spinBox_Height->setValue(kDefaultHeightPx);
    // Only report a value once typing is finished, so it can be snapped to a multiple of 64.
    ui->spinBox_Height->setKeyboardTracking(false);

    ui->label_Warning->setText(QStringLiteral(
        "Taller than %1 px (%2 metatiles), the usual limit for an Emerald primary or secondary tileset.")
        .arg(kHeightWarningPx).arg(metatileCountForHeight(kHeightWarningPx)));

    connect(ui->pushButton_Browse, &QPushButton::clicked, this, &NewTilesetDialog::browseForLocation);
    connect(ui->lineEdit_Name, &QLineEdit::textChanged, this, &NewTilesetDialog::updateState);
    connect(ui->lineEdit_Location, &QLineEdit::textChanged, this, &NewTilesetDialog::updateState);
    connect(ui->spinBox_Height, QOverload<int>::of(&QSpinBox::valueChanged), this, &NewTilesetDialog::snapHeight);

    updateState();
    ui->lineEdit_Name->setFocus();
}

NewTilesetDialog::~NewTilesetDialog() {
    delete ui;
}

QString NewTilesetDialog::name() const {
    return ui->lineEdit_Name->text();
}

QString NewTilesetDialog::location() const {
    return QDir::fromNativeSeparators(ui->lineEdit_Location->text().trimmed());
}

int NewTilesetDialog::heightPx() const {
    return ui->spinBox_Height->value();
}

void NewTilesetDialog::browseForLocation() {
    QString start = location();
    if (start.isEmpty() || !QDir(start).exists()) {
        start = QDir::homePath();
    }
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose Tileset Location"), start);
    if (!dir.isEmpty()) {
        ui->lineEdit_Location->setText(QDir::toNativeSeparators(dir));
    }
}

void NewTilesetDialog::snapHeight(int value) {
    // Round a typed value to the nearest multiple of 64 within range.
    int snapped = ((value + kHeightStepPx / 2) / kHeightStepPx) * kHeightStepPx;
    snapped = qBound(kMinHeightPx, snapped, kMaxHeightPx);
    if (snapped != value) {
        ui->spinBox_Height->setValue(snapped); // re-enters with a valid value
        return;
    }
    updateState();
}

void NewTilesetDialog::updateState() {
    const int height = heightPx();
    ui->label_SizeInfo->setText(QStringLiteral("%1 × %2 px — %3 metatiles")
        .arg(kTilesetWidthPx).arg(height).arg(metatileCountForHeight(height)));
    ui->label_Warning->setVisible(!m_saveAs && height > kHeightWarningPx);

    QString problem;
    if (name().isEmpty()) {
        problem = tr("Enter a name.");
    } else if (!isValidTilesetName(name())) {
        problem = tr("The name may only use letters, digits, '_' and '-'.");
    } else if (location().isEmpty()) {
        problem = tr("Choose a location.");
    } else if (!isValidTilesetHeight(height)) {
        problem = tr("The height must be a multiple of %1 px.").arg(kHeightStepPx);
    }

    ui->label_Validation->setText(problem);
    ui->label_Validation->setVisible(!problem.isEmpty());

    const QString folder = problem.isEmpty()
        ? QDir::toNativeSeparators(QDir(location()).filePath(name()))
        : QString();
    ui->label_TargetPath->setText(folder.isEmpty() ? QString()
                                  : (m_saveAs ? tr("Will save to: %1") : tr("Will create: %1")).arg(folder));

    ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty());
}

void NewTilesetDialog::setLocation(const QString &folder) {
    if (!folder.isEmpty()) {
        ui->lineEdit_Location->setText(QDir::toNativeSeparators(folder));
    }
}

void NewTilesetDialog::setHeight(int heightPx) {
    if (isValidTilesetHeight(heightPx)) {
        ui->spinBox_Height->setValue(heightPx);
    }
}

void NewTilesetDialog::setSaveAsMode(bool saveAs) {
    m_saveAs = saveAs;
    setWindowTitle(saveAs ? tr("Save Tileset As") : tr("New Tileset"));
    for (QWidget *w : { static_cast<QWidget *>(ui->label_Height), static_cast<QWidget *>(ui->spinBox_Height),
                        static_cast<QWidget *>(ui->label_SizeInfo), static_cast<QWidget *>(ui->label_Warning) }) {
        w->setVisible(!saveAs);
    }
    ui->buttonBox->button(QDialogButtonBox::Ok)->setText(saveAs ? tr("Save") : tr("OK"));
    updateState();
}

void NewTilesetDialog::accept() {
    if (m_saveAs) {
        const QString problem = checkTilesetTarget(location(), name());
        if (!problem.isEmpty()) {
            QMessageBox::critical(this, tr("Can't Save Here"), problem);
            return;
        }
        m_createdFolderPath = QDir(QDir::cleanPath(QDir(location()).absolutePath())).filePath(name());
        QDialog::accept();
        return;
    }
    const ScaffoldResult result = createBlankTileset(location(), name(), heightPx());
    if (!result.ok) {
        QMessageBox::critical(this, tr("Could Not Create Tileset"), result.error);
        return; // keep the dialog open so the user can fix the input
    }
    m_createdFolderPath = result.folderPath;
    QDialog::accept();
}
