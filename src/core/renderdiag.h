#ifndef BERRYREADER_CORE_RENDERDIAG_H
#define BERRYREADER_CORE_RENDERDIAG_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// Bounded native-renderer diagnostics: a fixed-size sample ring buffer with
// p50/p95, and a registry of named latency series, counters and gauges. Everything is bounded
// (ring capacity, number of names, name length), and a name may only hold [a-z0-9._-], so no
// book text or file name can end up in a diagnostic export by accident.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Largest ring capacity SampleRing accepts (larger requests are clamped). */
const std::size_t kMaxRingCapacity = 1024;
/** Default capacity of every series in RenderDiag. */
const std::size_t kDefaultSeriesSamples = 256;
/** Most series, counters and gauges RenderDiag keeps (each); further names are rejected. */
const std::size_t kMaxDiagNames = 48;
/** Longest accepted series, counter or gauge name. */
const std::size_t kMaxDiagNameLength = 48;

/**
 * Nearest-rank percentile of `values` (not required to be sorted; the argument is a copy).
 * @param percent 0..100 (clamped); 50 gives the median-by-rank, 95 the p95
 * @return the value at rank ceil(percent/100 * n), or 0 for an empty vector
 */
long long nearestRankPercentile(std::vector<long long> values, int percent);

/**
 * Degradation check used by the stress self-test (begin vs end of a book): `sample` passes when
 * it is at most `maxPercent` percent above `baseline`, or when the absolute difference is at most
 * `minDeltaAbs` (timer noise on very small values must not fail a run). Negative differences
 * (sample faster than baseline) always pass.
 */
bool degradationWithin(long long baseline, long long sample, int maxPercent, long long minDeltaAbs);

/** Summary of one series. All values are 0 when `count` is 0. */
struct SeriesStats {
    SeriesStats() : count(0), totalPushed(0), p50(0), p95(0), minValue(0), maxValue(0), last(0) {}
    std::size_t count;          ///< Samples currently held (<= capacity).
    unsigned long totalPushed;  ///< Samples ever added (older ones were overwritten).
    long long p50;
    long long p95;
    long long minValue;
    long long maxValue;
    long long last;
};

/** Fixed-capacity ring buffer of integer samples: the newest `capacity` samples are kept. */
class SampleRing
{
public:
    /** @param capacity clamped to 1..kMaxRingCapacity */
    explicit SampleRing(std::size_t capacity = kDefaultSeriesSamples);

    void push(long long value);
    void clear();
    std::size_t size() const { return m_size; }
    std::size_t capacity() const { return m_capacity; }
    unsigned long totalPushed() const { return m_total; }
    /** Held samples, oldest first. */
    std::vector<long long> samples() const;
    SeriesStats stats() const;

private:
    std::vector<long long> m_buffer;
    std::size_t m_capacity;
    std::size_t m_head;   ///< Index the next sample is written to.
    std::size_t m_size;
    unsigned long m_total;
};

/** One line of a diagnostic report: a stable name and the values behind it. */
struct DiagLine {
    std::string name;
    std::string text;  ///< "key=value key=value", the same layout as the `perf` log lines.
};

/**
 * Registry of named series (latencies in ms, sizes), counters and gauges for the native renderer.
 * Not thread safe: the owner serialises access (PerfProbe holds a mutex around it).
 * Names are validated: lower-case letters, digits, '.', '_' and '-' only, 1..kMaxDiagNameLength
 * characters. An invalid name, or a new name beyond kMaxDiagNames per kind, is counted in
 * rejected() and dropped.
 */
class RenderDiag
{
public:
    explicit RenderDiag(std::size_t seriesSamples = kDefaultSeriesSamples);

    /** True when `name` is acceptable (see class comment). */
    static bool isValidName(const std::string &name);

    /** Adds one sample to series `name`. Returns false when the name was rejected. */
    bool addSample(const std::string &name, long long value);
    /** Adds `delta` to counter `name` (created at 0). Returns false when the name was rejected. */
    bool addCount(const std::string &name, long long delta);
    /** Sets gauge `name` to its latest value. Returns false when the name was rejected. */
    bool setGauge(const std::string &name, long long value);

    /** Statistics of series `name`; false when it does not exist. */
    bool seriesStats(const std::string &name, SeriesStats *out) const;
    /** Value of counter `name`, or 0 when it does not exist. */
    long long counter(const std::string &name) const;
    /** Latest value of gauge `name`; false when it does not exist. */
    bool gauge(const std::string &name, long long *out) const;

    /** Names rejected so far (invalid, or over the bound). */
    unsigned long rejected() const { return m_rejected; }
    std::size_t seriesCount() const { return m_series.size(); }
    std::size_t counterCount() const { return m_counters.size(); }
    std::size_t gaugeCount() const { return m_gauges.size(); }

    /** Names of the series, counters and gauges, each sorted. */
    std::vector<std::string> seriesNames() const;
    std::vector<std::string> counterNames() const;
    std::vector<std::string> gaugeNames() const;

    /** Clears every series, counter and gauge (and the rejected count). */
    void reset();

    /**
     * Report lines, series first then counters then gauges, each group in name order:
     * "<name> n=<count> p50=<v> p95=<v> min=<v> max=<v> last=<v>", "<name> count=<v>",
     * "<name> value=<v>".
     */
    std::vector<DiagLine> lines() const;

private:
    struct Series {
        Series(const std::string &n, std::size_t cap) : name(n), ring(cap) {}
        std::string name;
        SampleRing ring;
    };
    struct Named {
        Named(const std::string &n, long long v) : name(n), value(v) {}
        std::string name;
        long long value;
    };

    std::size_t m_seriesSamples;
    unsigned long m_rejected;
    std::vector<Series> m_series;
    std::vector<Named> m_counters;
    std::vector<Named> m_gauges;
};

} // namespace core
} // namespace berryreader

#endif
