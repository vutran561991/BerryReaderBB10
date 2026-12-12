#ifndef BERRYREADER_DEVTOOLS_SELFTESTSCHEDULER_H
#define BERRYREADER_DEVTOOLS_SELFTESTSCHEDULER_H

class SelfTestCase;

/**
 * Debug-only self-test of the render scheduler: strict priority preemption and stale preload
 * cancellation in the worker pool, barrier ordering, session-stale dropping, zero activity while
 * idle (no frame loop), input coalescing that keeps every discrete page step, and the engine's
 * preload / render-on-demand behaviour (a preloaded frame is shown without painting again, an
 * unchanged page is not sent) for the Balanced and Eco profiles.
 */
SelfTestCase *createSchedulerSelfTest();

#endif
