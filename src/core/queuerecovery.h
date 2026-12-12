#ifndef BERRYREADER_CORE_QUEUERECOVERY_H
#define BERRYREADER_CORE_QUEUERECOVERY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// What to do at startup with the jobs and folders a killed process left
// behind. Pure planning: the platform reads the jobs and the folder names, calls these functions and
// applies the answer. The old code marked every QUEUED/PROCESSING book FAILED and emptied the staging
// folder; this planner re-queues interrupted work and removes only what belongs to no job.

#include <set>
#include <string>
#include <vector>

#include "bookstate.h"
#include "jobqueue.h"

namespace berryreader {
namespace core {

/** What happens to one stored job at startup. */
enum RecoveryKind {
    kRecoveryKeep,      ///< Unchanged (QUEUED, READY, FAILED).
    kRecoveryRequeue,   ///< Interrupted: back to QUEUED, attempt count + 1, rebuilt from scratch.
    kRecoveryFail       ///< Interrupted and out of attempts: FAILED with `errorCode`.
};

/** The decision for one job. */
struct RecoveryAction {
    RecoveryAction() : jobId(0), kind(kRecoveryKeep), newAttemptCount(0) {}

    unsigned long jobId;
    std::string bookId;
    RecoveryKind kind;
    int newAttemptCount;       ///< The attempt count to store.
    std::string errorCode;     ///< Stable code for kRecoveryFail ("interrupted"); empty otherwise.
};

/** The complete startup plan. */
struct RecoveryPlan {
    std::vector<RecoveryAction> jobs;           ///< One entry per input job, same order.
    std::vector<std::string> stagingToRemove;   ///< Staging folder names that belong to no live job.
    std::vector<std::string> stagingToKeep;     ///< Staging folder names of a live job.
};

/**
 * Plans the startup. A job found PROCESSING or PAUSED was cut off (pause in place does not survive a
 * restart): it goes back to QUEUED with attempt + 1, or to FAILED ("interrupted") when that reaches
 * the limit (attemptsExhausted). QUEUED, READY and FAILED jobs are kept as they are. A staging folder
 * is kept only when its name parses as "<bookId>-j<jobId>s<sequence>" and a job with that id and book
 * is live after recovery (QUEUED, PROCESSING or PAUSED); every other name is an orphan.
 */
RecoveryPlan planQueueRecovery(const std::vector<JobRecord> &jobs,
                               const std::vector<std::string> &stagingNames);

/** The effect of planGenerationSweep(). */
struct GenerationSweep {
    GenerationSweep() : blocked(false) {}
    std::vector<std::string> toRemove;  ///< Generation folder names to delete.
    bool blocked;                       ///< True when nothing may be removed (see the rule).
};

/**
 * Which generation folders of one book to delete. A folder is kept when it
 * is the active generation or a generation of a live job. Nothing is removed (`blocked`) when the
 * book is open in the reader, or when `activeGeneration` is set but its folder is not among
 * `onDisk`: the sweep never leaves a book without its active generation. Names that are not valid
 * generation ids are never removed here (they are not ours).
 */
GenerationSweep planGenerationSweep(const std::string &activeGeneration,
                                    const std::vector<std::string> &onDisk,
                                    const std::set<std::string> &liveJobGenerations,
                                    bool bookIsOpen);

} // namespace core
} // namespace berryreader

#endif
