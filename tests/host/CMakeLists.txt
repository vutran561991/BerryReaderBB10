# Host unit tests for src/core (platform-independent C++). Not part of the BAR.
# Run with scripts/test-host.ps1 (Visual Studio 2022 MSVC + its bundled CMake).
cmake_minimum_required(VERSION 3.16)
project(BerryReaderHostTests C CXX)

set(BR_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

# src/core must stay C++03 for qcc (the SDK default gcc 4.6.3). The host build uses C++11 only
# because doctest needs it; qcc compiles the same core files in build-win.sh.
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CORE_SOURCES
    ${BR_ROOT}/src/core/anchor.cpp
    ${BR_ROOT}/src/core/inputgate.cpp
    ${BR_ROOT}/src/core/inputmap.cpp
    ${BR_ROOT}/src/core/languagecode.cpp
    ${BR_ROOT}/src/core/selftestmodel.cpp
    ${BR_ROOT}/src/core/perfformat.cpp
    ${BR_ROOT}/src/core/readercommand.cpp
    ${BR_ROOT}/src/core/schemaupgrade.cpp
    ${BR_ROOT}/src/core/bookstate.cpp
    ${BR_ROOT}/src/core/importpolicy.cpp
    ${BR_ROOT}/src/core/zippolicy.cpp
    ${BR_ROOT}/src/core/epubencryption.cpp
    ${BR_ROOT}/src/core/ziparchive.cpp
    ${BR_ROOT}/src/core/zipextractor.cpp
    ${BR_ROOT}/src/core/zipfixture.cpp
    ${BR_ROOT}/src/core/bookmodel.cpp
    ${BR_ROOT}/src/core/epubpackage.cpp
    ${BR_ROOT}/src/core/epubmodel.cpp
    ${BR_ROOT}/src/core/textcounter.cpp
    ${BR_ROOT}/src/core/textencoding.cpp
    ${BR_ROOT}/src/core/txtsplitter.cpp
    ${BR_ROOT}/src/core/sanitizepolicy.cpp



    ${BR_ROOT}/src/core/readingplan.cpp
    ${BR_ROOT}/src/core/chapterskip.cpp
    ${BR_ROOT}/src/core/staterror.cpp
    ${BR_ROOT}/src/core/rebuildpolicy.cpp
    ${BR_ROOT}/src/core/librarypolicy.cpp
    ${BR_ROOT}/src/core/metadatapolicy.cpp
    ${BR_ROOT}/src/core/jsonvalue.cpp
    ${BR_ROOT}/src/core/jsonparser.cpp
    ${BR_ROOT}/src/core/requestpacing.cpp
    ${BR_ROOT}/src/core/openlibrary.cpp
    ${BR_ROOT}/src/core/openlibrarymap.cpp
    ${BR_ROOT}/src/core/metadatamerge.cpp
    ${BR_ROOT}/src/core/palmdb.cpp
    ${BR_ROOT}/src/core/mobiunpack.cpp
    ${BR_ROOT}/src/core/mobifixture.cpp
    ${BR_ROOT}/src/core/fontfile.cpp
    ${BR_ROOT}/src/core/fontcmap.cpp
    ${BR_ROOT}/src/core/controlmap.cpp
    ${BR_ROOT}/src/core/fontcatalog.cpp
    ${BR_ROOT}/src/core/fontface.cpp
    ${BR_ROOT}/src/core/tocview.cpp
    ${BR_ROOT}/src/core/bookmarks.cpp
    ${BR_ROOT}/src/core/textshaping.cpp
    ${BR_ROOT}/src/core/textsegments.cpp
    ${BR_ROOT}/src/core/glyphatlas.cpp
    ${BR_ROOT}/src/core/pixelcanvas.cpp
    ${BR_ROOT}/src/core/bookprogress.cpp
    ${BR_ROOT}/src/core/bytesize.cpp
    ${BR_ROOT}/src/core/textsearch.cpp
    ${BR_ROOT}/src/core/searchrun.cpp
    ${BR_ROOT}/src/core/paper.cpp
    ${BR_ROOT}/src/core/bbifformat.cpp
    ${BR_ROOT}/src/core/bbifpayload.cpp
    ${BR_ROOT}/src/core/bbifmanifest.cpp
    ${BR_ROOT}/src/core/bbifwriter.cpp
    ${BR_ROOT}/src/core/bbifreader.cpp
    ${BR_ROOT}/src/core/bbifanchor.cpp
    ${BR_ROOT}/src/core/textlayout.cpp
    ${BR_ROOT}/src/core/textlayouttypography.cpp
    ${BR_ROOT}/src/core/textlayoutlines.cpp
    ${BR_ROOT}/src/core/paginator.cpp
    ${BR_ROOT}/src/core/paginatoraround.cpp
    ${BR_ROOT}/src/core/windowtarget.cpp
    ${BR_ROOT}/src/core/linktargets.cpp
    ${BR_ROOT}/src/core/linkhit.cpp
    ${BR_ROOT}/src/core/generationcommit.cpp
    ${BR_ROOT}/src/core/framestate.cpp
    ${BR_ROOT}/src/core/scrollwindow.cpp
    ${BR_ROOT}/src/core/cachebudget.cpp
    ${BR_ROOT}/src/core/diskquota.cpp
    ${BR_ROOT}/src/core/layoutcodec.cpp
    ${BR_ROOT}/src/core/layoutdecode.cpp
    ${BR_ROOT}/src/core/renderscheduler.cpp
    ${BR_ROOT}/src/core/inputcoalescer.cpp
    ${BR_ROOT}/src/core/renderdiag.cpp
    ${BR_ROOT}/src/core/syntheticbook.cpp
    ${BR_ROOT}/src/core/jobqueue.cpp
    ${BR_ROOT}/src/core/jobtoken.cpp
    ${BR_ROOT}/src/core/availability.cpp
    ${BR_ROOT}/src/core/resourcegovernor.cpp
    ${BR_ROOT}/src/core/governorfeed.cpp
    ${BR_ROOT}/src/core/bbifvalidate.cpp
    ${BR_ROOT}/src/core/queuerecovery.cpp
    ${BR_ROOT}/src/core/librarypaths.cpp
    ${BR_ROOT}/src/core/pausegate.cpp
    ${BR_ROOT}/src/core/scanstart.cpp
    ${BR_ROOT}/src/core/durablecommit.cpp
    ${BR_ROOT}/src/core/jobdecision.cpp
    ${BR_ROOT}/src/core/faultplan.cpp
    ${BR_ROOT}/src/core/bbifrows.cpp
    ${BR_ROOT}/src/core/deleteplan.cpp
)

