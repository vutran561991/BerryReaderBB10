#include "deleteplan.h"

namespace berryreader {
namespace core {

DeletePlan planBookDelete(DeleteFlow flow, bool bookIsOpen, bool jobIsRunning, bool fileAvailable)
{
    DeletePlan plan;
    if (bookIsOpen) {
        return plan;   // kDeleteRefusedOpen, no steps
    }
    plan.verdict = kDeleteGo;
    if (jobIsRunning) {
        plan.steps.push_back(kStepStopJob);
    }
    plan.steps.push_back(kStepRemoveRow);
    plan.steps.push_back(kStepRemoveDerived);
    if (flow == kDeleteWithFile && fileAvailable) {
        plan.steps.push_back(kStepRemoveUserFile);
    }
    return plan;
}

bool mayRemoveFolder(const std::vector<std::string> &bookIds, const std::string &openBookId)
{
    if (openBookId.empty()) {
        return true;
    }
    for (std::size_t i = 0; i < bookIds.size(); ++i) {
        if (bookIds[i] == openBookId) {
            return false;
        }
    }
    return true;
}

} // namespace core
} // namespace berryreader
