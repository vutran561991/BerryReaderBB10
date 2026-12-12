/*
 * Build unit for the vendored, unchanged minizip ioapi.c (zlib 1.2.8 contrib, see
 * THIRD_PARTY.md) on the BB10 device toolchain (qcc, gcc 4.8.3). BerryReader's own file,
 * not part of minizip. The settings below apply to this translation unit only:
 *  - _LARGEFILE64_SOURCE is set to 1 before ioapi.h defines it as empty: the QNX headers
 *    read an empty value as 0 and would not declare fopen64, ftello64 and fseeko64;
 *  - the upstream callbacks ignore their `opaque` parameter, so -Wunused-parameter is
 *    silenced here instead of in the whole project.
 */
#define _LARGEFILE64_SOURCE 1
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "../minizip/ioapi.c"
