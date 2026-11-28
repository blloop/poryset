#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "core/config.h"
#include "core/preferences.h"
#include "core/metatile.h"

#include <QMainWindow>
#include <QPoint>

class QActionGroup;
class QLabel;
class PrefabEditor;
class TilesetSession;
class ViewState;

namespace poryset {
class Library;
}

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    static constexpr int kContextPanelDefaultWidth = 100;
    static constexpr int kContextPanelMinWidth = 80;

    // libraryPath / configPath: the files to use; empty = the default machine-wide ones.
    explicit MainWindow(const QString &libraryPath = QString(), const QString &configPath = QString(),
                        QWidget *parent = nullptr);
    ~MainWindow() override;

    // Opens a tileset folder and shows it. Reports errors in a dialog.
    bool openTilesetFolder(const QString &folderPath);

    poryset::Library *library() const { return m_library; }
    TilesetSession *session() const { return m_session; }
    ViewState *viewState() const { return m_viewState; }

public slots:
    void openPrefabEditor();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void on_actionNew_Tileset_triggered();
    void on_actionOpen_Tileset_triggered();
    void on_pushButton_NewTileset_clicked();
    void on_pushButton_OpenTileset_clicked();
    void on_actionSave_triggered();
    void on_actionSave_As_triggered();
    void on_actionClose_Tileset_triggered();

    void onPixelHovered(QPoint pixel);
    void onHoverLeft();
    void onLeftClick(QPoint pixel);
    void onRightClick(QPoint pixel, Qt::KeyboardModifiers modifiers);

private:
    void setUpViewControls();
    void setUpPlacement();
    void syncViewControls();
    void refreshCanvas();
    void updatePreview();
    void updateCanvasCursor();
    void showPixelInfo();
    void clearPixelInfo();
    void newTileset();
    void openTileset();
    // Save / Discard / Cancel when the tileset has unsaved changes. True to continue.
    bool resolveUnsavedChanges();
    bool saveTileset();
    bool saveTilesetAs();
    void closeTileset();
    void resizeTileset();
    void populateRecentMenu();
    void rememberRecent(const QString &folderPath);
    void updateFileActions();
    void restoreWindowSettings();
    void saveWindowSettings();
    void setUpHelpAndPreferences();
    void showPreferences();
    // Applies preferences to every canvas and picker. `changedFrom` is the previous
    // set: zoom, grid and transparent display only change if their preference did.
    void applyPreferences(const poryset::Preferences &changedFrom);
    void showPorytilesHelp();
    void updateWindowTitle();
    void updateContextPanelMaxWidth();
    // Shows a message for a blocked action; true if placing on the active layer is blocked.
    bool activeLayerBlocked();
    // Banner and cell markers for out-of-date / edited-outside / deleted links (part 10).
    void updateLinkStatus();
    // After opening: asks what to do with cell layers changed outside poryset.
    void resolveExternalEdits();

    Ui::MainWindow *ui;
    poryset::Config m_config;
    poryset::Preferences m_prefs;
    poryset::Library *m_library;
    TilesetSession *m_session;
    PrefabEditor *m_prefabEditor = nullptr;
    ViewState *m_viewState;
    QActionGroup *m_activeLayerActions = nullptr;
    QLabel *m_positionLabel;
    QLabel *m_metatileLabel;
    QLabel *m_colorsLabel;
    QLabel *m_linksLabel;
    QLabel *m_zoomLabel;
    QLabel *m_linkBanner = nullptr;
    QAction *m_showLinkStatus = nullptr;

    bool m_hovering = false;
    QPoint m_hoverPixel;
    bool m_showingFitMessage = false;
};

#endif // MAINWINDOW_H
