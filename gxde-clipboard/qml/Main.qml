// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Controls.Gxde
import QtQuick.Layouts
import QtQuick.Window

ApplicationWindow {
    id: root

    width: 328
    height: 700
    visible: false
    title: qsTranslate("MainWindow", "Clipboard")
    flags: Qt.FramelessWindowHint | Qt.Tool | Qt.WindowStaysOnTopHint
    color: "transparent"

    // Sync GXTK7 GxdeTheme with system preference or CLI override
    function applyThemeOverride() {
        const mode = clipboardController ? clipboardController.themeOverride : "auto"
        if (mode === "dark") {
            GxdeTheme.isDark = true
        } else if (mode === "light") {
            GxdeTheme.isDark = false
        } else {
            GxdeTheme.followSystem = true
        }
    }

    Component.onCompleted: applyThemeOverride()

    Connections {
        target: clipboardController
        function onThemeOverrideChanged() {
            root.applyThemeOverride()
        }
    }

    onVisibleChanged: {
        if (visible) {
            if (listView.count > 0 && listView.currentIndex < 0) {
                listView.currentIndex = 0
            }
            listView.forceActiveFocus()
        } else {
            searchField.text = ""
            clipboardFilterModel.typeFilter = 0
        }
    }

    Shortcut {
        sequences: [StandardKey.Find]
        onActivated: {
            searchField.forceActiveFocus()
            searchField.selectAll()
        }
    }

    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (searchField.text.length > 0) {
                searchField.text = ""
                listView.forceActiveFocus()
            } else if (clipboardFilterModel.typeFilter !== 0) {
                clipboardFilterModel.typeFilter = 0
            } else {
                clipboardController.Hide()
            }
        }
    }

    readonly property color drawerFill: {
        const base = GxdePalette.dark ? "#1e1f23" : "#f2f3f6"
        if (clipboardController && clipboardController.blurSupported) {
            return Qt.alpha(base, clipboardController.panelOpacity)
        }
        return base
    }

    Rectangle {
        id: drawerRoot
        anchors.fill: parent
        radius: clipboardController ? clipboardController.cornerRadius : 0
        color: root.drawerFill
        border.width: 1
        border.color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.12)
        clip: true

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Top title & clear header
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 54

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 16
                    anchors.rightMargin: 12
                    spacing: 8

                    Label {
                        text: qsTranslate("MainWindow", "Clipboard")
                        font.pixelSize: 18
                        font.weight: Font.Bold
                        color: GxdePalette.text
                    }

                    // Item count pill
                    Rectangle {
                        visible: clipboardModel.count > 0
                        radius: 9
                        color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.07)
                        implicitWidth: Math.max(22, countPillLabel.implicitWidth + 12)
                        implicitHeight: 19

                        Label {
                            id: countPillLabel
                            anchors.centerIn: parent
                            text: clipboardModel.count
                            font.pixelSize: 11
                            font.weight: Font.DemiBold
                            color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.72) : Qt.rgba(0, 0, 0, 0.62)
                        }
                    }

                    Item { Layout.fillWidth: true }

                    Button {
                        id: clearAllButton
                        visible: clipboardModel.count > 0
                        text: qsTranslate("MainWindow", "Clear all")
                        flat: true
                        font.pixelSize: 12
                        font.weight: Font.Medium
                        padding: 6
                        ToolTip.visible: hovered && clipboardModel.pinnedCount > 0 && clipboardModel.unpinnedCount > 0
                        ToolTip.delay: 450
                        ToolTip.text: qsTranslate("MainWindow", "Clears unpinned items while keeping pinned items")
                        onClicked: clipboardModel.clearAction()
                    }
                }
            }

            // Search box (authentic GXTK7 TextField)
            Item {
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: 8
                implicitHeight: 32

                TextField {
                    id: searchField
                    anchors.fill: parent
                    placeholderText: qsTranslate("MainWindow", "Search clipboard...")
                    font.pixelSize: 12
                    leftPadding: 30
                    rightPadding: text.length > 0 ? 28 : 8
                    onTextChanged: clipboardFilterModel.searchText = text

                    Keys.onDownPressed: {
                        if (listView.count > 0) {
                            listView.currentIndex = 0
                            listView.forceActiveFocus()
                        }
                    }
                    Keys.onReturnPressed: {
                        if (listView.count > 0) {
                            clipboardFilterModel.activateRow(Math.max(0, listView.currentIndex))
                        }
                    }
                    Keys.onEnterPressed: {
                        if (listView.count > 0) {
                            clipboardFilterModel.activateRow(Math.max(0, listView.currentIndex))
                        }
                    }

                    IconImage {
                        anchors.left: parent.left
                        anchors.leftMargin: 9
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14
                        height: 14
                        source: Qt.resolvedUrl("../icons/search.svg")
                        color: GxdePalette.textDisabled
                    }

                    ToolButton {
                        visible: searchField.text.length > 0
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        width: 22
                        height: 22
                        padding: 0
                        display: AbstractButton.IconOnly
                        icon.source: Qt.resolvedUrl("../icons/close.svg")
                        icon.width: 12
                        icon.height: 12
                        onClicked: {
                            searchField.text = ""
                            searchField.forceActiveFocus()
                        }
                    }
                }
            }

            // Compact type filter bar
            RowLayout {
                visible: clipboardModel.count > 0
                Layout.fillWidth: true
                Layout.leftMargin: 12
                Layout.rightMargin: 12
                Layout.bottomMargin: 10
                spacing: 4

                Repeater {
                    model: [
                        { filter: 0, label: qsTranslate("MainWindow", "All") },
                        { filter: 1, label: qsTranslate("ItemData", "Text") },
                        { filter: 2, label: qsTranslate("ItemData", "Picture") },
                        { filter: 3, label: qsTranslate("ItemData", "File") }
                    ]

                    delegate: ToolButton {
                        required property var modelData
                        readonly property bool isCurrent: clipboardFilterModel.typeFilter === modelData.filter

                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 26
                        padding: 0
                        checkable: true
                        checked: isCurrent
                        text: modelData.label
                        font.pixelSize: 12
                        font.weight: isCurrent ? Font.DemiBold : Font.Normal
                        onClicked: {
                            clipboardFilterModel.typeFilter = modelData.filter
                            if (listView.count > 0) {
                                listView.currentIndex = 0
                            }
                        }

                        contentItem: Label {
                            text: parent.text
                            font: parent.font
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: parent.isCurrent
                                ? GxdePalette.highlightedText
                                : (parent.hovered ? GxdePalette.text : (GxdePalette.dark ? "#c4c7ce" : "#4a4e57"))
                        }

                        background: Rectangle {
                            radius: 6
                            color: parent.isCurrent
                                ? GxdePalette.accent
                                : (parent.hovered
                                    ? GxdePalette.settingsTileHover
                                    : (GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04)))
                            Behavior on color { ColorAnimation { duration: 120 } }
                        }
                    }
                }
            }

            // Subtle divider between header controls and scrollable history
            Rectangle {
                Layout.fillWidth: true
                height: 1
                color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.06)
            }

            // Main clipboard list area
            Item {
                id: listContainer
                Layout.fillWidth: true
                Layout.fillHeight: true

                property int dragSourceIndex: -1
                property int dragTargetIndex: -1
                property real dropIndicatorY: -9999
                property int autoScrollDir: 0

                function updateReorderFromWindowY(winY) {
                    if (dragSourceIndex < 0 || listView.count <= 1) {
                        return
                    }
                    const pt = listView.mapFromItem(null, listView.width / 2, winY)
                    const localY = pt.y
                    if (localY < 32) {
                        autoScrollDir = -1
                    } else if (localY > listView.height - 32) {
                        autoScrollDir = 1
                    } else {
                        autoScrollDir = 0
                    }

                    const contentPosY = Math.max(0, Math.min(listView.contentHeight, localY + listView.contentY))
                    let hitIdx = listView.indexAt(listView.width / 2, contentPosY)
                    if (hitIdx < 0) {
                        hitIdx = (contentPosY <= listView.topMargin + 8) ? 0 : (listView.count - 1)
                    }

                    const item = listView.itemAtIndex(hitIdx)
                    if (!item) {
                        dragTargetIndex = hitIdx
                        return
                    }

                    const midY = item.y + item.height / 2
                    const insertAfter = contentPosY > midY
                    let target = hitIdx
                    if (insertAfter && dragSourceIndex > hitIdx) {
                        target = Math.min(listView.count - 1, hitIdx + 1)
                    } else if (!insertAfter && dragSourceIndex < hitIdx) {
                        target = Math.max(0, hitIdx - 1)
                    } else {
                        target = hitIdx
                    }
                    dragTargetIndex = Math.max(0, Math.min(listView.count - 1, target))
                    dropIndicatorY = insertAfter ? (item.y + item.height + 2) : (item.y - 6)
                }

                function finishReorder() {
                    if (dragSourceIndex >= 0 && dragTargetIndex >= 0 && dragSourceIndex !== dragTargetIndex) {
                        clipboardFilterModel.moveRow(dragSourceIndex, dragTargetIndex)
                        listView.currentIndex = dragTargetIndex
                    }
                    cancelReorder()
                }

                function cancelReorder() {
                    dragSourceIndex = -1
                    dragTargetIndex = -1
                    dropIndicatorY = -9999
                    autoScrollDir = 0
                }

                Timer {
                    interval: 16
                    repeat: true
                    running: listContainer.dragSourceIndex >= 0 && listContainer.autoScrollDir !== 0
                    onTriggered: {
                        const maxY = Math.max(0, listView.contentHeight - listView.height)
                        listView.contentY = Math.max(0, Math.min(maxY, listView.contentY + listContainer.autoScrollDir * 8))
                    }
                }

                ListView {
                    id: listView
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    topMargin: 10
                    bottomMargin: 12
                    spacing: 8
                    clip: true
                    focus: true
                    interactive: listContainer.dragSourceIndex < 0
                    model: clipboardFilterModel
                    currentIndex: count > 0 ? 0 : -1
                    boundsBehavior: Flickable.StopAtBounds
                    highlightMoveDuration: 120
                    onCountChanged: Qt.callLater(listView.forceLayout)

                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    // Live accent insertion indicator line during drag-to-reorder
                    Item {
                        parent: listView.contentItem
                        visible: listContainer.dragSourceIndex >= 0
                                 && listContainer.dragTargetIndex >= 0
                                 && listContainer.dragTargetIndex !== listContainer.dragSourceIndex
                                 && listContainer.dropIndicatorY > -100
                        x: 0
                        y: listContainer.dropIndicatorY
                        width: listView.width
                        height: 6
                        z: 100

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: 3
                            anchors.rightMargin: 3
                            height: 3
                            radius: 1.5
                            color: GxdePalette.accent
                        }

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            width: 8
                            height: 8
                            radius: 4
                            color: GxdePalette.accent
                        }

                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            width: 8
                            height: 8
                            radius: 4
                            color: GxdePalette.accent
                        }
                    }

                    add: Transition {
                        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140 }
                    }
                    remove: Transition {
                        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: 120 }
                    }

                    Keys.onUpPressed: {
                        if (count > 0) {
                            currentIndex = Math.max(0, currentIndex - 1)
                            positionViewAtIndex(currentIndex, ListView.Contain)
                        }
                    }
                    Keys.onDownPressed: {
                        if (count > 0) {
                            currentIndex = Math.min(count - 1, currentIndex + 1)
                            positionViewAtIndex(currentIndex, ListView.Contain)
                        }
                    }
                    Keys.onReturnPressed: {
                        if (currentIndex >= 0 && currentIndex < count) {
                            clipboardFilterModel.activateRow(currentIndex)
                        }
                    }
                    Keys.onEnterPressed: {
                        if (currentIndex >= 0 && currentIndex < count) {
                            clipboardFilterModel.activateRow(currentIndex)
                        }
                    }
                    Keys.onDeletePressed: {
                        if (currentIndex >= 0 && currentIndex < count) {
                            clipboardFilterModel.removeRow(currentIndex)
                        }
                    }
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_P && currentIndex >= 0 && currentIndex < count) {
                            clipboardFilterModel.togglePinRow(currentIndex)
                            event.accepted = true
                        }
                    }

                    delegate: ClipboardCard {
                        width: listView.width
                        selected: listView.currentIndex === index
                        isBeingDragged: listContainer.dragSourceIndex === index
                        drawerWidth: drawerRoot.width
                        drawerHeight: drawerRoot.height
                        onClicked: {
                            listView.currentIndex = index
                            listView.forceActiveFocus()
                        }
                        onActivated: clipboardFilterModel.activateRow(index)
                        onPinToggled: clipboardFilterModel.togglePinRow(index)
                        onRemoveRequested: clipboardFilterModel.removeRow(index)
                        onDragStarted: itemIndex => {
                            listContainer.dragSourceIndex = itemIndex
                            listContainer.dragTargetIndex = itemIndex
                            listView.currentIndex = itemIndex
                        }
                        onDragMoved: windowY => listContainer.updateReorderFromWindowY(windowY)
                        onDragFinished: listContainer.finishReorder()
                        onDragCanceled: listContainer.cancelReorder()
                        onExternalDragRequested: dragItemId => clipboardController.startExternalDragById(dragItemId)
                    }
                }

                // Empty state: no history yet
                ColumnLayout {
                    visible: clipboardModel.count === 0
                    anchors.centerIn: parent
                    width: parent.width - 48
                    spacing: 10

                    IconImage {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 48
                        Layout.preferredHeight: 48
                        source: Qt.resolvedUrl("../icons/clipboard-empty.svg")
                        color: GxdePalette.textDisabled
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTranslate("MainWindow", "No clipboard history")
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        color: GxdePalette.text
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: qsTranslate("MainWindow", "Copied text, images, and files will appear here.")
                        font.pixelSize: 12
                        color: GxdePalette.textDisabled
                    }
                }

                // Empty state: search/filter yielded no matches
                ColumnLayout {
                    visible: clipboardModel.count > 0 && clipboardFilterModel.count === 0
                    anchors.centerIn: parent
                    width: parent.width - 48
                    spacing: 10

                    IconImage {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredWidth: 36
                        Layout.preferredHeight: 36
                        source: Qt.resolvedUrl("../icons/search.svg")
                        color: GxdePalette.textDisabled
                    }

                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: qsTranslate("MainWindow", "No matching items")
                        font.pixelSize: 14
                        font.weight: Font.DemiBold
                        color: GxdePalette.text
                    }

                    Button {
                        Layout.alignment: Qt.AlignHCenter
                        text: qsTranslate("MainWindow", "Reset filter")
                        onClicked: {
                            searchField.text = ""
                            clipboardFilterModel.typeFilter = 0
                        }
                    }
                }
            }

            // Subtle interaction hint footer
            Rectangle {
                visible: clipboardModel.count > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(0, 0, 0, 0.025)

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: 1
                    color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
                }

                Label {
                    anchors.centerIn: parent
                    width: parent.width - 20
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    text: qsTranslate("MainWindow", "Double-click to copy · Drag to reorder or drop out")
                    font.pixelSize: 11
                    color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.48) : Qt.rgba(0, 0, 0, 0.45)
                }
            }
        }
    }
}
