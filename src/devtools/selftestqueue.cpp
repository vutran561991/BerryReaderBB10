// Device self-test "queue-worker". Debug builds only (BR_DEVTOOLS).
#include "selftestqueue.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QThread>
#include <QtCore/QUuid>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include <string>

#include "core/bbifformat.h"
#include "core/zipfixture.h"
#include "platform/bbifintegrity.h"
#include "platform/bbifyield.h"
#include "platform/bookactivity.h"
#include "platform/bookdeleter.h"
#include "platform/bookrepository.h"
#include "platform/booksourceresolver.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/librarysourcemanager.h"
#include "platform/libraryvolumes.h"
#include "platform/queueengine.h"
#include "platform/queueops.h"
#include "platform/readingrepository.h"
#include "platform/startuprecovery.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-queue";
const char *const kBuildConnection = "selftest-queue-build";

#define EXPECT(cond, message) \
    do { if (!(cond)) { return QString(message); } } while (0)

bool writeFile(const QString &path, const std::string &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) ||
        !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const bool ok = out.write(data.data(), static_cast<qint64>(data.size())) ==
                    static_cast<qint64>(data.size());
    out.close();
    return ok;
}

std::string text(const char *seed)
{
    std::string out;
    for (int i = 0; i < 80; ++i) {
        out += std::string(seed) + " line " + std::string(1, static_cast<char>('a' + i % 26)) +
               ": the quick brown fox jumps over the lazy dog.\n";
    }
    return out;
}

QString scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    return query.exec(sql) && query.next() ? query.value(0).toString() : QString("?");
}

QString column(const QString &bookId, const char *name)
{
    return scalar(QString("SELECT %1 FROM books WHERE id = '%2'").arg(QLatin1String(name), bookId));
}

bool execSql(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    return query.exec(sql);
}

/** Builds the next runnable job with the real engine, exactly as ProcessingWorker does (no UI). */
QString runNext(const StoragePaths &paths, QString *bookId, RunEnd *end)
{
    QueueEngine engine(paths, kConnection);
    QueueJob job;
    bool found = false;
    QString error;
    EXPECT(engine.nextRunnable(&job, &found, &error), "nextRunnable failed: " + error);
    if (!found) {
        bookId->clear();
        return QString();
    }
    EXPECT(engine.markStarted(&job, &error), "markStarted failed: " + error);
    BbifPauseSink sink;
    const JobRunResult result = engine.runBuild(job, &sink, 0);
    EXPECT(engine.finish(job, result, true, &error), "finish failed: " + error);
    *bookId = job.bookId();
    *end = result.end;
    return QString();
}

/** QThread::msleep is protected in Qt 4.8: this exposes it. */
class Sleeper : public QThread
{
public:
    static void ms(unsigned long t) { QThread::msleep(t); }
};

/** A running build on its own connection, held at its first yield point by a paused sink. */
class BuildThread : public QThread
{
public:
    BuildThread(const StoragePaths &paths, const QueueJob &job, BbifPauseSink *sink)
        : end(kRunBuildFailed), m_paths(paths), m_job(job), m_sink(sink) {}

    RunEnd end;
    JobRunResult result;   ///< The whole result, for QueueEngine::finish on the owner's connection.

protected:
    void run()
    {
        Database db(kBuildConnection);
        QString error;
        if (!db.open(m_paths.databaseFile(), &error)) {
            return;
        }
        QueueEngine engine(m_paths, db.connectionName());
        result = engine.runBuild(m_job, m_sink, 0);
        end = result.end;
        // As ProcessingWorker: a delete-stopped run writes nothing, the registry is released last.
        ActiveJobRegistry::instance().end();
    }

private:
    StoragePaths m_paths;
    QueueJob m_job;
    BbifPauseSink *m_sink;
};

