import QtQuick
import QtQuick.Controls
import Quickshell
import Quickshell.Io
import Quickshell.Services.UPower
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "Model.js" as Model

// A mouse in the bar with its battery, from UPower's change signals, never
// polled. A click drops down a panel that sets the mouse up; it draws the
// controls and leaves the settings file, the loader and Hyprland to the
// squeak binary (`squeak --status`, `squeak --set`). A right click, or "More
// in Squeak", opens the full window.
Panel {
  id: root
  moduleName: "mariobox.squeak"
  ipcTarget: "mariobox.squeak"

  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight

  // Items inside the panel's lazily built content, null until it first opens.
  readonly property Item panelFlick: panel.loadedContent ? panel.loadedContent.panelFlick : null
  readonly property Item panelColumn: panel.loadedContent ? panel.loadedContent.panelColumn : null

  readonly property color foreground: bar ? bar.foreground : Commons.Color.foreground
  readonly property color background: bar ? bar.background : Commons.Color.background
  readonly property color accent: Commons.Color.accent
  readonly property color urgent: bar ? bar.urgent : Commons.Color.urgent
  readonly property color dim: Qt.darker(foreground, 1.4)
  readonly property string fontFamily: bar ? bar.fontFamily : Style.font.family

  Strings { id: strings; directory: Qt.resolvedUrl("i18n") }

  // ---- Battery, from UPower ---------------------------------------------------

  property var batteries: Model.mice(UPower.devices ? UPower.devices.values : [], UPowerDeviceType.Mouse, {
    Charging: UPowerDeviceState.Charging,
    FullyCharged: UPowerDeviceState.FullyCharged
  })
  readonly property var lowest: Model.shown(batteries)
  readonly property bool low: Model.low(lowest)

  // ---- Settings, from squeak ----------------------------------------------------

  property var squeakMice: []
  property string device: ""
  property bool loaded: false
  property bool squeakMissing: false
  property string hyprlandError: ""
  property bool changeFailed: false
  property var queue: []

  readonly property var current: {
    for (var i = 0; i < squeakMice.length; i++)
      if (squeakMice[i].device === device) return squeakMice[i]
    return null
  }
  readonly property var settings: current ? current.settings : null
  readonly property var currentBattery: current ? Model.batteryFor(current.device, batteries) : null

  function refresh() {
    if (statusProc.running) return
    statusProc.started = false
    statusProc.running = true
  }

  function applyStatus(text) {
    var status = Model.parseStatus(text)
    squeakMice = status.mice
    hyprlandError = status.error
    device = Model.pickDevice(status.mice, device, batteries)
    loaded = true
  }

  // Shows the change at once, then has squeak save and apply it. A queued
  // change to the same setting is replaced, so a run of key presses lands as
  // its last value.
  function change(what, value) {
    if (!current) return
    var args = Model.setArgs(what, value)
    if (!args) return
    var list = squeakMice.slice()
    for (var i = 0; i < list.length; i++) {
      if (list[i].device !== device) continue
      list[i] = { device: list[i].device, name: list[i].name, settings: Model.withChange(list[i].settings, what, value) }
    }
    squeakMice = list
    var next = queue.filter(function(e) { return !(e.device === root.device && e.key === args[0]) })
    next.push({ device: device, key: args[0], value: args[1] })
    queue = next
    changeFailed = false
    runNext()
  }

  function runNext() {
    if (setProc.running || queue.length === 0) return
    var next = queue[0]
    queue = queue.slice(1)
    setProc.command = ["squeak", "--set", next.device, next.key, next.value]
    setProc.running = true
  }

  function selectMouse(step) {
    if (squeakMice.length < 2) return
    var i = 0
    for (var k = 0; k < squeakMice.length; k++) if (squeakMice[k].device === device) i = k
    device = squeakMice[(i + step + squeakMice.length) % squeakMice.length].device
  }

  function openSqueak() {
    root.close()
    Quickshell.execDetached(["uwsm-app", "--", "squeak"])
  }

  Process {
    id: statusProc
    property bool started: false
    command: ["squeak", "--status"]
    onStarted: started = true
    // A squeak that never started is one that isn't installed.
    onRunningChanged: if (!running) root.squeakMissing = !started
    stdout: StdioCollector {
      waitForEnd: true
      onStreamFinished: if (statusProc.started) root.applyStatus(text)
    }
  }

  Process {
    id: setProc
    stderr: StdioCollector { id: setErrors; waitForEnd: true }
    onExited: function(exitCode) {
      if (exitCode !== 0) {
        // What squeak saved is what counts: drop the rest and read it back.
        root.changeFailed = true
        root.queue = []
        root.refresh()
      }
      Qt.callLater(root.runNext)
    }
  }

  // ---- Wording --------------------------------------------------------------------

  function speedText(value) {
    if (Math.abs(value) < 0.005) return strings.t("panel.normal")
    return (value > 0 ? "+" : "−") + strings.number(Math.abs(value), 2)
  }

  readonly property string batteryText: {
    var b = currentBattery
    if (!b) return strings.t("panel.noBattery")
    if (b.charging) return strings.t("panel.charging").arg(strings.number(b.percent))
    if (b.full) return strings.t("panel.full")
    if (Model.low(b)) return strings.t("panel.low").arg(strings.number(b.percent))
    return strings.t("panel.battery").arg(strings.number(b.percent))
  }

  function actionOptions(currentValue) {
    var ids = Model.actionIds.slice()
    // A command is only edited in the window; it shows while it is the one set.
    if (currentValue === "command") ids.push("command")
    return ids.map(function(id) { return { value: id, label: strings.t("action." + id) } })
  }

  readonly property var wheelOptions: Model.wheelIds.map(function(id) {
    return { value: id, label: strings.t("wheel." + id) }
  })

  readonly property var mouseOptions: squeakMice.map(function(m) { return { value: m.device, label: m.name } })

  // ---- Keyboard cursor -----------------------------------------------------------
  // j/k walk the rows, h/l adjust the one under the cursor, Enter/Space
  // toggles it or opens its list. Hovering moves the same cursor.
  property bool cursorActive: false
  property string cursorRow: ""
  property string openDropdown: ""
  property var dropdownRows: ({})

  readonly property var cursorRows: Model.cursorRows(!!settings, squeakMice.length)
  onCursorRowsChanged: if (cursorRows.indexOf(cursorRow) < 0) cursorRow = cursorRows[0]

  function setCursor(key) {
    if (openDropdown !== "") return
    cursorActive = true
    cursorRow = key
  }

  function moveCursor(dy) {
    cursorRow = Model.movedCursor(cursorRows, cursorRow, dy)
    if (cursorRow === cursorRows[0] && panelFlick) panelFlick.contentY = 0
  }

  function adjustCursor(dx) {
    var step = Model.adjusted(cursorRow, settings, dx)
    if (!step) return
    if (step.selectMouse !== undefined) selectMouse(step.selectMouse)
    else change(step.what, step.value)
  }

  function activateCursor() {
    switch (cursorRow) {
    case "speed": case "scroll": break
    case "acceleration": case "naturalScroll": case "leftHanded": if (settings) change(cursorRow, !settings[cursorRow]); break
    case "more": openSqueak(); break
    default:
      if (dropdownRows[cursorRow]) dropdownRows[cursorRow].toggle()
    }
  }

  function ensureCursorVisible(item) {
    if (!item || !panelFlick || !panelColumn) return
    var maxY = Math.max(0, panelFlick.contentHeight - panelFlick.height)
    if (maxY <= 0) return
    var margin = Style.space(6)
    var top = item.mapToItem(panelColumn, 0, 0).y
    var bottom = top + item.height
    if (top < panelFlick.contentY + margin) panelFlick.contentY = Math.max(0, Math.min(maxY, top - margin))
    else if (bottom > panelFlick.contentY + panelFlick.height - margin)
      panelFlick.contentY = Math.max(0, Math.min(maxY, bottom + margin - panelFlick.height))
  }

  onOpenedChanged: {
    if (opened) {
      cursorActive = false
      cursorRow = cursorRows[0]
      changeFailed = false
      if (panelFlick) panelFlick.contentY = 0
      refresh()
    } else {
      for (var key in dropdownRows) if (dropdownRows[key]) dropdownRows[key].close()
    }
  }

  // ---- Bar button -------------------------------------------------------------------

  WidgetButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    text: root.lowest
      ? "\u{F037D} " + strings.t("percent").arg(strings.number(root.lowest.percent)) + (root.lowest.charging ? " \u{F140B}" : "")
      : "\u{F037D}"
    active: root.low
    tooltipText: root.opened ? "" : Model.tooltip(root.batteries, strings.t, function(n) { return strings.number(n) })
    onPressed: function(mouseButton) {
      if (mouseButton === Qt.RightButton) root.openSqueak()
      else root.toggle()
    }
  }

  // ---- Layout -------------------------------------------------------------------------

  readonly property int rowInset: Style.space(6)
  readonly property int rowHeight: Style.space(30)
  readonly property int panelWidth: panel.fittedContentWidth(Style.space(420))
  readonly property int controlColumn: Math.round((panelWidth - rowInset * 2) * 0.56)

  component Txt: Text {
    textFormat: Text.PlainText
    color: root.foreground
    font.family: root.fontFamily
    font.pixelSize: Style.font.body
    elide: Text.ElideRight
  }

  // Label on the leading edge, control in a shared trailing column.
  component SettingRow: CursorSurface {
    id: row

    property string rowKey: ""
    property string label: ""
    property string hint: ""
    property bool clickable: false
    property int controlWidth: root.controlColumn
    default property alias control: slot.data

    signal activated()

    width: parent ? parent.width : 0
    implicitHeight: root.rowHeight
    foreground: root.foreground
    accent: root.accent
    hasCursor: root.cursorActive && root.cursorRow === rowKey
    onHasCursorChanged: if (hasCursor) root.ensureCursorVisible(row)

    MouseArea {
      anchors.fill: parent
      enabled: row.clickable
      cursorShape: row.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
      onClicked: row.activated()
    }

    Txt {
      anchors.left: parent.left
      anchors.leftMargin: root.rowInset
      anchors.right: slot.left
      anchors.rightMargin: Style.space(8)
      anchors.verticalCenter: parent.verticalCenter
      text: row.label
    }

    Item {
      id: slot
      anchors.right: parent.right
      anchors.rightMargin: root.rowInset
      anchors.top: parent.top
      anchors.bottom: parent.bottom
      width: row.controlWidth
    }

    HoverHandler {
      id: rowHover
      onHoveredChanged: if (hovered) root.setCursor(row.rowKey)
    }

    PanelToolTip {
      visible: row.hint !== "" && rowHover.hovered && root.openDropdown === ""
      text: row.hint
      fontFamily: root.fontFamily
    }
  }

  component SwitchRow: SettingRow {
    id: switchRow
    property bool checked: false
    clickable: true
    controlWidth: Style.space(48)

    // The row owns the click and the cursor, so the switch only shows.
    ToggleSwitch {
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      checked: switchRow.checked
      interactive: false
      trackHeight: Style.space(20)
      foreground: root.foreground
      accent: root.accent
    }
  }

  component DropdownRow: SettingRow {
    id: dropRow

    property alias options: rowDropdown.options
    property string value: ""
    readonly property alias popupOpen: rowDropdown.popupOpen
    function close() { rowDropdown.close() }
    function toggle() { rowDropdown.toggle() }

    signal picked(string value)

    Component.onCompleted: root.dropdownRows[rowKey] = dropRow
    Component.onDestruction: if (root.dropdownRows[rowKey] === dropRow) delete root.dropdownRows[rowKey]

    Dropdown {
      id: rowDropdown
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      showLabel: false
      rowHeight: Style.space(26)
      popupRowHeight: Style.space(26)
      foreground: root.foreground
      background: root.background
      accent: root.accent
      fontFamily: root.fontFamily
      hasCursor: dropRow.hasCursor
      onHovered: function(h) { if (h) root.setCursor(dropRow.rowKey) }
      onChanged: function(v) { dropRow.picked(v) }
      onPopupOpenChanged: {
        if (popupOpen) root.openDropdown = dropRow.rowKey
        else if (root.openDropdown === dropRow.rowKey) root.openDropdown = ""
        if (!popupOpen && root.opened && panel.loadedContent) panel.loadedContent.forceActiveFocus()
      }

      // Dropdown assigns `value` itself on a pick, which would break a plain
      // binding when squeak's answer later moves it back.
      Binding {
        target: rowDropdown
        property: "value"
        value: dropRow.value
      }
    }
  }

  component SearchableRow: SettingRow {
    id: dropRow

    property alias options: rowDropdown.options
    property string value: ""
    readonly property alias popupOpen: rowDropdown.popupOpen
    function close() { rowDropdown.close() }
    function toggle() { rowDropdown.toggle() }

    signal picked(string value)

    Component.onCompleted: root.dropdownRows[rowKey] = dropRow
    Component.onDestruction: if (root.dropdownRows[rowKey] === dropRow) delete root.dropdownRows[rowKey]

    SearchableDropdown {
      id: rowDropdown
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.verticalCenter: parent.verticalCenter
      showLabel: false
      rowHeight: Style.space(26)
      popupRowHeight: Style.space(26)
      foreground: root.foreground
      background: root.background
      accent: root.accent
      fontFamily: root.fontFamily
      hasCursor: dropRow.hasCursor
      onHovered: function(h) { if (h) root.setCursor(dropRow.rowKey) }
      onChanged: function(v) { dropRow.picked(v) }
      onPopupOpenChanged: {
        if (popupOpen) root.openDropdown = dropRow.rowKey
        else if (root.openDropdown === dropRow.rowKey) root.openDropdown = ""
        if (!popupOpen && root.opened && panel.loadedContent) panel.loadedContent.forceActiveFocus()
      }

      // Dropdown assigns `value` itself on a pick, which would break a plain
      // binding when squeak's answer later moves it back.
      Binding {
        target: rowDropdown
        property: "value"
        value: dropRow.value
      }
    }
  }

  // Bold label and live value over a full-width slider.
  component SliderBlock: CursorSurface {
    id: block

    property string rowKey: ""
    property string label: ""
    property string valueText: ""
    property alias value: blockSlider.value
    property alias minimum: blockSlider.minimum
    property alias maximum: blockSlider.maximum
    property alias step: blockSlider.step
    property alias tickCount: blockSlider.tickCount
    readonly property alias liveValue: blockSlider.liveValue

    signal committed(real value)

    width: parent ? parent.width : 0
    implicitHeight: blockColumn.implicitHeight + Style.space(8)
    foreground: root.foreground
    accent: root.accent
    hasCursor: root.cursorActive && root.cursorRow === rowKey
    onHasCursorChanged: if (hasCursor) root.ensureCursorVisible(block)

    Column {
      id: blockColumn
      anchors.left: parent.left
      anchors.right: parent.right
      anchors.leftMargin: root.rowInset
      anchors.rightMargin: root.rowInset
      anchors.verticalCenter: parent.verticalCenter
      spacing: Style.space(1)

      Item {
        width: parent.width
        implicitHeight: Math.max(blockLabel.implicitHeight, blockValue.implicitHeight)

        Txt {
          id: blockLabel
          anchors.left: parent.left
          anchors.right: blockValue.left
          anchors.rightMargin: Style.space(8)
          anchors.verticalCenter: parent.verticalCenter
          text: block.label
        }

        Txt {
          id: blockValue
          anchors.right: parent.right
          anchors.verticalCenter: parent.verticalCenter
          text: block.valueText
          color: root.dim
          font.pixelSize: Style.font.bodySmall
          font.bold: true
        }
      }

      PanelSlider {
        id: blockSlider
        width: parent.width
        bar: root.bar
        onReleased: function(v) { block.committed(v) }
      }
    }

    HoverHandler {
      onHoveredChanged: if (hovered) root.setCursor(block.rowKey)
    }
  }

  component SectionTitle: PanelSectionHeader {
    foreground: root.foreground
    fontFamily: root.fontFamily
    bottomPadding: Style.space(4)
  }

  // ---- Panel ----------------------------------------------------------------------------

  KeyboardPanel {
    id: panel
    anchorItem: button
    owner: root
    bar: root.bar
    open: root.opened
    focusTarget: panel.loadedContent
    contentWidth: root.panelWidth
    contentHeight: panel.fittedContentHeight(panel.loadedContentHeight, Style.space(720))

    content: PanelKeyCatcher {
      id: keyCatcher
      property alias panelFlick: panelFlick
      property alias panelColumn: column
      blocked: root.openDropdown !== ""
      implicitHeight: column.implicitHeight
      anchors.fill: parent
      onMoveRequested: function(dx, dy) {
        if (!root.cursorActive) { root.cursorActive = true; return }
        if (dy !== 0) root.moveCursor(dy)
        else if (dx !== 0) root.adjustCursor(dx)
      }
      onActivateRequested: if (root.cursorActive) root.activateCursor()
      onCloseRequested: root.close()
      onTabRequested: function(direction) { root.switchPanel(direction) }
      onTextKey: function(t) {
        if (t === "m" || t === "M") root.selectMouse(1)
      }

      Flickable {
        id: panelFlick
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height && root.openDropdown === ""
        ScrollBar.vertical: ScrollBar { policy: panelFlick.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }

        Column {
          id: column
          width: panelFlick.width
          spacing: Style.space(12)

          PanelHero {
            width: parent.width
            title: root.current ? root.current.name : strings.t("mouse")
            meta: root.current ? root.batteryText : ""
            foreground: root.foreground
            fontFamily: root.fontFamily
            iconComponent: Component {
              Text {
                textFormat: Text.PlainText
                text: "\u{F037D}"
                color: root.currentBattery && Model.low(root.currentBattery) ? root.urgent : root.foreground
                font.family: root.fontFamily
                font.pixelSize: Style.font.display
              }
            }
          }

          // Why there is nothing to set up, or why a change didn't land.
          Txt {
            readonly property string message: root.squeakMissing ? strings.t("panel.noSqueak")
              : root.changeFailed ? strings.t("panel.error").arg(Model.plain(setErrors.text) || "?")
              : root.hyprlandError !== "" ? strings.t("panel.hyprland").arg(root.hyprlandError)
              : !root.loaded ? strings.t("panel.loading")
              : root.squeakMice.length === 0 ? strings.t("panel.none") + " " + strings.t("panel.noneHint")
              : ""
            visible: message !== ""
            width: parent.width
            wrapMode: Text.WordWrap
            elide: Text.ElideNone
            text: message
            color: root.changeFailed || root.squeakMissing || root.hyprlandError !== "" ? root.urgent : root.dim
            font.pixelSize: Style.font.bodySmall
          }

          DropdownRow {
            visible: root.squeakMice.length > 1
            rowKey: "mouse"
            label: strings.t("mouse")
            value: root.device
            options: root.mouseOptions
            onPicked: function(v) { root.device = v }
          }

          PanelSeparator { visible: !!root.settings; foreground: root.foreground }

          Column {
            visible: !!root.settings
            width: parent.width
            spacing: Style.space(2)

            SectionTitle { text: strings.t("panel.pointer") }

            SliderBlock {
              id: speedBlock
              rowKey: "speed"
              label: strings.t("panel.speed")
              valueText: root.speedText(Math.round(speedBlock.liveValue * 20) / 20)
              minimum: -1
              maximum: 1
              step: 0.05
              tickCount: 3
              value: root.settings ? root.settings.sensitivity : 0
              onCommitted: function(v) { root.change("sensitivity", Math.round(v * 20) / 20) }
            }

            SliderBlock {
              id: scrollBlock
              rowKey: "scroll"
              label: strings.t("panel.scrolling")
              valueText: strings.t("panel.times").arg(strings.number(Math.round(scrollBlock.liveValue * 10) / 10, 1))
              minimum: 0.2
              maximum: 3
              step: 0.1
              value: root.settings ? root.settings.scrollFactor : 1
              onCommitted: function(v) { root.change("scrollFactor", Math.round(v * 10) / 10) }
            }

            SwitchRow {
              rowKey: "acceleration"
              label: strings.t("panel.acceleration")
              hint: strings.t("panel.accelerationHint")
              checked: !!root.settings && root.settings.acceleration
              onActivated: root.change("acceleration", !root.settings.acceleration)
            }

            SwitchRow {
              rowKey: "naturalScroll"
              label: strings.t("panel.natural")
              hint: strings.t("panel.naturalHint")
              checked: !!root.settings && root.settings.naturalScroll
              onActivated: root.change("naturalScroll", !root.settings.naturalScroll)
            }

            SwitchRow {
              rowKey: "leftHanded"
              label: strings.t("panel.leftHanded")
              hint: strings.t("panel.leftHandedHint")
              checked: !!root.settings && root.settings.leftHanded
              onActivated: root.change("leftHanded", !root.settings.leftHanded)
            }
          }

          PanelSeparator { visible: !!root.settings; foreground: root.foreground }

          Column {
            visible: !!root.settings
            width: parent.width
            spacing: Style.space(2)

            SectionTitle { text: strings.t("panel.buttons") }

            Repeater {
              model: Model.buttonIds

              SearchableRow {
                required property string modelData
                rowKey: "button." + modelData
                label: strings.t("button." + modelData)
                value: root.settings ? root.settings.buttons[modelData] : "default"
                options: root.actionOptions(value)
                onPicked: function(v) { root.change("button." + modelData, v) }
              }
            }

            DropdownRow {
              rowKey: "thumbWheelLeft"
              label: strings.t("button.thumbWheelLeft")
              value: root.settings ? root.settings.thumbWheelLeft : "default"
              options: root.wheelOptions
              onPicked: function(v) { root.change("thumbWheelLeft", v) }
            }

            DropdownRow {
              rowKey: "thumbWheelRight"
              label: strings.t("button.thumbWheelRight")
              value: root.settings ? root.settings.thumbWheelRight : "default"
              options: root.wheelOptions
              onPicked: function(v) { root.change("thumbWheelRight", v) }
            }
          }

          PanelSeparator { visible: !root.squeakMissing; foreground: root.foreground }

          Button {
            visible: !root.squeakMissing
            x: root.rowInset
            width: parent.width - root.rowInset * 2
            text: strings.t("panel.more")
            iconText: "\u{F03CC}"
            tooltipText: strings.t("panel.moreHint")
            bordered: true
            hasCursor: root.cursorActive && root.cursorRow === "more"
            foreground: root.foreground
            background: root.background
            accent: root.accent
            fontFamily: root.fontFamily
            onClicked: root.openSqueak()
            onHovered: function(isHovered) { if (isHovered) root.setCursor("more") }
          }
        }
      }
    }
  }
}
