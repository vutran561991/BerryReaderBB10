#ifndef BERRYREADER_DEVTOOLS_SELFTESTDATABASEV3_H
#define BERRYREADER_DEVTOOLS_SELFTESTDATABASEV3_H

// Debug builds only (BR_DEVTOOLS).

#include <QtCore/QString>

/**
 * Schema v3 check of the "database" self-test: builds a SCRATCH schema v2 database at
 * `file` (steps 1 and 2 applied by hand, never the real database), seeds a book, a reading
 * position and a bookmark, opens it through `Database` so the v2 to v3 step runs, and verifies:
 * the data is preserved, the v3 tables, indexes and column defaults exist, the new repositories
 * round trip, ON DELETE CASCADE removes sources and jobs with their book and sources with their
 * folder, and the old CHECK constraint on `books.state` still refuses an unknown state. The file
 * (and its -wal/-shm) are removed on exit. Never touches a real database.
 *
 * @return an empty string on success, otherwise the first failure
 */
QString checkSchemaV3Upgrade(const QString &file);

#endif