QString registerFiles(const StoragePaths &paths, const QString &root, QStringList *ids,
                      QStringList *files)
{
    QStringList internalRoots, sdRoots;
    internalRoots << root + "/device" << QFileInfo(root + "/device").canonicalFilePath();
    const LibraryVolumes volumes(internalRoots, sdRoots);
    const QString lib = root + "/device/lib";
    files->clear();
    *files << lib + "/one.epub" << lib + "/two.txt" << lib + "/three.txt";
    EXPECT(writeFile((*files)[0], epub2Fixture()) && writeFile((*files)[1], text("two")) &&
           writeFile((*files)[2], text("three")), "cannot write the fixture books");
    ids->clear();
    for (int i = 0; i < files->size(); ++i) {
        const AddBookOutcome out = LibrarySourceManager(paths, kConnection, volumes)
                                       .addBookFile(files->at(i), 0, 0);
        EXPECT(out.status == kSourceAdded && out.registration.status == kRegisteredNew,
               "a fixture book was not registered: " + out.detail + out.registration.detail);
        ids->append(out.registration.bookId);
    }
    return QString();
}

QString checkBuilt(const StoragePaths &paths, const QString &id)
{
    EXPECT(column(id, "state") == "READY", "the book is not READY after its job");
    const QString gen = column(id, "active_generation");
    EXPECT(!gen.isEmpty() && column(id, "native_format_version").toInt() == int(kBbifVersion),
           "no active generation after the job");
    EXPECT(QFileInfo(paths.optimizedGenerationDirectory(id, gen) + "/manifest.json").isFile(),
           "the active generation has no manifest");
    EXPECT(scalar(QString("SELECT count(*) FROM chapters WHERE book_id = '%1'").arg(id)).toInt() > 0,
           "the activation wrote no chapter rows");
    EXPECT(column(id, "attempt_count") == "0" && column(id, "build_error_code").isEmpty(),
           "the attempts were not reset by the activation");
    EXPECT(scalar(QString("SELECT state FROM processing_jobs WHERE book_id = '%1'").arg(id)) == "READY",
           "the job row is not READY");
    EXPECT(!column(id, "sha256").isEmpty() && !QFileInfo(paths.originalDirectory(id)).exists(),
           "a copy of the book exists");
    EXPECT(!QFileInfo(paths.bbifStagingDirectory(id)).exists(), "the staging folder was left behind");
    return QString();
}

