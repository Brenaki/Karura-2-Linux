import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1180
    height: 700
    minimumWidth: 860
    minimumHeight: 560
    visible: true
    title: "Karura 2"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color muted: theme.light ? Qt.darker(theme.colors.muted, 1.4) : Qt.lighter(theme.colors.muted, 1.6)
    readonly property color panel: theme.colors.lighter_background || Qt.lighter(theme.background, 1.15)
    readonly property var sel: backend.selection
    readonly property var service: backend.service
    // A message about the last thing done, shown at the bottom for a while.
    property string toast: ""

    // Single-key shortcuts are off while a field or a popup has the keyboard.
    readonly property bool typing: (activeFocusItem && activeFocusItem.hasOwnProperty("cursorPosition"))
                                   || picker.opened || profileDialog.opened || quitDialog.opened

    Shortcut { sequence: "Left"; enabled: !win.typing; onActivated: backend.move(-1, 0) }
    Shortcut { sequence: "Right"; enabled: !win.typing; onActivated: backend.move(1, 0) }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.move(0, -1) }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.move(0, 1) }
    Shortcut { sequence: "Return"; enabled: !win.typing; onActivated: picker.open() }
    Shortcut { sequence: "Enter"; enabled: !win.typing; onActivated: picker.open() }
    Shortcut { sequence: "Backspace"; enabled: !win.typing; onActivated: backend.resetKey() }
    Shortcut { sequence: "Delete"; enabled: !win.typing; onActivated: backend.resetKey() }
    Shortcut { sequence: "D"; enabled: !win.typing; onActivated: backend.disableKey() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: profileDialog.create() }
    Shortcut { sequence: "A"; enabled: !win.typing && backend.profile > 0; onActivated: profileDialog.edit() }
    Shortcut { sequence: "L"; enabled: !win.typing; onActivated: backend.setGeometry(backend.geometry === "ansi" ? "abnt2" : "ansi") }
    Shortcut { sequence: "Ctrl+Tab"; enabled: !win.typing; onActivated: backend.profile = (backend.profile + 1) % backend.profiles.length }
    Shortcut { sequence: "Ctrl+Shift+Tab"; enabled: !win.typing; onActivated: backend.profile = (backend.profile + backend.profiles.length - 1) % backend.profiles.length }
    Repeater {
        model: 9
        Item {
            required property int index
            Shortcut { sequence: String(index + 1); enabled: !win.typing; onActivated: backend.profile = index }
        }
    }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: win.save() }
    Shortcut { sequence: "Ctrl+S"; onActivated: win.save() }
    Shortcut { sequences: [StandardKey.Undo]; enabled: !win.typing; onActivated: backend.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: !win.typing; onActivated: backend.redo() }
    Shortcut { sequence: "?"; enabled: !win.typing || help.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: win.quit() }

    function save() {
        if (backend.dirty)
            backend.save()
    }

    function quit() {
        if (backend.dirty)
            quitDialog.open()
        else
            Qt.quit()
    }

    onClosing: close => {
        if (backend.dirty) {
            close.accepted = false
            quitDialog.open()
        }
    }

    Connections {
        target: backend
        function onFailed(reason) { win.toast = reason; toastTimer.restart() }
        function onSaved() {
            win.toast = win.service.running ? qsTr("Saved; the keyboard already follows it")
                                            : qsTr("Saved; start the service to use it")
            toastTimer.restart()
        }
    }
    Timer { id: toastTimer; interval: 3500; onTriggered: win.toast = "" }

    // The command that installs the udev rule, for the permission notice.
    readonly property string udevCommand: "karura2 udev | sudo tee /etc/udev/rules.d/70-karura2.rules && sudo udevadm control --reload && sudo udevadm trigger"

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 20
            spacing: 14

            // Title, profiles, and what the service is doing.
            RowLayout {
                Layout.fillWidth: true
                spacing: 16

                Label { text: "Karura 2"; font.pixelSize: 22; font.bold: true }

                Flickable {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 36
                    contentWidth: profileRow.implicitWidth
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Row {
                        id: profileRow
                        spacing: 6
                        Repeater {
                            model: backend.profiles
                            delegate: Rectangle {
                                id: tab
                                required property string modelData
                                required property int index
                                readonly property bool current: index === backend.profile
                                objectName: "profile" + index
                                height: 34
                                width: tabLabel.implicitWidth + 28
                                radius: Math.min(4, theme.radius)
                                color: current ? theme.accent : win.panel
                                Label {
                                    id: tabLabel
                                    anchors.centerIn: parent
                                    text: tab.index === 0 ? qsTr("Default") : tab.modelData
                                    color: tab.current ? theme.accentForeground : theme.foreground
                                    font.bold: tab.current
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: backend.profile = tab.index
                                    onDoubleClicked: if (tab.index > 0) profileDialog.edit()
                                }
                            }
                        }
                        Rectangle {
                            height: 34
                            width: 34
                            radius: Math.min(4, theme.radius)
                            color: "transparent"
                            border.color: theme.colors.selection
                            Label { anchors.centerIn: parent; text: "+"; font.pixelSize: 18 }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: profileDialog.create()
                            }
                            ToolTip.visible: plusHover.hovered
                            ToolTip.text: qsTr("New profile for an app (N)")
                            HoverHandler { id: plusHover }
                        }
                    }
                }

                // Which profile the keyboard is following right now.
                Rectangle {
                    objectName: "serviceChip"
                    visible: win.service.running === true && win.service.keyboard === "connected"
                    Layout.preferredHeight: 30
                    Layout.preferredWidth: chipLabel.implicitWidth + 24
                    radius: Math.min(4, theme.radius)
                    color: win.panel
                    Label {
                        id: chipLabel
                        anchors.centerIn: parent
                        color: win.muted
                        text: win.service.app
                              ? qsTr("In use: %1, for %2").arg(win.service.profile === "Default" ? qsTr("Default") : win.service.profile).arg(win.service.app)
                              : qsTr("In use: %1").arg(win.service.profile === "Default" ? qsTr("Default") : win.service.profile)
                    }
                }
            }

            // What stands between the remaps and the keyboard, if anything.
            Rectangle {
                id: notice
                Layout.fillWidth: true
                readonly property string kind: backend.loadError || win.service.configError ? "config"
                                               : win.service.running !== true ? "stopped"
                                               : win.service.keyboard === "error" ? "permission"
                                               : win.service.keyboard === "missing" ? "missing" : ""
                visible: kind !== ""
                implicitHeight: noticeColumn.implicitHeight + 24
                radius: Math.min(4, theme.radius)
                color: win.panel
                border.color: notice.kind === "missing" ? theme.colors.selection : (theme.colors.yellow || theme.accent)

                ColumnLayout {
                    id: noticeColumn
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.margins: 14
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                objectName: "noticeTitle"
                                font.bold: true
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                text: notice.kind === "config" ? qsTr("The config file has an error")
                                      : notice.kind === "stopped" ? qsTr("The remapping service isn't running")
                                      : notice.kind === "permission" ? qsTr("The service can't read the keyboard yet")
                                      : qsTr("The Karura 2 isn't plugged in")
                            }
                            Label {
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                color: win.muted
                                text: notice.kind === "config" ? (backend.loadError || win.service.configError)
                                      : notice.kind === "stopped" ? qsTr("Your remaps work only while it runs. It starts with your session once enabled.")
                                      : notice.kind === "permission" ? qsTr("Install the udev rule once, in a terminal, then unplug and plug in the keyboard:")
                                      : qsTr("The remaps apply as soon as it is.")
                            }
                        }
                        Button {
                            id: noticeButton
                            visible: notice.kind === "stopped" || notice.kind === "permission"
                            text: notice.kind === "stopped" ? qsTr("Start the service") : qsTr("Copy the command")
                            highlighted: true
                            focusPolicy: Qt.NoFocus
                            Material.roundedScale: theme.radius
                            onClicked: {
                                if (notice.kind === "stopped") {
                                    backend.startService()
                                } else {
                                    backend.copy(win.udevCommand)
                                    win.toast = qsTr("Copied")
                                    toastTimer.restart()
                                }
                            }
                            contentItem: Label {
                                text: noticeButton.text
                                font: noticeButton.font
                                color: theme.accentForeground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                    Label {
                        visible: notice.kind === "permission"
                        Layout.fillWidth: true
                        text: win.udevCommand
                        font.family: "monospace"
                        wrapMode: Text.WrapAnywhere
                        // Shell commands read left to right in every language.
                        LayoutMirroring.enabled: false
                        horizontalAlignment: win.rightToLeft ? Text.AlignRight : Text.AlignLeft
                    }
                }
            }

            // Where the profile applies.
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignLeft
                elide: Text.ElideRight
                color: win.muted
                text: backend.profile === 0
                      ? qsTr("Applies in every app without a profile of its own.")
                      : backend.apps.length > 0
                        ? qsTr("Applies in %1, on top of Default. A to change the apps.").arg(backend.apps.join(", "))
                        : qsTr("No apps yet: press A to say where this profile applies.")
            }

            // The keyboard.
            Item {
                id: board
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 200
                readonly property real unit: Math.min(width / backend.keyboardWidth, height / 6.5)

                Item {
                    width: backend.keyboardWidth * board.unit
                    height: 6.5 * board.unit
                    anchors.centerIn: parent

                    Repeater {
                        model: backend.keys
                        delegate: Rectangle {
                            id: cap
                            required property var modelData
                            readonly property bool picked: modelData.code === backend.selected
                            readonly property bool fn: modelData.code < 0
                            objectName: "key" + modelData.code
                            // A drawing of the keyboard on the desk: left to right in every language.
                            x: modelData.x * board.unit + 2
                            y: modelData.y * board.unit + 2
                            width: modelData.w * board.unit - 4
                            height: modelData.h * board.unit - 4
                            radius: Math.min(4, theme.radius)
                            color: modelData.remapped ? Qt.alpha(theme.accent, modelData.inherited ? 0.12 : 0.22) : win.panel
                            border.width: picked ? 2 : 1
                            border.color: picked ? theme.accent : theme.colors.selection
                            opacity: fn ? 0.5 : 1

                            Label {
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: cap.modelData.remapped ? -cap.height * 0.18 : 0
                                width: parent.width - 4
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                text: cap.modelData.label
                                font.pixelSize: Math.max(9, board.unit * (text.length > 2 ? 0.24 : 0.34))
                                color: cap.modelData.remapped ? win.muted : theme.foreground
                                font.strikeout: cap.modelData.remapped && cap.modelData.target === 0
                            }
                            Label {
                                visible: cap.modelData.remapped
                                anchors.centerIn: parent
                                anchors.verticalCenterOffset: cap.height * 0.2
                                width: parent.width - 4
                                horizontalAlignment: Text.AlignHCenter
                                elide: Text.ElideRight
                                text: cap.modelData.target === 0 ? qsTr("off") : cap.modelData.targetLabel
                                font.pixelSize: Math.max(9, board.unit * (text.length > 2 ? 0.24 : 0.32))
                                font.bold: true
                                color: theme.accent
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !cap.fn
                                cursorShape: Qt.PointingHandCursor
                                onClicked: backend.selected = cap.modelData.code
                                onDoubleClicked: { backend.selected = cap.modelData.code; picker.open() }
                            }
                        }
                    }
                }
            }

            // The picked key: what it does, and which Hyprland shortcuts it touches.
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 168
                radius: theme.radius
                color: win.panel

                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 24

                    ColumnLayout {
                        Layout.preferredWidth: 360
                        Layout.fillHeight: true
                        spacing: 8

                        Label {
                            objectName: "selectionTitle"
                            font.pixelSize: 22
                            font.bold: true
                            text: !win.sel.remapped ? win.sel.label
                                  : win.sel.target === 0 ? qsTr("%1 is off").arg(win.sel.label)
                                  : win.sel.label + "  →  " + win.sel.targetLabel
                        }
                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: win.muted
                            text: win.sel.inherited ? qsTr("From the Default profile.")
                                  : win.sel.remapped ? qsTr("Remapped in this profile.")
                                  : qsTr("Sends itself.")
                        }
                        Item { Layout.fillHeight: true }
                        RowLayout {
                            spacing: 8
                            Button {
                                id: changeButton
                                objectName: "changeButton"
                                text: qsTr("Change…")
                                highlighted: true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: picker.open()
                                contentItem: Label {
                                    text: changeButton.text
                                    font: changeButton.font
                                    color: theme.accentForeground
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }
                            }
                            Button {
                                text: qsTr("Reset")
                                flat: true
                                enabled: win.sel.own === true
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.resetKey()
                            }
                            Button {
                                text: qsTr("Turn off")
                                flat: true
                                enabled: win.sel.target !== 0
                                focusPolicy: Qt.NoFocus
                                Material.roundedScale: theme.radius
                                onClicked: backend.disableKey()
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillHeight: true
                        Layout.preferredWidth: 1
                        color: theme.colors.selection
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 6

                        Label {
                            objectName: "bindsTitle"
                            Layout.fillWidth: true
                            font.bold: true
                            elide: Text.ElideRight
                            text: win.sel.target === 0 ? qsTr("Sets off no Hyprland shortcut")
                                  : win.sel.binds && win.sel.binds.length > 0
                                    ? qsTr("Hyprland shortcuts with %1").arg(win.sel.targetLabel)
                                    : qsTr("No Hyprland shortcut uses %1").arg(win.sel.targetLabel)
                        }
                        Label {
                            visible: win.sel.modifier !== undefined
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            color: theme.colors.yellow || theme.accent
                            text: qsTr("%1 is in %Ln Hyprland shortcuts: remapping this key changes how you reach them on this keyboard.", "", win.sel.modifierUses || 0).arg(win.sel.modifier || "")
                        }
                        Label {
                            visible: !!win.sel.lostBinds && win.sel.lostBinds.length > 0
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            color: theme.colors.yellow || theme.accent
                            text: qsTr("No longer sets off: %1").arg((win.sel.lostBinds || []).map(b => b.keys).join(", "))
                        }
                        ListView {
                            objectName: "bindsList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            model: win.sel.binds || []
                            delegate: RowLayout {
                                required property var modelData
                                width: ListView.view.width
                                spacing: 16
                                Label {
                                    Layout.preferredWidth: 190
                                    text: modelData.keys
                                    color: theme.accent
                                    elide: Text.ElideRight
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.action
                                    elide: Text.ElideRight
                                }
                            }
                            ScrollBar.vertical: ScrollBar {}
                        }
                    }
                }
            }

            // Save state and hints.
            RowLayout {
                Layout.fillWidth: true
                Label {
                    Layout.fillWidth: true
                    // Explicit, so mirroring puts it on the right in Arabic.
                    horizontalAlignment: Text.AlignLeft
                    color: win.muted
                    elide: Text.ElideRight
                    text: win.toast ? win.toast
                          : backend.dirty ? qsTr("Unsaved changes: Space saves, Ctrl+Z undoes.")
                          : qsTr("Arrows pick a key, Enter changes it, ? shows every shortcut.")
                }
                Label {
                    color: win.muted
                    text: backend.geometry === "ansi" ? "ANSI" : "ABNT2"
                }
            }
        }
    }

    // Picks what the selected key sends.
    Popup {
        id: picker
        objectName: "picker"
        anchors.centerIn: Overlay.overlay
        width: 420
        height: Math.min(win.height - 80, 560)
        modal: true
        focus: true
        padding: 0
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        // The keys matching the search, by label or Linux name.
        readonly property var matches: {
            const query = search.text.trim().toLowerCase()
            const all = backend.targets
            if (!query)
                return all
            return all.filter(k => k.label.toLowerCase().startsWith(query) || k.name.indexOf(query) >= 0)
        }
        function choose(code) {
            backend.setTarget(code)
            close()
        }
        onOpened: {
            search.text = ""
            list.currentIndex = Math.max(0, matches.findIndex(k => k.code === win.sel.target))
            list.positionViewAtIndex(list.currentIndex, ListView.Center)
            search.forceActiveFocus()
        }

        ColumnLayout {
            anchors.fill: parent
            spacing: 0
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                Layout.margins: 16
                Layout.bottomMargin: 4
                text: qsTr("%1 sends…").arg(win.sel.label)
                font.pixelSize: 17
                font.bold: true
            }
            TextField {
                id: search
                objectName: "search"
                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                placeholderText: qsTr("Search keys, as esc or volumeup")
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onUpPressed: list.decrementCurrentIndex()
                Keys.onReturnPressed: if (picker.matches.length > 0) picker.choose(picker.matches[list.currentIndex].code)
                Keys.onEnterPressed: if (picker.matches.length > 0) picker.choose(picker.matches[list.currentIndex].code)
                onTextChanged: list.currentIndex = 0
            }
            ItemDelegate {
                Layout.fillWidth: true
                text: qsTr("Nothing: turn the key off")
                onClicked: picker.choose(0)
            }
            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: picker.matches
                highlightMoveDuration: 0
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    highlighted: ListView.isCurrentItem
                    onClicked: picker.choose(modelData.code)
                    contentItem: RowLayout {
                        spacing: 16
                        Label {
                            Layout.preferredWidth: 90
                            text: modelData.label
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        Label {
                            Layout.fillWidth: true
                            text: modelData.name
                            color: win.muted
                            elide: Text.ElideRight
                        }
                    }
                }
                ScrollBar.vertical: ScrollBar {}
            }
        }
    }

    // Makes a profile, or changes the one shown: its name and its apps.
    Dialog {
        id: profileDialog
        objectName: "profileDialog"
        property bool creating: true
        function create() {
            creating = true
            nameField.text = ""
            appsField.text = win.service.app && win.service.app !== "karura2" ? win.service.app : ""
            open()
        }
        function edit() {
            if (backend.profile === 0)
                return
            creating = false
            nameField.text = backend.profiles[backend.profile]
            appsField.text = backend.apps.join(", ")
            open()
        }
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        title: creating ? qsTr("New profile") : qsTr("Profile")
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onOpened: nameField.forceActiveFocus()

        ColumnLayout {
            implicitWidth: 420
            spacing: 12
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: nameField
                objectName: "profileName"
                Layout.fillWidth: true
                placeholderText: qsTr("Name, as Games")
                onAccepted: profileDialog.accept()
            }
            TextField {
                id: appsField
                objectName: "profileApps"
                Layout.fillWidth: true
                placeholderText: qsTr("Apps, as steam_app_.* firefox")
                onAccepted: profileDialog.accept()
            }
            Label {
                // A wrapped label asks for its whole text's width; this keeps
                // the dialog at the fields' width.
                Layout.preferredWidth: 420
                wrapMode: Text.Wrap
                color: win.muted
                text: qsTr("An app is its window class, as hyprctl activewindow shows it. The profile applies on top of Default while one of them is in front.")
            }
            Label {
                id: profileError
                Layout.fillWidth: true
                visible: text.length > 0
                color: theme.colors.red || theme.accent
                text: ""
            }
        }
        footer: DialogButtonBox {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            background: Item {}
            Button {
                visible: !profileDialog.creating
                text: qsTr("Remove profile")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                Material.roundedScale: theme.radius
                onClicked: { backend.removeProfile(); profileDialog.close() }
            }
            Button {
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                Material.roundedScale: theme.radius
            }
            Button {
                text: profileDialog.creating ? qsTr("Create") : qsTr("Done")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                Material.roundedScale: theme.radius
            }
        }
        onAboutToShow: profileError.text = ""
        onAccepted: {
            const ok = creating ? backend.addProfile(nameField.text, appsField.text) : backend.renameProfile(nameField.text)
            if (!ok) {
                profileError.text = qsTr("Give it a name no other profile has.")
                open()
                return
            }
            if (!creating)
                backend.setApps(appsField.text)
        }
    }

    // Asks before quitting with changes that aren't saved.
    Dialog {
        id: quitDialog
        objectName: "quitDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Save your changes?")
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        // Escape and clicking outside keep the changes and the window.
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        ColumnLayout {
            implicitWidth: 380
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: win.muted
                text: qsTr("Quitting now leaves the keyboard as it was.")
            }
        }
        footer: DialogButtonBox {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            background: Item {}
            Button {
                text: qsTr("Cancel")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                Material.roundedScale: theme.radius
            }
            Button {
                text: qsTr("Quit without saving")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.DestructiveRole
                Material.roundedScale: theme.radius
                onClicked: Qt.quit()
            }
            Button {
                text: qsTr("Save and quit")
                flat: true
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                Material.roundedScale: theme.radius
            }
        }
        onAccepted: {
            if (backend.save())
                Qt.quit()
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
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "← ↑ → ↓", action: qsTr("Pick a key") },
                    { keys: "Enter", action: qsTr("Choose what the key sends") },
                    { keys: "Backspace", action: qsTr("Reset the key") },
                    { keys: "D", action: qsTr("Turn the key off") },
                    { keys: "1 – 9", action: qsTr("Show a profile") },
                    { keys: "N", action: qsTr("New profile for an app") },
                    { keys: "A", action: qsTr("Change the profile's name and apps") },
                    { keys: "L", action: qsTr("Switch between the ABNT2 and ANSI drawing") },
                    { keys: "Space", action: qsTr("Save; the keyboard follows at once") },
                    { keys: "Ctrl+Z", action: qsTr("Undo") },
                    { keys: "Ctrl+Shift+Z", action: qsTr("Redo") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") },
                    { keys: "Ctrl Ctrl Esc", action: qsTr("On the keyboard: both Ctrl keys and Esc stop the remapping") }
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
