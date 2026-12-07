#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>

#include "backend.h"
#include "mousesettings.h"

// Squeak without its window, for the bar's panel: the panel draws the
// controls and runs these, so the settings file, the loader and Hyprland are
// only ever handled here.
//
//   squeak --status                   The mice and their settings, as JSON.
//   squeak --set DEVICE KEY VALUE     Changes one setting, saves and applies it.
//
// KEY is a settings-file key: sensitivity, scroll_factor, accel_profile
// (adaptive or flat), natural_scroll, left_handed (true or false),
// thumb_wheel_left, thumb_wheel_right, or button.<middle|back|forward|extra>.
// thumb_wheel is still accepted as a legacy alias that sets both directions.
namespace Cli {

// Whether these arguments (without the program name) are a command line call.
bool wants(const QStringList &arguments);

// Runs it, printing JSON or an error, and returns the exit code.
int run(const QStringList &arguments, const Backend::Paths &paths, const QString &hyprctl = "hyprctl");

// The mice Hyprland sees, each with its name and settings (Hyprland's own
// for a mouse never set up), and Hyprland's error if it couldn't be asked.
QJsonObject status(const Backend::Paths &paths, const QString &hyprctl);

// Changes one setting of a mouse, saves it and applies it. Returns the error,
// empty when it worked, and sets code to the exit code (2 for a bad request).
QString set(const Backend::Paths &paths, const QString &hyprctl, const QString &device, const QString &key,
            const QString &value, int *code);

// Changes one setting of `settings`, or says why it can't (empty when it did).
QString applySetting(MouseSettings &settings, const QString &key, const QString &value);

// A device name the settings file can hold.
bool validDevice(const QString &device);

QJsonObject toJson(const MouseSettings &settings);

} // namespace Cli
