#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace {

QString newId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QDate parseDate(const QString &input) {
    const QString text = input.trimmed();
    const QDate date = QDate::fromString(text, Qt::ISODate);
    // Qt can accept a valid date prefix or a different separator. The fields use ISO dates.
    return date.toString(Qt::ISODate) == text ? date : QDate{};
}

auto withId(const QString &id) {
    return [&id](const auto &item) { return item.id == id; };
}

} // namespace

Backend::Backend(const QString &dataPath, QObject *parent)
    : QObject(parent),
      m_path(dataPath.isEmpty()
                 ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/tasks.json"
                 : dataPath) {
    load();
    applyWeeklyTemplate();
}

QString Backend::selectedDate() const {
    return m_day.toString(Qt::ISODate);
}

QVariantMap Backend::viewOf(const Item &item) {
    return {{"id", item.id}, {"title", item.title}, {"date", item.date.toString(Qt::ISODate)},
            {"slot", item.slot}, {"minutes", item.minutes}, {"done", item.done},
            {"time", item.time.toString("HH:mm")}};
}

QVariantList Backend::tasks() const {
    QVariantList rows(dailyTaskLimit(), QVariantMap{});
    for (const Item &item : m_state.items) {
        if (item.date != m_day || item.slot == 0)
            continue;
        // Keep occupied slots above a lowered limit at their saved numbers.
        while (rows.size() < item.slot)
            rows.append(QVariantMap{});
        rows[item.slot - 1] = viewOf(item);
    }
    return rows;
}

QVariantList Backend::schedule() const {
    QList<Item> entries;
    for (const Item &item : m_state.items)
        if (item.date == m_day && item.slot == 0)
            entries.append(item);

    std::stable_sort(entries.begin(), entries.end(), [](const Item &a, const Item &b) { return a.time < b.time; });
    QVariantList rows;
    for (const Item &entry : entries)
        rows.append(viewOf(entry));
    return rows;
}

QVariantList Backend::workTemplates() const {
    QVariantList result;
    for (const WorkTemplate &workTemplate : m_state.templates) {
        QVariantList weekdays;
        for (int day : workTemplate.weekdays)
            weekdays.append(day);
        QVariantList tasks;
        for (const TemplateTask &task : workTemplate.tasks)
            tasks.append(QVariantMap{{"title", task.title}, {"minutes", task.minutes}});
        result.append(QVariantMap{{"id", workTemplate.id}, {"name", workTemplate.name},
                                  {"weekdays", weekdays}, {"tasks", tasks}});
    }
    return result;
}

bool Backend::selectDate(const QString &date) {
    const QDate day = parseDate(date);
    if (!day.isValid())
        return fail(tr("Enter a date in YYYY-MM-DD format."));
    clearInputError();
    const bool changed = m_day != day;
    m_day = day;
    if (!applyWeeklyTemplate() && changed)
        emit dayChanged();
    return true;
}

void Backend::shiftDay(int days) {
    selectDate(m_day.addDays(days).toString(Qt::ISODate));
}

void Backend::showToday() {
    selectDate(QDate::currentDate().toString(Qt::ISODate));
}

int Backend::freeSlot(const QList<Item> &items, QDate day) const {
    bool occupied[maxTaskLimit + 1] = {};
    int count = 0;
    for (const Item &item : items) {
        if (item.date != day || item.slot == 0)
            continue;
        occupied[item.slot] = true;
        if (++count == dailyTaskLimit())
            return 0;
    }
    for (int slot = 1; slot <= dailyTaskLimit(); ++slot)
        if (!occupied[slot])
            return slot;
    return 0;
}

bool Backend::addTask(const QString &title) {
    if (title.trimmed().isEmpty())
        return fail(tr("Enter a task title."));
    const int slot = freeSlot(m_state.items, m_day);
    if (slot == 0)
        return fail(tr("This day has reached its work task limit (%1).").arg(dailyTaskLimit()));
    auto items = m_state.items;
    items.append(Item{newId(), title.trimmed(), m_day, {}, slot});
    return save(std::move(items));
}

