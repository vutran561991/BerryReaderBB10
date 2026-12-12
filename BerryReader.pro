# Main build: scripts/build-win.sh (BB10 Native SDK 10.3.1, qcc/qmake).
# Keep both source lists in sync.
APP_NAME = BerryReader
TEMPLATE = app
TARGET = BerryReader
CONFIG += qt warn_on cascades10
# network: QtNetwork from the SDK (QNetworkAccessManager, QSslSocket), the opt-in Open
# Library lookup; the library was already linked through QtDeclarative.
QT += sql network
# crypto: OpenSSL libcrypto from the SDK sysroot (SHA-256 of imported books).
# z: the SDK's zlib 1.2.8 (libz.so), used by the vendored minizip reader.
# xml2: the SDK's libxml2 2.9.2 (libxml2.so.1), its HTML parser reads chapters.
# bbdevice: libbbdevice of the same SDK 10.3.1 (BatteryInfo, SdCardInfo): the resource governor's
# battery and SD card inputs (src/platform/systemsensors.*).
LIBS += -lbb -lbbsystem -lbbmultimedia -lbbdevice -lcrypto -lz -lxml2
# mobi: the vendored libmobi 0.12 (LGPL-3.0-or-later, THIRD_PARTY.md) as a shared library,
# built by scripts/build-libmobi.sh into build/libmobi/ before qmake runs (build-win.sh does
# both) and packaged as app/native/lib/libmobi.so (bar-descriptor.xml). Its headers:
# third_party/libmobi/src (mobi.h) and third_party/libmobi-build (libmobi_version.h).
LIBS += -L$$PWD/build/libmobi -lmobi
# Native rendering, platform libraries of the SDK, none packaged:
# icuuc/icudata: ICU 49.1.2 bidi, script and line break analysis (src/platform/icutextanalyzer.*);
# screen/EGL/GLESv2: the GPU render surface (src/platform/gpurendersurface.*: a Screen child
# window shown by a ForeignWindowControl, EGL 1.4, OpenGL ES 2.0).
LIBS += -licuuc -licudata -lscreen -lEGL -lGLESv2
# harfbuzz: the vendored HarfBuzz 2.7.4 (MIT, THIRD_PARTY.md) as a static library, built by
# scripts/build-harfbuzz.sh into build/harfbuzz/ before qmake (gcc 4.8.3, C++11, see the script);
# freetype: the SDK's FreeType 2.5.3 (libfreetype.so.1), which HarfBuzz and the shaper use.
# Headers: third_party/harfbuzz/src (hb.h, hb-ft.h) and the SDK's usr/include/freetype2.
# Linked by full path, not -lharfbuzz: the SDK sysroot has its own private libharfbuzz.so
# (0.3, linked to libharfbuzzng 0.9.17, no headers) and its library folders come first.
LIBS += $$PWD/build/harfbuzz/libharfbuzz.a -lfreetype
PRE_TARGETDEPS += $$PWD/build/harfbuzz/libharfbuzz.a
INCLUDEPATH += $$PWD/third_party/harfbuzz/src $$(QNX_TARGET)/usr/include/freetype2
# Relink when the library is rebuilt; a missing file stops make with the path in the message.
PRE_TARGETDEPS += $$PWD/build/libmobi/libmobi.so
INCLUDEPATH += $$PWD/src $$PWD/third_party/minizip \
               $$PWD/third_party/libmobi/src $$PWD/third_party/libmobi-build
