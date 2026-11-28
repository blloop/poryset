#ifndef PREFERENCES_H
#define PREFERENCES_H

#include "core/compositor.h"
#include "core/config.h"

#include <QColor>
#include <QString>

namespace poryset {

// The user-changeable defaults (Edit > Preferences…), stored in poryset.cfg.
// A value the app can't use (e.g. grid_mode=12) falls back to its default.
struct Preferences {
    QString tilesetsRoot;      // tilesets_root: where New and Save As start
    int defaultNewHeight = 256; // default_new_height: New dialog height (px, multiple of 64)
    int defaultZoom = 4;        // default_zoom: main canvas start / Reset Zoom (1-16)
    int editorDefaultZoom = 8;  // editor_default_zoom: Prefab Editor canvas (1-16)
    int gridMode = 16;          // grid_mode: 16 or 8
    QColor gridColor;           // grid_color: #AARRGGBB
    TransparentDisplay transparentDisplay = TransparentDisplay::Magenta; // transparent_display
    int pickerScale = 2;        // picker_scale: thumbnail scale in the pickers (1-4)
    bool showLinkStatus = true; // show_link_status: part 10 borders

    static Preferences defaults();
    static Preferences load(const Config &config);
    void save(Config &config) const;

    bool operator==(const Preferences &o) const;
    bool operator!=(const Preferences &o) const { return !(*this == o); }
};

} // namespace poryset

#endif // PREFERENCES_H
