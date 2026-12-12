#include "bbifformatadapters.h"

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <map>
#include <set>
#include <utility>

#include "bbifhtml.h"
#include "bbifresources.h"
#include "bbifyield.h"
#include "core/epubpackage.h"
#include "core/importpolicy.h"
#include "core/linktargets.h"
#include "core/sanitizepolicy.h"
#include "epubxml.h"

using namespace berryreader::core;

namespace {

const int kMaxListedFiles = 20000;

bool isStopped(const QAtomicInt *cancel, IBbifProgressSink *sink)
{
    return bbifStopped(cancel, sink);
}

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

std::set<std::string> listFiles(const QString &root)
{
    std::set<std::string> files;
    const QDir base(root);
    QDirIterator it(root, QDir::Files | QDir::NoSymLinks | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext() && static_cast<int>(files.size()) < kMaxListedFiles) {
        it.next();
        files.insert(toStd(base.relativeFilePath(it.filePath())));
    }
    return files;
}

bool fileContainsText(const QString &filePath, const char *needle)
{
    QFile in(filePath);
    if (!in.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray data = in.read(4 * 1024 * 1024);
    return data.contains(needle);
}

void buildTocTargets(const BookModel &model, const BbifManifest &manifest,
                     const std::vector<BbifWrittenAnchor> &anchors,
                     std::vector<BbifTocEntry> *outToc)
{
    std::map<std::string, std::size_t> hrefToChapter;
    for (std::size_t i = 0; i < manifest.chapters.size(); ++i) {
        hrefToChapter.insert(std::make_pair(manifest.chapters[i].href, i));
    }
    std::map<std::pair<unsigned long, std::string>, std::pair<unsigned long, unsigned long> > anchorMap;
    for (std::size_t i = 0; i < anchors.size(); ++i) {
        anchorMap.insert(std::make_pair(
            std::make_pair(anchors[i].chapterIndex, anchors[i].id),
            std::make_pair(anchors[i].blockId, anchors[i].codepointOffset)));
    }
    for (std::size_t i = 0; i < model.toc.size(); ++i) {
        const TocEntry &src = model.toc[i];
        const std::map<std::string, std::size_t>::const_iterator chIt = hrefToChapter.find(src.href);
        if (chIt == hrefToChapter.end()) {
            continue;
        }
        const std::size_t chIdx = chIt->second;
        BbifTocEntry dst;
        dst.level = src.level;
        dst.title = src.title.empty() ? manifest.chapters[chIdx].title : src.title;
        dst.href = src.href;
        dst.fragment = src.fragment;
        dst.chapterIndex = static_cast<unsigned long>(chIdx);
        dst.blockId = manifest.chapters[chIdx].firstBlock;
        dst.codepointOffset = 0;
        if (!src.fragment.empty()) {
            const std::map<std::pair<unsigned long, std::string>,
                           std::pair<unsigned long, unsigned long> >::const_iterator aIt =
                anchorMap.find(std::make_pair(dst.chapterIndex, src.fragment));
            if (aIt != anchorMap.end()) {
                dst.blockId = aIt->second.first;
                dst.codepointOffset = aIt->second.second;
            }
        }
        outToc->push_back(dst);
    }
}

/** The bytes of one chapter file; false when it is missing, a link, too large or unreadable. */
bool readChapterFile(const QString &unpackedRoot, const std::string &href, QByteArray *bytes)
{
    const QString path = unpackedRoot + "/" + fromStd(href);
    const QFileInfo info(path);
    QFile in(path);
    if (!info.isFile() || info.isSymLink() ||
        static_cast<qint64>(info.size()) > static_cast<qint64>(kMaxChapterSourceBytes) ||
        !in.open(QIODevice::ReadOnly)) {
        return false;
    }
    *bytes = in.readAll();
    return true;
}

/**
 * First pass over the book: walks every chapter into a writer that keeps nothing, to learn where
 * each anchor lands. It uses the same limits and the same resource writer (which remembers every
 * image) as the real pass, so both assign the same block ids.
 */
ParseError collectLinkTargets(const QString &unpackedRoot, const BookModel &model,
                              BbifResourceWriter *resources, const BbifWriter &real,
                              const QAtomicInt *cancel, IBbifProgressSink *sink,
                              LinkTargets *targets, QString *detail)
{
    BbifNullSink nothing;
    BbifWriter writer(&nothing, real.targetChunkBytes(), real.maxBlockBytes());
    if (!writer.begin()) {
        *detail = "cannot begin the link pass";
        return kParseErrorUnpack;
    }
    for (std::size_t i = 0; i < model.spine.size(); ++i) {
        if (isStopped(cancel, sink)) {
            *detail = "cancelled";
            return kParseErrorCancelled;
        }
        if (!writer.beginChapter(static_cast<unsigned long>(i))) {
            *detail = "cannot begin a chapter in the link pass";
            return kParseErrorUnpack;
        }
        QByteArray bytes;
        if (!readChapterFile(unpackedRoot, model.spine[i].href, &bytes)) {
            continue;  // the real pass warns about it
        }
        std::vector<BbifWrittenAnchor> anchors;
        const BbifHtmlChapterStats stats = BbifHtmlWalker::convertChapter(
            bytes.constData(), static_cast<std::size_t>(bytes.size()), model.spine[i].href,
            static_cast<unsigned long>(i), resources, &writer, &anchors, 0);
        if (stats.writeFailed) {
            if (resources->stopped()) {
                *detail = "cancelled";
                return kParseErrorCancelled;
            }
            *detail = "cannot write BBIF chapter blocks or images";
            return kParseErrorUnpack;
        }
        targets->add(anchors);
    }
    return kParseOk;
}

} // namespace

ParseError convertPackageToBbif(const QString &unpackedRoot, const std::string &opfPath,
                                const QString &originalFile, const QString &stagingDir,
                                const QAtomicInt *cancel, IBbifProgressSink *sink,
                                BbifWriter *writer, BbifManifest *manifest,
                                std::vector<BbifTocEntry> *outToc, QString *detail)
{
    QString error;
    PackageInput input;
    input.fileName = toStd(QFileInfo(originalFile).fileName());
    input.opfPath = opfPath;
    const QString fullOpf = unpackedRoot + "/" + fromStd(opfPath);
    if (!epubxml::readOpf(fullOpf, &input.opf, &error)) {
        *detail = "package document: " + error;
        return kParseErrorInvalid;
    }
    if (fileContainsText(fullOpf, "pre-paginated")) {
        manifest->warnings.push_back("fixed-layout EPUB degraded to reflowable BBIF");
    }
    const std::set<std::string> files = listFiles(unpackedRoot);
    input.files = &files;
    const std::string navPath = navDocumentPath(input.opf, input.opfPath);
    if (!navPath.empty() && files.count(navPath) != 0 &&
        epubxml::readNav(unpackedRoot + "/" + fromStd(navPath), &input.toc, &error)) {
        input.tocPath = navPath;
    } else {
        input.toc.clear();
        const std::string ncxPath = ncxDocumentPath(input.opf, input.opfPath);
        if (!ncxPath.empty() && files.count(ncxPath) != 0 &&
            epubxml::readNcx(unpackedRoot + "/" + fromStd(ncxPath), &input.toc, &error)) {
            input.tocPath = ncxPath;
        } else {
            input.toc.clear();
        }
    }

    BookModel model;
    const ParseError built = buildBookModel(input, &model);
    if (built != kParseOk) {
        *detail = "no readable chapters in spine";
        return built;
    }
    for (std::size_t i = 0; i < model.warnings.size() && manifest->warnings.size() < 20; ++i) {
        manifest->warnings.push_back(model.warnings[i]);
    }

    std::vector<std::string> chapterPaths;
    chapterPaths.reserve(model.spine.size());
    for (std::size_t i = 0; i < model.spine.size(); ++i) {
        chapterPaths.push_back(model.spine[i].href);
    }
    BbifResourceWriter resources(unpackedRoot, stagingDir, chapterPaths);
    resources.setYield(cancel, sink);   // a yield point between images
    // A link may point forward, to a block that is not written yet: find every anchor first.
    LinkTargets linkTargets;
    const ParseError scanned = collectLinkTargets(unpackedRoot, model, &resources, *writer,
                                                  cancel, sink, &linkTargets, detail);
    if (scanned != kParseOk) {
        return scanned;
    }
    std::vector<BbifWrittenAnchor> anchors;
    qint64 bytesDone = 0;
    const qint64 totalBytes = QFileInfo(originalFile).size();
    unsigned long nonEmptyChapters = 0;

    for (std::size_t i = 0; i < model.spine.size(); ++i) {
        if (isStopped(cancel, sink)) {
            *detail = "cancelled";
            return kParseErrorCancelled;
        }
        if (!writer->beginChapter(static_cast<unsigned long>(i))) {
            *detail = "cannot begin BBIF chapter";
            return kParseErrorUnpack;
        }
        const unsigned long firstBlock = writer->totalBlocks();
        std::string hash;
        QByteArray bytes;
        if (readChapterFile(unpackedRoot, model.spine[i].href, &bytes)) {
            bytesDone += bytes.size();
            const BbifHtmlChapterStats stats = BbifHtmlWalker::convertChapter(
                bytes.constData(), static_cast<std::size_t>(bytes.size()), model.spine[i].href,
                static_cast<unsigned long>(i), &resources, writer, &anchors, &manifest->warnings,
                &linkTargets);
            if (stats.writeFailed) {
                if (resources.stopped()) {
                    *detail = "cancelled";
                    return kParseErrorCancelled;
                }
                *detail = "cannot write BBIF chapter blocks or images";
                return kParseErrorUnpack;
            }
            if (stats.ok && stats.blocksWritten > 0) {
                ++nonEmptyChapters;
            }
            hash = stats.contentHash;
        } else {
            manifest->warnings.push_back("skipped unreadable chapter " + model.spine[i].href);
        }

        BbifChapterEntry ch;
        ch.index = static_cast<unsigned long>(i);
        ch.href = model.spine[i].href;
        ch.title = model.spine[i].title;
        ch.firstBlock = firstBlock;
        ch.blockCount = writer->totalBlocks() - firstBlock;
        ch.codepoints = writer->currentChapterCodepoints();
        ch.contentHash = hash;
        manifest->chapters.push_back(ch);

        if (sink != 0) {
            BbifCheckpoint cp;
            cp.chapterIndex = static_cast<int>(i);
            cp.totalChapters = static_cast<int>(model.spine.size());
            cp.bytesProcessed = bytesDone;
            cp.percent = progressPercent(static_cast<long long>(i + 1),
                                         static_cast<long long>(model.spine.size()));
            if (totalBytes > 0 && cp.percent == 0) {
                cp.percent = 1;
            }
            sink->onProgress(cp);
        }
    }
    if (nonEmptyChapters == 0) {
        *detail = "no chapter produced BBIF blocks";
        return kParseErrorNoContent;
    }
    manifest->resources = resources.resources();
    buildTocTargets(model, *manifest, anchors, outToc);
    return kParseOk;
}