QString runScenario(const QString &root, QStringList *lines)
{
    const StoragePaths paths(root);
    QStringList ids, files;
    QString error = registerFiles(paths, root, &ids, &files);
    EXPECT(error.isEmpty(), error);
    const QString epub = ids.at(0), two = ids.at(1), three = ids.at(2);
    EXPECT(scalar("SELECT count(*) FROM books WHERE state = 'QUEUED'") == "3" &&
           scalar("SELECT count(*) FROM processing_jobs WHERE state = 'QUEUED'") == "3",
           "the three books are not QUEUED with a job");

    // 1. An edit while QUEUED is allowed and survives the activation.
    EXPECT(execSql(QString("UPDATE books SET title = 'Edited by hand', metadata_locked_fields = 'title'"
                           " WHERE id = '%1'").arg(epub)), "cannot edit the queued book");

    // 2. FIFO: the queue builds the books in registration order, one at a time, to READY.
    QString order;
    for (int i = 0; i < 3; ++i) {
        QString id;
        RunEnd end = kRunBuildFailed;
        error = runNext(paths, &id, &end);
        EXPECT(error.isEmpty(), error);
        EXPECT(!id.isEmpty() && end == kRunCompleted, "a job did not complete");
        error = checkBuilt(paths, id);
        EXPECT(error.isEmpty(), error);
        order += id == epub ? "1" : (id == two ? "2" : "3");
    }
    EXPECT(order == "123", "the queue did not run in FIFO order: " + order);
    EXPECT(column(epub, "title") == "Edited by hand" && column(epub, "metadata_locked_fields") == "title",
           "the activation overwrote the edit made while the book was queued");
    QString none;
    RunEnd unused = kRunCompleted;
    EXPECT(runNext(paths, &none, &unused).isEmpty() && none.isEmpty(), "an empty queue produced a job");
    lines->append("3 books built in FIFO order; edit while queued kept");

    // 3. The reader's loader opens READY books only and says why for the others.
    ReadingRepository reading(kConnection);
    ReadingBook book;
    EXPECT(reading.loadBook(two, &book, &error) == kReadingOk, "loadBook refused a READY book");
    const QString oldGeneration = column(two, "active_generation");
    EXPECT(QueueOps(paths, kConnection).rebuild(two, &error) == kQueueOpOk, "rebuild was not queued: " + error);
    EXPECT(column(two, "state") == "QUEUED" && column(two, "active_generation") == oldGeneration,
           "a rebuild must keep the old generation until the new one is active");
    ReadingBook queuedBook;
    EXPECT(reading.loadBook(two, &queuedBook, &error) == kReadingNotReady && queuedBook.state == kBookQueued &&
           readingErrorForRefusal(queuedBook.state, true, true) == kReadingBuilding,
           "the reader did not refuse the queued book as 'being prepared'");
    EXPECT(readingErrorForRefusal(kBookReady, false, true) == kReadingUnavailable,
           "an unavailable file is not refused");
    QString id;
    RunEnd end = kRunBuildFailed;
    EXPECT(runNext(paths, &id, &end).isEmpty() && id == two && end == kRunCompleted, "the rebuild job did not run");
    EXPECT(checkBuilt(paths, two).isEmpty() && column(two, "active_generation") != oldGeneration,
           "the rebuild did not switch to a new generation");
    EXPECT(!QFileInfo(paths.optimizedGenerationDirectory(two, oldGeneration)).exists(),
           "the old generation was not swept after the switch");
    lines->append("rebuild enqueued, old generation kept until the switch, then swept");

    // 4. Rebuild is refused for the open book and for a book that is not READY.
    OpenBookRegistry::instance().set(epub);
    EXPECT(QueueOps(paths, kConnection).rebuild(epub, &error) == kQueueOpOpenBook, "rebuild of the open book was accepted");
    EXPECT(BookDeleter::remove(paths, kConnection, epub, kDeleteKeepFile).status == kBookDeleteIsOpen,
           "the open book was deleted");
    OpenBookRegistry::instance().clear();
    EXPECT(QueueOps(paths, kConnection).retry(epub, &error) == kQueueOpNotAllowed, "retry of a READY book was accepted");
    lines->append("open book refused for rebuild and delete");

    // 5. Startup recovery.
    EXPECT(QueueOps(paths, kConnection).rebuild(three, &error) == kQueueOpOk, "cannot queue book three");
    EXPECT(execSql(QString("UPDATE books SET state = 'PROCESSING', attempt_count = 0 WHERE id = '%1'").arg(three)) &&
           execSql(QString("UPDATE processing_jobs SET state = 'PROCESSING', attempt_count = 0 WHERE book_id = '%1'").arg(three)),
           "cannot fake an interrupted job");
    const QString orphanBook = QUuid::createUuid().toString().remove('{').remove('}');
    const QString orphanStaging = QUuid::createUuid().toString().remove('{').remove('}');
    EXPECT(writeFile(paths.bbifBookDirectory(orphanBook) + "/g1/manifest.json", "{}") &&
           writeFile(paths.bbifStagingRoot() + "/" + orphanStaging + "/x", "x") &&
           writeFile(paths.optimizedDirectory(epub) + "/g-orphan/manifest.json", "{}") &&
           writeFile(paths.bookDirectory(orphanBook) + "/original/x.txt", "x") &&
           writeFile(paths.coverDirectory(orphanBook) + "/thumb.jpg", "x"),
           "cannot create the orphan folders");
    RecoverySummary recovered = StartupRecovery(paths, kConnection).run(0);
    EXPECT(recovered.ok && recovered.jobsRequeued == 1, "the interrupted job was not requeued");
    EXPECT(column(three, "state") == "QUEUED" && column(three, "attempt_count") == "1",
           "the requeued book is not QUEUED with attempt 1");
    EXPECT(!QFileInfo(paths.bbifBookDirectory(orphanBook)).exists() &&
           !QFileInfo(paths.bbifStagingRoot() + "/" + orphanStaging).exists() &&
           !QFileInfo(paths.bookDirectory(orphanBook)).exists() &&
           !QFileInfo(paths.coverDirectory(orphanBook)).exists(),
           "orphan staging or the folders of a deleted book were not removed");
    EXPECT(!QFileInfo(paths.optimizedDirectory(epub) + "/g-orphan").exists() &&
           QFileInfo(paths.optimizedGenerationDirectory(epub, column(epub, "active_generation"))).isDir(),
           "the unreferenced generation was not removed, or the active one was");
    EXPECT(execSql(QString("UPDATE books SET state = 'PROCESSING', attempt_count = 2 WHERE id = '%1'").arg(three)) &&
           execSql(QString("UPDATE processing_jobs SET state = 'PROCESSING', attempt_count = 2 WHERE book_id = '%1'").arg(three)),
           "cannot fake a second interruption");
    recovered = StartupRecovery(paths, kConnection).run(0);
    EXPECT(recovered.jobsFailed == 1 && column(three, "state") == "FAILED" && !column(three, "state_error").isEmpty(),
           "the third interruption did not end as FAILED");
    EXPECT(QueueOps(paths, kConnection).retry(three, &error) == kQueueOpOk &&
           column(three, "state") == "QUEUED" && column(three, "attempt_count") == "0",
           "a manual retry did not reset the attempts");
    lines->append("recovery: requeued with attempt+1, FAILED at the limit, orphans removed, retry resets");

    // 6. A queued book whose file is unavailable is skipped without FAILED and keeps its place.
    const QString moved = files.at(2) + ".away";
    EXPECT(QFile::rename(files.at(2), moved), "cannot move the book file away");
    EXPECT(runNext(paths, &id, &end).isEmpty() && id.isEmpty(), "a job with an unavailable file was started");
    EXPECT(column(three, "state") == "QUEUED" && column(three, "attempt_count") == "0",
           "an unavailable file changed the book (it must keep its place, not FAILED)");
    EXPECT(QFile::rename(moved, files.at(2)), "cannot put the book file back");
    EXPECT(runNext(paths, &id, &end).isEmpty() && id == three && end == kRunCompleted, "the book did not build once its file was back");
    lines->append("unavailable file: skipped, not FAILED, built when the file came back");

    // 6b. An edit made while the job is PROCESSING survives the activation commit. The build is
    // held at its first yield point by a paused sink, the edit is written on the owner's connection
    // while the book row says PROCESSING, then the build resumes and activates.
    const QString generationBefore = column(two, "active_generation");
    EXPECT(QueueOps(paths, kConnection).rebuild(two, &error) == kQueueOpOk, "cannot queue book two for the edit test");
    {
        QueueEngine editEngine(paths, kConnection);
        QueueJob editJob;
        bool editFound = false;
        EXPECT(editEngine.nextRunnable(&editJob, &editFound, &error) && editFound && editJob.bookId() == two,
               "no job for book two");
        EXPECT(editEngine.markStarted(&editJob, &error), "markStarted failed: " + error);
        BbifPauseSink editSink;
        editSink.pause();
        ActiveJobRegistry::instance().begin(two, &editSink);
        BuildThread editThread(paths, editJob, &editSink);
        editThread.start();
        // Bounded wait (about 20 s): the build must reach its pause before the edit is made.
        for (int i = 0; i < 400 && !editSink.isWaiting(); ++i) {
            Sleeper::ms(50);
        }
        const bool reachedPause = editSink.isWaiting();
        const QString stateDuring = column(two, "state");
        const bool edited = reachedPause && stateDuring == "PROCESSING" &&
            execSql(QString("UPDATE books SET title = 'Edited while processing', author = 'Hand author',"
                            " metadata_locked_fields = 'title,author' WHERE id = '%1'").arg(two));
        editSink.resume();
        editThread.wait();
        EXPECT(reachedPause, "the build did not reach its pause point");
        EXPECT(stateDuring == "PROCESSING", "the book was not PROCESSING while the build was held: " + stateDuring);
        EXPECT(edited, "cannot edit the processing book");
        EXPECT(editThread.end == kRunCompleted, "the held build did not complete after the resume");
        EXPECT(editEngine.finish(editJob, editThread.result, true, &error), "finish failed: " + error);
        EXPECT(column(two, "state") == "READY" && column(two, "active_generation") != generationBefore,
               "the held build did not activate a new generation");
        EXPECT(column(two, "title") == "Edited while processing" && column(two, "author") == "Hand author" &&
               column(two, "metadata_locked_fields") == "title,author",
               "the activation overwrote the edit made while the book was PROCESSING");
        EXPECT(checkBuilt(paths, two).isEmpty(), "the book is not completely built after the held run");
    }
    lines->append("edit while PROCESSING (build held at its pause point) kept after the activation");

    // 7. A delete that arrives while a job is running stops the job, then removes the row first.
    EXPECT(QueueOps(paths, kConnection).rebuild(three, &error) == kQueueOpOk, "cannot queue book three again");
    QueueEngine engine(paths, kConnection);
    QueueJob job;
    bool found = false;
    EXPECT(engine.nextRunnable(&job, &found, &error) && found && job.bookId() == three, "no job for book three");
    EXPECT(engine.markStarted(&job, &error), "markStarted failed: " + error);
    BbifPauseSink sink;
    sink.pause();
    ActiveJobRegistry::instance().begin(three, &sink);
    BuildThread thread(paths, job, &sink);
    thread.start();
    const BookDeleteOutcome deleted = BookDeleter::remove(paths, kConnection, three, kDeleteKeepFile);
    thread.wait();
    EXPECT(deleted.status == kBookDeleted, "the delete did not complete: " + deleted.error);
    EXPECT(scalar(QString("SELECT count(*) FROM books WHERE id = '%1'").arg(three)) == "0" &&
           scalar(QString("SELECT count(*) FROM processing_jobs WHERE book_id = '%1'").arg(three)) == "0",
           "the row or the job of the deleted book is left");
    EXPECT(!QFileInfo(paths.bbifBookDirectory(three)).exists() && !QFileInfo(paths.bbifStagingDirectory(three)).exists() &&
           !QFileInfo(paths.coverDirectory(three)).exists(), "files of the deleted book are left");
    EXPECT(QFileInfo(files.at(2)).isFile(), "the user's file was deleted in the keep-file flow");
    lines->append(QString("delete during a job: job ended %1, row and files gone, file kept")
                      .arg(thread.end == kRunStopped ? "stopped" : "completed first"));

    // 8. The delete flows: with the file, and for a book whose file is gone.
    EXPECT(BookDeleter::remove(paths, kConnection, two, kDeleteWithFile).status == kBookDeleted &&
           !QFileInfo(files.at(1)).exists(), "delete with file did not remove the file");
    EXPECT(QFile::remove(files.at(0)), "cannot remove the first book file");
    EXPECT(BookDeleter::remove(paths, kConnection, epub, kDeleteMissingFile).status == kBookDeleted &&
           scalar("SELECT count(*) FROM books") == "0", "delete of a missing-file book failed");
    EXPECT(BookDeleter::remove(paths, kConnection, epub, kDeleteKeepFile).status == kBookDeleteNoBook,
           "an unknown book was accepted by the delete");
    lines->append("delete flows: keep file, with file, missing file");
    return QString();
}

