#ifndef BERRYREADER_PLATFORM_BOOKEXTRACTOR_H
#define BERRYREADER_PLATFORM_BOOKEXTRACTOR_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "core/zippolicy.h"
#include "storagepaths.h"

class IBbifProgressSink;

/** What BookExtractor::extractEpub did. */
struct BookExtractOutcome {
    BookExtractOutcome()
        : error(berryreader::core::kZipOk)
        , files(0)
        , bytes(0)
        , extractMs(-1)
    {
    }

    berryreader::core::ZipError error;
    QString directory;  ///< The extracted tree (kZipOk only); empty otherwise.
    QString detail;     ///< English technical detail for the log (never shown as is).
    int files;
    qint64 bytes;       ///< Bytes written.
    qint64 extractMs;   ///< Scan, DRM check and extraction; -1 when it did not start.
};

/**
 * Safe EPUB extraction for one book, the component the EPUB
 * parser calls on its worker thread:
 *  - opens the archive with the vendored minizip, read-only;
 *  - refuses it before writing anything when a header breaks core::ZipScan (5,000 entries,
 *    200 MB total, 20 MB per entry, ratio 100:1, unsafe names, symlinks, duplicates) or
 *    when META-INF/encryption.xml lists more than font obfuscation (DRM);
 *  - streams each entry in 64 KB chunks into StoragePaths::extractDirectory(bookId), with
 *    the limits enforced again on the bytes actually written, and the cancel flag checked
 *    between chunks;
 *  - on any failure or cancel removes the whole output folder, so nothing partial stays.
 *
 * The output is staging under tmp/ (cleaned at the next start). It never writes outside
 * that folder: entry names are checked by core::checkEntryName and every resolved path is
 * checked again to be inside it. Refuses to run on the UI thread (kZipErrorThread).
 */
class BookExtractor
{
public:
    explicit BookExtractor(const StoragePaths &paths);

    /**
     * Extracts the EPUB at `archivePath` for the book `bookId` (a UUID text).
     * @param cancel non-zero requests a stop; read between chunks (may be null)
     * @param yieldSink optional pause-in-place hook: a paused sink blocks the extraction
     *                  between entries and chunks, keeping the partial output; a stop from the sink
     *                  is a cancel (may be null)
     */
    BookExtractOutcome extractEpub(const QString &archivePath, const QString &bookId,
                                   const QAtomicInt *cancel,
                                   IBbifProgressSink *yieldSink = 0) const;

private:
    StoragePaths m_paths;
};

#endif
