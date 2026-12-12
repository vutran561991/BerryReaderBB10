#ifndef BERRYREADER_PLATFORM_BOOKEDITWORKER_H
#define BERRYREADER_PLATFORM_BOOKEDITWORKER_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantMap>

#include "core/metadatapolicy.h"
#include "database.h"
#include "storagepaths.h"

/**
 * The part of the BookEditor that lives on its worker QThread (threading
 * rules): every SQLite and file access of the edit page, including decoding and scaling
 * the image a user chose as a cover, runs here, never on the UI thread. It owns the "edit"
 * database connection, opened on first use on this thread and closed by shutdown(). Results go
 * back through one queued signal; it never touches Cascades or QML objects.
 *
 * The static functions hold the logic (also called directly by the self-test with a scratch root).
 * Rules shared by all of them:
 *  - every book state may be edited: the queue activation writes only content columns;
 *  - the user's text, and an Open Library value the user confirmed, is cleaned and validated first
 *    (core::cleanEditedFields, core::cleanEditedField); nothing is trusted;
 *  - a field whose value changed is added to `books.metadata_locked_fields`, so a rebuild keeps it;
 *  - the original file of the book is never opened for writing, and the reading position is not touched.
 */
class BookEditWorker : public QObject
{
    Q_OBJECT

public:
    /** What a request was (the `kind` of finished()). */
    enum Kind { kLoad, kSave, kCover };

    /** @param storageRoot app data directory (StoragePaths root) */
    explicit BookEditWorker(const QString &storageRoot);

    /**
     * Reads what the edit page shows: a map with `id`, `title`, `author`, `isbn`, `language`,
     * `state`, `coverSource` ("none", "embedded", "openlibrary" or "user"), `lockedFields` (the
     * stored comma list) and `cover` (path of thumb.jpg when the file exists, else empty).
     * `result` is kEditNoSuchBook for an unknown or invalid id and kEditDatabase when the query
     * fails; the map is empty then.
     */
    static QVariantMap readDetails(const StoragePaths &paths, const QString &connectionName,
                                   const QString &bookId, berryreader::core::BookEditResult *result,
                                   QString *error);

    /**
     * Saves the four fields as the user typed them (cleaned and validated; see
     * core::cleanEditedFields) and locks the ones that changed. Nothing is written when nothing
     * changed. Sets `metadata_state` EDITED and `metadata_source` "user" when a write happens.
     */
    static berryreader::core::BookEditResult saveDetails(const QString &connectionName,
                                                         const QString &bookId, const QString &title,
                                                         const QString &author, const QString &isbn,
                                                         const QString &language, QString *error);

    /**
     * Makes the image `imageFile` (JPEG, PNG or GIF, at most core::kMaxUserCoverFileBytes and
     * CoverWriter::kMaxSourcePixels) the cover of the book: decodes it once with a bounded size,
     * writes cover.jpg (at most 1024 px) and thumb.jpg (at most 200 x 300) into `tmp/cover-<id>/`,
     * then moves them over the old files and sets `cover_source` to `coverSource` ("user", or
     * "openlibrary" for a cover downloaded from Open Library), so a rebuild keeps it.
     * The chosen file is only read. A refusal or a decode failure leaves the old cover untouched;
     * only a failed move (a full or read-only disk) can leave the book with the old full-size
     * cover or none, and then kEditFiles is returned.
     */
    static berryreader::core::BookEditResult setUserCover(const StoragePaths &paths,
                                                          const QString &connectionName,
                                                          const QString &bookId,
                                                          const QString &imageFile, QString *error,
                                                          const QString &coverSource = QString("user"));

    /**
     * Stores the fields of an Open Library candidate that the user confirmed:
     * `chosenMask` (core::fieldBit) selects them; every other field keeps its stored value.
     * Each chosen value goes through the same cleaning and validation as a typed edit
     * (core::mergeChosenFields, core::cleanEditedField), so a later unchanged Save of the edit
     * page writes nothing. Fields whose value changed are locked like an edit, so a rebuild keeps
     * them; `metadata_state` becomes FETCHED and `metadata_source` "openlibrary". Nothing is
     * written when nothing changed. Same refusals as saveDetails.
     */
    static berryreader::core::BookEditResult applyFetchedDetails(
        const QString &connectionName, const QString &bookId,
        const berryreader::core::EditableFields &candidate, unsigned chosenMask, QString *error);

public Q_SLOTS:
    /** Reads the details of a book. Answers with finished(token, kLoad, ...). */
    void load(int token, const QString &bookId);
    /** Saves the edited fields. Answers with finished(token, kSave, ...) and the stored details. */
    void save(int token, const QString &bookId, const QString &title, const QString &author,
              const QString &isbn, const QString &language);
    /** Sets a cover from an image file. Answers with finished(token, kCover, ...) and the stored details. */
    void chooseCover(int token, const QString &bookId, const QString &imageFile);

    /** Closes the database connection on this thread. Call before the thread stops. */
    void shutdown();

Q_SIGNALS:
    /**
     * Answer to a request.
     * @param kind    Kind of the request
     * @param result  core::BookEditResult (kEditOk when it worked)
     * @param details readDetails() map of the book after the request (empty when it cannot be read)
     */
    void finished(int token, int kind, int result, const QVariantMap &details);

private:
    bool ensureDatabase(QString *error);
    /** Reads the details after a request and sends finished(). */
    void answer(int token, Kind kind, berryreader::core::BookEditResult result, const QString &bookId);

    StoragePaths m_paths;
    Database m_database;
};

#endif
