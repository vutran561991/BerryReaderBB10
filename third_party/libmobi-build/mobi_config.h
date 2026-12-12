/*
 * libmobi build configuration for BerryReader. BerryReader's own file, not part of libmobi.
 *
 * It replaces the config.h that libmobi's configure script would generate: the downloaded
 * autotools scripts are never run (THIRD_PARTY.md). Every build of the vendored sources forces
 * it into each libmobi translation unit (`-include` with qcc/gcc, `/FI` with MSVC):
 * scripts/build-libmobi.sh (device), CMakeLists.txt (device, Docker toolchain) and
 * tests/host/CMakeLists.txt (host tests). HAVE_CONFIG_H stays undefined, so libmobi's own
 * src/config.h includes nothing.
 */
#ifndef BERRYREADER_LIBMOBI_CONFIG_H
#define BERRYREADER_LIBMOBI_CONFIG_H

#include "libmobi_version.h"

/* Reported by mobi_version(). */
#define PACKAGE_VERSION BERRYREADER_LIBMOBI_VERSION

#if defined(_MSC_VER)
/* MSVC compiles C with `__inline`; strdup is left to libmobi's own mobi_strdup. */
#define MOBI_INLINE __inline
#else
/* qcc (the SDK default gcc 4.6.3) builds libmobi as gnu99, which has `inline` and strdup. */
#define MOBI_INLINE inline
#define HAVE_STRDUP 1
#endif

/*
 * zlib inflates the compressed font resources of KF8 books. Device: the platform zlib 1.2.8
 * (libz.so.2, already linked by the app for minizip). Host tests: the vendored zlib 1.2.8
 * source. libmobi's bundled miniz (USE_MINIZ) is not vendored.
 */
#define USE_ZLIB 1

/*
 * The OPF/NCX writer, used when a parse rebuilds the book's structure
 * (mobi_parse_rawml_opt(..., reconstruct = true)); the MOBI parser can then read the spine, the guide
 * and the metadata the same way as for EPUB. Device: the xmlTextWriter of the platform
 * libxml2 2.9.2 (libxml2.so.1, already linked by the app; LIBXML_WRITER_ENABLED in the SDK's
 * xmlversion.h). Host tests have no libxml2 and use libmobi's internal xmlwriter.c instead.
 */
#define USE_XMLWRITER 1
#if defined(__QNX__)
#define USE_LIBXML2 1
#endif

/*
 * Left undefined on purpose:
 *  - USE_ENCRYPTION: DRM support (encryption.c, sha1.c, randombytes.c) is not vendored or
 *    built. BerryReader rejects DRM books; an encrypted book then fails with
 *    MOBI_FILE_ENCRYPTED and the mobi_drm_* functions return MOBI_DRM_UNSUPPORTED.
 *  - MOBI_DEBUG, MOBI_DEBUG_ALLOC: upstream's debug traces to stderr (configure --enable-debug).
 *  - HAVE_GETRANDOM, HAVE_SYS_RANDOM_H: only used by randombytes.c (encryption).
 */

#endif
