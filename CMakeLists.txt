# SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.20)

project(gxde-clipboard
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
)
find_package(Qt6 OPTIONAL_COMPONENTS LinguistTools)
find_package(GxdeBerneseQt6 0.1.1 REQUIRED)
find_package(LayerShellQt QUIET)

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
add_custom_target(gxde-clipboard-translations ALL DEPENDS ${QM_FILES})

#----------------------------gxde-clipboard core library--------------------
set(CLIPBOARD_ADAPTOR_SRCS)
qt6_add_dbus_adaptor(CLIPBOARD_ADAPTOR_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard/org.deepin.dde.Clipboard1.xml"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard/clipboardcontroller.h"
    ClipboardController
    clipboard_adaptor
    ClipboardAdaptor
)
qt6_add_dbus_adaptor(CLIPBOARD_ADAPTOR_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard/org.gxde.Clipboard1.xml"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard/clipboardcontroller.h"
    ClipboardController
    gxde_clipboard_adaptor
    GxdeClipboardAdaptor
)

add_library(gxde-clipboard-core STATIC
    gxde-clipboard/constants.h
    gxde-clipboard/dbus/iteminfo.h
    gxde-clipboard/dbus/clipboardloaderinterface.h
    gxde-clipboard/dbus/clipboardloaderinterface.cpp
    gxde-clipboard/itemdata.h
    gxde-clipboard/itemdata.cpp
    gxde-clipboard/clipboardimageprovider.h
    gxde-clipboard/clipboardimageprovider.cpp
    gxde-clipboard/clipboardmodel.h
    gxde-clipboard/clipboardmodel.cpp
    gxde-clipboard/clipboardfiltermodel.h
    gxde-clipboard/clipboardfiltermodel.cpp
    gxde-clipboard/clipboardcontroller.h
    gxde-clipboard/clipboardcontroller.cpp
    ${CLIPBOARD_ADAPTOR_SRCS}
)

target_include_directories(gxde-clipboard-core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard/dbus"
    "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(gxde-clipboard-core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::DBus
    GxdeBernese::Qt6
)

if (TARGET LayerShellQt::Interface)
    target_link_libraries(gxde-clipboard-core PUBLIC LayerShellQt::Interface)
    target_compile_definitions(gxde-clipboard-core PUBLIC HAVE_LAYERSHELLQT=1)
endif()

#----------------------------gxde-clipboard executable----------------------
add_executable(gxde-clipboard
    gxde-clipboard/main.cpp
)

target_link_libraries(gxde-clipboard PRIVATE
    gxde-clipboard-core
)

set_source_files_properties(
    gxde-clipboard/qml/Main.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/Main.qml"
)
set_source_files_properties(
    gxde-clipboard/qml/ClipboardCard.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/ClipboardCard.qml"
)
foreach(icon_name
    pin.svg pin-filled.svg copy.svg close.svg search.svg drag-handle.svg
    type-text.svg type-image.svg type-file.svg clipboard-empty.svg)
    set_source_files_properties(
        "gxde-clipboard/icons/${icon_name}"
        PROPERTIES QT_RESOURCE_ALIAS "icons/${icon_name}"
    )
endforeach()

qt_add_qml_module(gxde-clipboard
    URI GxdeClipboard
    VERSION 1.0
    RESOURCE_PREFIX "/qt/qml"
    QML_FILES
        gxde-clipboard/qml/Main.qml
        gxde-clipboard/qml/ClipboardCard.qml
    RESOURCES
        gxde-clipboard/icons/pin.svg
        gxde-clipboard/icons/pin-filled.svg
        gxde-clipboard/icons/copy.svg
        gxde-clipboard/icons/close.svg
        gxde-clipboard/icons/search.svg
        gxde-clipboard/icons/drag-handle.svg
        gxde-clipboard/icons/type-text.svg
        gxde-clipboard/icons/type-image.svg
        gxde-clipboard/icons/type-file.svg
        gxde-clipboard/icons/clipboard-empty.svg
)

add_dependencies(gxde-clipboard gxde-clipboard-translations)

macro(install_symlink target_path link_name install_dest)
    file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/links/${install_dest}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E create_symlink
        "${target_path}"
        "${PROJECT_BINARY_DIR}/links/${install_dest}/${link_name}")
    install(FILES "${PROJECT_BINARY_DIR}/links/${install_dest}/${link_name}"
        DESTINATION "${install_dest}")
endmacro()

install(FILES ${QM_FILES}
    DESTINATION "${CMAKE_INSTALL_DATADIR}/gxde-clipboard/translations"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard.desktop"
    DESTINATION "${CMAKE_INSTALL_FULL_SYSCONFDIR}/xdg/autostart"
)

