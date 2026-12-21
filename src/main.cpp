#include "core/AppConfig.h"
#include "theme/ThemeManager.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("InkDesk"));
    app.setApplicationDisplayName(QStringLiteral("InkDesk - 墨纸书台"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setOrganizationName(QStringLiteral("Starrim"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption smokeOpt(QStringLiteral("smoke-screenshots"),
                                QStringLiteral("Render multi-view Dawn/Dusk screenshots and exit"),
                                QStringLiteral("dir"));
    parser.addOption(smokeOpt);
    parser.process(app);

    // Smoke-test runs want instant, deterministic switches: the cross-fade
    // overlay checks this property and skips itself entirely.
    if (parser.isSet(smokeOpt)) {
        app.setProperty("inkdeskSmokeMode", true);
    }

    const inkdesk::AppConfig cfg = inkdesk::AppConfig::load();
    app.setFont(inkdesk::ThemeManager::uiFont(13));
    auto& theme = inkdesk::ThemeManager::instance();
    if (theme.mode() == cfg.themeMode) theme.applyStyleSheetNow();
    else theme.setMode(cfg.themeMode, false);

    inkdesk::MainWindow win(cfg);
    if (parser.isSet(smokeOpt)) win.setAttribute(Qt::WA_DontShowOnScreen);
    win.show();

    if (parser.isSet(smokeOpt)) {
        win.captureSmokeScreenshots(parser.value(smokeOpt));
    }

    return app.exec();
}
