#ifndef BERRYREADER_PLATFORM_DATABASESCHEMA_H
#define BERRYREADER_PLATFORM_DATABASESCHEMA_H

#include <QtCore/QStringList>

/** Newest schema version this app knows (the number of upgrade steps). */
int latestSchemaVersion();

/**
 * The SQL statements of the upgrade step that moves the schema to `toVersion`, one
 * statement per list entry (QSqlQuery runs one statement at a time). Empty for an unknown
 * version. Steps never contain BEGIN/COMMIT or PRAGMA user_version: the caller owns the
 * transaction and the version number.
 */
QStringList schemaStepStatements(int toVersion);

#endif
