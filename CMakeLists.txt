# SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.20)

project(dde-clipboard
    VERSION 7.0.0
    DESCRIPTION "GXDE Clipboard Manager built with Qt 6 and GXTK7"
    LANGUAGES C CXX
)

option(BUILD_TESTING "Build unit and integration tests" ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if (DEFINED ENABLE_MIEEE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mieee")
endif()

if (CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX /usr)
endif()

include(GNUInstallDirs)
include(CTest)

find_package(PkgConfig REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS
    Core
    Gui
    Qml
    Quick
    QuickControls2
    DBus
    Concurrent
)
find_package(Qt6 OPTIONAL_COMPONENTS LinguistTools)
find_package(GxdeBerneseQt6 0.1.1 REQUIRED)

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
find_package(KWayland REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)

if (NOT DEFINED SYSTEMD_USER_UNIT_DIR)
    pkg_get_variable(SYSTEMD_USER_UNIT_DIR systemd systemduserunitdir)
endif()
if (NOT SYSTEMD_USER_UNIT_DIR)
    set(SYSTEMD_USER_UNIT_DIR "${CMAKE_INSTALL_LIBDIR}/systemd/user")
endif()

qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

#----------------------------Translations-----------------------------------
if (TARGET Qt6::lrelease)
    set(LRELEASE_CMD Qt6::lrelease)
else()
    find_program(LRELEASE_CMD
        NAMES lrelease lrelease-qt6 lrelease6
        HINTS /usr/lib/qt6/bin /usr/lib/qt6/libexec
    )
endif()

file(GLOB TS_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/translations/*.ts")
set(QM_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/translations")
file(MAKE_DIRECTORY "${QM_OUTPUT_DIR}")
set(QM_FILES)
if (LRELEASE_CMD)
    foreach(ts_file IN LISTS TS_FILES)
        get_filename_component(ts_name "${ts_file}" NAME_WE)
        set(qm_file "${QM_OUTPUT_DIR}/${ts_name}.qm")
        add_custom_command(
            OUTPUT "${qm_file}"
            COMMAND "${LRELEASE_CMD}" -silent "${ts_file}" -qm "${qm_file}"
            DEPENDS "${ts_file}"
            COMMENT "Compiling translation ${ts_name}.qm"
        )
        list(APPEND QM_FILES "${qm_file}")
    endforeach()
endif()
add_custom_target(dde-clipboard-translations ALL DEPENDS ${QM_FILES})

#----------------------------dde-clipboard core library---------------------
set(CLIPBOARD_ADAPTOR_SRCS)
qt6_add_dbus_adaptor(CLIPBOARD_ADAPTOR_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard/org.deepin.dde.Clipboard1.xml"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard/clipboardcontroller.h"
    ClipboardController
    clipboard_adaptor
    ClipboardAdaptor
)

add_library(dde-clipboard-core STATIC
    dde-clipboard/constants.h
    dde-clipboard/dbus/iteminfo.h
    dde-clipboard/dbus/clipboardloaderinterface.h
    dde-clipboard/dbus/clipboardloaderinterface.cpp
    dde-clipboard/itemdata.h
    dde-clipboard/itemdata.cpp
    dde-clipboard/clipboardimageprovider.h
    dde-clipboard/clipboardimageprovider.cpp
    dde-clipboard/clipboardmodel.h
    dde-clipboard/clipboardmodel.cpp
    dde-clipboard/clipboardfiltermodel.h
    dde-clipboard/clipboardfiltermodel.cpp
    dde-clipboard/clipboardcontroller.h
    dde-clipboard/clipboardcontroller.cpp
    ${CLIPBOARD_ADAPTOR_SRCS}
)

target_include_directories(dde-clipboard-core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard/dbus"
    "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(dde-clipboard-core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::DBus
    GxdeBernese::Qt6
)

#----------------------------dde-clipboard executable-----------------------
add_executable(dde-clipboard
    dde-clipboard/main.cpp
)

target_link_libraries(dde-clipboard PRIVATE
    dde-clipboard-core
)

set_source_files_properties(
    dde-clipboard/qml/Main.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/Main.qml"
)
set_source_files_properties(
    dde-clipboard/qml/ClipboardCard.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/ClipboardCard.qml"
)
foreach(icon_name
    pin.svg pin-filled.svg copy.svg close.svg search.svg drag-handle.svg
    type-text.svg type-image.svg type-file.svg clipboard-empty.svg)
    set_source_files_properties(
        "dde-clipboard/icons/${icon_name}"
        PROPERTIES QT_RESOURCE_ALIAS "icons/${icon_name}"
    )
endforeach()

qt_add_qml_module(dde-clipboard
    URI GxdeClipboard
    VERSION 1.0
    RESOURCE_PREFIX "/qt/qml"
    QML_FILES
        dde-clipboard/qml/Main.qml
        dde-clipboard/qml/ClipboardCard.qml
    RESOURCES
        dde-clipboard/icons/pin.svg
        dde-clipboard/icons/pin-filled.svg
        dde-clipboard/icons/copy.svg
        dde-clipboard/icons/close.svg
        dde-clipboard/icons/search.svg
        dde-clipboard/icons/drag-handle.svg
        dde-clipboard/icons/type-text.svg
        dde-clipboard/icons/type-image.svg
        dde-clipboard/icons/type-file.svg
        dde-clipboard/icons/clipboard-empty.svg
)

add_dependencies(dde-clipboard dde-clipboard-translations)

macro(install_symlink filepath wantsdir)
    file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/link/${wantsdir}/")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink
        "${SYSTEMD_USER_UNIT_DIR}/${filepath}"
        "${PROJECT_BINARY_DIR}/link/${wantsdir}/${filepath}")
    install(FILES "${PROJECT_BINARY_DIR}/link/${wantsdir}/${filepath}"
        DESTINATION "${SYSTEMD_USER_UNIT_DIR}/${wantsdir}/")
endmacro()

install(FILES ${QM_FILES}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dde-clipboard/translations"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard.desktop"
    DESTINATION "${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart"
)

configure_file(misc/dde-clipboard.service.in dde-clipboard.service @ONLY)
configure_file(misc/org.deepin.dde.Clipboard1.service.in org.deepin.dde.Clipboard1.service @ONLY)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/org.deepin.dde.Clipboard1.service"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/services"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/dde-clipboard.service"
    DESTINATION "${SYSTEMD_USER_UNIT_DIR}"
)
install_symlink(dde-clipboard.service dde-session-initialized.target.wants)
install(TARGETS dde-clipboard DESTINATION "${CMAKE_INSTALL_BINDIR}")

#----------------------------dde-clipboard-daemon---------------------------
file(GLOB_RECURSE DAEMON_SRCS
    "dde-clipboard-daemon/*.h"
    "dde-clipboard-daemon/*.cpp"
    "dde-clipboard-daemon/*.c"
)

add_executable(dde-clipboard-daemon ${DAEMON_SRCS})

target_include_directories(dde-clipboard-daemon PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard/dbus"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard-daemon"
    "${CMAKE_CURRENT_SOURCE_DIR}/dde-clipboard-daemon/wayland-protocols"
)

target_link_libraries(dde-clipboard-daemon PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    Qt6::Concurrent
    Plasma::KWaylandClient
    PkgConfig::WAYLAND_CLIENT
)

install(TARGETS dde-clipboard-daemon DESTINATION "${CMAKE_INSTALL_BINDIR}")

configure_file(misc/org.deepin.dde.ClipboardLoader1.service.in org.deepin.dde.ClipboardLoader1.service @ONLY)
configure_file(misc/org.deepin.dde.daemon.Clipboard1.service.in org.deepin.dde.daemon.Clipboard1.service @ONLY)
configure_file(misc/dde-clipboard-daemon.service.in dde-clipboard-daemon.service @ONLY)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/org.deepin.dde.ClipboardLoader1.service"
    "${CMAKE_CURRENT_BINARY_DIR}/org.deepin.dde.daemon.Clipboard1.service"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/services"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/dde-clipboard-daemon.service"
    DESTINATION "${SYSTEMD_USER_UNIT_DIR}"
)

#----------------------------Tests------------------------------------------
if (BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
