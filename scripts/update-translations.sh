#!/bin/sh
# Extracts user-facing strings from C++ and QML into translations/*.ts with the
# SDK's lupdate. Run after changing UI text, then translate the new entries
# (Qt Linguist or by hand) and rebuild with scripts/build-win.sh.
#
#   BBNDK=/c/bbndk sh scripts/update-translations.sh
set -eu

BBNDK=${BBNDK:-/c/bbndk}
HOST_VER=${HOST_VER:-host_10_3_1_12}
cd "$(dirname "$0")/.."
export PATH="$BBNDK/$HOST_VER/win32/x86/usr/bin:$PATH"
command -v lupdate >/dev/null 2>&1 || { echo "error: lupdate not found in PATH" >&2; exit 1; }

mkdir -p translations
lupdate -no-obsolete BerryReader.pro
