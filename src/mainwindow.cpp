#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "core/compositor.h"
#include "core/library.h"
#include "core/tilesetfile.h"
#include "core/tilesetimage.h"
#include "core/tilesetscaffold.h"
#include "ui/tilemappicker.h"
#include "ui/newtilesetdialog.h"
#include "ui/tilemapeditor.h"
#include "ui/preferencesdialog.h"
#include "ui/resizetilesetdialog.h"
#include "ui/tilesetsession.h"
#include "ui/viewstate.h"

#include <QActionGroup>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QUrl>
#include <QVBoxLayout>
#include <QClipboard>
#include <QGuiApplication>
#include <QApplication>
#include <QByteArray>
#include <QFileInfo>
#include <QSplitter>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFontDatabase>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QTimer>
#include <QUndoStack>

using namespace poryset;

namespace {
// Outline/tag colors for the placement preview, one per layer.
QColor layerColor(Layer layer) {
    switch (layer) {
    case Layer::Bottom: return QColor(0x2E, 0x86, 0xDE);
    case Layer::Middle: return QColor(0x27, 0xAE, 0x60);
    case Layer::Top:    return QColor(0xE6, 0x7E, 0x22);
    }
    return Qt::black;
}
const char *const kShortLayerNames[kLayerCount] = { "B", "M", "T" };
}

MainWindow::MainWindow(const QString &libraryPath, const QString &configPath, QWidget *parent)
    : QMainWindow(parent),
      ui(new Ui::MainWindow),
      m_config(configPath.isEmpty() ? Config::defaultFilePath() : configPath),
      m_library(new Library(libraryPath.isEmpty() ? Library::defaultFilePath() : libraryPath, this)),
      m_session(new TilesetSession(this)),
      m_viewState(new ViewState(this)),
      m_positionLabel(new QLabel(this)),
      m_metatileLabel(new QLabel(this)),
      m_colorsLabel(new QLabel(this)),
      m_zoomLabel(new QLabel(this)) {
    ui->setupUi(this);
    connect(ui->actionQuit, &QAction::triggered, this, &QWidget::close);

    // Context panel: starts at 100 px; only the canvas grows when the window does.
    ui->splitter_Main->setStretchFactor(0, 1);
    ui->splitter_Main->setStretchFactor(1, 0);
    // The native macOS handle is ~1 px wide and easy to miss. Make it wide enough to
    // grab, and always show the left-right resize cursor over it.
    ui->splitter_Main->setHandleWidth(6);
    ui->splitter_Main->handle(1)->setCursor(Qt::SplitHCursor);
    ui->widget_ContextPanel->setMinimumWidth(kContextPanelMinWidth);
    updateContextPanelMaxWidth();
    fitContextPanelToTilemap();

    // The tilemap (filled once the library is loaded below).
    ui->tilemapPicker->setEmptyHint(tr("The tilemap is empty. Open the Tilemap Editor to make a metatile."));

    // Status bar readout of the hovered pixel, plus the zoom.
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    for (QLabel *label : { m_positionLabel, m_metatileLabel, m_colorsLabel, m_zoomLabel }) {
        label->setFont(mono);
        ui->statusBar->addPermanentWidget(label);
    }
    clearPixelInfo();

    setUpViewControls();
    setUpPlacement();

    // Tilemap Editor: the context panel button and Tools > Tilemap Editor (Ctrl+E).
    connect(ui->pushButton_TilemapEditor, &QPushButton::clicked, this, &MainWindow::openTilemapEditor);
    connect(ui->actionTilemap_Editor, &QAction::triggered, this, &MainWindow::openTilemapEditor);

    // File menu: Open Recent is rebuilt each time it opens.
    connect(ui->menuOpen_Recent, &QMenu::aboutToShow, this, &MainWindow::populateRecentMenu);

    ui->stackedWidget->setCurrentWidget(ui->page_Empty);
    updateWindowTitle();
    updateFileActions();

    setUpHelpAndPreferences();

    // Settings: window layout, preferences, recent tilesets.
    m_config.load();
    restoreWindowSettings();

    // Load the machine-wide library. Problems are shown once the window is up.
    m_library->load();
    ui->tilemapPicker->setLibrary(m_library);
    if (!m_library->loadWarnings().isEmpty()) {
        QTimer::singleShot(0, this, [this] {
            QMessageBox box(QMessageBox::Warning, tr("Tilemap Problems"),
                            tr("There were problems reading the tilemap at %1.")
                                .arg(QDir::toNativeSeparators(m_library->filePath())),
                            QMessageBox::Ok, this);
            box.setInformativeText(m_library->loadWarnings().join(QStringLiteral("\n\n")));
            box.exec();
        });
    }
}

