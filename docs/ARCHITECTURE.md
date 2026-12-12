# Architecture

```
Cascades QML pages (assets/*.qml)
        │  context objects, signals
        ▼
UI-thread controllers (src/*.cpp, src/platform: LibraryModel, ReadingSession, ProcessingQueue,
                      BookEditor, MetadataLookup, ReaderSettings, InputController ...)
        │  queued signals only
        ▼
Worker threads (src/platform: ProcessingWorker, LibraryOpsWorker, ReadingWorker,
                NativeWorkerPool, OpenLibraryWorker ...) ── each with its own SQLite connection
        │
        ▼
Platform-independent core (src/core) ── C++03, no Qt / BB10 / FreeType / HarfBuzz / ICU headers
```

## Layers

- **`src/core/`**: pure logic, host-tested with doctest: ZIP and EPUB rules, sanitiser policy, BBIF
  format reader/writer and validation, text shaping and layout data, pagination, anchors,
  library policy, job state machine, resource governor, JSON parser, Open Library URL rules.
  It must build with both MSVC (tests) and gcc 4.6.3 (device), hence C++03.
- **`src/platform/`**: Qt 4.8 / Cascades / BB10 services: storage paths, SQLite repositories,
  parsers (`EpubParser`, `MobiParser`, `TxtParser`), the BBIF builder and store, the processing
  queue, the native renderer and its render surfaces, input, settings, network client.
- **`src/devtools/`** and `devtools/DevToolsPage.qml`: self-tests, diagnostics and fault
  injection. They are compiled only when `BR_DEVTOOLS` is defined (debug builds). The release
  build gate in `scripts/build-win.sh` fails if any of their symbols reach a release binary.
- **`assets/`**: QML pages and small JavaScript helpers. The UI talks to the renderer only through
  `IReaderViewport`.

## Library: books used in place

- The library holds up to 16 **library folders** (scanned as the folder plus one level of
  subfolders) and individually added files, on device storage or the SD card. Books are never
  copied or moved. Only the user-confirmed delete flow deletes a book file.
- `LibraryScanner` runs at startup, on return to the foreground, when the SD card is mounted and
  on Refresh. It hashes only new or changed files and relinks moved files by size and SHA-256.
  There is no polling timer.
- **Availability** (file exists and is readable) is computed at run time. A book whose file is
  missing is greyed out and becomes usable again when the file returns.

## Processing queue and BBIF

Every book is converted once into **BBIF**, BerryReader's canonical binary book format
(`manifest.json`, `toc.json`, `content.bin`, `content.idx`, `styles.bin`, `resources/`), stored in
`shared/documents/BerryReader/BBIF/<bookId>/<generation>/`.

- `ProcessingWorker` is the **only** builder thread (low priority, FIFO). Book states:
  QUEUED, PROCESSING, READY, PAUSED, FAILED. Only READY books open.
- The builder pauses in place at yield points while the user scrolls, turns pages or opens a book,
  and while the app is in the background.
- A failed build is retried up to 3 times, then the book is FAILED until the user retries it.
- **Durable commit:** fsync files and directories, `rename(staging, final)`, fsync the parent,
  validate, then one database transaction. A crash at any step leaves either an orphan staging
  folder or an unreferenced generation, which `StartupRecovery` removes at the next start.
- **Untrusted store:** the BBIF folder is in shared storage, so other apps could change it. Every
  open audits the active generation: no symlinks, expected names only, size and count limits,
  SHA-256 of the metadata files against digests kept in the private database, and per-chunk CRC32
  for the content.

## Native renderer

- Text is shaped with **HarfBuzz** (vendored 2.7.4) over the SDK's **FreeType 2.5.3**. Bidi and
  line breaking come from the SDK's **ICU 49**. Fallback fonts cover Hebrew and Arabic runs.
- Layout is virtualised and paginated incrementally from BBIF chunks. Rendering is scheduled on
  worker threads. Bounded L1/L2/L3 caches (glyph atlas, page frames, disk layout cache) stay
  within a memory budget, and neighbouring pages are preloaded.
- Two surfaces implement `IRenderSurface`: a CPU surface (`ImageView`, the default) and a GPU
  surface (`ForeignWindowControl` + Screen / EGL / GLES 2).
- **Reading positions are logical anchors** (chapter + text offset), never pages or pixels, so
  they survive font, margin and mode changes.

## Storage and data

- Every path comes from `StoragePaths`. The database, covers and the layout cache are
  app-private. BBIF generations are in shared storage (see above).
- SQLite through QtSql. The schema version is `PRAGMA user_version`. Pending upgrade steps run at
  startup, one transaction per step. A database newer than the app is never opened.
- Tables include `books`, `book_sources`, `library_folders`, `processing_jobs`, `reading_state`,
  `bookmarks`, `chapters`, `toc`, `fonts`, `preferences` and `metadata_cache`.
- A QtSql connection belongs to the thread that opened it. Each worker opens its own connection.

## Security rules

- Ebook content is **untrusted**: ZIP entries are checked before extraction (entry count, total
  size, compression ratio, zip-slip, symlinks, duplicates), HTML is reduced to whitelisted markup,
  and scripts and remote resources are never loaded.
- DRM-protected books are refused. No DRM removal.
- Network use is limited to the opt-in Open Library lookup: HTTPS only, only
  `openlibrary.org` and `covers.openlibrary.org` (redirect targets included), bounded responses,
  1 request per second. TLS errors are never ignored.
- No telemetry, account or backend.

## Threading rules

- No file, parse, shape, layout, decode or network work on the UI thread.
- Cascades objects stay on the UI thread. An EGL context stays on its owner thread.
- Every cache, queue, thread and timer is bounded.
- A resource governor caps the CPU share of background work (Balanced / Eco profiles) and pauses
  it on low battery, low memory, low disk or while the user is interacting.

## Diagnostics

The app log (`src/debuglog.*`) is written under `shared/documents/BerryReader/`. Debug builds
(`BR_DEVTOOLS`) add the self-tests, performance probes and numeric render diagnostics.
Diagnostics are numbers only: never book text, titles or file names.
