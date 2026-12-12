#!/bin/sh
# One-time setup on Windows (Git Bash): downloads the archived BlackBerry 10 Native SDK 10.3.1
# from archive.org (item "bbdevtools"), checks the SHA-1 of each file, unpacks it into $BBNDK
# (default C:\bbndk) and checks the other tools the build needs.
#
#   sh scripts/setup-sdk.sh
#   BBNDK=/d/bbndk sh scripts/setup-sdk.sh     # another location (short path, no spaces)
#
# Downloads about 1.9 GB and needs about 4 GB of free space. Re-running it resumes partial
# downloads and skips the unpacking when the SDK is already there.
set -eu

BBNDK=${BBNDK:-/c/bbndk}
HOST_VER=host_10_3_1_12
TARGET_VER=target_10_3_1_995
base=https://archive.org/download/bbdevtools
dl="$BBNDK/_dl"

for tool in curl unzip sha1sum; do
    command -v "$tool" >/dev/null 2>&1 || { echo "error: $tool not found (use Git Bash)" >&2; exit 1; }
done

mkdir -p "$dl"

# name|expected SHA-1 (empty: not published, size check only by unzip)
files="bbndk.win32.tools.10.3.1.12.zip|177fdd6ebb611802e9919398a159cde21d6d8fe8
bbndk.win32.libraries.10.3.1.995.zip|6a48b68b8e891656eb18083b06eb42192e0d8093
bbndk.win32.qconfigmk.10.3.1.995.zip|"

echo "$files" | while IFS='|' read -r name sha; do
    echo "== $name"
    curl -fL -C - -o "$dl/$name" "$base/$name"
    if [ -n "$sha" ]; then
        got=$(sha1sum "$dl/$name" | cut -d' ' -f1)
        if [ "$got" != "$sha" ]; then
            echo "error: SHA-1 mismatch for $name: got $got, expected $sha" >&2
            echo "       delete $dl/$name and run the script again" >&2
            exit 1
        fi
        echo "SHA-1 ok"
    fi
done

if [ -f "$BBNDK/$TARGET_VER/qnx6/usr/include/bb/cascades/Application" ] &&
   [ -d "$BBNDK/$HOST_VER/win32/x86/usr/bin" ]; then
    echo "SDK already unpacked in $BBNDK"
else
    echo "Unpacking into $BBNDK (takes a while)..."
    for z in "$dl"/*.zip; do
        unzip -q -o "$z" -d "$BBNDK"
    done
fi

test -f "$BBNDK/$TARGET_VER/qnx6/usr/include/bb/cascades/Application" ||
    { echo "error: SDK target not found at $BBNDK/$TARGET_VER after unpacking" >&2; exit 1; }
echo "SDK ready: $BBNDK"

# Other tools: reported, not installed.
missing=0
command -v java >/dev/null 2>&1 || { echo "missing: Java on PATH (needed by the BAR packager; tested with Java 11)"; missing=1; }
command -v node >/dev/null 2>&1 || { echo "missing: Node.js on PATH (needed by the QML check before each build)"; missing=1; }
vswhere="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
[ -x "$vswhere" ] || echo "optional: Visual Studio 2022 with C++ tools (host unit tests only) not found"
if [ "$missing" = 0 ]; then
    echo "All build tools found. Next: sh scripts/build-win.sh"
else
    echo "Install the missing tools above, then run: sh scripts/build-win.sh"
fi
if [ "$BBNDK" != /c/bbndk ]; then
    echo "Note: pass BBNDK=$BBNDK to the build and check scripts."
fi
