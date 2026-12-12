#include "storagepaths.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>

#include "core/fontcatalog.h"
#include "core/bbifvalidate.h"
#include "core/importpolicy.h"
#include "core/sanitizepolicy.h"

namespace {

bool removeSubtree(const QString &path)
{
    if (path.isEmpty()) {
        return false;
    }
    const QFileInfo info(path);
    if (info.isSymLink() || (info.exists() && !info.isDir())) {
        return QFile::remove(path);
    }
    if (!info.exists()) {
        return true;
    }
    const QFileInfoList entries = QDir(path).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    bool ok = true;
    for (int i = 0; i < entries.size(); ++i) {
        ok = removeSubtree(entries.at(i).absoluteFilePath()) && ok;
    }
    return QDir().rmdir(path) && ok;
}

} // namespace

StoragePaths::StoragePaths(const QString &root)
    : m_root(root)
    , m_sharedRoot(root == defaultRoot() ? defaultSharedRoot() : root + "/shared")
{
}

StoragePaths::StoragePaths(const QString &root, const QString &sharedRoot)
    : m_root(root)
    , m_sharedRoot(sharedRoot)
{
}

QString StoragePaths::defaultSharedRoot()
{
    // "shared" in the sandbox links to user-visible storage when access_shared is granted
    // (the same path debuglog.cpp uses for logs and exports).
    return QDir::currentPath() + "/shared/documents/BerryReader";
}

QString StoragePaths::sharedRoot() const
{
    return m_sharedRoot;
}

QString StoragePaths::bbifRoot() const
{
    return sharedUnder(berryreader::core::bbifRootRelativePath());
}

QString StoragePaths::bbifStagingRoot() const
{
    return sharedUnder(berryreader::core::bbifStagingRootRelativePath());
}

QString StoragePaths::bbifBookDirectory(const QString &bookId) const
{
    return sharedUnder(berryreader::core::bbifBookRelativePath(bookId.toStdString()));
}

QString StoragePaths::defaultRoot()
{
    // The working directory is the app sandbox on BB10; the logger and the self-test use
    // the same `data` folder.
    return QDir::currentPath() + "/data";
}

QString StoragePaths::root() const
{
    return m_root;
}

QString StoragePaths::databaseDirectory() const
{
    return m_root + "/db";
}

QString StoragePaths::databaseFile() const
{
    return databaseDirectory() + "/berryreader.sqlite";
}

QString StoragePaths::libraryDirectory() const
{
    return m_root + "/library";
}

QString StoragePaths::bookDirectory(const QString &bookId) const
{
    return under(berryreader::core::bookFolderPath(bookId.toStdString()));
}

QString StoragePaths::originalDirectory(const QString &bookId) const
{
    return under(berryreader::core::originalFolderPath(bookId.toStdString()));
}

QString StoragePaths::tmpDirectory() const
{
    return m_root + "/tmp";
}

QString StoragePaths::stagingDirectory(const QString &stagingId) const
{
    return under(berryreader::core::stagingFolderPath(stagingId.toStdString()));
}

QString StoragePaths::extractDirectory(const QString &bookId) const
{
    return under(berryreader::core::extractFolderPath(bookId.toStdString()));
}

QString StoragePaths::optimizedDirectory(const QString &bookId) const
{
    return bbifBookDirectory(bookId);
}

QString StoragePaths::optimizedGenerationDirectory(const QString &bookId,
                                                   const QString &generation) const
{
    return sharedUnder(berryreader::core::bbifGenerationRelativePath(bookId.toStdString(),
                                                                     generation.toStdString()));
}

QString StoragePaths::layoutCacheDirectory(const QString &bookId) const
{
    return under(berryreader::core::layoutCacheFolderPath(bookId.toStdString()));
}

QString StoragePaths::bbifStagingDirectory(const QString &bookId) const
{
    return sharedUnder(berryreader::core::bbifStagingRelativePath(bookId.toStdString()));
}

