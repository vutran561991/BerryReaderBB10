#include "metadatacache.h"

#include <QtCore/QDebug>
#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "core/requestpacing.h"
#include "sqltext.h"

namespace {

const char *const kSourceFound = "openlibrary";
const char *const kSourceNotFound = "openlibrary-404";

} // namespace

MetadataCache::MetadataCache(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool MetadataCache::find(const QString &url, qint64 nowSeconds, bool *notFound,
                         QByteArray *payload) const
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT source, payload, fetched_at FROM metadata_cache WHERE cache_key = ?");
    query.addBindValue(sqlText(url));
    if (!query.exec()) {
        qWarning() << "[metadata] cache read failed:" << query.lastError().text();
        return false;
    }
    if (!query.next()) {
        return false;
    }
    const QString source = query.value(0).toString();
    const bool missing = source == QLatin1String(kSourceNotFound);
    if (!missing && source != QLatin1String(kSourceFound)) {
        return false;
    }
    if (!berryreader::core::isCacheEntryFresh(query.value(2).toLongLong(), nowSeconds, missing)) {
        return false;
    }
    *notFound = missing;
    *payload = missing ? QByteArray() : query.value(1).toString().toUtf8();
    return true;
}

void MetadataCache::store(const QString &url, qint64 nowSeconds, bool notFound,
                          const QByteArray &payload)
{
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    QSqlQuery query(db);
    query.prepare("INSERT OR REPLACE INTO metadata_cache (cache_key, source, payload, fetched_at)"
                  " VALUES (?, ?, ?, ?)");
    query.addBindValue(sqlText(url));
    query.addBindValue(sqlText(QString::fromLatin1(notFound ? kSourceNotFound : kSourceFound)));
    query.addBindValue(sqlText(notFound ? QString() : QString::fromUtf8(payload.constData(), payload.size())));
    query.addBindValue(nowSeconds);
    if (!query.exec()) {
        qWarning() << "[metadata] cache write failed:" << query.lastError().text();
        return;
    }
    QSqlQuery prune(db);
    prune.prepare("DELETE FROM metadata_cache WHERE cache_key NOT IN"
                  " (SELECT cache_key FROM metadata_cache ORDER BY fetched_at DESC LIMIT ?)");
    prune.addBindValue(berryreader::core::kMaxCacheEntries);
    if (!prune.exec()) {
        qWarning() << "[metadata] cache prune failed:" << prune.lastError().text();
    }
}
