#ifndef BERRYREADER_CORE_SCANSTART_H
#define BERRYREADER_CORE_SCANSTART_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The decision of the processing queue when a library scan is asked for. A scan that
// starts while "Pause all" is on would sleep in the governor throttle and leave the "scanning"
// flag true for as long as the pause lasts, so it is deferred instead and runs on resume.

namespace berryreader {
namespace core {

/** The state the queue knows when a scan is asked for. */
struct ScanStartState {
    bool recovered;     ///< The startup recovery has finished.
    bool removalActive; ///< A library folder removal is running (removals > 0).
    bool scanning;      ///< A scan is running now.
    bool pauseAll;      ///< The user pressed "Pause all".

    ScanStartState() : recovered(false), removalActive(false), scanning(false), pauseAll(false) {}
};

/** What the queue does with a scan request. */
enum ScanStartDecision {
    kScanStartNow,   ///< Start the scan.
    kScanDefer,      ///< Do not start; the caller sets its single "scan wanted" flag and replays later.
    kScanIgnore      ///< A scan already runs and covers this request.
};

/**
 * Decides what to do with a scan request. The rules apply in this order: not recovered, a folder
 * removal running or Pause all on: defer; then a scan already running: ignore; otherwise start now.
 * Note that "scanning with Pause all" defers (at most one more scan after the running one ends and
 * Pause all is released). The caller keeps one boolean for "deferred", so repeated deferrals never
 * queue more than one scan.
 *
 * @param state the current queue state
 * @return the decision
 */
ScanStartDecision decideScanStart(const ScanStartState &state);

} // namespace core
} // namespace berryreader

#endif
