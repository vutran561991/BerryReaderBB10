#include "preferencerepository.h"

#include <QtCore/QDebug>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "sqltext.h"

PreferenceRepository::PreferenceRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool PreferenceRepository::get(const QString &key, QString *value) const
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT value FROM preferences WHERE key = ?");
    query.addBindValue(sqlText(key));
    if (!query.exec()) {
        qWarning() << "[db] preference read failed:" << key << query.lastError().text();
        return false;
    }
    if (!query.next()) {
        return false;
    }
    *value = query.value(0).toString();
    return true;
}

bool PreferenceRepository::set(const QString &key, const QString &value)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("INSERT OR REPLACE INTO preferences (key, value) VALUES (?, ?)");
    query.addBindValue(sqlText(key));
    query.addBindValue(sqlText(value));
    if (!query.exec()) {
        qWarning() << "[db] preference write failed:" << key << query.lastError().text();
        return false;
    }
    return true;
}

bool PreferenceRepository::setMany(const QList<QPair<QString, QString> > &items, QString *error)
{
    if (items.isEmpty()) {
        return true;
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    if (!db.transaction()) {
        if (error) {
            *error = QString::fromLatin1("begin failed: ") + db.lastError().text();
        }
        qWarning() << "[db] preference transaction could not start:" << db.lastError().text();
        return false;
    }
    QSqlQuery query(db);
    query.prepare("INSERT OR REPLACE INTO preferences (key, value) VALUES (?, ?)");
    for (int i = 0; i < items.size(); ++i) {
        // bindValue by position: addBindValue would append a second pair on the next round.
        query.bindValue(0, sqlText(items.at(i).first));
        query.bindValue(1, sqlText(items.at(i).second));
        if (!query.exec()) {
            const QString reason = query.lastError().text();
            query.finish();   // release the statement before the transaction ends
            // Nothing of the batch stays, whatever was already written inside the transaction.
            db.rollback();
            if (error) {
                *error = QString::fromLatin1("write failed: ") + reason;
            }
            qWarning() << "[db] preference batch write failed, rolled back:" << items.at(i).first
                       << reason;
            return false;
        }
    }
    query.finish();   // release the statement before the transaction ends
    if (!db.commit()) {
        const QString reason = db.lastError().text();
        db.rollback();
        if (error) {
            *error = QString::fromLatin1("commit failed: ") + reason;
        }
        qWarning() << "[db] preference batch commit failed, rolled back:" << reason;
        return false;
    }
    return true;
}
