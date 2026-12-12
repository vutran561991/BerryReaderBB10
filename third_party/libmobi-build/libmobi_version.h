/*
 * The libmobi release BerryReader is built against (third_party/libmobi, THIRD_PARTY.md).
 * BerryReader's own file, not part of libmobi. Single source of the pinned version: the
 * library build reports it through mobi_version() (mobi_config.h sets PACKAGE_VERSION from
 * it), and the app compares the loaded library's answer with it.
 */
#ifndef BERRYREADER_LIBMOBI_VERSION_H
#define BERRYREADER_LIBMOBI_VERSION_H

/** Release tag v0.12 of https://github.com/bfabiszewski/libmobi. */
#define BERRYREADER_LIBMOBI_VERSION "0.12"

#endif
