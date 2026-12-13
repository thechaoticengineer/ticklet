#pragma once

#include <QDate>
#include <QObject>
#include <QTime>
#include <QVariant>
#include <optional>

#include "focustimer.h"

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString selectedDate READ selectedDate NOTIFY dayChanged)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY dayChanged)
    Q_PROPERTY(QVariantList schedule READ schedule NOTIFY dayChanged)
    Q_PROPERTY(int blockMinutes READ blockMinutes NOTIFY settingsChanged)
    Q_PROPERTY(FocusTimer *focusTimer READ focusTimer CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit Backend(const QString &dataPath = {}, QObject *parent = nullptr);

    QString selectedDate() const;
    QVariantList tasks() const;
    QVariantList schedule() const;
    int blockMinutes() const { return m_blockMinutes; }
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
    Q_INVOKABLE bool setBlockMinutes(int minutes);
    Q_INVOKABLE bool startFocus(const QString &id);
    Q_INVOKABLE void clearInputError();

signals:
    void dayChanged();
    void errorChanged();
    void settingsChanged();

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

    static constexpr int slotCount = 7;

    static int freeSlot(const QList<Item> &items, QDate day);
    static QVariantMap viewOf(const Item &item);
    void load();
    bool save(QList<Item> items);
    bool save(QList<Item> items, int blockMinutes);
    bool fail(const QString &message, ErrorKind kind = ErrorKind::Input);

    QString m_path;
    QDate m_day = QDate::currentDate();
    QList<Item> m_items;
    FocusTimer m_focusTimer;
    int m_blockMinutes = 50;
    std::optional<QByteArray> m_savedBytes;
    QString m_inputError;
    QString m_storageError;
    bool m_loadFailed = false;
};