bool Backend::toggleTask(const QString &id) {
    auto items = m_state.items;
    auto item = std::find_if(items.begin(), items.end(), withId(id));
    if (item == items.end() || item->slot == 0)
        return false;
    item->done = !item->done;
    return save(std::move(items));
}

bool Backend::editTask(const QString &id, const QString &title, const QString &date, int minutes) {
    const QDate day = parseDate(date);
    if (title.trimmed().isEmpty())
        return fail(tr("Enter a task title."));
    if (!day.isValid())
        return fail(tr("Enter a date in YYYY-MM-DD format."));
    if (minutes < 0 || minutes > 1440)
        return fail(tr("Enter a duration between 0 and 1440 minutes."));
    auto items = m_state.items;
    auto item = std::find_if(items.begin(), items.end(), withId(id));
    if (item == items.end() || item->slot == 0)
        return false;
    if (day != item->date) {
        const int slot = freeSlot(items, day);
        if (slot == 0)
            return fail(tr("This day has reached its work task limit (%1).").arg(dailyTaskLimit()));
        item->slot = slot;
    }
    item->title = title.trimmed();
    item->date = day;
    item->minutes = minutes;
    return save(std::move(items));
}

bool Backend::moveTask(const QString &id, int slot) {
    auto items = m_state.items;
    auto item = std::find_if(items.begin(), items.end(), withId(id));
    if (item == items.end() || item->slot == 0 || slot < 1 || slot > maxTaskLimit)
        return false;
    auto other = std::find_if(items.begin(), items.end(), [&](const Item &candidate) {
        return candidate.date == item->date && candidate.slot == slot;
    });
    if (other == items.end() && slot > dailyTaskLimit())
        return false;
    if (other != items.end())
        std::swap(item->slot, other->slot);
    else
        item->slot = slot;
    return save(std::move(items));
}

bool Backend::saveEntry(const QString &id, const QString &title, const QString &date, const QString &time) {
    const QDate day = parseDate(date);
    const QTime at = QTime::fromString(time.trimmed(), "HH:mm");
    if (title.trimmed().isEmpty())
        return fail(tr("Enter an entry title."));
    if (!day.isValid())
        return fail(tr("Enter a date in YYYY-MM-DD format."));
    if (!at.isValid())
        return fail(tr("Enter a time in HH:MM format."));
    auto items = m_state.items;
    if (id.isEmpty()) {
        items.append(Item{newId(), title.trimmed(), day, at});
    } else {
        auto item = std::find_if(items.begin(), items.end(), withId(id));
        if (item == items.end() || item->slot != 0)
            return false;
        item->title = title.trimmed();
        item->date = day;
        item->time = at;
    }
    return save(std::move(items));
}

bool Backend::removeItem(const QString &id) {
    auto items = m_state.items;
    if (items.removeIf(withId(id)) == 0)
        return false;
    return save(std::move(items));
}

int Backend::parseTemplateEstimate(const QString &text, const QString &localeName) const {
    if (text.isEmpty())
        return 0;
    bool valid = false;
    const int minutes = QLocale(localeName).toInt(text, &valid);
    return valid && minutes >= 0 && minutes <= 1440 ? minutes : -1;
}

QVariantList Backend::templateTasksFromSelectedDate() const {
    QVariantList draft;
    for (const QVariant &row : tasks()) {
        const auto task = row.toMap();
        if (!task.isEmpty())
            draft.append(QVariantMap{{"title", task.value("title")}, {"minutes", task.value("minutes")}});
    }
    return draft;
}

