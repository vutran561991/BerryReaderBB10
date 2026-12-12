#ifndef BERRYREADER_DEVTOOLS_SELFTESTFAULTENV_H
#define BERRYREADER_DEVTOOLS_SELFTESTFAULTENV_H

// Debug builds only (BR_DEVTOOLS). See SelfTest.

#include <QtCore/QList>
#include <QtCore/QString>

class SelfTestCase;

/**
 * Device self-test "fault-environment": a failing environment around the real queue
 * build, on a scratch library. Disk full (no free bytes before the build, and a content write that
 * fails while staging), a tampered BBIF (each digested file and a content chunk), the SD card removed
 * during a build (the job goes back to its place without a failed attempt, no data deleted), a book
 * file deleted during a build, and a busy database (a second connection holds the write lock at the
 * start of the job and during the activation). Each scenario checks that no data is lost, no half
 * built generation stays, the book is never READY without a valid generation, and that the book is
 * built again once the environment is back. PASS or FAIL come from the checks the test makes itself.
 */
SelfTestCase *createFaultEnvironmentSelfTest();

/** Both fault self-tests ("fault-commit" and "fault-environment"), in that order. */
QList<SelfTestCase *> createFaultSelfTests(const QString &sharedFolder);

#endif
