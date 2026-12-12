#ifndef BERRYREADER_PLATFORM_DATABASE_H
#define BERRYREADER_PLATFORM_DATABASE_H

#include <QtCore/QString>

/**
 * One named SQLite connection (QtSql) with the schema brought up to date.
 *
 * A QtSql connection may only be used by the thread that opened it, so every thread
 * (the UI thread, a worker thread) creates its own Database with its own
 * connection name and opens the same file. Repositories receive the connection name and
 * look the connection up per call; they never keep a QSqlDatabase.
 *
 * Opening may create the folder, create the file and run the upgrade steps, so call it
 * once at startup (timed with PerfTimer) and never from a scrolling or page-turn path.
 */
class Database
{
public:
    /** `connectionName` must be unique in the process, e.g. "main" or "import". */
    explicit Database(const QString &connectionName);
    /** Closes the connection. */
    ~Database();

    /**
     * Opens `file` (created with its folder when missing), enables foreign keys and runs
     * every pending schema step, each in its own transaction (core/schemaupgrade). A database
     * written by a newer app is refused and left untouched.
     *
     * @param file  database file path (from StoragePaths)
     * @param error receives the reason when false is returned (may be null)
     * @return true when the database is open and at the latest schema version
     */
    bool open(const QString &file, QString *error);

    /** Closes and forgets the connection. Open transactions are rolled back by SQLite. */
    void close();

    bool isOpen() const;
    QString connectionName() const;

    /** The `PRAGMA user_version` of the open database, or -1 when it cannot be read. */
    int schemaVersion() const;

private:
    // Owns a named connection: a copy would close the connection twice.
    Q_DISABLE_COPY(Database)

    bool openAndUpgrade(const QString &file, QString *error);

    QString m_name;
    bool m_open;
};

#endif
