#include "selftestcontrols.h"

#include <QtCore/QCoreApplication>

#include "core/controlmap.h"
#include "platform/controlsettings.h"
#include "platform/database.h"
#include "platform/importjob.h"
#include "platform/preferencerepository.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-controls";

class ControlsCase : public SelfTestCase
{
public:
    QString id() const { return "controls"; }
    QString englishName() const { return "Controls: stored mapping"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Controls"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Stores a changed key and tap mapping in a scratch database and reads it back; damaged values must give the defaults.");
    }

    SelfTestOutcome execute()
    {
        const QString root = StoragePaths::defaultRoot() + "/selftest-controls";
        ImportJob::removeTree(root);
        QString details;
        QString error;
        {
            Database db(kConnection);
            if (!db.open(StoragePaths(root).databaseFile(), &error)) {
                error = "scratch database: " + error;
            } else {
                error = run(&details);
            }
        }
        ImportJob::removeTree(root);
        if (!error.isEmpty()) {
            return SelfTestOutcome(kStatusFail, error);
        }
        return SelfTestOutcome(kStatusPass, details);
    }

private:
    static QString run(QString *details)
    {
        PreferenceRepository preferences(kConnection);
        ControlMap map;
        ControlSettings::load(&preferences, &map);
        if (!map.isDefault()) {
            return "an empty preferences table did not give the default controls";
        }

        ControlMap changed;
        changed.set(ControlSpace, ReaderActionNextChapter);
        changed.set(ControlVolumeUp, ReaderActionNone);
        changed.set(ControlTapCentre, ReaderActionNone);
        if (!ControlSettings::store(&preferences, changed)) {
            return "the controls could not be stored";
        }
        ControlSettings::load(&preferences, &map);
        if (map != changed) {
            return "stored controls read back differently: " +
                   QString::fromLatin1(map.toText().c_str());
        }

        // Damaged values (an older or hand-edited database) fall back to the defaults.
        if (!preferences.set("input.controls", "space=fly,tapCentre")) {
            return "cannot write damaged values";
        }
        ControlSettings::load(&preferences, &map);
        if (!map.isDefault()) {
            return "damaged stored controls did not fall back to the defaults";
        }
        if (ControlSettings::store(0, changed)) {
            return "storing without a database reported success";
        }
        *details = "defaults on an empty table; remap (Space: next chapter, Volume Up: nothing, "
                   "middle tap: nothing) stored and read back; damaged "
                   "values give the defaults";
        return QString();
    }
};

} // namespace

SelfTestCase *createControlsSelfTest()
{
    return new ControlsCase();
}
