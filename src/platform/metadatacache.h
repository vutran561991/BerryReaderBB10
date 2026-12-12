#ifndef BERRYREADER_PLATFORM_METADATACACHE_H
#define BERRYREADER_PLATFORM_METADATACACHE_H

#include <QtCore/QByteArray>
#include <QtCore/QString>

/**
 * The small Open Library answer cache in the `metadata_cache`
 * table of schema v1: key = the request URL, payload = the JSON body (already parsed once
 * without error), or empty with source "openlibrary-404" for a "not found". Freshness comes
 * from core::isCacheEntryFresh; after each store only the newest core::kMaxCacheEntries rows
 * are kept. Covers are not cached here (a chosen cover becomes the book's own cover).
 *
 * Uses the QtSql connection named at construction, which must belong to the calling thread
 * (the Open Library worker). Every call is one statement.
 */
class MetadataCache
{
public:
    explicit MetadataCache(const QString &connectionName);

    /**
     * Looks a URL up. Returns true for a fresh entry: `notFound` tells a cached 404, and
     * `payload` is the body otherwise. A stale, missing or unreadable entry returns false.
     */
    bool find(const QString &url, qint64 nowSeconds, bool *notFound, QByteArray *payload) const;

    /** Stores (or replaces) an answer, then removes the oldest entries beyond the limit. Failures are logged only. */
    void store(const QString &url, qint64 nowSeconds, bool notFound, const QByteArray &payload);

private:
    QString m_connection;
};

#endif