std::optional<Backend::WorkTemplate> Backend::templateDraft(const QString &id, const QString &name,
                                                            const QList<int> &weekdays,
                                                            const QVariantList &draftTasks) {
    const auto invalid = [this](const QString &message) {
        fail(message);
        return std::nullopt;
    };
    const QString title = name.trimmed();
    if (title.isEmpty())
        return invalid(tr("Enter a template name."));
    const QString foldedTitle = title.toCaseFolded();
    if (std::any_of(m_state.templates.cbegin(), m_state.templates.cend(), [&](const WorkTemplate &other) {
            return other.id != id && other.name.toCaseFolded() == foldedTitle;
        }))
        return invalid(tr("A template with this name already exists."));
    if (!id.isEmpty() && std::none_of(m_state.templates.cbegin(), m_state.templates.cend(), withId(id)))
        return invalid(tr("Choose a saved template."));

    QList<int> days = weekdays;
    std::sort(days.begin(), days.end());
    days.erase(std::unique(days.begin(), days.end()), days.end());
    if (!days.isEmpty() && (days.first() < 1 || days.last() > 7))
        return invalid(tr("Choose valid weekdays."));

    if (draftTasks.isEmpty())
        return invalid(tr("Add at least one task to the template."));
    if (draftTasks.size() > maxTaskLimit)
        return invalid(tr("A template can have at most %1 tasks.").arg(maxTaskLimit));
    QList<TemplateTask> tasks;
    for (const QVariant &row : draftTasks) {
        const auto task = row.toMap();
        const QString taskTitle = task.value("title").toString().trimmed();
        if (taskTitle.isEmpty())
            return invalid(tr("Enter a task title."));
        bool validMinutes = false;
        const double minutes = task.value("minutes").toDouble(&validMinutes);
        if (!validMinutes || !(minutes >= 0 && minutes <= 1440) || minutes != static_cast<int>(minutes))
            return invalid(tr("Enter a duration between 0 and 1440 minutes."));
        tasks.append({taskTitle, static_cast<int>(minutes)});
    }
    return WorkTemplate{id, title, std::move(days), std::move(tasks)};
}

QList<int> Backend::changedTemplateWeekdays(const WorkTemplate &draft) const {
    auto days = draft.weekdays;
    const auto current = std::find_if(m_state.templates.cbegin(), m_state.templates.cend(), withId(draft.id));
    if (current != m_state.templates.cend() && current->tasks == draft.tasks)
        days.removeIf([&](int day) { return current->weekdays.contains(day); });
    return days;
}

QSet<QDate> Backend::futureWorkDates(const QList<int> &weekdays, QDate today) const {
    QSet<QDate> dates;
    for (const Item &item : m_state.items) {
        if (item.slot > 0 && item.date > today && weekdays.contains(item.date.dayOfWeek()))
            dates.insert(item.date);
    }
    return dates;
}

QVariant Backend::templateOverrideDates(const QString &id, const QString &name, const QList<int> &weekdays,
                                        const QVariantList &draftTasks) {
    const auto draft = templateDraft(id, name, weekdays, draftTasks);
    if (!draft)
        return {};
    auto dates = futureWorkDates(changedTemplateWeekdays(*draft), QDate::currentDate()).values();
    std::sort(dates.begin(), dates.end());
    QStringList result;
    for (const QDate &day : dates)
        result.append(day.toString(Qt::ISODate));
    return result;
}

bool Backend::saveTemplate(const QString &id, const QString &name, const QList<int> &weekdays,
                           const QVariantList &draftTasks, bool replaceFuture) {
    auto draft = templateDraft(id, name, weekdays, draftTasks);
    if (!draft)
        return false;

    const QList<int> changedDays = changedTemplateWeekdays(*draft);
    const QDate today = QDate::currentDate();
    const auto occupied = futureWorkDates(changedDays, today);
    if (replaceFuture && !occupied.isEmpty() && draft->tasks.size() > dailyTaskLimit())
        return fail(tr("This template has %1 work tasks. The daily limit is %2.")
                        .arg(draft->tasks.size()).arg(dailyTaskLimit()));

    State next = m_state;
    if (replaceFuture && !occupied.isEmpty()) {
        next.items.removeIf([&](const Item &item) { return item.slot > 0 && occupied.contains(item.date); });
        for (const QDate &day : occupied)
            addTemplateTasks(next, day, draft->tasks);
    }

    // Future empty dates can follow the new assignment when opened.
    next.preparedDays.removeIf([&](QDate day) {
        return day > today && changedDays.contains(day.dayOfWeek()) && !occupied.contains(day);
    });
    if (m_day > today && changedDays.contains(m_day.dayOfWeek()) && !occupied.contains(m_day)
        && draft->tasks.size() <= dailyTaskLimit())
        addTemplateTasks(next, m_day, draft->tasks);

    // A weekday follows one template. Saving a new assignment moves that weekday.
    for (WorkTemplate &workTemplate : next.templates) {
        if (workTemplate.id != id)
            workTemplate.weekdays.removeIf([&](int day) { return draft->weekdays.contains(day); });
    }
    if (id.isEmpty()) {
        draft->id = newId();
        next.templates.append(std::move(*draft));
    } else {
        auto current = std::find_if(next.templates.begin(), next.templates.end(), withId(id));
        *current = std::move(*draft);
    }
    return save(std::move(next), true);
}