class QueueWorkerCase : public SelfTestCase
{
public:
    QString id() const { return "queue-worker"; }
    QString englishName() const { return "Queue worker: build, recovery, rebuild, delete"; }
    QString title() const { return "Queue worker"; }
    QString hint() const
    {
        return "Runs fixture books of a scratch library through the queue engine to READY, checks "
               "FIFO order, the edit during QUEUED and during PROCESSING, rebuild as enqueue, startup recovery, the "
               "unavailable-file rule, the three delete flows and a delete during a running job. "
               "Never touches the real library.";
    }
    int timeoutMs() const { return 180000; }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-queue";
        ImportJob::removeTree(root);
        QStringList lines;
        QString error;
        {
            Database db(kConnection);
            if (!db.open(StoragePaths(root).databaseFile(), &error)) {
                error = "scratch database: " + error;
            } else {
                error = runScenario(root, &lines);
            }
        }
        QSqlDatabase::removeDatabase(kBuildConnection);
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(berryreader::core::kStatusFail, lines.join("; ") + "; FAILED: " + error);
        }
        return SelfTestOutcome(berryreader::core::kStatusPass, lines.join("; "));
    }
};

} // namespace

SelfTestCase *createQueueWorkerSelfTest()
{
    return new QueueWorkerCase;
}
