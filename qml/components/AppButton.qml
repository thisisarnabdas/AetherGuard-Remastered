import QtQuick

// Hand-rolled button: gradient primary, ghost and danger variants,
// hover lift + press squash, keyboard focusable.
Item {
    id: root

    property string label: ""
    // "primary" | "ghost" | "subtle" | "danger"
    property string variant: "primary"
    property bool danger: false
    property bool compact: false
    property bool fillWidth: false
    signal clicked()

    implicitWidth: Math.max(labelText.implicitWidth + 36, compact ? 72 : 96)
    implicitHeight: compact ? Theme.touchHeightCompact : Theme.touchHeight
    opacity: enabled ? 1.0 : 0.45

    readonly property color bgFrom: danger ? Theme.dangerDark
                                : variant === "primary" ? Theme.primaryLight
                                : variant === "ghost" ? "transparent"
                                : Theme.surface2
    readonly property color bgTo: danger ? "#be123c"
                                  : variant === "primary" ? Theme.primary
                                  : variant === "ghost" ? "transparent"
                                  : Theme.surfaceHover
    readonly property color borderCol: danger ? Theme.danger
                                       : variant === "ghost" ? Theme.border
                                       : variant === "primary" ? "transparent"
                                       : Theme.border
    readonly property color fg: (variant === "primary" || danger
                                 ? "#ffffff"
                                 : (hoverArea.containsMouse ? Theme.text : Theme.textSub))

    Item {
        anchors.fill: parent
        scale: hoverArea.pressed ? 0.97 : (hoverArea.containsMouse && root.enabled ? 1.015 : 1.0)
        Behavior on scale { NumberAnimation { duration: Theme.dur(120); easing.type: Easing.OutCubic } }

        Rectangle {
            id: bgRect
            anchors.fill: parent
            radius: height / 2
            border.width: (variant === "ghost" || variant !== "primary" && !danger) ? 1 : 0
            border.color: root.borderCol
            gradient: Gradient {
                GradientStop { position: 0.0; color: root.bgFrom }
                GradientStop { position: 1.0; color: root.bgTo }
            }
            opacity: variant === "ghost" ? (hoverArea.containsMouse ? 0.55 : 0.25) : 1.0
        }
        // (no sheen overlay — it banded visibly across the gradient)
        Text {
            id: labelText
            anchors.centerIn: parent
            text: root.label
            color: root.fg
            font.pixelSize: root.compact ? 12 : 13
            font.weight: Font.DemiBold
        }
        Rectangle {
            visible: root.activeFocus
            anchors.fill: parent
            radius: height / 2
            color: "transparent"
            border.width: 2
            border.color: Theme.accent
            opacity: 0.7
        }
    }

    MouseArea {
        id: hoverArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: root.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        enabled: root.enabled
        onClicked: root.clicked()
    }
    Component.onCompleted: root.focus = false

    Keys.onReturnPressed: if (enabled) clicked()
    Keys.onEnterPressed: if (enabled) clicked()
    Keys.onSpacePressed: if (enabled) clicked()
}
