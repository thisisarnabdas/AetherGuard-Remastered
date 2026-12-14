import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "components"

// Right-hand drawer managing the bundled, isolated Syncthing service
// and its paired devices (context object: syncManager → SyncthingManager).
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

                Text {
                    visible: syncManager.syncthingVersion !== ""
                    text: qsTr("Bundled Syncthing: ") + syncManager.syncthingVersion
                    color: Theme.textDim
                    font.pixelSize: 11
                    font.family: "monospace"
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        text: qsTr("Service")
                        color: Theme.textSub
                        font.pixelSize: 12
                        Layout.fillWidth: true
                    }
                    ToggleSwitch {
                        checked: syncManager.syncEnabled
                        onToggled: (v) => syncManager.syncEnabled = v
                    }
                    AppButton {
                        label: syncManager.running ? qsTr("Stop") : qsTr("Start")
                        variant: "ghost"; compact: true
                        enabled: syncManager.available && !syncManager.busy
                        onClicked: syncManager.running ? syncManager.stopService()
                                                            : syncManager.startService()
                    }
                    AppButton {
                        label: qsTr("Rescan")
                        variant: "ghost"; compact: true
                        enabled: syncManager.running
                        onClicked: syncManager.scanNow()
                    }
                }

                Text {
                    visible: !syncManager.available
                    text: qsTr("No bundled Syncthing binary was found next to the app. The vault still works fully offline.")
                    color: Theme.warning
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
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
                          : qsTr("— start the service to get your device ID —")
                    color: Theme.text
                    font.pixelSize: 11
                    font.family: "monospace"
                    elide: Text.ElideRight
                }
            }
            Text {
                text: qsTr("Shared folder: ") + (syncManager.folderPath || qsTr("(open a vault first)"))
                color: Theme.textDim
                font.pixelSize: 11
                elide: Text.ElideMiddle
                Layout.fillWidth: true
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
                    id: deviceNameField
                    Layout.fillWidth: true
                    placeholder: qsTr("Name (optional)")
                }
                AppButton {
                    label: qsTr("Add")
                    enabled: syncManager.running && deviceIdField.text.trim() !== ""
                    onClicked: {
                        syncManager.addDevice(deviceIdField.text.trim(), deviceNameField.text.trim());
                        deviceIdField.text = "";
                        deviceNameField.text = "";
                    }
                }
            }
            Text {
                text: qsTr("On the other device: open this panel, copy its ID, then add it there too. Once both sides have paired, the vault folder is shared and accepted automatically — sync starts on its own, on your network or anywhere.")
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
                    height: 44
                    radius: Theme.radiusSm
                    color: Theme.surface2
                    border.width: 1
                    border.color: Theme.borderSoft
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12; anchors.rightMargin: 8
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                text: (modelData.name || modelData.deviceId) + (modelData.isSelf ? qsTr("  (this device)") : "")
                                color: Theme.text
                                font.pixelSize: 13
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                            Text {
                                text: modelData.deviceId
                                color: Theme.textDim
                                font.pixelSize: 10
                                font.family: "monospace"
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                            }
                        }
                        AppButton {
                            visible: !modelData.isSelf
                            label: qsTr("Remove")
                            variant: "ghost"; compact: true; danger: true
                            onClicked: syncManager.removeDevice(modelData.deviceId)
                        }
                    }
                }
            }
        }

        // Pending folders
        ColumnLayout {
            visible: syncManager.pendingFolders.length > 0
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("Shared with you")
                color: Theme.textSub
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Repeater {
                model: syncManager.pendingFolders
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    height: 48
                    radius: Theme.radiusSm
                    color: Theme.surface2
                    border.width: 1
                    border.color: Theme.warning
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12; anchors.rightMargin: 8
                        spacing: 8
                        Text {
                            text: modelData.folderLabel || modelData.folderId
                            color: Theme.text
                            font.pixelSize: 13
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                        }
                        AppButton {
                            label: qsTr("Accept")
                            compact: true
                            onClicked: syncManager.acceptPendingFolder(modelData.folderId, modelData.deviceId)
                        }
                    }
                }
            }
        }

        Item { Layout.fillHeight: true }

        Text {
            text: qsTr("How it works: a bundled, isolated Syncthing instance (own config, keys and ports — your system Syncthing, if any, is untouched) replicates only your encrypted vault file. Global discovery and relays are on so paired devices find each other anywhere; they see only device IDs and ciphertext.")
            color: Theme.textDim
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }
    } // Flickable

    onOpened: syncManager.refreshDevices()
}
