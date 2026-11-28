#ifndef RESIZETILESETDIALOG_H
#define RESIZETILESETDIALOG_H

#include <QDialog>

class QLabel;
class QSpinBox;

// Tileset > Resize…: picks a new height, 64-4096 px in steps of 64.
class ResizeTilesetDialog : public QDialog {
    Q_OBJECT

public:
    ResizeTilesetDialog(int currentHeightPx, QWidget *parent = nullptr);
    int heightPx() const;

private:
    void snap(int value);
    void updateInfo();

    int m_currentHeight;
    QSpinBox *m_spin;
    QLabel *m_info;
};

#endif // RESIZETILESETDIALOG_H