bool Backend::hasWorkTasks() const {
    return std::any_of(m_state.items.cbegin(), m_state.items.cend(), [this](const Item &item) {
        return item.date == m_day && item.slot > 0;
    });
}

void Backend::addTemplateTasks(State &state, QDate day, const QList<TemplateTask> &tasks) {
    int slot = 1;
    for (const TemplateTask &task : tasks)
        state.items.append({newId(), task.title, day, {}, slot++, task.minutes});
    state.preparedDays.insert(day);
}

bool Backend::saveDayFromTemplate(const QList<TemplateTask> &tasks, bool replace) {
    if (tasks.size() > dailyTaskLimit())
        return fail(tr("This template has %1 work tasks. The daily limit is %2.")
                        .arg(tasks.size()).arg(dailyTaskLimit()));
    if (!replace && hasWorkTasks())
        return fail(tr("Confirm replacing the work tasks for this date."));

    State next = m_state;
    if (replace)
        next.items.removeIf([this](const Item &item) { return item.date == m_day && item.slot > 0; });
    addTemplateTasks(next, m_day, tasks);
    return save(std::move(next));
}

bool Backend::loadTemplate(const QString &id, bool replace) {
    const auto workTemplate = std::find_if(m_state.templates.cbegin(), m_state.templates.cend(), withId(id));
    if (workTemplate == m_state.templates.cend())
        return fail(tr("Choose a saved template."));
    return saveDayFromTemplate(workTemplate->tasks, replace);
}

bool Backend::startCustomDay(bool replace) {
    return saveDayFromTemplate({}, replace);
}

bool Backend::applyWeeklyTemplate() {
    if (m_loadFailed || m_state.preparedDays.contains(m_day))
        return false;
    const auto workTemplate = std::find_if(m_state.templates.cbegin(), m_state.templates.cend(),
                                          [this](const WorkTemplate &candidate) {
        return candidate.weekdays.contains(m_day.dayOfWeek());
    });
    return workTemplate != m_state.templates.cend() && workTemplate->tasks.size() <= dailyTaskLimit()
        && saveDayFromTemplate(workTemplate->tasks, false);
}

bool Backend::setSettings(int blockMinutes, int dailyTaskLimit, int topPriorityCount) {
    if (blockMinutes < 1 || blockMinutes > 1440)
        return fail(tr("Enter a block length between 1 and 1440 minutes."));
    if (dailyTaskLimit < 1 || dailyTaskLimit > maxTaskLimit)
        return fail(tr("Enter a daily task limit between 1 and %1.").arg(maxTaskLimit));
    if (topPriorityCount < 0)
        return fail(tr("Enter zero or more top priorities."));
    State next = m_state;
    next.settings = {blockMinutes, dailyTaskLimit, std::min(topPriorityCount, dailyTaskLimit)};
    return save(std::move(next));
}

bool Backend::startFocus(const QString &id) {
    const auto item = std::find_if(m_state.items.cbegin(), m_state.items.cend(), withId(id));
    if (item == m_state.items.cend() || item->slot == 0 || item->done)
        return false;
    return m_focusTimer.start(item->title, item->minutes * 60, blockMinutes() * 60);
}

