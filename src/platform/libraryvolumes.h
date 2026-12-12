#ifndef BERRYREADER_PLATFORM_LIBRARYVOLUMES_H
#define BERRYREADER_PLATFORM_LIBRARYVOLUMES_H

#include <QtCore/QString>
#include <QtCore/QStringList>

#include "core/librarypaths.h"

/**
 * Tells which volume a path is on: device (internal shared) storage, the SD card, or neither.
 * Library folders and single books are accepted only on the first two.
 *
 * The roots are the names a path can have in the app: the sandbox link `<cwd>/shared`, its
 * resolved target, and `/accounts/1000/shared` (what the file picker returns); the SD card is
 * `/accounts/1000/removable/sdcard` and `<cwd>/removable/sdcard`. No SDK call is used
 * (nothing found that needs one and no permission is added). A path is also tried in its
 * resolved form, so a link into shared storage counts as shared storage. The SD roots are fixed
 * names, so a book on a card that was removed is still recognised as an SD book.
 *
 * Pure path arithmetic plus `QFileInfo::canonicalFilePath`: cheap, but it touches the file system,
 * so never call it on the UI thread.
 */
class LibraryVolumes
{
public:
    /** Roots of the running app (see above). */
    LibraryVolumes();
    /** Explicit roots (a scratch tree of a self-test). */
    LibraryVolumes(const QStringList &internalRoots, const QStringList &sdRoots);

    /** The volume of an absolute path. */
    berryreader::core::VolumeKind kindOf(const QString &path) const;
    /** "internal", "sd" or "other" (core::volumeKindName). */
    QString kindName(const QString &path) const;
    /** True for kVolumeInternal and kVolumeSd. */
    bool isAllowed(const QString &path) const;

    /** The root used for the first matching check of core::checkAddFolder: the first internal alias. */
    QString primaryInternalRoot() const;
    /** The first SD alias. */
    QString primarySdRoot() const;

    /**
     * Checks a folder or file path with the core rules, trying every alias pair. Returns the
     * core result of the first alias pair that accepts, or of the last one when none does.
     */
    berryreader::core::AddFolderResult checkFolder(const QStringList &existing, const QString &path) const;
    berryreader::core::AddFileResult checkFile(const QString &path) const;

private:
    QStringList m_internal;
    QStringList m_sd;
};

#endif
