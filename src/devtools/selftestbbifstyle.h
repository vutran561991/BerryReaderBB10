#ifndef BERRYREADER_DEVTOOLS_SELFTESTBBIFSTYLE_H
#define BERRYREADER_DEVTOOLS_SELFTESTBBIFSTYLE_H

// Debug builds only (BR_DEVTOOLS). Part of the "bbif" self-test.

#include <QtCore/QString>

#include "platform/storagepaths.h"

class BbifPreparationService;
class FixtureImporter;

/**
 * Imports and prepares an EPUB whose first paragraph starts with `<b>` and whose second paragraph
 * is plain, and checks the prepared book: the styles table starts with the plain style as id 0,
 * the plain paragraph resolves to a regular-weight style, the `<b>` run to a bold one, and the
 * manifest carries the current BBIF version (regression for the "whole book is bold" defect).
 * @return an empty string when everything matches, otherwise what did not
 */
QString checkBbifPlainStyle(const StoragePaths &paths, FixtureImporter &job,
                            BbifPreparationService &prep);

#endif
