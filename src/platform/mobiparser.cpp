#include "mobiparser.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QThread>

#include <string>

#include "core/epubpackage.h"
#include "core/mobiunpack.h"
#include "core/palmdb.h"
#include "epubparser.h"
#include "extractlock.h"
#include "importjob.h"
#include "txtparser.h"

using namespace berryreader::core;

namespace {

/** Removes a folder when it goes out of scope, on every exit path. */
class FolderGuard
{
public:
    explicit FolderGuard(const QString &path) : m_path(path) {}
    ~FolderGuard() { ImportJob::removeTree(m_path); }

private:
    FolderGuard(const FolderGuard &);
    FolderGuard &operator=(const FolderGuard &);

    QString m_path;
};

bool isCancelled(const QAtomicInt *cancel)
{
    return cancel && int(*cancel) != 0;
}

bool onUiThread()
{
    const QCoreApplication *app = QCoreApplication::instance();
    return app && QThread::currentThread() == app->thread();
}

QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

void fail(BookParseOutcome *outcome, ParseError error, const QString &detail)
{
    outcome->error = error;
    outcome->detail = detail;
}

/** Writes the unpacked files flat into the extraction folder. */
class FolderSink : public MobiSink
{
public:
    FolderSink(const QString &folder, const QAtomicInt *cancel) : m_folder(folder), m_cancel(cancel) {}

    bool writeFile(const std::string &name, const unsigned char *data, std::size_t size)
    {
        // unpackMobi makes the names itself; anything that is not a plain file name is refused anyway.
        if (name.empty() || name[0] == '.' || name.find('/') != std::string::npos ||
            name.find('\\') != std::string::npos) {
            return false;
        }
        QFile out(m_folder + "/" + fromStd(name));
        const qint64 wanted = static_cast<qint64>(size);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
            out.write(reinterpret_cast<const char *>(data), wanted) != wanted) {
            return false;
        }
        out.close();
        return out.error() == QFile::NoError;
    }

    bool cancelled() const { return isCancelled(m_cancel); }

private:
    QString m_folder;
    const QAtomicInt *m_cancel;
};

} // namespace

MobiParser::MobiParser(const StoragePaths &paths, bool writeCover)
    : m_paths(paths)
    , m_writeCover(writeCover)
{
}

BookParseOutcome MobiParser::parse(const QString &bookFile, const QString &bookId,
                                   const QAtomicInt *cancel) const
{
    BookParseOutcome outcome;
    // libmobi parses untrusted data (and has had out-of-bounds bugs): never on the UI thread.
    if (onUiThread()) {
        fail(&outcome, kParseErrorThread, "refused on the UI thread");
        return outcome;
    }
    const QFileInfo info(bookFile);
    if (!info.isFile() || info.isSymLink()) {
        fail(&outcome, kParseErrorInvalid, "the book file is missing");
        return outcome;
    }
    const QString root = m_paths.extractDirectory(bookId);
    if (root.isEmpty()) {
        fail(&outcome, kParseErrorUnpack, "not a valid book id");
        return outcome;
    }
    // Held until this function returns (after the folder guard below is released).
    const ExtractFolderLock folderLock(bookId, cancel);
    if (!folderLock.locked()) {
        fail(&outcome, folderLock.cancelled() ? kParseErrorCancelled : kParseErrorUnpack,
             "the extract folder of this book is in use by another job");
        return outcome;
    }
    if (!ImportJob::removeTree(root) || !QDir().mkpath(root)) {
        fail(&outcome, kParseErrorUnpack, "cannot create the extraction folder");
        return outcome;
    }
    const FolderGuard guard(root);

    QElapsedTimer timer;
    timer.start();
    FolderSink sink(root, cancel);
    const QByteArray path = QFile::encodeName(bookFile);
    const MobiUnpackResult unpacked = unpackMobi(std::string(path.constData(), path.size()), &sink);
    outcome.extractMs = timer.elapsed();
    if (unpacked.error != kParseOk) {
        fail(&outcome, unpacked.error, fromStd(unpacked.detail));
        qWarning() << "[mobi] failed" << info.fileName() << parseErrorName(outcome.error) << outcome.detail;
        return outcome;
    }

    if (unpacked.flavour == kMobiFlavourPalmDoc) {
        // A plain-text book: the TXT path gives it the same paragraphs and pseudo-chapters.
        const qint64 extractMs = outcome.extractMs;
        outcome = TxtParser(m_paths, kDefaultFallbackEncoding).parse(root + "/" + fromStd(unpacked.textFile), bookId, cancel);
        outcome.extractMs = extractMs;
        if (outcome.error == kParseOk) {
            const std::string title = palmDocTitle(unpacked.databaseName);
            outcome.model.metadata.title =
                title.empty() ? titleFromFileName(info.fileName().toUtf8().constData()) : title;
        }
    } else {
        timer.restart();
        EpubParser(m_paths, m_writeCover).parsePackage(root, unpacked.packageFile, bookFile, bookId, cancel,
                                                       &outcome);
        outcome.parseMs = timer.elapsed();
    }
    if (outcome.error != kParseOk) {
        qWarning() << "[mobi] failed" << info.fileName() << mobiFlavourName(unpacked.flavour)
                   << parseErrorName(outcome.error) << outcome.detail;
        return outcome;
    }
    qDebug() << "[mobi] parsed" << info.fileName() << mobiFlavourName(unpacked.flavour)
             << "hybrid" << unpacked.hybrid << "files" << int(unpacked.files) << "skipped"
             << int(unpacked.skipped) << "chapters" << int(outcome.model.spine.size()) << "toc"
             << int(outcome.model.toc.size()) << "cover" << outcome.coverWritten
             << "unpack ms" << outcome.extractMs << "parse ms" << outcome.parseMs;
    for (std::size_t i = 0; i < outcome.model.warnings.size() && i < 10; ++i) {
        qDebug() << "[mobi] warning:" << fromStd(outcome.model.warnings[i]);
    }
    return outcome;
}
