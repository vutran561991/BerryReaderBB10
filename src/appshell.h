#ifndef BERRYREADER_APPSHELL_H
#define BERRYREADER_APPSHELL_H

#include <QtCore/QObject>

class BookEditor;
class ControlSettings;
class DebugLog;
class FontManager;
class InputController;
class LanguageManager;
class LibraryModel;
class MetadataLookup;
class OpenRequestHandler;
class PerfProbe;
class ProcessingQueue;
class ReaderSettings;
class ReaderViewport;
class BookSearch;
class ReadingSession;
class SelfTest;
class StorageUsage;
class FolderBrowser;
class StylePreview;
class VolumeKeys;
namespace bb { namespace cascades { class Application; class QmlDocument; } }

/**
 * Creates the QML scene from main.qml with the app's context objects, and
 * rebuilds it when the UI language changes (Qt 4 QML cannot retranslate live
 * bindings, so new pages are created; the user returns to the home page).
 */
class AppShell : public QObject
{
    Q_OBJECT

public:
    AppShell(bb::cascades::Application *app, DebugLog *debugLog, VolumeKeys *volumeKeys,
             LanguageManager *languageManager, PerfProbe *perfProbe,
             ReaderViewport *readerViewport, InputController *inputController,
             ProcessingQueue *libraryQueue, ReadingSession *readingSession, LibraryModel *libraryModel,
             OpenRequestHandler *openRequests, BookEditor *bookEditor,
             MetadataLookup *metadataLookup, FontManager *fontManager,
             ReaderSettings *readerSettings, ControlSettings *controlSettings);

    /** Loads main.qml and sets it as the scene. Returns false when QML fails to load. */
    bool createScene();

public Q_SLOTS:
    /** Replaces the scene with a freshly created one. Must run queued, never from inside QML. */
    void rebuildScene();

private:
    bb::cascades::Application *m_app;
    DebugLog *m_debugLog;
    VolumeKeys *m_volumeKeys;
    LanguageManager *m_languageManager;
    PerfProbe *m_perfProbe;
    ReaderViewport *m_readerViewport;
    InputController *m_inputController;
    ProcessingQueue *m_libraryQueue;
    ReadingSession *m_readingSession;
    BookSearch *m_bookSearch;  // owned (child of this); searches the book of m_readingSession
    FolderBrowser *m_folderBrowser;  // owned (child of this); the in-app folder chooser
    StorageUsage *m_storageUsage;  // owned (child of this); sizes for the Storage page
    StylePreview *m_stylePreview;  // owned (child of this); shows the Sheets' style preview frame
    LibraryModel *m_libraryModel;
    OpenRequestHandler *m_openRequests;
    BookEditor *m_bookEditor;
    MetadataLookup *m_metadataLookup;
    FontManager *m_fontManager;
    ReaderSettings *m_readerSettings;
    ControlSettings *m_controlSettings;
    SelfTest *m_selfTest; // only created in debug builds (BR_DEVTOOLS), otherwise null
    bb::cascades::QmlDocument *m_document;
};

#endif
