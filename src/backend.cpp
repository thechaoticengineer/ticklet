#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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
    for (const Item &item : m_items) {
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
    for (const Item &item : m_items)
        if (item.date == m_day && item.slot == 0)
            entries.append(item);

    std::stable_sort(entries.begin(), entries.end(), [](const Item &a, const Item &b) { return a.time < b.time; });
    QVariantList rows;
    for (const Item &entry : entries)
        rows.append(viewOf(entry));
    return rows;
}

bool Backend::selectDate(const QString &date) {
    const QDate day = parseDate(date);
    if (!day.isValid())
        return fail(tr("Enter a date in YYYY-MM-DD format."));
    clearInputError();
    if (m_day != day) {
        m_day = day;
        emit dayChanged();
    }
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
    const int slot = freeSlot(m_items, m_day);
    if (slot == 0)
        return fail(tr("This day has reached its work task limit (%1).").arg(dailyTaskLimit()));
    auto items = m_items;
    items.append(Item{newId(), title.trimmed(), m_day, {}, slot});
    return save(std::move(items));
}

bool Backend::toggleTask(const QString &id) {
    auto items = m_items;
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
    auto items = m_items;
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
    auto items = m_items;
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
    auto items = m_items;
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
    auto items = m_items;
    if (items.removeIf(withId(id)) == 0)
        return false;
    return save(std::move(items));
}

bool Backend::setSettings(int blockMinutes, int dailyTaskLimit, int topPriorityCount) {
    if (blockMinutes < 1 || blockMinutes > 1440)
        return fail(tr("Enter a block length between 1 and 1440 minutes."));
    if (dailyTaskLimit < 1 || dailyTaskLimit > maxTaskLimit)
        return fail(tr("Enter a daily task limit between 1 and %1.").arg(maxTaskLimit));
    if (topPriorityCount < 0)
        return fail(tr("Enter zero or more top priorities."));
    return save(m_items, {blockMinutes, dailyTaskLimit, std::min(topPriorityCount, dailyTaskLimit)});
}

bool Backend::startFocus(const QString &id) {
    const auto item = std::find_if(m_items.cbegin(), m_items.cend(), withId(id));
    if (item == m_items.cend() || item->slot == 0 || item->done)
        return false;
    return m_focusTimer.start(item->title, item->minutes * 60, blockMinutes() * 60);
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

    Settings settings;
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
    QList<Item> items;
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
        items.append(std::move(item));
    }

    m_items = std::move(items);
    m_settings = settings;
    m_loadFailed = false;
}

bool Backend::save(QList<Item> items) {
    return save(std::move(items), m_settings);
}

bool Backend::save(QList<Item> items, Settings settings) {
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
    for (const Item &item : items)
        rows.append(QJsonObject::fromVariantMap(viewOf(item)));
    const QByteArray bytes = QJsonDocument(QJsonObject{{"version", 1}, {"items", rows},
                                                     {"blockMinutes", settings.blockMinutes},
                                                     {"dailyTaskLimit", settings.dailyTaskLimit},
                                                     {"topPriorityCount", settings.topPriorityCount}}).toJson();
    QSaveFile file(m_path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return fail(saveError, ErrorKind::Storage);

    m_savedBytes = bytes;
    m_items = std::move(items);
    const bool settingsUpdated = m_settings.blockMinutes != settings.blockMinutes
        || m_settings.dailyTaskLimit != settings.dailyTaskLimit
        || m_settings.topPriorityCount != settings.topPriorityCount;
    m_settings = settings;
    if (!error().isEmpty()) {
        m_inputError.clear();
        m_storageError.clear();
        emit errorChanged();
    }
    emit dayChanged();
    if (settingsUpdated)
        emit settingsChanged();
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
