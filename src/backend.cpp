#include "backend.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

#include "batteries.h"
#include "hyprland.h"

namespace {

// Hyprland names a device by its hardware name, lowercased, with dashes for spaces.
QString hyprlandForm(const QString &name) { return name.trimmed().toLower().replace(' ', '-'); }

double rounded(double value) { return std::round(value * 100) / 100; }

} // namespace

QStringList Backend::hardwareNames(const QString &sysfsInput) {
    QStringList names;
    for (const QString &entry : QDir(sysfsInput).entryList({"input*"}, QDir::Dirs | QDir::System)) {
        QFile file(sysfsInput + "/" + entry + "/name");
        if (file.open(QIODevice::ReadOnly))
            names << QString::fromUtf8(file.readAll()).trimmed();
    }
    return names;
}

Backend::Paths Backend::Paths::standard() {
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    const QString state = QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation);
    return {state + "/squeak/mouse-settings", config + "/hypr/squeak.lua", config + "/hypr/hyprland.lua",
            "/sys/class/input"};
}

Backend::Backend(const Paths &paths, Hyprland *hyprland, BatterySource *batteries, QObject *parent)
    : QObject(parent), m_paths(paths), m_hyprland(hyprland), m_batteries(batteries) {
    // The loader goes with this version of Squeak, so a newer one replaces it.
    QString error;
    if (!Settings::writeLoader(m_paths.loader, m_paths.data, &error))
        setError("save", error);
    m_settings = Settings::read(m_paths.data);
    m_canPersist = QFile::exists(m_paths.hyprlandLua);
    m_persistent = Settings::hooked(m_paths.hyprlandLua);
    m_lastChangeTime.start();

    // A slider dragged across sends many changes; Hyprland gets the last.
    m_applyLater.setSingleShot(true);
    m_applyLater.setInterval(80);
    connect(&m_applyLater, &QTimer::timeout, this, [this] { m_hyprland->apply(m_paths.loader); });

    connect(m_hyprland, &Hyprland::applied, this, [this](const QString &error) {
        if (!error.isEmpty())
            setError("apply", error);
        else if (m_errorKind == "apply" || m_errorKind == "hyprland")
            setError({}, {});
    });
    connect(m_hyprland, &Hyprland::defaultsRead, this, [this](const MouseSettings &settings) {
        m_defaults = settings;
        emit settingsChanged();
    });
    connect(m_hyprland, &Hyprland::miceListed, this, [this](const QStringList &mice, const QString &error) {
        if (!error.isEmpty())
            setError("hyprland", error);
        else if (m_errorKind == "hyprland")
            setError({}, {});
        chooseMouse(mice);
    });
    if (m_batteries)
        connect(m_batteries, &BatterySource::changed, this, [this] {
            // The mouse with a battery is the one to show first, and UPower
            // may answer after Hyprland.
            if (m_ready && !m_userChoseMouse)
                chooseMouse(m_mice);
            updateBattery();
        });

    m_hyprland->readDefaults();
    refresh();
}

void Backend::refresh() {
    m_hardwareNames = hardwareNames(m_paths.sysfsInput);
    const bool persistent = Settings::hooked(m_paths.hyprlandLua);
    const bool canPersist = QFile::exists(m_paths.hyprlandLua);
    if (persistent != m_persistent || canPersist != m_canPersist) {
        m_persistent = persistent;
        m_canPersist = canPersist;
        emit persistentChanged();
    }
    m_hyprland->listMice();
}

