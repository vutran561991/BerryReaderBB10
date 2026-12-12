#ifndef BERRYREADER_CORE_METADATAMERGE_H
#define BERRYREADER_CORE_METADATAMERGE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

#include "metadatapolicy.h"

namespace berryreader {
namespace core {

/**
 * One row of the "current vs proposed" preview of an Open Library candidate.
 * Both values are in the form they would be stored in.
 */
struct FieldProposal {
    FieldProposal() : locked(false), available(false), differs(false), suggested(false) {}

    std::string current;    ///< The stored value, cleaned (cleanStoredFields).
    std::string proposed;   ///< The candidate's value after the edit rules; empty when not available.
    bool locked;            ///< The user edited this field by hand (metadata_locked_fields).
    bool available;         ///< The candidate has a value for it that passes the edit rules.
    bool differs;           ///< available and proposed != current.
    /**
     * Pre-selected in the preview: available, differs and not locked. A locked field is never
     * pre-selected; it changes only when the user picks it.
     */
    bool suggested;
};

/** Bit of a field in a choice mask (1 << field). */
unsigned fieldBit(MetadataField field);

/**
 * The preview rows for a candidate, one per MetadataField (`out` has kMetadataFieldCount rows).
 * A candidate value is run through cleanEditedField; a value it refuses (an empty title, a
 * bad ISBN or language) is not available, so it can never be chosen.
 */
void proposeFields(const EditableFields &stored, const std::string &lockedFields,
                   const EditableFields &candidate, FieldProposal *out);

/**
 * The values to store when the user confirms the fields in `chosenMask` (fieldBit). Every field
 * starts as the stored value in clean form (cleanStoredFields) and is not validated again, so an
 * odd stored value the user did not choose never blocks the change. Each chosen field takes the
 * candidate's value through cleanEditedField (the same rules as a typed edit); the first refusal
 * is returned and `merged` is not set. Fields outside the mask never change.
 */
BookEditResult mergeChosenFields(const EditableFields &stored, const EditableFields &candidate,
                                 unsigned chosenMask, EditableFields *merged);

} // namespace core
} // namespace berryreader

#endif
