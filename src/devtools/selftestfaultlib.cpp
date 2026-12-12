// Fault self-test helpers. Debug builds only (BR_DEVTOOLS).
#include "selftestfaultlib.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>

#include "core/bbifformat.h"
#include "platform/bbifyield.h"
#include "platform/importjob.h"
#include "platform/librarysourcemanager.h"
#include "platform/libraryvolumes.h"

using namespace berryreader::core;

namespace faultlib {

const char *const kConnection = "selftest-fault";
const char *const kBuildConnection = "selftest-fault-build";

namespace {

/** QThread::msleep is protected in Qt 4.8: this exposes it. */
class Sleeper : public QThread
{
public:
    static void ms(unsigned long t) { QThread::msleep(t); }
};

} // namespace

ScratchDb::ScratchDb(const QString &root, bool clean)
    : m_db(kConnection)
    , m_paths(root)
{
    if (clean) {
        ImportJob::removeTree(root);
    }
    if (!m_db.open(m_paths.databaseFile(), &m_error)) {
        m_error = "scratch database: " + m_error;
    }
}

HeldBuild::HeldBuild(const StoragePaths &paths, const QueueJob &job, BbifPauseSink *sink)
    : m_paths(paths)
    , m_job(job)
    , m_sink(sink)
{
    result.end = kRunBuildFailed;
}

void HeldBuild::run()
{
    {
        Database db(kBuildConnection);
        QString error;
        if (!db.open(m_paths.databaseFile(), &error)) {
            return;
        }
        QueueEngine engine(m_paths, db.connectionName());
        result = engine.runBuild(m_job, m_sink, 0);
    }
}

bool waitUntilWaiting(const BbifPauseSink &sink, int timeoutMs)
{
    for (int waited = 0; waited < timeoutMs && !sink.isWaiting(); waited += 50) {
        Sleeper::ms(50);
    }
    return sink.isWaiting();
}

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

std::string bookText(const char *seed)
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

QString registerBooks(const StoragePaths &paths, const QString &root, int count,
                      QStringList *ids, QStringList *files)
{
    QStringList internalRoots, sdRoots;
    internalRoots << root + "/device" << QFileInfo(root + "/device").canonicalFilePath();
    const LibraryVolumes volumes(internalRoots, sdRoots);
    ids->clear();
    files->clear();
    for (int i = 0; i < count; ++i) {
        const QString file = QString("%1/device/lib/book%2.txt").arg(root).arg(i + 1);
        const QByteArray seed = QString("book%1").arg(i + 1).toLatin1();
        FAULT_EXPECT(writeFile(file, bookText(seed.constData())), "cannot write a fixture book");
        const AddBookOutcome out = LibrarySourceManager(paths, kConnection, volumes)
                                       .addBookFile(file, 0, 0);
        FAULT_EXPECT(out.status == kSourceAdded && out.registration.status == kRegisteredNew,
                     "a fixture book was not registered: " + out.detail + out.registration.detail);
        ids->append(out.registration.bookId);
        files->append(file);
    }
    return QString();
}

QString buildNext(const StoragePaths &paths, QString *bookId, RunEnd *end)
{
    QueueEngine engine(paths, kConnection);
    QueueJob job;
    bool found = false;
    QString error;
    FAULT_EXPECT(engine.nextRunnable(&job, &found, &error), "nextRunnable failed: " + error);
    if (!found) {
        bookId->clear();
        return QString();
    }
    FAULT_EXPECT(engine.markStarted(&job, &error), "markStarted failed: " + error);
    BbifPauseSink sink;
    const JobRunResult result = engine.runBuild(job, &sink, 0);
    FAULT_EXPECT(engine.finish(job, result, true, &error), "finish failed: " + error);
    *bookId = job.bookId();
    *end = result.end;
    return QString();
}

int generationFolders(const StoragePaths &paths, const QString &bookId)
{
    const QString dir = paths.optimizedDirectory(bookId);
    return dir.isEmpty()
        ? 0 : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden).size();
}

QString checkReady(const StoragePaths &paths, const QString &bookId)
{
    FAULT_EXPECT(column(bookId, "state") == "READY", "the book is not READY: " + column(bookId, "state"));
    const QString generation = column(bookId, "active_generation");
    FAULT_EXPECT(!generation.isEmpty() &&
                 column(bookId, "native_format_version").toInt() == int(kBbifVersion),
                 "no active generation");
    FAULT_EXPECT(QFileInfo(paths.optimizedGenerationDirectory(bookId, generation) + "/manifest.json").isFile(),
                 "the active generation has no manifest");
    FAULT_EXPECT(scalar(QString("SELECT count(*) FROM chapters WHERE book_id = '%1'").arg(bookId)).toInt() > 0,
                 "no chapter rows");
    FAULT_EXPECT(column(bookId, "attempt_count") == "0", "the attempts were not reset");
    FAULT_EXPECT(scalar(QString("SELECT state FROM processing_jobs WHERE book_id = '%1'").arg(bookId)) == "READY",
                 "the job row is not READY");
    FAULT_EXPECT(!QFileInfo(paths.bbifStagingDirectory(bookId)).exists(), "the staging folder was left behind");
    FAULT_EXPECT(generationFolders(paths, bookId) == 1, "more than one generation folder is left");
    return QString();
}

QString checkNoReadyWithoutGeneration(const StoragePaths &paths)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    FAULT_EXPECT(query.exec("SELECT id, state, active_generation, native_format_version FROM books"),
                 "cannot list the books");
    while (query.next()) {
        const QString id = query.value(0).toString();
        const QString state = query.value(1).toString();
        if (state == "READY") {
            const QString generation = query.value(2).toString();
            const bool valid = !generation.isEmpty() &&
                query.value(3).toInt() == int(kBbifVersion) &&
                QFileInfo(paths.optimizedGenerationDirectory(id, generation) + "/manifest.json").isFile();
            FAULT_EXPECT(valid, "a book is READY without a valid generation");
        } else {
            FAULT_EXPECT(state == "QUEUED" || state == "PROCESSING" || state == "PAUSED" ||
                         state == "FAILED", "unknown book state " + state);
        }
    }
    return QString();
}

bool tamperFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadWrite)) {
        return false;
    }
    const qint64 size = file.size();
    bool ok = false;
    if (size > 0) {
        char byte = 0;
        ok = file.seek(size / 2) && file.read(&byte, 1) == 1;
        if (ok) {
            byte = static_cast<char>(byte ^ 0x5A);
            ok = file.seek(size / 2) && file.write(&byte, 1) == 1;
        }
    } else {
        ok = file.write("x", 1) == 1;
    }
    file.close();
    return ok;
}

} // namespace faultlib
