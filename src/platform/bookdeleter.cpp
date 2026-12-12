#include "bookdeleter.h"

#include <QtCore/QDebug>
#include <QtCore/QFile>

#include "bookactivity.h"
#include "bookrepository.h"
#include "booksourceresolver.h"
#include "importjob.h"
#include "libraryrepository.h"

using namespace berryreader::core;

namespace {

void removeFolderQuiet(const QString &path)
{
    if (!path.isEmpty() && !ImportJob::removeTree(path)) {
        qWarning() << "[library] a folder of a deleted book could not be removed completely";
    }
}

} // namespace

BookDeleteOutcome BookDeleter::remove(const StoragePaths &paths, const QString &connectionName,
                                      const QString &bookId, DeleteFlow flow)
{
    BookDeleteOutcome out;
    BookRecord record;
    bool found = false;
    if (!BookRepository(connectionName).findById(bookId, &found, &record, &out.error)) {
        return out;
    }
    if (!found) {
        out.status = kBookDeleteNoBook;
        return out;
    }
    // Resolved before the row goes: afterwards the source rows are gone too.
    const ResolvedSource source = BookSourceResolver(paths, connectionName).resolve(bookId);
    const bool fileAvailable = source.available() && !source.legacy;
    const bool isRunning = ActiveJobRegistry::instance().isRunning(bookId);
    const DeletePlan plan = planBookDelete(flow, OpenBookRegistry::instance().isOpen(bookId),
                                           isRunning, fileAvailable);
    if (plan.verdict == kDeleteRefusedOpen) {
        out.status = kBookDeleteIsOpen;
        return out;
    }
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        switch (plan.steps[i]) {
        case kStepStopJob:
            if (!ActiveJobRegistry::instance().stopAndWait(bookId, kJobStopDelete,
                                                           kJobStopTimeoutMs)) {
                out.status = kBookDeleteJobStuck;
                return out;
            }
            break;
        case kStepRemoveRow:
            if (!LibraryRepository(connectionName).deleteBookRow(bookId, &out.error)) {
                out.status = kBookDeleteError;
                return out;
            }
            break;
        case kStepRemoveDerived:
            removeFolderQuiet(paths.bookDirectory(bookId));
            removeFolderQuiet(paths.coverDirectory(bookId));
            removeFolderQuiet(paths.bbifBookDirectory(bookId));
            removeFolderQuiet(paths.bbifStagingDirectory(bookId));
            break;
        case kStepRemoveUserFile:
            out.userFileRemoved = QFile::remove(source.path);
            if (!out.userFileRemoved) {
                qWarning() << "[library] the book file could not be deleted";
            }
            break;
        }
    }
    out.status = kBookDeleted;
    return out;
}
