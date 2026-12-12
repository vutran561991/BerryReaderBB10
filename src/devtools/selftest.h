#ifndef BERRYREADER_DEVTOOLS_SELFTEST_H
#define BERRYREADER_DEVTOOLS_SELFTEST_H

// Debug builds only (BR_DEVTOOLS): this header is not part of release builds.

#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtCore/QVariant>
#include <vector>

#include "core/selftestmodel.h"

class DebugLog;
class PerfProbe;
class SelfTestCase;
class VolumeKeys;
namespace bb { namespace cascades { class QmlDocument; } }

/**
 * Registry and runner of the on-device self-tests, plus the QML API of
 * DevToolsPage. Runs one test at a time. Blocking tests (files, SQLite) run on a
 * worker thread; event tests (keys, volume) wait on the UI thread for events that
 * QML or VolumeKeys report. Every test has a timeout, so Run All always ends.
 * Results (PASS, FAIL, SKIPPED, NOT_RUN, MANUAL) are exported as JSON or TXT to
 * the shared documents folder. Lives on the UI thread.
 */
class SelfTest : public QObject
{
    Q_OBJECT
    /** True while a test is running or queued. */
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    /** The Vietnamese reference text shown by the page. */
    Q_PROPERTY(QString vietnameseReference READ vietnameseReference CONSTANT)
    /**
     * The GPU chrome overlay probe: when true, a ReaderPage on the GPU surface uses the overlay
     * bars instead of the native ones. In memory only (false at every start); the reader page reads
     * it when it opens and follows later changes.
     */
    Q_PROPERTY(bool gpuOverlayProbe READ gpuOverlayProbe WRITE setGpuOverlayProbe NOTIFY gpuOverlayProbeChanged)

public:
    SelfTest(DebugLog *debugLog, VolumeKeys *volumeKeys, PerfProbe *perfProbe,
             QObject *readerSettings = 0, QObject *parent = 0);
    ~SelfTest();

    bool busy() const;
    QString vietnameseReference() const;
    bool gpuOverlayProbe() const { return m_gpuOverlayProbe; }
    /** Sets the probe and emits gpuOverlayProbeChanged() when the value changes. */
    void setGpuOverlayProbe(bool on);

    /**
     * Returns the DevToolsPage (created on first use, then reused; the page marks
     * itself with devToolsPage so main.qml does not destroy it on pop).
     */
    Q_INVOKABLE QObject *createPage();

    /**
     * Forgets the cached page. AppShell calls it before a scene rebuild: the old page
     * belongs to the old navigation pane, and the new scene needs a page wired to it. The old
     * QmlDocument is deleted by the next createPage() (the old pane is gone by then).
     */
    void forgetPage();

    /** One map per test: id, title, hint, status, running, details, durationMs, peakMemoryKb. */
    Q_INVOKABLE QVariantList snapshot() const;
    /** Counts per status and the verdict: total, pass, fail, skipped, notRun, manual, verdict. */
    Q_INVOKABLE QVariantMap summary() const;

    /** Runs one test by id; ignored while busy. */
    Q_INVOKABLE void run(const QString &id);
    /** Runs every test in order. Event tests wait up to their timeout for the tester. */
    Q_INVOKABLE void runAll();

    /**
     * Reports an input event seen by the page ("space", "shift-space", "swipe").
     * Volume events arrive from VolumeKeys directly.
     */
    Q_INVOKABLE void reportEvent(const QString &event);

    /** Writes selftest-<time>.json or .txt ("json" | "txt") on a worker thread; emits exported(). */
    Q_INVOKABLE void exportResults(const QString &format);

    /**
     * The native renderer diagnostics as text, one "name n=.. p50=.. p95=.." line per series, counter
     * or gauge (numbers only, bounded; see PerfProbe). Empty when nothing was recorded. The page
     * shows it on demand; the JSON/TXT export carries the same figures as metrics.
     */
    Q_INVOKABLE QString nativeDiagnostics() const;
    /** Forgets the recorded native diagnostics. */
    Q_INVOKABLE void resetNativeDiagnostics();

Q_SIGNALS:
    void busyChanged();
    void gpuOverlayProbeChanged();
    /** A result or the running state changed; QML refreshes its list. */
    void changed();
    /** Export finished: the written path (empty when it failed) and whether it worked. */
    void exported(const QString &path, bool ok);

private Q_SLOTS:
    void onTimeout();
    void onVolumeUp();
    void onVolumeDown();
    // Invoked by worker jobs through queued calls.
    void onJobFinished(int token, int status, const QString &details);
    void onExportFinished(const QString &path, bool ok);

private:
    struct Entry {
        SelfTestCase *test;
        berryreader::core::TestResult result;
        bool running;
        Entry() : test(0), running(false) {}
    };

    void startNext();
    void begin(int index);
    void finish(int index, int status, const QString &details);
    int indexOf(const QString &id) const;
    std::vector<berryreader::core::TestResult> results() const;
    void sampleMemory(berryreader::core::TestResult *result, bool atEnd) const;

    DebugLog *m_debugLog;
    PerfProbe *m_perfProbe;
    QObject *m_readerSettings;
    QList<Entry> m_entries;
    QList<int> m_queue;
    int m_current;
    int m_token;
    QElapsedTimer m_elapsed;
    QTimer m_timeout;
    QThreadPool m_pool;
    QThreadPool m_exportPool;   ///< Own worker for exportResults(), independent of the tests.
    bb::cascades::QmlDocument *m_document;
    QObject *m_page;
    bool m_gpuOverlayProbe;
};

#endif
