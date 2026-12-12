#include "schemaupgrade.h"

#include <sstream>

namespace berryreader {
namespace core {

namespace {

std::string versionText(int version)
{
    std::ostringstream out;
    out << version;
    return out.str();
}

} // namespace

UpgradeStatus planSchemaUpgrade(int currentVersion, int latestVersion, std::vector<int> *steps)
{
    steps->clear();
    if (currentVersion < 0 || latestVersion < 0) {
        return kUpgradeInvalidRequest;
    }
    if (currentVersion > latestVersion) {
        return kUpgradeDatabaseTooNew;
    }
    for (int step = currentVersion + 1; step <= latestVersion; ++step) {
        steps->push_back(step);
    }
    return steps->empty() ? kUpgradeUpToDate : kUpgradeApplied;
}

UpgradeResult runSchemaUpgrade(int currentVersion, int latestVersion, UpgradeExecutor &executor)
{
    UpgradeResult result;
    result.version = currentVersion;

    std::vector<int> steps;
    const UpgradeStatus plan = planSchemaUpgrade(currentVersion, latestVersion, &steps);
    result.status = plan;
    if (plan == kUpgradeInvalidRequest) {
        result.error = "invalid schema version " + versionText(currentVersion) + " -> " +
                       versionText(latestVersion);
        return result;
    }
    if (plan == kUpgradeDatabaseTooNew) {
        result.error = "database schema version " + versionText(currentVersion) +
                       " is newer than this app supports (" + versionText(latestVersion) + ")";
        return result;
    }

    for (std::vector<int>::size_type i = 0; i < steps.size(); ++i) {
        const int step = steps[i];
        std::string error;
        bool ok = executor.begin(&error);
        if (ok) {
            ok = executor.applyStep(step, &error) && executor.setVersion(step, &error) &&
                 executor.commit(&error);
            if (!ok) {
                executor.rollback();
            }
        }
        if (!ok) {
            result.status = kUpgradeStepFailed;
            result.error = "schema step " + versionText(step) + " failed: " + error;
            return result;
        }
        result.version = step;
        result.stepsApplied += 1;
    }
    return result;
}

} // namespace core
} // namespace berryreader
