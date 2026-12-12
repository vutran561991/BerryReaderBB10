#include "jobqueue.h"

namespace berryreader {
namespace core {

const char kJobErrorInterrupted[] = "interrupted";

namespace {

const unsigned long kMaxCounter = static_cast<unsigned long>(-1);

bool isRunning(BookState state)
{
    return state == kBookProcessing || state == kBookPaused;
}

} // namespace

bool attemptsExhausted(int attempts)
{
    return attempts >= kMaxJobAttempts;
}

JobQueue::JobQueue() : m_nextJobId(1), m_nextEnqueueSeq(1)
{
}

JobResult JobQueue::newRun(JobRecord *job)
{
    job->token = JobToken(job->jobId, nextRunSequence(job->token.sequence));
    return kJobOk;
}

JobRecord *JobQueue::byToken(const JobToken &token, JobResult *failure)
{
    for (std::map<std::string, JobRecord>::iterator it = m_jobs.begin(); it != m_jobs.end(); ++it) {
        if (it->second.jobId == token.jobId) {
            const TokenVerdict verdict = checkToken(true, it->second.token, token, kTokenUpdate);
            if (verdict != kTokenAccepted) {
                *failure = (verdict == kTokenStale) ? kJobStale : kJobUnknown;
                return 0;
            }
            return &it->second;
        }
    }
    *failure = kJobUnknown;  // deleted job: a late result finds nothing to update
    return 0;
}

JobResult JobQueue::enqueue(const std::string &bookId, unsigned long *jobId)
{
    if (bookId.empty()) {
        return kJobUnknown;
    }
    if (m_jobs.count(bookId) != 0) {
        return kJobDuplicate;
    }
    if (m_jobs.size() >= kMaxQueueJobs) {
        return kJobFull;
    }
    if (m_nextEnqueueSeq == kMaxCounter || m_nextJobId == kMaxCounter) {
        return kJobSequenceExhausted;
    }
    JobRecord job;
    job.jobId = m_nextJobId++;
    job.bookId = bookId;
    job.state = kBookQueued;
    job.enqueueSeq = m_nextEnqueueSeq++;
    newRun(&job);
    m_jobs[bookId] = job;
    if (jobId) {
        *jobId = job.jobId;
    }
    return kJobOk;
}

JobResult JobQueue::rebuild(const std::string &bookId)
{
    std::map<std::string, JobRecord>::iterator it = m_jobs.find(bookId);
    if (it == m_jobs.end()) {
        return kJobUnknown;
    }
    if (it->second.state != kBookReady) {
        return kJobIllegal;
    }
    if (m_nextEnqueueSeq == kMaxCounter) {
        return kJobSequenceExhausted;
    }
    it->second.state = kBookQueued;
    it->second.enqueueSeq = m_nextEnqueueSeq++;
    it->second.attemptCount = 0;
    it->second.errorCode.clear();
    newRun(&it->second);
    return kJobOk;
}

JobResult JobQueue::retry(const std::string &bookId)
{
    std::map<std::string, JobRecord>::iterator it = m_jobs.find(bookId);
    if (it == m_jobs.end()) {
        return kJobUnknown;
    }
    if (it->second.state != kBookFailed) {
        return kJobIllegal;
    }
    if (m_nextEnqueueSeq == kMaxCounter) {
        return kJobSequenceExhausted;
    }
    it->second.state = kBookQueued;
    it->second.enqueueSeq = m_nextEnqueueSeq++;
    it->second.attemptCount = 0;  // manual Retry resets the count
    it->second.errorCode.clear();
    newRun(&it->second);
    return kJobOk;
}

JobResult JobQueue::startNext(const std::set<std::string> *unavailable, JobToken *token,
                              std::string *bookId)
{
    if (active() != 0) {
        return kJobBusy;
    }
    JobRecord *best = 0;
    for (std::map<std::string, JobRecord>::iterator it = m_jobs.begin(); it != m_jobs.end(); ++it) {
        JobRecord &job = it->second;
        if (job.state != kBookQueued) {
            continue;
        }
        if (unavailable && unavailable->count(job.bookId) != 0) {
            continue;  // skipped, not failed: it keeps its place until the file is back
        }
        if (!best || job.enqueueSeq < best->enqueueSeq ||
            (job.enqueueSeq == best->enqueueSeq && job.jobId < best->jobId)) {
            best = &job;
        }
    }
    if (!best) {
        return kJobNothingToRun;
    }
    best->state = kBookProcessing;
    newRun(best);  // a result of an earlier run of this job can no longer be accepted
    if (token) {
        *token = best->token;
    }
    if (bookId) {
        *bookId = best->bookId;
    }
    return kJobOk;
}

JobResult JobQueue::pause(const JobToken &token)
{
    JobResult failure = kJobOk;
    JobRecord *job = byToken(token, &failure);
    if (!job) {
        return failure;
    }
    if (job->state != kBookProcessing) {
        return kJobIllegal;
    }
    job->state = kBookPaused;
    return kJobOk;
}

JobResult JobQueue::resume(const JobToken &token)
{
    JobResult failure = kJobOk;
    JobRecord *job = byToken(token, &failure);
    if (!job) {
        return failure;
    }
    if (job->state != kBookPaused) {
        return kJobIllegal;
    }
    job->state = kBookProcessing;
    return kJobOk;
}

JobResult JobQueue::complete(const JobToken &token)
{
    JobResult failure = kJobOk;
    JobRecord *job = byToken(token, &failure);
    if (!job) {
        return failure;
    }
    if (!isRunning(job->state)) {
        return kJobIllegal;
    }
    job->state = kBookReady;
    job->errorCode.clear();
    job->attemptCount = 0;
    newRun(job);
    return kJobOk;
}

JobResult JobQueue::attemptFailed(const JobToken &token, const std::string &errorCode)
{
    JobResult failure = kJobOk;
    JobRecord *job = byToken(token, &failure);
    if (!job) {
        return failure;
    }
    if (!isRunning(job->state)) {
        return kJobIllegal;
    }
    if (job->attemptCount < kMaxJobAttempts) {
        ++job->attemptCount;
    }
    job->errorCode = errorCode;
    job->state = attemptsExhausted(job->attemptCount) ? kBookFailed : kBookQueued;
    newRun(job);
    return kJobOk;
}

JobResult JobQueue::removeJob(const JobToken &token)
{
    JobResult failure = kJobOk;
    JobRecord *job = byToken(token, &failure);
    if (!job) {
        return failure;
    }
    m_jobs.erase(job->bookId);
    return kJobOk;
}

JobResult JobQueue::removeBook(const std::string &bookId)
{
    return m_jobs.erase(bookId) == 1 ? kJobOk : kJobUnknown;
}

const JobRecord *JobQueue::find(const std::string &bookId) const
{
    std::map<std::string, JobRecord>::const_iterator it = m_jobs.find(bookId);
    return it == m_jobs.end() ? 0 : &it->second;
}

const JobRecord *JobQueue::active() const
{
    for (std::map<std::string, JobRecord>::const_iterator it = m_jobs.begin(); it != m_jobs.end();
         ++it) {
        if (isRunning(it->second.state)) {
            return &it->second;
        }
    }
    return 0;
}

std::vector<std::string> JobQueue::queuedOrder() const
{
    std::vector<const JobRecord *> queued;
    for (std::map<std::string, JobRecord>::const_iterator it = m_jobs.begin(); it != m_jobs.end();
         ++it) {
        if (it->second.state == kBookQueued) {
            queued.push_back(&it->second);
        }
    }
    // Insertion sort: the list is short on a device and this keeps the code free of <algorithm>
    // comparators that need C++11 lambdas.
    for (std::size_t i = 1; i < queued.size(); ++i) {
        const JobRecord *item = queued[i];
        std::size_t j = i;
        while (j > 0 && (queued[j - 1]->enqueueSeq > item->enqueueSeq ||
                         (queued[j - 1]->enqueueSeq == item->enqueueSeq &&
                          queued[j - 1]->jobId > item->jobId))) {
            queued[j] = queued[j - 1];
            --j;
        }
        queued[j] = item;
    }
    std::vector<std::string> order;
    for (std::size_t i = 0; i < queued.size(); ++i) {
        order.push_back(queued[i]->bookId);
    }
    return order;
}

std::size_t JobQueue::size() const
{
    return m_jobs.size();
}

std::size_t JobQueue::count(BookState state) const
{
    std::size_t n = 0;
    for (std::map<std::string, JobRecord>::const_iterator it = m_jobs.begin(); it != m_jobs.end();
         ++it) {
        if (it->second.state == state) {
            ++n;
        }
    }
    return n;
}

JobResult JobQueue::restore(const JobRecord &record)
{
    if (record.bookId.empty() || !isIssuedToken(record.token) ||
        record.token.jobId != record.jobId) {
        return kJobUnknown;
    }
    if (m_jobs.count(record.bookId) != 0) {
        return kJobDuplicate;
    }
    if (m_jobs.size() >= kMaxQueueJobs) {
        return kJobFull;
    }
    if (isRunning(record.state) && active() != 0) {
        return kJobBusy;  // a stored queue never has two active jobs; refuse instead of guessing
    }
    m_jobs[record.bookId] = record;
    // The counters stay ahead of every stored value; at the maximum they stay there, so a new
    // enqueue is refused (kJobSequenceExhausted) instead of reusing an id.
    if (record.jobId >= m_nextJobId) {
        m_nextJobId = (record.jobId == kMaxCounter) ? kMaxCounter : record.jobId + 1;
    }
    if (record.enqueueSeq >= m_nextEnqueueSeq) {
        m_nextEnqueueSeq = (record.enqueueSeq == kMaxCounter) ? kMaxCounter : record.enqueueSeq + 1;
    }
    return kJobOk;
}

unsigned long JobQueue::nextEnqueueSequence() const
{
    return m_nextEnqueueSeq;
}

void JobQueue::setNextEnqueueSequence(unsigned long value)
{
    m_nextEnqueueSeq = value;
}

} // namespace core
} // namespace berryreader
