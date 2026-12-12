#include "metadatamerge.h"

#include "rebuildpolicy.h"

namespace berryreader {
namespace core {

unsigned fieldBit(MetadataField field)
{
    return 1u << static_cast<unsigned>(field);
}

void proposeFields(const EditableFields &stored, const std::string &lockedFields,
                   const EditableFields &candidate, FieldProposal *out)
{
    const EditableFields current = cleanStoredFields(stored);
    for (int i = 0; i < kMetadataFieldCount; ++i) {
        const MetadataField field = static_cast<MetadataField>(i);
        FieldProposal row;
        row.current = fieldValue(current, field);
        row.locked = isMetadataFieldLocked(lockedFields, metadataFieldName(field));
        std::string clean;
        // An empty candidate value is "no proposal", never "clear the field".
        if (!fieldValue(candidate, field).empty() &&
            cleanEditedField(field, fieldValue(candidate, field), &clean) == kEditOk &&
            !clean.empty()) {
            row.available = true;
            row.proposed = clean;
            row.differs = clean != row.current;
        }
        row.suggested = row.available && row.differs && !row.locked;
        out[i] = row;
    }
}

BookEditResult mergeChosenFields(const EditableFields &stored, const EditableFields &candidate,
                                 unsigned chosenMask, EditableFields *merged)
{
    EditableFields out = cleanStoredFields(stored);
    for (int i = 0; i < kMetadataFieldCount; ++i) {
        const MetadataField field = static_cast<MetadataField>(i);
        if ((chosenMask & fieldBit(field)) == 0) {
            continue;
        }
        std::string clean;
        const BookEditResult result = cleanEditedField(field, fieldValue(candidate, field), &clean);
        if (result != kEditOk) {
            return result;
        }
        if (clean.empty()) {
            continue;   // nothing proposed for it: the stored value stays
        }
        setFieldValue(&out, field, clean);
    }
    *merged = out;
    return kEditOk;
}

} // namespace core
} // namespace berryreader
