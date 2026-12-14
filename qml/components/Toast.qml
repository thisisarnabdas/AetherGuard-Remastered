import QtQuick

// Bottom-centre transient message with slide/fade animation.
Item {
    id: root
    property string text: ""
    signal shown(string message)

    implicitWidth: pill.width
    implicitHeight: pill.height

    function show(message) {
        text = message;
        root.shown(message);
        pill.visible = true;
        anim.restart();
        hideTimer.restart();
    }

    Rectangle {
        id: pill
        visible: false
        anchors.horizontalCenter: parent.horizontalCenter
        // Clamp to the window so long messages wrap on narrow screens.
        width: Math.min(label.implicitWidth + 36,
                        (root.parent ? root.parent.width : 360) - 32)
        height: label.implicitHeight + 24
        radius: 20
        color: Theme.surfaceHover
        border.width: 1
        border.color: Theme.border
        opacity: 0

        Text {
            id: label
            anchors.centerIn: parent
            width: pill.width - 36
            text: root.text
            color: Theme.text
            font.pixelSize: 13
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
        }
    }

    SequentialAnimation {
        id: anim
        NumberAnimation {
            target: pill; property: "y"; from: 16; to: 0
            duration: Theme.dur(220); easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: pill; property: "opacity"; from: 0; to: 1
            duration: Theme.dur(180)
        }
    }

    Timer {
        id: hideTimer
        interval: 2600
        onTriggered: {
            hideAnim.start();
        }
    }

    NumberAnimation {
        id: hideAnim
        target: pill; property: "opacity"; to: 0
        duration: Theme.dur(220)
        onStopped: pill.visible = false
    }
}
