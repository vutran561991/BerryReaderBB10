#ifndef BERRYREADER_PLATFORM_MOBIPARSER_H
#define BERRYREADER_PLATFORM_MOBIPARSER_H

#include "bookparser.h"
#include "storagepaths.h"

/**
 * MOBI, AZW3 and PRC parser. For one stored book it:
 *  1. unpacks it with libmobi (core::unpackMobi) into tmp/extract-<id>/: size cap, Palm header
 *     and DRM checks first, then the rebuilt HTML parts, stylesheets, images, OPF and NCX of a
 *     MOBI 6 or KF8 book, or the decoded text of a PalmDOC book;
 *  2. MOBI 6 and KF8: reads that tree like an unpacked EPUB (EpubParser::parsePackage), so the
 *     BookModel (EXTH metadata through the OPF, reading order, NCX table of contents, cover from
 *     the EXTH cover offset) and the cover files come out exactly as for an EPUB;
 *  3. PalmDOC: hands the text to TxtParser (encoding detection) and
 *     takes the title from the Palm database name.
 * The extraction folder is always removed before it returns. The original is only read.
 *
 * Refused with a stable ParseError: `drm` (encrypted text, including libmobi's
 * MOBI_FILE_ENCRYPTED), `invalid_book` (a Palm database that is not a book, a damaged file,
 * Print Replica), `too_large` (over core::kMaxMobiFileBytes, core::kMaxMobiTextBytes or
 * core::kMaxMobiFiles), `unpack_failed`, `cancelled`, and `ui_thread`: libmobi parses untrusted
 * data, so it never runs on the UI thread.
 */
class MobiParser : public BookParser
{
public:
    /**
     * @param writeCover false leaves covers/<id>/ untouched (see EpubParser); used by a rebuild
     *                   that must keep a user cover
     */
    explicit MobiParser(const StoragePaths &paths, bool writeCover = true);

    BookParseOutcome parse(const QString &bookFile, const QString &bookId,
                           const QAtomicInt *cancel) const;

private:
    StoragePaths m_paths;
    bool m_writeCover;
};

#endif
