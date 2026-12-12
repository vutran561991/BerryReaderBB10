#ifndef BERRYREADER_DEVTOOLS_SELFTESTSTRESS_H
#define BERRYREADER_DEVTOOLS_SELFTESTSTRESS_H

// Debug builds only (BR_DEVTOOLS).

class PerfProbe;
class SelfTestCase;

/**
 * Debug-only stress self-test on deterministic synthetic books (no book
 * content of the user is read or logged): a 10,000-page book and a begin/middle/end window cost
 * comparison (<= 20% degradation, with a noise allowance), a paragraph over 512 KiB, the Vietnamese
 * + bidi, chunk-boundary, image-heavy and corrupted fixtures, 1,000 page turns with a 10 MiB memory
 * drift check, font/theme/mode reflow cycles with an anchor parity check, 100 book switches with a
 * stale-completion and cache release check, and low-memory and L3 layout cache recovery.
 * Latencies are recorded into `perfProbe` (may be null) for the export. Run on a device it is the
 * measurement; on its own it proves behaviour, not speed, and no target is claimed.
 */
SelfTestCase *createStressSelfTest(PerfProbe *perfProbe);

#endif
