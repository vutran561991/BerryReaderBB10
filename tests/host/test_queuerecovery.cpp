// Startup recovery planning and the generation sweep.
#include "doctest.h"

#include <set>
#include <string>
#include <vector>

#include "core/queuerecovery.h"

using namespace berryreader::core;

namespace {

const char *kBookA = "aaaaaaaa-4567-89ab-cdef-0123456789ab";
const char *kBookB = "bbbbbbbb-4567-89ab-cdef-0123456789ab";

JobRecord job(unsigned long id, const char *book, BookState state, int attempts)
{
    JobRecord r;
    r.jobId = id;
    r.bookId = book;
    r.state = state;
    r.attemptCount = attempts;
    r.enqueueSeq = id;
    r.token = JobToken(id, 1);
    return r;
}

bool contains(const std::vector<std::string> &list, const std::string &item)
{
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i] == item) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("an interrupted PROCESSING job goes back to QUEUED with attempt + 1")
{
    std::vector<JobRecord> jobs;
    jobs.push_back(job(1, kBookA, kBookProcessing, 0));
    const RecoveryPlan plan = planQueueRecovery(jobs, std::vector<std::string>());
    REQUIRE(plan.jobs.size() == 1);
    CHECK(plan.jobs[0].kind == kRecoveryRequeue);
    CHECK(plan.jobs[0].newAttemptCount == 1);
    CHECK(plan.jobs[0].errorCode.empty());
    CHECK(plan.jobs[0].jobId == 1);
    CHECK(plan.jobs[0].bookId == kBookA);
}

TEST_CASE("a PAUSED job is also cut off by a restart")
{
    std::vector<JobRecord> jobs;
    jobs.push_back(job(1, kBookA, kBookPaused, 1));
    const RecoveryPlan plan = planQueueRecovery(jobs, std::vector<std::string>());
    CHECK(plan.jobs[0].kind == kRecoveryRequeue);
    CHECK(plan.jobs[0].newAttemptCount == 2);
}

TEST_CASE("an interrupted job at the attempt limit is FAILED with the stable code")
{
    std::vector<JobRecord> jobs;
    jobs.push_back(job(1, kBookA, kBookProcessing, kMaxJobAttempts - 1));
    jobs.push_back(job(2, kBookB, kBookProcessing, kMaxJobAttempts));   // counter already at the limit
    const RecoveryPlan plan = planQueueRecovery(jobs, std::vector<std::string>());
    CHECK(plan.jobs[0].kind == kRecoveryFail);
    CHECK(plan.jobs[0].newAttemptCount == kMaxJobAttempts);
    CHECK(plan.jobs[0].errorCode == "interrupted");
    CHECK(plan.jobs[1].kind == kRecoveryFail);
    CHECK(plan.jobs[1].newAttemptCount == kMaxJobAttempts);            // never counts past the limit
}

TEST_CASE("QUEUED, READY and FAILED jobs are kept unchanged")
{
    std::vector<JobRecord> jobs;
    jobs.push_back(job(1, kBookA, kBookQueued, 2));
    jobs.push_back(job(2, kBookB, kBookReady, 0));
    jobs.push_back(job(3, "c", kBookFailed, 3));
    const RecoveryPlan plan = planQueueRecovery(jobs, std::vector<std::string>());
    REQUIRE(plan.jobs.size() == 3);
    for (int i = 0; i < 3; ++i) {
        CHECK(plan.jobs[i].kind == kRecoveryKeep);
        CHECK(plan.jobs[i].newAttemptCount == jobs[i].attemptCount);
    }
}

