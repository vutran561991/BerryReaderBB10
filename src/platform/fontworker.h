#ifndef BERRYREADER_PLATFORM_FONTWORKER_H
#define BERRYREADER_PLATFORM_FONTWORKER_H

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariantList>

#include "database.h"
#include "storagepaths.h"

/** Result of a custom font import (FontWorker::importFile). */
enum FontImportResult {
    kFontImportOk,
    kFontImportUnreadable,  ///< Not a readable regular file.
    kFontImportTooLarge,    ///< Over core::kMaxFontFileBytes.
    kFontImportNotAFont,    ///< Not .ttf/.otf, or refused by core::checkFontFile.
    kFontImportTooMany,     ///< core::kMaxCustomFonts are already imported.
    kFontImportStorage,     ///< The copy could not be written or moved into fonts/.
    kFontImportDatabase     ///< The `fonts` row could not be read or written.
};

/**
 * The part of the FontManager that lives on its worker QThread (threading
 * rules): every file and SQLite access for fonts runs here, never on the UI
 * thread. It owns the "fonts" database connection (opened on first use on this thread, closed
 * by shutdown()). Results go back through queued signals; it never touches Cascades or QML.
 *
 * Font files chosen by the user are untrusted: an import reads the file once into memory (at
 * most core::kMaxFontFileBytes), checks those bytes with core::checkFontFile and writes exactly
 * those bytes, so what was checked is what is stored. The static functions hold the logic and
 * are also called by the self-test with a scratch root.
 */
class FontWorker : public QObject
{
    Q_OBJECT

public:
    /**
     * @param storageRoot app data directory (StoragePaths root)
     * @param bundledDir  folder of the packaged fonts (bundledFontsDirectory() in the app)
     */
    FontWorker(const QString &storageRoot, const QString &bundledDir);

    /** `<app>/assets/fonts`: where the built-in font folders are packaged. */
    static QString bundledFontsDirectory();

    /**
     * Every font the user can choose, in display order: the system font, the built-in fonts,
     * then the custom fonts. Each entry is a map with `fontId`, `name` (empty for the system font
     * and for a custom font without a usable name), `kind` ("system", "builtin" or "custom"),
     * `available` (files present; a custom file is checked again with core::checkFontFile),
     * `vietnamese` (a custom file covers core's Vietnamese list; true for the built-in fonts,
     * whose files were checked when they were added) and `urls` (file:/// URLs: regular, italic,
     * bold, bold italic for a built-in font, the single file for a custom one).
     * A database error lists the system and built-in fonts only (`error` gets the text).
     */
    static QVariantList listFonts(const StoragePaths &paths, const QString &connection,
                                  const QString &bundledDir, QString *error);

    /**
     * Imports a TTF/OTF file as a custom font: checks, copies into tmp/font-<id>/, moves it to
     * fonts/<id>/font.ttf|otf with one rename, then adds the `fonts` row (the folder is removed
     * again when the row cannot be written). The source is never modified.
     *
     * @param source a path or a file:// URL (localPathFromPickerValue)
     * @param fontId receives the new font ID on success
     * @param detail receives an English reason for the log (may be null)
     */
    static FontImportResult importFile(const StoragePaths &paths, const QString &connection,
                                       const QString &source, QString *fontId, QString *detail);

    /**
     * Removes a custom font: the row first (so the font disappears from the list even when the
     * folder cannot be removed), then fonts/<fontId>/. Built-in fonts cannot be removed.
     * @return false when the ID is not a custom font ID or the row could not be deleted
     */
    static bool removeStored(const StoragePaths &paths, const QString &connection,
                             const QString &fontId, QString *detail);

public Q_SLOTS:
    /** Answers with fontsLoaded(). */
    void loadFonts();
    /** Answers with importFinished(), then fontsLoaded() when a font was added. */
    void importFont(const QString &source);
    /** Answers with removeFinished(), then fontsLoaded(). */
    void removeFont(const QString &fontId);
    /** Closes the database connection on this thread. Call before the thread stops. */
    void shutdown();

Q_SIGNALS:
    void fontsLoaded(const QVariantList &fonts);
    /** `result` is a FontImportResult. */
    void importFinished(int result, const QString &fontId);
    void removeFinished(bool ok, const QString &fontId);

private:
    bool ensureDatabase(QString *error);

    StoragePaths m_paths;
    QString m_bundledDir;
    Database m_database;
};

#endif
