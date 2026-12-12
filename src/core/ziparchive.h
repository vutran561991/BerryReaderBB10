#ifndef BERRYREADER_CORE_ZIPARCHIVE_H
#define BERRYREADER_CORE_ZIPARCHIVE_H

// Platform-independent core: standard C++03 plus minizip and zlib.

#include <string>

#include "zippolicy.h"

namespace berryreader {
namespace core {

/**
 * Read-only access to a ZIP archive through the vendored minizip (zlib 1.2.8 contrib,
 * third_party/minizip). Walks the central directory and reads one entry at a time in
 * caller-sized chunks; nothing is decompressed into memory as a whole.
 *
 * It does not judge the content: callers run ZipScan on every header and ZipMeter on the
 * bytes (see zipextractor.h). Not thread-safe; use one instance per thread. Not copyable.
 */
class ZipArchive
{
public:
    /** Outcome of moving to an entry. */
    enum Step { kStepEntry, kStepEnd, kStepError };

    ZipArchive();
    ~ZipArchive();

    /**
     * Opens the archive at `path` (bytes as the C library expects: UTF-8 on QNX).
     * @return false when the file is missing or is not a readable ZIP
     */
    bool open(const std::string &path);
    /** Closes the archive (and an open entry). Safe to call twice. */
    void close();
    bool isOpen() const;

    /** Entry count stated by the end-of-central-directory record (untrusted). */
    unsigned long long declaredEntries() const;

    /** Moves to the first entry of the central directory. */
    Step first();
    /** Moves to the next entry. */
    Step next();
    /**
     * Moves to the entry whose name is exactly `name` (case-sensitive).
     * @return false when there is none
     */
    bool locate(const std::string &name);

    /** Reads the header of the current entry; false on a broken central directory. */
    bool header(ZipEntryHeader *out);

    /**
     * Opens the current entry for reading. The vendored unzip.c is built without decryption
     * (it forces NOUNCRYPT), so callers refuse encrypted entries first (ZipScan).
     */
    bool openEntry();
    /**
     * Reads up to `size` decompressed bytes of the open entry.
     * @return bytes read, 0 at the end of the entry, or -1 on a read or inflate error
     */
    long read(char *buffer, unsigned size);
    /**
     * Closes the open entry. Returns false when the whole entry was read and its CRC-32
     * does not match the header.
     */
    bool closeEntry();

private:
    ZipArchive(const ZipArchive &);
    ZipArchive &operator=(const ZipArchive &);

    void *m_file;   ///< minizip unzFile.
    bool m_entryOpen;
    unsigned long long m_declaredEntries;
};

} // namespace core
} // namespace berryreader

#endif
