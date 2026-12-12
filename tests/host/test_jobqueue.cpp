// The processing queue state machine (FIFO, one active job, attempts, tokens).
#include "doctest.h"

#include <set>
#include <string>
#include <vector>

#include "core/jobqueue.h"

using namespace berryreader::core;

namespace {

/** Enqueues `bookId` and starts it; returns its token. */
JobToken startOne(JobQueue *queue)
{
    JobToken token;
    std::string book;
    REQUIRE(queue->startNext(0, &token, &book) == kJobOk);
    return token;
}

} // namespace

TEST_CASE("enqueue gives QUEUED jobs; a second job for a book is refused")
{
    JobQueue queue;
    unsigned long id = 0;
    CHECK(queue.enqueue("a", &id) == kJobOk);
    CHECK(id == 1);
    CHECK(queue.find("a")->state == kBookQueued);
    CHECK(queue.enqueue("a", 0) == kJobDuplicate);
    CHECK(queue.enqueue("", 0) == kJobUnknown);
    CHECK(queue.size() == 1);
}

TEST_CASE("jobs start in FIFO order, one at a time, no priority")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    queue.enqueue("b", 0);
    queue.enqueue("c", 0);
    CHECK(queue.queuedOrder() == std::vector<std::string>{ "a", "b", "c" });

    JobToken ta;
    std::string book;
    CHECK(queue.startNext(0, &ta, &book) == kJobOk);
    CHECK(book == "a");
    CHECK(queue.find("a")->state == kBookProcessing);
    CHECK(queue.startNext(0, 0, 0) == kJobBusy);
    CHECK(queue.count(kBookProcessing) == 1);

    CHECK(queue.complete(ta) == kJobOk);
    JobToken tb;
    CHECK(queue.startNext(0, &tb, &book) == kJobOk);
    CHECK(book == "b");
    CHECK(queue.complete(tb) == kJobOk);
    JobToken tc;
    CHECK(queue.startNext(0, &tc, &book) == kJobOk);
    CHECK(book == "c");
    CHECK(queue.complete(tc) == kJobOk);
    CHECK(queue.startNext(0, 0, 0) == kJobNothingToRun);
}

TEST_CASE("equal enqueue sequences are ordered by job id")
{
    JobQueue queue;
    JobRecord x;
    x.jobId = 9; x.bookId = "x"; x.enqueueSeq = 5; x.token = JobToken(9, 1);
    JobRecord y;
    y.jobId = 4; y.bookId = "y"; y.enqueueSeq = 5; y.token = JobToken(4, 1);
    REQUIRE(queue.restore(x) == kJobOk);
    REQUIRE(queue.restore(y) == kJobOk);
    CHECK(queue.queuedOrder() == std::vector<std::string>{ "y", "x" });
    std::string book;
    CHECK(queue.startNext(0, 0, &book) == kJobOk);
    CHECK(book == "y");
}

TEST_CASE("a queued job whose file is unavailable is skipped and keeps its place")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    queue.enqueue("b", 0);
    std::set<std::string> gone;
    gone.insert("a");
    std::string book;
    JobToken token;
    CHECK(queue.startNext(&gone, &token, &book) == kJobOk);
    CHECK(book == "b");
    CHECK(queue.find("a")->state == kBookQueued);       // not FAILED
    CHECK(queue.find("a")->attemptCount == 0);
    CHECK(queue.complete(token) == kJobOk);
    CHECK(queue.startNext(&gone, 0, 0) == kJobNothingToRun);
    gone.clear();                                       // the file is back
    CHECK(queue.startNext(&gone, 0, &book) == kJobOk);
    CHECK(book == "a");
}

TEST_CASE("pause and resume keep the same job and the same token")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    const JobToken token = startOne(&queue);
    CHECK(queue.pause(token) == kJobOk);
    CHECK(queue.find("a")->state == kBookPaused);
    CHECK(queue.find("a")->token == token);
    CHECK(queue.active() != 0);
    CHECK(queue.startNext(0, 0, 0) == kJobBusy);        // a paused job still holds the worker
    CHECK(queue.pause(token) == kJobIllegal);
    CHECK(queue.resume(token) == kJobOk);
    CHECK(queue.find("a")->state == kBookProcessing);
    CHECK(queue.resume(token) == kJobIllegal);
    CHECK(queue.complete(token) == kJobOk);
    CHECK(queue.find("a")->state == kBookReady);
    CHECK(queue.active() == 0);
}

TEST_CASE("a paused job can complete or fail")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    JobToken token = startOne(&queue);
    queue.pause(token);
    CHECK(queue.complete(token) == kJobOk);

    queue.enqueue("b", 0);
    token = startOne(&queue);
    queue.pause(token);
    CHECK(queue.attemptFailed(token, "io") == kJobOk);
    CHECK(queue.find("b")->state == kBookQueued);
}

