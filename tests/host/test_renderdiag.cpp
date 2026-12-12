#include "doctest.h"

#include <string>
#include <vector>

#include "core/renderdiag.h"

using namespace berryreader::core;

TEST_CASE("nearestRankPercentile uses the nearest rank and handles edges")
{
    CHECK(nearestRankPercentile(std::vector<long long>(), 50) == 0);

    std::vector<long long> v;
    for (int i = 10; i >= 1; --i) {  // unsorted input
        v.push_back(i);
    }
    CHECK(nearestRankPercentile(v, 50) == 5);
    CHECK(nearestRankPercentile(v, 95) == 10);
    CHECK(nearestRankPercentile(v, 100) == 10);
    CHECK(nearestRankPercentile(v, 0) == 1);
    CHECK(nearestRankPercentile(v, -5) == 1);     // clamped
    CHECK(nearestRankPercentile(v, 250) == 10);   // clamped

    std::vector<long long> one(1, 42);
    CHECK(nearestRankPercentile(one, 50) == 42);
    CHECK(nearestRankPercentile(one, 95) == 42);

    std::vector<long long> twenty;
    for (int i = 1; i <= 20; ++i) {
        twenty.push_back(i);
    }
    CHECK(nearestRankPercentile(twenty, 95) == 19);
}

TEST_CASE("degradationWithin allows the percent bound, a noise allowance and faster samples")
{
    CHECK(degradationWithin(100, 120, 20, 0));
    CHECK_FALSE(degradationWithin(100, 121, 20, 0));
    CHECK(degradationWithin(100, 90, 20, 0));      // faster
    CHECK(degradationWithin(100, 100, 0, 0));      // equal
    CHECK(degradationWithin(2, 5, 20, 3));         // below the absolute allowance
    CHECK_FALSE(degradationWithin(2, 6, 20, 3));
    CHECK_FALSE(degradationWithin(0, 10, 20, 3));  // no baseline to compare against
    CHECK(degradationWithin(0, 3, 20, 3));
    CHECK_FALSE(degradationWithin(100, 101, -5, 0));  // negative percent is treated as 0
}

TEST_CASE("SampleRing keeps only the newest capacity samples in order")
{
    SampleRing ring(4);
    CHECK(ring.capacity() == 4);
    CHECK(ring.size() == 0);
    CHECK(ring.stats().count == 0);
    CHECK(ring.stats().p95 == 0);

    ring.push(5);
    ring.push(1);
    CHECK(ring.samples() == std::vector<long long>({ 5, 1 }));

    ring.push(9);
    ring.push(3);
    ring.push(7);  // overwrites 5
    ring.push(2);  // overwrites 1
    CHECK(ring.size() == 4);
    CHECK(ring.totalPushed() == 6);
    CHECK(ring.samples() == std::vector<long long>({ 9, 3, 7, 2 }));

    const SeriesStats s = ring.stats();
    CHECK(s.count == 4);
    CHECK(s.totalPushed == 6);
    CHECK(s.minValue == 2);
    CHECK(s.maxValue == 9);
    CHECK(s.last == 2);
    CHECK(s.p50 == 3);
    CHECK(s.p95 == 9);

    ring.clear();
    CHECK(ring.size() == 0);
    CHECK(ring.totalPushed() == 0);
    CHECK(ring.samples().empty());
}

TEST_CASE("SampleRing clamps its capacity")
{
    SampleRing zero(0);
    CHECK(zero.capacity() == 1);
    zero.push(1);
    zero.push(2);
    CHECK(zero.samples() == std::vector<long long>(1, 2));

    SampleRing huge(kMaxRingCapacity * 10);
    CHECK(huge.capacity() == kMaxRingCapacity);
}

