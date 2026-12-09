#include "mousesettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPair>
#include <QSaveFile>
#include <QTextStream>

#include <algorithm>
#include <cmath>

namespace {

bool nearly(double a, double b) { return std::abs(a - b) < 0.0005; }

QString number(double value) { return QString::number(value, 'g', 6); }

bool saveAtomically(const QString &path, const QByteArray &contents, QString *error) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        *error = QFileInfo(path).absolutePath();
        return false;
    }
    QSaveFile file(path);
    // A folder that can't hold a temp file fails the save rather than having
    // the file truncated and rewritten in place.
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
        *error = path + ": " + file.errorString();
        return false;
    }
    return true;
}

bool fitsOnALine(const QString &text) {
    return std::none_of(text.begin(), text.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
}

QString oneLine(QString text) {
    for (QChar &c : text)
        if (c.category() == QChar::Other_Control)
            c = ' ';
    return text.trimmed();
}

} // namespace

bool MouseSettings::operator==(const MouseSettings &other) const {
    if (!nearly(sensitivity, other.sensitivity) || acceleration != other.acceleration
        || !nearly(scrollFactor, other.scrollFactor) || naturalScroll != other.naturalScroll
        || leftHanded != other.leftHanded || thumbWheelLeft != other.thumbWheelLeft
        || thumbWheelRight != other.thumbWheelRight)
        return false;
    for (const QString &id : buttonIds())
        if (!(buttons.value(id) == other.buttons.value(id)))
            return false;
    return true;
}

const QStringList &MouseSettings::buttonIds() {
    // The buttons Hyprland sees without the mouse maker's own software. On an
    // MX Master 3S "extra" (BTN_FORWARD, mouse:277) is the button behind the
    // wheel; its gesture button never reaches Linux.
    static const QStringList ids{"middle", "back", "forward", "extra"};
    return ids;
}

const QStringList &MouseSettings::thumbWheelIds() {
    // The loader's `wheels` table has each of these but default.
    static const QStringList ids{"default", "nothing", "workspaces", "windows", "volume", "tracks", "mic_mute", "mic_deafen"};
    return ids;
}

const QStringList &MouseSettings::actionIds() {
    // The loader's `actions` table has each of these but default and command.
    static const QStringList ids{"default",      "nothing",      "workspace_previous", "workspace_next",
                                 "close_window", "fullscreen",   "toggle_floating",    "scratchpad",
                                 "omarchy_menu", "screenshot",   "play_pause",         "next_track",
                                 "previous_track", "mic_mute", "mic_deafen", "command"};
    return ids;
}

namespace Settings {

QMap<QString, MouseSettings> read(const QString &path) {
    QMap<QString, MouseSettings> mice;
    // Whether each direction was set by its own key. A legacy thumb_wheel
    // line fills only what wasn't, so it can't overwrite a new key on this
    // device however the lines are ordered.
    QMap<QString, QPair<bool, bool>> thumbWheelSeen;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return mice;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QStringList fields = in.readLine().split('\t');
        if (fields.size() != 3 || fields[0].isEmpty())
            continue;
        const QString &key = fields[1], &value = fields[2];
        MouseSettings &mouse = mice[fields[0]];
        bool ok = false;
        if (key == "sensitivity") {
            const double v = value.toDouble(&ok);
            if (ok)
                mouse.sensitivity = std::clamp(v, MouseSettings::minSensitivity, MouseSettings::maxSensitivity);
        } else if (key == "accel_profile") {
            mouse.acceleration = value != "flat";
        } else if (key == "scroll_factor") {
            const double v = value.toDouble(&ok);
            if (ok)
                mouse.scrollFactor = std::clamp(v, MouseSettings::minScroll, MouseSettings::maxScroll);
        } else if (key == "natural_scroll") {
            mouse.naturalScroll = value == "true";
        } else if (key == "left_handed") {
            mouse.leftHanded = value == "true";
        } else if (key == "thumb_wheel_left" || key == "thumb_wheel_right" || key == "thumb_wheel") {
            if (!MouseSettings::thumbWheelIds().contains(value))
                continue;
            QPair<bool, bool> &seen = thumbWheelSeen[fields[0]];
            if (key == "thumb_wheel_left") {
                mouse.thumbWheelLeft = value;
                seen.first = true;
            } else if (key == "thumb_wheel_right") {
                mouse.thumbWheelRight = value;
                seen.second = true;
            } else {
                // The old single setting, gone from new files but still read
                // so an old one keeps working: it set both directions.
                if (!seen.first)
                    mouse.thumbWheelLeft = value;
                if (!seen.second)
                    mouse.thumbWheelRight = value;
            }
        } else if (key.startsWith("button.")) {
            const QString button = key.mid(7);
            if (MouseSettings::buttonIds().contains(button) && MouseSettings::actionIds().contains(value))
                mouse.buttons[button].action = value;
        } else if (key.startsWith("command.")) {
            const QString button = key.mid(8);
            if (MouseSettings::buttonIds().contains(button))
                mouse.buttons[button].command = value;
        }
    }
    return mice;
}

