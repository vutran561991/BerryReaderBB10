#include "bookeditor.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

#include <string>

#include "bookeditworker.h"
#include "core/metadatapolicy.h"
#include "core/rebuildpolicy.h"
#include "localpath.h"

using namespace berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

BookEditor::BookEditor(const QString &storageRoot, QObject *parent)
    : QObject(parent)
    , m_worker(new BookEditWorker(storageRoot))
    , m_token(0)
    , m_loaded(false)
    , m_busy(false)
{
    m_worker->moveToThread(&m_thread);
    // Different thread affinity, so this connection is queued.
    connect(m_worker, SIGNAL(finished(int, int, int, QVariantMap)),
            this, SLOT(onFinished(int, int, int, QVariantMap)));
}

BookEditor::~BookEditor()
{
    // A thread that never started has nothing to stop (a blocking call into it would wait forever).
    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    delete m_worker;
}

void BookEditor::ensureThread()
{
    if (!m_thread.isRunning()) {
        m_thread.start(QThread::LowPriority);
    }
}

QString BookEditor::bookId() const
{
    return m_bookId;
}

bool BookEditor::loaded() const
{
    return m_loaded;
}

bool BookEditor::busy() const
{
    return m_busy;
}

QString BookEditor::title() const
{
    return m_title;
}

QString BookEditor::author() const
{
    return m_author;
}

QString BookEditor::isbn() const
{
    return m_isbn;
}

QString BookEditor::language() const
{
    return m_language;
}

QString BookEditor::coverUrl() const
{
    return m_coverPath.isEmpty() ? QString() : QUrl::fromLocalFile(m_coverPath).toString();
}

bool BookEditor::hasEdits() const
{
    // A cover chosen by the user or fetched from Open Library is kept by a rebuild.
    return hasLockedFields(utf8(m_lockedFields)) || isCoverProtected(utf8(m_coverSource));
}

QString BookEditor::editedSummary() const
{
    if (!hasEdits()) {
        return QString();
    }
    const std::string locked = utf8(m_lockedFields);
    QStringList names;
    if (isMetadataFieldLocked(locked, kFieldTitle)) {
        names << tr("title");
    }
    if (isMetadataFieldLocked(locked, kFieldAuthor)) {
        names << tr("author");
    }
    if (isMetadataFieldLocked(locked, kFieldIsbn)) {
        names << tr("ISBN");
    }
    if (isMetadataFieldLocked(locked, kFieldLanguage)) {
        names << tr("language");
    }
    if (isCoverProtected(utf8(m_coverSource))) {
        names << tr("cover");
    }
    return tr("Edited by you: %1. A rebuild keeps these.").arg(names.join(", "));
}

QString BookEditor::message() const
{
    return m_message;
}

void BookEditor::setMessage(const QString &message)
{
    if (message != m_message) {
        m_message = message;
        emit stateChanged();
    }
}

void BookEditor::setBusy(bool busy)
{
    if (busy != m_busy) {
        m_busy = busy;
        emit stateChanged();
    }
}

void BookEditor::apply(const QVariantMap &details)
{
    m_bookId = details.value("id").toString();
    m_title = details.value("title").toString();
    m_author = details.value("author").toString();
    m_isbn = details.value("isbn").toString();
    m_language = details.value("language").toString();
    m_coverPath = details.value("cover").toString();
    m_coverSource = details.value("coverSource").toString();
    m_lockedFields = details.value("lockedFields").toString();
    emit detailsChanged();
}

void BookEditor::load(const QString &bookId)
{
    ensureThread();
    ++m_token;   // an answer to an older request is ignored from now on
    m_loaded = false;
    m_message.clear();
    apply(QVariantMap());
    m_busy = true;
    emit stateChanged();
    QMetaObject::invokeMethod(m_worker, "load", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(QString, bookId));
}

void BookEditor::save(const QString &title, const QString &author, const QString &isbn,
                      const QString &language)
{
    if (m_busy || !m_loaded) {
        return;
    }
    setMessage(QString());
    setBusy(true);
    QMetaObject::invokeMethod(m_worker, "save", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(QString, m_bookId), Q_ARG(QString, title),
                              Q_ARG(QString, author), Q_ARG(QString, isbn),
                              Q_ARG(QString, language));
}

void BookEditor::chooseCover(const QString &picked)
{
    // The same file:// handling as ProcessingQueue::importFile.
    const QString path = localPathFromPickerValue(picked);
    if (m_busy || !m_loaded || path.isEmpty()) {
        return;
    }
    setMessage(QString());
    setBusy(true);
    QMetaObject::invokeMethod(m_worker, "chooseCover", Qt::QueuedConnection, Q_ARG(int, m_token),
                              Q_ARG(QString, m_bookId), Q_ARG(QString, path));
}

QString BookEditor::messageFor(int result, int kind)
{
    switch (static_cast<BookEditResult>(result)) {
    case kEditOk:
        return kind == BookEditWorker::kCover ? tr("The cover was changed.")
             : kind == BookEditWorker::kSave ? tr("The details were saved.") : QString();
    case kEditNoSuchBook:
        return tr("This book is not in the library.");
    case kEditBookBusy:
        return tr("The book is being processed. Try again when it is ready.");
    case kEditBadTitle:
        return tr("Enter a title.");
    case kEditBadIsbn:
        return tr("The ISBN is not valid. Use 10 or 13 digits, with or without hyphens.");
    case kEditBadLanguage:
        return tr("The language must be a short code such as en or vi.");
    case kEditBadImage:
        return tr("This image cannot be used. Choose a JPEG, PNG or GIF file smaller than 20 MB.");
    case kEditDatabase:
        return tr("The library database could not be updated.");
    case kEditFiles:
        return tr("The cover could not be saved.");
    }
    return tr("The change could not be saved.");
}

void BookEditor::onFinished(int token, int kind, int result, const QVariantMap &details)
{
    if (token != m_token) {
        return;   // the page moved on to another book
    }
    const bool ok = result == kEditOk;
    if (kind == BookEditWorker::kLoad) {
        m_loaded = ok;
        if (ok) {
            apply(details);
        }
    } else if (!details.isEmpty()) {
        apply(details);   // the stored values after the request, also after a refusal
    }
    m_busy = false;
    m_message = messageFor(result, kind);
    emit stateChanged();
    if (ok && kind != BookEditWorker::kLoad) {
        qDebug() << "[edit] stored kind" << kind << "id" << m_bookId.left(8);
        emit bookUpdated(m_bookId);
        if (kind == BookEditWorker::kSave) {
            emit detailsSaved();
        }
    }
}
