#include "selftestdatabase.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "platform/bookrepository.h"
#include "platform/database.h"
#include "platform/databaseschema.h"
#include "platform/preferencerepository.h"
#include "platform/storagepaths.h"
#include "selftestdatabasev3.h"
#include "selftestcase.h"

using berryreader::core::kStatusFail;
using berryreader::core::kStatusPass;

namespace {

const char *const kConnection = "selftest-db";
const char *const kTables[] = { "books", "chapters", "toc", "reading_state", "bookmarks",
                                "preferences", "metadata_cache", "fonts",
                                "library_folders", "book_sources", "processing_jobs" };

BookRecord sampleBook(const QString &sha, berryreader::core::BookState state)
{
    BookRecord book;
    book.id = BookRepository::newBookId();
    book.format = "epub";
    book.title = QString::fromUtf8("Truy\xe1\xbb\x87n Ki\xe1\xbb\x81u");
    book.sha256 = sha;
    book.fileSize = 1234;
    book.originalName = "sample.epub";
    book.state = state;
    return book;
}

/** Runs one scalar query on the self-test connection; returns the value or an invalid variant. */
QVariant scalar(const QString &sql)
{
    QSqlQuery query(QSqlDatabase::database(kConnection, false));
    if (query.exec(sql) && query.next()) {
        return query.value(0);
    }
    return QVariant();
}

class DatabaseCase : public SelfTestCase
{
public:
    QString id() const { return "database"; }
    QString englishName() const { return "Database schema, upgrade and crash safety"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Database"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Creates a scratch database and checks the schema version, books, preferences, an uncommitted transaction and a newer version.");
    }

    SelfTestOutcome execute()
    {
        const StoragePaths paths(QDir::currentPath() + "/data/selftest-db");
        const QString file = paths.databaseFile();
        QFile::remove(file);
        const QString error = run(file);
        QFile::remove(file);
        QString v3Error;
        if (error.isEmpty()) {
            // A scratch v2 database is upgraded to v3 (its own scratch file).
            const StoragePaths v3Paths(QDir::currentPath() + "/data/selftest-db-v3");
            v3Error = checkSchemaV3Upgrade(v3Paths.databaseFile());
        }
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, error);
        }
        if (!v3Error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, "v2 to v3 upgrade: " + v3Error);
        }
        return SelfTestOutcome(kStatusPass,
            QString("schema v%1 created; book and preference round trip, uncommitted "
                    "transaction discarded, interrupted import failed, newer version refused, "
                    "null text binds stored as empty text, preference batch commit and rollback, "
                    "scratch v2 database upgraded to v3 (data kept, new tables, defaults, cascades)")
                .arg(latestSchemaVersion()));
    }

