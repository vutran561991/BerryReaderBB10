#ifndef BERRYREADER_PLATFORM_BBIFAUDIT_H
#define BERRYREADER_PLATFORM_BBIFAUDIT_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "core/bbifvalidate.h"
#include "storagepaths.h"

/** How much of a generation the audit checks. */
enum BbifAuditMode {
    /**
     * Cheap checks for the open path and the startup reconcile: the folder walk (names, types,
     * caps, no symlink), the SHA-256 of the four small files against the stored digests, the
     * structural open of the generation (headers, styles CRC, counts) and the resources against
     * the manifest (file set and image headers). Does not read content.bin.
     */
    kBbifAuditQuick,
    /** Quick plus the CRC of every index record and every content chunk (activation time). */
    kBbifAuditFull
};

/** What BbifFolderAudit::audit found. */
struct BbifAuditResult {
    BbifAuditResult()
        : error(berryreader::core::kBbifOk), totalBytes(0), ms(0)
    {
    }

    bool ok() const { return error == berryreader::core::kBbifOk; }

    berryreader::core::BbifError error;   ///< kBbifOk when the generation can be trusted.
    QString which;                        ///< The file implicated, when known ("manifest", "index", ...).
    QString detail;                       ///< Short English detail for the log; never book text.
    berryreader::core::BbifDigests digests;   ///< The SHA-256 values just computed (empty if not reached).
    unsigned long long totalBytes;        ///< Sum of the file sizes seen by the walk.
    qint64 ms;                            ///< Time spent, for the log.
};

/**
 * Validates one BBIF generation folder as UNTRUSTED data. The folder
 * lives in shared storage, where other apps and a PC can write, so nothing in it is believed.
 *
 *  1. Location: the book id and generation id are valid and the folder is below StoragePaths::bbifRoot().
 *  2. Walk with lstat, never following a link: no symlink in BBIF/, BBIF/<id>/, the generation
 *     folder or any entry; only the expected names plus resources/; size caps per file and in total
 *     and a file count cap (core::BbifFolderValidator). A folder with more entries than any valid
 *     generation can hold is refused without listing the rest.
 *  3. Digests: SHA-256 of manifest.json, content.idx, styles.bin and toc.json against the values in
 *     the private database (a missing stored digest never passes).
 *  4. Structure: BbifStore::open (manifest and toc parse, headers, styles CRC, counts agree).
 *  5. Resources: the files in resources/ equal the manifest's list and each image header agrees with
 *     the manifest (type and size) and stays under the pixel cap.
 *  6. Full mode only: every index record CRC and chunk CRC of content.bin.
 *
 * content.bin is not hashed (it is large): the chain of trust is digest, index, chunk CRC32, chunk.
 * CRC32 does not stop an attacker who can write the folder; the residual risk is accepted because
 * the book text is untrusted input anyway. A file replaced between the lstat and the
 * read is a race this class does not close; it is caught by the later digest or CRC check or by the
 * bounded decoders.
 *
 * Blocking file work: never on the UI thread. No database access (the caller passes the digests).
 */
class BbifFolderAudit
{
public:
    explicit BbifFolderAudit(const StoragePaths &paths);

    /**
     * @param stored  the digests kept in the private DB for this generation
     * @param cancel  optional flag read between steps; a set flag ends the audit as
     *                kBbifUnreadable with detail "cancelled"
     */
    BbifAuditResult audit(const QString &bookId, const QString &generation,
                          const berryreader::core::BbifDigests &stored, BbifAuditMode mode,
                          const QAtomicInt *cancel = 0) const;

private:
    StoragePaths m_paths;
};

#endif
