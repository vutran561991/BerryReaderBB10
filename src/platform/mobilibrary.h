#ifndef BERRYREADER_PLATFORM_MOBILIBRARY_H
#define BERRYREADER_PLATFORM_MOBILIBRARY_H

#include <QtCore/QString>

/**
 * Facts about the libmobi shared library the app is linked against. libmobi is
 * LGPL-3.0-or-later and ships as app/native/lib/libmobi.so (THIRD_PARTY.md); the dynamic
 * loader maps it before main() runs, so these calls only read what is already loaded.
 * Thread-safe: libmobi keeps no state for these calls.
 */
namespace MobiLibrary {

/** The pinned release the app was built against (third_party/libmobi-build/libmobi_version.h). */
QString buildVersion();

/** The version reported by the loaded library (mobi_version()). */
QString runtimeVersion();

/**
 * The file the loaded library was mapped from (dladdr on mobi_version), so a log shows
 * whether app/native/lib/libmobi.so or some other copy was used.
 *
 * @return the path, or an empty string when the loader cannot tell
 */
QString loadedPath();

/** One log line: runtime version, build version and loaded path. Called once at startup. */
void logVersion();

} // namespace MobiLibrary

#endif
