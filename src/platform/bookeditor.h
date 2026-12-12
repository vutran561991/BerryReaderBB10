#ifndef BERRYREADER_PLATFORM_BOOKEDITOR_H
#define BERRYREADER_PLATFORM_BOOKEDITOR_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariantMap>

class BookEditWorker;

/**
 * Manual metadata and cover of one book: the object behind the edit page.
 * Lives on the UI thread and holds only the strings the page shows. Every SQLite and file access,
 * including decoding and scaling a chosen cover image, runs on one worker QThread (BookEditWorker,
 * the same pattern as LibraryModel). The thread is started by the first request, so an app that
 * never opens the edit page has no extra thread; it is stopped in the destructor.
 *
 * One request at a time: save() and chooseCover() are refused while `busy`; load() always starts
 * over and an answer to an older request is ignored. A field the user changes is locked, so a
 * rebuild of the book's content keeps it; a user cover is kept the same way. Going back to the
 * parsed values is not done here: it needs the book file, so it is ProcessingQueue::resetBook().
 *
 * QML context object `bookEditor`: `load(bookId)`, `save(...)`, `chooseCover(path)` and the
 * properties below. After a successful save or cover change `bookUpdated(bookId)` is emitted; the
 * page's owner reads the library list again.
 */
class BookEditor : public QObject
{
    Q_OBJECT
    /** The book the page edits (empty before load()). */
    Q_PROPERTY(QString bookId READ bookId NOTIFY detailsChanged)
    /** True once the details of the book were read. */
    Q_PROPERTY(bool loaded READ loaded NOTIFY stateChanged)
    /** True while a request runs on the worker. */
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    /** The stored values (what the fields start with, and what is shown after a save). */
    Q_PROPERTY(QString title READ title NOTIFY detailsChanged)
    Q_PROPERTY(QString author READ author NOTIFY detailsChanged)
    Q_PROPERTY(QString isbn READ isbn NOTIFY detailsChanged)
    Q_PROPERTY(QString language READ language NOTIFY detailsChanged)
    /** URL of the book's thumbnail, empty when it has none. */
    Q_PROPERTY(QString coverUrl READ coverUrl NOTIFY detailsChanged)
    /** True when fields or the cover were set by hand: "reset to the book's own details" has something to do. */
    Q_PROPERTY(bool hasEdits READ hasEdits NOTIFY detailsChanged)
    /** Translated "Edited by you: title, author" (empty when nothing was edited). */
    Q_PROPERTY(QString editedSummary READ editedSummary NOTIFY detailsChanged)
    /** Translated result of the last request (validation problem, failure or success); empty when none. */
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit BookEditor(const QString &storageRoot, QObject *parent = 0);
    /** Stops the worker thread (waits for it). */
    ~BookEditor();

    QString bookId() const;
    bool loaded() const;
    bool busy() const;
    QString title() const;
    QString author() const;
    QString isbn() const;
    QString language() const;
    QString coverUrl() const;
    bool hasEdits() const;
    QString editedSummary() const;
    QString message() const;

    /** Reads the details of a book, replacing what was shown. The answer sets `loaded`. */
    Q_INVOKABLE void load(const QString &bookId);
    /**
     * Saves the four fields as typed (the worker cleans and validates them; see
     * core::cleanEditedFields). Ignored while `busy` or before `loaded`. On a refusal `message`
     * says why and nothing is stored.
     */
    Q_INVOKABLE void save(const QString &title, const QString &author, const QString &isbn,
                          const QString &language);
    /**
     * Makes the image file `picked` (JPEG, PNG or GIF; a path or a file:// URL from the picker)
     * the cover. The file is decoded and scaled on the worker; it is never changed. Ignored while
     * `busy`, before `loaded`, or for an empty path.
     */
    Q_INVOKABLE void chooseCover(const QString &picked);

Q_SIGNALS:
    void detailsChanged();
    void stateChanged();
    /** Fields or the cover of `bookId` were stored. */
    void bookUpdated(const QString &bookId);
    /** The fields were stored (not a cover change): the properties now hold the cleaned values. */
    void detailsSaved();

private Q_SLOTS:
    void onFinished(int token, int kind, int result, const QVariantMap &details);

private:
    Q_DISABLE_COPY(BookEditor)

    void ensureThread();
    void setMessage(const QString &message);
    void setBusy(bool busy);
    void apply(const QVariantMap &details);
    static QString messageFor(int result, int kind);

    QThread m_thread;
    BookEditWorker *m_worker;
    int m_token;
    bool m_loaded;
    bool m_busy;
    QString m_message;
    QString m_bookId;
    QString m_title;
    QString m_author;
    QString m_isbn;
    QString m_language;
    QString m_coverPath;
    QString m_coverSource;
    QString m_lockedFields;
};

#endif
