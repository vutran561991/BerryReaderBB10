#!/bin/sh
# Checks the QML files against the BB10 SDK type information (see scripts/check-qml.js and
# tests/README.md). Skips with a message when node or the SDK is missing, unless
# CHECK_QML_STRICT=1 (then a missing prerequisite is an error).
#
#   BBNDK=/c/bbndk sh scripts/check-qml.sh
set -eu
cd "$(dirname "$0")/.."
BBNDK=${BBNDK:-/c/bbndk}
TARGET_VER=${TARGET_VER:-target_10_3_1_995}
bb="$BBNDK/$TARGET_VER/qnx6/armle-v7/usr/lib/qt4/imports/bb"

skip() {
    echo "check-qml: SKIPPED ($1)"
    [ "${CHECK_QML_STRICT:-0}" = 1 ] && exit 1
    exit 0
}
command -v node >/dev/null 2>&1 || skip "node not found"
# The developer-only guard needs no SDK, so it runs before the SDK check can skip.
node scripts/check-devonly.js
[ -f "$bb/cascades/plugins.qmltypes" ] || skip "SDK type information not found at $bb"
if command -v cygpath >/dev/null 2>&1; then bb=$(cygpath -m "$bb"); fi
node scripts/check-qml.js "$bb"