# qmake only scans DEPENDPATH for header dependencies: without $$PWD/src an object that includes
# "core/x.h" or "platform/x.h" is not rebuilt when that header changes, and stale objects with an
# old class layout crash at run time (seen 2026-12-03: devtools rig vs NativeReaderEngine).
DEPENDPATH += $$PWD/src
HEADERS += $$PWD/src/debuglog.h $$PWD/src/volumekeys.h $$PWD/src/appshell.h \
           $$PWD/src/platform/languagemanager.h \
           $$PWD/src/platform/storagepaths.h $$PWD/src/platform/database.h \
           $$PWD/src/platform/databaseschema.h $$PWD/src/platform/bookrepository.h \
           $$PWD/src/platform/jobrepository.h $$PWD/src/platform/libraryfolderrepository.h \
           $$PWD/src/platform/preferencerepository.h \
           $$PWD/src/core/schemaupgrade.h $$PWD/src/core/bookstate.h \
           $$PWD/src/core/importpolicy.h $$PWD/src/platform/importjob.h \
           $$PWD/src/core/zippolicy.h $$PWD/src/core/epubencryption.h \
           $$PWD/src/core/ziparchive.h $$PWD/src/core/zipextractor.h \
           $$PWD/src/platform/bookextractor.h $$PWD/src/platform/extractlock.h \
           $$PWD/src/core/bookmodel.h $$PWD/src/core/epubpackage.h $$PWD/src/core/textcounter.h \
           $$PWD/src/core/textencoding.h $$PWD/src/core/txtsplitter.h $$PWD/src/platform/txtparser.h \
           $$PWD/src/core/palmdb.h $$PWD/src/core/mobiunpack.h $$PWD/src/platform/mobiparser.h \
           $$PWD/src/platform/sqltext.h \
           $$PWD/src/platform/bookparser.h $$PWD/src/platform/epubxml.h \
           $$PWD/src/platform/coverwriter.h $$PWD/src/platform/epubparser.h \
           $$PWD/src/platform/bookmodelstore.h $$PWD/src/platform/bookprocessor.h \
           $$PWD/src/core/sanitizepolicy.h \
           $$PWD/src/core/anchor.h \
           $$PWD/src/platform/inputcontroller.h \
           $$PWD/src/core/inputmap.h $$PWD/src/core/inputgate.h \
           $$PWD/src/core/languagecode.h \
           $$PWD/src/core/perfformat.h \
           $$PWD/src/core/readercommand.h \
           $$PWD/src/core/readingplan.h $$PWD/src/core/chapterskip.h $$PWD/src/platform/readingrepository.h \
 $$PWD/src/platform/readingworker.h \
           $$PWD/src/platform/readingsession.h $$PWD/src/platform/booksearch.h $$PWD/src/platform/storageusage.h $$PWD/src/platform/booksearchjob.h \
           $$PWD/src/core/staterror.h $$PWD/src/core/rebuildpolicy.h \
           $$PWD/src/platform/openrequest.h \
           $$PWD/src/core/librarypolicy.h $$PWD/src/platform/libraryrepository.h \
           $$PWD/src/platform/libraryworker.h $$PWD/src/platform/librarymodel.h \
           $$PWD/src/platform/libraryavailability.h $$PWD/src/platform/librarysourcelist.h $$PWD/src/platform/folderbrowser.h \
           $$PWD/src/core/metadatapolicy.h $$PWD/src/platform/bookeditworker.h \
           $$PWD/src/platform/bookeditor.h $$PWD/src/platform/localpath.h \
           $$PWD/src/core/jsonvalue.h $$PWD/src/core/requestpacing.h \
           $$PWD/src/core/openlibrary.h $$PWD/src/core/metadatamerge.h \
           $$PWD/src/core/openlibrarymap.h $$PWD/src/platform/metadatapreview.h \
           $$PWD/src/platform/boundedfetch.h $$PWD/src/platform/metadatacache.h \
           $$PWD/src/platform/openlibraryclient.h $$PWD/src/platform/openlibraryworker.h \
           $$PWD/src/platform/metadatalookup.h \
           $$PWD/src/platform/mobilibrary.h \
           $$PWD/src/core/fontfile.h $$PWD/src/core/fontcatalog.h $$PWD/src/core/fontface.h \
           $$PWD/src/core/tocview.h $$PWD/src/platform/fontrepository.h \
           $$PWD/src/platform/fontworker.h $$PWD/src/platform/fontmanager.h \
           $$PWD/src/platform/readersettings.h $$PWD/src/platform/stylepreview.h \
           $$PWD/src/core/bookmarks.h $$PWD/src/platform/bookmarkrepository.h \
           $$PWD/src/core/fontcmap.h $$PWD/src/core/fontbytes.h \
           $$PWD/src/core/controlmap.h $$PWD/src/platform/controlsettings.h \
           $$PWD/src/core/textshaping.h $$PWD/src/core/glyphatlas.h $$PWD/src/core/pixelcanvas.h \
           $$PWD/src/core/bytesize.h $$PWD/src/core/bookprogress.h $$PWD/src/core/textsearch.h $$PWD/src/core/searchrun.h $$PWD/src/core/paper.h \
           $$PWD/src/platform/icutextanalyzer.h $$PWD/src/platform/irendersurface.h \
           $$PWD/src/platform/harfbuzzshaper.h \
           $$PWD/src/platform/cpurendersurface.h $$PWD/src/platform/gpurendersurface.h \
           $$PWD/src/core/bbifformat.h $$PWD/src/core/bbifmanifest.h \
           $$PWD/src/core/bbifwriter.h $$PWD/src/core/bbifreader.h \
           $$PWD/src/core/bbifanchor.h \
           $$PWD/src/platform/bbifresources.h $$PWD/src/platform/bbifhtml.h \
           $$PWD/src/platform/bbifhtmlstate.h \
           $$PWD/src/platform/bbifformatadapters.h $$PWD/src/platform/bbifbuilder.h \
           $$PWD/src/platform/bbifstore.h $$PWD/src/platform/bbifprep.h \
           $$PWD/src/platform/ireaderviewport.h $$PWD/src/platform/readerviewport.h \
           $$PWD/src/platform/nativereaderengine.h $$PWD/src/platform/nativereaderviewport.h \
           $$PWD/src/core/textlayout.h $$PWD/src/core/textlayouttypography.h $$PWD/src/core/paginator.h \
           $$PWD/src/core/windowtarget.h $$PWD/src/core/linktargets.h $$PWD/src/core/linkhit.h $$PWD/src/core/generationcommit.h \
           $$PWD/src/core/jobqueue.h \
           $$PWD/src/core/jobtoken.h \
           $$PWD/src/core/availability.h \
           $$PWD/src/core/resourcegovernor.h \
           $$PWD/src/core/governorfeed.h $$PWD/src/platform/threadclock.h $$PWD/src/platform/governorcontrol.h \
           $$PWD/src/platform/governedpacer.h $$PWD/src/platform/systemsensors.h \
           $$PWD/src/core/bbifvalidate.h \
           $$PWD/src/core/queuerecovery.h \
           $$PWD/src/core/librarypaths.h \
           $$PWD/src/core/pausegate.h \
           $$PWD/src/core/scanstart.h \
           $$PWD/src/core/durablecommit.h \
           $$PWD/src/core/jobdecision.h $$PWD/src/core/bbifrows.h $$PWD/src/core/deleteplan.h \
           $$PWD/src/platform/bookactivity.h $$PWD/src/platform/queueactivation.h $$PWD/src/platform/queueengine.h $$PWD/src/platform/startuprecovery.h $$PWD/src/platform/processingworker.h $$PWD/src/platform/queueops.h $$PWD/src/platform/bookdeleter.h $$PWD/src/platform/libraryopsworker.h $$PWD/src/platform/processingqueue.h $$PWD/src/platform/importtext.h \
           $$PWD/src/platform/bbifyield.h $$PWD/src/platform/durablefs.h $$PWD/src/platform/bbifdigest.h            $$PWD/src/platform/bbifaudit.h $$PWD/src/platform/bbifintegrity.h            $$PWD/src/platform/libraryvolumes.h $$PWD/src/platform/booksourceresolver.h            $$PWD/src/platform/scanthrottle.h $$PWD/src/platform/filehash.h            $$PWD/src/platform/bookregistrar.h $$PWD/src/platform/libraryscanner.h            $$PWD/src/platform/librarysourcemanager.h \
           $$PWD/src/core/cachebudget.h $$PWD/src/core/lrucache.h \
           $$PWD/src/core/diskquota.h $$PWD/src/core/layoutcodec.h $$PWD/src/core/layoutcodecinternal.h \
           $$PWD/src/platform/sessiontoken.h $$PWD/src/platform/linkmeta.h $$PWD/src/platform/imagedecoder.h \
           $$PWD/src/platform/layoutdiskcache.h \
           $$PWD/src/core/renderscheduler.h $$PWD/src/core/inputcoalescer.h \
           $$PWD/src/core/framestate.h \
           $$PWD/src/platform/nativeworkerpool.h
