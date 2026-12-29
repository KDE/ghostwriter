# SPDX-FileCopyrightText: 2026 The ghostwriter authors
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(documentmanagertest VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Concurrent Core Test Widgets)
find_package(KF6 REQUIRED COMPONENTS SyntaxHighlighting)

qt_standard_project_setup()

# For whatever reason, MSVC has issues statically linking with cmark-gfm.
set(CMARK_LIBS
    libcmark-gfm
    libcmark-gfm-extensions
)

ecm_add_test(
    documentmanagertest.cpp
    ../../src/bookmark.cpp
    ../../src/documentmanager.cpp
    ../../src/library.cpp
    ../../src/messageboxhelper.cpp
    ../../src/editor/actions/inlinemarkuptoggle.cpp
    ../../src/editor/asynctextwriter.cpp
    ../../src/editor/markdowndocument.cpp
    ../../src/editor/markdowneditor.cpp
    ../../src/editor/markdownhighlighter.cpp
    ../../src/export/cmarkgfmexporter.cpp
    ../../src/export/commandlineexporter.cpp
    ../../src/export/exportdialog.cpp
    ../../src/export/exporter.cpp
    ../../src/export/exporterfactory.cpp
    ../../src/export/exportformat.cpp
    ../../src/markdown/cmarkgfmapi.cpp
    ../../src/markdown/markdownast.cpp
    ../../src/markdown/markdownnode.cpp
    ../../src/markdown/memoryarena.cpp
    LINK_LIBRARIES
        PRIVATE
            Qt::Concurrent
            Qt::Core
            Qt::Test
            Qt::Widgets
            KF6::SyntaxHighlighting
            ${CMARK_LIBS}
    TEST_NAME documentmanagertest
)

target_include_directories(documentmanagertest PRIVATE
    "${PROJECT_SOURCE_DIR}/../.."
    "${PROJECT_SOURCE_DIR}/../../src"
    "${CMAKE_BINARY_DIR}/3rdparty/cmark-gfm/src"
    "${CMAKE_BINARY_DIR}/3rdparty/cmark-gfm/extensions"
)

enable_testing(true)
