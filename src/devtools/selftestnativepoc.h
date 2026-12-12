#ifndef BERRYREADER_DEVTOOLS_SELFTESTNATIVEPOC_H
#define BERRYREADER_DEVTOOLS_SELFTESTNATIVEPOC_H

// Debug builds only (BR_DEVTOOLS).

class SelfTestCase;

/**
 * The "native-poc" self-test, blocking, on the self-test worker thread:
 *  - core text helpers on the Vietnamese reference text (code points, clusters that keep
 *    stacked marks with their letter, UTF-16 mapping);
 *  - ICU 49 bidi and script runs on mixed Vietnamese, Hebrew, Arabic and digits, and the
 *    visual order of those runs (core::reorderVisual);
 *  - ICU 49 line break opportunities, including a forced break;
 *  - CpuRenderSurface and GpuRenderSurface drawn off screen (no control attached, so their
 *    presentFrame() must report "not attached"), and the EGL/Screen probe of the GPU path;
 *  - HarfBuzz 2.7.4 + FreeType 2.5.3 shaping (HarfBuzzShaper) of the Vietnamese reference text
 *    with Literata (no missing glyph), decomposed stacked marks kept in their letter's cluster,
 *    and every run of the mixed sample without a missing glyph (Hebrew and Arabic through the
 *    Noto Sans Hebrew/Arabic fallbacks), right-to-left runs in visual order.
 * Showing a frame in an ImageView or a ForeignWindowControl needs the UI and a
 * person. The caller owns the result.
 */
SelfTestCase *createNativePocSelfTest();

#endif
