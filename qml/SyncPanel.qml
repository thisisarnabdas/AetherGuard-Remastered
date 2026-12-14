import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "components"

// Right-hand drawer for the built-in sync engine: pairing, discovery
// toggles and paired-device list. Sync runs entirely inside the app
// (no external daemon): LAN beacons, Syncthing global discovery and
// Syncthing relays are used only to find paths between YOUR devices;
// the vault stays encrypted end-to-end.
Drawer {
    id: root

    edge: Qt.RightEdge
    modal: true
    interactive: false
    // Full-width drawer on phones (the pairing UI must scroll there).
    width: Math.min(420, parent ? parent.width * 0.94 : 420)
    padding: 22

    background: Rectangle {
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
    }

    contentItem: Flickable {
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: drawerCol.implicitHeight + 8
        contentWidth: width

    ColumnLayout {
        id: drawerCol
        width: parent.width
        spacing: 14

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                text: qsTr("Device sync")
                color: Theme.text
                font.pixelSize: 20
                font.weight: Font.Bold
                Layout.fillWidth: true
            }
            AppButton {
                label: "×"
                variant: "ghost"; compact: true
                onClicked: root.close()
            }
        }

        // Status card
        Rectangle {
            Layout.fillWidth: true
            height: statusCol.implicitHeight + 24
            radius: Theme.radius
            color: Theme.surface2
            border.width: 1
            border.color: Theme.borderSoft

            ColumnLayout {
                id: statusCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    Rectangle {
                        width: 10; height: 10; radius: 5
                        color: syncManager.running ? Theme.success : Theme.danger
                        Behavior on color { ColorAnimation { duration: Theme.dur(200) } }
                    }
                    Text {
                        text: syncManager.statusText
                        color: Theme.text
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        text: qsTr("Sync engine")
                        color: Theme.textSub
                        font.pixelSize: 12
                        Layout.fillWidth: true
                    }
                    ToggleSwitch {
                        checked: syncManager.syncEnabled
                        onToggled: (v) => syncManager.syncEnabled = v
                    }
                    AppButton {
                        label: qsTr("Reconnect")
                        variant: "ghost"; compact: true
                        enabled: syncManager.running
                        onClicked: syncManager.connectNow()
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    ColumnLayout {
                        spacing: 0
                        Layout.fillWidth: true
                        Text {
                            text: qsTr("Internet discovery + relays")
                            color: Theme.textSub
                            font.pixelSize: 12
                        }
                        Text {
                            text: qsTr("Finds your devices anywhere (Syncthing public infrastructure). Relays only ever carry ciphertext.")
                            color: Theme.textDim
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                            Layout.fillWidth: true
                        }
                    }
                    ToggleSwitch {
                        checked: syncManager.internetDiscovery
                        onToggled: (v) => syncManager.internetDiscovery = v
                    }
                }
            }
        }

        // This device
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Text {
                    text: qsTr("This device")
                    color: Theme.textSub
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    Layout.fillWidth: true
                }
                AppButton {
                    label: qsTr("Copy ID")
                    variant: "ghost"; compact: true
                    enabled: syncManager.deviceId !== ""
                    onClicked: syncManager.copyDeviceId()
                }
            }
            Rectangle {
                Layout.fillWidth: true
                height: 40
                radius: Theme.radiusSm
                color: Theme.surface2
                border.width: 1
                border.color: Theme.borderSoft
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 12; anchors.rightMargin: 12
                    verticalAlignment: Text.AlignVCenter
                    text: syncManager.deviceId !== "" ? syncManager.deviceId
                          : qsTr("— generating identity… —")
                    color: Theme.text
                    font.pixelSize: 11
                    font.family: "monospace"
                    elide: Text.ElideRight
                }
            }
            AppTextField {
                id: deviceNameField
                Layout.fillWidth: true
                label: qsTr("Device name (shown to your other devices)")
                text: syncManager.deviceName
                onAccepted: syncManager.deviceName = text
                onEditingFinished: syncManager.deviceName = text
            }
            Text {
                text: qsTr("Vault file: ") + (syncManager.vaultPath || qsTr("(open a vault first)"))
                color: Theme.textDim
                font.pixelSize: 11
                elide: Text.ElideMiddle
                Layout.fillWidth: true
            }
            Text {
                visible: syncManager.vaultPath !== ""
                text: qsTr("Listening: ") + syncManager.listenAddress
                color: Theme.textDim
                font.pixelSize: 11
                font.family: "monospace"
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: Theme.borderSoft }

        // Add device
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("Add a device")
                color: Theme.textSub
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            AppTextField {
                id: deviceIdField
                Layout.fillWidth: true
                placeholder: qsTr("Other device's ID (XXXXXXX-XXXXXXX-…)")
                mono: true
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                AppTextField {
                    id: deviceNameAddField
                    Layout.fillWidth: true
                    placeholder: qsTr("Name (optional)")
                }
                AppButton {
                    label: qsTr("Add")
                    enabled: deviceIdField.text.trim() !== ""
                    onClicked: {
                        syncManager.addDevice(deviceIdField.text.trim(), deviceNameAddField.text.trim());
                        deviceIdField.text = "";
                        deviceNameAddField.text = "";
                    }
                }
            }
            Text {
                text: qsTr("On the other device: open this panel, copy its ID, then add it there too. Discovery (LAN, internet and relays) finds the path automatically — no port forwarding, no manual addresses.")
                color: Theme.textDim
                font.pixelSize: 11
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }

        // Devices
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("Paired devices")
                color: Theme.textSub
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Text {
                visible: syncManager.devices.length === 0
                text: qsTr("None yet — add your other device above.")
                color: Theme.textDim
                font.pixelSize: 12
            }
            Repeater {
                model: syncManager.devices
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    height: 48
                    radius: Theme.radiusSm
                    color: Theme.surface2
                    border.width: 1
                    border.color: Theme.borderSoft
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12; anchors.rightMargin: 8
                        spacing: 8
                        Rectangle {
                            width: 8; height: 8; radius: 4
                            color: modelData.connected ? Theme.success : Theme.textDim
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                text: modelData.name
                                color: Theme.text
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: modelData.deviceId + (modelData.via !== "" ? " · via " + modelData.via : "")
                                color: Theme.textDim
                                font.pixelSize: 10
                                font.family: "monospace"
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                        AppButton {
                            label: qsTr("Remove")
                            variant: "ghost"; compact: true; danger: true
                            onClicked: syncManager.removeDevice(modelData.deviceId)
                        }
                    }
                }
            }
        }

        Item { Layout.fillHeight: true }

        Text {
            text: qsTr("How it works: sync runs built into AetherGuard — no separate program. It finds your devices over your network, the internet (Syncthing's public discovery servers) or encrypted relays, and only ever transfers your encrypted vault file. Relays and discovery servers see only ciphertext and your Device ID.")
            color: Theme.textDim
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
    } // Flickable
}
