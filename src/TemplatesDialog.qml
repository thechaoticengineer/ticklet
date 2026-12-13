import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "templates"

    required property bool rightToLeft
    readonly property var selected: backend.workTemplates[picker.currentIndex]
    property string problem: ""

    anchors.centerIn: Overlay.overlay
    title: qsTr("Templates")
    modal: true
    width: Math.max(530, actions.implicitWidth + leftPadding + rightPadding)
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: Qt.alpha(theme.foreground, 0.16)
        radius: theme.radius
    }

    function openEditor(template, source) {
        editor.returnFocusTo = source
        editor.begin(template)
    }

    function requestLoad(id, source) {
        if (backend.tasks.some(task => task.id)) {
            replacement.templateId = id
            replacement.returnFocusTo = source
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
        picker.currentIndex = picker.count > 0 ? 0 : -1
        problem = ""
    }
    onOpened: {
        if (selected)
            picker.forceActiveFocus()
        else
            newTemplate.forceActiveFocus()
    }
    onClosed: backend.clearInputError()

    contentItem: ColumnLayout {
        spacing: 8
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            Layout.fillWidth: true

            ComboBox {
                id: picker
                objectName: "templatePicker"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.preferredHeight: 44
                Accessible.name: qsTr("Choose a template")
                visible: count > 0
                model: backend.workTemplates
                textRole: "name"
            }

            Label {
                Layout.fillWidth: true
                visible: picker.count === 0
                text: qsTr("No saved templates")
            }

            Button {
                id: newTemplate
                objectName: "newTemplate"
                text: qsTr("New template")
                onClicked: dialog.openEditor(null, newTemplate)
            }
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
            id: actions
            Layout.fillWidth: true

            Button {
                id: customDay
                objectName: "customDay"
                text: qsTr("Custom day")
                onClicked: dialog.requestLoad("", customDay)
            }
            Item { Layout.fillWidth: true }
            Button {
                id: editTemplate
                objectName: "editTemplate"
                text: qsTr("Edit template")
                visible: !!dialog.selected
                onClicked: dialog.openEditor(dialog.selected, editTemplate)
            }
            Button {
                id: loadTemplate
                objectName: "loadTemplate"
                text: qsTr("Use for this date")
                visible: !!dialog.selected
                onClicked: dialog.requestLoad(dialog.selected.id, loadTemplate)
            }
            Button { text: qsTr("Close"); onClicked: dialog.close() }
        }
    }

    TemplateEditor {
        id: editor
        parent: dialog.parent
        rightToLeft: dialog.rightToLeft
        property Item returnFocusTo: null
        onSaved: dialog.close()
        onClosed: if (dialog.opened && returnFocusTo) returnFocusTo.forceActiveFocus()
    }

    Dialog {
        id: replacement
        objectName: "replaceTemplateDay"
        parent: dialog.parent
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        width: 365
        title: templateId ? qsTr("Replace work tasks?") : qsTr("Start an empty custom day?")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: Qt.alpha(theme.foreground, 0.16)
            radius: theme.radius
        }
        property string templateId: ""
        property Item returnFocusTo: null

        onOpened: cancelReplacement.forceActiveFocus()
        onClosed: if (dialog.opened && returnFocusTo) returnFocusTo.forceActiveFocus()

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
                    id: cancelReplacement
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