bool write(const QString &path, const QMap<QString, MouseSettings> &mice, QString *error) {
    QString text = "# Squeak's mouse settings: device, setting, value, separated by tabs.\n"
                   "# Change them in Squeak; ~/.config/hypr/squeak.lua applies them.\n";
    for (auto it = mice.begin(); it != mice.end(); ++it) {
        if (!fitsOnALine(it.key()) || it.key().contains('\t'))
            continue;
        const MouseSettings &m = it.value();
        const QString prefix = it.key() + '\t';
        text += prefix + "sensitivity\t" + number(m.sensitivity) + '\n';
        text += prefix + "accel_profile\t" + (m.acceleration ? "adaptive" : "flat") + '\n';
        text += prefix + "scroll_factor\t" + number(m.scrollFactor) + '\n';
        text += prefix + "natural_scroll\t" + (m.naturalScroll ? "true" : "false") + '\n';
        text += prefix + "left_handed\t" + (m.leftHanded ? "true" : "false") + '\n';
        text += prefix + "thumb_wheel_left\t" + m.thumbWheelLeft + '\n';
        text += prefix + "thumb_wheel_right\t" + m.thumbWheelRight + '\n';
        // Old Squeak versions read one setting for both directions.
        if (m.thumbWheelLeft == m.thumbWheelRight)
            text += prefix + "thumb_wheel\t" + m.thumbWheelLeft + '\n';
        for (const QString &button : MouseSettings::buttonIds()) {
            const ButtonAction action = m.buttons.value(button);
            text += prefix + "button." + button + '\t' + action.action + '\n';
            if (!action.command.isEmpty())
                text += prefix + "command." + button + '\t' + oneLine(action.command) + '\n';
        }
    }
    return saveAtomically(path, text.toUtf8(), error);
}

QString luaQuote(const QString &text) {
    // Byte by byte over the UTF-8, which Lua strings hold as it is: only the
    // quote, the backslash and control bytes need escaping.
    QByteArray quoted = "\"";
    for (const char c : text.toUtf8()) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '\\' || c == '"')
            quoted += QByteArray("\\") + c;
        else if (byte < 0x20 || byte == 0x7f)
            quoted += QString("\\%1").arg(byte, 3, 10, QChar('0')).toLatin1();
        else
            quoted += c;
    }
    quoted += '"';
    return QString::fromUtf8(quoted);
}

