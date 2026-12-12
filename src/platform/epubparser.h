#ifndef BERRYREADER_PLATFORM_EPUBPARSER_H
#define BERRYREADER_PLATFORM_EPUBPARSER_H

#include <string>

#include "bookparser.h"
#include "storagepaths.h"

/**
 * EPUB 2 and EPUB 3 parser. For one stored book it:
 *  1. unpacks the archive with the safe ZIP layer (BookExtractor) into tmp/extract-<id>/;
 *  2. reads META-INF/container.xml, the OPF, and the table of contents (the EPUB 3 nav
 *     document, else the EPUB 2 NCX) with QXmlStreamReader (epubxml.*);
 *  3. builds the BookModel (core::buildBookModel: metadata, reading order, table of
 *     contents, cover reference; missing fields degrade, see there);
 *  4. writes covers/<id>/cover.jpg and thumb.jpg when the book declares a usable cover (CoverWriter),
 *     unless the parser was told to leave covers alone (a rebuild of a book whose cover the user
 *     chose or fetched).
 * The unpacked folder is always removed before it returns. A book that is not valid, has DRM,
 * or has no chapter that can be sanitised fails with a ParseError; a missing or unusable cover
 * never fails the book.
 *
 * It reads only files inside its own staging folder and never follows a link outside the
 * archive (core::resolveHref). Refuses to run on the UI thread.
 */
class EpubParser : public BookParser
{
public:
    /**
     * @param writeCover false leaves covers/<id>/ untouched (the model still names the cover, and
     *                   `coverWritten` stays false); used by a rebuild that must keep a user cover
     */
    explicit EpubParser(const StoragePaths &paths, bool writeCover = true);

    BookParseOutcome parse(const QString &bookFile, const QString &bookId,
                           const QAtomicInt *cancel) const;

    /**
     * Steps 2 (from the OPF on) to 4 on a tree that is already unpacked, for a format that is
     * turned into an EPUB-like tree first (MobiParser), so it gets the same model and the
     * same cover handling. `root` is not removed here.
     * @param root     the unpacked tree (tmp/extract-<bookId>)
     * @param opfPath  path of the package document inside `root` ('/'-separated, no "..")
     * @param bookFile the stored original; its file name is the last resort for the title
     * @param outcome  receives the model or the error
     */
    void parsePackage(const QString &root, const std::string &opfPath, const QString &bookFile,
                      const QString &bookId, const QAtomicInt *cancel,
                      BookParseOutcome *outcome) const;

private:
    /** Step 2 (container.xml), then parsePackage, on the unpacked tree at `root`. */
    void parseTree(const QString &root, const QString &bookFile, const QString &bookId,
                   const QAtomicInt *cancel, BookParseOutcome *outcome) const;

    StoragePaths m_paths;
    bool m_writeCover;
};

#endif
