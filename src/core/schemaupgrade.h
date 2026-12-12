#ifndef BERRYREADER_CORE_SCHEMAUPGRADE_H
#define BERRYREADER_CORE_SCHEMAUPGRADE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>
#include <vector>

namespace berryreader {
namespace core {

/**
 * Database schema upgrade ordering.
 *
 * The schema version is a whole number stored in `PRAGMA user_version`. Version 0 is an
 * empty (fresh) database; step N moves the schema from version N-1 to version N, so the
 * steps are numbered 1..latest. The SQL of each step lives in src/platform; this file
 * only decides which steps run, in which order, and what happens when one fails.
 */

/** Why an upgrade did or did not run. */
enum UpgradeStatus {
    kUpgradeUpToDate,        ///< The database is already at the latest version; nothing ran.
    kUpgradeApplied,         ///< One or more steps ran and were committed.
    kUpgradeDatabaseTooNew,  ///< The database was written by a newer app; it is left untouched.
    kUpgradeInvalidRequest,  ///< Negative current or latest version.
    kUpgradeStepFailed       ///< A step failed and was rolled back; earlier steps stay committed.
};

/** Result of runSchemaUpgrade(). */
struct UpgradeResult {
    UpgradeResult() : status(kUpgradeUpToDate), version(0), stepsApplied(0) {}

    UpgradeStatus status;
    int version;        ///< Schema version the database has now (after any rollback).
    int stepsApplied;   ///< Number of steps that were committed.
    std::string error;  ///< Reason when status is not UpToDate/Applied.
};

/**
 * What runSchemaUpgrade() needs from the database. One call sequence per step:
 * begin(), applyStep(), setVersion(), commit(); rollback() on any failure.
 * Every method that can fail returns false and may fill `error`.
 */
class UpgradeExecutor {
public:
    virtual ~UpgradeExecutor() {}

    /** Starts a transaction. */
    virtual bool begin(std::string *error) = 0;
    /** Runs the statements that move the schema to `toVersion` (must not commit). */
    virtual bool applyStep(int toVersion, std::string *error) = 0;
    /** Records `version` as the schema version, inside the open transaction. */
    virtual bool setVersion(int version, std::string *error) = 0;
    /** Commits the transaction. */
    virtual bool commit(std::string *error) = 0;
    /** Discards the open transaction. */
    virtual void rollback() = 0;
};

/**
 * Lists the step numbers to run, in order.
 *
 * @param currentVersion version found in the database (0 = fresh)
 * @param latestVersion  newest version this app knows
 * @param steps          cleared, then filled with currentVersion+1 .. latestVersion
 * @return kUpgradeApplied when `steps` is not empty (meaning "work to do"), kUpgradeUpToDate
 *         when the versions are equal, kUpgradeDatabaseTooNew when current > latest,
 *         kUpgradeInvalidRequest for a negative value.
 */
UpgradeStatus planSchemaUpgrade(int currentVersion, int latestVersion, std::vector<int> *steps);

/**
 * Brings a database from `currentVersion` to `latestVersion`, one transaction per step,
 * so a failure leaves the database at the last fully applied version. A database that is
 * newer than the app is refused without a single call to `executor`.
 */
UpgradeResult runSchemaUpgrade(int currentVersion, int latestVersion, UpgradeExecutor &executor);

} // namespace core
} // namespace berryreader

#endif
