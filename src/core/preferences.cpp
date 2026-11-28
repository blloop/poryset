#include "core/preferences.h"

#include "core/tilesetscaffold.h"

namespace poryset {

namespace {
const QString kTilesetsRoot = QStringLiteral("tilesets_root");
const QString kDefaultNewHeight = QStringLiteral("default_new_height");
const QString kDefaultZoom = QStringLiteral("default_zoom");
const QString kEditorDefaultZoom = QStringLiteral("editor_default_zoom");
const QString kGridMode = QStringLiteral("grid_mode");
const QString kGridColor = QStringLiteral("grid_color");
const QString kTransparentDisplay = QStringLiteral("transparent_display");
const QString kPickerScale = QStringLiteral("picker_scale");
const QString kShowLinkStatus = QStringLiteral("show_link_status");

int intIn(const Config &config, const QString &key, int fallback, int min, int max) {
    const int v = config.intValue(key, fallback);
    return (v >= min && v <= max) ? v : fallback;
}
} // namespace

Preferences Preferences::defaults() {
    Preferences p;
    p.tilesetsRoot = defaultTilesetsRoot();
    p.gridColor = QColor(0, 0, 0, 0x80);
    return p;
}

Preferences Preferences::load(const Config &config) {
    const Preferences d = defaults();
    Preferences p = d;
    const QString root = config.value(kTilesetsRoot).trimmed();
    p.tilesetsRoot = root.isEmpty() ? d.tilesetsRoot : root;

    const int height = config.intValue(kDefaultNewHeight, d.defaultNewHeight);
    p.defaultNewHeight = isValidTilesetHeight(height) ? height : d.defaultNewHeight;

    p.defaultZoom = intIn(config, kDefaultZoom, d.defaultZoom, 1, 16);
    p.editorDefaultZoom = intIn(config, kEditorDefaultZoom, d.editorDefaultZoom, 1, 16);

    const int grid = config.intValue(kGridMode, d.gridMode);
    p.gridMode = (grid == 8 || grid == 16) ? grid : d.gridMode;

    const QColor color(config.value(kGridColor));
    p.gridColor = color.isValid() ? color : d.gridColor;

    const QString display = config.value(kTransparentDisplay).trimmed().toLower();
    p.transparentDisplay = display == QLatin1String("checkerboard") ? TransparentDisplay::Checkerboard
                                                                    : TransparentDisplay::Magenta;

    p.pickerScale = intIn(config, kPickerScale, d.pickerScale, 1, 4);
    p.showLinkStatus = intIn(config, kShowLinkStatus, 1, 0, 1) != 0;
    return p;
}

void Preferences::save(Config &config) const {
    config.setValue(kTilesetsRoot, tilesetsRoot);
    config.setValue(kDefaultNewHeight, QString::number(defaultNewHeight));
    config.setValue(kDefaultZoom, QString::number(defaultZoom));
    config.setValue(kEditorDefaultZoom, QString::number(editorDefaultZoom));
    config.setValue(kGridMode, QString::number(gridMode));
    config.setValue(kGridColor, gridColor.name(QColor::HexArgb));
    config.setValue(kTransparentDisplay, transparentDisplay == TransparentDisplay::Checkerboard
                                             ? QStringLiteral("checkerboard") : QStringLiteral("magenta"));
    config.setValue(kPickerScale, QString::number(pickerScale));
    config.setValue(kShowLinkStatus, showLinkStatus ? QStringLiteral("1") : QStringLiteral("0"));
}

bool Preferences::operator==(const Preferences &o) const {
    return tilesetsRoot == o.tilesetsRoot && defaultNewHeight == o.defaultNewHeight && defaultZoom == o.defaultZoom
        && editorDefaultZoom == o.editorDefaultZoom && gridMode == o.gridMode && gridColor == o.gridColor
        && transparentDisplay == o.transparentDisplay && pickerScale == o.pickerScale
        && showLinkStatus == o.showLinkStatus;
}

} // namespace poryset