TEST_CASE("illegal transitions are refused")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    const JobToken queuedToken = queue.find("a")->token;
    CHECK(queue.pause(queuedToken) == kJobIllegal);      // QUEUED -> PAUSED
    CHECK(queue.resume(queuedToken) == kJobIllegal);     // QUEUED -> PROCESSING by resume
    CHECK(queue.complete(queuedToken) == kJobIllegal);   // QUEUED -> READY
    CHECK(queue.attemptFailed(queuedToken, "x") == kJobIllegal);
    CHECK(queue.rebuild("a") == kJobIllegal);            // QUEUED -> QUEUED
    CHECK(queue.retry("a") == kJobIllegal);              // only FAILED retries
    CHECK(queue.rebuild("nope") == kJobUnknown);
    CHECK(queue.retry("nope") == kJobUnknown);
    CHECK(queue.find("a")->state == kBookQueued);
}

TEST_CASE("a failed attempt re-queues in the same place; the third failure gives FAILED")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    queue.enqueue("b", 0);
    JobToken token = startOne(&queue);                   // a
    CHECK(queue.attemptFailed(token, "io_error") == kJobOk);
    CHECK(queue.find("a")->state == kBookQueued);
    CHECK(queue.find("a")->attemptCount == 1);
    CHECK(queue.find("a")->errorCode == "io_error");
    CHECK(queue.queuedOrder() == std::vector<std::string>{ "a", "b" });

    token = startOne(&queue);                            // a again, still first
    CHECK(queue.attemptFailed(token, "io_error") == kJobOk);
    CHECK(queue.find("a")->attemptCount == 2);
    token = startOne(&queue);
    CHECK(queue.attemptFailed(token, "unpack_failed") == kJobOk);
    CHECK(queue.find("a")->state == kBookFailed);
    CHECK(queue.find("a")->attemptCount == kMaxJobAttempts);
    CHECK(queue.find("a")->errorCode == "unpack_failed");
    CHECK(queue.queuedOrder() == std::vector<std::string>{ "b" });
}

TEST_CASE("manual Retry resets the count and goes to the back of the line")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    for (int i = 0; i < kMaxJobAttempts; ++i) {
        queue.attemptFailed(startOne(&queue), "boom");
    }
    REQUIRE(queue.find("a")->state == kBookFailed);
    queue.enqueue("b", 0);
    CHECK(queue.retry("a") == kJobOk);
    CHECK(queue.find("a")->state == kBookQueued);
    CHECK(queue.find("a")->attemptCount == 0);
    CHECK(queue.find("a")->errorCode.empty());
    CHECK(queue.queuedOrder() == std::vector<std::string>{ "b", "a" });
}

TEST_CASE("Rebuild turns READY into QUEUED; a READY job can be enqueued again only by rebuild")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    queue.complete(startOne(&queue));
    CHECK(queue.enqueue("a", 0) == kJobDuplicate);
    CHECK(queue.rebuild("a") == kJobOk);
    CHECK(queue.find("a")->state == kBookQueued);
    CHECK(queue.find("a")->attemptCount == 0);
}

TEST_CASE("a late result with an old token is rejected for update, delete and restart")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    const JobToken first = startOne(&queue);
    CHECK(queue.attemptFailed(first, "x") == kJobOk);    // restart: the run ends
    const JobToken second = startOne(&queue);
    CHECK(first != second);

    CHECK(queue.complete(first) == kJobStale);           // late update
    CHECK(queue.pause(first) == kJobStale);
    CHECK(queue.attemptFailed(first, "late") == kJobStale);   // late restart
    CHECK(queue.removeJob(first) == kJobStale);          // late delete
    CHECK(queue.find("a")->state == kBookProcessing);
    CHECK(queue.find("a")->attemptCount == 1);

    CHECK(queue.complete(second) == kJobOk);
    CHECK(queue.complete(second) == kJobStale);          // the same result twice
}

TEST_CASE("a deleted book cannot be resurrected by a late result")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    const JobToken token = startOne(&queue);
    CHECK(queue.removeBook("a") == kJobOk);
    CHECK(queue.find("a") == 0);
    CHECK(queue.complete(token) == kJobUnknown);
    CHECK(queue.attemptFailed(token, "x") == kJobUnknown);
    CHECK(queue.removeJob(token) == kJobUnknown);
    CHECK(queue.removeBook("a") == kJobUnknown);
    // The same book enqueued again is a new job: the old token stays dead.
    unsigned long id = 0;
    CHECK(queue.enqueue("a", &id) == kJobOk);
    CHECK(id != token.jobId);
    CHECK(queue.complete(token) == kJobUnknown);
}

TEST_CASE("a worker can remove its own current job")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    const JobToken token = startOne(&queue);
    CHECK(queue.removeJob(token) == kJobOk);
    CHECK(queue.size() == 0);
}

