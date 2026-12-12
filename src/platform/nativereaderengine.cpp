#include "nativereaderengine.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QUrl>
#ifdef BR_DEVTOOLS
#include <QtCore/QDebug>
#endif

#include "bbifhtml.h"
#include "core/bbifwriter.h"
#include "core/fontcatalog.h"
#include "core/textshaping.h"
#include "sessiontoken.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

NativeReaderEngine::NativeReaderEngine(const QString &storageRoot, const QString &bundledFontsDir,
                                       const SessionToken *session)
    : QObject(0)
    , m_session(session)
    , m_pool(0)
    , m_previewSerial(0)
    , m_previewAtlas(0)
    , m_activeToken(0)
    , m_paths(storageRoot)
    , m_shaper(utf8(bundledFontsDir))
    , m_store(m_paths)
    , m_layoutDisk(m_paths)
    , m_windowCache(&m_budget, core::kCacheLayout, kMaxCachedWindows)
    , m_glyphCache(&m_budget, core::kCacheGlyph, kMaxGlyphCacheEntries)
    , m_imageCache(&m_budget, core::kCacheImages, kMaxDecodedImages)
    , m_windowCenterChunk(0)
    , m_activeLayoutBytes(0)
    , m_activeContentBytes(0)
    , m_windowHits(0)
    , m_diskHits(0)
    , m_diskRebuilds(0)
    , m_preFrameBytes(0)
    , m_frameEpoch(1)
    , m_lastDir(1)
    , m_framesPainted(0)
    , m_framesUnchanged(0)
    , m_frameInputTag(0)
    , m_preloadFramesUsed(0)
    , m_preloadsDone(0)
    , m_preloadsAborted(0)
    , m_preloadedWindows(0)
    , m_lastLayoutMs(-1)
    , m_sampleReady(false)
    , m_sampleContentSrc(0)
    , m_sampleIndexSrc(0)
    , m_isBook(false)
    , m_chapterIndex(0)
    , m_chapterFirstBlock(0)
    , m_chapterBlockCount(0)
    , m_windowFirstChunk(0)
    , m_windowLastChunk(0)
    , m_fontId(core::kDefaultFontId)
    , m_viewportWidth(600)
    , m_viewportHeight(800)
    , m_hasContent(false)
    , m_openFail(core::kOpenFailNone)
    , m_currentPage(0)
    , m_scrollStartIdx(0)
    , m_scrollEndIdx(0)
{
}

NativeReaderEngine::~NativeReaderEngine()
{
    shutdown();
}

void NativeReaderEngine::shutdown()
{
    m_store.close();
    delete m_sampleContentSrc;
    m_sampleContentSrc = 0;
    delete m_sampleIndexSrc;
    m_sampleIndexSrc = 0;
    m_glyphCache.clearUnpinned();
    m_imageCache.clearUnpinned();
    dropWindowState();
    m_hasContent = false;
}

const core::BbifReader *NativeReaderEngine::activeReader() const
{
    return m_isBook ? (m_store.isOpen() ? &m_store.reader() : 0)
                    : (m_sampleReady ? &m_sampleReader : 0);
}

unsigned long NativeReaderEngine::activeChapterCodepoints(int spineIndex) const
{
    const std::size_t idx = spineIndex >= 0 ? static_cast<std::size_t>(spineIndex) : 0;
    if (m_isBook) {
        return idx < m_store.manifest().chapters.size()
            ? m_store.manifest().chapters[idx].codepoints : 0UL;
    }
    return idx < m_sampleManifest.chapters.size() ? m_sampleManifest.chapters[idx].codepoints : 0UL;
}

std::string NativeReaderEngine::activeChapterHash(int spineIndex) const
{
    const std::size_t idx = spineIndex >= 0 ? static_cast<std::size_t>(spineIndex) : 0;
    if (m_isBook) {
        return idx < m_store.manifest().chapters.size()
            ? m_store.manifest().chapters[idx].contentHash : std::string();
    }
    return idx < m_sampleManifest.chapters.size()
        ? m_sampleManifest.chapters[idx].contentHash : std::string();
}

std::string NativeReaderEngine::activeChapterHref(int spineIndex) const
{
    if (m_isBook && spineIndex >= 0 && spineIndex < m_chapterHrefs.size()) {
        return utf8(m_chapterHrefs.at(spineIndex));
    }
    return "sample";
}

const std::vector<core::BbifTocEntry> &NativeReaderEngine::activeToc() const
{
    return m_isBook ? m_store.toc() : m_sampleToc;
}

