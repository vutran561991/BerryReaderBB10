#ifndef BERRYREADER_DEVTOOLS_SELFTESTSPIKES_H
#define BERRYREADER_DEVTOOLS_SELFTESTSPIKES_H

// Debug builds only (BR_DEVTOOLS). Throwaway device spikes.

#include <QtCore/QList>
#include <QtCore/QString>

class SelfTestCase;

/**
 * Creates the nine device spikes S1 to S9. They only measure and log: raw numbers and the API
 * used, written to the shared log (category "spike-S<n>") and returned as the test details.
 * They never log book text, titles or user file names and never touch user books, the
 * database or `library/`. Generated files live in `<shared>/spike` (internal storage) and
 * `<sd>/BerryReader-spike` (SD card) and are removed afterwards. Every result is MANUAL: a
 * human reads the log; the status never claims a device verdict.
 * The caller owns the returned objects. Created on the UI thread.
 *
 * @param sharedFolder the log folder reported by DebugLog (`documents/BerryReader`; may be empty)
 */
QList<SelfTestCase *> createSpikeSelfTests(const QString &sharedFolder);

#endif
