#ifndef BERRYREADER_PLATFORM_BOOKMODELSTORE_H
#define BERRYREADER_PLATFORM_BOOKMODELSTORE_H

#include <QtCore/QString>

#include <vector>

#include "core/bbifrows.h"
#include "core/bookmodel.h"

/**
 * Stores a parsed BookModel: the descriptive columns of `books`, the
 * `chapters` rows (reading order with title and character count) and the `toc` rows.
 * Uses the QtSql connection named at construction, which must belong to the calling thread
 * (see Database).
 */
class BookModelStore
{
public:
    explicit BookModelStore(const QString &connectionName);

    /**
     * Light registration: writes only the descriptive columns of a book that was
     * just inserted (title, author, isbn, language, `cover_source`), never the state, the
     * chapters or the toc: those come from the BBIF the queue builds. Meant to run inside the
     * registrar's own transaction. @return false when the book does not exist or the statement fails
     */
    bool saveRegisteredMetadata(const QString &bookId, const berryreader::core::BookModel &model,
                                bool hasCover, QString *error);

    /**
     * "Reset to the book's own details": every descriptive field takes the
     * parsed value, `metadata_locked_fields` is cleared, `metadata_state` is NONE and
     * `cover_source` follows `hasCover`. The book state, the active generation, the chapters and the
     * reading position are not touched. @return false when the book does not exist
     */
    bool saveResetMetadata(const QString &bookId, const berryreader::core::BookModel &model,
                           bool hasCover, QString *error);
    /**
     * Replaces the `chapters` and `toc` rows of a book with the rows mapped from a BBIF manifest and
     * toc.json (core::chapterRowsFromManifest, core::tocRowsFromBbif). No transaction of its own:
     * the activation transaction of the queue wraps it, so either the generation switch and the
     * rows are stored or none of them. @return false and `error` on a statement failure
     */
    bool replaceChaptersAndToc(const QString &bookId,
                               const std::vector<berryreader::core::ChapterRowData> &chapters,
                               const std::vector<berryreader::core::TocRowData> &toc,
                               QString *error);
private:
    QString m_connection;
};

#endif
