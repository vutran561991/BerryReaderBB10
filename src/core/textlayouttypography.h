#ifndef BERRYREADER_CORE_TEXTLAYOUTTYPOGRAPHY_H
#define BERRYREADER_CORE_TEXTLAYOUTTYPOGRAPHY_H

// Internal to textlayout.cpp (split out of it); not a public API. Standard C++03 only.

#include "textlayout.h"

namespace berryreader {
namespace core {

/**
 * Typography of one block: font pixel size, line height, ascent, indents, margins, alignment and
 * the default bold/italic/bullet flags. The reader's paragraph spacing and first-line indent beat
 * the book's own values for body blocks only.
 * @param isContinuation   the block continues a split block (no first-line indent, no top margin)
 * @param nextIsContinuation the next block continues this one (no bottom margin)
 */
BlockTypography computeBlockTypography(const BbifBlockData &block, const BbifStyleEntry &style,
                                       const LayoutConfig &config, bool isContinuation,
                                       bool nextIsContinuation);

} // namespace core
} // namespace berryreader

#endif
