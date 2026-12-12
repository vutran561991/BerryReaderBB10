#include "selftestdatabasev3.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/databaseschema.h"
#include "platform/jobrepository.h"
#include "platform/libraryfolderrepository.h"

namespace {

const char *const kRawConnection = "selftest-db-v2raw";
const char *const kConnection = "selftest-db-v3";
const char *const kBookId = "00000000-0000-4000-8000-0000000000a1";
const char *const kSecondBookId = "00000000-0000-4000-8000-0000000000a2";

void removeFiles(const QString &file)
{
    QFile::remove(file);
    QFile::remove(file + "-wal");
    QFile::remove(file + "-shm");
}

/** Runs one scalar query on the v3 connection; an invalid variant on failure. */
QVariant scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0);
    }
    return QVariant();
}

/** Creates the scratch v2 database with one book, one position and one bookmark. */
QString createV2(const QString &file)
{
    QString error;
    // The scratch folder may not exist yet; SQLite does not create parent directories.
    QDir().mkpath(QFileInfo(file).absolutePath());
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", kRawConnection);
        db.setDatabaseName(file);
        if (!db.open()) {
            error = "cannot create the scratch v2 database";
        } else {
            QSqlQuery q(db);
            for (int step = 1; step <= 2 && error.isEmpty(); ++step) {
                const QStringList statements = schemaStepStatements(step);
                for (int i = 0; i < statements.size(); ++i) {
                    if (!q.exec(statements.at(i))) {
                        error = QString("v%1 ddl failed: %2").arg(step).arg(q.lastError().text());
                        break;
                    }
                }
            }
            const QString id = kBookId;
            if (error.isEmpty() &&
                (!q.exec("PRAGMA user_version = 2") ||
                 !q.exec("INSERT INTO books (id, format, title, sha256, state, native_format_version,"
                         " active_generation, added_at) VALUES ('" + id +
                         "', 'epub', 'Kept', 'sha-kept', 'READY', 1, 'gen-1', 100)") ||
                 !q.exec("INSERT INTO reading_state (book_id, updated_at) VALUES ('" + id + "', 100)") ||
                 !q.exec("INSERT INTO bookmarks (book_id, created_at) VALUES ('" + id + "', 100)"))) {
                error = "v2 seed failed: " + q.lastError().text();
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(kRawConnection);
    return error;
}

/** The data survived and every v3 object and default is there. */
QString checkUpgraded(const QString &file)
{
    Database db(kConnection);
    QString error;
    if (!db.open(file, &error)) {
        return "v2 to v3 open failed: " + error;
    }
    if (db.schemaVersion() != 3 || latestSchemaVersion() != 3) {
        return QString("expected schema v3, got v%1").arg(db.schemaVersion());
    }
    const QString where = QString(" FROM books WHERE id = '%1'").arg(kBookId);
    if (scalar("SELECT count(*)" + where + " AND title = 'Kept' AND state = 'READY'"
               " AND active_generation = 'gen-1' AND native_format_version = 1").toInt() != 1) {
        return "the v2 book changed during the upgrade";
    }
    if (scalar("SELECT count(*) FROM reading_state").toInt() != 1 ||
        scalar("SELECT count(*) FROM bookmarks").toInt() != 1) {
        return "reading position or bookmark lost during the upgrade";
    }
    const char *const objects[] = { "library_folders", "book_sources", "processing_jobs",
                                    "book_sources_path", "book_sources_sha256", "book_sources_book",
                                    "book_sources_folder", "processing_jobs_order" };
    for (unsigned i = 0; i < sizeof(objects) / sizeof(objects[0]); ++i) {
        if (scalar(QString("SELECT count(*) FROM sqlite_master WHERE name = '%1'")
                       .arg(objects[i])).toInt() != 1) {
            return QString("v3 object %1 is missing").arg(objects[i]);
        }
    }
    if (scalar("SELECT count(*)" + where + " AND manifest_sha256 = '' AND index_sha256 = ''"
               " AND styles_sha256 = '' AND toc_sha256 = '' AND attempt_count = 0"
               " AND build_error_code = ''").toInt() != 1) {
        return "the new books columns do not have their defaults";
    }
    {
        // PRAGMA table_info (not the table-valued function: Qt 4.8 bundles an old SQLite).
        QSqlQuery columns(QSqlDatabase::database(kConnection, false));
        if (!columns.exec("PRAGMA table_info(processing_jobs)")) {
            return "cannot read processing_jobs columns: " + columns.lastError().text();
        }
        int count = 0;
        while (columns.next()) {
            ++count;
            if (columns.value(1).toString().contains("priority")) {
                return "processing_jobs has a priority column";
            }
        }
        if (count != 11) {
            return QString("processing_jobs has %1 columns, expected 11").arg(count);
        }
    }
    return QString();
}

/** Repositories round trip and ON DELETE CASCADE, on the open v3 connection. */
QString checkRepositories()
{
    QString error;
    BookRepository books(kConnection);
    BookDigests digests;
    digests.manifest = "m";
    digests.index = "i";
    digests.styles = "s";
    digests.toc = "t";
    bool found = false;
    BookDigests read;
    if (!books.updateDigests(kBookId, digests, &error) ||
        !books.findDigests(kBookId, &found, &read, &error) || !found || read.manifest != "m" ||
        read.index != "i" || read.styles != "s" || read.toc != "t") {
        return "digest round trip failed: " + error;
    }
    int attempts = -1;
    QString code;
    if (!books.updateAttempts(kBookId, 2, "interrupted", &error) ||
        !books.findAttempts(kBookId, &found, &attempts, &code, &error) || !found || attempts != 2 ||
        code != "interrupted") {
        return "attempt count round trip failed: " + error;
    }
    BookRecord second;
    second.id = kSecondBookId;
    second.format = "txt";
    second.sha256 = "sha-second";
    if (!books.insertBook(second, &error) || books.countBooks(&error) != 2) {
        return "second book or countBooks failed: " + error;
    }

    LibraryFolderRepository folders(kConnection);
    LibraryFolderRecord folder;
    folder.path = "/accounts/1000/shared/books";
    qint64 folderId = 0;
    if (!folders.insertFolder(folder, &folderId, &error) || folderId <= 0 ||
        folders.insertFolder(folder, 0, &error) || folders.countFolders(&error) != 1) {
        return "folder insert, duplicate refusal or count failed: " + error;
    }
    BookSourceRecord inFolder;
    inFolder.bookId = kBookId;
    inFolder.kind = "folder";
    inFolder.folderId = folderId;
    inFolder.path = "sub/kept.epub";
    inFolder.size = 10;
    inFolder.sha256 = "sha-kept";
    BookSourceRecord single;
    single.bookId = kSecondBookId;
    single.kind = "file";
    single.path = "/accounts/1000/shared/books/one.txt";
    BookSourceRecord bad = single;
    bad.folderId = folderId;   // kind "file" with a folder
    qint64 sourceId = 0;
    if (!folders.insertSource(inFolder, &sourceId, &error) || sourceId <= 0 ||
        !folders.insertSource(single, 0, &error) || folders.insertSource(bad, 0, &error) ||
        folders.countSources(&error) != 2) {
        return "source insert or kind rule failed: " + error;
    }
    BookSourceRecord row;
    if (!folders.findSourceByPath(folderId, "sub/kept.epub", &found, &row, &error) || !found ||
        row.bookId != kBookId || row.size != 10 ||
        !folders.findSourceByPath(-1, single.path, &found, &row, &error) || !found ||
        row.folderId != -1 || row.kind != "file") {
        return "findSourceByPath failed: " + error;
    }
    QList<BookSourceRecord> list;
    if (!folders.listSourcesBySha256("sha-kept", &list, &error) || list.size() != 1 ||
        !folders.listSourcesForFolder(folderId, 0, 10, &list, &error) || list.size() != 1) {
        return "source lists failed: " + error;
    }
    QStringList only;
    if (!folders.booksOnlyInFolder(folderId, &only, &error) || only != QStringList(kBookId)) {
        return "booksOnlyInFolder failed: " + error;
    }

    JobRepository jobs(kConnection);
    JobRow job;
    job.bookId = kBookId;
    job.enqueueSeq = jobs.nextEnqueueSeq(&error);
    qint64 jobId = 0;
    if (job.enqueueSeq != 1 || !jobs.insertJob(job, &jobId, &error) || jobId <= 0 ||
        jobs.insertJob(job, 0, &error) || jobs.nextEnqueueSeq(&error) != 2) {
        return "job insert, one-job-per-book rule or sequence failed: " + error;
    }
    JobRow loaded;
    if (!jobs.updateJob(jobId, berryreader::core::kBookProcessing, "build", 1, "", "gen-2", &error) ||
        !jobs.findByBook(kBookId, &found, &loaded, &error) || !found ||
        loaded.state != berryreader::core::kBookProcessing || loaded.attemptCount != 1 ||
        loaded.generation != "gen-2" ||
        jobs.countByState(berryreader::core::kBookProcessing, &error) != 1) {
        return "job update or read failed: " + error;
    }
    QList<JobRow> all;
    if (!jobs.listJobs(10, &all, &error) || all.size() != 1) {
        return "listJobs failed: " + error;
    }

    // The old CHECK on books.state still refuses an unknown state (it was not touched).
    QSqlQuery bogus(QSqlDatabase::database(kConnection, false));
    if (bogus.exec("INSERT INTO books (id, sha256, state, added_at) VALUES ('x', 'x', 'BOGUS', 1)")) {
        return "the books.state CHECK constraint no longer refuses an unknown state";
    }

    // Cascades: the book takes its job and sources along; the folder takes its sources along.
    if (!folders.deleteFolder(folderId, &error) ||
        scalar("SELECT count(*) FROM book_sources WHERE kind = 'folder'").toInt() != 0) {
        return "deleting a folder did not remove its sources: " + error;
    }
    if (!books.deleteBook(kBookId, &error) ||
        scalar("SELECT count(*) FROM processing_jobs").toInt() != 0 ||
        scalar("SELECT count(*) FROM reading_state").toInt() != 0) {
        return "deleting a book did not remove its job and rows: " + error;
    }
    if (!books.deleteBook(kSecondBookId, &error) ||
        scalar("SELECT count(*) FROM book_sources").toInt() != 0) {
        return "deleting a book did not remove its sources: " + error;
    }
    return QString();
}

} // namespace

QString checkSchemaV3Upgrade(const QString &file)
{
    removeFiles(file);
    QString error = createV2(file);
    if (error.isEmpty()) {
        error = checkUpgraded(file);
    }
    if (error.isEmpty()) {
        Database db(kConnection);
        QString openError;
        if (!db.open(file, &openError)) {
            error = "reopen of the v3 database failed: " + openError;
        } else {
            error = checkRepositories();
        }
    }
    removeFiles(file);
    return error;
}
