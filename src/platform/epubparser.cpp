#include "epubparser.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <set>
#include <string>
#include <vector>

#include "bookextractor.h"
#include "core/epubpackage.h"
#include "core/zippolicy.h"
#include "coverwriter.h"
#include "epubxml.h"
#include "extractlock.h"
#include "importjob.h"

using namespace berryreader::core;

namespace {

/** More files than the ZIP limit allows (5,000) are never listed. */
const int kMaxListedFiles = 20000;

/** Removes a folder when it goes out of scope, on every exit path. */
class FolderGuard
{
public:
    explicit FolderGuard(const QString &path) : m_path(path) {}
    ~FolderGuard() { ImportJob::removeTree(m_path); }

private:
    QString m_path;
};

bool isCancelled(const QAtomicInt *cancel)
{
    return cancel && int(*cancel) != 0;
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

/** Archive paths of all regular files below `root` (symbolic links are not listed). */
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

} // namespace

EpubParser::EpubParser(const StoragePaths &paths, bool writeCover)
    : m_paths(paths)
    , m_writeCover(writeCover)
{
}

BookParseOutcome EpubParser::parse(const QString &bookFile, const QString &bookId,
                                   const QAtomicInt *cancel) const
{
    BookParseOutcome outcome;
    // Held until this function returns (the folder guard below is released first): a build of the
    // same book's BBIF must not empty the folder while it is in use.
    const ExtractFolderLock folderLock(bookId, cancel);
    BookExtractOutcome extracted;
    if (!folderLock.locked()) {
        extracted.error = folderLock.cancelled() ? kZipErrorCancelled : kZipErrorWrite;
        extracted.detail = "the extract folder of this book is in use by another job";
    } else {
        extracted = BookExtractor(m_paths).extractEpub(bookFile, bookId, cancel);
    }
    outcome.extractMs = extracted.extractMs;
    if (extracted.error != kZipOk) {
        outcome.error = parseErrorForZip(extracted.error);
        outcome.detail = extracted.detail;
        return outcome;
    }
    // The raw tree is only needed while this function runs: always remove it, whatever happens below.
    const FolderGuard guard(extracted.directory);

    QElapsedTimer timer;
    timer.start();
    parseTree(extracted.directory, bookFile, bookId, cancel, &outcome);
    outcome.parseMs = timer.elapsed();
    if (outcome.error != kParseOk) {
        qWarning() << "[epub] failed" << QFileInfo(bookFile).fileName()
                   << parseErrorName(outcome.error) << outcome.detail;
        return outcome;
    }
    qDebug() << "[epub] parsed" << QFileInfo(bookFile).fileName() << "chapters"
             << int(outcome.model.spine.size()) << "toc" << int(outcome.model.toc.size())
             << "cover" << outcome.coverWritten << "warnings" << int(outcome.model.warnings.size())
             << "extract ms" << outcome.extractMs << "parse ms" << outcome.parseMs;
    for (std::size_t i = 0; i < outcome.model.warnings.size() && i < 10; ++i) {
        qDebug() << "[epub] warning:" << fromStd(outcome.model.warnings[i]);
    }
    return outcome;
}

void EpubParser::parseTree(const QString &root, const QString &bookFile, const QString &bookId,
                           const QAtomicInt *cancel, BookParseOutcome *outcome) const
{
    QString error;
    std::string rootfile;
    if (!epubxml::readContainer(root + "/META-INF/container.xml", &rootfile, &error)) {
        outcome->error = kParseErrorInvalid;
        outcome->detail = error;
        return;
    }
    std::string opfPath;
    if (!resolveHref(std::string(), rootfile, &opfPath, 0)) {
        outcome->error = kParseErrorInvalid;
        outcome->detail = "the package path in container.xml is not usable";
        return;
    }
    parsePackage(root, opfPath, bookFile, bookId, cancel, outcome);
}

void EpubParser::parsePackage(const QString &root, const std::string &opfPath,
                              const QString &bookFile, const QString &bookId,
                              const QAtomicInt * /* cancel: the light parse has no long loop */, BookParseOutcome *outcome) const
{
    QString error;
    PackageInput input;
    input.fileName = toStd(QFileInfo(bookFile).fileName());
    input.opfPath = opfPath;
    if (!epubxml::readOpf(root + "/" + fromStd(input.opfPath), &input.opf, &error)) {
        outcome->error = kParseErrorInvalid;
        outcome->detail = "package document: " + error;
        return;
    }
    if (!error.isEmpty()) {
        qWarning() << "[epub] package document is not well-formed, partial data kept:" << error;
    }

    const std::set<std::string> files = listFiles(root);
    input.files = &files;

    // The EPUB 3 navigation document first, the EPUB 2 NCX when it is missing or empty.
    const std::string navPath = navDocumentPath(input.opf, input.opfPath);
    if (!navPath.empty() && files.count(navPath) != 0 &&
        epubxml::readNav(root + "/" + fromStd(navPath), &input.toc, &error)) {
        input.tocPath = navPath;
    } else {
        input.toc.clear();
        const std::string ncxPath = ncxDocumentPath(input.opf, input.opfPath);
        if (!ncxPath.empty() && files.count(ncxPath) != 0 &&
            epubxml::readNcx(root + "/" + fromStd(ncxPath), &input.toc, &error)) {
            input.tocPath = ncxPath;
        } else {
            input.toc.clear();
        }
    }

    BookModel &model = outcome->model;
    const ParseError built = buildBookModel(input, &model);
    if (built != kParseOk) {
        outcome->error = built;
        outcome->detail = "the reading order has no readable chapter";
        return;
    }

    if (m_writeCover && !model.cover.href.empty()) {
        QString coverError;
        outcome->coverWritten = CoverWriter::write(root + "/" + fromStd(model.cover.href),
                                                   m_paths.coverFile(bookId),
                                                   m_paths.thumbnailFile(bookId), &coverError);
        if (!outcome->coverWritten) {
            // A book without a usable cover is still a book.
            ImportJob::removeTree(m_paths.coverDirectory(bookId));
            model.warnings.push_back("cover not written: " + toStd(coverError));
        }
    }
}
