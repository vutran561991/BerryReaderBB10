# Building BerryReader

BerryReader builds natively on Windows with the archived **BlackBerry 10 Native SDK 10.3.1**
(qcc, qmake, make, lrelease and the BAR packager). The output is an **unsigned
development-mode BAR** for armle-v7 devices.

## 1. Prerequisites

| Tool | Notes |
| --- | --- |
| Windows 10/11 + Git for Windows | All scripts run in **Git Bash** |
| Java on `PATH` | Runs the BAR packager (tested with Java 11) |
| Node.js on `PATH` | Runs `scripts/check-qml.js` before every build |
| BB10 Native SDK 10.3.1 | Installed by `scripts/setup-sdk.sh` (next section) |
| Visual Studio 2022 with C++ desktop tools | Optional: host unit tests only |

No package manager step is needed: every library the app compiles in is vendored in
`third_party/`, and the rest comes from the SDK sysroot.

## 2. Install the SDK (one time)

```sh
sh scripts/setup-sdk.sh
```

The script downloads three files from the archive.org item `bbdevtools` (copies of BlackBerry's
SDK downloads) into `C:\bbndk\_dl`, checks their SHA-1, unpacks them into `C:\bbndk` and reports
missing tools. Use a short path with no spaces. To install elsewhere, set `BBNDK`
(for example `BBNDK=/d/bbndk`) for this script and for every build script.

| File | Size | SHA-1 |
| --- | --- | --- |
| `bbndk.win32.tools.10.3.1.12.zip` (host tools: qcc, qmake, make, moc, packager) | 304,910,772 | `177fdd6ebb611802e9919398a159cde21d6d8fe8` |
| `bbndk.win32.libraries.10.3.1.995.zip` (target sysroot, Cascades / Qt 4.8) | 1,607,600,440 | `6a48b68b8e891656eb18083b06eb42192e0d8093` |
| `bbndk.win32.qconfigmk.10.3.1.995.zip` (`qconfig.mk`) | 5,492 | - |

Manual alternative:

```sh
mkdir -p /c/bbndk/_dl && cd /c/bbndk/_dl
curl -fLO https://archive.org/download/bbdevtools/bbndk.win32.tools.10.3.1.12.zip
curl -fLO https://archive.org/download/bbdevtools/bbndk.win32.libraries.10.3.1.995.zip
curl -fLO https://archive.org/download/bbdevtools/bbndk.win32.qconfigmk.10.3.1.995.zip
sha1sum *.zip
cd /c/bbndk && for z in _dl/*.zip; do unzip -q -o "$z"; done
```

## 3. Build

```sh
sh scripts/build-win.sh                     # debug BAR (with developer tools)
BR_BUILD=release sh scripts/build-win.sh    # release BAR (no developer tools)
```

| Build | Output | Contents |
| --- | --- | --- |
| Debug (`Device-Debug`) | `build/com.berryreader.app.bar` | Executable `BerryReader`, `BR_DEVTOOLS` defined: self-tests, diagnostics, fault injection and the Developer tools page |
| Release (`Device-Release`) | `build/com.berryreader.app-release.bar` | Shared library `BerryReader.so`, no developer tools or diagnostics |

What `build-win.sh` does:

1. Sets the same environment as the SDK's `bbndk-env` script (`QNX_HOST`, `QNX_TARGET`,
   `QNX_CONFIGURATION`, `MAKEFLAGS`, `PATH`).
2. Runs the strict QML check (`scripts/check-qml.sh`): every property, signal handler and enum in
   `assets/*.qml` and `devtools/*.qml` is checked against the SDK's `plugins.qmltypes`.
3. Compiles translations with `lrelease` into `build/qm/`.
4. Builds libmobi as `build/libmobi/libmobi.so` (`scripts/build-libmobi.sh`).
5. Builds HarfBuzz as the static `build/harfbuzz/libharfbuzz.a` (`scripts/build-harfbuzz.sh`).
6. Runs `qmake -spec blackberry-armv7le-qcc` and `make`.
7. Release only: checks with `nm` that the library has no undefined BerryReader symbols and no
   developer-tool or diagnostic symbols. The build fails otherwise.
8. Packages the BAR with `blackberry-nativepackager -devMode` for the matching configuration of
   `bar-descriptor.xml`.

The makefiles do not track headers. After changing a header, remove `build/arm` (debug) or
`build/arm-release` (release) before building again.

## Compilers

- The app and libmobi are compiled with qcc's default compiler, **gcc 4.6.3**
  (`gcc_ntoarmv7le`). `src/core/` must therefore stay C++03.
- HarfBuzz 2.7.4 needs C++11, so it alone uses the SDK's second compiler, **gcc 4.8.3**
  (`-V4.8.3,gcc_ntoarmv7le -Wc,-std=c++11`). This is safe because it is built without exceptions,
  RTTI or the C++ standard library.
- `BerryReader.pro` links `libharfbuzz.a` by full path, because the SDK sysroot contains a
  private, header-less `libharfbuzz.so` that `-lharfbuzz` would pick first.

## libmobi

libmobi 0.12 (LGPL-3.0-or-later) is built as a separate shared library so it can be replaced
(see `THIRD_PARTY.md`). `scripts/build-libmobi.sh` compiles 12 C files with
`third_party/libmobi-build/mobi_config.h` forced in (instead of libmobi's configure step: platform
zlib and libxml2, no DRM support), links `libmobi.so` against the platform `libxml2` and `libz`,
and the BAR ships it as `app/native/lib/libmobi.so` with its licence texts.

## Platform libraries

The app links these SDK libraries, none of which is packaged: Qt 4.8 / Cascades (`QT += sql
network`), `libcrypto` (SHA-256), `libz`, `libxml2`, ICU 49 (`libicuuc`, `libicudata`),
FreeType 2.5.3, Screen, EGL and GLESv2.

## Translations

English is the source language. After changing UI text:

```sh
sh scripts/update-translations.sh   # lupdate: refreshes translations/*.ts
```

Then fill the new `<translation>` entries (Qt Linguist or by hand). `lupdate` prints
"Could not find qmake configuration" warnings; they are harmless.

## Installing on a device

The BAR is unsigned and packaged in development mode. Install it with a BB10 sideload tool, or
with Development Mode on and a debug token on the device. If you use a debug token, `<author>` in
`bar-descriptor.xml` must match the token's developer name. Never commit signing keys, tokens or
passwords (`*.p12`, `*.csj` and `.env` are git-ignored).

Permissions requested: `access_shared` (books in Documents and on the SD card, log files) and
`access_internet` (only for the opt-in Open Library lookup).

## Publishing a release BAR

The prebuilt BAR is attached to a GitHub release, never committed to the repository (`/build/`
is git-ignored). Build it, then rename and hash it inside `build/`:

```sh
BR_BUILD=release sh scripts/build-win.sh
cp build/com.berryreader.app-release.bar build/BerryReader-<version>-release.bar
(cd build && sha256sum BerryReader-<version>-release.bar > SHA256SUMS)
```

Create the release with the BAR and the checksum file as assets (GitHub CLI, or attach both files
on the release page). The README links to the latest release and holds no version or hash, so it
needs no change per release:

```sh
gh release create v<version> build/BerryReader-<version>-release.bar build/SHA256SUMS \
    --title "BerryReader <version>" --notes "Unsigned development-mode release BAR (ARMv7)."
```
