#include "bbifformatadapters.h"

#include <QtCore/QByteArray>
#include <QtCore/QFileInfo>

#include "bbifyield.h"
#include "faultinject.h"
#include "core/anchor.h"
#include "core/importpolicy.h"
#include "core/textencoding.h"
#include "core/textshaping.h"
#include "core/txtsplitter.h"

using namespace berryreader::core;

namespace {

bool isStopped(const QAtomicInt *cancel, IBbifProgressSink *sink)
{
    return bbifStopped(cancel, sink);
}

/** Streams decoded UTF-8 text into BBIF chapters with exact part-NNNN hrefs. */
class TxtBbifEmitter
{
public:
    TxtBbifEmitter(qint64 totalBytes, const QAtomicInt *cancel, IBbifProgressSink *sink,
                   BbifWriter *writer, BbifManifest *manifest)
        : m_totalBytes(totalBytes)
        , m_cancel(cancel)
        , m_sink(sink)
        , m_writer(writer)
        , m_manifest(manifest)
        , m_error(kParseOk)
        , m_chapterIndex(0)
        , m_chapterStarted(false)
        , m_chapterFirstBlock(0)
        , m_chapterBlocks(0)
        , m_chapterBytes(0)
        , m_skipLf(false)
    {
    }

    bool add(const char *data, std::size_t size, qint64 processedBytes)
    {
        for (std::size_t i = 0; i < size && m_error == kParseOk; ++i) {
            const char ch = data[i];
            if (m_skipLf && ch == '\n') {
                m_skipLf = false;
                continue;
            }
            m_skipLf = false;
            if (ch == '\r') {
                m_skipLf = true;
                endLine(processedBytes);
            } else if (ch == '\n') {
                endLine(processedBytes);
            } else {
                const unsigned char u = static_cast<unsigned char>(ch);
                if (u >= 0x20U && u != 0x7FU) {
                    m_line.push_back(ch);
                }
            }
        }
        return m_error == kParseOk;
    }

    bool finish(qint64 processedBytes)
    {
        if (m_error == kParseOk && !m_line.empty()) {
            endLine(processedBytes);
        }
        if (m_error == kParseOk && m_chapterStarted) {
            closeChapter(processedBytes);
        }
        if (m_error == kParseOk && m_chapterIndex == 0) {
            m_error = kParseErrorNoContent;
            m_detail = "the text file has no content";
        }
        return m_error == kParseOk;
    }

    ParseError error() const { return m_error; }
    const QString &detail() const { return m_detail; }

private:
    void trimLine()
    {
        std::size_t start = 0;
        while (start < m_line.size() && (m_line[start] == ' ' || m_line[start] == '\t')) {
            ++start;
        }
        std::size_t end = m_line.size();
        while (end > start && (m_line[end - 1] == ' ' || m_line[end - 1] == '\t')) {
            --end;
        }
        m_line = m_line.substr(start, end - start);
    }

    void endLine(qint64 processedBytes)
    {
        trimLine();
        if (m_line.empty()) {
            return;
        }
        if (isStopped(m_cancel, m_sink)) {
            m_error = kParseErrorCancelled;
            m_detail = "cancelled";
            return;
        }
        if (!m_chapterStarted) {
            if (m_chapterIndex >= kMaxTxtChapters) {
                m_error = kParseErrorTooLarge;
                m_detail = "too many TXT chapters";
                return;
            }
            if (!m_writer->beginChapter(m_chapterIndex)) {
                m_error = kParseErrorUnpack;
                m_detail = "failed to begin BBIF chapter";
                return;
            }
            m_chapterStarted = true;
            m_chapterFirstBlock = m_writer->totalBlocks();
            m_chapterBlocks = 0;
            m_chapterBytes = 0;
            m_chapterSample.clear();
        }
        BbifBlockData blk;
        blk.type = kBbifBlockParagraph;
        blk.text = m_line;
        if (!m_writer->addBlock(blk)) {
            m_error = kParseErrorUnpack;
            m_detail = "failed to write BBIF block";
            return;
        }
        if (m_chapterSample.size() < 4096) {
            m_chapterSample += m_line;
        }
        m_chapterBytes += m_line.size();
        ++m_chapterBlocks;
        m_line.clear();
        if (m_chapterBytes >= kTxtChapterTargetBytes) {
            closeChapter(processedBytes);
        }
    }

    void closeChapter(qint64 processedBytes)
    {
        BbifChapterEntry ch;
        ch.index = m_chapterIndex;
        ch.href = txtChapterHref(m_chapterIndex);
        ch.firstBlock = m_chapterFirstBlock;
        ch.blockCount = m_chapterBlocks;
        ch.codepoints = m_writer->currentChapterCodepoints();
        ch.contentHash = contentVersionOf(m_chapterSample);
        m_manifest->chapters.push_back(ch);

        if (m_sink != 0) {
            BbifCheckpoint cp;
            cp.chapterIndex = static_cast<int>(m_chapterIndex);
            cp.totalChapters = static_cast<int>(m_chapterIndex + 1);
            cp.bytesProcessed = processedBytes;
            cp.percent = progressPercent(processedBytes, m_totalBytes);
            m_sink->onProgress(cp);
        }
        ++m_chapterIndex;
        m_chapterStarted = false;
    }

    qint64 m_totalBytes;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_sink;
    BbifWriter *m_writer;
    BbifManifest *m_manifest;
    ParseError m_error;
    QString m_detail;
    unsigned long m_chapterIndex;
    bool m_chapterStarted;
    unsigned long m_chapterFirstBlock;
    unsigned long m_chapterBlocks;
    std::size_t m_chapterBytes;
    std::string m_line;
    std::string m_chapterSample;
    bool m_skipLf;
};

} // namespace

