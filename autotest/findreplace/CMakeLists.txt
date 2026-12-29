# SPDX-FileCopyrightText: 2026 The ghostwriter authors
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(findreplacetest VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test Widgets)

qt_standard_project_setup()

ecm_add_test(
    findreplacetest.cpp
    ../../src/findreplace.h
    ../../src/findreplace.cpp
    LINK_LIBRARIES
        PRIVATE
            Qt::Core
            Qt::Test
            Qt::Widgets
    TEST_NAME findreplacetest
)

target_include_directories(findreplacetest PRIVATE
    "${PROJECT_SOURCE_DIR}/../../src"
)

enable_testing(true)