configure_file(misc/gxde-clipboard.service.in gxde-clipboard.service @ONLY)
configure_file(misc/org.gxde.Clipboard1.service.in org.gxde.Clipboard1.service @ONLY)
configure_file(misc/org.deepin.dde.Clipboard1.service.in org.deepin.dde.Clipboard1.service @ONLY)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/org.gxde.Clipboard1.service"
    "${CMAKE_CURRENT_BINARY_DIR}/org.deepin.dde.Clipboard1.service"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/services"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gxde-clipboard.service"
    DESTINATION "${SYSTEMD_USER_UNIT_DIR}"
)
install_symlink("${SYSTEMD_USER_UNIT_DIR}/gxde-clipboard.service"
    "gxde-clipboard.service"
    "${SYSTEMD_USER_UNIT_DIR}/dde-session-initialized.target.wants")
install_symlink("gxde-clipboard.service"
    "dde-clipboard.service"
    "${SYSTEMD_USER_UNIT_DIR}")

install(TARGETS gxde-clipboard DESTINATION "${CMAKE_INSTALL_BINDIR}")
install_symlink("gxde-clipboard" "dde-clipboard" "${CMAKE_INSTALL_BINDIR}")

#----------------------------gxde-clipboard-daemon--------------------------
add_library(gxde-clipboard-wayland STATIC
    gxde-clipboard-daemon/datacontroldevice.h
    gxde-clipboard-daemon/datacontroldevice.cpp
    gxde-clipboard-daemon/datacontroldevicemanager.h
    gxde-clipboard-daemon/datacontroldevicemanager.cpp
    gxde-clipboard-daemon/datacontroloffer.h
    gxde-clipboard-daemon/datacontroloffer.cpp
    gxde-clipboard-daemon/datacontrolsource.h
    gxde-clipboard-daemon/datacontrolsource.cpp
    gxde-clipboard-daemon/readpipedatatask.h
    gxde-clipboard-daemon/readpipedatatask.cpp
    gxde-clipboard-daemon/waylandcopyclient.h
    gxde-clipboard-daemon/waylandcopyclient.cpp
    gxde-clipboard-daemon/wayland-protocols/data-control-client-protocol.h
    gxde-clipboard-daemon/wayland-protocols/data-control-protocol.c
)

target_include_directories(gxde-clipboard-wayland PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard-daemon"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard-daemon/wayland-protocols"
)

target_link_libraries(gxde-clipboard-wayland PUBLIC
    Qt6::Core
    Qt6::Gui
    PkgConfig::WAYLAND_CLIENT
)

add_executable(gxde-clipboard-daemon
    gxde-clipboard-daemon/main.cpp
    gxde-clipboard-daemon/clipboarddaemon.h
    gxde-clipboard-daemon/clipboarddaemon.cpp
    gxde-clipboard-daemon/clipboardloader.h
    gxde-clipboard-daemon/clipboardloader.cpp
    gxde-clipboard-daemon/constants.h
)

target_include_directories(gxde-clipboard-daemon PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard/dbus"
    "${CMAKE_CURRENT_SOURCE_DIR}/gxde-clipboard-daemon"
)

target_link_libraries(gxde-clipboard-daemon PRIVATE
    gxde-clipboard-wayland
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
)

install(TARGETS gxde-clipboard-daemon DESTINATION "${CMAKE_INSTALL_BINDIR}")
install_symlink("gxde-clipboard-daemon" "dde-clipboard-daemon" "${CMAKE_INSTALL_BINDIR}")

configure_file(misc/org.deepin.dde.ClipboardLoader1.service.in org.deepin.dde.ClipboardLoader1.service @ONLY)
configure_file(misc/org.deepin.dde.daemon.Clipboard1.service.in org.deepin.dde.daemon.Clipboard1.service @ONLY)
configure_file(misc/gxde-clipboard-daemon.service.in gxde-clipboard-daemon.service @ONLY)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/org.deepin.dde.ClipboardLoader1.service"
    "${CMAKE_CURRENT_BINARY_DIR}/org.deepin.dde.daemon.Clipboard1.service"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/dbus-1/services"
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gxde-clipboard-daemon.service"
    DESTINATION "${SYSTEMD_USER_UNIT_DIR}"
)
install_symlink("gxde-clipboard-daemon.service"
    "dde-clipboard-daemon.service"
    "${SYSTEMD_USER_UNIT_DIR}")

#----------------------------Tests------------------------------------------
if (BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
