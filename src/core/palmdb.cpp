#include "palmdb.h"

#include "epubpackage.h"
#include "textencoding.h"

namespace berryreader {
namespace core {

namespace {

const std::size_t kNameBytes = 32;
const std::size_t kTypeOffset = 60;
const std::size_t kCreatorOffset = 64;
const std::size_t kRecordCountOffset = 76;

/** PalmDOC compression types (record 0, offset 0). */
const unsigned long kCompressionNone = 1;
const unsigned long kCompressionPalmDoc = 2;
const unsigned long kCompressionHuffCdic = 17480;

unsigned long read16(const unsigned char *p)
{
    return (static_cast<unsigned long>(p[0]) << 8) | p[1];
}

unsigned long read32(const unsigned char *p)
{
    return (static_cast<unsigned long>(p[0]) << 24) | (static_cast<unsigned long>(p[1]) << 16) |
           (static_cast<unsigned long>(p[2]) << 8) | p[3];
}

ParseError refuse(ParseError error, const char *reason, std::string *detail)
{
    if (detail) {
        *detail = reason;
    }
    return error;
}

} // namespace

std::size_t palmListBytes(const unsigned char *header, std::size_t size)
{
    if (!header || size < kPalmHeaderBytes) {
        return 0;
    }
    return kPalmHeaderBytes + read16(header + kRecordCountOffset) * kPalmRecordInfoBytes;
}

ParseError checkPalmDatabase(const unsigned char *data, std::size_t size, long long fileSize,
                             PalmDatabase *db, std::string *detail)
{
    if (fileSize > kMaxMobiFileBytes) {
        return refuse(kParseErrorTooLarge, "the file is larger than the MOBI limit", detail);
    }
    if (!data || size < kPalmHeaderBytes || fileSize < static_cast<long long>(kPalmHeaderBytes)) {
        return refuse(kParseErrorInvalid, "shorter than a Palm database header", detail);
    }
    PalmDatabase parsed;
    const char *name = reinterpret_cast<const char *>(data);
    std::size_t nameLength = 0;
    while (nameLength < kNameBytes && name[nameLength] != '\0') {
        ++nameLength;
    }
    parsed.name.assign(name, nameLength);
    parsed.type.assign(reinterpret_cast<const char *>(data + kTypeOffset), 4);
    parsed.creator.assign(reinterpret_cast<const char *>(data + kCreatorOffset), 4);
    if (parsed.type == "BOOK" && parsed.creator == "MOBI") {
        parsed.kind = kPalmMobiBook;
    } else if (parsed.type == "TEXt" && parsed.creator == "REAd") {
        parsed.kind = kPalmTextRead;
    } else {
        return refuse(kParseErrorInvalid, "not a book: the Palm database type is not BOOKMOBI or TEXtREAd",
                      detail);
    }

    parsed.recordCount = read16(data + kRecordCountOffset);
    if (parsed.recordCount == 0) {
        return refuse(kParseErrorInvalid, "the Palm database has no record", detail);
    }
    const std::size_t listBytes = palmListBytes(data, size);
    if (static_cast<long long>(listBytes) > fileSize) {
        return refuse(kParseErrorInvalid, "the record list is longer than the file", detail);
    }
    if (size < listBytes) {
        return refuse(kParseErrorInvalid, "the record list was not read whole", detail);
    }
    // Offsets must point past the list, inside the file, and never go backwards: libmobi takes
    // "next offset - this offset" as the record size, so a smaller next offset wraps around.
    unsigned long previous = static_cast<unsigned long>(listBytes);
    for (unsigned long i = 0; i < parsed.recordCount; ++i) {
        const unsigned long offset = read32(data + kPalmHeaderBytes + i * kPalmRecordInfoBytes);
        if (offset < previous || static_cast<long long>(offset) > fileSize) {
            return refuse(kParseErrorInvalid, "a record offset is out of order or past the end", detail);
        }
        previous = offset;
    }
    parsed.record0Offset = read32(data + kPalmHeaderBytes);
    const unsigned long record0End = parsed.recordCount > 1
        ? read32(data + kPalmHeaderBytes + kPalmRecordInfoBytes)
        : static_cast<unsigned long>(fileSize);
    parsed.record0Size = record0End - parsed.record0Offset;
    if (db) {
        *db = parsed;
    }
    return kParseOk;
}

ParseError checkRecord0(const unsigned char *data, std::size_t size, const PalmDatabase &db,
                        std::string *detail)
{
    if (!data || size < kRecord0HeaderBytes || db.record0Size < kRecord0HeaderBytes) {
        return refuse(kParseErrorInvalid, "record 0 is shorter than its header", detail);
    }
    const unsigned long compression = read16(data);
    const unsigned long textLength = read32(data + 4);
    const unsigned long textRecords = read16(data + 8);
    const unsigned long encryption = read16(data + 12);
    if (encryption != 0) {
        return refuse(kParseErrorDrm, "the text is encrypted (DRM)", detail);
    }
    if (compression != kCompressionNone && compression != kCompressionPalmDoc &&
        compression != kCompressionHuffCdic) {
        return refuse(kParseErrorInvalid, "unknown text compression", detail);
    }
    if (textRecords == 0 || textRecords >= db.recordCount) {
        return refuse(kParseErrorInvalid, "the text record count does not fit the database", detail);
    }
    if (static_cast<long long>(textLength) > kMaxMobiTextBytes) {
        return refuse(kParseErrorTooLarge, "the declared text is larger than the MOBI limit", detail);
    }
    return kParseOk;
}

std::string palmDocTitle(const std::string &databaseName)
{
    EncodingDetector detector(kEncodingWindows1252);
    detector.add(databaseName.data(), databaseName.size());
    const EncodingDetection detection = detector.finish();
    std::string text;
    TextDecoder decoder(detection.verdict == kVerdictOk ? detection.encoding : kEncodingWindows1252);
    decoder.add(databaseName.data(), databaseName.size(), &text);
    decoder.finish(&text);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '_') {
            text[i] = ' ';
        }
    }
    return cleanText(text, kMaxTitleBytes);
}

} // namespace core
} // namespace berryreader
