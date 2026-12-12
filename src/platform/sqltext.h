#ifndef BERRYREADER_PLATFORM_SQLTEXT_H
#define BERRYREADER_PLATFORM_SQLTEXT_H

#include <QtCore/QLatin1String>
#include <QtCore/QString>
#include <QtCore/QVariant>

/**
 * The value to bind for a text column (device bugfix "null QString binds"). Qt 4.8's
 * QSQLite driver binds a null QString (QString(), a default-constructed member) as SQL NULL, and
 * the column DEFAULT applies only when the column is left out of the statement, so a null string
 * bound to a `TEXT NOT NULL DEFAULT ''` column fails the insert ("NOT NULL constraint failed:
 * books.title"). This turns a null string into a non-null empty one; any other text is unchanged.
 * Use it for every QString bound to a text column (INSERT, UPDATE and WHERE values alike).
 */
inline QVariant sqlText(const QString &text)
{
    return text.isNull() ? QVariant(QString(QLatin1String(""))) : QVariant(text);
}

#endif
