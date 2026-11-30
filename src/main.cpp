#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char *argv[]) {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QApplication app(argc, argv);
    // Only the application name is set, so app data lives in ".../poryset/"
    // (e.g. ~/Library/Application Support/poryset on macOS).
    QApplication::setApplicationName(QStringLiteral("poryset"));
    QApplication::setApplicationVersion(QStringLiteral(PORYSET_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/images/poryset.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Tileset asset manager for porytiles and porymap."));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption libraryOption(QStringLiteral("library"),
                                     QStringLiteral("Use this tilemap image instead of the default tilemap.png."),
                                     QStringLiteral("file"));
    parser.addOption(libraryOption);
    QCommandLineOption configOption(QStringLiteral("config"),
                                    QStringLiteral("Use this settings file instead of the default one."),
                                    QStringLiteral("file"));
    parser.addOption(configOption);
    parser.addPositionalArgument(QStringLiteral("tileset"),
                                 QStringLiteral("Optional tileset folder to open at startup."),
                                 QStringLiteral("[tileset]"));
    parser.process(app);

    QString libraryPath = parser.value(libraryOption);
    if (!libraryPath.isEmpty()) {
        libraryPath = QFileInfo(libraryPath).absoluteFilePath();
    }
    QString configPath = parser.value(configOption);
    if (!configPath.isEmpty()) {
        configPath = QFileInfo(configPath).absoluteFilePath();
    }
    MainWindow window(libraryPath, configPath);
    window.show();
    const QStringList args = parser.positionalArguments();
    if (!args.isEmpty()) {
        window.openTilesetFolder(args.first());
    }
    return app.exec();
}