QString loaderLua(const QString &dataPath) {
    return QString(R"lua(-- Written by Squeak, which rewrites this file each time it starts: change your
-- mouse settings in Squeak rather than here. They are read from the file below
-- as data and never run as code, since device names come from the hardware.
local path = %1

-- Runs a shell command unless one ran in the last 0.4 s: the thumb wheel
-- sends several events for one roll, which would toggle back and forth.
local function audio(command)
  return "sh -c 'n=$(date +%s%N); f=\"${XDG_RUNTIME_DIR:-/tmp}/squeak-audio\"; "
    .. "if [ -f \"$f\" ] && [ $((n - $(cat \"$f\"))) -lt 400000000 ]; then exit 0; fi; "
    .. "echo $n > \"$f\"; " .. command .. "'"
end

-- The actions a button can take, as Omarchy's own bindings write them.
local actions = {
  nothing = function() return function() end end,
  workspace_previous = function() return hl.dsp.focus({ workspace = "m-1" }) end,
  workspace_next = function() return hl.dsp.focus({ workspace = "m+1" }) end,
  close_window = function() return hl.dsp.window.close() end,
  fullscreen = function() return hl.dsp.window.fullscreen({ mode = "fullscreen" }) end,
  toggle_floating = function() return hl.dsp.window.float({ action = "toggle" }) end,
  scratchpad = function() return hl.dsp.workspace.toggle_special("scratchpad") end,
  omarchy_menu = function() return hl.dsp.exec_cmd("omarchy-menu toggle root") end,
  screenshot = function() return hl.dsp.exec_cmd("omarchy-capture-screenshot") end,
  play_pause = function() return hl.dsp.exec_cmd("omarchy-shell media playPause") end,
  next_track = function() return hl.dsp.exec_cmd("omarchy-shell media next") end,
  previous_track = function() return hl.dsp.exec_cmd("omarchy-shell media previous") end,
  -- System audio, so they work whichever Discord (or call app) is in use.
  mic_mute = function() return hl.dsp.exec_cmd(audio("wpctl set-mute @DEFAULT_AUDIO_SOURCE@ toggle")) end,
  mic_deafen = function()
    return hl.dsp.exec_cmd(audio("if wpctl get-volume @DEFAULT_AUDIO_SINK@ | grep -q MUTED; then m=0; else m=1; fi; "
      .. "wpctl set-mute @DEFAULT_AUDIO_SINK@ $m; wpctl set-mute @DEFAULT_AUDIO_SOURCE@ $m"))
  end,
}
local buttons = { middle = "mouse:274", back = "mouse:275", forward = "mouse:276", extra = "mouse:277" }

-- What the thumb wheel, a sideways scroll to Hyprland, does each way.
local wheels = {
  nothing = function() return function() end, function() end end,
  workspaces = function() return hl.dsp.focus({ workspace = "m-1" }), hl.dsp.focus({ workspace = "m+1" }) end,
  windows = function() return hl.dsp.focus({ direction = "l" }), hl.dsp.focus({ direction = "r" }) end,
  volume = function()
    return hl.dsp.exec_cmd("omarchy-audio-output-volume lower"), hl.dsp.exec_cmd("omarchy-audio-output-volume raise")
  end,
  tracks = function()
    return hl.dsp.exec_cmd("omarchy-shell media previous"), hl.dsp.exec_cmd("omarchy-shell media next")
  end,
  -- The same action whichever way the wheel rolls.
  mic_mute = function() return actions.mic_mute(), actions.mic_mute() end,
  mic_deafen = function() return actions.mic_deafen(), actions.mic_deafen() end,
}

-- Squeak runs this file again while Hyprland runs, so first drop the binds it
-- made last time, and only those.
for key in pairs(_G.squeak_bound or {}) do
  hl.unbind(key)
end
_G.squeak_bound = {}

local file = io.open(path, "r")
if not file then
  return
end
local mice, order = {}, {}
for line in file:lines() do
  local name, key, value = line:match("^([^\t#][^\t]*)\t([^\t]+)\t(.*)$")
  if name then
    if not mice[name] then
      mice[name] = {}
      order[#order + 1] = name
    end
    mice[name][key] = value
  end
end
file:close()

local function clamp(value, low, high, default)
  value = tonumber(value)
  if not value then
    return default
  end
  return math.max(low, math.min(high, value))
end

for _, name in ipairs(order) do
  local settings = mice[name]
  hl.device({
    name = name,
    sensitivity = clamp(settings.sensitivity, -1, 1, 0),
    accel_profile = settings.accel_profile == "flat" and "flat" or "adaptive",
    scroll_factor = clamp(settings.scroll_factor, 0.1, 10, 1),
    natural_scroll = settings.natural_scroll == "true",
    left_handed = settings.left_handed == "true",
  })

  for button, key in pairs(buttons) do
    local action = settings["button." .. button]
    local dispatcher
    if action == "command" then
      local command = settings["command." .. button]
      if command and command ~= "" then
        dispatcher = hl.dsp.exec_cmd(command)
      end
    elseif actions[action] then
      dispatcher = actions[action]()
    end
    if dispatcher then
      hl.bind(key, dispatcher, {
        description = "Squeak: " .. button .. " button",
        device = { inclusive = true, list = { name } },
      })
      _G.squeak_bound[key] = true
    end
  end

  -- Each direction of the thumb wheel is its own setting. "default" has no
  -- entry in wheels, so the mouse keeps scrolling sideways as it always did;
  -- "nothing" binds a no-op. select picks that direction out of the pair.
  local function bindWheel(key, action, direction, name)
    local wheel = wheels[action]
    if not wheel then
      return
    end
    local dispatcher = select(direction, wheel())
    local device = { inclusive = true, list = { name } }
    hl.bind(key, dispatcher, { description = "Squeak: thumb wheel", device = device })
    _G.squeak_bound[key] = true
  end
  -- A file written by an old Squeak has only thumb_wheel; it set both ways.
  bindWheel("mouse_left", settings.thumb_wheel_left or settings.thumb_wheel, 1, name)
  bindWheel("mouse_right", settings.thumb_wheel_right or settings.thumb_wheel, 2, name)
end
)lua")
        .arg(luaQuote(dataPath));
}

bool writeLoader(const QString &path, const QString &dataPath, QString *error) {
    const QByteArray contents = loaderLua(dataPath).toUtf8();
    QFile current(path);
    if (current.open(QIODevice::ReadOnly) && current.readAll() == contents)
        return true;
    return saveAtomically(path, contents, error);
}

QString hookLines() {
    return "\n-- Mouse settings from Squeak, which writes hypr/squeak.lua. Delete these\n"
           "-- lines to stop applying them when Hyprland starts.\n"
           "do\n"
           "  local squeak = package.searchpath(\"hypr.squeak\", package.path)\n"
           "  if squeak then\n"
           "    dofile(squeak)\n"
           "  end\n"
           "end\n";
}

bool hooked(const QString &hyprlandLua) {
    QFile file(hyprlandLua);
    return file.open(QIODevice::ReadOnly) && file.readAll().contains("\"hypr.squeak\"");
}

bool hook(const QString &hyprlandLua, QString *error) {
    QFile file(hyprlandLua);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = hyprlandLua + ": " + file.errorString();
        return false;
    }
    QByteArray contents = file.readAll();
    file.close();
    if (contents.contains("\"hypr.squeak\""))
        return true;
    if (!contents.isEmpty() && !contents.endsWith('\n'))
        contents += '\n';
    contents += hookLines().toUtf8();
    return saveAtomically(hyprlandLua, contents, error);
}

} // namespace Settings
