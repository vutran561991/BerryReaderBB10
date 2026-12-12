# BerryReader

*A new chapter for BlackBerry 10.*

A native, lightweight and privacy-focused ebook reader, built with care for a platform worth keeping alive.

## Welcome back to BB10

BlackBerry has always held a special place in my heart. Even after all these years, there is still something special about picking up a BlackBerry and using it.

I believe BB10 still deserves thoughtful, well-crafted applications.

BerryReader is my small contribution to keeping the platform alive — a native ebook reader built from the ground up to be fast, lightweight and comfortable to use on BlackBerry 10 devices.

No accounts. No tracking. No distractions. Just you, your BlackBerry and a good book.

This is only the beginning. There is much more I would love to bring to BerryReader in future updates.

Thank you to everyone who continues to keep BlackBerry alive.

**Happy reading!**

## About

BerryReader is a native, offline ebook reader designed specifically for **BlackBerry 10**, with particular attention to the BlackBerry Passport and its touch-sensitive physical keyboard.

Built using Cascades, Qt 4.8 and a custom native C++ text rendering engine powered by FreeType, HarfBuzz and ICU, BerryReader is designed to make the most of BB10 hardware without relying on Android runtimes or embedded web-based readers.

Your books stay yours. BerryReader requires no account, no backend and no telemetry. Simply add your books and start reading.

## Design Philosophy

BerryReader is built around a few simple principles:

- **Native first** — Built specifically for BlackBerry 10 using its native technologies.
- **Performance matters** — Designed with the limitations of older hardware in mind.
- **Lightweight by design** — Minimize unnecessary processing, memory usage and background activity.
- **Keyboard first** — Make the physical keyboard a meaningful part of the reading experience.
- **Offline first** — Your library should work without an internet connection.
- **Privacy by default** — No accounts, tracking or unnecessary network activity.
- **Reading comes first** — A clean, distraction-free experience that respects the content.
- **Respect the platform** — Preserve the character and design language that make BlackBerry 10 unique.

## Features

### Supported Formats

- EPUB (reflowable)
- TXT
- MOBI
- PRC
- AZW3

MOBI, PRC and AZW3 support is provided through libmobi. DRM-protected books are not supported.

### Library Management

- Import individual books or entire folders from device storage or an SD card.
- Folder scanning up to one directory level.
- Books are accessed in place — original files are never copied or modified.
- Background book preparation for the native rendering engine.
- Grid and list library views.
- Embedded or automatically generated book covers.
- Search, sorting and library filtering.
- Book availability and processing status indicators.

### Reading Experience

- Custom native C++ text rendering engine.
- Page-based and continuous scrolling modes.
- Distraction-free fullscreen reading.
- Table of contents and bookmarks.
- Navigate directly to a reading position.
- Internal book links and embedded illustrations.
- Persistent reading progress.
- Reading positions preserved when changing fonts or layout settings.

### Typography & Appearance

- Built-in Literata, Noto Serif and Noto Sans fonts.
- Support for custom font files.
- Adjustable font sizes up to 60.
- Configurable line spacing, margins and text alignment.
- Light, dark and sepia reading themes.
- Custom paper appearance.
- Full control over reading preferences.

### Physical Keyboard Integration

Designed with the BlackBerry Passport in mind:

- Space to move forward.
- Shift + Space to move backward.
- Touch-sensitive keyboard swipe gestures.
- Configurable physical controls.
- Optional volume-key page navigation (experimental).

### Metadata & Book Covers

- Manually edit book titles, authors and covers.
- Optional Open Library metadata lookup.
- Preview suggested metadata before applying changes.
- Metadata lookup is disabled by default and only runs when explicitly requested.
- Network requests for metadata lookup are limited to HTTPS connections to openlibrary.org.

Metadata changes are only applied after your confirmation.

### Language Support

- English user interface.
- Vietnamese user interface.
- Support for Vietnamese text rendering.

### Privacy

BerryReader is designed to respect your privacy.

- No user accounts.
- No analytics or telemetry.
- No backend services.
- No advertising.
- No automatic network requests.
- No modification of original ebook files.

An internet connection is only required when you explicitly use the optional Open Library lookup feature.

## Device Compatibility

BerryReader targets BlackBerry 10 devices using the ARMv7 architecture.

| Device | Testing Status |
| --- | --- |
| BlackBerry Passport | Primary target — testing in progress |
| BlackBerry Passport Silver Edition | Not yet verified |
| BlackBerry Classic | Not yet verified |
| BlackBerry Q10 | Not yet verified |
| BlackBerry Q5 | Not yet verified |
| BlackBerry Z10 | Not yet verified |
| BlackBerry Z30 | Not yet verified |
| BlackBerry Leap | Not yet verified |
| Other BB10 devices | Not yet verified |

Compatibility, rendering performance and physical keyboard behavior may vary between devices.

## Development Status

**Current version: 1.0.0**

BerryReader is currently in its early development stage.

A prebuilt, unsigned development-mode BAR is available for testing. Device compatibility and performance testing are ongoing, and some features may still require refinement.

No verified physical-device test results have been published yet.

Community feedback, bug reports and suggestions are always welcome.

## Download & Installation

