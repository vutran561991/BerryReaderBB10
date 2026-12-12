#include "renderdiag.h"

#include <algorithm>
#include <sstream>

namespace berryreader {
namespace core {

namespace {

std::string numberText(long long value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

template <typename T>
bool byName(const T &a, const T &b)
{
    return a.name < b.name;
}

} // namespace

long long nearestRankPercentile(std::vector<long long> values, int percent)
{
    if (values.empty()) {
        return 0;
    }
    if (percent < 0) {
        percent = 0;
    }
    if (percent > 100) {
        percent = 100;
    }
    std::sort(values.begin(), values.end());
    const std::size_t n = values.size();
    // rank = ceil(percent * n / 100), at least 1.
    std::size_t rank = (static_cast<std::size_t>(percent) * n + 99) / 100;
    if (rank < 1) {
        rank = 1;
    }
    if (rank > n) {
        rank = n;
    }
    return values[rank - 1];
}

bool degradationWithin(long long baseline, long long sample, int maxPercent, long long minDeltaAbs)
{
    const long long delta = sample - baseline;
    if (delta <= 0 || delta <= minDeltaAbs) {
        return true;
    }
    if (baseline <= 0) {
        // Nothing to compare against: only the absolute allowance could pass, and it did not.
        return false;
    }
    if (maxPercent < 0) {
        maxPercent = 0;
    }
    return delta * 100 <= baseline * maxPercent;
}

SampleRing::SampleRing(std::size_t capacity)
    : m_capacity(capacity < 1 ? 1 : (capacity > kMaxRingCapacity ? kMaxRingCapacity : capacity))
    , m_head(0)
    , m_size(0)
    , m_total(0)
{
    m_buffer.assign(m_capacity, 0);
}

void SampleRing::push(long long value)
{
    m_buffer[m_head] = value;
    m_head = (m_head + 1) % m_capacity;
    if (m_size < m_capacity) {
        ++m_size;
    }
    ++m_total;
}

void SampleRing::clear()
{
    m_head = 0;
    m_size = 0;
    m_total = 0;
}

std::vector<long long> SampleRing::samples() const
{
    std::vector<long long> out;
    out.reserve(m_size);
    // The oldest held sample sits at m_head once the ring is full, at 0 before.
    const std::size_t start = m_size < m_capacity ? 0 : m_head;
    for (std::size_t i = 0; i < m_size; ++i) {
        out.push_back(m_buffer[(start + i) % m_capacity]);
    }
    return out;
}

SeriesStats SampleRing::stats() const
{
    SeriesStats s;
    s.count = m_size;
    s.totalPushed = m_total;
    if (m_size == 0) {
        return s;
    }
    const std::vector<long long> held = samples();
    s.p50 = nearestRankPercentile(held, 50);
    s.p95 = nearestRankPercentile(held, 95);
    s.minValue = *std::min_element(held.begin(), held.end());
    s.maxValue = *std::max_element(held.begin(), held.end());
    s.last = held.back();
    return s;
}

RenderDiag::RenderDiag(std::size_t seriesSamples)
    : m_seriesSamples(seriesSamples)
    , m_rejected(0)
{
}

bool RenderDiag::isValidName(const std::string &name)
{
    if (name.empty() || name.size() > kMaxDiagNameLength) {
        return false;
    }
    for (std::string::size_type i = 0; i < name.size(); ++i) {
        const char c = name[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                        c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool RenderDiag::addSample(const std::string &name, long long value)
{
    for (std::size_t i = 0; i < m_series.size(); ++i) {
        if (m_series[i].name == name) {
            m_series[i].ring.push(value);
            return true;
        }
    }
    if (!isValidName(name) || m_series.size() >= kMaxDiagNames) {
        ++m_rejected;
        return false;
    }
    m_series.push_back(Series(name, m_seriesSamples));
    m_series.back().ring.push(value);
    return true;
}

bool RenderDiag::addCount(const std::string &name, long long delta)
{
    for (std::size_t i = 0; i < m_counters.size(); ++i) {
        if (m_counters[i].name == name) {
            m_counters[i].value += delta;
            return true;
        }
    }
    if (!isValidName(name) || m_counters.size() >= kMaxDiagNames) {
        ++m_rejected;
        return false;
    }
    m_counters.push_back(Named(name, delta));
    return true;
}

bool RenderDiag::setGauge(const std::string &name, long long value)
{
    for (std::size_t i = 0; i < m_gauges.size(); ++i) {
        if (m_gauges[i].name == name) {
            m_gauges[i].value = value;
            return true;
        }
    }
    if (!isValidName(name) || m_gauges.size() >= kMaxDiagNames) {
        ++m_rejected;
        return false;
    }
    m_gauges.push_back(Named(name, value));
    return true;
}

bool RenderDiag::seriesStats(const std::string &name, SeriesStats *out) const
{
    for (std::size_t i = 0; i < m_series.size(); ++i) {
        if (m_series[i].name == name) {
            *out = m_series[i].ring.stats();
            return true;
        }
    }
    return false;
}

long long RenderDiag::counter(const std::string &name) const
{
    for (std::size_t i = 0; i < m_counters.size(); ++i) {
        if (m_counters[i].name == name) {
            return m_counters[i].value;
        }
    }
    return 0;
}

bool RenderDiag::gauge(const std::string &name, long long *out) const
{
    for (std::size_t i = 0; i < m_gauges.size(); ++i) {
        if (m_gauges[i].name == name) {
            *out = m_gauges[i].value;
            return true;
        }
    }
    return false;
}

std::vector<std::string> RenderDiag::seriesNames() const
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < m_series.size(); ++i) {
        out.push_back(m_series[i].name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> RenderDiag::counterNames() const
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < m_counters.size(); ++i) {
        out.push_back(m_counters[i].name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> RenderDiag::gaugeNames() const
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < m_gauges.size(); ++i) {
        out.push_back(m_gauges[i].name);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void RenderDiag::reset()
{
    m_series.clear();
    m_counters.clear();
    m_gauges.clear();
    m_rejected = 0;
}

std::vector<DiagLine> RenderDiag::lines() const
{
    std::vector<DiagLine> out;
    std::vector<Series> series = m_series;
    std::sort(series.begin(), series.end(), byName<Series>);
    for (std::size_t i = 0; i < series.size(); ++i) {
        const SeriesStats s = series[i].ring.stats();
        DiagLine line;
        line.name = series[i].name;
        line.text = "n=" + numberText(static_cast<long long>(s.count)) + " p50=" + numberText(s.p50) +
                    " p95=" + numberText(s.p95) + " min=" + numberText(s.minValue) +
                    " max=" + numberText(s.maxValue) + " last=" + numberText(s.last);
        out.push_back(line);
    }
    std::vector<Named> counters = m_counters;
    std::sort(counters.begin(), counters.end(), byName<Named>);
    for (std::size_t i = 0; i < counters.size(); ++i) {
        DiagLine line;
        line.name = counters[i].name;
        line.text = "count=" + numberText(counters[i].value);
        out.push_back(line);
    }
    std::vector<Named> gauges = m_gauges;
    std::sort(gauges.begin(), gauges.end(), byName<Named>);
    for (std::size_t i = 0; i < gauges.size(); ++i) {
        DiagLine line;
        line.name = gauges[i].name;
        line.text = "value=" + numberText(gauges[i].value);
        out.push_back(line);
    }
    return out;
}

} // namespace core
} // namespace berryreader
