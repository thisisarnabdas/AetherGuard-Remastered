import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "components"

// Main vault screen: group sidebar | entry list | detail/editor pane.
// On narrow/touch screens (< 720px, e.g. Android phones) it collapses to
// one pane at a time: list -> detail/editor, with filter chips instead
// of the sidebar and Back returning to the list.
Item {
    id: root
    focus: true

    property string selectedId: ""
    property bool editing: false
    property string currentGroup: "" // "" all | "__fav__" | "__none__" | group uuid
    property bool sidebarOpen: true
    property bool addingGroup: false
    readonly property bool compact: width < 720
    property int mobilePage: 0 // compact mode: 0 = list, 1 = detail/editor

    signal toastRequested(string message)
    signal lockRequested()

    function select(id) {
        selectedId = id;
        editing = false;
        if (compact && id !== "")
            mobilePage = 1;
    }
    function startNew() {
        editing = true;
        selectedId = "";
        if (compact)
            mobilePage = 1;
    }
    function submitNewGroup(name) {
        const id = vaultManager.addGroup(name);
        if (id !== "") {
            root.currentGroup = id;
            vaultManager.entriesModel.groupFilter = id;
            root.addingGroup = false;
            return true;
        }
        return false;
    }
    // Android Back (delivered as Back/Escape key events): unwind the
    // compact navigation instead of quitting the app.
    Keys.onBackPressed: (event) => {
        if (moreMenu.opened) {
            moreMenu.close();
            event.accepted = true;
        } else if (compact && mobilePage === 1) {
            editing = false;
            if (selectedId === "")
                mobilePage = 0;
            event.accepted = true;
        }
    }
    Keys.onEscapePressed: (event) => {
        if (compact && mobilePage === 1) {
            editing = false;
            if (selectedId === "")
                mobilePage = 0;
            event.accepted = true;
        }
    }
    function groupNameFor(id) {
        if (!id || id === "00000000-0000-0000-0000-000000000000")
            return qsTr("Uncategorised");
        return id; // group pill in detail is decorative; name shown in sidebar counts
    }

    Connections {
        target: vaultManager
        function onEntriesChanged() {
            // Keep selection valid after deletes.
            if (root.selectedId !== "" && !root.editing) {
                const d = vaultManager.entryData(root.selectedId, false);
                if (!d || Object.keys(d).length === 0)
                    root.selectedId = "";
            }
        }
        function onExternalChangePendingChanged() {}
    }

    // --- Header ----------------------------------------------------------------
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 62
            color: Theme.surface
            Rectangle {
                anchors.bottom: parent.bottom
                width: parent.width; height: 1
                color: Theme.borderSoft
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                spacing: 10

                AppButton {
                    visible: !root.compact
                    label: sidebarOpen ? "‹" : "›"
                    variant: "ghost"; compact: true
                    onClicked: root.sidebarOpen = !root.sidebarOpen
                }
                ShieldLogo { size: 30 }
                ColumnLayout {
                    spacing: 0
                    Text {
                        text: "AetherGuard"
                        color: Theme.text
                        font.pixelSize: 17
                        font.weight: Font.Bold
                    }
                    Text {
                        visible: !root.compact
                        text: vaultManager.vaultName + " · " + vaultManager.entryCount + qsTr(" entries")
                        color: Theme.textDim
                        font.pixelSize: 11
                    }
                }

                Item { Layout.fillWidth: true }

                // External change banner (Syncthing delivered a newer vault)
                Rectangle {
                    visible: vaultManager.externalChangePending
                    width: root.compact ? reloadButton.implicitWidth + 16
                                        : extText.implicitWidth + 90
                    height: 36
                    radius: 18
                    color: "#3a2f10"
                    border.width: 1
                    border.color: Theme.warning
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12; anchors.rightMargin: 6
                        spacing: 8
                        Text {
                            id: extText
                            visible: !root.compact
                            text: qsTr("Vault changed on another device")
                            color: Theme.warning
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        AppButton {
                            id: reloadButton
                            label: qsTr("Reload")
                            compact: true
                            onClicked: vaultManager.reloadFromDisk()
                        }
                    }
                }

                // Sync status pill
                Rectangle {
                    width: syncText.implicitWidth + 34
                    height: 34
                    radius: 17
                    color: Theme.surface2
                    border.width: 1
                    border.color: Theme.borderSoft
                    Row {
                        anchors.centerIn: parent
                        spacing: 7
                        Rectangle {
                            width: 8; height: 8; radius: 4
                            anchors.verticalCenter: parent.verticalCenter
                            color: syncManager.running ? Theme.success
                                  : (syncManager.available ? Theme.warning : Theme.danger)
                            Behavior on color { ColorAnimation { duration: Theme.dur(200) } }
                        }
                        Text {
                            id: syncText
                            anchors.verticalCenter: parent.verticalCenter
                            text: !syncManager.available ? qsTr("Sync unavailable")
                                  : !syncManager.syncEnabled ? qsTr("Sync off")
                                  : syncManager.running ? qsTr("Sync on")
                                  : qsTr("Syncthing…")
                            color: Theme.textSub
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: syncPanel.open()
                    }
                }

                AppButton {
                    visible: !root.compact
                    label: qsTr("Generator")
                    variant: "ghost"; compact: true
                    onClicked: standaloneGenerator.open()
                }
                AppButton {
                    visible: !root.compact
                    label: qsTr("Settings")
                    variant: "ghost"; compact: true
                    onClicked: settingsDialog.open()
                }
                // Compact (touch) screens fold Generator/Settings into a
                // single overflow menu to keep Lock within reach.
                AppButton {
                    visible: root.compact
                    label: "⋯"
                    variant: "ghost"; compact: true
                    onClicked: moreMenu.open()
                }
                AppButton {
                    label: qsTr("Lock")
                    compact: true
                    onClicked: { vaultManager.lock(); }
                }
            }
        }

        // --- Body ------------------------------------------------------------------
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Sidebar (desktop; compact mode uses filter chips instead)
            Rectangle {
                visible: !root.compact
                Layout.preferredWidth: root.sidebarOpen ? 232 : 0
                Layout.maximumWidth: 232
                Layout.fillHeight: true
                color: Theme.surface
                clip: true
                Behavior on Layout.preferredWidth {
                    NumberAnimation { duration: Theme.dur(240); easing.type: Easing.OutCubic }
                }
                Rectangle {
                    anchors.right: parent.right
                    width: 1; height: parent.height
                    color: Theme.borderSoft
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 4

                    Text {
                        text: qsTr("VAULT")
                        color: Theme.textDim
                        font.pixelSize: 10
                        font.weight: Font.Bold
                        font.letterSpacing: 1.6
                    }

                    component SideButton: Rectangle {
                        property string caption: ""
                        property string filterId: ""
                        property int count: -1
                        property bool removable: false
                        signal removeRequested()
                        Layout.fillWidth: true
                        height: 38
                        radius: Theme.radiusSm
                        color: root.currentGroup === filterId ? Theme.primary : Theme.surface2
                        Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.currentGroup = filterId;
                                vaultManager.entriesModel.groupFilter = filterId;
                            }
                        }
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12; anchors.rightMargin: 10
                            spacing: 6
                            Text {
                                text: parent.parent.caption
                                color: root.currentGroup === parent.parent.filterId ? "#ffffff" : Theme.textSub
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                            }
                            Text {
                                visible: parent.parent.count >= 0
                                text: parent.parent.count
                                color: root.currentGroup === parent.parent.filterId ? "#ffffff" : Theme.textDim
                                font.pixelSize: 11
                            }
                            Text {
                                visible: parent.parent.removable
                                text: "×"
                                color: Theme.textSub
                                font.pixelSize: 16
                                MouseArea {
                                    anchors.fill: parent
                                    anchors.margins: -6
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: parent.parent.parent.removeRequested()
                                }
                            }
                        }
                    }

                    SideButton {
                        caption: qsTr("All entries")
                        filterId: ""
                        count: vaultManager.entryCount
                        Component.onCompleted: {
                            if (root.currentGroup === "")
                                root.currentGroup = "";
                        }
                    }
                    SideButton {
                        caption: qsTr("★ Favourites")
                        filterId: "__fav__"
                    }
                    SideButton {
                        caption: qsTr("Uncategorised")
                        filterId: "__none__"
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft; Layout.topMargin: 8; Layout.bottomMargin: 8 }

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: qsTr("GROUPS")
                            color: Theme.textDim
                            font.pixelSize: 10
                            font.weight: Font.Bold
                            font.letterSpacing: 1.6
                            Layout.fillWidth: true
                        }
                        Text {
                            text: "+"
                            color: Theme.primaryLight
                            font.pixelSize: 16
                            font.weight: Font.Bold
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -6
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.addingGroup = true;
                                    newGroupField.focusInput();
                                }
                            }
                        }
                    }

                    Repeater {
                        model: vaultManager.groupsModel
                        delegate: SideButton {
                            required property string groupId
                            required property string name
                            required property int count
                            caption: name
                            filterId: groupId
                            removable: true
                            onRemoveRequested: {
                                vaultManager.deleteGroup(groupId);
                                if (root.currentGroup === groupId) {
                                    root.currentGroup = "";
                                    vaultManager.entriesModel.groupFilter = "";
                                }
                                root.toastRequested(qsTr("Group deleted — its entries are now uncategorised"));
                            }
                        }
                    }

                    AppTextField {
                        id: newGroupField
                        visible: root.addingGroup
                        Layout.fillWidth: true
                        placeholder: qsTr("Group name, Enter to create")
                        onAccepted: {
                            if (root.submitNewGroup(text))
                                text = "";
                        }
                        onVisibleChanged: if (!visible) text = ""
                    }

                    Item { Layout.fillHeight: true }

                    Text {
                        text: vaultManager.vaultPath
                        color: Theme.textDim
                        font.pixelSize: 10
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                        Layout.fillWidth: true
                    }
                }
            }

            // Entry list column
            ColumnLayout {
                visible: !root.compact || root.mobilePage === 0
                Layout.preferredWidth: root.compact ? 0 : 350
                Layout.minimumWidth: root.compact ? 0 : 300
                Layout.maximumWidth: root.compact ? 100000 : 350
                Layout.fillWidth: root.compact
                Layout.fillHeight: true
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: Theme.bg

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10

                        AppTextField {
                            id: searchField
                            Layout.fillWidth: true
                            placeholder: root.compact
                                         ? qsTr("Search titles, users, URLs, tags…")
                                         : qsTr("Search titles, users, URLs, tags…  (Ctrl+F)")
                            onTextChanged: vaultManager.entriesModel.searchText = text
                        }

                        // Compact-mode group filters (sidebar replacement):
                        // All / Favourites / Uncategorised / groups / "+".
                        Flow {
                            visible: root.compact
                            Layout.fillWidth: true
                            spacing: 6

                            component FilterChip: Rectangle {
                                property string caption: ""
                                property string filterId: ""
                                implicitWidth: chipLabel.implicitWidth + 24
                                height: Theme.touchHeightCompact
                                radius: height / 2
                                color: root.currentGroup === filterId ? Theme.primary : Theme.surface2
                                border.width: 1
                                border.color: root.currentGroup === filterId ? Theme.primaryLight : Theme.borderSoft
                                Text {
                                    id: chipLabel
                                    anchors.centerIn: parent
                                    text: parent.caption
                                    color: root.currentGroup === parent.filterId ? "#ffffff" : Theme.textSub
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: {
                                        root.currentGroup = parent.filterId;
                                        vaultManager.entriesModel.groupFilter = parent.filterId;
                                    }
                                }
                            }

                            FilterChip { caption: qsTr("All entries"); filterId: "" }
                            FilterChip { caption: qsTr("★ Favourites"); filterId: "__fav__" }
                            FilterChip { caption: qsTr("Uncategorised"); filterId: "__none__" }
                            Repeater {
                                model: vaultManager.groupsModel
                                delegate: FilterChip {
                                    required property string groupId
                                    required property string name
                                    caption: name
                                    filterId: groupId
                                }
                            }
                        }
                        AppTextField {
                            id: newGroupFieldCompact
                            visible: root.compact && root.addingGroup
                            Layout.fillWidth: true
                            placeholder: qsTr("Group name, Enter to create")
                            onAccepted: {
                                if (root.submitNewGroup(text))
                                    text = "";
                            }
                            onVisibleChanged: if (!visible) text = ""
                        }
                        AppButton {
                            visible: root.compact
                            label: root.addingGroup ? qsTr("Cancel group") : qsTr("New group")
                            variant: "ghost"; compact: true
                            onClicked: root.addingGroup = !root.addingGroup
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text {
                                text: {
                                    const labels = [qsTr("Title A–Z"), qsTr("Recently modified"), qsTr("Oldest modified")];
                                    return qsTr("Sort: ") + labels[vaultManager.entriesModel.sortMode];
                                }
                                color: Theme.textSub
                                font.pixelSize: 12
                                Layout.fillWidth: true
                            }
                            AppButton {
                                label: qsTr("Change")
                                variant: "ghost"; compact: true
                                onClicked: {
                                    const m = vaultManager.entriesModel;
                                    m.sortMode = (m.sortMode + 1) % 3;
                                }
                            }
                        }

                        ListView {
                            id: entryList
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            spacing: 8
                            model: vaultManager.entriesModel
                            boundsBehavior: Flickable.StopAtBounds
                            cacheBuffer: 400

                            add: Transition {
                                NumberAnimation { property: "opacity"; from: 0; duration: Theme.dur(220) }
                                NumberAnimation { property: "scale"; from: 0.96; to: 1.0; duration: Theme.dur(220); easing.type: Easing.OutCubic }
                            }
                            remove: Transition {
                                NumberAnimation { property: "opacity"; to: 0; duration: Theme.dur(160) }
                                NumberAnimation { property: "scale"; to: 0.96; duration: Theme.dur(160) }
                            }
                            displaced: Transition {
                                NumberAnimation { property: "y"; duration: Theme.dur(200); easing.type: Easing.OutCubic }
                            }

                            delegate: Rectangle {
                                required property string entryId
                                required property string title
                                required property string username
                                required property bool favorite
                                required property bool hasTotp
                                required property int attachmentCount
                                required property string url

                                width: entryList.width
                                height: 72
                                radius: Theme.radius
                                readonly property bool isSelected: root.selectedId === entryId && !root.editing
                                color: isSelected ? Theme.surfaceHover : Theme.surface
                                border.width: isSelected ? 1.5 : 1
                                border.color: isSelected ? Theme.primary : Theme.borderSoft
                                Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                                Behavior on border.color { ColorAnimation { duration: Theme.dur(140) } }

                                RowLayout {
                                    anchors.fill: parent
                                    anchors.leftMargin: 12; anchors.rightMargin: 12
                                    spacing: 12

                                    Rectangle {
                                        width: 44; height: 44; radius: 13
                                        gradient: Gradient {
                                            GradientStop { position: 0; color: Theme.avatarColorFor(title) }
                                            GradientStop { position: 1; color: Theme.primaryDark }
                                        }
                                        Text {
                                            anchors.centerIn: parent
                                            text: (title || "?").charAt(0).toUpperCase()
                                            color: "#ffffff"
                                            font.pixelSize: 19
                                            font.weight: Font.Bold
                                        }
                                        scale: mouseArea.containsMouse ? 1.06 : 1.0
                                        Behavior on scale { NumberAnimation { duration: Theme.dur(140) } }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2
                                        Row {
                                            spacing: 6
                                            Text {
                                                text: (favorite ? "★ " : "") + (title || qsTr("Untitled"))
                                                color: Theme.text
                                                font.pixelSize: 14
                                                font.weight: Font.DemiBold
                                                elide: Text.ElideRight
                                                width: Math.min(implicitWidth, 200)
                                            }
                                        }
                                        Text {
                                            text: username || url || "—"
                                            color: Theme.textSub
                                            font.pixelSize: 12
                                            elide: Text.ElideRight
                                            Layout.fillWidth: true
                                        }
                                        Row {
                                            spacing: 5
                                            Rectangle {
                                                visible: hasTotp
                                                width: totpText.implicitWidth + 12; height: 17; radius: 8
                                                color: Theme.surface2
                                                Text {
                                                    id: totpText
                                                    anchors.centerIn: parent
                                                    text: "TOTP"
                                                    color: Theme.accent
                                                    font.pixelSize: 9
                                                    font.weight: Font.Bold
                                                }
                                            }
                                            Rectangle {
                                                visible: attachmentCount > 0
                                                width: attText.implicitWidth + 12; height: 17; radius: 8
                                                color: Theme.surface2
                                                Text {
                                                    id: attText
                                                    anchors.centerIn: parent
                                                    text: attachmentCount + " file" + (attachmentCount === 1 ? "" : "s")
                                                    color: Theme.textSub
                                                    font.pixelSize: 9
                                                    font.weight: Font.Bold
                                                }
                                            }
                                        }
                                    }
                                }

                                MouseArea {
                                    id: mouseArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.select(entryId)
                                    onDoubleClicked: {
                                        root.select(entryId);
                                        root.editing = true;
                                    }
                                }
                            }

                            // Empty state
                            footer: Item {
                                visible: entryList.count === 0
                                width: entryList.width
                                height: 320
                                ColumnLayout {
                                    anchors.centerIn: parent
                                    spacing: 12
                                    ShieldLogo {
                                        Layout.alignment: Qt.AlignHCenter
                                        size: 64
                                        opacity: 0.85
                                    }
                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("No entries here")
                                        color: Theme.text
                                        font.pixelSize: 17
                                        font.weight: Font.Bold
                                    }
                                    Text {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: qsTr("Add your first password to get started.")
                                        color: Theme.textDim
                                        font.pixelSize: 12
                                    }
                                    AppButton {
                                        Layout.alignment: Qt.AlignHCenter
                                        label: qsTr("Add entry")
                                        onClicked: root.startNew()
                                    }
                                }
                            }
                        }
                    }

                    // Add button (floating within the list column)
                    Rectangle {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 18
                        width: 56; height: 56; radius: 28
                        gradient: Gradient {
                            GradientStop { position: 0; color: Theme.primaryLight }
                            GradientStop { position: 1; color: Theme.primary }
                        }
                        scale: fabArea.containsMouse ? 1.08 : 1.0
                        Behavior on scale { NumberAnimation { duration: Theme.dur(150); easing.type: Easing.OutCubic } }
                        Text {
                            anchors.centerIn: parent
                            text: "+"
                            color: "#ffffff"
                            font.pixelSize: 28
                            font.weight: Font.Light
                        }
                        MouseArea {
                            id: fabArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.startNew()
                        }
                    }
                }
            }

            // Detail / editor pane
            Rectangle {
                visible: !root.compact || root.mobilePage === 1
                Layout.fillWidth: true
                Layout.minimumWidth: root.compact ? 0 : 280
                Layout.fillHeight: true
                color: Theme.surface
                Rectangle {
                    anchors.left: parent.left
                    width: 1; height: parent.height
                    color: Theme.borderSoft
                }

                Item {
                    anchors.fill: parent
                    visible: !root.editing && root.selectedId !== ""
                    EntryDetail {
                        anchors.fill: parent
                        entryId: root.selectedId
                        onEditRequested: root.editing = true
                        onDeleteRequested: deleteConfirm.open()
                        onDuplicateRequested: {
                            const newId = vaultManager.duplicateEntry(root.selectedId);
                            if (newId !== "")
                                root.select(newId);
                        }
                        onToastRequested: (msg) => root.toastRequested(msg)
                    }
                }

                Item {
                    anchors.fill: parent
                    visible: root.editing
                    EntryEditor {
                        anchors.fill: parent
                        entryId: root.selectedId
                        initialGroupId: (root.currentGroup !== "" && root.currentGroup !== "__fav__"
                                         && root.currentGroup !== "__none__") ? root.currentGroup : ""
                        onSaved: (id) => {
                            root.editing = false;
                            if (id !== "")
                                root.select(id);
                            else if (root.compact)
                                root.mobilePage = 1;
                            root.toastRequested(qsTr("Entry saved"));
                        }
                        onCancelled: {
                            root.editing = false;
                            if (root.selectedId === "")
                                root.select("");
                            // Compact: back to the list for a discarded
                            // new entry, to the detail for a cancelled edit.
                            if (root.compact)
                                root.mobilePage = root.selectedId === "" ? 0 : 1;
                        }
                    }
                }

                // Nothing selected placeholder
                ColumnLayout {
                    visible: !root.editing && root.selectedId === ""
                    anchors.centerIn: parent
                    spacing: 12
                    ShieldLogo { Layout.alignment: Qt.AlignHCenter; size: 72; opacity: 0.7 }
                    Text {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Select an entry, or add a new one")
                        color: Theme.textSub
                        font.pixelSize: 15
                    }
                    Text {
                        visible: !root.compact
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTr("Ctrl+N new · Ctrl+F search · Ctrl+L lock")
                        color: Theme.textDim
                        font.pixelSize: 12
                    }
                }
            }
        }
    }

    // Compact-mode overflow menu (Generator / Settings / Lock).
    Popup {
        id: moreMenu
        parent: root
        x: root.width - width - 12
        y: 70
        width: 220
        padding: 12
        modal: true
        focus: true
        background: Rectangle {
            radius: Theme.radius
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
        }
        contentItem: ColumnLayout {
            spacing: 8
            AppButton {
                Layout.fillWidth: true
                label: qsTr("Generator")
                variant: "ghost"
                onClicked: { moreMenu.close(); standaloneGenerator.open(); }
            }
            AppButton {
                Layout.fillWidth: true
                label: qsTr("Settings")
                variant: "ghost"
                onClicked: { moreMenu.close(); settingsDialog.open(); }
            }
            AppButton {
                Layout.fillWidth: true
                label: qsTr("Lock")
                onClicked: { moreMenu.close(); vaultManager.lock(); }
            }
        }
    }

    ConfirmDialog {
        id: deleteConfirm
        titleText: qsTr("Delete this entry?")
        bodyText: qsTr("The entry and its attachments will be permanently removed from the vault (and from all synced devices).")
        confirmText: qsTr("Delete")
        danger: true
        onConfirmed: {
            const id = root.selectedId;
            if (vaultManager.deleteEntry(id)) {
                root.select("");
                root.toastRequested(qsTr("Entry deleted"));
            }
        }
    }

    GeneratorPopup {
        id: standaloneGenerator
        forEntry: false
    }

    SyncPanel {
        id: syncPanel
        height: root.height
    }

    SettingsDialog {
        id: settingsDialog
    }

    Shortcut {
        sequences: ["Ctrl+N"]
        enabled: vaultManager.unlocked
        onActivated: root.startNew()
    }
    Shortcut {
        sequences: ["Ctrl+F"]
        enabled: vaultManager.unlocked
        onActivated: searchField.focusInput()
    }
}
