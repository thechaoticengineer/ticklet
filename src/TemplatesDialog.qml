import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "templates"

    required property bool rightToLeft
    readonly property var choices: [{ id: "", name: qsTr("New from this day") }].concat(backend.workTemplates)
    readonly property var selected: choices[picker.currentIndex] || choices[0]
    property string problem: ""

    anchors.centerIn: Overlay.overlay
    title: qsTr("Templates")
    modal: true
    width: 550
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: Qt.alpha(theme.foreground, 0.16)
        radius: theme.radius
    }

    function showDraft() {
        nameField.text = selected.id ? selected.name : ""
        problem = ""
    }

    function save() {
        if (backend.saveTemplate(selected.id, nameField.text))
            close()
        else
            problem = backend.error
    }

    function requestLoad(id) {
        if (backend.tasks.some(task => task.id)) {
            replacement.templateId = id
            replacement.open()
        } else {
            loadForDate(id, false)
        }
    }

    function loadForDate(id, replace) {
        const saved = id ? backend.loadTemplate(id, replace) : backend.startCustomDay(replace)
        if (saved)
            close()
        else
            problem = backend.error
    }

    onAboutToShow: {
        picker.currentIndex = choices.length > 1 ? 1 : 0
        showDraft()
    }
    onOpened: selected.id ? picker.forceActiveFocus() : nameField.forceActiveFocus()
    onClosed: backend.clearInputError()

    contentItem: ColumnLayout {
        spacing: 8
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        ComboBox {
            id: picker
            objectName: "templatePicker"
            Layout.fillWidth: true
            Accessible.name: qsTr("Choose a template")
            model: dialog.choices
            textRole: "name"
            onActivated: dialog.showDraft()
        }

        TextField {
            id: nameField
            objectName: "templateName"
            Layout.fillWidth: true
            placeholderText: qsTr("Template name")
            selectByMouse: true
            onAccepted: if (text.trim().length) dialog.save()
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: dialog.problem
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: theme.colors.red || theme.foreground
        }

        RowLayout {
            Layout.fillWidth: true

            Button {
                objectName: "customDay"
                text: qsTr("Custom day")
                onClicked: dialog.requestLoad("")
            }
            Button {
                objectName: "loadTemplate"
                text: qsTr("Use for this date")
                visible: dialog.selected.id.length > 0
                onClicked: dialog.requestLoad(dialog.selected.id)
            }
            Item { Layout.fillWidth: true }
            Button { text: qsTr("Close"); onClicked: dialog.close() }
            Button {
                objectName: "saveTemplate"
                text: qsTr("Save template")
                enabled: nameField.text.trim().length > 0
                onClicked: dialog.save()
            }
        }
    }

    Dialog {
        id: replacement
        objectName: "replaceTemplateDay"
        parent: dialog.parent
        anchors.centerIn: Overlay.overlay
        modal: true
        width: 365
        title: templateId ? qsTr("Replace work tasks?") : qsTr("Start an empty custom day?")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: Qt.alpha(theme.foreground, 0.16)
            radius: theme.radius
        }
        property string templateId: ""

        contentItem: ColumnLayout {
            LayoutMirroring.enabled: dialog.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("This replaces the current work list for this date.")
                wrapMode: Text.Wrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button {
                    objectName: "cancelTemplateReplacement"
                    text: qsTr("Cancel")
                    onClicked: replacement.close()
                }
                Button {
                    objectName: "confirmTemplateReplacement"
                    text: replacement.templateId ? qsTr("Replace") : qsTr("Clear work tasks")
                    onClicked: {
                        replacement.close()
                        dialog.loadForDate(replacement.templateId, true)
                    }
                }
            }
        }
    }
}
