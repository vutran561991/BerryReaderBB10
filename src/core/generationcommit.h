#ifndef BERRYREADER_CORE_GENERATIONCOMMIT_H
#define BERRYREADER_CORE_GENERATIONCOMMIT_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The commit protocol of a newly built BBIF generation: a staged
// generation becomes the active one only after it has been validated, and the older generations are
// removed only after the switch is stored. Every earlier exit leaves the book exactly as it was, so
// the generation that was active keeps opening.

namespace berryreader {
namespace core {

/** The effects of one commit, supplied by the platform layer (files, SQLite) or by a test. */
class IGenerationCommit
{
public:
    virtual ~IGenerationCommit() {}

    /** True when the preparation task was cancelled (checked before every step that commits). */
    virtual bool cancelled() = 0;
    /** True when the new generation opens and passes the full integrity check. */
    virtual bool validateNew() = 0;
    /** Stores the new generation as the active one (the only step that changes what opens). */
    virtual bool activate() = 0;
    /** Removes the new generation again (it never became active). */
    virtual void discardNew() = 0;
    /** Removes every generation except the one that just became active. */
    virtual void pruneOthers() = 0;
};

/** How commitGeneration() ended. */
enum GenerationCommitResult {
    kGenerationCommitted = 0,    ///< The new generation is active; the others are removed.
    kGenerationCancelled,        ///< Cancelled before the switch: the new one was discarded.
    kGenerationInvalid,          ///< The new one failed validation: discarded, the old one stays.
    kGenerationActivateFailed    ///< The switch could not be stored: discarded, the old one stays.
};

/**
 * Runs the protocol: cancel check, validation, cancel check, activation, pruning. The old
 * generations are touched by pruneOthers() only, which runs only after activate() succeeded.
 */
GenerationCommitResult commitGeneration(IGenerationCommit *hooks);

} // namespace core
} // namespace berryreader

#endif
