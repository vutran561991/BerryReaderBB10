#ifndef BERRYREADER_PLATFORM_FONTREPOSITORY_H
#define BERRYREADER_PLATFORM_FONTREPOSITORY_H

#include <QtCore/QList>
#include <QtCore/QString>

/** One custom font row of the `fonts` table (schema v1). */
struct StoredFont {
    QString fontId;   ///< "custom-<32 hex>" (core::isCustomFontId).
    QString name;     ///< Display name from the imported file name.
    QString file;     ///< "font.ttf" or "font.otf" inside fonts/<fontId>/.
};

/**
 * The custom fonts in the `fonts` table. Built-in fonts are not stored: they
 * come from core::builtInFontAt. Uses the QtSql connection named at construction, which must
 * belong to the calling thread (see Database); every call is one statement. Only the font
 * worker thread calls it, so no SQLite work happens on the UI thread.
 */
class FontRepository
{
public:
    explicit FontRepository(const QString &connectionName);

    /**
     * Every custom font row, oldest first. Rows with an invalid ID or file name are skipped.
     * @return false when the query failed (`error` gets the text, may be null)
     */
    bool listCustom(QList<StoredFont> *fonts, QString *error) const;

    /** Number of custom font rows, or -1 when the query failed. */
    int countCustom() const;

    /** Adds a custom font row. Returns false when the write failed (for example a duplicate ID). */
    bool insertCustom(const StoredFont &font, QString *error);

    /** Deletes a custom font row. Returns false when the write failed or no such row exists. */
    bool removeCustom(const QString &fontId, QString *error);

private:
    QString m_connection;
};

#endif
