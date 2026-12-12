#ifndef BERRYREADER_PLATFORM_PERFPROBE_H
#define BERRYREADER_PLATFORM_PERFPROBE_H

#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <vector>

#include "core/renderdiag.h"
#include "core/selftestmodel.h"

namespace bb { class MemoryInfo; }

/**
 * Performance probe: timing since process start, device and process
 * memory (bb::MemoryInfo) and process CPU time (getrusage), written to the
 * `perf` log category and kept as Metric entries for the self-test export.
 *
 * Only measured values are recorded. When a source cannot be read, a Metric
 * with measured=false and a reason is recorded instead. Lives on the UI thread.
 */
class PerfProbe : public QObject
{
    Q_OBJECT

public:
    explicit PerfProbe(QObject *parent = 0);

    /**
     * Records, once per name, the time since start of main() plus memory and CPU
     * at this moment. Later calls with the same name are ignored (the scene can be
     * rebuilt on a language change and must not overwrite the first-start value).
     */
    Q_INVOKABLE void markOnce(const QString &name);

    /**
     * Logs `perf <name> ms=<n>` and keeps the value for the self-test export. Used for
     * measurements that repeat (page turn latency): only the latest value per name is
     * kept, so the metric list stays bounded.
     */
    Q_INVOKABLE void recordMs(const QString &name, qint64 ms);

    /**
     * Logs `perf <name>.memory process_kb=<n> device_free_kb=<n>` and keeps the latest
     * values per name for the export (repeated samples, e.g. at each import start and end,
     * so the metric list stays bounded). A source that cannot be read is kept as
     * "not measurable".
     */
    void recordMemory(const QString &name);

    /** Process memory in bytes, or -1 when it cannot be read. */
    qint64 processMemoryBytes() const;
    /** Free device memory in bytes, or -1 when it cannot be read. */
    qint64 availableMemoryBytes() const;

    /**
     * Native renderer diagnostics. Bounded: every series keeps the newest 256
     * samples and p50/p95 are computed from those; names are restricted to [a-z0-9._-] (see
     * core::RenderDiag), so a book title or text can never be recorded. Thread safe: the stress
     * self-test records from a worker thread, the viewport from the UI thread.
     */
    void recordNativeSample(const QString &name, qint64 value);
    void addNativeCount(const QString &name, qint64 delta);
    void setNativeGauge(const QString &name, qint64 value);
    /**
     * Sets the session context shown in the export: the surface ("cpu" or "gpu") and the BBIF generation id. Anything that is not such a plain token
     * is stored as "unknown".
     */
    void setNativeContext(const QString &surface, const QString &generation,
                          int session);
    /**
     * Keeps the process CPU time so far (getrusage, whole process) as native gauges
     * "<name>.process_cpu_user_ms" / ".process_cpu_sys_ms". `name` has no "native." prefix.
     */
    void recordNativeCpu(const QString &name);
    /** Drops every native sample, counter and gauge (not the context). */
    void resetNativeDiagnostics();
    /** The native diagnostics as report lines (tests, log). */
    std::vector<berryreader::core::DiagLine> nativeDiagnosticLines() const;

    /** Everything recorded so far, in order, then the native diagnostics (see above). */
    std::vector<berryreader::core::Metric> metrics() const;

private:
    void addMetric(const QString &name, const QString &unit, bool measured, double value,
                   const QString &note);
    /** Like addMetric, but replaces an existing metric with the same name. */
    void setMetric(const QString &name, const QString &unit, bool measured, double value,
                   const QString &note);

    void appendNativeMetrics(std::vector<berryreader::core::Metric> *out) const;

    bb::MemoryInfo *m_memory;
    mutable QMutex m_nativeMutex;
    berryreader::core::RenderDiag m_native;
    QString m_ctxSurface;
    QString m_ctxGeneration;
    int m_ctxSession;
    QSet<QString> m_marked;
    std::vector<berryreader::core::Metric> m_metrics;
};

#endif