SOURCES += $$PWD/src/main.cpp $$PWD/src/debuglog.cpp $$PWD/src/volumekeys.cpp \
           $$PWD/src/appshell.cpp \
           $$PWD/src/platform/languagemanager.cpp \
           $$PWD/src/platform/storagepaths.cpp $$PWD/src/platform/database.cpp \
           $$PWD/src/platform/databaseschema.cpp $$PWD/src/platform/bookrepository.cpp \
           $$PWD/src/platform/jobrepository.cpp $$PWD/src/platform/libraryfolderrepository.cpp \
           $$PWD/src/platform/preferencerepository.cpp \
           $$PWD/src/core/schemaupgrade.cpp $$PWD/src/core/bookstate.cpp \
           $$PWD/src/core/importpolicy.cpp $$PWD/src/platform/importjob.cpp \
           $$PWD/src/core/zippolicy.cpp $$PWD/src/core/epubencryption.cpp \
           $$PWD/src/core/ziparchive.cpp $$PWD/src/core/zipextractor.cpp \
           $$PWD/src/platform/bookextractor.cpp $$PWD/src/platform/extractlock.cpp \
           $$PWD/src/core/bookmodel.cpp $$PWD/src/core/epubpackage.cpp $$PWD/src/core/epubmodel.cpp $$PWD/src/core/textcounter.cpp \
           $$PWD/src/core/textencoding.cpp $$PWD/src/core/txtsplitter.cpp $$PWD/src/platform/txtparser.cpp \
           $$PWD/src/core/palmdb.cpp $$PWD/src/core/mobiunpack.cpp $$PWD/src/platform/mobiparser.cpp \
           $$PWD/src/platform/epubxml.cpp $$PWD/src/platform/coverwriter.cpp \
           $$PWD/src/platform/epubparser.cpp $$PWD/src/platform/bookmodelstore.cpp \
           $$PWD/src/platform/bookprocessor.cpp \
           $$PWD/src/core/sanitizepolicy.cpp \
           $$PWD/src/core/anchor.cpp \
           $$PWD/src/platform/inputcontroller.cpp \
           $$PWD/src/core/inputmap.cpp $$PWD/src/core/inputgate.cpp \
           $$PWD/src/core/languagecode.cpp \
           $$PWD/src/core/perfformat.cpp \
           $$PWD/src/core/readercommand.cpp \
           $$PWD/src/core/readingplan.cpp $$PWD/src/core/chapterskip.cpp $$PWD/src/platform/readingrepository.cpp \
 $$PWD/src/platform/readingworker.cpp \
           $$PWD/src/platform/readingsession.cpp $$PWD/src/platform/readingsessionopen.cpp $$PWD/src/platform/readingsessionprogress.cpp $$PWD/src/platform/readingsessionnav.cpp $$PWD/src/platform/booksearch.cpp $$PWD/src/platform/storageusage.cpp $$PWD/src/platform/booksearchjob.cpp \
           $$PWD/src/core/staterror.cpp $$PWD/src/core/rebuildpolicy.cpp \
           $$PWD/src/platform/openrequest.cpp \
           $$PWD/src/core/librarypolicy.cpp $$PWD/src/platform/libraryrepository.cpp \
           $$PWD/src/platform/libraryworker.cpp $$PWD/src/platform/librarymodel.cpp \
           $$PWD/src/platform/libraryavailability.cpp $$PWD/src/platform/librarysourcelist.cpp $$PWD/src/platform/folderbrowser.cpp \
           $$PWD/src/core/metadatapolicy.cpp $$PWD/src/platform/bookeditworker.cpp \
           $$PWD/src/platform/bookeditor.cpp $$PWD/src/platform/localpath.cpp \
           $$PWD/src/core/jsonvalue.cpp $$PWD/src/core/requestpacing.cpp \
           $$PWD/src/core/openlibrary.cpp $$PWD/src/core/metadatamerge.cpp \
           $$PWD/src/core/jsonparser.cpp $$PWD/src/core/openlibrarymap.cpp \
           $$PWD/src/platform/metadatapreview.cpp \
           $$PWD/src/platform/boundedfetch.cpp $$PWD/src/platform/metadatacache.cpp \
           $$PWD/src/platform/openlibraryclient.cpp $$PWD/src/platform/openlibraryworker.cpp \
           $$PWD/src/platform/metadatalookup.cpp \
           $$PWD/src/platform/mobilibrary.cpp \
           $$PWD/src/core/fontfile.cpp $$PWD/src/core/fontcatalog.cpp $$PWD/src/core/fontface.cpp \
           $$PWD/src/core/tocview.cpp $$PWD/src/platform/fontrepository.cpp \
           $$PWD/src/platform/fontworker.cpp $$PWD/src/platform/fontmanager.cpp \
           $$PWD/src/platform/readersettings.cpp $$PWD/src/platform/readersettingsdraft.cpp \
           $$PWD/src/platform/stylepreview.cpp \
           $$PWD/src/core/bookmarks.cpp $$PWD/src/platform/bookmarkrepository.cpp \
           $$PWD/src/platform/readingsessionbookmarks.cpp \
           $$PWD/src/core/fontcmap.cpp \
           $$PWD/src/core/controlmap.cpp $$PWD/src/platform/controlsettings.cpp \
           $$PWD/src/core/textshaping.cpp $$PWD/src/core/textsegments.cpp $$PWD/src/core/glyphatlas.cpp $$PWD/src/core/pixelcanvas.cpp \
           $$PWD/src/core/bytesize.cpp $$PWD/src/core/bookprogress.cpp $$PWD/src/core/textsearch.cpp $$PWD/src/core/searchrun.cpp $$PWD/src/core/paper.cpp \
           $$PWD/src/platform/icutextanalyzer.cpp $$PWD/src/platform/harfbuzzshaper.cpp \
           $$PWD/src/platform/cpurendersurface.cpp $$PWD/src/platform/gpurendersurface.cpp \
           $$PWD/src/core/bbifformat.cpp $$PWD/src/core/bbifpayload.cpp \
           $$PWD/src/core/bbifmanifest.cpp $$PWD/src/core/bbifwriter.cpp \
           $$PWD/src/core/bbifreader.cpp $$PWD/src/core/bbifanchor.cpp \
           $$PWD/src/platform/bbifresources.cpp $$PWD/src/platform/bbifhtml.cpp \
           $$PWD/src/platform/bbifhtmlwalk.cpp $$PWD/src/platform/bbifpackage.cpp \
           $$PWD/src/platform/bbifformatadapters.cpp $$PWD/src/platform/bbifbuilder.cpp \
           $$PWD/src/platform/bbifstore.cpp $$PWD/src/platform/bbifprep.cpp \
           $$PWD/src/core/textlayout.cpp $$PWD/src/core/textlayouttypography.cpp $$PWD/src/core/textlayoutlines.cpp \
           $$PWD/src/core/paginator.cpp $$PWD/src/core/scrollwindow.cpp \
           $$PWD/src/core/paginatoraround.cpp $$PWD/src/core/windowtarget.cpp $$PWD/src/core/linktargets.cpp $$PWD/src/core/linkhit.cpp \
           $$PWD/src/core/generationcommit.cpp \
           $$PWD/src/core/jobqueue.cpp \
           $$PWD/src/core/jobtoken.cpp \
           $$PWD/src/core/availability.cpp \
           $$PWD/src/core/resourcegovernor.cpp \
           $$PWD/src/core/governorfeed.cpp $$PWD/src/platform/threadclock.cpp $$PWD/src/platform/governorcontrol.cpp \
           $$PWD/src/platform/governedpacer.cpp $$PWD/src/platform/systemsensors.cpp \
           $$PWD/src/core/bbifvalidate.cpp \
           $$PWD/src/core/queuerecovery.cpp \
           $$PWD/src/core/librarypaths.cpp \
           $$PWD/src/core/pausegate.cpp \
           $$PWD/src/core/scanstart.cpp \
           $$PWD/src/core/durablecommit.cpp \
           $$PWD/src/core/jobdecision.cpp $$PWD/src/core/bbifrows.cpp $$PWD/src/core/deleteplan.cpp \
           $$PWD/src/platform/bookactivity.cpp $$PWD/src/platform/queueactivation.cpp $$PWD/src/platform/queueengine.cpp $$PWD/src/platform/startuprecovery.cpp $$PWD/src/platform/processingworker.cpp $$PWD/src/platform/queueops.cpp $$PWD/src/platform/bookdeleter.cpp $$PWD/src/platform/libraryopsworker.cpp $$PWD/src/platform/processingqueue.cpp $$PWD/src/platform/importtext.cpp \
           $$PWD/src/platform/bbifyield.cpp $$PWD/src/platform/durablefs.cpp $$PWD/src/platform/bbifdigest.cpp            $$PWD/src/platform/bbifaudit.cpp $$PWD/src/platform/bbifintegrity.cpp            $$PWD/src/platform/libraryvolumes.cpp $$PWD/src/platform/booksourceresolver.cpp            $$PWD/src/platform/filehash.cpp $$PWD/src/platform/bookregistrar.cpp            $$PWD/src/platform/libraryscanner.cpp $$PWD/src/platform/librarysourcemanager.cpp \
           $$PWD/src/platform/nativereaderengine.cpp $$PWD/src/platform/nativereadernav.cpp \
           $$PWD/src/platform/nativerenderer.cpp \
           $$PWD/src/platform/nativereaderviewport.cpp $$PWD/src/platform/readerviewport.cpp \
           $$PWD/src/core/cachebudget.cpp $$PWD/src/core/diskquota.cpp $$PWD/src/core/layoutcodec.cpp $$PWD/src/core/layoutdecode.cpp \
           $$PWD/src/platform/imagedecoder.cpp $$PWD/src/platform/layoutdiskcache.cpp \
           $$PWD/src/platform/nativereadercache.cpp $$PWD/src/platform/nativereaderwindow.cpp \
           $$PWD/src/platform/nativeviewportmemory.cpp \
           $$PWD/src/core/renderscheduler.cpp $$PWD/src/core/inputcoalescer.cpp \
           $$PWD/src/core/framestate.cpp \
           $$PWD/src/platform/nativeworkerpool.cpp $$PWD/src/platform/nativereaderpreload.cpp \
           $$PWD/src/platform/nativereaderpreview.cpp $$PWD/src/platform/nativeviewportpreview.cpp \
           $$PWD/src/platform/nativeviewportframe.cpp $$PWD/src/platform/nativeviewportinput.cpp

