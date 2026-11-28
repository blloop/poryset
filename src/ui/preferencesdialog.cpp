#include "ui/preferencesdialog.h"

#include "core/tilesetscaffold.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

using namespace poryset;

namespace {
QComboBox *zoomCombo(QWidget *parent, const QString &objectName) {
    auto *combo = new QComboBox(parent);
    combo->setObjectName(objectName);
    for (int z = 1; z <= 16; ++z) {
        combo->addItem(QStringLiteral("%1%").arg(z * 100), z);
    }
    return combo;
}
}

PreferencesDialog::PreferencesDialog(const Preferences &current, QWidget *parent) : QDialog(parent) {
    setWindowTitle(tr("Preferences"));
    auto *layout = new QVBoxLayout(this);
    auto *form = new QFormLayout();

    // New and Save As
    auto *locationRow = new QHBoxLayout();
    m_location = new QLineEdit(this);
    m_location->setObjectName(QStringLiteral("lineEdit_TilesetsRoot"));
    m_location->setMinimumWidth(320); // room for a typical path
    auto *browse = new QPushButton(tr("Browse…"), this);
    browse->setAutoDefault(false);
    locationRow->addWidget(m_location, 1);
    locationRow->addWidget(browse);
    form->addRow(tr("Tilesets folder"), locationRow);

    m_height = new QSpinBox(this);
    m_height->setObjectName(QStringLiteral("spinBox_DefaultHeight"));
    m_height->setRange(kMinHeightPx, kMaxHeightPx);
    m_height->setSingleStep(kHeightStepPx);
    m_height->setSuffix(tr(" px"));
    m_height->setKeyboardTracking(false);
    form->addRow(tr("New tileset height"), m_height);

    // Canvases
    m_zoom = zoomCombo(this, QStringLiteral("comboBox_DefaultZoom"));
    form->addRow(tr("Tileset zoom"), m_zoom);
    m_editorZoom = zoomCombo(this, QStringLiteral("comboBox_EditorZoom"));
    form->addRow(tr("Prefab Editor zoom"), m_editorZoom);

    m_grid = new QComboBox(this);
    m_grid->setObjectName(QStringLiteral("comboBox_GridMode"));
    m_grid->addItem(tr("16×16"), 16);
    m_grid->addItem(tr("8×8"), 8);
    form->addRow(tr("Grid"), m_grid);

    m_gridColor = new QPushButton(this);
    m_gridColor->setObjectName(QStringLiteral("pushButton_GridColor"));
    m_gridColor->setAutoDefault(false);
    form->addRow(tr("Grid color"), m_gridColor);

    m_display = new QComboBox(this);
    m_display->setObjectName(QStringLiteral("comboBox_TransparentDisplay"));
    m_display->addItem(tr("Magenta"), static_cast<int>(TransparentDisplay::Magenta));
    m_display->addItem(tr("Checkerboard"), static_cast<int>(TransparentDisplay::Checkerboard));
    form->addRow(tr("Transparent pixels"), m_display);

    m_pickerScale = new QSpinBox(this);
    m_pickerScale->setObjectName(QStringLiteral("spinBox_PickerScale"));
    m_pickerScale->setRange(1, 4);
    m_pickerScale->setSuffix(QStringLiteral("×"));
    form->addRow(tr("Thumbnail size"), m_pickerScale);

    m_linkStatus = new QCheckBox(tr("Show link status borders"), this);
    m_linkStatus->setObjectName(QStringLiteral("checkBox_ShowLinkStatus"));
    form->addRow(QString(), m_linkStatus);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, this);
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText(tr("Reset to Defaults"));
    buttons->button(QDialogButtonBox::RestoreDefaults)->setObjectName(QStringLiteral("pushButton_ResetDefaults"));
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] {
        load(Preferences::defaults());
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString start = QDir(m_location->text()).exists() ? m_location->text() : QDir::homePath();
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Choose Tilesets Folder"), start);
        if (!dir.isEmpty()) m_location->setText(QDir::toNativeSeparators(dir));
    });
    connect(m_height, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        const int snapped = qBound(kMinHeightPx, ((v + kHeightStepPx / 2) / kHeightStepPx) * kHeightStepPx, kMaxHeightPx);
        if (snapped != v) m_height->setValue(snapped);
    });
    connect(m_gridColor, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_gridColorValue, this, tr("Grid Color"), QColorDialog::ShowAlphaChannel);
        if (c.isValid()) {
            m_gridColorValue = c;
            updateColorButton();
        }
    });

    load(current);
}

void PreferencesDialog::load(const Preferences &p) {
    m_location->setText(QDir::toNativeSeparators(p.tilesetsRoot));
    m_height->setValue(p.defaultNewHeight);
    m_zoom->setCurrentIndex(m_zoom->findData(p.defaultZoom));
    m_editorZoom->setCurrentIndex(m_editorZoom->findData(p.editorDefaultZoom));
    m_grid->setCurrentIndex(m_grid->findData(p.gridMode));
    m_gridColorValue = p.gridColor;
    updateColorButton();
    m_display->setCurrentIndex(m_display->findData(static_cast<int>(p.transparentDisplay)));
    m_pickerScale->setValue(p.pickerScale);
    m_linkStatus->setChecked(p.showLinkStatus);
}

void PreferencesDialog::updateColorButton() {
    // A swatch over a light/dark split, so the alpha is visible.
    QPixmap swatch(28, 14);
    QPainter painter(&swatch);
    painter.fillRect(0, 0, 14, 14, Qt::white);
    painter.fillRect(14, 0, 14, 14, QColor(90, 90, 90));
    painter.fillRect(swatch.rect(), m_gridColorValue);
    painter.end();
    m_gridColor->setIcon(QIcon(swatch));
    m_gridColor->setIconSize(swatch.size());
    m_gridColor->setText(m_gridColorValue.name(QColor::HexArgb).toUpper());
}

Preferences PreferencesDialog::preferences() const {
    Preferences p;
    p.tilesetsRoot = QDir::fromNativeSeparators(m_location->text().trimmed());
    if (p.tilesetsRoot.isEmpty()) p.tilesetsRoot = Preferences::defaults().tilesetsRoot;
    p.defaultNewHeight = m_height->value();
    p.defaultZoom = m_zoom->currentData().toInt();
    p.editorDefaultZoom = m_editorZoom->currentData().toInt();
    p.gridMode = m_grid->currentData().toInt();
    p.gridColor = m_gridColorValue;
    p.transparentDisplay = static_cast<TransparentDisplay>(m_display->currentData().toInt());
    p.pickerScale = m_pickerScale->value();
    p.showLinkStatus = m_linkStatus->isChecked();
    return p;
}
