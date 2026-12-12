#include "selftestmobi.h"

#include <QtCore/QCoreApplication>

#include "mobi.h"
#include "platform/mobilibrary.h"
#include "selftestcase.h"

namespace {

class MobiCase : public SelfTestCase
{
public:
    QString id() const { return "libmobi"; }
    QString englishName() const { return "libmobi shared library: loaded, version"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "libmobi library"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Checks that the libmobi library (MOBI/AZW3 support) is loaded and reports the expected version.");
    }

    SelfTestOutcome execute()
    {
        const QString runtime = MobiLibrary::runtimeVersion();
        const QString expected = MobiLibrary::buildVersion();
        const QString path = MobiLibrary::loadedPath();
        MobiLibrary::logVersion();
        const QString facts = QString("libmobi %1 (built against %2), loaded from %3")
                                  .arg(runtime.isEmpty() ? QString("(no version)") : runtime, expected,
                                       path.isEmpty() ? QString("(unknown)") : path);
        if (runtime != expected) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "version mismatch: " + facts);
        }
        MOBIData *data = mobi_init();
        if (!data) {
            return SelfTestOutcome(berryreader::core::kStatusFail, "mobi_init() returned null: " + facts);
        }
        mobi_free(data);
        return SelfTestOutcome(berryreader::core::kStatusPass, facts + "; mobi_init/mobi_free OK");
    }
};

} // namespace

SelfTestCase *createMobiSelfTest()
{
    return new MobiCase();
}
