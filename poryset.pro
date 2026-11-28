#-------------------------------------------------
#
# poryset — tileset asset manager for porytiles/porymap
#
#-------------------------------------------------

QT += core gui widgets

TARGET = poryset
TEMPLATE = app
VERSION = 0.1.0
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
    src/ui/filltabbar.cpp \
    src/ui/gbacolorpicker.cpp \
    src/ui/librarypicker.cpp \
    src/ui/newprefabdialog.cpp \
    src/ui/newtilesetdialog.cpp \
    src/ui/prefabeditor.cpp \
    src/ui/preferencesdialog.cpp \
    src/ui/resizetilesetdialog.cpp \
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
    include/ui/filltabbar.h \
    include/ui/gbacolorpicker.h \
    include/ui/librarypicker.h \
    include/ui/newprefabdialog.h \
    include/ui/newtilesetdialog.h \
    include/ui/prefabeditor.h \
    include/ui/preferencesdialog.h \
    include/ui/resizetilesetdialog.h \
    include/ui/tilesetsession.h \
    include/ui/tilesetview.h \
    include/ui/viewcontrolsbar.h \
    include/ui/viewstate.h

FORMS += forms/mainwindow.ui \
    forms/newprefabdialog.ui \
    forms/newtilesetdialog.ui \
    forms/prefabeditor.ui
