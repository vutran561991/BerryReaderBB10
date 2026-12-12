#include "queuerecovery.h"

#include <map>

#include "importpolicy.h"
#include "jobtoken.h"

namespace berryreader {
namespace core {

namespace {

bool isLiveState(BookState state)
{
    return state == kBookQueued || state == kBookProcessing || state == kBookPaused;
}

} // namespace

RecoveryPlan planQueueRecovery(const std::vector<JobRecord> &jobs,
                               const std::vector<std::string> &stagingNames)
{
    RecoveryPlan plan;
    // job id -> book id of the jobs that are live after recovery.
    std::map<unsigned long, std::string> live;
    for (std::size_t i = 0; i < jobs.size(); ++i) {
        const JobRecord &job = jobs[i];
        RecoveryAction action;
        action.jobId = job.jobId;
        action.bookId = job.bookId;
        action.newAttemptCount = job.attemptCount;
        bool stillLive = isLiveState(job.state);
        if (job.state == kBookProcessing || job.state == kBookPaused) {
            action.newAttemptCount = job.attemptCount < kMaxJobAttempts ? job.attemptCount + 1
                                                                        : job.attemptCount;
            if (attemptsExhausted(action.newAttemptCount)) {
                action.kind = kRecoveryFail;
                action.errorCode = kJobErrorInterrupted;
                stillLive = false;
            } else {
                action.kind = kRecoveryRequeue;
            }
        }
        if (stillLive) {
            live[job.jobId] = job.bookId;
        }
        plan.jobs.push_back(action);
    }
    for (std::size_t i = 0; i < stagingNames.size(); ++i) {
        std::string bookId;
        JobToken token;
        bool keep = false;
        if (parseStagingFolderName(stagingNames[i], &bookId, &token)) {
            const std::map<unsigned long, std::string>::const_iterator it = live.find(token.jobId);
            keep = (it != live.end() && it->second == bookId);
        }
        (keep ? plan.stagingToKeep : plan.stagingToRemove).push_back(stagingNames[i]);
    }
    return plan;
}

GenerationSweep planGenerationSweep(const std::string &activeGeneration,
                                    const std::vector<std::string> &onDisk,
                                    const std::set<std::string> &liveJobGenerations,
                                    bool bookIsOpen)
{
    GenerationSweep sweep;
    if (bookIsOpen) {
        sweep.blocked = true;
        return sweep;
    }
    if (!activeGeneration.empty()) {
        bool activePresent = false;
        for (std::size_t i = 0; i < onDisk.size(); ++i) {
            if (onDisk[i] == activeGeneration) {
                activePresent = true;
            }
        }
        if (!activePresent) {
            sweep.blocked = true;
            return sweep;
        }
    }
    for (std::size_t i = 0; i < onDisk.size(); ++i) {
        const std::string &name = onDisk[i];
        if (!isValidGenerationId(name) || name == activeGeneration ||
            liveJobGenerations.count(name) != 0) {
            continue;
        }
        sweep.toRemove.push_back(name);
    }
    return sweep;
}

} // namespace core
} // namespace berryreader
