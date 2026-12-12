#ifndef BERRYREADER_PLATFORM_IMPORTJOB_H
#define BERRYREADER_PLATFORM_IMPORTJOB_H

#include <QtCore/QString>

/**
 * The file-tree helper that is left of the old copy-import (the copy,
 * the move into library/<id>/original/ and the importer: the app registers books in place and the
 * queue builds them). The class name stays because about forty call sites use `removeTree`; a
 * rename to a neutral name is a separate, mechanical change.
 */
class ImportJob
{
public:
    /**
     * Deletes a file or a folder with everything in it. Symbolic links are removed, never
     * followed. Returns true when nothing is left at `path` (also when it did not exist).
     * Only call it with paths from StoragePaths.
     */
    static bool removeTree(const QString &path);

private:
    ImportJob();
};

#endif
