#ifndef BERRYREADER_CORE_PALMDB_H
#define BERRYREADER_CORE_PALMDB_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers, no libmobi).

#include <cstddef>
#include <string>

#include "bookmodel.h"

namespace berryreader {
namespace core {

/**
 * Largest MOBI/PRC/AZW3 file that is parsed [GUESS: tune on the device]. libmobi reads
 * every record of the file into memory before it parses anything, so the file size is checked
 * first; the import itself accepts larger files (they are stored, then fail as `too_large`).
 */
const long long kMaxMobiFileBytes = 50LL * 1024 * 1024;

/**
 * Largest decoded text of one book [GUESS: tune on the device]. libmobi decompresses the whole text into
 * one buffer (and copies it into the reconstructed parts), so the declared size is checked before
 * that allocation happens.
 */
const long long kMaxMobiTextBytes = 32LL * 1024 * 1024;

/** Size of the fixed Palm database header, before the record list. */
const std::size_t kPalmHeaderBytes = 78;
/** Size of one entry of the record list (offset, attributes, unique id). */
const std::size_t kPalmRecordInfoBytes = 8;
/** Size of the PalmDOC header at the start of record 0 (compression ... encryption). */
const std::size_t kRecord0HeaderBytes = 16;

/** The two Palm database kinds that are books. */
enum PalmKind {
    kPalmMobiBook,   ///< type "BOOK", creator "MOBI": MOBI 6, KF8 (AZW3), hybrids, most PRC files.
    kPalmTextRead    ///< type "TEXt", creator "REAd": PalmDOC, the old plain-text PRC/PDB.
};

/** What checkPalmDatabase read from the header and the record list. */
struct PalmDatabase {
    PalmDatabase() : kind(kPalmMobiBook), recordCount(0), record0Offset(0), record0Size(0) {}

    std::string name;              ///< Database name, raw bytes up to the first NUL (untrusted).
    std::string type;              ///< 4 bytes, e.g. "BOOK".
    std::string creator;           ///< 4 bytes, e.g. "MOBI".
    PalmKind kind;
    unsigned long recordCount;
    unsigned long record0Offset;   ///< File offset of record 0.
    unsigned long record0Size;     ///< Bytes up to the next record (or the end of the file).
};

/**
 * Bytes of the header plus the record list, as declared by the header in `header` (at least
 * kPalmHeaderBytes bytes); 0 when `size` is too short to tell. At most 78 + 65535 * 8 bytes
 * (the record count is a 16-bit field), so the caller can always read it whole.
 */
std::size_t palmListBytes(const unsigned char *header, std::size_t size);

/**
 * Checks the Palm database header and record list of an untrusted file of `fileSize` bytes
 * before libmobi sees it. `data` holds the first `size` bytes of the file and
 * must cover palmListBytes(). Refused:
 *  - kParseErrorTooLarge: `fileSize` over kMaxMobiFileBytes;
 *  - kParseErrorInvalid: shorter than a header, no records, a record list that does not fit in
 *    the file, record offsets that go backwards or past the end (libmobi would compute a huge
 *    record size from them), or a Palm database that is not a book (an address book, a memo
 *    database, ...: `detail` says "not a book").
 * On success `db` is filled; `detail` gets an English reason on failure (never book text).
 */
ParseError checkPalmDatabase(const unsigned char *data, std::size_t size, long long fileSize,
                             PalmDatabase *db, std::string *detail);

/**
 * Checks the PalmDOC header at the start of record 0 (`data`, `size` bytes of it) of a database
 * accepted by checkPalmDatabase. Refused:
 *  - kParseErrorDrm: any encryption type (old or new Mobipocket DRM);
 *  - kParseErrorInvalid: shorter than kRecord0HeaderBytes, unknown compression, no text record,
 *    or more text records than the database has;
 *  - kParseErrorTooLarge: declared text length over kMaxMobiTextBytes.
 */
ParseError checkRecord0(const unsigned char *data, std::size_t size, const PalmDatabase &db,
                        std::string *detail);

/**
 * A readable title from the Palm database name of a PalmDOC book (it has no other metadata):
 * decoded as UTF-8 when it is valid UTF-8, else as Windows-1252 (the usual PalmDOC encoding),
 * '_' read as a space [GUESS: conversion tools write spaces as underscores], then cleaned and
 * bounded like any title (cleanText, kMaxTitleBytes). Empty when nothing readable is left.
 */
std::string palmDocTitle(const std::string &databaseName);

} // namespace core
} // namespace berryreader

#endif
