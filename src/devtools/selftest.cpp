#include "selftest.h"

#include <bb/cascades/Page>
#include <bb/cascades/QmlDocument>
#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QDebug>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QRunnable>

#include "core/selftestmodel.h"
#include "debuglog.h"
#include "platform/perfprobe.h"
#include "selftestcase.h"
#include "selftestcases.h"
#include "volumekeys.h"

using namespace berryreader::core;

namespace {

/** Runs a blocking test on the pool thread and hands the outcome back to the UI thread. */
class BlockingJob : public QRunnable
{
public:
    BlockingJob(SelfTestCase *test, QObject *owner, int token)
        : m_test(test), m_owner(owner), m_token(token) {}

    void run()
    {
        const SelfTestOutcome outcome = m_test->execute();
        QMetaObject::invokeMethod(m_owner, "onJobFinished", Qt::QueuedConnection,
                                  Q_ARG(int, m_token), Q_ARG(int, static_cast<int>(outcome.status)),
                                  Q_ARG(QString, outcome.details));
    }

private:
    SelfTestCase *m_test;
    QObject *m_owner;
    int m_token;
};

/** Writes an export file on the pool thread (no file work on the UI thread). */
class ExportJob : public QRunnable
{
public:
    ExportJob(QObject *owner, const QString &path, const QByteArray &content)
        : m_owner(owner), m_path(path), m_content(content) {}

    void run()
    {
        bool ok = QDir().mkpath(QFileInfo(m_path).absolutePath());
        if (ok) {
            QFile file(m_path);
            ok = file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                && file.write(m_content) == m_content.size();
            file.close();
        }
        QMetaObject::invokeMethod(m_owner, "onExportFinished", Qt::QueuedConnection,
                                  Q_ARG(QString, ok ? m_path : QString()), Q_ARG(bool, ok));
    }

private:
    QObject *m_owner;
    QString m_path;
    QByteArray m_content;
};

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), bytes.size());
}

} // namespace

SelfTest::SelfTest(DebugLog *debugLog, VolumeKeys *volumeKeys, PerfProbe *perfProbe,
                   QObject *readerSettings, QObject *parent)
    : QObject(parent)
    , m_debugLog(debugLog)
    , m_perfProbe(perfProbe)
    , m_readerSettings(readerSettings)
    , m_current(-1)
    , m_token(0)
    , m_document(0)
    , m_page(0)
    , m_gpuOverlayProbe(false)
{
    // One worker keeps tests sequential and bounded; there is no unbounded thread growth.
    m_pool.setMaxThreadCount(1);
    // The export has its own single worker: it must not wait behind a running (or hung) test.
    m_exportPool.setMaxThreadCount(1);
    m_timeout.setSingleShot(true);
    connect(&m_timeout, SIGNAL(timeout()), this, SLOT(onTimeout()));

    const QList<SelfTestCase *> tests = createBuiltInSelfTests(debugLog ? debugLog->folder() : QString(), perfProbe);
    for (int i = 0; i < tests.size(); ++i) {
        Entry entry;
        entry.test = tests.at(i);
        entry.result.id = utf8(entry.test->id());
        entry.result.name = utf8(entry.test->englishName());
        entry.result.details = "not run yet";
        m_entries.append(entry);
    }
    if (volumeKeys) {
        connect(volumeKeys, SIGNAL(volumeUp()), this, SLOT(onVolumeUp()));
        connect(volumeKeys, SIGNAL(volumeDown()), this, SLOT(onVolumeDown()));
    }
}

SelfTest::~SelfTest()
{
    // A timed-out job may still be running; wait so it never touches a deleted test.
    m_pool.waitForDone();
    m_exportPool.waitForDone();
    for (int i = 0; i < m_entries.size(); ++i) {
        delete m_entries.at(i).test;
    }
}

bool SelfTest::busy() const
{
    return m_current >= 0 || !m_queue.isEmpty();
}

QString SelfTest::vietnameseReference() const
{
    return vietnameseReferenceText();
}

void SelfTest::setGpuOverlayProbe(bool on)
{
    if (m_gpuOverlayProbe == on) {
        return;
    }
    m_gpuOverlayProbe = on;
    if (m_debugLog) {
        m_debugLog->log("ui", QString("gpu chrome overlay probe %1").arg(on ? "on" : "off"));
    }
    emit gpuOverlayProbeChanged();
}

QObject *SelfTest::createPage()
{
    if (m_page) {
        return m_page;
    }
    // After forgetPage() the previous document is no longer used by any live scene (the new
    // scene replaced the old pane before the page is asked for again): release it.
    if (m_document) {
        m_document->deleteLater();
        m_document = 0;
    }
    bb::cascades::QmlDocument *document =
        bb::cascades::QmlDocument::create("asset:///DevToolsPage.qml").parent(this);
    if (document->hasErrors()) {
        qCritical() << "[devtools] DevToolsPage.qml has errors";
        document->deleteLater();
        return 0;
    }
    document->setContextProperty("selfTest", this);
    document->setContextProperty("debugLog", m_debugLog);
    if (m_readerSettings) {
        document->setContextProperty("readerSettings", m_readerSettings);
    }
    m_page = document->createRootObject<bb::cascades::Page>();
    m_document = document;
    return m_page;
}

void SelfTest::forgetPage()
{
    m_page = 0;
}

QVariantList SelfTest::snapshot() const
{
    QVariantList list;
    for (int i = 0; i < m_entries.size(); ++i) {
        const Entry &e = m_entries.at(i);
        QVariantMap map;
        map["id"] = e.test->id();
        map["title"] = e.test->title();
        map["hint"] = e.test->hint();
        map["status"] = QString::fromLatin1(statusName(e.result.status));
        map["running"] = e.running;
        map["details"] = QString::fromUtf8(e.result.details.c_str());
        map["durationMs"] = e.result.durationMs;
        map["peakMemoryKb"] = e.result.peakMemoryBytes < 0 ? qint64(-1) : e.result.peakMemoryBytes / 1024;
        list.append(map);
    }
    return list;
}

