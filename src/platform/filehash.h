#ifndef BERRYREADER_PLATFORM_FILEHASH_H
#define BERRYREADER_PLATFORM_FILEHASH_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include "scanthrottle.h"

/** How sha256File ended. */
enum FileHashResult {
    kFileHashOk,        ///< `hex` and `bytes` are set.
    kFileHashIo,        ///< The file could not be opened or read (or is not a regular file).
    kFileHashStopped    ///< The cancel flag was set, or the throttle asked to stop.
};

/**
 * Lower-case hex SHA-256 of a book file (OpenSSL libcrypto, already linked), read read-only and
 * unbuffered in 64 KB chunks: memory stays flat whatever the size, and the original is never
 * written. The cancel flag is read every chunk and `throttle` (may be null) is called about every
 * 1 MiB, so a governed scan can pace it. Identity of a book = this value.
 * Blocking: never on the UI thread.
 * @param bytes receives the number of bytes hashed (may be null)
 */
FileHashResult sha256File(const QString &path, const QAtomicInt *cancel, IScanThrottle *throttle,
                          QString *hex, qint64 *bytes);

#endif
