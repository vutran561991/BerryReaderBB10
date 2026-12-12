#ifndef BERRYREADER_PLATFORM_STORAGEPATHS_H
#define BERRYREADER_PLATFORM_STORAGEPATHS_H

#include <QtCore/QString>
#include <string>

/**
 * The single place that builds storage paths. No other code joins
 * storage paths by hand. Only the paths the app needs exist.
 *
 * Layout inside the shared documents folder (user-visible, writable by other apps
 * and a PC, so everything below it is untrusted and validated, see BbifFolderAudit):
 *   BBIF/<bookId>/<generation>/      the committed BBIF generations
 *   BBIF/.staging/<bookId>/          BBIF under construction, on the same file system as the
 *                                    generations so the final move is one atomic rename
 *
 * Layout inside the app data directory:
 *   db/berryreader.sqlite            the database (never regenerable cache)
 *   library/<bookId>/original/<file> read-only copy of a book imported by the old copy path (kept until
 *                                    the queue removes it; books of library folders stay in place)
 *   library/<bookId>/content/        no longer written; only a folder left by an older
 *                                    version can exist, and deleting the book removes it
 *   covers/<bookId>/cover.jpg, thumb.jpg  cover and grid thumbnail (regenerable; a user-chosen
 *                                    cover is never touched by cache cleanup)
 *   tmp/import-<uuid>/               import staging; removed on success, failure or next start
 *   tmp/extract-<bookId>/            raw ZIP extraction of a book; removed on failure or next start
 *   tmp/cover-<bookId>/              a user-chosen cover while it is being written
 *   fonts/<fontId>/font.ttf|otf      a custom font imported by the user (never cache)
 *   tmp/font-<fontId>/               a custom font while it is being written
 *
 * Book and staging IDs are checked (core/importpolicy isValidBookId) before they become
 * part of a path, font IDs by core::isCustomFontId; an invalid ID gives an empty path, which
 * callers must treat as an error.
 */
class StoragePaths
{
public:
    /**
     * Uses `root` as the app data directory (tests pass a scratch folder). The shared documents
     * root is defaultSharedRoot() when `root` is defaultRoot() (the running app), otherwise
     * `<root>/shared`, so a scratch root keeps the BBIF folder inside itself.
     */
    explicit StoragePaths(const QString &root);
    /** Explicit shared documents root (a test of the shared layout). */
    StoragePaths(const QString &root, const QString &sharedRoot);

    /** The app data directory of the running app: `<sandbox working directory>/data`. */
    static QString defaultRoot();
    /**
     * The shared documents folder of the app: `<sandbox working directory>/shared/documents/BerryReader`
     * (the path debuglog.cpp already uses, wrapped here once; no SDK call gives a better one).
     */
    static QString defaultSharedRoot();

    QString root() const;
    /** The shared documents folder that holds BBIF/ (see the layout above). */
    QString sharedRoot() const;
    /** `<shared>/BBIF`: base of every generation and of the staging folders. */
    QString bbifRoot() const;
    /** `<shared>/BBIF/.staging`: every BBIF under construction. */
    QString bbifStagingRoot() const;
    /** `<shared>/BBIF/<bookId>`, or an empty string when `bookId` is not a UUID text. */
    QString bbifBookDirectory(const QString &bookId) const;
    /** Folder holding the database file. */
    QString databaseDirectory() const;
    /** The SQLite database file. */
    QString databaseFile() const;

    /** `library/`: one folder per book. */
    QString libraryDirectory() const;
    /** `library/<bookId>`, or an empty string when `bookId` is not a UUID text. */
    QString bookDirectory(const QString &bookId) const;
    /** `library/<bookId>/original`, or an empty string when `bookId` is not a UUID text. */
    QString originalDirectory(const QString &bookId) const;

    /** `tmp/`: staging only; everything in it may be deleted at startup. */
    QString tmpDirectory() const;
    /** `tmp/import-<stagingId>`, or an empty string when `stagingId` is not a UUID text. */
    QString stagingDirectory(const QString &stagingId) const;
    /**
     * `tmp/extract-<bookId>`: the raw ZIP extraction of one book, staging only. Empty
     * when `bookId` is not a UUID text.
     */
    QString extractDirectory(const QString &bookId) const;

