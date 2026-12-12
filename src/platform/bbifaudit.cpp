#include "bbifaudit.h"

#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtGui/QImageReader>

#include <dirent.h>
#include <sys/stat.h>
#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "bbifdigest.h"
#include "bbifstore.h"
#include "core/bbifformat.h"
#include "core/sanitizepolicy.h"

using namespace berryreader::core;

namespace {

/** The most entries one generation folder can have: 5 files, resources/ and the resource files. */
const std::size_t kMaxFolderEntries = 16 + kMaxBbifResources;

/** lstat result of one path; never follows a link. */
struct EntryInfo {
    EntryInfo() : exists(false), isDir(false), isLink(false), size(0) {}
    bool exists;
    bool isDir;
    bool isLink;
    unsigned long long size;
};

EntryInfo statNoFollow(const std::string &path)
{
    EntryInfo info;
    struct stat st;
    if (::lstat(path.c_str(), &st) != 0) {
        return info;
    }
    info.exists = true;
    info.isLink = S_ISLNK(st.st_mode);
    info.isDir = S_ISDIR(st.st_mode);
    info.size = st.st_size < 0 ? 0 : static_cast<unsigned long long>(st.st_size);
    // Anything that is neither a regular file nor a directory (a device, a FIFO, a socket) is
    // reported as a link so the policy refuses it: a generation never holds one.
    if (!info.isLink && !info.isDir && !S_ISREG(st.st_mode)) {
        info.isLink = true;
    }
    return info;
}

std::string toPath(const QString &path)
{
    const QByteArray bytes = QFile::encodeName(path);
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

bool stopped(const QAtomicInt *cancel)
{
    return cancel && int(*cancel) != 0;
}

void setFail(BbifAuditResult *out, BbifError error, const char *which, const QString &detail)
{
    out->error = error;
    out->which = QString::fromLatin1(which);
    out->detail = detail;
}

/** The names found in a directory (no "." and ".."), at most `limit`; false when it has more or cannot be read. */
bool listNames(const std::string &dir, std::size_t limit, std::vector<std::string> *names,
               bool *tooMany)
{
    *tooMany = false;
    DIR *handle = ::opendir(dir.c_str());
    if (!handle) {
        return false;
    }
    bool ok = true;
    for (;;) {
        errno = 0;
        const struct dirent *entry = ::readdir(handle);
        if (!entry) {
            ok = errno == 0;
            break;
        }
        const std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        if (names->size() >= limit) {
            *tooMany = true;
            break;
        }
        names->push_back(name);
    }
    ::closedir(handle);
    return ok;
}

/** One level of the folder walk; returns the first error and collects the resource file paths. */
BbifError walkGeneration(const std::string &genDir, BbifFolderValidator *validator,
                         std::vector<std::string> *resourceFiles, QString *detail)
{
    std::vector<std::string> top;
    bool tooMany = false;
    if (!listNames(genDir, kMaxFolderEntries, &top, &tooMany)) {
        *detail = "cannot list the generation folder";
        return kBbifUnreadable;
    }
    if (tooMany) {
        *detail = "more entries than a generation can hold";
        return kBbifTooManyFiles;
    }
    for (std::size_t i = 0; i < top.size(); ++i) {
        const EntryInfo info = statNoFollow(genDir + "/" + top[i]);
        BbifEntry entry;
        entry.path = top[i];
        entry.isDirectory = info.isDir;
        entry.isSymlink = info.isLink;
        entry.size = info.isDir ? 0 : info.size;
        const BbifError error = validator->addEntry(entry);
        if (error != kBbifOk) {
            *detail = QString("entry refused: %1").arg(QLatin1String(bbifErrorName(error)));
            return error;
        }
        if (!info.isDir || top[i] != kBbifResourcesDir) {
            continue;
        }
        std::vector<std::string> inner;
        if (!listNames(genDir + "/" + top[i], kMaxBbifResources + 1, &inner, &tooMany)) {
            *detail = "cannot list resources/";
            return kBbifUnreadable;
        }
        if (tooMany) {
            *detail = "more resource files than the format allows";
            return kBbifTooManyFiles;
        }
        for (std::size_t r = 0; r < inner.size(); ++r) {
            const std::string rel = std::string(kBbifResourcesDir) + "/" + inner[r];
            const EntryInfo child = statNoFollow(genDir + "/" + rel);
            BbifEntry resource;
            resource.path = rel;
            resource.isDirectory = child.isDir;
            resource.isSymlink = child.isLink;
            resource.size = child.isDir ? 0 : child.size;
            const BbifError refused = validator->addEntry(resource);
            if (refused != kBbifOk) {
                *detail = QString("resource refused: %1").arg(QLatin1String(bbifErrorName(refused)));
                return refused;
            }
            resourceFiles->push_back(rel);
        }
    }
    return validator->finish();
}

/** lstat of BBIF/, BBIF/<id>/ and the generation folder: each must be a real directory. */
BbifError checkAncestors(const StoragePaths &paths, const QString &bookId, const QString &genDir,
                         QString *detail)
{
    const QString chain[] = { paths.bbifRoot(), paths.bbifBookDirectory(bookId), genDir };
    for (int i = 0; i < 3; ++i) {
        const EntryInfo info = statNoFollow(toPath(chain[i]));
        if (!info.exists) {
            *detail = "a generation folder is missing";
            return kBbifMissingFile;
        }
        if (info.isLink) {
            *detail = "a symlink in the generation path";
            return kBbifSymlink;
        }
        if (!info.isDir) {
            *detail = "a generation path component is not a folder";
            return kBbifWrongType;
        }
    }
    return kBbifOk;
}

BbifDigests digestsOf(const QString &genDir, BbifError *error, QString *which)
{
    struct Item { const char *name; const char *file; std::string *target; };
    BbifDigests digests;
    const Item items[4] = {
        { "manifest", kBbifManifestName, &digests.manifest },
        { "index", kBbifIndexName, &digests.index },
        { "styles", kBbifStylesName, &digests.styles },
        { "toc", kBbifTocName, &digests.toc }
    };
    for (int i = 0; i < 4; ++i) {
        if (bbifSha256OfFile(genDir + "/" + QLatin1String(items[i].file), 0, 0, items[i].target) !=
            kBbifDigestOk) {
            *error = kBbifUnreadable;
            *which = QLatin1String(items[i].name);
            return digests;
        }
    }
    *error = kBbifOk;
    return digests;
}

/** The manifest's resource paths and the check of every image header against it. */
BbifError checkResources(const BbifStore &store, const QString &genDir,
                         const std::vector<std::string> &found, QString *detail)
{
    const BbifManifest &manifest = store.manifest();
    std::vector<std::string> declared;
    for (std::size_t i = 0; i < manifest.resources.size(); ++i) {
        declared.push_back(manifest.resources[i].path);
    }
    const BbifError names = compareResourceFiles(declared, found);
    if (names != kBbifOk) {
        *detail = names == kBbifBadPath ? "a manifest resource path is not valid"
                                        : "resources/ does not match the manifest";
        return names == kBbifBadPath ? kBbifBadPath : kBbifResourceMismatch;
    }
    for (std::size_t i = 0; i < manifest.resources.size(); ++i) {
        const BbifResourceEntry &entry = manifest.resources[i];
        // Header only: QImageReader reads the format and size without decoding the pixels.
        QImageReader reader(genDir + "/" + QString::fromUtf8(entry.path.data(),
                                                             static_cast<int>(entry.path.size())));
        const QSize size = reader.size();
        const std::string format = QByteArray(reader.format()).constData();
        const BbifError header = checkResourceHeader(entry.mimeType, entry.width, entry.height,
                                                     format, size.width(), size.height(),
                                                     kMaxContentImagePixels);
        if (header != kBbifOk) {
            *detail = QString("resource %1 does not match its manifest entry").arg(i);
            return header;
        }
    }
    return kBbifOk;
}

} // namespace

BbifFolderAudit::BbifFolderAudit(const StoragePaths &paths)
    : m_paths(paths)
{
}

BbifAuditResult BbifFolderAudit::audit(const QString &bookId, const QString &generation,
                                       const BbifDigests &stored, BbifAuditMode mode,
                                       const QAtomicInt *cancel) const
{
    QElapsedTimer timer;
    timer.start();
    BbifAuditResult out;
    const QString genDir = m_paths.optimizedGenerationDirectory(bookId, generation);
    const QString base = m_paths.bbifRoot();
    // The ids were checked while the path was built; the prefix test is the second line of defence
    // that nothing outside BBIF/ is ever read or written.
    if (genDir.isEmpty() || base.isEmpty() || !genDir.startsWith(base + "/")) {
        setFail(&out, kBbifBadLocation, "location", "invalid book or generation id");
        return out;
    }

    QString detail;
    BbifError error = checkAncestors(m_paths, bookId, genDir, &detail);
    BbifFolderValidator validator((BbifLimits()));
    std::vector<std::string> resourceFiles;
    if (error == kBbifOk) {
        error = validator.checkRoot(false);
        if (error == kBbifOk) {
            error = walkGeneration(toPath(genDir), &validator, &resourceFiles, &detail);
        }
    }
    out.totalBytes = validator.totalBytes();
    if (error != kBbifOk) {
        setFail(&out, error, "walk", detail);
        out.ms = timer.elapsed();
        return out;
    }
    if (stopped(cancel)) {
        setFail(&out, kBbifUnreadable, "walk", "cancelled");
        return out;
    }

    QString which;
    out.digests = digestsOf(genDir, &error, &which);
    if (error != kBbifOk) {
        setFail(&out, error, which.toLatin1().constData(), "cannot read a digested file");
        out.ms = timer.elapsed();
        return out;
    }
    std::string differs;
    const BbifError compared = compareDigests(stored, out.digests, &differs);
    if (compared != kBbifOk) {
        setFail(&out, compared, differs.c_str(), compared == kBbifDigestInvalid
                ? "a stored digest is missing or not a SHA-256"
                : "a digested file differs from the stored SHA-256");
        out.ms = timer.elapsed();
        return out;
    }
    if (stopped(cancel)) {
        setFail(&out, kBbifUnreadable, "digest", "cancelled");
        return out;
    }

    // The four small files are now known to be the ones that were committed, so parsing them is safe.
    BbifStore store(m_paths);
    QString openError;
    if (!store.open(bookId, generation, &openError)) {
        setFail(&out, kBbifStructureInvalid, "structure", openError);
        out.ms = timer.elapsed();
        return out;
    }
    error = checkResources(store, genDir, resourceFiles, &detail);
    if (error != kBbifOk) {
        setFail(&out, error, "resources", detail);
        out.ms = timer.elapsed();
        return out;
    }
    if (mode == kBbifAuditFull) {
        if (stopped(cancel)) {
            setFail(&out, kBbifUnreadable, "crc", "cancelled");
            return out;
        }
        if (!store.verifyIntegrity(&openError)) {
            setFail(&out, kBbifStructureInvalid, "crc", openError);
            out.ms = timer.elapsed();
            return out;
        }
    }
    out.ms = timer.elapsed();
    return out;
}
