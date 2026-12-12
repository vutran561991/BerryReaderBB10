#include "bookprocessor.h"

#include "bookmodelstore.h"
#include "bookrepository.h"
#include "booksourceresolver.h"
#include "core/bookmodel.h"
#include "core/importpolicy.h"
#include "core/textencoding.h"
#include "epubparser.h"
#include "importjob.h"
#include "mobiparser.h"
#include "txtparser.h"

using namespace berryreader::core;

namespace {

/** The parser for a stored format name, or null when the format has none. */
const BookParser *parserFor(const QString &format, const EpubParser &epub, const TxtParser &txt,
                            const MobiParser &mobi)
{
    if (format == "epub") {
        return &epub;
    }
    if (format == "txt") {
        return &txt;
    }
    if (format == "mobi" || format == "prc" || format == "azw3") {
        return &mobi;
    }
    return 0;
}

void failWith(BookProcessOutcome *outcome, ImportError error, const QString &detail)
{
    outcome->status = kImportFailed;
    outcome->error = error;
    outcome->detail = detail;
}

} // namespace

BookProcessor::BookProcessor(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

BookProcessOutcome BookProcessor::resetDetails(const QString &bookId, const QAtomicInt *cancel)
{
    BookProcessOutcome outcome;
    BookRepository books(m_connection);
    BookRecord book;
    bool found = false;
    QString error;
    if (!books.findById(bookId, &found, &book, &error)) {
        failWith(&outcome, kImportErrorDatabase, "book lookup: " + error);
        return outcome;
    }
    if (!found) {
        failWith(&outcome, kImportErrorNoSuchBook, "no such book: " + bookId);
        return outcome;
    }
    // Everything that can be refused is refused before anything is touched.
    const QString originalFile = BookSourceResolver(m_paths, m_connection).filePath(bookId);
    if (originalFile.isEmpty()) {
        failWith(&outcome, kImportErrorNoOriginal, "no available file for " + bookId);
        return outcome;
    }
    // Light parse only (metadata and cover): no content/ and no BBIF; the queue owns every build.
    const EpubParser epub(m_paths, true);
    const TxtParser txt(m_paths, kDefaultFallbackEncoding);
    const MobiParser mobi(m_paths, true);
    const BookParser *parser = parserFor(book.format, epub, txt, mobi);
    if (!parser) {
        failWith(&outcome, kImportErrorUnsupportedFormat, "no parser for format " + book.format);
        return outcome;
    }
    const BookParseOutcome parsed = parser->parse(originalFile, bookId, cancel);
    outcome.extractMs = parsed.extractMs;
    outcome.parseMs = parsed.parseMs;

    if (parsed.error == kParseOk) {
        if (BookModelStore(m_connection).saveResetMetadata(bookId, parsed.model, parsed.coverWritten,
                                                           &error)) {
            if (!parsed.coverWritten) {
                ImportJob::removeTree(m_paths.coverDirectory(bookId));  // a user or old cover is dropped
            }
            outcome.parsed = true;
            return outcome;
        }
        failWith(&outcome, kImportErrorDatabase, "store reset details: " + error);
        return outcome;
    }
    if (parsed.error == kParseErrorCancelled) {
        outcome.status = kImportCancelled;   // nothing was changed
        return outcome;
    }
    failWith(&outcome, importErrorForParse(parsed.error),
             QString("%1: %2").arg(parseErrorName(parsed.error)).arg(parsed.detail));
    return outcome;
}
