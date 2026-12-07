#include "cli.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <cmath>

#include "hyprland.h"

namespace {

double rounded(double value) { return std::round(value * 100) / 100; }

const char usage[] = "usage: squeak --status\n"
                     "       squeak --set DEVICE KEY VALUE\n";

int fail(const QString &message, int code = 1) {
    QTextStream(stderr) << message.trimmed() << '\n';
    return code;
}

// Runs the Hyprland calls `start` makes and waits for `pending` answers, or
// gives up after a few seconds (each hyprctl call is killed after five).
void wait(int pending, const std::function<void(const std::function<void()> &)> &start) {
    QEventLoop loop;
    int left = pending;
    start([&] {
        if (--left == 0)
            loop.quit();
    });
    if (left > 0) {
        QTimer::singleShot(8000, &loop, &QEventLoop::quit);
        loop.exec();
    }
}

} // namespace

namespace Cli {

bool wants(const QStringList &arguments) {
    return !arguments.isEmpty() && (arguments[0] == "--status" || arguments[0] == "--set");
}

bool validDevice(const QString &device) {
    return !device.isEmpty() && device.size() <= 256
           && std::none_of(device.begin(), device.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
}

QString applySetting(MouseSettings &s, const QString &key, const QString &value) {
    bool ok = false;
    if (key == "sensitivity") {
        const double v = value.toDouble(&ok);
        if (!ok || !std::isfinite(v))
            return "sensitivity is a number from -1 to 1";
        s.sensitivity = rounded(std::clamp(v, MouseSettings::minSensitivity, MouseSettings::maxSensitivity));
    } else if (key == "scroll_factor") {
        const double v = value.toDouble(&ok);
        if (!ok || !std::isfinite(v))
            return "scroll_factor is a number from 0.2 to 3";
        s.scrollFactor = rounded(std::clamp(v, MouseSettings::minScroll, MouseSettings::maxScroll));
    } else if (key == "accel_profile") {
        if (value != "adaptive" && value != "flat")
            return "accel_profile is adaptive or flat";
        s.acceleration = value == "adaptive";
    } else if (key == "natural_scroll" || key == "left_handed") {
        if (value != "true" && value != "false")
            return key + " is true or false";
        (key == "natural_scroll" ? s.naturalScroll : s.leftHanded) = value == "true";
    } else if (key == "thumb_wheel_left" || key == "thumb_wheel_right" || key == "thumb_wheel") {
        if (!MouseSettings::thumbWheelIds().contains(value))
            return key + " is one of " + MouseSettings::thumbWheelIds().join(", ");
        if (key == "thumb_wheel_left")
            s.thumbWheelLeft = value;
        else if (key == "thumb_wheel_right")
            s.thumbWheelRight = value;
        else // The legacy key sets both directions, as it always did.
            s.thumbWheelLeft = s.thumbWheelRight = value;
    } else if (key.startsWith("button.") && MouseSettings::buttonIds().contains(key.mid(7))) {
        // A command needs its text, which only the window edits.
        if (!MouseSettings::actionIds().contains(value) || value == "command")
            return "a button's action is one of " + MouseSettings::actionIds().mid(0, MouseSettings::actionIds().size() - 1).join(", ");
        s.buttons[key.mid(7)].action = value;
    } else {
        return "unknown setting: " + key;
    }
    return {};
}

QJsonObject toJson(const MouseSettings &s) {
    QJsonObject buttons;
    for (const QString &id : MouseSettings::buttonIds())
        buttons.insert(id, s.buttons.value(id).action);
    // Old panels read thumbWheel as one setting for both directions; it is
    // only meaningful while they agree. When they differ it says "default",
    // and an old panel editing that row sends thumb_wheel and sets both.
    const QString thumbWheel = s.thumbWheelLeft == s.thumbWheelRight ? s.thumbWheelLeft : "default";
    return {{"sensitivity", s.sensitivity},     {"scrollFactor", s.scrollFactor},
            {"acceleration", s.acceleration},   {"naturalScroll", s.naturalScroll},
            {"leftHanded", s.leftHanded},       {"thumbWheelLeft", s.thumbWheelLeft},
            {"thumbWheelRight", s.thumbWheelRight}, {"thumbWheel", thumbWheel},
            {"buttons", buttons}};
}

QJsonObject status(const Backend::Paths &paths, const QString &hyprctl) {
    Hyprland hyprland(hyprctl);
    MouseSettings defaults;
    QStringList mice;
    QString error;
    wait(2, [&](const std::function<void()> &done) {
        QObject::connect(&hyprland, &Hyprland::defaultsRead, [&, done](const MouseSettings &settings) {
            defaults = settings;
            done();
        });
        QObject::connect(&hyprland, &Hyprland::miceListed, [&, done](const QStringList &names, const QString &e) {
            mice = names;
            error = e;
            done();
        });
        hyprland.readDefaults();
        hyprland.listMice();
    });
    const QMap<QString, MouseSettings> saved = Settings::read(paths.data);
    const QStringList hardware = Backend::hardwareNames(paths.sysfsInput);
    QJsonArray list;
    for (const QString &device : mice)
        list.append(QJsonObject{{"device", device},
                                {"name", Backend::displayName(device, hardware)},
                                {"saved", saved.contains(device)},
                                {"settings", toJson(saved.value(device, defaults))}});
    return {{"mice", list}, {"defaults", toJson(defaults)}, {"error", error}};
}

QString set(const Backend::Paths &paths, const QString &hyprctl, const QString &device, const QString &key,
            const QString &value, int *code) {
    *code = 2;
    if (!validDevice(device))
        return "not a device name";
    QMap<QString, MouseSettings> saved = Settings::read(paths.data);
    MouseSettings settings = saved.value(device);
    Hyprland hyprland(hyprctl);
    // A mouse set up for the first time starts from Hyprland's settings.
    if (!saved.contains(device))
        wait(1, [&](const std::function<void()> &done) {
            QObject::connect(&hyprland, &Hyprland::defaultsRead, [&, done](const MouseSettings &defaults) {
                settings = defaults;
                done();
            });
            hyprland.readDefaults();
        });
    if (QString error = applySetting(settings, key, value); !error.isEmpty())
        return error;
    *code = 1;
    saved.insert(device, settings);
    QString error;
    if (!Settings::writeLoader(paths.loader, paths.data, &error) || !Settings::write(paths.data, saved, &error))
        return error;
    error = "Hyprland did not answer";
    wait(1, [&](const std::function<void()> &done) {
        QObject::connect(&hyprland, &Hyprland::applied, [&, done](const QString &result) {
            error = result;
            done();
        });
        hyprland.apply(paths.loader);
    });
    *code = error.isEmpty() ? 0 : 1;
    return error;
}

int run(const QStringList &arguments, const Backend::Paths &paths, const QString &hyprctl) {
    if (arguments.value(0) == "--status" && arguments.size() == 1) {
        const QJsonObject result = status(paths, hyprctl);
        QTextStream(stdout) << QJsonDocument(result).toJson(QJsonDocument::Compact) << '\n';
        return result.value("error").toString().isEmpty() ? 0 : 1;
    }
    if (arguments.value(0) == "--set" && arguments.size() == 4) {
        int code = 0;
        const QString error = set(paths, hyprctl, arguments[1], arguments[2], arguments[3], &code);
        return code == 0 ? 0 : fail(error, code);
    }
    return fail(usage, 2);
}

} // namespace Cli
