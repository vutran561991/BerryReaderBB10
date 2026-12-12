#ifndef BERRYREADER_PLATFORM_TXTPARSER_H
#define BERRYREADER_PLATFORM_TXTPARSER_H

#include "bookparser.h"
#include "core/textencoding.h"
#include "storagepaths.h"

/**
 * Plain text parser. For one stored `.txt` book it:
 *  1. reads the file once, streaming in 64 KB chunks, to detect the encoding
 *     (core::EncodingDetector: byte order mark, else valid UTF-8, else the fallback encoding;
 *     a file with NUL bytes that is not UTF-16 is refused as not text);
 *  2. fills the BookModel: the title is made from the file name, there is no author, language,
 *     cover or table of contents. The chapters are not produced here: the queue builds them
 *     into a BBIF generation, which also reports a file without text.
 * The file is untrusted and only read; it is never held in memory as a whole.
 *
 * A failure gives a ParseError with a stable name: `invalid_book` (binary or UTF-32 file,
 * unreadable file), `too_large` (over core::kMaxTxtFileBytes), `unpack_failed` (not a valid book
 * id), `cancelled`.
 *
 * Blocking file work: refuses to run on the UI thread.
 */
class TxtParser : public BookParser
{
public:
    /**
     * @param paths    the storage layout
     * @param fallback single-byte encoding for a file that is not valid UTF-8 and has no byte
     *                 order mark. There is no picker for the user's choice yet; callers
     *                 use the default (core::kDefaultFallbackEncoding, Windows-1252 [GUESS]).
     */
    explicit TxtParser(const StoragePaths &paths,
                       berryreader::core::TextEncoding fallback =
                           berryreader::core::kDefaultFallbackEncoding);

    BookParseOutcome parse(const QString &bookFile, const QString &bookId,
                           const QAtomicInt *cancel) const;

private:
    StoragePaths m_paths;
    berryreader::core::TextEncoding m_fallback;
};

#endif
