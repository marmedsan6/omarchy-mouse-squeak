// Checks Model.js with node: `node tests/model.test.mjs`. QML gives strings
// an arg() method, so the test adds the same one.
import { readFileSync } from "node:fs"
import vm from "node:vm"
import assert from "node:assert/strict"

// QML's arg() fills the lowest-numbered placeholder. Model.js runs in its own
// context, whose strings have their own prototype.
const arg = `String.prototype.arg = function (value) {
  const n = Math.min(...[...this.matchAll(/%(\\d+)/g)].map(m => Number(m[1])))
  return this.replaceAll("%" + n, String(value))
}`
const Model = vm.createContext({})
vm.runInContext(arg, Model)
vm.runInContext(readFileSync(new URL("../Model.js", import.meta.url), "utf8"), Model)
const en = JSON.parse(readFileSync(new URL("../i18n/en.json", import.meta.url), "utf8"))
const t = key => en[key] ?? key
const number = n => String(n)

const MOUSE = 5, KEYBOARD = 6
const states = { Charging: 1, FullyCharged: 4 }
const devices = [
  { type: MOUSE, model: "MX Master 3S", percentage: 0.8, state: 2, isPresent: true },
  { type: KEYBOARD, model: "MX Keys", percentage: 0.1, state: 2, isPresent: true },
  { type: MOUSE, model: "Gone", percentage: 0.5, state: 2, isPresent: false },
  { type: MOUSE, model: '<img src="https://example.invalid/t">', percentage: 0.12, state: 2, isPresent: true },
]

// Only present mice, and markup in a name can't reach the tooltip.
const mice = Model.mice(devices, MOUSE, states)
assert.equal(mice.length, 2)
for (const sink of [mice[1].model, Model.tooltip(mice, t, number)])
  assert.ok(!sink.includes("<") && !sink.includes(">"), sink)

// The bar shows the mouse that runs out first, in the urgent color when low.
assert.equal(Model.shown(mice).percent, 12)
assert.ok(Model.low(Model.shown(mice)))
assert.ok(!Model.low({ percent: 12, charging: true }))
assert.equal(Model.shown([]), null)

// One tooltip line per mouse, then how to open Squeak.
const one = Model.mice([devices[0]], MOUSE, states)
assert.equal(Model.tooltip(one, t, number), "MX Master 3S: 80%\nClick to set up your mouse, right-click to open Squeak")
const full = Model.mice([{ ...devices[0], percentage: 1, state: 4 }], MOUSE, states)
assert.equal(Model.tooltip(full, t, number).split("\n")[0], "MX Master 3S: fully charged")
const charging = Model.mice([{ ...devices[0], state: 1 }], MOUSE, states)
assert.equal(Model.tooltip(charging, t, number).split("\n")[0], "MX Master 3S: 80%, charging")
assert.equal(Model.tooltip([], t, number).split("\n")[0], "No mouse battery reported")
const nameless = Model.mice([{ ...devices[0], model: "" }], MOUSE, states)
assert.equal(Model.tooltip(nameless, t, number).split("\n")[0], "Mouse: 80%")

// Every catalog has the English keys' placeholders and nothing else.
for (const code of ["es", "da"]) {
  const catalog = JSON.parse(readFileSync(new URL(`../i18n/${code}.json`, import.meta.url), "utf8"))
  for (const [key, text] of Object.entries(catalog)) {
    assert.ok(key in en, `${code}: ${key} not in en.json`)
    assert.deepEqual(text.match(/%\d/g)?.sort(), en[key].match(/%\d/g)?.sort(), `${code}: ${key}`)
  }
}
console.log("model tests passed")

