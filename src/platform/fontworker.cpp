#include "fontworker.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtCore/QVariantMap>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/fontcatalog.h"
#include "core/fontfile.h"
#include "fontrepository.h"
#include "importjob.h"
#include "localpath.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

QString fileUrl(const QString &path)
{
    return QUrl::fromLocalFile(path).toString();
}

void setDetail(QString *detail, const QString &text)
{
    if (detail) {
        *detail = text;
    }
}

/**
 * Reads a whole font file into `bytes`, refusing anything over the size cap (also when the
 * file grows while it is read: one byte more than the cap is requested).
 */
FontImportResult readBounded(const QString &path, QByteArray *bytes)
{
    QFile file(path);
    const QFileInfo info(path);
    if (!info.isFile() || !file.open(QIODevice::ReadOnly)) {
        return kFontImportUnreadable;
    }
    if (info.size() > static_cast<qint64>(core::kMaxFontFileBytes)) {
        return kFontImportTooLarge;
    }
    *bytes = file.read(static_cast<qint64>(core::kMaxFontFileBytes) + 1);
    if (bytes->size() > static_cast<int>(core::kMaxFontFileBytes)) {
        return kFontImportTooLarge;
    }
    return kFontImportOk;
}

core::FontFileError checkBytes(const QByteArray &bytes, core::FontFileInfo *info)
{
    return core::checkFontFile(reinterpret_cast<const unsigned char *>(bytes.constData()),
                               static_cast<std::size_t>(bytes.size()), info);
}

QVariantMap entry(const QString &fontId, const QString &name, const char *kind, bool available,
                  bool vietnamese, const QStringList &urls)
{
    QVariantMap map;
    map.insert("fontId", fontId);
    map.insert("name", name);
    map.insert("kind", QString::fromLatin1(kind));
    map.insert("available", available);
    map.insert("vietnamese", vietnamese);
    map.insert("urls", urls);
    return map;
}

/** Writes `bytes` to `path` and checks the size on disk. */
bool writeAll(const QString &path, const QByteArray &bytes)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 written = out.write(bytes);
    out.close();
    return written == bytes.size() && QFileInfo(path).size() == bytes.size();
}

} // namespace

FontWorker::FontWorker(const QString &storageRoot, const QString &bundledDir)
    : QObject(0)
    , m_paths(storageRoot)
    , m_bundledDir(bundledDir)
    , m_database("fonts")
{
}

QString FontWorker::bundledFontsDirectory()
{
    return QCoreApplication::applicationDirPath() + "/assets/fonts";
}

QVariantList FontWorker::listFonts(const StoragePaths &paths, const QString &connection,
                                   const QString &bundledDir, QString *error)
{
    QVariantList fonts;
    fonts << entry(QString::fromLatin1(core::kSystemFontId), QString(), "system", true, true,
                   QStringList());
    for (std::size_t i = 0; i < core::builtInFontCount(); ++i) {
        const core::BuiltInFont &font = core::builtInFontAt(i);
        const QString folder = bundledDir + "/" + QString::fromLatin1(font.folder) + "/";
        const char *const files[] = { font.regular, font.italic, font.bold, font.boldItalic };
        QStringList urls;
        bool present = true;
        for (unsigned k = 0; k < 4; ++k) {
            const QString path = folder + QString::fromLatin1(files[k]);
            present = present && QFileInfo(path).size() > 0;
            urls << fileUrl(path);
        }
        if (!present) {
            qWarning() << "[fonts] built-in font files missing:" << font.id;
        }
        fonts << entry(QString::fromLatin1(font.id), QString::fromLatin1(font.name), "builtin",
                       present, true, urls);
    }

    QList<StoredFont> stored;
    if (!FontRepository(connection).listCustom(&stored, error)) {
        return fonts;
    }
    for (int i = 0; i < stored.size(); ++i) {
        const StoredFont &font = stored.at(i);
        const QString path = paths.fontFile(font.fontId, font.file);
        QByteArray bytes;
        core::FontFileInfo info;
        // Checked again: the file may have been damaged since the import.
        const bool ok = !path.isEmpty() && readBounded(path, &bytes) == kFontImportOk &&
                        checkBytes(bytes, &info) == core::kFontOk;
        if (!ok) {
            qWarning() << "[fonts] custom font unusable, it falls back:" << font.fontId;
        }
        fonts << entry(font.fontId, font.name, "custom", ok, ok && info.coversVietnamese,
                       QStringList(fileUrl(path)));
    }
    return fonts;
}