# Vendored third-party C code (see THIRD_PARTY.md): zlib 1.2.8 (host only; the
# device links the SDK's libz 1.2.8) and minizip's reader from the same release. Built as
# its own library with warnings off, so the unchanged upstream code does not add warnings
# and the /W4 of our own code stays untouched.
set(ZLIB_DIR ${BR_ROOT}/third_party/zlib)
set(MINIZIP_DIR ${BR_ROOT}/third_party/minizip)
add_library(berryreader_thirdparty STATIC
    ${ZLIB_DIR}/adler32.c
    ${ZLIB_DIR}/crc32.c
    ${ZLIB_DIR}/deflate.c
    ${ZLIB_DIR}/inffast.c
    ${ZLIB_DIR}/inflate.c
    ${ZLIB_DIR}/inftrees.c
    ${ZLIB_DIR}/trees.c
    ${ZLIB_DIR}/uncompr.c
    ${ZLIB_DIR}/zutil.c
    ${MINIZIP_DIR}/ioapi.c
    ${MINIZIP_DIR}/unzip.c
)
target_include_directories(berryreader_thirdparty PUBLIC ${ZLIB_DIR} ${MINIZIP_DIR})
if(MSVC)
    target_compile_options(berryreader_thirdparty PRIVATE /W0)
endif()

# libmobi 0.12 (LGPL-3.0-or-later, THIRD_PARTY.md) from the same vendored sources as the
# device's libmobi.so, as a static library for the host tests (core::unpackMobi). Same
# options header as the device (third_party/libmobi-build/mobi_config.h, forced into every
# libmobi file: /FI with MSVC, -include with gcc or clang; any other compiler stops here),
# with two host differences: zlib is the vendored 1.2.8 (berryreader_thirdparty) and the OPF
# writer is libmobi's own xmlwriter.c, because the host has no libxml2. Warnings off as for zlib.
set(LIBMOBI_DIR ${BR_ROOT}/third_party/libmobi/src)
add_library(berryreader_libmobi STATIC
    ${LIBMOBI_DIR}/buffer.c
    ${LIBMOBI_DIR}/compression.c
    ${LIBMOBI_DIR}/debug.c
    ${LIBMOBI_DIR}/index.c
    ${LIBMOBI_DIR}/memory.c
    ${LIBMOBI_DIR}/meta.c
    ${LIBMOBI_DIR}/opf.c
    ${LIBMOBI_DIR}/parse_rawml.c
    ${LIBMOBI_DIR}/read.c
    ${LIBMOBI_DIR}/structure.c
    ${LIBMOBI_DIR}/util.c
    ${LIBMOBI_DIR}/write.c
    ${LIBMOBI_DIR}/xmlwriter.c
)
target_include_directories(berryreader_libmobi PUBLIC ${LIBMOBI_DIR} ${BR_ROOT}/third_party/libmobi-build)
target_link_libraries(berryreader_libmobi PRIVATE berryreader_thirdparty)
if(MSVC)
    target_compile_options(berryreader_libmobi PRIVATE /W0
        "/FI${BR_ROOT}/third_party/libmobi-build/mobi_config.h")
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(berryreader_libmobi PRIVATE -w
        -include "${BR_ROOT}/third_party/libmobi-build/mobi_config.h")
