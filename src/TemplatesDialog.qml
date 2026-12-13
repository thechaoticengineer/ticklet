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
    width: Math.max(590, actions.implicitWidth + leftPadding + rightPadding)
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
        Qt.callLater(weekdayScroll.resetPosition)
    }

    function toggleDay(day) {
        days = days.includes(day) ? days.filter(value => value !== day) : days.concat(day)
    }

    function assignmentFor(day) {
        return backend.workTemplates.find(item => item.weekdays.includes(day)) || ({})
    }

    function save() {
        if (backend.saveTemplate(selected.id, nameField.text, days))
            close()
        else
            problem = backend.error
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
        picker.currentIndex = choices.length > 1 ? 1 : 0
        showDraft()
    }
    onOpened: {
        if (selected.id)
            picker.forceActiveFocus()
        else
            nameField.forceActiveFocus()
        weekdayScroll.resetPosition()
    }
    onClosed: backend.clearInputError()

    contentItem: ColumnLayout {
        spacing: 8
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        ComboBox {
            id: picker
            objectName: "templatePicker"
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            Accessible.name: qsTr("Choose a template")
            model: dialog.choices
            textRole: "name"
            onActivated: dialog.showDraft()
        }

        TextField {
            id: nameField
            objectName: "templateName"
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            placeholderText: qsTr("Template name")
            selectByMouse: true
            onAccepted: if (text.trim().length) dialog.save()
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Repeat on")
            font.weight: Font.DemiBold
        }

        ScrollView {
            id: weekdayScroll
            objectName: "templateWeekdayScroll"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(weekdayRows.implicitHeight, problemLabel.visible ? 160 : 196)
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            function resetPosition() {
                const viewport = contentItem as Flickable
                viewport.cancelFlick()
                viewport.contentY = viewport.originY
            }

            function reveal(row) {
                if (!row || !row.visible || !row.focused)
                    return
                const viewport = contentItem as Flickable
                const top = row.mapToItem(viewport.contentItem, 0, 0).y
                const bottom = top + row.height
                if (top < viewport.contentY || row.height > viewport.height)
                    viewport.contentY = top
                else if (bottom > viewport.contentY + viewport.height)
                    viewport.contentY = bottom - viewport.height
            }

            ColumnLayout {
                id: weekdayRows
                width: weekdayScroll.availableWidth
                spacing: 0

                Repeater {
                    model: [
                        qsTr("Monday"), qsTr("Tuesday"), qsTr("Wednesday"), qsTr("Thursday"),
                        qsTr("Friday"), qsTr("Saturday"), qsTr("Sunday")
                    ]

                    delegate: RowLayout {
                        id: weekday
                        required property int index
                        required property string modelData
                        readonly property int day: index + 1
                        readonly property var owner: dialog.assignmentFor(day)
                        readonly property bool removesAssignment: owner.id === dialog.selected.id && !choice.checked
                        readonly property alias focused: choice.activeFocus

                        Layout.fillWidth: true
                        spacing: 8
                        onHeightChanged: if (choice.activeFocus) Qt.callLater(weekdayScroll.reveal, weekday)
                        onYChanged: if (choice.activeFocus) Qt.callLater(weekdayScroll.reveal, weekday)

                        CheckBox {
                            id: choice
                            objectName: "templateWeekday" + weekday.day
                            Layout.preferredWidth: 135
                            Layout.preferredHeight: 28
                            verticalPadding: 4
                            Layout.alignment: Qt.AlignTop
                            text: weekday.modelData
                            checked: dialog.days.includes(weekday.day)
                            Accessible.description: assignment.text
                            onActiveFocusChanged: if (activeFocus) weekdayScroll.reveal(weekday)
                            nextCheckState: function() {
                                dialog.toggleDay(weekday.day)
                                Qt.callLater(weekdayScroll.reveal, weekday)
                                return choice.checkState
                            }
                        }

                        Label {
                            id: assignment
                            objectName: "templateAssignment" + weekday.day
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            visible: !!weekday.owner.id && (weekday.owner.id !== dialog.selected.id || weekday.removesAssignment)
                            text: !visible ? "" : weekday.removesAssignment ? qsTr("Clears assignment to %1").arg(weekday.owner.name)
                                : choice.checked ? qsTr("Replaces %1").arg(weekday.owner.name)
                                : qsTr("Assigned to %1").arg(weekday.owner.name)
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                            color: choice.checked || weekday.removesAssignment ? theme.accent : theme.foreground
                        }
                    }
                }
            }
        }

        Label {
            id: problemLabel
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
            Button {
                id: loadTemplate
                objectName: "loadTemplate"
                text: qsTr("Use for this date")
                visible: dialog.selected.id.length > 0
                onClicked: dialog.requestLoad(dialog.selected.id, loadTemplate)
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
