#ifndef BERRYREADER_PLATFORM_BOOKPARSER_H
#define BERRYREADER_PLATFORM_BOOKPARSER_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "core/bookmodel.h"

/** What BookParser::parse produced. */
struct BookParseOutcome {
    BookParseOutcome()
        : error(berryreader::core::kParseOk)
        , coverWritten(false)
        , extractMs(-1)
        , parseMs(-1)
    {
    }

    berryreader::core::ParseError error;
    QString detail;                  ///< English technical detail for the log (never shown as is).
    berryreader::core::BookModel model;  ///< Filled when `error` is kParseOk.
    bool coverWritten;               ///< covers/<id>/cover.jpg and thumb.jpg exist.
    qint64 extractMs;                ///< Safe ZIP extraction; -1 when it did not run.
    qint64 parseMs;                  ///< Reading the package and writing the cover.
};

/**
 * Turns one stored book file into a BookModel. It is
 * the boundary between "a format" and "the rest of the app": EpubParser, TxtParser and
 * MobiParser implement it. An implementation knows
 * nothing about the renderer, QML or the database: it reads the file, fills the model and
 * writes the derived files of the book (the cover files only: the readable text is built
 * into a BBIF generation by the queue), and nothing else.
 *
 * parse() does blocking file work and must never run on the UI thread.
 */
class BookParser
{
public:
    virtual ~BookParser() {}

    /**
     * Parses the book stored at `bookFile` (library/<bookId>/original/<file>).
     * @param bookId UUID text of the book (names the staging and cover folders)
     * @param cancel non-zero requests a stop; read between steps (may be null)
     */
    virtual BookParseOutcome parse(const QString &bookFile, const QString &bookId,
                                   const QAtomicInt *cancel) const = 0;
};

#endif
