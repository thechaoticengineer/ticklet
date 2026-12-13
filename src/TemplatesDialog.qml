import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "templates"

    required property bool rightToLeft
    readonly property var choices: [{ id: "", name: qsTr("New from this day"), weekdays: [] }].concat(backend.workTemplates)
    readonly property var selected: choices[picker.currentIndex] || choices[0]
    property var days: []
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
        days = Array.from(selected.weekdays)
        problem = ""
    }

    function toggleDay(day) {
        days = days.includes(day) ? days.filter(value => value !== day) : days.concat(day)
    }

    function otherAssignment(day) {
        const owner = backend.workTemplates.find(item => item.id !== selected.id && item.weekdays.includes(day))
        return owner ? owner.name : ""
    }

    function save() {
        if (backend.saveTemplate(selected.id, nameField.text, days))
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
            text: qsTr("Repeat on")
            font.weight: Font.DemiBold
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 4
            uniformCellWidths: true
            columnSpacing: 8
            rowSpacing: 6

            Repeater {
                model: [
                    qsTr("Monday"), qsTr("Tuesday"), qsTr("Wednesday"), qsTr("Thursday"),
                    qsTr("Friday"), qsTr("Saturday"), qsTr("Sunday")
                ]

                delegate: ColumnLayout {
                    id: weekday
                    required property int index
                    required property string modelData
                    readonly property int day: index + 1
                    readonly property string owner: dialog.otherAssignment(day)

                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignTop
                    spacing: 0

                    CheckBox {
                        id: choice
                        objectName: "templateWeekday" + weekday.day
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: weekday.modelData
                        checked: dialog.days.includes(weekday.day)
                        Accessible.description: assignment.text
                        ToolTip.visible: hovered && assignment.visible && assignment.truncated
                        ToolTip.text: assignment.text
                        nextCheckState: function() {
                            dialog.toggleDay(weekday.day)
                            return choice.checkState
                        }
                    }

                    Label {
                        id: assignment
                        objectName: "templateAssignment" + weekday.day
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: weekday.owner.length > 0
                        text: !visible ? "" : choice.checked
                            ? qsTr("Replaces %1").arg(weekday.owner)
                            : qsTr("Assigned to %1").arg(weekday.owner)
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 12
                        color: choice.checked ? theme.accent : theme.foreground
                    }
                }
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
