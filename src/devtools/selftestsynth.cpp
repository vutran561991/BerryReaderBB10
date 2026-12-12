#include "selftestsynth.h"

#include <QtCore/QDir>
#include <QtCore/QFile>

#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/bbifmanifest.h"
#include "core/bbifreader.h"
#include "core/bbifwriter.h"
#include "core/textshaping.h"
#include "platform/storagepaths.h"

namespace core = berryreader::core;

namespace {

/** Reads a vector that outlives the reader, without the copy BbifMemorySource makes. */
class VectorSource : public core::BbifByteSource
{
public:
    explicit VectorSource(const std::vector<unsigned char> &bytes) : m_bytes(bytes) {}
    unsigned long long size() const { return m_bytes.size(); }
    bool readAt(unsigned long long offset, std::size_t length, unsigned char *out)
    {
        if (offset > m_bytes.size() || length > m_bytes.size() - static_cast<std::size_t>(offset)) {
            return false;
        }
        for (std::size_t i = 0; i < length; ++i) {
            out[i] = m_bytes[static_cast<std::size_t>(offset) + i];
        }
        return true;
    }

private:
    const std::vector<unsigned char> &m_bytes;
};

bool writeBytes(const QString &path, const unsigned char *data, std::size_t size)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 want = static_cast<qint64>(size);
    const bool ok = size == 0 || out.write(reinterpret_cast<const char *>(data), want) == want;
    out.close();
    return ok;
}

bool writeText(const QString &path, const std::string &text)
{
    return writeBytes(path, reinterpret_cast<const unsigned char *>(text.data()), text.size());
}

std::string numberText(unsigned long value)
{
    char buf[32];
    int n = 0;
    char rev[32];
    do {
        rev[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);
    for (int i = 0; i < n; ++i) {
        buf[i] = rev[n - 1 - i];
    }
    buf[n] = '\0';
    return std::string(buf);
}

} // namespace

bool writeSyntheticGeneration(const StoragePaths &paths, const QString &bookId,
                              const QString &generation, const core::SyntheticBook &book,
                              QString *error)
{
    const QString dir = paths.optimizedGenerationDirectory(bookId, generation);
    // The product refuses to write into a book folder that does not exist (no orphan folder after a
    // delete: layoutdiskcache.cpp, bbifbuilder.cpp), so the synthetic book gets its folder here.
    if (dir.isEmpty() || !QDir().mkpath(paths.bookDirectory(bookId)) || !QDir().mkpath(dir)) {
        *error = "cannot create the synthetic generation folder";
        return false;
    }
    core::BbifMemorySink sink;
    core::SyntheticWriteStats stats;
    if (!core::writeSyntheticBook(book, &sink, &stats)) {
        *error = "writeSyntheticBook failed";
        return false;
    }

    core::BbifManifest manifest;
    manifest.formatVersion = core::kBbifVersion;
    manifest.generation = std::string(generation.toUtf8().constData());
    manifest.sourceSha256 = std::string(64, '0');
    manifest.offsetUnit = core::kOffsetUnitCodepoint;
    manifest.chunkTargetBytes = static_cast<unsigned long>(core::kMaxBbifChunkTextBytes);
    manifest.chapterCount = stats.chapters;
    manifest.blockCount = stats.blocks;

    VectorSource contentSource(sink.contentBin);
    VectorSource indexSource(sink.contentIdx);
    core::BbifReader reader;
    if (!reader.open(&contentSource, &indexSource,
                     sink.stylesBin.empty() ? 0 : &sink.stylesBin[0], sink.stylesBin.size())) {
        *error = "the written synthetic BBIF does not open";
        return false;
    }
    for (std::size_t c = 0; c < book.chapters.size(); ++c) {
        core::BbifChapterEntry entry;
        entry.index = static_cast<unsigned long>(c);
        entry.href = "synthetic-" + numberText(static_cast<unsigned long>(c + 1)) + ".xhtml";
        entry.title = "Chapter " + numberText(static_cast<unsigned long>(c + 1));
        entry.contentHash = "synth-" + numberText(static_cast<unsigned long>(c));
        if (!reader.findChapterRange(entry.index, &entry.firstBlock, &entry.blockCount)) {
            *error = "chapter range missing in the synthetic BBIF";
            return false;
        }
        // The count the engine uses for progress: text code points of the chapter.
        for (std::size_t b = 0; b < book.chapters[c].size(); ++b) {
            if (book.chapters[c][b].type != core::kBbifBlockImage) {
                entry.codepoints += static_cast<unsigned long>(
                    core::codepointCount(book.chapters[c][b].text));
            }
        }
        manifest.chapters.push_back(entry);
    }

    const bool ok =
        writeText(dir + "/manifest.json", core::serializeBbifManifest(manifest)) &&
        writeText(dir + "/toc.json", core::serializeBbifToc(std::vector<core::BbifTocEntry>())) &&
        writeBytes(dir + "/content.bin", sink.contentBin.empty() ? 0 : &sink.contentBin[0],
                   sink.contentBin.size()) &&
        writeBytes(dir + "/content.idx", sink.contentIdx.empty() ? 0 : &sink.contentIdx[0],
                   sink.contentIdx.size()) &&
        writeBytes(dir + "/styles.bin", sink.stylesBin.empty() ? 0 : &sink.stylesBin[0],
                   sink.stylesBin.size());
    if (!ok) {
        *error = "cannot write the synthetic generation files (storage full?)";
        return false;
    }
    return true;
}
