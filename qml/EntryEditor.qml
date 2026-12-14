import QtQuick
import QtQuick.Layouts
import "components"

// Create/edit form for one entry. Saved entries are written (encrypted)
// on every change by VaultManager; this form is transactional: nothing
// is stored until Save.
Item {
    id: root

    property string entryId: "" // "" = new entry
    property bool isNew: entryId === ""
    property string initialGroupId: ""
    property string formError: ""

    signal saved(string id)
    signal cancelled()

    function load() {
        formError = "";
        if (isNew) {
            titleField.text = "";
            usernameField.text = "";
            passwordEntryField.text = "";
            urlField.text = "";
            notesField.text = "";
            totpField.text = "";
            tagsField.text = "";
            expiryField.text = "";
            favToggle.checked = false;
            selectedGroupId = initialGroupId;
        } else {
            const d = vaultManager.entryData(entryId, true);
            titleField.text = d.title || "";
            usernameField.text = d.username || "";
            passwordEntryField.text = d.password || "";
            urlField.text = d.url || "";
            notesField.text = d.notes || "";
            totpField.text = d.totpSecret || "";
            tagsField.text = (d.tags || []).join(", ");
            expiryField.text = d.expiresAt || "";
            favToggle.checked = d.favorite === true;
            selectedGroupId = d.groupId || "";
        }
        updateStrength();
    }

    function updateStrength() {
        if (passwordEntryField.text === "") {
            strengthBar.score = -1;
            return;
        }
        const s = vaultManager.passwordStrength(passwordEntryField.text);
        strengthBar.score = s.score;
        strengthBar.label = s.label;
        strengthBar.entropy = s.entropy;
    }

    function save() {
        if (titleField.text.trim() === "" && usernameField.text.trim() === "") {
            formError = qsTr("Give the entry a title or a username.");
            return;
        }
        const fields = {
            title: titleField.text,
            username: usernameField.text,
            password: passwordEntryField.text,
            url: urlField.text,
            notes: notesField.text,
            totpSecret: totpField.text,
            groupId: selectedGroupId,
            tags: tagsField.text,
            favorite: favToggle.checked,
            expiresAt: expiryField.text.trim()
        };
        let id = entryId;
        if (isNew)
            id = vaultManager.addEntry(fields);
        else
            vaultManager.updateEntry(entryId, fields);
        saved(id);
    }

    onEntryIdChanged: load()
    Component.onCompleted: load()
    // Reload stored values every time the editor is shown (fresh group
    // filter applied for new entries; cancelled edits discarded).
    onVisibleChanged: if (visible) load()

    property string selectedGroupId: ""

    GeneratorPopup {
        id: generator
        forEntry: true
        onPicked: (pw) => { passwordEntryField.text = pw; }
    }

    Flickable {
        anchors.fill: parent
        contentHeight: form.implicitHeight + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        ColumnLayout {
            id: form
            x: 20; y: 16
            width: parent.width - 40
            spacing: 12

            Text {
                text: root.isNew ? qsTr("New entry") : qsTr("Edit entry")
                color: Theme.text
                font.pixelSize: 21
                font.weight: Font.Bold
            }

            Text {
                visible: root.formError !== ""
                text: root.formError
                color: Theme.danger
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }

            AppTextField {
                id: titleField
                Layout.fillWidth: true
                label: qsTr("Title")
                placeholder: qsTr("e.g. GitHub")
            }
            AppTextField {
                id: usernameField
                Layout.fillWidth: true
                label: qsTr("Username / email")
                placeholder: qsTr("you@example.com")
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    PasswordField {
                        id: passwordEntryField
                        Layout.fillWidth: true
                        label: qsTr("Password") + (root.isNew ? ""
                               : qsTr(" (leave blank to keep current)"))
                        placeholder: qsTr("Enter password")
                    }
                    AppButton {
                        label: qsTr("Generate")
                        variant: "ghost"
                        onClicked: generator.open()
                    }
                }
                // Alias kept simple: the visible field above is the editor.
                StrengthBar {
                    id: strengthBar
                    Layout.fillWidth: true
                    score: -1
                }
            }

            AppTextField {
                id: urlField
                Layout.fillWidth: true
                label: qsTr("URL")
                placeholder: "https://example.com"
                mono: true
            }

            // Group pills
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 6
                Text {
                    text: qsTr("Group")
                    color: Theme.textSub
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    Rectangle {
                        width: uncLabel.implicitWidth + 24
                        height: 30
                        radius: 15
                        color: root.selectedGroupId === "" ? Theme.primary : Theme.surface2
                        border.width: 1
                        border.color: root.selectedGroupId === "" ? Theme.primaryLight : Theme.borderSoft
                        Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                        Text {
                            id: uncLabel
                            anchors.centerIn: parent
                            text: qsTr("Uncategorised")
                            color: root.selectedGroupId === "" ? "#ffffff" : Theme.textSub
                            font.pixelSize: 12
                            font.weight: Font.Medium
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.selectedGroupId = ""
                        }
                    }

                    Repeater {
                        model: vaultManager.groupsModel
                        delegate: Rectangle {
                            required property string groupId
                            required property string name
                            width: pillLabel.implicitWidth + 24
                            height: 30
                            radius: 15
                            color: root.selectedGroupId === groupId ? Theme.primary : Theme.surface2
                            border.width: 1
                            border.color: root.selectedGroupId === groupId ? Theme.primaryLight : Theme.borderSoft
                            Behavior on color { ColorAnimation { duration: Theme.dur(140) } }
                            Text {
                                id: pillLabel
                                anchors.centerIn: parent
                                text: name
                                color: root.selectedGroupId === groupId ? "#ffffff" : Theme.textSub
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.selectedGroupId = groupId
                            }
                        }
                    }
                }
            }

            AppTextField {
                id: totpField
                Layout.fillWidth: true
                label: qsTr("Two-factor secret (Base32 or otpauth:// URL)")
                placeholder: "JBSWY3DPEHPK3PXP"
                mono: true
            }

            AppTextField {
                id: tagsField
                Layout.fillWidth: true
                label: qsTr("Tags (comma separated)")
                placeholder: "dev, important"
            }

            AppTextField {
                id: expiryField
                Layout.fillWidth: true
                label: qsTr("Expires (optional, YYYY-MM-DD)")
                placeholder: "2027-01-31"
                mono: true
            }

            AppTextField {
                id: notesField
                Layout.fillWidth: true
                label: qsTr("Notes")
                placeholder: qsTr("Anything worth remembering…")
            }

            Row {
                spacing: 10
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Favourite")
                    color: Theme.textSub
                    font.pixelSize: 13
                }
                ToggleSwitch {
                    id: favToggle
                    anchors.verticalCenter: parent.verticalCenter
                }
            }

            Row {
                spacing: 10
                Layout.topMargin: 6
                AppButton {
                    label: root.isNew ? qsTr("Add entry") : qsTr("Save changes")
                    onClicked: root.save()
                }
                AppButton {
                    label: qsTr("Cancel")
                    variant: "ghost"
                    onClicked: root.cancelled()
                }
            }
        }
    }

    // Keep the password field's strength meter live.
    Connections {
        target: passwordEntryField
        function onTextChanged() { root.updateStrength(); }
    }

}
