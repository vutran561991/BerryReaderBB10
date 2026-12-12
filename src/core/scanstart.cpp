#include "core/scanstart.h"

namespace berryreader {
namespace core {

ScanStartDecision decideScanStart(const ScanStartState &state)
{
    if (!state.recovered || state.removalActive || state.pauseAll) {
        return kScanDefer;
    }
    if (state.scanning) {
        return kScanIgnore;
    }
    return kScanStartNow;
}

} // namespace core
} // namespace berryreader
