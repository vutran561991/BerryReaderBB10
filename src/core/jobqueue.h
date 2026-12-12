#ifndef BERRYREADER_CORE_JOBQUEUE_H
#define BERRYREADER_CORE_JOBQUEUE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The state machine of the BBIF processing queue. Pure logic: it owns no
// file, database or thread. The platform loads jobs into it, asks it what to do, and writes the
// answer to the database. FIFO by enqueue sequence, no priority, one active job, bounded attempts.

#include <map>
#include <set>
#include <string>
#include <vector>

#include "bookstate.h"
#include "jobtoken.h"

namespace berryreader {
namespace core {

/** Build attempts before a job is FAILED (3, then FAILED). */
const int kMaxJobAttempts = 3;

/** Most jobs the queue holds: one per book, so it equals the library limit of 5,000 books. */
const std::size_t kMaxQueueJobs = 5000;

/** Stable error code stored when an interrupted job reaches the attempt limit. */
extern const char kJobErrorInterrupted[];

/**
 * True when `attempts` failed or interrupted attempts have used up the limit. 3 attempts are
 * allowed: the third failed one gives FAILED.
 */
bool attemptsExhausted(int attempts);

/** One job. A book has at most one job record; READY and FAILED records stay until reused. */
struct JobRecord {
    JobRecord() : jobId(0), state(kBookQueued), enqueueSeq(0), attemptCount(0) {}

    unsigned long jobId;
    std::string bookId;
    BookState state;           ///< QUEUED, PROCESSING, PAUSED, READY or FAILED.
    unsigned long enqueueSeq;  ///< FIFO key; kept when an interrupted job goes back to QUEUED.
    int attemptCount;          ///< Failed or interrupted attempts so far.
    std::string errorCode;     ///< Stable code of the last failure; empty otherwise.
    JobToken token;            ///< Current run of this job (jobId + run sequence).
};

/** The outcome of a queue operation. */
enum JobResult {
    kJobOk,                 ///< Done.
    kJobUnknown,            ///< No such job or book (also: a deleted job).
    kJobStale,              ///< The token is not the current run: nothing changed.
    kJobIllegal,            ///< The transition is not allowed from the current state.
    kJobDuplicate,          ///< The book already has a job.
    kJobBusy,               ///< Another job is already active (one worker).
    kJobNothingToRun,       ///< No QUEUED job whose file is available.
    kJobFull,               ///< The queue holds kMaxQueueJobs jobs.
    kJobSequenceExhausted   ///< The enqueue sequence reached its maximum: no new ordering key.
};

/**
 * The queue. States: QUEUED -> PROCESSING -> READY or FAILED; PROCESSING <-> PAUSED (the same job,
 * the same token); a failed attempt goes back to QUEUED (same place) until the attempt limit, then
 * FAILED; FAILED -> QUEUED on retry (attempts reset, back of the line); READY -> QUEUED on
 * rebuild; any state -> deleted. A run ends, and its token changes, on start, failure, retry,
 * rebuild and delete, so a late result of an older run is refused.
 */
class JobQueue
{
public:
    JobQueue();

    /** Adds a QUEUED job for a book without one. Fails with kJobDuplicate, kJobFull or kJobSequenceExhausted. */
    JobResult enqueue(const std::string &bookId, unsigned long *jobId);

    /** READY -> QUEUED (Rebuild). The book keeps its record; illegal from any other state. */
    JobResult rebuild(const std::string &bookId);

    /** FAILED -> QUEUED with the attempt count reset (manual Retry); goes to the back of the line. */
    JobResult retry(const std::string &bookId);

    /**
     * Starts the QUEUED job with the lowest enqueue sequence (ties: lowest job id) whose book is not
     * in `unavailable` (may be null). A skipped job is not touched: no FAILED, it keeps its place.
     * Fails with kJobBusy while a job is PROCESSING or PAUSED.
     */
    JobResult startNext(const std::set<std::string> *unavailable, JobToken *token,
                        std::string *bookId);

    /** PROCESSING -> PAUSED, in place: the token stays valid. */
    JobResult pause(const JobToken &token);
    /** PAUSED -> PROCESSING, the same job. */
    JobResult resume(const JobToken &token);
    /** PROCESSING or PAUSED -> READY. */
    JobResult complete(const JobToken &token);

    /**
     * An attempt failed with the stable `errorCode`. The count goes up; at the limit the job is
     * FAILED, otherwise it is QUEUED again in its old place (the "restart" of a worker).
     */
    JobResult attemptFailed(const JobToken &token, const std::string &errorCode);

    /** Removes the job on a worker request; refused for an old token. */
    JobResult removeJob(const JobToken &token);
    /** Removes the book's job whatever its state (user delete); its token stops being valid. */
    JobResult removeBook(const std::string &bookId);

    /** The record of a book, or null. */
    const JobRecord *find(const std::string &bookId) const;
    /** The PROCESSING or PAUSED job, or null. */
    const JobRecord *active() const;
    /** QUEUED book ids in the order they would start (ignores availability). */
    std::vector<std::string> queuedOrder() const;
    /** Number of job records. */
    std::size_t size() const;
    /** Number of records in `state`. */
    std::size_t count(BookState state) const;

    /**
     * Loads a stored record (startup, after the recovery planner). Refused for an empty book id, an
     * unissued token or a duplicate book; never changes the sequences backwards.
     */
    JobResult restore(const JobRecord &record);

    /** Next enqueue sequence that will be issued (exposed for tests and persistence). */
    unsigned long nextEnqueueSequence() const;
    /** Sets the next enqueue sequence (tests of the counter limit). */
    void setNextEnqueueSequence(unsigned long value);

private:
    JobResult newRun(JobRecord *job);
    JobRecord *byToken(const JobToken &token, JobResult *failure);

    std::map<std::string, JobRecord> m_jobs;
    unsigned long m_nextJobId;
    unsigned long m_nextEnqueueSeq;
};

} // namespace core
} // namespace berryreader

#endif
