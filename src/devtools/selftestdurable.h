#ifndef BERRYREADER_DEVTOOLS_SELFTESTDURABLE_H
#define BERRYREADER_DEVTOOLS_SELFTESTDURABLE_H

// Debug builds only (BR_DEVTOOLS). Device self-tests of the durable commit and pause in place.

#include <QtCore/QList>
#include <QtCore/QString>

class SelfTestCase;

/**
 * The durable commit self-test ("durable-commit"). On every writable volume it finds (private app
 * data, internal shared storage, the SD card) it runs the commit of core::runDurableCommit with the
 * real StagingCommitOps: a full commit, a commit with the directory sync forced on (to log whether
 * the file system supports it: the S1 question), and a simulated kill at each commit point
 * (before sync, before rename, after rename, before the database). After each simulated kill it
 * checks the on-disk state against core::expectedStateAfterKill, runs the startup reconcile
 * (orphan staging removed, unreferenced generation swept) and checks that the old generation is
 * still active and complete. The database update is modelled by an "active" pointer file that is
 * replaced by write, fsync, rename: no real database is touched.
 *
 * A REAL kill is also supported. Put the text "<point> <volume>" in
 * `<shared>/durable-kill.txt` (point: before_sync, before_rename, after_rename, before_db; volume:
 * internal or sd), run the test: it prepares a scenario, writes a pending note and ends the
 * process with _exit(86) at that point. Start the app again and run the test: it first verifies the
 * pending scenario with the same reconcile, then runs the normal checks.
 *
 * Results are PASS or FAIL from the invariants the test itself checks; the device result stays
 * pending until a person has read a log from the Passport.
 */
SelfTestCase *createDurableCommitSelfTest(const QString &sharedFolder);

/**
 * The pause-in-place self-test ("pause-in-place"): builds a generated EPUB (many chapters and
 * images) three times in a scratch folder. Once uninterrupted; once paused at the first
 * checkpoint, held for two seconds (staging must stay, progress must not move), then resumed (the
 * generation must equal the uninterrupted one byte for byte, apart from its id); once paused and
 * then cancelled (staging and generation must be gone). Logs the longest gap between yield points.
 */
SelfTestCase *createPauseInPlaceSelfTest();

/** Both self-tests, for the registry. The caller owns the returned objects. */
QList<SelfTestCase *> createDurableSelfTests(const QString &sharedFolder);

#endif
