# SPDX-FileCopyrightText: 2026 GXDE OS Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

add_executable(tst_clipboard
    tst_clipboard.cpp
)

target_link_libraries(tst_clipboard PRIVATE
    dde-clipboard-core
    Qt6::Test
)

set_source_files_properties(
    ../dde-clipboard/qml/Main.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/Main.qml"
)
set_source_files_properties(
    ../dde-clipboard/qml/ClipboardCard.qml
    PROPERTIES QT_RESOURCE_ALIAS "qml/ClipboardCard.qml"
)
foreach(icon_name
    pin.svg pin-filled.svg copy.svg close.svg search.svg drag-handle.svg
    type-text.svg type-image.svg type-file.svg clipboard-empty.svg)
    set_source_files_properties(
        "../dde-clipboard/icons/${icon_name}"
        PROPERTIES QT_RESOURCE_ALIAS "icons/${icon_name}"
    )
endforeach()

qt_add_qml_module(tst_clipboard
    URI GxdeClipboard
    VERSION 1.0
    RESOURCE_PREFIX "/qt/qml"
    QML_FILES
        ../dde-clipboard/qml/Main.qml
        ../dde-clipboard/qml/ClipboardCard.qml
    RESOURCES
        ../dde-clipboard/icons/pin.svg
        ../dde-clipboard/icons/pin-filled.svg
        ../dde-clipboard/icons/copy.svg
        ../dde-clipboard/icons/close.svg
        ../dde-clipboard/icons/search.svg
        ../dde-clipboard/icons/drag-handle.svg
        ../dde-clipboard/icons/type-text.svg
        ../dde-clipboard/icons/type-image.svg
        ../dde-clipboard/icons/type-file.svg
        ../dde-clipboard/icons/clipboard-empty.svg
)

add_test(NAME tst_clipboard COMMAND tst_clipboard)
