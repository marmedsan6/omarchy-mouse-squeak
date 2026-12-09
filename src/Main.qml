import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 980
    height: 720
    minimumWidth: 560
    minimumHeight: 480
    visible: true
    title: "Squeak"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color muted: theme.colors.muted || theme.foreground
    readonly property color cardColor: theme.colors.lighter_background
        || Qt.tint(theme.background, Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.06))
    readonly property int mode: !backend.ready ? 0 : backend.mice.length === 0 ? 1 : 2

    // Single keys are the window's only while nothing else wants them: not
    // while a command is typed, nor while a button's menu is open.
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.objectName.indexOf("command") === 0
    readonly property bool menuOpen: middleRow.menuOpen || backRow.menuOpen || forwardRow.menuOpen
        || extraRow.menuOpen || thumbLeftRow.menuOpen || thumbRightRow.menuOpen

    // The control last used over the window, lit for a moment in its row.
    property string litControl: ""
    function light(control) {
        litControl = control
        unlight.restart()
    }
    Timer { id: unlight; interval: 900; onTriggered: win.litControl = "" }
    readonly property bool keys: !typing && !menuOpen && !help.opened
    readonly property bool editing: keys && mode === 2

    // Hyprland lists a mouse plugged in while the window was away when the
    // window comes back.
    onActiveChanged: if (active) backend.refresh()

    // Numbers in the user's language; reading translator.language re-renders
    // them on a switch.
    function number(value, decimals) {
        return translator.language ? Number(value).toLocaleString(Qt.locale(), 'f', decimals) : ""
    }
    function speedText(value) {
        if (Math.abs(value) < 0.005)
            return qsTr("Normal")
        return (value > 0 ? "+" : "−") + number(Math.abs(value), 2)
    }

    // What a button can do; the ids are the ones the backend saves.
    readonly property var actions: [
        { id: "default", label: qsTr("Its usual job") },
        { id: "nothing", label: qsTr("Nothing") },
        { id: "workspace_previous", label: qsTr("Previous workspace") },
        { id: "workspace_next", label: qsTr("Next workspace") },
        { id: "close_window", label: qsTr("Close window") },
        { id: "fullscreen", label: qsTr("Full screen") },
        { id: "toggle_floating", label: qsTr("Float or tile window") },
        { id: "scratchpad", label: qsTr("Scratchpad") },
        { id: "omarchy_menu", label: qsTr("Omarchy menu") },
        { id: "screenshot", label: qsTr("Screenshot") },
        { id: "play_pause", label: qsTr("Play or pause") },
        { id: "next_track", label: qsTr("Next track") },
        { id: "previous_track", label: qsTr("Previous track") },
        { id: "mic_mute", label: qsTr("Mute or unmute the microphone") },
        { id: "mic_deafen", label: qsTr("Deafen: mute microphone and sound") },
        { id: "command", label: qsTr("Run a command") }
    ]
    // What the thumb wheel can do, rolled one way or the other.
    readonly property var wheelActions: [
        { id: "default", label: qsTr("Scroll sideways") },
        { id: "nothing", label: qsTr("Nothing") },
        { id: "workspaces", label: qsTr("Switch workspace") },
        { id: "windows", label: qsTr("Move between windows") },
        { id: "volume", label: qsTr("Change the volume") },
        { id: "tracks", label: qsTr("Previous or next track") },
        { id: "mic_mute", label: qsTr("Mute or unmute the microphone") },
        { id: "mic_deafen", label: qsTr("Deafen: mute microphone and sound") }
    ]

    Shortcut { sequence: "?"; enabled: !win.typing && !win.menuOpen; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: win.keys; onActivated: Qt.quit() }
    Shortcut { sequence: "Left"; enabled: win.editing; onActivated: backend.nudgeSensitivity(win.rightToLeft ? 1 : -1) }
    Shortcut { sequence: "Right"; enabled: win.editing; onActivated: backend.nudgeSensitivity(win.rightToLeft ? -1 : 1) }
    Shortcut { sequence: "Down"; enabled: win.editing; onActivated: backend.nudgeScroll(-1) }
    Shortcut { sequence: "Up"; enabled: win.editing; onActivated: backend.nudgeScroll(1) }
    Shortcut { sequence: "A"; enabled: win.editing; onActivated: backend.acceleration = !backend.acceleration }
    Shortcut { sequence: "L"; enabled: win.editing; onActivated: backend.leftHanded = !backend.leftHanded }
    Shortcut { sequence: "N"; enabled: win.editing; onActivated: backend.naturalScroll = !backend.naturalScroll }
    Shortcut { sequence: "1"; enabled: win.editing; onActivated: middleRow.openMenu() }
    Shortcut { sequence: "2"; enabled: win.editing; onActivated: backRow.openMenu() }
    Shortcut { sequence: "3"; enabled: win.editing; onActivated: forwardRow.openMenu() }
    Shortcut { sequence: "4"; enabled: win.editing; onActivated: extraRow.openMenu() }
    Shortcut { sequence: "5"; enabled: win.editing; onActivated: thumbLeftRow.openMenu() }
    Shortcut { sequence: "6"; enabled: win.editing; onActivated: thumbRightRow.openMenu() }
    Shortcut { sequence: "M"; enabled: win.keys && backend.mice.length > 1; onActivated: backend.nextMouse() }
    Shortcut { sequence: "R"; enabled: win.editing && !backend.isDefault; onActivated: backend.reset() }
    Shortcut {
        sequence: "K"
        enabled: win.keys && backend.canPersist && !backend.persistent
        onActivated: backend.keepAfterRestart()
    }
    Shortcut { sequences: [StandardKey.Undo]; enabled: win.keys && backend.canUndo; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: win.keys && backend.canRedo; onActivated: backend.redo() }

    // A key in the shape of a keycap, beside what it does.
    component KeyCap: Rectangle {
        property string key
        implicitWidth: Math.max(22, capLabel.implicitWidth + 12)
        implicitHeight: 22
        radius: Math.min(4, theme.radius)
        color: "transparent"
        border.color: theme.colors.selection
        Label {
            id: capLabel
            anchors.centerIn: parent
            text: parent.key
            color: win.muted
            font.pixelSize: 12
        }
    }

    component Card: Rectangle {
        id: card
        property string title
        default property alias content: body.data
        color: win.cardColor
        radius: theme.radius
        implicitHeight: body.implicitHeight + 36
        implicitWidth: 360

        ColumnLayout {
            id: body
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 18
            spacing: 10

            Label {
                text: card.title
                color: win.muted
                font.pixelSize: 12
                font.bold: true
                font.letterSpacing: 1.2
                font.capitalization: Font.AllUppercase
            }
        }
    }

    component SliderRow: ColumnLayout {
        id: sliderRow
        property string label
        property string keysText
        property string valueText
        property real from
        property real to
        property real value
        signal moved(real value)
        spacing: 2

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: sliderRow.label
                elide: Text.ElideRight
            }
            Label {
                objectName: sliderRow.objectName + "Value"
                text: sliderRow.valueText
                color: theme.accent
                font.bold: true
            }
            KeyCap { key: sliderRow.keysText }
        }
        Slider {
            id: slider
            objectName: sliderRow.objectName + "Slider"
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            from: sliderRow.from
            to: sliderRow.to
            value: sliderRow.value
            stepSize: 0.01
            focusPolicy: Qt.NoFocus
            onMoved: sliderRow.moved(value)
        }
    }

    component SwitchRow: RowLayout {
        id: switchRow
        property string label
        property string key
        property bool checked
        signal toggled(bool checked)
        spacing: 10

        Label {
            Layout.fillWidth: true
            text: switchRow.label
            wrapMode: Text.Wrap
        }
        KeyCap { key: switchRow.key }
        Switch {
            objectName: switchRow.objectName + "Switch"
            checked: switchRow.checked
            focusPolicy: Qt.NoFocus
            onToggled: switchRow.toggled(checked)
        }
    }

    // One control of the mouse and what it does: a button, or one direction of
    // the thumb wheel. It lights up while that control is used over the
    // window, so the user can tell which physical button is which.
    component ButtonRow: Rectangle {
        id: buttonRow
        property string button
        property string label
        property string key
        property bool wheel: false
        // For a wheel row, "left" or "right"; empty for a button.
        property string wheelDirection: ""
        readonly property bool menuOpen: combo.popup.visible
        readonly property string action: wheel
            ? (wheelDirection === "right" ? backend.thumbWheelRight : backend.thumbWheelLeft)
            : (backend.buttonActions[button] || "default")
        readonly property bool lit: win.litControl === button
        implicitHeight: rowColumn.implicitHeight + 8
        radius: Math.min(4, theme.radius)
        color: lit ? Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.22) : "transparent"
        Behavior on color { ColorAnimation { duration: 120 } }

        function openMenu() {
            combo.forceActiveFocus()
            combo.popup.open()
        }

        ColumnLayout {
            id: rowColumn
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            spacing: 4

            RowLayout {
                Layout.fillWidth: true
                spacing: 10
                Label {
                    Layout.fillWidth: true
                    text: buttonRow.label
                    wrapMode: Text.Wrap
                }
                KeyCap { key: buttonRow.key }
                ComboBox {
                    id: combo
                    objectName: buttonRow.objectName + "Combo"
                    Layout.preferredWidth: 230
                    implicitHeight: 44
                    Material.roundedScale: theme.radius
                    focusPolicy: Qt.NoFocus
                    model: buttonRow.wheel ? win.wheelActions : win.actions
                    textRole: "label"
                    valueRole: "id"
                    currentIndex: model.findIndex(entry => entry.id === buttonRow.action)
                    onActivated: {
                        if (buttonRow.wheel) {
                            if (buttonRow.wheelDirection === "right")
                                backend.thumbWheelRight = currentValue
                            else
                                backend.thumbWheelLeft = currentValue
                        } else {
                            backend.setButtonAction(buttonRow.button, currentValue)
                        }
                        if (currentValue === "command")
                            Qt.callLater(() => commandField.forceActiveFocus())
                        else
                            win.contentItem.forceActiveFocus()
                    }
                    popup.onClosed: if (!win.typing) win.contentItem.forceActiveFocus()
                    // Compact rows so every action fits the default window; a
                    // visible bar shows when a smaller window still hides some.
                    delegate: ItemDelegate {
                        required property var modelData
                        required property int index
                        width: combo.width
                        height: 38
                        text: modelData.label
                        highlighted: combo.highlightedIndex === index
                        Material.foreground: theme.foreground
                    }
                    Component.onCompleted: popup.contentItem.ScrollBar.vertical = popupBar.createObject(popup.contentItem)
                    Component {
                        id: popupBar
                        ScrollBar { policy: ScrollBar.AlwaysOn }
                    }
                }
            }
            TextField {
                id: commandField
                objectName: "command" + buttonRow.button
                Layout.fillWidth: true
                visible: !buttonRow.wheel && buttonRow.action === "command"
                placeholderText: qsTr("Command to run")
                Material.roundedScale: theme.radius
                text: backend.buttonCommands[buttonRow.button] || ""
                onEditingFinished: backend.setButtonCommand(buttonRow.button, text)
                onAccepted: win.contentItem.forceActiveFocus()
                Keys.onEscapePressed: {
                    text = backend.buttonCommands[buttonRow.button] || ""
                    win.contentItem.forceActiveFocus()
                }
            }
        }
    }

    // Right-to-left languages mirror the window; the Translator sets the
    // application's layout direction.
    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        // The middle and side buttons and the thumb wheel, used over the
        // window, light their rows. The left and right buttons and the main
        // wheel go on to the controls beneath.
        MouseArea {
            objectName: "buttonCatcher"
            anchors.fill: parent
            z: 1
            enabled: win.mode === 2
            acceptedButtons: Qt.MiddleButton | Qt.BackButton | Qt.ForwardButton | Qt.ExtraButton3
            onPressed: mouse => win.light(mouse.button === Qt.MiddleButton ? "middle"
                : mouse.button === Qt.BackButton ? "back"
                : mouse.button === Qt.ForwardButton ? "forward" : "extra")
            onWheel: wheel => {
                if (wheel.angleDelta.x !== 0 && wheel.angleDelta.y === 0) {
                    // A roll to the right reports a positive x. If the wheel
                    // feels inverted on this mouse, this is the one line to
                    // flip: swap "thumbRight" and "thumbLeft" here.
                    win.light(wheel.angleDelta.x > 0 ? "thumbRight" : "thumbLeft")
                }
                wheel.accepted = false
            }
        }

        StackLayout {
            anchors.fill: parent
            currentIndex: win.mode

            // Hyprland hasn't answered yet.
            Item {
                Label {
                    anchors.centerIn: parent
                    text: qsTr("Looking for your mouse…")
                    color: win.muted
                }
            }

            // No mouse, or no Hyprland: say which.
            Item {
                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 64, 460)
                    spacing: 8
                    Label {
                        objectName: "noMouse"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: backend.errorKind === "hyprland" ? qsTr("Hyprland didn't answer") : qsTr("No mouse found")
                        font.pixelSize: 24
                    }
                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        color: win.muted
                        text: backend.errorKind === "hyprland"
                            ? qsTr("Squeak sets up your mouse through Hyprland's hyprctl, which said: %1").arg(backend.errorDetail)
                            : qsTr("Plug one in or turn it on, and it shows up here.")
                    }
                }
            }

            Item {
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 28
                    spacing: 16

                    // Live until Hyprland restarts, unless hyprland.lua runs Squeak's loader.
                    Rectangle {
                        objectName: "keepBanner"
                        Layout.fillWidth: true
                        visible: !backend.persistent
                        implicitHeight: bannerRow.implicitHeight + 20
                        radius: theme.radius
                        color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.14)
                        border.color: Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.45)

                        RowLayout {
                            id: bannerRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 16
                            anchors.rightMargin: 10
                            spacing: 12

                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: backend.canPersist
                                    ? qsTr("Changes apply at once, but Hyprland forgets them when it restarts.")
                                    : qsTr("There is no %1, so Hyprland forgets these settings when it restarts.").arg(backend.hyprlandLua)
                            }
                            Button {
                                id: keepButton
                                objectName: "keepButton"
                                visible: backend.canPersist
                                text: qsTr("Keep after restart")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.keepAfterRestart()
                                // A highlighted button colors its caption by
                                // Material's own rule, which can't read on every accent.
                                contentItem: RowLayout {
                                    spacing: 8
                                    Label {
                                        text: keepButton.text
                                        font: keepButton.font
                                        color: theme.accentForeground
                                    }
                                    Label {
                                        text: "K"
                                        font.pixelSize: 12
                                        color: theme.accentForeground
                                        opacity: 0.7
                                    }
                                }
                            }
                        }
                    }

                    // The mouse, and its battery.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 24

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4
                            Label {
                                objectName: "mouseName"
                                Layout.fillWidth: true
                                text: backend.mouseName
                                font.pixelSize: 28
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                color: win.muted
                                elide: Text.ElideRight
                                text: backend.mice.length > 1
                                    ? qsTr("Mouse %1 of %2, M for the next").arg(win.number(backend.mouseIndex + 1, 0)).arg(win.number(backend.mice.length, 0))
                                    : qsTr("Set up through Hyprland, for this mouse only")
                            }
                        }

                        RowLayout {
                            id: battery
                            objectName: "battery"
                            spacing: 14
                            readonly property bool known: backend.batteryPercent >= 0
                            readonly property bool low: known && backend.batteryPercent <= 15 && !backend.charging

                            ColumnLayout {
                                spacing: 0
                                Label {
                                    objectName: "batteryPercent"
                                    Layout.alignment: Qt.AlignRight
                                    visible: battery.known
                                    text: qsTr("%1%").arg(win.number(backend.batteryPercent, 0))
                                    font.pixelSize: 28
                                    font.bold: true
                                    color: battery.low ? theme.colors.red : theme.foreground
                                }
                                Label {
                                    objectName: "batteryState"
                                    Layout.alignment: Qt.AlignRight
                                    color: battery.low ? theme.colors.red : win.muted
                                    text: !battery.known ? qsTr("No battery reported")
                                        : backend.charging ? qsTr("Charging")
                                        : backend.fullyCharged ? qsTr("Fully charged")
                                        : battery.low ? qsTr("Low, charge it soon")
                                        : qsTr("Battery")
                                }
                            }

                            // A battery, filled as far as it is charged.
                            Item {
                                visible: battery.known
                                implicitWidth: 58
                                implicitHeight: 28
                                Rectangle {
                                    id: shell
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    width: parent.width - 5
                                    radius: Math.min(4, theme.radius)
                                    color: "transparent"
                                    border.width: 2
                                    border.color: win.muted
                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.top: parent.top
                                        anchors.bottom: parent.bottom
                                        anchors.margins: 4
                                        width: Math.max(0, (shell.width - 8) * backend.batteryPercent / 100)
                                        radius: Math.min(2, theme.radius)
                                        color: battery.low ? theme.colors.red : theme.accent
                                    }
                                }
                                Rectangle {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 4
                                    height: 12
                                    radius: Math.min(1, theme.radius)
                                    color: win.muted
                                }
                            }
                        }
                    }

                    // The settings, in two columns where they fit.
                    Flickable {
                        id: flick
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentHeight: grid.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        GridLayout {
                            id: grid
                            width: flick.width
                            readonly property bool wide: width >= 760
                            columns: wide ? 2 : 1
                            columnSpacing: 18
                            rowSpacing: 18

                            // Pointer and scrolling stack in one column, so the
                            // taller Buttons card beside them doesn't stretch
                            // their rows apart.
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                Layout.row: 0
                                Layout.column: 0
                                spacing: 18

                            Card {
                                title: qsTr("Pointer")
                                Layout.fillWidth: true

                                SliderRow {
                                    objectName: "speed"
                                    Layout.fillWidth: true
                                    label: qsTr("Speed")
                                    keysText: "← →"
                                    valueText: win.speedText(backend.sensitivity)
                                    from: -1
                                    to: 1
                                    value: backend.sensitivity
                                    onMoved: value => backend.sensitivity = value
                                }
                                SwitchRow {
                                    objectName: "acceleration"
                                    Layout.fillWidth: true
                                    label: qsTr("Acceleration: faster moves go farther")
                                    key: "A"
                                    checked: backend.acceleration
                                    onToggled: checked => backend.acceleration = checked
                                }
                                SwitchRow {
                                    objectName: "leftHanded"
                                    Layout.fillWidth: true
                                    label: qsTr("Left-handed: swap the left and right buttons")
                                    key: "L"
                                    checked: backend.leftHanded
                                    onToggled: checked => backend.leftHanded = checked
                                }
                            }

                            Card {
                                title: qsTr("Scrolling")
                                Layout.fillWidth: true

                                SliderRow {
                                    objectName: "scroll"
                                    Layout.fillWidth: true
                                    label: qsTr("Speed")
                                    keysText: "↓ ↑"
                                    valueText: qsTr("%1×").arg(win.number(backend.scrollFactor, 1))
                                    from: 0.2
                                    to: 3
                                    value: backend.scrollFactor
                                    onMoved: value => backend.scrollFactor = value
                                }
                                SwitchRow {
                                    objectName: "natural"
                                    Layout.fillWidth: true
                                    label: qsTr("Natural scrolling: content follows your finger")
                                    key: "N"
                                    checked: backend.naturalScroll
                                    onToggled: checked => backend.naturalScroll = checked
                                }
                            }

                            }

                            Card {
                                title: qsTr("Buttons")
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                Layout.row: grid.wide ? 0 : 1
                                Layout.column: grid.wide ? 1 : 0

                                ButtonRow {
                                    id: middleRow
                                    objectName: "middle"
                                    Layout.fillWidth: true
                                    button: "middle"
                                    label: qsTr("Middle button")
                                    key: "1"
                                }
                                ButtonRow {
                                    id: backRow
                                    objectName: "back"
                                    Layout.fillWidth: true
                                    button: "back"
                                    label: qsTr("Back button")
                                    key: "2"
                                }
                                ButtonRow {
                                    id: forwardRow
                                    objectName: "forward"
                                    Layout.fillWidth: true
                                    button: "forward"
                                    label: qsTr("Forward button")
                                    key: "3"
                                }
                                ButtonRow {
                                    id: extraRow
                                    objectName: "extra"
                                    Layout.fillWidth: true
                                    button: "extra"
                                    label: qsTr("Button behind the wheel")
                                    key: "4"
                                }
                                ButtonRow {
                                    id: thumbLeftRow
                                    objectName: "thumbLeft"
                                    Layout.fillWidth: true
                                    button: "thumbLeft"
                                    wheel: true
                                    wheelDirection: "left"
                                    label: qsTr("Thumb wheel left")
                                    key: "5"
                                }
                                ButtonRow {
                                    id: thumbRightRow
                                    objectName: "thumbRight"
                                    Layout.fillWidth: true
                                    button: "thumbRight"
                                    wheel: true
                                    wheelDirection: "right"
                                    label: qsTr("Thumb wheel right")
                                    key: "6"
                                }
                                Label {
                                    Layout.fillWidth: true
                                    Layout.topMargin: 6
                                    wrapMode: Text.Wrap
                                    color: win.muted
                                    font.pixelSize: 12
                                    text: qsTr("Press a button, or roll the thumb wheel either way, over this window and its row lights up. Each direction of the thumb wheel has its own action. One set to its usual job keeps working as before, such as back and forward in a browser. A gesture button under the thumb talks only to the mouse maker's software, so Linux never sees it.")
                                }
                            }
                        }
                    }

                    // What went wrong, and how to see the keys.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Label {
                            id: errorLabel
                            objectName: "error"
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            color: theme.colors.red
                            visible: text !== ""
                            text: backend.errorKind === "apply" ? qsTr("Hyprland didn't take the settings: %1").arg(backend.errorDetail)
                                : backend.errorKind === "save" ? qsTr("Couldn't save the settings: %1").arg(backend.errorDetail)
                                : backend.errorKind === "hook" ? qsTr("Couldn't add Squeak to hyprland.lua: %1").arg(backend.errorDetail)
                                : backend.errorKind === "hyprland" ? qsTr("Hyprland didn't answer: %1").arg(backend.errorDetail)
                                : ""
                        }
                        Item { Layout.fillWidth: true; visible: !errorLabel.visible }
                        Label {
                            color: win.muted
                            font.pixelSize: 12
                            text: backend.isDefault ? qsTr("? for every key") : qsTr("R resets this mouse, ? for every key")
                        }
                    }
                }
            }
        }
    }

    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            // A popup is not an Item and doesn't inherit the window's
            // mirroring, so its content opts in.
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "←  →", action: qsTr("Slower or faster pointer") },
                    { keys: "↓  ↑", action: qsTr("Slower or faster scrolling") },
                    { keys: "A", action: qsTr("Acceleration on or off") },
                    { keys: "N", action: qsTr("Natural scrolling on or off") },
                    { keys: "L", action: qsTr("Left-handed on or off") },
                    { keys: "1 2 3 4", action: qsTr("Choose what a button does") },
                    { keys: "5 6", action: qsTr("Choose what the thumb wheel does") },
                    { keys: "M", action: qsTr("Next mouse") },
                    { keys: "K", action: qsTr("Keep the settings after Hyprland restarts") },
                    { keys: "R", action: qsTr("Reset this mouse to Hyprland's settings") },
                    { keys: "Ctrl+Z", action: qsTr("Undo") },
                    { keys: "Ctrl+Shift+Z", action: qsTr("Redo") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 110
                        text: modelData.keys
                        color: theme.accent
                        font.bold: true
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }
}