void Backend::chooseMouse(const QStringList &mice) {
    const QString was = currentDevice();
    const bool changed = mice != m_mice || !m_ready;
    m_mice = mice;
    m_ready = true;

    // The mouse the user picked; until they pick one, the mouse whose battery
    // UPower knows, since the wireless one is the one with something to set
    // up. UPower may answer after Hyprland, so this is asked again when it does.
    int index = m_userChoseMouse ? mice.indexOf(was) : -1;
    if (index < 0 && m_batteries) {
        for (int i = 0; i < mice.size() && index < 0; ++i)
            for (const Battery &battery : m_batteries->batteries())
                if (batteryMatches(mice[i], battery.model))
                    index = i;
    }
    if (index < 0)
        index = mice.indexOf(was);
    if (index < 0 && !mice.isEmpty())
        index = 0;

    if (changed)
        emit miceChanged();
    if (index != m_index || mice.value(index) != was) {
        m_index = index;
        m_lastChange.clear();
        emit mouseChanged();
        emit settingsChanged();
    }
    updateBattery();
}

QStringList Backend::mouseNames() const {
    QStringList names;
    for (const QString &mouse : m_mice)
        names << displayName(mouse, m_hardwareNames);
    return names;
}

void Backend::setMouseIndex(int index) {
    if (index < 0 || index >= m_mice.size())
        return;
    m_userChoseMouse = true;
    if (index == m_index)
        return;
    m_index = index;
    m_lastChange.clear();
    emit mouseChanged();
    emit settingsChanged();
    updateBattery();
}

void Backend::nextMouse() {
    if (m_mice.size() > 1)
        setMouseIndex((m_index + 1) % m_mice.size());
}

QString Backend::mouseName() const {
    return m_index >= 0 ? displayName(m_mice.value(m_index), m_hardwareNames) : QString();
}

QString Backend::displayName(const QString &device, const QStringList &hardwareNames) {
    for (const QString &name : hardwareNames)
        if (hyprlandForm(name) == device)
            return name;
    QStringList words = device.split('-', Qt::SkipEmptyParts);
    for (QString &word : words)
        word[0] = word[0].toUpper();
    return words.join(' ');
}

bool Backend::batteryMatches(const QString &device, const QString &model) {
    const QString form = hyprlandForm(model);
    return !form.isEmpty() && device.contains(form);
}

void Backend::updateBattery() {
    int percent = -1;
    bool charging = false, full = false;
    if (m_batteries) {
        for (const Battery &battery : m_batteries->batteries()) {
            if (batteryMatches(currentDevice(), battery.model)) {
                percent = battery.percent;
                charging = battery.charging;
                full = battery.full;
                break;
            }
        }
    }
    if (percent != m_battery || charging != m_charging || full != m_full) {
        m_battery = percent;
        m_charging = charging;
        m_full = full;
        emit batteryChanged();
    }
}

MouseSettings Backend::current() const {
    return m_settings.value(currentDevice(), m_defaults);
}

QVariantMap Backend::buttonActions() const {
    QVariantMap actions;
    const MouseSettings settings = current();
    for (const QString &id : MouseSettings::buttonIds())
        actions.insert(id, settings.buttons.value(id).action);
    return actions;
}

QVariantMap Backend::buttonCommands() const {
    QVariantMap commands;
    const MouseSettings settings = current();
    for (const QString &id : MouseSettings::buttonIds())
        commands.insert(id, settings.buttons.value(id).command);
    return commands;
}

void Backend::change(const QString &what, const std::function<void(MouseSettings &)> &edit) {
    const QString device = currentDevice();
    if (device.isEmpty())
        return;
    const MouseSettings before = current();
    MouseSettings after = before;
    edit(after);
    if (after == before)
        return;

    // Nudging one setting over and over, or dragging its slider, undoes in one go.
    const QString key = device + '\n' + what;
    if (!m_undo.isEmpty() && m_lastChange == key && m_lastChangeTime.elapsed() < 1500)
        m_undo.last().after = after;
    else
        m_undo.append({device, before, after});
    m_lastChange = key;
    m_lastChangeTime.restart();
    m_redo.clear();
    emit historyChanged();
    store(device, after);
}

