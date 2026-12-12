#include "bookeditworker.h"

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImageReader>

#include <string>

#include "bookrepository.h"
#include "core/importpolicy.h"
#include "core/metadatamerge.h"
#include "core/rebuildpolicy.h"
#include "coverwriter.h"
#include "importjob.h"

using namespace berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

/** Reads the row of a book and applies the id, existence and "not being processed" checks. */
BookEditResult findEditableBook(const QString &connectionName, const QString &bookId,
                                BookRecord *record, QString *error)
{
    if (!isValidBookId(utf8(bookId))) {
        *error = "not a book id";
        return kEditNoSuchBook;
    }
    bool found = false;
    if (!BookRepository(connectionName).findById(bookId, &found, record, error)) {
        return kEditDatabase;
    }
    if (!found) {
        *error = "no such book";
        return kEditNoSuchBook;
    }
    if (!isBookEditable(record->state)) {
        *error = "the book is being processed";
        return kEditBookBusy;
    }
    return kEditOk;
}

/** Replaces `target` by `source` (the old file is removed first: QFile::rename does not overwrite). */
bool moveOver(const QString &source, const QString &target)
{
    QFile::remove(target);
    return QFile::rename(source, target);
}

} // namespace

BookEditWorker::BookEditWorker(const QString &storageRoot)
    : QObject(0)
    , m_paths(storageRoot)
    , m_database("edit")
{
}

bool BookEditWorker::ensureDatabase(QString *error)
{
    return m_database.isOpen() || m_database.open(m_paths.databaseFile(), error);
}

QVariantMap BookEditWorker::readDetails(const StoragePaths &paths, const QString &connectionName,
                                        const QString &bookId, BookEditResult *result,
                                        QString *error)
{
    QVariantMap map;
    if (!isValidBookId(utf8(bookId))) {
        *result = kEditNoSuchBook;
        return map;
    }
    BookRecord record;
    bool found = false;
    if (!BookRepository(connectionName).findById(bookId, &found, &record, error)) {
        *result = kEditDatabase;
        return map;
    }
    if (!found) {
        *result = kEditNoSuchBook;
        return map;
    }
    const QString thumbnail = paths.thumbnailFile(bookId);
    map.insert("id", record.id);
    map.insert("title", record.title);
    map.insert("author", record.author);
    map.insert("isbn", record.isbn);
    map.insert("language", record.language);
    map.insert("state", QString::fromLatin1(bookStateName(record.state)));
    map.insert("coverSource", record.coverSource);
    map.insert("lockedFields", record.metadataLockedFields);
    map.insert("cover", !thumbnail.isEmpty() && QFileInfo(thumbnail).isFile() ? thumbnail : QString());
    *result = kEditOk;
    return map;
}

BookEditResult BookEditWorker::saveDetails(const QString &connectionName, const QString &bookId,
                                           const QString &title, const QString &author,
                                           const QString &isbn, const QString &language,
                                           QString *error)
{
    BookRecord record;
    BookEditResult result = findEditableBook(connectionName, bookId, &record, error);
    if (result != kEditOk) {
        return result;
    }

    EditableFields typed;
    typed.title = utf8(title);
    typed.author = utf8(author);
    typed.isbn = utf8(isbn);
    typed.language = utf8(language);
    EditableFields clean;
    result = cleanEditedFields(typed, &clean);
    if (result != kEditOk) {
        *error = QString("rejected: %1").arg(QString::fromLatin1(bookEditResultName(result)));
        return result;
    }

    // Compared in clean form, so a stored value that only differs in form (hyphens in an ISBN,
    // a double space) is no change: an unchanged Save neither writes nor locks.
    EditableFields stored;
    stored.title = utf8(record.title);
    stored.author = utf8(record.author);
    stored.isbn = utf8(record.isbn);
    stored.language = utf8(record.language);
    const EditableFields before = cleanStoredFields(stored);
    if (!hasEditedChanges(before, clean)) {
        return kEditOk;   // nothing changed: no write, no lock
    }
    const std::string locked = lockEditedFields(utf8(record.metadataLockedFields), before, clean);
    if (!BookRepository(connectionName).updateEditedDetails(
            bookId, fromUtf8(clean.title), fromUtf8(clean.author), fromUtf8(clean.isbn),
            fromUtf8(clean.language), fromUtf8(locked), error)) {
        return kEditDatabase;
    }
    return kEditOk;
}

