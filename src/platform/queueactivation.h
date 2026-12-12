#ifndef BERRYREADER_PLATFORM_QUEUEACTIVATION_H
#define BERRYREADER_PLATFORM_QUEUEACTIVATION_H

#include <QtCore/QString>

#include "bbifprep.h"
#include "core/jobtoken.h"
#include "storagepaths.h"

/**
 * The extra writes of the activation transaction of the queue. It runs
 * inside the transaction of BbifPreparationService, after `active_generation`, `native_format_version`
 * and the digests were written, and adds in the same transaction:
 *  - the `chapters` and `toc` rows (and with them the character counts) read from the manifest and
 *    toc.json of the new generation (core::chapterRowsFromManifest, core::tocRowsFromBbif);
 *  - the book state READY, `state_error` cleared, progress 100, `attempt_count` 0 and an empty
 *    `build_error_code`;
 *  - the job row: READY, with the generation.
 * It never writes the descriptive columns, the locked fields or the cover, so an edit made while the
 * book was QUEUED or PROCESSING survives the commit.
 *
 * The job token is checked first: the job row must still exist with the same id and be PROCESSING or
 * PAUSED (core::checkToken). A deleted or restarted job refuses the activation, which rolls the
 * whole transaction back and discards the new generation, so a late result never resurrects a book.
 *
 * Blocking SQLite and file work on the queue worker thread; the connection must belong to it.
 */
class JobActivation : public IActivationStep
{
public:
    JobActivation(const StoragePaths &paths, const QString &connectionName,
                  const berryreader::core::JobToken &token);

    bool apply(const QString &bookId, const QString &generation, QString *error);

    /** True when apply() refused because the token was stale (the job is gone or restarted). */
    bool stale() const { return m_stale; }

private:
    StoragePaths m_paths;
    QString m_connection;
    berryreader::core::JobToken m_token;
    bool m_stale;
};

#endif
