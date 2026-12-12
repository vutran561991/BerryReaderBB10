#ifndef BERRYREADER_PLATFORM_READINGREPOSITORY_H
#define BERRYREADER_PLATFORM_READINGREPOSITORY_H

#include <QtCore/QString>
#include <QtCore/QStringList>

#include <vector>

#include "core/anchor.h"
#include "core/bbifanchor.h"
#include "core/bookstate.h"
#include "core/readingplan.h"
#include "core/tocview.h"

/** What the reading session needs to know about one book (read once when it is opened). */
struct ReadingBook {
    ReadingBook()
        : state(berryreader::core::kBookQueued), nativeFormatVersion(0), hasPosition(false)
        , hasBbifPosition(false)
    {
    }

    QString title;
    berryreader::core::BookState state;      ///< Always filled, also when loadBook refuses the book.
    QStringList chapterHrefs;                ///< Spine order; the list index is the spine index.
    QList<int> chapterCharCounts;            ///< Legacy chapter char_count for proportional fallback.
    int nativeFormatVersion;                 ///< Schema v2 BBIF version (0 if not yet built).
    QString activeGeneration;                ///< Schema v2 active BBIF generation id.
    bool hasPosition;                        ///< `position` holds a stored reading position.
    berryreader::core::Anchor position;      ///< The stored character anchor (reading_state).
    bool hasBbifPosition;                    ///< `bbifPosition` holds a Schema v2 BBIF anchor.
    berryreader::core::BbifAnchor bbifPosition;
};

/**
 * Reads and writes the reading position (`reading_state`) and the chapter list of a book
 * Uses the QtSql connection named at construction, which must belong to
 * the calling thread (see Database); every call is one statement, hence atomic. The session
 * calls it from its worker thread only, so no SQLite work happens on the UI thread.
 */
class ReadingRepository
{
public:
    explicit ReadingRepository(const QString &connectionName);

    /**
     * Loads the title, the chapter list and the stored position of a READY book.
     * @return kReadingOk, kReadingNoSuchBook, kReadingNotReady (not READY, or no content/ was
     *         built: content_format_version 0), kReadingNoChapters or kReadingDatabase;
     *         `error` gets the database text for the last one (may be null)
     */
    berryreader::core::ReadingError loadBook(const QString &bookId, ReadingBook *book,
                                             QString *error) const;

    /**
     * Stores the reading position of a book (one row per book) with the font_config_key of the
     * layout it was read in (core::fontConfigKey). This overload clears the
     * Schema v2 BBIF fields; use the one with `bbifAnchor` for dual-anchor persistence.
     */
    bool saveReadingState(const QString &bookId, const berryreader::core::Anchor &anchor,
                          const QString &fontConfigKey, QString *error);
    bool saveReadingState(const QString &bookId, const berryreader::core::Anchor &anchor,
                          const QString &fontConfigKey, QString *error,
                          const berryreader::core::BbifAnchor *bbifAnchor);

    /**
     * Stores the whole-book percent the reader showed for the saved position (books.progress,
     * 0..100), so the library shows the same number as the reader footer.
     */
    bool saveBookProgress(const QString &bookId, int percent, QString *error);

    /**
     * The stored table of contents of a book and its chapter hrefs and titles in spine order
     * (core::buildTocItems turns them into the entries shown).
     * @return false when a query failed (`error` gets the text, may be null)
     */
    bool loadToc(const QString &bookId, std::vector<berryreader::core::TocRow> *rows,
                 std::vector<std::string> *chapterHrefs, std::vector<std::string> *chapterTitles,
                 QString *error) const;

    /** Sets `books.last_opened_at` to now. Returns false when the book does not exist. */
    bool touchOpened(const QString &bookId, QString *error);

    /**
     * The READY book opened most recently, or when none was opened yet the one added last.
     * @param bookId receives the id, or an empty string when there is no readable book
     * @return false only when the query failed
     */
    bool findLastReadable(QString *bookId, QString *error) const;

private:
    QString m_connection;
};

#endif
