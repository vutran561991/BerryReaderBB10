#include "filehash.h"

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <openssl/sha.h>

#include "core/importpolicy.h"

using berryreader::core::kImportChunkBytes;
using berryreader::core::toHex;

namespace {

/** Chunks between two throttle calls: 16 x 64 KB = 1 MiB. */
const int kChunksPerSlice = 16;

} // namespace

FileHashResult sha256File(const QString &path, const QAtomicInt *cancel, IScanThrottle *throttle,
                          QString *hex, qint64 *bytes)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) {
        return kFileHashIo;
    }
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        return kFileHashIo;
    }
    SHA256_CTX context;
    if (SHA256_Init(&context) != 1) {
        return kFileHashIo;
    }
    QByteArray buffer(kImportChunkBytes, '\0');
    qint64 total = 0;
    int chunks = 0;
    for (;;) {
        if (cancel && int(*cancel) != 0) {
            return kFileHashStopped;
        }
        const qint64 count = in.read(buffer.data(), kImportChunkBytes);
        if (count < 0) {
            return kFileHashIo;
        }
        if (count == 0) {
            break;
        }
        SHA256_Update(&context, buffer.constData(), static_cast<size_t>(count));
        total += count;
        if (++chunks % kChunksPerSlice == 0 && throttle && !throttle->afterSlice()) {
            return kFileHashStopped;
        }
    }
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256_Final(digest, &context);
    *hex = QString::fromStdString(toHex(digest, SHA256_DIGEST_LENGTH));
    if (bytes) {
        *bytes = total;
    }
    return kFileHashOk;
}