bool NativeReaderEngine::ensureSampleLoaded()
{
    if (m_sampleReady) {
        return true;
    }
    const QString path = QCoreApplication::applicationDirPath() + "/assets/sample.html";
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    core::BbifMemorySink sink;
    core::BbifWriter writer(&sink);
    if (!writer.begin() || !writer.beginChapter(0)) {
        return false;
    }
    std::vector<core::BbifWrittenAnchor> anchors;
    std::vector<std::string> warnings;
    const BbifHtmlChapterStats stats = BbifHtmlWalker::convertChapter(
        bytes.constData(), static_cast<std::size_t>(bytes.size()), "sample", 0, 0,
        &writer, &anchors, &warnings);
    if (!stats.ok || !writer.finish()) {
        return false;
    }
    m_sampleContentBytes.swap(sink.contentBin);
    m_sampleIndexBytes.swap(sink.contentIdx);
    m_sampleStylesBytes.swap(sink.stylesBin);
    delete m_sampleContentSrc;
    delete m_sampleIndexSrc;
    m_sampleContentSrc = new core::BbifMemorySource(m_sampleContentBytes);
    m_sampleIndexSrc = new core::BbifMemorySource(m_sampleIndexBytes);
    if (!m_sampleReader.open(m_sampleContentSrc, m_sampleIndexSrc,
                             m_sampleStylesBytes.empty() ? 0 : &m_sampleStylesBytes[0],
                             m_sampleStylesBytes.size())) {
        return false;
    }
    core::BbifChapterEntry ch;
    ch.index = 0;
    ch.href = "sample";
    ch.title = "Sample";
    ch.firstBlock = 0;
    ch.blockCount = stats.blocksWritten;
    ch.codepoints = writer.currentChapterCodepoints();
    ch.contentHash = stats.contentHash;
    m_sampleManifest = core::BbifManifest();
    m_sampleManifest.chapterCount = 1;
    m_sampleManifest.blockCount = stats.blocksWritten;
    m_sampleManifest.chapters.push_back(ch);
    m_sampleReady = true;
    return true;
}

void NativeReaderEngine::openSample(int token)
{
    if (!beginJob(token)) {
        return;
    }
    m_store.close();
    dropWindowState();
    m_imageCache.clearUnpinned();
    m_isBook = false;
    m_bookId.clear();
    m_generation = "sample";
    m_chapterHrefs = QStringList() << "sample";
    if (!ensureSampleLoaded()) {
        emit openFailed(token, "sample could not be loaded");
        return;
    }
    if (!loadChapterWindow(0, core::WindowTarget::chapterStart(), QString())) {
        emit openFailed(token, "sample layout failed");
        return;
    }
    paintAndEmit(token, "none", true);
}

void NativeReaderEngine::openBook(int token, const QVariantMap &params)
{
    if (!beginJob(token)) {
        return;
    }
    const QString bookId = params.value("bookId").toString();
    const QString generation = params.value("generation").toString();
    const QStringList chapterHrefs = params.value("chapterHrefs").toStringList();
    const int spineIndex = params.value("spineIndex").toInt();
    const bool hasBbifRestore = params.value("hasRestore").toBool();
    const unsigned long restoreBlockId =
        static_cast<unsigned long>(params.value("restoreBlockId").toULongLong());
    const unsigned long restoreCpOffset =
        static_cast<unsigned long>(params.value("restoreCpOffset").toULongLong());
    const bool atEnd = params.value("atEnd").toBool();
    const QString fragment = params.value("fragment").toString();

    // A new book starts from empty L1/L2 tiers; L3 (on disk) is keyed by book and generation.
    dropWindowState();
    m_imageCache.clearUnpinned();
    m_store.close();
    m_store.bindSession(m_session, token);
    m_isBook = true;
    m_bookId = bookId;
    m_generation = generation;
    m_chapterHrefs = chapterHrefs;

    QString err;
    if (!m_store.open(bookId, generation, &err)) {
        m_hasContent = false;
        emit openFailed(token, err);
        return;
    }
    core::WindowTarget target = core::WindowTarget::chapterStart();
    if (atEnd) {
        target = core::WindowTarget::chapterEnd();
    } else if (hasBbifRestore) {
        target = core::WindowTarget::block(restoreBlockId, restoreCpOffset);
    }
    // An empty requested chapter (SVG cover, blank page) is skipped forward, then backward when
    // nothing readable follows it: a book with any readable chapter always opens.
    if (!loadReadableChapter(spineIndex, 1, true, target, fragment, 0)) {
        m_hasContent = false;
#ifdef BR_DEVTOOLS
        // Numbers only: tells a wrong spine index from a chapter that has no content.
        qWarning("[native] openBook failed spine=%d chapters=%d atEnd=%d restore=%d kind=%d",
                 spineIndex, static_cast<int>(chapterHrefs.size()), atEnd ? 1 : 0,
                 hasBbifRestore ? 1 : 0, static_cast<int>(m_openFail));
#endif
        emit openFailed(token, QString::fromLatin1(core::openFailReason(m_openFail)));
        return;
    }
    paintAndEmit(token, "none", true);
}

void NativeReaderEngine::closeBook(int token)
{
    // Closing always runs (even when a newer session already started): it only releases state.
    m_activeToken = token;
    m_store.close();
    m_imageCache.clearUnpinned();
    m_isBook = false;
    m_bookId.clear();
    m_generation.clear();
    m_chapterHrefs.clear();
    dropWindowState();
    m_hasContent = false;
}
