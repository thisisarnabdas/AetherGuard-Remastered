import QtQuick
import QtQuick.Controls.Basic

// Modal confirmation popup (used for destructive actions/exports).
Popup {
    id: root
    property string titleText: ""
    property string bodyText: ""
    property string confirmText: qsTr("Delete")
    property bool danger: true
    signal confirmed()

    modal: true
    focus: true
    width: Math.min(420, parent ? parent.width * 0.92 : 420)
    height: implicitHeight
    anchors.centerIn: parent
    padding: 24

    background: Rectangle {
        radius: Theme.radius
        color: Theme.surface
        border.width: 1
        border.color: Theme.border
    }

    contentItem: Column {
        spacing: 14

        Text {
            width: parent.width
            text: root.titleText
            color: Theme.text
            font.pixelSize: 18
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Text {
            width: parent.width
            visible: root.bodyText !== ""
            text: root.bodyText
            color: Theme.textSub
            font.pixelSize: 13
            wrapMode: Text.Wrap
        }
        Row {
            anchors.right: parent.right
            spacing: 10
            AppButton {
                label: qsTr("Cancel")
                variant: "ghost"
                onClicked: root.close()
            }
            AppButton {
                label: root.confirmText
                danger: root.danger
                onClicked: {
                    root.close();
                    root.confirmed();
                }
            }
        }
    }

    onOpened: {
        // Focus the cancel button for safe keyboard handling.
        forceActiveFocus();
    }
    Keys.onEscapePressed: close()
}
