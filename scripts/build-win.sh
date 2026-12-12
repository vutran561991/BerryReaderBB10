#!/bin/sh
# Build BerryReader and package an unsigned development BAR on Windows (Git Bash)
# with the archived BlackBerry 10 Native SDK 10.3.1 (see docs/BUILD.md).
#
#   BBNDK=/c/bbndk sh scripts/build-win.sh                    # debug, with developer tools
#   BR_BUILD=release BBNDK=/c/bbndk sh scripts/build-win.sh   # release
#
# Output: build/com.berryreader.app.bar (debug) or build/com.berryreader.app-release.bar
set -eu

BBNDK=${BBNDK:-/c/bbndk}
HOST_VER=${HOST_VER:-host_10_3_1_12}
TARGET_VER=${TARGET_VER:-target_10_3_1_995}

cd "$(dirname "$0")/.."
project=$(pwd)

# Same variables as the SDK's bbndk-env script. Windows-style paths, because
# qcc/qmake/make are native Windows programs.
export QNX_HOST=$(cygpath -m "$BBNDK/$HOST_VER/win32/x86")
export QNX_TARGET=$(cygpath -m "$BBNDK/$TARGET_VER/qnx6")
export QNX_CONFIGURATION=${QNX_CONFIGURATION:-$(cygpath -m "$BBNDK/config")}
export MAKEFLAGS="-I$QNX_TARGET/usr/include"
export PATH="$BBNDK/$HOST_VER/win32/x86/usr/bin:$PATH"
mkdir -p "$BBNDK/config"

for tool in qcc qmake make lrelease java; do
    command -v "$tool" >/dev/null 2>&1 || { echo "error: $tool not found in PATH" >&2; exit 1; }
done
test -f "$BBNDK/$TARGET_VER/qnx6/usr/include/bb/cascades/Application" ||
    { echo "error: SDK target not found at $BBNDK/$TARGET_VER" >&2; exit 1; }

# Fail early on QML that the SDK would reject on the device (non-existent properties etc.).
CHECK_QML_STRICT=1 BBNDK="$BBNDK" TARGET_VER="$TARGET_VER" sh "$project/scripts/check-qml.sh"

