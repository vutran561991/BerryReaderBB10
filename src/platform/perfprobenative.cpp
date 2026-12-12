// Native renderer diagnostics of PerfProbe: bounded latency series, counters
// and gauges kept in core::RenderDiag, exported as Metric entries next to the existing ones.
// Split from perfprobe.cpp to keep each file small. Numbers only: no book content is recorded.
#include "perfprobe.h"

#include <QtCore/QMutexLocker>
#include <QtCore/QtGlobal>
#include <sys/resource.h>
#include <sys/time.h>

#include "debuglog.h"

namespace core = berryreader::core;

namespace {

/** A plain identifier ("g1-0123abcd", "native"): letters, digits, '-' and '_', at most 40 characters. */
QString plainToken(const QString &value)
{
    if (value.isEmpty() || value.size() > 40) {
        return QString::fromLatin1("unknown");
    }
    for (int i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        const bool ok = (c >= QLatin1Char('a') && c <= QLatin1Char('z')) ||
                        (c >= QLatin1Char('A') && c <= QLatin1Char('Z')) ||
                        (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || c == QLatin1Char('-') ||
                        c == QLatin1Char('_');
        if (!ok) {
            return QString::fromLatin1("unknown");
        }
    }
    return value;
}

QString oneOf(const QString &value, const char *a, const char *b)
{
    if (value == QLatin1String(a) || value == QLatin1String(b)) {
        return value;
    }
    return QString::fromLatin1("unknown");
}

long long timevalMs(const struct timeval &tv)
{
    return static_cast<long long>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

core::Metric makeMetric(const std::string &name, const std::string &unit, double value)
{
    core::Metric m;
    m.name = name;
    m.unit = unit;
    m.value = value;
    m.measured = true;
    return m;
}

} // namespace

void PerfProbe::recordNativeSample(const QString &name, qint64 value)
{
    QMutexLocker lock(&m_nativeMutex);
    m_native.addSample(name.toStdString(), value);
}

void PerfProbe::addNativeCount(const QString &name, qint64 delta)
{
    QMutexLocker lock(&m_nativeMutex);
    m_native.addCount(name.toStdString(), delta);
}

void PerfProbe::setNativeGauge(const QString &name, qint64 value)
{
    QMutexLocker lock(&m_nativeMutex);
    m_native.setGauge(name.toStdString(), value);
}

void PerfProbe::setNativeContext(const QString &surface,
                                 const QString &generation, int session)
{
    QMutexLocker lock(&m_nativeMutex);
    m_ctxSurface = oneOf(surface, "cpu", "gpu");
    m_ctxGeneration = plainToken(generation);
    m_ctxSession = session;
}

void PerfProbe::recordNativeCpu(const QString &name)
{
    // Whether getrusage reports real values on QNX 10.3 is a device check; a failure is recorded.
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0) {
        DebugLog::write("perf", name + ".cpu not measurable: getrusage failed");
        addNativeCount(name + ".cpu_unreadable", 1);
        return;
    }
    // RUSAGE_SELF is the whole process since it started, not the cost of this one step: the names
    // say "process" so an export is not read as a per-open figure.
    setNativeGauge(name + ".process_cpu_user_ms", timevalMs(usage.ru_utime));
    setNativeGauge(name + ".process_cpu_sys_ms", timevalMs(usage.ru_stime));
}

void PerfProbe::resetNativeDiagnostics()
{
    QMutexLocker lock(&m_nativeMutex);
    m_native.reset();
}

std::vector<core::DiagLine> PerfProbe::nativeDiagnosticLines() const
{
    QMutexLocker lock(&m_nativeMutex);
    return m_native.lines();
}

void PerfProbe::appendNativeMetrics(std::vector<core::Metric> *out) const
{
    QMutexLocker lock(&m_nativeMutex);
    // Context and build: text goes in the note, the value is the session number.
    core::Metric ctx = makeMetric("native.context", "session", double(m_ctxSession));
    ctx.note = "surface=" + m_ctxSurface.toStdString() +
               " generation=" + m_ctxGeneration.toStdString() +
#ifdef BR_DEVTOOLS
               " build=debug" +
#else
               " build=release" +
#endif
               " qt=" + qVersion() + " compiler=" + __VERSION__;
    out->push_back(ctx);
    core::Metric device;
    device.name = "native.device_model";
    device.unit = "text";
    device.measured = false;
    device.note = "bb::device is not linked; the tester records the model and the OS version";
    out->push_back(device);

    const std::vector<std::string> series = m_native.seriesNames();
    for (std::size_t i = 0; i < series.size(); ++i) {
        core::SeriesStats s;
        if (!m_native.seriesStats(series[i], &s)) {
            continue;
        }
        out->push_back(makeMetric("native." + series[i] + ".p50", "ms", double(s.p50)));
        out->push_back(makeMetric("native." + series[i] + ".p95", "ms", double(s.p95)));
        out->push_back(makeMetric("native." + series[i] + ".samples", "count", double(s.count)));
    }
    const std::vector<std::string> counters = m_native.counterNames();
    for (std::size_t i = 0; i < counters.size(); ++i) {
        out->push_back(makeMetric("native." + counters[i], "count",
                                  double(m_native.counter(counters[i]))));
    }
    const std::vector<std::string> gauges = m_native.gaugeNames();
    for (std::size_t i = 0; i < gauges.size(); ++i) {
        long long v = 0;
        if (m_native.gauge(gauges[i], &v)) {
            // A gauge named "..._ms" holds milliseconds; every other gauge is a plain value.
            const std::string &g = gauges[i];
            const bool isMs = g.size() > 3 && g.compare(g.size() - 3, 3, "_ms") == 0;
            out->push_back(makeMetric("native." + g, isMs ? "ms" : "value", double(v)));
        }
    }
    if (m_native.rejected() != 0) {
        out->push_back(makeMetric("native.rejected_names", "count", double(m_native.rejected())));
    }
}
