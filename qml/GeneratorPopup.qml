import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "components"

// Secure password generator (all randomness comes from the OS CSPRNG
// via the C++ backend — never Math.random()).
Popup {
    id: root

    property bool forEntry: false
    property string generated: ""
    signal picked(string password)

    function regenerate() {
        generated = vaultManager.generatePassword(
            lengthValue, upChecked, lowChecked, numChecked, symChecked, ambChecked);
        if (generated === "")
            generated = "";
        const s = generated !== "" ? vaultManager.passwordStrength(generated) : null;
        strength.score = s ? s.score : -1;
        strength.label = s ? s.label : "";
        strength.entropy = s ? s.entropy : -1;
    }

    property int lengthValue: 20
    property bool upChecked: true
    property bool lowChecked: true
    property bool numChecked: true
    property bool symChecked: true
    property bool ambChecked: false

    modal: true
    focus: true
    width: Math.min(460, parent ? parent.width * 0.94 : 460)
    height: implicitHeight
    anchors.centerIn: parent
    padding: 22
    onOpened: regenerate()

    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
    }

    contentItem: ColumnLayout {
        spacing: 14

        Text {
            text: qsTr("Password generator")
            color: Theme.text
            font.pixelSize: 18
            font.weight: Font.DemiBold
        }

        AppTextField {
            id: outField
            Layout.fillWidth: true
            mono: true
            readOnly: true
            text: root.generated
        }

        StrengthBar {
            id: strength
            Layout.fillWidth: true
            score: -1
        }

        // Length slider (hand-rolled for theme consistency)
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 6
            Row {
                spacing: 6
                Text {
                    text: qsTr("Length")
                    color: Theme.textSub
                    font.pixelSize: 12
                }
                Text {
                    text: root.lengthValue
                    color: Theme.primaryLight
                    font.pixelSize: 12
                    font.weight: Font.Bold
                }
            }
            Rectangle {
                id: sliderTrack
                Layout.fillWidth: true
                height: 28
                color: "transparent"

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    height: 6
                    radius: 3
                    color: Theme.surfaceHover
                    Rectangle {
                        height: parent.height
                        radius: 3
                        width: parent.width * ((root.lengthValue - 4) / (128 - 4))
                        color: Theme.primary
                    }
                }
                Rectangle {
                    id: sliderHandle
                    width: 20; height: 20
                    radius: 10
                    anchors.verticalCenter: parent.verticalCenter
                    x: parent.width * ((root.lengthValue - 4) / (128 - 4)) - width / 2
                    color: "#ffffff"
                    border.width: 2
                    border.color: Theme.primary
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        drag.target: parent
                        drag.axis: Drag.XAxis
                        drag.minimumX: -10
                        drag.maximumX: sliderTrack.width - 10
                        onPositionChanged: {
                            const frac = Math.max(0, Math.min(1, (sliderHandle.x + 10) / sliderTrack.width));
                            const v = Math.round(4 + frac * 124);
                            if (v !== root.lengthValue)
                                root.lengthValue = v;
                        }
                    }
                }
            }
        }

        // Character classes
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            GridLayout {
                columns: 2
                Layout.fillWidth: true
                rowSpacing: 0
                columnSpacing: 18

                component CheckRow: Row {
                    property bool checked: true
                    property string caption: ""
                    signal toggled(bool value)
                    spacing: 10
                    Rectangle {
                        width: 22; height: 22
                        radius: 6
                        anchors.verticalCenter: parent.verticalCenter
                        color: parent.checked ? Theme.primary : Theme.surface2
                        border.width: 1
                        border.color: parent.checked ? Theme.primaryLight : Theme.border
                        Text {
                            anchors.centerIn: parent
                            visible: parent.parent.checked
                            text: "✓"
                            color: "#ffffff"
                            font.pixelSize: 13
                            font.weight: Font.Bold
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                parent.parent.checked = !parent.parent.checked;
                                parent.parent.toggled(parent.parent.checked);
                            }
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: parent.caption
                        color: Theme.textSub
                        font.pixelSize: 13
                    }
                }

                CheckRow {
                    caption: qsTr("Uppercase (A–Z)")
                    checked: root.upChecked
                    onToggled: (v) => { root.upChecked = v; root.regenerate(); }
                }
                CheckRow {
                    caption: qsTr("Lowercase (a–z)")
                    checked: root.lowChecked
                    onToggled: (v) => { root.lowChecked = v; root.regenerate(); }
                }
                CheckRow {
                    caption: qsTr("Numbers (0–9)")
                    checked: root.numChecked
                    onToggled: (v) => { root.numChecked = v; root.regenerate(); }
                }
                CheckRow {
                    caption: qsTr("Symbols (!@#$)")
                    checked: root.symChecked
                    onToggled: (v) => { root.symChecked = v; root.regenerate(); }
                }
                CheckRow {
                    caption: qsTr("Exclude ambiguous (0 O 1 l I)")
                    checked: root.ambChecked
                    onToggled: (v) => { root.ambChecked = v; root.regenerate(); }
                }
            }
        }

        Text {
            visible: vaultManager.errorMessage !== "" && root.generated === ""
            text: vaultManager.errorMessage
            color: Theme.warning
            font.pixelSize: 12
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }

        Row {
            spacing: 10
            Layout.alignment: Qt.AlignRight
            AppButton {
                label: qsTr("Regenerate")
                variant: "ghost"
                onClicked: root.regenerate()
            }
            AppButton {
                label: qsTr("Copy")
                variant: "ghost"
                enabled: root.generated !== ""
                onClicked: vaultManager.copyText(root.generated)
            }
            AppButton {
                visible: root.forEntry
                label: qsTr("Use password")
                enabled: root.generated !== ""
                onClicked: {
                    root.picked(root.generated);
                    root.close();
                }
            }
            AppButton {
                label: qsTr("Close")
                variant: "ghost"
                onClicked: root.close()
            }
        }
    }

    onLengthValueChanged: regenerate()
    Keys.onEscapePressed: close()
}
