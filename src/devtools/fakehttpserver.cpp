#include "fakehttpserver.h"

#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpSocket>

FakeHttpServer::FakeHttpServer(QObject *parent)
    : QObject(parent)
{
    connect(&m_server, SIGNAL(newConnection()), this, SLOT(onConnection()));
}

bool FakeHttpServer::start()
{
    m_clock.start();
    return m_server.listen(QHostAddress::LocalHost, 0);
}

QString FakeHttpServer::baseUrl() const
{
    return QString("http://127.0.0.1:%1").arg(m_server.serverPort());
}

void FakeHttpServer::answer(const QByteArray &raw)
{
    Step step;
    step.raw = raw;
    m_script.append(step);
}

void FakeHttpServer::hang()
{
    Step step;
    step.hang = true;
    m_script.append(step);
}

QByteArray FakeHttpServer::response(int status, const QByteArray &extraHeaders,
                                    const QByteArray &body)
{
    QByteArray raw = "HTTP/1.1 " + QByteArray::number(status) + " X\r\n";
    raw += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    raw += "Connection: close\r\n" + extraHeaders + "\r\n";
    return raw + body;
}

int FakeHttpServer::requestCount() const
{
    return m_times.size();
}

qint64 FakeHttpServer::requestTimeMs(int index) const
{
    return (index > 0 && index < m_times.size()) ? m_times.at(index) - m_times.at(0) : 0;
}

void FakeHttpServer::resetCounters()
{
    m_times.clear();
}

void FakeHttpServer::onConnection()
{
    while (m_server.hasPendingConnections()) {
        QTcpSocket *socket = m_server.nextPendingConnection();
        socket->setParent(this);
        connect(socket, SIGNAL(readyRead()), this, SLOT(onReadyRead()));
        connect(socket, SIGNAL(disconnected()), socket, SLOT(deleteLater()));
    }
}

void FakeHttpServer::onReadyRead()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket) {
        return;
    }
    // The request is complete once the blank line after the headers arrived (GET has no body).
    QByteArray seen = socket->property("request").toByteArray() + socket->readAll();
    socket->setProperty("request", seen);
    if (!seen.contains("\r\n\r\n") || socket->property("answered").toBool()) {
        return;
    }
    socket->setProperty("answered", true);
    m_times.append(m_clock.elapsed());
    const Step step = m_script.isEmpty() ? Step() : m_script.takeFirst();
    if (step.hang) {
        return;   // the client times out; the socket goes when the client aborts
    }
    socket->write(step.raw.isEmpty() ? response(500, QByteArray(), "no script") : step.raw);
    socket->disconnectFromHost();
}
