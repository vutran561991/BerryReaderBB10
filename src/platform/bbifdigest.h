#ifndef BERRYREADER_PLATFORM_BBIFDIGEST_H
#define BERRYREADER_PLATFORM_BBIFDIGEST_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include <cstddef>
#include <string>

#include "bbifbuilder.h"
#include "core/bbifvalidate.h"

/** How a digest computation ended. */
enum BbifDigestResult {
    kBbifDigestOk,        ///< The hex digest was written.
    kBbifDigestIoError,   ///< The file could not be opened or read.
    kBbifDigestStopped    ///< The build was cancelled while hashing.
};

/** Lower-case hex SHA-256 of `size` bytes (OpenSSL libcrypto, already linked). */
std::string bbifSha256OfBytes(const char *data, std::size_t size);

/**
 * Lower-case hex SHA-256 of a file, read in 64 KB chunks with a yield point between chunks (a
 * pause waits here, a cancel returns kBbifDigestStopped). Works on the bytes as stored, so the
 * digest is of what a later reader will see. Runs on the builder thread.
 */
BbifDigestResult bbifSha256OfFile(const QString &path, const QAtomicInt *cancel,
                                  IBbifProgressSink *sink, std::string *hex);

/**
 * Digests of the four small files of a staged generation (manifest.json, content.idx, styles.bin,
 * toc.json) as written in `generationDir`, for the private database. A yield
 * point sits between the files. \c content.bin is not hashed: its chunks carry a CRC32 listed in
 * the digested index.
 * @param manifestText optional already-known manifest text (hashed from memory when not null)
 * @param tocText      optional already-known toc text
 */
BbifDigestResult bbifDigestGeneration(const QString &generationDir, const std::string *manifestText,
                                      const std::string *tocText, const QAtomicInt *cancel,
                                      IBbifProgressSink *sink,
                                      berryreader::core::BbifDigests *digests);

#endif
