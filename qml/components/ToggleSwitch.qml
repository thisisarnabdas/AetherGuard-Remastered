import QtQuick

// Animated on/off switch.
Item {
    id: root
    property bool checked: false
    signal toggled(bool value)

    implicitWidth: 48
    implicitHeight: Theme.touchHeightCompact - 8

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? Theme.primary : Theme.surfaceHover
        border.width: 1
        border.color: root.checked ? Theme.primaryLight : Theme.border
        Behavior on color { ColorAnimation { duration: Theme.dur(160) } }

        Rectangle {
            width: 22; height: 22
            radius: 11
            anchors.verticalCenter: parent.verticalCenter
            x: root.checked ? parent.width - width - 3 : 3
            color: "#ffffff"
            Behavior on x { NumberAnimation { duration: Theme.dur(180); easing.type: Easing.OutCubic } }
        }
    }

    MouseArea {
        anchors.fill: parent
        anchors.margins: Theme.isTouchPlatform ? -10 : 0
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            root.checked = !root.checked;
            root.toggled(root.checked);
        }
    }
}
