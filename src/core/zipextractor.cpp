#include "zipextractor.h"

#include <vector>

#include "ziparchive.h"

namespace berryreader {
namespace core {

namespace {

/** Streams the current entry (already checked by ZipScan) into the sink. */
ZipError extractEntry(ZipArchive &archive, const ZipEntryHeader &header, const std::string &path,
                      ZipMeter *meter, ZipSink *sink, std::vector<char> *buffer)
{
    if (!sink->beginFile(path)) {
        return kZipErrorWrite;
    }
    if (!archive.openEntry()) {
        return kZipErrorCorrupt;
    }
    meter->beginEntry(header.compressedSize, header.uncompressedSize);
    for (;;) {
        if (sink->cancelled()) {
            return kZipErrorCancelled;
        }
        const long count = archive.read(&(*buffer)[0], static_cast<unsigned>(buffer->size()));
        if (count < 0) {
            return kZipErrorCorrupt;
        }
        if (count == 0) {
            break;
        }
        const ZipError limit = meter->add(static_cast<unsigned long long>(count));
        if (limit != kZipOk) {
            return limit;
        }
        if (!sink->write(&(*buffer)[0], static_cast<std::size_t>(count))) {
            return kZipErrorWrite;
        }
    }
    // minizip checks the CRC only when every declared byte was read; the meter catches a
    // stream that ends early.
    if (!archive.closeEntry()) {
        return kZipErrorCorrupt;
    }
    const ZipError size = meter->endEntry();
    if (size != kZipOk) {
        return size;
    }
    return sink->endFile() ? kZipOk : kZipErrorWrite;
}

} // namespace

ZipExtractResult::ZipExtractResult()
    : error(kZipOk)
    , encryption(kEncryptionNone)
    , files(0)
    , directories(0)
    , bytes(0)
{
}

ZipError scanZip(ZipArchive &archive, const ZipLimits &limits, ZipExtractResult *result,
                 bool *hasEncryptionXml)
{
    *hasEncryptionXml = false;
    if (!archive.isOpen()) {
        return kZipErrorOpen;
    }
    // The stated count is untrusted, but a count over the limit is refused without
    // walking thousands of headers.
    if (archive.declaredEntries() > limits.maxEntries) {
        return kZipErrorTooManyEntries;
    }
    ZipScan scan(limits);
    ZipArchive::Step step = archive.first();
    while (step == ZipArchive::kStepEntry) {
        ZipEntryHeader header;
        if (!archive.header(&header)) {
            return kZipErrorCorrupt;
        }
        std::string path;
        bool directory = false;
        const ZipError error = scan.add(header, &path, &directory);
        if (error != kZipOk) {
            result->entry = zipNameForLog(header.name);
            return error;
        }
        if (!directory && path == kEpubEncryptionPath) {
            *hasEncryptionXml = true;
        }
        step = archive.next();
    }
    return step == ZipArchive::kStepEnd ? kZipOk : kZipErrorCorrupt;
}

EncryptionVerdict checkEpubEncryption(ZipArchive &archive, const ZipLimits &limits)
{
    if (!archive.locate(kEpubEncryptionPath)) {
        return kEncryptionNone;
    }
    ZipEntryHeader header;
    if (!archive.header(&header) || !archive.openEntry()) {
        return kEncryptionMalformed;
    }
    ZipMeter meter(limits);
    meter.beginEntry(header.compressedSize, header.uncompressedSize);
    EncryptionScanner scanner;
    std::vector<char> buffer(kZipChunkBytes);
    for (;;) {
        const long count = archive.read(&buffer[0], static_cast<unsigned>(buffer.size()));
        if (count < 0 || meter.add(static_cast<unsigned long long>(count)) != kZipOk) {
            archive.closeEntry();
            return kEncryptionMalformed;
        }
        if (count == 0) {
            break;
        }
        if (!scanner.feed(&buffer[0], static_cast<std::size_t>(count))) {
            // Already decided (DRM or not understood): no need to read the rest.
            archive.closeEntry();
            return scanner.finish();
        }
    }
    if (!archive.closeEntry() || meter.endEntry() != kZipOk) {
        return kEncryptionMalformed;
    }
    return scanner.finish();
}

ZipExtractResult extractZip(ZipArchive &archive, const ZipLimits &limits, bool epubDrmCheck,
                            ZipSink *sink)
{
    ZipExtractResult result;
    bool hasEncryptionXml = false;
    result.error = scanZip(archive, limits, &result, &hasEncryptionXml);
    if (result.error != kZipOk) {
        return result;
    }
    if (epubDrmCheck && hasEncryptionXml) {
        result.encryption = checkEpubEncryption(archive, limits);
        if (result.encryption == kEncryptionDrm || result.encryption == kEncryptionMalformed) {
            result.error = kZipErrorDrm;
            result.entry = kEpubEncryptionPath;
            return result;
        }
    }

    // Second pass: the same checks again, because they also give the output path, and
    // the archive is re-read from disk.
    ZipScan scan(limits);
    ZipMeter meter(limits);
    std::vector<char> buffer(kZipChunkBytes);
    ZipArchive::Step step = archive.first();
    while (step == ZipArchive::kStepEntry) {
        if (sink->cancelled()) {
            result.error = kZipErrorCancelled;
            break;
        }
        ZipEntryHeader header;
        if (!archive.header(&header)) {
            result.error = kZipErrorCorrupt;
            break;
        }
        result.entry = zipNameForLog(header.name);
        std::string path;
        bool directory = false;
        result.error = scan.add(header, &path, &directory);
        if (result.error != kZipOk) {
            break;
        }
        if (directory) {
            if (!sink->createDirectory(path)) {
                result.error = kZipErrorWrite;
                break;
            }
            ++result.directories;
        } else {
            result.error = extractEntry(archive, header, path, &meter, sink, &buffer);
            if (result.error != kZipOk) {
                break;
            }
            ++result.files;
        }
        step = archive.next();
    }
    if (result.error == kZipOk) {
        if (step == ZipArchive::kStepError) {
            result.error = kZipErrorCorrupt;
        } else {
            result.entry.clear();
        }
    }
    result.bytes = meter.totalBytes();
    return result;
}

} // namespace core
} // namespace berryreader
