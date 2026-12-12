#ifndef BERRYREADER_DEVTOOLS_SELFTESTFAULTCOMMIT_H
#define BERRYREADER_DEVTOOLS_SELFTESTFAULTCOMMIT_H

// Debug builds only (BR_DEVTOOLS). See SelfTest.

#include <QtCore/QList>
#include <QtCore/QString>

class SelfTestCase;

/**
 * Device self-test "fault-commit". For a first build and for a rebuild of a fixture
 * book on a scratch library it stops the REAL queue build at each commit step (before the file
 * sync, before the rename, after the rename, before the database update, inside the activation
 * transaction) through the fault hooks (platform/faultinject.h, no cleanup runs after the stop, like a
 * killed process). It then checks the disk and the database as the kill left them, runs the real
 * StartupRecovery, and checks that no book is READY without a valid generation, that the previous
 * generation is intact, that the book is QUEUED again with attempt + 1, that orphan staging and the
 * unreferenced generation are gone, and that the queue builds the book again cleanly.
 *
 * A marker file `fault-kill.txt` in the shared BerryReader folder ("<point> [first|rebuild]", for
 * example `commit_after_rename rebuild`) makes the self-test end the process for real at that point;
 * run the self-test again after restarting the app and it verifies the recovery of that kill.
 * PASS or FAIL come from the checks the test makes itself.
 */
SelfTestCase *createFaultCommitSelfTest(const QString &sharedFolder);

#endif
