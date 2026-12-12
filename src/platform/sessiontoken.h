#ifndef BERRYREADER_PLATFORM_SESSIONTOKEN_H
#define BERRYREADER_PLATFORM_SESSIONTOKEN_H

#include <QtCore/QAtomicInt>

/**
 * Cross-thread "which book session is current" counter. The UI thread
 * advances it whenever a book is opened, switched or closed; worker-side code (the native
 * engine, BbifStore, ImageDecoder) compares the ticket its job was queued with against
 * current() at every checkpoint and abandons the job when they differ, so a stale completion
 * can never touch the new session's state.
 *
 * Thread safety: advance() and current() are atomic (QAtomicInt, ordered), callable from any
 * thread. The object must outlive every thread that checks it.
 */
class SessionToken
{
public:
    /** @param initial the first current() value (the viewport starts at 1) */
    explicit SessionToken(int initial = 1) : m_value(initial) {}

    /** The ticket of the session that is current now. */
    int current() const { return m_value.fetchAndAddOrdered(0); }

    /** Starts a new session; every older ticket is stale from now on. @return the new ticket */
    int advance() { return m_value.fetchAndAddOrdered(1) + 1; }

    /** True while `ticket` still names the current session. */
    bool isCurrent(int ticket) const { return current() == ticket; }

private:
    SessionToken(const SessionToken &);
    SessionToken &operator=(const SessionToken &);

    mutable QAtomicInt m_value;
};

#endif