# Compile translations into build/qm (packaged as app/native/qm by bar-descriptor.xml).
# The .ts sources are updated separately by scripts/update-translations.sh.
mkdir -p "$project/build/qm"
for ts in "$project"/translations/*.ts; do
    [ -f "$ts" ] || continue
    name=$(basename "$ts" .ts)
    lrelease "$(cygpath -m "$ts")" -qm "$(cygpath -m "$project/build/qm/$name.qm")"
done

# libmobi (LGPL) as build/libmobi/libmobi.so; the app links against it (BerryReader.pro) and
# the BAR ships it as app/native/lib/libmobi.so.
sh "$project/scripts/build-libmobi.sh"

# HarfBuzz (MIT) as the static build/harfbuzz/libharfbuzz.a; the app links it with the
# SDK's FreeType 2.5.3 (BerryReader.pro) and the BAR ships its COPYING in licences/harfbuzz/.
sh "$project/scripts/build-harfbuzz.sh"

# Packages bar-descriptor.xml configuration $2 into the BAR $1 (unsigned, development mode).
# The SDK's sh wrapper joins the classpath with ':', which Windows Java rejects,
# so call the packager class directly with a ';' classpath (same jars as the .bat).
package_bar() {
    cd "$project"
    rm -f "$1"
    lib=$(cygpath -m "$BBNDK/$HOST_VER/win32/x86/usr/lib")
    cp=""
    for jar in EccpressoJDK15ECC EccpressoAll TrustpointAll TrustpointJDK15 TrustpointProviders \
               BarPackager BarSigner BarDeploy BarAir; do
        cp="$cp${cp:+;}$lib/$jar.jar"
    done
    java -Djava.awt.headless=true -Xmx512M -cp "$cp" com.qnx.bbt.nativepackager.BarNativePackager \
        -devMode -package "$1" bar-descriptor.xml -configuration "$2"
    ls -la "$1"
    echo "packaged: $project/$1"
}

# BR_BUILD=release: compile and link the release configuration (no BR_DEVTOOLS) in
# build/arm-release, check its symbols, then package the Device-Release configuration.
# The default is the debug build below.
if [ "${BR_BUILD:-debug}" = "release" ]; then
    out="$project/build/arm-release"
    mkdir -p "$out"
    cd "$out"
    qmake -spec blackberry-armv7le-qcc "$project/BerryReader.pro" \
        CONFIG+=device CONFIG+=release CONFIG-=debug \
        "DESTDIR=$(cygpath -m "$out/o.le-v7")"
    make -j"${JOBS:-4}"
    rlib="$out/o.le-v7/libBerryReader.so.1.0.0"
    rsym="$out/o.le-v7/BerryReader.so.sym"
    # Every input of the gate must exist: a missing tool or file must fail the build, never pass it.
    nm=${BR_NM:-"$BBNDK/$HOST_VER/win32/x86/usr/bin/ntoarm-nm.exe"}
    [ -x "$nm" ] || { echo "error: nm tool not found or not executable: $nm" >&2; exit 1; }
    [ -s "$rlib" ] || { echo "error: release library missing or empty: $rlib" >&2; exit 1; }
    [ -s "$rsym" ] || { echo "error: release symbol file missing or empty: $rsym" >&2; exit 1; }
    ls -la "$rlib"
    # nm output goes to files so that the exit status of nm itself is checked (a pipe into grep
    # would report grep's status only).
    undef="$out/nm-undefined.txt"
    allsym="$out/nm-symbols.txt"
    "$nm" -C --undefined-only "$rlib" > "$undef" || { echo "error: nm failed on $rlib" >&2; exit 1; }
    "$nm" -C "$rsym" > "$allsym" || { echo "error: nm failed on $rsym" >&2; exit 1; }
    # The symbol file of a real library is never empty: an empty one means the check saw nothing.
    [ -s "$allsym" ] || { echo "error: nm printed no symbols for $rsym" >&2; exit 1; }
    # A shared library links with unresolved symbols, so check them here: an undefined BerryReader
    # symbol is a source file missing from the release SOURCES (the app would not load on a device).
    if grep -i berryreader "$undef" > "$out/nm-undefined-hits.txt"; then
        echo "error: release binary has undefined BerryReader symbols:" >&2
        cat "$out/nm-undefined-hits.txt" >&2
        exit 1
    fi
    # Developer tools must not be compiled into a release build (BR_DEVTOOLS is debug only).
    if grep -Ei 'selftest|faultplan|FaultInjector|faultinject|syntheticbook|fakehttpserver|epubsamples|stressrig|stressframesink|legacylib|mobifixture|zipfixture|readerspike' "$allsym" > "$out/nm-leaked.txt"; then
        echo "error: developer-tool symbols in the release binary:" >&2
        head -20 "$out/nm-leaked.txt" >&2
        exit 1
    fi
    # Performance diagnostics are debug only too. Members and vtables are matched: a signature that
    # merely takes a PerfProbe pointer (always null in release) is not diagnostic code.
    if grep -E 'PerfProbe::|for PerfProbe|RenderDiag::|addDiagMeta|recordFrameDiagnostics' \
            "$allsym" > "$out/nm-diagnostics.txt"; then
        echo "error: diagnostic symbols in the release binary:" >&2
        head -20 "$out/nm-diagnostics.txt" >&2
        exit 1
    fi
    echo "release build ok: 0 undefined BerryReader symbols, no developer-tool or diagnostic symbols"
    package_bar build/com.berryreader.app-release.bar Device-Release
    exit 0
fi

out="$project/build/arm"
mkdir -p "$out"
cd "$out"
# Device + debug, the same configuration Momentics used for Device-Debug.
qmake -spec blackberry-armv7le-qcc "$project/BerryReader.pro" \
    CONFIG+=device CONFIG+=debug CONFIG-=release \
    "DESTDIR=$(cygpath -m "$out/o.le-v7-g")"
make -j"${JOBS:-4}"

package_bar build/com.berryreader.app.bar Device-Debug
