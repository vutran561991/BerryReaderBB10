#ifndef BERRYREADER_CORE_ZIPEXTRACTOR_H
#define BERRYREADER_CORE_ZIPEXTRACTOR_H

// Platform-independent core: standard C++03 plus minizip and zlib.

#include <cstddef>
#include <string>

#include "epubencryption.h"
#include "zippolicy.h"

namespace berryreader {
namespace core {

class ZipArchive;

/**
 * Where extracted entries go. The platform writes files under the book's staging folder;
 * host tests collect them in memory. Paths are relative, '/'-separated and already checked
 * by ZipScan (no "..", no absolute or drive part, no backslash). Entries arrive in central
 * directory order; a file's parent folders may not have been announced before it.
 */
class ZipSink
{
public:
    virtual ~ZipSink() {}
    /** Creates the folder `path` (and its parents). */
    virtual bool createDirectory(const std::string &path) = 0;
    /** Starts the file `path` (creating its parent folders); it must not exist yet. */
    virtual bool beginFile(const std::string &path) = 0;
    /** Appends the next chunk of the current file. */
    virtual bool write(const char *data, std::size_t size) = 0;
    /** Finishes the current file. */
    virtual bool endFile() = 0;
    /** Polled between chunks; true stops the extraction with kZipErrorCancelled. */
    virtual bool cancelled() const = 0;
};

/** What extractZip did. On an error the sink may hold partial output: the caller removes it. */
struct ZipExtractResult {
    ZipExtractResult();

    ZipError error;
    EncryptionVerdict encryption;  ///< Verdict on META-INF/encryption.xml (EPUB check only).
    std::string entry;             ///< Offending entry, printable (zipNameForLog), when known.
    unsigned long files;
    unsigned long directories;
    unsigned long long bytes;      ///< Bytes actually written.
};

/**
 * Checks every central-directory header with ZipScan before anything is written. Returns
 * kZipOk or the first error; `result->entry` names the entry. Also reports whether
 * META-INF/encryption.xml exists (exact name).
 */
ZipError scanZip(ZipArchive &archive, const ZipLimits &limits, ZipExtractResult *result,
                 bool *hasEncryptionXml);

/**
 * Streams META-INF/encryption.xml through EncryptionScanner (64 KB chunks, size and CRC
 * checked) and returns the verdict. kEncryptionNone when the entry is missing.
 */
EncryptionVerdict checkEpubEncryption(ZipArchive &archive, const ZipLimits &limits);

/**
 * Safe extraction of one archive:
 *  1. scanZip on all headers (limits, names, types, duplicates) - nothing written yet;
 *  2. when `epubDrmCheck` is set, refuses with kZipErrorDrm unless encryption.xml is
 *     absent or lists only font obfuscation;
 *  3. streams each entry to `sink` in kZipChunkBytes chunks, counting the bytes actually
 *     produced with ZipMeter (per entry, total, ratio, and against the declared size),
 *     checking the CRC at the end of every entry, and polling `sink->cancelled()`.
 * The archive must be open. Never holds a whole entry in memory.
 */
ZipExtractResult extractZip(ZipArchive &archive, const ZipLimits &limits, bool epubDrmCheck,
                            ZipSink *sink);

} // namespace core
} // namespace berryreader

#endif
