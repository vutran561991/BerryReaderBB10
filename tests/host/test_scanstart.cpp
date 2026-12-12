// A scan is never started behind "Pause all"; the rule order is pinned by a truth table.
#include "doctest.h"

#include "core/scanstart.h"

using namespace berryreader::core;

namespace {

ScanStartState make(bool recovered, bool removal, bool scanning, bool pauseAll)
{
    ScanStartState s;
    s.recovered = recovered;
    s.removalActive = removal;
    s.scanning = scanning;
    s.pauseAll = pauseAll;
    return s;
}

} // namespace

TEST_CASE("scan start: truth table over all sixteen states")
{
    for (int bits = 0; bits < 16; ++bits) {
        const bool recovered = (bits & 1) != 0;
        const bool removal = (bits & 2) != 0;
        const bool scanning = (bits & 4) != 0;
        const bool pauseAll = (bits & 8) != 0;
        ScanStartDecision expected = kScanStartNow;
        if (!recovered || removal || pauseAll) {
            expected = kScanDefer;
        } else if (scanning) {
            expected = kScanIgnore;
        }
        CHECK(decideScanStart(make(recovered, removal, scanning, pauseAll)) == expected);
    }
}

TEST_CASE("scan start: a default state is not recovered and defers")
{
    CHECK(decideScanStart(ScanStartState()) == kScanDefer);
}

TEST_CASE("scan start: a recovered idle queue starts now")
{
    CHECK(decideScanStart(make(true, false, false, false)) == kScanStartNow);
}

TEST_CASE("scan start: Pause all defers instead of starting")
{
    CHECK(decideScanStart(make(true, false, false, true)) == kScanDefer);
}

TEST_CASE("scan start: a running scan is ignored, but defers under Pause all")
{
    CHECK(decideScanStart(make(true, false, true, false)) == kScanIgnore);
    CHECK(decideScanStart(make(true, false, true, true)) == kScanDefer);
}

TEST_CASE("scan start: repeated defers keep one pending flag and one replay")
{
    // The caller keeps a single boolean; this models it.
    bool wanted = false;
    int started = 0;
    for (int i = 0; i < 5; ++i) {
        if (decideScanStart(make(true, false, false, true)) == kScanDefer) {
            wanted = true;
        }
    }
    CHECK(wanted);
    // Pause all released: the replay clears the flag and starts once.
    if (wanted) {
        wanted = false;
        if (decideScanStart(make(true, false, false, false)) == kScanStartNow) {
            ++started;
        }
    }
    CHECK(started == 1);
    CHECK_FALSE(wanted);
}
