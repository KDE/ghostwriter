# SPDX-FileCopyrightText: 2026 The ghostwriter authors
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)

project(spellchecktest VERSION 1.0.0 LANGUAGES CXX)

find_package(Qt6 REQUIRED COMPONENTS Core Test Widgets)
find_package(KF6 REQUIRED COMPONENTS Sonnet)

ecm_add_test(
    spellchecktest.cpp
    ../../src/messageboxhelper.cpp
    ../../src/spelling/spellcheckdecorator.cpp
    ../../src/spelling/spellcheckdialog.cpp
    LINK_LIBRARIES
        PRIVATE
            Qt::Core
            Qt::Test
            Qt::Widgets
            KF6::SonnetCore
            KF6::SonnetUi
    TEST_NAME spellchecktest
)

target_include_directories(spellchecktest PRIVATE
    "${PROJECT_SOURCE_DIR}/../../src"
)
