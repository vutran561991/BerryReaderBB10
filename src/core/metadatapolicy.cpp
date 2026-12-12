#include "metadatapolicy.h"

#include "epubpackage.h"
#include "rebuildpolicy.h"
#include "zippolicy.h"

namespace berryreader {
namespace core {

namespace {

/** A language tag is at most 35 characters (isValidLanguageTag); one more is read so a longer text is refused. */
const std::size_t kMaxLanguageInput = 36;

std::string addIfChanged(const std::string &locked, const char *name, bool changed)
{
    if (!changed || isMetadataFieldLocked(locked, name)) {
        return locked;
    }
    return locked.empty() ? std::string(name) : locked + "," + name;
}

} // namespace

const char *bookEditResultName(BookEditResult result)
{
    switch (result) {
    case kEditOk:
        return "ok";
    case kEditNoSuchBook:
        return "no_such_book";
    case kEditBookBusy:
        return "book_busy";
    case kEditBadTitle:
        return "bad_title";
    case kEditBadIsbn:
        return "bad_isbn";
    case kEditBadLanguage:
        return "bad_language";
    case kEditBadImage:
        return "bad_image";
    case kEditDatabase:
        return "database";
    case kEditFiles:
        return "files";
    }
    return "unknown";
}

const char *metadataFieldName(MetadataField field)
{
    switch (field) {
    case kMetadataTitle:
        return kFieldTitle;
    case kMetadataAuthor:
        return kFieldAuthor;
    case kMetadataIsbn:
        return kFieldIsbn;
    case kMetadataLanguage:
        return kFieldLanguage;
    case kMetadataFieldCount:
        break;
    }
    return "";
}

const std::string &fieldValue(const EditableFields &fields, MetadataField field)
{
    switch (field) {
    case kMetadataAuthor:
        return fields.author;
    case kMetadataIsbn:
        return fields.isbn;
    case kMetadataLanguage:
        return fields.language;
    default:
        return fields.title;
    }
}

void setFieldValue(EditableFields *fields, MetadataField field, const std::string &value)
{
    switch (field) {
    case kMetadataAuthor:
        fields->author = value;
        break;
    case kMetadataIsbn:
        fields->isbn = value;
        break;
    case kMetadataLanguage:
        fields->language = value;
        break;
    default:
        fields->title = value;
        break;
    }
}

BookEditResult cleanEditedField(MetadataField field, const std::string &raw, std::string *clean)
{
    std::string out;
    switch (field) {
    case kMetadataAuthor:
        out = cleanText(raw, kMaxAuthorBytes);
        break;
    case kMetadataIsbn: {
        const std::string isbnText = cleanText(raw, 100);
        if (!isbnText.empty()) {
            out = normalizeIsbn(isbnText);
            if (out.empty()) {
                return kEditBadIsbn;
            }
        }
        break;
    }
    case kMetadataLanguage: {
        const std::string languageText = cleanText(raw, kMaxLanguageInput);
        if (!languageText.empty() && !isValidLanguageTag(languageText)) {
            return kEditBadLanguage;
        }
        out = languageText;
        break;
    }
    default:
        out = cleanText(raw, kMaxTitleBytes);
        if (out.empty()) {
            return kEditBadTitle;
        }
        break;
    }
    *clean = out;
    return kEditOk;
}

BookEditResult cleanEditedFields(const EditableFields &raw, EditableFields *clean)
{
    EditableFields out;
    for (int i = 0; i < kMetadataFieldCount; ++i) {
        const MetadataField field = static_cast<MetadataField>(i);
        std::string value;
        const BookEditResult result = cleanEditedField(field, fieldValue(raw, field), &value);
        if (result != kEditOk) {
            return result;
        }
        setFieldValue(&out, field, value);
    }
    *clean = out;
    return kEditOk;
}

EditableFields cleanStoredFields(const EditableFields &stored)
{
    // The same steps as cleanEditedFields, without the refusals.
    EditableFields out;
    out.title = cleanText(stored.title, kMaxTitleBytes);
    out.author = cleanText(stored.author, kMaxAuthorBytes);
    const std::string isbnText = cleanText(stored.isbn, 100);
    const std::string isbn = isbnText.empty() ? std::string() : normalizeIsbn(isbnText);
    out.isbn = isbn.empty() ? isbnText : isbn;
    out.language = cleanText(stored.language, kMaxLanguageInput);
    return out;
}

std::string lockEditedFields(const std::string &currentLocked, const EditableFields &before,
                             const EditableFields &after)
{
    std::string locked = currentLocked;
    locked = addIfChanged(locked, kFieldTitle, before.title != after.title);
    locked = addIfChanged(locked, kFieldAuthor, before.author != after.author);
    locked = addIfChanged(locked, kFieldIsbn, before.isbn != after.isbn);
    locked = addIfChanged(locked, kFieldLanguage, before.language != after.language);
    return locked;
}

bool hasEditedChanges(const EditableFields &before, const EditableFields &after)
{
    return before.title != after.title || before.author != after.author ||
           before.isbn != after.isbn || before.language != after.language;
}

bool hasLockedFields(const std::string &lockedFields)
{
    return isMetadataFieldLocked(lockedFields, kFieldTitle) ||
           isMetadataFieldLocked(lockedFields, kFieldAuthor) ||
           isMetadataFieldLocked(lockedFields, kFieldIsbn) ||
           isMetadataFieldLocked(lockedFields, kFieldLanguage);
}

bool isBookEditable(BookState)
{
    // Details and cover may be edited in every state. The queue's
    // activation writes only content columns, so an edit made while the book is QUEUED or PROCESSING
    // survives the commit.
    return true;
}

bool isAcceptableCoverFormat(const std::string &format)
{
    const std::string name = foldAsciiCase(format);
    return name == "jpeg" || name == "png" || name == "gif";
}

bool isAcceptableCoverFileSize(long long bytes)
{
    return bytes > 0 && bytes <= kMaxUserCoverFileBytes;
}

} // namespace core
} // namespace berryreader
