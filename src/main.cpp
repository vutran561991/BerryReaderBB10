#include <bb/cascades/Application>
#include <QtCore/QDebug>
#include <QtCore/QTimer>
#include <QtDeclarative/qdeclarative.h>

#include "appshell.h"
#include "debuglog.h"
#include "platform/bookeditor.h"
#include "platform/controlsettings.h"
#include "platform/database.h"
#include "platform/fontmanager.h"
#include "platform/inputcontroller.h"
#include "platform/languagemanager.h"
#include "platform/librarymodel.h"
#include "platform/metadatalookup.h"
#include "platform/mobilibrary.h"
#include "platform/nativereaderviewport.h"
#include "platform/openrequest.h"
#ifdef BR_DEVTOOLS
#include "devtools/governorprobe.h"
#include "platform/perfprobe.h"
#endif
#include "platform/preferencerepository.h"
#include "platform/processingqueue.h"
#include "platform/readersettings.h"
#include "platform/readerviewport.h"
#include "platform/readingsession.h"
#include "platform/storagepaths.h"
#include "volumekeys.h"

using namespace bb::cascades;

class PerfProbe;

Q_DECL_EXPORT int main(int argc, char **argv)
{
    // Install the file logger before Cascades starts, so QML load errors are captured.
    DebugLog::install();

    Application app(argc, argv);

    // QTimer is not a QML type by default; ReaderPage uses it to delay screenshots
    // until the action menu has closed (same approach as BlackBerry's appshot sample).
    qmlRegisterType<QTimer>("berryreader.tools", 1, 0, "QTimer");

    DebugLog *debugLog = new DebugLog(&app);
    // libmobi.so (app/native/lib, LGPL) is mapped by the loader before main(); log which
    // version and file, so a device log shows that the shipped copy is the one in use.
    MobiLibrary::logVersion();
    VolumeKeys *volumeKeys = new VolumeKeys(&app);
    // Performance diagnostics exist in debug builds only: a release build passes no probe on.
    PerfProbe *perfProbe = 0;
#ifdef BR_DEVTOOLS
    perfProbe = new PerfProbe(&app);
    // The governor's debug export (per-window CPU and wall, duty cycle, pause reason): debug only.
    new GovernorProbe(perfProbe, &app);
#endif
    NativeReaderViewport *nativeViewport =
        new NativeReaderViewport(StoragePaths::defaultRoot(), perfProbe, &app);
    ReaderViewport *readerViewport = new ReaderViewport(nativeViewport, &app);
    InputController *inputController = new InputController(readerViewport, volumeKeys, &app);

    // Open the database and run pending schema steps before the scene exists. This is a
    // single quick step at startup; its duration is logged so a slow upgrade shows up.
    // Import-time writes never run here (the importer worker owns its own connection).
    // Plain objects: they live until main() returns, after the event loop ended.
    Database database("main");
    PreferenceRepository preferences(database.connectionName());
    bool databaseReady = false;
    {
        PerfTimer timer("db.open_upgrade");
        QString error;
        databaseReady = database.open(StoragePaths(StoragePaths::defaultRoot()).databaseFile(),
                                      &error);
        if (!databaseReady) {
            // The app still starts: settings fall back to QSettings, and nothing is processed.
            // An interrupted queue is not touched here: the queue worker recovers it on its own
            // thread before the first job.
            qWarning() << "[db] cannot open database:" << error;
        }
    }

    // After the database is up to date: the queue's workers open their own connections to it. The
    // queue worker first recovers an interrupted queue and sweeps orphans, then builds the QUEUED
    // books one at a time; the library scan starts once that recovery finished.
    ProcessingQueue *libraryQueue = new ProcessingQueue(StoragePaths::defaultRoot(), &app);

    // Reads and saves the reading position on its own worker thread (its own connection to the
    // database file that was just brought up to date).
    ReadingSession *readingSession = new ReadingSession(StoragePaths::defaultRoot(), readerViewport,
                                                        perfProbe, &app);

    // The book list of the home page; reads the library (and its stored view and sort) on its
    // own worker thread, so the scene shows the books as soon as the query answers.
    LibraryModel *libraryModel = new LibraryModel(StoragePaths::defaultRoot(), &app);
    // The queue tells the list which book it builds and how far (throttled there): one row updates.
    QObject::connect(libraryQueue, SIGNAL(activeJobChanged(QString, int, bool)),
                     libraryModel, SLOT(setActiveJob(QString, int, bool)));

    // The edit page's object (details and cover of one book). Its worker thread starts only when
    // the page is first opened.
    BookEditor *bookEditor = new BookEditor(StoragePaths::defaultRoot(), &app);

    // The opt-in Open Library lookup (off by default). Its worker thread, and with it any network
    // object, starts only when the user turned the setting on and looks a book up.
    MetadataLookup *metadataLookup = new MetadataLookup(StoragePaths::defaultRoot(), &app);
    metadataLookup->initialize(databaseReady ? &preferences : 0);

    // Reading fonts: which ones are usable is read on the font worker thread right away, so the
    // reader's first chapter can declare the chosen font. The reading style is read from the
    // preferences now and handed to the reader viewport, which keeps it for the first shell.
    FontManager *fontManager = new FontManager(StoragePaths::defaultRoot(), &app);
    ReaderSettings *readerSettings = new ReaderSettings(readerViewport, fontManager, &app);
    readerSettings->initialize(databaseReady ? &preferences : 0);

    // Customizable controls: read now and handed to the input controller; a later
    // change applies to the next input. An input mapped
    // to "previous/next chapter" moves the reading session.
    ControlSettings *controlSettings = new ControlSettings(inputController, volumeKeys, &app);
    controlSettings->initialize(databaseReady ? &preferences : 0);
    QObject::connect(inputController, SIGNAL(chapterStepRequested(int)),
                     readingSession, SLOT(stepChapter(int)));

    // Receives "open this file" requests from other apps. They are ignored: the app opens on the
    // library and finds books by scanning its folders.
    OpenRequestHandler *openRequests = new OpenRequestHandler(&app);

    // The translator must be installed before any QML is created.
    LanguageManager *languageManager = new LanguageManager(&app);
    languageManager->initialize(databaseReady ? &preferences : 0);

    AppShell *shell = new AppShell(&app, debugLog, volumeKeys, languageManager, perfProbe,
                                   readerViewport, inputController, libraryQueue, readingSession,
                                   libraryModel, openRequests, bookEditor, metadataLookup,
                                   fontManager, readerSettings, controlSettings);
    int code = 1;
    if (shell->createScene()) {
        qDebug() << "[app] entering event loop";
        code = Application::exec();
        qDebug() << "[app] exit code" << code;
    }

    // Shut the worker owners down while the application still exists: their destructors stop
    // their worker threads with a BlockingQueuedConnection call, which is not delivered once
    // ~QCoreApplication has run (they would otherwise die as children of app, after it).
    // The scene goes first (setScene(0) deletes the pane the application owns), then the shell
    // with its QmlDocument, so no QML binding or handler still refers to the objects below.
    app.setScene(0);
    delete shell;
    // Reverse order of creation.
    delete readerSettings;
    delete fontManager;
    delete metadataLookup;
    delete bookEditor;
    delete libraryModel;
    delete readingSession;
    delete libraryQueue;
    delete readerViewport;
    delete nativeViewport;
    return code;
}
