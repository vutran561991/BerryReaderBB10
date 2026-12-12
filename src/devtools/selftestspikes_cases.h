#ifndef BERRYREADER_DEVTOOLS_SELFTESTSPIKES_CASES_H
#define BERRYREADER_DEVTOOLS_SELFTESTSPIKES_CASES_H

// Debug builds only (BR_DEVTOOLS). One factory per device spike (see selftestspikes.h).

#include <QtCore/QString>

class SelfTestCase;

SelfTestCase *createSpikeS1(const QString &sharedFolder);  ///< File system operations, volumes.
SelfTestCase *createSpikeS2(const QString &sharedFolder);  ///< SD mount path, removal, access_shared.
SelfTestCase *createSpikeS3();                              ///< BatteryInfo / SdCardInfo (UI thread).
SelfTestCase *createSpikeS4();                              ///< Thread CPU clock vs wall time.
SelfTestCase *createSpikeS5(const QString &sharedFolder);  ///< Longest non-interruptible sections.
SelfTestCase *createSpikeS6();                              ///< QThread priority mapping on QNX.
SelfTestCase *createSpikeS7();                              ///< Background behaviour, heartbeat.
SelfTestCase *createSpikeS8(const QString &sharedFolder);  ///< Files changed by another process.
SelfTestCase *createSpikeS9(const QString &sharedFolder);  ///< Scan speed and SHA-256.

#endif
