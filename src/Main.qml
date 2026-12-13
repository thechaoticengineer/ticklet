import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win

    width: 920
    height: 674
    minimumWidth: 790
    minimumHeight: 500
    visible: true
    title: "Ticklet"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property color panelColor: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.035))
    readonly property color lineColor: Qt.alpha(theme.foreground, 0.16)
    readonly property color mutedColor: Qt.tint(theme.background, Qt.alpha(theme.foreground, 0.68))
    readonly property color priorityColor: Qt.tint(theme.background, Qt.alpha(theme.accent, 0.13))
    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property date day: isoDate(backend.selectedDate)
    readonly property bool modalOpen: calendar.opened || editor.opened || deletion.opened || settings.opened || templates.opened || help.opened
    readonly property var timer: backend.focusTimer
    readonly property bool timerBusy: timer.running || timer.paused || timer.betweenBlocks
    readonly property var dayTasks: backend.tasks
    readonly property int firstOtherTask: nextVisibleTaskSlot(backend.topPriorityCount - 1, 1)

    function isoDate(text) {
        const parts = text.split("-")
        return localDate(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]))
    }

    function localDate(year, month, day) {
        const date = new Date(2000, 0, 1, 12)
        date.setFullYear(year, month, day)
        return date
    }

    function addTask() {
        if (backend.addTask(taskInput.text)) {
            taskInput.clear()
            taskInput.forceActiveFocus()
        }
    }

    function focusTask(from, direction) {
        const start = direction < 0 ? Math.min(from - 1, dayTasks.length - 1) : from + direction
        for (let i = start; i >= 0 && i < dayTasks.length; i += direction) {
            if (dayTasks[i].id) {
                const slot = taskRows.itemAt(i) as Loader
                const row = slot.item as WorkRow
                if (row) {
                    row.focusCheck()
                    return true
                }
            }
        }
        return false
    }

    function focusNearTask(index) {
        if (!focusTask(index, 1) && !focusTask(index, -1))
            taskInput.forceActiveFocus()
    }

    function nextVisibleTaskSlot(from, direction) {
        for (let i = from + direction; i >= 0 && i < dayTasks.length; i += direction) {
            if (i < backend.dailyTaskLimit || dayTasks[i].id)
                return i
        }
        return -1
    }

    function moveTask(id, destination) {
        if (backend.moveTask(id, destination + 1))
            Qt.callLater(win.focusTask, destination - 1, 1)
    }

    function estimateText(minutes, block) {
        const full = Math.floor(minutes / block)
        const rest = minutes % block
        if (full === 0 || (full === 1 && rest === 0))
            return qsTr("%1 min").arg(minutes)
        if (rest === 0)
            return qsTr("%1 × %2 min").arg(full).arg(block)
        if (full === 1)
            return qsTr("%1 min + %2 min").arg(block).arg(rest)
        return qsTr("%1 × %2 min + %3 min").arg(full).arg(block).arg(rest)
    }

    function countdown(seconds) {
        const wholeMinutes = Math.floor(seconds / 60)
        const remainder = seconds % 60
        return String(wholeMinutes).padStart(2, "0") + ":" + String(remainder).padStart(2, "0")
    }

    Shortcut { sequence: "Ctrl+N"; enabled: !win.modalOpen; onActivated: taskInput.forceActiveFocus() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+,"; enabled: !win.modalOpen; onActivated: settings.open() }
    Shortcut { sequence: "F1"; enabled: !win.modalOpen || help.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Ctrl+?"; enabled: !win.modalOpen || help.opened; onActivated: help.opened ? help.close() : help.open() }

    component RevealScrollView: ScrollView {
        readonly property string dayKey: backend.selectedDate
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        onDayKeyChanged: {
            const viewport = contentItem as Flickable
            if (viewport) {
                viewport.cancelFlick()
                viewport.contentY = viewport.originY
            }
        }

        function reveal(row) {
            const viewport = contentItem as Flickable
            const top = row.mapToItem(viewport.contentItem, 0, 0).y
            const bottom = top + row.height
            if (top < viewport.contentY)
                viewport.contentY = top
            else if (bottom > viewport.contentY + viewport.height)
                viewport.contentY = bottom - viewport.height
        }
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 28
            spacing: 15

            RowLayout {
                Layout.fillWidth: true
                spacing: 7

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Label {
                        text: "Ticklet"
                        color: win.mutedColor
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }

                    Label {
                        Layout.fillWidth: true
                        text: {
                            const language = translator.language
                            return win.day.toLocaleDateString(Qt.locale(), Locale.LongFormat)
                        }
                        font.pixelSize: 29
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }
                }

                ToolButton {
                    text: win.rightToLeft ? "›" : "‹"
                    font.pixelSize: 23
                    Accessible.name: qsTr("Previous day")
                    onClicked: backend.shiftDay(-1)
                }
                Button {
                    text: qsTr("Today")
                    onClicked: backend.showToday()
                }
                ToolButton {
                    text: win.rightToLeft ? "‹" : "›"
                    font.pixelSize: 23
                    Accessible.name: qsTr("Next day")
                    onClicked: backend.shiftDay(1)
                }
                Button {
                    objectName: "dateButton"
                    text: qsTr("Choose date")
                    onClicked: calendar.showDay()
                }
                Button {
                    text: qsTr("Settings")
                    onClicked: settings.open()
                }
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 1
                color: win.lineColor
            }

            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: backend.error
                wrapMode: Text.Wrap
                color: theme.colors.red || theme.foreground
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 22

                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 440
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        TextField {
                            id: taskInput
                            objectName: "taskInput"
                            Layout.fillWidth: true
                            focus: true
                            placeholderText: qsTr("New work task")
                            selectByMouse: true
                            onAccepted: if (text.trim().length > 0) win.addTask()
                            Keys.onDownPressed: win.focusTask(-1, 1)
                        }

                        Button {
                            id: addButton
                            text: qsTr("Add task")
                            enabled: taskInput.text.trim().length > 0
                            highlighted: true
                            Material.roundedScale: theme.radius
                            contentItem: Label {
                                text: addButton.text
                                font: addButton.font
                                color: addButton.enabled ? theme.accentForeground : win.mutedColor
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: win.addTask()
                        }
                        Button {
                            objectName: "templatesButton"
                            text: qsTr("Templates")
                            onClicked: templates.open()
                        }
                    }

                    RevealScrollView {
                        id: taskScroll
                        objectName: "taskScroll"
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ColumnLayout {
                            width: taskScroll.availableWidth
                            spacing: 4

                            Repeater {
                                id: taskRows
                                model: backend.maximumTaskLimit

                                delegate: Loader {
                                    id: slot
                                    required property int index
                                    readonly property var task: win.dayTasks[index] || ({})

                                    Layout.fillWidth: true
                                    active: index < backend.dailyTaskLimit || !!task.id
                                    visible: active
                                    sourceComponent: WorkRow {
                                        index: slot.index
                                        task: slot.task
                                    }
                                }
                            }

                            component WorkRow: ColumnLayout {
                                id: row
                                required property int index
                                required property var task
                                readonly property bool occupied: !!task.id
                                readonly property bool topPriority: index < backend.topPriorityCount
                                readonly property bool focused: occupied && (check.activeFocus || taskTimer.activeFocus || taskActions.activeFocus)

                                spacing: 4

                                Keys.onUpPressed: win.focusTask(row.index, -1)
                                Keys.onDownPressed: win.focusTask(row.index, 1)

                                function focusCheck() {
                                    check.forceActiveFocus()
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.topMargin: row.index === 0 ? 6 : 12
                                    Layout.bottomMargin: 3
                                    visible: (row.index === 0 && row.topPriority) || row.index === win.firstOtherTask
                                    text: row.topPriority ? qsTr("Top priorities")
                                        : backend.topPriorityCount > 0 ? qsTr("Other tasks") : qsTr("Work tasks")
                                    font.pixelSize: 14
                                    font.weight: Font.DemiBold
                                }

                                Rectangle {
                                        objectName: "taskSlot" + (row.index + 1)
                                    Layout.fillWidth: true
                                    implicitHeight: 47
                                    radius: Math.min(theme.radius, 4)
                                    color: row.topPriority ? win.priorityColor : win.panelColor
                                    border.color: check.activeFocus ? theme.accent : win.lineColor

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 3
                                        height: parent.height - 2
                                        color: theme.accent
                                        visible: row.topPriority
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: 12
                                        anchors.rightMargin: 8
                                        spacing: 8

                                        Label {
                                            Layout.preferredWidth: 21
                                            text: Number(row.index + 1).toLocaleString(Qt.locale(), "f", 0)
                                            font.pixelSize: 16
                                            font.weight: row.topPriority ? Font.Bold : Font.Medium
                                        }

                                        CheckBox {
                                            id: check
                                            objectName: "taskCheck" + (row.index + 1)
                                            visible: row.occupied
                                            enabled: visible
                                            checked: row.occupied && row.task.done
                                            nextCheckState: function() {
                                                backend.toggleTask(row.task.id)
                                                return check.checkState
                                            }
                                            Accessible.name: row.occupied ? row.task.title : ""
                                                onActiveFocusChanged: if (activeFocus) taskScroll.reveal(row)
                                        }

                                        Label {
                                                objectName: "taskTitle" + (row.index + 1)
                                            Layout.fillWidth: true
                                            text: row.occupied ? row.task.title : qsTr("Open slot")
                                                textFormat: Text.PlainText
                                            elide: Text.ElideRight
                                            color: !row.occupied || row.task.done ? win.mutedColor : theme.foreground
                                            font.pixelSize: 15
                                            font.weight: row.topPriority ? Font.DemiBold : Font.Normal
                                            font.strikeout: row.occupied && row.task.done
                                            TapHandler {
                                                enabled: row.occupied
                                                onTapped: row.focusCheck()
                                            }
                                        }

                                        Label {
                                            visible: row.occupied && row.task.minutes > 0
                                                text: visible ? win.estimateText(row.task.minutes, backend.blockMinutes) : ""
                                            color: win.mutedColor
                                        }

                                            ToolButton {
                                                id: taskTimer
                                                objectName: "taskTimer" + (row.index + 1)
                                                visible: row.occupied && !row.task.done
                                                enabled: !win.timerBusy
                                                text: "▶"
                                                Accessible.name: qsTr("Start timer")
                                                onActiveFocusChanged: if (activeFocus) taskScroll.reveal(row)
                                                onClicked: {
                                                    const returnFocus = activeFocus
                                                    if (backend.startFocus(row.task.id) && returnFocus)
                                                        row.focusCheck()
                                                }
                                            }

                                        ToolButton {
                                                id: taskActions
                                                objectName: "taskActions" + (row.index + 1)
                                            visible: row.occupied
                                            text: "···"
                                            font.pixelSize: 18
                                            Accessible.name: qsTr("Task actions")
                                                onActiveFocusChanged: if (activeFocus) taskScroll.reveal(row)
                                            onClicked: taskMenu.open()
                                            Menu {
                                                id: taskMenu
                                                readonly property int previousSlot: win.nextVisibleTaskSlot(row.index, -1)
                                                readonly property int nextSlot: win.nextVisibleTaskSlot(row.index, 1)
                                                property int destination: -1
                                                property string movedTaskId: ""

                                                function moveTo(index) {
                                                    destination = index
                                                    movedTaskId = row.task.id
                                                }

                                                onAboutToShow: destination = -1
                                                // Moving a retained task can remove this row from the model.
                                                onClosed: if (destination >= 0) win.moveTask(movedTaskId, destination)

                                                MenuItem { text: qsTr("Edit"); onTriggered: editor.edit(row.task, false) }
                                                MenuItem {
                                                    objectName: "moveTaskUp" + (row.index + 1)
                                                    text: qsTr("Move up")
                                                    enabled: taskMenu.previousSlot >= 0
                                                    onTriggered: taskMenu.moveTo(taskMenu.previousSlot)
                                                }
                                                MenuItem {
                                                    text: qsTr("Move down")
                                                    enabled: taskMenu.nextSlot >= 0
                                                    onTriggered: taskMenu.moveTo(taskMenu.nextSlot)
                                                }
                                                MenuItem { text: qsTr("Delete"); onTriggered: deletion.confirm(row.task) }
                                            }
                                        }
                                    }
                                }

                                Shortcut {
                                    sequence: "F2"
                                    enabled: row.focused && !win.modalOpen
                                    onActivated: editor.edit(row.task, false)
                                }
                                Shortcut {
                                    sequence: "Delete"
                                    enabled: row.focused && !win.modalOpen
                                    onActivated: deletion.confirm(row.task)
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 295
                    Layout.minimumWidth: 240
                    Layout.fillHeight: true
                    color: win.panelColor
                    border.color: win.lineColor
                    radius: theme.radius

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 15
                        spacing: 11

                        RowLayout {
                            Layout.fillWidth: true

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Schedule")
                                font.pixelSize: 17
                                font.weight: Font.DemiBold
                            }
                            Button {
                                objectName: "addEntryButton"
                                text: qsTr("Add entry")
                                onClicked: editor.edit({}, true)
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: win.lineColor
                        }

                        Label {
                            Layout.fillWidth: true
                            visible: entries.count === 0
                            text: qsTr("No scheduled entries")
                            color: win.mutedColor
                            wrapMode: Text.Wrap
                        }

                        RevealScrollView {
                            id: scheduleList
                            objectName: "scheduleList"
                            Layout.fillWidth: true
                            Layout.fillHeight: true

                            ColumnLayout {
                                width: scheduleList.availableWidth
                                spacing: 2

                                Repeater {
                                    id: entries
                                    model: backend.schedule

                                    delegate: RowLayout {
                                        id: entry
                                        required property var modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        spacing: 8

                                        Label {
                                            text: entry.modelData.time
                                            font.weight: Font.DemiBold
                                        }
                                        Label {
                                            objectName: "entryTitle" + entry.index
                                            Layout.fillWidth: true
                                            text: entry.modelData.title
                                            textFormat: Text.PlainText
                                            wrapMode: Text.Wrap
                                        }
                                        ToolButton {
                                            id: entryAction
                                            objectName: "entryActions" + entry.index
                                            text: "···"
                                            font.pixelSize: 18
                                            Accessible.name: qsTr("Entry actions")
                                            onActiveFocusChanged: if (activeFocus) scheduleList.reveal(entryAction)
                                            onClicked: entryMenu.open()
                                            Menu {
                                                id: entryMenu
                                                MenuItem { text: qsTr("Edit"); onTriggered: editor.edit(entry.modelData, true) }
                                                MenuItem { text: qsTr("Delete"); onTriggered: deletion.confirm(entry.modelData) }
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: win.lineColor
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Focus timer")
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }

                        Label {
                            objectName: "timerTitle"
                            Layout.fillWidth: true
                            text: win.timer.title || qsTr("%1-minute work block").arg(backend.blockMinutes)
                            textFormat: Text.PlainText
                            color: win.mutedColor
                            elide: Text.ElideRight
                        }

                        Label {
                            objectName: "countdown"
                            Layout.fillWidth: true
                            text: win.timer.title ? win.countdown(win.timer.seconds) : win.countdown(backend.blockMinutes * 60)
                            color: win.timer.running ? theme.accent : theme.foreground
                            font.pixelSize: 35
                            font.weight: Font.DemiBold
                        }

                        Label {
                            Layout.fillWidth: true
                            visible: win.timer.finished
                            text: qsTr("Focus time complete")
                            wrapMode: Text.Wrap
                            color: win.mutedColor
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: !!win.timer.title
                            Button {
                                visible: win.timerBusy
                                text: win.timer.betweenBlocks ? qsTr("Next block")
                                      : win.timer.running ? qsTr("Pause") : qsTr("Resume")
                                onClicked: {
                                    if (win.timer.betweenBlocks)
                                        win.timer.nextBlock()
                                    else if (win.timer.running)
                                        win.timer.pause()
                                    else
                                        win.timer.resume()
                                }
                            }
                            Button {
                                text: qsTr("Reset")
                                onClicked: win.timer.reset()
                            }
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: calendar
        objectName: "calendar"
        anchors.centerIn: Overlay.overlay
        title: qsTr("Choose date")
        modal: true
        width: 345
        standardButtons: Dialog.Cancel
        Material.roundedScale: theme.radius
        background: Rectangle { color: theme.background; border.color: win.lineColor; radius: theme.radius }

        property date month: new Date()
        property string problem: ""

        function showDay() {
            month = win.localDate(win.day.getFullYear(), win.day.getMonth(), 1)
            calendarInput.text = backend.selectedDate
            problem = ""
            open()
        }

        function shiftMonth(amount) {
            month = win.localDate(month.getFullYear(), month.getMonth() + amount, 1)
        }

        function choose(date) {
            if (backend.selectDate(date))
                close()
            else
                problem = backend.error
        }

        onOpened: {
            calendarInput.forceActiveFocus()
            calendarInput.selectAll()
        }
        onClosed: backend.clearInputError()

        ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            RowLayout {
                Layout.fillWidth: true

                TextField {
                    id: calendarInput
                    objectName: "calendarInput"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Date (YYYY-MM-DD)")
                    selectByMouse: true
                    onAccepted: calendar.choose(text)
                }
                Button {
                    text: qsTr("Go")
                    onClicked: calendar.choose(calendarInput.text)
                }
            }

            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: calendar.problem
                wrapMode: Text.Wrap
                color: theme.colors.red || theme.foreground
            }

            RowLayout {
                Layout.fillWidth: true
                ToolButton {
                    text: win.rightToLeft ? "›" : "‹"
                    Accessible.name: qsTr("Previous month")
                    onClicked: calendar.shiftMonth(-1)
                }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: grid.title
                    font.weight: Font.DemiBold
                }
                ToolButton {
                    text: win.rightToLeft ? "‹" : "›"
                    Accessible.name: qsTr("Next month")
                    onClicked: calendar.shiftMonth(1)
                }
            }

            DayOfWeekRow { Layout.fillWidth: true; locale: grid.locale }
            MonthGrid {
                id: grid
                objectName: "calendarGrid"
                Layout.fillWidth: true
                year: calendar.month.getFullYear()
                month: calendar.month.getMonth()
                locale: {
                    const language = translator.language
                    return Qt.locale()
                }
                onClicked: function(date) {
                    if (date.getFullYear() === grid.year && date.getMonth() === grid.month)
                        calendar.choose(Qt.formatDate(date, "yyyy-MM-dd"))
                }
            }
        }
    }

    Dialog {
        id: editor
        objectName: "editor"
        anchors.centerIn: Overlay.overlay
        title: entry ? (original.id ? qsTr("Edit entry") : qsTr("Add entry")) : qsTr("Edit task")
        modal: true
        width: 356
        Material.roundedScale: theme.radius
        background: Rectangle { color: theme.background; border.color: win.lineColor; radius: theme.radius }

        property bool entry: false
        property var original: ({})
        property int movedSlot: 0
        property string problem: ""

        function edit(item, scheduled) {
            entry = scheduled
            original = item
            movedSlot = 0
            titleField.text = item.title || ""
            dateField.text = item.date || backend.selectedDate
            timeField.text = item.time || ""
            durationField.text = item.minutes ? Number(item.minutes).toLocaleString(Qt.locale(durationValidator.locale), "f", 0) : ""
            problem = ""
            open()
        }

        function save() {
            let minutes = 0
            if (!entry && durationField.text.length) {
                try {
                    minutes = durationField.acceptableInput
                        ? Number.fromLocaleString(Qt.locale(durationValidator.locale), durationField.text)
                        : NaN
                } catch (error) {
                    minutes = NaN
                }
                if (!Number.isInteger(minutes)) {
                    problem = qsTr("Enter a duration between 0 and 1440 minutes.")
                    return
                }
            }
            const saved = entry
                ? backend.saveEntry(original.id || "", titleField.text, dateField.text, timeField.text)
                : backend.editTask(original.id, titleField.text, dateField.text, minutes)
            if (saved) {
                if (!entry && dateField.text.trim() !== original.date)
                    movedSlot = original.slot
                close()
            } else {
                problem = backend.error
            }
        }

        onOpened: titleField.forceActiveFocus()
        onClosed: {
            backend.clearInputError()
            if (movedSlot > 0)
                win.focusNearTask(movedSlot - 1)
        }

        contentItem: ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: titleField
                objectName: "itemTitle"
                Layout.fillWidth: true
                placeholderText: qsTr("Title")
                selectByMouse: true
                onAccepted: editor.save()
            }
            TextField {
                id: dateField
                objectName: "itemDate"
                Layout.fillWidth: true
                placeholderText: qsTr("Date (YYYY-MM-DD)")
                selectByMouse: true
                onAccepted: editor.save()
            }
            TextField {
                id: timeField
                objectName: "entryTime"
                visible: editor.entry
                Layout.fillWidth: true
                placeholderText: qsTr("Time (HH:MM)")
                selectByMouse: true
                onAccepted: editor.save()
            }
            TextField {
                id: durationField
                objectName: "taskDuration"
                visible: !editor.entry
                Layout.fillWidth: true
                placeholderText: qsTr("Estimated minutes")
                validator: IntValidator {
                    id: durationValidator
                    bottom: 0
                    top: 1440
                    locale: {
                        const language = translator.language
                        return Qt.locale().name
                    }
                }
                selectByMouse: true
                onAccepted: editor.save()
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: editor.problem
                wrapMode: Text.Wrap
                color: theme.colors.red || theme.foreground
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: editor.close() }
                Button {
                    objectName: "saveItemButton"
                    text: qsTr("Save")
                    enabled: editor.entry || durationField.acceptableInput || !durationField.text.length
                    onClicked: editor.save()
                }
            }
        }
    }

    Dialog {
        id: deletion
        objectName: "deletion"
        anchors.centerIn: Overlay.overlay
        title: qsTr("Delete item?")
        modal: true
        width: 340
        Material.roundedScale: theme.radius
        background: Rectangle { color: theme.background; border.color: win.lineColor; radius: theme.radius }
        property var pending: ({})
        property int deletedSlot: 0

        function confirm(item) {
            pending = item
            deletedSlot = 0
            open()
        }

        onClosed: {
            if (deletedSlot > 0)
                win.focusNearTask(deletedSlot - 1)
        }

        contentItem: ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            Label {
                objectName: "deleteTitle"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
                text: deletion.pending.title || ""
                textFormat: Text.PlainText
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button {
                    objectName: "cancelDeletion"
                    text: qsTr("Cancel")
                    onClicked: deletion.close()
                }
                Button {
                    objectName: "confirmDeletion"
                    text: qsTr("Delete")
                    onClicked: {
                        if (backend.removeItem(deletion.pending.id))
                            deletion.deletedSlot = deletion.pending.slot
                        deletion.close()
                    }
                }
            }
        }
    }

    TemplatesDialog {
        id: templates
        rightToLeft: win.rightToLeft
    }

    Dialog {
        id: settings
        objectName: "settings"
        anchors.centerIn: Overlay.overlay
        title: qsTr("Settings")
        modal: true
        width: 345
        Material.roundedScale: theme.radius
        background: Rectangle { color: theme.background; border.color: win.lineColor; radius: theme.radius }
        property string problem: ""

        onAboutToShow: {
            blockLength.value = backend.blockMinutes
            taskLimit.value = backend.dailyTaskLimit
            priorityCount.value = backend.topPriorityCount
            problem = ""
        }
        onClosed: backend.clearInputError()

        contentItem: ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label { text: qsTr("Work block length in minutes") }
            SpinBox {
                id: blockLength
                objectName: "blockLength"
                Layout.fillWidth: true
                from: 1
                to: 1440
                editable: true
                Accessible.name: qsTr("Work block length in minutes")
            }
            Label { text: qsTr("Daily work task limit") }
            SpinBox {
                id: taskLimit
                objectName: "dailyTaskLimit"
                Layout.fillWidth: true
                from: 1
                to: backend.maximumTaskLimit
                editable: true
                Accessible.name: qsTr("Daily work task limit")
            }
            Label { text: qsTr("Top priorities") }
            SpinBox {
                id: priorityCount
                objectName: "topPriorityCount"
                Layout.fillWidth: true
                from: 0
                to: taskLimit.value
                editable: true
                Accessible.name: qsTr("Top priorities")
            }
            Label {
                Layout.fillWidth: true
                text: settings.problem
                visible: text.length > 0
                wrapMode: Text.Wrap
                color: theme.colors.red || theme.foreground
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); onClicked: settings.close() }
                Button {
                    objectName: "saveSettings"
                    text: qsTr("Save")
                    onClicked: {
                        if (backend.setSettings(blockLength.value, taskLimit.value, priorityCount.value))
                            settings.close()
                        else
                            settings.problem = backend.error
                    }
                }
            }
        }
    }

    Dialog {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        title: qsTr("Keyboard shortcuts")
        modal: true
        width: 410
        standardButtons: Dialog.Close
        Material.roundedScale: theme.radius
        background: Rectangle { color: theme.background; border.color: win.lineColor; radius: theme.radius }

        ColumnLayout {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { key: "Ctrl+N", action: qsTr("Focus the add field") },
                    { key: "Enter", action: qsTr("Add the typed task") },
                    { key: "↑ / ↓", action: qsTr("Move between tasks") },
                    { key: "Space", action: qsTr("Toggle the focused checkbox") },
                    { key: "F2", action: qsTr("Edit the selected task") },
                    { key: "Delete", action: qsTr("Delete the selected task") },
                    { key: "Ctrl+,", action: qsTr("Open settings") },
                    { key: "Ctrl+Q", action: qsTr("Quit") }
                ]
                RowLayout {
                    required property var modelData
                    Label {
                        Layout.preferredWidth: 82
                        text: modelData.key
                        font.weight: Font.DemiBold
                    }
                    Label { text: modelData.action }
                }
            }
        }
    }

    Component.onCompleted: taskInput.forceActiveFocus()
}
