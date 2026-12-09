// The widget's decisions, kept apart from QML so tests/model.test.mjs can
// check them with node, without a shell.

// UPower's model names come from the hardware, and the bar's tooltip renders
// rich text when it sees markup, so angle brackets never reach it.
function plain(text) {
  var s = text === undefined || text === null ? "" : String(text)
  s = s.replace(/</g, "‹").replace(/>/g, "›").replace(/[\u0000-\u001F\u007F]/g, " ").trim()
  return s.length > 60 ? s.slice(0, 59) + "…" : s
}

// The mice among UPower's devices, as the widget shows them. `states` holds
// UPowerDeviceState's Charging and FullyCharged.
function mice(devices, mouseType, states) {
  var list = []
  for (var i = 0; i < (devices || []).length; i++) {
    var d = devices[i]
    if (!d || d.type !== mouseType || d.isPresent === false) continue
    var percent = Math.round(Number(d.percentage) * 100)
    if (!isFinite(percent)) continue
    list.push({
      model: plain(d.model),
      percent: Math.max(0, Math.min(100, percent)),
      charging: d.state === states.Charging,
      full: d.state === states.FullyCharged
    })
  }
  return list
}

// The mouse the bar shows: the one that will run out first.
function shown(list) {
  var pick = null
  for (var i = 0; i < list.length; i++)
    if (!pick || list[i].percent < pick.percent) pick = list[i]
  return pick
}

function low(mouse) {
  return !!mouse && mouse.percent <= 15 && !mouse.charging
}

// One tooltip line per mouse. `t` is the plugin's strings.t, `number` formats
// a number in the user's language.
function line(mouse, t, number) {
  var name = mouse.model || t("mouse")
  if (mouse.charging) return t("tooltip.charging").arg(name).arg(number(mouse.percent))
  if (mouse.full) return t("tooltip.full").arg(name)
  if (low(mouse)) return t("tooltip.low").arg(name).arg(number(mouse.percent))
  return t("tooltip.battery").arg(name).arg(number(mouse.percent))
}

function tooltip(list, t, number) {
  var lines = []
  for (var i = 0; i < list.length; i++) lines.push(line(list[i], t, number))
  if (!lines.length) lines.push(t("tooltip.none"))
  lines.push(t("tooltip.open"))
  return lines.join("\n")
}

// ---- Language -------------------------------------------------------------

// The language for the plugin's strings: Omarchy's pick when there is one,
// otherwise the system locale's, POSIX order (LC_ALL, LC_MESSAGES, LANG).
// es_ES.UTF-8 is es-ES, whose catalog falls back to es; C or POSIX is English.
function languageFromLocale(lcAll, lcMessages, lang) {
  var values = [lcAll, lcMessages, lang]
  var locale = ""
  for (var i = 0; i < values.length; i++) {
    var v = values[i] === undefined || values[i] === null ? "" : String(values[i]).trim()
    if (v !== "") { locale = v; break }
  }
  var code = locale.split(".")[0].split("@")[0].replace(/_/g, "-")
  return /^[a-z]{2,3}(-[A-Za-z]{2})?$/.test(code) ? code : "en"
}

// A number with this decimal separator, rounded to `decimals`.
function formatDecimal(value, decimals, separator) {
  var text = Number(value).toFixed(decimals)
  return separator && separator !== "." ? text.replace(".", separator) : text
}

// ---- Squeak's status ------------------------------------------------------

var buttonIds = ["middle", "back", "forward", "extra"]
var actionIds = ["default", "nothing", "workspace_previous", "workspace_next", "close_window", "fullscreen",
                 "toggle_floating", "scratchpad", "omarchy_menu", "screenshot", "play_pause", "next_track",
                 "previous_track", "mic_mute", "mic_deafen"]
var wheelIds = ["default", "nothing", "workspaces", "windows", "volume", "tracks", "mic_mute", "mic_deafen"]

function clamp(value, low, high, fallback) {
  var n = Number(value)
  if (!isFinite(n)) return fallback
  return Math.max(low, Math.min(high, n))
}

function oneOf(value, ids, fallback) {
  return ids.indexOf(value) >= 0 ? value : fallback
}

// One mouse's settings from `squeak --status`, each value checked. A button
// set to a command keeps "command", which only the window edits.
function settings(raw) {
  var s = raw && typeof raw === "object" ? raw : {}
  var buttons = s.buttons && typeof s.buttons === "object" ? s.buttons : {}
  // An older squeak only reports one thumbWheel for both directions.
  var legacyWheel = oneOf(s.thumbWheel, wheelIds, "default")
  var out = {
    sensitivity: clamp(s.sensitivity, -1, 1, 0),
    scrollFactor: clamp(s.scrollFactor, 0.2, 3, 1),
    acceleration: s.acceleration !== false,
    naturalScroll: s.naturalScroll === true,
    leftHanded: s.leftHanded === true,
    thumbWheelLeft: oneOf(s.thumbWheelLeft, wheelIds, legacyWheel),
    thumbWheelRight: oneOf(s.thumbWheelRight, wheelIds, legacyWheel),
    buttons: {}
  }
  for (var i = 0; i < buttonIds.length; i++)
    out.buttons[buttonIds[i]] = oneOf(buttons[buttonIds[i]], actionIds.concat(["command"]), "default")
  return out
}