void Backend::store(const QString &device, const MouseSettings &settings) {
    m_settings.insert(device, settings);
    QString error;
    if (Settings::write(m_paths.data, m_settings, &error)) {
        if (m_errorKind == "save")
            setError({}, {});
        m_applyLater.start();
    } else {
        setError("save", error);
    }
    emit settingsChanged();
}

void Backend::setSensitivity(double value) {
    value = rounded(std::clamp(value, MouseSettings::minSensitivity, MouseSettings::maxSensitivity));
    change("sensitivity", [value](MouseSettings &s) { s.sensitivity = value; });
}

void Backend::setAcceleration(bool on) {
    change("acceleration", [on](MouseSettings &s) { s.acceleration = on; });
}

void Backend::setScrollFactor(double value) {
    value = rounded(std::clamp(value, MouseSettings::minScroll, MouseSettings::maxScroll));
    change("scroll", [value](MouseSettings &s) { s.scrollFactor = value; });
}

void Backend::setNaturalScroll(bool on) {
    change("natural", [on](MouseSettings &s) { s.naturalScroll = on; });
}

void Backend::setLeftHanded(bool on) {
    change("left", [on](MouseSettings &s) { s.leftHanded = on; });
}

void Backend::setThumbWheelLeft(const QString &action) {
    if (!MouseSettings::thumbWheelIds().contains(action))
        return;
    change("thumbWheelLeft", [&](MouseSettings &s) { s.thumbWheelLeft = action; });
}

void Backend::setThumbWheelRight(const QString &action) {
    if (!MouseSettings::thumbWheelIds().contains(action))
        return;
    change("thumbWheelRight", [&](MouseSettings &s) { s.thumbWheelRight = action; });
}

void Backend::nudgeSensitivity(int steps) { setSensitivity(sensitivity() + steps * 0.05); }

void Backend::nudgeScroll(int steps) { setScrollFactor(scrollFactor() + steps * 0.1); }

void Backend::setButtonAction(const QString &button, const QString &action) {
    if (!MouseSettings::buttonIds().contains(button) || !MouseSettings::actionIds().contains(action))
        return;
    change("action." + button, [&](MouseSettings &s) { s.buttons[button].action = action; });
}

void Backend::setButtonCommand(const QString &button, const QString &command) {
    if (!MouseSettings::buttonIds().contains(button))
        return;
    QString line = command;
    for (QChar &c : line)
        if (c.category() == QChar::Other_Control)
            c = ' ';
    line = line.trimmed();
    change("command." + button, [&](MouseSettings &s) { s.buttons[button].command = line; });
}

void Backend::reset() {
    const MouseSettings defaults = m_defaults;
    m_lastChange.clear();
    change("reset", [defaults](MouseSettings &s) { s = defaults; });
    m_lastChange.clear();
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    const Step step = m_undo.takeLast();
    m_redo.append(step);
    m_lastChange.clear();
    emit historyChanged();
    if (step.device != currentDevice())
        setMouseIndex(m_mice.indexOf(step.device));
    store(step.device, step.before);
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    const Step step = m_redo.takeLast();
    m_undo.append(step);
    m_lastChange.clear();
    emit historyChanged();
    if (step.device != currentDevice())
        setMouseIndex(m_mice.indexOf(step.device));
    store(step.device, step.after);
}

void Backend::keepAfterRestart() {
    if (m_persistent)
        return;
    QString error;
    if (!m_canPersist) {
        setError("hook", m_paths.hyprlandLua);
        return;
    }
    if (!Settings::hook(m_paths.hyprlandLua, &error)) {
        setError("hook", error);
        return;
    }
    m_persistent = Settings::hooked(m_paths.hyprlandLua);
    if (m_errorKind == "hook")
        setError({}, {});
    emit persistentChanged();
}

void Backend::dismissError() { setError({}, {}); }

void Backend::setError(const QString &kind, const QString &detail) {
    if (kind == m_errorKind && detail == m_errorDetail)
        return;
    m_errorKind = kind;
    m_errorDetail = detail;
    emit errorChanged();
}
