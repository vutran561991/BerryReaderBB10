#ifndef BERRYREADER_DEVTOOLS_FAKEHTTPSERVER_H
#define BERRYREADER_DEVTOOLS_FAKEHTTPSERVER_H

// Debug builds only (BR_DEVTOOLS). Used by the "Open Library limits" self-test.

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtNetwork/QTcpServer>

class QTcpSocket;

/**
 * A scripted HTTP/1.1 server on 127.0.0.1 for the network self-test: each
 * request gets the next scripted answer, so the 429 backoff, the timeout, the size caps and the
 * redirect refusal can be checked on the device without the real network. Plain HTTP (the
 * self-test installs a URL policy that allows it; the app's own policy never does).
 *
 * Lives on the thread that creates it, which must run an event loop while it is used.
 */
class FakeHttpServer : public QObject
{
    Q_OBJECT

public:
    explicit FakeHttpServer(QObject *parent = 0);

    /** Listens on 127.0.0.1 on a free port. Returns false when it cannot. */
    bool start();
    /** "http://127.0.0.1:<port>" */
    QString baseUrl() const;

    /** Queues an answer: the raw bytes are written and the connection closed. */
    void answer(const QByteArray &raw);
    /** Queues "read the request and never answer" (the client must time out). */
    void hang();
    /** A complete response with a body and Content-Length. */
    static QByteArray response(int status, const QByteArray &extraHeaders, const QByteArray &body);

    /** Requests received so far. */
    int requestCount() const;
    /** Milliseconds between the first and the `index`-th request (index 0 is 0). */
    qint64 requestTimeMs(int index) const;
    /** Forgets the requests seen (the script is kept). */
    void resetCounters();

private Q_SLOTS:
    void onConnection();
    void onReadyRead();

private:
    struct Step {
        Step() : hang(false) {}
        QByteArray raw;
        bool hang;
    };

    QTcpServer m_server;
    QList<Step> m_script;
    QList<qint64> m_times;
    QElapsedTimer m_clock;
};

#endif
