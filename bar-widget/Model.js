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
                 "previous_track"]
var wheelIds = ["default", "nothing", "workspaces", "windows", "volume", "tracks"]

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
  var out = {
    sensitivity: clamp(s.sensitivity, -1, 1, 0),
    scrollFactor: clamp(s.scrollFactor, 0.2, 3, 1),
    acceleration: s.acceleration !== false,
    naturalScroll: s.naturalScroll === true,
    leftHanded: s.leftHanded === true,
    thumbWheel: oneOf(s.thumbWheel, wheelIds, "default"),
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
  case "thumbWheel": return wheelIds.indexOf(value) >= 0 ? ["thumb_wheel", value] : null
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
