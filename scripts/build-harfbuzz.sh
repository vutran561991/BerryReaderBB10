#!/bin/sh
# Build the vendored HarfBuzz (third_party/harfbuzz) as the static library
# build/harfbuzz/libharfbuzz.a for the device (ARMv7, qcc from the BB10 Native SDK 10.3.1).
# HarfBuzz is MIT licensed; it is linked into the app binary and its COPYING ships in the BAR.
#
# Called by scripts/build-win.sh before qmake (like build-libmobi.sh); BerryReader.pro links
# build/harfbuzz/libharfbuzz.a by full path plus `-lfreetype` (not -lharfbuzz: the SDK sysroot
# has its own private libharfbuzz.so, which the linker would pick first).
#
# Compiler: the SDK's default qcc target is gcc 4.6.3 (the app itself is built with it; see
# `qcc -V` and the .comment section of the objects). gcc 4.6 lacks the C++11 alias templates
# HarfBuzz needs, so HarfBuzz alone is compiled with the SDK's other compiler, gcc 4.8.3
# (`-V4.8.3,gcc_ntoarmv7le`). Mixing is safe here because libharfbuzz.a uses no C++ runtime:
# no exceptions, no RTTI, no thread-safe statics, no standard library; its undefined symbols
# are C library, pthread, FreeType and libgcc helpers only (checked with nm, 2026-12-01).
#
# Needs the SDK environment that scripts/build-win.sh sets (QNX_TARGET, qcc on PATH):
#   sh scripts/build-harfbuzz.sh
#
# HarfBuzz's own meson/autotools scripts are never run: the options live in
# third_party/harfbuzz-build/harfbuzz_config.h, forced into the one amalgamated source file
# src/harfbuzz.cc. Always a full rebuild, so a stale object can never ship.
set -eu

: "${QNX_TARGET:?set the BB10 SDK environment first (scripts/build-win.sh does)}"
command -v qcc >/dev/null 2>&1 || { echo "error: qcc not found in PATH" >&2; exit 1; }
command -v ntoarmv7-ar >/dev/null 2>&1 || { echo "error: ntoarmv7-ar not found in PATH" >&2; exit 1; }

cd "$(dirname "$0")/.."
project=$(pwd)
src="$project/third_party/harfbuzz/src"
config="$project/third_party/harfbuzz-build/harfbuzz_config.h"
out="$project/build/harfbuzz"

if [ ! -f "$src/harfbuzz.cc" ] || [ ! -f "$src/hb-version.h" ]; then
    echo "error: HarfBuzz is not vendored in third_party/harfbuzz." >&2
    echo "       The pinned release, its source URL and hashes are in THIRD_PARTY.md." >&2
    exit 1
fi

# The vendored source must be the pinned release.
pinned=$(sed -n 's/^#define BERRYREADER_HARFBUZZ_VERSION "\(.*\)"$/\1/p' "$config")
found=$(sed -n 's/^#define HB_VERSION_STRING "\(.*\)"$/\1/p' "$src/hb-version.h")
if [ -z "$pinned" ] || [ "$pinned" != "$found" ]; then
    echo "error: third_party/harfbuzz is version '$found', pinned is '$pinned'" >&2
    exit 1
fi

rm -rf "$out"
mkdir -p "$out/obj"

# C++11 for HarfBuzz only (src/core stays C++03). The other options follow HarfBuzz's own
# build: no exceptions, no RTTI, no thread-safe statics (it guards its statics itself).
# The app's target flags: Cortex-A9, stack protector on every function (fonts are untrusted).
# FreeType 2.5.3 headers: usr/include/freetype2 (ft2build.h includes <config/ftheader.h>).
# -w: warnings off for this unchanged upstream code only, never for the app. With -Wall -W,
# gcc 4.8.3 printed 89 warnings on 2.7.4 (2026-12-01): 88 "ISO C++ says that these are
# ambiguous, even though the worst conversion for the first is better" (enabled by default,
# no -Wno- switch exists; in hb-iter.hh, hb-ot-var-hvar-table.hh, hb-ot-glyf-table.hh,
# hb-ot-color-colr-table.hh, hb-ot-cff2-table.hh, hb-cff-interp-common.hh; gcc still picks one
# overload, the one with the better worst conversion) and 1 -Wextra base-class
# initialisation note in hb-ot-shape-complex-machine-index.hh. Re-check them when the pin moves.
cxxflags="-lang-c++ -Wc,-std=c++11 -O2 -mcpu=cortex-a9 -fstack-protector-all -w \
-fno-exceptions -fno-rtti -fno-threadsafe-statics -fvisibility-inlines-hidden -D_REENTRANT \
-I$(cygpath -m "$QNX_TARGET/usr/include/freetype2") -I$(cygpath -m "$src") \
-include $(cygpath -m "$config")"

# shellcheck disable=SC2086 # flags are intentionally split into words
qcc -V4.8.3,gcc_ntoarmv7le -c $cxxflags -o "$(cygpath -m "$out/obj/harfbuzz.o")" "$(cygpath -m "$src/harfbuzz.cc")"
ntoarmv7-ar rcs "$(cygpath -m "$out/libharfbuzz.a")" "$(cygpath -m "$out/obj/harfbuzz.o")"
rm -rf "$out/obj"
ls -la "$out/libharfbuzz.a"
echo "built: $out/libharfbuzz.a (HarfBuzz $found)"
