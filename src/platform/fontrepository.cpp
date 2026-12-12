#include "fontrepository.h"

#include <QtCore/QVariant>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlError>
#include <QtSql/QSqlQuery>

#include "core/fontcatalog.h"
#include "sqltext.h"

namespace {

const char *const kCustomKind = "custom";

void setError(QString *error, const QString &text)
{
    if (error) {
        *error = text;
    }
}

} // namespace

FontRepository::FontRepository(const QString &connectionName)
    : m_connection(connectionName)
{
}

bool FontRepository::listCustom(QList<StoredFont> *fonts, QString *error) const
{
    fonts->clear();
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    // rowid order is insertion order: the list shows fonts in the order they were imported.
    query.prepare("SELECT font_id, name, file FROM fonts WHERE kind = ? ORDER BY rowid");
    query.addBindValue(QString::fromLatin1(kCustomKind));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    while (query.next()) {
        StoredFont font;
        font.fontId = query.value(0).toString();
        font.name = query.value(1).toString();
        font.file = query.value(2).toString();
        // The row is data from disk: an ID or file name that could not have been written by
        // the importer never becomes part of a path.
        if (berryreader::core::isCustomFontId(font.fontId.toStdString()) &&
            (font.file == QLatin1String("font.ttf") || font.file == QLatin1String("font.otf"))) {
            *fonts << font;
        }
    }
    return true;
}

int FontRepository::countCustom() const
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("SELECT COUNT(*) FROM fonts WHERE kind = ?");
    query.addBindValue(QString::fromLatin1(kCustomKind));
    if (!query.exec() || !query.next()) {
        return -1;
    }
    return query.value(0).toInt();
}

bool FontRepository::insertCustom(const StoredFont &font, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("INSERT INTO fonts (font_id, name, kind, file) VALUES (?, ?, ?, ?)");
    query.addBindValue(sqlText(font.fontId));
    query.addBindValue(sqlText(font.name));
    query.addBindValue(QString::fromLatin1(kCustomKind));
    query.addBindValue(sqlText(font.file));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    return true;
}

bool FontRepository::removeCustom(const QString &fontId, QString *error)
{
    QSqlQuery query(QSqlDatabase::database(m_connection, false));
    query.prepare("DELETE FROM fonts WHERE font_id = ? AND kind = ?");
    query.addBindValue(sqlText(fontId));
    query.addBindValue(QString::fromLatin1(kCustomKind));
    if (!query.exec()) {
        setError(error, query.lastError().text());
        return false;
    }
    if (query.numRowsAffected() != 1) {
        setError(error, "no such font: " + fontId);
        return false;
    }
    return true;
}
