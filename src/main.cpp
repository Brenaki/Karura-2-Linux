// karura2 — remaps the keys of the Redragon K502 Karura 2, with a profile per
// app, from a window or the command line, through a small user service.

#include <QCoreApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTimer>
#include <QUrl>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

#include "backend.h"
#include "cli.h"
#include "config.h"
#include "daemon.h"
#include "hyprland.h"
#include "theme.h"
#include "translator.h"

namespace {

int signalPipe[2];

// systemd stops the service with SIGTERM. Quitting the event loop, rather
// than dying on the spot, lets every held key be released and the virtual
// keyboard removed; dying would only let the grab go.
int runDaemon(QCoreApplication &app) {
    QTextStream err(stderr);
    karura2::Daemon daemon(karura2::configPath());
    QString error;
    if (!daemon.start(&error)) {
        err << error << "\n";
        return 1;
    }
    karura2::HyprlandEvents events;
    daemon.followHyprland(&events);
    QObject::connect(&daemon, &karura2::Daemon::panicked, &app, [&app, &err] {
        err << "Both Ctrl keys and Esc: letting go of the keyboard.\n";
        err.flush();
        app.exit(0);
    });

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, signalPipe) == 0) {
        auto handler = [](int) {
            const char byte = 1;
            if (::write(signalPipe[0], &byte, 1) < 0) {
            }
        };
        std::signal(SIGTERM, handler);
        std::signal(SIGINT, handler);
        auto *notifier = new QSocketNotifier(signalPipe[1], QSocketNotifier::Read, &app);
        QObject::connect(notifier, &QSocketNotifier::activated, &app, &QCoreApplication::quit);
    }
    return app.exec();
}

} // namespace

int main(int argc, char *argv[]) {
    // Every command but `open` runs without a display, and without starting
    // a GUI at all, so it works over SSH, from scripts and as a service.
    if (argc < 2 || qstrcmp(argv[1], "open") != 0) {
        QCoreApplication app(argc, argv);
        app.setApplicationName("karura2");
        app.setApplicationVersion("0.1.0");
        const QStringList arguments = app.arguments().mid(1);
        QTextStream out(stdout), err(stderr);
        if (arguments.contains("--version")) {
            out << "karura2 " << app.applicationVersion() << "\n";
            return 0;
        }
        if (arguments.value(0) == "daemon")
            return runDaemon(app);
        return karura2::runCli(arguments, out, err, karura2::configPath());
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("karura2");
    app.setApplicationVersion("0.1.0");

    // Matches the window to karura2.desktop, so the compositor (Wayland
    // app_id) and the launcher pick up the installed icon. The compiled-in
    // copy covers a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("karura2");
    app.setWindowIcon(QIcon::fromTheme("karura2", QIcon(":/karura2.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    // KARURA2_DEMO=1 shows the window with made-up remaps and shortcuts, for
    // screenshots, without touching the real config.
    const bool demo = qEnvironmentVariableIsSet("KARURA2_DEMO");
    QTemporaryDir demoDir;
    Backend backend(demo ? demoDir.filePath("config.json") : karura2::configPath(), !demo);
    if (demo) {
        backend.setLayout("br");
        backend.setBinds(karura2::parseBinds(R"([
            {"modmask":64,"key":"RETURN","keycode":0,"description":"Terminal"},
            {"modmask":65,"key":"RETURN","keycode":0,"description":"Browser"},
            {"modmask":64,"key":"ESCAPE","keycode":0,"description":"System menu"},
            {"modmask":64,"key":"SPACE","keycode":0,"description":"Apps"},
            {"modmask":64,"key":"W","keycode":0,"description":"Close window"}])"));
        backend.select(58);
        backend.setTarget(1);
        backend.addProfile("Games", "steam_app_.* cs2");
        backend.select(125);
        backend.disableKey();
        backend.select(58);
        backend.save();
        backend.setServiceStatus({{"running", true}, {"keyboard", "connected"}, {"app", "cs2"}, {"profile", "Games"}, {"remapped", 2}});
    }

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
