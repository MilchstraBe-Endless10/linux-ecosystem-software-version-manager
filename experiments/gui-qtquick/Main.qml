import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Layouts
import "."

ApplicationWindow {
    id: root
    width: 1672
    height: 941
    minimumWidth: 900
    minimumHeight: 640
    // The C++ entry point sets the requested size before mapping this window.
    visible: false
    title: "Linux 全生态软件版本管理中心 · Qt Quick PoC"
    color: "#eaf0ff"

    property bool compactNav: width < 1320
    property bool compactOrbit: width < 1320
    property bool ultraCompactDetail: height < 680
    property bool approvedArtworkMode: appReferencePreview
    property bool reducedMotion: appReducedMotion
    property bool backdropBlurEnabled: appBackdropBlurEnabled
    property bool compareMode: appCompareMode
    property bool stressEnabled: appStressMode
    property bool stressScrollEnabled: appStressScroll
    property bool stressScrollRunning: stressScrollAnimation.running
    property int selectedIndex: 0
    property int tableSelectionIndex: -1
    property int selectedInstanceIndex: 0
    property var selectedRecord: ({})
    property bool sceneRunning: visible
                               && visibility !== Window.Minimized
                               && Qt.application.state === Qt.ApplicationActive
                               && !reducedMotion
                               && !approvedArtworkMode

    readonly property color ink: "#17265f"
    readonly property color mutedInk: "#65749b"
    readonly property color indigo: "#5852ef"
    readonly property color violet: "#8c5bff"
    readonly property color cyan: "#72ddf8"
    readonly property color mint: "#16b77e"
    readonly property color line: "#cad5f1"
    readonly property int navWidth: compactNav ? 76 : 260
    readonly property int tableHeight: height < 800 ? 220 : 286
    readonly property real statsRight: navWidth + 28 + 4 * 116

    Shortcut {
        sequence: "Escape"
        enabled: root.approvedArtworkMode
        onActivated: root.approvedArtworkMode = false
    }
    function setSelected(index) {
        if (index < 0 || index >= softwareModel.visibleCount)
            return
        selectedIndex = index
        selectedRecord = softwareModel.recordAt(index)
        selectedInstanceIndex = 0
    }

    Connections {
        target: softwareModel
        function onInventoryChanged() {
            root.selectedIndex = 0
            root.selectedRecord = softwareModel.recordAt(0)
            root.selectedInstanceIndex = 0
            root.tableSelectionIndex = -1
        }
    }

    Component.onCompleted: {
        if (softwareModel.recordCount > 0)
            setSelected(0)
    }

    Rectangle {
        anchors.fill: parent
        color: "#dfeaff"
    }

    Image {
        id: city
        visible: !root.approvedArtworkMode
        anchors.fill: parent
        source: Qt.resolvedUrl("assets-generated/gui-poc-008/background/floating-city-clear-1672x941-v1.png")
        fillMode: Image.PreserveAspectCrop
        smooth: true
        asynchronous: true
        opacity: 0.98
        x: root.sceneRunning ? drift : 0
        property real drift: -8
        SequentialAnimation on drift {
            running: root.sceneRunning
            loops: Animation.Infinite
            NumberAnimation { from: -8; to: 8; duration: 12000; easing.type: Easing.InOutSine }
            NumberAnimation { from: 8; to: -8; duration: 12000; easing.type: Easing.InOutSine }
        }
    }

    Rectangle {
        anchors.fill: city
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#12f7f9ff" }
            GradientStop { position: 0.55; color: "#16eef4ff" }
            GradientStop { position: 1.0; color: "#20ebf2ff" }
        }
    }

    Item {
        id: approvedReferencePreview
        anchors.fill: parent
        z: 1000
        visible: root.approvedArtworkMode

        Image {
            anchors.fill: parent
            // The approved reference is flattened; this is an exact visual preview, not interactive UI.
            source: Qt.resolvedUrl("../../Linux全生态版本管理中心_定稿视觉素材库_V3.0/00_reference/approved_reference_1672x941.png")
            fillMode: Image.PreserveAspectFit
            smooth: false
            asynchronous: false
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.AllButtons
            hoverEnabled: true
            preventStealing: true
            onPressed: mouse.accepted = true
            onClicked: root.approvedArtworkMode = false
            onWheel: wheel.accepted = true
            Accessible.name: "退出批准视觉预览"
            Accessible.description: "单击画面或按 Escape 返回交互样机"
        }
    }

    Image {
        id: heroine
        z: 2
        source: Qt.resolvedUrl("assets-generated/gui-poc-014/heroine-cutout-v3-extended.png")
        width: Math.min(root.height < 800 ? root.height * 0.92 : root.height * 1.02,
                        Math.max(360, (detailPanel.x - root.navWidth) * 1.05))
        height: width * 941 / 1671
        x: root.navWidth + (detailPanel.x - root.navWidth) * 0.79 - width * 0.58
        y: root.height * 0.11 + bob
        visible: !root.approvedArtworkMode && root.height >= 680
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: true
        opacity: 1.0
        property real bob: 0
        SequentialAnimation on bob {
            running: root.sceneRunning
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: -4; duration: 5200; easing.type: Easing.InOutSine }
            NumberAnimation { from: -4; to: 4; duration: 10400; easing.type: Easing.InOutSine }
            NumberAnimation { from: 4; to: 0; duration: 5200; easing.type: Easing.InOutSine }
        }
    }

    LightMotes {
        x: root.navWidth
        width: root.width - root.navWidth
        height: root.height
        z: 2
        visible: !root.approvedArtworkMode
        running: root.sceneRunning
        density: 11
    }

    Image {
        id: whiteCat
        source: Qt.resolvedUrl("assets-generated/gui-poc-014/white-cat-cutout-v1.png")
        sourceSize: Qt.size(width * 2, height * 2)
        width: root.width < 1000 ? 104 : root.width < 1320 ? 120 : 144
        height: width * 1086 / 1448
        x: root.navWidth + (root.width < 1320 ? 112 : 20)
        y: softwareTable.y - height - (root.width < 1000 ? 22 : 6)
        z: 6.5
        visible: !root.approvedArtworkMode && root.height >= 680
        fillMode: Image.PreserveAspectFit
        smooth: true
        asynchronous: true
    }

    Repeater {
        visible: !root.approvedArtworkMode
        model: 18
        delegate: Item {
            required property int index
            width: 14
            height: 18
            x: root.navWidth + 30 + ((index * 137) % Math.max(160, root.width - root.navWidth - 70))
            y: -20 - (index % 5) * 34
            z: 2
            Rectangle {
                anchors.centerIn: parent
                width: index % 3 === 0 ? 10 : 7
                height: index % 4 === 0 ? 14 : 10
                radius: 8
                rotation: index * 31
                color: index % 2 === 0 ? "#f7b7e7" : "#ffe9f4"
                opacity: 0.68
            }
            NumberAnimation on y {
                running: root.sceneRunning
                loops: Animation.Infinite
                from: -24 - (index % 5) * 34
                to: root.height + 30
                duration: 9000 + (index % 7) * 1100
                easing.type: Easing.Linear
            }
            NumberAnimation on x {
                running: root.sceneRunning
                loops: Animation.Infinite
                from: root.navWidth + 30 + ((index * 137) % Math.max(160, root.width - root.navWidth - 70))
                to: root.navWidth + 54 + ((index * 137) % Math.max(160, root.width - root.navWidth - 70))
                duration: 7000 + (index % 4) * 900
                easing.type: Easing.InOutSine
            }
        }
    }

    Rectangle {
        id: sidebar
        x: 0
        y: 0
        z: 8
        width: root.navWidth
        height: root.height
        color: "#d8f5fbfc"
        border.color: "#aabfe5"
        border.width: 1
        Behavior on width { NumberAnimation { duration: root.reducedMotion ? 0 : 220; easing.type: Easing.OutCubic } }

        Column {
            anchors.fill: parent
            anchors.margins: root.compactNav ? 8 : 16
            spacing: 5

            Row {
                width: parent.width
                height: 69
                spacing: 0
                Item { visible: !root.compactNav; width: root.compactNav ? 0 : 10; height: 1 }
                Image {
                    width: 46; height: 46
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: root.compactNav ? 0 : -4
                    source: Qt.resolvedUrl("assets-generated/gui-poc-006/nav/brand_mark.png")
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }
                Item { visible: !root.compactNav; width: root.compactNav ? 0 : 16; height: 1 }
                Column {
                    visible: !root.compactNav
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: "Linux 全生态"; color: root.ink; font.pixelSize: 17; font.bold: true }
                    Text { text: "软件版本管理中心"; color: root.ink; font.pixelSize: 14; font.bold: true }
                }
            }

            Rectangle { width: parent.width; height: 1; color: "#9eafd2"; opacity: 0.5 }
            Item { width: 1; height: 7 }

            Repeater {
                model: [
                    { label: "工作台", icon: "⌂", count: "" },
                    { label: "软件清单", iconFile: "nav_icon_software_list.png", count: softwareModel.recordCount.toString() },
                    { label: "AI Agent / CLI", iconFile: "nav_icon_agent.png", count: "" },
                    { label: "更新任务", iconFile: "nav_icon_tasks.png", count: "" },
                    { label: "来源与适配器", iconFile: "nav_icon_sources.png", count: "" },
                    { spacer: true },
                    { label: "系统洞察", iconFile: "nav_icon_insights.png", count: "" },
                    { label: "故障恢复", iconFile: "nav_icon_recovery.png", count: "" },
                    { label: "设置与偏好", iconFile: "nav_icon_settings.png", count: "" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: modelData.spacer ? 41 : (root.height < 800 ? 44 : (index === 0 ? 57 : 48))
                    radius: 16
                    color: "transparent"
                    border.color: "transparent"
                    Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 200 } }
                    Rectangle {
                        x: index === 0 && !root.compactNav ? 11 : 0
                        width: parent.width - (index === 0 && !root.compactNav ? 5 : 0)
                        anchors.verticalCenter: parent.verticalCenter
                        height: parent.height
                        radius: 15
                        visible: index === 0
                        border.color: "#b3c3ff"
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#8450f5" }
                            GradientStop { position: 0.62; color: "#5967f7" }
                            GradientStop { position: 1; color: "#55d9fa" }
                        }
                    }
                    Row {
                        id: navContents
                        visible: !modelData.spacer
                        anchors.fill: parent
                        anchors.leftMargin: root.compactNav ? 0 : 29
                        anchors.rightMargin: 10
                        spacing: root.compactNav ? 12 : 18
                        Item {
                            width: root.compactNav ? parent.width : 30
                            height: 30
                            anchors.verticalCenter: parent.verticalCenter
                            Image {
                                anchors.centerIn: parent
                                width: 24; height: 24
                                source: modelData.iconFile ? Qt.resolvedUrl("assets-generated/gui-poc-006/nav/" + modelData.iconFile) : ""
                                visible: !!modelData.iconFile
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                            }
                            Text {
                                anchors.fill: parent
                                visible: !modelData.iconFile
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                text: modelData.icon || ""
                                color: index === 0 ? "white" : root.ink
                                font.pixelSize: 23
                            }
                        }
                        Text {
                            visible: !root.compactNav
                            anchors.verticalCenter: parent.verticalCenter
                            width: modelData.count !== ""
                                   ? Math.max(70, navContents.width - 30 - navContents.spacing * 2 - navCount.implicitWidth)
                                   : Math.max(80, navContents.width - 30 - navContents.spacing)
                            text: modelData.label
                            color: index === 0 ? "white" : root.ink
                            font.pixelSize: 14
                            elide: Text.ElideRight
                        }
                        Text { id: navCount; visible: !root.compactNav && modelData.count !== ""; anchors.verticalCenter: parent.verticalCenter; text: modelData.count; color: root.mutedInk; font.pixelSize: 12 }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: !modelData.spacer
                        onClicked: root.setSelected(Math.min(index > 5 ? index - 1 : index, softwareModel.recordCount - 1))
                    }
                }
            }

        }

        Rectangle {
            id: systemHealthCard
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: root.compactNav ? 8 : 16
            anchors.rightMargin: root.compactNav ? 8 : 16
            anchors.bottomMargin: root.compactNav ? 10 : 20
            height: root.compactNav ? 86 : 148
            radius: 19
            color: "#dff3f8ff"
            border.color: root.line

            Column {
                anchors.fill: parent
                anchors.margins: root.compactNav ? 8 : 14
                spacing: 7
                Row {
                    width: parent.width
                    Text { text: "◉"; color: root.indigo; font.pixelSize: 14 }
                    Text { visible: !root.compactNav; text: "本机只读扫描"; color: root.ink; font.pixelSize: 13; font.bold: true; leftPadding: 5 }
                }
                Text { visible: !root.compactNav; text: softwareModel.scanStatus; color: root.mutedInk; font.pixelSize: 11; wrapMode: Text.Wrap; width: parent.width }
                Text { visible: !root.compactNav; text: "pacman %1 · 桌面入口 %2 · 错误 %3".arg(softwareModel.packageCount).arg(softwareModel.desktopEntryCount).arg(softwareModel.sourceErrorCount); color: root.mutedInk; font.pixelSize: 10; wrapMode: Text.Wrap; width: parent.width }
                Row {
                    visible: !root.compactNav && !root.approvedArtworkMode
                    spacing: 6
                    CheckBox { id: motionToggle; checked: root.reducedMotion; text: "减少动态"; font.pixelSize: 11; onToggled: root.reducedMotion = checked }
                }
            }
        }
    }

    Row {
        id: topBar
        x: root.navWidth + 18
        y: 7
        z: 7
        width: root.width - root.navWidth - 36
        height: 58
        spacing: 12
        readonly property real searchWidth: Math.min(500, width * (root.width < 1100 ? 0.34 : 0.36))
        readonly property real statsWidth: Math.min(root.width < 1100 ? 200 : 480, width * (root.width < 1100 ? 0.25 : 0.35))
        readonly property real controlsWidth: 78

        Rectangle {
            width: parent.searchWidth
            height: parent.height
            radius: 18
            color: "#e7f9fbfb"
            border.color: "#a9bee5"
            enabled: !root.approvedArtworkMode
            opacity: root.approvedArtworkMode ? 0 : 1
            Row {
                anchors.fill: parent
                anchors.leftMargin: 15
                spacing: 10
                Text { text: "⌕"; anchors.verticalCenter: parent.verticalCenter; color: root.mutedInk; font.pixelSize: 26 }
                TextField {
                    width: parent.width - 65
                    anchors.verticalCenter: parent.verticalCenter
                    enabled: !root.approvedArtworkMode
                    placeholderText: "搜索软件、包名、命令、描述…"
                    color: root.ink
                    placeholderTextColor: root.mutedInk
                    background: Item {}
                    font.pixelSize: 13
                }
            }
        }

        Item {
            width: Math.max(0, parent.width - parent.searchWidth - parent.statsWidth - parent.controlsWidth - parent.spacing * 3)
            height: 1
        }

        Rectangle {
            width: parent.statsWidth
            height: parent.height
            radius: 18
            color: "#dcf9fbff"
            border.color: "#afc3e7"
            Row {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 0
                Repeater {
                    model: root.width < 1100
                           ? [
                               { icon: "▣", title: "软件条目", value: softwareModel.recordCount.toString(), color: "#5852ef" },
                               { icon: "!", title: "更新状态", value: softwareModel.stressTest ? "压力测试" : "未检查", color: "#f19130" }
                           ]
                           : [
                               { icon: "▣", title: "软件条目", value: softwareModel.recordCount.toString(), color: "#5852ef" },
                               { icon: "◉", title: "pacman 包", value: softwareModel.packageCount.toString(), color: "#3684d8" },
                               { icon: "▤", title: "桌面入口", value: softwareModel.desktopEntryCount.toString(), color: "#8c5bff" },
                               { icon: "!", title: "更新状态", value: softwareModel.stressTest ? "压力测试" : "未检查", color: "#f19130" }
                           ]
                    delegate: Row {
                        required property var modelData
                        width: parent.width / (root.width < 1100 ? 2 : 4)
                        height: parent.height
                        spacing: 7
                        Text { text: modelData.icon; anchors.verticalCenter: parent.verticalCenter; color: modelData.color; font.pixelSize: 19 }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                    Text { text: modelData.title; color: root.mutedInk; font.pixelSize: 12 }
                    Text { text: modelData.value; color: modelData.color; font.pixelSize: 15; font.bold: true }
                        }
                        Rectangle { visible: index < (root.width < 1100 ? 1 : 3); x: parent.width - 1; y: 6; width: 1; height: parent.height - 12; color: root.line }
                    }
                }
            }
        }

        Row {
            width: parent.controlsWidth
            height: parent.height
            spacing: 8
            Button {
                id: artworkModeToggle
                width: 30; height: 30
                anchors.verticalCenter: parent.verticalCenter
                text: root.approvedArtworkMode ? "›" : "‹"
                font.pixelSize: 24
                font.bold: true
                hoverEnabled: true
                focusPolicy: Qt.StrongFocus
                onClicked: root.approvedArtworkMode = !root.approvedArtworkMode
                Accessible.name: root.approvedArtworkMode ? "切换到交互样机" : "返回批准视觉预览"
                ToolTip.visible: hovered || activeFocus
                ToolTip.text: root.approvedArtworkMode ? "切换到交互样机" : "返回批准视觉预览"
                background: Rectangle {
                    radius: 12
                    color: artworkModeToggle.hovered || artworkModeToggle.activeFocus ? "#f5fbff" : "#e7f4ff"
                    border.color: artworkModeToggle.activeFocus ? root.indigo : "#bbcff2"
                    border.width: artworkModeToggle.activeFocus ? 2 : 1
                }
                contentItem: Text {
                    text: artworkModeToggle.text
                    color: root.indigo
                    font: artworkModeToggle.font
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            Rectangle {
                width: 40; height: 40; radius: 20
                anchors.verticalCenter: parent.verticalCenter
                gradient: Gradient {
                    GradientStop { position: 0; color: root.indigo }
                    GradientStop { position: 1; color: root.violet }
                }
                Text { anchors.centerIn: parent; text: "⌂"; color: "white"; font.pixelSize: 21; font.bold: true }
            }
        }
    }

    Text {
        visible: !root.approvedArtworkMode
        x: root.navWidth + 28
        y: 84
        z: 4
        text: "版本中枢"
        color: root.ink
        font.pixelSize: root.height < 800 ? 36 : 43
        font.bold: true
    }
    Text {
        visible: !root.approvedArtworkMode
        x: root.navWidth + 30
        y: 138
        z: 4
        text: root.stressEnabled ? "显式压力测试 · 合成数据不代表已安装软件" : "本机只读清单 · 更新状态未经检查"
        color: root.ink
        font.pixelSize: 14
    }

    Row {
        visible: !root.approvedArtworkMode
        x: root.navWidth + 28
        y: 177
        z: 4
        spacing: 0
        Repeater {
            model: root.width < 1000
                   ? [
                       { value: softwareModel.recordCount.toString(), label: root.stressEnabled ? "压力测试行" : "本机软件条目" },
                       { value: softwareModel.packageCount.toString(), label: "pacman 已安装包" }
                   ]
                   : [
                       { value: softwareModel.recordCount.toString(), label: root.stressEnabled ? "压力测试行" : "本机软件条目" },
                       { value: softwareModel.packageCount.toString(), label: "pacman 已安装包" },
                       { value: softwareModel.desktopEntryCount.toString(), label: "桌面入口" },
                       { value: softwareModel.buildTimeMs.toString() + " ms", label: "扫描耗时" }
                   ]
            delegate: Row {
                required property var modelData
                width: 116
                height: 52
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: modelData.value; color: root.ink; font.pixelSize: 21; font.bold: true }
                    Text { text: modelData.label; color: root.mutedInk; font.pixelSize: 12 }
                }
                Rectangle { x: parent.width - 1; y: 4; width: 1; height: 40; color: root.line }
            }
        }
    }

    Item {
        id: orbitalStage
        visible: !root.approvedArtworkMode
        x: root.navWidth + 24
        y: 245
        z: 3
        width: Math.max(340, root.width - root.navWidth - detailPanel.width - 76)
        height: root.height - root.tableHeight - y - 23

        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width * 0.68, 720)
            height: Math.min(parent.height * 0.78, 340)
            radius: height / 2
            color: "transparent"
            border.color: "#78a8eaf3"
            border.width: 2
            rotation: -13
            opacity: 0.75
        }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width * 0.55, 590)
            height: Math.min(parent.height * 0.55, 230)
            radius: height / 2
            color: "transparent"
            border.color: "#7dafa2ff"
            border.width: 1
            rotation: 12
            opacity: 0.7
        }

        Repeater {
            model: [
                { label: "AI Agent / CLI", sub: "未接入", iconFile: "node_agent_icon.png", color: "#3b9be8", active: false },
                { label: "pacman", sub: softwareModel.stressTest ? "压力测试数据" : softwareModel.packageCount + " 个本机包", iconFile: "node_pacman_icon.png", color: "#3089ff", active: !softwareModel.stressTest },
                { label: "Flatpak", sub: "未接入", iconFile: "node_flatpak_icon.png", color: "#bf83ff", active: false },
                { label: "npm / pnpm / Bun", sub: "未接入", iconFile: "node_npm_icon.png", color: "#f06b74", active: false },
                { label: "uv / pipx", sub: "未接入", iconFile: "node_python_icon.png", color: "#e4bd43", active: false },
                { label: "mise", sub: "未接入", iconFile: "node_mise_icon.png", color: "#8c5bff", active: false },
                { label: "系统工具", sub: "未接入", iconFile: "node_gear_icon.png", color: "#4c95f4", active: false }
            ]
            delegate: Item {
                required property var modelData
                required property int index
                width: root.compactOrbit ? 146 : 202
                height: root.compactOrbit ? 56 : 68
                visible: true
                readonly property var wideX: [0.91, 0.42, 0.25, 0.36, 0.69, 0.95, 0.94]
                readonly property var wideY: [0.02, 0.31, 0.54, 0.78, 0.96, 0.28, 0.54]
                readonly property var compactX: [0.02, 0.90, 0.02, 0.90, 0.02, 0.90, 0.02]
                readonly property var compactY: [0.0, 0.0, 0.33, 0.33, 0.66, 0.66, 1.0]
                readonly property real xFactor: root.compactOrbit ? compactX[index] : wideX[index]
                readonly property real yFactor: root.compactOrbit ? compactY[index] : wideY[index]
                readonly property real baseY: Math.max(0, (orbitalStage.height - height) * yFactor)
                x: Math.max(0, (orbitalStage.width - width) * xFactor)
                y: baseY
                Rectangle {
                    x: -11; y: -7; width: 80; height: 80; radius: 40
                    color: modelData.color
                    opacity: modelData.active ? 0.09 : 0.035
                    scale: halo.scale
                }
                Rectangle {
                    id: halo
                    x: 0; y: 4; width: 58; height: 58; radius: 29
                    color: modelData.color
                    opacity: modelData.active ? 0.13 : 0.06
                    scale: 1.45
                    SequentialAnimation on scale {
                        running: root.sceneRunning && modelData.active
                        loops: Animation.Infinite
                        NumberAnimation { to: 1.6; duration: 2300; easing.type: Easing.InOutSine }
                        NumberAnimation { to: 1.35; duration: 2300; easing.type: Easing.InOutSine }
                    }
                }
                Rectangle {
                    x: root.compactOrbit ? 2 : 5
                    y: root.compactOrbit ? 6 : 9
                    width: root.compactOrbit ? 42 : 48
                    height: width
                    radius: width / 2
                    color: modelData.iconFile ? "transparent" : "#f4ffffff"
                    border.color: modelData.iconFile ? "transparent" : "#d8faff"
                    border.width: modelData.iconFile ? 0 : 2
                    Image {
                        anchors.centerIn: parent
                        width: modelData.iconFile ? parent.width : (root.compactOrbit ? 26 : 30)
                        height: width
                        sourceSize: Qt.size(48, 48)
                        source: modelData.iconFile
                                ? Qt.resolvedUrl(assetRoot + "05_orbital_visualization/" + modelData.iconFile)
                                : "image://theme-icons/" + encodeURIComponent(modelData.iconName)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                }
                Rectangle {
                    x: root.compactOrbit ? 44 : 50
                    y: root.compactOrbit ? 8 : 15
                    width: root.compactOrbit ? 100 : 148
                    height: root.compactOrbit ? 40 : 44
                    radius: 14
                    color: "#dff8fbff"
                    border.color: "#bdd0ef"
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.leftMargin: root.compactOrbit ? 7 : 12
                        Text { text: modelData.label; color: root.ink; font.pixelSize: root.compactOrbit ? 9 : 13; font.bold: true; elide: Text.ElideRight; width: root.compactOrbit ? 88 : 126 }
                        Text { text: modelData.sub; color: root.mutedInk; font.pixelSize: root.compactOrbit ? 9 : 11; elide: Text.ElideRight; width: root.compactOrbit ? 88 : 96 }
                    }
                }
                    NumberAnimation on y {
                    running: root.sceneRunning && modelData.active
                    loops: Animation.Infinite
                    from: baseY - 4
                    to: baseY + 4
                    duration: 2800 + index * 310
                    easing.type: Easing.InOutSine
                }
            }
        }
    }

    Item {
        id: coreCube
        visible: !root.approvedArtworkMode && root.width >= 1240
        z: 4
        width: root.compactOrbit ? 104 : 184
        height: width
        x: root.navWidth + (detailPanel.x - root.navWidth) * 0.62 - width / 2
        y: root.height * 0.39
        SequentialAnimation on scale {
            running: root.sceneRunning
            loops: Animation.Infinite
            NumberAnimation { from: 0.985; to: 1.02; duration: 2800; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1.02; to: 0.985; duration: 2800; easing.type: Easing.InOutSine }
        }

        Canvas {
            anchors.fill: parent
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                const bloom = ctx.createRadialGradient(width / 2, height / 2, 5,
                                                       width / 2, height / 2, width * 0.48)
                bloom.addColorStop(0, "rgba(132, 148, 255, 0.36)")
                bloom.addColorStop(0.48, "rgba(114, 168, 255, 0.15)")
                bloom.addColorStop(1, "rgba(114, 168, 255, 0)")
                ctx.fillStyle = bloom
                ctx.fillRect(0, 0, width, height)
            }
        }

        Rectangle {
            id: cubeGlow
            anchors.fill: parent
            anchors.margins: 20
            radius: width / 2
            color: "#6a82ff"
            opacity: 0.12
            scale: 1.0
            SequentialAnimation on scale {
                running: root.sceneRunning
                loops: Animation.Infinite
                NumberAnimation { to: 1.12; duration: 2100; easing.type: Easing.InOutSine }
                NumberAnimation { to: 1.0; duration: 2100; easing.type: Easing.InOutSine }
            }
        }

        MultiEffect {
            anchors.fill: cubeGlow
            source: cubeGlow
            shadowEnabled: true
            shadowColor: "#9f64ff"
            shadowBlur: 1.0
            blurMax: 30
            shadowHorizontalOffset: 0
            shadowVerticalOffset: 0
            opacity: 0.82
        }

        Image {
            id: cubeArtwork
            anchors.fill: parent
            source: Qt.resolvedUrl("assets-generated/gui-poc-015/magic-core.png")
            sourceSize: Qt.size(512, 512)
            fillMode: Image.PreserveAspectFit
            smooth: true
            asynchronous: true
        }
        Rectangle {
            x: parent.width * 0.63
            y: parent.height * 0.61
            width: 34
            height: 34
            radius: 17
            color: "#9259f2"
            border.color: "#edf7ff"
            border.width: 2
            Text { anchors.centerIn: parent; text: "AI"; color: "white"; font.pixelSize: 12; font.bold: true }
        }
        Text {
            x: parent.width * 0.64
            y: parent.height * 0.20
            text: "✦"
            color: "#fff7dc"
            font.pixelSize: 18
            opacity: 0.94
        }
    }

    MagicCore {
        id: coreOrbit
        visible: !root.approvedArtworkMode && root.width >= 1240
        width: root.compactOrbit ? 160 : 226
        height: width
        x: coreCube.x + (coreCube.width - width) / 2
        y: coreCube.y + (coreCube.height - height) / 2
        z: 3
        compact: true
        showPrism: false
        running: root.sceneRunning
    }

    Rectangle {
        id: detailPanel
        z: 9
        x: root.width - width - 16
        y: 83
        width: Math.min(512, root.width * 0.38)
        height: Math.min(544, root.height - root.tableHeight - 108)
        radius: 24
        color: "#e8f9fbff"
        border.color: "#b5c5e8"
        border.width: 1
        Behavior on x { NumberAnimation { duration: root.reducedMotion ? 0 : 320; easing.type: Easing.OutCubic } }
        Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 250 } }

        Column {
            anchors.fill: parent
            anchors.leftMargin: root.height < 800 ? 12 : 22
            anchors.rightMargin: root.height < 800 ? 12 : 22
            anchors.topMargin: root.ultraCompactDetail ? 8 : root.height < 800 ? 12 : 24
            anchors.bottomMargin: root.ultraCompactDetail ? 8 : root.height < 800 ? 12 : 18
            spacing: root.ultraCompactDetail ? 4 : root.height < 800 ? 6 : 8
            visible: !!root.selectedRecord.displayName

            Row {
                width: parent.width
                height: root.ultraCompactDetail ? 48 : root.height < 800 ? 58 : 68
                spacing: 15
                Rectangle {
                    width: root.height < 800 ? 52 : 64
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    radius: 18
                    color: "#f4ffffff"
                    border.color: "#cbd7ef"
                    Image {
                        anchors.centerIn: parent
                        width: parent.width * 0.62
                        height: width
                        sourceSize: Qt.size(64, 64)
                        source: "image://theme-icons/" + encodeURIComponent(root.selectedRecord.iconName || "application-x-executable")
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                }
                Column {
                    width: parent.width - 112
                    anchors.verticalCenter: parent.verticalCenter
                    Text { text: root.selectedRecord.displayName || "选择一个软件条目"; color: root.ink; font.pixelSize: 19; font.bold: true; elide: Text.ElideRight; width: parent.width }
                    Text {
                        text: root.selectedRecord.description || root.selectedRecord.category || softwareModel.scanStatus
                        color: root.mutedInk
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        width: parent.width
                    }
                    Row {
                        spacing: 5
                        Rectangle {
                            visible: !!root.selectedRecord.category
                            width: Math.min(120, categoryLabel.implicitWidth + 16); height: 18; radius: 9; color: "#f0e7ff"
                            Text { id: categoryLabel; anchors.centerIn: parent; text: root.selectedRecord.category || ""; color: root.violet; font.pixelSize: 9; font.bold: true }
                        }
                        Rectangle {
                            visible: !!root.selectedRecord.scope
                            width: 74; height: 18; radius: 9; color: "#e9f2ff"
                            Text { anchors.centerIn: parent; text: root.selectedRecord.scope || ""; color: "#4c73c9"; font.pixelSize: 9; font.bold: true }
                        }
                        Rectangle {
                            visible: !!root.selectedRecord.displayName
                            width: 58; height: 18; radius: 9; color: "#fff3df"
                            Text { anchors.centerIn: parent; text: "未检查"; color: "#a56b12"; font.pixelSize: 9; font.bold: true }
                        }
                    }
                }
                Text { text: "⋯"; color: root.mutedInk; font.pixelSize: 22 }
            }

            Item { width: 1; height: root.height < 800 ? 0 : 14 }

            Row {
                width: parent.width
                height: root.ultraCompactDetail ? 24 : root.height < 800 ? 28 : 34
                spacing: 2
                Repeater {
                model: ["概览", "安装实例", "来源", "更新状态", "诊断"]
                    delegate: Rectangle {
                        required property string modelData
                        required property int index
                        width: parent.width / 5
                        height: parent.height
                        color: "transparent"
                        Text { anchors.centerIn: parent; text: modelData; color: index === 1 ? root.indigo : root.mutedInk; font.pixelSize: 12; font.bold: index === 1 }
                        Rectangle { visible: index === 1; anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; width: 40; height: 3; radius: 2; color: root.indigo }
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: root.line }
            Item { width: 1; height: 1 }

            Row {
                width: parent.width
                Text { width: Math.max(120, parent.width - 132); text: root.compareMode ? "DET3 / CMP3 · 检查状态" : "已发现的本机实例"; color: root.ink; font.pixelSize: 15; font.bold: true; elide: Text.ElideRight }
                Rectangle {
                    width: 120; height: 28; radius: 14
                    color: root.compareMode ? "#dad8ff" : "#eef1ff"
                    Text { anchors.centerIn: parent; text: root.compareMode ? "返回实例信息" : "查看检查状态"; color: root.indigo; font.pixelSize: 12; font.bold: true }
                    MouseArea { anchors.fill: parent; onClicked: root.compareMode = !root.compareMode }
                }
            }

            Column {
                width: parent.width
                spacing: root.ultraCompactDetail ? 4 : 8
                Repeater {
                    model: !root.selectedRecord.displayName ? [] : root.compareMode
                           ? [
                               { source: root.selectedRecord.source, version: root.selectedRecord.currentVersion, status: "已安装", scope: root.selectedRecord.scope, detail: root.selectedRecord.detailLine, iconName: root.selectedRecord.iconName },
                               { source: "候选检查", version: root.selectedRecord.latestVersion || "未检查", status: "未检查", scope: "来源未查询", detail: "尚无已确认候选；不从版本字符串推断可更新状态", iconName: "system-software-update" }
                           ]
                           : [
                               { source: root.selectedRecord.source, version: root.selectedRecord.currentVersion, status: root.selectedRecord.status, scope: root.selectedRecord.scope, detail: root.selectedRecord.detailLine, iconName: root.selectedRecord.iconName }
                           ]
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: parent.width
                        height: root.ultraCompactDetail ? 44 : root.height < 800 ? 56 : 78
                        radius: 14
                        color: index === root.selectedInstanceIndex ? "#edf1ff" : "#fffdfdff"
                        border.color: "#d4def4"
                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 21
                            anchors.rightMargin: 11
                            anchors.topMargin: root.ultraCompactDetail ? 3 : root.height < 800 ? 5 : 11
                            anchors.bottomMargin: root.ultraCompactDetail ? 3 : root.height < 800 ? 5 : 11
                            spacing: 9
                            Rectangle {
                                width: 32; height: 32; radius: 10
                                anchors.verticalCenter: parent.verticalCenter
                            color: "white"
                            border.color: "#d7e0f1"
                            Image {
                                anchors.centerIn: parent
                                width: 22; height: 22
                                sourceSize: Qt.size(40, 40)
                                source: "image://theme-icons/" + encodeURIComponent(modelData.iconName || "application-x-executable")
                                fillMode: Image.PreserveAspectFit
                                smooth: true
                            }
                            }
                            Column {
                                width: parent.width - 151
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                Text { text: modelData.source; color: root.ink; font.pixelSize: 12; font.bold: true }
                                Row {
                                    spacing: 4
                                    Text { text: root.compareMode && index === 1 ? "候选状态" : "已安装版本"; color: root.mutedInk; font.pixelSize: 10; anchors.verticalCenter: parent.verticalCenter }
                                    Text { text: modelData.version; color: root.ink; font.pixelSize: 11; font.bold: true; anchors.verticalCenter: parent.verticalCenter }
                                    Rectangle { width: 52; height: 18; radius: 9; color: modelData.status === "已安装" ? "#e6f5ee" : "#fff3df"
                                        Text { anchors.centerIn: parent; text: modelData.status; color: modelData.status === "已安装" ? root.mint : "#a56b12"; font.pixelSize: 9; font.bold: true }
                                    }
                                }
                                Text { visible: !root.ultraCompactDetail; text: modelData.detail; color: root.mutedInk; font.pixelSize: 9; elide: Text.ElideRight; width: parent.width }
                            }
                            Column {
                                width: 68
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4
                                Text { text: modelData.scope; color: root.mutedInk; font.pixelSize: 10 }
                                Text { text: index === 0 ? "本机" : "远端"; color: root.mutedInk; font.pixelSize: 9 }
                            }
                            Text { text: "›"; anchors.verticalCenter: parent.verticalCenter; color: root.indigo; font.pixelSize: 20; font.bold: true }
                        }
                        MouseArea { anchors.fill: parent; onClicked: root.selectedInstanceIndex = index }
                    }
                }
            }

            Rectangle {
                visible: !root.ultraCompactDetail
                width: parent.width; height: root.height < 800 ? 28 : 40; radius: 12
                color: "#e8eaff"
                Text { anchors.centerIn: parent; text: root.compareMode ? "候选未检查 · 不会推断更新状态" : "仅展示已读取的本机来源与安装信息　›"; color: root.indigo; font.pixelSize: 11; font.bold: true }
            }
            Rectangle {
                visible: !root.ultraCompactDetail && !!root.selectedRecord.displayName
                width: parent.width
                height: root.height < 800 ? 44 : 78
                radius: 13
                color: "#f7f9ffff"
                border.color: "#d4def4"
                Column {
                    anchors.fill: parent
                    anchors.margins: root.height < 800 ? 8 : 11
                    spacing: 3
                    Text { text: "本机来源记录"; color: root.ink; font.pixelSize: 11; font.bold: true }
                    Text {
                        text: "%1 · %2".arg(root.selectedRecord.source || "来源未登记").arg(root.selectedRecord.scope || "范围未登记")
                        color: root.mutedInk
                        font.pixelSize: 10
                        elide: Text.ElideRight
                        width: parent.width
                    }
                    Text {
                        visible: root.height >= 800
                        text: root.selectedRecord.detailLine || "当前来源没有提供更细的路径信息"
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideMiddle
                        width: parent.width
                    }
                }
            }
            Item { width: 1; height: 1 }
            Text { visible: !root.approvedArtworkMode && root.height >= 800; text: root.stressEnabled ? "显式压力测试数据 · 不代表真实软件" : "只读扫描 · 不连接软件源，不执行更新"; color: root.mutedInk; font.pixelSize: 11 }
        }
        Text {
            anchors.centerIn: parent
            visible: !root.selectedRecord.displayName
            text: softwareModel.recordCount === 0 ? softwareModel.scanStatus : "从下方清单选择一个软件条目"
            color: root.mutedInk
            font.pixelSize: 13
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            width: parent.width - 48
        }
    }

    ShaderEffectSource {
        id: detailBackdropTexture
        x: detailPanel.x
        y: detailPanel.y
        width: detailPanel.width
        height: detailPanel.height
        sourceItem: city
        sourceRect: Qt.rect(detailPanel.x - city.x,
                            detailPanel.y - city.y,
                            detailPanel.width,
                            detailPanel.height)
        textureSize: Qt.size(Math.max(2, Math.round(width * 0.55)),
                             Math.max(2, Math.round(height * 0.55)))
        live: root.sceneRunning && root.backdropBlurEnabled
        visible: false
    }

    MultiEffect {
        id: detailBackdropBlur
        x: detailPanel.x
        y: detailPanel.y
        width: detailPanel.width
        height: detailPanel.height
        z: 1.5
        source: detailBackdropTexture
        blurEnabled: true
        blur: 0.32
        blurMax: 14
        autoPaddingEnabled: false
        visible: root.visible && root.visibility !== Window.Minimized && !root.approvedArtworkMode
                 && root.backdropBlurEnabled
        maskEnabled: true
        maskThresholdMin: 0.02
        maskSource: Rectangle {
            width: detailPanel.width
            height: detailPanel.height
            radius: detailPanel.radius
            color: "white"
        }
    }

    Rectangle {
        id: workbenchCard
        visible: !root.approvedArtworkMode
        x: root.compactNav ? root.navWidth + 240 : root.navWidth + 200
        y: root.height - root.tableHeight - height - 22
        z: 5
        width: 164
        height: 44
        radius: 14
        color: "#eaf9fbff"
        border.color: "#b9c8ec"
        Row {
            anchors.centerIn: parent
            spacing: 8
            Text { text: "⠿"; color: root.indigo; font.pixelSize: 18 }
            Text { text: "WB3 · 拖动布局"; color: root.ink; font.pixelSize: 12; font.bold: true }
        }
        DragHandler {
            target: workbenchCard
            xAxis.minimum: root.navWidth
            xAxis.maximum: root.width - workbenchCard.width
            yAxis.minimum: 75
            yAxis.maximum: root.height - root.tableHeight - workbenchCard.height
            onActiveChanged: {
                if (!active) {
                    workbenchCard.x = Math.round(workbenchCard.x / 16) * 16
                    workbenchCard.y = Math.round(workbenchCard.y / 16) * 16
                }
            }
        }
        Behavior on x { NumberAnimation { duration: root.reducedMotion ? 0 : 180; easing.type: Easing.OutCubic } }
        Behavior on y { NumberAnimation { duration: root.reducedMotion ? 0 : 180; easing.type: Easing.OutCubic } }
    }

    ShaderEffectSource {
        id: tableBackdropTexture
        x: softwareTable.x
        y: softwareTable.y
        width: softwareTable.width
        height: softwareTable.height
        sourceItem: city
        sourceRect: Qt.rect(softwareTable.x - city.x,
                            softwareTable.y - city.y,
                            softwareTable.width,
                            softwareTable.height)
        textureSize: Qt.size(Math.max(2, Math.round(width * 0.38)),
                             Math.max(2, Math.round(height * 0.45)))
        live: root.sceneRunning && root.backdropBlurEnabled
        visible: false
    }

    MultiEffect {
        id: tableBackdropBlur
        x: softwareTable.x
        y: softwareTable.y
        width: softwareTable.width
        height: softwareTable.height
        z: 1.5
        source: tableBackdropTexture
        blurEnabled: true
        blur: 0.26
        blurMax: 12
        autoPaddingEnabled: false
        visible: root.visible && root.visibility !== Window.Minimized && !root.approvedArtworkMode
                 && root.backdropBlurEnabled
        maskEnabled: true
        maskThresholdMin: 0.02
        maskSource: Rectangle {
            width: softwareTable.width
            height: softwareTable.height
            radius: softwareTable.radius
            color: "white"
        }
    }

    Rectangle {
        id: softwareTable
        x: root.navWidth + 18
        y: root.height - height - 18
        z: 7
        width: root.width - root.navWidth - 34
        height: root.tableHeight
        radius: 22
        color: "#e8f9fbff"
        border.color: "#bac9e9"

        Column {
            anchors.fill: parent
            anchors.leftMargin: 20
            anchors.rightMargin: 20
            anchors.topMargin: 8
            anchors.bottomMargin: 8
            spacing: 6
            Row {
                width: parent.width
                height: 34
                spacing: 7
                Repeater {
                    model: root.width < 1320
                           ? [
                               { label: "全部软件　" + softwareModel.recordCount, filter: 0 },
                               { label: "pacman　" + softwareModel.packageCount, filter: 1 },
                               { label: "桌面应用　" + softwareModel.desktopSoftwareCount, filter: 2 }
                           ]
                           : [
                               { label: "全部软件　" + softwareModel.recordCount, filter: 0 },
                               { label: "pacman　" + softwareModel.packageCount, filter: 1 },
                               { label: "桌面应用　" + softwareModel.desktopSoftwareCount, filter: 2 }
                           ]
                    delegate: Button {
                        id: filterButton
                        required property var modelData
                        required property int index
                        width: index === 0 ? 126 : 98
                        height: 28
                        text: modelData.label
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        onClicked: softwareModel.setFilterMode(modelData.filter)
                        Accessible.name: modelData.label + "，筛选软件清单"
                        background: Rectangle {
                            radius: 14
                            color: softwareModel.filterMode === filterButton.modelData.filter
                                   ? "#e3e3ff" : filterButton.hovered ? "#eef1ff" : "#f5f7ff"
                            border.color: softwareModel.filterMode === filterButton.modelData.filter ? "#b9b7ff" : "#d7dff3"
                        }
                        contentItem: Text {
                            text: filterButton.text
                            color: softwareModel.filterMode === filterButton.modelData.filter ? root.indigo : root.mutedInk
                            font.pixelSize: 12
                            font.bold: softwareModel.filterMode === filterButton.modelData.filter
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }
                }
                Item { width: Math.max(0, parent.width - 322 - 276 - 35); height: 1 }
                Button {
                    id: sortButton
                    width: 132; height: 28
                    text: softwareModel.sortDescending ? "排序：名称　↓" : "排序：名称　↑"
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    onClicked: softwareModel.toggleSortOrder()
                    Accessible.name: text + "，切换排序方向"
                    background: Rectangle {
                        radius: 9
                        color: sortButton.hovered || sortButton.activeFocus ? "#eef1ff" : "#f9faff"
                        border.color: sortButton.activeFocus ? root.indigo : "#d2dcf2"
                        border.width: sortButton.activeFocus ? 2 : 1
                    }
                    contentItem: Text {
                        text: sortButton.text
                        color: root.mutedInk
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Rectangle { width: 32; height: 28; radius: 8; color: "#e6eaff"; Text { anchors.centerIn: parent; text: "☷"; color: root.indigo; font.pixelSize: 17 } }
                Rectangle { width: 32; height: 28; radius: 8; color: "#f7f8ff"; border.color: "#d7dff3"; Text { anchors.centerIn: parent; text: "▦"; color: root.mutedInk; font.pixelSize: 16 } }
                Rectangle { width: 80; height: 28; radius: 9; color: "#e6eaff"; Text { anchors.centerIn: parent; text: "⚙ 列设置"; color: root.indigo; font.pixelSize: 11 } }
            }

            Row {
                width: parent.width
                height: 25
                spacing: 0
                Repeater {
                    model: [
                        { label: "□　软件名称", factor: 0.22 },
                        { label: "当前版本", factor: 0.10 },
                        { label: "最新版本", factor: 0.10 },
                        { label: "来源 / 管理器", factor: 0.13 },
                        { label: "安装实例", factor: 0.10 },
                        { label: "更新状态", factor: 0.11 },
                        { label: "风险", factor: 0.08 },
                        { label: "最后检查", factor: 0.08 },
                        { label: "操作", factor: 0.08 }
                    ]
                    delegate: Text {
                        required property var modelData
                        width: parent.width * modelData.factor
                        height: parent.height
                        verticalAlignment: Text.AlignVCenter
                        text: modelData.label
                        color: root.mutedInk
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                }
            }

            ListView {
                id: softwareList
                width: parent.width
                height: Math.max(80, parent.height - 65)
                clip: true
                model: softwareModel
                reuseItems: true
                cacheBuffer: height * 2
                spacing: 4
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                delegate: Rectangle {
                    required property int index
                    required property string displayName
                    required property string category
                    required property string currentVersion
                    required property string latestVersion
                    required property string source
                    required property string instances
                    required property string status
                    required property string risk
                    required property string iconName
                    width: softwareList.width
                    height: root.height < 800 ? 31 : 37
                    radius: 10
                    color: index === root.tableSelectionIndex ? "#e3eaff" : "#f9fbffff"
                    border.color: index === root.tableSelectionIndex ? "#b1c0fa" : "#e4e9f7"

                    Row {
                        anchors.fill: parent
                        anchors.leftMargin: 9
                        anchors.rightMargin: 8
                        spacing: 0
                        Row {
                            width: parent.width * 0.22
                            height: parent.height
                            spacing: 7
                            Rectangle {
                                width: 16; height: 16; radius: 4
                                anchors.verticalCenter: parent.verticalCenter
                                color: index === root.tableSelectionIndex ? root.indigo : "white"
                                border.color: index === root.tableSelectionIndex ? root.indigo : "#aab9df"
                                Text { anchors.centerIn: parent; text: index === root.tableSelectionIndex ? "✓" : ""; color: "white"; font.pixelSize: 11; font.bold: true }
                            }
                            Rectangle {
                                width: 30; height: 30; radius: 9
                                anchors.verticalCenter: parent.verticalCenter
                                color: "#f4ffffff"
                                border.color: "#d1dbee"
                                Image {
                                    anchors.centerIn: parent
                                    width: 22; height: 22
                                    sourceSize: Qt.size(40, 40)
                                    source: "image://theme-icons/" + encodeURIComponent(iconName || "application-x-executable")
                                    fillMode: Image.PreserveAspectFit
                                    smooth: true
                                }
                            }
                            Column {
                                width: parent.width - 66
                                anchors.verticalCenter: parent.verticalCenter
                                Text { text: displayName; color: root.ink; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; width: parent.width }
                                Text { text: category; color: root.mutedInk; font.pixelSize: 11; elide: Text.ElideRight; width: parent.width }
                            }
                        }
                        Text { width: parent.width * 0.10; height: parent.height; verticalAlignment: Text.AlignVCenter; text: currentVersion; color: root.ink; font.pixelSize: 12; elide: Text.ElideRight }
                        Text { width: parent.width * 0.10; height: parent.height; verticalAlignment: Text.AlignVCenter; text: latestVersion; color: root.mutedInk; font.pixelSize: 12; elide: Text.ElideRight }
                        Text { width: parent.width * 0.13; height: parent.height; verticalAlignment: Text.AlignVCenter; text: source; color: root.ink; font.pixelSize: 12; elide: Text.ElideRight }
                        Text { width: parent.width * 0.10; height: parent.height; verticalAlignment: Text.AlignVCenter; text: instances; color: root.ink; font.pixelSize: 12; elide: Text.ElideRight }
                        Rectangle {
                            width: parent.width * 0.11; height: 23; radius: 12
                            anchors.verticalCenter: parent.verticalCenter
                            color: status === "已安装" ? "#e6f5ee" : "#fff3df"
                            Text { anchors.centerIn: parent; text: status; color: status === "已安装" ? root.mint : "#a56b12"; font.pixelSize: 11; font.bold: true }
                        }
                        Text { width: parent.width * 0.08; height: parent.height; verticalAlignment: Text.AlignVCenter; text: "— " + risk; color: root.mutedInk; font.pixelSize: 12 }
                        Text { width: parent.width * 0.08; height: parent.height; verticalAlignment: Text.AlignVCenter; text: "未检查"; color: root.mutedInk; font.pixelSize: 11; elide: Text.ElideRight }
                        Row {
                            width: parent.width * 0.08
                            height: parent.height
                            spacing: 4
                            Rectangle {
                                width: parent.width - 29; height: 24; radius: 8
                                anchors.verticalCenter: parent.verticalCenter
                                color: "#ffffff"
                                border.color: "#c5d1e9"
                                Text { anchors.centerIn: parent; text: "只读"; color: root.mutedInk; font.pixelSize: 10; font.bold: true }
                            }
                            Text { width: 22; height: parent.height; verticalAlignment: Text.AlignVCenter; text: "⋯"; color: root.mutedInk; font.pixelSize: 17 }
                        }
                    }
                    MouseArea { anchors.fill: parent; onClicked: { root.tableSelectionIndex = index; root.setSelected(index) } }
                }
            }
        }
    }

    Timer {
        id: stressStartTimer
        interval: 2200
        running: root.stressScrollEnabled && root.sceneRunning
        onTriggered: stressScrollAnimation.start()
    }

    NumberAnimation {
        id: stressScrollAnimation
        target: softwareList
        property: "contentY"
        from: 0
        to: Math.max(0, softwareList.contentHeight - softwareList.height)
        duration: 10000
        loops: Animation.Infinite
        running: false
        easing.type: Easing.Linear
    }

}
