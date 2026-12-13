#include <QDir>
#include <QFile>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

void click(QQuickWindow *window, QQuickItem *control) {
    const QPointF center(control->width() / 2, control->height() / 2);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, control->mapToScene(center).toPoint());
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class TickletTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void plansSevenFixedSlotsAndSeparateEntries() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        QVERIFY(backend.selectDate("2027-01-14"));
        for (int i = 1; i <= 7; ++i)
            QVERIFY(backend.addTask(QString("Task %1").arg(i)));

        const QVariantMap first = backend.tasks().first().toMap();
        const QString firstId = first.value("id").toString();
        QVERIFY(backend.toggleTask(firstId));
        QCOMPARE(backend.tasks().first().toMap().value("done").toBool(), true);
        QVERIFY(!backend.addTask("An eighth task"));
        QVERIFY(!backend.error().isEmpty());
        backend.shiftDay(1);
        QVERIFY(backend.error().isEmpty());
        backend.shiftDay(-1);
        QVERIFY(backend.toggleTask(firstId));
        QCOMPARE(backend.tasks().first(), QVariant(first));

        QVERIFY(backend.editTask(firstId, "Writing", "2027-01-14", 90));
        QVERIFY(backend.moveTask(firstId, 2));
        QCOMPARE(backend.tasks().at(1).toMap().value("id").toString(), firstId);
        QVERIFY(backend.saveEntry({}, "Dentist appointment", "2027-01-14", "10:30"));
        QVERIFY(backend.saveEntry({}, "Breakfast", "2027-01-14", "08:00"));
        QCOMPARE(backend.schedule().first().toMap().value("title").toString(), "Breakfast");
        QVERIFY(backend.selectDate("2027-01-15"));
        QVERIFY(backend.tasks().first().toMap().isEmpty());
        QVERIFY(backend.schedule().isEmpty());

        Backend reopened(path);
        QVERIFY(reopened.selectDate("2027-01-14"));
        QCOMPARE(reopened.tasks().at(1).toMap().value("title").toString(), "Writing");
        QCOMPARE(reopened.tasks().at(1).toMap().value("minutes").toInt(), 90);
        QCOMPARE(reopened.schedule().last().toMap().value("title").toString(), "Dentist appointment");
    }

    void rejectsMalformedDatesInAllDayOperations() {
        QTemporaryDir dir;
        Backend backend(dir.filePath("tasks.json"));
        QVERIFY(backend.selectDate("2027-01-14"));
        QVERIFY(backend.addTask("Writing"));
        const auto first = backend.tasks().first();
        const QString id = first.toMap().value("id").toString();

        for (const QString &invalid : {QString("2027-01-14suffix"), QString("2027/01/14"), QString("2027-02-29")}) {
            QVERIFY(!backend.selectDate(invalid));
            QVERIFY(!backend.editTask(id, "Changed", invalid, 30));
            QVERIFY(!backend.saveEntry({}, "Dentist", invalid, "10:30"));
        }
        QCOMPARE(backend.selectedDate(), "2027-01-14");
        QCOMPARE(backend.tasks().first(), first);
        QVERIFY(backend.schedule().isEmpty());
    }

    void weeklyTemplatesCopyWorkAndReassignSelectedWeekdays() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        QVERIFY(backend.selectDate("2027-01-03"));
        QVERIFY(backend.addTask("Writing"));
        QVERIFY(backend.addTask("Reading"));
        const QString writing = backend.tasks().first().toMap().value("id").toString();
        QVERIFY(backend.editTask(writing, "Writing", "2027-01-03", 90));
        QVERIFY(backend.toggleTask(writing));
        QVERIFY(backend.moveTask(writing, 3));
        QVERIFY(backend.saveEntry({}, "Source appointment", "2027-01-03", "10:00"));
        QVERIFY(backend.saveEntry({}, "Monday appointment", "2027-01-04", "11:00"));
        QVERIFY(backend.saveTemplate({}, "Deep work", {1, 5}, backend.templateTasksFromSelectedDate()));
        const QString deepWork = backend.workTemplates().first().toMap().value("id").toString();

        QVERIFY(backend.selectDate("2027-01-04"));
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Reading");
        const auto copiedWriting = backend.tasks().at(1).toMap();
        QCOMPARE(copiedWriting.value("title").toString(), "Writing");
        QCOMPARE(copiedWriting.value("minutes").toInt(), 90);
        QVERIFY(!copiedWriting.value("done").toBool());
        QVERIFY(copiedWriting.value("id").toString() != writing);
        QCOMPARE(backend.schedule().size(), 1);
        QCOMPARE(backend.schedule().first().toMap().value("title").toString(), "Monday appointment");

        QVERIFY(backend.selectDate("2027-01-05"));
        QVERIFY(backend.tasks().first().toMap().isEmpty());
        QVERIFY(backend.addTask("Planning"));
        QVERIFY(backend.saveTemplate({}, "Plan the week", {1}, backend.templateTasksFromSelectedDate()));
        QCOMPARE(backend.workTemplates().first().toMap().value("id").toString(), deepWork);
        QCOMPARE(backend.workTemplates().first().toMap().value("weekdays").toList(), QVariantList({5}));
        QCOMPARE(backend.workTemplates().last().toMap().value("weekdays").toList(), QVariantList({1}));

        Backend reopened(path);
        QVERIFY(reopened.selectDate("2027-01-04"));
        QCOMPARE(reopened.tasks().at(1).toMap(), copiedWriting);
        QVERIFY(reopened.selectDate("2027-01-11"));
        QCOMPARE(reopened.tasks().first().toMap().value("title").toString(), "Planning");
        QVERIFY(reopened.selectDate("2027-01-15"));
        QCOMPARE(reopened.tasks().first().toMap().value("title").toString(), "Reading");
    }

    void editsTemplateTasksWithoutChangingPreparedDates() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        const QVariantMap writing{{"title", "Writing"}, {"minutes", 90}};
        const QVariantMap reading{{"title", "Reading"}, {"minutes", 0}};
        QVERIFY(backend.selectDate("2027-01-03"));
        QVERIFY(backend.saveTemplate({}, "Deep work", {1}, {writing, reading}));
        const QString id = backend.workTemplates().first().toMap().value("id").toString();
        QVERIFY(backend.selectDate("2027-01-04"));
        const QVariantList prepared = backend.tasks();
        QCOMPARE(prepared.first().toMap().value("title").toString(), "Writing");

        const QVariantMap invalid{{"title", "Invalid"}, {"minutes", 1.5}};
        QVERIFY(!backend.saveTemplate(id, "Invalid", {2}, {invalid}));
        QCOMPARE(backend.workTemplates().first().toMap().value("weekdays").toList(), QVariantList({1}));

        const QVariantMap review{{"title", "  Review  "}, {"minutes", 25}};
        QVERIFY(backend.saveTemplate(id, "Deep work", {1}, {reading, review}));
        QCOMPARE(backend.tasks(), prepared);

        Backend reopened(path);
        QVERIFY(reopened.selectDate("2027-01-11"));
        const QVariantMap trimmedReview{{"title", "Review"}, {"minutes", 25}};
        QCOMPARE(reopened.templateTasksFromSelectedDate(), QVariantList({reading, trimmedReview}));
        QVERIFY(reopened.selectDate("2027-01-04"));
        QCOMPARE(reopened.tasks(), prepared);
    }

    void appliesTemplateChangesToFutureDatesByChoice() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        const QDate today = QDate::currentDate();
        const auto date = [&](int offset) { return today.addDays(offset).toString(Qt::ISODate); };
        const QList<int> weekdays{today.dayOfWeek()};
        const QVariantMap oldTask{{"title", "Previous template"}, {"minutes", 0}};
        const QVariantMap newTask{{"title", "New template"}, {"minutes", 50}};
        const QVariantMap revisedTask{{"title", "Revised template"}, {"minutes", 25}};
        QVERIFY(backend.saveTemplate({}, "Previous", weekdays, {oldTask}));
        QVERIFY(backend.selectDate(date(-7)));
        const QVariantList pastTasks = backend.tasks();
        QVERIFY(backend.selectDate(date(0)));
        const QVariantList todayTasks = backend.tasks();
        QVERIFY(backend.selectDate(date(7)));
        QVERIFY(backend.toggleTask(backend.tasks().first().toMap().value("id").toString()));
        QVERIFY(backend.addTask("Manual task"));
        QVERIFY(backend.saveEntry({}, "Appointment", date(7), "11:00"));
        const QVariantList occupiedTasks = backend.tasks();
        const QVariantList appointment = backend.schedule();
        QVERIFY(backend.selectDate(date(14)));
        QVERIFY(backend.startCustomDay(true));
        QVERIFY(backend.selectDate(date(8)));
        QVERIFY(backend.addTask("Different weekday"));
        const QVariantList otherTasks = backend.tasks();

        QCOMPARE(backend.templateOverrideDates({}, "New", weekdays, {newTask}).toStringList(),
                 QStringList({date(7)}));
        QVERIFY(backend.saveTemplate({}, "New", weekdays, {newTask}, false));
        const QString id = backend.workTemplates().last().toMap().value("id").toString();
        QVERIFY(backend.selectDate(date(7)));
        QCOMPARE(backend.tasks(), occupiedTasks);
        QVERIFY(backend.selectDate(date(14)));
        QCOMPARE(backend.templateTasksFromSelectedDate(), QVariantList({newTask}));
        QCOMPARE(backend.templateOverrideDates(id, "Renamed", weekdays, {newTask}).toStringList(), QStringList());
        QCOMPARE(backend.templateOverrideDates(id, "Revised", weekdays, {revisedTask}).toStringList(),
                 QStringList({date(7), date(14)}));

        QVERIFY(backend.setSettings(50, 1, 1));
        QVERIFY(!backend.saveTemplate(id, "Too many", weekdays, {newTask, revisedTask}, true));
        QCOMPARE(backend.templateTasksFromSelectedDate(), QVariantList({newTask}));
        QVERIFY(backend.saveTemplate(id, "Revised", weekdays, {revisedTask}, true));
        Backend reopened(path);
        QVERIFY(reopened.selectDate(date(7)));
        QCOMPARE(reopened.templateTasksFromSelectedDate(), QVariantList({revisedTask}));
        QVERIFY(!reopened.tasks().first().toMap().value("done").toBool());
        QCOMPARE(reopened.schedule(), appointment);
        for (const int offset : {14, 21}) {
            QVERIFY(reopened.selectDate(date(offset)));
            QCOMPARE(reopened.templateTasksFromSelectedDate(), QVariantList({revisedTask}));
        }
        QVERIFY(reopened.selectDate(date(-7)));
        QCOMPARE(reopened.tasks().first(), pastTasks.first());
        QVERIFY(reopened.selectDate(date(0)));
        QCOMPARE(reopened.tasks().first(), todayTasks.first());
        QVERIFY(reopened.selectDate(date(8)));
        QCOMPARE(reopened.tasks().first(), otherTasks.first());
    }

    void templatesRespectLimitsAndPreparedDates() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        QVERIFY(backend.selectDate("2027-01-04"));
        QVERIFY(backend.addTask("Already booked"));
        QVERIFY(backend.selectDate("2027-01-03"));
        QVERIFY(backend.addTask("First"));
        QVERIFY(backend.addTask("Second"));
        QVERIFY(backend.saveTemplate({}, "Monday", {1}, backend.templateTasksFromSelectedDate()));
        const QString id = backend.workTemplates().first().toMap().value("id").toString();

        QVERIFY(backend.setSettings(50, 1, 1));
        QVERIFY(backend.selectDate("2027-01-11"));
        QVERIFY(backend.tasks().first().toMap().isEmpty());
        QVERIFY(!backend.loadTemplate(id, false));
        QVERIFY(backend.tasks().first().toMap().isEmpty());
        QVERIFY(backend.setSettings(50, 2, 1));
        QVERIFY(backend.selectDate("2027-01-11"));
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "First");
        QVERIFY(backend.removeItem(backend.tasks().at(1).toMap().value("id").toString()));
        QVERIFY(backend.removeItem(backend.tasks().first().toMap().value("id").toString()));

        QVERIFY(backend.selectDate("2027-01-04"));
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Already booked");
        QVERIFY(!backend.loadTemplate(id, false));
        QVERIFY(!backend.startCustomDay(false));
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Already booked");
        QVERIFY(backend.saveEntry({}, "Appointment", "2027-01-04", "12:30"));
        QVERIFY(backend.loadTemplate(id, true));
        QCOMPARE(backend.tasks().at(1).toMap().value("title").toString(), "Second");
        QCOMPARE(backend.schedule().size(), 1);
        QVERIFY(backend.startCustomDay(true));

        Backend reopened(path);
        QVERIFY(reopened.selectDate("2027-01-04"));
        QVERIFY(reopened.tasks().first().toMap().isEmpty());
        QCOMPARE(reopened.schedule().size(), 1);
        QVERIFY(reopened.selectDate("2027-01-11"));
        QVERIFY(reopened.tasks().first().toMap().isEmpty());
        QVERIFY(reopened.selectDate("2027-01-12"));
        QVERIFY(reopened.loadTemplate(id, false));
        QCOMPARE(reopened.tasks().first().toMap().value("title").toString(), "First");
    }

    void preservesNumberedTasksWhenLoweringDailyLimits() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        QVERIFY(write(path, R"({
            "version": 1,
            "blockMinutes": 45,
            "items": [{
                "id": "legacy", "title": "Already saved", "date": "2027-01-14",
                "slot": 7, "minutes": 0, "done": true
            }]
        })"));
        Backend backend(path);
        QVERIFY(backend.selectDate("2027-01-14"));
        QCOMPARE(backend.blockMinutes(), 45);
        QCOMPARE(backend.dailyTaskLimit(), 7);
        QCOMPARE(backend.topPriorityCount(), 3);
        const auto legacy = backend.tasks().at(6);

        QVERIFY(backend.setSettings(30, 10, 4));
        QCOMPARE(backend.tasks().size(), 10);
        QCOMPARE(backend.topPriorityCount(), 4);
        QVERIFY(backend.addTask("First"));
        const QString firstId = backend.tasks().first().toMap().value("id").toString();
        QVERIFY(backend.addTask("Tenth"));
        const QString tenthId = backend.tasks().at(1).toMap().value("id").toString();
        QVERIFY(backend.moveTask(tenthId, 10));

        QVERIFY(backend.setSettings(30, 2, 4));
        QCOMPARE(backend.topPriorityCount(), 2);
        QVERIFY(!backend.addTask("A free slot but a full day"));
        QVERIFY(!backend.moveTask(tenthId, 9));
        QVERIFY(backend.saveEntry({}, "Dentist", "2027-01-14", "10:30"));

        Backend reopened(path);
        QVERIFY(reopened.selectDate("2027-01-14"));
        QCOMPARE(reopened.blockMinutes(), 30);
        QCOMPARE(reopened.dailyTaskLimit(), 2);
        QCOMPARE(reopened.topPriorityCount(), 2);
        QCOMPARE(reopened.tasks().at(6), legacy);
        QCOMPARE(reopened.tasks().at(9).toMap().value("id").toString(), tenthId);
        QCOMPARE(reopened.schedule().first().toMap().value("title").toString(), "Dentist");
        QVERIFY(reopened.removeItem("legacy"));
        QVERIFY(!reopened.addTask("Still full"));
        QVERIFY(reopened.removeItem(firstId));
        QVERIFY(reopened.addTask("A free place"));
        QCOMPARE(reopened.tasks().first().toMap().value("title").toString(), "A free place");
        QVERIFY(!reopened.addTask("Full again"));
        QVERIFY(!reopened.setSettings(30, 0, 0));
        QVERIFY(!reopened.setSettings(30, reopened.maximumTaskLimit() + 1, 0));
        QVERIFY(reopened.setSettings(30, 2, 0));
        const Backend withoutPriorities(path);
        QCOMPARE(withoutPriorities.dailyTaskLimit(), 2);
        QCOMPARE(withoutPriorities.topPriorityCount(), 0);
    }

    void protectsUnreadableAndNewerData() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend first(path);
        Backend second(path);
        QVERIFY(first.addTask("Saved by the first window"));
        QVERIFY(!second.addTask("Stale write"));
        QVERIFY(second.tasks().first().toMap().isEmpty());
        const QString storageError = second.error();
        QVERIFY(!storageError.isEmpty());
        QVERIFY(!second.selectDate("bad input"));
        QVERIFY(second.error() != storageError);
        QVERIFY(second.selectDate("2027-01-15"));
        QCOMPARE(second.error(), storageError);

        Backend loaded(path);
        QCOMPARE(loaded.tasks().first().toMap().value("title").toString(), "Saved by the first window");

        const QByteArray damaged = "not valid JSON";
        QVERIFY(write(path, damaged));
        Backend invalid(path);
        QVERIFY(!invalid.addTask("Would overwrite damaged data"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), damaged);
    }

    void distinguishesLockContentionFromUnwritableStorage() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        QVERIFY(backend.addTask("Saved task"));

        QLockFile otherWindow(path + ".lock");
        QVERIFY(otherWindow.tryLock(0));
        QVERIFY(!backend.addTask("Would write while locked"));
        QCOMPARE(backend.error(), "The planner is being saved by another window. Try again.");
        otherWindow.unlock();

        const auto permissions = QFile::permissions(dir.path());
        QVERIFY(QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        if (QFileInfo(dir.path()).isWritable()) {
            QVERIFY(QFile::setPermissions(dir.path(), permissions));
            QSKIP("The current user can write to a read-only directory.");
        }
        const bool saved = backend.addTask("Would write to a read-only directory");
        QVERIFY(QFile::setPermissions(dir.path(), permissions));
        QVERIFY(!saved);
        QCOMPARE(backend.error(), "Could not save your changes.");
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Saved task");
        QVERIFY(backend.tasks().at(1).toMap().isEmpty());
    }

    void savesBlockLengthAndStartsTheFirstBlock() {
        QTemporaryDir dir;
        const QString path = dir.filePath("tasks.json");
        Backend backend(path);
        QCOMPARE(backend.blockMinutes(), 50);
        QVERIFY(backend.setSettings(45, backend.dailyTaskLimit(), backend.topPriorityCount()));
        QVERIFY(backend.addTask("Writing"));
        const QString id = backend.tasks().first().toMap().value("id").toString();
        QVERIFY(backend.editTask(id, "Writing", backend.selectedDate(), 90));

        Backend reopened(path);
        QCOMPARE(reopened.blockMinutes(), 45);
        QVERIFY(reopened.startFocus(id));
        QCOMPARE(reopened.focusTimer()->title(), "Writing");
        QCOMPARE(reopened.focusTimer()->seconds(), 45 * 60);
        QVERIFY(reopened.focusTimer()->running());
        QVERIFY(!reopened.startFocus(id));
    }

    void countsDownAPartialFinalBlock() {
        FocusTimer timer;
        QVERIFY(timer.start("Writing", 3, 2));
        QCOMPARE(timer.seconds(), 2);
        timer.pause();
        QVERIFY(timer.paused());
        QCOMPARE(timer.seconds(), 2);
        timer.resume();
        QVERIFY(timer.running());
        QTRY_VERIFY_WITH_TIMEOUT(timer.betweenBlocks(), 3600);
        QCOMPARE(timer.seconds(), 0);

        timer.nextBlock();
        QCOMPARE(timer.seconds(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(timer.finished(), 2600);
        timer.reset();
        QVERIFY(timer.title().isEmpty());
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void managesTemplateAssignmentsAndDayOverridesInTheWindow() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("tasks.json"));
        QVERIFY(backend.selectDate("2027-01-03"));
        QVERIFY(backend.addTask("Writing"));
        QVERIFY(backend.saveEntry({}, "Appointment", "2027-01-03", "10:00"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(790, 500);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *openTemplates = item(window->contentItem(), "templatesButton");
        auto *dialog = window->findChild<QObject *>("templates");
        auto *editor = window->findChild<QObject *>("templateEditor");
        QVERIFY(openTemplates && dialog && editor);
        click(window, openTemplates);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *newTemplate = item(window->contentItem(), "newTemplate");
        QVERIFY(newTemplate);
        click(window, newTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *name = item(window->contentItem(), "templateName");
        auto *monday = item(window->contentItem(), "templateWeekday1");
        auto *friday = item(window->contentItem(), "templateWeekday5");
        auto *save = item(window->contentItem(), "saveTemplate");
        auto *copy = item(window->contentItem(), "copyTemplateTasks");
        auto *add = item(window->contentItem(), "addTemplateTask");
        QVERIFY(name && monday && friday && save && copy && add);
        QVERIFY(!item(window->contentItem(), "templateTaskTitle0"));
        click(window, copy);
        auto *copiedTitle = item(window->contentItem(), "templateTaskTitle0");
        QVERIFY(copiedTitle);
        QCOMPARE(copiedTitle->property("text").toString(), "Writing");
        QVERIFY(!item(window->contentItem(), "templateTaskTitle1"));
        auto *mondayLabel = monday->property("contentItem").value<QQuickItem *>();
        QVERIFY(mondayLabel && mondayLabel->implicitHeight() > 0);
        QVERIFY(mondayLabel->height() >= mondayLabel->implicitHeight());
        name->setProperty("text", "Work plan January — Europe");
        monday->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        friday->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        click(window, save);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.workTemplates().first().toMap().value("weekdays").toList(), QVariantList({1, 5}));

        click(window, openTemplates);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *editTemplate = item(window->contentItem(), "editTemplate");
        auto *picker = item(window->contentItem(), "templatePicker");
        QVERIFY(editTemplate && picker);
        click(window, editTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *assignment = item(window->contentItem(), "templateAssignment1");
        QVERIFY(assignment);
        monday->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(assignment->property("text").toString(), "Clears assignment to Work plan January — Europe");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTRY_VERIFY(editTemplate->hasActiveFocus());
        QCOMPARE(backend.workTemplates().first().toMap().value("weekdays").toList(), QVariantList({1, 5}));

        QVERIFY(backend.saveTemplate({}, "Work plan January — Americas", {2}, backend.templateTasksFromSelectedDate()));
        QVERIFY(backend.addTask("Reading"));
        click(window, newTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());
        QVERIFY(!item(window->contentItem(), "templateTaskTitle0"));
        name->setProperty("text", "Evening tasks");
        click(window, add);
        auto *firstTitle = item(window->contentItem(), "templateTaskTitle0");
        QVERIFY(firstTitle);
        QTRY_VERIFY(firstTitle->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_X);
        click(window, add);
        auto *secondTitle = item(window->contentItem(), "templateTaskTitle1");
        QVERIFY(secondTitle);
        QTRY_VERIFY(secondTitle->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Y);
        auto *secondDuration = item(window->contentItem(), "templateTaskDuration1");
        QVERIFY(secondDuration);
        click(window, secondDuration);
        QTest::keyClick(window, Qt::Key_2);
        QTest::keyClick(window, Qt::Key_5);
        click(window, add);
        auto *thirdTitle = item(window->contentItem(), "templateTaskTitle2");
        auto *removeThird = item(window->contentItem(), "removeTemplateTask2");
        auto *moveSecond = item(window->contentItem(), "moveTemplateTaskUp1");
        QVERIFY(thirdTitle && removeThird && moveSecond);
        QTRY_VERIFY(thirdTitle->hasActiveFocus());
        click(window, removeThird);
        click(window, moveSecond);
        auto *movedTitle = item(window->contentItem(), "templateTaskTitle0");
        QVERIFY(movedTitle);
        QCOMPARE(movedTitle->property("text").toString(), "y");
        auto *tuesdayAssignment = item(window->contentItem(), "templateAssignment2");
        auto *tuesday = item(window->contentItem(), "templateWeekday2");
        QVERIFY(assignment && tuesdayAssignment && tuesday);
        QCOMPARE(assignment->property("text").toString(), "Assigned to Work plan January — Europe");
        monday->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(tuesday->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(assignment->property("text").toString(), "Replaces Work plan January — Europe");
        QCOMPARE(tuesdayAssignment->property("text").toString(), "Replaces Work plan January — Americas");
        QVERIFY(!assignment->property("truncated").toBool());
        QVERIFY(!tuesdayAssignment->property("truncated").toBool());
        click(window, save);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.workTemplates().first().toMap().value("weekdays").toList(), QVariantList({5}));
        QVERIFY(backend.workTemplates().at(1).toMap().value("weekdays").toList().isEmpty());
        QCOMPARE(backend.workTemplates().last().toMap().value("weekdays").toList(), QVariantList({1, 2}));
        const QVariantMap y{{"title", "y"}, {"minutes", 25}};
        const QVariantMap x{{"title", "x"}, {"minutes", 0}};
        QCOMPARE(backend.workTemplates().last().toMap().value("tasks").toList(), QVariantList({y, x}));

        click(window, openTemplates);
        QTRY_VERIFY(dialog->property("opened").toBool());
        click(window, editTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *duration = item(window->contentItem(), "templateTaskDuration0");
        QVERIFY(duration);
        click(window, duration);
        QTest::keyClick(window, Qt::Key_4);
        QTest::keyClick(window, Qt::Key_5);
        click(window, save);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("minutes").toInt(), 0);

        click(window, openTemplates);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *useTemplate = item(window->contentItem(), "loadTemplate");
        auto *replacement = dialog->findChild<QObject *>("replaceTemplateDay");
        QVERIFY(useTemplate && replacement);
        const auto contentRight = [dialog] {
            return dialog->property("x").toReal() + dialog->property("width").toReal()
                - dialog->property("rightPadding").toReal();
        };
        QTRY_VERIFY(picker->mapToScene(QPointF(picker->width(), 0)).x() <= contentRight() + 0.5);
        QVERIFY(dialog->property("width").toReal() <= window->width());
        useTemplate->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(replacement->property("opened").toBool());
        auto *confirm = item(window->contentItem(), "confirmTemplateReplacement");
        QVERIFY(confirm);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!replacement->property("visible").toBool());
        QVERIFY(dialog->property("opened").toBool());
        QTRY_VERIFY(useTemplate->hasActiveFocus());
        QCOMPARE(backend.selectedDate(), "2027-01-03");
        QCOMPARE(backend.tasks().at(1).toMap().value("title").toString(), "Reading");

        click(window, useTemplate);
        QTRY_VERIFY(replacement->property("opened").toBool());
        click(window, confirm);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Writing");
        QCOMPARE(backend.tasks().first().toMap().value("minutes").toInt(), 45);
        QVERIFY(backend.tasks().at(1).toMap().isEmpty());

        click(window, openTemplates);
        QTRY_VERIFY(dialog->property("opened").toBool());
        auto *custom = item(window->contentItem(), "customDay");
        QVERIFY(custom);
        click(window, custom);
        QTRY_VERIFY(replacement->property("opened").toBool());
        click(window, confirm);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QVERIFY(backend.tasks().first().toMap().isEmpty());
        QCOMPARE(backend.schedule().first().toMap().value("title").toString(), "Appointment");

        const QString ownName = QString("Weekend planning and preparation for the upcoming week ").repeated(4).trimmed();
        const QString otherName = QString("Recurring work planning and team coordination across shifts ").repeated(4).trimmed();
        const QVariantMap first = backend.workTemplates().first().toMap();
        const QVariantMap second = backend.workTemplates().at(1).toMap();
        QVERIFY(backend.saveTemplate(first.value("id").toString(), ownName, {6, 7}, first.value("tasks").toList()));
        QVERIFY(backend.saveTemplate(second.value("id").toString(), otherName, {1, 2, 3, 4, 5},
                                     second.value("tasks").toList()));
        click(window, openTemplates);
        QTRY_VERIFY(dialog->property("opened").toBool());
        click(window, editTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *sunday = item(window->contentItem(), "templateWeekday7");
        auto *sundayNotice = item(window->contentItem(), "templateAssignment7");
        auto *weekdayScroll = item(window->contentItem(), "templateForm");
        QVERIFY(sunday && sundayNotice && weekdayScroll);

        monday->forceActiveFocus();
        auto *viewport = weekdayScroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(viewport);
        viewport->setProperty("contentY", viewport->property("contentY").toReal()
                              + monday->mapToItem(weekdayScroll, QPointF(0, monday->height())).y() + 10);
        QTRY_VERIFY(monday->mapToItem(weekdayScroll, QPointF(0, monday->height())).y() < 0);
        QVERIFY(monday->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(monday->mapToItem(weekdayScroll, QPointF()).y() >= 0);
        QVERIFY(assignment->property("text").toString().startsWith("Replaces "));

        for (int day = 2; day <= 7; ++day) {
            QTest::keyClick(window, Qt::Key_Tab);
            auto *weekday = item(window->contentItem(), QString("templateWeekday%1").arg(day));
            QVERIFY(weekday && weekday->hasActiveFocus());
            QTRY_VERIFY(weekday->mapToItem(weekdayScroll, QPointF()).y() >= 0);
            QTRY_VERIFY(weekday->mapToItem(weekdayScroll, QPointF(0, weekday->height())).y()
                        <= weekdayScroll->height() + 1);
        }
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(sundayNotice->height() > sunday->height());
        QTRY_VERIFY(sundayNotice->mapToItem(weekdayScroll, QPointF()).y() >= 0);
        QTRY_VERIFY(sundayNotice->mapToItem(weekdayScroll, QPointF(0, sundayNotice->height())).y()
                    <= weekdayScroll->height() + 1);

        auto *saturday = item(window->contentItem(), "templateWeekday6");
        auto *saturdayNotice = item(window->contentItem(), "templateAssignment6");
        QVERIFY(saturday && saturdayNotice && !saturdayNotice->isVisible());
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(saturday->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QTest::keyClick(window, Qt::Key_Tab);
        QVERIFY(sunday->hasActiveFocus());
        QTRY_VERIFY(saturdayNotice->isVisible() && saturdayNotice->height() > saturday->height());
        QTRY_VERIFY(sundayNotice->mapToItem(weekdayScroll, QPointF(0, sundayNotice->height())).y()
                    <= weekdayScroll->height() + 1);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());

        click(window, editTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());
        QTRY_VERIFY(monday->mapToItem(weekdayScroll, QPointF()).y() >= 0);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void confirmsBeforeReplacingFutureWorkInTheWindow() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("tasks.json"));
        const QDate today = QDate::currentDate();
        const QString firstDate = today.addDays(7).toString(Qt::ISODate);
        const QString secondDate = today.addDays(14).toString(Qt::ISODate);
        const QVariantMap currentTask{{"title", "Current work"}, {"minutes", 0}};
        QVERIFY(backend.saveTemplate({}, "Original", {today.dayOfWeek()}, {currentTask}));
        QVERIFY(backend.selectDate(firstDate));
        backend.showToday();

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(790, 500);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *openTemplates = item(window->contentItem(), "templatesButton");
        auto *manager = window->findChild<QObject *>("templates");
        auto *editor = window->findChild<QObject *>("templateEditor");
        auto *confirmation = window->findChild<QObject *>("confirmFutureTemplate");
        QVERIFY(openTemplates && manager && editor && confirmation);
        click(window, openTemplates);
        QTRY_VERIFY(manager->property("opened").toBool());
        auto *newTemplate = item(window->contentItem(), "newTemplate");
        QVERIFY(newTemplate);
        click(window, newTemplate);
        QTRY_VERIFY(editor->property("opened").toBool());

        auto *name = item(window->contentItem(), "templateName");
        auto *copy = item(window->contentItem(), "copyTemplateTasks");
        auto *save = item(window->contentItem(), "saveTemplate");
        auto *weekday = item(window->contentItem(), QString("templateWeekday%1").arg(today.dayOfWeek()));
        QVERIFY(name && copy && save && weekday);
        name->setProperty("text", "Updated");
        click(window, copy);
        auto *title = item(window->contentItem(), "templateTaskTitle0");
        QVERIFY(title);
        title->setProperty("text", "Updated work");
        weekday->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);

        name->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(confirmation->property("opened").toBool());
        auto *dates = item(window->contentItem(), "futureOverrideDates");
        auto *cancel = item(window->contentItem(), "cancelFutureOverride");
        auto *keep = item(window->contentItem(), "keepFutureWork");
        auto *replace = item(window->contentItem(), "overrideFutureWork");
        QVERIFY(dates && cancel && keep && replace);
        QCOMPARE(dates->property("text").toString(), firstDate);
        QTRY_VERIFY(cancel->hasActiveFocus());
        click(window, cancel);
        QTRY_VERIFY(!confirmation->property("visible").toBool());
        QTRY_VERIFY(save->hasActiveFocus());
        QCOMPARE(backend.workTemplates().size(), 1);
        QCOMPARE(title->property("text").toString(), "Updated work");

        click(window, save);
        QTRY_VERIFY(confirmation->property("opened").toBool());
        click(window, keep);
        QTRY_VERIFY(!manager->property("visible").toBool());
        QVERIFY(backend.selectDate(firstDate));
        QCOMPARE(backend.templateTasksFromSelectedDate(), QVariantList({currentTask}));
        QVERIFY(backend.selectDate(secondDate));
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Updated work");
        QStringList affectedDates{firstDate, secondDate};
        for (int week = 3; week <= 12; ++week) {
            const QString day = today.addDays(7 * week).toString(Qt::ISODate);
            QVERIFY(backend.selectDate(day));
            affectedDates.append(day);
        }
        QVERIFY(backend.selectDate(secondDate));

        click(window, openTemplates);
        QTRY_VERIFY(manager->property("opened").toBool());
        auto *picker = item(window->contentItem(), "templatePicker");
        auto *edit = item(window->contentItem(), "editTemplate");
        QVERIFY(picker && edit);
        picker->setProperty("currentIndex", 1);
        click(window, edit);
        QTRY_VERIFY(editor->property("opened").toBool());
        title = item(window->contentItem(), "templateTaskTitle0");
        QVERIFY(title);
        title->setProperty("text", "Revised work");
        click(window, save);
        QTRY_VERIFY(confirmation->property("opened").toBool());
        QCOMPARE(dates->property("text").toString(), affectedDates.join('\n'));

        auto *dateScroll = item(window->contentItem(), "futureOverrideDateList");
        QVERIFY(dateScroll);
        auto *viewport = dateScroll->property("contentItem").value<QQuickItem *>();
        QVERIFY(viewport);
        QTRY_VERIFY(cancel->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        QTRY_VERIFY(dateScroll->hasActiveFocus());
        const qreal top = viewport->property("contentY").toReal();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(viewport->property("contentY").toReal() > top);
        QTest::keyClick(window, Qt::Key_PageDown);
        QTRY_VERIFY(dates->mapToItem(dateScroll, QPointF(0, dates->height())).y() <= dateScroll->height() + 1);
        QTest::keyClick(window, Qt::Key_PageUp);
        QTRY_COMPARE(viewport->property("contentY").toReal(), top);
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_VERIFY(cancel->hasActiveFocus());
        click(window, replace);
        QTRY_VERIFY(!manager->property("visible").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Revised work");
        QVERIFY(backend.selectDate(firstDate));
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Revised work");
        backend.showToday();
        QCOMPARE(backend.templateTasksFromSelectedDate(), QVariantList({currentTask}));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void preservesTemplateEstimatesWhenLanguageChanges() {
        QTemporaryDir dir;
        const QString languagePath = dir.filePath("language");
        QVERIFY(write(languagePath, "en\n"));
        Translator translator(languagePath);
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("tasks.json"));
        const QVariantMap task{{"title", "Long work"}, {"minutes", 1000}};
        QVERIFY(backend.saveTemplate({}, "Deep work", {}, {task}));

        QQmlApplicationEngine engine;
        connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto *openTemplates = item(window->contentItem(), "templatesButton");
        auto *manager = window->findChild<QObject *>("templates");
        auto *editor = window->findChild<QObject *>("templateEditor");
        QVERIFY(openTemplates && manager && editor);
        click(window, openTemplates);
        QTRY_VERIFY(manager->property("opened").toBool());
        auto *edit = item(window->contentItem(), "editTemplate");
        QVERIFY(edit);
        click(window, edit);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *duration = item(window->contentItem(), "templateTaskDuration0");
        auto *save = item(window->contentItem(), "saveTemplate");
        QVERIFY(duration && save);
        QCOMPARE(duration->property("text").toString(), "1,000");

        QVERIFY(write(languagePath, "de\n"));
        QTRY_COMPARE(translator.language(), "de");
        QTRY_COMPARE(duration->property("text").toString(), "1.000");
        click(window, save);
        QTRY_VERIFY(!manager->property("visible").toBool());
        QCOMPARE(backend.workTemplates().first().toMap().value("tasks").toList(), QVariantList({task}));

        click(window, openTemplates);
        QTRY_VERIFY(manager->property("opened").toBool());
        click(window, edit);
        QTRY_VERIFY(editor->property("opened").toBool());
        duration = item(window->contentItem(), "templateTaskDuration0");
        QVERIFY(duration);
        QCOMPARE(duration->property("text").toString(), "1.000");
        duration->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(duration->property("text").toString(), "1.00");
        QVERIFY(!duration->property("acceptableInput").toBool());

        QVERIFY(write(languagePath, "en\n"));
        QTRY_COMPARE(translator.language(), "en");
        QCOMPARE(duration->property("text").toString(), "1.00");
        QTest::keyClick(window, Qt::Key_0);
        QTRY_COMPARE(duration->property("text").toString(), "1,000");

        QVERIFY(write(languagePath, "de\n"));
        QTRY_COMPARE(translator.language(), "de");
        QTRY_COMPARE(duration->property("text").toString(), "1.000");
        QTest::keyClick(window, Qt::Key_End);
        QTest::keyClick(window, Qt::Key_Backspace);
        QCOMPARE(duration->property("text").toString(), "1.00");
        QVERIFY(write(languagePath, "en\n"));
        QTRY_COMPARE(translator.language(), "en");
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
        QInputMethodEvent replacement;
        replacement.setCommitString("1,200");
        QCoreApplication::sendEvent(window, &replacement);
        QTRY_COMPARE(duration->property("text").toString(), "1,200");

        QVERIFY(write(languagePath, "fa\n"));
        QTRY_COMPARE(translator.language(), "fa");
        QTRY_COMPARE(duration->property("text").toString(), QLocale().toString(1200));
        auto *add = item(window->contentItem(), "addTemplateTask");
        QVERIFY(add);
        click(window, add);
        auto *title = item(window->contentItem(), "templateTaskTitle1");
        auto *newDuration = item(window->contentItem(), "templateTaskDuration1");
        QVERIFY(title && newDuration);
        title->setProperty("text", "Short work");
        newDuration->forceActiveFocus();
        const QString localizedMinutes = QLocale().toString(25);
        QCOMPARE(localizedMinutes, QString::fromUtf8("۲۵"));
        QInputMethodEvent input;
        input.setCommitString(localizedMinutes);
        QCoreApplication::sendEvent(window, &input);
        QCOMPARE(newDuration->property("text").toString(), localizedMinutes);
        click(window, save);
        QTRY_VERIFY(!manager->property("visible").toBool());
        const QVariantMap updatedTask{{"title", "Long work"}, {"minutes", 1200}};
        const QVariantMap shortTask{{"title", "Short work"}, {"minutes", 25}};
        QCOMPARE(backend.workTemplates().first().toMap().value("tasks").toList(),
                 QVariantList({updatedTask, shortTask}));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("tasks.json"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        const auto verifyLiteralTitle = [&](const QString &name, const QString &text) {
            auto *label = item(window->contentItem(), name);
            QVERIFY(label);
            QCOMPARE(label->property("text").toString(), text);
            QCOMPARE(label->property("textFormat").toInt(), int(Qt::PlainText));
            QTRY_VERIFY(label->property("contentWidth").toReal() > 0);
        };
        const QString literalTask = "<b></b>";
        auto *input = item(window->contentItem(), "taskInput");
        QVERIFY(input);
        QVERIFY(input->hasActiveFocus());
        input->setProperty("text", literalTask);
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), literalTask);
        QVERIFY(input->property("text").toString().isEmpty());
        verifyLiteralTitle("taskTitle1", literalTask);

        QTest::keyClick(window, Qt::Key_Down);
        auto *first = item(window->contentItem(), "taskCheck1");
        QVERIFY(first);
        QVERIFY(first->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(first->property("checked").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("done").toBool(), true);
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(!first->property("checked").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("done").toBool(), false);

        QTest::keyClick(window, Qt::Key_Delete);
        auto *deletion = window->findChild<QObject *>("deletion");
        QVERIFY(deletion);
        QTRY_VERIFY(deletion->property("opened").toBool());
        verifyLiteralTitle("deleteTitle", literalTask);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!deletion->property("visible").toBool());
        first->forceActiveFocus();

        QTest::keyClick(window, Qt::Key_F2);
        auto *editor = window->findChild<QObject *>("editor");
        QVERIFY(editor);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *duration = item(window->contentItem(), "taskDuration");
        auto *saveTask = item(window->contentItem(), "saveItemButton");
        QVERIFY(duration && saveTask);
        duration->setProperty("text", "1,000");
        QVERIFY(duration->property("acceptableInput").toBool());
        click(window, saveTask);
        QCOMPARE(backend.tasks().first().toMap().value("minutes").toInt(), 1000);
        QTRY_VERIFY(!editor->property("visible").toBool());

        first->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(editor->property("opened").toBool());
        duration->setProperty("text", "1441");
        QVERIFY(!duration->property("acceptableInput").toBool());
        auto *taskTitle = item(window->contentItem(), "itemTitle");
        QVERIFY(taskTitle);
        taskTitle->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Return);
        QVERIFY(editor->property("opened").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("minutes").toInt(), 1000);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());

        auto *start = item(window->contentItem(), "taskTimer1");
        QVERIFY(start);
        click(window, start);
        QVERIFY(backend.focusTimer()->running());
        QCOMPARE(backend.focusTimer()->title(), literalTask);
        verifyLiteralTitle("timerTitle", literalTask);
        backend.focusTimer()->reset();

        QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
        auto *settings = window->findChild<QObject *>("settings");
        QVERIFY(settings);
        QTRY_VERIFY(settings->property("opened").toBool());
        auto *length = item(window->contentItem(), "blockLength");
        auto *limit = item(window->contentItem(), "dailyTaskLimit");
        auto *priorities = item(window->contentItem(), "topPriorityCount");
        auto *saveSettings = item(window->contentItem(), "saveSettings");
        QVERIFY(length && limit && priorities && saveSettings);
        length->setProperty("value", 40);
        limit->setProperty("value", 10);
        priorities->setProperty("value", 4);
        click(window, saveSettings);
        QCOMPARE(backend.blockMinutes(), 40);
        QCOMPARE(backend.dailyTaskLimit(), 10);
        QCOMPARE(backend.topPriorityCount(), 4);
        QTRY_VERIFY(!settings->property("visible").toBool());

        auto *fourthSlot = item(window->contentItem(), "taskSlot4");
        auto *fifthSlot = item(window->contentItem(), "taskSlot5");
        QVERIFY(fourthSlot && fifthSlot);
        QVERIFY(fourthSlot->parentItem()->property("topPriority").toBool());
        QVERIFY(!fifthSlot->parentItem()->property("topPriority").toBool());
        QVERIFY(item(window->contentItem(), "taskSlot10"));
        QVERIFY(backend.addTask("Retained work"));
        const QString retainedId = backend.tasks().at(1).toMap().value("id").toString();
        QVERIFY(backend.moveTask(retainedId, 10));

        QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(settings->property("opened").toBool());
        limit->setProperty("value", 2);
        QTRY_COMPARE(priorities->property("value").toInt(), 2);
        click(window, saveSettings);
        QTRY_VERIFY(!settings->property("visible").toBool());
        QCOMPARE(backend.dailyTaskLimit(), 2);
        QCOMPARE(backend.topPriorityCount(), 2);
        auto *retainedActions = item(window->contentItem(), "taskActions10");
        QVERIFY(retainedActions && retainedActions->isVisible());
        QVERIFY(!item(window->contentItem(), "taskSlot4"));
        retainedActions->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QQuickItem *moveRetainedUp = nullptr;
        QTRY_VERIFY((moveRetainedUp = item(window->contentItem(), "moveTaskUp10")) && moveRetainedUp->isVisible());
        click(window, moveRetainedUp);
        QTRY_COMPARE(backend.tasks().size(), 2);
        QCOMPARE(backend.tasks().at(1).toMap().value("id").toString(), retainedId);
        auto *movedCheck = item(window->contentItem(), "taskCheck2");
        QVERIFY(movedCheck);
        QTRY_VERIFY(movedCheck->hasActiveFocus());
        QVERIFY(backend.removeItem(retainedId));
        QVERIFY(backend.setSettings(40, 7, 3));

        auto *addEntry = item(window->contentItem(), "addEntryButton");
        QVERIFY(addEntry);
        click(window, addEntry);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *title = item(window->contentItem(), "itemTitle");
        auto *time = item(window->contentItem(), "entryTime");
        auto *save = item(window->contentItem(), "saveItemButton");
        QVERIFY(title && time && save);
        title->setProperty("text", "Dentist");
        time->setProperty("text", "invalid");
        click(window, save);
        QVERIFY(editor->property("opened").toBool());
        QVERIFY(!backend.error().isEmpty());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QVERIFY(backend.error().isEmpty());

        click(window, addEntry);
        QTRY_VERIFY(editor->property("opened").toBool());
        const QString literalEntry = "<i></i>";
        title->setProperty("text", literalEntry);
        time->setProperty("text", "10:30");
        click(window, save);
        QCOMPARE(backend.schedule().first().toMap().value("title").toString(), literalEntry);
        QTRY_VERIFY(!editor->property("visible").toBool());
        verifyLiteralTitle("entryTitle0", literalEntry);

        auto *date = item(window->contentItem(), "dateButton");
        auto *calendar = window->findChild<QObject *>("calendar");
        QVERIFY(date && calendar);
        QVERIFY(backend.selectDate("2027-01-01"));
        click(window, date);
        QTRY_VERIFY(calendar->property("opened").toBool());
        auto *grid = item(window->contentItem(), "calendarGrid");
        QVERIFY(grid);
        const auto clickDay = [&](int row, int column) {
            const QPointF cell(grid->width() * (column + 0.5) / 7, grid->height() * (row + 0.5) / 6);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, grid->mapToScene(cell).toPoint());
        };
        // The Thursday before January 1 is blank. The third Thursday is January 14.
        clickDay(0, 4);
        QVERIFY(calendar->property("opened").toBool());
        QCOMPARE(backend.selectedDate(), "2027-01-01");
        clickDay(2, 4);
        QTRY_VERIFY(!calendar->property("visible").toBool());
        QCOMPARE(backend.selectedDate(), "2027-01-14");

        click(window, date);
        QTRY_VERIFY(calendar->property("opened").toBool());
        auto *calendarInput = item(window->contentItem(), "calendarInput");
        QVERIFY(calendarInput && calendarInput->hasActiveFocus());
        calendarInput->setProperty("text", "2027-01-19");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!calendar->property("visible").toBool());
        QCOMPARE(backend.selectedDate(), "2027-01-19");
        backend.showToday();

        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        window->resize(790, 500);
        for (int i = 2; i <= 7; ++i)
            QVERIFY(backend.addTask(QString("Task %1").arg(i)));
        auto *scroll = item(window->contentItem(), "taskScroll");
        auto *last = item(window->contentItem(), "taskCheck7");
        auto *firstSlot = item(window->contentItem(), "taskSlot1");
        auto *lastSlot = item(window->contentItem(), "taskSlot7");
        QVERIFY(scroll && last && firstSlot && lastSlot);
        QTRY_VERIFY(scroll->height() < 400);
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        for (int i = 0; i < 7; ++i)
            QTest::keyClick(window, Qt::Key_Down);
        QVERIFY(last->hasActiveFocus());
        QTRY_VERIFY(lastSlot->mapToItem(scroll, QPointF(0, lastSlot->height())).y() <= scroll->height());
        for (int i = 0; i < 6; ++i)
            QTest::keyClick(window, Qt::Key_Up);
        QVERIFY(first->hasActiveFocus());
        QTRY_VERIFY(firstSlot->mapToItem(scroll, QPointF()).y() >= 0);

        auto *lastActions = item(window->contentItem(), "taskActions7");
        auto *lastTimer = item(window->contentItem(), "taskTimer7");
        QVERIFY(lastActions && lastTimer);
        addEntry->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(lastActions->hasActiveFocus());
        QTRY_VERIFY(lastSlot->mapToItem(scroll, QPointF(0, lastSlot->height())).y() <= scroll->height());
        QTest::keyClick(window, Qt::Key_Backtab, Qt::ShiftModifier);
        QVERIFY(lastTimer->hasActiveFocus());
        QTRY_VERIFY(lastSlot->mapToItem(scroll, QPointF(0, lastSlot->height())).y() <= scroll->height());
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(editor->property("opened").toBool());
        QCOMPARE(taskTitle->property("text").toString(), "Task 7");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());
        lastActions->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(deletion->property("opened").toBool());
        verifyLiteralTitle("deleteTitle", "Task 7");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!deletion->property("visible").toBool());

        auto *sixth = item(window->contentItem(), "taskCheck6");
        QVERIFY(sixth);
        lastActions->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Up);
        QVERIFY(sixth->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Down);
        QVERIFY(last->hasActiveFocus());

        lastTimer->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QVERIFY(backend.focusTimer()->running());
        QCOMPARE(backend.focusTimer()->title(), "Task 7");
        QVERIFY(last->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Up);
        QVERIFY(sixth->hasActiveFocus());
        backend.focusTimer()->reset();

        for (int i = 0; i < 12; ++i)
            QVERIFY(backend.saveEntry({}, QString("Entry %1").arg(i), backend.selectedDate(),
                                      QString("11:%1").arg(i, 2, 10, QLatin1Char('0'))));
        const QString longTitle = QString("Long appointment description. ").repeated(50).trimmed();
        QVERIFY(backend.saveEntry({}, longTitle, backend.selectedDate(), "23:59"));
        auto *scheduleView = item(window->contentItem(), "scheduleList");
        QVERIFY(scheduleView);
        addEntry->forceActiveFocus();
        for (int i = 0; i < 14; ++i) {
            QTest::keyClick(window, Qt::Key_Tab);
            QQuickItem *action = nullptr;
            QTRY_VERIFY((action = item(window->contentItem(), QString("entryActions%1").arg(i))));
            QVERIFY2(action->hasActiveFocus(),
                     qPrintable(QString("Expected entry %1, focused %2")
                                    .arg(i).arg(window->activeFocusItem()->objectName())));
            const qreal center = action->mapToItem(scheduleView, QPointF(0, action->height() / 2)).y();
            QVERIFY(center >= 0 && center <= scheduleView->height());
        }

        const QString firstDay = backend.selectedDate();
        last->forceActiveFocus();
        QTRY_VERIFY(firstSlot->mapToItem(scroll, QPointF()).y() < 0);
        backend.shiftDay(1);
        QTest::keyClick(window, Qt::Key_N, Qt::ControlModifier);
        input->setProperty("text", "Tomorrow's first task");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.tasks().first().toMap().value("title").toString(), "Tomorrow's first task");
        QTRY_VERIFY(firstSlot->mapToItem(scroll, QPointF()).y() >= 0);
        QVERIFY(backend.selectDate(firstDay));

        const QString firstId = backend.tasks().first().toMap().value("id").toString();
        QVERIFY(backend.editTask(firstId, longTitle, backend.selectedDate(), 0));
        first->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(deletion->property("opened").toBool());
        auto *cancel = item(window->contentItem(), "cancelDeletion");
        auto *confirm = item(window->contentItem(), "confirmDeletion");
        QVERIFY(cancel && confirm);
        const QRectF screen(0, 0, window->width(), window->height());
        for (auto *button : {cancel, confirm}) {
            QVERIFY(screen.contains(button->mapToScene(QPointF())));
            QVERIFY(screen.contains(button->mapToScene(QPointF(button->width(), button->height()))));
        }
        click(window, cancel);
        QTRY_VERIFY(!deletion->property("visible").toBool());
        QCOMPARE(backend.tasks().first().toMap().value("id").toString(), firstId);

        first->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_VERIFY(deletion->property("opened").toBool());
        click(window, confirm);
        QTRY_VERIFY(!deletion->property("visible").toBool());
        QVERIFY(backend.tasks().first().toMap().isEmpty());
        auto *second = item(window->contentItem(), "taskCheck2");
        auto *third = item(window->contentItem(), "taskCheck3");
        QVERIFY(second && third);
        QTRY_VERIFY(second->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_Down);
        QVERIFY(third->hasActiveFocus());

        second->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(editor->property("opened").toBool());
        auto *taskDate = item(window->contentItem(), "itemDate");
        QVERIFY(taskDate);
        taskDate->setProperty("text", QDate::fromString(firstDay, Qt::ISODate).addDays(1).toString(Qt::ISODate));
        click(window, saveTask);
        QTRY_VERIFY(!editor->property("visible").toBool());
        QVERIFY(backend.tasks().at(1).toMap().isEmpty());
        QTRY_VERIFY(third->hasActiveFocus());

        auto *thirdActions = item(window->contentItem(), "taskActions3");
        QVERIFY(thirdActions);
        thirdActions->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Space);
        QQuickItem *moveUp = nullptr;
        QTRY_VERIFY((moveUp = item(window->contentItem(), "moveTaskUp3")) && moveUp->isVisible());
        click(window, moveUp);
        QTRY_VERIFY(!moveUp->isVisible());
        QCOMPARE(backend.tasks().at(1).toMap().value("title").toString(), "Task 3");
        QVERIFY(backend.tasks().at(2).toMap().isEmpty());
        QTRY_VERIFY(second->hasActiveFocus());
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(editor->property("opened").toBool());
        QCOMPARE(taskTitle->property("text").toString(), "Task 3");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());

        Backend competing(dir.filePath("tasks.json"));
        QVERIFY(competing.saveEntry({}, "Competing entry", backend.selectedDate(), "12:00"));
        const auto buttonFitsDialog = [](QQuickItem *button, QObject *dialog) {
            const auto corner = button->mapToScene(QPointF(button->width(), button->height()));
            return corner.x() <= dialog->property("x").toReal() + dialog->property("width").toReal()
                && corner.y() <= dialog->property("y").toReal() + dialog->property("height").toReal();
        };

        click(window, addEntry);
        QTRY_VERIFY(editor->property("opened").toBool());
        title->setProperty("text", "Would save to an older planner");
        time->setProperty("text", "10:00");
        const qreal editorHeight = editor->property("height").toReal();
        click(window, save);
        QTRY_VERIFY(editor->property("height").toReal() > editorHeight);
        QVERIFY(editor->property("opened").toBool());
        QVERIFY(buttonFitsDialog(save, editor));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("visible").toBool());

        QTest::keyClick(window, Qt::Key_Comma, Qt::ControlModifier);
        QTRY_VERIFY(settings->property("opened").toBool());
        const qreal settingsHeight = settings->property("height").toReal();
        click(window, saveSettings);
        QTRY_VERIFY(settings->property("height").toReal() > settingsHeight);
        QVERIFY(settings->property("opened").toBool());
        QVERIFY(buttonFitsDialog(saveSettings, settings));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(TickletTests)
#include "ticklet_tests.moc"