QVariantMap SelfTest::summary() const
{
    const Summary s = summarize(results());
    QVariantMap map;
    map["total"] = s.total;
    map["pass"] = s.pass;
    map["fail"] = s.fail;
    map["skipped"] = s.skipped;
    map["notRun"] = s.notRun;
    map["manual"] = s.manual;
    map["verdict"] = QString::fromLatin1(s.verdict.c_str());
    return map;
}

void SelfTest::run(const QString &id)
{
    const int index = indexOf(id);
    if (busy() || index < 0) {
        return;
    }
    m_queue.append(index);
    startNext();
}

void SelfTest::runAll()
{
    if (busy()) {
        return;
    }
    for (int i = 0; i < m_entries.size(); ++i) {
        m_queue.append(i);
    }
    startNext();
}

void SelfTest::reportEvent(const QString &event)
{
    DebugLog::write("selftest", "event " + event);
    if (m_current < 0) {
        return;
    }
    SelfTestCase *test = m_entries.at(m_current).test;
    SelfTestOutcome outcome;
    if (test->needsEvents() && test->handleEvent(event, &outcome)) {
        finish(m_current, outcome.status, outcome.details);
    }
}

void SelfTest::exportResults(const QString &format)
{
    ReportInfo info;
    info.appName = "BerryReader";
    info.generatedAt = utf8(QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss"));
    info.buildNote = "debug";
    const std::vector<Metric> metrics = m_perfProbe ? m_perfProbe->metrics() : std::vector<Metric>();
    const bool json = format == "json";
    const std::string text = json ? formatJson(info, results(), metrics)
                                  : formatText(info, results(), metrics);

    QString folder = m_debugLog ? m_debugLog->folder() : QString();
    if (folder.isEmpty()) {
        folder = QDir::currentPath() + "/data/BerryReader";
    }
    const QString path = QString("%1/selftest-%2.%3")
        .arg(folder, QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss"), json ? "json" : "txt");
    m_exportPool.start(new ExportJob(this, path, QByteArray(text.data(), static_cast<int>(text.size()))));
}

void SelfTest::startNext()
{
    if (m_current >= 0) {
        return;
    }
    if (m_queue.isEmpty()) {
        emit busyChanged();
        emit changed();
        return;
    }
    begin(m_queue.takeFirst());
}

void SelfTest::begin(int index)
{
    Entry &e = m_entries[index];
    m_current = index;
    e.running = true;
    e.result.status = kStatusNotRun;
    e.result.durationMs = 0;
    e.result.details = "running";
    e.result.peakMemoryBytes = kUnknownBytes;
    e.result.availableMemoryBytes = kUnknownBytes;
    sampleMemory(&e.result, false);
    m_elapsed.start();
    ++m_token;
    DebugLog::write("selftest", "start " + e.test->id());
    m_timeout.start(e.test->timeoutMs());
    if (e.test->needsEvents()) {
        e.test->startListening();
    } else {
        m_pool.start(new BlockingJob(e.test, this, m_token));
    }
    emit busyChanged();
    emit changed();
}

void SelfTest::finish(int index, int status, const QString &details)
{
    if (index != m_current) {
        return;
    }
    m_timeout.stop();
    // Invalidates a job that is still running after a timeout.
    ++m_token;
    Entry &e = m_entries[index];
    e.running = false;
    e.result.status = static_cast<TestStatus>(status);
    e.result.durationMs = m_elapsed.elapsed();
    e.result.details = utf8(details);
    sampleMemory(&e.result, true);
    m_current = -1;
    DebugLog::write("selftest", QString("done %1 %2 in %3 ms: %4")
        .arg(e.test->id(), QString::fromLatin1(statusName(e.result.status)))
        .arg(e.result.durationMs).arg(details));
    startNext();
}

void SelfTest::onTimeout()
{
    if (m_current < 0) {
        return;
    }
    const SelfTestOutcome outcome = m_entries.at(m_current).test->timedOut();
    finish(m_current, outcome.status, outcome.details);
}

void SelfTest::onJobFinished(int token, int status, const QString &details)
{
    if (m_current < 0 || token != m_token) {
        return;
    }
    finish(m_current, status, details);
}

void SelfTest::onExportFinished(const QString &path, bool ok)
{
    DebugLog::write("selftest", ok ? "exported " + path : QString("export FAILED"));
    emit exported(path, ok);
}

void SelfTest::onVolumeUp()
{
    reportEvent("volume-up");
}

void SelfTest::onVolumeDown()
{
    reportEvent("volume-down");
}

int SelfTest::indexOf(const QString &id) const
{
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).test->id() == id) {
            return i;
        }
    }
    return -1;
}

std::vector<TestResult> SelfTest::results() const
{
    std::vector<TestResult> out;
    for (int i = 0; i < m_entries.size(); ++i) {
        out.push_back(m_entries.at(i).result);
    }
    return out;
}

void SelfTest::sampleMemory(TestResult *result, bool atEnd) const
{
    if (!m_perfProbe) {
        return;
    }
    // "Peak" is the highest of the samples taken at the start and the end of the
    // test, not a true peak: bb::MemoryInfo offers no high-water mark.
    const qint64 used = m_perfProbe->processMemoryBytes();
    if (used > result->peakMemoryBytes) {
        result->peakMemoryBytes = used;
    }
    if (atEnd) {
        result->availableMemoryBytes = m_perfProbe->availableMemoryBytes();
    }
}
