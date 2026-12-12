#ifndef BERRYREADER_DEVTOOLS_SELFTESTCACHELIFECYCLE_H
#define BERRYREADER_DEVTOOLS_SELFTESTCACHELIFECYCLE_H

class SelfTestCase;

/**
 * Debug-only self-test of the caches: L1/L2 bounded eviction and pinning, the L3 layout
 * disk cache (store, hit, corruption rebuild, file quota, temp-budget refusal), the protected
 * paths surviving "Clear layout cache", the bounded image decoder and session cancellation, and
 * the engine's low-memory shrink and book-switch behaviour.
 */
SelfTestCase *createCacheLifecycleSelfTest();

#endif
