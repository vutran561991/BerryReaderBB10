#ifndef BERRYREADER_DEVTOOLS_SELFTESTBBIFLINKS_H
#define BERRYREADER_DEVTOOLS_SELFTESTBBIFLINKS_H

// Debug builds only (BR_DEVTOOLS). Part of the "bbif" self-test.

#include <QtCore/QString>

#include "platform/storagepaths.h"

class BbifPreparationService;
class FixtureImporter;

/**
 * Imports and prepares a two-chapter EPUB written for this test and checks the link targets in
 * the prepared book: two anchors of one chapter, an anchor after its link, a missing anchor, and
 * links that must stay ordinary text (external, climbing out of the book).
 * @return an empty string when everything matches, otherwise what did not
 */
QString checkBbifLinks(const StoragePaths &paths, FixtureImporter &job, BbifPreparationService &prep);

#endif
