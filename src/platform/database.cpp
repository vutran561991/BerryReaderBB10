#include "database.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "core/schemaupgrade.h"
#include "databaseschema.h"

namespace {

std::string toStd(const QString &text)
{
    return text.toUtf8().constData();
}

/** Runs the SQL of one schema step on an open connection (core/schemaupgrade calls it). */
class SqlUpgradeExecutor : public berryreader::core::UpgradeExecutor
{
public:
    explicit SqlUpgradeExecutor(QSqlDatabase db) : m_db(db) {}

    bool begin(std::string *error)
    {
        return check(m_db.transaction(), "begin", error);
    }

    bool applyStep(int toVersion, std::string *error)
    {
        const QStringList statements = schemaStepStatements(toVersion);
        if (statements.isEmpty()) {
            *error = "no SQL for this step";
            return false;
        }
        QSqlQuery query(m_db);
        for (int i = 0; i < statements.size(); ++i) {
            if (!query.exec(statements.at(i))) {
                *error = toStd(query.lastError().text() + " in: " + statements.at(i));
                return false;
            }
        }
        return true;
    }

    bool setVersion(int version, std::string *error)
    {
        // user_version is part of the database file header, so it is rolled back together
        // with the schema changes of the same transaction. PRAGMA cannot bind parameters.
        QSqlQuery query(m_db);
        const bool ok = query.exec(QString("PRAGMA user_version = %1").arg(version));
        if (!ok) {
            *error = toStd(query.lastError().text());
        }
        return ok;
    }

    bool commit(std::string *error)
    {
        return check(m_db.commit(), "commit", error);
    }

    void rollback()
    {
        m_db.rollback();
    }

private:
    bool check(bool ok, const char *what, std::string *error)
    {
        if (!ok) {
            *error = std::string(what) + ": " + toStd(m_db.lastError().text());
        }
        return ok;
    }

    QSqlDatabase m_db;
};

/** Reads PRAGMA user_version from an open connection, or -1. */
int readUserVersion(QSqlDatabase db)
{
    QSqlQuery query(db);
    if (!query.exec("PRAGMA user_version") || !query.next()) {
        return -1;
    }
    return query.value(0).toInt();
}

} // namespace

Database::Database(const QString &connectionName)
    : m_name(connectionName)
    , m_open(false)
{
}

Database::~Database()
{
    close();
}

bool Database::open(const QString &file, QString *error)
{
    close();
    QString reason;
    const bool ok = openAndUpgrade(file, &reason);
    if (!ok) {
        // All QSqlDatabase/QSqlQuery objects of openAndUpgrade are gone, so the connection
        // can be removed without Qt's "connection still in use" warning.
        close();
        if (error) {
            *error = reason;
        }
    }
    return ok;
}

bool Database::openAndUpgrade(const QString &file, QString *error)
{
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) {
        *error = "cannot create folder for " + file;
        return false;
    }
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", m_name);
    // addDatabase registers the name even when the driver is missing, so close() must
    // always remove it, also when the checks below fail.
    m_open = true;
    if (!db.isValid()) {
        *error = "QSQLITE driver not available: " + QSqlDatabase::drivers().join(",");
        return false;
    }
    db.setDatabaseName(file);
    if (!db.open()) {
        *error = "open failed: " + db.lastError().text();
        return false;
    }
    {
        // Per connection, outside any transaction. Without it ON DELETE CASCADE is ignored.
        QSqlQuery pragma(db);
        if (!pragma.exec("PRAGMA foreign_keys = ON")) {
            *error = "foreign_keys: " + pragma.lastError().text();
            return false;
        }
        // Set busy_timeout and request WAL; fall back gracefully if the filesystem refuses WAL.
        if (!pragma.exec("PRAGMA busy_timeout = 5000")) {
            qWarning() << "[db] PRAGMA busy_timeout failed:" << pragma.lastError().text();
        }
        QString activeJournal = QString::fromLatin1("unknown");
        if (pragma.exec("PRAGMA journal_mode = WAL") && pragma.next()) {
            activeJournal = pragma.value(0).toString();
        } else {
            const QString walErr = pragma.lastError().text();
            if (pragma.exec("PRAGMA journal_mode") && pragma.next()) {
                activeJournal = pragma.value(0).toString();
            }
            qWarning() << "[db] WAL unavailable (" << walErr << "), using journal_mode"
                       << activeJournal;
        }
        qDebug() << "[db] journal_mode" << activeJournal << "busy_timeout 5000";
    }
    const int current = readUserVersion(db);
    if (current < 0) {
        *error = "cannot read schema version";
        return false;
    }
    SqlUpgradeExecutor executor(db);
    const berryreader::core::UpgradeResult result =
        berryreader::core::runSchemaUpgrade(current, latestSchemaVersion(), executor);
    if (result.status == berryreader::core::kUpgradeStepFailed ||
        result.status == berryreader::core::kUpgradeDatabaseTooNew ||
        result.status == berryreader::core::kUpgradeInvalidRequest) {
        *error = QString::fromUtf8(result.error.c_str());
        return false;
    }
    qDebug() << "[db] schema version" << result.version << "steps applied" << result.stepsApplied;
    return true;
}

void Database::close()
{
    if (!m_open) {
        return;
    }
    {
        QSqlDatabase db = QSqlDatabase::database(m_name, false);
        if (db.isValid() && db.isOpen()) {
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(m_name);
    m_open = false;
}

bool Database::isOpen() const
{
    return m_open && QSqlDatabase::database(m_name, false).isOpen();
}

QString Database::connectionName() const
{
    return m_name;
}

int Database::schemaVersion() const
{
    if (!isOpen()) {
        return -1;
    }
    return readUserVersion(QSqlDatabase::database(m_name, false));
}
