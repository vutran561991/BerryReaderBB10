#ifndef BERRYREADER_DEVTOOLS_SELFTESTCASE_H
#define BERRYREADER_DEVTOOLS_SELFTESTCASE_H

// Debug builds only (BR_DEVTOOLS). See SelfTest.

#include <QtCore/QString>

#include "core/selftestmodel.h"

/** What a test reports when it is done. */
struct SelfTestOutcome {
    berryreader::core::TestStatus status;
    QString details;

    SelfTestOutcome() : status(berryreader::core::kStatusFail) {}
    SelfTestOutcome(berryreader::core::TestStatus s, const QString &d) : status(s), details(d) {}
};

/**
 * One named self-test. Two kinds:
 *  - blocking (needsEvents() == false): execute() runs on a worker thread, so it
 *    may use files and SQLite but never Cascades or QML objects;
 *  - event driven (needsEvents() == true): startListening() runs on the UI thread,
 *    then handleEvent() receives input events until the test finishes or times out.
 *    A test that never sees its event ends as NOT_RUN, never as PASS.
 */
class SelfTestCase
{
public:
    virtual ~SelfTestCase() {}

    /** Stable key used in the export and the log, e.g. "storage". */
    virtual QString id() const = 0;
    /** English name used in the export. */
    virtual QString englishName() const = 0;
    /** Translated name shown in the list. */
    virtual QString title() const = 0;
    /** Translated one-line description: what is checked, or what the tester must do. */
    virtual QString hint() const = 0;

    virtual bool needsEvents() const { return false; }
    virtual int timeoutMs() const { return needsEvents() ? 15000 : 10000; }

    /** Blocking tests: do the work and return the outcome. Runs on a worker thread. */
    virtual SelfTestOutcome execute() { return SelfTestOutcome(); }

    /** Event tests: forget earlier events. UI thread. */
    virtual void startListening() {}

    /**
     * Event tests: receives "space", "shift-space", "swipe", "volume-up" or "volume-down".
     * Returns true when the test is finished and fills `outcome`.
     */
    virtual bool handleEvent(const QString &event, SelfTestOutcome *outcome)
    {
        Q_UNUSED(event);
        Q_UNUSED(outcome);
        return false;
    }

    /** Outcome when the timeout expires. Blocking tests fail; event tests are NOT_RUN. */
    virtual SelfTestOutcome timedOut()
    {
        return SelfTestOutcome(needsEvents() ? berryreader::core::kStatusNotRun
                                             : berryreader::core::kStatusFail,
                               QString("no result within %1 ms").arg(timeoutMs()));
    }
};

#endif
