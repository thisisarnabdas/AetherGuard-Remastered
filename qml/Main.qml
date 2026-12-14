import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes
import "components"

// AetherGuard application window: animated ambient background, lock ⇄
// vault screen transitions, global shortcuts, toast notifications.
ApplicationWindow {
    id: window
    visible: true
    width: 1280
    height: 800
    // Android/iOS run fullscreen in one activity: no desktop minimums
    // (they would make the window unusable on a phone). The QML layout
    // itself switches to a single-pane touch layout when narrow.
    minimumWidth: Theme.isTouchPlatform ? 0 : 980
    minimumHeight: Theme.isTouchPlatform ? 0 : 620
    title: qsTr("AetherGuard")
    color: Theme.bg

    // Keep the (locked) app in the tray instead of quitting, when enabled.
    onClosing: (close) => {
        if (trayAvailable && vaultManager.minimizeToTray) {
            close.accepted = false;
            window.hide();
        }
    }

    Binding {
        target: Theme
        property: "animations"
        value: vaultManager.animationsEnabled
    }

    // Ambient background: deep gradient + slowly drifting colour orbs.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.bgTop }
            GradientStop { position: 0.55; color: Theme.bg }
            GradientStop { position: 1.0; color: "#0a0a13" }
        }
    }
    Item {
        anchors.fill: parent
        clip: true
        Shape {
            id: orb1
            width: 560; height: 560
            x: parent.width * 0.68; y: -200
            opacity: 0.20
            ShapePath {
                strokeWidth: 0
                fillGradient: RadialGradient {
                    centerX: 280; centerY: 280; centerRadius: 280
                    GradientStop { position: 0.0; color: Theme.primary }
                    GradientStop { position: 1.0; color: "transparent" }
                }
                startX: 280; startY: 0
                PathArc { x: 280; y: 560; radiusX: 280; radiusY: 280 }
                PathArc { x: 280; y: 0; radiusX: 280; radiusY: 280 }
            }
            SequentialAnimation on x {
                running: Theme.animations
                loops: Animation.Infinite
                NumberAnimation { to: window.width * 0.62; duration: 14000; easing.type: Easing.InOutSine }
                NumberAnimation { to: window.width * 0.72; duration: 14000; easing.type: Easing.InOutSine }
            }
            SequentialAnimation on y {
                running: Theme.animations
                loops: Animation.Infinite
                NumberAnimation { to: -90; duration: 17000; easing.type: Easing.InOutSine }
                NumberAnimation { to: -180; duration: 17000; easing.type: Easing.InOutSine }
            }
        }
        Shape {
            id: orb2
            width: 500; height: 500
            x: -160; y: parent.height * 0.60
            opacity: 0.14
            ShapePath {
                strokeWidth: 0
                fillGradient: RadialGradient {
                    centerX: 250; centerY: 250; centerRadius: 250
                    GradientStop { position: 0.0; color: Theme.accent }
                    GradientStop { position: 1.0; color: "transparent" }
                }
                startX: 250; startY: 0
                PathArc { x: 250; y: 500; radiusX: 250; radiusY: 250 }
                PathArc { x: 250; y: 0; radiusX: 250; radiusY: 250 }
            }
            SequentialAnimation on y {
                running: Theme.animations
                loops: Animation.Infinite
                NumberAnimation { to: window.height * 0.52; duration: 19000; easing.type: Easing.InOutSine }
                NumberAnimation { to: window.height * 0.62; duration: 19000; easing.type: Easing.InOutSine }
            }
        }
    }

    StackView {
        id: stack
        anchors.fill: parent
        initialItem: lockComponent

        pushEnter: Transition {
            PropertyAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.dur(260); easing.type: Easing.OutCubic }
            PropertyAnimation { property: "scale"; from: 0.985; to: 1.0; duration: Theme.dur(260); easing.type: Easing.OutCubic }
        }
        pushExit: Transition {
            PropertyAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.dur(180) }
        }
        popEnter: pushEnter
        popExit: pushExit
    }

    Component {
        id: lockComponent
        LockScreen {}
    }
    Component {
        id: vaultComponent
        VaultView {
            onToastRequested: (msg) => toast.show(msg)
        }
    }

    Toast {
        id: toast
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        anchors.horizontalCenter: parent.horizontalCenter
        width: implicitWidth
        height: implicitHeight
        z: 100
    }

    Connections {
        target: vaultManager
        function onUnlockedChanged() {
            if (vaultManager.unlocked) {
                stack.replace(vaultComponent);
            } else {
                stack.replace(lockComponent);
                toast.show(qsTr("Vault locked"));
            }
        }
        function onStatusMessageChanged() {
            if (vaultManager.statusMessage !== "")
                toast.show(vaultManager.statusMessage);
        }
        function onVaultFileChangedExternally() {
            toast.show(qsTr("Vault changed on another device — see the banner to reload"));
        }
    }

    Shortcut {
        sequences: ["Ctrl+L"]
        enabled: vaultManager.unlocked
        onActivated: vaultManager.lock()
    }
}