TEST_CASE("RenderDiag validates names and bounds the registry")
{
    CHECK(RenderDiag::isValidName("native.layout_ms"));
    CHECK(RenderDiag::isValidName("a-b.c_9"));
    CHECK_FALSE(RenderDiag::isValidName(""));
    CHECK_FALSE(RenderDiag::isValidName("Upper"));
    CHECK_FALSE(RenderDiag::isValidName("has space"));
    CHECK_FALSE(RenderDiag::isValidName("C\xC3\xA2u"));  // book-like text is refused
    CHECK_FALSE(RenderDiag::isValidName(std::string(kMaxDiagNameLength + 1, 'a')));
    CHECK(RenderDiag::isValidName(std::string(kMaxDiagNameLength, 'a')));

    RenderDiag diag(8);
    CHECK_FALSE(diag.addSample("Bad Name", 1));
    CHECK_FALSE(diag.addCount("Bad Name", 1));
    CHECK_FALSE(diag.setGauge("Bad Name", 1));
    CHECK(diag.rejected() == 3);

    for (std::size_t i = 0; i < kMaxDiagNames; ++i) {
        const std::string name = "s" + std::string(1, static_cast<char>('a' + (i % 26))) +
                                 std::string(1, static_cast<char>('a' + (i / 26)));
        CHECK(diag.addSample(name, 1));
        CHECK(diag.addCount(name, 1));
        CHECK(diag.setGauge(name, 1));
    }
    CHECK(diag.seriesCount() == kMaxDiagNames);
    CHECK(diag.counterCount() == kMaxDiagNames);
    CHECK(diag.gaugeCount() == kMaxDiagNames);
    CHECK_FALSE(diag.addSample("one.more", 1));
    CHECK_FALSE(diag.addCount("one.more", 1));
    CHECK_FALSE(diag.setGauge("one.more", 1));
    CHECK(diag.rejected() == 6);
    CHECK(diag.addSample("saa", 2));  // an existing name still works at the bound
}

TEST_CASE("RenderDiag records series, counters and gauges and formats lines")
{
    RenderDiag diag(4);
    for (int i = 1; i <= 6; ++i) {
        CHECK(diag.addSample("native.turn_ms", i * 10));
    }
    SeriesStats s;
    REQUIRE(diag.seriesStats("native.turn_ms", &s));
    CHECK(s.count == 4);
    CHECK(s.totalPushed == 6);
    CHECK(s.minValue == 30);
    CHECK(s.maxValue == 60);
    CHECK_FALSE(diag.seriesStats("missing", &s));

    CHECK(diag.addCount("native.errors", 2));
    CHECK(diag.addCount("native.errors", 3));
    CHECK(diag.counter("native.errors") == 5);
    CHECK(diag.counter("missing") == 0);

    long long g = 0;
    CHECK_FALSE(diag.gauge("native.chunks", &g));
    CHECK(diag.setGauge("native.chunks", 3));
    CHECK(diag.setGauge("native.chunks", 5));
    REQUIRE(diag.gauge("native.chunks", &g));
    CHECK(g == 5);

    diag.addSample("a.first", 1);
    const std::vector<DiagLine> lines = diag.lines();
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].name == "a.first");  // series sorted by name
    CHECK(lines[1].name == "native.turn_ms");
    CHECK(lines[1].text == "n=4 p50=40 p95=60 min=30 max=60 last=60");
    CHECK(lines[2].name == "native.errors");
    CHECK(lines[2].text == "count=5");
    CHECK(lines[3].name == "native.chunks");
    CHECK(lines[3].text == "value=5");

    diag.reset();
    CHECK(diag.seriesCount() == 0);
    CHECK(diag.counterCount() == 0);
    CHECK(diag.gaugeCount() == 0);
    CHECK(diag.rejected() == 0);
    CHECK(diag.lines().empty());
}

TEST_CASE("RenderDiag lists its names sorted")
{
    RenderDiag diag;
    CHECK(diag.seriesNames().empty());
    diag.addSample("b", 1);
    diag.addSample("a", 1);
    diag.addCount("d", 1);
    diag.addCount("c", 1);
    diag.setGauge("f", 1);
    diag.setGauge("e", 1);
    CHECK(diag.seriesNames() == std::vector<std::string>({ "a", "b" }));
    CHECK(diag.counterNames() == std::vector<std::string>({ "c", "d" }));
    CHECK(diag.gaugeNames() == std::vector<std::string>({ "e", "f" }));
}

TEST_CASE("RenderDiag sorts several counters and gauges by name")
{
    RenderDiag diag;
    diag.addCount("b.count", 1);
    diag.addCount("a.count", 2);
    diag.setGauge("z.gauge", 1);
    diag.setGauge("y.gauge", 2);
    const std::vector<DiagLine> lines = diag.lines();
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].name == "a.count");
    CHECK(lines[1].name == "b.count");
    CHECK(lines[2].name == "y.gauge");
    CHECK(lines[3].name == "z.gauge");
}
