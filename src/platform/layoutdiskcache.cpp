#include "layoutdiskcache.h"

#include <QtCore/QDebug>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include <cstdio>

#include "core/diskquota.h"
#include "core/importpolicy.h"

namespace core = berryreader::core;

namespace {

const char *const kPartSuffix = ".part";

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

bool isPartFile(const QString &name)
{
    return name.endsWith(QLatin1String(kPartSuffix)) &&
           core::isLayoutCacheFileName(utf8(name.left(name.size() - 5)));
}

} // namespace

LayoutDiskCache::LayoutDiskCache(const StoragePaths &paths)
    : m_paths(paths)
{
}

bool LayoutDiskCache::isSafeToDelete(const QString &absolutePath) const
{
    const QString prefix = m_paths.root() + "/";
    if (!absolutePath.startsWith(prefix)) {
        return false;
    }
    const std::string rel = utf8(absolutePath.mid(prefix.size()));
    return core::isSafeLayoutCachePath(rel) && !core::isProtectedStoragePath(rel);
}

LayoutDiskCache::LoadStatus LayoutDiskCache::load(const QString &bookId,
                                                  const core::LayoutCacheKey &key,
                                                  std::vector<core::LayoutBlock> *blocks,
                                                  core::CacheBudget *budget) const
{
    const QString dir = m_paths.layoutCacheDirectory(bookId);
    const std::string name = core::layoutCacheFileName(key);
    if (dir.isEmpty() || name.empty()) {
        return kMiss;
    }
    const QString path = dir + "/" + QString::fromLatin1(name.c_str());
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) {
        return kMiss;
    }
    const qint64 size = info.size();
    if (size <= 0 || static_cast<unsigned long long>(size) > core::kMaxLayoutCacheFileBytes) {
        // An empty or oversized file can only be damage: drop it.
        return isSafeToDelete(path) && QFile::remove(path) ? kRebuilt : kMiss;
    }
    const unsigned long long reserved = static_cast<unsigned long long>(size);
    if (budget && !budget->tryReserve(core::kCacheTemp, reserved)) {
        return kMiss;
    }
    QFile file(path);
    QByteArray bytes;
    if (file.open(QIODevice::ReadOnly)) {
        bytes = file.readAll();
        file.close();
    }
    core::LayoutDecodeStatus status = core::kLayoutDecodeCorrupt;
    if (bytes.size() == size) {
        status = core::decodeLayoutWindow(
            reinterpret_cast<const unsigned char *>(bytes.constData()),
            static_cast<std::size_t>(bytes.size()), key, blocks);
    }
    bytes.clear();
    if (budget) {
        budget->release(core::kCacheTemp, reserved);
    }
    if (status == core::kLayoutDecodeOk) {
        return kHit;
    }
    // Damaged, another format version, or another key under this name: all regenerable.
    qWarning() << "[layoutcache] discarding unusable cache file, status" << static_cast<int>(status);
    return isSafeToDelete(path) && QFile::remove(path) ? kRebuilt : kMiss;
}

