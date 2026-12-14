import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import "components"

// Settings: security, appearance, vault operations, sync, about.
Popup {
    id: root

    property string tab: "security"
    readonly property bool compact: width < 600

    modal: true
    focus: true
    // Clamped to the window so the dialog fits phones as well as desktop.
    width: Math.min(720, parent ? parent.width * 0.96 : 720)
    height: Math.min(540, parent ? parent.height * 0.94 : 540)
    anchors.centerIn: parent
    padding: 0

    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.borde
    }

    // Compact screens stack a horizontal tab bar above the pages;
    // desktop keeps the left tab rail.
    contentItem: ColumnLayout {
        spacing: 0

        Flow {
            visible: root.compact
            Layout.fillWidth: true
            spacing: 6
            Layout.margins: 12
            Repeater {
                model: [
                    { key: "security", label: qsTr("Security") },
                    { key: "appearance", label: qsTr("Appearance") },
                    { key: "vault", label: qsTr("Vault") },
                    { key: "sync", label: qsTr("Sync") },
                    { key: "about", label: qsTr("About") }
                ]
                Rectangle {
                    required property var modelData
                    implicitWidth: chipText.implicitWidth + 24
                    height: Theme.touchHeightCompact
                    radius: height / 2
                    color: root.tab === modelData.key ? Theme.primary : Theme.surface2
                    Text {
                        id: chipText
                        anchors.centerIn: parent
                        text: modelData.label
                        color: root.tab === modelData.key ? "#ffffff" : Theme.textSub
                        font.pixelSize: 12
                        font.weight: Font.Medium
                    }
                    MouseArea {
                        anchors.fill: parent
                        onClicked: root.tab = modelData.key
                    }
                }
            }
        }

    RowLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 0

        // Tab rail
        Rectangle {
            visible: !root.compact
            Layout.preferredWidth: 168
            Layout.fillHeight: true
            color: Theme.surface2
            topLeftRadius: Theme.radius
            bottomLeftRadius: Theme.radius

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 4

                Text {
                    text: qsTr("Settings")
                    color: Theme.text
                    font.pixelSize: 18
                    font.weight: Font.Bold
                    Layout.bottomMargin: 10
                }

                Repeater {
                    model: [
                        { key: "security", label: qsTr("Security") },
                        { key: "appearance", label: qsTr("Appearance") },
                        { key: "vault", label: qsTr("Vault") },
                        { key: "sync", label: qsTr("Sync") },
                        { key: "about", label: qsTr("About") }
                    ]
                    Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        height: 38
                        radius: Theme.radiusSm
                        color: root.tab === modelData.key ? Theme.primary : "transparent"
                        Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.verticalCenter: parent.verticalCente
                            text: modelData.label
                            color: root.tab === modelData.key ? "#ffffff" : Theme.textSub
                            font.pixelSize: 13
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCurso
                            onClicked: root.tab = modelData.key
                        }
                    }
                }
                Item { Layout.fillHeight: true }
                AppButton {
                    label: qsTr("Close")
                    variant: "ghost"
                    Layout.fillWidth: true
                    onClicked: root.close()
                }
            }
        }

        // Content
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // ---------- Security ----------
            Flickable {
                visible: root.tab === "security"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: secCol.implicitHeight + 48
            ColumnLayout {
                id: secCol
                x: root.compact ? 12 : 24
                y: 24
                width: parent.width - (root.compact ? 24 : 48)
                spacing: 16

                Text {
                    text: qsTr("Security")
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }

                ColumnLayout {
                    spacing: 8
                    Text {
                        text: qsTr("Lock vault automatically after inactivity")
                        color: Theme.textSub
                        font.pixelSize: 13
                    }
                    Flow {
                        spacing: 8
                        Repeater {
                            model: [
                                { label: qsTr("Never"), value: 0 },
                                { label: "1 min", value: 1 },
                                { label: "2 min", value: 2 },
                                { label: "5 min", value: 5 },
                                { label: "15 min", value: 15 },
                                { label: "30 min", value: 30 }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                width: pillText.implicitWidth + 24
                                height: 32
                                radius: 16
                                color: vaultManager.autoLockMinutes === modelData.value ? Theme.primary : Theme.surface2
                                border.width: 1
                                border.color: vaultManager.autoLockMinutes === modelData.value ? Theme.primaryLight : Theme.borderSoft
                                Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                                Text {
                                    id: pillText
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: vaultManager.autoLockMinutes === modelData.value ? "#ffffff" : Theme.textSub
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCurso
                                    onClicked: vaultManager.autoLockMinutes = modelData.value
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    spacing: 8
                    Text {
                        text: qsTr("Clear clipboard after copying a secret")
                        color: Theme.textSub
                        font.pixelSize: 13
                    }
                    Flow {
                        spacing: 8
                        Repeater {
                            model: [
                                { label: qsTr("Never"), value: 0 },
                                { label: "10 s", value: 10 },
                                { label: "15 s", value: 15 },
                                { label: "30 s", value: 30 },
                                { label: "60 s", value: 60 }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                width: pillText.implicitWidth + 24
                                height: 32
                                radius: 16
                                color: vaultManager.clipboardClearSeconds === modelData.value ? Theme.primary : Theme.surface2
                                border.width: 1
                                border.color: vaultManager.clipboardClearSeconds === modelData.value ? Theme.primaryLight : Theme.borderSoft
                                Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                                Text {
                                    id: pillText
                                    anchors.centerIn: parent
                                    text: modelData.label
                                    color: vaultManager.clipboardClearSeconds === modelData.value ? "#ffffff" : Theme.textSub
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCurso
                                    onClicked: vaultManager.clipboardClearSeconds = modelData.value
                                }
                            }
                        }
                    }
                    Text {
                        text: qsTr("Only text copied by AetherGuard is cleared — your own clipboard contents are never touched.")
                        color: Theme.textDim
                        font.pixelSize: 11
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft }

                Text {
                    visible: !root.compact
                    text: qsTr("Keyboard: Ctrl+L lock · Ctrl+N new entry · Ctrl+F search")
                    color: Theme.textDim
                    font.pixelSize: 12
                }
                Item { Layout.fillHeight: true }
            }
            }

            // ---------- Appearance ----------
            Flickable {
                visible: root.tab === "appearance"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: appCol.implicitHeight + 48
            ColumnLayout {
                id: appCol
                x: root.compact ? 12 : 24
                y: 24
                width: parent.width - (root.compact ? 24 : 48)
                spacing: 16

                Text {
                    text: qsTr("Appearance")
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }

                RowLayout {
                    spacing: 12
                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: qsTr("Animations")
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                        }
                        Text {
                            text: qsTr("Interface motion and transitions")
                            color: Theme.textDim
                            font.pixelSize: 12
                        }
                    }
                    Item { Layout.fillWidth: true }
                    ToggleSwitch {
                        checked: vaultManager.animationsEnabled
                        onToggled: (v) => vaultManager.animationsEnabled = v
                    }
                }

                RowLayout {
                    visible: trayAvailable
                    spacing: 12
                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: qsTr("Minimise to tray on close")
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                        }
                        Text {
                            text: qsTr("Closing the window keeps AetherGuard running in the tray (vault stays unlocked).")
                            color: Theme.textDim
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                    }
                    Item { Layout.fillWidth: true }
                    ToggleSwitch {
                        checked: vaultManager.minimizeToTray
                        onToggled: (v) => vaultManager.minimizeToTray = v
                    }
                }
                Item { Layout.fillHeight: true }
            }
            }

            // ---------- Vault ----------
            Flickable {
                visible: root.tab === "vault"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: vaultCol.implicitHeight + 48
            ColumnLayout {
                id: vaultCol
                x: root.compact ? 12 : 24
                y: 24
                width: parent.width - (root.compact ? 24 : 48)
                spacing: 14

                Text {
                    text: qsTr("Vault")
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }
                Text {
                    text: vaultManager.vaultPath
                    color: Theme.textSub
                    font.pixelSize: 12
                    font.family: "monospace"
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: vaultManager.entryCount + qsTr(" entries · Argon2id + AES-256-GCM · revisioned, atomic saves")
                    color: Theme.textDim
                    font.pixelSize: 12
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft }

                Text {
                    text: qsTr("Change master password")
                    color: Theme.text
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                PasswordField {
                    id: curPw
                    Layout.fillWidth: true
                    label: qsTr("Current password")
                }
                PasswordField {
                    id: newPw
                    Layout.fillWidth: true
                    label: qsTr("New password")
                    onTextChanged: {
                        const s = vaultManager.passwordStrength(text);
                        newStrength.score = text === "" ? -1 : s.score;
                        newStrength.label = s.label;
                        newStrength.entropy = s.entropy;
                    }
                }
                StrengthBar {
                    id: newStrength
                    Layout.fillWidth: true
                    score: -1
                }
                PasswordField {
                    id: confPw
                    Layout.fillWidth: true
                    label: qsTr("Confirm new password")
                }
                Row {
                    spacing: 10
                    AppButton {
                        label: qsTr("Change password")
                        enabled: curPw.text !== "" && newPw.text.length >= 8 && newPw.text === confPw.text
                        onClicked: {
                            vaultManager.changeMasterPassword(curPw.text, newPw.text);
                            curPw.text = ""; newPw.text = ""; confPw.text = "";
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft }

                RowLayout {
                    spacing: 10
                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        Text {
                            text: qsTr("Export as CSV (plaintext!)")
                            color: Theme.text
                            font.pixelSize: 14
                            font.weight: Font.Medium
                        }
                        Text {
                            text: qsTr("Anyone with the file can read every password. Store it encrypted, then delete it.")
                            color: Theme.warning
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                    }
                    AppButton {
                        label: qsTr("Export…")
                        variant: "ghost"
                        onClicked: exportDialog.open()
                    }
                }
                Item { Layout.fillHeight: true }
            }
            }

            // ---------- Sync ----------
            Flickable {
                visible: root.tab === "sync"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: syncCol.implicitHeight + 48
            ColumnLayout {
                id: syncCol
                x: root.compact ? 12 : 24
                y: 24
                width: parent.width - (root.compact ? 24 : 48)
                spacing: 14

                Text {
                    text: qsTr("Device sync (bundled Syncthing)")
                    color: Theme.text
                    font.pixelSize: 20
                    font.weight: Font.Bold
                }
                RowLayout {
                    spacing: 12
                    Text {
                        text: syncManager.statusText
                        color: Theme.textSub
                        font.pixelSize: 13
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                    }
                }
                RowLayout {
                    spacing: 12
                    Text {
                        text: qsTr("Enable bundled Syncthing sync")
                        color: Theme.text
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        Layout.fillWidth: true
                    }
                    ToggleSwitch {
                        checked: syncManager.syncEnabled
                        onToggled: (v) => syncManager.syncEnabled = v
                    }
                }
                Text {
                    text: qsTr("The vault file is replicated to your paired devices — it stays encrypted end-to-end (relays/discovery only help find paths). Pair devices by ID from the sync panel (header pill).")
                    color: Theme.textDim
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Item { Layout.fillHeight: true }
            }
            }

            // ---------- About ----------
            Flickable {
                visible: root.tab === "about"
                anchors.fill: parent
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentHeight: aboutCol.implicitHeight + 48
            ColumnLayout {
                id: aboutCol
                x: root.compact ? 12 : 24
                y: 24
                width: parent.width - (root.compact ? 24 : 48)
                spacing: 12

                RowLayout {
                    spacing: 14
                    ShieldLogo { size: 56 }
                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: "AetherGuard"
                            color: Theme.text
                            font.pixelSize: 24
                            font.weight: Font.ExtraBold
                        }
                        Text {
                            text: qsTr("Version ") + Qt.application.version + qsTr(" · local-first password manager")
                            color: Theme.textSub
                            font.pixelSize: 13
                        }
                    }
                }

                Text {
                    text: qsTr("A complete from-scratch rewrite of the original AetherGuard (Flask/Python) as modern C++ with a Qt 6 QML interface. Windows, Linux and Android builds, no telemetry, no accounts.")
                    color: Theme.textSub
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Security: Argon2id key derivation (64 MiB, tuned per vault) → AES-256-GCM vault encryption; random per-vault key wrapped by your master password; wipeable secure memory; constant-time verification; atomic saves; no secrets in logs.")
                    color: Theme.textSub
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Sync: a bundled, isolated Syncthing instance (own binary, config and ports — never your system Syncthing) replicates only the encrypted vault folder between your paired devices, with global discovery + relays on for seamless pairing anywhere.")
                    color: Theme.textSub
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Text {
                    text: qsTr("Licensed under GPL-3.0. Original project: github.com/thisisarnabdas/AetherGuard (Arnab Das). Cryptography by Botan 3; discovery/relays via the public Syncthing infrastructure.")
                    color: Theme.textDim
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                Item { Layout.fillHeight: true }
            }
            }
        }
    }
    }

    FileDialog {
        id: exportDialog
        title: qsTr("Export vault as CSV — plaintext!")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "csv"
        nameFilters: [qsTr("CSV (*.csv)")]
        onAccepted: {
            if (vaultManager.exportCsv(selectedFile))
                exportConfirm.open();
        }
    }

    ConfirmDialog {
        id: exportConfirm
        titleText: qsTr("Exported — keep it safe")
        bodyText: qsTr("The CSV contains your passwords in plaintext. Encrypt or delete it as soon as you have used it.")
        confirmText: qsTr("Understood")
        danger: false
    }

    Keys.onEscapePressed: close()
}