# Developer tools / self-test (phase T1): compiled into debug builds only. A release
# build has no BR_DEVTOOLS, none of this code, and its BAR configuration does not
# package devtools/DevToolsPage.qml (see bar-descriptor.xml).
CONFIG(debug, debug|release) {
    DEFINES += BR_DEVTOOLS
    # Performance diagnostics: PerfProbe, the native series and the per-frame figures.
    HEADERS += $$PWD/src/platform/perfprobe.h $$PWD/src/core/renderdiag.h                $$PWD/src/platform/governorstats.h $$PWD/src/devtools/governorprobe.h
    SOURCES += $$PWD/src/platform/governorstats.cpp $$PWD/src/devtools/governorprobe.cpp                $$PWD/src/platform/perfprobe.cpp $$PWD/src/platform/perfprobenative.cpp \
               $$PWD/src/core/renderdiag.cpp $$PWD/src/platform/nativereaderdiag.cpp \
               $$PWD/src/platform/nativeviewportdiag.cpp
    HEADERS += $$PWD/src/devtools/selftest.h $$PWD/src/devtools/selftestcase.h \
               $$PWD/src/devtools/selftestcases.h $$PWD/src/devtools/selftestdatabase.h $$PWD/src/devtools/selftestdatabasev3.h \
               $$PWD/src/devtools/selftestzip.h $$PWD/src/core/zipfixture.h \
               $$PWD/src/devtools/selftestepub.h $$PWD/src/devtools/epubsamples.h \
 $$PWD/src/devtools/selftestreading.h \
               $$PWD/src/devtools/selftesttxt.h \
               $$PWD/src/devtools/selftestlibrary.h $$PWD/src/devtools/selftestbookedit.h \
               $$PWD/src/devtools/selftestopenlibrary.h $$PWD/src/devtools/fakehttpserver.h \
               $$PWD/src/devtools/selftestmobi.h $$PWD/src/devtools/selftestmobiparse.h \
               $$PWD/src/devtools/selftestfonts.h $$PWD/src/devtools/selftestbookmarks.h \
               $$PWD/src/devtools/selftestcontrols.h $$PWD/src/devtools/selftestnativepoc.h \
               $$PWD/src/devtools/selftestbbif.h $$PWD/src/devtools/selftestbbiflinks.h $$PWD/src/devtools/selftestbbifstyle.h $$PWD/src/devtools/selftestbooksearch.h $$PWD/src/devtools/selftestnativereader.h \
               $$PWD/src/devtools/selftestcachelifecycle.h $$PWD/src/devtools/selftestnativepreview.h \
               $$PWD/src/devtools/selftestscheduler.h \
               $$PWD/src/devtools/selftestsynth.h $$PWD/src/devtools/selfteststress.h \
               $$PWD/src/devtools/selfteststressparts.h \
 $$PWD/src/devtools/selftestnativereaderopen.h \
               $$PWD/src/core/syntheticbook.h \
               $$PWD/src/core/mobifixture.h \
               $$PWD/src/core/selftestmodel.h \
               $$PWD/src/devtools/selftestspikes.h \
               $$PWD/src/devtools/selftestspikes_cases.h \
               $$PWD/src/devtools/selftestspikes_common.h \
               $$PWD/src/devtools/selftestspikes_state.h \
               $$PWD/src/devtools/selftestdurable.h                $$PWD/src/devtools/selftestlibraryscan.h $$PWD/src/devtools/selftestbbifaudit.h $$PWD/src/devtools/selftestqueue.h $$PWD/src/devtools/selftestfixture.h \
               $$PWD/src/core/faultplan.h $$PWD/src/platform/faultinject.h \
               $$PWD/src/devtools/selftestfaultlib.h $$PWD/src/devtools/selftestfaultcommit.h \
               $$PWD/src/devtools/selftestfaultenv.h
    SOURCES += $$PWD/src/devtools/selftest.cpp $$PWD/src/devtools/selftestcases.cpp \
               $$PWD/src/devtools/selftestdatabase.cpp $$PWD/src/devtools/selftestdatabasev3.cpp \
               $$PWD/src/devtools/selftestzip.cpp $$PWD/src/core/zipfixture.cpp \
               $$PWD/src/devtools/selftestepub.cpp $$PWD/src/devtools/epubsamples.cpp \
 $$PWD/src/devtools/selftestreading.cpp \
               $$PWD/src/devtools/selftesttxt.cpp \
               $$PWD/src/devtools/selftestlibrary.cpp $$PWD/src/devtools/selftestbookedit.cpp \
               $$PWD/src/devtools/selftestopenlibrary.cpp $$PWD/src/devtools/fakehttpserver.cpp \
               $$PWD/src/devtools/selftestopenlibraryapply.cpp $$PWD/src/devtools/selftestmobi.cpp \
               $$PWD/src/devtools/selftestmobiparse.cpp $$PWD/src/core/mobifixture.cpp \
               $$PWD/src/devtools/selftestfonts.cpp $$PWD/src/devtools/selftestbookmarks.cpp \
               $$PWD/src/devtools/selftestcontrols.cpp $$PWD/src/devtools/selftestnativepoc.cpp \
               $$PWD/src/devtools/selftestbbif.cpp $$PWD/src/devtools/selftestbbiflinks.cpp $$PWD/src/devtools/selftestbbifstyle.cpp $$PWD/src/devtools/selftestbooksearch.cpp $$PWD/src/devtools/selftestnativereader.cpp \
               $$PWD/src/devtools/selftestcachelifecycle.cpp \
               $$PWD/src/devtools/selftestnativepreview.cpp \
               $$PWD/src/devtools/selftestscheduler.cpp \
               $$PWD/src/devtools/selftestsynth.cpp $$PWD/src/devtools/selfteststress.cpp \
               $$PWD/src/devtools/selfteststressrig.cpp $$PWD/src/devtools/selfteststressparts.cpp \
               $$PWD/src/devtools/selfteststresslayout.cpp \
 $$PWD/src/devtools/selftestnativereaderopen.cpp \
               $$PWD/src/devtools/selftestmonitor.cpp $$PWD/src/core/syntheticbook.cpp \
               $$PWD/src/core/selftestmodel.cpp \
               $$PWD/src/devtools/selftestspikes.cpp \
               $$PWD/src/devtools/selftestspikes_common.cpp \
               $$PWD/src/devtools/selftestspikes_storage.cpp \
               $$PWD/src/devtools/selftestspikes_scan.cpp \
               $$PWD/src/devtools/selftestspikes_cpu.cpp \
               $$PWD/src/devtools/selftestspikes_work.cpp \
               $$PWD/src/devtools/selftestspikes_state.cpp \
               $$PWD/src/devtools/selftestspikes_probe.cpp \
               $$PWD/src/devtools/selftestdurable.cpp $$PWD/src/devtools/selftestpause.cpp                $$PWD/src/devtools/selftestlibraryscan.cpp $$PWD/src/devtools/selftestbbifaudit.cpp $$PWD/src/devtools/selftestqueue.cpp $$PWD/src/devtools/selftestfixture.cpp \
               $$PWD/src/core/faultplan.cpp $$PWD/src/platform/faultinject.cpp \
               $$PWD/src/devtools/selftestfaultlib.cpp $$PWD/src/devtools/selftestfaultcommit.cpp \
               $$PWD/src/devtools/selftestfaultenv.cpp
    # Spikes: bps removablemedia (S1, S2), linked into debug builds only (a release
    # build must not need it). libbbdevice (S3) is in the main LIBS line.
    LIBS += -lbps
}