else()
    # Without the forced header libmobi would build with other options than the device library.
    message(FATAL_ERROR "libmobi needs mobi_config.h forced into every file: add the option for "
                        "the ${CMAKE_C_COMPILER_ID} compiler here")
endif()

add_executable(berryreader_host_tests
    test_main.cpp
    test_anchor.cpp
    test_inputgate.cpp
    test_inputmap.cpp
    test_languagecode.cpp
    test_selftestmodel.cpp
    test_perfformat.cpp
    test_readercommand.cpp
    test_schemaupgrade.cpp
    test_bookstate.cpp
    test_importpolicy.cpp
    test_zippolicy.cpp
    test_epubencryption.cpp
    test_zipextractor.cpp
    test_epubpackage.cpp
    test_textcounter.cpp
    test_textencoding.cpp
    test_txtsplitter.cpp
    test_sanitizepolicy.cpp


    test_readingplan.cpp
    test_chapterskip.cpp
    test_staterror.cpp
    test_rebuildpolicy.cpp
    test_librarypolicy.cpp
    test_metadatapolicy.cpp
    test_jsonvalue.cpp
    test_requestpacing.cpp
    test_openlibrary.cpp
    test_metadatamerge.cpp
    test_libmobi.cpp
    test_palmdb.cpp
    test_mobiunpack.cpp
    test_fontfile.cpp
    test_fontcmap.cpp
    fontfixture.cpp
    test_fontcatalog.cpp
    test_tocview.cpp
    test_bookmarks.cpp
    test_controlmap.cpp
    test_textshaping.cpp
    test_glyphatlas.cpp
    test_pixelcanvas.cpp
    test_bookprogress.cpp
    test_bytesize.cpp
    test_textsearch.cpp
    test_searchrun.cpp
    test_paper.cpp
    test_bbifformat.cpp
    test_bbifwriter_limits.cpp
    test_bbifanchor.cpp
    test_textlayout.cpp
    test_paginator.cpp
    test_generationcommit.cpp
    test_windowtarget.cpp
    test_linktargets.cpp
    test_linkhit.cpp
    test_framestate.cpp
    test_cachebudget.cpp
    test_diskquota.cpp
    test_layoutcodec.cpp
    test_layoutcodec_bad.cpp
    test_renderscheduler.cpp
    test_inputcoalescer.cpp
    test_renderdiag.cpp
    test_syntheticbook.cpp
    test_jobqueue.cpp
    test_jobtoken.cpp
    test_availability.cpp
    test_resourcegovernor.cpp
    test_governorfeed.cpp
    test_bbifvalidate.cpp
    test_queuerecovery.cpp
    test_librarypaths.cpp
    test_pausegate.cpp
    test_scanstart.cpp
    test_durablecommit.cpp
    test_jobdecision.cpp
    test_faultplan.cpp
    test_bbifrows.cpp
    test_deleteplan.cpp
    ${CORE_SOURCES}
)
target_include_directories(berryreader_host_tests PRIVATE
    ${BR_ROOT}/src
    ${BR_ROOT}/third_party/doctest
)
target_link_libraries(berryreader_host_tests PRIVATE berryreader_thirdparty berryreader_libmobi)
if(MSVC)
    target_compile_options(berryreader_host_tests PRIVATE /W4 /utf-8)
    # core::unpackMobi opens the book with the standard fopen (libmobi reads a FILE *); MSVC's
    # "use fopen_s" deprecation warning does not apply to code shared with qcc.
    target_compile_definitions(berryreader_host_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

enable_testing()
add_test(NAME core COMMAND berryreader_host_tests)
