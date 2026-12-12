#include "selftestopenlibrary.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEventLoop>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtNetwork/QSslSocket>

#include <string>
#include <vector>

#include "core/jsonvalue.h"
#include "core/openlibrary.h"
#include "core/requestpacing.h"
#include "fakehttpserver.h"
#include "platform/database.h"
#include "platform/openlibraryclient.h"
#include "platform/preferencerepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

/** What one get() through the client gave. */
struct Fetched {
    Fetched() : outcome(OpenLibraryClient::kCancelled), elapsedMs(0), waitSeconds(0), sent(0) {}
    OpenLibraryClient::Outcome outcome;
    qint64 elapsedMs;
    qint64 waitSeconds;
    int sent;
    QByteArray body;
    QString detail;
};

/** Runs one get() to its end in a local event loop (the self-test runs on a worker thread). */
Fetched fetch(OpenLibraryClient *client, const QString &url, qint64 cap)
{
    QEventLoop loop;
    QObject::connect(client, SIGNAL(done()), &loop, SLOT(quit()));
    QTimer guard;
    guard.setSingleShot(true);
    QObject::connect(&guard, SIGNAL(timeout()), &loop, SLOT(quit()));
    guard.start(40000);
    QElapsedTimer clock;
    clock.start();
    Fetched out;
    if (client->get(url, cap, false)) {
        loop.exec();
    }
    if (client->isRunning()) {
        client->cancel();   // the guard fired: reported as cancelled
    } else {
        out.outcome = client->outcome();
    }
    QObject::disconnect(client, SIGNAL(done()), &loop, SLOT(quit()));
    out.elapsedMs = clock.elapsed();
    out.waitSeconds = client->waitSeconds();
    out.sent = client->requestsSent();
    out.body = client->body();
    out.detail = client->detail();
    return out;
}

/** The self-test's policy: plain HTTP to the local fake only. The app's policy never allows this. */
bool allowLoopback(const QString &url)
{
    return url.startsWith(QLatin1String("http://127.0.0.1:"));
}

QString name(OpenLibraryClient::Outcome outcome)
{
    return QString::fromLatin1(OpenLibraryClient::outcomeName(outcome));
}

class LimitsCase : public SelfTestCase
{
public:
    QString id() const { return "openlibrary-limits"; }
    QString englishName() const { return "Open Library limits (local fake server)"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Open Library limits"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Uses a fake server inside the app (no internet): 429 with Retry-After, a long Retry-After, a timeout, answers over the size limit, one request per second, a redirect to another host and the host check.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        FakeHttpServer server;
        if (!server.start()) {
            return SelfTestOutcome(kStatusFail, "the fake server cannot listen on 127.0.0.1");
        }
        OpenLibraryClient client;
        client.setUrlPolicy(&allowLoopback);
        const QString base = server.baseUrl();
        QStringList done;

        // 1. 429 with Retry-After: 1, then 200: retried after the wait, and the answer is used.
        server.answer(FakeHttpServer::response(429, "Retry-After: 1\r\n", QByteArray()));
        server.answer(FakeHttpServer::response(200, "Content-Type: application/json\r\n",
                                               "{\"docs\": [{\"title\": \"Fake book\", \"key\": \"/works/OL1W\"}]}"));
        Fetched f = fetch(&client, base + "/search.json", kMaxJsonResponseBytes);
        JsonValue root;
        std::vector<MetadataCandidate> found;
        const std::string body(f.body.constData(), static_cast<std::size_t>(f.body.size()));
        if (f.outcome != OpenLibraryClient::kOk || f.sent != 2 || server.requestCount() != 2 ||
            server.requestTimeMs(1) < 950 || parseJson(body, JsonLimits(), &root) != kJsonOk ||
            mapSearchResults(root, 10, &found) != 1) {
            return fail(QString("429 then 200: outcome %1, sent %2, server saw %3, gap %4 ms")
                            .arg(name(f.outcome)).arg(f.sent).arg(server.requestCount())
                            .arg(server.requestTimeMs(1)));
        }
        done << QString("429 + Retry-After 1 s retried after %1 ms, then the JSON answer was mapped").arg(server.requestTimeMs(1));

        // 2. 429 asking for longer than the limit: no retry, the wait is reported.
        server.resetCounters();
        server.answer(FakeHttpServer::response(429, "Retry-After: 120\r\n", QByteArray()));
        f = fetch(&client, base + "/busy", kMaxJsonResponseBytes);
        if (f.outcome != OpenLibraryClient::kBusy || f.waitSeconds != 120 || server.requestCount() != 1) {
            return fail(QString("429 Retry-After 120: outcome %1, wait %2, requests %3")
                            .arg(name(f.outcome)).arg(f.waitSeconds).arg(server.requestCount()));
        }
        done << "429 + Retry-After 120 s ended as busy (120 s) without a retry";

        // 3. One request per second: two quick requests are spaced by the limiter.
        server.resetCounters();
        server.answer(FakeHttpServer::response(200, QByteArray(), "{}"));
        server.answer(FakeHttpServer::response(200, QByteArray(), "{}"));
        fetch(&client, base + "/a", kMaxJsonResponseBytes);
        f = fetch(&client, base + "/b", kMaxJsonResponseBytes);
        if (f.outcome != OpenLibraryClient::kOk || server.requestCount() != 2 || server.requestTimeMs(1) < 950) {
            return fail(QString("pacing: outcome %1, requests %2, gap %3 ms")
                            .arg(name(f.outcome)).arg(server.requestCount()).arg(server.requestTimeMs(1)));
        }
        done << QString("two requests %1 ms apart").arg(server.requestTimeMs(1));

        // 4. A server that never answers: timeout (shortened for the test).
        server.hang();
        client.setTimeoutMs(1500);
        f = fetch(&client, base + "/hang", kMaxJsonResponseBytes);
        client.setTimeoutMs(kRequestTimeoutMs);
        if (f.outcome != OpenLibraryClient::kTimeout || f.elapsedMs < 1400) {
            return fail(QString("timeout: outcome %1 after %2 ms").arg(name(f.outcome)).arg(f.elapsedMs));
        }
        done << QString("no answer ended as a timeout after %1 ms").arg(f.elapsedMs);

        // 5. Size caps: a declared length over the cap, and a body without a length that grows past it.
        server.answer("HTTP/1.1 200 X\r\nContent-Length: 10000000\r\nConnection: close\r\n\r\n");
        f = fetch(&client, base + "/declared", kMaxJsonResponseBytes);
        if (f.outcome != OpenLibraryClient::kTooLarge) {
            return fail("declared 10 MB: outcome " + name(f.outcome));
        }
        server.answer("HTTP/1.1 200 X\r\nConnection: close\r\n\r\n" +
                      QByteArray(static_cast<int>(kMaxJsonResponseBytes) + 64 * 1024, ' '));
        f = fetch(&client, base + "/streamed", kMaxJsonResponseBytes);
        if (f.outcome != OpenLibraryClient::kTooLarge || !f.body.isEmpty()) {
            return fail("streamed body over the cap: outcome " + name(f.outcome));
        }
        done << "a declared 10 MB answer and a 576 KB answer without a length were refused at the 512 KB cap";

        // 6. A redirect to another host (and to plain HTTP) is not followed.
        server.resetCounters();
        server.answer(FakeHttpServer::response(302, "Location: http://example.org/x\r\n", QByteArray()));
        f = fetch(&client, base + "/redirect", kMaxJsonResponseBytes);
        if (f.outcome != OpenLibraryClient::kRefused || server.requestCount() != 1 || f.sent != 1) {
            return fail(QString("redirect: outcome %1, sent %2").arg(name(f.outcome)).arg(f.sent));
        }
        done << "a redirect to another host was refused";

        // 7. The app's own policy: nothing is sent to a host other than openlibrary.org.
        server.resetCounters();
        OpenLibraryClient appClient;
        f = fetch(&appClient, base + "/x", kMaxJsonResponseBytes);
        if (f.outcome != OpenLibraryClient::kRefused || f.sent != 1 || server.requestCount() != 0) {
            return fail(QString("app policy: outcome %1, server saw %2").arg(name(f.outcome)).arg(server.requestCount()));
        }
        done << "the app policy refused a non-Open Library URL before sending";
        return SelfTestOutcome(kStatusPass, done.join("; "));
    }

private:
    static SelfTestOutcome fail(const QString &details)
    {
        return SelfTestOutcome(kStatusFail, details);
    }
};

