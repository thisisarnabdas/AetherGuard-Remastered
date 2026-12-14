import QtQuick

// Five-segment animated strength meter. `score` 0..4 (-1 = hidden/empty).
Item {
    id: root
    property int score: -1
    property string label: ""
    property double entropy: -1

    implicitWidth: 240
    implicitHeight: 26
    visible: score >= 0

    readonly property var segColors: [Theme.danger, Theme.danger, Theme.warning,
                                      Theme.primaryLight, Theme.success]

    Row {
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        spacing: 4
        Repeater {
            model: 5
            Rectangle {
                width: 38
                height: 6
                radius: 3
                color: index <= root.score ? root.segColors[Math.min(root.score, 4)]
                                           : Theme.surfaceHover
                Behavior on color { ColorAnimation { duration: Theme.dur(200) } }
            }
        }
    }

    Text {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: root.label + (root.entropy >= 0 ? " · " + Math.round(root.entropy) + " bits" : "")
        color: root.score >= 0 ? root.segColors[Math.min(root.score, 4)] : Theme.textDim
        font.pixelSize: 11
        font.weight: Font.Medium
    }
}
