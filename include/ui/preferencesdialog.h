#ifndef PREFERENCESDIALOG_H
#define PREFERENCESDIALOG_H

#include "core/preferences.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;

// Edit > Preferences… (poryset > Settings… on macOS). Shows the current
// preferences; OK hands back the edited ones, Reset to Defaults refills the fields.
class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    explicit PreferencesDialog(const poryset::Preferences &current, QWidget *parent = nullptr);
    poryset::Preferences preferences() const;

private:
    void load(const poryset::Preferences &prefs);
    void updateColorButton();

    QLineEdit *m_location;
    QSpinBox *m_height;
    QComboBox *m_zoom;
    QComboBox *m_editorZoom;
    QComboBox *m_grid;
    QPushButton *m_gridColor;
    QColor m_gridColorValue;
    QComboBox *m_display;
    QSpinBox *m_pickerScale;
    QCheckBox *m_linkStatus;
};

#endif // PREFERENCESDIALOG_H
