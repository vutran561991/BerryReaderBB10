#include "selftestfonts.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QVariant>
#include <QtCore/QVariantMap>

#include <string>
#include <vector>

#include "core/fontcatalog.h"
#include "core/fontfile.h"
#include "platform/database.h"
#include "platform/fontworker.h"
#include "platform/importjob.h"
#include "platform/storagepaths.h"
#include "selftestcase.h"

using namespace berryreader::core;

namespace {

const char *const kConnection = "selftest-fonts";

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    return file.readAll();
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile out(path);
    if (!QDir().mkpath(QFileInfo(path).absolutePath()) || !out.open(QIODevice::WriteOnly)) {
        return false;
    }
    const bool ok = out.write(data) == data.size();
    out.close();
    return ok;
}

int countEntries(const QString &dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size();
}

QVariantMap findFont(const QVariantList &fonts, const QString &fontId)
{
    for (int i = 0; i < fonts.size(); ++i) {
        if (fonts.at(i).toMap().value("fontId").toString() == fontId) {
            return fonts.at(i).toMap();
        }
    }
    return QVariantMap();
}

std::vector<std::string> availableIds(const QVariantList &fonts)
{
    std::vector<std::string> ids;
    for (int i = 0; i < fonts.size(); ++i) {
        const QVariantMap map = fonts.at(i).toMap();
        if (map.value("available").toBool()) {
            ids.push_back(map.value("fontId").toString().toStdString());
        }
    }
    return ids;
}

class FontsCase : public SelfTestCase
{
public:
    QString id() const { return "fonts"; }
    QString englishName() const { return "Fonts"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Fonts"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Checks the built-in font files and their Vietnamese letters, then imports, refuses, lists and removes custom fonts in a scratch folder.");
    }
    int timeoutMs() const { return 60000; }

    SelfTestOutcome execute()
    {
        QString details;
        QString error = checkBuiltIns(&details);
        if (error.isEmpty()) {
            const QString root = StoragePaths::defaultRoot() + "/selftest-fonts";
            ImportJob::removeTree(root);
            {
                Database db(kConnection);
                error = db.open(StoragePaths(root).databaseFile(), &error) ? run(root, &details)
                                                                           : "scratch database: " + error;
            }
            ImportJob::removeTree(root);
        }
        return error.isEmpty() ? SelfTestOutcome(kStatusPass, details)
                               : SelfTestOutcome(kStatusFail, error);
    }

