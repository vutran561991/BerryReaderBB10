#include "selftestmodel.h"

#include <sstream>

namespace berryreader {
namespace core {

namespace {

std::string numberToString(long long value)
{
    std::ostringstream out;
    out << value;
    return out.str();
}

std::string doubleToString(double value)
{
    std::ostringstream out;
    out.precision(15);
    out << value;
    return out.str();
}

std::string quoted(const std::string &text)
{
    return "\"" + jsonEscape(text) + "\"";
}

std::string bytesJson(long long bytes)
{
    return bytes < 0 ? std::string("null") : numberToString(bytes);
}

std::string bytesText(long long bytes)
{
    return bytes < 0 ? std::string("n/a") : numberToString(bytes) + " B";
}

} // namespace

const char *statusName(TestStatus status)
{
    switch (status) {
    case kStatusPass: return "PASS";
    case kStatusFail: return "FAIL";
    case kStatusSkipped: return "SKIPPED";
    case kStatusManual: return "MANUAL";
    default: return "NOT_RUN";
    }
}

TestResult::TestResult()
    : status(kStatusNotRun)
    , durationMs(0)
    , peakMemoryBytes(kUnknownBytes)
    , availableMemoryBytes(kUnknownBytes)
{
}

Summary::Summary()
    : total(0), pass(0), fail(0), skipped(0), notRun(0), manual(0)
{
}

Summary summarize(const std::vector<TestResult> &results)
{
    Summary summary;
    summary.total = static_cast<int>(results.size());
    for (std::vector<TestResult>::size_type i = 0; i < results.size(); ++i) {
        switch (results[i].status) {
        case kStatusPass: ++summary.pass; break;
        case kStatusFail: ++summary.fail; break;
        case kStatusSkipped: ++summary.skipped; break;
        case kStatusManual: ++summary.manual; break;
        default: ++summary.notRun; break;
        }
    }
    if (summary.fail > 0) {
        summary.verdict = "FAIL";
    } else if (summary.total == 0 || summary.notRun > 0 || summary.manual > 0) {
        summary.verdict = "INCOMPLETE";
    } else {
        summary.verdict = "PASS";
    }
    return summary;
}

std::string jsonEscape(const std::string &text)
{
    static const char hex[] = "0123456789abcdef";
    std::string out;
    for (std::string::size_type i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                // Remaining control characters. Bytes >= 0x80 (UTF-8) pass through unchanged.
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 0x0f];
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    return out;
}

std::string formatJson(const ReportInfo &info, const std::vector<TestResult> &results,
                       const std::vector<Metric> &metrics)
{
    const Summary s = summarize(results);
    std::string out = "{\n";
    out += "  \"app\": " + quoted(info.appName) + ",\n";
    out += "  \"generatedAt\": " + quoted(info.generatedAt) + ",\n";
    out += "  \"build\": " + quoted(info.buildNote) + ",\n";
    out += "  \"summary\": {\"total\": " + numberToString(s.total)
        + ", \"pass\": " + numberToString(s.pass)
        + ", \"fail\": " + numberToString(s.fail)
        + ", \"skipped\": " + numberToString(s.skipped)
        + ", \"notRun\": " + numberToString(s.notRun)
        + ", \"manual\": " + numberToString(s.manual)
        + ", \"verdict\": " + quoted(s.verdict) + "},\n";
    out += "  \"results\": [";
    for (std::vector<TestResult>::size_type i = 0; i < results.size(); ++i) {
        const TestResult &r = results[i];
        out += i == 0 ? "\n" : ",\n";
        out += "    {\"id\": " + quoted(r.id)
            + ", \"name\": " + quoted(r.name)
            + ", \"status\": " + quoted(statusName(r.status))
            + ", \"durationMs\": " + numberToString(r.durationMs)
            + ", \"peakMemoryBytes\": " + bytesJson(r.peakMemoryBytes)
            + ", \"availableMemoryBytes\": " + bytesJson(r.availableMemoryBytes)
            + ", \"details\": " + quoted(r.details) + "}";
    }
    out += results.empty() ? "],\n" : "\n  ],\n";
    out += "  \"metrics\": [";
    for (std::vector<Metric>::size_type i = 0; i < metrics.size(); ++i) {
        const Metric &m = metrics[i];
        out += i == 0 ? "\n" : ",\n";
        out += "    {\"name\": " + quoted(m.name)
            + ", \"unit\": " + quoted(m.unit)
            + ", \"value\": " + (m.measured ? doubleToString(m.value) : std::string("null"))
            + ", \"measured\": " + (m.measured ? "true" : "false")
            + ", \"note\": " + quoted(m.note) + "}";
    }
    out += metrics.empty() ? "]\n" : "\n  ]\n";
    out += "}\n";
    return out;
}

std::string formatText(const ReportInfo &info, const std::vector<TestResult> &results,
                       const std::vector<Metric> &metrics)
{
    const Summary s = summarize(results);
    std::string out = info.appName + " self-test, " + info.generatedAt + ", " + info.buildNote + "\n";
    out += "Verdict: " + s.verdict + " (total " + numberToString(s.total)
        + ", pass " + numberToString(s.pass)
        + ", fail " + numberToString(s.fail)
        + ", skipped " + numberToString(s.skipped)
        + ", not run " + numberToString(s.notRun)
        + ", manual " + numberToString(s.manual) + ")\n\n";
    for (std::vector<TestResult>::size_type i = 0; i < results.size(); ++i) {
        const TestResult &r = results[i];
        out += std::string("[") + statusName(r.status) + "] " + r.name + " (" + r.id + ")\n";
        out += "  duration: " + numberToString(r.durationMs) + " ms, peak memory: "
            + bytesText(r.peakMemoryBytes) + ", free memory: " + bytesText(r.availableMemoryBytes) + "\n";
        out += "  " + r.details + "\n";
    }
    out += "\nMetrics:\n";
    if (metrics.empty()) {
        out += "  (none recorded)\n";
    }
    for (std::vector<Metric>::size_type i = 0; i < metrics.size(); ++i) {
        const Metric &m = metrics[i];
        out += "  " + m.name + ": ";
        out += m.measured ? doubleToString(m.value) + " " + m.unit +
                                (m.note.empty() ? std::string() : " (" + m.note + ")")
                          : "not measurable (" + m.note + ")";
        out += "\n";
    }
    return out;
}

} // namespace core
} // namespace berryreader