FileBbifWriteSink::FileBbifWriteSink()
    : m_cancel(0)
    , m_sink(0)
    , m_stopped(false)
{
}

void FileBbifWriteSink::setYield(const QAtomicInt *cancel, IBbifProgressSink *sink)
{
    m_cancel = cancel;
    m_sink = sink;
    m_stopped = false;
}

FileBbifWriteSink::~FileBbifWriteSink()
{
    close();
}

bool FileBbifWriteSink::open(const QString &stagingDir)
{
    close();
    m_content.setFileName(stagingDir + "/content.bin");
    m_index.setFileName(stagingDir + "/content.idx");
    m_stylesPath = stagingDir + "/styles.bin";
    return m_content.open(QIODevice::ReadWrite | QIODevice::Truncate) &&
           m_index.open(QIODevice::ReadWrite | QIODevice::Truncate);
}

void FileBbifWriteSink::close()
{
    if (m_content.isOpen()) {
        m_content.close();
    }
    if (m_index.isOpen()) {
        m_index.close();
    }
}

bool FileBbifWriteSink::writeContent(const unsigned char *data, std::size_t size)
{
    // One yield point per content chunk: a pause waits here with the staging files intact.
    if (bbifStopped(m_cancel, m_sink)) {
        m_stopped = true;
        return false;
    }
    if (BR_FAULT(kFaultStagingWrite)) {
        return false;   // injected disk full while staging (debug builds only)
    }
    const qint64 want = static_cast<qint64>(size);
    return want == 0 || m_content.write(reinterpret_cast<const char *>(data), want) == want;
}

bool FileBbifWriteSink::writeContentHeaderAtStart(const unsigned char header[kBbifHeaderBytes])
{
    return m_content.seek(0) &&
           m_content.write(reinterpret_cast<const char *>(header), kBbifHeaderBytes) ==
               static_cast<qint64>(kBbifHeaderBytes) &&
           m_content.flush();
}

bool FileBbifWriteSink::writeIndex(const unsigned char *data, std::size_t size)
{
    const qint64 want = static_cast<qint64>(size);
    return want == 0 || m_index.write(reinterpret_cast<const char *>(data), want) == want;
}

bool FileBbifWriteSink::writeIndexHeaderAtStart(const unsigned char header[kBbifIndexHeaderBytes])
{
    return m_index.seek(0) &&
           m_index.write(reinterpret_cast<const char *>(header), kBbifIndexHeaderBytes) ==
               static_cast<qint64>(kBbifIndexHeaderBytes) &&
           m_index.flush();
}

bool FileBbifWriteSink::writeStyles(const unsigned char *data, std::size_t size)
{
    QFile out(m_stylesPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 want = static_cast<qint64>(size);
    const bool ok = (want == 0 || out.write(reinterpret_cast<const char *>(data), want) == want) &&
                    out.flush();
    out.close();
    return ok && out.error() == QFile::NoError;
}

ParseError convertTxtToBbif(const QString &filePath, const QAtomicInt *cancel,
                            IBbifProgressSink *sink, BbifWriter *writer,
                            BbifManifest *manifest, QString *detail)
{
    const QFileInfo info(filePath);
    if (!info.isFile() || info.isSymLink()) {
        *detail = "text file is missing";
        return kParseErrorInvalid;
    }
    if (static_cast<long long>(info.size()) > kMaxTxtFileBytes) {
        *detail = "text file exceeds size limit";
        return kParseErrorTooLarge;
    }
    QFile in(filePath);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        *detail = "cannot open text file";
        return kParseErrorInvalid;
    }
    EncodingDetector detector(kEncodingWindows1252);
    QByteArray buf(kImportChunkBytes, '\0');
    for (;;) {
        if (isStopped(cancel, sink)) {
            *detail = "cancelled";
            return kParseErrorCancelled;
        }
        const qint64 got = in.read(buf.data(), buf.size());
        if (got < 0) {
            *detail = "cannot read text file";
            return kParseErrorInvalid;
        }
        if (got == 0) {
            break;
        }
        detector.add(buf.constData(), static_cast<std::size_t>(got));
    }
    const EncodingDetection detection = detector.finish();
    if (detection.verdict == kVerdictBinary || detection.verdict == kVerdictUnsupported) {
        *detail = "unsupported text encoding";
        return kParseErrorInvalid;
    }

    if (!in.seek(0)) {
        *detail = "cannot rewind text file";
        return kParseErrorInvalid;
    }
    TxtBbifEmitter emitter(info.size(), cancel, sink, writer, manifest);
    TextDecoder decoder(detection.encoding);
    std::string utf8Text;
    qint64 done = 0;
    for (;;) {
        if (isStopped(cancel, sink)) {
            *detail = "cancelled";
            return kParseErrorCancelled;
        }
        const qint64 got = in.read(buf.data(), buf.size());
        if (got < 0) {
            *detail = "cannot read text file";
            return kParseErrorInvalid;
        }
        utf8Text.clear();
        if (got == 0) {
            decoder.finish(&utf8Text);
            if (!utf8Text.empty()) {
                emitter.add(utf8Text.data(), utf8Text.size(), done);
            }
            break;
        }
        done += got;
        decoder.add(buf.constData(), static_cast<std::size_t>(got), &utf8Text);
        if (!emitter.add(utf8Text.data(), utf8Text.size(), done)) {
            break;
        }
    }
    emitter.finish(done);
    if (emitter.error() != kParseOk) {
        *detail = emitter.detail();
    }
    return emitter.error();
}
