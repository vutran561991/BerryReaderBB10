#ifndef BERRYREADER_DEVTOOLS_SELFTESTDATABASE_H
#define BERRYREADER_DEVTOOLS_SELFTESTDATABASE_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "database" self-test: a fresh database gets the latest schema, books and
 * preferences round-trip, a transaction that is never committed leaves no trace after the
 * connection is dropped (the crash simulation), interrupted imports are failed, and a
 * database with a newer schema version is refused untouched. Uses its own scratch file,
 * never the real database. The caller owns the returned object.
 */
SelfTestCase *createDatabaseSelfTest();

#endif
