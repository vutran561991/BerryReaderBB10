#ifndef BERRYREADER_CORE_BBIFVALIDATE_H
#define BERRYREADER_CORE_BBIFVALIDATE_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// A BBIF generation lives in shared storage that other apps and a PC can write,
// so the folder is untrusted. This is the policy part of its validation: which names may exist,
// size caps, symlink refusal, digest equality and the location rules. The platform walks the folder
// (lstat, no follow), feeds each entry here and compares the SHA-256 values it computed.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Expected top-level names of a generation folder, and the resource subfolder. */
extern const char kBbifManifestName[];     ///< "manifest.json"
extern const char kBbifIndexName[];        ///< "content.idx"
extern const char kBbifContentName[];      ///< "content.bin"
extern const char kBbifStylesName[];       ///< "styles.bin"
extern const char kBbifTocName[];          ///< "toc.json"
extern const char kBbifResourcesDir[];     ///< "resources"

/** Which expected file a name is. */
enum BbifFileKind {
    kBbifFileUnknown,
    kBbifFileManifest,
    kBbifFileIndex,
    kBbifFileContent,
    kBbifFileStyles,
    kBbifFileToc,
    kBbifFileResource   ///< A file directly inside resources/.
};

/**
 * The size caps. The index and styles caps follow the existing format limits (kMaxBlocksPerBook,
 * kMaxBbifStyles with the record sizes of bbifformat.h); manifest, toc, content, resource and total
 * caps are new defaults, below the 4 GB FAT file limit.
 */
struct BbifLimits {
    BbifLimits();

    unsigned long long maxManifestBytes;
    unsigned long long maxIndexBytes;
    unsigned long long maxContentBytes;
    unsigned long long maxStylesBytes;
    unsigned long long maxTocBytes;
    unsigned long long maxResourceBytes;     ///< One file in resources/.
    unsigned long long maxTotalBytes;        ///< Sum of every file of one generation.
    std::size_t maxResourceFiles;
};

/** Why a generation folder is refused. */
enum BbifError {
    kBbifOk,
    kBbifBadLocation,        ///< Book or generation id invalid.
    kBbifBadPath,            ///< An entry path with "..", an empty or odd component, or too deep.
    kBbifSymlink,            ///< A symlink flag on the folder or an entry.
    kBbifUnexpectedName,     ///< A file or folder that a generation never has.
    kBbifDuplicateEntry,     ///< The same expected file listed twice.
    kBbifWrongType,          ///< A directory where a file is expected (or the reverse).
    kBbifFileTooLarge,       ///< One file over its cap.
    kBbifTooManyFiles,       ///< More resource files than the cap.
    kBbifTotalTooLarge,      ///< The generation is over the total cap.
    kBbifMissingFile,        ///< A required file is absent (reported by finish()).
    kBbifDigestMismatch,     ///< A SHA-256 differs from the stored one.
    kBbifDigestInvalid,      ///< A digest text is not 64 hex digits.
    kBbifResourceMismatch,   ///< resources/ and the manifest disagree (missing, extra, swapped, wrong header).
    kBbifStructureInvalid,   ///< The generation does not open: bad manifest, header, index or styles.
    kBbifUnreadable          ///< A file could not be read (I/O error, or it changed while it was read).
};

/** A stable short name for logs and error codes ("symlink", "digest_mismatch", ...). */
const char *bbifErrorName(BbifError error);

/** One entry the platform found below a generation folder (path relative to it, '/'-separated). */
struct BbifEntry {
    BbifEntry() : isDirectory(false), isSymlink(false), size(0) {}
    std::string path;
    bool isDirectory;
    bool isSymlink;
    unsigned long long size;
};

/** Classifies a relative path: a top-level expected file, "resources/<name>", or unknown. */
BbifFileKind classifyBbifPath(const std::string &path);

/**
 * Checks the entries of one generation folder one by one, then the whole. After the first error
 * every later call returns that same error (the folder is refused as a whole).
 */
class BbifFolderValidator
{
public:
    explicit BbifFolderValidator(const BbifLimits &limits);

    /** The folder itself, as seen by lstat: a symlink refuses the whole generation. */
    BbifError checkRoot(bool rootIsSymlink);
    /** One entry. The "resources" directory itself is accepted as an entry of type directory. */
    BbifError addEntry(const BbifEntry &entry);
    /** After the last entry: manifest, index, content, styles and toc must all have been seen. */
    BbifError finish();

    /** The first error, or kBbifOk. */
    BbifError error() const;
    unsigned long long totalBytes() const;

private:
    BbifError fail(BbifError error);

    BbifLimits m_limits;
    BbifError m_error;
    bool m_seen[kBbifFileResource + 1];
    bool m_resourcesDirSeen;
    std::size_t m_resourceFiles;
    unsigned long long m_totalBytes;
};

/** SHA-256 digests (lower-case hex, 64 characters) of the four small files kept in the private DB. */
struct BbifDigests {
    std::string manifest;
    std::string index;
    std::string styles;
    std::string toc;
};

/** True for exactly 64 hex digits (either case). */
bool isSha256Hex(const std::string &text);

/** Equality of two digest texts: both valid, compared ignoring case. */
bool digestsEqual(const std::string &a, const std::string &b);

/**
 * Compares the stored digests with the computed ones: kBbifOk, kBbifDigestInvalid when any text is
 * not a SHA-256 (an empty stored digest counts as invalid, so "no digest" never passes), or
 * kBbifDigestMismatch. `which` (may be null) names the first differing file ("manifest", ...).
 */
BbifError compareDigests(const BbifDigests &stored, const BbifDigests &computed,
                         std::string *which);

/** "BBIF": the base folder of every generation, below the shared documents root. */
std::string bbifRootRelativePath();

/** "BBIF/.staging": staging beside the generations, on the same file system (atomic rename). */
std::string bbifStagingRootRelativePath();

/** "BBIF/<bookId>" for a valid book id, otherwise an empty string. */
std::string bbifBookRelativePath(const std::string &bookId);

/** "BBIF/.staging/<bookId>" for a valid book id, otherwise an empty string. */
std::string bbifStagingRelativePath(const std::string &bookId);

/**
 * Matches the files found in resources/ with the manifest. Both lists hold "resources/<name>"
 * paths. Every manifest path must be a safe "resources/<name>" and be unique; the found set must
 * be equal to the manifest set (a missing file, an extra file or a duplicate is a mismatch).
 * @return kBbifOk, kBbifBadPath (an unsafe manifest path) or kBbifResourceMismatch
 */
BbifError compareResourceFiles(const std::vector<std::string> &manifestPaths,
                               const std::vector<std::string> &foundPaths);

/**
 * Compares what the manifest declares for one image with what its header says: the mime type
 * ("image/jpeg", "image/png", "image/gif") against the codec name Qt reports ("jpeg", "jpg",
 * "png", "gif", case-insensitive), the size against the declared width and height, and the pixel
 * count against `maxPixels`. A swapped file almost always fails one of these.
 * @return kBbifOk or kBbifResourceMismatch
 */
BbifError checkResourceHeader(const std::string &declaredMime, int declaredWidth, int declaredHeight,
                              const std::string &actualFormat, int actualWidth, int actualHeight,
                              long maxPixels);

/**
 * "BBIF/<bookId>/<generation>" for valid ids, otherwise an empty string. The platform joins it to
 * the shared documents root through StoragePaths only.
 */
std::string bbifGenerationRelativePath(const std::string &bookId, const std::string &generation);

} // namespace core
} // namespace berryreader

#endif
