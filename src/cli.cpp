#include "cli.h"

#include "config.h"
#include "daemon.h"
#include "hyprland.h"
#include "keycaps.h"
#include "keys.h"
#include "servicestatus.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>

namespace karura2 {

QString usage() {
    return QStringLiteral(
        "Usage: karura2 <command> [--json]\n"
        "\n"
        "Remaps the keys of the Redragon K502 Karura 2, with a profile per app.\n"
        "Changes go to ~/.config/karura2/config.json; the service picks them\n"
        "up at once.\n"
        "\n"
        "  open                          open the window\n"
        "  status                        whether the service runs and holds the keyboard\n"
        "  show [--profile NAME]         the remapped keys of a profile\n"
        "  map FROM TO [--profile NAME]  make key FROM send TO (\"none\" turns it off)\n"
        "  unmap KEY [--profile NAME]    give a key back its own meaning\n"
        "  profiles                      list the profiles and their apps\n"
        "  profile add NAME APP...       a profile for these window classes\n"
        "  profile apps NAME APP...      change the apps of a profile\n"
        "  profile rename NAME NEW       rename a profile\n"
        "  profile remove NAME           remove a profile\n"
        "  keys                          the key names to use\n"
        "  binds KEY                     the Hyprland shortcuts a key sets off\n"
        "  layout abnt2|ansi             which keyboard the window draws\n"
        "  daemon                        run the remapping service (systemd runs it)\n"
        "  udev                          print the udev rule that lets the service\n"
        "                                read the keyboard without root\n"
        "\n"
        "Without --profile, map and unmap change the default profile, used in\n"
        "every app without one of its own. An app is its Hyprland window class\n"
        "(`hyprctl activewindow`), and may be a pattern: steam_app_.*\n"
        "Both Ctrl keys and Esc together make the service let go of the\n"
        "keyboard, if a remap ever leaves it unusable.\n"
        "\n"
        "  --json      answer in JSON\n");
}

QString udevRule() {
    return QStringLiteral(
        "# Redragon K502 Karura 2: lets the person at the seat read the keyboard,\n"
        "# so karura2 can remap it without root, and make its virtual keyboard.\n"
        "SUBSYSTEM==\"input\", KERNEL==\"event*\", ATTRS{idVendor}==\"0c45\", ATTRS{idProduct}==\"7603\", TAG+=\"uaccess\"\n"
        "SUBSYSTEM==\"misc\", KERNEL==\"uinput\", OPTIONS+=\"static_node=uinput\", TAG+=\"uaccess\"\n");
}

namespace {

struct Args {
    QStringList words;
    bool json = false;
    QString profile;
};

Args parse(const QStringList &arguments, QString *error) {
    Args args;
    for (int i = 0; i < arguments.size(); ++i) {
        const QString &a = arguments[i];
        if (a == "--json")
            args.json = true;
        else if (a == "--profile" && i + 1 < arguments.size())
            args.profile = arguments[++i];
        else if (a.startsWith("--profile="))
            args.profile = a.mid(10);
        else if (a.startsWith("--") && a != "--help")
            *error = QString("Unknown option %1.").arg(a);
        else
            args.words << a;
    }
    return args;
}

void printJson(QTextStream &out, const QJsonValue &value) {
    out << (value.isArray() ? QJsonDocument(value.toArray()) : QJsonDocument(value.toObject())).toJson(QJsonDocument::Indented);
}

// Waits for Hyprland's answer; empty when it isn't running.
QByteArray askHyprland(const QString &command) {
    QEventLoop loop;
    QByteArray reply;
    hyprlandRequest(&loop, command, [&](const QByteArray &answer) {
        reply = answer;
        loop.quit();
    });
    QTimer::singleShot(2000, &loop, &QEventLoop::quit);
    loop.exec();
    return reply;
}

QString layoutOfHyprland(QString *variant) {
    *variant = QJsonDocument::fromJson(askHyprland("j/getoption input:kb_variant")).object().value("str").toString();
    const QString layout = QJsonDocument::fromJson(askHyprland("j/getoption input:kb_layout")).object().value("str").toString();
    return layout.isEmpty() ? "us" : layout;
}

} // namespace

int runCli(const QStringList &arguments, QTextStream &out, QTextStream &err, const QString &configFile) {
    QString parseError;
    const Args args = parse(arguments, &parseError);
    if (!parseError.isEmpty()) {
        err << parseError << "\n\n" << usage();
        return 1;
    }
    const QStringList &w = args.words;
    if (w.isEmpty() || w[0] == "help" || w[0] == "--help") {
        out << usage();
        return w.isEmpty() ? 1 : 0;
    }
    const QString command = w[0];

    if (command == "udev") {
        out << udevRule();
        return 0;
    }

    if (command == "keys") {
        QJsonArray list;
        for (const Key &key : allKeys()) {
            if (args.json)
                list.append(QJsonObject{{"code", key.code}, {"name", key.name}});
            else
                out << key.name << "\n";
        }
        if (args.json)
            printJson(out, list);
        return 0;
    }

    if (command == "status") {
        const QJsonObject status = ServiceStatus::read(statusSocketPath());
        if (args.json) {
            printJson(out, status);
            return 0;
        }
        if (!status.value("running").toBool()) {
            out << "The service is not running. Start it with:\n"
                << "  systemctl --user enable --now karura2\n";
            return 0;
        }
        const QString keyboard = status.value("keyboard").toString();
        if (keyboard == "connected")
            out << "Holding the Karura 2.\n";
        else if (keyboard == "error")
            out << "Can't open the Karura 2: " << status.value("problem").toString()
                << "\nInstall the udev rule: karura2 udev | sudo tee /etc/udev/rules.d/70-karura2.rules\n"
                << "then: sudo udevadm control --reload && sudo udevadm trigger\n";
        else
            out << "The Karura 2 is not plugged in.\n";
        const QString app = status.value("app").toString();
        out << "Profile " << status.value("profile").toString();
        if (!app.isEmpty())
            out << " for " << app;
        const int remapped = status.value("remapped").toInt();
        out << ", " << remapped << (remapped == 1 ? " key" : " keys") << " remapped.\n";
        if (status.contains("configError"))
            out << status.value("configError").toString() << "\n";
        return 0;
    }

    QString loadError;
    Config config = loadConfig(configFile, &loadError);
    if (!loadError.isEmpty()) {
        // Changing a file we couldn't read would throw away what's in it.
        err << loadError << "\n";
        return 1;
    }
    int profile = 0;
    if (!args.profile.isEmpty()) {
        profile = profileIndex(config, args.profile);
        if (profile < 0) {
            err << "No profile called " << args.profile << ". See karura2 profiles.\n";
            return 1;
        }
    }
    auto store = [&]() {
        QString error;
        if (!saveConfig(configFile, config, &error)) {
            err << error << "\n";
            return 1;
        }
        return 0;
    };
    auto key = [&](const QString &name, int *code) {
        *code = keyCode(name);
        if (*code < 0) {
            err << "No key called " << name << ". See karura2 keys.\n";
            return false;
        }
        return true;
    };

    if (command == "show") {
        const QMap<int, int> remap = effectiveRemap(config, profile);
        const QMap<int, int> &own = config.profiles[profile].remap;
        QJsonArray list;
        for (auto it = remap.cbegin(); it != remap.cend(); ++it) {
            const bool inherited = profile > 0 && !own.contains(it.key());
            if (args.json) {
                list.append(QJsonObject{{"from", keyName(it.key())}, {"to", keyName(it.value())}, {"inherited", inherited}});
            } else {
                out << keyName(it.key()) << " -> " << keyName(it.value());
                if (inherited)
                    out << "  (from " << config.profiles[0].name << ")";
                out << "\n";
            }
        }
        if (args.json)
            printJson(out, QJsonObject{{"profile", config.profiles[profile].name}, {"remap", list}});
        else if (remap.isEmpty())
            out << "Nothing remapped in " << config.profiles[profile].name << ".\n";
        return 0;
    }

    if (command == "map" || command == "unmap") {
        if (w.size() != (command == "map" ? 3 : 2)) {
            err << usage();
            return 1;
        }
        int from, to;
        if (!key(w[1], &from))
            return 1;
        if (from == 0) {
            err << "Name the key to remap, not none.\n";
            return 1;
        }
        if (command == "map") {
            if (!key(w[2], &to))
                return 1;
            remapKey(config, profile, from, to);
        } else {
            config.profiles[profile].remap.remove(from);
        }
        if (store())
            return 1;
        const int now = effectiveRemap(config, profile).value(from, from);
        out << config.profiles[profile].name << ": " << keyName(from) << " -> " << keyName(now) << "\n";
        return 0;
    }

    if (command == "profiles") {
        QJsonArray list;
        for (int i = 0; i < config.profiles.size(); ++i) {
            const Profile &p = config.profiles[i];
            if (args.json) {
                list.append(QJsonObject{{"name", p.name}, {"apps", QJsonArray::fromStringList(p.apps)},
                                        {"remapped", p.remap.size()}, {"default", i == 0}});
            } else {
                out << p.name << ": " << (i == 0 ? QString("every app") : p.apps.isEmpty() ? QString("no apps yet") : p.apps.join(", "))
                    << " (" << p.remap.size() << (p.remap.size() == 1 ? " key" : " keys") << ")\n";
            }
        }
        if (args.json)
            printJson(out, list);
        return 0;
    }

    if (command == "profile") {
        const QString action = w.value(1);
        const QString name = w.value(2);
        if (name.isEmpty()) {
            err << usage();
            return 1;
        }
        const int index = profileIndex(config, name);
        if (action == "add") {
            if (index >= 0) {
                err << "There is already a profile called " << name << ".\n";
                return 1;
            }
            config.profiles.append(Profile{name, w.mid(3), {}});
        } else {
            if (index < 0) {
                err << "No profile called " << name << ". See karura2 profiles.\n";
                return 1;
            }
            if (index == 0 && (action == "remove" || action == "apps")) {
                err << "The default profile applies to every app, and stays.\n";
                return 1;
            }
            if (action == "remove") {
                config.profiles.removeAt(index);
            } else if (action == "apps") {
                config.profiles[index].apps = w.mid(3);
            } else if (action == "rename" && w.size() == 4) {
                const int taken = profileIndex(config, w[3]);
                if (taken >= 0 && taken != index) {
                    err << "There is already a profile called " << w[3] << ".\n";
                    return 1;
                }
                config.profiles[index].name = w[3];
            } else {
                err << usage();
                return 1;
            }
        }
        return store();
    }

    if (command == "layout") {
        if (w.value(1) != "abnt2" && w.value(1) != "ansi") {
            err << "The layout is abnt2 or ansi.\n";
            return 1;
        }
        config.geometry = w[1];
        return store();
    }

    if (command == "binds") {
        int code;
        if (w.size() != 2 || !key(w[1], &code))
            return 1;
        const QByteArray json = askHyprland("j/binds");
        if (json.isEmpty()) {
            err << "Hyprland isn't running, so there are no shortcuts to look at.\n";
            return 1;
        }
        QString variant;
        const Keymap keymap(layoutOfHyprland(&variant), variant);
        QJsonArray list;
        int found = 0;
        for (const Bind &bind : parseBinds(json)) {
            if (!keymap.sets(bind, code))
                continue;
            ++found;
            const QString keys = modifiersText(bind.modmask) + keymap.label(code);
            if (args.json)
                list.append(QJsonObject{{"keys", keys}, {"action", bindAction(bind)}, {"submap", bind.submap}});
            else
                out << keys << "  " << bindAction(bind) << "\n";
        }
        if (args.json)
            printJson(out, list);
        else if (found == 0)
            out << "No Hyprland shortcut uses " << keymap.label(code) << ".\n";
        return 0;
    }

    err << "Unknown command " << command << ".\n\n" << usage();
    return 1;
}

} // namespace karura2
