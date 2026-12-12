#ifndef BERRYREADER_DEVTOOLS_SELFTESTSYNTH_H
#define BERRYREADER_DEVTOOLS_SELFTESTSYNTH_H

// Debug builds only (BR_DEVTOOLS).

#include <QtCore/QString>

#include "core/syntheticbook.h"

class StoragePaths;

/**
 * Writes a synthetic book as an immutable BBIF generation under
 * `<shared>/BBIF/<bookId>/<generation>/` (manifest.json, toc.json, content.bin, content.idx,
 * styles.bin) so BbifStore and NativeReaderEngine open it like a real book. The folder lives in the
 * caller's scratch storage root. Blocking file work: call from a worker thread.
 *
 * @param error receives the reason when it returns false
 */
bool writeSyntheticGeneration(const StoragePaths &paths, const QString &bookId,
                              const QString &generation,
                              const berryreader::core::SyntheticBook &book, QString *error);

#endif
