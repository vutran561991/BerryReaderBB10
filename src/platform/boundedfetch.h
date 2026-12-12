#ifndef BERRYREADER_PLATFORM_BOUNDEDFETCH_H
#define BERRYREADER_PLATFORM_BOUNDEDFETCH_H

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtNetwork/QSslError>

class QNetworkAccessManager;
class QNetworkReply;

/**
 * One HTTP GET with these limits: a total timeout, a size cap
 * checked against Content-Length and again after every read (the body never grows past the
 * cap), no automatic redirect (the caller decides, and paces, the next request), no content
 * compression (so the bytes counted are the bytes held), and no TLS bypass: an SSL error is
 * recorded and the request fails; ignoreSslErrors() is never called.
 *
 * Lives on the thread of its QNetworkAccessManager (a worker thread, never the UI thread) and
 * runs one request at a time. The URL policy is checked before anything is sent; the default
 * policy is core::isAllowedOpenLibraryUrl. The debug self-test may install a policy that also
 * allows its local fake server.
 */
class BoundedFetch : public QObject
{
    Q_OBJECT

public:
    /** How a request ended. */
    enum Error {
        kNone,          ///< An HTTP answer arrived (any status; see status()).
        kRefusedUrl,    ///< The URL policy refused the URL; nothing was sent.
        kTimeout,       ///< No complete answer within the timeout.
        kTooLarge,      ///< The answer is larger than the cap (declared or read).
        kTls,           ///< The secure connection failed (certificate, handshake, no SSL support).
        kNetwork,       ///< Any other network failure (offline, DNS, connection refused).
        kCancelled      ///< cancel() was called.
    };

    /** A URL check: true when the URL may be requested. */
    typedef bool (*UrlPolicy)(const QString &url);

    /** @param manager not owned; must live on this object's thread */
    explicit BoundedFetch(QNetworkAccessManager *manager, QObject *parent = 0);
    ~BoundedFetch();

    /** Replaces the URL policy (0 restores the default). */
    void setUrlPolicy(UrlPolicy policy);

    /**
     * Starts a GET. Returns false (and finished() is not emitted) when a request is already
     * running; a refused URL is reported through finished() with kRefusedUrl.
     *
     * @param maxBytes  the body is never allowed to grow past this
     * @param timeoutMs total time, connect to last byte
     */
    bool start(const QString &url, qint64 maxBytes, int timeoutMs);

    /** Aborts a running request (finished() follows with kCancelled). */
    void cancel();

    bool isRunning() const;

    Error error() const;
    /** HTTP status of the answer (0 when there was none). */
    int status() const;
    /** The body read (empty unless error() is kNone). */
    QByteArray body() const;
    /** The Location header of a redirect, as sent (resolve it with core::resolveRedirect). */
    QString location() const;
    /** The Retry-After header, as sent (parse it with core::parseRetryAfterSeconds). */
    QString retryAfter() const;
    /** English detail for the log: the TLS or network error text. Never contains the body. */
    QString detail() const;

    /** Stable English name of an error, e.g. "tls". */
    static const char *errorName(Error error);

Q_SIGNALS:
    /** The request ended; read the result through the accessors. */
    void finished();

private Q_SLOTS:
    void onMetaData();
    void onReadyRead();
    void onFinished();
    void onTimeout();
    void onSslErrors(const QList<QSslError> &errors);

private:
    Q_DISABLE_COPY(BoundedFetch)

    void abortWith(Error error, const QString &detail);
    void end();

    QNetworkAccessManager *m_manager;
    QNetworkReply *m_reply;
    UrlPolicy m_policy;
    QTimer m_timer;
    qint64 m_maxBytes;
    Error m_error;
    Error m_abortReason;
    int m_status;
    QByteArray m_body;
    QString m_location;
    QString m_retryAfter;
    QString m_detail;
};

#endif