A prebuilt BAR (`BerryReader-<version>-release.bar`) is attached to the [latest GitHub release](https://github.com/vutran561991/BerryReaderBB10/releases/latest). After downloading, check the file against the `SHA256SUMS` file attached to the same release.

| Property | Details |
| --- | --- |
| Architecture | ARMv7 (armle-v7) |
| Build | Release |
| Developer tools | Excluded |
| Signing | Unsigned |
| Packaging mode | Development mode |

### Installation Notes

The BAR is unsigned and packaged in development mode.

Installation requires a compatible BB10 sideloading tool or a development environment configured with Development Mode and a valid debug token.

Stock firmware may refuse to install or launch the application without an appropriate debug token.

When using a debug token, the `<author>` value in `bar-descriptor.xml` must match the token.

## Build from Source

BerryReader can be built from source on Windows using the BlackBerry 10 Native SDK.

For the complete setup and build instructions, see [docs/BUILD.md](docs/BUILD.md).

### Quick Start

```sh
git clone <this repository> BerryReaderBB10
cd BerryReaderBB10

# One-time SDK setup
sh scripts/setup-sdk.sh

# Build debug BAR
sh scripts/build-win.sh

# Build release BAR
BR_BUILD=release sh scripts/build-win.sh
```

### Build Outputs

| Build | Output |
| --- | --- |
| Debug | `build/com.berryreader.app.bar` |
| Release | `build/com.berryreader.app-release.bar` |

### Requirements

| Tool | Purpose |
| --- | --- |
| Windows 10/11 | Development environment |
| [Git for Windows](https://git-scm.com/download/win) | Git Bash and required shell utilities |
| BlackBerry 10 Native SDK 10.3.1 | Native application compilation |
| Java (tested with Java 11) | BAR packaging |
| Node.js | QML validation |
| Visual Studio 2022 with C++ desktop tools | Host unit tests only |

The SDK setup script downloads and extracts the required BlackBerry Native SDK into `C:\bbndk`. Approximately 2 GB of storage is required.

There is nothing to `npm install`.

Third-party dependencies, including HarfBuzz, libmobi, minizip, zlib and doctest, are included in the `third_party/` directory.

## Architecture

BerryReader separates its platform-independent reading engine from BlackBerry-specific services and user interface components.

The application is built around:

- Native C++ core.
- Custom text rendering engine.
- FreeType font rendering.
- HarfBuzz text shaping.
- ICU Unicode processing.
- Background book preparation.
- Qt and Cascades integration.
- QML-based native user interface.

The platform-independent core uses C++03 to maintain compatibility with the BB10 toolchain and allows unit testing outside the device environment.

For more information, see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Tests

BerryReader includes host-side unit tests and source validation tools.

```sh
# Run platform-independent C++ unit tests
sh scripts/test-host.sh

# Validate source files and QML
sh scripts/check-source.sh
```

Host unit tests use MSVC and doctest.

QML validation checks application components against the BB10 SDK type information.

Additional developer tools and self-tests are available in debug builds only.

See [tests/README.md](tests/README.md) for more information.

## Repository Layout

| Path | Description |
| --- | --- |
| `src/` | Native C++ application source code |
| `src/core/` | Platform-independent C++03 core |
| `src/platform/` | Qt, BB10 services, workers and native renderer |
| `src/devtools/` | Debug-only self-tests |
| `assets/` | QML pages, JavaScript helpers, icons, paper swatches and bundled fonts |
| `devtools/` | Debug-only developer tools interface |
| `translations/` | Qt Linguist translation files |
| `third_party/` | Vendored third-party libraries |
| `scripts/` | SDK setup, build, packaging and validation scripts |
| `tests/` | Host unit tests and QML validation cases |
| `docs/` | Technical documentation |
| `BerryReader.pro` | qmake project configuration |
| `bar-descriptor.xml` | BlackBerry application descriptor |

## Roadmap

BerryReader will continue to evolve with a focus on reading quality, native performance and the BlackBerry experience.

Potential areas for future development include:

- Improved rendering and pagination performance.
- Faster book preparation and loading.
- Further memory and CPU optimization.
- Improved battery efficiency.
- Enhanced typography and reading customization.
- Improved physical keyboard navigation.
- Expanded device compatibility.
- Improved library organization and metadata management.
- Better support for complex ebook layouts.
- Additional reading features based on community feedback.

The roadmap is intentionally flexible. Performance, stability and the core reading experience will always take priority over adding unnecessary features.

## Community & Feedback

BerryReader is a passion project for the BlackBerry community.

If you are still using a BlackBerry 10 device, your feedback is especially valuable.

You are welcome to:

- Report bugs through GitHub Issues.
- Share device compatibility and performance results.
- Suggest improvements and new features.
- Contribute translations.
- Contribute to the source code.

When reporting a problem, please include your device model, BB10 OS version, BerryReader version and the steps needed to reproduce the issue.

Every contribution helps make BerryReader better and keeps the spirit of BlackBerry alive.

## License

BerryReader's own source code is released under the [MIT License](LICENSE).

Third-party components retain their respective licenses.

| Component | License |
| --- | --- |
| HarfBuzz | MIT |
| libmobi | LGPL-3.0-or-later |
| minizip | zlib License |
| Bundled fonts | SIL Open Font License |

libmobi is distributed as a replaceable shared library.

Third-party versions, source references, license information and hashes are documented in [THIRD_PARTY.md](THIRD_PARTY.md).

---

**BerryReader — A new chapter for BlackBerry 10.**

*Built with passion. Designed for BlackBerry. Made for readers.*

Keep BlackBerry alive, one page at a time.