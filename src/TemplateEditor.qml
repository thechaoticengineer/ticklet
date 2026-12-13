import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "templateEditor"

    required property bool rightToLeft
    property string templateId: ""
    property string currentEstimateLocale: Qt.locale().name
    property var days: []
    property var dayTasks: []
    property string problem: ""
    signal saved()

    anchors.centerIn: Overlay.overlay
    title: templateId ? qsTr("Edit template") : qsTr("New template")
    modal: true
    width: Math.min(630, parent.width - 24)
    height: Math.min(implicitHeight, parent.height - 24)
    topPadding: 16
    bottomPadding: 12
    Material.roundedScale: theme.radius
    background: Rectangle {
        color: theme.background
        border.color: Qt.alpha(theme.foreground, 0.16)
        radius: theme.radius
    }

    ListModel { id: draft }

    Connections {
        target: translator
        function onChanged() {
            dialog.currentEstimateLocale = Qt.locale().name
            if (dialog.visible)
                dialog.reformatEstimates()
        }
    }

    function begin(template) {
        templateId = template ? template.id : ""
        nameField.text = template ? template.name : ""
        days = template ? Array.from(template.weekdays) : []
        dayTasks = template ? [] : backend.templateTasksFromSelectedDate()
        problem = ""
        setDraftTasks(template ? template.tasks : [])
        open()
    }

    function setDraftTasks(tasks) {
        draft.clear()
        const locale = Qt.locale()
        for (const task of tasks) {
            draft.append({
                taskTitle: task.title,
                estimate: task.minutes ? Number(task.minutes).toLocaleString(locale, "f", 0) : "",
                estimateLocale: locale.name
            })
        }
    }

    function reformatEstimate(row, locale, edited) {
        const text = row.durationInput.text
        let minutes = edited ? backend.parseTemplateEstimate(text, locale.name) : -1
        if (minutes < 0)
            minutes = backend.parseTemplateEstimate(text, row.estimateLocale)
        if (minutes < 0)
            return false
        draft.set(row.index, {
            estimate: text.length ? minutes.toLocaleString(locale, "f", 0) : "",
            estimateLocale: locale.name
        })
        return true
    }

    function reformatEstimates() {
        const locale = Qt.locale()
        for (let i = 0; i < draft.count; ++i) {
            const row = taskRows.itemAt(i)
            if (row.estimateLocale !== locale.name)
                reformatEstimate(row, locale, false)
        }
    }

    function focusTask(index) {
        const row = taskRows.itemAt(index)
        if (row)
            row.titleInput.forceActiveFocus()
        else
            addTask.forceActiveFocus()
    }

    function moveTask(index, destination) {
        draft.move(index, destination, 1)
        Qt.callLater(dialog.focusTask, destination)
    }

    function removeTask(index) {
        draft.remove(index)
        Qt.callLater(dialog.focusTask, Math.min(index, draft.count - 1))
    }

    function toggleDay(day) {
        days = days.includes(day) ? days.filter(value => value !== day) : days.concat(day)
    }

    function assignmentFor(day) {
        return backend.workTemplates.find(item => item.weekdays.includes(day)) || ({})
    }

    function save() {
        problem = ""
        const tasks = []
        for (let i = 0; i < draft.count; ++i) {
            const row = taskRows.itemAt(i)
            if (!row.titleInput.text.trim().length) {
                problem = qsTr("Enter a task title.")
                row.titleInput.forceActiveFocus()
                return
            }
            const input = row.durationInput
            const minutes = backend.parseTemplateEstimate(input.text, row.estimateLocale)
            if (minutes < 0) {
                problem = qsTr("Enter a duration between 0 and 1440 minutes.")
                input.forceActiveFocus()
                return
            }
            tasks.push({title: row.titleInput.text, minutes: minutes})
        }
        const dates = backend.templateOverrideDates(templateId, nameField.text, days, tasks)
        if (!dates) {
            problem = backend.error
            return
        }
        if (dates.length > 0) {
            confirmation.dates = dates
            confirmation.tasks = tasks
            confirmation.open()
        } else {
            persist(tasks, false)
        }
    }

    function persist(tasks, replaceFuture) {
        if (backend.saveTemplate(templateId, nameField.text, days, tasks, replaceFuture)) {
            close()
            saved()
        } else {
            problem = backend.error
        }
    }

    onOpened: {
        const viewport = form.contentItem as Flickable
        viewport.cancelFlick()
        viewport.contentY = viewport.originY
        nameField.forceActiveFocus()
    }

    onClosed: backend.clearInputError()

    contentItem: ColumnLayout {
        spacing: 8
        LayoutMirroring.enabled: dialog.rightToLeft
        LayoutMirroring.childrenInherit: true

        ScrollView {
            id: form
            objectName: "templateForm"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(fields.implicitHeight, 520)
            contentWidth: availableWidth
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical.policy: contentHeight > availableHeight ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded

            function reveal(row, control) {
                if (!row || !control || !control.activeFocus || !dialog.opened)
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
                id: fields
                x: dialog.rightToLeft ? 18 : 0
                width: form.availableWidth - 18
                spacing: 8

                TextField {
                    id: nameField
                    objectName: "templateName"
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    placeholderText: qsTr("Template name")
                    selectByMouse: true
                    onAccepted: if (saveButton.enabled) dialog.save()
                    onActiveFocusChanged: form.reveal(nameField, nameField)
                }

                RowLayout {
                    id: taskActions
                    Layout.fillWidth: true

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Work tasks")
                        font.weight: Font.DemiBold
                    }
                    Button {
                        id: addTask
                        objectName: "addTemplateTask"
                        text: qsTr("Add task")
                        enabled: draft.count < backend.dailyTaskLimit
                        onActiveFocusChanged: form.reveal(taskActions, addTask)
                        onClicked: {
                            draft.append({taskTitle: "", estimate: "", estimateLocale: Qt.locale().name})
                            Qt.callLater(dialog.focusTask, draft.count - 1)
                        }
                    }
                    Button {
                        id: copyTasks
                        objectName: "copyTemplateTasks"
                        text: qsTr("Copy tasks from this date")
                        visible: !dialog.templateId
                        enabled: dialog.dayTasks.length > 0 && draft.count === 0
                        onActiveFocusChanged: form.reveal(taskActions, copyTasks)
                        onClicked: {
                            dialog.setDraftTasks(dialog.dayTasks)
                            dialog.focusTask(0)
                        }
                    }
                }

                Repeater {
                    id: taskRows
                    model: draft

                    delegate: RowLayout {
                        id: row
                        required property int index
                        required property string taskTitle
                        required property string estimate
                        required property string estimateLocale
                        readonly property alias titleInput: taskTitleField
                        readonly property alias durationInput: durationField

                        Layout.fillWidth: true

                        Label {
                            Layout.preferredWidth: 24
                            text: row.index + 1
                            color: row.index < backend.topPriorityCount ? theme.accent : theme.foreground
                        }
                        TextField {
                            id: taskTitleField
                            objectName: "templateTaskTitle" + row.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: 48
                            placeholderText: qsTr("Title")
                            text: row.taskTitle
                            selectByMouse: true
                            onTextEdited: draft.setProperty(row.index, "taskTitle", text)
                            onActiveFocusChanged: form.reveal(row, taskTitleField)
                        }
                        TextField {
                            id: durationField
                            objectName: "templateTaskDuration" + row.index
                            Layout.preferredWidth: 175
                            Layout.preferredHeight: 48
                            placeholderText: qsTr("Estimated minutes")
                            text: row.estimate
                            selectByMouse: true
                            inputMethodHints: Qt.ImhDigitsOnly
                            // While migrating unfinished input, allow edits in either locale.
                            validator: row.estimateLocale === dialog.currentEstimateLocale ? estimateValidator : null
                            IntValidator {
                                id: estimateValidator
                                bottom: 0
                                top: 1440
                                locale: row.estimateLocale
                            }
                            onTextEdited: {
                                const locale = Qt.locale()
                                if (row.estimateLocale === locale.name || !dialog.reformatEstimate(row, locale, true))
                                    draft.setProperty(row.index, "estimate", text)
                            }
                            onActiveFocusChanged: form.reveal(row, durationField)
                        }
                        ToolButton {
                            id: moveUp
                            objectName: "moveTemplateTaskUp" + row.index
                            text: "↑"
                            Accessible.name: qsTr("Move up")
                            enabled: row.index > 0
                            onActiveFocusChanged: form.reveal(row, moveUp)
                            onClicked: dialog.moveTask(row.index, row.index - 1)
                        }
                        ToolButton {
                            id: moveDown
                            objectName: "moveTemplateTaskDown" + row.index
                            text: "↓"
                            Accessible.name: qsTr("Move down")
                            enabled: row.index + 1 < draft.count
                            onActiveFocusChanged: form.reveal(row, moveDown)
                            onClicked: dialog.moveTask(row.index, row.index + 1)
                        }
                        ToolButton {
                            id: removeButton
                            objectName: "removeTemplateTask" + row.index
                            text: "×"
                            Accessible.name: qsTr("Delete")
                            onActiveFocusChanged: form.reveal(row, removeButton)
                            onClicked: dialog.removeTask(row.index)
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Repeat on")
                    font.weight: Font.DemiBold
                }

                ColumnLayout {
                    Layout.fillWidth: true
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
                            readonly property bool removesAssignment: owner.id === dialog.templateId && !choice.checked

                            Layout.fillWidth: true
                            spacing: 8
                            onHeightChanged: if (choice.activeFocus) Qt.callLater(form.reveal, weekday, choice)
                            onYChanged: if (choice.activeFocus) Qt.callLater(form.reveal, weekday, choice)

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
                                onActiveFocusChanged: if (activeFocus) form.reveal(weekday, choice)
                                nextCheckState: function() {
                                    dialog.toggleDay(weekday.day)
                                    Qt.callLater(form.reveal, weekday, choice)
                                    return choice.checkState
                                }
                            }

                            Label {
                                id: assignment
                                objectName: "templateAssignment" + weekday.day
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                visible: !!weekday.owner.id && (weekday.owner.id !== dialog.templateId || weekday.removesAssignment)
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
            Layout.alignment: Qt.AlignRight
            Button { text: qsTr("Cancel"); onClicked: dialog.close() }
            Button {
                id: saveButton
                objectName: "saveTemplate"
                text: qsTr("Save template")
                enabled: nameField.text.trim().length > 0 && draft.count > 0
                onClicked: dialog.save()
            }
        }
    }

    Dialog {
        id: confirmation
        objectName: "confirmFutureTemplate"
        parent: dialog.parent
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        width: Math.min(parent.width - 24, Math.max(490, choices.implicitWidth + leftPadding + rightPadding))
        title: qsTr("Replace future work tasks?")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: Qt.alpha(theme.foreground, 0.16)
            radius: theme.radius
        }

        property var dates: []
        property var tasks: []
        readonly property bool fitsDailyLimit: tasks.length <= backend.dailyTaskLimit

        function submit(replaceFuture) {
            close()
            dialog.persist(tasks, replaceFuture)
        }

        onOpened: {
            dateScroll.scrollBy(-dateScroll.contentHeight)
            cancelOverride.forceActiveFocus()
        }
        onClosed: if (dialog.opened) saveButton.forceActiveFocus()

        contentItem: ColumnLayout {
            LayoutMirroring.enabled: dialog.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.fillWidth: true
                text: qsTr("These future dates already have work tasks.")
                wrapMode: Text.Wrap
            }

            ScrollView {
                id: dateScroll
                objectName: "futureOverrideDateList"
                readonly property bool canScroll: dateList.implicitHeight > availableHeight + 1
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(dateList.implicitHeight, 145)
                clip: true
                focusPolicy: canScroll ? Qt.TabFocus : Qt.NoFocus
                Accessible.name: qsTr("Future dates")
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical.policy: canScroll ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                contentWidth: availableWidth
                Keys.onUpPressed: scrollBy(-24)
                Keys.onDownPressed: scrollBy(24)
                Keys.onPressed: function(event) {
                    if (event.key === Qt.Key_PageUp)
                        scrollBy(-availableHeight)
                    else if (event.key === Qt.Key_PageDown)
                        scrollBy(availableHeight)
                    else
                        return
                    event.accepted = true
                }

                function scrollBy(distance) {
                    const viewport = contentItem as Flickable
                    const start = viewport.originY
                    const end = start + Math.max(0, viewport.contentHeight - viewport.height)
                    viewport.cancelFlick()
                    viewport.contentY = Math.max(start, Math.min(end, viewport.contentY + distance))
                }

                background: Rectangle {
                    color: "transparent"
                    border.color: theme.accent
                    border.width: dateScroll.activeFocus ? 1 : 0
                }

                Label {
                    id: dateList
                    objectName: "futureOverrideDates"
                    text: confirmation.dates.join("\n")
                    textFormat: Text.PlainText
                    leftPadding: 4
                    rightPadding: 4
                }
            }

            Label {
                Layout.fillWidth: true
                visible: !confirmation.fitsDailyLimit
                text: qsTr("This template has %1 work tasks. The daily limit is %2.")
                    .arg(confirmation.tasks.length).arg(backend.dailyTaskLimit)
                wrapMode: Text.Wrap
                color: theme.colors.red || theme.foreground
            }

            RowLayout {
                id: choices
                Layout.alignment: Qt.AlignRight
                Button {
                    id: cancelOverride
                    objectName: "cancelFutureOverride"
                    text: qsTr("Cancel")
                    onClicked: confirmation.close()
                }
                Button {
                    objectName: "keepFutureWork"
                    text: qsTr("Just add on empty days")
                    onClicked: confirmation.submit(false)
                }
                Button {
                    objectName: "overrideFutureWork"
                    text: qsTr("Override")
                    enabled: confirmation.fitsDailyLimit
                    onClicked: confirmation.submit(true)
                }
            }
        }
    }
}
