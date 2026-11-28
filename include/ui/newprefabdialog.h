#ifndef NEWPREFABDIALOG_H
#define NEWPREFABDIALOG_H

#include <QDialog>

namespace poryset {
class Library;
}

namespace Ui {
class NewPrefabDialog;
}

// Asks for a new prefab's name and size (in metatiles). The size is fixed
// here, before any editing. A 1x1 size makes a single metatile, which has no name.
class NewPrefabDialog : public QDialog {
    Q_OBJECT

public:
    explicit NewPrefabDialog(const poryset::Library *library, QWidget *parent = nullptr);
    ~NewPrefabDialog() override;

    QString name() const;          // trimmed; empty for a metatile
    int widthMetatiles() const;
    int heightMetatiles() const;
    bool isMetatile() const;       // 1x1

private slots:
    void updateState();

private:
    Ui::NewPrefabDialog *ui;
    const poryset::Library *m_library;
};

#endif // NEWPREFABDIALOG_H
