// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Controls.Gxde
import QtQuick.Effects
import QtQuick.Layouts

Item {
    id: card

    required property int index
    required property var itemId
    required property int itemType        // 1: Text, 2: Image, 3: File
    required property string title
    required property string subTitle
    required property string text
    required property bool isHtml
    required property bool isLongText
    required property string timeText
    required property bool pinned
    required property bool itemEnabled
    required property string imageSource
    required property int imageWidth
    required property int imageHeight
    required property int fileCount
    required property var fileNames
    required property string fileDirectory
    required property var fileIconSources
    required property bool hasImageThumbnail

    property bool selected: false
    property bool expanded: false

    signal clicked()
    signal activated()
    signal pinToggled()
    signal removeRequested()

    readonly property bool hovered: cardHover.hovered || pinBtn.hovered || copyBtn.hovered || closeBtn.hovered || expandArea.containsMouse
    readonly property bool showActions: hovered || selected
    readonly property color cardSurface: GxdePalette.dark
        ? (hovered || selected ? "#32343a" : "#292b30")
        : (hovered || selected ? "#ffffff" : "#fcfcfd")
    readonly property color headerSurface: GxdePalette.dark
        ? (pinned ? Qt.rgba(44 / 255, 167 / 255, 248 / 255, 0.14) : Qt.rgba(1, 1, 1, 0.04))
        : (pinned ? Qt.rgba(44 / 255, 167 / 255, 248 / 255, 0.09) : Qt.rgba(0, 0, 0, 0.025))
    readonly property color borderNormal: GxdePalette.dark
        ? Qt.rgba(1, 1, 1, 0.09)
        : Qt.rgba(0, 0, 0, 0.08)
    readonly property color secondaryText: GxdePalette.dark
        ? Qt.rgba(1, 1, 1, 0.58)
        : Qt.rgba(0, 0, 0, 0.52)

    implicitHeight: cardContainer.implicitHeight

    HoverHandler {
        id: cardHover
    }

    Rectangle {
        id: cardContainer
        anchors.left: parent.left
        anchors.right: parent.right
        implicitHeight: contentColumn.implicitHeight
        radius: 8
        color: card.cardSurface
        border.width: 1
        border.color: card.selected
            ? GxdePalette.highlight
            : (card.pinned ? Qt.alpha(GxdePalette.accent, GxdePalette.dark ? 0.55 : 0.45) : card.borderNormal)
        clip: true

        Behavior on color { ColorAnimation { duration: 120 } }
        Behavior on border.color { ColorAnimation { duration: 120 } }

        // Inset accent pill on left edge for pinned entries (preserves crisp card corner radius)
        Rectangle {
            visible: card.pinned
            anchors.left: parent.left
            anchors.leftMargin: 2
            anchors.top: parent.top
            anchors.topMargin: 8
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 8
            width: 3
            radius: 1.5
            color: GxdePalette.accent
            z: 2
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            onClicked: card.clicked()
            onDoubleClicked: {
                if (card.itemEnabled) {
                    card.activated()
                }
            }
        }

        ColumnLayout {
            id: contentColumn
            anchors.left: parent.left
            anchors.right: parent.right
            spacing: 0

            // Card header bar
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                color: card.headerSurface

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: card.pinned ? 12 : 10
                    anchors.rightMargin: 6
                    spacing: 6

                    IconImage {
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                        source: card.itemType === 2
                            ? Qt.resolvedUrl("../icons/type-image.svg")
                            : (card.itemType === 3
                                ? Qt.resolvedUrl("../icons/type-file.svg")
                                : Qt.resolvedUrl("../icons/type-text.svg"))
                        color: card.pinned ? GxdePalette.accent : card.secondaryText
                    }

                    Label {
                        text: card.title
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: GxdePalette.text
                        elide: Text.ElideRight
                    }

                    // HTML badge
                    Rectangle {
                        visible: card.itemType === 1 && card.isHtml
                        radius: 4
                        color: Qt.alpha(GxdePalette.accent, GxdePalette.dark ? 0.22 : 0.12)
                        implicitWidth: htmlBadgeLabel.implicitWidth + 10
                        implicitHeight: 16

                        Label {
                            id: htmlBadgeLabel
                            anchors.centerIn: parent
                            text: "HTML"
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            color: GxdePalette.dark ? GxdePalette.highlight : "#0074cc"
                        }
                    }

                    // Pinned badge
                    Rectangle {
                        visible: card.pinned
                        radius: 4
                        color: Qt.alpha(GxdePalette.accent, GxdePalette.dark ? 0.24 : 0.14)
                        implicitWidth: pinnedBadgeLabel.implicitWidth + 10
                        implicitHeight: 16

                        Label {
                            id: pinnedBadgeLabel
                            anchors.centerIn: parent
                            text: qsTranslate("ClipboardCard", "Pinned")
                            font.pixelSize: 10
                            font.weight: Font.DemiBold
                            color: GxdePalette.dark ? GxdePalette.highlight : "#0074cc"
                        }
                    }

                    Item { Layout.fillWidth: true }

                    // Relative timestamp (visible when not hovered/selected)
                    RowLayout {
                        visible: !card.showActions
                        spacing: 4

                        IconImage {
                            visible: card.pinned
                            Layout.preferredWidth: 12
                            Layout.preferredHeight: 12
                            source: Qt.resolvedUrl("../icons/pin-filled.svg")
                            color: GxdePalette.accent
                        }

                        Label {
                            text: card.timeText
                            font.pixelSize: 11
                            color: card.secondaryText
                        }
                    }

                    // Action buttons (Pin, Copy, Delete) using authentic GXTK7 ToolButtons
                    RowLayout {
                        visible: card.showActions
                        spacing: 2

                        ToolButton {
                            id: pinBtn
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            padding: 0
                            display: AbstractButton.IconOnly
                            icon.source: card.pinned
                                ? Qt.resolvedUrl("../icons/pin-filled.svg")
                                : Qt.resolvedUrl("../icons/pin.svg")
                            icon.width: 14
                            icon.height: 14
                            icon.color: card.pinned
                                ? GxdePalette.accent
                                : GxdePalette.buttonTextColor(pinBtn, false)
                            ToolTip.visible: hovered
                            ToolTip.delay: 450
                            ToolTip.text: card.pinned
                                ? qsTranslate("ClipboardCard", "Unpin")
                                : qsTranslate("ClipboardCard", "Pin")
                            onClicked: card.pinToggled()
                        }

                        ToolButton {
                            id: copyBtn
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            padding: 0
                            enabled: card.itemEnabled
                            display: AbstractButton.IconOnly
                            icon.source: Qt.resolvedUrl("../icons/copy.svg")
                            icon.width: 14
                            icon.height: 14
                            ToolTip.visible: hovered
                            ToolTip.delay: 450
                            ToolTip.text: qsTranslate("ClipboardCard", "Copy")
                            onClicked: card.activated()
                        }

                        ToolButton {
                            id: closeBtn
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            padding: 0
                            display: AbstractButton.IconOnly
                            icon.source: Qt.resolvedUrl("../icons/close.svg")
                            icon.width: 13
                            icon.height: 13
                            ToolTip.visible: hovered
                            ToolTip.delay: 450
                            ToolTip.text: qsTranslate("ClipboardCard", "Delete")
                            onClicked: card.removeRequested()
                        }
                    }
                }

                // Subtle header bottom divider
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: GxdePalette.dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.04)
                }
            }

            // Card body
            Item {
                Layout.fillWidth: true
                Layout.leftMargin: card.pinned ? 13 : 11
                Layout.rightMargin: 11
                Layout.topMargin: 10
                Layout.bottomMargin: 6
                implicitHeight: bodyLoader.implicitHeight
                opacity: card.itemEnabled ? 1.0 : 0.55

                ColumnLayout {
                    id: bodyLoader
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 6

                    // TEXT CONTENT
                    Label {
                        visible: card.itemType === 1
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: card.text
                        font.pixelSize: 13
                        lineHeight: 1.38
                        color: GxdePalette.text
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: card.expanded ? 30 : 4
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                    }

                    // IMAGE CONTENT (or single local image file thumbnail)
                    Rectangle {
                        visible: (card.itemType === 2 || (card.itemType === 3 && card.fileCount === 1 && card.hasImageThumbnail))
                                 && card.imageSource !== ""
                        Layout.fillWidth: true
                        Layout.preferredHeight: 124
                        radius: 6
                        color: GxdePalette.dark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(0, 0, 0, 0.035)
                        border.width: 1
                        border.color: GxdePalette.frameBorder
                        clip: true

                        Image {
                            id: thumbImg
                            anchors.fill: parent
                            anchors.margins: 4
                            source: card.imageSource
                            fillMode: Image.PreserveAspectFit
                            asynchronous: true
                            smooth: true
                            mipmap: true
                            cache: false
                        }
                    }

                    // FILE CONTENT (non-image or multi-file)
                    RowLayout {
                        visible: card.itemType === 3 && !(card.fileCount === 1 && card.hasImageThumbnail)
                        Layout.fillWidth: true
                        spacing: 12

                        // Stacked file icon well
                        Item {
                            Layout.preferredWidth: card.fileCount > 1 ? 66 : 48
                            Layout.preferredHeight: 48

                            Repeater {
                                model: card.fileIconSources ? card.fileIconSources : []
                                delegate: Rectangle {
                                    required property int index
                                    required property string modelData
                                    x: index * 9
                                    y: index * 2
                                    width: 44
                                    height: 44
                                    radius: 6
                                    z: 3 - index
                                    color: GxdePalette.dark ? "#35373e" : "#ffffff"
                                    border.width: 1
                                    border.color: GxdePalette.frameBorder

                                    Image {
                                        anchors.fill: parent
                                        anchors.margins: 4
                                        source: modelData
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        smooth: true
                                        mipmap: true
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 3

                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: (card.fileNames && card.fileNames.length > 0) ? card.fileNames[0] : ""
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: GxdePalette.text
                                elide: Text.ElideMiddle
                            }

                            Label {
                                visible: card.fileDirectory !== ""
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: card.fileDirectory
                                font.pixelSize: 11
                                color: card.secondaryText
                                elide: Text.ElideMiddle
                            }

                            // Extra file names when expanded
                            ColumnLayout {
                                visible: card.expanded && card.fileCount > 1
                                Layout.fillWidth: true
                                Layout.topMargin: 2
                                spacing: 2

                                Repeater {
                                    model: (card.expanded && card.fileNames) ? card.fileNames.slice(1, 8) : []
                                    delegate: Label {
                                        required property string modelData
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: "• " + modelData
                                        font.pixelSize: 11
                                        color: card.secondaryText
                                        elide: Text.ElideMiddle
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Card footer bar (metadata + expand/collapse link)
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: card.pinned ? 13 : 11
                Layout.rightMargin: 11
                Layout.bottomMargin: 8
                spacing: 6

                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: card.subTitle
                    font.pixelSize: 11
                    color: card.itemEnabled ? card.secondaryText : GxdePalette.dialogWarningText
                    elide: Text.ElideMiddle
                }

                Item {
                    visible: (card.itemType === 1 && card.isLongText) || (card.itemType === 3 && card.fileCount > 1)
                    implicitWidth: expandLabel.implicitWidth + 4
                    implicitHeight: expandLabel.implicitHeight + 2

                    Label {
                        id: expandLabel
                        anchors.centerIn: parent
                        text: card.expanded
                            ? qsTranslate("ClipboardCard", "Collapse")
                            : qsTranslate("ClipboardCard", "Expand")
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: expandArea.containsMouse ? GxdePalette.flatHoverText : GxdePalette.flatText
                    }

                    MouseArea {
                        id: expandArea
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: card.expanded = !card.expanded
                    }
                }
            }
        }
    }
}
