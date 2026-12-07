# SPDX-FileCopyrightText: 2026 GXDE OS Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(tst_clipboard
    tst_clipboard.cpp
)

target_link_libraries(tst_clipboard PRIVATE
    gxde-clipboard-core
    Qt6::Test
)

set_source_files_properties(
    ../gxde-clipboard/qml/Main.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/Main.qml"
)
set_source_files_properties(
    ../gxde-clipboard/qml/ClipboardCard.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/ClipboardCard.qml"
)
foreach(icon_name
    pin.svg pin-filled.svg copy.svg close.svg search.svg drag-handle.svg
    type-text.svg type-image.svg type-file.svg clipboard-empty.svg)
    set_source_files_properties(
        "../gxde-clipboard/icons/${icon_name}"
        PROPERTIES QT_RESOURCE_ALIAS "icons/${icon_name}"
    )
endforeach()

qt_add_qml_module(tst_clipboard
    URI GxdeClipboard
    VERSION 1.0
    RESOURCE_PREFIX "/qt/qml"
    QML_FILES
        ../gxde-clipboard/qml/Main.qml
        ../gxde-clipboard/qml/ClipboardCard.qml
    RESOURCES
        ../gxde-clipboard/icons/pin.svg
        ../gxde-clipboard/icons/pin-filled.svg
        ../gxde-clipboard/icons/copy.svg
        ../gxde-clipboard/icons/close.svg
        ../gxde-clipboard/icons/search.svg
        ../gxde-clipboard/icons/drag-handle.svg
        ../gxde-clipboard/icons/type-text.svg
        ../gxde-clipboard/icons/type-image.svg
        ../gxde-clipboard/icons/type-file.svg
        ../gxde-clipboard/icons/clipboard-empty.svg
)

add_test(NAME tst_clipboard COMMAND tst_clipboard)

pkg_check_modules(WAYLAND_SERVER IMPORTED_TARGET wayland-server)
if (WAYLAND_SERVER_FOUND)
    add_executable(tst_wayland_clipboard
        tst_wayland_clipboard.cpp
    )
    target_link_libraries(tst_wayland_clipboard PRIVATE
        gxde-clipboard-wayland
        Qt6::Test
        PkgConfig::WAYLAND_SERVER
    )
    add_test(NAME tst_wayland_clipboard COMMAND tst_wayland_clipboard)
endif()
