#pragma once
#ifndef NEWTILESETDIALOG_H
#define NEWTILESETDIALOG_H

#include <QDialog>

namespace Ui {
class NewTilesetDialog;
}

// Asks for a tileset name, parent location and height, then creates the
// tileset folder with blank layer images when the user clicks OK. The dialog
// stays open and shows an error if creation fails.
class NewTilesetDialog : public QDialog {
    Q_OBJECT

public:
    explicit NewTilesetDialog(QWidget *parent = nullptr);
    ~NewTilesetDialog() override;

    // Pre-fills the location (e.g. the last one used).
    void setLocation(const QString &folder);
    void setHeight(int heightPx);
    // "Save Tileset As": asks only for a name and location; OK doesn't create anything,
    // it just checks the target. createdFolderPath() is then the folder to save into.
    void setSaveAsMode(bool saveAs);

    QString name() const;
    QString location() const;
    int heightPx() const;

    // Valid after the dialog was accepted.
    QString createdFolderPath() const { return m_createdFolderPath; }

public slots:
    void accept() override;

private slots:
    void browseForLocation();
    void snapHeight(int value);
    void updateState();

private:
    Ui::NewTilesetDialog *ui;
    QString m_createdFolderPath;
    bool m_saveAs = false;
};

#endif // NEWTILESETDIALOG_H