// `squeak --status` output, bounded and checked: { mice: [...], error }.
// Device names come from the hardware: they are passed back to squeak as one
// argument each, never through a shell, and shown through plain().
function parseStatus(text) {
  var raw = String(text || "")
  if (raw.length > 65536) return { mice: [], error: "status too large" }
  var data
  try { data = JSON.parse(raw) } catch (e) { return { mice: [], error: raw.trim() ? "unreadable status" : "" } }
  if (!data || typeof data !== "object") return { mice: [], error: "unreadable status" }
  var list = Array.isArray(data.mice) ? data.mice.slice(0, 16) : []
  var mice = []
  for (var i = 0; i < list.length; i++) {
    var m = list[i]
    if (!m || typeof m.device !== "string" || !m.device || m.device.length > 256) continue
    if (/[\u0000-\u001F\u007F]/.test(m.device)) continue
    mice.push({ device: m.device, name: plain(m.name) || plain(m.device), settings: settings(m.settings) })
  }
  return { mice: mice, error: typeof data.error === "string" ? plain(data.error) : "" }
}

// Hyprland names a device by its hardware name, lowercased, dashes for spaces;
// UPower's model name is in it.
function batteryMatches(device, model) {
  var form = String(model || "").trim().toLowerCase().replace(/ /g, "-")
  return form !== "" && String(device || "").indexOf(form) >= 0
}

// The battery UPower reports for this Hyprland device, or null.
function batteryFor(device, batteries) {
  for (var i = 0; i < (batteries || []).length; i++)
    if (batteryMatches(device, batteries[i].model)) return batteries[i]
  return null
}

// Which mouse the panel shows: the one already shown if it is still there,
// else the first with a battery (the wireless one, with most to set up), else
// the first.
function pickDevice(mice, current, batteries) {
  var i
  for (i = 0; i < mice.length; i++) if (mice[i].device === current) return current
  for (i = 0; i < mice.length; i++) if (batteryFor(mice[i].device, batteries)) return mice[i].device
  return mice.length ? mice[0].device : ""
}

// The settings-file key and value `squeak --set` takes for a panel change.
function setArgs(what, value) {
  switch (what) {
  case "sensitivity": return ["sensitivity", formatDecimal(clamp(value, -1, 1, 0), 2, ".")]
  case "scrollFactor": return ["scroll_factor", formatDecimal(clamp(value, 0.2, 3, 1), 2, ".")]
  case "acceleration": return ["accel_profile", value ? "adaptive" : "flat"]
  case "naturalScroll": return ["natural_scroll", value ? "true" : "false"]
  case "leftHanded": return ["left_handed", value ? "true" : "false"]
  case "thumbWheelLeft": return wheelIds.indexOf(value) >= 0 ? ["thumb_wheel_left", value] : null
  case "thumbWheelRight": return wheelIds.indexOf(value) >= 0 ? ["thumb_wheel_right", value] : null
  }
  if (what.indexOf("button.") === 0 && buttonIds.indexOf(what.slice(7)) >= 0 && actionIds.indexOf(value) >= 0)
    return [what, value]
  return null
}

// A copy of `s` with one change, as the panel shows it before squeak confirms.
function withChange(s, what, value) {
  var next = JSON.parse(JSON.stringify(s))
  if (what.indexOf("button.") === 0) next.buttons[what.slice(7)] = value
  else next[what] = value
  return next
}

// ---- Panel keyboard cursor -------------------------------------------------

// The rows j/k walk, in order: the mouse picker when there is more than one,
// the settings, then "more". Without settings there is only "more".
function cursorRows(hasSettings, mouseCount) {
  if (!hasSettings) return ["more"]
  var rows = []
  if (mouseCount > 1) rows.push("mouse")
  rows.push("speed", "scroll", "acceleration", "naturalScroll", "leftHanded",
            "button.middle", "button.back", "button.forward", "button.extra",
            "thumbWheelLeft", "thumbWheelRight", "more")
  return rows
}

// The row `dy` away from `row`, kept inside the list; an unknown row starts
// from the first.
function movedCursor(rows, row, dy) {
  var i = rows.indexOf(row)
  return rows[Math.max(0, Math.min(rows.length - 1, (i < 0 ? 0 : i) + dy))]
}

// The value `dx` steps away from `value` in `ids`, kept at the ends; an
// unknown value starts from the first.
function stepped(what, value, ids, dx) {
  var i = ids.indexOf(value)
  return { what: what, value: ids[Math.max(0, Math.min(ids.length - 1, (i < 0 ? 0 : i) + dx))] }
}

// What h/l does to the row under the cursor: the setting and its new value,
// or { selectMouse: step } for the mouse picker. null for a row that does not
// adjust. Each thumb wheel row adjusts only its own direction.
function adjusted(row, settings, dx) {
  if (!settings) return null
  switch (row) {
  case "mouse": return { selectMouse: dx }
  case "speed": return { what: "sensitivity", value: clamp(Math.round((settings.sensitivity + dx * 0.05) * 20) / 20, -1, 1, 0) }
  case "scroll": return { what: "scrollFactor", value: clamp(Math.round((settings.scrollFactor + dx * 0.1) * 10) / 10, 0.2, 3, 1) }
  case "acceleration": case "naturalScroll": case "leftHanded": return { what: row, value: dx > 0 }
  case "thumbWheelLeft": case "thumbWheelRight": return stepped(row, settings[row], wheelIds, dx)
  case "more": return null
  }
  return row.indexOf("button.") === 0 ? stepped(row, settings.buttons[row.slice(7)], actionIds, dx) : null
}
