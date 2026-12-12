#!/bin/sh
# Build the vendored libmobi (third_party/libmobi, see THIRD_PARTY.md) as the shared library
# build/libmobi/libmobi.so for the device (ARMv7, qcc from the BB10 Native SDK 10.3.1).
# BerryReader links against it and the BAR ships it as app/native/lib/libmobi.so (LGPL:
# a separate, user-replaceable shared library).
#
# Called by scripts/build-win.sh with the SDK environment already set (QNX_HOST, QNX_TARGET,
# PATH with qcc). The release build calls it the same way, before qmake (docs/BUILD.md).
#
#   sh scripts/build-libmobi.sh
#
# libmobi's own configure/autotools scripts are never run: the options live in
# third_party/libmobi-build/mobi_config.h, forced into every libmobi source file below.
# Always a full rebuild (12 files, a few seconds), so a stale object can never ship.
set -eu

: "${QNX_TARGET:?set the BB10 SDK environment first (scripts/build-win.sh does)}"
command -v qcc >/dev/null 2>&1 || { echo "error: qcc not found in PATH" >&2; exit 1; }

cd "$(dirname "$0")/.."
project=$(pwd)
src="$project/third_party/libmobi/src"
config="$project/third_party/libmobi-build/mobi_config.h"
out="$project/build/libmobi"
rm -rf "$out"
mkdir -p "$out/obj"

# Same target flags as the app's qmake spec (blackberry-armv7le-qcc), plus what a shared C99
# library needs. Warning flags apply to libmobi only, never to the app:
#  -Wall -W        the app's own warning level; the library must build with 0 warnings;
#  -std=gnu99      libmobi is C99 (declarations in for loops, stdbool); qcc passes it with -Wc;
#  -fPIC           position-independent code for a shared object;
#  -fvisibility=hidden  only the MOBI_EXPORT functions of mobi.h are exported (as upstream).
cflags="-Wc,-std=gnu99 -O2 -fPIC -fvisibility=hidden -mcpu=cortex-a9 -fstack-protector-all \
-Wno-psabi -Wall -W -D_REENTRANT -include $(cygpath -m "$config")"

# libmobi without DRM support: encryption.c, sha1.c and randombytes.c are not built (see
# mobi_config.h); xmlwriter.c is only for builds without libxml2 (host tests).
for name in buffer compression debug index memory meta opf parse_rawml read structure util write; do
    extra=""
    case "$name" in
        # util.c:1744 compares a time_t with an int; QNX's time_t is unsigned, so gcc warns.
        # Upstream code, harmless there (a date guess for old PalmDOC headers).
        util) extra="-Wno-sign-compare" ;;
        # write.c:115 `drm_offset` is only read by the encryption code, which is not built.
        write) extra="-Wno-unused-but-set-variable" ;;
    esac
    # shellcheck disable=SC2086 # flags are intentionally split into words
    qcc -Vgcc_ntoarmv7le -c $cflags $extra -o "$(cygpath -m "$out/obj/$name.o")" "$(cygpath -m "$src/$name.c")"
done

# soname "libmobi.so" (no version suffix): the app's NEEDED entry then names the exact file in
# app/native/lib, which is on LD_LIBRARY_PATH (bar-descriptor.xml). --no-undefined makes a
# missing symbol a link error here instead of a load error on the device.
# Platform libraries, not packaged: libxml2.so.1 (2.9.2) and libz.so.2 (1.2.8).
cd "$out/obj"
qcc -Vgcc_ntoarmv7le -shared -Wl,-soname,libmobi.so -Wl,--no-undefined \
    -o ../libmobi.so ./*.o -lxml2 -lz
cd "$project"
rm -rf "$out/obj"
ls -la "$out/libmobi.so"
echo "built: $out/libmobi.so (libmobi $(sed -n 's/^#define BERRYREADER_LIBMOBI_VERSION "\(.*\)"$/\1/p' \
    "$project/third_party/libmobi-build/libmobi_version.h"))"
