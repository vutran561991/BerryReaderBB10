#include "bookregistrar.h"

#include <QtCore/QDateTime>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>

#include <vector>

#include "bookmodelstore.h"
#include "bookparser.h"
#include "bookrepository.h"
#include "core/availability.h"
#include "core/importpolicy.h"
#include "core/librarypaths.h"
#include "epubparser.h"
#include "filehash.h"
#include "importjob.h"
#include "jobrepository.h"
#include "mobiparser.h"
#include "txtparser.h"

using namespace berryreader::core;

namespace {

qint64 nowSeconds()
{
    return qint64(QDateTime::currentDateTime().toTime_t());
}

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

bool stopRequested(const QAtomicInt *cancel)
{
    return cancel && int(*cancel) != 0;
}

RegisterOutcome fail(RegisterOutcome out, RegisterStatus status, const QString &detail)
{
    out.status = status;
    out.detail = detail;
    return out;
}

/** True when the file of `source` is present (a regular, unlinked file of the size registered). */
bool sourceIsPresent(const BookSourceRecord &source, const QList<LibraryFolderRecord> &folders)
{
    QString full = source.path;
    if (source.kind == QLatin1String("folder")) {
        full.clear();
        for (int i = 0; i < folders.size(); ++i) {
            if (folders.at(i).folderId == source.folderId) {
                full = folders.at(i).path + "/" + source.path;
            }
        }
    }
    const QFileInfo info(full);
    return !full.isEmpty() && info.isFile() && !info.isSymLink() &&
           evaluateAvailability(true, info.isReadable(),
                                static_cast<unsigned long long>(source.size),
                                static_cast<unsigned long long>(info.size())) == kAvailable;
}

BookSourceRecord sourceFor(const RegisterRequest &request, const QString &bookId, qint64 size,
                           qint64 mtime, const QString &sha)
{
    BookSourceRecord row;
    row.bookId = bookId;
    row.kind = request.folderId >= 0 ? "folder" : "file";
    row.folderId = request.folderId;
    row.path = request.storedPath;
    row.size = size;
    row.mtime = mtime;
    row.sha256 = sha;
    row.volumeKind = request.volumeKind;
    row.lastSeenAt = nowSeconds();
    return row;
}

/** Inserts the source row unless the same place already has one (no unique index exists). */
bool insertSourceOnce(LibraryFolderRepository *folders, const BookSourceRecord &row, QString *error)
{
    bool exists = false;
    BookSourceRecord existing;
    if (!folders->findSourceByPath(row.folderId, row.path, &exists, &existing, error)) {
        return false;
    }
    if (exists) {
        // The place is already known (a concurrent registration, or a retry): refresh it for the book it names.
        return folders->updateSourceScan(existing.sourceId, row.size, row.mtime, row.sha256,
                                         row.lastSeenAt, error);
    }
    return folders->insertSource(row, 0, error);
}

/** The light parser for a format name: metadata and cover only, no content/. */
const BookParser *lightParser(const QString &format, const EpubParser &epub, const TxtParser &txt,
                              const MobiParser &mobi)
{
    if (format == "epub") {
        return &epub;
    }
    if (format == "txt") {
        return &txt;
    }
    if (format == "mobi" || format == "prc" || format == "azw3") {
        return &mobi;
    }
    return 0;
}

/** Commits or rolls back a transaction on scope exit. */
class Transaction
{
public:
    explicit Transaction(const QString &connection)
        : m_db(QSqlDatabase::database(connection, false)), m_open(false), m_done(false)
    {
        m_open = m_db.transaction();
    }
    ~Transaction()
    {
        if (m_open && !m_done) {
            m_db.rollback();
        }
    }
    bool isOpen() const { return m_open; }
    QString lastError() const { return m_db.lastError().text(); }
    /** A failed COMMIT is rolled back here, so no half-open transaction is left on the connection. */
    bool commit()
    {
        if (!m_open || m_done) {
            return false;
        }
        if (m_db.commit()) {
            m_done = true;
            return true;
        }
        m_db.rollback();
        m_done = true;
        return false;
    }

private:
    QSqlDatabase m_db;
    bool m_open;
    bool m_done;
};

} // namespace

BookRegistrar::BookRegistrar(const StoragePaths &paths, const QString &connectionName)
    : m_paths(paths)
    , m_connection(connectionName)
{
}

