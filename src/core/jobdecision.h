#ifndef BERRYREADER_CORE_JOBDECISION_H
#define BERRYREADER_CORE_JOBDECISION_H
// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// What the queue worker writes when one run of a job ends. Pure rule, host-tested;
// the worker applies the answer in ONE transaction (books row and job row together).
//  - books.attempt_count / books.build_error_code are authoritative; processing_jobs.attempt_count is
//    a mirror written in the same transaction (default 3);
//  - a stop that came from the owner (shutdown, delete) or from a file that vanished is not a failed
//    attempt;
//  - a result whose token is no longer current writes nothing (a late result never resurrects a
//    deleted or restarted book).
#include "bookstate.h"

namespace berryreader {
namespace core {

/** How one run of a job ended, as the worker saw it. */
enum RunEnd {
    kRunCompleted,        ///< The generation was built, validated and committed.
    kRunBuildFailed,      ///< The build or the commit failed (a real failure of this attempt).
    kRunStopped,          ///< Cancelled from outside (shutdown, delete): not the book's fault.
    kRunFileUnavailable   ///< The book file vanished before or during the build (SD removed).
};

/** What to write. */
enum FinishAction {
    kFinishActivate,      ///< READY: activation transaction (generation, digests, rows), attempts reset.
    kFinishRetryLater,    ///< QUEUED in its old place, attempt count + 1.
    kFinishFail,          ///< FAILED with the stable error code, attempt count + 1.
    kFinishRequeueFree,   ///< QUEUED in its old place, attempt count unchanged.
    kFinishDrop           ///< The token is stale: write nothing.
};

/** The decision for one finished run. */
struct JobFinish {
    JobFinish() : action(kFinishDrop), attemptCount(0), jobState(kBookQueued), bookState(kBookQueued) {}
    FinishAction action;
    int attemptCount;        ///< The value to store in books.attempt_count and the job mirror.
    BookState jobState;      ///< State of the job row after the write.
    BookState bookState;     ///< State of the books row after the write.
};

/** A stored attempt count made safe: never below 0 (a damaged row cannot give a negative count). */
int clampAttempts(int attempts);

/**
 * Decides what to write for a run that ended with `end`.
 * @param attemptsSoFar the stored attempt count (clamped here)
 * @param tokenCurrent  false when the job was deleted or restarted meanwhile (core::checkToken)
 */
JobFinish decideJobFinish(RunEnd end, int attemptsSoFar, bool tokenCurrent);

} // namespace core
} // namespace berryreader

#endif