BookEditResult BookEditWorker::applyFetchedDetails(const QString &connectionName,
                                                   const QString &bookId,
                                                   const EditableFields &candidate,
                                                   unsigned chosenMask, QString *error)
{
    BookRecord record;
    BookEditResult result = findEditableBook(connectionName, bookId, &record, error);
    if (result != kEditOk) {
        return result;
    }
    EditableFields stored;
    stored.title = utf8(record.title);
    stored.author = utf8(record.author);
    stored.isbn = utf8(record.isbn);
    stored.language = utf8(record.language);
    EditableFields merged;
    result = mergeChosenFields(stored, candidate, chosenMask, &merged);
    if (result != kEditOk) {
        *error = QString("rejected: %1").arg(QString::fromLatin1(bookEditResultName(result)));
        return result;
    }
    // Compared in clean form, like saveDetails: only a real change writes and locks.
    const EditableFields before = cleanStoredFields(stored);
    if (!hasEditedChanges(before, merged)) {
        return kEditOk;
    }
    const std::string locked = lockEditedFields(utf8(record.metadataLockedFields), before, merged);
    if (!BookRepository(connectionName).updateFetchedDetails(
            bookId, fromUtf8(merged.title), fromUtf8(merged.author), fromUtf8(merged.isbn),
            fromUtf8(merged.language), fromUtf8(locked), error)) {
        return kEditDatabase;
    }
    return kEditOk;
}

BookEditResult BookEditWorker::setUserCover(const StoragePaths &paths, const QString &connectionName,
                                            const QString &bookId, const QString &imageFile,
                                            QString *error, const QString &coverSource)
{
    BookRecord record;
    const BookEditResult found = findEditableBook(connectionName, bookId, &record, error);
    if (found != kEditOk) {
        return found;
    }

    // The file is untrusted: size, format and pixel count are checked before it is decoded.
    const QFileInfo info(imageFile);
    if (imageFile.isEmpty() || !info.isFile() || !isAcceptableCoverFileSize(info.size())) {
        *error = "the image file is missing, empty or too large";
        return kEditBadImage;
    }
    const QByteArray format = QImageReader(imageFile).format();
    if (!isAcceptableCoverFormat(std::string(format.constData()))) {
        *error = "the image is not a JPEG, PNG or GIF file";
        return kEditBadImage;
    }

    const QString staging = paths.coverStagingDirectory(bookId);
    const QString coverDir = paths.coverDirectory(bookId);
    if (staging.isEmpty() || coverDir.isEmpty()) {
        *error = "no cover path";
        return kEditNoSuchBook;
    }
    ImportJob::removeTree(staging);
    if (!QDir().mkpath(staging) || !QDir().mkpath(coverDir)) {
        *error = "cannot create the cover folders";
        return kEditFiles;
    }
    const QString newCover = staging + "/cover.jpg";
    const QString newThumb = staging + "/thumb.jpg";
    QString writeError;
    if (!CoverWriter::write(imageFile, newCover, newThumb, &writeError, format)) {
        ImportJob::removeTree(staging);
        *error = "cover not written: " + writeError;
        return kEditBadImage;
    }
    // Thumbnail first: the list shows it, so a failure between the two moves leaves a matching
    // thumbnail and an older full-size cover, never the reverse.
    if (!moveOver(newThumb, paths.thumbnailFile(bookId)) ||
        !moveOver(newCover, paths.coverFile(bookId))) {
        ImportJob::removeTree(staging);
        *error = "cannot move the new cover into place";
        return kEditFiles;
    }
    ImportJob::removeTree(staging);
    if (!BookRepository(connectionName).updateCoverSource(bookId, coverSource, error)) {
        return kEditDatabase;
    }
    return kEditOk;
}

void BookEditWorker::answer(int token, Kind kind, BookEditResult result, const QString &bookId)
{
    QVariantMap details;
    QString error;
    BookEditResult readResult = kEditOk;
    if (m_database.isOpen()) {
        details = readDetails(m_paths, m_database.connectionName(), bookId, &readResult, &error);
    }
    emit finished(token, kind, result, details);
}

void BookEditWorker::load(int token, const QString &bookId)
{
    QString error;
    if (!ensureDatabase(&error)) {
        qWarning() << "[edit] cannot open the database:" << error;
        emit finished(token, kLoad, kEditDatabase, QVariantMap());
        return;
    }
    BookEditResult result = kEditOk;
    const QVariantMap details = readDetails(m_paths, m_database.connectionName(), bookId, &result, &error);
    if (result != kEditOk) {
        qWarning() << "[edit] cannot read the book:" << bookEditResultName(result) << error;
    }
    emit finished(token, kLoad, result, details);
}

void BookEditWorker::save(int token, const QString &bookId, const QString &title,
                          const QString &author, const QString &isbn, const QString &language)
{
    QString error;
    BookEditResult result = kEditDatabase;
    if (ensureDatabase(&error)) {
        result = saveDetails(m_database.connectionName(), bookId, title, author, isbn, language, &error);
    }
    if (result != kEditOk) {
        // The text the user typed is never logged.
        qWarning() << "[edit] details not saved:" << bookEditResultName(result) << error;
    }
    answer(token, kSave, result, bookId);
}

void BookEditWorker::chooseCover(int token, const QString &bookId, const QString &imageFile)
{
    QString error;
    BookEditResult result = kEditDatabase;
    if (ensureDatabase(&error)) {
        result = setUserCover(m_paths, m_database.connectionName(), bookId, imageFile, &error);
    }
    if (result != kEditOk) {
        qWarning() << "[edit] cover not set:" << bookEditResultName(result) << error;
    }
    answer(token, kCover, result, bookId);
}

void BookEditWorker::shutdown()
{
    m_database.close();
}