TEST_CASE("a restarted job gets a new token even after a rebuild or retry")
{
    JobQueue queue;
    queue.enqueue("a", 0);
    const JobToken run1 = startOne(&queue);
    queue.complete(run1);
    queue.rebuild("a");
    const JobToken run2 = startOne(&queue);
    CHECK(run2 != run1);
    CHECK(queue.complete(run1) == kJobStale);
    CHECK(queue.complete(run2) == kJobOk);
}

TEST_CASE("the queue is bounded")
{
    JobQueue queue;
    for (std::size_t i = 0; i < kMaxQueueJobs; ++i) {
        std::string book = "b";
        unsigned long v = static_cast<unsigned long>(i);
        do { book += static_cast<char>('0' + v % 10); v /= 10; } while (v);
        REQUIRE(queue.enqueue(book, 0) == kJobOk);
    }
    CHECK(queue.enqueue("one-too-many", 0) == kJobFull);
    CHECK(queue.size() == kMaxQueueJobs);
}

TEST_CASE("enqueue refuses at the sequence limit instead of wrapping")
{
    JobQueue queue;
    queue.setNextEnqueueSequence(static_cast<unsigned long>(-1) - 1);
    CHECK(queue.enqueue("a", 0) == kJobOk);
    CHECK(queue.nextEnqueueSequence() == static_cast<unsigned long>(-1));
    CHECK(queue.enqueue("b", 0) == kJobSequenceExhausted);
    queue.complete(startOne(&queue));
    CHECK(queue.rebuild("a") == kJobSequenceExhausted);
    CHECK(queue.find("a")->state == kBookReady);
    // retry also needs a sequence
    JobQueue other;
    other.enqueue("f", 0);
    for (int i = 0; i < kMaxJobAttempts; ++i) {
        other.attemptFailed(startOne(&other), "x");
    }
    other.setNextEnqueueSequence(static_cast<unsigned long>(-1));
    CHECK(other.retry("f") == kJobSequenceExhausted);
    CHECK(other.find("f")->state == kBookFailed);
}

TEST_CASE("attemptsExhausted marks the third attempt")
{
    CHECK_FALSE(attemptsExhausted(0));
    CHECK_FALSE(attemptsExhausted(2));
    CHECK(attemptsExhausted(3));
    CHECK(attemptsExhausted(100));
}

TEST_CASE("restore loads stored jobs and keeps the counters ahead")
{
    JobQueue queue;
    JobRecord r;
    r.jobId = 10; r.bookId = "a"; r.enqueueSeq = 20; r.state = kBookProcessing;
    r.token = JobToken(10, 4);
    CHECK(queue.restore(r) == kJobOk);
    CHECK(queue.restore(r) == kJobDuplicate);
    CHECK(queue.nextEnqueueSequence() == 21);
    unsigned long id = 0;
    queue.enqueue("b", &id);
    CHECK(id == 11);

    JobRecord second;
    second.jobId = 11; second.bookId = "c"; second.state = kBookPaused;
    second.token = JobToken(11, 1);
    CHECK(queue.restore(second) == kJobBusy);            // two active jobs are not accepted

    JobRecord bad;
    CHECK(queue.restore(bad) == kJobUnknown);
    bad.bookId = "z";
    bad.jobId = 3;
    CHECK(queue.restore(bad) == kJobUnknown);            // token not issued
    bad.token = JobToken(4, 1);
    CHECK(queue.restore(bad) == kJobUnknown);            // token of another job
}

TEST_CASE("restore at the counter maximum does not wrap the counters")
{
    JobQueue queue;
    JobRecord r;
    r.jobId = static_cast<unsigned long>(-1);
    r.bookId = "a";
    r.enqueueSeq = static_cast<unsigned long>(-1);
    r.token = JobToken(r.jobId, 1);
    CHECK(queue.restore(r) == kJobOk);
    CHECK(queue.enqueue("b", 0) == kJobSequenceExhausted);
}

TEST_CASE("restore is bounded like enqueue")
{
    JobQueue queue;
    for (std::size_t i = 0; i < kMaxQueueJobs; ++i) {
        JobRecord r;
        r.jobId = static_cast<unsigned long>(i + 1);
        r.bookId = std::string("k") + static_cast<char>('a' + (i % 26)) +
                   static_cast<char>('a' + ((i / 26) % 26)) + static_cast<char>('a' + (i / 676));
        r.enqueueSeq = r.jobId;
        r.token = JobToken(r.jobId, 1);
        REQUIRE(queue.restore(r) == kJobOk);
    }
    JobRecord extra;
    extra.jobId = 99999; extra.bookId = "extra"; extra.token = JobToken(99999, 1);
    CHECK(queue.restore(extra) == kJobFull);
}

TEST_CASE("count and find report the records")
{
    JobQueue queue;
    CHECK(queue.find("x") == 0);
    CHECK(queue.active() == 0);
    queue.enqueue("a", 0);
    queue.enqueue("b", 0);
    startOne(&queue);
    CHECK(queue.count(kBookQueued) == 1);
    CHECK(queue.count(kBookProcessing) == 1);
    CHECK(queue.count(kBookFailed) == 0);
}