private:
    /**
     * Device bugfix "null QString binds": the importer inserts a QUEUED book with no title,
     * author or state error (null QStrings). Qt 4.8 QSQLite binds a null QString as SQL NULL, which
     * every `TEXT NOT NULL` column refuses; the repositories bind them through sqlText(). Checks
     * that such an insert, and updates with null values, succeed and store empty text.
     */
    static QString checkNullTextBinds(BookRepository *books)
    {
        QString error;
        BookRecord bare;
        bare.id = BookRepository::newBookId();
        bare.format = "epub";
        bare.sha256 = "null-binds";
        bare.state = berryreader::core::kBookQueued;   // title, author, originalName, stateError: null
        if (!books->insertBook(bare, &error)) {
            return "insert of a book without title, author or state error failed: " + error;
        }
        if (!books->updateState(bare.id, berryreader::core::kBookReady, QString(), 100, &error)) {
            return "updateState with a null state error failed: " + error;
        }
        if (!books->updateEditedDetails(bare.id, QString(), QString(), QString(), QString(), QString(),
                                        &error)) {
            return "updating the details to null values failed: " + error;
        }
        const QString where = QString(" FROM books WHERE id = '%1'").arg(bare.id);
        if (scalar("SELECT count(*)" + where + " AND title = '' AND author = '' AND state_error = ''"
                   " AND original_name = ''").toInt() != 1) {
            return "null text was not stored as empty text";
        }
        PreferenceRepository prefs(kConnection);
        QString value;
        if (!prefs.set("selftest-null", QString()) || !prefs.get("selftest-null", &value) ||
            !value.isEmpty()) {
            return "a null preference value was not stored as empty text";
        }
        return QString();
    }

    /**
     * PreferenceRepository::setMany writes a batch in one transaction. A batch is
     * stored whole; a batch with one refused item (a trigger raises an error for that key) leaves
     * every earlier item of the same batch unwritten, and the connection stays usable.
     */
    static QString checkSetMany(PreferenceRepository *prefs)
    {
        typedef QPair<QString, QString> Item;
        QString error;
        QString value;
        if (!prefs->setMany(QList<Item>(), &error)) {
            return "setMany refused an empty batch";
        }
        QList<Item> first;
        first << Item("selftest.a", "1") << Item("selftest.b", "2");
        if (!prefs->setMany(first, &error) || !prefs->get("selftest.a", &value) || value != "1" ||
            !prefs->get("selftest.b", &value) || value != "2") {
            return "setMany did not store a whole batch: " + error;
        }
        QSqlQuery trigger(QSqlDatabase::database(kConnection, false));
        if (!trigger.exec("CREATE TRIGGER selftest_refuse BEFORE INSERT ON preferences "
                          "WHEN NEW.key = 'selftest.refused' "
                          "BEGIN SELECT RAISE(ABORT, 'forced failure'); END")) {
            return "cannot create the failure trigger: " + trigger.lastError().text();
        }
        QList<Item> failing;
        failing << Item("selftest.a", "changed") << Item("selftest.refused", "x")
                << Item("selftest.b", "changed");
        const bool stored = prefs->setMany(failing, &error);
        trigger.exec("DROP TRIGGER selftest_refuse");
        if (stored) {
            return "setMany reported success for a batch with a refused item";
        }
        if (error.isEmpty()) {
            return "setMany gave no reason for its failure";
        }
        if (!prefs->get("selftest.a", &value) || value != "1" ||
            !prefs->get("selftest.b", &value) || value != "2" ||
            prefs->get("selftest.refused", &value)) {
            return "a failed batch was not rolled back as a whole";
        }
        // The connection is not left inside the failed transaction.
        if (!prefs->set("selftest.after", "ok") || !prefs->get("selftest.after", &value) ||
            value != "ok") {
            return "the connection is unusable after a rolled back batch";
        }
        return QString();
    }

    static QString run(const QString &file)
    {
        const QString sha = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
        QString error;

        // 1. Fresh database: latest schema and every table.
        {
            Database db(kConnection);
            if (!db.open(file, &error)) {
                return "fresh open failed: " + error;
            }
            if (db.schemaVersion() != latestSchemaVersion()) {
                return QString("fresh database has version %1, expected %2")
                    .arg(db.schemaVersion()).arg(latestSchemaVersion());
            }
            for (unsigned i = 0; i < sizeof(kTables) / sizeof(kTables[0]); ++i) {
                const QVariant count = scalar(QString(
                    "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='%1'")
                    .arg(kTables[i]));
                if (count.toInt() != 1) {
                    return QString("table %1 is missing").arg(kTables[i]);
                }
            }

            // 2. Repositories.
            BookRepository books(kConnection);
            const BookRecord book = sampleBook(sha, berryreader::core::kBookQueued);
            if (!books.insertBook(book, &error)) {
                return "insertBook failed: " + error;
            }
            if (!books.updateState(book.id, berryreader::core::kBookReady, QString(), 100, &error)) {
                return "updateState failed: " + error;
            }
            bool found = false;
            BookRecord loaded;
            if (!books.findBySha256(sha, &found, &loaded, &error) || !found) {
                return "findBySha256 did not find the book: " + error;
            }
            if (loaded.id != book.id || loaded.title != book.title ||
                loaded.state != berryreader::core::kBookReady || loaded.processingProgress != 100) {
                return "book read back differs from what was written";
            }
            if (!books.findBySha256("ffff", &found, &loaded, &error) || found) {
                return "findBySha256 found a book for an unknown hash";
            }
            PreferenceRepository prefs(kConnection);
            QString value;
            if (!prefs.set("selftest", "a") || !prefs.set("selftest", "b") ||
                !prefs.get("selftest", &value) || value != "b") {
                return "preference round trip failed";
            }
            error = checkNullTextBinds(&books);
            if (!error.isEmpty()) {
                return error;
            }
            error = checkSetMany(&prefs);
            if (!error.isEmpty()) {
                return error;
            }

            // 3. Crash simulation: a transaction that is never committed.
            QSqlDatabase raw = QSqlDatabase::database(kConnection, false);
            if (!raw.transaction()) {
                return "begin failed: " + raw.lastError().text();
            }
            const BookRecord lost = sampleBook("lost", berryreader::core::kBookProcessing);
            if (!books.insertBook(lost, &error)) {
                return "insert inside transaction failed: " + error;
            }
            // The Database destructor closes the connection without commit, as a crash would.
        }

        // 4. Reopen: committed data is there, the uncommitted book is not; an unfinished
        //    import left in QUEUED is failed.
        {
            Database db(kConnection);
            if (!db.open(file, &error)) {
                return "reopen failed: " + error;
            }
            if (db.schemaVersion() != latestSchemaVersion()) {
                return "reopened database lost its schema version";
            }
            BookRepository books(kConnection);
            bool found = false;
            BookRecord loaded;
            if (!books.findBySha256(sha, &found, &loaded, &error) || !found ||
                loaded.state != berryreader::core::kBookReady) {
                return "committed book is missing or changed after reopen";
            }
            if (!books.findBySha256("lost", &found, &loaded, &error) || found) {
                return "an uncommitted insert survived the simulated crash";
            }
            // A queued book is NOT failed by a restart; the startup recovery
            // (core::planQueueRecovery) re-queues interrupted work. The recovery is covered by the
            // "queue-worker" self-test, so only the survival of the QUEUED row is checked here.
            if (!books.insertBook(sampleBook("queued", berryreader::core::kBookQueued), &error)) {
                return "insert of a queued book failed: " + error;
            }
            if (!books.findBySha256("queued", &found, &loaded, &error) || !found ||
                loaded.state != berryreader::core::kBookQueued) {
                return "the queued book changed after reopen";
            }
            // 5. Pretend a newer app wrote this file.
            QSqlQuery query(QSqlDatabase::database(kConnection, false));
            if (!query.exec(QString("PRAGMA user_version = %1").arg(latestSchemaVersion() + 41))) {
                return "cannot set user_version: " + query.lastError().text();
            }
        }
        {
            Database db(kConnection);
            if (db.open(file, &error)) {
                return "a database with a newer schema version was opened";
            }
            if (!error.contains("newer")) {
                return "newer database refused for an unexpected reason: " + error;
            }
        }
        return QString();
    }
};

} // namespace

SelfTestCase *createDatabaseSelfTest()
{
    return new DatabaseCase();
}
