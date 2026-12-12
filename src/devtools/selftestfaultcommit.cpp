// Device self-test "fault-commit": a crash at every step of the commit, then the
// startup recovery. Debug builds only (BR_DEVTOOLS).
#include "selftestfaultcommit.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtSql/QSqlDatabase>

#include <fcntl.h>
#include <unistd.h>

#include "core/faultplan.h"
#include "platform/bbifintegrity.h"
#include "platform/bbifyield.h"
#include "platform/database.h"
#include "platform/faultinject.h"
#include "platform/importjob.h"
#include "platform/queueops.h"
#include "platform/startuprecovery.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"
#include "selftestfaultlib.h"

using namespace berryreader::core;
using namespace faultlib;

namespace {

/** What a scenario needs to remember across a real kill (written to `pending.txt`). */
struct Pending {
    Pending() : point(kFaultNone), rebuild(false), attemptsBefore(0) {}
    FaultPoint point;
    bool rebuild;
    QString bookId;
    QString oldGeneration;
    int attemptsBefore;
};

const FaultPoint kCrashPoints[5] = {kFaultCommitBeforeSync, kFaultCommitBeforeRename,
                                    kFaultCommitAfterRename, kFaultBeforeDb, kFaultInDbTransaction};

QString pointText(FaultPoint point, bool rebuild)
{
    return QString("%1/%2").arg(QLatin1String(faultPointName(point)), rebuild ? QString("rebuild") : QString("first"));
}

QString pendingPath(const QString &root) { return root + "/pending.txt"; }

/** Writes the note and fsyncs it: it must survive the kill that follows. */
bool writePending(const QString &root, const Pending &p)
{
    const QString text = QString("%1\n%2\n%3\n%4\n%5\n").arg(QLatin1String(faultPointName(p.point)))
        .arg(p.rebuild ? 1 : 0).arg(p.bookId, p.oldGeneration).arg(p.attemptsBefore);
    QFile out(pendingPath(root));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray bytes = text.toLatin1();
    const bool ok = out.write(bytes) == bytes.size() && out.flush() && ::fsync(out.handle()) == 0;
    out.close();
    return ok;
}

bool readPending(const QString &root, Pending *p)
{
    QFile in(pendingPath(root));
    if (!in.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QStringList lines = QString::fromLatin1(in.readAll()).split('\n');
    if (lines.size() < 5 || !faultPointFromName(lines.at(0).toStdString(), &p->point)) {
        return false;
    }
    p->rebuild = lines.at(1) == "1";
    p->bookId = lines.at(2);
    p->oldGeneration = lines.at(3);
    p->attemptsBefore = lines.at(4).toInt();
    return !p->bookId.isEmpty();
}

/** One fixture book; with `rebuild` it is built to READY first and then queued for a rebuild. */
QString prepare(const StoragePaths &paths, const QString &root, bool rebuild, Pending *p)
{
    QStringList ids, files;
    QString error = registerBooks(paths, root, 1, &ids, &files);
    FAULT_EXPECT(error.isEmpty(), error);
    p->bookId = ids.at(0);
    p->rebuild = rebuild;
    p->attemptsBefore = 0;
    p->oldGeneration.clear();
    if (rebuild) {
        QString id;
        RunEnd end = kRunBuildFailed;
        error = buildNext(paths, &id, &end);
        FAULT_EXPECT(error.isEmpty() && id == p->bookId && end == kRunCompleted,
                     "the first build did not complete: " + error);
        error = checkReady(paths, p->bookId);
        FAULT_EXPECT(error.isEmpty(), "first build: " + error);
        p->oldGeneration = column(p->bookId, "active_generation");
        QString opError;
        FAULT_EXPECT(QueueOps(paths, kConnection).rebuild(p->bookId, &opError) == kQueueOpOk,
                     "rebuild was not queued: " + opError);
    }
    return QString();
}

/**
 * Picks and starts the job, arms the fault and runs the build. In stop mode this returns after the
 * simulated crash WITHOUT writing the end of the run (the process "died"); in kill mode it does not
 * return when the point is reached.
 */
QString runUntilCrash(const StoragePaths &paths, const Pending &p, FaultMode mode)
{
    QueueEngine engine(paths, kConnection);
    QueueJob job;
    bool found = false;
    QString error;
    FAULT_EXPECT(engine.nextRunnable(&job, &found, &error) && found && job.bookId() == p.bookId,
                 "the queue has no job for the book: " + error);
    FAULT_EXPECT(engine.markStarted(&job, &error), "markStarted failed: " + error);
    FaultInjector::instance().arm(p.point, mode, 0);
    BbifPauseSink sink;
    const JobRunResult result = engine.runBuild(job, &sink, 0);
    FAULT_EXPECT(FaultInjector::instance().fired(), "the injected stop did not trigger");
    FAULT_EXPECT(result.end != kRunCompleted, "the build completed although it was stopped");
    return QString();   // engine.finish() is NOT called: after a kill nobody writes the end
}

/**
 * Everything that must hold after a crash at `p.point`: the state on disk and in the database right
 * after it, the startup recovery, no book READY without a valid generation, no loss of the previous generation, and a clean rebuild.
 */
QString verifyAfterCrash(const StoragePaths &paths, const Pending &p, QStringList *lines)
{
    FaultInjector::instance().reset();   // the "process" restarted: cleanup works again
    const QString id = p.bookId;
    const bool hadActive = !p.oldGeneration.isEmpty();

    // 1. Right after the crash, before any recovery.
    const CrashState crash = expectedStateAfterCrash(p.point);
    FAULT_EXPECT(QFileInfo(paths.bbifStagingDirectory(id)).isDir() == crash.stagingPresent,
                 "staging presence after the crash differs from the expectation");
    const int expectedFolders = (hadActive ? 1 : 0) + (crash.finalPresent ? 1 : 0);
    FAULT_EXPECT(generationFolders(paths, id) == expectedFolders,
                 QString("generation folders after the crash: %1, expected %2")
                     .arg(generationFolders(paths, id)).arg(expectedFolders));
    FAULT_EXPECT(column(id, "state") == "PROCESSING" && column(id, "active_generation") == p.oldGeneration,
                 "the database moved before the activation commit");
    FAULT_EXPECT(!crash.dbPointsToNew, "internal: the model says the database points to the new generation");
    if (hadActive) {
        const BbifIntegrityResult audit = BbifIntegrity(paths, kConnection).check(id, true);
        FAULT_EXPECT(audit.verdict == kIntegrityTrusted,
                     "the previous generation is damaged after the crash: " + audit.detail);
    }

    // 2. The startup recovery.
    const RecoverySummary recovered = StartupRecovery(paths, kConnection).run(0);
    FAULT_EXPECT(recovered.ok && recovered.jobsRequeued == 1 && recovered.jobsFailed == 0,
                 "the interrupted job was not requeued: " + recovered.detail);
    const RecoveryExpectation expected = expectedAfterRecovery(p.point, hadActive, p.attemptsBefore);
    FAULT_EXPECT(column(id, "state") == "QUEUED" && expected.bookState == kBookQueued,
                 "the book is not QUEUED after the recovery: " + column(id, "state"));
    FAULT_EXPECT(column(id, "attempt_count").toInt() == expected.attemptsAfter,
                 "the attempt count after the recovery is " + column(id, "attempt_count"));
    FAULT_EXPECT(QFileInfo(paths.bbifStagingDirectory(id)).exists() == expected.stagingOnDisk,
                 "orphan staging is left after the recovery");
    FAULT_EXPECT(generationFolders(paths, id) == (expected.oldGenerationKept ? 1 : 0),
                 "an unreferenced generation is left, or the previous one was removed");
    FAULT_EXPECT(column(id, "active_generation") == p.oldGeneration, "the active generation changed");
    FAULT_EXPECT(!expected.newGenerationOnDisk, "internal: the model keeps the new generation");
    QString error = checkNoReadyWithoutGeneration(paths);
    FAULT_EXPECT(error.isEmpty(), error);
    if (hadActive) {
        FAULT_EXPECT(BbifIntegrity(paths, kConnection).check(id, true).verdict == kIntegrityTrusted,
                     "the previous generation is not valid after the recovery");
    }

    // 3. The queue builds it again from scratch and ends clean.
    QString done;
    RunEnd end = kRunBuildFailed;
    error = buildNext(paths, &done, &end);
    FAULT_EXPECT(error.isEmpty() && done == id && end == kRunCompleted,
                 "the rebuild after the recovery did not complete: " + error);
    error = checkReady(paths, id);
    FAULT_EXPECT(error.isEmpty(), "after the rebuild: " + error);
    FAULT_EXPECT(!hadActive || column(id, "active_generation") != p.oldGeneration,
                 "the rebuild kept the old generation");
    lines->append(pointText(p.point, p.rebuild) + " ok");
    return QString();
}

/** A real kill left by an earlier run: verify the recovery of the scratch library in `killRoot`. */
QString verifyPendingKill(const QString &killRoot, QStringList *lines)
{
    Pending pending;
    if (!readPending(killRoot, &pending)) {
        return "unreadable pending note of the real kill";
    }
    ScratchDb scratch(killRoot, false);
    if (!scratch.error().isEmpty()) {
        return scratch.error();
    }
    const QString error = verifyAfterCrash(scratch.paths(), pending, lines);
    lines->append("real kill " + pointText(pending.point, pending.rebuild) +
                  (error.isEmpty() ? QString(": recovered") : QString(": FAILED")));
    return error;
}

/** One simulated crash scenario on a fresh scratch library. */
QString simulatedCrash(const QString &root, FaultPoint point, bool rebuild, QStringList *lines)
{
    ScratchDb scratch(root, true);
    if (!scratch.error().isEmpty()) {
        return scratch.error();
    }
    Pending pending;
    pending.point = point;
    QString error = prepare(scratch.paths(), root, rebuild, &pending);
    if (error.isEmpty()) {
        error = runUntilCrash(scratch.paths(), pending, kFaultModeStop);
    }
    if (error.isEmpty()) {
        error = verifyAfterCrash(scratch.paths(), pending, lines);
    }
    FaultInjector::instance().reset();
    return error;
}

/** The real kill: prepares the scenario, leaves the note and runs until the process ends. */
QString realKill(const QString &killRoot, const FaultMarker &marker)
{
    ScratchDb scratch(killRoot, true);
    if (!scratch.error().isEmpty()) {
        return scratch.error();
    }
    Pending pending;
    pending.point = marker.point;
    QString error = prepare(scratch.paths(), killRoot, marker.rebuild, &pending);
    if (error.isEmpty() && !writePending(killRoot, pending)) {
        error = "cannot write the pending note";
    }
    return error.isEmpty() ? runUntilCrash(scratch.paths(), pending, kFaultModeKill) : error;
}

QString readMarker(const QString &sharedFolder, FaultMarker *marker, bool *present)
{
    *present = false;
    const QString path = sharedFolder + "/fault-kill.txt";
    if (sharedFolder.isEmpty() || !QFileInfo(path).isFile()) {
        return QString();
    }
    QFile in(path);
    const QByteArray bytes = in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
    in.close();
    QFile::remove(path);   // one kill per marker
    if (!parseFaultMarker(bytes.constData(), marker)) {
        return "bad fault-kill.txt marker (use: <point> [first|rebuild])";
    }
    *present = true;
    return QString();
}

class FaultCommitCase : public SelfTestCase
{
public:
    explicit FaultCommitCase(const QString &sharedFolder) : m_shared(sharedFolder) {}
    QString id() const { return "fault-commit"; }
    QString englishName() const { return "Fault injection: crash at each commit step"; }
    QString title() const { return "Fault: commit crash"; }
    QString hint() const
    {
        return "Stops a real queue build at each commit step (before sync, before rename, after rename, "
               "before the database, inside the transaction) for a first build and a rebuild, then runs "
               "the startup recovery and checks that no book is READY without a valid generation. A fault-kill.txt marker ends the process for real.";
    }
    int timeoutMs() const { return 240000; }

    SelfTestOutcome execute()
    {
        QStringList lines, failures;
        const QString killRoot = StoragePaths::defaultRoot() + "/selftest-fault-kill";

        // 1. A real kill left by an earlier run is verified first (the app was restarted).
        if (QFileInfo(pendingPath(killRoot)).isFile()) {
            const QString error = verifyPendingKill(killRoot, &lines);
            if (!error.isEmpty()) {
                failures << "after the real kill: " + error;
            }
            ImportJob::removeTree(killRoot);
        }

        // 2. The simulated crash at every point, for a first build and for a rebuild.
        const QString root = StoragePaths::defaultRoot() + "/selftest-fault";
        for (int rebuild = 0; rebuild < 2; ++rebuild) {
            for (int i = 0; i < 5; ++i) {
                const QString error = simulatedCrash(root, kCrashPoints[i], rebuild != 0, &lines);
                if (!error.isEmpty()) {
                    failures << pointText(kCrashPoints[i], rebuild != 0) + ": " + error;
                }
            }
        }
        ImportJob::removeTree(root);

        // 3. The real kill: this never returns when the point is reached.
        FaultMarker marker;
        bool present = false;
        const QString markerError = readMarker(m_shared, &marker, &present);
        if (!markerError.isEmpty()) {
            failures << markerError;
        }
        if (present && failures.isEmpty()) {
            const QString error = realKill(killRoot, marker);
            // Reached only when the point did not end the process.
            failures << "the real kill at " + pointText(marker.point, marker.rebuild) +
                        " did not end the process: " + error;
            ImportJob::removeTree(killRoot);
        }

        if (!failures.isEmpty()) {
            return SelfTestOutcome(kStatusFail, failures.join("; ") + " | " + lines.join("; "));
        }
        return SelfTestOutcome(kStatusPass, lines.join("; "));
    }

private:
    QString m_shared;
};

} // namespace

SelfTestCase *createFaultCommitSelfTest(const QString &sharedFolder)
{
    return new FaultCommitCase(sharedFolder);
}
