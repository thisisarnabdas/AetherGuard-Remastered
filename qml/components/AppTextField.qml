import QtQuick

// Labelled text field with animated focus ring; secret mode adds a
// Show/Hide toggle. `text` is aliased to the inner TextInput.
Item {
    id: root

    property string label: ""
    property string placeholder: ""
    property alias text: input.text
    property bool secret: false
    property bool readOnly: false
    property bool error: false
    property string errorText: ""
    property int echo: secret && !showSecret ? TextInput.Password : TextInput.Normal
    property bool showSecret: false
    property bool mono: false
    signal accepted()
    signal editingFinished()

    implicitWidth: 280
    implicitHeight: labelText.text !== "" ? Theme.touchHeight + 20 : Theme.touchHeight

    function focusInput() { input.forceActiveFocus(); }

    Column {
        anchors.fill: parent
        spacing: 6

        Text {
            id: labelText
            visible: root.label !== ""
            text: root.label
            color: Theme.textSub
            font.pixelSize: 12
            font.weight: Font.Medium
        }

        Rectangle {
            width: parent.width
            height: Theme.touchHeight
            radius: Theme.radiusSm
            color: Theme.surface2
            border.width: root.error ? 2 : (input.activeFocus ? 2 : 1)
            border.color: root.error ? Theme.danger
                          : (input.activeFocus ? Theme.primary : Theme.borderSoft)
            Behavior on border.color { ColorAnimation { duration: Theme.dur(150) } }

            Row {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 8
                spacing: 6

                TextInput {
                    id: input
                    width: parent.width - (root.secret ? 58 : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    height: parent.height
                    verticalAlignment: TextInput.AlignVCenter
                    color: Theme.text
                    font.pixelSize: 13
                    font.family: root.mono ? "monospace" : Theme.fontFamily
                    echoMode: root.echo
                    readOnly: root.readOnly
                    selectByMouse: true
                    clip: true
                    onAccepted: root.accepted()
                    onEditingFinished: root.editingFinished()

                    Text {
                        visible: input.text === "" && !input.activeFocus
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.placeholder
                        color: Theme.textDim
                        font: input.font
                        elide: Text.ElideRight
                        width: parent.width
                    }
                }

                Text {
                    visible: root.secret
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.showSecret ? qsTr("Hide") : qsTr("Show")
                    color: Theme.primaryLight
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    MouseArea {
                        anchors.fill: parent
                        anchors.margins: -8
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.showSecret = !root.showSecret
                    }
                }
            }
        }

        Text {
            visible: root.error && root.errorText !== ""
            text: root.errorText
            color: Theme.danger
            font.pixelSize: 11
        }
    }
    Component.onCompleted: root._syncHeight()
    function _syncHeight() {}
}
