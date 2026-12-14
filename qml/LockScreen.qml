import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import "components"

// Unlock / create-vault screen.
Item {
    id: root

    property string mode: "unlock" // "unlock" | "create"
    // Android: new vaults always live in Documents/AetherGuardSync/
    // (defaultVaultPath; needs All Files Access — see the prompt below).
    // Picking an existing vault still works via the SAF picker, which
    // imports a copy into that same folder.
    property string vaultPath: initialVaultPath !== "" ? initialVaultPath
                                   : (vaultManager.isAndroid
                                      ? vaultManager.defaultVaultPath
                                      : vaultManager.lastVaultPath())
    property bool hasRecent: vaultManager.recentVaults().length > 0

    function urlToPath(u) {
        let s = String(u);
        if (s.startsWith("file://localhost/"))
            s = s.slice("file://localhost".length);
        else if (s.startsWith("file:///"))
            s = s.slice("file://".length); // "/C:/..." on Windows, "/home/..." on Linux
        else if (s.startsWith("file://"))
            s = s.slice("file://".length);
        try { s = decodeURIComponent(s); } catch (e) {}
        // Windows drive URLs keep a leading slash: /C:/Users/... -> C:/Users/...
        if (/^\/[A-Za-z]:\//.test(s))
            s = s.slice(1);
        return s;
    }

    function submit() {
        if (vaultManager.busy)
            return;
        if (mode === "unlock") {
            if (vaultPath === "" || passwordField.text === "")
                return;
            vaultManager.openVault(vaultPath, passwordField.text);
            passwordField.text = "";
        } else {
            const dest = vaultManager.isAndroid ? vaultManager.defaultVaultPath
                                                : createPathField.text.trim();
            if (dest === "")
                return;
            if (passwordField.text !== confirmField.text) {
                confirmField.error = true;
                confirmField.errorText = qsTr("Passwords do not match");
                shake.start();
                return;
            }
            vaultManager.createVault(dest, passwordField.text);
        }
    }

    FileDialog {
        id: openDialog
        title: qsTr("Open AetherGuard vault")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("AetherGuard vault (*.agvault)"), qsTr("All files (*)")]
        onAccepted: {
            if (vaultManager.isAndroid) {
                // SAF returns a content:// URI: import a copy into
                // app-private storage and unlock that copy.
                const p = vaultManager.localPathForUrl(selectedFile);
                if (p === "")
                    return; // VaultManager surfaced the error
                root.vaultPath = p;
            } else {
                root.vaultPath = root.urlToPath(selectedFile);
            }
            root.mode = "unlock";
            passwordField.focusInput();
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Create vault file")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "agvault"
        nameFilters: [qsTr("AetherGuard vault (*.agvault)")]
        onAccepted: {
            createPathField.text = root.urlToPath(selectedFile);
        }
    }

    // Card (centred, gently floating in). Wrapped in a Flickable so the
    // form stays reachable on short/phone screens and when the Android
    // soft keyboard shrinks the window (adjustResize).
    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, card.implicitHeight + 48)
        clip: true
        boundsBehavior: Flickable.StopAtBounds

    ColumnLayout {
        id: card
        x: Math.max(0, (parent.width - width) / 2)
        // Centred when it fits (desktop), top-anchored + scrollable on
        // short/phone screens and when the soft keyboard is up.
        y: Math.max(24, (root.height - implicitHeight) / 2)
        width: Math.min(440, root.width - 32)
        spacing: 14
        opacity: 0
        transform: Translate { id: cardTranslate; y: 24 }
        Component.onCompleted: {
            cardIn.start();
        }

        SequentialAnimation {
            id: cardIn
            ParallelAnimation {
                NumberAnimation { target: card; property: "opacity"; to: 1; duration: Theme.dur(420); easing.type: Easing.OutCubic }
                NumberAnimation { target: cardTranslate; property: "y"; to: 0; duration: Theme.dur(480); easing.type: Easing.OutCubic }
            }
        }
        SequentialAnimation {
            id: shake
            NumberAnimation { target: card; property: "x"; to: 10; duration: 40 }
            NumberAnimation { target: card; property: "x"; to: -10; duration: 60 }
            NumberAnimation { target: card; property: "x"; to: 6; duration: 50 }
            NumberAnimation { target: card; property: "x"; to: 0; duration: 40 }
        }

        ShieldLogo {
            Layout.alignment: Qt.AlignHCenter
            size: 84
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: "AetherGuard"
            color: Theme.text
            font.pixelSize: 34
            font.weight: Font.ExtraBold
            font.letterSpacing: 0.5
        }
        Text {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Your passwords, kept only on your devices")
            color: Theme.textSub
            font.pixelSize: 13
        }

        // Mode tabs
        Row {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            Repeater {
                model: [
                    { key: "unlock", label: qsTr("Unlock") },
                    { key: "create", label: qsTr("Create new") }
                ]
                Rectangle {
                    width: tabLabel.implicitWidth + 36
                    height: 34
                    radius: 17
                    color: root.mode === modelData.key ? Theme.primary : Theme.surface2
                    border.width: 1
                    border.color: root.mode === modelData.key ? Theme.primaryLight : Theme.borderSoft
                    Behavior on color { ColorAnimation { duration: Theme.dur(160) } }
                    Text {
                        id: tabLabel
                        anchors.centerIn: parent
                        text: modelData.label
                        color: root.mode === modelData.key ? "#ffffff" : Theme.textSub
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.mode = modelData.key
                    }
                }
            }
        }

        // Unlock mode: vault path row
        RowLayout {
            visible: root.mode === "unlock"
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                Layout.fillWidth: true
                height: 42
                radius: Theme.radiusSm
                color: Theme.surface2
                border.width: 1
                border.color: Theme.borderSoft
                Text {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    verticalAlignment: Text.AlignVCenter
                    text: root.vaultPath !== "" ? root.vaultPath : qsTr("No vault selected")
                    color: root.vaultPath !== "" ? Theme.textSub : Theme.textDim
                    font.pixelSize: 12
                    elide: Text.ElideMiddle
                }
            }
            AppButton {
                label: qsTr("Browse…")
                variant: "ghost"
                compact: true
                enabled: !vaultManager.isAndroid || vaultManager.allFilesAccess
                onClicked: openDialog.open()
            }
        }

        // Android: the vault always lives in Documents/AetherGuardSync/,
        // which needs All Files Access. Prompt until granted (the state
        // refreshes when the app resumes after the Settings screen).
        ColumnLayout {
            visible: vaultManager.isAndroid && !vaultManager.allFilesAccess
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: qsTr("AetherGuard stores its vault in Documents/AetherGuardSync so your own sync tools can reach it. Android requires “All files access” for that — please grant it:")
                color: Theme.warning
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            AppButton {
                label: qsTr("Grant access")
                Layout.fillWidth: true
                onClicked: vaultManager.requestAllFilesAccess()
            }
        }

        // Create mode: destination path (desktop only — Android creates
        // the vault in Documents/AetherGuardSync, see the note below)
        RowLayout {
            visible: root.mode === "create" && !vaultManager.isAndroid
            Layout.fillWidth: true
            spacing: 8
            AppTextField {
                id: createPathField
                Layout.fillWidth: true
                placeholder: qsTr("Path for the new vault file")
                mono: true
            }
            AppButton {
                label: qsTr("Browse…")
                variant: "ghost"
                compact: true
                onClicked: saveDialog.open()
            }
        }
        Text {
            visible: root.mode === "create" && vaultManager.isAndroid
            text: qsTr("The vault will be created in Documents/AetherGuardSync on this device, where your own sync tools can reach it.")
            color: Theme.textDim
            font.pixelSize: 11
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }

        PasswordField {
            id: passwordField
            Layout.fillWidth: true
            label: root.mode === "unlock" ? qsTr("Master password") : qsTr("Create a master password")
            placeholder: qsTr("Master password")
            onAccepted: root.submit()
            onTextChanged: {
                if (root.mode === "create" && text.length > 0) {
                    const s = vaultManager.passwordStrength(text);
                    strengthBar.score = s.score;
                    strengthBar.label = s.label;
                    strengthBar.entropy = s.entropy;
                }
            }
        }

        ColumnLayout {
            visible: root.mode === "create"
            Layout.fillWidth: true
            spacing: 6
            PasswordField {
                id: confirmField
                Layout.fillWidth: true
                label: qsTr("Confirm master password")
                placeholder: qsTr("Repeat it")
                onAccepted: root.submit()
                onTextChanged: { error = false; }
            }
            StrengthBar {
                id: strengthBar
                Layout.fillWidth: true
                score: -1
            }
            Text {
                visible: root.mode === "create"
                text: qsTr("There is no password recovery. Your vault can only be opened with this password.")
                color: Theme.textDim
                font.pixelSize: 11
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }

        Text {
            visible: vaultManager.errorMessage !== ""
            text: vaultManager.errorMessage
            color: Theme.danger
            font.pixelSize: 12
            wrapMode: Text.Wrap
            Layout.fillWidth: true
        }

        AppButton {
            Layout.fillWidth: true
            label: vaultManager.busy ? qsTr("Working…")
                   : (root.mode === "unlock" ? qsTr("Unlock vault") : qsTr("Create vault"))
            enabled: !vaultManager.busy
                   && (!vaultManager.isAndroid || vaultManager.allFilesAccess)
                   && (root.mode === "unlock"
                       ? (root.vaultPath !== "" && passwordField.text !== "")
                       : ((vaultManager.isAndroid || createPathField.text.trim() !== "")
                          && passwordField.text.length >= 8
                          && passwordField.text === confirmField.text))
            onClicked: root.submit()
        }

        Row {
            visible: root.mode === "unlock" && root.hasRecent
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            Text {
                text: qsTr("Recent:")
                color: Theme.textDim
                font.pixelSize: 11
            }
            Repeater {
                model: vaultManager.recentVaults()
                Text {
                    text: modelData.split("/").pop().split("\\").pop()
                    color: Theme.primaryLight
                    font.pixelSize: 11
                    font.underline: true
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.vaultPath = modelData
                    }
                }
            }
        }

        // Busy spinner (rotating arc)
        Item {
            visible: vaultManager.busy
            Layout.alignment: Qt.AlignHCenter
            width: 36; height: 36
            Canvas {
                anchors.fill: parent
                rotation: 0
                onPaint: {
                    const ctx = getContext("2d");
                    ctx.clearRect(0, 0, width, height);
                    ctx.strokeStyle = "#8b7cff";
                    ctx.lineWidth = 4;
                    ctx.lineCap = "round";
                    ctx.beginPath();
                    ctx.arc(width / 2, height / 2, width / 2 - 4, 0, Math.PI * 1.4);
                    ctx.stroke();
                }
                RotationAnimation on rotation {
                    running: vaultManager.busy
                    from: 0; to: 360; duration: 900; loops: Animation.Infinite
                }
            }
            Text {
                x: parent.width
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Deriving key with Argon2id — this takes a moment")
                color: Theme.textDim
                font.pixelSize: 11
                leftPadding: 10
            }
        }
    }
    } // Flickable

    Connections {
        target: vaultManager
        function onErrorMessageChanged() {
            if (vaultManager.errorMessage !== "")
                shake.start();
        }
    }

    Component.onCompleted: {
        if (vaultPath === "")
            mode = "create";
        else if (vaultManager.isAndroid && !vaultManager.fileExists(vaultPath))
            mode = "create"; // first run: no vault in private storage yet
        passwordField.focusInput();
    }
}
