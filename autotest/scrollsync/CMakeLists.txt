# SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(scrollsynctest VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test)

qt_standard_project_setup()

# For whatever reason, MSVC has issues statically linking with cmark-gfm.
if (MSVC)
    set(CMARK_LIBS
        libcmark-gfm
        libcmark-gfm-extensions
    )
else()
    set(CMARK_LIBS
        libcmark-gfm_static
        libcmark-gfm-extensions_static
    )
endif()

ecm_add_test(
    scrollsynctest.cpp
    ../../src/scrollsync/syncmap.h
    ../../src/scrollsync/syncmap.cpp
    ../../src/scrollsync/sourceheadings.h
    ../../src/scrollsync/sourceheadings.cpp
    # Built-in exporter, used to produce real HTML fixtures.
    ../../src/export/exporter.h
    ../../src/export/exporter.cpp
    ../../src/export/exportformat.cpp
    ../../src/export/cmarkgfmexporter.h
    ../../src/export/cmarkgfmexporter.cpp
    ../../src/markdown/cmarkgfmapi.cpp
    ../../src/markdown/markdownast.cpp
    ../../src/markdown/markdownnode.cpp
    ../../src/markdown/memoryarena.cpp
    LINK_LIBRARIES
        PRIVATE
            Qt::Core
            Qt::Test
            ${CMARK_LIBS}
    TEST_NAME scrollsynctest
)

target_include_directories(scrollsynctest PRIVATE
    "${PROJECT_SOURCE_DIR}/../.."
    "${PROJECT_SOURCE_DIR}/../../src"
    "${CMAKE_BINARY_DIR}/3rdparty/cmark-gfm/src"
    "${CMAKE_BINARY_DIR}/3rdparty/cmark-gfm/extensions"
)

# Driving-pane state machine: pure logic with a fake clock.
ecm_add_test(
    drivingpanetest.cpp
    ../../src/scrollsync/drivingpane.h
    ../../src/scrollsync/drivingpane.cpp
    LINK_LIBRARIES
        PRIVATE
            Qt::Core
            Qt::Test
    TEST_NAME drivingpanetest
)

target_include_directories(drivingpanetest PRIVATE
    "${PROJECT_SOURCE_DIR}/../../src"
)

enable_testing(true)
