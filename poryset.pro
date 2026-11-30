#-------------------------------------------------
#
# poryset — tileset asset manager for porytiles/porymap
#
#-------------------------------------------------

QT += core gui widgets

TARGET = poryset
TEMPLATE = app
VERSION = 0.2.0
DEFINES += PORYSET_VERSION=\\\"$$VERSION\\\"

CONFIG += c++17
!msvc: QMAKE_CXXFLAGS += -Wall

INCLUDEPATH += include

RESOURCES += resources/images.qrc

# App icon and bundle identifier (macOS: io.github.poryset.poryset).
ICON = resources/poryset.icns
QMAKE_TARGET_BUNDLE_PREFIX = io.github.poryset

# Works around a Qt 6.10 header that fails to compile on Apple Silicon with Xcode 26.4+.
macx: QMAKE_CXXFLAGS += -include $$PWD/include/macos_prefix.h

# Windows: the .exe icon and its Properties > Details version info.
RC_ICONS = resources/poryset.ico
QMAKE_TARGET_PRODUCT = poryset
QMAKE_TARGET_DESCRIPTION = poryset
QMAKE_TARGET_COPYRIGHT = LGPL-3.0
# Sources contain UTF-8 text (…, ×); MSVC needs to be told.
msvc: QMAKE_CXXFLAGS += /utf-8
# MinGW with a static Qt (how releases are built): link the C++ runtime in too,
# so poryset.exe is a single file that needs no DLLs beside it.
win32-g++:contains(QT_CONFIG, static) {
    QMAKE_LFLAGS += -static
    # poryset only reads and writes PNG, which is built into Qt. Leaving out the other
    # image format plugins (TIFF, WebP, JPEG, SVG, ...) and the SVG icon engine keeps
    # their libraries out of the link and the .exe smaller.
    QTPLUGIN.imageformats = -
    QTPLUGIN.iconengines = -
    # Static libraries that depend on each other in a circle (harfbuzz <-> freetype)
    # or that Qt doesn't list (iconv, for libintl) need another pass at the end,
    # followed by the Windows libraries they call: rpcrt4 (harfbuzz's UuidCreate),
    # bcrypt (OpenSSL's BCryptGenRandom), and the rest of what OpenSSL and glib use.
    QMAKE_LIBS += -lharfbuzz -lfreetype -lgraphite2 -lpng16 -lbz2 -lbrotlidec -lbrotlicommon \
                  -lglib-2.0 -lintl -liconv -lpcre2-8 -lz \
                  -lrpcrt4 -lbcrypt -lcrypt32 -lws2_32 -lole32 -luuid -lshlwapi -lwinmm -luser32 -ladvapi32 -lgdi32
}

SOURCES += src/main.cpp \
    src/mainwindow.cpp \
    src/core/compositor.cpp \
    src/core/config.cpp \
    src/core/gbacolor.cpp \
    src/core/library.cpp \
    src/core/metatile.cpp \
    src/core/paintops.cpp \
    src/core/preferences.cpp \
    src/core/tilesetfile.cpp \
    src/core/tilesetimage.cpp \
    src/core/tilesetmap.cpp \
    src/core/tilesetscaffold.cpp \
    src/ui/gbacolorpicker.cpp \
    src/ui/importwindow.cpp \
    src/ui/tilemappicker.cpp \
    src/ui/newtilesetdialog.cpp \
    src/ui/preferencesdialog.cpp \
    src/ui/resizetilesetdialog.cpp \
    src/ui/tilemapeditor.cpp \
    src/ui/tilesetsession.cpp \
    src/ui/tilesetview.cpp \
    src/ui/viewcontrolsbar.cpp \
    src/ui/viewstate.cpp

HEADERS += include/mainwindow.h \
    include/core/compositor.h \
    include/core/config.h \
    include/core/gbacolor.h \
    include/core/library.h \
    include/core/metatile.h \
    include/core/paintops.h \
    include/core/preferences.h \
    include/core/tilesetfile.h \
    include/core/tilesetimage.h \
    include/core/tilesetmap.h \
    include/core/tilesetscaffold.h \
    include/ui/gbacolorpicker.h \
    include/ui/importwindow.h \
    include/ui/tilemappicker.h \
    include/ui/newtilesetdialog.h \
    include/ui/preferencesdialog.h \
    include/ui/resizetilesetdialog.h \
    include/ui/tilemapeditor.h \
    include/ui/tilesetsession.h \
    include/ui/tilesetview.h \
    include/ui/viewcontrolsbar.h \
    include/ui/viewstate.h

FORMS += forms/mainwindow.ui \
    forms/newtilesetdialog.ui \
    forms/tilemapeditor.ui
