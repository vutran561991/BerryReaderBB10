# Agent instructions

Read `README.md`, `docs/BUILD.md`, `docs/ARCHITECTURE.md` and `tests/README.md` before changing code.

## Target
- BlackBerry 10.3.x, ARMv7, native Qt 4.8 / Cascades with the BB10 Native SDK 10.3.1. Primary device: BlackBerry Passport.
- Do not add React/Node runtime or online service dependencies to the app. Node.js is a build-time check tool only.
- Use only APIs that exist in the SDK 10.3.1 (Qt 4.8, Cascades 10.3). Avoid speculative APIs: check the SDK headers and `plugins.qmltypes`, then build and test.

## Code rules
- `src/core/` stays C++03 with no Qt, BB10, FreeType, HarfBuzz or ICU headers, and is host-tested (`tests/host`). Add new core files to both `BerryReader.pro` and `tests/host/CMakeLists.txt`.
- Parsers stay independent of the renderer and QML. The UI reaches the renderer only through `IReaderViewport`.
- All storage paths go through `StoragePaths`.
- Original books in the user's library folders are never modified. They are deleted only by the user-confirmed delete flow. Cache cleanup never touches originals, the database or user fonts/covers.
- Reading positions are logical anchors, never pages or pixels. Content state and metadata state are separate.
- No file, parse, shape, layout, decode or network work on the UI thread. Cascades objects stay on the UI thread; an EGL context stays on its owner thread.
- No unbounded caches, queues, threads or timers.
- Ebook content is untrusted: no scripts, no external resource loading, no TLS bypass.
- Self-tests, diagnostics, `PerfProbe` and fault-injection hooks (`src/platform/faultinject.h`) exist only in `BR_DEVTOOLS` (debug) builds; guard new calls the same way. `BR_BUILD=release sh scripts/build-win.sh` must pass its symbol gate. Diagnostics are numbers only, never book text, titles or file names.
- QML must pass `scripts/check-qml.sh` (strict in the build). Use QtQuick types only through `import QtQuick 1.0 as QtQuick`.

## Process
- Validate with a build (`sh scripts/build-win.sh`, and the release build for anything touching `BR_DEVTOOLS`) and the host tests (`sh scripts/test-host.sh`).
- Never claim device testing without logs from actual hardware. Never invent performance measurements.
- Treat unsigned packaging and volume-key interception as unverified until proven on a device.
- Keep changes small and separate from unrelated refactoring. Update the docs with each change that affects them.
- Keep design reference art out of `assets/` (everything in `assets/` is packaged into the BAR).