// The language: Omarchy's pick wins (the QML checks that), else the locale.
assert.equal(Model.languageFromLocale(undefined, null, "es_ES.UTF-8"), "es-ES")
assert.equal(Model.languageFromLocale("", "pt_BR.UTF-8", "es_ES.UTF-8"), "pt-BR")
assert.equal(Model.languageFromLocale("da_DK@euro", "", ""), "da-DK")
assert.equal(Model.languageFromLocale("", "", "C.UTF-8"), "en")
assert.equal(Model.languageFromLocale("", "", "POSIX"), "en")
assert.equal(Model.languageFromLocale(undefined, undefined, undefined), "en")
assert.equal(Model.formatDecimal(1.5, 1, ","), "1,5")
assert.equal(Model.formatDecimal(-0.25, 2, "."), "-0.25")

// Squeak's status, checked: bad devices dropped, values clamped, markup kept out.
const status = Model.parseStatus(JSON.stringify({
  error: "",
  mice: [
    { device: "logitech-mx-master-3s", name: "Logitech MX Master 3S",
      settings: { sensitivity: 4, scrollFactor: 0.1, acceleration: false, naturalScroll: true,
                  leftHanded: "yes", thumbWheel: "rockets",
                  buttons: { middle: "screenshot", back: "command", forward: "rm -rf", extra: 3 } } },
    { device: "evil\nname", name: "x" },
    { device: "", name: "empty" },
    { device: "by-tech-r83-mouse", name: '<img src="https://example.invalid/t">' },
  ]
}))
assert.equal(status.mice.length, 2)
const mx = status.mice[0].settings
assert.deepEqual([mx.sensitivity, mx.scrollFactor, mx.acceleration, mx.naturalScroll, mx.leftHanded, mx.thumbWheel],
                 [1, 0.2, false, true, false, "default"])
assert.deepEqual(JSON.parse(JSON.stringify(mx.buttons)), { middle: "screenshot", back: "command", forward: "default", extra: "default" })
assert.ok(!status.mice[1].name.includes("<"))
assert.equal(status.mice[1].settings.sensitivity, 0)
assert.deepEqual(JSON.parse(JSON.stringify(Model.parseStatus("not json"))), { mice: [], error: "unreadable status" })
assert.deepEqual(JSON.parse(JSON.stringify(Model.parseStatus(""))), { mice: [], error: "" })
assert.equal(Model.parseStatus("x".repeat(70000)).error, "status too large")

// The mouse shown: the current one, else the one with a battery, else the first.
const batteries = [{ model: "MX Master 3S", percent: 80 }]
assert.equal(Model.pickDevice(status.mice, "", batteries), "logitech-mx-master-3s")
assert.equal(Model.pickDevice(status.mice, "by-tech-r83-mouse", batteries), "by-tech-r83-mouse")
assert.equal(Model.pickDevice(status.mice, "gone", []), "logitech-mx-master-3s")
assert.equal(Model.pickDevice([], "gone", batteries), "")
assert.equal(Model.batteryFor("logitech-mx-master-3s", batteries).percent, 80)
assert.equal(Model.batteryFor("by-tech-r83-mouse", batteries), null)

// What the panel asks squeak to change; anything else is refused before it runs.
// (Arrays from Model.js's context get this one's prototype for deepEqual.)
const own = value => JSON.parse(JSON.stringify(value))
assert.deepEqual(own(Model.setArgs("sensitivity", 0.333)), ["sensitivity", "0.33"])
assert.deepEqual(own(Model.setArgs("scrollFactor", 9)), ["scroll_factor", "3.00"])
assert.deepEqual(own(Model.setArgs("acceleration", false)), ["accel_profile", "flat"])
assert.deepEqual(own(Model.setArgs("leftHanded", true)), ["left_handed", "true"])
assert.deepEqual(own(Model.setArgs("button.back", "screenshot")), ["button.back", "screenshot"])
assert.equal(Model.setArgs("button.back", "command"), null)
assert.equal(Model.setArgs("button.side", "screenshot"), null)
assert.equal(Model.setArgs("thumbWheel", "rockets"), null)
assert.equal(Model.setArgs("format", "disk"), null)
const changed = Model.withChange(mx, "button.extra", "play_pause")
assert.equal(changed.buttons.extra, "play_pause")
assert.equal(mx.buttons.extra, "default")
console.log("panel model tests passed")
