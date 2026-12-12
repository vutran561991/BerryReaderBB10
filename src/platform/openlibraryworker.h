#ifndef BERRYREADER_PLATFORM_OPENLIBRARYWORKER_H
#define BERRYREADER_PLATFORM_OPENLIBRARYWORKER_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>

#include <vector>

#include "core/metadatapolicy.h"
#include "core/openlibrary.h"
#include "database.h"
#include "storagepaths.h"

class OpenLibraryClient;

/**
 * The part of MetadataLookup that lives on its worker QThread.
 * All network work, JSON parsing, image decoding, SQLite and file access of an Open Library
 * lookup happens here, never on the UI thread; it never touches Cascades or QML objects.
 *
 * A lookup is three requests at most, in the order of the requirements (core::planLookup):
 * the book's ISBN, then title + author, then title alone when the first search found nothing.
 * Every request goes through OpenLibraryClient (1 request/s, timeout, size cap, 429 backoff,
 * HTTPS to openlibrary.org only, cache). Only the stored title, author and ISBN are sent.
 *
 * Nothing is written to the book until apply(): preview() only reads the stored values and,
 * when the candidate has a cover, downloads it into `tmp/meta-<id>/` and makes a preview
 * thumbnail through CoverWriter (the same untrusted-image limits as a user cover). apply()
 * stores the confirmed fields through BookEditWorker::applyFetchedDetails and the cover through
 * BookEditWorker::setUserCover (cover_source "openlibrary").
 *
 * The database connection ("metadata") and the client are created on first use on this thread;
 * shutdown() releases them. Each request carries a token that only grows; a preview or apply
 * with an older token than the latest request is ignored (the caller has moved on).
 */
class OpenLibraryWorker : public QObject
{
    Q_OBJECT

public:
    /** How a lookup, preview or apply ended (the `result` of the signals). */
    enum Result {
        kOk,
        kDisabled,       ///< The network setting is off: nothing was sent.
        kNoBook,         ///< Unknown id, or the book is being processed.
        kNothingToFind,  ///< No title and no valid ISBN to search with.
        kNoResults,      ///< Every request answered, none found the book.
        kOffline,        ///< Network failure (no connection, DNS, refused).
        kTimeout,
        kTls,            ///< The secure connection failed (certificate or handshake).
        kBusy,           ///< Open Library asked to wait (429/503) beyond the retry limit.
        kBadAnswer,      ///< An answer was too large, not JSON, or a redirect left the allowed hosts.
        kServerError,    ///< Another HTTP status.
        kDatabase,       ///< A statement failed.
        kRefusedField    ///< apply(): a chosen value failed the edit rules (see `detail`).
    };

    /** @param storageRoot app data directory (StoragePaths root) */
    explicit OpenLibraryWorker(const QString &storageRoot);

    static const char *resultName(Result result);

public Q_SLOTS:
    /**
     * Looks a book up. `networkAllowed` is the user's setting at the time of the request; when
     * false nothing is sent and the answer is kDisabled. Answers with lookupFinished().
     */
    void lookup(int token, const QString &bookId, bool networkAllowed);
    /** Prepares the per-field preview of candidate `index` of the last lookup. Answers with previewReady(). */
    void preview(int token, int index);
    /**
     * Stores the chosen fields (core::fieldBit mask) of the previewed candidate and, when
     * `useCover` and a cover was downloaded, the cover. Answers with applied().
     */
    void apply(int token, int fieldMask, bool useCover);
    /** Stops the running request and removes the downloaded cover. No answer follows. */
    void cancel();
    /** Releases the client and closes the database connection. Call before the thread stops. */
    void shutdown();

Q_SIGNALS:
    /**
     * @param candidates one map per candidate, best first: title, author, isbn, language,
     *                   year, hasCover, fromIsbn, editionCount
     * @param waitSeconds for kBusy: the wait Open Library asked for (0 when unknown)
     */
    void lookupFinished(int token, int result, const QVariantList &candidates, int waitSeconds);
    /**
     * @param proposals one map per field (title, author, isbn, language): field, current,
     *                  proposed, locked, available, differs, suggested
     * @param coverPreview path of the preview thumbnail, empty when there is none
     * @param coverResult  kOk, or why the candidate's cover is not available
     */
    void previewReady(int token, int result, const QVariantList &proposals,
                      const QString &coverPreview, int coverResult);
    /**
     * @param result      the fields (kOk also when nothing changed)
     * @param coverResult the cover (kOk when stored or not asked for)
     * @param editResult  core::BookEditResult of the refused step, for the message
     */
    void applied(int token, int result, int coverResult, int editResult, const QString &bookId);

private Q_SLOTS:
    void onClientDone();

private:
    enum Phase { kIdle, kLookingUp, kFetchingCover };

    bool ensureDatabase();
    void ensureClient();
    bool readStored(berryreader::core::EditableFields *stored, QString *locked);
    void nextStep();
    void finishLookup(Result result, int waitSeconds);
    void handleLookupAnswer();
    void handleCoverAnswer();
    void sendPreview(Result coverResult);
    void clearStaging();
    static Result resultForOutcome(int outcome);

    StoragePaths m_paths;
    Database m_database;
    OpenLibraryClient *m_client;
    Phase m_phase;
    int m_token;
    QString m_bookId;
    berryreader::core::EditableFields m_stored;
    std::vector<berryreader::core::LookupStep> m_steps;
    int m_step;
    std::size_t m_searchResults;
    Result m_stepError;
    int m_waitSeconds;
    std::vector<berryreader::core::MetadataCandidate> m_candidates;
    int m_previewIndex;
    QVariantList m_proposals;
    QString m_coverFile;
    QString m_coverPreview;
};

#endif
