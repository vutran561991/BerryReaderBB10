#ifndef BERRYREADER_CORE_JOBTOKEN_H
#define BERRYREADER_CORE_JOBTOKEN_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// A job token (job id + run sequence) names one run of one job. Every
// result, DB write, delete and restart that comes from a worker carries the token it started with;
// the queue accepts it only while it is still the current token of that job, so a late result can
// never resurrect a deleted book or overwrite a restarted job.

#include <string>

namespace berryreader {
namespace core {

/** One run of one job. jobId 0 means "no job" (never issued). */
struct JobToken {
    JobToken() : jobId(0), sequence(0) {}
    JobToken(unsigned long id, unsigned long seq) : jobId(id), sequence(seq) {}

    unsigned long jobId;     ///< Stable id of the job (1 and up).
    unsigned long sequence;  ///< Run sequence of the job (1 and up); changes on every new run.
};

/** True when both parts are equal. */
bool operator==(const JobToken &a, const JobToken &b);
bool operator!=(const JobToken &a, const JobToken &b);

/** True for a token that was issued (jobId and sequence are not 0). */
bool isIssuedToken(const JobToken &token);

/**
 * The run sequence that follows `sequence`. Counters wrap around to 1, never to 0, so an issued
 * token never looks like "no token".
 */
unsigned long nextRunSequence(unsigned long sequence);

/** What a worker asks the queue to do with the token it holds. */
enum TokenOperation {
    kTokenUpdate,   ///< Store a result or progress (complete, fail, pause, resume).
    kTokenDelete,   ///< Remove the job after the worker cleaned up.
    kTokenRestart   ///< Put the job back in the queue after an interruption.
};

/** The verdict of checkToken(). */
enum TokenVerdict {
    kTokenAccepted,  ///< `presented` is the current token.
    kTokenStale,     ///< An older or different run: the result is dropped.
    kTokenNoJob      ///< The job does not exist any more (deleted) or no token was presented.
};

/**
 * Decides whether a worker request is current. `jobExists` is false when the job was deleted.
 * The three operations are treated the same on purpose: an old token is rejected for update,
 * delete and restart alike.
 */
TokenVerdict checkToken(bool jobExists, const JobToken &current, const JobToken &presented,
                        TokenOperation operation);

/** Staging folder name of a run: "<bookId>-j<jobId>s<sequence>"; empty for a bad book id or token. */
std::string stagingFolderName(const std::string &bookId, const JobToken &token);

/**
 * Splits a staging folder name made by stagingFolderName(). Returns false (outputs untouched)
 * for any other name, so an unknown folder is never taken for a live job's staging.
 */
bool parseStagingFolderName(const std::string &name, std::string *bookId, JobToken *token);

} // namespace core
} // namespace berryreader

#endif
