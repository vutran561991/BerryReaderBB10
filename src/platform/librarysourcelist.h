#ifndef BERRYREADER_PLATFORM_LIBRARYSOURCELIST_H
#define BERRYREADER_PLATFORM_LIBRARYSOURCELIST_H

#include <QtCore/QString>
#include <QtCore/QVariantList>

#include "storagepaths.h"

/** What LibrarySourceList::read found. */
struct LibrarySourceListing {
    LibrarySourceListing() : moreFiles(0) {}

    /**
     * One map per library folder: folderId (qlonglong), path, volumeKind ("internal" or "sd"),
     * available (bool: the folder exists now), books (number of books with a copy in it),
     * lastScanAt (Unix seconds, 0 = never).
     */
    QVariantList folders;
    /**
     * One map per single-file source (at most kMaxListedFiles): path, name (file name), volumeKind,
     * available (bool: the file is there now with the registered size).
     */
    QVariantList files;
    /** Single-file sources beyond kMaxListedFiles (not listed). */
    int moreFiles;
};

/**
 * Reads the library sources for the "Library folders" page: the folders and the
 * single files the user added, each with whether it is there now. Availability is observed here with
 * `stat` and never stored. Blocking file and SQLite work for a worker thread (the connection must
 * belong to the calling thread); bounded: 16 folders, batches of 500 sources, at most
 * kMaxListedFiles files listed.
 */
class LibrarySourceList
{
public:
    /** Most single files listed on the page; the rest is only counted (`moreFiles`). */
    static const int kMaxListedFiles = 100;

    /** @return false when the index could not be read (`error` says why) */
    static bool read(const QString &connectionName, LibrarySourceListing *listing, QString *error);
};

#endif
