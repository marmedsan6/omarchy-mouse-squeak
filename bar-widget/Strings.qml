import QtQuick
import Quickshell
import qs.Commons as Commons
import "Model.js" as Model

// The plugin's strings, like Commons.Translations, but while no language is
// picked under Setup > Region > Language (no ~/.config/omarchy/language) they
// follow the system locale ($LANG) instead of falling to English. A pick
// still wins, and switching it re-renders every binding that calls t().
QtObject {
  id: root

  property var directory: ""

  readonly property bool picked: String(Commons.I18n.languageFile.text || "").trim() !== ""
  readonly property string language: picked
    ? Commons.I18n.language
    : Model.languageFromLocale(Quickshell.env("LC_ALL"), Quickshell.env("LC_MESSAGES"), Quickshell.env("LANG"))
  readonly property string baseLanguage: language.split("-")[0]
  // How numbers are written: Omarchy's registry for a pick, Qt's locale otherwise.
  readonly property string decimal: picked ? Commons.I18n.decimal : Qt.locale(language.replace("-", "_")).decimalPoint
  readonly property string directoryPath: String(directory).replace(/^file:\/\//, "").replace(/\/+$/, "")

  readonly property var strings: {
    var merged = ({})
    var layers = [parse(englishFile.text), parse(baseFile.text), parse(languageFile.text)]
    for (var i = 0; i < layers.length; i++)
      for (var key in layers[i])
        if (typeof layers[i][key] === "string" && layers[i][key] !== "") merged[key] = layers[i][key]
    return merged
  }

  function t(key) {
    var value = root.strings[key]
    return typeof value === "string" ? value : key
  }

  function number(value, decimals) {
    return Model.formatDecimal(value, decimals || 0, root.decimal)
  }

  function parse(raw) {
    try {
      var parsed = JSON.parse(raw || "{}")
      return parsed && typeof parsed === "object" && !Array.isArray(parsed) ? parsed : ({})
    } catch (e) {
      return ({})
    }
  }

  function catalogPath(code) {
    return root.directoryPath !== "" ? root.directoryPath + "/" + code + ".json" : ""
  }

  property Commons.WatchedFile englishFile: Commons.WatchedFile { path: root.catalogPath("en") }
  property Commons.WatchedFile baseFile: Commons.WatchedFile {
    path: root.baseLanguage !== root.language && root.baseLanguage !== "en" ? root.catalogPath(root.baseLanguage) : ""
  }
  property Commons.WatchedFile languageFile: Commons.WatchedFile {
    path: root.language !== "en" ? root.catalogPath(root.language) : ""
  }
}
