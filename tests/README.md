# Tests

## Host unit tests (`tests/host`)

Unit tests for the platform-independent C++ in `src/core` (no Qt, no BB10 headers), built with
Visual Studio 2022 MSVC and the CMake bundled with Visual Studio, using doctest
(`third_party/doctest`).

```sh
sh scripts/test-host.sh        # Git Bash
```

or `scripts/test-host.ps1` from PowerShell (same steps). Output goes to `build/host-tests`.

The host build also compiles the vendored zlib 1.2.8 and libmobi as static libraries, so the
parsers are tested against the same library versions as on the device.

Rules:
- `src/core` must stay C++03 so the device compiler (gcc 4.6.3, gnu++98) builds the same files.
  The host build uses C++11 only for doctest.
- Add each new `src/core` file to `CORE_SOURCES` in `tests/host/CMakeLists.txt` and to
  `BerryReader.pro`.
- Coverage: at least 80% of lines on every changed `src/core` file. Measure it with
  `sh scripts/coverage-host.sh` (needs OpenCppCoverage; report in `build/host-coverage`).
- Test fixtures (ZIP archives, EPUB and MOBI books, fonts, layouts) are generated in code
  (`src/core/zipfixture.*`, `src/core/mobifixture.*`, `tests/host/*fixture*`); no binary test
  books are stored in the repository.

## QML check (`scripts/check-qml.sh`)

`scripts/check-qml.js` (Node.js) checks every property, signal handler, attached object and enum
used in `assets/*.qml` and `devtools/*.qml` against the SDK's `plugins.qmltypes`, so a
"Cannot assign to non-existent property" error is caught before the BAR is built. It also refuses
QtQuick types unless they are imported as `import QtQuick 1.0 as QtQuick` and used with the
`QtQuick.` prefix. `scripts/check-devonly.js` checks that every use of the debug-only context
objects (`selfTest`, `perfProbe`) in `assets/` is guarded by `devToolsEnabled`, because they do
not exist in a release build.

- `build-win.sh` runs it in strict mode: a missing Node.js or SDK is an error.
- `scripts/check-source.sh` runs it too (plus the file presence check and
  `scripts/test-check-qml.sh`) and skips the QML part with a message when Node.js or the SDK is
  missing.
- `tests/qml/pass`, `tests/qml/fail` and `tests/qml/devonly` are the checkers' own test cases
  (`sh scripts/test-check-qml.sh`).

A QML file that passes can still fail on a device: the check does not replace running the app.

## Device self-tests (debug builds only)

Debug BARs contain a Developer tools page with self-tests that need real hardware (database,
import, rendering, queue recovery, fault injection, input). They are compiled only with
`BR_DEVTOOLS` and are absent from release builds.