TEST_CASE("staging of a live job is kept; staging with no job is removed")
{
    std::vector<JobRecord> jobs;
    jobs.push_back(job(5, kBookA, kBookQueued, 0));
    jobs.push_back(job(6, kBookB, kBookProcessing, 0));    // live after recovery (attempt 1)
    std::vector<std::string> names;
    names.push_back(stagingFolderName(kBookA, JobToken(5, 1)));          // live job
    names.push_back(stagingFolderName(kBookB, JobToken(6, 1)));          // requeued job
    names.push_back(stagingFolderName(kBookA, JobToken(99, 1)));         // no such job
    names.push_back(stagingFolderName(kBookB, JobToken(5, 1)));          // job id of another book
    names.push_back("junk");                                             // not ours
    const RecoveryPlan plan = planQueueRecovery(jobs, names);
    CHECK(plan.stagingToKeep.size() == 2);
    CHECK(contains(plan.stagingToKeep, names[0]));
    CHECK(contains(plan.stagingToKeep, names[1]));
    CHECK(plan.stagingToRemove.size() == 3);
    CHECK(contains(plan.stagingToRemove, names[2]));
    CHECK(contains(plan.stagingToRemove, names[3]));
    CHECK(contains(plan.stagingToRemove, "junk"));
}

TEST_CASE("staging of a READY, FAILED or newly FAILED job is removed")
{
    std::vector<JobRecord> jobs;
    jobs.push_back(job(1, kBookA, kBookReady, 0));
    jobs.push_back(job(2, kBookB, kBookProcessing, kMaxJobAttempts - 1));   // becomes FAILED
    std::vector<std::string> names;
    names.push_back(stagingFolderName(kBookA, JobToken(1, 1)));
    names.push_back(stagingFolderName(kBookB, JobToken(2, 1)));
    const RecoveryPlan plan = planQueueRecovery(jobs, names);
    CHECK(plan.stagingToKeep.empty());
    CHECK(plan.stagingToRemove.size() == 2);
}

TEST_CASE("an empty database and an empty folder give an empty plan")
{
    const RecoveryPlan plan = planQueueRecovery(std::vector<JobRecord>(), std::vector<std::string>());
    CHECK(plan.jobs.empty());
    CHECK(plan.stagingToKeep.empty());
    CHECK(plan.stagingToRemove.empty());
}

TEST_CASE("the generation sweep keeps the active and live-job generations")
{
    std::vector<std::string> onDisk;
    onDisk.push_back("g1");
    onDisk.push_back("g2");
    onDisk.push_back("g3");
    onDisk.push_back("g4");
    std::set<std::string> live;
    live.insert("g3");
    const GenerationSweep sweep = planGenerationSweep("g2", onDisk, live, false);
    CHECK_FALSE(sweep.blocked);
    CHECK(sweep.toRemove.size() == 2);
    CHECK(contains(sweep.toRemove, "g1"));
    CHECK(contains(sweep.toRemove, "g4"));
}

TEST_CASE("the sweep removes nothing while the book is open")
{
    std::vector<std::string> onDisk;
    onDisk.push_back("g1");
    onDisk.push_back("g2");
    const GenerationSweep sweep = planGenerationSweep("g2", onDisk, std::set<std::string>(), true);
    CHECK(sweep.blocked);
    CHECK(sweep.toRemove.empty());
}

TEST_CASE("the sweep removes nothing when the active generation is not on disk")
{
    std::vector<std::string> onDisk;
    onDisk.push_back("g1");
    const GenerationSweep sweep = planGenerationSweep("gone", onDisk, std::set<std::string>(), false);
    CHECK(sweep.blocked);
    CHECK(sweep.toRemove.empty());
}

TEST_CASE("without an active generation every unreferenced folder is removed")
{
    std::vector<std::string> onDisk;
    onDisk.push_back("g1");
    onDisk.push_back("g2");
    std::set<std::string> live;
    live.insert("g2");
    const GenerationSweep sweep = planGenerationSweep("", onDisk, live, false);
    CHECK_FALSE(sweep.blocked);
    CHECK(sweep.toRemove == std::vector<std::string>(1, "g1"));
}

TEST_CASE("the sweep never touches names that are not generation ids")
{
    std::vector<std::string> onDisk;
    onDisk.push_back("g1");
    onDisk.push_back("..");
    onDisk.push_back("a/b");
    onDisk.push_back("");
    const GenerationSweep sweep = planGenerationSweep("g1", onDisk, std::set<std::string>(), false);
    CHECK(sweep.toRemove.empty());
}
