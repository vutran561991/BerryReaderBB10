#ifndef BERRYREADER_PLATFORM_IMPORTTEXT_H
#define BERRYREADER_PLATFORM_IMPORTTEXT_H

#include <QtCore/QString>

/**
 * User-facing texts of a failed book (a core::ImportError code, a `books.state_error` code). They
 * keep the translation context "Importer" of the old copy importer (since removed), so
 * the Vietnamese strings of the translation file still apply. Pure text: no state, any thread.
 */
class ImportText
{
public:
    /** Translated, user-facing text for a core::ImportError code. */
    static QString errorText(int error);

    /**
     * Translated, user-facing reason for a `books.state_error` code (core::parseStateError); empty
     * for an empty code. The codes stay English and stable in the database.
     */
    static QString stateErrorText(const QString &code);
};

#endif