bool LayoutDiskCache::store(const QString &bookId, const core::LayoutCacheKey &key,
                            const std::vector<core::LayoutBlock> &blocks) const
{
    const QString dir = m_paths.layoutCacheDirectory(bookId);
    const std::string name = core::layoutCacheFileName(key);
    if (dir.isEmpty() || name.empty() || !isSafeToDelete(dir)) {
        return false;
    }
    const QString finalPath = dir + "/" + QString::fromLatin1(name.c_str());
    if (QFileInfo(finalPath).isFile()) {
        return true;
    }
    std::vector<unsigned char> bytes;
    if (!core::encodeLayoutWindow(key, blocks, &bytes)) {
        return false;
    }
    // A book deleted while its window was being laid out must not get an orphan folder back.
    if (!QFileInfo(m_paths.bookDirectory(bookId)).isDir() || !QDir().mkpath(dir)) {
        return false;
    }
    const QString partPath = finalPath + QLatin1String(kPartSuffix);
    QFile part(partPath);
    if (!part.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 written = part.write(reinterpret_cast<const char *>(&bytes[0]),
                                      static_cast<qint64>(bytes.size()));
    part.close();
    // One POSIX rename: Qt 4.8 QFile::rename can fall back to copy.
    if (written != static_cast<qint64>(bytes.size()) ||
        std::rename(QFile::encodeName(partPath).constData(),
                    QFile::encodeName(finalPath).constData()) != 0) {
        QFile::remove(partPath);
        return false;
    }
    enforceQuota(bookId, QString::fromLatin1(name.c_str()));
    return true;
}

bool LayoutDiskCache::erase(const QString &bookId, const core::LayoutCacheKey &key) const
{
    const QString dir = m_paths.layoutCacheDirectory(bookId);
    const std::string name = core::layoutCacheFileName(key);
    if (dir.isEmpty() || name.empty()) {
        return false;
    }
    const QString path = dir + "/" + QString::fromLatin1(name.c_str());
    return isSafeToDelete(path) && QFile::remove(path);
}

void LayoutDiskCache::enforceQuota(const QString &bookId, const QString &keepName) const
{
    const QString dir = m_paths.layoutCacheDirectory(bookId);
    if (dir.isEmpty() || !isSafeToDelete(dir)) {
        return;
    }
    const QFileInfoList entries = QDir(dir).entryInfoList(QDir::Files | QDir::NoSymLinks);
    std::vector<core::DiskCacheFile> files;
    std::vector<QString> paths;
    for (int i = 0; i < entries.size(); ++i) {
        const QString fileName = entries.at(i).fileName();
        if (isPartFile(fileName)) {
            // Left by an interrupted write; the only writer is this thread, so it is stale.
            if (isSafeToDelete(entries.at(i).absoluteFilePath())) {
                QFile::remove(entries.at(i).absoluteFilePath());
            }
            continue;
        }
        if (!core::isLayoutCacheFileName(utf8(fileName))) {
            continue;
        }
        files.push_back(core::DiskCacheFile(
            utf8(fileName), static_cast<unsigned long long>(entries.at(i).size()),
            static_cast<long long>(entries.at(i).lastModified().toTime_t())));
        paths.push_back(entries.at(i).absoluteFilePath());
    }
    const core::DiskQuotaPlan plan = core::planDiskQuota(
        files, core::kLayoutCacheQuotaBytes, core::kLayoutCacheMaxFiles, utf8(keepName));
    for (std::size_t i = 0; i < plan.evict.size(); ++i) {
        const QString &victim = paths[plan.evict[i]];
        if (isSafeToDelete(victim)) {
            QFile::remove(victim);
        }
    }
}

bool LayoutDiskCache::clearBook(const QString &bookId) const
{
    const QString dir = m_paths.layoutCacheDirectory(bookId);
    if (dir.isEmpty() || !isSafeToDelete(dir)) {
        return false;
    }
    // Only cache/layout: includeOptimized = false keeps optimized/ (the BBIF content).
    return m_paths.cleanBookCaches(bookId, false);
}

bool LayoutDiskCache::clearAll(int *booksCleared) const
{
    int cleared = 0;
    bool ok = true;
    const QDir library(m_paths.libraryDirectory());
    if (library.exists()) {
        const QFileInfoList books = library.entryInfoList(
            QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (int i = 0; i < books.size(); ++i) {
            const QString id = books.at(i).fileName();
            if (!core::isValidBookId(utf8(id))) {
                continue;
            }
            if (clearBook(id)) {
                ++cleared;
            } else {
                ok = false;
            }
        }
    }
    if (booksCleared) {
        *booksCleared = cleared;
    }
    return ok;
}

int LayoutDiskCache::fileCount(const QString &bookId, qint64 *totalBytes) const
{
    qint64 total = 0;
    int count = 0;
    const QString dir = m_paths.layoutCacheDirectory(bookId);
    if (!dir.isEmpty()) {
        const QFileInfoList entries = QDir(dir).entryInfoList(QDir::Files | QDir::NoSymLinks);
        for (int i = 0; i < entries.size(); ++i) {
            if (core::isLayoutCacheFileName(utf8(entries.at(i).fileName()))) {
                ++count;
                total += entries.at(i).size();
            }
        }
    }
    if (totalBytes) {
        *totalBytes = total;
    }
    return count;
}
