#include "doctest.h"

#include "core/deleteplan.h"

using namespace berryreader::core;

namespace {

bool has(const DeletePlan &plan, DeleteStep step)
{
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        if (plan.steps[i] == step) {
            return true;
        }
    }
    return false;
}

int indexOf(const DeletePlan &plan, DeleteStep step)
{
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        if (plan.steps[i] == step) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace

TEST_CASE("an open book is never deleted")
{
    const DeleteFlow flows[] = { kDeleteKeepFile, kDeleteWithFile, kDeleteMissingFile };
    for (int i = 0; i < 3; ++i) {
        const DeletePlan plan = planBookDelete(flows[i], true, false, true);
        CHECK(plan.verdict == kDeleteRefusedOpen);
        CHECK(plan.steps.empty());
    }
}

TEST_CASE("the row goes before the derived data and the user file goes last")
{
    const DeletePlan plan = planBookDelete(kDeleteWithFile, false, true, true);
    REQUIRE(plan.verdict == kDeleteGo);
    CHECK(indexOf(plan, kStepStopJob) == 0);
    CHECK(indexOf(plan, kStepRemoveRow) < indexOf(plan, kStepRemoveDerived));
    CHECK(indexOf(plan, kStepRemoveDerived) < indexOf(plan, kStepRemoveUserFile));
    CHECK(plan.steps.size() == 4);
}

TEST_CASE("the job is stopped only when one is running")
{
    CHECK_FALSE(has(planBookDelete(kDeleteKeepFile, false, false, true), kStepStopJob));
    CHECK(has(planBookDelete(kDeleteKeepFile, false, true, true), kStepStopJob));
}

TEST_CASE("the user's file is deleted only in the confirmed flow and only when present")
{
    CHECK(has(planBookDelete(kDeleteWithFile, false, false, true), kStepRemoveUserFile));
    CHECK_FALSE(has(planBookDelete(kDeleteWithFile, false, false, false), kStepRemoveUserFile));
    CHECK_FALSE(has(planBookDelete(kDeleteKeepFile, false, false, true), kStepRemoveUserFile));
    CHECK_FALSE(has(planBookDelete(kDeleteMissingFile, false, false, true), kStepRemoveUserFile));
    CHECK_FALSE(has(planBookDelete(kDeleteMissingFile, false, false, false), kStepRemoveUserFile));
}

TEST_CASE("every flow removes the row and the derived data")
{
    const DeleteFlow flows[] = { kDeleteKeepFile, kDeleteWithFile, kDeleteMissingFile };
    for (int i = 0; i < 3; ++i) {
        const DeletePlan plan = planBookDelete(flows[i], false, false, false);
        CHECK(plan.verdict == kDeleteGo);
        CHECK(has(plan, kStepRemoveRow));
        CHECK(has(plan, kStepRemoveDerived));
    }
}

TEST_CASE("a folder is not removed while one of its books is open")
{
    std::vector<std::string> ids;
    ids.push_back("a");
    ids.push_back("b");
    CHECK(mayRemoveFolder(ids, ""));
    CHECK(mayRemoveFolder(ids, "c"));
    CHECK_FALSE(mayRemoveFolder(ids, "b"));
    CHECK(mayRemoveFolder(std::vector<std::string>(), "b"));
}
