#ifndef BERRYREADER_DEVTOOLS_SELFTESTBBIFAUDIT_H
#define BERRYREADER_DEVTOOLS_SELFTESTBBIFAUDIT_H

// Debug builds only (BR_DEVTOOLS). Device self-test of untrusted BBIF content.

class SelfTestCase;

/**
 * The untrusted-BBIF self-test ("bbif-untrusted"): registers a generated EPUB in place in a
 * scratch tree, builds its BBIF generation, then tampers with the generation case by case:
 * manifest.json, content.idx, styles.bin and toc.json (one byte each); one byte of content.bin; a
 * symlink in resources/ and as the generation folder; an oversized resource; a swapped image; an
 * extra, a deleted and an unexpected file; a missing file; a missing and an empty stored digest.
 * Each case must end in "corrupt" (the audit refuses it with the expected stable error name), the
 * book must be QUEUED with exactly one job row and `state_error` `bbif_<name>`, and nothing outside
 * the BBIF folder may be read or written (a sentinel file the symlinks point at stays unchanged).
 * The symlink cases run where the file system allows a symlink and are logged as skipped
 * otherwise (FAT and exFAT cannot hold one). PASS or FAIL come from the invariants the test checks
 * itself; the device result stays pending until a person has read a log from the Passport.
 */
SelfTestCase *createBbifUntrustedSelfTest();

#endif
