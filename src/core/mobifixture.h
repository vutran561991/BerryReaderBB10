#ifndef BERRYREADER_CORE_MOBIFIXTURE_H
#define BERRYREADER_CORE_MOBIFIXTURE_H

// Test support (host tests and the debug-only self-test): standard C++03 only.
// Builds small Palm databases (MOBI 6, KF8, PalmDOC and broken variants) in memory, so no
// binary fixture and no third-party book is committed. Text records are stored uncompressed.

#include <string>
#include <vector>

namespace berryreader {
namespace core {

/** Title, author, ISBN and language written into the EXTH header of the generated MOBI books. */
extern const char *const kMobiFixtureTitle;      ///< Vietnamese, UTF-8.
extern const char *const kMobiFixtureAuthor;
extern const char *const kMobiFixtureIsbn;       ///< A valid ISBN-13 (digits only).
extern const char *const kMobiFixtureLanguage;   ///< "vi".
/** A sentence of the first chapter of every generated book (UTF-8). */
extern const char *const kMobiFixtureText;

/**
 * A Palm database: the 78-byte header (name, type, creator), the record list and the records,
 * in order, with offsets that follow each other.
 */
std::string buildPalmDatabase(const std::string &name, const std::string &type,
                              const std::string &creator, const std::vector<std::string> &records);

/**
 * MOBI 6 book (BOOKMOBI, version 6, UTF-8): EXTH title, author, ISBN, language and cover
 * offset 0; one text record of HTML with two chapters split by `<mbp:pagebreak/>`, an image
 * (`recindex`), a `filepos` link, and hostile markup (script, `javascript:` link); `image`
 * becomes the first image record (the cover). With `encrypted`, record 0 says Mobipocket DRM.
 */
std::string mobi6Fixture(const std::string &image, bool encrypted = false);

/**
 * KF8 book (BOOKMOBI, version 8, as in an AZW3): the same EXTH, one text record holding an HTML
 * flow that links a CSS flow (`kindle:flow`) and the image (`kindle:embed`), a third flow that
 * nothing links, and an FDST record that cuts the three flows apart. No skeleton index, so the
 * HTML flow is one part.
 */
std::string kf8Fixture(const std::string &image);

/** The KF8 book whose FDST record lists more sections than its header: libmobi's parse fails. */
std::string corruptFdstFixture(const std::string &image);

/** A hybrid MOBI 6 + KF8 book whose KF8 header record is one byte long: the load fails. */
std::string brokenHybridFixture(const std::string &image);

/**
 * A MOBI 6 book that passes the header checks (small declared text length) but declares 600 text
 * records of 65,535 bytes: libmobi's text buffer would be about 39 MB, over kMaxMobiTextBytes.
 */
std::string oversizedTextRecordsFixture();

/** PalmDOC book (TEXtREAd), the old plain-text PRC: `text` in uncompressed 4 KB records. */
std::string palmDocFixture(const std::string &name, const std::string &text);

/** A valid Palm database that is not a book (a memo database, type "DATA", creator "memo"). */
std::string nonBookPalmFixture();

/** The first 60 bytes of a MOBI 6 book: shorter than the Palm header. */
std::string truncatedHeaderFixture();

/** A header that declares 65,535 records in a file that holds two. */
std::string hugeRecordCountFixture();

/** A MOBI 6 book whose record offsets go backwards (libmobi would compute a huge record size). */
std::string backwardOffsetsFixture();

/** A MOBI 6 book whose EXTH header claims a length far past the end of record 0. */
std::string badExthLengthFixture(const std::string &image);

/** A MOBI 6 book whose EXTH records claim lengths past the end of the EXTH block. */
std::string badExthRecordFixture(const std::string &image);

/** A MOBI 6 book with `count` small JPEG-like image records (for the file count limit). */
std::string manyImagesFixture(std::size_t count);

/** A MOBI 6 book whose record 0 declares 1 GB of text. */
std::string hugeTextFixture();

} // namespace core
} // namespace berryreader

#endif
