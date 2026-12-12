#ifndef BERRYREADER_CORE_SEARCHRUN_H
#define BERRYREADER_CORE_SEARCHRUN_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The ordering rules of the in-book search: which answers still count, and
// which request runs next on the one reusable worker. The platform (BookSearch) owns the thread and
// the request data; this class only decides. Not thread safe: use it on one thread (the UI thread).

namespace berryreader {
namespace core {

/**
 * Run tokens of the search. Every new intent (a valid start, a rejected query, a cancel) bumps the
 * current run, so an answer of an older run is recognised and dropped. A valid start is also put
 * in the single pending slot (the newest replaces an older one); it is handed to the worker when
 * the worker is idle. Run ids are positive and wrap from INT_MAX back to 1; 0 means "no run".
 */
class SearchRun
{
public:
    /** @param lastRun the id handed out before the first begin() (tests use it to reach the wrap) */
    explicit SearchRun(int lastRun = 0);

    /**
     * A valid query was submitted: bumps the current run, marks it active and puts it in the
     * pending slot (replacing an older pending run).
     * @return the new run id
     */
    int begin();

    /**
     * A query was refused, the search was cancelled or the book went away: bumps the current run
     * so every answer of the previous one is stale, clears the pending slot.
     * @return true when a run was active before (its result is now dropped)
     */
    bool reject();

    /** True when an answer carrying `run` (a batch of results) still belongs to the current run. */
    bool acceptResult(int run) const;

    /**
     * The worker reported the end of `run`. Returns true (and the run becomes inactive) only for
     * the current, active run; a stale end returns false.
     */
    bool end(int run);

    /**
     * Takes the pending run for the worker when the worker is idle: marks the worker busy with it.
     * @param run set to the pending run id when true is returned
     */
    bool takePending(int *run);

    /**
     * The worker finished `run` (whatever its age): it is idle again when `run` is the one it was
     * given. Call end() for the run's result and takePending() for the next job afterwards.
     */
    void workerFinished(int run);

    /** The id of the current run (0 before the first begin()). */
    int current() const { return m_current; }
    /** True from begin() until end(), reject() or a newer begin() ends it. */
    bool active() const { return m_active; }
    /** True while the worker holds a run handed out by takePending(). */
    bool workerBusy() const { return m_busy; }
    /** True when a run waits in the pending slot. */
    bool hasPending() const { return m_hasPending; }
    /** The run waiting in the pending slot (valid when hasPending()). */
    int pendingRun() const { return m_pending; }

private:
    static int next(int run);
    int bump();

    int m_current;
    bool m_active;
    int m_pending;
    bool m_hasPending;
    int m_dispatched;
    bool m_busy;
};

} // namespace core
} // namespace berryreader

#endif
