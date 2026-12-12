#!/bin/sh
# Self-test of scripts/check-qml.js (see tests/README.md): every file in tests/qml/fail must be
# refused with the message named on its first line ("// expect: ..."), and tests/qml/pass must
# pass. Skips with a message when node or the SDK is missing, unless CHECK_QML_STRICT=1.
#
#   BBNDK=/c/bbndk sh scripts/test-check-qml.sh
set -eu
cd "$(dirname "$0")/.."
BBNDK=${BBNDK:-/c/bbndk}
TARGET_VER=${TARGET_VER:-target_10_3_1_995}
bb="$BBNDK/$TARGET_VER/qnx6/armle-v7/usr/lib/qt4/imports/bb"

skip() {
    echo "test-check-qml: SKIPPED ($1)"
    [ "${CHECK_QML_STRICT:-0}" = 1 ] && exit 1
    exit 0
}
command -v node >/dev/null 2>&1 || skip "node not found"
[ -f "$bb/cascades/plugins.qmltypes" ] || skip "SDK type information not found at $bb"
if command -v cygpath >/dev/null 2>&1; then bb=$(cygpath -m "$bb"); fi

failures=0
count=0
for f in tests/qml/fail/*.qml; do
    count=$((count + 1))
    expect=$(sed -n '1s|^// expect: ||p' "$f")
    if [ -z "$expect" ]; then
        echo "test-check-qml: $f has no '// expect:' first line"; failures=$((failures + 1)); continue
    fi
    if out=$(node scripts/check-qml.js "$bb" "$f" 2>&1); then
        echo "test-check-qml: $f passed but must fail"; failures=$((failures + 1)); continue
    fi
    case "$out" in
        *"$expect"*) ;;
        *) echo "test-check-qml: $f failed without '$expect':"; echo "$out"; failures=$((failures + 1)) ;;
    esac
done
for f in tests/qml/pass/*.qml; do
    count=$((count + 1))
    if ! out=$(node scripts/check-qml.js "$bb" "$f" 2>&1); then
        echo "test-check-qml: $f must pass:"; echo "$out"; failures=$((failures + 1))
    fi
done
# Developer-only guard (scripts/check-devonly.js): same expect convention.
for f in tests/qml/devonly/fail/*.qml; do
    count=$((count + 1))
    expect=$(sed -n '1s|^// expect: ||p' "$f")
    if [ -z "$expect" ]; then
        echo "test-check-qml: $f has no '// expect:' first line"; failures=$((failures + 1)); continue
    fi
    if out=$(node scripts/check-devonly.js "$f" 2>&1); then
        echo "test-check-qml: $f passed but must fail"; failures=$((failures + 1)); continue
    fi
    case "$out" in
        *"$expect"*) ;;
        *) echo "test-check-qml: $f failed without '$expect':"; echo "$out"; failures=$((failures + 1)) ;;
    esac
done
for f in tests/qml/devonly/pass/*.qml; do
    count=$((count + 1))
    if ! out=$(node scripts/check-devonly.js "$f" 2>&1); then
        echo "test-check-qml: $f must pass:"; echo "$out"; failures=$((failures + 1))
    fi
done
if [ "$failures" -ne 0 ]; then
    echo "test-check-qml: FAILED, $failures of $count case(s)"
    exit 1
fi
echo "test-check-qml: OK, $count case(s)"
