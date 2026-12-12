// Device self-test "fault-environment": disk full, tampered BBIF, SD card removed or
// file deleted during a build, busy database. Debug builds only (BR_DEVTOOLS).
#include "selftestfaultenv.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include "core/faultplan.h"
#include "platform/bbifintegrity.h"
#include "platform/bbifyield.h"
#include "platform/bookdeleter.h"
#include "platform/database.h"
#include "platform/faultinject.h"
#include "platform/importjob.h"
#include "platform/queueops.h"
#include "platform/readingrepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfaultcommit.h"
#include "selftestfaultlib.h"

using namespace berryreader::core;
using namespace faultlib;

namespace {

const char *const kBusyConnection = "selftest-fault-busy";

/** One fixture book built to READY; with `rebuild` it is then queued again (the old generation stays). */
QString prepare(const StoragePaths &paths, const QString &root, bool rebuild, QString *id,
                QString *file, QString *oldGeneration)
{
    QStringList ids, files;
    QString error = registerBooks(paths, root, 1, &ids, &files);
    FAULT_EXPECT(error.isEmpty(), error);
    *id = ids.at(0);
    *file = files.at(0);
    oldGeneration->clear();
    if (!rebuild) {
        return QString();
    }
    QString built;
    RunEnd end = kRunBuildFailed;
    error = buildNext(paths, &built, &end);
    FAULT_EXPECT(error.isEmpty() && built == *id && end == kRunCompleted,
                 "the first build did not complete: " + error);
    error = checkReady(paths, *id);
    FAULT_EXPECT(error.isEmpty(), "first build: " + error);
    *oldGeneration = column(*id, "active_generation");
    QString opError;
    FAULT_EXPECT(QueueOps(paths, kConnection).rebuild(*id, &opError) == kQueueOpOk,
                 "rebuild was not queued: " + opError);
    return QString();
}

/** What must hold after a build that did not become a new generation: nothing lost, nothing half built. */
QString checkNothingLost(const StoragePaths &paths, const QString &id, const QString &oldGeneration)
{
    FAULT_EXPECT(!QFileInfo(paths.bbifStagingDirectory(id)).exists(), "the staging folder was left behind");
    FAULT_EXPECT(generationFolders(paths, id) == (oldGeneration.isEmpty() ? 0 : 1),
                 "a half built generation is left, or the previous one was removed");
    FAULT_EXPECT(column(id, "active_generation") == oldGeneration, "the active generation changed");
    QString error = checkNoReadyWithoutGeneration(paths);
    FAULT_EXPECT(error.isEmpty(), error);
    if (!oldGeneration.isEmpty()) {
        FAULT_EXPECT(BbifIntegrity(paths, kConnection).check(id, true).verdict == kIntegrityTrusted,
                     "the previous generation is damaged");
    }
    return QString();
}

/** Builds the book once more with the environment back; it must end READY on a new generation. */
QString finishBuild(const StoragePaths &paths, const QString &id, const QString &oldGeneration)
{
    QString done;
    RunEnd end = kRunBuildFailed;
    QString error = buildNext(paths, &done, &end);
    FAULT_EXPECT(error.isEmpty() && done == id && end == kRunCompleted,
                 "the book did not build once the environment was back: " + error);
    error = checkReady(paths, id);
    FAULT_EXPECT(error.isEmpty(), "after the rebuild: " + error);
    FAULT_EXPECT(oldGeneration.isEmpty() || column(id, "active_generation") != oldGeneration,
                 "the rebuild kept the old generation");
    return QString();
}

/** Disk full: an injected error point fails the build; one failed attempt, then it builds again. */
QString diskFull(const QString &root, FaultPoint point, bool rebuild)
{
    ScratchDb scratch(root, true);
    FAULT_EXPECT(scratch.error().isEmpty(), scratch.error());
    const StoragePaths &paths = scratch.paths();
    QString id, file, oldGeneration;
    QString error = prepare(paths, root, rebuild, &id, &file, &oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);

    FaultInjector::instance().arm(point, kFaultModeStop, 0);
    QString done;
    RunEnd end = kRunCompleted;
    error = buildNext(paths, &done, &end);
    const bool fired = FaultInjector::instance().fired();
    FaultInjector::instance().reset();
    FAULT_EXPECT(error.isEmpty() && done == id, "the job did not run: " + error);
    FAULT_EXPECT(fired, "the injected disk-full fault did not trigger");
    FAULT_EXPECT(end == kRunBuildFailed, "a build without disk space did not fail");
    FAULT_EXPECT(column(id, "state") == "QUEUED" && column(id, "attempt_count") == "1" &&
                 !column(id, "build_error_code").isEmpty(),
                 "after the failed attempt the book is not QUEUED with attempt 1 and a stable code");
    error = checkNothingLost(paths, id, oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);
    return finishBuild(paths, id, oldGeneration);
}

/** Tamper each digested file and a content chunk: corrupt, queued, refused by the reader, rebuilt. */
QString tampered(const QString &root)
{
    ScratchDb scratch(root, true);
    FAULT_EXPECT(scratch.error().isEmpty(), scratch.error());
    const StoragePaths &paths = scratch.paths();
    QString id, file, oldGeneration;
    QString error = prepare(paths, root, true, &id, &file, &oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);
    // The prepared rebuild job is not needed here: run it first so the book is READY again.
    error = finishBuild(paths, id, oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);

    const char *const names[5] = {"manifest.json", "content.idx", "styles.bin", "toc.json", "content.bin"};
    for (int i = 0; i < 5; ++i) {
        const QString generation = column(id, "active_generation");
        const QString target = paths.optimizedGenerationDirectory(id, generation) + "/" + QLatin1String(names[i]);
        FAULT_EXPECT(tamperFile(target), QString("cannot tamper with %1").arg(QLatin1String(names[i])));
        const BbifIntegrityResult audit = BbifIntegrity(paths, kConnection).check(id, true);
        FAULT_EXPECT(audit.verdict == kIntegrityCorrupt && audit.queued,
                     QString("tampered %1 was not found corrupt and queued: %2")
                         .arg(QLatin1String(names[i]), audit.detail));
        FAULT_EXPECT(column(id, "state") == "QUEUED", "a corrupt book is not QUEUED");
        ReadingRepository reading(kConnection);
        ReadingBook book;
        QString readError;
        FAULT_EXPECT(reading.loadBook(id, &book, &readError) == kReadingNotReady,
                     "the reader opened a corrupt book");
        error = checkNoReadyWithoutGeneration(paths);
        FAULT_EXPECT(error.isEmpty(), error);
        error = finishBuild(paths, id, generation);
        FAULT_EXPECT(error.isEmpty(), QString("%1: %2").arg(QLatin1String(names[i]), error));
    }
    return QString();
}

/** Starts the queued job of the book on its own thread, held at its first yield point. */
QString startHeld(const StoragePaths &paths, QueueEngine *engine, QueueJob *job, BbifPauseSink *sink,
                  HeldBuild **held, const QString &id)
{
    bool found = false;
    QString error;
    FAULT_EXPECT(engine->nextRunnable(job, &found, &error) && found && job->bookId() == id,
                 "no job for the book: " + error);
    FAULT_EXPECT(engine->markStarted(job, &error), "markStarted failed: " + error);
    sink->pause();
    *held = new HeldBuild(paths, *job, sink);
    (*held)->start();
    FAULT_EXPECT(waitUntilWaiting(*sink, 20000), "the build did not reach its pause point");
    return QString();
}

/** SD card removed during a build: the read fails, the job goes back to its place, nothing is deleted. */
QString sdRemoved(const QString &root)
{
    ScratchDb scratch(root, true);
    FAULT_EXPECT(scratch.error().isEmpty(), scratch.error());
    const StoragePaths &paths = scratch.paths();
    QString id, file, oldGeneration;
    QString error = prepare(paths, root, true, &id, &file, &oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);

    QueueEngine engine(paths, kConnection);
    QueueJob job;
    BbifPauseSink sink;
    HeldBuild *held = 0;
    error = startHeld(paths, &engine, &job, &sink, &held, id);
    if (!error.isEmpty()) {
        sink.cancel();
        if (held) { held->wait(); delete held; }
        return error;
    }
    const QString away = file + ".away";
    const bool moved = QFile::rename(file, away);   // the card is out: the path is gone
    FaultInjector::instance().arm(kFaultSourceRead, kFaultModeStop, 0);
    sink.resume();
    held->wait();
    const bool fired = FaultInjector::instance().fired();
    FaultInjector::instance().reset();
    const RunEnd end = held->end();
    const JobRunResult result = held->result;
    delete held;
    FAULT_EXPECT(moved, "cannot move the book file away");
    FAULT_EXPECT(fired, "the injected read error did not trigger");
    FAULT_EXPECT(end == kRunFileUnavailable, "the build did not end as 'file unavailable'");
    QString finishError;
    FAULT_EXPECT(engine.finish(job, result, true, &finishError), "finish failed: " + finishError);
    FAULT_EXPECT(column(id, "state") == "QUEUED" && column(id, "attempt_count") == "0" &&
                 column(id, "build_error_code").isEmpty(),
                 "an unavailable file must not cost an attempt or mark the book FAILED");
    error = checkNothingLost(paths, id, oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);
    FAULT_EXPECT(QFileInfo(away).isFile() && scalar("SELECT count(*) FROM books") == "1",
                 "data was deleted while the card was out");
    QueueEngine another(paths, kConnection);
    QueueJob skipped;
    bool found = true;
    FAULT_EXPECT(another.nextRunnable(&skipped, &found, &finishError) && !found,
                 "the queue started a job whose file is unavailable");
    FAULT_EXPECT(QFile::rename(away, file), "cannot put the book file back");
    return finishBuild(paths, id, oldGeneration);
}

/** A book file deleted during a build: the book is kept, the delete flow for a missing file works. */
QString fileDeleted(const QString &root)
{
    ScratchDb scratch(root, true);
    FAULT_EXPECT(scratch.error().isEmpty(), scratch.error());
    const StoragePaths &paths = scratch.paths();
    QString id, file, oldGeneration;
    QString error = prepare(paths, root, true, &id, &file, &oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);

    QueueEngine engine(paths, kConnection);
    QueueJob job;
    BbifPauseSink sink;
    HeldBuild *held = 0;
    error = startHeld(paths, &engine, &job, &sink, &held, id);
    if (!error.isEmpty()) {
        sink.cancel();
        if (held) { held->wait(); delete held; }
        return error;
    }
    const bool removed = QFile::remove(file);
    sink.resume();
    held->wait();
    const RunEnd end = held->end();
    const JobRunResult result = held->result;
    delete held;
    FAULT_EXPECT(removed, "cannot delete the book file");
    // The build may already hold the file open (it then completes from that handle) or find it gone
    // (the job goes back to its place): both keep the data.
    FAULT_EXPECT(end == kRunCompleted || end == kRunFileUnavailable,
                 "a deleted file made the build fail as the book's fault");
    QString finishError;
    FAULT_EXPECT(engine.finish(job, result, true, &finishError), "finish failed: " + finishError);
    FAULT_EXPECT(scalar("SELECT count(*) FROM books") == "1" && !QFileInfo(paths.bbifStagingDirectory(id)).exists(),
                 "the book or its data were removed without the user");
    if (end == kRunFileUnavailable) {
        FAULT_EXPECT(column(id, "state") == "QUEUED" && column(id, "attempt_count") == "0",
                     "an unavailable file must not cost an attempt");
        error = checkNothingLost(paths, id, oldGeneration);
        FAULT_EXPECT(error.isEmpty(), error);
    } else {
        error = checkReady(paths, id);
        FAULT_EXPECT(error.isEmpty(), error);
    }
    error = checkNoReadyWithoutGeneration(paths);
    FAULT_EXPECT(error.isEmpty(), error);
    // The user answers Yes to "delete?": everything of that book goes, nothing else.
    FAULT_EXPECT(BookDeleter::remove(paths, kConnection, id, kDeleteMissingFile).status == kBookDeleted &&
                 scalar("SELECT count(*) FROM books") == "0" &&
                 !QFileInfo(paths.bbifBookDirectory(id)).exists(),
                 "the delete flow for a missing file left the book or its BBIF");
    return QString();
}

bool sql(const char *connection, const QString &statement)
{
    QSqlQuery query(QSqlDatabase::database(QLatin1String(connection), false));
    return query.exec(statement);
}

/** Busy database: a second connection holds the write lock at the job start and during the activation. */
QString dbBusy(const QString &root)
{
    ScratchDb scratch(root, true);
    FAULT_EXPECT(scratch.error().isEmpty(), scratch.error());
    const StoragePaths &paths = scratch.paths();
    QString id, file, oldGeneration;
    QString error = prepare(paths, root, false, &id, &file, &oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);

    Database other(kBusyConnection);
    FAULT_EXPECT(other.open(paths.databaseFile(), &error), "second connection: " + error);

    // 1. The lock is held when the job should start: markStarted fails after the busy timeout and
    //    changes nothing (one transaction, rolled back).
    QueueEngine engine(paths, kConnection);
    QueueJob job;
    bool found = false;
    FAULT_EXPECT(engine.nextRunnable(&job, &found, &error) && found, "no job to start: " + error);
    FAULT_EXPECT(sql(kBusyConnection, "BEGIN IMMEDIATE"), "cannot take the write lock");
    QString startError;
    const bool started = engine.markStarted(&job, &startError);
    FAULT_EXPECT(sql(kBusyConnection, "ROLLBACK"), "cannot release the write lock");
    FAULT_EXPECT(!started, "markStarted succeeded while another connection held the write lock");
    FAULT_EXPECT(column(id, "state") == "QUEUED" &&
                 scalar(QString("SELECT state FROM processing_jobs WHERE book_id = '%1'").arg(id)) == "QUEUED",
                 "a busy database left the book or its job half changed");
    FAULT_EXPECT(engine.markStarted(&job, &error), "markStarted failed after the lock was released: " + error);

    // 2. The lock is held during the activation: the build fails, its generation is discarded, one failed
    //    attempt is stored once the lock is gone, and the next run builds the book.
    FAULT_EXPECT(sql(kBusyConnection, "BEGIN IMMEDIATE"), "cannot take the write lock again");
    BbifPauseSink sink;
    const JobRunResult result = engine.runBuild(job, &sink, 0);
    FAULT_EXPECT(sql(kBusyConnection, "ROLLBACK"), "cannot release the write lock again");
    FAULT_EXPECT(result.end == kRunBuildFailed, "the activation succeeded while the database was busy");
    FAULT_EXPECT(engine.finish(job, result, true, &error), "finish failed: " + error);
    FAULT_EXPECT(column(id, "state") == "QUEUED" && column(id, "attempt_count") == "1",
                 "after a busy database the book is not QUEUED with attempt 1");
    error = checkNothingLost(paths, id, oldGeneration);
    FAULT_EXPECT(error.isEmpty(), error);
    return finishBuild(paths, id, oldGeneration);
}

class FaultEnvironmentCase : public SelfTestCase
{
public:
    QString id() const { return "fault-environment"; }
    QString englishName() const { return "Fault injection: disk full, tampered BBIF, SD removed, DB busy"; }
    QString title() const { return "Fault: environment"; }
    QString hint() const
    {
        return "Runs the real queue build against a failing environment on a scratch library: no free "
               "space, a failing staging write, tampered BBIF files, the book file moved or deleted during "
               "a build, and a busy database. Checks no data is lost and every book is built again.";
    }
    int timeoutMs() const { return 300000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-fault-env";
        QStringList lines, failures;
        const struct { const char *name; FaultPoint point; } disk[2] = {
            {"disk full before the build", kFaultNoFreeSpace}, {"disk full while staging", kFaultStagingWrite}};
        for (int i = 0; i < 2; ++i) {
            for (int rebuild = 0; rebuild < 2; ++rebuild) {
                const QString error = diskFull(root, disk[i].point, rebuild != 0);
                const QString label = QString("%1 (%2)").arg(QLatin1String(disk[i].name),
                                                             rebuild ? QString("rebuild") : QString("first build"));
                if (error.isEmpty()) {
                    lines << label + " ok";
                } else {
                    failures << label + ": " + error;
                }
            }
        }
        struct Step { const char *name; QString (*run)(const QString &); };
        const Step steps[4] = {
            {"tampered BBIF", tampered}, {"SD card removed during a build", sdRemoved},
            {"file deleted during a build", fileDeleted}, {"database busy", dbBusy}};
        for (int i = 0; i < 4; ++i) {
            const QString error = steps[i].run(root);
            if (error.isEmpty()) {
                lines << QString(QLatin1String(steps[i].name)) + " ok";
            } else {
                failures << QString(QLatin1String(steps[i].name)) + ": " + error;
            }
        }
        FaultInjector::instance().reset();
        ImportJob::removeTree(root);
        if (!failures.isEmpty()) {
            return SelfTestOutcome(kStatusFail, failures.join("; ") + " | " + lines.join("; "));
        }
        return SelfTestOutcome(kStatusPass, lines.join("; "));
    }
};

} // namespace

SelfTestCase *createFaultEnvironmentSelfTest()
{
    return new FaultEnvironmentCase;
}

QList<SelfTestCase *> createFaultSelfTests(const QString &sharedFolder)
{
    QList<SelfTestCase *> tests;
    tests << createFaultCommitSelfTest(sharedFolder) << createFaultEnvironmentSelfTest();
    return tests;
}
