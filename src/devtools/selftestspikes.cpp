#include "selftestspikes.h"

#include "selftestspikes_cases.h"

QList<SelfTestCase *> createSpikeSelfTests(const QString &sharedFolder)
{
    QList<SelfTestCase *> tests;
    tests << createSpikeS1(sharedFolder)
          << createSpikeS2(sharedFolder)
          << createSpikeS3()
          << createSpikeS4()
          << createSpikeS5(sharedFolder)
          << createSpikeS6()
          << createSpikeS7()
          << createSpikeS8(sharedFolder)
          << createSpikeS9(sharedFolder);
    return tests;
}
