#include "jobdecision.h"

#include "jobqueue.h"

namespace berryreader {
namespace core {

int clampAttempts(int attempts)
{
    return attempts < 0 ? 0 : attempts;
}

JobFinish decideJobFinish(RunEnd end, int attemptsSoFar, bool tokenCurrent)
{
    JobFinish out;
    if (!tokenCurrent) {
        return out;   // kFinishDrop
    }
    const int attempts = clampAttempts(attemptsSoFar);
    switch (end) {
    case kRunCompleted:
        out.action = kFinishActivate;
        out.attemptCount = 0;
        out.jobState = kBookReady;
        out.bookState = kBookReady;
        break;
    case kRunBuildFailed: {
        // Never wrap around: a count at the integer maximum stays there and is exhausted anyway.
        const int next = attempts < 0x7fffffff ? attempts + 1 : attempts;
        out.attemptCount = next;
        if (attemptsExhausted(next)) {
            out.action = kFinishFail;
            out.jobState = kBookFailed;
            out.bookState = kBookFailed;
        } else {
            out.action = kFinishRetryLater;
            out.jobState = kBookQueued;
            out.bookState = kBookQueued;
        }
        break;
    }
    case kRunStopped:
    case kRunFileUnavailable:
        out.action = kFinishRequeueFree;
        out.attemptCount = attempts;
        out.jobState = kBookQueued;
        out.bookState = kBookQueued;
        break;
    }
    return out;
}

} // namespace core
} // namespace berryreader
