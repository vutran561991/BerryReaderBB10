#ifndef BERRYREADER_CORE_PERFFORMAT_H
#define BERRYREADER_CORE_PERFFORMAT_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>
#include <utility>
#include <vector>

namespace berryreader {
namespace core {

/** A named integer measurement, e.g. ("ms", 1234) or ("used_kb", 52000). */
typedef std::pair<std::string, long long> PerfField;

/**
 * Formats the text of a `perf` log line: "<name> key=value key=value".
 * The log category "perf" is added by the logger, so the line reads
 * `[perf] app_start_to_home ms=1234`. Spaces in `name` become '_' so every line parses the same way.
 */
std::string formatPerfLine(const std::string &name, const std::vector<PerfField> &fields);

/** Shortcut for the common case of one `ms=<n>` field. */
std::string formatPerfMs(const std::string &name, long long ms);

} // namespace core
} // namespace berryreader

#endif