bool StoragePaths::cleanBookCaches(const QString &bookId, bool includeOptimized) const
{
    const QString layoutDir = layoutCacheDirectory(bookId);
    if (layoutDir.isEmpty()) {
        return false;
    }
    bool ok = removeSubtree(layoutDir);
    if (includeOptimized) {
        ok = removeSubtree(optimizedDirectory(bookId)) && ok;
    }
    return ok;
}

bool StoragePaths::cleanCaches(bool includeOptimized) const
{
    bool ok = true;
    const QDir lib(libraryDirectory());
    if (lib.exists()) {
        const QFileInfoList books = lib.entryInfoList(
            QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (int i = 0; i < books.size(); ++i) {
            const QString id = books.at(i).fileName();
            if (berryreader::core::isValidBookId(id.toStdString())) {
                ok = cleanBookCaches(id, includeOptimized) && ok;
            }
        }
    }
    const QString stagingDirs[] = { tmpDirectory(), bbifStagingRoot() };
    for (int d = 0; d < 2; ++d) {
        const QDir staging(stagingDirs[d]);
        if (staging.exists()) {
            const QFileInfoList entries = staging.entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
            for (int i = 0; i < entries.size(); ++i) {
                ok = removeSubtree(entries.at(i).absoluteFilePath()) && ok;
            }
        }
    }
    return ok;
}

QString StoragePaths::coversRoot() const
{
    return m_root + "/covers";
}

QString StoragePaths::coverDirectory(const QString &bookId) const
{
    return under(berryreader::core::coverFolderPath(bookId.toStdString()));
}

QString StoragePaths::coverFile(const QString &bookId) const
{
    const QString dir = coverDirectory(bookId);
    return dir.isEmpty() ? dir : dir + "/cover.jpg";
}

QString StoragePaths::thumbnailFile(const QString &bookId) const
{
    const QString dir = coverDirectory(bookId);
    return dir.isEmpty() ? dir : dir + "/thumb.jpg";
}

QString StoragePaths::coverStagingDirectory(const QString &bookId) const
{
    // coverDirectory() is empty for an id that is not a UUID text, so the check is shared.
    return coverDirectory(bookId).isEmpty() ? QString() : tmpDirectory() + "/cover-" + bookId;
}

QString StoragePaths::metadataStagingDirectory(const QString &bookId) const
{
    return coverDirectory(bookId).isEmpty() ? QString() : tmpDirectory() + "/meta-" + bookId;
}

QString StoragePaths::fontsDirectory() const
{
    return m_root + "/fonts";
}

QString StoragePaths::fontDirectory(const QString &fontId) const
{
    return berryreader::core::isCustomFontId(fontId.toStdString()) ? fontsDirectory() + "/" + fontId
                                                                   : QString();
}

QString StoragePaths::fontFile(const QString &fontId, const QString &fileName) const
{
    const QString dir = fontDirectory(fontId);
    const bool known = fileName == QLatin1String("font.ttf") || fileName == QLatin1String("font.otf");
    return dir.isEmpty() || !known ? QString() : dir + "/" + fileName;
}

QString StoragePaths::fontStagingDirectory(const QString &fontId) const
{
    return fontDirectory(fontId).isEmpty() ? QString() : tmpDirectory() + "/font-" + fontId;
}

bool StoragePaths::ensureImportLayout() const
{
    QDir dir;
    return dir.mkpath(libraryDirectory()) && dir.mkpath(tmpDirectory());
}

QString StoragePaths::sharedUnder(const std::string &relative) const
{
    if (relative.empty()) {
        return QString();
    }
    return m_sharedRoot + "/" + QString::fromStdString(relative);
}

QString StoragePaths::under(const std::string &relative) const
{
    if (relative.empty()) {
        return QString();
    }
    return m_root + "/" + QString::fromStdString(relative);
}
