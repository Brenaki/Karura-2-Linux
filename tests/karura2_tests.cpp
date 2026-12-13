#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "cli.h"
#include "config.h"
#include "daemon.h"
#include "evdev.h"
#include "hyprland.h"
#include "keycaps.h"
#include "keys.h"
#include "remapper.h"
#include "servicestatus.h"

#include <linux/input-event-codes.h>
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

using namespace karura2;

// A keyboard node the test types on.
class FakeSource : public Source {
    Q_OBJECT
public:
    using Source::Source;
    void type(const QVector<InputEvent> &events) { emit this->events(events); }
    void unplug() { emit lost(); }
    void setLeds(const QVector<InputEvent> &leds) override { this->leds += leds; }
    QVector<InputEvent> leds;
};

// The virtual keyboard, recording what it was sent.
class FakeSink : public Sink {
    Q_OBJECT
public:
    explicit FakeSink(QVector<InputEvent> *sent) : m_sent(sent) {}
    void send(const QVector<InputEvent> &events) override { *m_sent += events; }
    void compositorSetsLeds(const QVector<InputEvent> &leds) { emit this->leds(leds); }

private:
    QVector<InputEvent> *m_sent;
};

namespace {

// QTest::keyClicks takes widgets only; this types into a Quick window.
void typeText(QWindow *window, const QString &text) {
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

InputEvent press(int code) { return {EV_KEY, quint16(code), 1}; }
InputEvent release(int code) { return {EV_KEY, quint16(code), 0}; }
InputEvent repeat(int code) { return {EV_KEY, quint16(code), 2}; }
InputEvent syn() { return {EV_SYN, SYN_REPORT, 0}; }

// Only the key events, to compare without the SYN_REPORTs around them.
QVector<InputEvent> keysOnly(const QVector<InputEvent> &events) {
    QVector<InputEvent> keys;
    for (const InputEvent &e : events)
        if (e.type == EV_KEY)
            keys.append(e);
    return keys;
}

// Hardware for the daemon with one keyboard node, path, made of fakes.
struct FakeHardware {
    QStringList nodes{"/dev/input/event3"};
    QString openError;
    QPointer<FakeSource> source;
    QPointer<FakeSink> sink;
    QVector<InputEvent> sent;
    QString devRoot;

    Hardware make() {
        Hardware hardware;
        hardware.find = [this] { return nodes; };
        hardware.open = [this](const QString &, QString *error) -> Source * {
            if (!openError.isEmpty()) {
                *error = openError;
                return nullptr;
            }
            source = new FakeSource;
            return source;
        };
        hardware.createSink = [this](QString *) -> Sink * {
            sink = new FakeSink(&sent);
            return sink;
        };
        hardware.devRoot = devRoot;
        return hardware;
    }
};

} // namespace

class Karura2Tests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // The service's socket and Hyprland's go here, never in the real
        // runtime folder.
        QVERIFY(m_runtime.isValid());
        qputenv("XDG_RUNTIME_DIR", m_runtime.path().toUtf8());
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    }

    void keysGoByTheirLinuxNames() {
        QCOMPARE(keyCode("capslock"), KEY_CAPSLOCK);
        QCOMPARE(keyCode("KEY_CAPSLOCK"), KEY_CAPSLOCK);
        QCOMPARE(keyCode("CapsLock"), KEY_CAPSLOCK);
        QCOMPARE(keyCode("caps"), KEY_CAPSLOCK);
        QCOMPARE(keyCode("super"), KEY_LEFTMETA);
        // A digit is the key, not the code.
        QCOMPARE(keyCode("1"), KEY_1);
        QCOMPARE(keyCode("0x3a"), KEY_CAPSLOCK);
        QCOMPARE(keyCode("none"), 0);
        QCOMPARE(keyCode("nope"), -1);
        QCOMPARE(keyName(KEY_CAPSLOCK), QString("capslock"));
        QCOMPARE(keyName(0), QString("none"));
        QCOMPARE(keyName(KEY_VOLUMEUP), QString("volumeup"));
    }

    void configRoundTrips() {
        QTemporaryDir dir;
        const QString path = dir.filePath("sub/config.json");
        QString error;
        // No file yet is the default, not an error.
        Config config = loadConfig(path, &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(config, defaultConfig());

        config.geometry = "ansi";
        config.profiles[0].remap.insert(KEY_CAPSLOCK, KEY_ESC);
        config.profiles.append(Profile{"Games", {"steam_app_.*", "cs2"}, {{KEY_LEFTMETA, 0}}});
        QVERIFY(saveConfig(path, config, &error));
        QCOMPARE(loadConfig(path, &error), config);
        QVERIFY(error.isEmpty());

        // Readable by people: key names, not numbers.
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray text = file.readAll();
        QVERIFY(text.contains("\"capslock\": \"esc\""));
        QVERIFY(text.contains("\"leftmeta\": \"none\""));
    }

    void aBrokenConfigSaysSo() {
        QTemporaryDir dir;
        write(dir.filePath("config.json"), "{ not json");
        QString error;
        QCOMPARE(loadConfig(dir.filePath("config.json"), &error), defaultConfig());
        QVERIFY(error.contains("not valid JSON"));

        // One unknown key is skipped, not the whole file.
        write(dir.filePath("config.json"), R"({"profiles":[{"name":"Default","remap":{"capslock":"esc","nokey":"a"}}]})");
        error.clear();
        const Config config = loadConfig(dir.filePath("config.json"), &error);
        QVERIFY(error.isEmpty());
        QCOMPARE(config.profiles[0].remap, (QMap<int, int>{{KEY_CAPSLOCK, KEY_ESC}}));
    }

    void profilesFollowTheApp() {
        Config config = defaultConfig();
        remapKey(config, 0, KEY_CAPSLOCK, KEY_ESC);
        remapKey(config, 0, KEY_RIGHTCTRL, KEY_COMPOSE);
        config.profiles.append(Profile{"Games", {"steam_app_.*", "cs2"}, {}});
        config.profiles.append(Profile{"Browser", {"firefox"}, {}});
        QCOMPARE(profileFor(config, ""), 0);
        QCOMPARE(profileFor(config, "kitty"), 0);
        QCOMPARE(profileFor(config, "steam_app_730"), 1);
        QCOMPARE(profileFor(config, "CS2"), 1);
        QCOMPARE(profileFor(config, "firefox"), 2);
        // A pattern matches the whole class.
        QCOMPARE(profileFor(config, "firefox-developer"), 0);

        // A profile adds to the default, and can give a key back.
        remapKey(config, 1, KEY_LEFTMETA, 0);
        remapKey(config, 1, KEY_CAPSLOCK, KEY_CAPSLOCK);
        QCOMPARE(effectiveRemap(config, 1), (QMap<int, int>{{KEY_RIGHTCTRL, KEY_COMPOSE}, {KEY_LEFTMETA, 0}}));
        QCOMPARE(effectiveRemap(config, 2), (QMap<int, int>{{KEY_CAPSLOCK, KEY_ESC}, {KEY_RIGHTCTRL, KEY_COMPOSE}}));

        // Mapping a key to what it does anyway leaves no entry.
        remapKey(config, 2, KEY_CAPSLOCK, KEY_ESC);
        QVERIFY(config.profiles[2].remap.isEmpty());
        remapKey(config, 0, KEY_CAPSLOCK, KEY_CAPSLOCK);
        QVERIFY(!config.profiles[0].remap.contains(KEY_CAPSLOCK));
        QCOMPARE(profileIndex(config, "games"), 1);
        QCOMPARE(profileIndex(config, "nope"), -1);
    }

    void remapperTranslatesAndNeverSticks() {
        Remapper remapper;
        remapper.setRemap({{KEY_CAPSLOCK, KEY_ESC}, {KEY_LEFTMETA, 0}});
        QCOMPARE(remapper.feed(press(KEY_CAPSLOCK)), (QVector<InputEvent>{press(KEY_ESC)}));
        QCOMPARE(remapper.feed(repeat(KEY_CAPSLOCK)), (QVector<InputEvent>{repeat(KEY_ESC)}));
        // The map changes while the key is held (another window came to
        // the front): its release still lets go of Esc.
        remapper.setRemap({});
        QCOMPARE(remapper.feed(release(KEY_CAPSLOCK)), (QVector<InputEvent>{release(KEY_ESC)}));
        QCOMPARE(remapper.feed(press(KEY_CAPSLOCK)), (QVector<InputEvent>{press(KEY_CAPSLOCK)}));
        QCOMPARE(remapper.feed(release(KEY_CAPSLOCK)), (QVector<InputEvent>{release(KEY_CAPSLOCK)}));

        // A key turned off sends nothing at all.
        remapper.setRemap({{KEY_LEFTMETA, 0}});
        QVERIFY(remapper.feed(press(KEY_LEFTMETA)).isEmpty());
        QVERIFY(remapper.feed(release(KEY_LEFTMETA)).isEmpty());

        // Scan codes name the physical key, so they go; SYN stays.
        QVERIFY(remapper.feed({EV_MSC, MSC_SCAN, 0x70039}).isEmpty());
        QCOMPARE(remapper.feed(syn()), (QVector<InputEvent>{syn()}));

        // A release for a key held from before the grab is not sent.
        QVERIFY(remapper.feed(release(KEY_A)).isEmpty());

        remapper.setRemap({{KEY_A, KEY_B}});
        remapper.feed(press(KEY_A));
        remapper.feed(press(KEY_C));
        QCOMPARE(keysOnly(remapper.releaseAll()).size(), 2);
        QVERIFY(remapper.releaseAll().isEmpty());
    }

    void bothCtrlsAndEscLetGo() {
        Remapper remapper;
        remapper.setRemap({{KEY_ESC, 0}, {KEY_LEFTCTRL, KEY_A}});
        remapper.feed(press(KEY_LEFTCTRL));
        remapper.feed(press(KEY_ESC));
        QVERIFY(!remapper.panicked());
        remapper.feed(release(KEY_ESC));
        remapper.feed(press(KEY_RIGHTCTRL));
        // The keys themselves count, whatever they are remapped to.
        remapper.feed(press(KEY_ESC));
        QVERIFY(remapper.panicked());
    }

    void findsTheKeyboardBySysfs() {
        QTemporaryDir sys;
        auto node = [&](const QString &name, const QByteArray &vendor, const QByteArray &product, const QByteArray &bus) {
            QDir().mkpath(sys.filePath(name + "/device/id"));
            write(sys.filePath(name + "/device/id/vendor"), vendor + "\n");
            write(sys.filePath(name + "/device/id/product"), product + "\n");
            write(sys.filePath(name + "/device/id/bustype"), bus + "\n");
        };
        node("event3", "0c45", "7603", "0003");
        node("event6", "0c45", "7603", "0003");
        node("event7", "320f", "226f", "0003");
        // Its own virtual keyboard: same ids, virtual bus.
        node("event9", "0c45", "7603", "0006");
        QCOMPARE(findKeyboardNodes(sys.path(), "/dev/input"), (QStringList{"/dev/input/event3", "/dev/input/event6"}));
    }

    void serviceRemapsAndFollowsTheApp() {
        QTemporaryDir dir;
        const QString path = dir.filePath("config.json");
        Config config = defaultConfig();
        remapKey(config, 0, KEY_CAPSLOCK, KEY_ESC);
        config.profiles.append(Profile{"Games", {"cs2"}, {{KEY_LEFTMETA, 0}}});
        QVERIFY(saveConfig(path, config));

        FakeHardware hardware;
        hardware.devRoot = dir.path();
        Daemon daemon(path, hardware.make());
        QString error;
        QVERIFY2(daemon.start(&error), qPrintable(error));
        QVERIFY(hardware.source);
        QVERIFY(hardware.sink);

        hardware.source->type({press(KEY_CAPSLOCK), syn(), release(KEY_CAPSLOCK), syn()});
        QCOMPARE(keysOnly(hardware.sent), (QVector<InputEvent>{press(KEY_ESC), release(KEY_ESC)}));

        // Another app in front: its profile, on top of the default.
        hardware.sent.clear();
        daemon.setActiveApp("cs2");
        QCOMPARE(daemon.status().value("profile").toString(), QString("Games"));
        hardware.source->type({press(KEY_LEFTMETA), syn(), press(KEY_CAPSLOCK), syn()});
        QCOMPARE(keysOnly(hardware.sent), (QVector<InputEvent>{press(KEY_ESC)}));

        // The status socket tells the same, and keeps telling.
        ServiceStatus client(statusSocketPath());
        QTRY_COMPARE(client.status().value("app").toString(), QString("cs2"));
        QCOMPARE(client.status().value("running").toBool(), true);
        QCOMPARE(client.status().value("keyboard").toString(), QString("connected"));
        QCOMPARE(client.status().value("remapped").toInt(), 2);
        daemon.setActiveApp("kitty");
        QTRY_COMPARE(client.status().value("profile").toString(), QString("Default"));

        // Saving the file changes the keys at once.
        remapKey(config, 0, KEY_CAPSLOCK, KEY_LEFTCTRL);
        QVERIFY(saveConfig(path, config));
        hardware.sent.clear();
        QTRY_COMPARE(daemon.status().value("remapped").toInt(), 1);
        QTRY_VERIFY([&] {
            hardware.sent.clear();
            hardware.source->type({release(KEY_CAPSLOCK), press(KEY_CAPSLOCK), syn()});
            return keysOnly(hardware.sent).contains(press(KEY_LEFTCTRL));
        }());

        // The compositor's lock lights reach the keyboard.
        hardware.sink->compositorSetsLeds({{EV_LED, LED_CAPSL, 1}, syn()});
        QCOMPARE(hardware.source->leds.size(), 2);

        // Unplugged: the virtual keyboard goes too, after letting go of keys.
        hardware.nodes.clear();
        hardware.sent.clear();
        hardware.source->unplug();
        QTRY_COMPARE(daemon.status().value("keyboard").toString(), QString("missing"));
        QVERIFY(hardware.sink.isNull());
        QVERIFY(keysOnly(hardware.sent).contains(release(KEY_LEFTCTRL)));
    }

    void serviceSaysWhyItCantOpenTheKeyboard() {
        QTemporaryDir dir;
        FakeHardware hardware;
        hardware.devRoot = dir.path();
        hardware.openError = "Permission denied";
        Daemon daemon(dir.filePath("config.json"), hardware.make());
        QVERIFY(daemon.start(nullptr));
        QCOMPARE(daemon.status().value("keyboard").toString(), QString("error"));
        QVERIFY(daemon.status().value("problem").toString().contains("Permission denied"));

        // A second service doesn't start beside it.
        Daemon second(dir.filePath("config.json"), hardware.make());
        QString error;
        QVERIFY(!second.start(&error));
        QVERIFY(error.contains("already running"));
    }

    void serviceLetsGoOnBothCtrlsAndEsc() {
        QTemporaryDir dir;
        FakeHardware hardware;
        hardware.devRoot = dir.path();
        Daemon daemon(dir.filePath("config.json"), hardware.make());
        QVERIFY(daemon.start(nullptr));
        QSignalSpy panicked(&daemon, &Daemon::panicked);
        hardware.source->type({press(KEY_LEFTCTRL), press(KEY_RIGHTCTRL), press(KEY_ESC), syn()});
        QCOMPARE(panicked.size(), 1);
        // Everything let go: the keys, the node, the virtual keyboard.
        QVERIFY(hardware.source.isNull());
        QVERIFY(hardware.sink.isNull());
        QVERIFY(keysOnly(hardware.sent).contains(release(KEY_LEFTCTRL)));
    }

    void keymapNamesKeysAsTheLayoutDoes() {
        const Keymap br("br");
        QCOMPARE(br.label(KEY_SEMICOLON), QString::fromUtf8("Ç"));
        QCOMPARE(br.label(KEY_RO), QString("/"));
        QCOMPARE(br.label(KEY_A), QString("A"));
        QCOMPARE(br.label(KEY_LEFTBRACE), QString::fromUtf8("´"));
        QCOMPARE(br.label(KEY_CAPSLOCK), QString("Caps"));
        QCOMPARE(br.label(KEY_F11), QString("F11"));
        QCOMPARE(br.label(KEY_KPDOT), QString(","));
        QCOMPARE(br.label(KEY_KPCOMMA), QString("."));
        QCOMPARE(br.label(0), QString::fromUtf8("—"));
        const Keymap us("us");
        QCOMPARE(us.label(KEY_SEMICOLON), QString(";"));
        // An unknown layout still names the keys.
        QCOMPARE(Keymap("nolayout").label(KEY_Q), QString("Q"));
    }

    void bindsMatchTheirKeys() {
        const QVector<Bind> binds = parseBinds(R"json([
            {"modmask":64,"key":"RETURN","keycode":0,"description":"Terminal","dispatcher":"HL.Dispatcher(exec_cmd)","arg":"x"},
            {"modmask":65,"key":"","keycode":12,"description":"","dispatcher":"HL.Dispatcher(movetoworkspace)","arg":"3"},
            {"modmask":64,"key":"mouse_down","keycode":0,"mouse":true},
            {"modmask":0,"key":"switch:off:lid","keycode":0},
            {"modmask":73,"key":"comma","keycode":0,"description":"Notifications"}])json");
        QCOMPARE(binds.size(), 3);
        const Keymap us("us");
        QVERIFY(us.sets(binds[0], KEY_ENTER));
        QVERIFY(!us.sets(binds[0], KEY_KPENTER));
        QVERIFY(us.sets(binds[1], KEY_3));
        QVERIFY(us.sets(binds[2], KEY_COMMA));
        QCOMPARE(modifiersText(binds[1].modmask), QString("Super+Shift+"));
        QCOMPARE(modifiersText(binds[2].modmask), QString("Super+Alt+Shift+"));
        QCOMPARE(bindAction(binds[0]), QString("Terminal"));
        QCOMPARE(bindAction(binds[1]), QString("movetoworkspace 3"));
    }

    void followsTheWindowInFront() {
        // A Hyprland made of two local sockets in a temp runtime folder.
        const QString instance = m_runtime.filePath("hypr/test");
        QVERIFY(QDir().mkpath(instance));
        qputenv("HYPRLAND_INSTANCE_SIGNATURE", "test");
        QLocalServer events, commands;
        QVERIFY(events.listen(instance + "/.socket2.sock"));
        QVERIFY(commands.listen(instance + "/.socket.sock"));
        connect(&commands, &QLocalServer::newConnection, this, [&] {
            QLocalSocket *client = commands.nextPendingConnection();
            connect(client, &QLocalSocket::readyRead, client, [client] {
                if (client->readAll() == "j/activewindow")
                    client->write(R"({"class":"kitty"})");
                client->disconnectFromServer();
            });
        });

        HyprlandEvents hyprland;
        QStringList apps;
        connect(&hyprland, &HyprlandEvents::activeAppChanged, this, [&](const QString &app) { apps << app; });
        QSignalSpy reloaded(&hyprland, &HyprlandEvents::configReloaded);
        hyprland.start();
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *client = events.nextPendingConnection();
        QVERIFY(client);
        // It asks what's in front when it connects.
        QTRY_COMPARE(apps, QStringList{"kitty"});
        client->write("workspace>>2\nactivewindow>>firefox,Some, title\nactivewindow>>,\nconfigreloaded>>\n");
        client->flush();
        QTRY_COMPARE(apps, (QStringList{"kitty", "firefox", ""}));
        QTRY_COMPARE(reloaded.size(), 1);
        qunsetenv("HYPRLAND_INSTANCE_SIGNATURE");
        QDir(m_runtime.filePath("hypr")).removeRecursively();
    }

    void cliRemapsAndShows() {
        QTemporaryDir dir;
        const QString path = dir.filePath("config.json");
        auto run = [&](const QStringList &arguments, QString *output = nullptr, QString *errors = nullptr) {
            QString o, e;
            QTextStream out(&o), err(&e);
            const int code = runCli(arguments, out, err, path);
            out.flush();
            err.flush();
            if (output)
                *output = o;
            if (errors)
                *errors = e;
            return code;
        };
        QString out, err;
        QCOMPARE(run({"map", "caps", "esc"}, &out), 0);
        QCOMPARE(out, QString("Default: capslock -> esc\n"));
        QCOMPARE(run({"profile", "add", "Games", "steam_app_.*", "cs2"}), 0);
        QCOMPARE(run({"map", "super", "none", "--profile", "games"}), 0);
        QCOMPARE(run({"show", "--profile", "Games"}, &out), 0);
        QCOMPARE(out, QString("capslock -> esc  (from Default)\nleftmeta -> none\n"));
        QCOMPARE(run({"profiles"}, &out), 0);
        QCOMPARE(out, QString("Default: every app (1 key)\nGames: steam_app_.*, cs2 (1 key)\n"));

        QCOMPARE(run({"show", "--json"}, &out), 0);
        const QJsonObject shown = QJsonDocument::fromJson(out.toUtf8()).object();
        QCOMPARE(shown.value("remap").toArray().first().toObject().value("to").toString(), QString("esc"));

        QCOMPARE(run({"map", "nokey", "esc"}, nullptr, &err), 1);
        QVERIFY(err.contains("No key called nokey"));
        QCOMPARE(run({"map", "a", "b", "--profile", "nope"}, nullptr, &err), 1);
        QCOMPARE(run({"profile", "remove", "Default"}, nullptr, &err), 1);
        QCOMPARE(run({"unmap", "caps"}), 0);
        QCOMPARE(run({"show"}, &out), 0);
        QCOMPARE(out, QString("Nothing remapped in Default.\n"));
        QCOMPARE(run({"profile", "remove", "games"}), 0);
        QCOMPARE(loadConfig(path).profiles.size(), 1);
        QCOMPARE(run({"udev"}, &out), 0);
        QVERIFY(out.contains("7603") && out.contains("uinput"));
        // Without the service it says how to start it.
        QCOMPARE(run({"status"}, &out), 0);
        QVERIFY(out.contains("systemctl --user enable --now karura2"));
    }

    void backendEditsUndoesAndSaves() {
        QTemporaryDir dir;
        const QString path = dir.filePath("config.json");
        Backend backend(path, false);
        backend.setLayout("us");
        backend.select(KEY_CAPSLOCK);
        QVERIFY(!backend.dirty());
        backend.setTarget(KEY_ESC);
        QVERIFY(backend.dirty());
        QCOMPARE(backend.selection().value("targetLabel").toString(), QString("Esc"));
        QCOMPARE(backend.selection().value("own").toBool(), true);
        const auto capsKey = [&] {
            for (const QVariant &key : backend.keys())
                if (key.toMap().value("code").toInt() == KEY_CAPSLOCK)
                    return key.toMap();
            return QVariantMap();
        };
        QCOMPARE(capsKey().value("remapped").toBool(), true);

        backend.undo();
        QVERIFY(!backend.dirty());
        QCOMPARE(capsKey().value("remapped").toBool(), false);
        backend.redo();
        QVERIFY(backend.save());
        QVERIFY(!backend.dirty());
        QCOMPARE(loadConfig(path).profiles[0].remap, (QMap<int, int>{{KEY_CAPSLOCK, KEY_ESC}}));

        // An app profile shows the default's remap as inherited.
        QVERIFY(backend.addProfile("Games", "cs2, steam_app_.*"));
        QVERIFY(!backend.addProfile("games", ""));
        QCOMPARE(backend.profile(), 1);
        QCOMPARE(backend.apps(), (QStringList{"cs2", "steam_app_.*"}));
        QCOMPARE(capsKey().value("inherited").toBool(), true);
        QCOMPARE(backend.selection().value("own").toBool(), false);
        backend.setTarget(KEY_CAPSLOCK);
        QCOMPARE(capsKey().value("remapped").toBool(), false);
        backend.resetKey();
        QCOMPARE(capsKey().value("inherited").toBool(), true);
        backend.removeProfile();
        QCOMPARE(backend.profiles(), QStringList{"Default"});
        QCOMPARE(backend.profile(), 0);
    }

    void backendShowsTheShortcutsAKeyTouches() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("config.json"), false);
        backend.setLayout("us");
        backend.setBinds(parseBinds(R"([
            {"modmask":64,"key":"RETURN","keycode":0,"description":"Terminal"},
            {"modmask":64,"key":"ESCAPE","keycode":0,"description":"Menu"},
            {"modmask":65,"key":"W","keycode":0,"description":"Close"}])"));
        backend.select(KEY_ENTER);
        QCOMPARE(backend.selection().value("binds").toList().size(), 1);
        QCOMPARE(backend.selection().value("binds").toList()[0].toMap().value("keys").toString(), QString("Super+Enter"));
        // Remapped: the shortcuts it reaches now, and the ones it left.
        backend.select(KEY_CAPSLOCK);
        QVERIFY(backend.selection().value("binds").toList().isEmpty());
        backend.setTarget(KEY_ESC);
        QCOMPARE(backend.selection().value("binds").toList()[0].toMap().value("action").toString(), QString("Menu"));
        backend.select(KEY_ENTER);
        backend.disableKey();
        QVERIFY(backend.selection().value("binds").toList().isEmpty());
        QCOMPARE(backend.selection().value("lostBinds").toList().size(), 1);
        // A modifier is in shortcuts by its bit.
        backend.select(KEY_LEFTMETA);
        QCOMPARE(backend.selection().value("modifier").toString(), QString("Super"));
        QCOMPARE(backend.selection().value("modifierUses").toInt(), 3);
    }

    void arrowsWalkTheKeyboard() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("config.json"), false);
        backend.select(KEY_CAPSLOCK);
        backend.move(1, 0);
        QCOMPARE(backend.selected(), KEY_A);
        backend.move(0, -1);
        QCOMPARE(backend.selected(), KEY_Q);
        backend.move(0, -1);
        QCOMPARE(backend.selected(), KEY_1);
        backend.move(-1, 0);
        QCOMPARE(backend.selected(), KEY_GRAVE);
        backend.move(-1, 0);
        QCOMPARE(backend.selected(), KEY_GRAVE);
        backend.select(KEY_SPACE);
        backend.move(0, 1);
        QCOMPARE(backend.selected(), KEY_SPACE);
        backend.select(KEY_RIGHTCTRL);
        backend.move(1, 0);
        QCOMPARE(backend.selected(), KEY_LEFT);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }
    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("config.json"), false);
        backend.setLayout("us");
        backend.setServiceStatus({{"running", true}, {"keyboard", "connected"}, {"app", "kitty"}, {"profile", "Default"}, {"remapped", 0}});

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Every key is drawn, and the picked one is Caps.
        QVERIFY(item(window->contentItem(), "key" + QString::number(KEY_SEMICOLON)));
        auto *title = item(window->contentItem(), "selectionTitle");
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), QString("Caps"));
        QVERIFY(!item(window->contentItem(), "noticeTitle")->isVisible());

        // Arrows pick, Enter opens the picker, typing searches, Enter takes it.
        QTest::keyClick(window, Qt::Key_Right);
        QCOMPARE(backend.selected(), KEY_A);
        QTest::keyClick(window, Qt::Key_Left);
        auto *picker = window->findChild<QObject *>("picker");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(picker->property("opened").toBool());
        typeText(window, "esc");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(title->property("text").toString(), QString::fromUtf8("Caps  →  Esc"));
        QVERIFY(backend.dirty());

        // Q asks first while there are unsaved changes; Escape keeps them.
        auto *quitDialog = window->findChild<QObject *>("quitDialog");
        QTest::keyClick(window, Qt::Key_Q);
        QTRY_VERIFY(quitDialog->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!quitDialog->property("visible").toBool());

        // Space saves.
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(!backend.dirty());
        QCOMPARE(loadConfig(dir.filePath("config.json")).profiles[0].remap.value(KEY_CAPSLOCK), KEY_ESC);

        // N makes a profile, offering the app in front.
        auto *profileDialog = window->findChild<QObject *>("profileDialog");
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(profileDialog->property("opened").toBool());
        typeText(window, "Terminal");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!profileDialog->property("visible").toBool());
        QCOMPARE(backend.profiles(), (QStringList{"Default", "Terminal"}));
        QCOMPARE(backend.apps(), QStringList{"kitty"});
        QTest::keyClick(window, Qt::Key_1);
        QCOMPARE(backend.profile(), 0);

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowSaysWhatTheServiceNeeds() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("config.json"), false);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *notice = item(window->contentItem(), "noticeTitle");
        QVERIFY(notice);
        QTRY_VERIFY(notice->isVisible());
        QCOMPARE(notice->property("text").toString(), QString("The remapping service isn't running"));
        backend.setServiceStatus({{"running", true}, {"keyboard", "error"}, {"problem", "/dev/input/event3: Permission denied"}});
        QCOMPARE(notice->property("text").toString(), QString("The service can't read the keyboard yet"));
        backend.setServiceStatus({{"running", true}, {"keyboard", "missing"}});
        QCOMPARE(notice->property("text").toString(), QString("The Karura 2 isn't plugged in"));
        backend.setServiceStatus({{"running", true}, {"keyboard", "connected"}, {"profile", "Default"}});
        QTRY_VERIFY(!notice->isVisible());
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

private:
    QTemporaryDir m_runtime;
};

QTEST_MAIN(Karura2Tests)
#include "karura2_tests.moc"