MainWindow::~MainWindow() {
    delete ui;
}

void MainWindow::openTilemapEditor() {
    if (!m_tilemapEditor) {
        m_tilemapEditor = new TilemapEditor(m_library, this);
        m_tilemapEditor->setTilesetSession(m_session); // for Import from Tileset
        m_tilemapEditor->applyPreferences(m_prefs.gridMode, m_prefs.gridColor, m_prefs.pickerScale);
    }
    m_tilemapEditor->show();
    m_tilemapEditor->raise();
    m_tilemapEditor->activateWindow();
    // The editor has its own selection: it opens with the first metatile loaded
    // (or whatever it was last editing), not the main window's selection.
}

void MainWindow::closeEvent(QCloseEvent *event) {
    // Give the Tilemap Editor a chance to keep an unsaved draft, then the tileset.
    if (m_tilemapEditor && m_tilemapEditor->isVisible() && !m_tilemapEditor->close()) {
        event->ignore();
        return;
    }
    if (!resolveUnsavedChanges()) {
        event->ignore();
        return;
    }
    saveWindowSettings();
    QMainWindow::closeEvent(event);
}

void MainWindow::restoreWindowSettings() {
    const QByteArray geometry = QByteArray::fromBase64(m_config.value(QStringLiteral("window_geometry")).toLatin1());
    const QByteArray state = QByteArray::fromBase64(m_config.value(QStringLiteral("window_state")).toLatin1());
    const QByteArray splitter = QByteArray::fromBase64(m_config.value(QStringLiteral("splitter_state")).toLatin1());
    if (!geometry.isEmpty()) restoreGeometry(geometry);
    if (!state.isEmpty()) restoreState(state);
    if (!splitter.isEmpty()) ui->splitter_Main->restoreState(splitter);
    // Preferences (bad values fall back to defaults), then the zoom left at last quit.
    m_prefs = Preferences::load(m_config);
    Preferences everythingChanged = m_prefs;
    everythingChanged.defaultZoom = -1;
    everythingChanged.gridMode = -1;
    everythingChanged.transparentDisplay = m_prefs.transparentDisplay == TransparentDisplay::Magenta
        ? TransparentDisplay::Checkerboard : TransparentDisplay::Magenta;
    applyPreferences(everythingChanged);
    m_viewState->setZoom(m_config.intValue(QStringLiteral("zoom"), m_prefs.defaultZoom));
}

void MainWindow::saveWindowSettings() {
    m_config.setValue(QStringLiteral("window_geometry"), QString::fromLatin1(saveGeometry().toBase64()));
    m_config.setValue(QStringLiteral("window_state"), QString::fromLatin1(saveState().toBase64()));
    m_config.setValue(QStringLiteral("splitter_state"), QString::fromLatin1(ui->splitter_Main->saveState().toBase64()));
    m_config.setValue(QStringLiteral("zoom"), QString::number(m_viewState->zoom()));
    // The transparent display chosen from the View menu is remembered too.
    m_prefs.transparentDisplay = m_viewState->transparentDisplay();
    m_prefs.save(m_config);
    m_config.save();
}

void MainWindow::setUpHelpAndPreferences() {
    // Edit > Preferences… (macOS moves it to poryset > Settings…).
    QMenu *editMenu = findChild<QMenu *>(QStringLiteral("menuEdit"));
    editMenu->addSeparator();
    QAction *prefs = editMenu->addAction(tr("&Preferences…"));
    prefs->setObjectName(QStringLiteral("actionPreferences"));
    prefs->setMenuRole(QAction::PreferencesRole);
    prefs->setShortcuts(QKeySequence::Preferences);
    connect(prefs, &QAction::triggered, this, &MainWindow::showPreferences);

    // Help
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->setObjectName(QStringLiteral("menuHelp"));
    QAction *porytiles = help->addAction(tr("Using with &porytiles…"));
    porytiles->setObjectName(QStringLiteral("actionPorytiles_Help"));
    connect(porytiles, &QAction::triggered, this, &MainWindow::showPorytilesHelp);
    QAction *libraryFolder = help->addAction(tr("Show &Library Folder"));
    libraryFolder->setObjectName(QStringLiteral("actionShow_Library_Folder"));
    connect(libraryFolder, &QAction::triggered, this, [this] {
        const QString folder = QFileInfo(m_library->filePath()).absolutePath();
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });
    help->addSeparator();
    QAction *about = help->addAction(tr("&About poryset"));
    about->setObjectName(QStringLiteral("actionAbout"));
    about->setMenuRole(QAction::AboutRole);
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("About poryset"),
            tr("<h3>poryset %1</h3>"
               "<p>A tileset asset manager for porymap projects. poryset builds tilesets from reusable "
               "metatiles and writes the bottom, middle and top layer images that porytiles compiles.</p>"
               "<p>Built with Qt %2 (running on Qt %3).</p>"
               "<p>Licensed under the GNU Lesser General Public License v3.0, the same as porymap.</p>")
                .arg(QStringLiteral(PORYSET_VERSION), QStringLiteral(QT_VERSION_STR), QString::fromLatin1(qVersion())));
    });
}

