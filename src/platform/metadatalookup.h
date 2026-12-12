#ifndef BERRYREADER_PLATFORM_METADATALOOKUP_H
#define BERRYREADER_PLATFORM_METADATALOOKUP_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QVariantList>

class OpenLibraryWorker;
class PreferenceRepository;

/**
 * Opt-in Open Library lookup of one book: the object behind the
 * lookup page, QML context object `metadataLookup`. Lives on the UI thread and only holds what
 * the page shows; the requests, JSON parsing, image decoding and SQLite work run on one worker
 * QThread (OpenLibraryWorker).
 *
 * Privacy: the setting `enabled` is off by default and stored in `preferences`
 * ("metadata.openlibrary"). No request is ever made unless it is on AND the user started a
 * lookup; the worker thread (and its network access manager) does not exist before the first
 * lookup. Turning the setting off cancels a running lookup.
 *
 * Flow: lookup(bookId) -> `candidates`; choose(index) -> `proposals` (current vs proposed per
 * field, locked fields marked and never pre-selected) and a cover preview; apply(...) stores only
 * the fields the user ticked, through the same cleaning as a manual edit, then emits
 * bookUpdated(). Nothing is written before apply().
 */
class MetadataLookup : public QObject
{
    Q_OBJECT
    /** The user's setting: true when Open Library lookups are allowed. Off by default. */
    Q_PROPERTY(bool enabled READ enabled NOTIFY settingChanged)
    /** True while a lookup, preview or apply runs. */
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    /** Translated state or result of the last request; empty when none. */
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    /** Candidates of the last lookup, best first (maps: title, author, isbn, language, year, hasCover, fromIsbn, editionCount). */
    Q_PROPERTY(QVariantList candidates READ candidates NOTIFY candidatesChanged)
    /** True once the preview of the chosen candidate is ready. */
    Q_PROPERTY(bool previewReady READ previewReady NOTIFY previewChanged)
    /** One map per field (field, current, proposed, locked, available, differs, suggested). */
    Q_PROPERTY(QVariantList proposals READ proposals NOTIFY previewChanged)
    /** URL of the proposed cover's preview thumbnail; empty when the candidate has no usable cover. */
    Q_PROPERTY(QString coverPreviewUrl READ coverPreviewUrl NOTIFY previewChanged)
    /** Translated reason the proposed cover is not shown (empty when it is, or there is none). */
    Q_PROPERTY(QString coverNote READ coverNote NOTIFY previewChanged)

public:
    /** @param storageRoot app data directory (StoragePaths root) */
    explicit MetadataLookup(const QString &storageRoot, QObject *parent = 0);
    /** Stops the worker thread (waits for it). */
    ~MetadataLookup();

    /**
     * Reads the stored setting. Call once at startup on the UI thread.
     * @param preferences repository on the UI thread's connection, or 0 when the database
     *                    failed to open (the setting then stays off and cannot be turned on)
     */
    void initialize(PreferenceRepository *preferences);

    bool enabled() const;
    bool busy() const;
    QString message() const;
    QVariantList candidates() const;
    bool previewReady() const;
    QVariantList proposals() const;
    QString coverPreviewUrl() const;
    QString coverNote() const;

    /** Turns Open Library lookups on or off (stored at once). Off cancels a running lookup. */
    Q_INVOKABLE void setEnabled(bool enabled);
    /** Looks a library book up. Ignored when the setting is off or a request runs. */
    Q_INVOKABLE void lookup(const QString &bookId);
    /** Shows the per-field preview of candidate `index` (and loads its cover). */
    Q_INVOKABLE void choose(int index);
    /** Stores the ticked fields of the previewed candidate (and its cover when `cover`). */
    Q_INVOKABLE void apply(bool title, bool author, bool isbn, bool language, bool cover);
    /** Stops a running lookup and forgets the candidates (the page was left). */
    Q_INVOKABLE void cancel();

Q_SIGNALS:
    void settingChanged();
    void stateChanged();
    void candidatesChanged();
    void previewChanged();
    /** Fields or the cover of `bookId` were stored: lists and the edit page read it again. Also
     *  sent for an apply that ended after cancel() or a new lookup (only its message is dropped). */
    void bookUpdated(const QString &bookId);
    /** apply() ended (stored, unchanged or refused; `message` says which). */
    void applyFinished(const QString &bookId, bool ok);

private Q_SLOTS:
    void onLookupFinished(int token, int result, const QVariantList &candidates, int waitSeconds);
    void onPreviewReady(int token, int result, const QVariantList &proposals,
                        const QString &coverPreview, int coverResult);
    void onApplied(int token, int result, int coverResult, int editResult, const QString &bookId);

private:
    Q_DISABLE_COPY(MetadataLookup)

    void ensureThread();
    void setBusy(bool busy, const QString &message);
    void clearPreview();
    static QString textFor(int result, int waitSeconds);

    QThread m_thread;
    OpenLibraryWorker *m_worker;
    PreferenceRepository *m_preferences;
    bool m_enabled;
    bool m_busy;
    bool m_searching;
    int m_token;
    QString m_bookId;
    QString m_message;
    QVariantList m_candidates;
    bool m_previewReady;
    QVariantList m_proposals;
    QString m_coverPreview;
    QString m_coverNote;
};

#endif
