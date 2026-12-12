#include "doctest.h"

#include "core/selftestmodel.h"

using namespace berryreader::core;

namespace {

TestResult make(const char *id, TestStatus status)
{
    TestResult r;
    r.id = id;
    r.name = std::string("Name ") + id;
    r.status = status;
    r.details = "details";
    return r;
}

bool contains(const std::string &text, const std::string &part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("statusName covers every status")
{
    CHECK(std::string(statusName(kStatusPass)) == "PASS");
    CHECK(std::string(statusName(kStatusFail)) == "FAIL");
    CHECK(std::string(statusName(kStatusSkipped)) == "SKIPPED");
    CHECK(std::string(statusName(kStatusNotRun)) == "NOT_RUN");
    CHECK(std::string(statusName(kStatusManual)) == "MANUAL");
}

TEST_CASE("a new result is NOT_RUN with unknown memory")
{
    TestResult r;
    CHECK(r.status == kStatusNotRun);
    CHECK(r.peakMemoryBytes == kUnknownBytes);
    CHECK(r.availableMemoryBytes == kUnknownBytes);
    Metric m;
    CHECK(!m.measured);
}

TEST_CASE("summarize counts and derives the verdict")
{
    std::vector<TestResult> results;
    CHECK(summarize(results).verdict == "INCOMPLETE");

    results.push_back(make("a", kStatusPass));
    results.push_back(make("b", kStatusSkipped));
    CHECK(summarize(results).verdict == "PASS");

    results.push_back(make("c", kStatusManual));
    CHECK(summarize(results).verdict == "INCOMPLETE");

    results.push_back(make("d", kStatusNotRun));
    results.push_back(make("e", kStatusFail));
    const Summary s = summarize(results);
    CHECK(s.verdict == "FAIL");
    CHECK(s.total == 5);
    CHECK(s.pass == 1);
    CHECK(s.skipped == 1);
    CHECK(s.manual == 1);
    CHECK(s.notRun == 1);
    CHECK(s.fail == 1);
}

TEST_CASE("jsonEscape handles quotes, backslashes, control characters and UTF-8")
{
    CHECK(jsonEscape("a\"b") == "a\\\"b");
    CHECK(jsonEscape("a\\b") == "a\\\\b");
    CHECK(jsonEscape("l1\nl2\r\t") == "l1\\nl2\\r\\t");
    CHECK(jsonEscape(std::string("x\x01y")) == "x\\u0001y");
    CHECK(jsonEscape(std::string("x\x1fy")) == "x\\u001fy");
    // Vietnamese text (UTF-8 bytes) is passed through unchanged.
    const std::string vi = "Th\xE1\xBB\x8B vi\xE1\xBB\x87n";
    CHECK(jsonEscape(vi) == vi);
}

TEST_CASE("formatJson writes results, null memory and unmeasured metrics")
{
    ReportInfo info;
    info.appName = "BerryReader";
    info.generatedAt = "2026-11-30 10:00:00";
    info.buildNote = "debug";

    std::vector<TestResult> results;
    TestResult r = make("storage", kStatusPass);
    r.durationMs = 12;
    r.peakMemoryBytes = 1000;
    r.details = "say \"hi\"";
    results.push_back(r);
    results.push_back(make("keys", kStatusNotRun));

    std::vector<Metric> metrics;
    Metric measured;
    measured.name = "start";
    measured.unit = "ms";
    measured.value = 1234.5;
    measured.measured = true;
    metrics.push_back(measured);
    Metric missing;
    missing.name = "cpu";
    missing.unit = "ms";
    missing.note = "getrusage failed";
    metrics.push_back(missing);

    const std::string json = formatJson(info, results, metrics);
    CHECK(contains(json, "\"verdict\": \"INCOMPLETE\""));
    CHECK(contains(json, "\"id\": \"storage\""));
    CHECK(contains(json, "\"durationMs\": 12"));
    CHECK(contains(json, "\"peakMemoryBytes\": 1000"));
    CHECK(contains(json, "\"availableMemoryBytes\": null"));
    CHECK(contains(json, "\"details\": \"say \\\"hi\\\"\""));
    CHECK(contains(json, "\"status\": \"NOT_RUN\""));
    CHECK(contains(json, "\"value\": 1234.5"));
    CHECK(contains(json, "\"value\": null, \"measured\": false, \"note\": \"getrusage failed\""));
    CHECK(json[0] == '{');
    CHECK(json[json.size() - 2] == '}');
}

TEST_CASE("formatJson with no results and no metrics keeps both arrays")
{
    ReportInfo info;
    const std::string json = formatJson(info, std::vector<TestResult>(), std::vector<Metric>());
    CHECK(contains(json, "\"results\": [],"));
    CHECK(contains(json, "\"metrics\": []"));
}

TEST_CASE("formatText lists every test and metric")
{
    ReportInfo info;
    info.appName = "BerryReader";
    info.generatedAt = "t";
    info.buildNote = "debug";
    std::vector<TestResult> results;
    TestResult r = make("storage", kStatusFail);
    r.peakMemoryBytes = 2048;
    results.push_back(r);
    std::vector<Metric> metrics;
    Metric missing;
    missing.name = "cpu";
    missing.note = "no getrusage";
    metrics.push_back(missing);
    Metric ok;
    ok.name = "start";
    ok.unit = "ms";
    ok.value = 5;
    ok.measured = true;
    metrics.push_back(ok);
    Metric noted;
    noted.name = "native.context";
    noted.unit = "session";
    noted.value = 3;
    noted.measured = true;
    noted.note = "engine=native surface=cpu";
    metrics.push_back(noted);

    const std::string text = formatText(info, results, metrics);
    CHECK(contains(text, "native.context: 3 session (engine=native surface=cpu)"));
    CHECK(contains(text, "Verdict: FAIL"));
    CHECK(contains(text, "[FAIL] Name storage (storage)"));
    CHECK(contains(text, "peak memory: 2048 B, free memory: n/a"));
    CHECK(contains(text, "cpu: not measurable (no getrusage)"));
    CHECK(contains(text, "start: 5 ms"));

    const std::string empty = formatText(info, std::vector<TestResult>(), std::vector<Metric>());
    CHECK(contains(empty, "(none recorded)"));
}