/** Reads the user's Open Library setting from the app database on a connection of this thread. */
bool networkSettingOn(QString *error)
{
    Database db("selftest-https");
    if (!db.open(StoragePaths(StoragePaths::defaultRoot()).databaseFile(), error)) {
        return false;
    }
    QString value;
    return PreferenceRepository(db.connectionName()).get("metadata.openlibrary", &value) &&
           value == QLatin1String("on");
}

class HttpsCase : public SelfTestCase
{
public:
    QString id() const { return "https"; }
    QString englishName() const { return "HTTPS to openlibrary.org (real network, device only)"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "HTTPS (Open Library)"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Needs the internet. Runs only when Open Library is turned on in Settings: one small search request over HTTPS.");
    }
    int timeoutMs() const { return 45000; }

    SelfTestOutcome execute()
    {
        QString error;
        if (!networkSettingOn(&error)) {
            return SelfTestOutcome(kStatusSkipped,
                "Open Library is off in Settings (opt-in), so no request was made." +
                (error.isEmpty() ? QString() : " Database: " + error));
        }
        const QString ssl = QSslSocket::supportsSsl() ? "Qt SSL support: yes" : "Qt SSL support: NO";
        OpenLibraryClient client;
        const std::string url = searchUrl("Fantastic Mr Fox", "Dahl");
        const Fetched f = fetch(&client, QString::fromLatin1(url.c_str()), kMaxJsonResponseBytes);
        JsonValue root;
        const std::string body(f.body.constData(), static_cast<std::size_t>(f.body.size()));
        if (f.outcome == OpenLibraryClient::kOk && parseJson(body, JsonLimits(), &root) == kJsonOk) {
            std::vector<MetadataCandidate> found;
            const std::size_t count = mapSearchResults(root, kMaxLookupCandidates, &found);
            return SelfTestOutcome(kStatusPass,
                QString("%1; HTTPS answer in %2 ms, %3 bytes, %4 result(s), %5 request(s)")
                    .arg(ssl).arg(f.elapsedMs).arg(f.body.size()).arg(count).arg(f.sent));
        }
        return SelfTestOutcome(kStatusFail,
            QString("%1; outcome %2 after %3 ms: %4").arg(ssl).arg(name(f.outcome))
                .arg(f.elapsedMs).arg(f.detail));
    }
};

} // namespace

SelfTestCase *createOpenLibraryLimitsSelfTest()
{
    return new LimitsCase();
}

SelfTestCase *createHttpsSelfTest()
{
    return new HttpsCase();
}
