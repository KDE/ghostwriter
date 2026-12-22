# SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(commandlineexportertest VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test)

qt_standard_project_setup()

ecm_add_test(
    commandlineexportertest.cpp
    ../../src/export/exporter.h
    ../../src/export/exporter.cpp
    ../../src/export/exportformat.cpp
    ../../src/export/commandlineexporter.h
    ../../src/export/commandlineexporter.cpp
    LINK_LIBRARIES
        PRIVATE
            Qt::Core
            Qt::Test
    TEST_NAME commandlineexportertest
)

# Portable echo for the tests (plain `echo` is a cmd.exe builtin on Windows).
target_compile_definitions(commandlineexportertest PRIVATE
    "CMAKE_COMMAND_PATH=\"${CMAKE_COMMAND}\""
)

target_include_directories(commandlineexportertest PRIVATE
    "${PROJECT_SOURCE_DIR}/../../src"
)

enable_testing(true)
