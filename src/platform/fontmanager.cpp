#include "fontmanager.h"

#include <QtCore/QDebug>
#include <QtCore/QMetaObject>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>

#include <string>
#include <vector>

#include "core/fontcatalog.h"
#include "core/fontfile.h"
#include "fontworker.h"

namespace core = berryreader::core;

namespace {

std::string utf8(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

} // namespace

FontManager::FontManager(const QString &storageRoot, QObject *parent)
    : QObject(parent)
    , m_worker(new FontWorker(storageRoot, FontWorker::bundledFontsDirectory()))
    , m_busy(false)
    , m_listLoaded(false)
{
    setDefaultList();
    m_worker->moveToThread(&m_thread);
    // Different thread affinity, so these connections are queued.
    connect(m_worker, SIGNAL(fontsLoaded(QVariantList)), this, SLOT(onFontsLoaded(QVariantList)));
    connect(m_worker, SIGNAL(importFinished(int, QString)), this, SLOT(onImportFinished(int, QString)));
    connect(m_worker, SIGNAL(removeFinished(bool, QString)), this, SLOT(onRemoveFinished(bool, QString)));
    m_thread.start(QThread::LowPriority);
    QMetaObject::invokeMethod(m_worker, "loadFonts", Qt::QueuedConnection);
}

FontManager::~FontManager()
{
    QMetaObject::invokeMethod(m_worker, "shutdown", Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
    delete m_worker;
}

void FontManager::setDefaultList()
{
    // No file access here (UI thread): the built-in files are assumed present until the worker
    // has looked; custom fonts are unknown until then.
    QVariantMap system;
    system.insert("fontId", QString::fromLatin1(core::kSystemFontId));
    system.insert("kind", QString::fromLatin1("system"));
    system.insert("available", true);
    system.insert("vietnamese", true);
    m_fonts << system;
    const QString dir = FontWorker::bundledFontsDirectory();
    for (std::size_t i = 0; i < core::builtInFontCount(); ++i) {
        const core::BuiltInFont &font = core::builtInFontAt(i);
        const QString folder = dir + "/" + QString::fromLatin1(font.folder) + "/";
        QVariantMap map;
        map.insert("fontId", QString::fromLatin1(font.id));
        map.insert("name", QString::fromLatin1(font.name));
        map.insert("kind", QString::fromLatin1("builtin"));
        map.insert("available", true);
        map.insert("vietnamese", true);
        map.insert("urls", QStringList()
                   << QUrl::fromLocalFile(folder + QString::fromLatin1(font.regular)).toString()
                   << QUrl::fromLocalFile(folder + QString::fromLatin1(font.italic)).toString()
                   << QUrl::fromLocalFile(folder + QString::fromLatin1(font.bold)).toString()
                   << QUrl::fromLocalFile(folder + QString::fromLatin1(font.boldItalic)).toString());
        m_fonts << map;
    }
}

QVariantList FontManager::fonts() const
{
    // The UI list without the file URLs.
    QVariantList out;
    for (int i = 0; i < m_fonts.size(); ++i) {
        QVariantMap map = m_fonts.at(i).toMap();
        map.remove("urls");
        map.insert("name", fontName(map.value("fontId").toString()));
        out << map;
    }
    return out;
}

bool FontManager::busy() const
{
    return m_busy;
}

QString FontManager::message() const
{
    return m_message;
}

bool FontManager::listLoaded() const
{
    return m_listLoaded;
}

QString FontManager::fontName(const QString &fontId) const
{
    if (fontId == QLatin1String(core::kSystemFontId)) {
        return tr("System default");
    }
    for (int i = 0; i < m_fonts.size(); ++i) {
        const QVariantMap map = m_fonts.at(i).toMap();
        if (map.value("fontId").toString() == fontId) {
            const QString name = map.value("name").toString();
            return name.isEmpty() ? tr("Custom font") : name;
        }
    }
    return QString();
}

bool FontManager::importFont(const QString &path)
{
    if (m_busy || path.isEmpty()) {
        return false;
    }
    setBusy(true, tr("Importing the font..."));
    QMetaObject::invokeMethod(m_worker, "importFont", Qt::QueuedConnection, Q_ARG(QString, path));
    return true;
}

bool FontManager::removeFont(const QString &fontId)
{
    if (m_busy || !core::isCustomFontId(utf8(fontId))) {
        return false;
    }
    setBusy(true, tr("Removing the font..."));
    QMetaObject::invokeMethod(m_worker, "removeFont", Qt::QueuedConnection, Q_ARG(QString, fontId));
    return true;
}

core::FontSelection FontManager::selectionFor(const QString &fontId) const
{
    std::vector<std::string> available;
    for (int i = 0; i < m_fonts.size(); ++i) {
        const QVariantMap map = m_fonts.at(i).toMap();
        if (map.value("available").toBool()) {
            available.push_back(utf8(map.value("fontId").toString()));
        }
    }
    const std::string resolved = core::resolveFontId(utf8(fontId), available);
    for (int i = 0; i < m_fonts.size(); ++i) {
        const QVariantMap map = m_fonts.at(i).toMap();
        if (utf8(map.value("fontId").toString()) != resolved) {
            continue;
        }
        const QStringList urls = map.value("urls").toStringList();
        const core::BuiltInFont *builtIn = core::findBuiltInFont(resolved);
        if (builtIn) {
            core::FontSelection selection;
            selection.fontId = resolved;
            selection.generic = builtIn->generic;
            const bool bold[] = { false, false, true, true };
            const bool italic[] = { false, true, false, true };
            for (int k = 0; k < urls.size() && k < 4; ++k) {
                selection.faces.push_back(core::FontFace(utf8(urls.at(k)), bold[k], italic[k]));
            }
            return core::safeFontSelection(selection);
        }
        if (core::isCustomFontId(resolved) && !urls.isEmpty()) {
            return core::safeFontSelection(core::customFontSelection(resolved, utf8(urls.first())));
        }
    }
    return core::FontSelection();
}

void FontManager::onFontsLoaded(const QVariantList &fonts)
{
    m_fonts = fonts;
    m_listLoaded = true;
    emit fontsChanged();
}

QString FontManager::importText(int result)
{
    switch (static_cast<FontImportResult>(result)) {
    case kFontImportOk: return tr("The font was added.");
    case kFontImportUnreadable: return tr("The file cannot be read.");
    case kFontImportTooLarge: return tr("The font file is too large (at most %1 MB).")
                                     .arg(static_cast<int>(core::kMaxFontFileBytes / (1024 * 1024)));
    case kFontImportNotAFont: return tr("This is not a TrueType or OpenType font that can be used.");
    case kFontImportTooMany: return tr("You have reached the maximum of %1 fonts. Remove one first.")
                                    .arg(static_cast<int>(core::kMaxCustomFonts));
    case kFontImportStorage: return tr("The font could not be stored. Check the free space.");
    case kFontImportDatabase: return tr("The font list could not be updated.");
    }
    return tr("The font could not be added.");
}

void FontManager::onImportFinished(int result, const QString &fontId)
{
    setBusy(false, importText(result));
    if (result == kFontImportOk) {
        emit fontImported(fontId);
    }
}

void FontManager::onRemoveFinished(bool ok, const QString &fontId)
{
    setBusy(false, ok ? tr("The font was removed.") : tr("The font could not be removed."));
    if (ok) {
        emit fontRemoved(fontId);
    }
}

void FontManager::setBusy(bool busy, const QString &message)
{
    if (m_busy != busy) {
        m_busy = busy;
        emit busyChanged();
    }
    if (m_message != message) {
        m_message = message;
        emit messageChanged();
    }
}
