import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "components"

// Right-hand drawer managing the bundled Syncthing service and devices.
Drawer {
    id: root

    edge: Qt.RightEdge
    modal: true
    interactive: false
    width: 420
    padding: 22

    background: Rectangle {
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
    }

    contentItem: ColumnLayout {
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
                        color: syncthingManager.running ? Theme.success : Theme.danger
                        Behavior on color { ColorAnimation { duration: Theme.dur(200) } }
                    }
                    Text {
                        text: syncthingManager.statusText
                        color: Theme.text
                        font.pixelSize: 13
                        font.weight: Font.Medium
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                    }
                }

                Text {
                    visible: syncthingManager.syncthingVersion !== ""
                    text: qsTr("Bundled Syncthing: ") + syncthingManager.syncthingVersion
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
                        checked: syncthingManager.syncEnabled
                        onToggled: (v) => syncthingManager.syncEnabled = v
                    }
                    AppButton {
                        label: syncthingManager.running ? qsTr("Stop") : qsTr("Start")
                        variant: "ghost"; compact: true
                        enabled: syncthingManager.available && !syncthingManager.busy
                        onClicked: syncthingManager.running ? syncthingManager.stopService()
                                                            : syncthingManager.startService()
                    }
                    AppButton {
                        label: qsTr("Rescan")
                        variant: "ghost"; compact: true
                        enabled: syncthingManager.running
                        onClicked: syncthingManager.scanNow()
                    }
                }

                Text {
                    visible: !syncthingManager.available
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
                    enabled: syncthingManager.deviceId !== ""
                    onClicked: syncthingManager.copyDeviceId()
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
                    text: syncthingManager.deviceId !== "" ? syncthingManager.deviceId
                          : qsTr("— start the service to get your device ID —")
                    color: Theme.text
                    font.pixelSize: 11
                    font.family: "monospace"
                    elide: Text.ElideRight
                }
            }
            Text {
                text: qsTr("Shared folder: ") + (syncthingManager.folderPath || qsTr("(open a vault first)"))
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
                    enabled: syncthingManager.running && deviceIdField.text.trim() !== ""
                    onClicked: {
                        syncthingManager.addDevice(deviceIdField.text.trim(), deviceNameField.text.trim());
                        deviceIdField.text = "";
                        deviceNameField.text = "";
                    }
                }
            }
            Text {
                text: qsTr("On the other device: open this panel, copy its ID, then add it there too. Both sides sharing the same vault folder is what starts the sync.")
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
                visible: syncthingManager.devices.length === 0
                text: qsTr("None yet — add your other device above.")
                color: Theme.textDim
                font.pixelSize: 12
            }
            Repeater {
                model: syncthingManager.devices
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
                            onClicked: syncthingManager.removeDevice(modelData.deviceId)
                        }
                    }
                }
            }
        }

        // Pending folders
        ColumnLayout {
            visible: syncthingManager.pendingFolders.length > 0
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("Shared with you")
                color: Theme.textSub
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Repeater {
                model: syncthingManager.pendingFolders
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
                            onClicked: syncthingManager.acceptPendingFolder(modelData.folderId, modelData.deviceId)
                        }
                    }
                }
            }
        }

        Item { Layout.fillHeight: true }

        Text {
            text: qsTr("Privacy: global discovery, relays, NAT traversal and crash reporting are disabled. Syncthing only ever sees your encrypted vault file, and only devices you pair can receive it.")
            color: Theme.textDim
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }
    }

    onOpened: syncthingManager.refreshDevices()
}
