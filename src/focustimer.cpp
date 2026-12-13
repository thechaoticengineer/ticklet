#include "focustimer.h"

#include <algorithm>

FocusTimer::FocusTimer(QObject *parent) : QObject(parent) {
    m_tick.setSingleShot(true);
    m_tick.setTimerType(Qt::PreciseTimer);
    connect(&m_tick, &QTimer::timeout, this, &FocusTimer::refreshCountdown);
}

bool FocusTimer::start(const QString &title, int estimateSeconds, int blockSeconds) {
    if (blockSeconds <= 0 || (m_phase != Idle && m_phase != Done))
        return false;
    m_title = title;
    m_blockSeconds = blockSeconds;
    m_upcomingSeconds = estimateSeconds > 0 ? estimateSeconds : blockSeconds;
    beginBlock();
    return true;
}

void FocusTimer::pause() {
    if (!running())
        return;
    m_tick.stop();
    m_remainingMs = int(m_deadline.remainingTime());
    if (m_remainingMs == 0) {
        refreshCountdown();
        return;
    }
    m_phase = Paused;
    m_seconds = (m_remainingMs + 999) / 1000;
    emit changed();
}

void FocusTimer::resume() {
    if (!paused())
        return;
    m_phase = Running;
    m_deadline.setRemainingTime(m_remainingMs, Qt::PreciseTimer);
    refreshCountdown();
}

void FocusTimer::nextBlock() {
    if (betweenBlocks())
        beginBlock();
}

void FocusTimer::reset() {
    m_tick.stop();
    m_phase = Idle;
    m_title.clear();
    m_seconds = 0;
    m_remainingMs = 0;
    m_upcomingSeconds = 0;
    emit changed();
}

void FocusTimer::beginBlock() {
    const int block = std::min(m_blockSeconds, m_upcomingSeconds);
    m_upcomingSeconds -= block;
    m_remainingMs = block * 1000;
    m_phase = Paused;
    resume();
}

void FocusTimer::refreshCountdown() {
    m_remainingMs = int(m_deadline.remainingTime());
    m_seconds = (m_remainingMs + 999) / 1000;
    if (m_remainingMs > 0) {
        // Read a deadline so late paint events do not accumulate into timer drift.
        m_tick.start(m_remainingMs - (m_seconds - 1) * 1000);
    } else {
        m_phase = m_upcomingSeconds > 0 ? BetweenBlocks : Done;
    }
    emit changed();
}
