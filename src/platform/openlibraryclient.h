#ifndef BERRYREADER_PLATFORM_OPENLIBRARYCLIENT_H
#define BERRYREADER_PLATFORM_OPENLIBRARYCLIENT_H

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include "boundedfetch.h"

class QNetworkAccessManager;

/**
 * Gets one Open Library resource with every request limit: at most one
 * request per second (core::delayBeforeNextRequest, across all requests of this client,
 * redirects and retries included), a 429/503 backoff that honours Retry-After and is bounded
 * (core::decideRetry), redirects only to allowed hosts (core::resolveRedirect, at most
 * core::kMaxRedirects), the timeout and size caps of BoundedFetch, and the answer cache
 * (MetadataCache) when a database connection is given.
 *
 * One resource at a time; there is no queue (the caller asks for the next one when done()
 * arrives). Lives on a worker thread: the QNetworkAccessManager is created there on the first
 * get(), so an app that never looks anything up never creates one.
 */
class OpenLibraryClient : public QObject
{
    Q_OBJECT

public:
    /** How get() ended. */
    enum Outcome {
        kOk,           ///< 200: body() holds the answer.
        kNotFound,     ///< 404/410 (answered or cached).
        kBusy,         ///< 429/503 and the retries are used up or the wait is too long (waitSeconds()).
        kHttpError,    ///< Another status (status()), or a 5xx after its retry.
        kTimeout,
        kTooLarge,
        kTls,
        kNetwork,
        kRefused,      ///< A URL or redirect target outside the allowed hosts; nothing sent there.
        kCancelled
    };

    explicit OpenLibraryClient(QObject *parent = 0);
    /** Cancels a running get() first, so no request outlives its network manager. */
    ~OpenLibraryClient();

    /** Use the `metadata_cache` table on this connection (of this thread); empty: no cache. */
    void setCacheConnection(const QString &connectionName);
    /** Replaces the URL policy of the underlying BoundedFetch (self-test only; 0 = default). */
    void setUrlPolicy(BoundedFetch::UrlPolicy policy);
    /** Replaces the per-request timeout (self-test only; default core::kRequestTimeoutMs). */
    void setTimeoutMs(int timeoutMs);

    /**
     * Starts getting `url` (a cached fresh answer when `cacheable`; done() then comes without
     * a request). Returns false while another get() is running.
     */
    bool get(const QString &url, qint64 maxBytes, bool cacheable);
    /** Stops waiting or aborts the request. Silent: no done() follows for this get(). */
    void cancel();
    bool isRunning() const;

    /**
     * Stores a 200 body under `url` in the cache. The caller does this only after the body parsed
     * without error, so a broken answer is never served again.
     */
    void remember(const QString &url, const QByteArray &body);

    Outcome outcome() const;
    QByteArray body() const;
    int status() const;
    /** For kBusy: how long the server asked to wait, in seconds (0 when unknown). */
    qint64 waitSeconds() const;
    /** English detail for the log (TLS or network error text). */
    QString detail() const;
    bool fromCache() const;
    /** Requests actually sent for the last get() (retries and redirects included). */
    int requestsSent() const;

    static const char *outcomeName(Outcome outcome);

Q_SIGNALS:
    void done();

private Q_SLOTS:
    void send();
    void onFetched();
    /** Emits done() unless a cancel() or a new get() came after the result (generation check). */
    void deliver(int generation);

private:
    Q_DISABLE_COPY(OpenLibraryClient)

    void ensureFetch();
    /** Waits as the pacing requires, then sends m_current. */
    void schedule(qint64 extraDelayMs);
    void finish(Outcome outcome);

    QNetworkAccessManager *m_manager;
    BoundedFetch *m_fetch;
    BoundedFetch::UrlPolicy m_policy;
    QTimer m_wait;
    QElapsedTimer m_clock;
    qint64 m_lastStartMs;
    QString m_cacheConnection;
    int m_timeoutMs;
    bool m_running;
    QString m_original;
    QString m_current;
    qint64 m_maxBytes;
    bool m_cacheable;
    int m_attempts;
    int m_redirects;
    int m_sent;
    int m_generation;
    Outcome m_outcome;
    QByteArray m_body;
    int m_status;
    qint64 m_waitSeconds;
    QString m_detail;
    bool m_fromCache;
};

#endif
