#ifndef BERRYREADER_CORE_MOBIUNPACK_H
#define BERRYREADER_CORE_MOBIUNPACK_H

// Platform-independent core: standard C++03 plus libmobi (a C library). No Qt, no BB10 headers.

#include <cstddef>
#include <string>

#include "bookmodel.h"

namespace berryreader {
namespace core {

/** Most files one MOBI book is unpacked into (parts, stylesheets, images); same bound as a ZIP. */
const std::size_t kMaxMobiFiles = 5000;

/**
 * Receives the files of an unpacked MOBI book. The platform writes them into the book's
 * extraction folder; the host tests keep them in memory.
 */
class MobiSink
{
public:
    virtual ~MobiSink() {}

    /**
     * Stores one file. `name` is a plain file name made by unpackMobi ("part00000.html",
     * "flow00001.css", "resource00002.jpg", "resource00005.opf", "text.txt"): never a path, never
     * taken from the book. Returns false when it cannot be stored (the unpack then fails).
     */
    virtual bool writeFile(const std::string &name, const unsigned char *data, std::size_t size) = 0;

    /** True when the caller asked to stop; read between steps and between files. */
    virtual bool cancelled() const = 0;
};

/** Which kind of book the file was. */
enum MobiFlavour {
    kMobiFlavourMobi6,    ///< Mobipocket up to version 7 (one HTML part, `filepos` links).
    kMobiFlavourKf8,      ///< KF8 (AZW3), or the KF8 half of a hybrid MOBI 6 + KF8 file.
    kMobiFlavourPalmDoc   ///< PalmDOC (TEXtREAd): plain text, no markup, no metadata but the name.
};

/**
 * How a libmobi status (MOBI_RET) is reported: MOBI_SUCCESS is kParseOk; MOBI_FILE_ENCRYPTED and
 * every MOBI_DRM_* status are kParseErrorDrm (DRM in any form); MOBI_MALLOC_FAILED is
 * kParseErrorTooLarge; anything else (corrupt data, unsupported document, ...) is kParseErrorInvalid.
 */
ParseError parseErrorForMobi(int status);

/** Stable English name of a flavour for the log: "mobi6", "kf8" or "palmdoc". */
const char *mobiFlavourName(MobiFlavour flavour);

/** What unpackMobi produced. */
struct MobiUnpackResult {
    MobiUnpackResult()
        : error(kParseOk), flavour(kMobiFlavourMobi6), hybrid(false), files(0), bytes(0), skipped(0)
    {
    }

    ParseError error;
    std::string detail;          ///< English technical detail for the log (never book text).
    MobiFlavour flavour;
    bool hybrid;                 ///< A MOBI 6 + KF8 file; the KF8 half was used.
    std::string packageFile;     ///< MOBI and KF8: the OPF written by libmobi (opens like an EPUB package).
    std::string textFile;        ///< PalmDOC: the decoded text ("text.txt"), encoding not converted.
    std::string databaseName;    ///< Palm database name (untrusted raw bytes; the PalmDOC title).
    std::size_t files;           ///< Files given to the sink.
    long long bytes;             ///< Bytes given to the sink.
    std::size_t skipped;         ///< Parts not written: fonts, audio, video, SVG, unknown data.
};

/**
 * Unpacks one stored MOBI, AZW3 or PRC book into plain files.
 * The file is untrusted and libmobi has a history of out-of-bounds bugs, so before libmobi
 * reads anything the file goes through checkPalmDatabase and checkRecord0 (size cap, record
 * list, DRM flag), and after loading the decoded text size is checked against
 * kMaxMobiTextBytes. Then:
 *  - MOBI 6 and KF8: libmobi rebuilds the book (mobi_parse_rawml_opt: table of contents yes,
 *    dictionary indexes no, links and OPF/NCX rebuilt). The HTML parts, the CSS flows, the
 *    images (JPEG, PNG, GIF, BMP) and the OPF and NCX go to `sink` under the names the OPF uses,
 *    so the folder reads like an unpacked EPUB whose package is `packageFile`.
 *  - PalmDOC: the decoded text goes to `sink` as `text.txt` (a plain-text book).
 * Refused: DRM (kParseErrorDrm, also libmobi's MOBI_FILE_ENCRYPTED), a non-book Palm database,
 * Print Replica (PDF inside), a damaged file (kParseErrorInvalid), over a size limit or
 * kMaxMobiFiles (kParseErrorTooLarge), a sink failure (kParseErrorUnpack), a cancel
 * (kParseErrorCancelled). libmobi holds the whole book in memory while this runs, bounded by
 * the two limits.
 *
 * Blocking file and CPU work: the platform calls it only from a worker thread.
 * @param path file system path of the book (as passed to fopen)
 */
MobiUnpackResult unpackMobi(const std::string &path, MobiSink *sink);

} // namespace core
} // namespace berryreader

#endif
