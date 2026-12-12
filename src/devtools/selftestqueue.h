#ifndef BERRYREADER_DEVTOOLS_SELFTESTQUEUE_H
#define BERRYREADER_DEVTOOLS_SELFTESTQUEUE_H

// Debug builds only (BR_DEVTOOLS). See SelfTest.

class SelfTestCase;

/**
 * Device self-test "queue-worker": registers fixture books in a scratch library,
 * runs them through QueueEngine to READY (generation, chapters and toc written in the activation
 * transaction), checks that an edit made while a book is QUEUED survives, that the reader's
 * loader refuses a queued book, that Rebuild only enqueues and keeps the old generation, that a
 * rebuild is refused for the open book, startup recovery (requeue with attempt + 1, FAILED at the
 * limit, orphan staging, unreferenced generation and orphan folders), that a queued book whose file
 * is missing keeps its place without FAILED, the three delete flows, and a delete that
 * arrives while a job is running. PASS or FAIL come from the invariants the test checks itself;
 * the device results stay pending until a person has read a log from the Passport.
 */
SelfTestCase *createQueueWorkerSelfTest();

#endif
