#ifndef BERRYREADER_CORE_ZIPPOLICY_H
#define BERRYREADER_CORE_ZIPPOLICY_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <set>
#include <string>

namespace berryreader {
namespace core {

/** Why reading or extracting a ZIP archive stopped. */
enum ZipError {
    kZipOk,
    kZipErrorOpen,              ///< Not a ZIP file, or its central directory cannot be read.
    kZipErrorTooManyEntries,    ///< More than ZipLimits::maxEntries entries.
    kZipErrorTotalTooLarge,     ///< Uncompressed total over ZipLimits::maxTotalBytes.
    kZipErrorEntryTooLarge,     ///< One entry over ZipLimits::maxEntryBytes.
    kZipErrorRatio,             ///< Compression ratio over ZipLimits::maxRatio (zip bomb).
    kZipErrorUnsafePath,        ///< "..", absolute, drive, backslash, control or forbidden characters.
    kZipErrorDuplicate,         ///< Two entries with the same name (ASCII case-insensitive).
    kZipErrorSpecialFile,       ///< A symbolic link or another non-regular file.
    kZipErrorEncrypted,         ///< ZIP-level (password) encryption.
    kZipErrorUnsupportedMethod, ///< Compression other than stored (0) or deflate (8).
    kZipErrorCorrupt,           ///< CRC, size or deflate stream does not match the header.
    kZipErrorDrm,               ///< EPUB encryption.xml lists more than font obfuscation.
    kZipErrorWrite,             ///< The output could not be written.
    kZipErrorCancelled,         ///< The caller asked to stop.
    kZipErrorThread             ///< Called on the UI thread (platform guard).
};

/** Stable English name of an error code for the log, e.g. "unsafe_path". */
const char *zipErrorName(ZipError error);

/** Read and write buffer for one entry: 64 KB, so memory stays flat whatever the entry size. */
const int kZipChunkBytes = 64 * 1024;

/** Longest entry name in bytes (UTF-8). Longer names are refused as unsafe. */
const std::size_t kZipMaxNameBytes = 512;

/** Longest single path component in bytes (the usual file-system limit). */
const std::size_t kZipMaxComponentBytes = 255;

/**
 * Limits for one archive. The defaults are the safe extraction limits; tests may lower them.
 *
 * The ratio check applies only to entries larger than `ratioFloorBytes`: a small file
 * of repeated characters (a short CSS or XHTML of spaces) can exceed 100:1 legitimately,
 * and a small entry cannot be a bomb because the entry and total limits bound it.
 */
struct ZipLimits {
    ZipLimits();

    unsigned long maxEntries;          ///< 5,000.
    unsigned long long maxTotalBytes;  ///< 200 MB uncompressed for the whole archive.
    unsigned long long maxEntryBytes;  ///< 20 MB uncompressed per entry.
    unsigned long maxRatio;            ///< 100 (uncompressed : compressed).
    unsigned long long ratioFloorBytes; ///< 64 KB.
};

/** The central-directory fields of one entry that the policy looks at. */
struct ZipEntryHeader {
    ZipEntryHeader();

    std::string name;                     ///< Raw name bytes (may hold anything, even NUL).
    unsigned long versionMadeBy;          ///< High byte = host system (3 = Unix).
    unsigned long flags;                  ///< General purpose bit flag.
    unsigned long method;                 ///< 0 stored, 8 deflate.
    unsigned long externalAttributes;     ///< Unix mode in the high 16 bits for Unix hosts.
    unsigned long long compressedSize;
    unsigned long long uncompressedSize;
};

/**
 * Checks an untrusted entry name and turns it into a relative path below the output
 * folder. Accepted: valid UTF-8, '/' separators, components that are not empty, "." or
 * "..". Refused (kZipErrorUnsafePath): empty or longer than kZipMaxNameBytes, NUL or
 * control characters, a leading '/', any '\\' (backslash tricks), any of `" * : < > ? |`
 * (OCF forbidden characters; ':' also covers drive paths such as "C:"), a component
 * longer than kZipMaxComponentBytes.
 * @param path        receives the relative path without a trailing '/'
 * @param isDirectory receives true when the name ends with '/'
 */
ZipError checkEntryName(const std::string &raw, std::string *path, bool *isDirectory);

/**
 * Checks the file type stored in the external attributes. For Unix and macOS hosts
 * (versionMadeBy high byte 3 or 19) the mode type must be none, a regular file or a
 * directory; a symbolic link or a device is kZipErrorSpecialFile. Other hosts store no
 * file type, so they always pass. Sets `isDirectory` when the attributes say directory
 * (Unix mode or the MS-DOS directory bit); it is never cleared.
 */
ZipError checkEntryType(unsigned long versionMadeBy, unsigned long externalAttributes,
                        bool *isDirectory);

/**
 * True when `uncompressed` is over `limits.maxRatio` times `compressed`. Entries up to
 * `limits.ratioFloorBytes` always pass; a maxRatio of 0 disables the check.
 */
bool exceedsRatio(unsigned long long uncompressed, unsigned long long compressed,
                  const ZipLimits &limits);

/** Lower-case ASCII copy of `text`; other bytes unchanged. */
std::string foldAsciiCase(const std::string &text);

/**
 * A short, printable copy of an untrusted name for the log: bytes outside printable ASCII
 * become '?', and the text is cut to 80 bytes.
 */
std::string zipNameForLog(const std::string &raw);

/**
 * Checks the central directory of one archive, entry by entry, before anything is
 * written: entry count, names, file types, encryption, method, declared sizes, ratio and
 * duplicates. Duplicate names are compared ASCII case-insensitively, because OCF requires
 * names to be unique after case folding and the output may land on a case-insensitive
 * file system; a file whose name equals a folder of another entry is also a duplicate.
 * A directory listed twice is harmless and accepted.
 */
class ZipScan
{
public:
    explicit ZipScan(const ZipLimits &limits);

    /**
     * Checks the next entry. On kZipOk, `path` and `isDirectory` describe where it goes.
     * Once an error is returned the archive must be refused; later calls are undefined.
     */
    ZipError add(const ZipEntryHeader &header, std::string *path, bool *isDirectory);

    unsigned long entries() const;
    /** Sum of the declared uncompressed sizes so far. */
    unsigned long long totalBytes() const;

private:
    ZipError addPath(const std::string &path, bool isDirectory);

    ZipLimits m_limits;
    unsigned long m_entries;
    unsigned long long m_total;
    std::set<std::string> m_files;        ///< Folded file paths.
    std::set<std::string> m_directories;  ///< Folded folder paths, explicit and implied.
};

/**
 * Counts the bytes actually produced while an entry is decompressed, so a header that
 * lies about the sizes cannot get past the limits: per entry, total, ratio against the
 * declared compressed size, and more bytes than the header declared.
 */
class ZipMeter
{
public:
    explicit ZipMeter(const ZipLimits &limits);

    /** Starts a new entry with its declared sizes. */
    void beginEntry(unsigned long long declaredCompressed, unsigned long long declaredUncompressed);
    /** Adds `bytes` just produced; returns the first limit they break, or kZipOk. */
    ZipError add(unsigned long long bytes);
    /** Ends the entry: kZipErrorCorrupt when fewer bytes came than declared. */
    ZipError endEntry() const;

    unsigned long long entryBytes() const;
    unsigned long long totalBytes() const;

private:
    ZipLimits m_limits;
    unsigned long long m_compressed;
    unsigned long long m_declared;
    unsigned long long m_entry;
    unsigned long long m_total;
};

} // namespace core
} // namespace berryreader

#endif
