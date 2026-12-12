#include "doctest.h"

#include <string>
#include <vector>

#include "core/schemaupgrade.h"

using namespace berryreader::core;

namespace {

/** Records every call; can be told to fail at a given step and call. */
class FakeExecutor : public UpgradeExecutor
{
public:
    FakeExecutor() : failStep(-1), failOn("") , inTransaction(false), committedVersion(0) {}

    bool begin(std::string *error)
    {
        if (failOn == "begin" && stepNow() == failStep) {
            *error = "begin refused";
            return false;
        }
        calls.push_back("begin");
        inTransaction = true;
        return true;
    }
    bool applyStep(int toVersion, std::string *error)
    {
        current = toVersion;
        calls.push_back("apply");
        if (failOn == "apply" && toVersion == failStep) {
            *error = "bad sql";
            return false;
        }
        return true;
    }
    bool setVersion(int version, std::string *error)
    {
        calls.push_back("version");
        if (failOn == "version" && version == failStep) {
            *error = "no pragma";
            return false;
        }
        pendingVersion = version;
        return true;
    }
    bool commit(std::string *error)
    {
        calls.push_back("commit");
        if (failOn == "commit" && pendingVersion == failStep) {
            *error = "disk full";
            return false;
        }
        committedVersion = pendingVersion;
        inTransaction = false;
        return true;
    }
    void rollback()
    {
        calls.push_back("rollback");
        inTransaction = false;
    }

    int failStep;
    std::string failOn;
    bool inTransaction;
    int committedVersion;
    int current = 0;
    int pendingVersion = 0;
    std::vector<std::string> calls;

private:
    int stepNow() const { return committedVersion + 1; }
};

} // namespace

TEST_CASE("planSchemaUpgrade lists the steps after the current version in order")
{
    std::vector<int> steps;
    CHECK(planSchemaUpgrade(0, 3, &steps) == kUpgradeApplied);
    REQUIRE(steps.size() == 3);
    CHECK(steps[0] == 1);
    CHECK(steps[1] == 2);
    CHECK(steps[2] == 3);

    CHECK(planSchemaUpgrade(2, 3, &steps) == kUpgradeApplied);
    REQUIRE(steps.size() == 1);
    CHECK(steps[0] == 3);
}

TEST_CASE("planSchemaUpgrade reports up to date, too new and invalid versions")
{
    std::vector<int> steps(5, 9);
    CHECK(planSchemaUpgrade(3, 3, &steps) == kUpgradeUpToDate);
    CHECK(steps.empty());
    CHECK(planSchemaUpgrade(0, 0, &steps) == kUpgradeUpToDate);
    CHECK(planSchemaUpgrade(4, 3, &steps) == kUpgradeDatabaseTooNew);
    CHECK(steps.empty());
    CHECK(planSchemaUpgrade(-1, 3, &steps) == kUpgradeInvalidRequest);
    CHECK(planSchemaUpgrade(0, -1, &steps) == kUpgradeInvalidRequest);
}

TEST_CASE("a fresh database runs every step, one transaction each")
{
    FakeExecutor ex;
    const UpgradeResult r = runSchemaUpgrade(0, 2, ex);
    CHECK(r.status == kUpgradeApplied);
    CHECK(r.version == 2);
    CHECK(r.stepsApplied == 2);
    CHECK(r.error.empty());
    CHECK(ex.committedVersion == 2);
    const char *expected[] = { "begin", "apply", "version", "commit",
                               "begin", "apply", "version", "commit" };
    REQUIRE(ex.calls.size() == 8);
    for (int i = 0; i < 8; ++i) {
        CHECK(ex.calls[i] == expected[i]);
    }
}

TEST_CASE("an upgrade from an older version runs only the missing steps")
{
    FakeExecutor ex;
    ex.committedVersion = 1;
    const UpgradeResult r = runSchemaUpgrade(1, 2, ex);
    CHECK(r.status == kUpgradeApplied);
    CHECK(r.version == 2);
    CHECK(r.stepsApplied == 1);
    CHECK(ex.current == 2);
}

TEST_CASE("an up to date database is not touched")
{
    FakeExecutor ex;
    const UpgradeResult r = runSchemaUpgrade(2, 2, ex);
    CHECK(r.status == kUpgradeUpToDate);
    CHECK(r.version == 2);
    CHECK(r.stepsApplied == 0);
    CHECK(ex.calls.empty());
}

TEST_CASE("a database newer than the app is refused without any call")
{
    FakeExecutor ex;
    const UpgradeResult r = runSchemaUpgrade(5, 2, ex);
    CHECK(r.status == kUpgradeDatabaseTooNew);
    CHECK(r.version == 5);
    CHECK(r.stepsApplied == 0);
    CHECK(r.error.find("newer") != std::string::npos);
    CHECK(ex.calls.empty());
}

TEST_CASE("an invalid request is rejected without any call")
{
    FakeExecutor ex;
    const UpgradeResult r = runSchemaUpgrade(-3, 2, ex);
    CHECK(r.status == kUpgradeInvalidRequest);
    CHECK(!r.error.empty());
    CHECK(ex.calls.empty());
}

TEST_CASE("a failing step is rolled back, stops the upgrade and keeps earlier steps")
{
    const char *where[] = { "apply", "version", "commit" };
    for (int w = 0; w < 3; ++w) {
        FakeExecutor ex;
        ex.failStep = 2;
        ex.failOn = where[w];
        const UpgradeResult r = runSchemaUpgrade(0, 3, ex);
        CHECK(r.status == kUpgradeStepFailed);
        CHECK(r.version == 1);          // step 1 stays applied
        CHECK(r.stepsApplied == 1);
        CHECK(ex.committedVersion == 1); // step 2 never committed, step 3 never ran
        CHECK(!ex.inTransaction);
        CHECK(ex.calls.back() == "rollback");
        CHECK(r.error.find("step 2") != std::string::npos);
    }
}

TEST_CASE("a transaction that cannot begin stops the upgrade without a rollback")
{
    FakeExecutor ex;
    ex.failStep = 1;
    ex.failOn = "begin";
    const UpgradeResult r = runSchemaUpgrade(0, 2, ex);
    CHECK(r.status == kUpgradeStepFailed);
    CHECK(r.version == 0);
    CHECK(r.stepsApplied == 0);
    CHECK(ex.calls.empty());
    CHECK(r.error.find("begin refused") != std::string::npos);
}

TEST_CASE("Schema v1 to v2 upgrade applies step 2 only and rolls back cleanly on failure")
{
    FakeExecutor okEx;
    okEx.committedVersion = 1;
    const UpgradeResult ok = runSchemaUpgrade(1, 2, okEx);
    CHECK(ok.status == kUpgradeApplied);
    CHECK(ok.version == 2);
    CHECK(ok.stepsApplied == 1);
    CHECK(okEx.committedVersion == 2);
    REQUIRE(okEx.calls.size() == 4);
    CHECK(okEx.calls[0] == "begin");
    CHECK(okEx.calls[1] == "apply");
    CHECK(okEx.calls[2] == "version");
    CHECK(okEx.calls[3] == "commit");

    FakeExecutor failEx;
    failEx.committedVersion = 1;
    failEx.failStep = 2;
    failEx.failOn = "apply";
    const UpgradeResult failed = runSchemaUpgrade(1, 2, failEx);
    CHECK(failed.status == kUpgradeStepFailed);
    CHECK(failed.version == 1);
    CHECK(failed.stepsApplied == 0);
    CHECK(failEx.committedVersion == 1);
    CHECK(!failEx.inTransaction);
    CHECK(failEx.calls.back() == "rollback");
}