bool Backend::readTemplates(const QJsonValue &value, QList<WorkTemplate> &templates) {
    if (value.isUndefined())
        return true;
    if (!value.isArray())
        return false;

    QSet<QString> ids;
    QSet<QString> names;
    QSet<int> assignedDays;
    for (const QJsonValue &entry : value.toArray()) {
        const auto row = entry.toObject();
        const auto tasks = row.value("tasks").toArray();
        WorkTemplate workTemplate{row.value("id").toString(), row.value("name").toString().trimmed(), {}, {}};
        const QString name = workTemplate.name.toCaseFolded();
        if (workTemplate.id.isEmpty() || ids.contains(workTemplate.id) || name.isEmpty() || names.contains(name)
            || tasks.isEmpty() || tasks.size() > maxTaskLimit || !row.value("weekdays").isArray())
            return false;
        ids.insert(workTemplate.id);
        names.insert(name);

        for (const QJsonValue &weekday : row.value("weekdays").toArray()) {
            const int day = weekday.toInt(-1);
            if (day < 1 || day > 7 || assignedDays.contains(day))
                return false;
            assignedDays.insert(day);
            workTemplate.weekdays.append(day);
        }
        for (const QJsonValue &taskValue : tasks) {
            const auto task = taskValue.toObject();
            const QString title = task.value("title").toString().trimmed();
            const int minutes = task.value("minutes").toInt(-1);
            if (title.isEmpty() || minutes < 0 || minutes > 1440)
                return false;
            workTemplate.tasks.append({title, minutes});
        }
        templates.append(std::move(workTemplate));
    }
    return true;
}

void Backend::load() {
    QFile file(m_path);
    if (!file.exists())
        return;

    m_loadFailed = true;
    const auto invalid = [this] {
        fail(tr("Could not read the saved planner. The file was kept intact."), ErrorKind::Storage);
    };
    if (!file.open(QIODevice::ReadOnly)) {
        invalid();
        return;
    }
    m_savedBytes = file.readAll();
    const auto root = QJsonDocument::fromJson(*m_savedBytes).object();
    if (file.error() != QFileDevice::NoError || root.value("version").toInt() != 1
        || !root.value("items").isArray()) {
        invalid();
        return;
    }

    State next;
    Settings &settings = next.settings;
    if (root.contains("blockMinutes"))
        settings.blockMinutes = root.value("blockMinutes").toInt(-1);
    if (root.contains("dailyTaskLimit"))
        settings.dailyTaskLimit = root.value("dailyTaskLimit").toInt(-1);
    settings.topPriorityCount = root.contains("topPriorityCount") ? root.value("topPriorityCount").toInt(-1)
        : std::min(settings.topPriorityCount, settings.dailyTaskLimit);
    if (settings.blockMinutes < 1 || settings.blockMinutes > 1440
        || settings.dailyTaskLimit < 1 || settings.dailyTaskLimit > maxTaskLimit
        || settings.topPriorityCount < 0 || settings.topPriorityCount > settings.dailyTaskLimit) {
        invalid();
        return;
    }

    QSet<QString> ids;
    QHash<QDate, QSet<int>> occupied;
    for (const QJsonValue &value : root.value("items").toArray()) {
        const auto row = value.toObject();
        Item item{row.value("id").toString(), row.value("title").toString(),
                  parseDate(row.value("date").toString()),
                  QTime::fromString(row.value("time").toString(), "HH:mm"),
                  row.value("slot").toInt(-1), row.value("minutes").toInt(-1), row.value("done").toBool()};
        if (item.id.isEmpty() || ids.contains(item.id) || item.title.trimmed().isEmpty() || !item.date.isValid()
            || item.slot < 0 || item.slot > maxTaskLimit || item.minutes < 0 || item.minutes > 1440
            || (item.slot == 0 ? !item.time.isValid() : occupied[item.date].contains(item.slot))) {
            invalid();
            return;
        }
        ids.insert(item.id);
        occupied[item.date].insert(item.slot);
        if (item.slot > 0)
            next.preparedDays.insert(item.date);
        next.items.append(std::move(item));
    }

    const auto preparedDays = root.value("preparedDays");
    if ((!preparedDays.isUndefined() && !preparedDays.isArray())
        || !readTemplates(root.value("templates"), next.templates)) {
        invalid();
        return;
    }
    for (const QJsonValue &value : preparedDays.toArray()) {
        const QDate day = parseDate(value.toString());
        if (!day.isValid()) {
            invalid();
            return;
        }
        next.preparedDays.insert(day);
    }

    m_state = std::move(next);
    m_loadFailed = false;
}

