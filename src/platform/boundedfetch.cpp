#include "boundedfetch.h"

#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtNetwork/QSslSocket>

#include <string>

#include "core/openlibrary.h"
#include "core/requestpacing.h"

namespace {

std::string latin1(const QString &text)
{
    const QByteArray bytes = text.toLatin1();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

bool defaultPolicy(const QString &url)
{
    return berryreader::core::isAllowedOpenLibraryUrl(latin1(url));
}

/** Identifies the app as Open Library asks; no device, user or contact data. */
const char *const kUserAgent = "BerryReader/0.1 (BlackBerry 10 ebook reader)";

} // namespace

BoundedFetch::BoundedFetch(QNetworkAccessManager *manager, QObject *parent)
    : QObject(parent)
    , m_manager(manager)
    , m_reply(0)
    , m_policy(&defaultPolicy)
    , m_maxBytes(0)
    , m_error(kNone)
    , m_abortReason(kNone)
    , m_status(0)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(onTimeout()));
}

BoundedFetch::~BoundedFetch()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
    }
}

void BoundedFetch::setUrlPolicy(UrlPolicy policy)
{
    m_policy = policy ? policy : &defaultPolicy;
}

bool BoundedFetch::start(const QString &url, qint64 maxBytes, int timeoutMs)
{
    if (m_reply) {
        return false;
    }
    m_maxBytes = maxBytes;
    m_error = kNone;
    m_abortReason = kNone;
    m_status = 0;
    m_body.clear();
    m_location.clear();
    m_retryAfter.clear();
    m_detail.clear();
    // The URL is checked as text, before Qt parses it, so what is checked is what is sent.
    if (!m_policy(url)) {
        m_error = kRefusedUrl;
        m_detail = "URL refused by the policy";
        emit finished();
        return true;
    }
    if (url.startsWith(QLatin1String("https:")) && !QSslSocket::supportsSsl()) {
        m_error = kTls;
        m_detail = "SSL is not supported on this system";
        emit finished();
        return true;
    }
    QNetworkRequest request(QUrl::fromEncoded(url.toLatin1(), QUrl::StrictMode));
    request.setRawHeader("User-Agent", kUserAgent);
    // No compression: Qt would inflate it internally, so the cap would count less than is held.
    request.setRawHeader("Accept-Encoding", "identity");
    // Without it Qt 4.8 sends the device locale ("<locale>,en,*"); the lookup asks for English
    // and the user's language is not sent anywhere.
    request.setRawHeader("Accept-Language", "en");
    m_reply = m_manager->get(request);
    // Qt's own buffer between readyRead signals is capped too, one byte past the limit so that
    // going over it is still seen.
    m_reply->setReadBufferSize(maxBytes + 1);
    connect(m_reply, SIGNAL(metaDataChanged()), this, SLOT(onMetaData()));
    connect(m_reply, SIGNAL(readyRead()), this, SLOT(onReadyRead()));
    connect(m_reply, SIGNAL(finished()), this, SLOT(onFinished()));
    connect(m_reply, SIGNAL(sslErrors(QList<QSslError>)), this, SLOT(onSslErrors(QList<QSslError>)));
    m_timer.start(timeoutMs);
    return true;
}

void BoundedFetch::cancel()
{
    if (m_reply) {
        abortWith(kCancelled, "cancelled");
    }
}

bool BoundedFetch::isRunning() const
{
    return m_reply != 0;
}

BoundedFetch::Error BoundedFetch::error() const
{
    return m_error;
}

int BoundedFetch::status() const
{
    return m_status;
}

QByteArray BoundedFetch::body() const
{
    return m_body;
}

QString BoundedFetch::location() const
{
    return m_location;
}

QString BoundedFetch::retryAfter() const
{
    return m_retryAfter;
}

QString BoundedFetch::detail() const
{
    return m_detail;
}

const char *BoundedFetch::errorName(Error error)
{
    switch (error) {
    case kNone:
        return "none";
    case kRefusedUrl:
        return "refused_url";
    case kTimeout:
        return "timeout";
    case kTooLarge:
        return "too_large";
    case kTls:
        return "tls";
    case kNetwork:
        return "network";
    case kCancelled:
        return "cancelled";
    }
    return "unknown";
}

void BoundedFetch::onMetaData()
{
    if (!m_reply) {
        return;
    }
    const QByteArray length = m_reply->rawHeader("Content-Length");
    if (berryreader::core::declaredSizeExceeds(std::string(length.constData(), length.size()),
                                               m_maxBytes)) {
        abortWith(kTooLarge, "declared length " + QString::fromLatin1(length.left(20)));
    }
}

void BoundedFetch::onReadyRead()
{
    while (m_reply && m_reply->bytesAvailable() > 0) {
        // Read at most one byte past the cap: more than that is never held.
        const qint64 room = m_maxBytes - m_body.size() + 1;
        m_body.append(m_reply->read(room > 0 ? room : 1));
        if (!berryreader::core::isWithinSizeCap(m_body.size(), m_maxBytes)) {
            abortWith(kTooLarge, QString("more than %1 bytes").arg(m_maxBytes));
            return;
        }
    }
}

void BoundedFetch::onFinished()
{
    if (!m_reply) {
        return;
    }
    onReadyRead();
    if (!m_reply) {
        return;   // the last read went over the cap
    }
    const QVariant code = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    m_status = code.isValid() ? code.toInt() : 0;
    m_location = QString::fromLatin1(m_reply->rawHeader("Location").left(2048));
    m_retryAfter = QString::fromLatin1(m_reply->rawHeader("Retry-After").left(64));
    const QNetworkReply::NetworkError netError = m_reply->error();
    if (netError == QNetworkReply::SslHandshakeFailedError) {
        m_error = kTls;
        if (m_detail.isEmpty()) {
            m_detail = m_reply->errorString();
        }
    } else if (m_status > 0) {
        m_error = kNone;   // an HTTP answer, whatever its status (Qt reports 4xx/5xx as errors)
    } else if (netError != QNetworkReply::NoError) {
        m_error = kNetwork;
        m_detail = m_reply->errorString();
    }
    if (m_error != kNone) {
        m_body.clear();
    }
    end();
}

void BoundedFetch::onTimeout()
{
    if (m_reply) {
        abortWith(kTimeout, QString("no answer within %1 ms").arg(m_timer.interval()));
    }
}

void BoundedFetch::onSslErrors(const QList<QSslError> &errors)
{
    // Recorded only: never ignored, so Qt fails the request (no TLS bypass).
    QStringList texts;
    for (int i = 0; i < errors.size() && i < 3; ++i) {
        texts << errors.at(i).errorString();
    }
    m_detail = texts.join("; ");
}

void BoundedFetch::abortWith(Error error, const QString &detail)
{
    m_abortReason = error;
    m_error = error;
    m_detail = detail;
    m_body.clear();
    QNetworkReply *reply = m_reply;
    reply->disconnect(this);
    reply->abort();
    end();
}

void BoundedFetch::end()
{
    m_timer.stop();
    if (m_reply) {
        m_reply->deleteLater();
        m_reply = 0;
    }
    emit finished();
}
