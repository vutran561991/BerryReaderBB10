#include "openlibraryclient.h"

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkCookieJar>

#include <string>

#include "core/openlibrary.h"
#include "core/requestpacing.h"
#include "metadatacache.h"

using namespace berryreader::core;

namespace {

std::string latin1(const QString &text)
{
    const QByteArray bytes = text.toLatin1();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

qint64 nowSeconds()
{
    return static_cast<qint64>(QDateTime::currentDateTime().toTime_t());
}

/**
 * A cookie jar that stores nothing, so no Open Library cookie is kept or sent back during the
 * session (no tracking between lookups).
 */
class NoCookieJar : public QNetworkCookieJar
{
public:
    explicit NoCookieJar(QObject *parent) : QNetworkCookieJar(parent) {}

    bool setCookiesFromUrl(const QList<QNetworkCookie> &cookieList, const QUrl &url)
    {
        Q_UNUSED(cookieList);
        Q_UNUSED(url);
        return false;
    }
};

} // namespace

OpenLibraryClient::OpenLibraryClient(QObject *parent)
    : QObject(parent)
    , m_manager(0)
    , m_fetch(0)
    , m_policy(0)
    , m_lastStartMs(-1)
    , m_timeoutMs(kRequestTimeoutMs)
    , m_running(false)
    , m_maxBytes(0)
    , m_cacheable(false)
    , m_attempts(0)
    , m_redirects(0)
    , m_sent(0)
    , m_generation(0)
    , m_outcome(kCancelled)
    , m_status(0)
    , m_waitSeconds(0)
    , m_fromCache(false)
{
    m_wait.setSingleShot(true);
    connect(&m_wait, SIGNAL(timeout()), this, SLOT(send()));
    m_clock.start();
}

OpenLibraryClient::~OpenLibraryClient()
{
    // Abort a running request while its QNetworkAccessManager still exists, and delete the fetch
    // before the manager: children are deleted in creation order, the manager first.
    cancel();
    delete m_fetch;
    m_fetch = 0;
}

void OpenLibraryClient::setCacheConnection(const QString &connectionName)
{
    m_cacheConnection = connectionName;
}

void OpenLibraryClient::setUrlPolicy(BoundedFetch::UrlPolicy policy)
{
    m_policy = policy;
    if (m_fetch) {
        m_fetch->setUrlPolicy(policy);
    }
}

void OpenLibraryClient::setTimeoutMs(int timeoutMs)
{
    m_timeoutMs = timeoutMs;
}

void OpenLibraryClient::ensureFetch()
{
    if (!m_manager) {
        // Created on this (worker) thread on first use.
        m_manager = new QNetworkAccessManager(this);
        m_manager->setCookieJar(new NoCookieJar(m_manager));
        m_fetch = new BoundedFetch(m_manager, this);
        m_fetch->setUrlPolicy(m_policy);
        connect(m_fetch, SIGNAL(finished()), this, SLOT(onFetched()));
    }
}

bool OpenLibraryClient::get(const QString &url, qint64 maxBytes, bool cacheable)
{
    if (m_running) {
        return false;
    }
    ++m_generation;
    m_running = true;
    m_original = url;
    m_current = url;
    m_maxBytes = maxBytes;
    m_cacheable = cacheable && !m_cacheConnection.isEmpty();
    m_attempts = 0;
    m_redirects = 0;
    m_sent = 0;
    m_body.clear();
    m_status = 0;
    m_waitSeconds = 0;
    m_detail.clear();
    m_fromCache = false;
    if (m_cacheable) {
        bool notFound = false;
        QByteArray payload;
        if (MetadataCache(m_cacheConnection).find(url, nowSeconds(), &notFound, &payload)) {
            m_fromCache = true;
            m_body = payload;
            m_status = notFound ? 404 : 200;
            finish(notFound ? kNotFound : kOk);
            return true;
        }
    }
    ensureFetch();
    schedule(0);
    return true;
}

void OpenLibraryClient::cancel()
{
    if (!m_running) {
        return;
    }
    m_wait.stop();
    if (m_fetch && m_fetch->isRunning()) {
        m_fetch->disconnect(this);
        m_fetch->cancel();
        connect(m_fetch, SIGNAL(finished()), this, SLOT(onFetched()));
    }
    // Silent: the caller asked for it. A done() of this get() that is still queued is dropped.
    ++m_generation;
    m_running = false;
    m_outcome = kCancelled;
}

bool OpenLibraryClient::isRunning() const
{
    return m_running;
}

void OpenLibraryClient::remember(const QString &url, const QByteArray &body)
{
    if (!m_cacheConnection.isEmpty()) {
        MetadataCache(m_cacheConnection).store(url, nowSeconds(), false, body);
    }
}

OpenLibraryClient::Outcome OpenLibraryClient::outcome() const { return m_outcome; }
QByteArray OpenLibraryClient::body() const { return m_body; }
int OpenLibraryClient::status() const { return m_status; }
qint64 OpenLibraryClient::waitSeconds() const { return m_waitSeconds; }
QString OpenLibraryClient::detail() const { return m_detail; }
bool OpenLibraryClient::fromCache() const { return m_fromCache; }
int OpenLibraryClient::requestsSent() const { return m_sent; }

const char *OpenLibraryClient::outcomeName(Outcome outcome)
{
    switch (outcome) {
    case kOk:
        return "ok";
    case kNotFound:
        return "not_found";
    case kBusy:
        return "busy";
    case kHttpError:
        return "http_error";
    case kTimeout:
        return "timeout";
    case kTooLarge:
        return "too_large";
    case kTls:
        return "tls";
    case kNetwork:
        return "network";
    case kRefused:
        return "refused";
    case kCancelled:
        return "cancelled";
    }
    return "unknown";
}

void OpenLibraryClient::schedule(qint64 extraDelayMs)
{
    qint64 delay = delayBeforeNextRequest(m_lastStartMs, m_clock.elapsed());
    if (extraDelayMs > delay) {
        delay = extraDelayMs;
    }
    m_wait.start(static_cast<int>(delay));
}

void OpenLibraryClient::send()
{
    if (!m_running) {
        return;
    }
    m_lastStartMs = m_clock.elapsed();
    ++m_attempts;
    ++m_sent;
    m_fetch->start(m_current, m_maxBytes, m_timeoutMs);
}

void OpenLibraryClient::onFetched()
{
    if (!m_running) {
        return;
    }
    m_status = m_fetch->status();
    m_detail = m_fetch->detail();
    switch (m_fetch->error()) {
    case BoundedFetch::kNone:
        break;
    case BoundedFetch::kRefusedUrl:
        finish(kRefused);
        return;
    case BoundedFetch::kTimeout:
        finish(kTimeout);
        return;
    case BoundedFetch::kTooLarge:
        finish(kTooLarge);
        return;
    case BoundedFetch::kTls:
        finish(kTls);
        return;
    case BoundedFetch::kNetwork:
        finish(kNetwork);
        return;
    case BoundedFetch::kCancelled:
        finish(kCancelled);
        return;
    }

    const HttpOutcome outcome = classifyHttpStatus(m_status);
    if (outcome == kHttpOk) {
        m_body = m_fetch->body();
        finish(kOk);
        return;
    }
    if (outcome == kHttpRedirect) {
        const std::string target = resolveRedirect(latin1(m_current), latin1(m_fetch->location()));
        if (target.empty() || m_redirects >= kMaxRedirects) {
            m_detail = "redirect refused";
            finish(kRefused);
            return;
        }
        ++m_redirects;
        m_attempts = 0;
        m_current = QString::fromLatin1(target.c_str());
        schedule(0);
        return;
    }
    if (outcome == kHttpNotFound) {
        if (m_cacheable) {
            MetadataCache(m_cacheConnection).store(m_original, nowSeconds(), true, QByteArray());
        }
        finish(kNotFound);
        return;
    }
    if (outcome == kHttpRateLimited || outcome == kHttpServerError) {
        long long retryAfter = -1;
        if (!parseRetryAfterSeconds(latin1(m_fetch->retryAfter()), &retryAfter)) {
            retryAfter = -1;
        }
        const RetryDecision decision = decideRetry(outcome, m_attempts, retryAfter);
        qDebug() << "[metadata] status" << m_status << "attempt" << m_attempts << "retry"
                 << decision.retry << "after ms" << decision.delayMs;
        if (decision.retry) {
            schedule(decision.delayMs);
            return;
        }
        if (outcome == kHttpRateLimited) {
            m_waitSeconds = (decision.delayMs + 999) / 1000;
            finish(kBusy);
            return;
        }
    }
    finish(kHttpError);
}

void OpenLibraryClient::finish(Outcome outcome)
{
    m_outcome = outcome;
    m_running = false;
    if (outcome != kOk) {
        m_body.clear();
    }
    // Queued, so done() never arrives inside get() or a slot of the fetch.
    QMetaObject::invokeMethod(this, "deliver", Qt::QueuedConnection, Q_ARG(int, m_generation));
}

void OpenLibraryClient::deliver(int generation)
{
    if (generation == m_generation && !m_running) {
        emit done();
    }
}