bool Backend::save(QList<Item> items) {
    State next = m_state;
    next.items = std::move(items);
    return save(std::move(next));
}

bool Backend::save(State next, bool templatesUpdated) {
    if (m_loadFailed)
        return fail(tr("Could not read the saved planner. The file was kept intact."), ErrorKind::Storage);
    const QString saveError = tr("Could not save your changes.");
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return fail(saveError, ErrorKind::Storage);

    // Check the previous contents while holding the lock so another window's changes are preserved.
    QLockFile lock(m_path + ".lock");
    if (!lock.tryLock(0)) {
        const QString message = lock.error() == QLockFile::LockFailedError
            ? tr("The planner is being saved by another window. Try again.")
            : saveError;
        return fail(message, ErrorKind::Storage);
    }
    QFile existing(m_path);
    if (existing.exists() != m_savedBytes.has_value()
        || (m_savedBytes && (!existing.open(QIODevice::ReadOnly) || existing.readAll() != *m_savedBytes
                             || existing.error() != QFileDevice::NoError)))
        return fail(tr("The planner changed in another window. Reopen Ticklet to load it."), ErrorKind::Storage);
    existing.close();

    QJsonArray rows;
    for (const Item &item : next.items) {
        rows.append(QJsonObject::fromVariantMap(viewOf(item)));
        if (item.slot > 0)
            next.preparedDays.insert(item.date);
    }
    QJsonArray templates;
    for (const WorkTemplate &workTemplate : next.templates) {
        QJsonArray weekdays;
        for (int day : workTemplate.weekdays)
            weekdays.append(day);
        QJsonArray tasks;
        for (const TemplateTask &task : workTemplate.tasks)
            tasks.append(QJsonObject{{"title", task.title}, {"minutes", task.minutes}});
        templates.append(QJsonObject{{"id", workTemplate.id}, {"name", workTemplate.name},
                                     {"weekdays", weekdays}, {"tasks", tasks}});
    }
    auto dates = next.preparedDays.values();
    std::sort(dates.begin(), dates.end());
    QJsonArray preparedDays;
    for (const QDate &day : dates)
        preparedDays.append(day.toString(Qt::ISODate));
    const Settings &settings = next.settings;
    const QByteArray bytes = QJsonDocument(QJsonObject{{"version", 1}, {"items", rows},
                                                     {"blockMinutes", settings.blockMinutes},
                                                     {"dailyTaskLimit", settings.dailyTaskLimit},
                                                     {"topPriorityCount", settings.topPriorityCount},
                                                     {"templates", templates},
                                                     {"preparedDays", preparedDays}}).toJson();
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return fail(saveError, ErrorKind::Storage);

    m_savedBytes = bytes;
    const bool settingsUpdated = m_state.settings.blockMinutes != settings.blockMinutes
        || m_state.settings.dailyTaskLimit != settings.dailyTaskLimit
        || m_state.settings.topPriorityCount != settings.topPriorityCount;
    m_state = std::move(next);
    if (!error().isEmpty()) {
        m_inputError.clear();
        m_storageError.clear();
        emit errorChanged();
    }
    emit dayChanged();
    if (settingsUpdated)
        emit settingsChanged();
    if (templatesUpdated)
        emit templatesChanged();
    return true;
}

void Backend::clearInputError() {
    if (!m_inputError.isEmpty()) {
        m_inputError.clear();
        emit errorChanged();
    }
}

bool Backend::fail(const QString &message, ErrorKind kind) {
    const QString previous = error();
    if (kind == ErrorKind::Storage) {
        m_inputError.clear();
        m_storageError = message;
    } else {
        m_inputError = message;
    }
    if (error() != previous)
        emit errorChanged();
    return false;
}