void MainWindow::showPreferences() {
    PreferencesDialog dialog(m_prefs, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const Preferences before = m_prefs;
    m_prefs = dialog.preferences();
    applyPreferences(before);
    m_prefs.save(m_config);
    m_config.save();
    ui->statusBar->showMessage(tr("Preferences saved"), 3000);
}

void MainWindow::applyPreferences(const Preferences &changedFrom) {
    m_viewState->setDefaultZoom(m_prefs.defaultZoom);
    if (m_prefs.defaultZoom != changedFrom.defaultZoom) {
        m_viewState->setZoom(m_prefs.defaultZoom);
    }
    if (m_prefs.gridMode != changedFrom.gridMode) {
        m_viewState->setGridMode(m_prefs.gridMode == 8 ? GridMode::Grid8 : GridMode::Grid16);
    }
    if (m_prefs.transparentDisplay != changedFrom.transparentDisplay) {
        m_viewState->setTransparentDisplay(m_prefs.transparentDisplay);
    }
    ui->tilesetView->setGridColor(m_prefs.gridColor);
    ui->tilemapPicker->setScale(m_prefs.pickerScale);
    fitContextPanelToTilemap(); // a narrower panel (e.g. saved from before) would scroll sideways
    if (m_tilemapEditor) {
        m_tilemapEditor->applyPreferences(m_prefs.gridMode, m_prefs.gridColor, m_prefs.pickerScale);
    }
}

void MainWindow::showPorytilesHelp() {
    const QString folder = m_session->isOpen() ? QDir::toNativeSeparators(m_session->folderPath())
                                               : tr("<your tileset folder>");
    const QString text = tr(
        "poryset writes transparent pixels as rgb(248,0,248). porytiles treats rgb(255,0,255) as transparent by\n"
        "default, so tell it about poryset's color:\n"
        "\n"
        "  On the command line, add:\n"
        "    --extrinsic-transparency 248,0,248\n"
        "\n"
        "  Or in porytiles' config.yaml:\n"
        "    tileset:\n"
        "      extrinsic_transparency: [248, 0, 248]\n"
        "\n"
        "Point porytiles at the tileset folder:\n"
        "  %1\n"
        "\n"
        "It contains:\n"
        "  bottom.png, middle.png, top.png   the three layers porytiles reads\n").arg(folder);

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Using with porytiles"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *view = new QPlainTextEdit(text, &dialog);
    view->setObjectName(QStringLiteral("plainTextEdit_PorytilesHelp"));
    view->setReadOnly(true);
    view->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    view->setMinimumSize(620, 300);
    layout->addWidget(view);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    QPushButton *copyFlag = buttons->addButton(tr("Copy Flag"), QDialogButtonBox::ActionRole);
    copyFlag->setObjectName(QStringLiteral("pushButton_CopyFlag"));
    connect(copyFlag, &QPushButton::clicked, &dialog, [] {
        QGuiApplication::clipboard()->setText(QStringLiteral("--extrinsic-transparency 248,0,248"));
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

// ---------------------------------------------------------------------------
// View controls: top bar buttons, View menu and Ctrl+wheel all drive ViewState;
// ViewState changes update the canvas and keep every control in sync.

void MainWindow::setUpViewControls() {
    // The top bar (layer toggles, Place on, zoom box) edits m_viewState directly.
    ui->viewControlsBar->setViewState(m_viewState);
    ui->viewControlsBar->setActiveLayerSelectorVisible(true);

    // View > Transparent Display.
    auto *displayGroup = new QActionGroup(this);
    displayGroup->addAction(ui->actionTransparent_Magenta);
    displayGroup->addAction(ui->actionTransparent_Checkerboard);
    connect(ui->actionTransparent_Magenta, &QAction::triggered, this, [this] {
        m_viewState->setTransparentDisplay(TransparentDisplay::Magenta);
    });
    connect(ui->actionTransparent_Checkerboard, &QAction::triggered, this, [this] {
        m_viewState->setTransparentDisplay(TransparentDisplay::Checkerboard);
    });

    // Zoom: View menu and Ctrl+wheel.
    ui->actionZoom_In->setShortcuts({ QKeySequence(QStringLiteral("Ctrl+=")), QKeySequence(QStringLiteral("Ctrl++")) });
    ui->actionZoom_Out->setShortcuts({ QKeySequence(QStringLiteral("Ctrl+-")) });
    connect(ui->actionZoom_In, &QAction::triggered, this, [this] { m_viewState->setZoom(m_viewState->zoom() + 1); });
    connect(ui->actionZoom_Out, &QAction::triggered, this, [this] { m_viewState->setZoom(m_viewState->zoom() - 1); });
    connect(ui->actionReset_Zoom, &QAction::triggered, this, [this] { m_viewState->setZoom(m_viewState->defaultZoom()); });
    connect(ui->tilesetView, &TilesetView::zoomStepRequested, this, [this](int steps) {
        m_viewState->setZoom(m_viewState->zoom() + steps);
    });

    // ViewState -> canvas and menus.
    connect(m_viewState, &ViewState::layersChanged, this, [this] {
        refreshCanvas();
        updatePreview();
        updateCanvasCursor();
    });
    connect(m_viewState, &ViewState::transparentDisplayChanged, this, [this](TransparentDisplay display) {
        refreshCanvas();
        updatePreview();
        syncViewControls();
        ui->tilemapPicker->setTransparentDisplay(display);
    });
    // The grid size comes from Preferences.
    connect(m_viewState, &ViewState::gridModeChanged, this, [this](GridMode mode) {
        ui->tilesetView->setGridSpacing(static_cast<int>(mode));
    });
    connect(m_viewState, &ViewState::zoomChanged, this, [this](int zoom) {
        ui->tilesetView->setZoom(zoom);
        syncViewControls();
    });

    ui->tilesetView->setZoom(m_viewState->zoom());
    ui->tilesetView->setGridSpacing(static_cast<int>(m_viewState->gridMode()));
    syncViewControls();
}

void MainWindow::syncViewControls() {
    const bool magenta = m_viewState->transparentDisplay() == TransparentDisplay::Magenta;
    ui->actionTransparent_Magenta->setChecked(magenta);
    ui->actionTransparent_Checkerboard->setChecked(!magenta);

    const int zoom = m_viewState->zoom();
    ui->actionZoom_In->setEnabled(zoom < ViewState::kMaxZoom);
    ui->actionZoom_Out->setEnabled(zoom > ViewState::kMinZoom);
    m_zoomLabel->setText(QStringLiteral("%1%").arg(zoom * 100));

    if (m_activeLayerActions) {
        const QList<QAction *> actions = m_activeLayerActions->actions();
        for (int i = 0; i < actions.size(); ++i) {
            actions[i]->setChecked(kAllLayers[i] == m_viewState->activeLayer());
        }
    }
}

void MainWindow::refreshCanvas() {
    if (!m_session->isOpen()) {
        return;
    }
    ui->tilesetView->setImage(compose(m_session->pixels(), m_viewState->layers(), m_viewState->transparentDisplay()));
}

// ---------------------------------------------------------------------------
// Placement: click to stamp the tilemap selection (one metatile or a rectangle).

void MainWindow::setUpPlacement() {
    // Edit > Undo / Redo (the tileset's history).
    auto *editMenu = new QMenu(tr("&Edit"), this);
    editMenu->setObjectName(QStringLiteral("menuEdit"));
    QAction *undo = m_session->undoStack()->createUndoAction(this, tr("&Undo"));
    QAction *redo = m_session->undoStack()->createRedoAction(this, tr("&Redo"));
    undo->setObjectName(QStringLiteral("actionUndo"));
    redo->setObjectName(QStringLiteral("actionRedo"));
    undo->setShortcuts(QKeySequence::Undo);
    redo->setShortcuts(QKeySequence::Redo);
    editMenu->addAction(undo);
    editMenu->addAction(redo);
    menuBar()->insertMenu(ui->menuView->menuAction(), editMenu);

    // Tileset > Place on Bottom / Middle / Top (1, 2, 3) and Deselect (Esc).
    auto *tilesetMenu = new QMenu(tr("&Tileset"), this);
    tilesetMenu->setObjectName(QStringLiteral("menuTileset"));
    m_activeLayerActions = new QActionGroup(this);
    for (int i = 0; i < kLayerCount; ++i) {
        const Layer layer = kAllLayers[i];
        QAction *a = tilesetMenu->addAction(tr("Place on %1").arg(layerName(layer)));
        a->setObjectName(QStringLiteral("actionPlaceOn%1").arg(layerName(layer)));
        a->setCheckable(true);
        a->setShortcut(QKeySequence(QString::number(i + 1)));
        m_activeLayerActions->addAction(a);
        connect(a, &QAction::triggered, this, [this, layer] { m_viewState->setActiveLayer(layer); });
    }
    tilesetMenu->addSeparator();
    QAction *resize = tilesetMenu->addAction(tr("&Resize Tileset…"));
    resize->setObjectName(QStringLiteral("actionResize_Tileset"));
    connect(resize, &QAction::triggered, this, &MainWindow::resizeTileset);
    tilesetMenu->addSeparator();
    QAction *deselect = tilesetMenu->addAction(tr("Deselect"));
    deselect->setObjectName(QStringLiteral("actionDeselect"));
    deselect->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(deselect, &QAction::triggered, ui->tilemapPicker, &TilemapPicker::clearSelection);
    menuBar()->insertMenu(ui->menuTools->menuAction(), tilesetMenu);

    connect(m_viewState, &ViewState::activeLayerChanged, this, [this] {
        syncViewControls();
        updatePreview();
        updateCanvasCursor();
        showPixelInfo();
    });

    // Canvas mouse: hover shows the preview, left click places, right click removes.
    connect(ui->tilesetView, &TilesetView::pixelHovered, this, &MainWindow::onPixelHovered);
    connect(ui->tilesetView, &TilesetView::hoverLeft, this, &MainWindow::onHoverLeft);
    connect(ui->tilesetView, &TilesetView::strokeStarted, this, &MainWindow::onLeftClick);
    connect(ui->tilesetView, &TilesetView::rightClicked, this, &MainWindow::onRightClick);

    connect(ui->tilemapPicker, &TilemapPicker::selectionChanged, this, [this] {
        updatePreview();
        updateCanvasCursor();
    });
    connect(m_session, &TilesetSession::contentChanged, this, [this] {
        refreshCanvas();
        updatePreview();
        showPixelInfo();
    });

    connect(m_session, &TilesetSession::modifiedChanged, this, [this] {
        updateWindowTitle();
        updateFileActions();
    });
    syncViewControls();
    updateCanvasCursor();
}

bool MainWindow::activeLayerBlocked() {
    const Layer layer = m_viewState->activeLayer();
    if (!m_viewState->isLayerVisible(layer)) {
        ui->statusBar->showMessage(tr("%1 is hidden — show it to place metatiles").arg(layerName(layer)), 4000);
        return true;
    }
    return false;
}

void MainWindow::updateCanvasCursor() {
    const bool hidden = !m_viewState->isLayerVisible(m_viewState->activeLayer());
    ui->tilesetView->viewport()->setCursor(hidden ? Qt::ForbiddenCursor : Qt::CrossCursor);
}

void MainWindow::updatePreview() {
    const LayerGrid item = m_library->region(ui->tilemapPicker->selectionRect());
    if (!m_session->isOpen() || !m_hovering || item.isNull()) {
        ui->tilesetView->clearOverlay();
        if (m_showingFitMessage) {
            ui->statusBar->clearMessage();
            m_showingFitMessage = false;
        }
        return;
    }

    const int cx = m_hoverPixel.x() / kMetatileDim;
    const int cy = m_hoverPixel.y() / kMetatileDim; // always snapped to 16x16
    const Layer layer = m_viewState->activeLayer();
    const QSize size(item.widthMetatiles(), item.heightMetatiles());
    const bool fits = m_session->map().fits(cx, cy, size.width(), size.height());

    QImage image;
    if (fits) {
        // What the footprint will look like: the item on the active layer, stacked
        // with the cells' other (visible) layers.
        MetatileGrid footprint(size.width(), size.height());
        for (int dy = 0; dy < size.height(); ++dy) {
            for (int dx = 0; dx < size.width(); ++dx) {
                MetatilePixels cell = m_session->pixels().metatile(cx + dx, cy + dy);
                cell.setLayer(layer, item.block(dx, dy));
                footprint.metatile(dx, dy) = cell;
            }
        }
        image = compose(footprint, m_viewState->layers(), m_viewState->transparentDisplay());
    } else {
        image = poryset::render(item, m_viewState->transparentDisplay());
    }
    const int i = static_cast<int>(layer);
    ui->tilesetView->setOverlay(image, QPoint(cx * kMetatileDim, cy * kMetatileDim), layerColor(layer),
                                QLatin1String(kShortLayerNames[i]), !fits);

    if (!fits) {
        ui->statusBar->showMessage(tr("Doesn't fit here"));
        m_showingFitMessage = true;
    } else if (m_showingFitMessage) {
        ui->statusBar->clearMessage();
        m_showingFitMessage = false;
    }
}

void MainWindow::onPixelHovered(QPoint pixel) {
    const bool cellChanged = !m_hovering || (pixel.x() / kMetatileDim != m_hoverPixel.x() / kMetatileDim)
                             || (pixel.y() / kMetatileDim != m_hoverPixel.y() / kMetatileDim);
    m_hovering = true;
    m_hoverPixel = pixel;
    showPixelInfo();
    if (cellChanged) {
        updatePreview();
    }
}

void MainWindow::onHoverLeft() {
    m_hovering = false;
    clearPixelInfo();
    updatePreview();
}

void MainWindow::onLeftClick(QPoint pixel) {
    if (!m_session->isOpen()) return;
    const LayerGrid selection = m_library->region(ui->tilemapPicker->selectionRect());
    if (selection.isNull()) {
        ui->statusBar->showMessage(tr("Select a metatile (or drag to select several) in the tilemap on the right "
                                      "to place it."), 4000);
        return;
    }
    if (activeLayerBlocked()) return;
    const int cx = pixel.x() / kMetatileDim, cy = pixel.y() / kMetatileDim;
    if (!m_session->place(cx, cy, m_viewState->activeLayer(), selection)) {
        ui->statusBar->showMessage(tr("Doesn't fit here"), 3000);
    }
}

void MainWindow::onRightClick(QPoint pixel, Qt::KeyboardModifiers modifiers) {
    if (!m_session->isOpen()) return;
    if (activeLayerBlocked()) return;
    const int cx = pixel.x() / kMetatileDim, cy = pixel.y() / kMetatileDim;
    const Layer layer = m_viewState->activeLayer();
    const bool removed = (modifiers & Qt::ShiftModifier) ? m_session->clearCellLayer(cx, cy, layer)
                                                        : m_session->removePlacementAt(cx, cy, layer);
    if (!removed) {
        ui->statusBar->showMessage(tr("Nothing on %1 here to remove").arg(layerName(layer)), 3000);
    }
}

// ---------------------------------------------------------------------------
// Context panel width: at most half the window.

void MainWindow::resizeEvent(QResizeEvent *event) {
    QMainWindow::resizeEvent(event);
    updateContextPanelMaxWidth();
}

void MainWindow::updateContextPanelMaxWidth() {
    ui->widget_ContextPanel->setMaximumWidth(qMax(kContextPanelMinWidth, width() / 2));
}

void MainWindow::fitContextPanelToTilemap() {
    const QMargins margins = ui->widget_ContextPanel->layout()->contentsMargins();
    const int wanted = qMin(ui->tilemapPicker->preferredWidth() + margins.left() + margins.right(),
                            ui->widget_ContextPanel->maximumWidth());
    const QList<int> sizes = ui->splitter_Main->sizes();
    if (sizes.size() == 2 && sizes[1] < wanted) {
        const int total = sizes[0] + sizes[1];
        ui->splitter_Main->setSizes({ qMax(0, total - wanted), wanted });
    }
}

// ---------------------------------------------------------------------------
// File actions

void MainWindow::on_actionNew_Tileset_triggered() {
    newTileset();
}

void MainWindow::on_actionOpen_Tileset_triggered() {
    openTileset();
}

void MainWindow::on_pushButton_NewTileset_clicked() {
    newTileset();
}

void MainWindow::on_pushButton_OpenTileset_clicked() {
    openTileset();
}

void MainWindow::on_actionSave_triggered() {
    // On macOS the menu bar is shared; if the Tilemap Editor is the active window,
    // Cmd+S means "save the metatile".
    if (m_tilemapEditor && QApplication::activeWindow() == m_tilemapEditor) {
        if (QAction *editorSave = m_tilemapEditor->findChild<QAction *>(QStringLiteral("actionSave"))) {
            editorSave->trigger();
        }
        return;
    }
    saveTileset();
}

void MainWindow::on_actionSave_As_triggered() {
    saveTilesetAs();
}

void MainWindow::on_actionClose_Tileset_triggered() {
    closeTileset();
}

bool MainWindow::resolveUnsavedChanges() {
    if (!m_session->isModified()) {
        return true;
    }
    QMessageBox box(QMessageBox::Question, tr("Unsaved Changes"),
                    tr("Save changes to %1 before continuing?").arg(m_session->name()),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    box.setDefaultButton(QMessageBox::Save);
    switch (box.exec()) {
    case QMessageBox::Save:
        return saveTileset(); // a failed save cancels whatever asked
    case QMessageBox::Discard:
        return true;
    default:
        return false;
    }
}

bool MainWindow::saveTileset() {
    if (!m_session->isOpen()) return false;
    QString error;
    if (!m_session->save(&error)) {
        QMessageBox::critical(this, tr("Could Not Save Tileset"), error);
        return false;
    }
    rememberRecent(m_session->folderPath());
    ui->statusBar->showMessage(tr("Saved %1").arg(QDir::toNativeSeparators(m_session->folderPath())), 5000);
    return true;
}

bool MainWindow::saveTilesetAs() {
    if (!m_session->isOpen()) return false;
    NewTilesetDialog dialog(this);
    dialog.setSaveAsMode(true);
    dialog.setLocation(QFileInfo(m_session->folderPath()).path());
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    QString error;
    if (!m_session->saveAs(dialog.createdFolderPath(), dialog.name(), &error)) {
        QMessageBox::critical(this, tr("Could Not Save Tileset"), error);
        return false;
    }
    rememberRecent(m_session->folderPath());
    updateWindowTitle();
    updateFileActions();
    ui->statusBar->showMessage(tr("Saved %1").arg(QDir::toNativeSeparators(m_session->folderPath())), 5000);
    return true;
}

void MainWindow::closeTileset() {
    if (!m_session->isOpen() || !resolveUnsavedChanges()) return;
    m_session->close();
    m_hovering = false;
    ui->tilesetView->clearOverlay();
    ui->tilesetView->clear();
    clearPixelInfo();
    ui->stackedWidget->setCurrentWidget(ui->page_Empty);
    updateWindowTitle();
    updateFileActions();
}

void MainWindow::resizeTileset() {
    if (!m_session->isOpen()) return;
    const int current = m_session->pixels().heightPx();
    ResizeTilesetDialog dialog(current, this);
    if (dialog.exec() != QDialog::Accepted || dialog.heightPx() == current) return;
    const int height = dialog.heightPx();
    if (height < current) {
        const QVector<int> rows = m_session->map().rowsWithContent(height / kMetatileDim);
        if (!rows.isEmpty()) {
            QStringList names;
            for (int r : rows) names << QString::number(r);
            const auto answer = QMessageBox::warning(
                this, tr("Remove Rows With Content?"),
                tr("Shrinking to %1 px removes rows that have placements or pixels: %2.\n\n"
                   "Undo brings them back.").arg(height).arg(names.join(QStringLiteral(", "))),
                QMessageBox::Ok | QMessageBox::Cancel, QMessageBox::Cancel);
            if (answer != QMessageBox::Ok) return;
        }
    }
    m_session->resize(height);
    ui->statusBar->showMessage(tr("Resized to %1 px").arg(height), 4000);
}

void MainWindow::populateRecentMenu() {
    QMenu *menu = ui->menuOpen_Recent;
    menu->clear();
    const QStringList recent = m_config.recentTilesets();
    if (recent.isEmpty()) {
        menu->addAction(tr("No Recent Tilesets"))->setEnabled(false);
        return;
    }
    for (const QString &path : recent) {
        const bool missing = !QFileInfo(path).isDir();
        QAction *a = menu->addAction(QDir::toNativeSeparators(path) + (missing ? tr(" (missing)") : QString()));
        connect(a, &QAction::triggered, this, [this, path, missing] {
            if (missing) {
                const auto answer = QMessageBox::question(this, tr("Tileset Missing"),
                    tr("\"%1\" no longer exists. Remove it from the list?").arg(QDir::toNativeSeparators(path)));
                if (answer == QMessageBox::Yes) {
                    m_config.removeRecentTileset(path);
                    m_config.save();
                }
                return;
            }
            if (!resolveUnsavedChanges()) return;
            openTilesetFolder(path);
        });
    }
    menu->addSeparator();
    connect(menu->addAction(tr("Clear Recent")), &QAction::triggered, this, [this] {
        m_config.clearRecentTilesets();
        m_config.save();
    });
}

void MainWindow::rememberRecent(const QString &folderPath) {
    m_config.addRecentTileset(folderPath);
    m_config.save();
}

void MainWindow::updateFileActions() {
    const bool open = m_session->isOpen();
    ui->actionSave->setEnabled(open);
    ui->actionSave_As->setEnabled(open);
    ui->actionClose_Tileset->setEnabled(open);
    if (QAction *resize = findChild<QAction *>(QStringLiteral("actionResize_Tileset"))) {
        resize->setEnabled(open);
    }
}

void MainWindow::newTileset() {
    if (!resolveUnsavedChanges()) return;
    NewTilesetDialog dialog(this);
    dialog.setLocation(m_prefs.tilesetsRoot);
    dialog.setHeight(m_prefs.defaultNewHeight);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (!openTilesetFolder(dialog.createdFolderPath())) return;
    ui->statusBar->showMessage(tr("Created %1").arg(QDir::toNativeSeparators(dialog.createdFolderPath())));
}

void MainWindow::openTileset() {
    if (!resolveUnsavedChanges()) return;
    QString start = m_session->folderPath().isEmpty()
        ? m_prefs.tilesetsRoot
        : QFileInfo(m_session->folderPath()).path();
    if (!QDir(start).exists()) {
        start = QDir::homePath();
    }
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Open Tileset Folder"), start);
    if (folder.isEmpty()) {
        return;
    }
    if (openTilesetFolder(folder)) {
        ui->statusBar->showMessage(tr("Opened %1").arg(QDir::toNativeSeparators(m_session->folderPath())), 5000);
    }
}

bool MainWindow::openTilesetFolder(const QString &folderPath) {
    const TilesetFile::LoadResult result = TilesetFile::load(folderPath);
    if (!result.ok) {
        QMessageBox::critical(this, tr("Could Not Open Tileset"), result.error);
        return false;
    }

    m_session->open(result);
    m_hovering = false;
    ui->tilesetView->clearOverlay();
    refreshCanvas();
    ui->stackedWidget->setCurrentWidget(ui->page_Tileset);
    updateWindowTitle();
    updateFileActions();
    rememberRecent(result.folderPath);

    const ImportReport &report = result.report;
    if (report.changedAnything()) {
        QStringList lines;
        if (report.quantizedPixels) {
            lines << tr("%n pixel(s) had colors that weren't multiples of 8 and were rounded down.",
                        nullptr, report.quantizedPixels);
        }
        if (report.alphaZeroPixels) {
            lines << tr("%n fully transparent pixel(s) (alpha 0) became the transparency color.",
                        nullptr, report.alphaZeroPixels);
        }
        if (report.partialAlphaPixels) {
            lines << tr("%n partly transparent pixel(s) were treated as opaque.",
                        nullptr, report.partialAlphaPixels);
        }
        if (report.paddedFromHeightPx) {
            lines << tr("The height was padded from %1 px to %2 px with transparent rows.")
                         .arg(report.paddedFromHeightPx).arg(m_session->pixels().heightPx());
        }
        QMessageBox box(QMessageBox::Information, tr("Tileset Colors Adjusted"),
                        tr("Some pixels in %1 weren't valid 15-bit GBA art and were adjusted. "
                           "The view shows the adjusted colors; saving writes them.").arg(result.name),
                        QMessageBox::Ok, this);
        box.setInformativeText(lines.join(QLatin1Char('\n')));
        box.exec();
    }
    return true;
}

void MainWindow::updateWindowTitle() {
    if (!m_session->isOpen()) {
        setWindowTitle(QStringLiteral("poryset"));
        return;
    }
    setWindowTitle(QStringLiteral("%1%2 \u2014 poryset")
        .arg(m_session->name(), m_session->isModified() ? QStringLiteral("*") : QString()));
}

// ---------------------------------------------------------------------------
// Status bar

void MainWindow::showPixelInfo() {
    const MetatileGrid &grid = m_session->pixels();
    if (!m_hovering || grid.isNull() || !grid.containsPx(m_hoverPixel.x(), m_hoverPixel.y())) {
        clearPixelInfo();
        return;
    }
    const QPoint pixel = m_hoverPixel;
    const int col = pixel.x() / kMetatileDim;
    const int row = pixel.y() / kMetatileDim;
    const int index = row * grid.widthMetatiles() + col;

    m_positionLabel->setText(QStringLiteral("x %1, y %2").arg(pixel.x(), 4).arg(pixel.y(), 4));
    m_metatileLabel->setText(QStringLiteral("metatile #%1 (%2,%3)").arg(index).arg(col).arg(row));

    QStringList colors;
    for (int i = 0; i < kLayerCount; ++i) {
        const Layer layer = kAllLayers[i];
        const GbaColor c = grid.pixel(layer, pixel.x(), pixel.y());
        colors << QStringLiteral("%1 %2").arg(QLatin1String(kShortLayerNames[i]),
                                              c.isTransparent() ? QStringLiteral("transparent") : c.toHex());
    }
    m_colorsLabel->setText(colors.join(QStringLiteral("  ")));
}

void MainWindow::clearPixelInfo() {
    m_positionLabel->setText(QString());
    m_metatileLabel->setText(QString());
    m_colorsLabel->setText(QString());
}
