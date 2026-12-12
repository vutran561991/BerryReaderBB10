#include "perfprobe.h"

#include <bb/MemoryInfo>
#include <QtCore/QDebug>
#include <QtCore/QMutexLocker>
#include <sys/resource.h>
#include <sys/time.h>

#include "core/perfformat.h"
#include "debuglog.h"

namespace {

long long timevalMs(const struct timeval &tv)
{
    return static_cast<long long>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

} // namespace

PerfProbe::PerfProbe(QObject *parent)
    : QObject(parent)
    , m_memory(new bb::MemoryInfo(this))
    , m_ctxSurface(QString::fromLatin1("unknown"))
    , m_ctxGeneration(QString::fromLatin1("unknown"))
    , m_ctxSession(0)
{
}

qint64 PerfProbe::processMemoryBytes() const
{
    const qint64 value = m_memory->memoryUsedByCurrentProcess();
    return value > 0 ? value : -1;
}

qint64 PerfProbe::availableMemoryBytes() const
{
    const qint64 value = m_memory->availableDeviceMemory();
    return value > 0 ? value : -1;
}

void PerfProbe::markOnce(const QString &name)
{
    if (m_marked.contains(name)) {
        return;
    }
    m_marked.insert(name);

    const qint64 ms = DebugLog::msSinceStart();
    DebugLog::write("perf", QString::fromStdString(berryreader::core::formatPerfMs(name.toStdString(), ms)));
    addMetric(name, "ms", true, double(ms), QString());

    const qint64 used = processMemoryBytes();
    const qint64 avail = availableMemoryBytes();
    std::vector<berryreader::core::PerfField> memFields;
    if (used >= 0) {
        memFields.push_back(berryreader::core::PerfField("process_kb", used / 1024));
    }
    if (avail >= 0) {
        memFields.push_back(berryreader::core::PerfField("device_free_kb", avail / 1024));
    }
    DebugLog::write("perf", QString::fromStdString(
        berryreader::core::formatPerfLine(name.toStdString() + ".memory", memFields)));
    addMetric(name + ".process_memory", "bytes", used >= 0, double(used),
              "bb::MemoryInfo returned no value");
    addMetric(name + ".device_free_memory", "bytes", avail >= 0, double(avail),
              "bb::MemoryInfo returned no value");

    // CPU time of the whole process since start. Whether getrusage reports real
    // values on QNX 10.3 is a device check; a failure is recorded, not hidden.
    struct rusage usage;
    const bool cpuOk = getrusage(RUSAGE_SELF, &usage) == 0;
    if (cpuOk) {
        std::vector<berryreader::core::PerfField> cpuFields;
        cpuFields.push_back(berryreader::core::PerfField("user_ms", timevalMs(usage.ru_utime)));
        cpuFields.push_back(berryreader::core::PerfField("sys_ms", timevalMs(usage.ru_stime)));
        DebugLog::write("perf", QString::fromStdString(
            berryreader::core::formatPerfLine(name.toStdString() + ".cpu", cpuFields)));
        addMetric(name + ".cpu_user", "ms", true, double(timevalMs(usage.ru_utime)), QString());
        addMetric(name + ".cpu_system", "ms", true, double(timevalMs(usage.ru_stime)), QString());
    } else {
        DebugLog::write("perf", name + ".cpu not measurable: getrusage failed");
        addMetric(name + ".cpu_user", "ms", false, 0, "getrusage failed");
        addMetric(name + ".cpu_system", "ms", false, 0, "getrusage failed");
    }
}

void PerfProbe::recordMs(const QString &name, qint64 ms)
{
    DebugLog::write("perf", QString::fromStdString(berryreader::core::formatPerfMs(name.toStdString(), ms)));
    const std::string key = name.toStdString();
    for (size_t i = 0; i < m_metrics.size(); ++i) {
        if (m_metrics[i].name == key) {
            m_metrics[i].value = double(ms);
            m_metrics[i].measured = true;
            m_metrics[i].note.clear();
            return;
        }
    }
    addMetric(name, "ms", true, double(ms), QString());
}

void PerfProbe::recordMemory(const QString &name)
{
    const qint64 used = processMemoryBytes();
    const qint64 avail = availableMemoryBytes();
    std::vector<berryreader::core::PerfField> fields;
    if (used >= 0) {
        fields.push_back(berryreader::core::PerfField("process_kb", used / 1024));
    }
    if (avail >= 0) {
        fields.push_back(berryreader::core::PerfField("device_free_kb", avail / 1024));
    }
    DebugLog::write("perf", QString::fromStdString(
        berryreader::core::formatPerfLine(name.toStdString() + ".memory", fields)));
    setMetric(name + ".process_memory", "bytes", used >= 0, double(used),
              "bb::MemoryInfo returned no value");
    setMetric(name + ".device_free_memory", "bytes", avail >= 0, double(avail),
              "bb::MemoryInfo returned no value");
}

std::vector<berryreader::core::Metric> PerfProbe::metrics() const
{
    std::vector<berryreader::core::Metric> all = m_metrics;
    appendNativeMetrics(&all);
    return all;
}

void PerfProbe::addMetric(const QString &name, const QString &unit, bool measured, double value,
                          const QString &note)
{
    berryreader::core::Metric metric;
    metric.name = name.toStdString();
    metric.unit = unit.toStdString();
    metric.measured = measured;
    metric.value = measured ? value : 0;
    metric.note = measured ? std::string() : note.toStdString();
    m_metrics.push_back(metric);
}

void PerfProbe::setMetric(const QString &name, const QString &unit, bool measured, double value,
                          const QString &note)
{
    const std::string key = name.toStdString();
    for (size_t i = 0; i < m_metrics.size(); ++i) {
        if (m_metrics[i].name == key) {
            m_metrics[i].unit = unit.toStdString();
            m_metrics[i].measured = measured;
            m_metrics[i].value = measured ? value : 0;
            m_metrics[i].note = measured ? std::string() : note.toStdString();
            return;
        }
    }
    addMetric(name, unit, measured, value, note);
}
