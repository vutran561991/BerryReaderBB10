#ifndef BERRYREADER_CORE_SELFTESTMODEL_H
#define BERRYREADER_CORE_SELFTESTMODEL_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The result model and the JSON/TXT report of the on-device self-test (debug builds).

#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Outcome of one self-test. A test that needs hardware stays kStatusNotRun until it sees the event. */
enum TestStatus {
    kStatusNotRun = 0,
    kStatusPass,
    kStatusFail,
    kStatusSkipped,
    kStatusManual
};

/** Value used for a memory figure that could not be read. */
const long long kUnknownBytes = -1;

/** Returns "PASS", "FAIL", "SKIPPED", "NOT_RUN" or "MANUAL". */
const char *statusName(TestStatus status);

/** Result of one named test. Memory figures are bytes, or kUnknownBytes. */
struct TestResult {
    std::string id;        // stable key, e.g. "storage"
    std::string name;      // English display name used in exports
    TestStatus status;
    long long durationMs;
    std::string details;   // what was checked, or why it failed or was skipped
    long long peakMemoryBytes;      // highest process memory among the samples taken
    long long availableMemoryBytes; // free device memory at the end of the test

    TestResult();
};

/** One performance figure; when not measured, `note` says why and `value` is ignored. */
struct Metric {
    std::string name;
    std::string unit;
    double value;
    bool measured;
    std::string note;

    /** Inline: callers build Metric values without linking selftestmodel.cpp. */
    Metric() : value(0), measured(false) {}
};

/** Counts per status plus the overall verdict. */
struct Summary {
    int total;
    int pass;
    int fail;
    int skipped;
    int notRun;
    int manual;
    /** "FAIL" when any test failed, "INCOMPLETE" when any is NOT_RUN or MANUAL, otherwise "PASS". */
    std::string verdict;

    Summary();
};

/** Header data of an export. */
struct ReportInfo {
    std::string appName;
    std::string generatedAt; // local time, "yyyy-MM-dd hh:mm:ss"
    std::string buildNote;   // e.g. "debug"
};

/** Counts the results and derives the verdict. An empty list is "INCOMPLETE". */
Summary summarize(const std::vector<TestResult> &results);

/** Escapes a UTF-8 string for use inside a JSON string literal (quotes not included). */
std::string jsonEscape(const std::string &text);

/** Returns the export as a JSON document (UTF-8). Unknown memory and unmeasured metrics are null. */
std::string formatJson(const ReportInfo &info, const std::vector<TestResult> &results,
                       const std::vector<Metric> &metrics);

/** Returns the export as plain text, one block per test. */
std::string formatText(const ReportInfo &info, const std::vector<TestResult> &results,
                       const std::vector<Metric> &metrics);

} // namespace core
} // namespace berryreader

#endif
