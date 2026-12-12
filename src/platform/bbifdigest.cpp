#include "bbifdigest.h"

#include <QtCore/QByteArray>
#include <QtCore/QFile>

#include <openssl/sha.h>

#include "bbifyield.h"
#include "core/importpolicy.h"

using berryreader::core::BbifDigests;
using berryreader::core::kBbifIndexName;
using berryreader::core::kBbifManifestName;
using berryreader::core::kBbifStylesName;
using berryreader::core::kBbifTocName;
using berryreader::core::kImportChunkBytes;
using berryreader::core::toHex;

std::string bbifSha256OfBytes(const char *data, std::size_t size)
{
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char *>(data), size, digest);
    return toHex(digest, SHA256_DIGEST_LENGTH);
}

BbifDigestResult bbifSha256OfFile(const QString &path, const QAtomicInt *cancel,
                                  IBbifProgressSink *sink, std::string *hex)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        return kBbifDigestIoError;
    }
    SHA256_CTX context;
    if (SHA256_Init(&context) != 1) {
        return kBbifDigestIoError;
    }
    QByteArray buffer(kImportChunkBytes, '\0');
    for (;;) {
        if (bbifStopped(cancel, sink)) {
            return kBbifDigestStopped;
        }
        const qint64 count = in.read(buffer.data(), kImportChunkBytes);
        if (count < 0) {
            return kBbifDigestIoError;
        }
        if (count == 0) {
            break;
        }
        SHA256_Update(&context, buffer.constData(), static_cast<size_t>(count));
    }
    unsigned char digest[SHA256_DIGEST_LENGTH];
    SHA256_Final(digest, &context);
    *hex = toHex(digest, SHA256_DIGEST_LENGTH);
    return kBbifDigestOk;
}

BbifDigestResult bbifDigestGeneration(const QString &generationDir, const std::string *manifestText,
                                      const std::string *tocText, const QAtomicInt *cancel,
                                      IBbifProgressSink *sink, BbifDigests *digests)
{
    BbifDigests out;
    if (manifestText != 0) {
        out.manifest = bbifSha256OfBytes(manifestText->data(), manifestText->size());
    } else if (const BbifDigestResult r = bbifSha256OfFile(
                   generationDir + "/" + QString::fromLatin1(kBbifManifestName), cancel, sink,
                   &out.manifest)) {
        return r;
    }
    if (const BbifDigestResult r = bbifSha256OfFile(
            generationDir + "/" + QString::fromLatin1(kBbifIndexName), cancel, sink, &out.index)) {
        return r;
    }
    if (const BbifDigestResult r = bbifSha256OfFile(
            generationDir + "/" + QString::fromLatin1(kBbifStylesName), cancel, sink, &out.styles)) {
        return r;
    }
    if (tocText != 0) {
        out.toc = bbifSha256OfBytes(tocText->data(), tocText->size());
    } else if (const BbifDigestResult r = bbifSha256OfFile(
                   generationDir + "/" + QString::fromLatin1(kBbifTocName), cancel, sink, &out.toc)) {
        return r;
    }
    *digests = out;
    return kBbifDigestOk;
}
