#include "generationcommit.h"

namespace berryreader {
namespace core {

GenerationCommitResult commitGeneration(IGenerationCommit *hooks)
{
    if (hooks->cancelled()) {
        hooks->discardNew();
        return kGenerationCancelled;
    }
    if (!hooks->validateNew()) {
        hooks->discardNew();
        return kGenerationInvalid;
    }
    // Validation of a large book takes time: a cancel that arrived meanwhile still wins.
    if (hooks->cancelled()) {
        hooks->discardNew();
        return kGenerationCancelled;
    }
    if (!hooks->activate()) {
        hooks->discardNew();
        return kGenerationActivateFailed;
    }
    hooks->pruneOthers();
    return kGenerationCommitted;
}

} // namespace core
} // namespace berryreader
