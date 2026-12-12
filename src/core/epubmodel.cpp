#include "epubpackage.h"

#include <map>

#include "zippolicy.h"

namespace berryreader {
namespace core {

namespace {

/** Warnings beyond this many are dropped: a hostile package must not grow the list. */
const std::size_t kMaxWarnings = 50;
const std::size_t kMaxLanguageChars = 35;

void warn(BookModel *model, const std::string &text)
{
    if (model->warnings.size() < kMaxWarnings) {
        model->warnings.push_back(text);
    }
}

bool isAvailable(const PackageInput &input, const std::string &path)
{
    return input.files == 0 || input.files->count(path) != 0;
}

void buildMetadata(const PackageInput &input, BookModel *model)
{
    const OpfPackage &opf = input.opf;
    BookMetadata &meta = model->metadata;

    for (std::size_t i = 0; i < opf.titles.size() && meta.title.empty(); ++i) {
        meta.title = cleanText(opf.titles[i], kMaxTitleBytes);
    }
    if (meta.title.empty()) {
        meta.title = titleFromFileName(input.fileName);
        warn(model, "no title in the package; the file name is used");
    }

    std::size_t authors = 0;
    for (std::size_t i = 0; i < opf.creators.size() && authors < kMaxAuthors; ++i) {
        const std::string name = cleanText(opf.creators[i], kMaxAuthorBytes);
        if (name.empty()) {
            continue;
        }
        if (!meta.author.empty()) {
            meta.author += ", ";
        }
        meta.author += name;
        ++authors;
    }
    if (meta.author.size() > kMaxAuthorBytes) {
        meta.author = cleanText(meta.author, kMaxAuthorBytes);
    }
    if (meta.author.empty()) {
        warn(model, "no author in the package");
    }

    for (std::size_t i = 0; i < opf.languages.size() && meta.language.empty(); ++i) {
        const std::string tag = cleanText(opf.languages[i], kMaxLanguageChars + 1);
        if (isValidLanguageTag(tag)) {
            meta.language = tag;
        }
    }
    if (meta.language.empty()) {
        warn(model, "no usable language in the package");
    }

    for (std::size_t i = 0; i < opf.identifiers.size() && meta.isbn.empty(); ++i) {
        meta.isbn = normalizeIsbn(opf.identifiers[i]);
    }
}

void buildSpine(const PackageInput &input, BookModel *model)
{
    const OpfPackage &opf = input.opf;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < opf.spineIdrefs.size() && model->spine.size() < kMaxSpineItems;
         ++i) {
        const OpfItem *item = findItemById(opf, opf.spineIdrefs[i]);
        if (item == 0) {
            warn(model, "spine item without a manifest entry skipped");
            continue;
        }
        if (!isDocumentItem(item->mediaType, item->href)) {
            warn(model, "spine item that is not an XHTML document skipped");
            continue;
        }
        SpineItem entry;
        if (!resolveHref(input.opfPath, item->href, &entry.href, 0)) {
            warn(model, "spine item with an unusable link skipped");
            continue;
        }
        if (!isAvailable(input, entry.href)) {
            warn(model, "spine item whose file is missing skipped");
            continue;
        }
        if (!seen.insert(entry.href).second) {
            continue; // the same chapter listed twice
        }
        model->spine.push_back(entry);
    }
}

void buildToc(const PackageInput &input, BookModel *model)
{
    int previousLevel = -1;
    for (std::size_t i = 0; i < input.toc.size() && model->toc.size() < kMaxTocEntries; ++i) {
        TocEntry entry;
        if (!resolveHref(input.tocPath, input.toc[i].href, &entry.href, &entry.fragment)) {
            warn(model, "table of contents entry with an unusable link skipped");
            continue;
        }
        if (!isAvailable(input, entry.href)) {
            warn(model, "table of contents entry whose file is missing skipped");
            continue;
        }
        entry.title = cleanText(input.toc[i].title, kMaxTocTitleBytes);
        if (entry.title.empty()) {
            const std::size_t slash = entry.href.rfind('/');
            entry.title = titleFromFileName(slash == std::string::npos
                                                ? entry.href : entry.href.substr(slash + 1));
        }
        // A level may go one deeper than the entry before it, never more.
        int level = input.toc[i].level;
        if (level < 0) {
            level = 0;
        }
        if (level > kMaxTocLevel) {
            level = kMaxTocLevel;
        }
        if (level > previousLevel + 1) {
            level = previousLevel + 1;
        }
        entry.level = level;
        previousLevel = level;
        model->toc.push_back(entry);
    }
    if (model->toc.empty()) {
        warn(model, "no table of contents");
    }

    // A chapter takes the title of the first entry that points at it.
    std::map<std::string, std::string> titles;
    for (std::size_t i = 0; i < model->toc.size(); ++i) {
        titles.insert(std::make_pair(model->toc[i].href, model->toc[i].title));
    }
    for (std::size_t i = 0; i < model->spine.size(); ++i) {
        const std::map<std::string, std::string>::const_iterator found =
            titles.find(model->spine[i].href);
        if (found != titles.end()) {
            model->spine[i].title = found->second;
        }
    }
}

void buildCover(const PackageInput &input, BookModel *model)
{
    const OpfPackage &opf = input.opf;
    const OpfItem *candidate = 0;
    for (std::size_t i = 0; i < opf.manifest.size() && candidate == 0; ++i) {
        if (hasToken(opf.manifest[i].properties, "cover-image")) {
            candidate = &opf.manifest[i];
        }
    }
    if (candidate == 0) {
        candidate = findItemById(opf, opf.coverMetaId);
    }
    if (candidate == 0) {
        warn(model, "no cover declared");
        return;
    }
    const std::string type = coverMediaType(candidate->mediaType, candidate->href);
    std::string path;
    if (type.empty() || !resolveHref(input.opfPath, candidate->href, &path, 0) ||
        !isAvailable(input, path)) {
        warn(model, "the declared cover is not a usable image");
        return;
    }
    model->cover.href = path;
    model->cover.mediaType = type;
}

} // namespace

ParseError buildBookModel(const PackageInput &input, BookModel *model)
{
    *model = BookModel();
    buildMetadata(input, model);
    buildSpine(input, model);
    if (model->spine.empty()) {
        warn(model, "no readable chapter in the reading order");
        return kParseErrorNoContent;
    }
    buildToc(input, model);
    buildCover(input, model);
    return kParseOk;
}

} // namespace core
} // namespace berryreader