    /** `<shared>/BBIF/<bookId>`: BBIF immutable generation directories (shared, untrusted), or "" when invalid. */
    QString optimizedDirectory(const QString &bookId) const;
    /** `<shared>/BBIF/<bookId>/<generation>`, or "" when bookId or generation is invalid. */
    QString optimizedGenerationDirectory(const QString &bookId, const QString &generation) const;
    /** `library/<bookId>/cache/layout`: regenerable layout cache, or "" when invalid. */
    QString layoutCacheDirectory(const QString &bookId) const;
    /** `<shared>/BBIF/.staging/<bookId>`: staging for the atomic BBIF generation build (same file system as the generations), or "" when invalid. */
    QString bbifStagingDirectory(const QString &bookId) const;

    /**
     * Removes regenerable cache directories (`library/<id>/cache/layout`, `tmp/` and the shared
     * BBIF staging), and optionally the BBIF generations, while strictly preserving `original/`,
     * `db/`, `fonts/`, and `covers/`. Never call on the UI thread.
     */
    bool cleanCaches(bool includeOptimized = false) const;

    /** Removes caches for one book (`cache/layout` and optionally `optimized/`), preserving `original/` and `covers/`. */
    bool cleanBookCaches(const QString &bookId, bool includeOptimized = false) const;

    /** `covers`: the parent of every `covers/<bookId>` folder (used by the startup orphan sweep). */
    QString coversRoot() const;
    /** `covers/<bookId>`, or an empty string when `bookId` is not a UUID text. */
    QString coverDirectory(const QString &bookId) const;
    /** `covers/<bookId>/cover.jpg`, or an empty string when `bookId` is not a UUID text. */
    QString coverFile(const QString &bookId) const;
    /** `covers/<bookId>/thumb.jpg` (about 200 px, for the library grid), or empty as above. */
    QString thumbnailFile(const QString &bookId) const;
    /**
     * `tmp/cover-<bookId>`: where a cover chosen by the user is written before it replaces
     * cover.jpg and thumb.jpg; same file system as covers/, so finishing is a rename.
     * Staging only (removed on success, failure or next start). Empty when `bookId` is not a UUID text.
     */
    QString coverStagingDirectory(const QString &bookId) const;
    /**
     * `tmp/meta-<bookId>`: the cover image downloaded from Open Library for a preview and
     * its preview thumbnail, until the user applies or leaves the lookup. Staging only (removed
     * when the lookup ends, and at the next start). Empty when `bookId` is not a UUID text.
     */
    QString metadataStagingDirectory(const QString &bookId) const;

    /** `fonts/`: one folder per custom font (user data: cache cleanup never touches it). */
    QString fontsDirectory() const;
    /** `fonts/<fontId>`, or an empty string when `fontId` is not a custom font ID. */
    QString fontDirectory(const QString &fontId) const;
    /**
     * `fonts/<fontId>/<fileName>`, or an empty string when `fontId` is not a custom font ID or
     * `fileName` is not "font.ttf" or "font.otf" (core::customFontFileName).
     */
    QString fontFile(const QString &fontId, const QString &fileName) const;
    /**
     * `tmp/font-<fontId>`: a custom font while it is written, before one rename moves it to
     * fonts/<fontId>/ (same file system). Staging only. Empty for an invalid ID.
     */
    QString fontStagingDirectory(const QString &fontId) const;

    /**
     * Creates `library/` and `tmp/` when missing (file work: never on the UI thread).
     * @return false when a folder cannot be created
     */
    bool ensureImportLayout() const;

private:
    /** `root/<relative>`, or empty when `relative` is empty (an invalid ID). */
    QString under(const std::string &relative) const;

    /** `<shared>/<relative>`, or empty when `relative` is empty (an invalid ID). */
    QString sharedUnder(const std::string &relative) const;

    QString m_root;
    QString m_sharedRoot;
};

#endif