private:
    static QString checkBuiltIns(QString *details)
    {
        const QString dir = FontWorker::bundledFontsDirectory();
        qint64 total = 0;
        for (std::size_t i = 0; i < builtInFontCount(); ++i) {
            const BuiltInFont &font = builtInFontAt(i);
            const char *const files[] = { font.regular, font.italic, font.bold, font.boldItalic };
            for (unsigned k = 0; k < 4; ++k) {
                const QString path = dir + "/" + font.folder + "/" + files[k];
                const QByteArray bytes = readFile(path);
                FontFileInfo info;
                const FontFileError check = checkFontFile(
                    reinterpret_cast<const unsigned char *>(bytes.constData()),
                    static_cast<std::size_t>(bytes.size()), &info);
                if (check != kFontOk) {
                    return QString("%1: %2").arg(files[k]).arg(fontFileErrorName(check));
                }
                if (!info.coversVietnamese) {
                    return QString("%1: %2 Vietnamese code points without a glyph").arg(files[k])
                        .arg(static_cast<int>(info.missingVietnamese));
                }
                total += bytes.size();
            }
            if (!QFileInfo(dir + "/" + font.folder + "/OFL.txt").isFile()) {
                return QString("%1: OFL.txt is missing").arg(font.folder);
            }
        }
        *details = QString("%1 built-in fonts x 4 faces valid with all %2 Vietnamese code points (%3 bytes); ")
                       .arg(static_cast<int>(builtInFontCount()))
                       .arg(static_cast<int>(vietnameseCodePointCount())).arg(total);
        return QString();
    }

    static QString checkRefused(const StoragePaths &paths, const QString &name, const QByteArray &bytes,
                                FontImportResult expected)
    {
        const QString source = paths.root() + "/source/" + name;
        if (!writeFile(source, bytes)) {
            return "cannot write " + name;
        }
        QString fontId;
        QString detail;
        const FontImportResult result = FontWorker::importFile(paths, kConnection, source, &fontId, &detail);
        if (result != expected || !fontId.isEmpty()) {
            return QString("%1: expected result %2, got %3 (%4)").arg(name).arg(int(expected))
                .arg(int(result)).arg(detail);
        }
        if (countEntries(paths.tmpDirectory()) != 0) {
            return name + ": a staging folder was left in tmp/";
        }
        return QString();
    }

    static QString run(const QString &root, QString *details)
    {
        const StoragePaths paths(root);
        const BuiltInFont &literata = builtInFontAt(0);
        const QByteArray good = readFile(FontWorker::bundledFontsDirectory() + "/" + literata.folder +
                                         "/" + literata.regular);
        const QString source = root + "/source/My_Reading-Font.ttf";
        if (good.isEmpty() || !writeFile(source, good)) {
            return "cannot prepare the custom font source";
        }

        QString fontId;
        QString detail;
        if (FontWorker::importFile(paths, kConnection, source, &fontId, &detail) != kFontImportOk ||
            !isCustomFontId(fontId.toStdString())) {
            return "import of a valid TTF failed: " + detail;
        }
        const QString stored = paths.fontFile(fontId, "font.ttf");
        if (readFile(stored) != good || readFile(source) != good || countEntries(paths.tmpDirectory()) != 0) {
            return "the stored font differs from the source, the source changed, or tmp/ is not empty";
        }
        QString error;
        QVariantList fonts = FontWorker::listFonts(paths, kConnection, FontWorker::bundledFontsDirectory(), &error);
        QVariantMap custom = findFont(fonts, fontId);
        if (!error.isEmpty() || custom.value("name").toString() != "My Reading Font" ||
            !custom.value("available").toBool() || !custom.value("vietnamese").toBool() ||
            resolveFontId(fontId.toStdString(), availableIds(fonts)) != fontId.toStdString()) {
            return "the imported font is not listed as a usable Vietnamese font: " + error;
        }

        // Refusals leave nothing behind.
        const int before = countEntries(paths.fontsDirectory());
        const QString refusals[] = {
            checkRefused(paths, "truncated.ttf", good.left(200), kFontImportNotAFont),
            checkRefused(paths, "header.ttf", QByteArray("wOFF") + good.mid(4), kFontImportNotAFont),
            checkRefused(paths, "web.woff", good, kFontImportNotAFont),
            checkRefused(paths, "huge.ttf", QByteArray(static_cast<int>(kMaxFontFileBytes) + 1, '\0'),
                         kFontImportTooLarge)
        };
        for (unsigned i = 0; i < sizeof(refusals) / sizeof(refusals[0]); ++i) {
            if (!refusals[i].isEmpty()) {
                return refusals[i];
            }
        }
        if (countEntries(paths.fontsDirectory()) != before) {
            return "a refused font left a folder in fonts/";
        }

        // A stored file damaged later is unusable and falls back to Literata.
        QString second;
        if (FontWorker::importFile(paths, kConnection, source, &second, &detail) != kFontImportOk ||
            !writeFile(paths.fontFile(second, "font.ttf"), good.left(100))) {
            return "cannot prepare the damaged font: " + detail;
        }
        fonts = FontWorker::listFonts(paths, kConnection, FontWorker::bundledFontsDirectory(), &error);
        if (findFont(fonts, second).value("available").toBool() ||
            resolveFontId(second.toStdString(), availableIds(fonts)) != kDefaultFontId) {
            return "a damaged custom font is still listed as usable";
        }

        // Removal: row and folder go; the ID then resolves to Literata.
        if (!FontWorker::removeStored(paths, kConnection, fontId, &detail) ||
            QFileInfo(paths.fontDirectory(fontId)).exists() ||
            FontWorker::removeStored(paths, kConnection, fontId, &detail) ||
            FontWorker::removeStored(paths, kConnection, "literata", &detail)) {
            return "removal failed, left the folder, or removed twice / a built-in font";
        }
        fonts = FontWorker::listFonts(paths, kConnection, FontWorker::bundledFontsDirectory(), &error);
        if (!findFont(fonts, fontId).isEmpty() ||
            resolveFontId(fontId.toStdString(), availableIds(fonts)) != kDefaultFontId) {
            return "the removed font is still listed or does not fall back to Literata";
        }
        *details += "custom TTF imported byte for byte and listed with Vietnamese; truncated, wrong "
                    "header, .woff and oversize files refused without leftovers; a damaged stored "
                    "file falls back to Literata; removal deletes the row and the folder";
        return QString();
    }
};

class FontRenderingCase : public SelfTestCase
{
public:
    QString id() const { return "font-rendering"; }
    QString englishName() const { return "Vietnamese in each font"; }
    QString title() const { return QCoreApplication::translate("SelfTest", "Vietnamese in each font"); }
    QString hint() const
    {
        return QCoreApplication::translate("SelfTest",
            "Open Settings, Typography, then Choose next to the font. Long-press each font and Preview it: the Vietnamese sample must show every tone mark correctly. Take a Screenshot of each.");
    }
    SelfTestOutcome execute()
    {
        return SelfTestOutcome(kStatusManual,
            "Needs a human check of each font preview on the device and a screenshot per font.");
    }
};

} // namespace

SelfTestCase *createFontsSelfTest()
{
    return new FontsCase();
}

SelfTestCase *createFontRenderingSelfTest()
{
    return new FontRenderingCase();
}