RegisterOutcome BookRegistrar::registerFile(const RegisterRequest &request, const QAtomicInt *cancel,
                                            IScanThrottle *throttle)
{
    RegisterOutcome out;
    const QFileInfo info(request.absolutePath);
    if (request.absolutePath.isEmpty() || !info.exists() || !info.isFile() || info.isSymLink() ||
        !info.isReadable()) {
        return fail(out, kRegisterError, "not a readable regular file");
    }
    if (info.size() <= 0) {
        return fail(out, kRegisterError, "empty file");
    }
    const QString format = QString::fromStdString(bookFormatForName(toStd(info.fileName())));
    if (format.isEmpty()) {
        return fail(out, kRegisterError, "unsupported extension");
    }
    if (!m_paths.ensureImportLayout()) {
        return fail(out, kRegisterError, "cannot create library/ or tmp/");
    }

    // Size and mtime are read BEFORE hashing and compared AFTER: a file that changed while it was
    // hashed (size or mtime differs) is left for the next scan, never stored with a mixed state.
    const qint64 sizeBefore = qint64(info.size());
    const qint64 mtime = qint64(info.lastModified().toTime_t());
    QElapsedTimer timer;
    timer.start();
    QString sha;
    qint64 bytes = 0;
    const FileHashResult hashed = sha256File(request.absolutePath, cancel, throttle, &sha, &bytes);
    out.hashMs = timer.elapsed();
    if (hashed == kFileHashStopped) {
        return fail(out, kRegisterCancelled, "stopped while hashing");
    }
    if (hashed != kFileHashOk || bytes <= 0) {
        return fail(out, kRegisterError, "cannot read the file");
    }
    // The size read must equal the size listed: a file that grew or shrank while it was hashed is
    // left for the next scan instead of being registered with a mixed state.
    const QFileInfo after(request.absolutePath);
    if (after.size() != bytes || qint64(after.size()) != sizeBefore ||
        qint64(after.lastModified().toTime_t()) != mtime) {
        return fail(out, kRegisterError, "the file changed while it was hashed");
    }
    out.sha256 = sha;
    out.bytes = bytes;

    BookRepository books(m_connection);
    LibraryFolderRepository folders(m_connection);
    QString error;

    // A file at a known place that was re-hashed: same content, or another file now sits there.
    if (request.hasKnownSource) {
        BookRecord owner;
        bool ownerFound = false;
        if (!books.findById(request.knownSource.bookId, &ownerFound, &owner, &error)) {
            return fail(out, kRegisterError, "owner lookup: " + error);
        }
        if (ownerFound && classifyRehashedSource(toStd(owner.sha256), toStd(sha)) == kRehashSameContent) {
            if (!folders.updateSourceScan(request.knownSource.sourceId, bytes, mtime, sha,
                                          nowSeconds(), &error)) {
                return fail(out, kRegisterError, "source update: " + error);
            }
            out.status = kRegisteredUpdated;
            out.bookId = owner.id;
            return out;
        }
    }

    BookRecord known;
    bool shaKnown = false;
    if (!books.findBySha256(sha, &shaKnown, &known, &error)) {
        return fail(out, kRegisterError, "duplicate lookup: " + error);
    }
    QList<LibraryFolderRecord> folderRows;
    QList<BookSourceRecord> sources;
    bool otherPresent = false;
    int vanished = -1;
    if (shaKnown) {
        if (!folders.listFolders(&folderRows, &error) ||
            !folders.listSourcesForBook(known.id, &sources, &error)) {
            return fail(out, kRegisterError, "source lookup: " + error);
        }
        for (int i = 0; i < sources.size(); ++i) {
            const BookSourceRecord &s = sources.at(i);
            if (request.hasKnownSource && s.sourceId == request.knownSource.sourceId) {
                continue;   // the place being re-registered does not count as "another copy"
            }
            if (sourceIsPresent(s, folderRows)) {
                otherPresent = true;
            } else if (vanished < 0) {
                vanished = i;
            }
        }
    }
    const HashVerdict verdict = classifyHashedFile(shaKnown, otherPresent,
                                                   shaKnown && known.fileSize == bytes);
    if (stopRequested(cancel)) {
        return fail(out, kRegisterCancelled, "stopped before the database write");
    }

    if (verdict != kHashNewBook) {
        Transaction tx(m_connection);
        if (!tx.isOpen()) {
            return fail(out, kRegisterError, "cannot start a transaction: " + tx.lastError());
        }
        bool ok = true;
        if (request.hasKnownSource) {
            ok = folders.deleteSource(request.knownSource.sourceId, &error);
        }
        if (ok && verdict == kHashRelink && vanished >= 0) {
            // The old place is gone: its row is replaced by the new place (volume may differ).
            ok = folders.deleteSource(sources.at(vanished).sourceId, &error);
        }
        ok = ok && insertSourceOnce(&folders, sourceFor(request, known.id, bytes, mtime, sha), &error);
        if (!ok || !tx.commit()) {
            return fail(out, kRegisterError, "source write: " + (error.isEmpty() ? tx.lastError() : error));
        }
        out.status = verdict == kHashRelink ? kRegisteredRelinked : kRegisteredDuplicate;
        out.bookId = known.id;
        return out;
    }

    // A new book. The limit is checked here, right before the insert.
    const int count = books.countBooks(&error);
    if (count < 0) {
        return fail(out, kRegisterError, "book count: " + error);
    }
    if (checkBookLimit(static_cast<std::size_t>(count), 1).exceeded) {
        return fail(out, kRegisterLimit, "the library holds the most books it can");
    }

    const QString bookId = BookRepository::newBookId();
    const EpubParser epub(m_paths, true);
    const TxtParser txt(m_paths, kDefaultFallbackEncoding);
    const MobiParser mobi(m_paths, true);
    const BookParser *parser = lightParser(format, epub, txt, mobi);
    if (!parser) {
        return fail(out, kRegisterError, "no parser for format " + format);
    }
    timer.restart();
    const BookParseOutcome parsed = parser->parse(request.absolutePath, bookId, cancel);
    out.parseMs = timer.elapsed();
    if (parsed.error == kParseErrorCancelled) {
        ImportJob::removeTree(m_paths.coverDirectory(bookId));
        return fail(out, kRegisterCancelled, "stopped while reading the book");
    }

    if (parsed.error == kParseErrorThread) {
        // A programming error (the parsers refuse the UI thread), not a verdict on the book.
        return fail(out, kRegisterError, "the registration must not run on the UI thread");
    }

    BookRecord book;
    book.id = bookId;
    book.format = format;
    book.sha256 = sha;
    book.fileSize = bytes;
    book.originalName = info.fileName();
    const bool readable = parsed.error == kParseOk;
    if (readable) {
        book.state = kBookQueued;
        book.title = QString::fromUtf8(parsed.model.metadata.title.c_str());
        book.author = QString::fromUtf8(parsed.model.metadata.author.c_str());
    } else {
        // Not readable (DRM, damaged, too large): kept as a FAILED row so the next scan does not
        // read it again. Its reason is the stable parse error code, never translated text.
        book.state = kBookFailed;
        book.stateError = QString::fromLatin1(parseErrorName(parsed.error));
        qWarning() << "[register] book refused:" << parseErrorName(parsed.error);
    }

    // library/<id>/ holds only private derived data (the layout cache). It must exist for the
    // queue's BBIF commit: the builder treats a missing folder as "the book was deleted meanwhile".
    if (readable && !QDir().mkpath(m_paths.bookDirectory(bookId))) {
        ImportJob::removeTree(m_paths.coverDirectory(bookId));
        return fail(out, kRegisterError, "cannot create the private book folder");
    }
    Transaction tx(m_connection);
    if (!tx.isOpen()) {
        ImportJob::removeTree(m_paths.coverDirectory(bookId));
        ImportJob::removeTree(m_paths.bookDirectory(bookId));
        return fail(out, kRegisterError, "cannot start a transaction: " + tx.lastError());
    }
    bool ok = true;
    if (request.hasKnownSource) {
        ok = folders.deleteSource(request.knownSource.sourceId, &error);   // another file replaced it
    }
    ok = ok && books.insertBook(book, &error);
    if (ok && readable) {
        ok = BookModelStore(m_connection).saveRegisteredMetadata(bookId, parsed.model,
                                                                 parsed.coverWritten, &error);
        if (ok) {
            JobRepository jobs(m_connection);
            JobRow job;
            job.bookId = bookId;
            job.state = kBookQueued;
            job.sourceSha256 = sha;
            job.enqueueSeq = jobs.nextEnqueueSeq(&error);
            ok = job.enqueueSeq > 0 && jobs.insertJob(job, 0, &error);
        }
    }
    ok = ok && insertSourceOnce(&folders, sourceFor(request, bookId, bytes, mtime, sha), &error);
    if (!ok || !tx.commit()) {
        ImportJob::removeTree(m_paths.coverDirectory(bookId));
        ImportJob::removeTree(m_paths.bookDirectory(bookId));
        return fail(out, kRegisterError, "register write: " + (error.isEmpty() ? tx.lastError() : error));
    }
    if (!readable) {
        ImportJob::removeTree(m_paths.coverDirectory(bookId));
    }
    out.status = readable ? kRegisteredNew : kRegisteredFailedBook;
    out.bookId = bookId;
    if (!readable) {
        out.detail = QString::fromLatin1(parseErrorName(parsed.error));
    }
    return out;
}
