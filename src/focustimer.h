#pragma once

#include <QDeadlineTimer>
#include <QObject>
#include <QTimer>

class FocusTimer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(int seconds READ seconds NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(bool paused READ paused NOTIFY changed)
    Q_PROPERTY(bool betweenBlocks READ betweenBlocks NOTIFY changed)
    Q_PROPERTY(bool finished READ finished NOTIFY changed)

public:
    explicit FocusTimer(QObject *parent = nullptr);

    QString title() const { return m_title; }
    int seconds() const { return m_seconds; }
    bool running() const { return m_phase == Running; }
    bool paused() const { return m_phase == Paused; }
    bool betweenBlocks() const { return m_phase == BetweenBlocks; }
    bool finished() const { return m_phase == Done; }

    bool start(const QString &title, int estimateSeconds, int blockSeconds);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void nextBlock();
    Q_INVOKABLE void reset();

signals:
    void changed();

private:
    enum Phase { Idle, Running, Paused, BetweenBlocks, Done };

    void beginBlock();
    void refreshCountdown();

    QTimer m_tick;
    QDeadlineTimer m_deadline;
    Phase m_phase = Idle;
    QString m_title;
    int m_seconds = 0;
    int m_remainingMs = 0;
    int m_upcomingSeconds = 0;
    int m_blockSeconds = 0;
};
