#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "core/compositor.h"
#include "core/library.h"
#include "core/tilesetfile.h"
#include "core/tilesetimage.h"
#include "core/tilesetscaffold.h"
#include "ui/librarypicker.h"
#include "ui/newtilesetdialog.h"
#include "ui/prefabeditor.h"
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

// "1 placed metatile" / "4 placed metatiles" (no translation files are loaded, so tr()'s %n plurals don't apply).
QString placedMetatiles(int n) {
    return n == 1 ? MainWindow::tr("1 placed metatile") : MainWindow::tr("%1 placed metatiles").arg(n);
}
}

MainWindow::MainWindow(const QString &libraryPath, const QString &configPath, QWidget *parent)
    : QMainWindow(parent),
      ui(new Ui::MainWindow),
      m_config(configPath.isEmpty() ? Config::defaultFilePath() : configPath),
      m_library(new Library(libraryPath.isEmpty() ? Library::defaultFilePath() : libraryPath, this)),
      m_session(new TilesetSession(m_library, this)),
      m_viewState(new ViewState(this)),
      m_positionLabel(new QLabel(this)),
      m_metatileLabel(new QLabel(this)),
      m_colorsLabel(new QLabel(this)),
      m_linksLabel(new QLabel(this)),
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
    ui->splitter_Main->setSizes({ width() - kContextPanelDefaultWidth, kContextPanelDefaultWidth });
    updateContextPanelMaxWidth();

    // Metatiles / Prefabs picker (filled once the library is loaded below).
    ui->libraryPicker->setEmptyHint(tr("Nothing here yet. Open the Prefab Editor to make one."));

    // Status bar readout of the hovered pixel, plus the zoom.
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    for (QLabel *label : { m_positionLabel, m_metatileLabel, m_colorsLabel, m_linksLabel, m_zoomLabel }) {
        label->setFont(mono);
        ui->statusBar->addPermanentWidget(label);
    }
    m_linksLabel->setObjectName(QStringLiteral("label_Links"));
    clearPixelInfo();

    setUpViewControls();
    setUpPlacement();

    // Prefab Editor: the context panel button and Tools > Prefab Editor (Ctrl+E).
    connect(ui->pushButton_PrefabEditor, &QPushButton::clicked, this, &MainWindow::openPrefabEditor);
    connect(ui->actionPrefab_Editor, &QAction::triggered, this, &MainWindow::openPrefabEditor);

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
    ui->libraryPicker->setLibrary(m_library);
    if (!m_library->loadWarnings().isEmpty()) {
        QTimer::singleShot(0, this, [this] {
            QMessageBox box(QMessageBox::Warning, tr("Library Problems"),
                            tr("There were problems reading the prefab library at %1.")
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

void MainWindow::openPrefabEditor() {
    if (!m_prefabEditor) {
        m_prefabEditor = new PrefabEditor(m_library, this);
        m_prefabEditor->applyPreferences(m_prefs.editorDefaultZoom, m_prefs.gridColor, m_prefs.pickerScale);
    }
    m_prefabEditor->show();
    m_prefabEditor->raise();
    m_prefabEditor->activateWindow();
    // With something selected in the context panel, open it for editing.
    if (!ui->libraryPicker->selectedId().isNull()) {
        m_prefabEditor->openItem(ui->libraryPicker->selectedKind(), ui->libraryPicker->selectedId());
    }
}

void MainWindow::closeEvent(QCloseEvent *event) {
    // Give the Prefab Editor a chance to keep an unsaved draft, then the tileset.
    if (m_prefabEditor && m_prefabEditor->isVisible() && !m_prefabEditor->close()) {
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
    everythingChanged.showLinkStatus = !m_prefs.showLinkStatus;
    applyPreferences(everythingChanged);
    m_viewState->setZoom(m_config.intValue(QStringLiteral("zoom"), m_prefs.defaultZoom));
}

void MainWindow::saveWindowSettings() {
    m_config.setValue(QStringLiteral("window_geometry"), QString::fromLatin1(saveGeometry().toBase64()));
    m_config.setValue(QStringLiteral("window_state"), QString::fromLatin1(saveState().toBase64()));
    m_config.setValue(QStringLiteral("splitter_state"), QString::fromLatin1(ui->splitter_Main->saveState().toBase64()));
    m_config.setValue(QStringLiteral("zoom"), QString::number(m_viewState->zoom()));
    // The grid, transparent display and link-status choices made from the menus are remembered too.
    m_prefs.gridMode = static_cast<int>(m_viewState->gridMode());
    m_prefs.transparentDisplay = m_viewState->transparentDisplay();
    m_prefs.showLinkStatus = !m_showLinkStatus || m_showLinkStatus->isChecked();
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
               "metatiles and prefabs and writes the bottom, middle and top layer images that porytiles compiles.</p>"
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
    if (m_showLinkStatus && m_prefs.showLinkStatus != changedFrom.showLinkStatus) {
        m_showLinkStatus->setChecked(m_prefs.showLinkStatus);
    }
    ui->tilesetView->setGridColor(m_prefs.gridColor);
    ui->libraryPicker->setScale(m_prefs.pickerScale);
    if (m_prefabEditor) {
        m_prefabEditor->applyPreferences(m_prefs.editorDefaultZoom, m_prefs.gridColor, m_prefs.pickerScale);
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
        "  bottom.png, middle.png, top.png   the three layers porytiles reads\n"
        "  poryset/tileset.json              poryset's own placement data; porytiles ignores it\n").arg(folder);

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
    // The top bar (layer toggles, Place on, grid, zoom box) edits m_viewState directly.
    ui->viewControlsBar->setViewState(m_viewState);
    ui->viewControlsBar->setActiveLayerSelectorVisible(true);

    // View > Grid.
    auto *gridGroup = new QActionGroup(this);
    gridGroup->addAction(ui->actionGrid_16x16);
    gridGroup->addAction(ui->actionGrid_8x8);
    connect(ui->actionGrid_16x16, &QAction::triggered, this, [this] { m_viewState->setGridMode(GridMode::Grid16); });
    connect(ui->actionGrid_8x8, &QAction::triggered, this, [this] { m_viewState->setGridMode(GridMode::Grid8); });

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
        ui->libraryPicker->setTransparentDisplay(display);
    });
    connect(m_viewState, &ViewState::gridModeChanged, this, [this](GridMode mode) {
        ui->tilesetView->setGridSpacing(static_cast<int>(mode));
        syncViewControls();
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
    const bool grid16 = m_viewState->gridMode() == GridMode::Grid16;
    ui->actionGrid_16x16->setChecked(grid16);
    ui->actionGrid_8x8->setChecked(!grid16);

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
    ui->tilesetView->setImage(compose(m_session->resolved(), m_viewState->layers(), m_viewState->transparentDisplay()));
}

// ---------------------------------------------------------------------------
// Placement: the always-on prefab tool.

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
    QAction *deselect = tilesetMenu->addAction(tr("Deselect Prefab"));
    deselect->setObjectName(QStringLiteral("actionDeselect"));
    deselect->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(deselect, &QAction::triggered, ui->libraryPicker, &LibraryPicker::clearSelection);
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

    connect(ui->libraryPicker, &LibraryPicker::selectionChanged, this, [this] {
        updatePreview();
        updateCanvasCursor();
    });
    connect(m_session, &TilesetSession::contentChanged, this, [this] {
        refreshCanvas();
        updatePreview();
        showPixelInfo();
        updateLinkStatus();
    });

    // Link status (part 10): a banner under the top bar, and View > Show Link Status for the cell markers.
    m_linkBanner = new QLabel(this);
    m_linkBanner->setObjectName(QStringLiteral("label_LinkBanner"));
    m_linkBanner->setWordWrap(true);
    m_linkBanner->setStyleSheet(QStringLiteral("background: #fff3cd; color: #5c4400; padding: 4px 8px;"));
    m_linkBanner->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    m_linkBanner->hide();
    ui->verticalLayout_Tileset->insertWidget(1, m_linkBanner);
    ui->menuView->addSeparator();
    m_showLinkStatus = ui->menuView->addAction(tr("Show &Link Status"));
    m_showLinkStatus->setObjectName(QStringLiteral("actionShow_Link_Status"));
    m_showLinkStatus->setCheckable(true);
    m_showLinkStatus->setChecked(true);
    connect(m_showLinkStatus, &QAction::toggled, this, [this](bool on) {
        m_prefs.showLinkStatus = on;
        updateLinkStatus();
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
        ui->statusBar->showMessage(tr("%1 is hidden — show it to place prefabs").arg(layerName(layer)), 4000);
        return true;
    }
    return false;
}

void MainWindow::updateCanvasCursor() {
    const bool hidden = !m_viewState->isLayerVisible(m_viewState->activeLayer());
    ui->tilesetView->viewport()->setCursor(hidden ? Qt::ForbiddenCursor : Qt::CrossCursor);
}

void MainWindow::updatePreview() {
    const QUuid id = ui->libraryPicker->selectedId();
    const DraftSave::Kind kind = ui->libraryPicker->selectedKind();
    const QSize size = id.isNull() ? QSize() : m_session->itemSize(kind, id);
    if (!m_session->isOpen() || !m_hovering || !size.isValid()) {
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
    const bool fits = m_session->map().fits(cx, cy, size.width(), size.height());
    const LayerGrid item = m_session->itemPixels(kind, id);

    QImage image;
    if (fits) {
        // What the footprint will look like: the item on the active layer, stacked
        // with the cells' other (visible) layers.
        MetatileGrid footprint(size.width(), size.height());
        for (int dy = 0; dy < size.height(); ++dy) {
            for (int dx = 0; dx < size.width(); ++dx) {
                MetatilePixels cell = m_session->resolved().metatile(cx + dx, cy + dy);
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
    const QUuid id = ui->libraryPicker->selectedId();
    if (id.isNull()) {
        ui->statusBar->showMessage(tr("Select a metatile or prefab in the panel on the right to place it."), 4000);
        return;
    }
    if (activeLayerBlocked()) return;
    const int cx = pixel.x() / kMetatileDim, cy = pixel.y() / kMetatileDim;
    if (!m_session->place(cx, cy, m_viewState->activeLayer(), ui->libraryPicker->selectedKind(), id)) {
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
    // On macOS the menu bar is shared; if the Prefab Editor is the active window,
    // Cmd+S means "save the prefab".
    if (m_prefabEditor && QApplication::activeWindow() == m_prefabEditor) {
        if (QAction *editorSave = m_prefabEditor->findChild<QAction *>(QStringLiteral("actionSave"))) {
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
    if (m_session->isReadOnly()) {
        return saveTilesetAs();
    }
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
    const int current = m_session->resolved().heightPx();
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
    ui->actionSave->setEnabled(open && !m_session->isReadOnly());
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
    // Write the (empty) mapping straight away, so the folder is a complete poryset tileset.
    QString error;
    if (!m_session->save(&error)) {
        QMessageBox::warning(this, tr("Could Not Save Tileset"), error);
    }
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
                         .arg(report.paddedFromHeightPx).arg(m_session->resolved().heightPx());
        }
        QMessageBox box(QMessageBox::Information, tr("Tileset Colors Adjusted"),
                        tr("Some pixels in %1 weren't valid 15-bit GBA art and were adjusted. "
                           "The view shows the adjusted colors; saving writes them.").arg(result.name),
                        QMessageBox::Ok, this);
        box.setInformativeText(lines.join(QLatin1Char('\n')));
        box.exec();
    }
    resolveExternalEdits();
    if (result.readOnly) {
        QMessageBox::warning(this, tr("Opened Read-Only"),
                             tr("%1\n\nThe tileset's pixels are shown, but Save is turned off so the mapping file "
                                "isn't overwritten. Use Save As to save a copy.").arg(result.readOnlyReason));
    } else if (!result.warnings.isEmpty()) {
        QMessageBox::information(this, tr("Tileset Opened"), result.warnings.join(QStringLiteral("\n\n")));
    }
    return true;
}

void MainWindow::resolveExternalEdits() {
    const int count = m_session->linkStats().externallyEdited;
    if (count == 0) return;
    QMessageBox box(QMessageBox::Question, tr("Edited Outside poryset"),
                    (count == 1 ? tr("%1 in %2 was changed outside poryset since the last save.")
                                : tr("%1 in %2 were changed outside poryset since the last save."))
                        .arg(placedMetatiles(count), m_session->name()),
                    QMessageBox::NoButton, this);
    box.setInformativeText(tr("Keep External Edits keeps the PNG pixels and unlinks those cells from the library "
                              "(you can undo this). Use Library Version keeps the links, and the next Save "
                              "overwrites the outside edits."));
    QPushButton *keep = box.addButton(tr("Keep External Edits"), QMessageBox::AcceptRole);
    QPushButton *library = box.addButton(tr("Use Library Version"), QMessageBox::DestructiveRole);
    box.setDefaultButton(keep);
    box.exec();
    if (box.clickedButton() == library) {
        m_session->useLibraryVersion();
    } else {
        Q_UNUSED(keep);
        m_session->keepExternalEdits();
    }
}

void MainWindow::updateLinkStatus() {
    if (!m_linkBanner) return;
    if (!m_session->isOpen()) {
        m_linkBanner->hide();
        ui->tilesetView->setCellMarks({});
        return;
    }
    const TilesetSession::LinkStats stats = m_session->linkStats();
    QStringList lines;
    if (stats.outOfDate) {
        lines << tr("%1 changed in the library since the last save. Save to update the PNGs.")
                     .arg(placedMetatiles(stats.outOfDate));
    }
    if (stats.externallyEdited) {
        lines << (stats.externallyEdited == 1 ? tr("%1 was changed outside poryset since the last save.")
                                              : tr("%1 were changed outside poryset since the last save."))
                     .arg(placedMetatiles(stats.externallyEdited));
    }
    if (stats.detached) {
        lines << (stats.detached == 1 ? tr("%1 links to a deleted library item. Its last saved pixels are kept.")
                                      : tr("%1 link to deleted library items. Their last saved pixels are kept."))
                     .arg(placedMetatiles(stats.detached));
    }
    m_linkBanner->setText(lines.join(QLatin1Char('\n')));
    m_linkBanner->setVisible(!lines.isEmpty());

    QVector<TilesetView::CellMark> marks;
    if (m_showLinkStatus && m_showLinkStatus->isChecked() && (stats.outOfDate || stats.externallyEdited || stats.detached)) {
        const TilesetMap &map = m_session->map();
        for (int cy = 0; cy < map.heightMetatiles(); ++cy) {
            for (int cx = 0; cx < map.widthMetatiles(); ++cx) {
                bool orange = false, red = false;
                for (Layer layer : kAllLayers) {
                    switch (m_session->linkState(cx, cy, layer)) {
                    case LinkState::OutOfDate:        orange = true; break;
                    case LinkState::ExternallyEdited:
                    case LinkState::Detached:         red = true; break;
                    default: break;
                    }
                }
                if (red || orange) marks.append({ QPoint(cx, cy), red });
            }
        }
    }
    ui->tilesetView->setCellMarks(marks);
}

void MainWindow::updateWindowTitle() {
    if (!m_session->isOpen()) {
        setWindowTitle(QStringLiteral("poryset"));
        return;
    }
    setWindowTitle(QStringLiteral("%1%2%3 \u2014 poryset")
        .arg(m_session->name(),
             m_session->isModified() ? QStringLiteral("*") : QString(),
             m_session->isReadOnly() ? tr(" (read-only)") : QString()));
}

// ---------------------------------------------------------------------------
// Status bar

void MainWindow::showPixelInfo() {
    const MetatileGrid &grid = m_session->resolved();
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

    QStringList colors, links;
    for (int i = 0; i < kLayerCount; ++i) {
        const Layer layer = kAllLayers[i];
        const GbaColor c = grid.pixel(layer, pixel.x(), pixel.y());
        colors << QStringLiteral("%1 %2").arg(QLatin1String(kShortLayerNames[i]),
                                              c.isTransparent() ? QStringLiteral("transparent") : c.toHex());
        const QString marker = layer == m_viewState->activeLayer() ? QStringLiteral("▸") : QString();
        links << QStringLiteral("%1%2: %3").arg(marker, QLatin1String(kShortLayerNames[i]), m_session->describe(col, row, layer));
    }
    m_colorsLabel->setText(colors.join(QStringLiteral("  ")));
    m_linksLabel->setText(links.join(QStringLiteral(" · ")));
}

void MainWindow::clearPixelInfo() {
    m_positionLabel->setText(QString());
    m_metatileLabel->setText(QString());
    m_colorsLabel->setText(QString());
    m_linksLabel->setText(QString());
}
