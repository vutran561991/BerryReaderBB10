#ifndef BERRYREADER_PLATFORM_GOVERNORCONTROL_H
#define BERRYREADER_PLATFORM_GOVERNORCONTROL_H

#include <QtCore/QAtomicInt>
#include <QtCore/QMutex>
#include <QtCore/QString>
#include <QtCore/QWaitCondition>

#include "core/governorfeed.h"

/**
 * The thread-safe meeting point of the resource governor: the UI
 * thread (and any other thread) REPORTS what the user and the device are doing, the governed worker
 * threads (queue build, library scan; see GovernedPacer) READ it. Cascades and QML objects stay on
 * the UI thread: only plain values cross over, under one mutex, with a generation counter so a worker
 * notices a change with one atomic read and a condition variable so a sleeping worker wakes at once.
 *
 * One process-wide instance (the same pattern as ActiveJobRegistry), because the feeds come from
 * unrelated classes (viewport input, reading session, settings, sensors, application life cycle).
 * Every method may be called from any thread and never blocks for long.
 */
class GovernorControl
{
public:
    static GovernorControl &instance();

    // ---- feeds (UI thread in practice) ----
    /** "balanced" or "eco" (`reader.performanceProfile`); anything else is balanced. */
    void setProfile(const QString &name);
    /**
     * The page on top changed; its QML objectName decides the context (core::governorContextForPage).
     * An empty name keeps the previous context (core::GovernorFeed::setTopPage).
     */
    void setTopPage(const QString &objectName);
    /** The app is on screen (true) or in the background (thumbnail, invisible, asleep). */
    void setForeground(bool foreground);
    void setPauseAll(bool paused);
    /** A book is being opened (and its first page prepared). */
    void setBookOpening(bool opening);
    /** Low-memory warning is active (true) or cleared. */
    void setLowMemory(bool low);
    /** Battery reading from the sensors; `percent` -1 = unknown. */
    void setBattery(int percent, bool charging);
    /** A scroll event of the viewport (many per second; cheap). */
    void noteScroll();
    /** A page turn of the viewport. */
    void notePageTurn();

    // ---- reads (worker threads) ----
    /** The governor inputs now, with the share count of the working threads. */
    berryreader::core::GovernorInputs snapshot() const;
    /** Changes with every input change that may alter the governor's answer. One atomic read. */
    int generation() const { return int(m_generation); }
    /** Free bytes of a volume from a worker: updates the low-disk flag (with margin); negative = unknown. */
    void reportFreeBytes(long long freeBytes);
    /** A governed thread starts (true) or stops (false) working: the budget is shared among them. */
    void workerActive(bool active);
    /**
     * Waits up to `ms` on the condition variable; returns at once when the generation is no longer
     * `seenGeneration` (the value the caller read BEFORE it took its snapshot) and early when an
     * input changes or wake() is called.
     */
    void waitMs(unsigned long ms, int seenGeneration);
    /**
     * Wakes every waiting worker without changing an input: a cancel flag or the shutdown flag was
     * set (set the flag first, then call this). Any thread.
     */
    void wake();
    /** Monotonic wall time in microseconds (the clock of the interaction holds). */
    static unsigned long long nowMicros();

private:
    GovernorControl();
    GovernorControl(const GovernorControl &);
    GovernorControl &operator=(const GovernorControl &);

    /** Marks a change: bumps the generation and wakes the sleepers. Mutex held. */
    void changedLocked();

    mutable QMutex m_mutex;
    QWaitCondition m_condition;
    berryreader::core::GovernorFeed m_feed;
    int m_workers;
    QAtomicInt m_generation;
};

#endif
