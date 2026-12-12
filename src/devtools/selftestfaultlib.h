#ifndef BERRYREADER_DEVTOOLS_SELFTESTFAULTLIB_H
#define BERRYREADER_DEVTOOLS_SELFTESTFAULTLIB_H

// Debug builds only (BR_DEVTOOLS). Helpers shared by the fault-injection
// self-tests (selftestfaultcommit.cpp, selftestfaultenv.cpp): a scratch library with fixture books
// that runs through the real QueueEngine, plus the invariants every fault scenario checks.

#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QThread>

#include <string>

#include "core/jobdecision.h"
#include "platform/bbifyield.h"
#include "platform/database.h"
#include "platform/queueengine.h"
#include "platform/storagepaths.h"

/** Returned by the check helpers: an empty string means every check passed, otherwise the reason. */
namespace faultlib {

/** The SQLite connection name of the scratch library of the fault self-tests. */
extern const char *const kConnection;

/**
 * The scratch library database of `root` (connection kConnection), open for the life of the object.
 * With `clean` the folder is removed first. The code base builds with gnu++98: no lambdas, so the
 * scenarios use this object instead of a callback.
 */
class ScratchDb
{
public:
    ScratchDb(const QString &root, bool clean);
    /** Empty when the database is open. */
    const QString &error() const { return m_error; }
    const StoragePaths &paths() const { return m_paths; }

private:
    ScratchDb(const ScratchDb &);
    ScratchDb &operator=(const ScratchDb &);
    Database m_db;
    StoragePaths m_paths;
    QString m_error;
};

/**
 * One build on its own thread and its own connection, held at its first yield point by a paused
 * sink: the scenario changes the environment (a file moved away, a fault armed) while the build
 * waits, then resumes the sink and waits for the thread. Only the build runs here; the end of the
 * run is written by the caller through QueueEngine::finish on the scratch connection.
 */
class HeldBuild : public QThread
{
public:
    HeldBuild(const StoragePaths &paths, const QueueJob &job, BbifPauseSink *sink);

    /** The whole result of runBuild, valid after wait(). */
    berryreader::core::RunEnd end() const { return result.end; }
    JobRunResult result;

protected:
    void run();

private:
    StoragePaths m_paths;
    QueueJob m_job;
    BbifPauseSink *m_sink;
};

/** Waits (at most `timeoutMs`) until the build is blocked in the paused sink. */
bool waitUntilWaiting(const BbifPauseSink &sink, int timeoutMs);

/** `condition` false returns the message from the calling function (which returns QString). */
#define FAULT_EXPECT(cond, message) \
    do { if (!(cond)) { return QString(message); } } while (0)

bool writeFile(const QString &path, const std::string &data);

/** About 5 KB of plain text for a TXT fixture book; `seed` makes the books differ. */
std::string bookText(const char *seed);

/** First column of the first row of `sql`, or "?" when the query fails (connection kConnection). */
QString scalar(const QString &sql);

/** `books.<name>` of the book, "?" on failure. */
QString column(const QString &bookId, const char *name);

bool execSql(const QString &sql);

/**
 * Registers `count` TXT books (book1.txt, ...) in place in `<root>/device/lib` through the real
 * LibrarySourceManager. Their ids go to `ids`, their paths to `files`. The books are QUEUED.
 */
QString registerBooks(const StoragePaths &paths, const QString &root, int count,
                      QStringList *ids, QStringList *files);

/**
 * Picks the next runnable job, builds it and writes its end, exactly as ProcessingWorker does.
 * `bookId` is empty when nothing could run.
 */
QString buildNext(const StoragePaths &paths, QString *bookId, berryreader::core::RunEnd *end);

/** Number of generation folders of the book under `BBIF/<id>/` (valid or not). */
int generationFolders(const StoragePaths &paths, const QString &bookId);

/**
 * A completely built READY book: state READY, an active generation with its manifest, chapter rows,
 * attempts reset, job row READY, no staging folder left.
 */
QString checkReady(const StoragePaths &paths, const QString &bookId);

/**
 * Over every book: READY means an active generation whose manifest is on disk; every
 * other book is QUEUED, PROCESSING, PAUSED or FAILED. Never READY without a valid generation.
 */
QString checkNoReadyWithoutGeneration(const StoragePaths &paths);

/** Flips one byte in the middle of the file (appends one when it is empty). False when it cannot. */
bool tamperFile(const QString &path);

} // namespace faultlib

#endif
