/*
 * BerryReader's build options for the vendored HarfBuzz. BerryReader's own
 * file, not part of HarfBuzz; forced into the amalgamated source (src/harfbuzz.cc) by
 * scripts/build-harfbuzz.sh with -include. It replaces HarfBuzz's meson/autotools configure
 * step, which is never run.
 *
 * Verified 2026-12-01: HarfBuzz 2.7.4 builds with these options through qcc gcc 4.8.3
 * (scripts/build-harfbuzz.sh); provenance and hashes in THIRD_PARTY.md.
 *
 * Device facts these options rely on (BB10 Native SDK 10.3.1, target_10_3_1_995):
 *  - FreeType 2.5.3 (usr/include/freetype2, libfreetype.so.1). FT_Get_Var_Blend_Coordinates
 *    (FreeType 2.7.1) and FT_Done_MM_Var (2.9) do not exist there, so
 *    HAVE_FT_GET_VAR_BLEND_COORDINATES and HAVE_FT_DONE_MM_VAR stay undefined.
 *  - pthreads in libc; gcc 4.8.3 has the __atomic builtins HarfBuzz uses first.
 *  - ICU is not wired into HarfBuzz: HarfBuzz uses its own Unicode data (hb-ucd), so the
 *    shaper does not depend on the platform ICU version. BerryReader calls ICU 49 itself for
 *    bidi and line breaking (src/platform/icutextanalyzer.*).
 */
#ifndef BERRYREADER_HARFBUZZ_CONFIG_H
#define BERRYREADER_HARFBUZZ_CONFIG_H

/** Pinned release (tag 2.7.4, 2020-12-27); must match HB_VERSION_STRING of the vendored source. */
#define BERRYREADER_HARFBUZZ_VERSION "2.7.4"

#define HAVE_FREETYPE 1
#define HAVE_PTHREAD 1
#define HAVE_ATEXIT 1

#endif
