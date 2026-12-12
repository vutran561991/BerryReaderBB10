#ifndef BERRYREADER_PLATFORM_METADATAPREVIEW_H
#define BERRYREADER_PLATFORM_METADATAPREVIEW_H

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

#include "core/metadatamerge.h"
#include "core/openlibrarymap.h"
#include "storagepaths.h"

/**
 * What the Open Library lookup page shows, built on the worker thread: the
 * QVariant forms of a candidate and of the per-field proposals, and the preview of a downloaded
 * cover. Plain functions; no state.
 */
namespace metadatapreview {

/** title, author, isbn, language, year, hasCover, fromIsbn, editionCount */
QVariantMap candidateMap(const berryreader::core::MetadataCandidate &candidate);

/**
 * One map per field (core::kMetadataFieldCount rows): field (the stored name), current,
 * proposed, locked, available, differs, suggested.
 */
QVariantList proposalList(const berryreader::core::FieldProposal *rows);

/**
 * Stores a downloaded cover image in `tmp/meta-<bookId>/download.img` and makes its preview
 * thumbnail there. The image is untrusted: size (core::isAcceptableCoverFileSize), format by
 * content (JPEG, PNG or GIF) and CoverWriter's pixel cap are checked before the one bounded
 * decode, as for a cover the user picks. On failure the folder is removed.
 *
 * @param imageFile receives the stored download (for BookEditWorker::setUserCover)
 * @param thumbFile receives the preview thumbnail
 * @param error     English detail for the log
 * @return false when the file cannot be written (`*writeFailed` true) or the image is refused
 */
bool storeCoverPreview(const StoragePaths &paths, const QString &bookId, const QByteArray &data,
                       QString *imageFile, QString *thumbFile, bool *writeFailed, QString *error);

} // namespace metadatapreview

#endif
