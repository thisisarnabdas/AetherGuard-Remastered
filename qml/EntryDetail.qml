import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import "components"

// Read-only view of one entry: copy actions, live TOTP, attachments.
Item {
    id: root

    property string entryId: ""
    property var entry: ({})
    property bool revealed: false
    property var attachments: []

    signal editRequested()
    signal deleteRequested()
    signal duplicateRequested()
    signal toastRequested(string message)

    function refresh() {
        if (entryId === "")
            return;
        data = vaultManager.entryData(entryId, false);
        attachments = vaultManager.attachmentsOf(entryId);
    }

    function copyAndToast(ok, what) {
        toastRequested(ok ? (what + " copied — clipboard will auto-clear")
                           : ("Nothing to copy for " + what.toLowerCase()));
    }

    onEntryIdChanged: {
        revealed = false;
        refresh();
    }

    Connections {
        target: vaultManager
        function onEntriesChanged() { root.refresh(); }
    }

    Timer {
        id: revealTimer
        interval: 10000
        onTriggered: root.revealed = false
    }

    Timer {
        interval: 500
        running: root.entry.hasTotp === true && root.visible
        repeat: true
        onTriggered: totpTimerTick.restart()
    }

    FileDialog {
        id: addAttachDialog
        title: qsTr("Attach a file")
        fileMode: FileDialog.OpenFile
        onAccepted: {
            if (vaultManager.addAttachment(root.entryId, selectedFile)) {
                root.refresh();
                toastRequested(qsTr("Attachment added (stored encrypted in the vault)"));
            } else
                toastRequested(qsTr("Could not add attachment"));
        }
    }

    property int saveAttachIndex: -1
    FileDialog {
        id: saveAttachDialog
        title: qsTr("Save attachment as")
        fileMode: FileDialog.SaveFile
        onAccepted: {
            if (vaultManager.saveAttachmentAs(root.entryId, root.saveAttachIndex, selectedFile))
                toastRequested(qsTr("Attachment saved"));
            else
                toastRequested(qsTr("Could not save attachment"));
        }
    }

    Component {
        id: fieldRow
        RowLayout {
            property string fieldLabel: ""
            property string fieldValue: ""
            property bool copyable: true
            property bool mono: false
            Layout.fillWidth: true
            spacing: 10

            Text {
                text: fieldLabel
                color: Theme.textDim
                font.pixelSize: 11
                font.weight: Font.Medium
                Layout.preferredWidth: 92
            }
            Text {
                Layout.fillWidth: true
                text: fieldValue !== "" ? fieldValue : "—"
                color: Theme.text
                font.pixelSize: 13
                font.family: mono ? "monospace" : Theme.fontFamily
                elide: Text.ElideRight
            }
            AppButton {
                visible: copyable && fieldValue !== ""
                label: qsTr("Copy")
                variant: "ghost"
                compact: true
                onClicked: {
                    vaultManager.copyText(parent.children[1].text);
                    root.toastRequested(qsTr("Copied — clipboard will auto-clear"));
                }
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: content.implicitHeight + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: content
            x: 20; y: 16
            width: parent.width - 40
            spacing: 14

            // Header: avatar, title, favourite, actions
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Rectangle {
                    width: 52; height: 52; radius: 16
                    gradient: Gradient {
                        GradientStop { position: 0; color: Theme.avatarColorFor(root.entry.title) }
                        GradientStop { position: 1; color: Theme.primaryDark }
                    }
                    Text {
                        anchors.centerIn: parent
                        text: (root.entry.title || "?").charAt(0).toUpperCase()
                        color: "#ffffff"
                        font.pixelSize: 24
                        font.weight: Font.Bold
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Text {
                        text: root.entry.title || qsTr("Untitled")
                        color: Theme.text
                        font.pixelSize: 21
                        font.weight: Font.Bold
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        text: (root.entry.favorite ? "★ " : "") + (root.entry.username || "")
                        color: Theme.textSub
                        font.pixelSize: 13
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                AppButton {
                    label: qsTr("Edit")
                    onClicked: root.editRequested()
                }
            }

            // Tags
            Flow {
                visible: (root.entry.tags || []).length > 0
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: root.entry.tags || []
                    Rectangle {
                        width: tagText.implicitWidth + 20
                        height: 24
                        radius: 12
                        color: Theme.surface2
                        border.width: 1
                        border.color: Theme.borderSoft
                        Text {
                            id: tagText
                            anchors.centerIn: parent
                            text: modelData
                            color: Theme.textSub
                            font.pixelSize: 11
                        }
                    }
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft }

            Loader {
                Layout.fillWidth: true
                sourceComponent: fieldRow
                onLoaded: { item.fieldLabel = qsTr("Username"); item.fieldValue = root.entry.username || ""; }
                Connections {
                    target: root
                    function onEntryChanged() {
                        if (item) { item.fieldLabel = qsTr("Username"); item.fieldValue = root.entry.username || ""; }
                    }
                }
            }
            Loader {
                Layout.fillWidth: true
                sourceComponent: fieldRow
                onLoaded: { item.fieldLabel = qsTr("Password"); item.copyable = false; item.mono = true;
                            item.fieldValue = root.revealed ? vaultManager.revealPassword(root.entryId) : "••••••••••"; }
                Connections {
                    target: root
                    function onEntryChanged() {
                        if (item) item.fieldValue = root.revealed ? vaultManager.revealPassword(root.entryId) : "••••••••••";
                    }
                    function onRevealedChanged() {
                        if (item) item.fieldValue = root.revealed ? vaultManager.revealPassword(root.entryId) : "••••••••••";
                    }
                }
            }
            Row {
                spacing: 8
                AppButton {
                    label: root.revealed ? qsTr("Hide") : qsTr("Reveal")
                    variant: "ghost"; compact: true
                    onClicked: {
                        root.revealed = !root.revealed;
                        if (root.revealed) revealTimer.restart(); else revealTimer.stop();
                    }
                }
                AppButton {
                    label: qsTr("Copy password")
                    variant: "ghost"; compact: true
                    onClicked: root.copyAndToast(vaultManager.copyPassword(root.entryId), qsTr("Password"))
                }
                AppButton {
                    visible: root.entry.url !== ""
                    label: qsTr("Open URL")
                    variant: "ghost"; compact: true
                    onClicked: vaultManager.openEntryUrl(root.entryId)
                }
            }

            Loader {
                Layout.fillWidth: true
                sourceComponent: fieldRow
                onLoaded: { item.fieldLabel = qsTr("URL"); item.fieldValue = root.entry.url || ""; item.mono = true; }
                Connections {
                    target: root
                    function onEntryChanged() {
                        if (item) item.fieldValue = root.entry.url || "";
                    }
                }
            }

            // TOTP card
            Rectangle {
                Layout.fillWidth: true
                visible: root.entry.hasTotp === true
                height: totpCol.implicitHeight + 28
                radius: Theme.radius
                color: Theme.surface2
                border.width: 1
                border.color: Theme.borderSoft

                ColumnLayout {
                    id: totpCol
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: qsTr("Two-factor code")
                            color: Theme.textSub
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            Layout.fillWidth: true
                        }
                        AppButton {
                            label: qsTr("Copy code")
                            variant: "ghost"; compact: true
                            onClicked: root.copyAndToast(vaultManager.copyTotp(root.entryId), qsTr("Code"))
                        }
                    }
                    Text {
                        id: totpCodeText
                        text: vaultManager.totpCode(root.entry.totpSecret || "")
                        color: Theme.text
                        font.pixelSize: 30
                        font.weight: Font.Bold
                        font.family: "monospace"
                        font.letterSpacing: 4
                    }
                    Rectangle {
                        Layout.fillWidth: true
                        height: 4
                        radius: 2
                        color: Theme.surfaceHover
                        Rectangle {
                            id: totpProgress
                            height: parent.height
                            radius: 2
                            color: Theme.accent
                            width: parent.width * (vaultManager.totpSecondsRemaining(root.entry.totpSecret || "") / 30)
                            Behavior on width { NumberAnimation { duration: Theme.dur(400); easing.type: Easing.Linear } }
                        }
                    }
                }
            }

            // Notes
            ColumnLayout {
                visible: (root.entry.notes || "") !== ""
                Layout.fillWidth: true
                spacing: 4
                Text {
                    text: qsTr("Notes")
                    color: Theme.textDim
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
                Text {
                    Layout.fillWidth: true
                    text: root.entry.notes || ""
                    color: Theme.textSub
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                }
            }

            // Meta
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Text {
                    visible: root.entry.expiresAt !== "" && root.entry.expiresAt !== undefined
                    text: qsTr("Expires: ") + Qt.formatDateTime(new Date(root.entry.expiresAt), "yyyy-MM-dd")
                    color: Theme.warning
                    font.pixelSize: 12
                }
                Text {
                    text: qsTr("Created ") + Qt.formatDateTime(new Date(root.entry.createdAt), "yyyy-MM-dd HH:mm")
                          + "   ·   " + qsTr("Modified ") + Qt.formatDateTime(new Date(root.entry.modifiedAt), "yyyy-MM-dd HH:mm")
                    color: Theme.textDim
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft }

            // Attachments
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        text: qsTr("Attachments")
                        color: Theme.textSub
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        Layout.fillWidth: true
                    }
                    AppButton {
                        label: qsTr("Add file")
                        variant: "ghost"; compact: true
                        onClicked: addAttachDialog.open()
                    }
                }
                Text {
                    visible: root.attachments.length === 0
                    text: qsTr("No attachments — files are stored encrypted inside the vault.")
                    color: Theme.textDim
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Repeater {
                    model: root.attachments
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        height: 40
                        radius: Theme.radiusSm
                        color: Theme.surface2
                        border.width: 1
                        border.color: Theme.borderSoft
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12; anchors.rightMargin: 8
                            spacing: 8
                            Text {
                                text: modelData.name
                                color: Theme.text
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: Math.round(modelData.size / 102.4) / 10 + " KB"
                                color: Theme.textDim
                                font.pixelSize: 11
                            }
                            AppButton {
                                label: qsTr("Save")
                                variant: "ghost"; compact: true
                                onClicked: {
                                    root.saveAttachIndex = index;
                                    saveAttachDialog.open();
                                }
                            }
                            AppButton {
                                label: qsTr("Remove")
                                variant: "ghost"; compact: true; danger: true
                                onClicked: {
                                    vaultManager.removeAttachment(root.entryId, index);
                                    root.refresh();
                                }
                            }
                        }
                    }
                }
            }

            // Bottom actions
            Row {
                spacing: 8
                AppButton {
                    label: qsTr("Duplicate")
                    variant: "ghost"; compact: true
                    onClicked: root.duplicateRequested()
                }
                AppButton {
                    label: qsTr("Delete")
                    variant: "ghost"; compact: true; danger: true
                    onClicked: root.deleteRequested()
                }
            }
            Item { Layout.fillHeight: true }
        }
    }

    Timer {
        id: totpTimerTick
        interval: 500
        onTriggered: {
            totpCodeText.text = vaultManager.totpCode(root.entry.totpSecret || "");
        }
    }
}
