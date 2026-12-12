#include "queueactivation.h"

#include "bbifstore.h"
#include "bookmodelstore.h"
#include "bookrepository.h"
#include "core/bbifrows.h"
#include "core/bookstate.h"
#include "jobrepository.h"

using namespace berryreader::core;

JobActivation::JobActivation(const StoragePaths &paths, const QString &connectionName,
                             const JobToken &token)
    : m_paths(paths)
    , m_connection(connectionName)
    , m_token(token)
    , m_stale(false)
{
}

bool JobActivation::apply(const QString &bookId, const QString &generation, QString *error)
{
    QString scratch;
    QString *err = error ? error : &scratch;
    JobRepository jobs(m_connection);
    JobRow job;
    bool found = false;
    if (!jobs.findByBook(bookId, &found, &job, err)) {
        return false;
    }
    const bool active = found && static_cast<unsigned long>(job.jobId) == m_token.jobId &&
                        (job.state == kBookProcessing || job.state == kBookPaused);
    const JobToken current(active ? m_token.jobId : 0, m_token.sequence);
    if (checkToken(active, current, m_token, kTokenUpdate) != kTokenAccepted) {
        m_stale = true;
        *err = "stale job: the book was deleted or its job restarted";
        return false;
    }

    // The new generation is already in its final folder: read the rows the reader needs from it.
    BbifStore store(m_paths);
    if (!store.open(bookId, generation, err)) {
        return false;
    }
    const std::vector<ChapterRowData> chapters = chapterRowsFromManifest(store.manifest());
    if (chapters.empty()) {
        *err = "the generation has no chapter";
        return false;
    }
    BookRepository books(m_connection);
    return BookModelStore(m_connection).replaceChaptersAndToc(bookId, chapters,
                                                              tocRowsFromBbif(store.toc()), err) &&
           books.updateState(bookId, kBookReady, QString(), 100, err) &&
           books.updateAttempts(bookId, 0, QString(), err) &&
           jobs.updateJob(job.jobId, kBookReady, QString(), 0, QString(), generation, err);
}
