#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

// What a mouse's extra button does: one of MouseSettings::actionIds(), and the
// shell command when the action is "command".
struct ButtonAction {
    QString action = "default";
    QString command;

    bool operator==(const ButtonAction &other) const {
        return action == other.action && command == other.command;
    }
};

// One mouse's settings, as Hyprland's per-device input options and binds see
// them.
struct MouseSettings {
    double sensitivity = 0;   // Hyprland's -1 to 1, 0 being libinput's own speed.
    bool acceleration = true; // The adaptive profile; off is flat.
    double scrollFactor = 1;
    bool naturalScroll = false;
    bool leftHanded = false;
    QMap<QString, ButtonAction> buttons; // Keyed by buttonIds().
    // The thumb wheel's two directions, each one of thumbWheelIds().
    QString thumbWheelLeft = "default";
    QString thumbWheelRight = "default";

    bool operator==(const MouseSettings &other) const;
    bool operator!=(const MouseSettings &other) const { return !(*this == other); }

    static const QStringList &buttonIds();
    static const QStringList &actionIds();
    static const QStringList &thumbWheelIds();

    static constexpr double minSensitivity = -1, maxSensitivity = 1;
    static constexpr double minScroll = 0.2, maxScroll = 3;
};

// The settings file, the Lua that applies it, and the line in hyprland.lua
// that runs that Lua when Hyprland starts.
namespace Settings {

// Every mouse Squeak has settings for, by its Hyprland device name. A missing
// or unreadable file is no settings; a line it doesn't understand is skipped.
QMap<QString, MouseSettings> read(const QString &path);

// Saves atomically. Device names and commands can't hold a tab or a line
// break, so names that do are left out and commands have them turned into spaces.
bool write(const QString &path, const QMap<QString, MouseSettings> &mice, QString *error);

// The Lua Hyprland runs to apply the file at dataPath: on start through the
// hook, and again whenever a setting changes.
QString loaderLua(const QString &dataPath);

// A Lua string literal holding text, for the one path Squeak writes into Lua.
QString luaQuote(const QString &text);

// Writes the loader unless it already holds exactly this.
bool writeLoader(const QString &path, const QString &dataPath, QString *error);

// Whether hyprland.lua already runs the loader.
bool hooked(const QString &hyprlandLua);

// Adds the lines that run the loader to the end of hyprland.lua, keeping the
// rest as it is.
bool hook(const QString &hyprlandLua, QString *error);

// What hook() adds.
QString hookLines();

} // namespace Settings