# Translations. English is the source language; scripts/update-translations.sh
# runs lupdate, build-win.sh runs lrelease into build/qm (packaged as app/native/qm).
TRANSLATIONS += $$PWD/translations/BerryReader_vi.ts
# Only lupdate evaluates this scope, so QML strings are extracted without
# qmake trying to compile the QML files.
lupdate_inclusion {
    SOURCES += $$PWD/assets/*.qml $$PWD/devtools/*.qml \
               $$PWD/src/devtools/selftestcases.cpp $$PWD/src/devtools/selftest.cpp \
               $$PWD/src/devtools/selftestdatabase.cpp $$PWD/src/devtools/selftestdatabasev3.cpp \
               $$PWD/src/devtools/selftestzip.cpp $$PWD/src/platform/bookextractor.cpp \
               $$PWD/src/devtools/selftestepub.cpp \
               $$PWD/src/devtools/selftestreading.cpp $$PWD/src/devtools/selftesttxt.cpp \
 $$PWD/src/devtools/selftestlibrary.cpp \
               $$PWD/src/devtools/selftestbookedit.cpp $$PWD/src/devtools/selftestopenlibrary.cpp \
               $$PWD/src/devtools/selftestopenlibraryapply.cpp $$PWD/src/devtools/selftestmobi.cpp \
               $$PWD/src/devtools/selftestmobiparse.cpp $$PWD/src/devtools/selftestfonts.cpp \
               $$PWD/src/devtools/selftestbookmarks.cpp $$PWD/src/devtools/selftestcontrols.cpp \
               $$PWD/src/devtools/selftestnativepoc.cpp $$PWD/src/devtools/selftestbbif.cpp $$PWD/src/devtools/selftestbbiflinks.cpp $$PWD/src/devtools/selftestbbifstyle.cpp \
               $$PWD/src/devtools/selftestnativereader.cpp \
               $$PWD/src/devtools/selftestcachelifecycle.cpp \
               $$PWD/src/devtools/selftestscheduler.cpp \
               $$PWD/src/devtools/selfteststress.cpp
}

# Vendored minizip reader (zlib 1.2.8 contrib, THIRD_PARTY.md), linked against the SDK libz.
# unzip.c builds as is; ioapi.c is built through third_party/minizip-build/ioapi_bb10.c,
# which holds the two settings it needs on QNX, scoped to that one file.
SOURCES += $$PWD/third_party/minizip/unzip.c $$PWD/third_party/minizip-build/ioapi_bb10.c
