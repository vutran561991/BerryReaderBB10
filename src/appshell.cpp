#include "appshell.h"

#include <bb/cascades/AbstractPane>
#include <bb/cascades/Application>
#include <bb/cascades/QmlDocument>
#include <QtCore/QDebug>
#include <QtCore/QVariant>
#include <QtDeclarative/QDeclarativeContext>

#include "debuglog.h"
#include "platform/bookeditor.h"
#include "platform/booksearch.h"
#include "platform/controlsettings.h"
#include "platform/folderbrowser.h"
#include "platform/fontmanager.h"
#include "platform/processingqueue.h"
#include "platform/inputcontroller.h"
#include "platform/languagemanager.h"
#include "platform/librarymodel.h"
#include "platform/metadatalookup.h"
#include "platform/openrequest.h"
#include "platform/readersettings.h"
#include "platform/readerviewport.h"
#include "platform/readingsession.h"
#include "platform/storageusage.h"
#include "platform/stylepreview.h"
#include "platform/storagepaths.h"
#include "volumekeys.h"

#ifdef BR_DEVTOOLS
#include "devtools/selftest.h"
#include "platform/perfprobe.h"
#endif

using namespace bb::cascades;

AppShell::AppShell(Application *app, DebugLog *debugLog, VolumeKeys *volumeKeys,
                   LanguageManager *languageManager, PerfProbe *perfProbe,
                   ReaderViewport *readerViewport, InputController *inputController,
                   ProcessingQueue *libraryQueue, ReadingSession *readingSession, LibraryModel *libraryModel,
                   OpenRequestHandler *openRequests, BookEditor *bookEditor,
                   MetadataLookup *metadataLookup, FontManager *fontManager,
                   ReaderSettings *readerSettings, ControlSettings *controlSettings)
    : QObject(app)
    , m_app(app)
    , m_debugLog(debugLog)
    , m_volumeKeys(volumeKeys)
    , m_languageManager(languageManager)
    , m_perfProbe(perfProbe)
    , m_readerViewport(readerViewport)
    , m_inputController(inputController)
    , m_libraryQueue(libraryQueue)
    , m_readingSession(readingSession)
    , m_bookSearch(new BookSearch(readingSession, StoragePaths::defaultRoot(), this))
    , m_folderBrowser(new FolderBrowser(this))
    , m_storageUsage(new StorageUsage(StoragePaths::defaultRoot(), this))
    , m_stylePreview(new StylePreview(readerViewport, this))
    , m_libraryModel(libraryModel)
    , m_openRequests(openRequests)
    , m_bookEditor(bookEditor)
    , m_metadataLookup(metadataLookup)
    , m_fontManager(fontManager)
    , m_readerSettings(readerSettings)
    , m_controlSettings(controlSettings)
    , m_selfTest(0)
    , m_document(0)
{
    // ReaderSettings::previewStyle sizes the preview frame from this object.
    if (m_readerSettings) {
        m_readerSettings->setStylePreview(m_stylePreview);
    }
#ifdef BR_DEVTOOLS
    m_selfTest = new SelfTest(m_debugLog, m_volumeKeys, m_perfProbe, m_readerSettings, this);
#endif
    // Queued: the change is requested from a QML handler on the Settings page,
    // and that page is deleted when the scene is replaced.
    connect(m_languageManager, SIGNAL(retranslateRequired()), this, SLOT(rebuildScene()),
            Qt::QueuedConnection);
}

bool AppShell::createScene()
{
    QmlDocument *document = QmlDocument::create("asset:///main.qml").parent(this);
    if (document->hasErrors()) {
        qCritical() << "[app] main.qml has errors";
        document->deleteLater();
        return false;
    }
    document->setContextProperty("debugLog", m_debugLog);
    document->setContextProperty("volumeKeys", m_volumeKeys);
    document->setContextProperty("languageManager", m_languageManager);
    document->setContextProperty("readerViewport", m_readerViewport);
    document->setContextProperty("inputController", m_inputController);
    document->setContextProperty("readingSession", m_readingSession);
    // Search in book: one object for the whole app (its thread is per search).
    document->setContextProperty("bookSearch", m_bookSearch);
    // The preview frame of the Typography and Paper Sheets (own surface, never the reading page).
    document->setContextProperty("stylePreview", m_stylePreview);
    // Read-only sizes of the app folders for the Storage page.
    document->setContextProperty("storageUsage", m_storageUsage);
    // The library's processing queue: importFile(path), addFolder, rebuildBook(id), retryBook(id),
    // refresh() and the state of the build (busy, progress, processing, paused, scanning).
    document->setContextProperty("libraryQueue", m_libraryQueue);
    // The in-app folder chooser of "Choose folder" (lists sub-folders in shared storage and on the SD card).
    document->setContextProperty("folderBrowser", m_folderBrowser);
    // The book list of the home page (ListView data model, search, sort, view, delete).
    document->setContextProperty("libraryModel", m_libraryModel);
    // The edit page of one book: details, cover, and the answers of its worker thread.
    document->setContextProperty("bookEditor", m_bookEditor);
    // The opt-in Open Library lookup (setting, candidates, per-field preview, apply).
    document->setContextProperty("metadataLookup", m_metadataLookup);
    // Reading fonts (list, import, removal) and the reading style.
    document->setContextProperty("fontManager", m_fontManager);
    document->setContextProperty("readerSettings", m_readerSettings);
    // Which input does which reader action.
    document->setContextProperty("controlSettings", m_controlSettings);
    // QML shows the Developer tools entry only when this is true (debug builds).
    document->documentContext()->setContextProperty("devToolsEnabled", QVariant(m_selfTest != 0));
#ifdef BR_DEVTOOLS
    document->setContextProperty("selfTest", m_selfTest);
    document->setContextProperty("perfProbe", m_perfProbe);
#endif

    AbstractPane *root = document->createRootObject<AbstractPane>();
    if (!root) {
        qCritical() << "[app] main.qml did not create a root pane";
        document->deleteLater();
        return false;
    }

    // The application owns the root pane and deletes the previous one here.
    m_app->setScene(root);
#ifdef BR_DEVTOOLS
    // The old scene is gone only now: forget its DevToolsPage (main.qml may have failed to load).
    m_selfTest->forgetPage();
#endif
    if (m_document) {
        m_document->deleteLater();
    }
    m_document = document;
    qDebug() << "[app] scene set, ui language" << m_languageManager->uiLanguage();
    return true;
}

void AppShell::rebuildScene()
{
    qDebug() << "[app] rebuilding scene for language" << m_languageManager->uiLanguage();
    if (!createScene()) {
        qCritical() << "[app] scene rebuild failed; keeping the previous scene";
    }
}