FontImportResult FontWorker::importFile(const StoragePaths &paths, const QString &connection,
                                        const QString &source, QString *fontId, QString *detail)
{
    const QString local = localPathFromPickerValue(source);
    const QString fileName = QFileInfo(local).fileName();
    const core::FontFileKind kind = core::fontFileKind(utf8(fileName));
    if (kind == core::kFontFileNone) {
        setDetail(detail, "not a .ttf or .otf file name");
        return kFontImportNotAFont;
    }
    const int count = FontRepository(connection).countCustom();
    if (count < 0) {
        setDetail(detail, "cannot count the custom fonts");
        return kFontImportDatabase;
    }
    if (static_cast<std::size_t>(count) >= core::kMaxCustomFonts) {
        setDetail(detail, "too many custom fonts");
        return kFontImportTooMany;
    }
    QByteArray bytes;
    const FontImportResult read = readBounded(local, &bytes);
    if (read != kFontImportOk) {
        setDetail(detail, read == kFontImportTooLarge ? "file too large" : "cannot read the file");
        return read;
    }
    core::FontFileInfo info;
    const core::FontFileError check = checkBytes(bytes, &info);
    if (check != core::kFontOk) {
        setDetail(detail, QString("refused: %1").arg(core::fontFileErrorName(check)));
        return kFontImportNotAFont;
    }

    const QString id = QString::fromStdString(core::customFontIdFromUuid(
        QUuid::createUuid().toString().toStdString()));
    const QString storedName = QString::fromStdString(core::customFontFileName(kind));
    const QString staging = paths.fontStagingDirectory(id);
    const QString target = paths.fontDirectory(id);
    if (staging.isEmpty() || target.isEmpty() || !ImportJob::removeTree(staging) ||
        !QDir().mkpath(staging) || !QDir().mkpath(paths.fontsDirectory()) ||
        !writeAll(staging + "/" + storedName, bytes)) {
        ImportJob::removeTree(staging);
        setDetail(detail, "cannot write the staging copy");
        return kFontImportStorage;
    }
    // POSIX rename, not QFile::rename (Qt 4.8 falls back to copy + delete): one step on the
    // same file system, so fonts/<id>/ is either complete or absent.
    if (std::rename(QFile::encodeName(staging).constData(), QFile::encodeName(target).constData()) != 0) {
        const QString reason = QString::fromLocal8Bit(std::strerror(errno));
        ImportJob::removeTree(staging);
        setDetail(detail, "cannot move the font into place: " + reason);
        return kFontImportStorage;
    }

    StoredFont font;
    font.fontId = id;
    font.name = QString::fromUtf8(core::fontNameFromFileName(utf8(fileName)).c_str());
    font.file = storedName;
    QString error;
    if (!FontRepository(connection).insertCustom(font, &error)) {
        ImportJob::removeTree(target);
        setDetail(detail, "cannot store the font row: " + error);
        return kFontImportDatabase;
    }
    *fontId = id;
    setDetail(detail, QString("%1 bytes, %2 tables, Vietnamese %3 (missing %4)")
                          .arg(bytes.size()).arg(info.tableCount)
                          .arg(info.coversVietnamese ? "yes" : "no")
                          .arg(static_cast<int>(info.missingVietnamese)));
    return kFontImportOk;
}

bool FontWorker::removeStored(const StoragePaths &paths, const QString &connection,
                              const QString &fontId, QString *detail)
{
    const QString dir = paths.fontDirectory(fontId);
    if (dir.isEmpty()) {
        setDetail(detail, "not a custom font id");
        return false;
    }
    QString error;
    if (!FontRepository(connection).removeCustom(fontId, &error)) {
        setDetail(detail, error);
        return false;
    }
    if (!ImportJob::removeTree(dir)) {
        // The row is gone, so nothing refers to the folder any more; it is only wasted space.
        qWarning() << "[fonts] folder of a removed font left behind:" << fontId;
    }
    return true;
}

bool FontWorker::ensureDatabase(QString *error)
{
    return m_database.isOpen() || m_database.open(m_paths.databaseFile(), error);
}

void FontWorker::loadFonts()
{
    QString error;
    if (!ensureDatabase(&error)) {
        qWarning() << "[fonts] no database, custom fonts not listed:" << error;
    }
    const QVariantList fonts = listFonts(m_paths, m_database.connectionName(), m_bundledDir, &error);
    if (!error.isEmpty()) {
        qWarning() << "[fonts] custom fonts not listed:" << error;
    }
    emit fontsLoaded(fonts);
}

void FontWorker::importFont(const QString &source)
{
    QString error;
    QString fontId;
    QString detail;
    FontImportResult result = kFontImportDatabase;
    if (ensureDatabase(&error)) {
        result = importFile(m_paths, m_database.connectionName(), source, &fontId, &detail);
    } else {
        detail = error;
    }
    // The file name only: a full path can name the user's folders.
    qDebug() << "[fonts] import" << QFileInfo(source).fileName() << "result" << int(result) << detail;
    emit importFinished(static_cast<int>(result), fontId);
    if (result == kFontImportOk) {
        loadFonts();
    }
}

void FontWorker::removeFont(const QString &fontId)
{
    QString error;
    QString detail;
    const bool ok = ensureDatabase(&error) &&
                    removeStored(m_paths, m_database.connectionName(), fontId, &detail);
    qDebug() << "[fonts] remove" << fontId << (ok ? "ok" : "failed") << detail << error;
    emit removeFinished(ok, fontId);
    loadFonts();
}

void FontWorker::shutdown()
{
    m_database.close();
}
