#pragma once

#include <QDate>
#include <QObject>
#include <QSet>
#include <QTime>
#include <QVariant>
#include <optional>

#include "focustimer.h"

class QJsonValue;

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString selectedDate READ selectedDate NOTIFY dayChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY dayChanged)
    Q_PROPERTY(QVariantList schedule READ schedule NOTIFY dayChanged)
    Q_PROPERTY(QVariantList workTemplates READ workTemplates NOTIFY templatesChanged)
    Q_PROPERTY(int blockMinutes READ blockMinutes NOTIFY settingsChanged)
    Q_PROPERTY(int dailyTaskLimit READ dailyTaskLimit NOTIFY settingsChanged)
    Q_PROPERTY(int topPriorityCount READ topPriorityCount NOTIFY settingsChanged)
    Q_PROPERTY(int maximumTaskLimit READ maximumTaskLimit CONSTANT)
    Q_PROPERTY(FocusTimer *focusTimer READ focusTimer CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit Backend(const QString &dataPath = {}, QObject *parent = nullptr);

    QString selectedDate() const;
    QVariantList tasks() const;
    QVariantList schedule() const;
    QVariantList workTemplates() const;
    int blockMinutes() const { return m_state.settings.blockMinutes; }
    int dailyTaskLimit() const { return m_state.settings.dailyTaskLimit; }
    int topPriorityCount() const { return m_state.settings.topPriorityCount; }
    int maximumTaskLimit() const { return maxTaskLimit; }
    FocusTimer *focusTimer() { return &m_focusTimer; }
    QString error() const { return m_inputError.isEmpty() ? m_storageError : m_inputError; }

    Q_INVOKABLE bool selectDate(const QString &date);
    Q_INVOKABLE void shiftDay(int days);
    Q_INVOKABLE void showToday();
    Q_INVOKABLE bool addTask(const QString &title);
    Q_INVOKABLE bool toggleTask(const QString &id);
    Q_INVOKABLE bool editTask(const QString &id, const QString &title, const QString &date, int minutes);
    Q_INVOKABLE bool moveTask(const QString &id, int slot);
    Q_INVOKABLE bool saveEntry(const QString &id, const QString &title, const QString &date, const QString &time);
    Q_INVOKABLE bool removeItem(const QString &id);
    Q_INVOKABLE int parseTemplateEstimate(const QString &text, const QString &localeName) const;
    Q_INVOKABLE QVariantList templateTasksFromSelectedDate() const;
    Q_INVOKABLE QVariant templateOverrideDates(const QString &id, const QString &name, const QList<int> &weekdays,
                                               const QVariantList &draftTasks);
    Q_INVOKABLE bool saveTemplate(const QString &id, const QString &name, const QList<int> &weekdays,
                                  const QVariantList &draftTasks, bool replaceFuture = false);
    Q_INVOKABLE bool loadTemplate(const QString &id, bool replace);
    Q_INVOKABLE bool startCustomDay(bool replace);
    Q_INVOKABLE bool setSettings(int blockMinutes, int dailyTaskLimit, int topPriorityCount);
    Q_INVOKABLE bool startFocus(const QString &id);
    Q_INVOKABLE void clearInputError();

signals:
    void dayChanged();
    void errorChanged();
    void settingsChanged();
    void templatesChanged();

private:
    enum class ErrorKind { Input, Storage };

    struct Item {
        QString id;
        QString title;
        QDate date;
        QTime time;
        int slot = 0;
        int minutes = 0;
        bool done = false;
    };

    struct Settings {
        int blockMinutes = 50;
        int dailyTaskLimit = 7;
        int topPriorityCount = 3;
    };

    struct TemplateTask {
        QString title;
        int minutes = 0;

        bool operator==(const TemplateTask &other) const {
            return title == other.title && minutes == other.minutes;
        }
    };

    struct WorkTemplate {
        QString id;
        QString name;
        QList<int> weekdays;
        QList<TemplateTask> tasks;
    };

    struct State {
        QList<Item> items;
        Settings settings;
        QList<WorkTemplate> templates;
        QSet<QDate> preparedDays;
    };

    static constexpr int maxTaskLimit = 99;

    int freeSlot(const QList<Item> &items, QDate day) const;
    std::optional<WorkTemplate> templateDraft(const QString &id, const QString &name, const QList<int> &weekdays,
                                               const QVariantList &draftTasks);
    QList<int> changedTemplateWeekdays(const WorkTemplate &draft) const;
    QSet<QDate> futureWorkDates(const QList<int> &weekdays, QDate today) const;
    static void addTemplateTasks(State &state, QDate day, const QList<TemplateTask> &tasks);
    bool hasWorkTasks() const;
    bool saveDayFromTemplate(const QList<TemplateTask> &tasks, bool replace);
    bool applyWeeklyTemplate();
    static bool readTemplates(const QJsonValue &value, QList<WorkTemplate> &templates);
    static QVariantMap viewOf(const Item &item);
    void load();
    bool save(QList<Item> items);
    bool save(State state, bool templatesChanged = false);
    bool fail(const QString &message, ErrorKind kind = ErrorKind::Input);

    QString m_path;
    QDate m_day = QDate::currentDate();
    State m_state;
    FocusTimer m_focusTimer;
    std::optional<QByteArray> m_savedBytes;
    QString m_inputError;
    QString m_storageError;
    bool m_loadFailed = false;
};
