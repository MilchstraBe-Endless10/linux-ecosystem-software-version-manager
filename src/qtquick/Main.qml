import QtQuick
import QtQuick.Window
import QtCore as Core
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Dialogs
import QtQuick.Effects
import QtQuick.Layouts
import QtQuick.Shapes
import "."
import "logic.js" as Logic

ApplicationWindow {
    id: root

    // Core metadata, local paths and diagnostics are data, never markup.
    // A common native primitive also prevents an omitted textFormat in a new
    // label from enabling styled text or inline image loading.
    component LiteralText: Text {
        textFormat: Text.PlainText
    }

    component QueryPortEditor: RowLayout {
        id: proxyRow
        required property bool manager
        readonly property int savedPort: manager ? softwareModel.managerProxyPort : softwareModel.releaseProxyPort
        readonly property string title: manager ? "管理器代理" : "GitHub 发行页代理"
        spacing: 10
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 125
            spacing: 2
            LiteralText { text: proxyRow.title; color: root.ink; font.bold: true; font.pixelSize: 13 }
            LiteralText {
                id: proxyResult
                property string feedback: ""
                text: feedback || (proxyRow.savedPort < 0 ? "配置损坏，已阻止查询"
                    : proxyRow.savedPort === 0 ? "沿用默认设置" : "本机端口 " + proxyRow.savedPort)
                color: root.mutedInk; font.pixelSize: 11
            }
        }
        LiteralText { text: "127.0.0.1"; color: root.mutedInk; font.pixelSize: 12; visible: proxyRow.width >= 390 }
        MotionTextField {
            id: proxyPort
            objectName: proxyRow.manager ? "settingsManagerPort" : "settingsReleasePort"
            Layout.preferredWidth: 82
            Accessible.name: proxyRow.title + " · 本机 HTTP 代理端口，0 关闭"
            text: proxyRow.savedPort < 0 ? "" : String(proxyRow.savedPort)
            validator: IntValidator { bottom: 0; top: 65535 }
            onTextEdited: proxyResult.feedback = ""
        }
        MotionButton {
            objectName: proxyRow.manager ? "settingsApplyManagerProxy" : "settingsApplyProxy"
            text: "保存"
            Accessible.name: "保存" + proxyRow.title
            enabled: /^(0|[1-9][0-9]{0,4})$/.test(proxyPort.text) && Number(proxyPort.text) <= 65535
            onClicked: {
                const port = Number(proxyPort.text)
                const saved = proxyRow.manager ? softwareModel.saveManagerProxyPort(port)
                                               : softwareModel.saveReleaseProxyPort(port)
                proxyResult.feedback = saved ? (port ? "已保存端口 " + port : "已恢复默认设置") : "端口保存失败"
            }
        }
    }

    component LedgerValue: LiteralText {
        visible: width > 0
        anchors.verticalCenter: parent.verticalCenter
        color: root.ink
        font.pixelSize: 12
        elide: Text.ElideRight
        rightPadding: 5
    }

    component MotionSurface: Rectangle {
        id: motionSurface
        property color surfaceColor: (root.darkMode ? root.nightSurface : "#f5ffffff")
        property bool emphasized: false
        property bool hoverable: false
        radius: 18
        color: root.lowEffects ? Qt.rgba(surfaceColor.r, surfaceColor.g, surfaceColor.b, 1) : surfaceColor
        border.width: 1
        border.color: emphasized ? root.violet : surfaceHover.hovered ? "#9daaf4" : root.line
        scale: hoverable && !root.reducedMotion && surfaceHover.hovered ? 1.006 : 1
        transform: Translate {
            y: motionSurface.hoverable && !root.reducedMotion && surfaceHover.hovered ? -2 : 0
        }
        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 180 } }
        Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 190; easing.type: Easing.OutCubic } }
        HoverHandler {
            id: surfaceHover
            enabled: motionSurface.hoverable
        }
        Rectangle {
            x: 16
            y: 0
            width: Math.max(0, parent.width - 32)
            height: 1
            radius: 1
            color: (root.darkMode ? root.nightSurface : "#ffffff")
            opacity: 0.94
        }
        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.margins: 16
            width: emphasized ? 2 : 0
            radius: 1
            color: root.violet
            Behavior on width { NumberAnimation { duration: root.reducedMotion ? 0 : 170; easing.type: Easing.OutCubic } }
        }
    }

    component EvidenceToolTip: ToolTip {
        id: evidenceTip
        padding: 10
        delay: 350
        enter: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: root.reducedMotion ? 0 : 120 }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; from: 1; to: 0; duration: root.reducedMotion ? 0 : 80 }
        }
        width: Math.min(root.width - 32, 480, contentItem.implicitWidth + leftPadding + rightPadding)
        contentItem: LiteralText {
            text: evidenceTip.text
            textFormat: Text.PlainText
            font.pixelSize: 12
            color: root.ink
            wrapMode: Text.WrapAnywhere
        }
        background: Rectangle {
            radius: 9
            color: (root.darkMode ? root.nightSurface : "#f4f7ff")
            border.color: (root.darkMode ? root.nightInset : "#bfcaf0")
        }
    }

    component StatusPill: Rectangle {
        id: statusPill
        property string label: "状态待核实"
        property color tone: root.cyan
        property bool pulse: false
        implicitWidth: pillLabel.implicitWidth + 32
        implicitHeight: 28
        radius: 14
        color: Qt.rgba(tone.r, tone.g, tone.b, 0.10)
        border.width: 1
        border.color: Qt.rgba(tone.r, tone.g, tone.b, 0.30)
        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 160 } }
        Row {
            anchors.fill: parent
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            spacing: 7
            Rectangle {
                width: 7
                height: 7
                radius: 4
                anchors.verticalCenter: parent.verticalCenter
                color: statusPill.tone
                opacity: statusPill.pulse && !root.reducedMotion
                    && !root.softwareOpenGLRenderer ? pulseOpacity : 1
                property real pulseOpacity: 1
                SequentialAnimation on pulseOpacity {
                    running: statusPill.visible && statusPill.pulse && root.sceneRunning && !root.reducedMotion
                        && !root.softwareOpenGLRenderer
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.38; duration: 560; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 0.38; to: 1; duration: 560; easing.type: Easing.InOutSine }
                }
            }
            LiteralText {
                id: pillLabel
                anchors.verticalCenter: parent.verticalCenter
                text: statusPill.label
                color: statusPill.tone
                font.pixelSize: 11
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
        }
    }

    component SummaryStatusGlyph: Item {
        id: summaryStatusGlyph
        property string glyphName: "generic"
        property color tone: root.indigo
        readonly property bool readyForVisuals: true
        implicitWidth: 24
        implicitHeight: 24
        width: implicitWidth
        height: implicitHeight
        Accessible.name: glyphName

        Shape {
            objectName: "summaryRiskGlyphShape"
            anchors.fill: parent
            visible: summaryStatusGlyph.glyphName === "risk"
            ShapePath {
                strokeColor: "transparent"
                fillColor: summaryStatusGlyph.tone
                startX: 11; startY: 1
                PathLine { x: 21; y: 20 }
                PathLine { x: 1; y: 20 }
                PathLine { x: 11; y: 1 }
            }
        }
        Rectangle {
            objectName: "summaryRiskGlyphMark"
            visible: summaryStatusGlyph.glyphName === "risk"
            x: 10; y: 7; width: 2; height: 7; radius: 1
            color: (root.darkMode ? root.nightSurface : "#ffffff")
        }
        Rectangle {
            visible: summaryStatusGlyph.glyphName === "risk"
            x: 10; y: 16; width: 2; height: 2; radius: 1
            color: (root.darkMode ? root.nightSurface : "#ffffff")
        }
        Shape {
            objectName: "summaryHealthGlyphShape"
            anchors.fill: parent
            visible: summaryStatusGlyph.glyphName === "health"
            ShapePath {
                strokeColor: "#98f2ed"
                strokeWidth: 0.8
                fillColor: "#345184"
                startX: 12; startY: 2
                PathLine { x: 20; y: 6 }
                PathLine { x: 19; y: 15 }
                PathLine { x: 12; y: 22 }
                PathLine { x: 5; y: 17 }
                PathLine { x: 4; y: 7 }
                PathLine { x: 12; y: 2 }
            }
            ShapePath {
                strokeColor: "transparent"
                fillColor: "#409caa"
                startX: 12; startY: 3
                PathLine { x: 19; y: 7 }
                PathLine { x: 18; y: 15 }
                PathLine { x: 12; y: 21 }
                PathLine { x: 12; y: 3 }
            }
            ShapePath {
                strokeColor: "#ffffff"
                strokeWidth: 1.9
                fillColor: "transparent"
                startX: 8; startY: 11
                PathLine { x: 11; y: 14 }
                PathLine { x: 16; y: 9 }
            }
        }
        Item {
            objectName: "summarySourceNetworkGlyph"
            visible: summaryStatusGlyph.glyphName === "sourceUnavailable"
            anchors.fill: parent
            Rectangle { x: 3; y: 10.25; width: 16; height: 1.5; radius: 1; color: summaryStatusGlyph.tone }
            Rectangle { x: 10.25; y: 3; width: 1.5; height: 16; radius: 1; color: summaryStatusGlyph.tone }
            Repeater {
                model: [
                    { x: 1, y: 9 }, { x: 9, y: 1 },
                    { x: 17, y: 9 }, { x: 9, y: 17 }
                ]
                delegate: Rectangle {
                    required property var modelData
                    x: modelData.x; y: modelData.y
                    width: 4; height: 4; radius: 2
                    color: summaryStatusGlyph.tone
                }
            }
            Rectangle {
                x: 8; y: 8; width: 6; height: 6; radius: 3
                color: summaryStatusGlyph.tone
                border.width: 1
                border.color: (root.darkMode ? root.nightSurface : "#ffffff")
            }
        }
        Item {
            objectName: "summaryUpdatesGlyphShape"
            anchors.fill: parent
            visible: summaryStatusGlyph.glyphName === "updates"
            Rectangle {
                x: 3; y: 3; width: 19; height: 16; radius: 3
                color: "#41458b"
                border.color: (root.darkMode ? root.nightInset : "#e5eaff")
                border.width: 0.5
                Rectangle {
                    x: 4; y: 4; width: 11; height: 8; radius: 1
                    color: "transparent"; border.color: (root.darkMode ? root.nightSurface : "#ffffff"); border.width: 1
                }
            }
            Rectangle { x: 11; y: 18; width: 3; height: 4; color: "#41458b" }
            Rectangle { x: 7; y: 21; width: 11; height: 1; radius: 1; color: "#41458b" }
            Shape {
                anchors.fill: parent
                ShapePath {
                    strokeColor: "#ffffff"; strokeWidth: 1.5; fillColor: "transparent"
                    startX: 12.5; startY: 6
                    PathLine { x: 12.5; y: 13 }
                    PathLine { x: 10; y: 10.5 }
                    PathLine { x: 12.5; y: 13 }
                    PathLine { x: 15; y: 10.5 }
                }
            }
        }
        Shape {
            objectName: "summaryActivityGlyphShape"
            anchors.fill: parent
            visible: summaryStatusGlyph.glyphName === "activity"
            ShapePath {
                strokeColor: "#a5e7ff"; strokeWidth: 0.6; fillColor: "#168bfa"
                PathSvg { path: "M9 2 L15 2 L16 5 L19 5 L22 10 L20 12 L22 14 L19 19 L16 19 L15 22 L9 22 L8 19 L5 19 L2 14 L4 12 L2 10 L5 5 L8 5 Z M12 8 A4 4 0 1 0 12 16 A4 4 0 1 0 12 8 Z" }
                fillRule: ShapePath.OddEvenFill
            }
        }
        Item {
            objectName: "summaryScanGlyph"
            visible: summaryStatusGlyph.glyphName === "running"
            anchors.fill: parent
            Rectangle {
                x: 2; y: 2; width: 13; height: 13; radius: 7
                color: "transparent"
                border.width: 1.8
                border.color: summaryStatusGlyph.tone
            }
            Rectangle {
                x: 13; y: 13; width: 7; height: 1.8; radius: 1
                rotation: 45
                color: summaryStatusGlyph.tone
            }
        }
    }

    component SceneBackdropBlur: Item {
        id: sceneBackdropBlur
        property bool effectEnabled: true
        property Item backdropSource
        property Item geometryItem
        property real cornerRadius: 18
        property real bottomFadeStart: 1
        property real bottomFadeEnd: 1
        visible: effectEnabled && !root.lowEffects && root.currentPageId === "workbench"
        function refreshTextures() {
            if (visible && root.visible && root.visibility !== Window.Minimized
                    && root.backdropBlurEnabled)
                backdropRefresh.restart()
            else
                backdropRefresh.stop()
        }
        onVisibleChanged: refreshTextures()
        onWidthChanged: refreshTextures()
        onHeightChanged: refreshTextures()
        onBackdropSourceChanged: refreshTextures()
        onGeometryItemChanged: refreshTextures()
        onCornerRadiusChanged: refreshTextures()
        onBottomFadeStartChanged: refreshTextures()
        onBottomFadeEndChanged: refreshTextures()
        Timer {
            id: backdropRefresh
            // Coalesce layout and image-ready signals; retain cached textures
            // between those events instead of refreshing on animation frames.
            interval: 0
            repeat: false
            onTriggered: {
                sceneBackdropTexture.scheduleUpdate()
                sceneBackdropMask.scheduleUpdate()
            }
        }
        Connections {
            target: root
            function onBackdropBlurEnabledChanged() { sceneBackdropBlur.refreshTextures() }
            function onVisibleChanged() { sceneBackdropBlur.refreshTextures() }
            function onVisibilityChanged() { sceneBackdropBlur.refreshTextures() }
        }
        Connections {
            target: sceneBackdropBlur.backdropSource
            ignoreUnknownSignals: true
            function onStatusChanged() { sceneBackdropBlur.refreshTextures() }
            function onSourceChanged() { sceneBackdropBlur.refreshTextures() }
            function onWidthChanged() { sceneBackdropBlur.refreshTextures() }
            function onHeightChanged() { sceneBackdropBlur.refreshTextures() }
        }
        Connections {
            target: sceneBackdropBlur.geometryItem
            function onXChanged() { sceneBackdropBlur.refreshTextures() }
            function onYChanged() { sceneBackdropBlur.refreshTextures() }
        }

        // Qt's software adaptation cannot run MultiEffect. Use a prefiltered
        // derivative of the independent scene illustration, clipped to this
        // native panel; this never contains UI or substitutes for its controls.
        Canvas {
            id: frostedSceneFallback
            objectName: "frostedSceneFallback"
            anchors.fill: parent
            visible: !root.backdropBlurEnabled
            readonly property url sceneImage: Qt.resolvedUrl(
                "assets/floating-city-v3-frosted-scene.png")
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Component.onCompleted: if (visible) loadImage(sceneImage)
            onVisibleChanged: if (visible && !isImageLoaded(sceneImage)) loadImage(sceneImage)
            onImageLoaded: requestPaint()
            Connections {
                target: root
                function onWidthChanged() { frostedSceneFallback.requestPaint() }
                function onHeightChanged() { frostedSceneFallback.requestPaint() }
            }
            onPaint: {
                if (!isImageLoaded(sceneImage) || width <= 0 || height <= 0)
                    return
                const context = getContext("2d")
                context.clearRect(0, 0, width, height)
                const scene = sceneBackdropBlur.backdropSource
                if (!scene || scene.width <= 0 || scene.height <= 0)
                    return
                const position = mapToItem(scene, 0, 0)
                const factor = Math.max(scene.width / 1672, scene.height / 941)
                const cropX = (position.x - (scene.width - 1672 * factor) / 2) / factor
                const cropY = (position.y - (scene.height - 941 * factor) / 2) / factor
                // During a resize/transition the panel can temporarily cross
                // the scene edge. Canvas rejects out-of-bounds source rects.
                const left = Math.max(0, cropX)
                const top = Math.max(0, cropY)
                const right = Math.min(1672, cropX + width / factor)
                const bottom = Math.min(941, cropY + height / factor)
                if (right <= left || bottom <= top)
                    return
                context.save()
                context.beginPath()
                context.roundedRect(0, 0, width, height,
                                    sceneBackdropBlur.cornerRadius, sceneBackdropBlur.cornerRadius)
                context.clip()
                context.drawImage(sceneImage, left, top, right - left, bottom - top,
                                  (left - cropX) * factor, (top - cropY) * factor,
                                  (right - left) * factor, (bottom - top) * factor)
                if (sceneBackdropBlur.bottomFadeStart < sceneBackdropBlur.bottomFadeEnd) {
                    const fade = context.createLinearGradient(0, height * sceneBackdropBlur.bottomFadeStart,
                                                               0, height * sceneBackdropBlur.bottomFadeEnd)
                    fade.addColorStop(0, "white")
                    fade.addColorStop(1, "transparent")
                    context.globalCompositeOperation = "destination-in"
                    context.fillStyle = fade
                    context.fillRect(0, 0, width, height)
                }
                context.restore()
            }
        }

        ShaderEffectSource {
            id: sceneBackdropTexture
            width: sceneBackdropBlur.width
            height: sceneBackdropBlur.height
            sourceItem: sceneBackdropBlur.backdropSource
            sourceRect: Qt.rect(sceneBackdropBlur.geometryItem.x,
                                sceneBackdropBlur.geometryItem.y,
                                sceneBackdropBlur.width,
                                sceneBackdropBlur.height)
            textureSize: Qt.size(Math.max(1, Math.round(width * 0.5)),
                                 Math.max(1, Math.round(height * 0.5)))
            live: false
            visible: false
        }

        Rectangle {
            id: sceneBackdropMaskShape
            width: sceneBackdropBlur.width
            height: sceneBackdropBlur.height
            visible: root.backdropBlurEnabled
            radius: sceneBackdropBlur.cornerRadius
            color: "white"
            gradient: Gradient {
                GradientStop { position: 0; color: "white" }
                GradientStop { position: sceneBackdropBlur.bottomFadeStart; color: "white" }
                GradientStop {
                    position: sceneBackdropBlur.bottomFadeEnd
                    color: sceneBackdropBlur.bottomFadeStart < sceneBackdropBlur.bottomFadeEnd
                        ? "transparent" : "white"
                }
            }
        }

        ShaderEffectSource {
            id: sceneBackdropMask
            objectName: "sceneBackdropMask"
            width: sceneBackdropBlur.width
            height: sceneBackdropBlur.height
            sourceItem: sceneBackdropMaskShape
            hideSource: true
            live: false
            visible: false
        }

        MultiEffect {
            visible: root.backdropBlurEnabled
            anchors.fill: parent
            source: sceneBackdropTexture
            autoPaddingEnabled: false
            blurEnabled: true
            blur: 0.88
            blurMax: 18
            maskEnabled: true
            maskSource: sceneBackdropMask
        }
    }

    component NotificationBellGlyph: Item {
        Accessible.ignored: true
        implicitWidth: 24
        implicitHeight: 24
        Shape {
            objectName: "notificationBellVector"
            anchors.centerIn: parent
            width: 24
            height: 24
            antialiasing: true
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: "#ffffff"
                strokeWidth: 1.8
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathSvg {
                    path: "M5 18Q6.6 16.5 6.6 13.3V10C6.6 6.7 8.6 4.5 12 4.5C15.4 4.5 17.4 6.7 17.4 10V13.3Q17.4 16.5 19 18Q12 19.4 5 18Z M10 21Q12 22.5 14 21 M12 2.5V4.5"
                }
            }
        }
    }

    component ManagerIdentityBadge: Item {
        id: managerIdentityBadge
        property string managerId: ""
        property int markSize: 40
        property int slotSize: markSize
        property string glyphObjectName: ""
        property bool useNpmWordmark: false
        readonly property string managerKind:
            managerId === "npm" || managerId === "npm-global" ? "npm"
            : managerId === "pacman" ? "pacman"
            : managerId === "flatpak" ? "flatpak"
            : managerId === "mise" ? "mise"
            : managerId === "uv" ? "uv"
            : managerId === "pipx" ? "pipx"
            : managerId === "pnpm" ? "pnpm"
            : managerId === "bun" ? "bun"
            : managerId === "rpm" ? "rpm"
            : managerId === "dpkg" ? "dpkg"
            : managerId === "apt" ? "apt"
            : managerId === "xdg-desktop" ? "desktop"
            : managerId === "manual" ? "manual"
            : "package"
        readonly property bool hasCategoryMark: managerKind !== "npm"
            && managerKind !== "manual" && managerKind !== "pacman"
        Accessible.description: hasCategoryMark ? "管理器类别图形，不代表软件官方标志" : ""
        readonly property color tileColor:
            managerKind === "npm" ? "#e9233e"
            : managerKind === "pacman" ? "#2472c8"
            : managerKind === "flatpak" ? "#4856c8"
            : managerKind === "mise" ? "#7836f2"
            : managerKind === "uv" || managerKind === "pipx" ? "#247bb7"
            : managerKind === "pnpm" ? "#df8a18"
            : managerKind === "bun" ? "#4f6348"
            : managerKind === "rpm" || managerKind === "dpkg" || managerKind === "apt"
                ? "#536582"
            : managerKind === "desktop" ? "#5773ae"
            : "#edf0fb"
        implicitWidth: slotSize
        implicitHeight: markSize
        width: slotSize
        height: markSize
        Accessible.name: managerId.length > 0
                         ? "安装管理器 " + managerId : "安装管理器未知"

        Rectangle {
            objectName: "managerIdentityBadgeBackground"
            width: managerIdentityBadge.markSize
            height: width
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            visible: managerIdentityBadge.managerKind !== "pacman"
                     && managerIdentityBadge.managerKind !== "manual"
            radius: managerIdentityBadge.managerKind === "manual" ? 3 : 6
            color: managerIdentityBadge.managerKind === "manual"
                ? (root.darkMode ? root.nightSurface : "#eef1f7") : managerIdentityBadge.tileColor
            border.width: 1
            border.color: Qt.darker(color, 1.08)
        }

        Image {
            objectName: "managerIdentityBadgePacmanImage"
            visible: managerIdentityBadge.managerKind === "pacman"
            width: managerIdentityBadge.markSize
            height: width
            anchors.centerIn: parent
            source: visible ? Qt.resolvedUrl("assets/orbit-icons/node_pacman_orb_clean_20261203.png") : ""
            sourceClipRect: Qt.rect(200, 200, 854, 854)
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }

        Image {
            objectName: "managerIdentityBadgeNpmImage"
            visible: managerIdentityBadge.managerKind === "npm"
            width: managerIdentityBadge.markSize
                * (managerIdentityBadge.useNpmWordmark ? 0.84 : 1)
            height: managerIdentityBadge.markSize
            anchors.left: parent.left
            anchors.leftMargin: managerIdentityBadge.useNpmWordmark
                ? managerIdentityBadge.markSize * 0.08 : 0
            anchors.verticalCenter: parent.verticalCenter
            source: visible ? Qt.resolvedUrl(managerIdentityBadge.useNpmWordmark
                ? "assets/logos/npm-wordmark-white.svg"
                : "assets/logos/npm-square-white-mark.svg") : ""
            sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * 2),
                                Math.ceil(height * Screen.devicePixelRatio * 2))
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }

        ManagerGlyph {
            objectName: "managerCategoryGlyph"
            anchors.centerIn: parent
            width: managerIdentityBadge.markSize
            height: width
            visible: managerIdentityBadge.hasCategoryMark
            manager: managerIdentityBadge.managerKind
            accent: managerIdentityBadge.tileColor
            markColor: manager === "package" ? "#475c90" : "white"
        }

        ManagerGlyph {
            objectName: managerIdentityBadge.glyphObjectName
            visible: managerIdentityBadge.managerKind === "manual"
            anchors.centerIn: parent
            width: managerIdentityBadge.markSize
            height: width
            manager: "package"
            facetedPackage: true
            markColor: "#52627f"
        }
    }

    // Native vector scenes for pages whose evidence is unavailable. These are
    // explanatory illustrations, never a visualization of invented results.
    component PageStateIllustration: Item {
        id: pageStateIllustration
        property string variant: "sources"
        property real phase: 0
        property var memorySamples: []

        Canvas {
            id: pageStateCanvas
            anchors.fill: parent
            renderTarget: Canvas.FramebufferObject
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Connections {
                target: pageStateIllustration
                function onPhaseChanged() { pageStateCanvas.requestPaint() }
                function onVariantChanged() { pageStateCanvas.requestPaint() }
                function onMemorySamplesChanged() { pageStateCanvas.requestPaint() }
            }

            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                var w = width
                var h = height
                if (w <= 0 || h <= 0)
                    return

                var cx = w * 0.5
                var cy = h * 0.50
                var unit = Math.min(w, h)
                var drift = Math.sin(pageStateIllustration.phase) * unit * 0.018

                var halo = ctx.createRadialGradient(cx, cy, unit * 0.06,
                                                    cx, cy, unit * 0.48)
                halo.addColorStop(0, pageStateIllustration.variant === "recovery"
                    ? "#d9d3ff" : "#d7f8ff")
                halo.addColorStop(1, "#00ffffff")
                ctx.fillStyle = halo
                ctx.fillRect(0, 0, w, h)

                // A soft orbit keeps the empty page in the same floating-city
                // visual language as the approved workbench illustration.
                ctx.save()
                ctx.translate(cx, cy)
                ctx.rotate(pageStateIllustration.phase * 0.12)
                ctx.beginPath()
                ctx.ellipse(0, 0, unit * 0.43, unit * 0.28, -0.20, 0,
                            Math.PI * 2)
                ctx.strokeStyle = "#448c79ee"
                ctx.lineWidth = Math.max(1, unit * 0.006)
                ctx.stroke()
                ctx.restore()

                ctx.beginPath()
                ctx.arc(cx, cy, unit * 0.34, 0, Math.PI * 2)
                ctx.strokeStyle = "#4478d9f0"
                ctx.lineWidth = Math.max(1, unit * 0.005)
                ctx.stroke()

                if (pageStateIllustration.variant === "project") {
                    let folderX = cx - unit * 0.23 + drift * 0.10
                    let folderY = cy - unit * 0.12 + drift * 0.06
                    let folderW = unit * 0.46
                    let folderH = unit * 0.31

                    ctx.beginPath()
                    ctx.moveTo(folderX - unit * 0.18, cy - unit * 0.02)
                    ctx.bezierCurveTo(cx - unit * 0.38, cy - unit * 0.02,
                                      cx - unit * 0.39, cy + unit * 0.04,
                                      cx - unit * 0.36, cy + unit * 0.12)
                    ctx.strokeStyle = "#777fd5ed"
                    ctx.lineWidth = Math.max(1.4, unit * 0.010)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(cx + unit * 0.25, cy + unit * 0.05)
                    ctx.bezierCurveTo(cx + unit * 0.37, cy - unit * 0.01,
                                      cx + unit * 0.39, cy + unit * 0.10,
                                      cx + unit * 0.36, cy + unit * 0.18)
                    ctx.stroke()

                    ctx.beginPath()
                    ctx.moveTo(folderX, folderY + unit * 0.08)
                    ctx.lineTo(folderX + unit * 0.05, folderY - unit * 0.015)
                    ctx.lineTo(folderX + unit * 0.22, folderY - unit * 0.015)
                    ctx.quadraticCurveTo(folderX + unit * 0.25, folderY - unit * 0.015,
                                         folderX + unit * 0.27, folderY + unit * 0.025)
                    ctx.lineTo(folderX + folderW - unit * 0.03, folderY + unit * 0.025)
                    ctx.quadraticCurveTo(folderX + folderW, folderY + unit * 0.025,
                                         folderX + folderW, folderY + unit * 0.075)
                    ctx.lineTo(folderX + folderW - unit * 0.025, folderY + folderH - unit * 0.035)
                    ctx.quadraticCurveTo(folderX + folderW - unit * 0.03, folderY + folderH,
                                         folderX + folderW - unit * 0.085, folderY + folderH)
                    ctx.lineTo(folderX + unit * 0.055, folderY + folderH)
                    ctx.quadraticCurveTo(folderX, folderY + folderH,
                                         folderX - unit * 0.012, folderY + folderH - unit * 0.07)
                    ctx.closePath()
                    let folderFill = ctx.createLinearGradient(folderX, folderY,
                        folderX + folderW, folderY + folderH)
                    folderFill.addColorStop(0, "#f7fcffff")
                    folderFill.addColorStop(0.62, "#d8f5ffff")
                    folderFill.addColorStop(1, "#e8e2ffff")
                    ctx.fillStyle = folderFill
                    ctx.fill()
                    ctx.strokeStyle = "#7bb6e8"
                    ctx.lineWidth = Math.max(1.6, unit * 0.012)
                    ctx.stroke()

                    ctx.beginPath()
                    ctx.moveTo(cx - unit * 0.10, cy + unit * 0.015 + drift * 0.04)
                    ctx.lineTo(cx + unit * 0.13, cy + unit * 0.015 + drift * 0.04)
                    ctx.moveTo(cx - unit * 0.10, cy + unit * 0.095 + drift * 0.04)
                    ctx.lineTo(cx + unit * 0.08, cy + unit * 0.095 + drift * 0.04)
                    ctx.strokeStyle = "#8b89d8"
                    ctx.lineWidth = Math.max(1.6, unit * 0.014)
                    ctx.lineCap = "round"
                    ctx.stroke()

                    let projectNodes = [
                        { x: cx - unit * 0.36, y: cy + unit * 0.14, color: "#58c9e7" },
                        { x: cx + unit * 0.36, y: cy + unit * 0.18, color: "#8f78e9" }
                    ]
                    for (let projectNode = 0; projectNode < projectNodes.length; ++projectNode) {
                        let pn = projectNodes[projectNode]
                        let nodePulse = 0.92 + Math.sin(pageStateIllustration.phase
                            + projectNode * 2.1) * 0.08
                        ctx.beginPath()
                        ctx.arc(pn.x, pn.y, unit * 0.075 * nodePulse, 0, Math.PI * 2)
                        ctx.fillStyle = "#f9fcffff"
                        ctx.fill()
                        ctx.strokeStyle = pn.color
                        ctx.lineWidth = Math.max(1.4, unit * 0.012)
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.arc(pn.x, pn.y, unit * 0.024, 0, Math.PI * 2)
                        ctx.fillStyle = pn.color
                        ctx.fill()
                    }
                } else if (pageStateIllustration.variant === "sources") {
                    let points = [
                        [cx, cy - unit * 0.30],
                        [cx + unit * 0.27, cy],
                        [cx, cy + unit * 0.30],
                        [cx - unit * 0.27, cy]
                    ]
                    ctx.beginPath()
                    ctx.moveTo(points[0][0], points[0][1])
                    ctx.bezierCurveTo(cx + unit * 0.20, cy - unit * 0.20,
                                      cx + unit * 0.20, cy - unit * 0.08,
                                      points[1][0], points[1][1])
                    ctx.bezierCurveTo(cx + unit * 0.20, cy + unit * 0.08,
                                      cx + unit * 0.20, cy + unit * 0.20,
                                      points[2][0], points[2][1])
                    ctx.bezierCurveTo(cx - unit * 0.20, cy + unit * 0.20,
                                      cx - unit * 0.20, cy + unit * 0.08,
                                      points[3][0], points[3][1])
                    ctx.bezierCurveTo(cx - unit * 0.20, cy - unit * 0.08,
                                      cx - unit * 0.20, cy - unit * 0.20,
                                      points[0][0], points[0][1])
                    ctx.strokeStyle = "#998eb5ee"
                    ctx.lineWidth = Math.max(1.4, unit * 0.010)
                    ctx.stroke()

                    for (let sourceNode = 0; sourceNode < points.length; ++sourceNode) {
                        let p = points[sourceNode]
                        let pulse = 0.84 + Math.sin(pageStateIllustration.phase
                            + sourceNode * 1.55) * 0.08
                        ctx.beginPath()
                        ctx.arc(p[0], p[1], unit * 0.075 * pulse, 0, Math.PI * 2)
                        ctx.fillStyle = sourceNode % 2 ? "#ecebffff" : "#e1fbffff"
                        ctx.fill()
                        ctx.strokeStyle = sourceNode % 2 ? "#917af0" : "#62cbe9"
                        ctx.lineWidth = Math.max(1.3, unit * 0.010)
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.arc(p[0], p[1], unit * 0.019, 0, Math.PI * 2)
                        ctx.fillStyle = sourceNode % 2 ? "#917af0" : "#62cbe9"
                        ctx.fill()
                    }

                    ctx.beginPath()
                    ctx.arc(cx, cy + drift, unit * 0.092, 0, Math.PI * 2)
                    let sourceCore = ctx.createRadialGradient(cx - unit * 0.03,
                        cy - unit * 0.035 + drift, unit * 0.01, cx, cy + drift,
                        unit * 0.10)
                    sourceCore.addColorStop(0, "#ffffff")
                    sourceCore.addColorStop(0.58, "#dff8ff")
                    sourceCore.addColorStop(1, "#b9c8ff")
                    ctx.fillStyle = sourceCore
                    ctx.fill()
                    ctx.strokeStyle = "#ffffff"
                    ctx.lineWidth = Math.max(1.5, unit * 0.012)
                    ctx.stroke()
                } else if (pageStateIllustration.variant === "insights") {
                    let chartLeft = cx - unit * 0.27
                    let chartRight = cx + unit * 0.27
                    let chartTop = cy - unit * 0.20
                    let chartBottom = cy + unit * 0.23
                    ctx.beginPath()
                    ctx.moveTo(chartLeft, chartTop)
                    ctx.lineTo(chartLeft, chartBottom)
                    ctx.lineTo(chartRight, chartBottom)
                    ctx.strokeStyle = "#887187d2"
                    ctx.lineWidth = Math.max(1.4, unit * 0.009)
                    ctx.stroke()

                    for (let grid = 1; grid <= 3; ++grid) {
                        let gy = chartTop + (chartBottom - chartTop) * grid / 4
                        ctx.beginPath()
                        ctx.moveTo(chartLeft, gy)
                        ctx.lineTo(chartRight, gy)
                        ctx.strokeStyle = "#339ab0e8"
                        ctx.lineWidth = Math.max(1, unit * 0.004)
                        ctx.stroke()
                    }

                    const samples = pageStateIllustration.memorySamples
                    const step = (chartRight - chartLeft) / 12
                    for (let bar = 0; bar < samples.length; ++bar) {
                        let bx = chartLeft + step * (bar + 0.25)
                        let bh = (chartBottom - chartTop) * samples[bar] / 100
                        ctx.beginPath()
                        ctx.rect(bx, chartBottom - bh, step * 0.55, bh)
                        ctx.fillStyle = bar % 2 ? "#4a9f8bff" : "#4a7ddcf3"
                        ctx.fill()
                        ctx.strokeStyle = bar % 2 ? "#889380df" : "#8861bcd8"
                        ctx.lineWidth = Math.max(1, unit * 0.005)
                        ctx.stroke()
                    }

                    if (samples.length > 0)
                        return

                    ctx.beginPath()
                    ctx.arc(cx, cy - unit * 0.01 + drift, unit * 0.105, 0,
                            Math.PI * 2)
                    ctx.fillStyle = "#f8fcffff"
                    ctx.fill()
                    ctx.strokeStyle = "#93b4ec"
                    ctx.lineWidth = Math.max(1.4, unit * 0.009)
                    ctx.stroke()
                    ctx.fillStyle = "#8296d3"
                    ctx.font = "600 " + Math.max(15, unit * 0.12) + "px sans-serif"
                    ctx.textAlign = "center"
                    ctx.textBaseline = "middle"
                    ctx.fillText("?", cx, cy - unit * 0.012 + drift)
                } else {
                    // The shield is explicitly a safety illustration, not a
                    // claim that a recovery operation has run.
                    ctx.beginPath()
                    ctx.moveTo(cx, cy - unit * 0.31)
                    ctx.quadraticCurveTo(cx + unit * 0.12, cy - unit * 0.25,
                                         cx + unit * 0.24, cy - unit * 0.20)
                    ctx.lineTo(cx + unit * 0.21, cy + unit * 0.07)
                    ctx.quadraticCurveTo(cx + unit * 0.17, cy + unit * 0.26,
                                         cx, cy + unit * 0.34)
                    ctx.quadraticCurveTo(cx - unit * 0.17, cy + unit * 0.26,
                                         cx - unit * 0.21, cy + unit * 0.07)
                    ctx.lineTo(cx - unit * 0.24, cy - unit * 0.20)
                    ctx.quadraticCurveTo(cx - unit * 0.12, cy - unit * 0.25,
                                         cx, cy - unit * 0.31)
                    ctx.closePath()
                    let shield = ctx.createLinearGradient(cx - unit * 0.2,
                        cy - unit * 0.3, cx + unit * 0.2, cy + unit * 0.3)
                    shield.addColorStop(0, "#f9f8ffff")
                    shield.addColorStop(1, "#dfecffff")
                    ctx.fillStyle = shield
                    ctx.fill()
                    ctx.strokeStyle = "#897ee0"
                    ctx.lineWidth = Math.max(1.8, unit * 0.013)
                    ctx.stroke()

                    ctx.beginPath()
                    ctx.arc(cx, cy + drift, unit * 0.105, -Math.PI * 0.76,
                            Math.PI * 0.55)
                    ctx.strokeStyle = "#70cee8"
                    ctx.lineWidth = Math.max(2, unit * 0.022)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(cx + unit * 0.09, cy + unit * 0.02 + drift)
                    ctx.lineTo(cx + unit * 0.13, cy + unit * 0.02 + drift)
                    ctx.lineTo(cx + unit * 0.10, cy + unit * 0.07 + drift)
                    ctx.closePath()
                    ctx.fillStyle = "#70cee8"
                    ctx.fill()
                    ctx.beginPath()
                    ctx.moveTo(cx - unit * 0.06, cy + unit * 0.01 + drift)
                    ctx.lineTo(cx - unit * 0.01, cy + unit * 0.06 + drift)
                    ctx.lineTo(cx + unit * 0.08, cy - unit * 0.05 + drift)
                    ctx.strokeStyle = "#8172db"
                    ctx.lineWidth = Math.max(1.8, unit * 0.018)
                    ctx.lineCap = "round"
                    ctx.lineJoin = "round"
                    ctx.stroke()
                }

                // Small petals echo the approved screen's spring palette.
                for (let petal = 0; petal < 3; ++petal) {
                    let px = w * (0.15 + petal * 0.34)
                    let py = h * (0.20 + (petal % 2) * 0.62)
                    ctx.save()
                    ctx.translate(px, py + Math.sin(pageStateIllustration.phase + petal) * 3)
                    ctx.rotate(-0.55 + petal * 0.58)
                    ctx.beginPath()
                    ctx.ellipse(0, 0, unit * 0.018, unit * 0.042, 0, 0,
                                Math.PI * 2)
                    ctx.fillStyle = petal % 2 ? "#aaefb7e3" : "#aa8cdef3"
                    ctx.fill()
                    ctx.restore()
                }
            }
        }

        NumberAnimation on phase {
            running: root.sceneRunning && !root.reducedMotion
                && !root.softwareOpenGLRenderer && pageStateIllustration.visible
            from: 0
            to: Math.PI * 2
            duration: 15000
            loops: Animation.Infinite
        }
    }

    component StateGlyph: Item {
        id: stateGlyph
        property color tone: root.cyan
        property bool animate: true
        property string variant: "generic"
        width: 52
        height: 52
        Rectangle {
            anchors.fill: parent
            radius: 26
            color: (root.darkMode ? root.nightSurface : "#edf1ff")
            border.width: 1
            border.color: (root.darkMode ? root.nightInset : "#d2d8fb")
        }
        Rectangle {
            id: statePulseRing
            width: 29
            height: 29
            anchors.centerIn: parent
            radius: width / 2
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(stateGlyph.tone.r, stateGlyph.tone.g, stateGlyph.tone.b, 0.55)
            opacity: 0
            SequentialAnimation on scale {
                running: stateGlyph.animate && stateGlyph.visible && root.sceneRunning
                    && !root.reducedMotion && !root.softwareOpenGLRenderer
                loops: Animation.Infinite
                NumberAnimation { from: 0.88; to: 1.36; duration: 1450; easing.type: Easing.OutCubic }
                PropertyAction { target: statePulseRing; property: "scale"; value: 0.88 }
            }
            SequentialAnimation on opacity {
                running: stateGlyph.animate && stateGlyph.visible && root.sceneRunning
                    && !root.reducedMotion && !root.softwareOpenGLRenderer
                loops: Animation.Infinite
                NumberAnimation { from: 0.52; to: 0; duration: 1450; easing.type: Easing.OutCubic }
                PropertyAction { target: statePulseRing; property: "opacity"; value: 0.52 }
            }
        }
        Item {
            visible: stateGlyph.variant === "project"
            anchors.fill: parent
            Shape {
                antialiasing: true
                preferredRendererType: Shape.CurveRenderer
                width: 32
                height: 32
                anchors.centerIn: parent
                scale: 0.72
                ShapePath {
                    strokeColor: stateGlyph.tone
                    strokeWidth: 2.2
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    fillColor: "transparent"
                    PathSvg { path: "M11 7 H21 Q23 7 23 9 V25 Q23 27 21 27 H11 Q9 27 9 25 V9 Q9 7 11 7 Z M13 5 H19 V9 H13 Z M12.5 17 L15.5 20 L20 14.5" }
                }
            }
        }
        Item {
            visible: stateGlyph.variant === "terminal"
            anchors.fill: parent
            Shape {
                antialiasing: true
                preferredRendererType: Shape.CurveRenderer
                width: 32
                height: 32
                anchors.centerIn: parent
                scale: 0.72
                ShapePath {
                    strokeColor: stateGlyph.tone
                    strokeWidth: 2.2
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    fillColor: "transparent"
                    PathSvg { path: "M8 6 H24 Q27 6 27 9 V23 Q27 26 24 26 H8 Q5 26 5 23 V9 Q5 6 8 6 Z M11 12 L16 16.5 L11 21 M18 21 H22" }
                }
            }
        }
        Item {
            visible: stateGlyph.variant === "source"
            anchors.fill: parent
            Rectangle { x: 24; y: 15; width: 2; height: 21; radius: 1; color: stateGlyph.tone }
            Rectangle { x: 15; y: 20; width: 20; height: 2; radius: 1; color: stateGlyph.tone }
            Rectangle { x: 15; y: 31; width: 20; height: 2; radius: 1; color: stateGlyph.tone }
            Repeater {
                model: 3
                delegate: Rectangle {
                    required property int index
                    x: index === 0 ? 12 : 31
                    y: 17 + index * 8
                    width: 7; height: 7; radius: 3.5
                    color: (root.darkMode ? root.nightSurface : "#f9faff")
                    border.width: 1.6; border.color: stateGlyph.tone
                }
            }
            Rectangle { x: 22; y: 12; width: 6; height: 6; radius: 3; color: stateGlyph.tone }
        }
        Item {
            visible: stateGlyph.variant === "chart"
            anchors.fill: parent
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 14
                spacing: 3
                Repeater {
                    model: [8, 14, 20]
                    delegate: Rectangle {
                        required property int modelData
                        width: 5
                        height: modelData
                        radius: 2
                        color: stateGlyph.tone
                        opacity: 0.86
                        transformOrigin: Item.Bottom
                        SequentialAnimation on scale {
                            running: stateGlyph.animate && stateGlyph.visible && root.sceneRunning
                                && !root.reducedMotion && !root.softwareOpenGLRenderer
                            loops: Animation.Infinite
                            NumberAnimation { from: 0.76; to: 1; duration: 680; easing.type: Easing.InOutSine }
                            NumberAnimation { from: 1; to: 0.76; duration: 680; easing.type: Easing.InOutSine }
                        }
                    }
                }
            }
            Rectangle { x: 13; y: 36; width: 26; height: 1.5; radius: 1; color: stateGlyph.tone; opacity: 0.55 }
        }
        Item {
            visible: stateGlyph.variant === "recovery"
            anchors.fill: parent
            Rectangle {
                x: 15; y: 15; width: 22; height: 22; radius: 11
                color: (root.darkMode ? root.nightSurface : "#f9faff"); border.width: 1.6; border.color: stateGlyph.tone
            }
            Rectangle { x: 20; y: 25; width: 6; height: 1.8; radius: 1; rotation: 45; color: stateGlyph.tone }
            Rectangle { x: 24; y: 23; width: 9; height: 1.8; radius: 1; rotation: -48; color: stateGlyph.tone }
        }
        Item {
            visible: stateGlyph.variant === "generic"
            anchors.fill: parent
            Rectangle { x: 15; y: 15; width: 22; height: 22; radius: 11; color: "transparent"; border.width: 1.6; border.color: stateGlyph.tone }
            Rectangle {
                x: 23; y: 23; width: 6; height: 6; radius: 3; color: stateGlyph.tone
                SequentialAnimation on scale {
                    running: stateGlyph.animate && stateGlyph.visible && root.sceneRunning
                        && !root.reducedMotion && !root.softwareOpenGLRenderer
                    loops: Animation.Infinite
                    NumberAnimation { from: 0.84; to: 1.08; duration: 720; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1.08; to: 0.84; duration: 720; easing.type: Easing.InOutSine }
                }
            }
        }
    }

    // Manager marks are drawn in QML Canvas at their final size. They replace
    // letter badges with small, crisp vector symbols across the hero scene.
    component ManagerGlyph: Item {
        id: managerGlyph
        property string manager: "generic"
        property color accent: root.indigo
        property color markColor: (root.darkMode ? root.nightSurface : "#ffffff")
        property bool facetedPackage: false

        Canvas {
            id: managerGlyphCanvas
            objectName: "managerGlyphCanvas"
            onVisibleChanged: if (visible) requestPaint()
            anchors.fill: parent
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            Connections {
                target: managerGlyph
                function onManagerChanged() { managerGlyphCanvas.requestPaint() }
                function onAccentChanged() { managerGlyphCanvas.requestPaint() }
                function onMarkColorChanged() { managerGlyphCanvas.requestPaint() }
                function onFacetedPackageChanged() { managerGlyphCanvas.requestPaint() }
            }
            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                var w = width
                var h = height
                if (w <= 0 || h <= 0)
                    return
                var s = Math.min(w, h)
                var cx = w / 2
                var cy = h / 2
                ctx.strokeStyle = managerGlyph.markColor
                ctx.fillStyle = managerGlyph.markColor
                ctx.lineWidth = Math.max(1.6, s * 0.075)
                ctx.lineCap = "round"
                ctx.lineJoin = "round"

                if (managerGlyph.manager === "agent") {
                    let cardX = cx - s * 0.30
                    let cardY = cy - s * 0.23
                    let cardW = s * 0.60
                    let cardH = s * 0.46
                    let cardR = s * 0.08
                    ctx.beginPath()
                    ctx.moveTo(cardX + cardR, cardY)
                    ctx.lineTo(cardX + cardW - cardR, cardY)
                    ctx.quadraticCurveTo(cardX + cardW, cardY,
                                         cardX + cardW, cardY + cardR)
                    ctx.lineTo(cardX + cardW, cardY + cardH - cardR)
                    ctx.quadraticCurveTo(cardX + cardW, cardY + cardH,
                                         cardX + cardW - cardR, cardY + cardH)
                    ctx.lineTo(cardX + cardR, cardY + cardH)
                    ctx.quadraticCurveTo(cardX, cardY + cardH,
                                         cardX, cardY + cardH - cardR)
                    ctx.lineTo(cardX, cardY + cardR)
                    ctx.quadraticCurveTo(cardX, cardY,
                                         cardX + cardR, cardY)
                    ctx.closePath()
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.15, cy - s * 0.055)
                    ctx.lineTo(cx - s * 0.035, cy + s * 0.04)
                    ctx.lineTo(cx - s * 0.15, cy + s * 0.13)
                    ctx.moveTo(cx + s * 0.04, cy + s * 0.13)
                    ctx.lineTo(cx + s * 0.18, cy + s * 0.13)
                    ctx.stroke()
                } else if (managerGlyph.manager === "pacman") {
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.30, cy + s * 0.27)
                    ctx.lineTo(cx, cy - s * 0.31)
                    ctx.lineTo(cx + s * 0.30, cy + s * 0.27)
                    ctx.moveTo(cx - s * 0.17, cy + s * 0.27)
                    ctx.lineTo(cx, cy - s * 0.035)
                    ctx.lineTo(cx + s * 0.17, cy + s * 0.27)
                    ctx.moveTo(cx - s * 0.10, cy + s * 0.075)
                    ctx.lineTo(cx + s * 0.10, cy + s * 0.075)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(cx, cy - s * 0.31, s * 0.024, 0,
                            Math.PI * 2)
                    ctx.fill()
                } else if (managerGlyph.manager === "flatpak") {
                    ctx.beginPath()
                    ctx.moveTo(cx, cy - s * 0.31)
                    ctx.lineTo(cx + s * 0.29, cy - s * 0.15)
                    ctx.lineTo(cx + s * 0.29, cy + s * 0.18)
                    ctx.lineTo(cx, cy + s * 0.33)
                    ctx.lineTo(cx - s * 0.29, cy + s * 0.18)
                    ctx.lineTo(cx - s * 0.29, cy - s * 0.15)
                    ctx.closePath()
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.29, cy - s * 0.15)
                    ctx.lineTo(cx, cy + s * 0.015)
                    ctx.lineTo(cx + s * 0.29, cy - s * 0.15)
                    ctx.moveTo(cx, cy + s * 0.015)
                    ctx.lineTo(cx, cy + s * 0.33)
                    ctx.stroke()
                } else if (managerGlyph.manager === "npm") {
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.30, cy - s * 0.20)
                    ctx.lineTo(cx + s * 0.30, cy - s * 0.20)
                    ctx.lineTo(cx + s * 0.30, cy + s * 0.20)
                    ctx.lineTo(cx - s * 0.30, cy + s * 0.20)
                    ctx.closePath()
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.12, cy - s * 0.04)
                    ctx.lineTo(cx - s * 0.12, cy + s * 0.13)
                    ctx.moveTo(cx + s * 0.04, cy - s * 0.04)
                    ctx.lineTo(cx + s * 0.04, cy + s * 0.13)
                    ctx.moveTo(cx + s * 0.04, cy - s * 0.04)
                    ctx.lineTo(cx + s * 0.18, cy - s * 0.04)
                    ctx.lineTo(cx + s * 0.18, cy + s * 0.13)
                    ctx.stroke()
                } else if (managerGlyph.manager === "python") {
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.24, cy - s * 0.08)
                    ctx.bezierCurveTo(cx - s * 0.24, cy - s * 0.29,
                                      cx + s * 0.12, cy - s * 0.31,
                                      cx + s * 0.12, cy - s * 0.12)
                    ctx.lineTo(cx + s * 0.12, cy + s * 0.05)
                    ctx.bezierCurveTo(cx + s * 0.12, cy + s * 0.26,
                                      cx - s * 0.24, cy + s * 0.28,
                                      cx - s * 0.24, cy + s * 0.09)
                    ctx.moveTo(cx + s * 0.24, cy + s * 0.08)
                    ctx.bezierCurveTo(cx + s * 0.24, cy + s * 0.29,
                                      cx - s * 0.12, cy + s * 0.31,
                                      cx - s * 0.12, cy + s * 0.12)
                    ctx.lineTo(cx - s * 0.12, cy - s * 0.05)
                    ctx.bezierCurveTo(cx - s * 0.12, cy - s * 0.26,
                                      cx + s * 0.24, cy - s * 0.28,
                                      cx + s * 0.24, cy - s * 0.09)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(cx - s * 0.05, cy - s * 0.20, s * 0.022, 0, Math.PI * 2)
                    ctx.arc(cx + s * 0.05, cy + s * 0.20, s * 0.022, 0, Math.PI * 2)
                    ctx.fillStyle = managerGlyph.accent
                    ctx.fill()
                } else if (managerGlyph.manager === "uv") {
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.28, cy - s * 0.22)
                    ctx.lineTo(cx - s * 0.28, cy + s * 0.10)
                    ctx.quadraticCurveTo(cx - s * 0.28, cy + s * 0.29,
                                         cx - s * 0.08, cy + s * 0.29)
                    ctx.quadraticCurveTo(cx + s * 0.10, cy + s * 0.29,
                                         cx + s * 0.10, cy + s * 0.10)
                    ctx.lineTo(cx + s * 0.10, cy - s * 0.22)
                    ctx.moveTo(cx + s * 0.04, cy - s * 0.22)
                    ctx.lineTo(cx + s * 0.27, cy + s * 0.28)
                    ctx.lineTo(cx + s * 0.44, cy - s * 0.08)
                    ctx.stroke()
                } else if (managerGlyph.manager === "pnpm") {
                    ctx.beginPath()
                    ctx.moveTo(cx - s * 0.18, cy - s * 0.16)
                    ctx.lineTo(cx + s * 0.17, cy - s * 0.02)
                    ctx.lineTo(cx - s * 0.15, cy + s * 0.18)
                    ctx.moveTo(cx + s * 0.17, cy - s * 0.02)
                    ctx.lineTo(cx + s * 0.18, cy + s * 0.22)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(cx - s * 0.20, cy - s * 0.18, s * 0.10, 0, Math.PI * 2)
                    ctx.arc(cx + s * 0.20, cy - s * 0.02, s * 0.10, 0, Math.PI * 2)
                    ctx.arc(cx - s * 0.17, cy + s * 0.22, s * 0.10, 0, Math.PI * 2)
                    ctx.arc(cx + s * 0.19, cy + s * 0.24, s * 0.085, 0, Math.PI * 2)
                    ctx.fill()
                } else if (managerGlyph.manager === "bun") {
                    ctx.beginPath()
                    ctx.moveTo(cx + s * 0.12, cy - s * 0.34)
                    ctx.bezierCurveTo(cx + s * 0.18, cy - s * 0.10,
                                      cx + s * 0.34, cy - s * 0.04,
                                      cx + s * 0.28, cy + s * 0.16)
                    ctx.bezierCurveTo(cx + s * 0.21, cy + s * 0.36,
                                      cx - s * 0.22, cy + s * 0.37,
                                      cx - s * 0.28, cy + s * 0.12)
                    ctx.bezierCurveTo(cx - s * 0.34, cy - s * 0.08,
                                      cx - s * 0.13, cy - s * 0.21,
                                      cx - s * 0.06, cy - s * 0.34)
                    ctx.bezierCurveTo(cx - s * 0.03, cy - s * 0.16,
                                      cx + s * 0.04, cy - s * 0.08,
                                      cx + s * 0.12, cy - s * 0.34)
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(cx, cy + s * 0.14, s * 0.095, 0, Math.PI * 2)
                    ctx.stroke()
                } else if (managerGlyph.manager === "package" && managerGlyph.facetedPackage) {
                    // The approved manual-install mark is a faceted package,
                    // not a vendor logo or a statement of source trust.
                    function face(points, upper, lower) {
                        const shade = ctx.createLinearGradient(0, cy - s * 0.47,
                                                               0, cy + s * 0.47)
                        shade.addColorStop(0, upper)
                        shade.addColorStop(1, lower)
                        ctx.fillStyle = shade
                        ctx.beginPath()
                        ctx.moveTo(points[0][0], points[0][1])
                        for (let i = 1; i < points.length; ++i)
                            ctx.lineTo(points[i][0], points[i][1])
                        ctx.closePath()
                        ctx.fill()
                    }
                    const top = [cx, cy - s * 0.47]
                    const left = [cx - s * 0.43, cy - s * 0.24]
                    const right = [cx + s * 0.43, cy - s * 0.24]
                    const middle = [cx, cy - s * 0.02]
                    const lowerLeft = [cx - s * 0.43, cy + s * 0.25]
                    const lowerRight = [cx + s * 0.43, cy + s * 0.25]
                    const bottom = [cx, cy + s * 0.47]
                    face([top, right, middle, left], "#101820", "#020609")
                    face([left, middle, bottom, lowerLeft], "#252f38", "#070d14")
                    face([left, [left[0] + s * 0.07, left[1] + s * 0.03],
                          [lowerLeft[0] + s * 0.07, lowerLeft[1] - s * 0.01], lowerLeft],
                         "#b6c2ca", "#71828e")
                    face([middle, right, lowerRight, bottom], "#32d7ff", "#0862c8")
                    ctx.strokeStyle = "#c6eeff"
                    ctx.lineWidth = Math.max(0.65, s * 0.022)
                    ctx.beginPath()
                    ctx.moveTo(left[0], left[1])
                    ctx.lineTo(middle[0], middle[1])
                    ctx.lineTo(right[0], right[1])
                    ctx.moveTo(middle[0], middle[1])
                    ctx.lineTo(bottom[0], bottom[1])
                    ctx.stroke()
                } else if (managerGlyph.manager === "package"
                           || managerGlyph.manager === "pipx"
                           || managerGlyph.manager === "rpm"
                           || managerGlyph.manager === "dpkg"
                           || managerGlyph.manager === "apt") {
                    function packageBox(x, y, size) {
                        ctx.beginPath()
                        ctx.moveTo(x, y + size * 0.24)
                        ctx.lineTo(x + size * 0.5, y)
                        ctx.lineTo(x + size, y + size * 0.24)
                        ctx.lineTo(x + size, y + size * 0.78)
                        ctx.lineTo(x + size * 0.5, y + size)
                        ctx.lineTo(x, y + size * 0.78)
                        ctx.closePath()
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.moveTo(x, y + size * 0.24)
                        ctx.lineTo(x + size * 0.5, y + size * 0.50)
                        ctx.lineTo(x + size, y + size * 0.24)
                        ctx.moveTo(x + size * 0.5, y + size * 0.50)
                        ctx.lineTo(x + size * 0.5, y + size)
                        ctx.stroke()
                    }
                    if (managerGlyph.manager === "pipx") {
                        packageBox(cx - s * 0.30, cy - s * 0.28, s * 0.48)
                        packageBox(cx - s * 0.18, cy - s * 0.04, s * 0.48)
                    } else {
                        packageBox(cx - s * 0.30, cy - s * 0.30, s * 0.60)
                    }
                } else if (managerGlyph.manager === "mise") {
                    for (let key = 0; key < 3; ++key) {
                        let ky = cy + (key - 1) * s * 0.19
                        ctx.beginPath()
                        ctx.arc(cx - s * 0.20, ky, s * 0.055, 0, Math.PI * 2)
                        ctx.stroke()
                        ctx.beginPath()
                        ctx.moveTo(cx - s * 0.145, ky)
                        ctx.lineTo(cx + s * 0.24, ky)
                        ctx.lineTo(cx + s * 0.24, ky + (key === 1 ? s * 0.06 : 0))
                        ctx.stroke()
                    }
                } else if (managerGlyph.manager === "desktop") {
                    let monitorX = cx - s * 0.32
                    let monitorY = cy - s * 0.24
                    let monitorW = s * 0.64
                    let monitorH = s * 0.43
                    let corner = s * 0.07
                    ctx.beginPath()
                    ctx.moveTo(monitorX + corner, monitorY)
                    ctx.lineTo(monitorX + monitorW - corner, monitorY)
                    ctx.quadraticCurveTo(monitorX + monitorW, monitorY,
                                         monitorX + monitorW, monitorY + corner)
                    ctx.lineTo(monitorX + monitorW, monitorY + monitorH - corner)
                    ctx.quadraticCurveTo(monitorX + monitorW, monitorY + monitorH,
                                         monitorX + monitorW - corner, monitorY + monitorH)
                    ctx.lineTo(monitorX + corner, monitorY + monitorH)
                    ctx.quadraticCurveTo(monitorX, monitorY + monitorH,
                                         monitorX, monitorY + monitorH - corner)
                    ctx.lineTo(monitorX, monitorY + corner)
                    ctx.quadraticCurveTo(monitorX, monitorY,
                                         monitorX + corner, monitorY)
                    ctx.closePath()
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.moveTo(cx, monitorY + monitorH)
                    ctx.lineTo(cx, cy + s * 0.28)
                    ctx.moveTo(cx - s * 0.17, cy + s * 0.28)
                    ctx.lineTo(cx + s * 0.17, cy + s * 0.28)
                    ctx.stroke()
                } else {
                    ctx.beginPath()
                    for (let tooth = 0; tooth < 24; ++tooth) {
                        let a = Math.PI * 2 * tooth / 24
                        let radius = tooth % 3 === 0 ? s * 0.32
                            : tooth % 3 === 1 ? s * 0.32 : s * 0.24
                        let px = cx + Math.cos(a) * radius
                        let py = cy + Math.sin(a) * radius
                        if (tooth === 0)
                            ctx.moveTo(px, py)
                        else
                            ctx.lineTo(px, py)
                    }
                    ctx.closePath()
                    ctx.stroke()
                    ctx.beginPath()
                    ctx.arc(cx, cy, s * 0.105, 0, Math.PI * 2)
                    ctx.stroke()
                }
            }
        }
    }

    component InventoryColumns: Menu {
        margins: 8
        MenuItem { text: "渠道候选版本"; checkable: true; checked: root.showLatestVersionColumn; onTriggered: root.showLatestVersionColumn = checked }
        MenuItem { text: "来源 / 管理器"; checkable: true; checked: root.showSourceColumn; onTriggered: root.showSourceColumn = checked }
        MenuItem { text: "安装实例"; checkable: true; checked: root.showInstanceColumn; onTriggered: root.showInstanceColumn = checked }
        MenuItem { text: "更新状态"; checkable: true; checked: root.showStatusColumn; onTriggered: root.showStatusColumn = checked }
        MenuItem { text: "风险"; checkable: true; checked: root.showRiskColumn; onTriggered: root.showRiskColumn = checked }
        MenuItem { text: "最后检查"; checkable: true; checked: root.showLastCheckedColumn; onTriggered: root.showLastCheckedColumn = checked }
    }

    component MotionButton: Button {
        id: motionButton
        topPadding: 0
        bottomPadding: 0
        topInset: 0
        bottomInset: 0
        leftInset: 0
        rightInset: 0
        implicitWidth: Math.max(80, contentItem.implicitWidth + 24)
        implicitHeight: 34
        leftPadding: 12
        rightPadding: 12
        hoverEnabled: true
        readonly property int motionTransitionDuration: root.reducedMotion ? 0 : 165
        scale: !enabled || root.reducedMotion ? 1.0 : down ? 0.965 : hovered ? 1.024 : 1.0
        Behavior on scale {
            NumberAnimation {
                duration: motionButton.motionTransitionDuration
                easing.type: Easing.OutBack
            }
        }
        transform: Translate {
            y: root.reducedMotion ? 0 : motionButton.down ? 1 : motionButton.hovered ? -1 : 0
            Behavior on y {
                NumberAnimation {
                    duration: root.reducedMotion ? 0 : 130
                    easing.type: Easing.OutCubic
                }
            }
        }
        background: Rectangle {
            radius: 11
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: !motionButton.enabled ? (root.darkMode ? root.nightSurface : "#f0f2fa")
                        : motionButton.highlighted
                            ? (motionButton.down ? "#5142df" : "#6857f2")
                            : motionButton.down ? (root.darkMode ? root.nightInset : "#e5e8ff")
                            : motionButton.hovered ? (root.darkMode ? root.nightSurface : "#f5f4ff") : (root.darkMode ? root.nightSurface : "#fafbff")
                    Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                }
                GradientStop {
                    position: 1.0
                    color: !motionButton.enabled ? (root.darkMode ? root.nightInset : "#e9edf8")
                        : motionButton.highlighted
                            ? (motionButton.down ? "#426cdd" : "#5d73f5")
                            : motionButton.down ? (root.darkMode ? root.nightInset : "#dff4ff")
                            : motionButton.hovered ? (root.darkMode ? root.nightSurface : "#edf8ff") : (root.darkMode ? root.nightSurface : "#edf1ff")
                    Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                }
            }
            border.width: motionButton.activeFocus ? 2 : 1
            border.color: motionButton.activeFocus ? root.cyan
                : motionButton.highlighted ? "#8e86ff" : motionButton.hovered ? "#b7b8f6" : (root.darkMode ? root.nightInset : "#cdd6f2")
            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 130 } }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                height: 2
                radius: 1
                color: motionButton.highlighted ? "#a6f1e9" : root.cyan
                opacity: motionButton.hovered || motionButton.down ? 0.8 : 0
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 120 } }
            }
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: motionButton.highlighted ? "#ffffff" : root.indigo
                opacity: motionButton.down ? 0.10 : 0
                scale: root.reducedMotion ? 1.0 : motionButton.down ? 0.985 : 1.015
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 150 } }
                Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 160; easing.type: Easing.OutCubic } }
            }
        }
        contentItem: LiteralText {
            text: motionButton.text
            font: motionButton.font
            color: !motionButton.enabled ? (root.darkMode ? "#95a5c0" : "#687588")
                : motionButton.highlighted ? "#ffffff" : (root.darkMode ? root.ink : "#263244")
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    component DetailPillButton: MotionButton {
        id: detailPill
        topPadding: 0
        bottomPadding: 0
        font.pixelSize: root.detailRoomyTypography ? 13 : 11
        background: Rectangle {
            radius: height / 2
            color: root.visualReferenceMode && detailPill.highlighted ? (root.darkMode ? root.nightSurface : "#fcfdff")
                 : !detailPill.enabled ? (root.darkMode ? root.nightSurface : "#eaf0f4ff")
                 : detailPill.down ? (root.darkMode ? root.nightInset : "#e4e9ff")
                 : detailPill.highlighted || detailPill.hovered ? (root.darkMode ? root.nightSurface : "#fcfdff") : (root.darkMode ? root.nightSurface : "#eaf0f4ff")
            border.width: detailPill.activeFocus ? 2 : 1
            border.color: detailPill.activeFocus ? root.indigo : (root.darkMode ? root.nightInset : "#e0e6ff")
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
            Rectangle {
                x: 5
                y: 1
                width: parent.width - 10
                height: 1
                radius: 0.5
                color: (root.darkMode ? root.nightSurface : "#d9ffffff")
            }
        }
        contentItem: LiteralText {
            text: detailPill.text
            font.pixelSize: detailPill.font.pixelSize
            font.bold: detailPill.highlighted
            color: !detailPill.enabled && !root.visualReferenceMode ? root.mutedInk
                 : detailPill.highlighted ? root.indigo : "#5063a4"
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    component MotionCheckBox: CheckBox {
        id: motionCheckBox
        hoverEnabled: true
        spacing: 8
        implicitHeight: 30
        indicator: Item {
            width: 18
            height: 18
            x: motionCheckBox.leftPadding
            y: (motionCheckBox.height - height) / 2
            Rectangle {
                anchors.fill: parent
                radius: 5
                color: motionCheckBox.checked ? root.indigo
                    : motionCheckBox.hovered ? (root.darkMode ? root.nightSurface : "#f5fbfa") : (root.darkMode ? root.nightSurface : "#ffffff")
                border.width: motionCheckBox.activeFocus ? 2 : 1
                border.color: motionCheckBox.activeFocus || motionCheckBox.checked
                    ? root.indigo : motionCheckBox.hovered ? "#b7b5f7" : "#aeb9d2"
                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 130 } }
                Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 130 } }
            }
            Rectangle {
                x: 3.1
                y: 8.4
                width: 6.2
                height: 1.7
                radius: 1
                rotation: 45
                color: "white"
                opacity: motionCheckBox.checked ? 1 : 0
                scale: root.reducedMotion || motionCheckBox.checked ? 1 : 0.65
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 100 } }
                Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 140; easing.type: Easing.OutBack } }
            }
            Rectangle {
                x: 6.3
                y: 8.1
                width: 8.2
                height: 1.7
                radius: 1
                rotation: -48
                color: "white"
                opacity: motionCheckBox.checked ? 1 : 0
                scale: root.reducedMotion || motionCheckBox.checked ? 1 : 0.65
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 100 } }
                Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 140; easing.type: Easing.OutBack } }
            }
            Rectangle {
                x: 4
                y: 8
                width: 10
                height: 2
                radius: 1
                color: "white"
                opacity: motionCheckBox.checkState === Qt.PartiallyChecked ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 100 } }
            }
        }
        contentItem: LiteralText {
            text: motionCheckBox.text
            font: motionCheckBox.font
            color: motionCheckBox.enabled ? root.ink : root.mutedInk
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.WordWrap
            leftPadding: motionCheckBox.indicator.width + motionCheckBox.spacing
        }
    }

    component MotionComboBox: ComboBox {
        id: motionComboBox
        hoverEnabled: true
        implicitHeight: 42
        leftPadding: 12
        rightPadding: 34
        contentItem: LiteralText {
            text: motionComboBox.displayText
            font: motionComboBox.font
            color: motionComboBox.enabled ? root.ink : root.mutedInk
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            leftPadding: 1
            rightPadding: 2
        }
        indicator: Item {
            width: 14
            height: 14
            x: motionComboBox.width - width - 12
            y: (motionComboBox.height - height) / 2
            Rectangle {
                width: 6.5
                height: 1.7
                radius: 1
                x: 1
                y: 5
                rotation: 45
                color: motionComboBox.activeFocus ? root.cyan : root.mutedInk
            }
            Rectangle {
                width: 6.5
                height: 1.7
                radius: 1
                x: 5.4
                y: 5
                rotation: -45
                color: motionComboBox.activeFocus ? root.cyan : root.mutedInk
            }
        }
        background: Rectangle {
            radius: 9
            color: !motionComboBox.enabled ? (root.darkMode ? root.nightSurface : "#eef1f5")
                : motionComboBox.activeFocus ? (root.darkMode ? root.nightSurface : "#ffffff")
                : motionComboBox.hovered ? (root.darkMode ? root.nightSurface : "#fbfcff") : (root.darkMode ? root.nightSurface : "#ffffff")
            border.width: motionComboBox.activeFocus ? 2 : 1
            border.color: motionComboBox.activeFocus ? root.cyan
                : motionComboBox.hovered ? "#b9c7d8" : root.line
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 140 } }
        }
    }

    component MotionRadioButton: RadioButton {
        id: motionRadioButton
        hoverEnabled: true
        spacing: 8
        implicitHeight: 22
        indicator: Item {
            width: 18
            height: 18
            x: motionRadioButton.leftPadding
            y: (motionRadioButton.height - height) / 2
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: motionRadioButton.hovered ? (root.darkMode ? root.nightSurface : "#f2faf9") : (root.darkMode ? root.nightSurface : "#ffffff")
                border.width: motionRadioButton.activeFocus ? 2 : 1
                border.color: motionRadioButton.activeFocus || motionRadioButton.checked
                    ? root.cyan : "#aeb9c8"
                Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 130 } }
            }
            Rectangle {
                width: 8
                height: 8
                radius: 4
                anchors.centerIn: parent
                color: root.cyan
                opacity: motionRadioButton.checked ? 1 : 0
                scale: root.reducedMotion || motionRadioButton.checked ? 1 : 0.5
                Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 110 } }
                Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 140; easing.type: Easing.OutBack } }
            }
        }
        contentItem: LiteralText {
            text: motionRadioButton.text
            font: motionRadioButton.font
            color: motionRadioButton.enabled ? root.ink : root.mutedInk
            verticalAlignment: Text.AlignVCenter
            leftPadding: motionRadioButton.indicator.width + motionRadioButton.spacing
        }
    }

    component MotionSpinBox: SpinBox {
        id: motionSpinBox
        hoverEnabled: true
        implicitHeight: 40
        leftPadding: 10
        rightPadding: 54
        contentItem: TextInput {
            text: motionSpinBox.displayText
            font: motionSpinBox.font
            color: motionSpinBox.enabled ? root.ink : root.mutedInk
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            readOnly: !motionSpinBox.editable
            validator: motionSpinBox.validator
            inputMethodHints: Qt.ImhFormattedNumbersOnly
        }
        background: Rectangle {
            radius: 9
            color: !motionSpinBox.enabled ? (root.darkMode ? root.nightSurface : "#eef1f5")
                : motionSpinBox.activeFocus ? (root.darkMode ? root.nightSurface : "#ffffff")
                : motionSpinBox.hovered ? (root.darkMode ? root.nightSurface : "#fbfcff") : (root.darkMode ? root.nightSurface : "#ffffff")
            border.width: motionSpinBox.activeFocus ? 2 : 1
            border.color: motionSpinBox.activeFocus ? root.cyan
                : motionSpinBox.hovered ? "#b9c7d8" : root.line
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 140 } }
        }
        up.indicator: Rectangle {
            x: motionSpinBox.width - width - 1
            y: 1
            width: 25
            height: (motionSpinBox.height - 2) / 2
            radius: 6
            color: !motionSpinBox.enabled ? (root.darkMode ? root.nightSurface : "#eef1f5")
                : motionSpinBox.up.pressed ? (root.darkMode ? root.nightInset : "#dfe4ff")
                : motionSpinBox.up.hovered ? (root.darkMode ? root.nightSurface : "#f0f7ff") : "transparent"
            LiteralText { anchors.centerIn: parent; text: "+"; color: root.mutedInk; font.pixelSize: 13; font.bold: true }
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 100 } }
        }
        down.indicator: Rectangle {
            x: motionSpinBox.width - width - 1
            y: motionSpinBox.height / 2
            width: 25
            height: (motionSpinBox.height - 2) / 2
            radius: 6
            color: !motionSpinBox.enabled ? (root.darkMode ? root.nightSurface : "#eef1f5")
                : motionSpinBox.down.pressed ? (root.darkMode ? root.nightInset : "#dfe4ff")
                : motionSpinBox.down.hovered ? (root.darkMode ? root.nightSurface : "#f0f7ff") : "transparent"
            LiteralText { anchors.centerIn: parent; text: "−"; color: root.mutedInk; font.pixelSize: 14; font.bold: true }
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 100 } }
        }
    }

    component MotionToolButton: ToolButton {
        id: motionToolButton
        topInset: 0
        bottomInset: 0
        leftInset: 0
        rightInset: 0
        hoverEnabled: true
        readonly property int motionTransitionDuration: root.reducedMotion ? 0 : 120
        scale: !enabled || root.reducedMotion ? 1.0 : down ? 0.975 : hovered ? 1.015 : 1.0
        Behavior on scale {
            NumberAnimation {
                duration: motionToolButton.motionTransitionDuration
                easing.type: Easing.OutCubic
            }
        }
        background: Rectangle {
            radius: 8
            color: motionToolButton.down ? (root.darkMode ? root.nightInset : "#e0e3ff")
                 : motionToolButton.hovered ? (root.darkMode ? root.nightSurface : "#f0efff") : "transparent"
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 100 } }
        }
    }

    component MotionSwitch: Switch {
        id: motionSwitch
        implicitWidth: 58
        implicitHeight: 30
        hoverEnabled: true
        Accessible.name: text
        indicator: Item {
            width: 46
            height: 26
            x: motionSwitch.leftPadding
            y: (motionSwitch.height - height) / 2
            Rectangle {
                anchors.fill: parent
                radius: height / 2
        color: motionSwitch.checked ? root.indigo : (root.darkMode ? root.nightInset : "#e4e8f6")
                border.width: motionSwitch.activeFocus ? 2 : 1
                border.color: motionSwitch.activeFocus ? root.cyan
                    : motionSwitch.checked ? root.indigo : "#aeb9d2"
                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 150 } }
                Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 150 } }
            }
            Rectangle {
                width: 20
                height: 20
                y: 3
                x: motionSwitch.checked ? 23 : 3
                radius: 10
                color: motionSwitch.enabled ? (root.darkMode ? root.nightSurface : "#ffffff") : (root.darkMode ? root.nightSurface : "#f4f5f7")
                border.width: 1
                border.color: motionSwitch.checked ? (root.darkMode ? root.nightInset : "#e4f4f2") : "#c7cdd7"
                Behavior on x { NumberAnimation { duration: root.reducedMotion ? 0 : 170; easing.type: Easing.OutCubic } }
                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 130 } }
            }
        }
        contentItem: Item { }
    }

    component MotionTextField: TextField {
        id: motionTextField
        hoverEnabled: true
        implicitHeight: 44
        leftPadding: 14
        rightPadding: 14
        font.pixelSize: 13
        color: root.ink
        palette.placeholderText: root.mutedInk
        background: Rectangle {
            radius: 9
            color: motionTextField.activeFocus ? (root.darkMode ? root.nightSurface : "#ffffff")
                : motionTextField.hovered ? (root.darkMode ? root.nightSurface : "#fbfcff") : (root.darkMode ? root.nightSurface : "#f8faff")
            border.width: motionTextField.activeFocus ? 2 : 1
            border.color: motionTextField.activeFocus ? root.indigo
                : motionTextField.hovered ? "#b9c7e7" : root.line
            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 140 } }
            Rectangle {
                x: 14
                y: parent.height - height - 1
                width: motionTextField.activeFocus ? parent.width - 28 : 0
                height: 2
                radius: 1
                color: root.cyan
                Behavior on width { NumberAnimation { duration: root.reducedMotion ? 0 : 170; easing.type: Easing.OutCubic } }
            }
        }
    }

    component MotionAccentLine: Rectangle {
        property color accentColor: "#0e9fa6"
        property bool motionEnabled: true
        width: 38
        height: 3
        radius: 2
        color: accentColor
        transformOrigin: Item.Center
        SequentialAnimation on scale {
            running: motionEnabled && !root.softwareOpenGLRenderer
            loops: Animation.Infinite
            NumberAnimation { from: 0.88; to: 1.0; duration: 780; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1.0; to: 0.88; duration: 780; easing.type: Easing.InOutSine }
        }
    }

    component NavGlyph: Item {
        id: navGlyph
        objectName: "navGlyph_" + pageId
        property string pageId: ""
        property color stroke: (root.darkMode ? root.ink : "#344185")
        property bool active: false
        property bool opticalAligned: true
        readonly property bool useOpticalOffset: opticalAligned && !root.compactSidebar
        readonly property string iconSource: pageId === "workbench"
            ? Qt.resolvedUrl(active || root.darkMode ? "assets/nav/nav_icon_workbench_active.svg"
                                   : "assets/nav/nav_icon_workbench.svg") : ""
        // Continuous native strokes keep the approved navigation symbols
        // without retaining the old half-pixel staircase contours.
        readonly property string vectorPath: ({
            "software-list": "M8 5H25Q27 5 27 7V25Q27 27 25 27H7Q5 27 5 25V7Q5 5 8 5Z M15 5V27 M5 15H27 M9 20V24 M7 22H11 M20 10H23",
            "agents": "M16 3Q10 8 8 16L16 24L24 16Q22 8 16 3Z M16 10A2.5 2.5 0 1 0 16 15A2.5 2.5 0 1 0 16 10Z M8 19Q4 20 5 27Q10 28 11 23 M24 19Q28 20 27 27Q22 28 21 23 M15 27H17",
            "updates": "M24 8A11 11 0 1 0 27 17 M25 3V10H18 M16 10V17H21",
            "sources": "M15 3.5Q16 3 17 3.5L26 8.5Q27 9 27 10.5V22Q27 23 26 23.5L17 28.5Q16 29 15 28.5L6 23.5Q5 23 5 22V10.5Q5 9 6 8.5Z M16 11A5 5 0 1 0 16 21A5 5 0 1 0 16 11Z",
            "insights": "M16 4A3.3 3.3 0 1 0 16 10.6A3.3 3.3 0 1 0 16 4Z M11 19V17Q11 13.5 14 13.5M18 13.5Q21 13.5 21 17V19 M7 16A2.5 2.5 0 1 0 7 21A2.5 2.5 0 1 0 7 16Z M25 16A2.5 2.5 0 1 0 25 21A2.5 2.5 0 1 0 25 16Z M2 28V26Q2 23 5 23H9Q12 23 12 26V28 M20 28V26Q20 23 23 23H27Q30 23 30 26V28 M14 26H18",
            "recovery": "M16 4.5L26 8V18Q25.5 23.5 16 27.5Q6.5 23.5 6 18V8Z M16 11L21 14V20L16 23L11 20V14Z M11 14L16 17L21 14 M16 17V23",
            "settings": "M25.754 13.018 L28.840 13.966 L28.840 18.034 L25.754 18.982 L25.006 20.789 L26.517 23.641 L23.641 26.517 L20.789 25.006 L18.982 25.754 L18.034 28.840 L13.966 28.840 L13.018 25.754 L11.211 25.006 L8.359 26.517 L5.483 23.641 L6.994 20.789 L6.246 18.982 L3.160 18.034 L3.160 13.966 L6.246 13.018 L6.994 11.211 L5.483 8.359 L8.359 5.483 L11.211 6.994 L13.018 6.246 L13.966 3.160 L18.034 3.160 L18.982 6.246 L20.789 6.994 L23.641 5.483 L26.517 8.359 L25.006 11.211Z M16 11.5A4.5 4.5 0 1 0 16 20.5A4.5 4.5 0 1 0 16 11.5Z"
        })[pageId] || ""
        // Optical ink bounds, measured against the approved 1672px frame.
        // Compact navigation centers the marks within its icon-only slots.
        readonly property var opticalProfile: ({
            "software-list": { size: 0.96, x: 2.5, y: -1.5, compactY: 0 },
            "agents": { size: 0.92, x: 2.5, y: 0, compactY: 0.92 },
            "updates": { size: 0.94, x: 2.5, y: 1, compactY: 0.94 },
            "sources": { size: 0.90, x: 3, y: 0.5, compactY: 0 },
            "insights": { size: 0.82, x: 3, y: -3, compactY: 0 },
            "recovery": { size: 0.97, x: 3, y: -2.5, compactY: 0 },
            "settings": { size: 0.84, x: 2.5, y: 0, compactY: 0 }
        })[pageId] || { size: 1, x: 0, y: 0, compactY: 0 }
        width: 20
        height: 20
        scale: active && !root.reducedMotion ? 1.08 : 1
        Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 180; easing.type: Easing.OutCubic } }
        Image {
            objectName: "navigationArtwork_" + navGlyph.pageId
            anchors.centerIn: parent
            width: 32
            height: 32
            anchors.horizontalCenterOffset: navGlyph.useOpticalOffset ? 2.5 : 0
            anchors.verticalCenterOffset: navGlyph.useOpticalOffset ? -1.5 : 0
            source: navGlyph.iconSource
            sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * 2),
                                Math.ceil(height * Screen.devicePixelRatio * 2))
            visible: navGlyph.pageId === "workbench"
            fillMode: Image.PreserveAspectFit
            mipmap: true
        }
        Shape {
            objectName: "navigationVector_" + navGlyph.pageId
            antialiasing: true
            preferredRendererType: Shape.CurveRenderer
            visible: navGlyph.vectorPath.length > 0
            width: 32
            height: 32
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: navGlyph.useOpticalOffset ? navGlyph.opticalProfile.x : 0
            anchors.verticalCenterOffset: navGlyph.opticalAligned
                ? (root.compactSidebar ? navGlyph.opticalProfile.compactY : navGlyph.opticalProfile.y) : 0
            scale: navGlyph.opticalProfile.size
            ShapePath {
                strokeColor: navGlyph.stroke
                strokeWidth: 2.2
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                fillColor: "transparent"
                PathSvg { path: navGlyph.vectorPath }
            }
        }
    }

    component AgentMetricGlyph: Item {
        id: agentMetricGlyph
        property string glyphId: ""
        property color stroke: root.indigo
        readonly property string vectorPath: ({
            "instances": "M16 4 L27 10 V22 L16 28 L5 22 V10 Z M5 10 L16 16 L27 10 M16 16 V28",
            "managers": "M16 11 A5 5 0 1 0 16 21 A5 5 0 1 0 16 11 Z M16 4 V7 M16 25 V28 M4 16 H7 M25 16 H28 M7.5 7.5 L9.6 9.6 M22.4 22.4 L24.5 24.5 M24.5 7.5 L22.4 9.6 M9.6 22.4 L7.5 24.5",
            "commands": "M7 6 H25 Q27 6 27 8 V24 Q27 26 25 26 H7 Q5 26 5 24 V8 Q5 6 7 6 Z M10 12 L14 16 L10 20 M16 20 H22",
            "multi": "M16 4 L28 10 L16 16 L4 10 Z M4 16 L16 22 L28 16 M4 22 L16 28 L28 22",
            "path": "M16 5 L28 26 H4 Z M16 12 V18 M16 21.5 V22.5"
        })[glyphId] || ""
        width: 22
        height: 22
        Shape {
            antialiasing: true
            preferredRendererType: Shape.CurveRenderer
            visible: agentMetricGlyph.vectorPath.length > 0
            width: 32
            height: 32
            anchors.centerIn: parent
            scale: agentMetricGlyph.width / 32
            ShapePath {
                strokeColor: agentMetricGlyph.stroke
                strokeWidth: 2.4
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                fillColor: "transparent"
                PathSvg { path: agentMetricGlyph.vectorPath }
            }
        }
    }

    // Category marks traced from the approved V3.0 filter strip. They are
    // drawn in a 24px box at half scale so the 1.5px strokes and cutouts stay
    // legible at the 12px chip size instead of shrinking the 32px nav glyphs.
    component CategoryGlyph: Item {
        id: categoryGlyph
        property string glyphId: ""
        property color stroke: "#42518f"
        readonly property string vectorPath: ({
            "all": "M5.5 3 H18.5 Q22 3 22 6.5 V17.5 Q22 21 18.5 21 H5.5 Q2 21 2 17.5 V6.5 Q2 3 5.5 3 Z M11.8 6.5 Q12.0 6.0 12.2 6.5 L13.5 9.6 Q13.7 10.1 14.2 10.1 L17.6 10.4 Q18.1 10.4 17.7 10.7 L15.1 13.0 Q14.7 13.3 14.8 13.8 L15.6 17.1 Q15.8 17.6 15.3 17.3 L12.4 15.5 Q12.0 15.2 11.6 15.5 L8.7 17.3 Q8.2 17.6 8.4 17.1 L9.2 13.8 Q9.3 13.3 8.9 13.0 L6.3 10.7 Q5.9 10.4 6.4 10.4 L9.8 10.1 Q10.3 10.1 10.5 9.6 Z",
            "updates": "M19.7 8.8 Q20.1 9.8 21.4 9.9 Q22.6 10.0 22.6 11.6 L22.6 12.4 Q22.6 14.0 21.4 14.1 Q20.1 14.2 19.7 15.2 Q19.3 16.1 20.1 17.1 Q20.9 18.1 19.8 19.2 L19.2 19.8 Q18.1 20.9 17.1 20.1 Q16.1 19.3 15.2 19.7 Q14.2 20.1 14.1 21.4 Q14.0 22.6 12.4 22.6 L11.6 22.6 Q10.0 22.6 9.9 21.4 Q9.8 20.1 8.8 19.7 Q7.9 19.3 6.9 20.1 Q5.9 20.9 4.8 19.8 L4.2 19.2 Q3.1 18.1 3.9 17.1 Q4.7 16.1 4.3 15.2 Q3.9 14.2 2.6 14.1 Q1.4 14.0 1.4 12.4 L1.4 11.6 Q1.4 10.0 2.6 9.9 Q3.9 9.8 4.3 8.8 Q4.7 7.9 3.9 6.9 Q3.1 5.9 4.2 4.8 L4.8 4.2 Q5.9 3.1 6.9 3.9 Q7.9 4.7 8.8 4.3 Q9.8 3.9 9.9 2.6 Q10.0 1.4 11.6 1.4 L12.4 1.4 Q14.0 1.4 14.1 2.6 Q14.2 3.9 15.2 4.3 Q16.1 4.7 17.1 3.9 Q18.1 3.1 19.2 4.2 L19.8 4.8 Q20.9 5.9 20.1 6.9 Q19.3 7.9 19.7 8.8 Z M9.3 12.0 A2.7 2.7 0 1 0 14.7 12.0 A2.7 2.7 0 1 0 9.3 12.0 Z",
            "cli": "M4.4 21 L12 3.4 L19.6 21 M7.7 15.4 H16.3",
            "system": "M20.5 8.8 Q20.9 9.7 21.9 10.0 Q22.9 10.3 22.9 11.3 L22.9 12.7 Q22.9 13.7 21.9 14.0 Q20.9 14.3 20.5 15.2 L20.3 15.7 Q19.9 16.7 20.4 17.5 Q20.9 18.5 20.2 19.2 L19.2 20.2 Q18.5 20.9 17.6 20.4 Q16.7 19.9 15.7 20.3 L15.2 20.5 Q14.3 20.9 14.0 21.9 Q13.7 22.9 12.7 22.9 L11.3 22.9 Q10.3 22.9 10.0 21.9 Q9.7 20.9 8.8 20.5 L8.3 20.3 Q7.3 19.9 6.5 20.4 Q5.5 20.9 4.8 20.2 L3.8 19.2 Q3.1 18.5 3.6 17.6 Q4.1 16.7 3.7 15.7 L3.5 15.2 Q3.1 14.3 2.1 14.0 Q1.1 13.7 1.1 12.7 L1.1 11.3 Q1.1 10.3 2.1 10.0 Q3.1 9.7 3.5 8.8 L3.7 8.3 Q4.1 7.3 3.6 6.5 Q3.1 5.5 3.8 4.8 L4.8 3.8 Q5.5 3.1 6.4 3.6 Q7.3 4.1 8.3 3.7 L8.8 3.5 Q9.7 3.1 10.0 2.1 Q10.3 1.1 11.3 1.1 L12.7 1.1 Q13.7 1.1 14.0 2.1 Q14.3 3.1 15.2 3.5 L15.7 3.7 Q16.7 4.1 17.5 3.6 Q18.5 3.1 19.2 3.8 L20.2 4.8 Q20.9 5.5 20.4 6.4 Q19.9 7.3 20.3 8.3 Z M6.6 12.0 A5.4 5.4 0 1 0 17.4 12.0 A5.4 5.4 0 1 0 6.6 12.0 Z",
            "desktop": "M20.5 8.8 Q20.9 9.7 21.9 10.0 Q22.9 10.3 22.9 11.3 L22.9 12.7 Q22.9 13.7 21.9 14.0 Q20.9 14.3 20.5 15.2 L20.3 15.7 Q19.9 16.7 20.4 17.5 Q20.9 18.5 20.2 19.2 L19.2 20.2 Q18.5 20.9 17.6 20.4 Q16.7 19.9 15.7 20.3 L15.2 20.5 Q14.3 20.9 14.0 21.9 Q13.7 22.9 12.7 22.9 L11.3 22.9 Q10.3 22.9 10.0 21.9 Q9.7 20.9 8.8 20.5 L8.3 20.3 Q7.3 19.9 6.5 20.4 Q5.5 20.9 4.8 20.2 L3.8 19.2 Q3.1 18.5 3.6 17.6 Q4.1 16.7 3.7 15.7 L3.5 15.2 Q3.1 14.3 2.1 14.0 Q1.1 13.7 1.1 12.7 L1.1 11.3 Q1.1 10.3 2.1 10.0 Q3.1 9.7 3.5 8.8 L3.7 8.3 Q4.1 7.3 3.6 6.5 Q3.1 5.5 3.8 4.8 L4.8 3.8 Q5.5 3.1 6.4 3.6 Q7.3 4.1 8.3 3.7 L8.8 3.5 Q9.7 3.1 10.0 2.1 Q10.3 1.1 11.3 1.1 L12.7 1.1 Q13.7 1.1 14.0 2.1 Q14.3 3.1 15.2 3.5 L15.7 3.7 Q16.7 4.1 17.5 3.6 Q18.5 3.1 19.2 3.8 L20.2 4.8 Q20.9 5.5 20.4 6.4 Q19.9 7.3 20.3 8.3 Z M6.6 12.0 A5.4 5.4 0 1 0 17.4 12.0 A5.4 5.4 0 1 0 6.6 12.0 Z M9.8 12.0 A2.2 2.2 0 1 0 14.2 12.0 A2.2 2.2 0 1 0 9.8 12.0 Z"
        })[glyphId] || ""
        readonly property bool filled: glyphId === "all" || glyphId === "updates"
            || glyphId === "system" || glyphId === "desktop"
        width: 12
        height: 12
        Shape {
            objectName: "categoryGlyphShape"
            antialiasing: true
            preferredRendererType: Shape.CurveRenderer
            visible: categoryGlyph.vectorPath.length > 0
            width: 24
            height: 24
            anchors.centerIn: parent
            scale: 0.5
            ShapePath {
                strokeColor: categoryGlyph.filled ? "transparent" : categoryGlyph.stroke
                strokeWidth: 3
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                fillColor: categoryGlyph.filled ? categoryGlyph.stroke : "transparent"
                fillRule: ShapePath.OddEvenFill
                PathSvg { path: categoryGlyph.vectorPath }
            }
        }
    }


    objectName: "mainWindow"
    width: 1672
    height: 941
    minimumWidth: 640
    minimumHeight: 480
    // The C++ entry point sets the requested size before mapping this window.
    visible: false
    title: "Linux 全生态软件版本管理中心"
    color: (root.darkMode ? root.nightSurface : "#edf2ff")
    palette.window: (root.darkMode ? root.nightSurface : "#edf2ff")
    palette.windowText: root.ink
    palette.base: (root.darkMode ? root.nightSurface : "#f8f9ff")
    palette.alternateBase: (root.darkMode ? root.nightSurface : "#eef1ff")
    palette.text: root.ink
    palette.button: (root.darkMode ? root.nightSurface : "#f8f9ff")
    palette.buttonText: root.ink
    palette.highlight: "#5852ef"
    palette.highlightedText: "#ffffff"
    palette.placeholderText: "#6374a0"
    Material.theme: root.darkMode ? Material.Dark : Material.Light
    Material.primary: "#5852ef"
    Material.accent: "#72ddf8"
    Material.foreground: root.ink
    Material.background: (root.darkMode ? root.nightSurface : "#f8f9ff")
    property string pacmanCloseGuardMessage: ""

    onClosing: function(closeEvent) {
        const state = softwareModel.pacmanUpdateExecution.state
        if (state === "starting" || state === "running") {
            closeEvent.accepted = false
            pacmanCloseGuardMessage = "系统事务仍由当前界面监管，不能关闭窗口。请等待执行结束；此事务不支持可靠取消。"
            pacmanActiveCloseDialog.open()
        }
    }

    readonly property bool compactWorkbench: width < 1100 && !visualReferenceMode && !stressEnabled
    property bool compactOrbitExpanded: false
    readonly property bool compactInventoryFirst: compactWorkbench && currentPageId === "workbench"
        && !compactOrbitExpanded && !workbenchEditMode
    readonly property bool compactDetailCoversScene: compactInventoryFirst && detailPanelOpen && detailPanelFullPage
    property bool compactNav: width < 1320
    property bool compactSidebar: width < 1320
    // Wide capsules need room between their real bounds, including the glow.
    // Evaluate the prospective wide stage to avoid a compact-layout binding loop.
    property bool compactOrbit: width < 1320
        || !wideOrbitLayoutFits(wideOrbitStageWidth, wideOrbitStageHeight,
                               wideOrbitVisibleWidth)
    readonly property real wideOrbitStageWidth: Math.max(340, width - navWidth
        - (detailPanelOpen ? detailPanel.width * 0.5 : 0) - 56)
    readonly property real wideOrbitVisibleWidth: detailPanelOpen && !detailPanelFullPage
        ? Math.max(0, detailPanel.x - navWidth - 18 - 12) : wideOrbitStageWidth
    readonly property real wideOrbitStageHeight: Math.max(0,
        height - tableHeight - 245 - 23)
    readonly property var wideOrbitGeometry: Logic.wideOrbitGeometry
    function wideOrbitRect(index, stageWidth, stageHeight) { return Logic.wideOrbitRect(index, stageWidth, stageHeight); }
    function wideOrbitLayoutFits(stageWidth, stageHeight, visibleWidth) { return Logic.wideOrbitLayoutFits(stageWidth, stageHeight, visibleWidth); }
    property bool shortViewport: height < 640
    property bool ultraCompactSidebar: root.height < 640
    property bool ultraCompactDetail: root.height < 680
    Core.Settings {
        id: appearance
        category: "Interface"
        property bool limitMotion: false
        property bool denseRows: false
        property bool solidSurfaces: false
        property string colorMode: "light"
    }
    readonly property bool darkMode: appearance.colorMode === "dark"
        || (appearance.colorMode === "system" && Qt.styleHints.colorScheme === Qt.ColorScheme.Dark)
    readonly property color nightSurface: lowEffects ? "#172542" : "#f2172542"
    readonly property color nightInset: lowEffects ? "#293959" : "#ed293959"
    readonly property bool lowEffects: appearance.solidSurfaces
    property bool reducedMotion: appReducedMotion || appearance.limitMotion
    function setMotionPreference(value) {
        appearance.limitMotion = value
        reducedMotion = value
    }
    property string graphicsRendererName: ""
    property bool softwareOpenGLRenderer: false
    readonly property bool backdropBlurEnabled: appBackdropBlurEnabled === true && !lowEffects
    property bool compareMode: false
    property string comparisonViewMode: "differences"
    property string comparisonCategory: "all"
    readonly property var comparisonCategories: [
        { key: "all", label: "全部字段" },
        { key: "version", label: "版本" },
        { key: "source", label: "安装来源" },
        { key: "path", label: "PATH / 命令入口" },
        { key: "eligibility", label: "更新资格" },
        { key: "evidence", label: "证据状态" },
        { key: "other", label: "其他字段" }
    ]
    readonly property bool comparisonHeaderToolbarVisible: visualReferenceMode
        || (detailRoomyTypography && !compareMode && selectedInstances.length > 1)
    readonly property string comparisonEntryObjectName: comparisonHeaderToolbarVisible && !visualReferenceMode
        ? "detailComparisonDifferencesButton" : "compareModeToggle"
    readonly property var comparisonCliRecords: compareMode ? softwareModel.agentCliInstances : []
    readonly property var comparisonRowsProjection: projectComparisonFields(
        selectedInstances, comparisonFields, comparisonViewMode, comparisonCategory)
    property bool compareModeLaunchPending: appCompareMode
    property bool stressEnabled: appStressMode
    property var inventoryModel: softwareModel
    property bool visualReferenceMode: root.inventoryModel.visualReference
    property bool stressScrollEnabled: appStressScroll
    property bool stressScrollRunning: stressScrollAnimation.running
    property bool gridViewMode: appGridViewMode
    property bool showLatestVersionColumn: true
    property bool showSourceColumn: true
    property bool showInstanceColumn: true
    property bool showStatusColumn: true
    property bool showRiskColumn: true
    property bool showLastCheckedColumn: true
    property bool workbenchEditMode: false
    readonly property var pacmanHistorySummaryRetentionOptions: [
        { label: "7 天", value: 7 },
        { label: "30 天", value: 30 },
        { label: "90 天", value: 90 },
        { label: "180 天", value: 180 },
        { label: "365 天", value: 365 },
        { label: "永久保留摘要", value: 0 },
        { label: "自定义天数", value: -1 }
    ]
    readonly property var notificationHistoryRetentionOptions: [
        { label: "7 天", value: 7 },
        { label: "30 天", value: 30 },
        { label: "90 天（默认）", value: 90 },
        { label: "180 天", value: 180 },
        { label: "365 天", value: 365 },
        { label: "不自动删除", value: 0 },
        { label: "自定义天数", value: -1 }
    ]
    readonly property var notificationDigestHourOptions: {
        var values = []
        for (var hourIndex = 0; hourIndex < 24; ++hourIndex)
            values.push(hourIndex < 10 ? "0" + hourIndex : String(hourIndex))
        return values
    }
    readonly property var notificationDigestMinuteOptions: {
        var values = []
        for (var minuteIndex = 0; minuteIndex < 60; ++minuteIndex)
            values.push(minuteIndex < 10 ? "0" + minuteIndex : String(minuteIndex))
        return values
    }
    readonly property var notificationDigestWeekdayOptions: [
        "周一", "周二", "周三", "周四", "周五", "周六", "周日"
    ]
    property var savedOrbitPositions: ({})
    property var orbitEditSnapshot: ({})
    property var orbitEditSavedPositions: ({})
    property var orbitEditEntryState: null
    property var orbitLastAcceptedState: null
    property var orbitUndoStates: []
    property string orbitEditChangeLabel: ""
    property bool orbitRestoringEditState: false
    readonly property bool canUndoWorkbenchEdit: workbenchEditMode && orbitUndoStates.length > 0
    readonly property string workbenchUndoDescription: canUndoWorkbenchEdit
        ? "撤销：" + orbitUndoStates[orbitUndoStates.length - 1].label
            + "；仅恢复当前编辑显示，已保存方案保留"
        : "当前没有可撤销的布局编辑"
    property real orbitLayoutContentHeight: 0
    property real orbitLegacyStageWidth: 0
    property real orbitLegacyStageHeight: 0
    property bool orbitReflowPending: false
    function requestOrbitReflow() {
        if (orbitReflowPending)
            return
        orbitReflowPending = true
        Qt.callLater(function() {
            root.orbitReflowPending = false
            root.reflowOrbitLayout()
        })
    }

    function reflowOrbitLayout() {
        if (!orbitalStage || !orbitNodes || orbitalStage.width <= 0 || orbitalStage.height <= 0)
            return
        const stageWidth = orbitalStage.width
        const stageHeight = orbitalStage.height
        let placed = []
        let bottom = stageHeight
        const gap = root.compactOrbit ? 4 : 8
        function free(x, y, width, height) {
            for (let r of placed) {
                if (x < r.x + r.width + gap && x + width + gap > r.x
                        && y < r.y + r.height + gap && y + height + gap > r.y)
                    return false
            }
            return true
        }
        for (let i = 0; i < orbitNodes.count; ++i) {
            const node = orbitNodes.itemAt(i)
            if (!node)
                continue
            const state = root.savedOrbitPositions[node.modelData.key]
            let x = node.initialX
            let y = node.initialY
            if (state) {
                const basisWidth = state.stageWidth || root.orbitLegacyStageWidth || stageWidth
                const basisHeight = state.stageHeight || root.orbitLegacyStageHeight || stageHeight
                const oldWidth = state.nodeWidth || node.width
                const oldHeight = state.nodeHeight || node.height
                // Always project the saved coordinates, never a previous
                // rounded/clamped presentation. Returning to its size is exact.
                x = state.x * Math.max(0, stageWidth - node.width)
                    / Math.max(1, basisWidth - oldWidth)
                y = state.y * Math.max(0, stageHeight - node.height)
                    / Math.max(1, basisHeight - oldHeight)
            }
            x = Math.max(0, Math.min(Math.max(0, stageWidth - node.width), x))
            y = Math.max(0, Math.min(Math.max(0, stageHeight - node.height), y))
            if (node.layoutVisible && !free(x, y, node.width, node.height)) {
                // Prefer nearby edge-aligned positions. Unlike rounding every
                // node to the edit grid, fractional column widths still fit.
                let xs = [x, 0, Math.max(0, stageWidth - node.width)]
                let ys = [y, 0, Math.max(0, stageHeight - node.height)]
                for (let r of placed) {
                    xs.push(r.x + r.width + gap, r.x - node.width - gap)
                    ys.push(r.y + r.height + gap, r.y - node.height - gap)
                }
                let best = null
                let distance = Infinity
                for (let cy of ys) {
                    for (let cx of xs) {
                        if (cx < 0 || cy < 0 || cx + node.width > stageWidth + 0.01
                                || cy + node.height > stageHeight + 0.01
                                || !free(cx, cy, node.width, node.height))
                            continue
                        const d = Math.abs(cx - x) + Math.abs(cy - y)
                        if (d < distance) {
                            best = {x: cx, y: cy}
                            distance = d
                        }
                    }
                }
                if (best) {
                    x = best.x
                    y = best.y
                } else {
                    // Preserve user scale and access when the viewport cannot
                    // contain every module. Only this node layer scrolls.
                    x = 0
                    y = placed.reduce((value, r) => Math.max(value, r.y + r.height + gap), 0)
                }
            }
            node.layoutX = x
            node.layoutY = y
            if (node.layoutVisible) {
                placed.push({x: x, y: y, width: node.width, height: node.height})
                bottom = Math.max(bottom, y + node.height + gap)
            }
        }
        if (bottom > stageHeight + 0.5 && root.compactOrbit) {
            // When a wide arrangement cannot fit, try the existing compact
            // slots as a whole before introducing scrolling. This is only a
            // presentation; it never overwrites the saved wide coordinates.
            placed = []
            let compactFits = true
            for (let i = 0; i < orbitNodes.count; ++i) {
                const node = orbitNodes.itemAt(i)
                if (!node || !node.layoutVisible)
                    continue
                if (!free(node.initialX, node.initialY, node.width, node.height)
                        || node.initialX + node.width > stageWidth + 0.01
                        || node.initialY + node.height > stageHeight + 0.01) {
                    compactFits = false
                    break
                }
                placed.push({x: node.initialX, y: node.initialY,
                             width: node.width, height: node.height, node: node})
            }
            if (compactFits) {
                for (let r of placed) {
                    r.node.layoutX = r.x
                    r.node.layoutY = r.y
                }
                bottom = stageHeight
            } else {
                // Enlarged modules retain their sizes in a bounded column
                // flow. Overflow is reachable by scrollbar and keyboard.
                let x = 0, y = 0, rowHeight = 0
                for (let i = 0; i < orbitNodes.count; ++i) {
                    const node = orbitNodes.itemAt(i)
                    if (!node || !node.layoutVisible)
                        continue
                    if (x > 0 && x + node.width > stageWidth) {
                        x = 0
                        y += rowHeight + 8
                        rowHeight = 0
                    }
                    node.layoutX = x
                    node.layoutY = y
                    x += node.width + 8
                    rowHeight = Math.max(rowHeight, node.height)
                }
                bottom = Math.max(stageHeight, y + rowHeight)
            }
        }
        root.orbitLayoutContentHeight = bottom
        orbitViewport.contentY = Math.max(0,
            Math.min(Math.max(0, bottom - stageHeight), orbitViewport.contentY))
        ++root.orbitLayoutRevision
        root.refreshAcceptedOrbitEditState()
    }
    property int selectedOrbitNodeIndex: 1
    property Item selectedOrbitNodeItem: null
    onSelectedOrbitNodeIndexChanged: {
        selectedOrbitNodeItem = orbitNodes ? orbitNodes.itemAt(selectedOrbitNodeIndex) : null
        Qt.callLater(function() { orbitViewport.revealNode(root.selectedOrbitNodeItem) })
    }
    property var workbenchLayoutNames: workbenchLayoutStore.layoutNames
    property string activeWorkbenchLayout: workbenchLayoutStore.currentName
    property string workbenchLayoutMessage: ""
    property int orbitLayoutRevision: 0
    property string currentPageId: "workbench"
    property string currentPageTitle: "工作台"
    property string softwareListView: "inventory"
    property string projectRegistrationMessage: ""
    property int selectedIndex: 0
    property int tableSelectionIndex: -1
    property int selectedInstanceIndex: 0
    property int detailTabIndex: 1
    onDetailTabIndexChanged: {
        if (detailTabIndex === 3)
            Qt.callLater(root.ensureDetailPlanForSelected)
    }
    // Preserve the approved wide-screen split view. Compact windows start on
    // the workbench so the full-page detail sheet cannot hide the dashboard.
    property bool detailPanelOpen: false
    property bool detailPanelExplicitlyOpened: false
    property bool detailPanelUserDismissed: false
    readonly property bool detailPanelFullPage:
        width < 1100
        || (height - tableHeight - (width >= 1320 && height >= 800 ? 20 : 18))
           < 84 + Math.max(0, Math.min(544, height - 100)) + 7
    readonly property bool detailRoomyTypography:
        !detailPanelFullPage && height >= 800
    property var selectedRecord: ({})
    property var selectedInstances: []
    readonly property var safeBatchUpdateChoices: currentPageId === "updates"
        ? (softwareModel.batchUpdateChoices || []).filter(function(row) {
            return row.manager !== "xdg-desktop"
        }).sort(function(left, right) {
            const leftRank = left.checkState === "candidate" ? 0
                : (left.checkState === "unknown" ? 1 : 2)
            const rightRank = right.checkState === "candidate" ? 0
                : (right.checkState === "unknown" ? 1 : 2)
            if (leftRank !== rightRank)
                return leftRank - rightRank
            return String(left.packageId || "").localeCompare(String(right.packageId || ""))
        }) : []
    readonly property var safeBatchUpdateSelection: softwareModel.batchUpdateSelection || []
    readonly property var safeBatchUpdateVisibleSelectionState:
        softwareModel.batchUpdateVisibleSelectionState || ({})
    readonly property var safeQueuedReadOnlyCheckItems: softwareModel.queuedReadOnlyCheckItems || []
    // Read each shared projection once per model notification, including while the panel is hidden.
    readonly property var policyOverview: softwareModel.updateCheckPolicySettings
    readonly property var historyChoices: softwareModel.pacmanHistoryFilterOptions
    readonly property int observedCandidates: softwareModel.observedUpdateCandidateCount
    readonly property int unresolvedChecks: softwareModel.unresolvedUpdateCheckCount
    readonly property string cliCountLabel: softwareModel.agentCliInventoryCountLabel
    readonly property var diagnosticsForScan: softwareModel.localScanDiagnosticLines
    readonly property var adapterSummaries: softwareModel.sourceAdapterItems || []
    readonly property var policySources: currentPageId === "settings"
        ? softwareModel.updateCheckPolicySources || [] : []
    readonly property var visibleSourceEvidence: currentPageId === "sources" || currentPageId === "agents"
        ? softwareModel.sourceEvidenceItems || [] : []
    readonly property var updateCheckPolicyInstanceItems:
        root.currentPageId === "settings"
            ? (softwareModel.updateCheckPolicyItems || []) : []
    readonly property var flatpakPlan: softwareModel.flatpakUpdatePlan || ({
        state: "not_available",
        stateLabel: "当前模型未接入 Flatpak 计划",
        reason: "当前 SoftwareModel 不提供只读 Flatpak 计划。",
        executionAvailable: false
    })
    readonly property var aurPlan: softwareModel.aurDelegatedUpdatePlan || ({
        state: "not_available",
        stateLabel: "当前模型未接入 AUR 委托计划",
        reason: "当前 SoftwareModel 不提供 AUR 委托计划。",
        executionAvailable: false
    })
    readonly property var desktopUpdatePlan: softwareModel.desktopUpdatePlan || ({
        state: "not_available",
        stateLabel: "当前模型未接入桌面入口更新源计划",
        reason: "当前 SoftwareModel 不提供桌面入口只读检查计划。",
        canCheck: false
    })
    readonly property var recoveryReport: softwareModel.recoveryDiagnostics || ({
        readOnly: true,
        autoRollback: false,
        hasExecutableRecovery: false,
        kind: "unknown",
        kindLabel: "故障类型待核实",
        taskId: "",
        sourceLabel: "",
        target: "",
        notice: "只读诊断：不会自动回滚、不会重放写入、不会清除包锁或强杀进程。",
        knownFacts: [],
        uncertainties: [],
        actions: [],
        potentialImpacts: [],
        logLines: []
    })
    readonly property var recoverySubjects: softwareModel.recoveryDiagnosticSubjects || []
    readonly property var pipxPlan: softwareModel.pipxUpdatePlan || ({
        state: "not_available",
        stateLabel: "当前模型未接入 pipx 计划",
        reason: "当前 SoftwareModel 不提供只读 pipx 计划。",
        executionAvailable: false
    })
    readonly property var npmGlobalPlan: softwareModel.npmGlobalUpdatePlan || ({
        state: "not_available",
        stateLabel: "当前模型未接入 npm Global 计划",
        reason: "当前 SoftwareModel 不提供只读 npm Global 计划。",
        executionAvailable: false
    })
    property string selectedAgentCliInstanceId: ""
    property string agentCliFilterText: ""
    property string agentCliFilterCategory: ""
    property string agentCliFilterManager: ""
    property string agentCliActiveTab: "overview"
    property string agentCliPlanMessage: ""
    readonly property var agentCliPageRecords: root.currentPageId === "agents"
        ? softwareModel.agentCliInstances || [] : []
    readonly property var selectedAgentCliRecord: root.agentCliRecord(root.selectedAgentCliInstanceId)
    readonly property var registeredProjectRows: softwareModel.registeredProjects || []
    readonly property string selectedProjectId: softwareModel.selectedRegisteredProjectId || ""
    readonly property var selectedProjectDependencyRows: softwareModel.selectedProjectDependencies || []
    readonly property var selectedProjectAuditData: softwareModel.selectedProjectAudit || ({
        rootPath: "",
        state: "not_started",
        stateLabel: "尚未审计",
        detail: "选择一个已登记项目并手动发起只读审计。",
        workspaceScope: "仅登记根目录",
        manifestStateLabel: "未检查",
        lockStateLabel: "未检查",
        manifestEvidence: "package.json",
        lockEvidence: "package-lock.json 未检查"
    })
    property string selectedSourceAdapterId: ""
    property string selectedSourceEvidenceId: ""
    property string npmAuthorizationMessage: ""
    property string snapshotExportExpectedRunId: ""
    property string snapshotExportMessage: ""
    property string projectAuditReportExpectedProjectId: ""
    property string projectAuditReportExpectedRequestId: ""
    property string projectAuditReportExpectedSelectionRevision: ""
    property string projectAuditReportMessage: ""
    property bool projectAuditReportSucceeded: false
    property string diagnosticExportKind: ""
    property string diagnosticExportIdentity: ""
    property string diagnosticActionMessage: ""
    property bool diagnosticActionSucceeded: false
    property bool lazyPagesInitiallyDeferred: false
    property int adapterSearchClearRevision: 0
    property string miseUpdateCheckMessage: ""
    property bool miseCheckPending: false
    property string uvUpdateCheckMessage: ""
    property bool uvCheckPending: false

    function checkPolicyInheritanceLabel(level) { return Logic.checkPolicyInheritanceLabel(level); }

    function checkPolicyIntervalLabel(seconds) { return Logic.checkPolicyIntervalLabel(seconds); }

    function checkPolicyScheduleLabel(kind, weekdayMask, minuteOfDay, intervalSeconds) { return Logic.checkPolicyScheduleLabel(kind, weekdayMask, minuteOfDay, intervalSeconds); }

    function updatePacmanHistoryFilter(key, value) {
        const updated = Object.assign({}, softwareModel.pacmanUpdateHistoryFilters)
        updated[key] = value
        softwareModel.setPacmanUpdateHistoryFilters(updated)
    }

    function updateNotificationHistoryFilter(key, value) {
        const updated = Object.assign({}, softwareModel.notificationHistoryFilters)
        updated[key] = value
        softwareModel.setNotificationHistoryFilters(updated)
    }

    function agentCliRecord(instanceId) {
        const records = root.agentCliPageRecords
        for (let i = 0; i < records.length; ++i) {
            if (records[i].instanceId === instanceId)
                return records[i]
        }
        return ({})
    }

    function agentCliFilterValues(field, allLabel) {
        const records = root.agentCliPageRecords
        const seen = ({})
        const values = [allLabel]
        for (let i = 0; i < records.length; ++i) {
            const value = String(records[i][field] || "").trim()
            if (value.length > 0 && !seen[value]) {
                seen[value] = true
                values.push(value)
            }
        }
        return values
    }

    function agentCliFilteredInstances() {
        const records = root.agentCliPageRecords
        const needle = root.agentCliFilterText.trim().toLocaleLowerCase()
        return records.filter(function(record) {
            if (root.agentCliFilterCategory.length > 0
                    && record.category !== root.agentCliFilterCategory)
                return false
            if (root.agentCliFilterManager.length > 0
                    && record.manager !== root.agentCliFilterManager)
                return false
            if (needle.length === 0)
                return true
            const values = [record.displayName, record.manager, record.managerPackageId,
                            record.instanceId, record.managerInstallRoot]
            const commands = record.commands || []
            for (let c = 0; c < commands.length; ++c) {
                values.push(commands[c].command, commands[c].resolvedPath,
                            commands[c].canonicalTarget)
            }
            for (let v = 0; v < values.length; ++v) {
                if (String(values[v] || "").toLocaleLowerCase().indexOf(needle) >= 0)
                    return true
            }
            return false
        })
    }

    function agentCliMetric(kind) {
        const records = root.agentCliPageRecords
        if (kind === "managers") {
            const managers = ({})
            for (let m = 0; m < records.length; ++m)
                managers[records[m].manager || "unknown"] = true
            return Object.keys(managers).length
        }
        var count = 0
        for (let i = 0; i < records.length; ++i) {
            const commands = records[i].commands || []
            if (kind === "commands") {
                count += commands.length
            } else if (kind === "pathHits" || kind === "conflicts") {
                for (let c = 0; c < commands.length; ++c) {
                    if (kind === "pathHits" && commands[c].pathState === "hit")
                        ++count
                    if (kind === "conflicts"
                            && (commands[c].conflict || !commands[c].searchComplete))
                        ++count
                }
            }
        }
        return count
    }

    function agentCliSourceEvidence(role) {
        const instanceId = root.selectedAgentCliRecord.instanceId || ""
        if (!instanceId)
            return []
        const records = root.visibleSourceEvidence
        return records.filter(function(record) {
            return record.role === role
                && (record.instanceIds || []).indexOf(instanceId) >= 0
        })
    }

    function agentCliRelatedInstances() {
        const record = root.selectedAgentCliRecord
        if (!record.instanceId || !record.softwareId)
            return []
        const records = root.agentCliPageRecords
        return records.filter(function(item) {
            return item.softwareId === record.softwareId
        })
    }

    function selectAgentCliPlanInstance() {
        const record = root.selectedAgentCliRecord
        if (!record.instanceId)
            return
        const id = record.instanceId
        if (typeof softwareModel.selectFlatpakPlanInstance === "function")
            softwareModel.selectFlatpakPlanInstance(record.manager === "flatpak" ? id : "")
        if (typeof softwareModel.selectPipxPlanInstance === "function")
            softwareModel.selectPipxPlanInstance(record.manager === "pipx" ? id : "")
        if (typeof softwareModel.selectNpmGlobalPlanInstance === "function")
            softwareModel.selectNpmGlobalPlanInstance(record.manager === "npm" ? id : "")
    }

    function generateAgentCliReadOnlyPlan() {
        const record = root.selectedAgentCliRecord
        if (!record.instanceId)
            return
        root.selectAgentCliPlanInstance()
        var result = ({})
        if (record.manager === "flatpak"
                && typeof softwareModel.generateFlatpakUpdatePlanForSelectedInstance === "function")
            result = softwareModel.generateFlatpakUpdatePlanForSelectedInstance()
        else if (record.manager === "pipx"
                && typeof softwareModel.generatePipxUpdatePlanForSelectedInstance === "function")
            result = softwareModel.generatePipxUpdatePlanForSelectedInstance()
        else if (record.manager === "npm"
                && typeof softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance === "function")
            result = softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance()
        else {
            root.agentCliPlanMessage = "当前管理器没有专用的只读更新计划入口；未发起查询或事务。"
            return
        }
        root.agentCliPlanMessage = (result.stateLabel || result.state || "计划状态未知")
            + (result.reason ? " · " + result.reason : "")
    }

    function relativeTimeText(ms, clockTick) { return Logic.relativeTimeText(ms, clockTick); }

    function formatPlanTimestamp(value) { return Logic.formatPlanTimestamp(value); }

    function npmPlanHistoryStateLabel(state) { return Logic.npmPlanHistoryStateLabel(state); }

    function ensureDetailPlanForSelected() {
        if (root.visualReferenceMode || softwareModel.scanRunning || !root.detailPanelOpen)
            return
        const instance = root.selectedDetailInstance()
        const manager = instance && instance.identityManager ? instance.identityManager : ""
        const instanceId = instance && instance.instanceId ? instance.instanceId : ""
        if (!instanceId)
            return
        const plan = manager === "flatpak" ? root.flatpakPlan
            : manager === "pipx" ? root.pipxPlan
            : manager === "npm" ? root.npmGlobalPlan
            : manager === "pacman" ? root.aurPlan
            : manager === "xdg-desktop" ? root.desktopUpdatePlan : ({})
        if (plan && plan.instanceId === instanceId && plan.state
                && plan.state !== "not_generated" && plan.state !== "no_instance_selected"
                && plan.state !== "stale")
            return
        if (manager === "flatpak") {
            if (typeof softwareModel.selectFlatpakPlanInstance === "function")
                softwareModel.selectFlatpakPlanInstance(instanceId)
            if (typeof softwareModel.generateFlatpakUpdatePlanForSelectedInstance === "function")
                softwareModel.generateFlatpakUpdatePlanForSelectedInstance()
        } else if (manager === "pipx") {
            if (typeof softwareModel.selectPipxPlanInstance === "function")
                softwareModel.selectPipxPlanInstance(instanceId)
            if (typeof softwareModel.generatePipxUpdatePlanForSelectedInstance === "function")
                softwareModel.generatePipxUpdatePlanForSelectedInstance()
        } else if (manager === "npm") {
            if (typeof softwareModel.selectNpmGlobalPlanInstance === "function")
                softwareModel.selectNpmGlobalPlanInstance(instanceId)
            if (typeof softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance === "function")
                softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance()
        } else if (manager === "pacman") {
            if (typeof softwareModel.selectAurPlanInstance === "function")
                softwareModel.selectAurPlanInstance(instanceId)
            if (typeof softwareModel.generateAurDelegatedUpdatePlanForSelectedInstance === "function")
                softwareModel.generateAurDelegatedUpdatePlanForSelectedInstance()
        } else if (manager === "xdg-desktop") {
            if (typeof softwareModel.selectDesktopUpdatePlanInstance === "function")
                softwareModel.selectDesktopUpdatePlanInstance(instanceId)
            if (typeof softwareModel.generateDesktopUpdatePlanForSelectedInstance === "function")
                softwareModel.generateDesktopUpdatePlanForSelectedInstance()
        }
    }

    function syncAgentCliSelectionAfterFilter() {
        const rows = root.agentCliFilteredInstances()
        if (rows.length === 0) {
            root.selectedAgentCliInstanceId = ""
            return
        }
        if (root.agentCliRecord(root.selectedAgentCliInstanceId).instanceId)
            return
        root.selectedAgentCliInstanceId = rows[0].instanceId || ""
    }

    function sourceEvidenceForAdapter(manager) {
        const records = root.visibleSourceEvidence
        if (!manager)
            return records
        return records.filter(record => record.manager === manager)
    }

    function sourceEvidenceById(sourceId) {
        if (!sourceId) return ({})
        const records = root.visibleSourceEvidence
        for (let i = 0; i < records.length; ++i) {
            if (records[i].sourceId === sourceId)
                return records[i]
        }
        return ({})
    }

    function agentCliCommandSummary(commands) { return Logic.agentCliCommandSummary(commands); }

    function agentCliCompetingPathSummary(hits) { return Logic.agentCliCompetingPathSummary(hits); }

    function routeDescription() {
        if (root.currentPageId === "software-list")
            return root.softwareListView === "projects"
                ? "只审计你明确登记的项目；不会递归扫描工作目录。"
                : "本机发现的安装实例与版本证据。"
        if (root.currentPageId === "agents")
            return "命令、安装实例和当前 PATH 的可核验证据。"
        if (root.currentPageId === "updates")
            return "只读计划与事务状态；生成预检本身不会更新软件。"
        if (root.currentPageId === "sources")
            return "适配器能力、来源身份与本次检查证据。"
        if (root.currentPageId === "settings")
            return "检查频率、通知和本地偏好；操作仍受 Core 门控。"
        if (root.currentPageId === "insights")
            return "仅呈现已有可信数据，不用缺失证据推断系统状态。"
        if (root.currentPageId === "recovery")
            return "查看可验证的恢复状态；不会自动修改系统。"
        return "软件版本与来源状态"
    }

    function routeStatusLabel() {
        if (root.visualReferenceMode)
            return "合成演示数据"
        if (softwareModel.scanRunning)
            return "只读扫描进行中"
        if (root.diagnosticsForScan && root.diagnosticsForScan.length > 0)
            return "本机读取诊断 · " + root.diagnosticsForScan.length + " 项 ›"
        return "本机扫描状态"
    }

    function routeStatusTone() {
        if (root.visualReferenceMode || softwareModel.scanRunning)
            return root.cyan
        if (softwareModel.sourceErrorCount > 0 || softwareModel.sourceUnavailableCount > 0)
            return "#b9781e"
        return root.mint
    }

    function agentCliPathStateText(command) { return Logic.agentCliPathStateText(command); }

    function notificationSourceCategoryLabel(value) { return Logic.notificationSourceCategoryLabel(value); }

    function notificationOutcomeLabel(value) { return Logic.notificationOutcomeLabel(value); }

    function notificationDeliveryStateLabel(value) { return Logic.notificationDeliveryStateLabel(value); }

    function notificationEventTypeLabel(value) { return Logic.notificationEventTypeLabel(value); }

    function notificationRuleScopeLabel(rule) { return Logic.notificationRuleScopeLabel(rule); }

    function notificationRegistryIdentityOptions() {
        var options = [{ label: "不限定具体 Registry（按适配器规则）", value: "" }]
        var seen = ({})
        var events = softwareModel.notificationHistory || []
        for (let index = 0; index < events.length; ++index) {
            let identity = String(events[index].querySourceIdentityId || "")
            if (!identity || seen[identity])
                continue
            seen[identity] = true
            options.push({ label: "npm Registry · " + identity, value: identity })
        }
        return options
    }

    function pacmanHistoryOptionIndex(options, value) { return Logic.pacmanHistoryOptionIndex(options, value); }

    function selectRecoverySubject(subjectId) {
        softwareModel.selectRecoveryDiagnosticSubject(subjectId || "")
    }
    function showDiagnosticActionResult(result) {
        root.diagnosticActionSucceeded = !!result.success
        root.diagnosticActionMessage = result.message || "诊断操作失败。"
        diagnosticResultDialog.open()
    }

    function copyCurrentRunDiagnostics() {
        root.showDiagnosticActionResult(
            softwareModel.copyCompletedRunDiagnostics(softwareModel.completedRunId))
    }

    function requestCurrentRunDiagnosticExport() {
        root.diagnosticExportKind = "run"
        root.diagnosticExportIdentity = softwareModel.completedRunId
        if (!root.diagnosticExportIdentity) {
            root.showDiagnosticActionResult({
                success: false, message: "当前没有可导出的完成运行诊断。"})
            return
        }
        diagnosticPrivacyDialog.open()
    }

    function copyPacmanTaskDiagnostics(taskId) {
        root.showDiagnosticActionResult(softwareModel.copyPacmanTaskDiagnostics(taskId))
    }

    function requestPacmanTaskDiagnosticExport(taskId) {
        root.diagnosticExportKind = "task"
        root.diagnosticExportIdentity = taskId
        if (!taskId) {
            root.showDiagnosticActionResult({
                success: false, message: "任务身份缺失；没有导出诊断。"})
            return
        }
        diagnosticPrivacyDialog.open()
    }

    function saveDiagnosticFile(destination) {
        const result = root.diagnosticExportKind === "task"
            ? softwareModel.exportPacmanTaskDiagnostics(
                destination, root.diagnosticExportIdentity)
            : softwareModel.exportCompletedRunDiagnostics(
                destination, root.diagnosticExportIdentity)
        root.showDiagnosticActionResult(result)
    }

    function showProjectAuditReportResult(result) {
        root.projectAuditReportSucceeded = !!result.success
        root.projectAuditReportMessage = result.message || "项目报告导出失败。"
        root.projectAuditReportExpectedProjectId = ""
        root.projectAuditReportExpectedRequestId = ""
        root.projectAuditReportExpectedSelectionRevision = ""
        projectAuditReportResultDialog.open()
    }

    function requestSelectedProjectAuditReportExport() {
        const context = softwareModel.prepareSelectedProjectAuditReportExport()
        if (!context.success) {
            root.showProjectAuditReportResult(context)
            return
        }
        root.projectAuditReportExpectedProjectId = context.projectId
        root.projectAuditReportExpectedRequestId = context.requestId
        root.projectAuditReportExpectedSelectionRevision = context.selectionRevision
        projectAuditReportPrivacyDialog.open()
    }

    function saveSelectedProjectAuditReport(destination) {
        const result = softwareModel.exportSelectedProjectAuditReport(
            destination, root.projectAuditReportExpectedProjectId,
            root.projectAuditReportExpectedRequestId,
            root.projectAuditReportExpectedSelectionRevision)
        root.showProjectAuditReportResult(result)
    }

    function cancelProjectAuditReportExport() {
        if (root.projectAuditReportExpectedProjectId.length === 0
                || root.projectAuditReportExpectedRequestId.length === 0)
            return
        root.showProjectAuditReportResult({
            success: false, message: "保存已取消；没有生成项目报告。"})
    }
    readonly property var referenceComparisonFields: [
        { label: "本机版本", key: "currentVersion" },
        { label: "渠道候选版本 / 检查状态", key: "latestVersion" },
        { label: "软件 ID", key: "softwareId" },
        { label: "实例 ID", key: "instanceId" },
        { label: "分类", key: "category" },
        { label: "来源", key: "source" },
        { label: "安装范围", key: "scope" },
        { label: "状态", key: "status" },
        { label: "风险", key: "risk" },
        { label: "图标名称", key: "iconName" },
        { label: "描述", key: "description" },
        { label: "安装信息", key: "detailLine" }
    ]
    readonly property var comparisonFields: root.visualReferenceMode
        ? root.referenceComparisonFields
        : root.referenceComparisonFields.concat([
            { label: "管理器身份", key: "identityManager" },
            { label: "安装范围 ID", key: "identityScope" },
            { label: "安装根目录", key: "installRoot" },
            { label: "软件包 ID", key: "identityPackageId" },
            { label: "版本渠道", key: "channel" },
            { label: "限定信息", key: "qualifier" },
            { label: "架构", key: "architecture" },
            { label: "分支", key: "branch" },
            { label: "来源 ID", key: "origin" },
            { label: "已安装修订", key: "installedSourceRevision" },
            { label: "已安装来源 URI", key: "installedSourceUri" },
            { label: "更新来源", key: "updateSource" },
            { label: "更新来源 URI", key: "updateSourceUri" },
            { label: "更新渠道", key: "updateChannel" },
            { label: "更新 Ref", key: "updateRemoteRef" },
            { label: "更新安装范围", key: "updateInstallationScope" },
            { label: "更新安装根目录", key: "updateInstallationRoot" },
            { label: "更新检查原因", key: "updateCheckReason" },
            { label: "原因说明", key: "updateCheckDetail" },
            { label: "检查时间", key: "updateCheckedAtUtc" },
            { label: "元数据修订", key: "updateMetadataRevision" },
            { label: "元数据新鲜度", key: "updateFreshness" },
            { label: "使用缓存元数据", key: "updateMetadataCacheState" },
            { label: "安装版本约束", key: "installedVersionSpecifier" },
            { label: "执行授权", key: "updateExecutionAuthorization" },
            { label: "命令入口证据", key: "comparisonCommandPath" }
        ])
    readonly property real tableColumnWeight: compactNav
        ? 0.44 + 0.20 + (showStatusColumn ? 0.22 : 0) + 0.14
        : inventoryWideColumnFactors[0] + inventoryWideColumnFactors[1]
            + (showLatestVersionColumn ? inventoryWideColumnFactors[2] : 0)
            + (showSourceColumn ? inventoryWideColumnFactors[3] : 0)
            + (showInstanceColumn ? inventoryWideColumnFactors[4] : 0)
            + (showStatusColumn ? inventoryWideColumnFactors[5] : 0)
            + (showRiskColumn ? inventoryWideColumnFactors[6] : 0)
            + (showLastCheckedColumn ? inventoryWideColumnFactors[7] : 0)
            + inventoryWideColumnFactors[8]
    readonly property var inventoryWideColumnFactors:
        [0.195, 0.092, 0.096, 0.108, 0.108, 0.107, 0.082, 0.107, 0.105]
    property bool sceneRunning: visible
                               && visibility !== Window.Minimized
                               && Qt.application.state === Qt.ApplicationActive
                               && !reducedMotion
    property double displayClockMs: Date.now()
    Timer {
        interval: 60000
        repeat: true
        triggeredOnStart: true
        running: root.visible && root.visibility !== Window.Minimized
            && Qt.application.state === Qt.ApplicationActive
            && root.currentPageId === "workbench" && !root.visualReferenceMode
        onTriggered: root.displayClockMs = Date.now()
    }
    onSceneRunningChanged: {
        if (!root.sceneRunning)
            stressScrollAnimation.stop()
    }

    readonly property color ink: darkMode ? "#eff4ff" : "#13235f"
    readonly property color mutedInk: darkMode ? "#bbcbe6" : lowEffects ? "#394e7c" : "#50628d"
    readonly property color indigo: darkMode ? "#a9baff" : "#5852ef"
    readonly property color violet: darkMode ? "#c3a5ff" : "#8c5bff"
    readonly property color cyan: "#72ddf8"
    readonly property color mint: darkMode ? "#63e4bd" : "#16b77e"
    readonly property color line: darkMode ? "#455b84" : "#cdd6f2"
    readonly property int navWidth: compactWorkbench ? 56 : compactSidebar ? 76 : 262
    readonly property int tableHeight: compactInventoryFirst
        ? Math.max(0, height - compactWorkbenchBanner.y - compactWorkbenchBanner.height - 20)
        : shortViewport
        // Reserve the compact scene before allocating the scrollable list:
        // 190px title area + 140px scene + 10px gap + 18px bottom margin.
        // Compositors may allocate less than the declared minimum height.
        ? Math.min(242, Math.max(144, height - 358))
        : height <= 800 ? 250
        : Math.max(168, Math.min(340, Math.round(height * 0.304)))
    readonly property real statsRight: navWidth + 28 + 4 * 116
    readonly property var wideOverviewMetricWidths: [90, 87, 99, 110]
    readonly property var wideOverviewMetricOffsets: [0, 90, 177, 276]
    function installCheckSummary(record) { return Logic.installCheckSummary(record); }

    function appIconForRecord(record) {
        if (root.visualReferenceMode) {
            const referenceIcons = {
                "Claude Code": "app_icon_claude_code_reference_crop.png",
                "Cursor": "app_icon_cursor_reference_crop.png",
                "Node.js": "app_icon_nodejs_reference_crop.png",
                "Python": "app_icon_python_reference_crop.png",
                "Git": "app_icon_git_reference_crop.png"
            }
            const referenceIcon = referenceIcons[String(record && record.displayName || "")]
            if (referenceIcon)
                return Qt.resolvedUrl("assets/catalog/reference-crops/" + referenceIcon)
        }
        const iconName = String(record && record.iconName || "")
        if (iconName === "cosmos-brand-git")
            return Qt.resolvedUrl("assets/logos/Git-Icon-1788C.svg")
        if (iconName === "cosmos-brand-nodejs")
            return Qt.resolvedUrl("assets/logos/jsIconGreen.svg")
        if (iconName === "cosmos-brand-python")
            return Qt.resolvedUrl("assets/logos/python-logo-only.svg")
        if (iconName === "cosmos-brand-github-copilot")
            return Qt.resolvedUrl("assets/logos/copilot-primer-24.svg")
        if (iconName === "cosmos-brand-openai-codex")
            return Qt.resolvedUrl("assets/logos/openai-codex-app.png")
        if (iconName === "cosmos-local-claude-code")
            return Qt.resolvedUrl("assets/logos/claude-code-local.svg")
        if (iconName === "cosmos-brand-mnemon")
            return Qt.resolvedUrl("assets/logos/mnemon-official.svg")
        if (iconName === "cosmos-brand-zamak")
            return Qt.resolvedUrl("assets/logos/zamak-official.png")
        if (iconName === "cosmos-local-antigravity-cli")
            return Qt.resolvedUrl("assets/logos/antigravity-cli-local.svg")
        if (iconName.startsWith("pkg:")
            && /^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$/.test(iconName.substring(4)))
            return "image://theme-icons/" + iconName
        if (iconName === "utilities-terminal" || iconName === "terminal"
            || iconName === "package-x-generic" || iconName === "application-x-executable")
            return ""
        if (!/^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$/.test(iconName))
            return ""
        return "image://theme-icons/" + iconName
    }

    readonly property url packageFallbackIcon: Qt.resolvedUrl("assets/logos/software-package-fallback.svg")

    function inventoryObservedCandidateCount() {
        // GUI-FREEZE-001: single C++ call; the per-row recordAt() loop cost
        // ~1466 boundary round trips on every re-evaluation.
        return softwareModel.observedCandidateCount()
    }

    function inventoryRecordCountText() {
        return Number(softwareModel.recordCount).toLocaleString(Qt.locale("en_US"), "f", 0)
    }

    function overviewCandidateMetricText() {
        if (softwareModel.scanRunning)
            return softwareModel.completedRunId.length > 0 ? "刷新中" : "扫描中"
        if (softwareModel.completedRunId.length === 0)
            return "未知"
        const candidates = root.observedCandidates
        const unresolved = root.unresolvedChecks
        if (unresolved > 0)
            return candidates > 0 ? "≥" + candidates : "未知"
        return String(candidates)
    }

    function overviewScanStateLabel() {
        if (softwareModel.scanRunning)
            return "进行中"
        if (!softwareModel.completedRunId.length)
            return "未完成"
        if (softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount > 0)
            return "部分读取"
        return softwareModel.recordCount === 0 ? "空清单" : "完成"
    }

    function overviewSourceDiagnosticText(count) {
        return softwareModel.completedRunId.length ? String(count) : "未知"
    }

    function sourceNotInstalledLabel() {
        const raw = String(softwareModel.sourceNotInstalledSummary || "")
        if (!raw.length)
            return ""
        return raw.split(" · ").map(function(item) {
            return item.replace(/ CLI not found on PATH$/, "").replace(/^dpkg-query$/, "dpkg")
        }).join("、")
    }

    function historyDiagnosticsSourceCountText() {
        if (!softwareModel.completedRunId.length)
            return "尚无完成的本机扫描；来源计数未知。"
        const notInstalled = root.sourceNotInstalledLabel()
        return "来源错误 " + softwareModel.sourceErrorCount
            + " · 来源不可用 " + softwareModel.sourceUnavailableCount
            + " · 未安装 " + softwareModel.sourceNotInstalledCount
            + (notInstalled.length > 0 ? "（" + notInstalled + "）" : "")
    }

    function historyStatusTone(text) {
        const value = String(text || "")
        return value.indexOf("失败") >= 0 || value.indexOf("不可用") >= 0
            || value.indexOf("受保护") >= 0 || value.indexOf("拒绝") >= 0
            ? "#a56b12" : root.mutedInk
    }

    function compactOverviewSummaryDetails() {
        return [overviewSummaryDetail(0), overviewSummaryDetail(1),
                overviewSummaryDetail(2), overviewSummaryDetail(3)].join(" ")
    }

    function overviewSummaryDetail(index) {
        switch (index) {
        case 0:
        case 1: {
            if (!softwareModel.completedRunId.length)
                return "尚无完成的本机扫描，来源诊断数量未知。"
            const scan = softwareModel.scanRunning ? "上一轮完成的扫描" : "最近完成的扫描"
            return index === 0 ? scan + "记录了 " + softwareModel.sourceErrorCount + " 项来源错误。"
                : scan + "记录了 " + softwareModel.sourceUnavailableCount + " 项来源不可用诊断，另有 "
                    + softwareModel.sourceNotInstalledCount + " 项来源未安装。"
        }
        case 2:
            if (softwareModel.scanRunning)
                return "来源检查仍在运行；当前摘要不是本轮完成结论。"
            if (softwareModel.completedRunId.length === 0)
                return "尚无已完成的可信候选检查；“未知”不表示没有更新。"
            if (root.unresolvedChecks > 0)
                return "本次观察到 " + root.observedCandidates
                    + " 个候选；另有 " + root.unresolvedChecks
                    + " 个检查结果仍未解决，未知不等于没有更新。"
            return "来自当前已完成的只读候选检查；不代表已授权或执行更新。"
        case 3:
            return "本机扫描状态：" + (softwareModel.scanStatus || "未知") + "。"
                + (softwareModel.completedRunId.length
                    ? "最近完成的扫描记录 " + softwareModel.recordCount + " 条。"
                    : "尚无完成的扫描记录。")
        default:
            return ""
        }
    }

    function updateStatusHint(record, displayStatus) {
        const coreStatus = String(record && record.coreUpdateStatus || "")
        if (softwareModel.scanRunning)
            return "本机扫描仍在运行；当前行状态不是本轮检查的最终结论。"
        if (coreStatus === "unavailable" || displayStatus === "不可用")
            return "此实例的候选检查不可用；查看详情中的脱敏原因。"
        if (coreStatus === "error" || displayStatus === "检查失败")
            return "此实例的候选检查失败；失败状态不会被旧候选覆盖。"
        if (displayStatus === "未检查")
            return "此安装实例尚无本次候选检查结果；未检查不代表没有更新。"
        if (displayStatus === "未知" || coreStatus === "unknown")
            return "没有足够的可信证据确定候选状态；未知不代表已是最新。"
        if (displayStatus === "可更新" || displayStatus === "最新")
            return "来自当前 Core 检查结果；这不代表已授权或执行更新。"
        return displayStatus || "没有可显示的候选检查结论。"
    }

    function lastCheckTimeLabel(timestamp, nowMs) { return Logic.lastCheckTimeLabel(timestamp, nowMs); }

    function managerIdentityLabel(managerId) { return Logic.managerIdentityLabel(managerId); }

    function localInstallEvidenceText(record) {
        const identity = String(record && record.identityManager || "")
        const source = String(record && record.source || "来源未登记")
        const scope = String(record && record.scope || "范围未登记")
        const version = String(record && record.currentVersion || "版本未登记")
        const manager = identity.length > 0 ? root.managerIdentityLabel(identity) : source
        return [manager, scope, version].join(" · ")
    }

    function openSummaryDestination(index) {
        if (root.visualReferenceMode)
            return false
        if (index === 0 || index === 1) {
            root.currentPageId = "sources"
            root.currentPageTitle = "来源与适配器"
        } else if (index === 2) {
            root.currentPageId = "updates"
            root.currentPageTitle = "更新任务"
        } else {
            return false
        }
        return true
    }

    function registeredSourceAdapterCountText() {
        const adapters = root.adapterSummaries
        if (!adapters || adapters.length === 0)
            return "未知"
        let count = 0
        for (let index = 0; index < adapters.length; ++index) {
            if (adapters[index] && adapters[index].registered === true)
                ++count
        }
        return String(count)
    }

    function agentCliOrbitSummary() {
        if (softwareModel.stressTest)
            return "压力测试数据"
        if (softwareModel.scanRunning)
            return softwareModel.completedRunId.length > 0 ? "刷新中" : "扫描中"
        const count = root.cliCountLabel
        if (count === "未知")
            return "未知"
        return count === "0" ? "未发现可匹配实例" : count + " 个实例"
    }

    function agentCliOrbitEvidenceDetail() {
        if (softwareModel.stressTest)
            return "压力测试记录不代表本机软件或安装实例。"
        if (softwareModel.scanRunning)
            return "Core 正在扫描；当前节点计数不会代表新一轮扫描结果。"
        if (!softwareModel.completedRunId)
            return "尚无完成的 Core 扫描，当前工具实例数未知。"
        const count = root.cliCountLabel
        const coverage = count === "未知" ? "部分来源读取不完整，实例数未知。"
            : count.startsWith("≥") ? "部分来源读取不完整，显示已发现的实例数下界。"
            : ""
        return coverage + "此数来自当前完成的 Core 扫描中 npm、pnpm、Bun、uv、pipx 与 mise 的安装实例；单条记录的 CLI 命令证据以详情为准。清单“CLI 工具”筛选按产品分类记录数统计，口径不同。"
    }

    function inventoryManagerCount() {
        // GUI-FREEZE-001: single C++ call; see observedCandidateCount().
        return softwareModel.distinctManagerCount()
    }

    function instancesForSelected(record) {
        if (!record || !record.softwareId)
            return []
        var instances = softwareModel.instancesForSoftwareId(record.softwareId)
        return instances.length ? instances : [record]
    }

    function selectedDetailInstance() {
        if (root.selectedInstances.length > root.selectedInstanceIndex
                && root.selectedInstanceIndex >= 0)
            return root.selectedInstances[root.selectedInstanceIndex] || root.selectedRecord || ({})
        return root.selectedRecord || ({})
    }

    function selectedInstanceHasStableIdentity() {
        var instance = root.selectedDetailInstance()
        return !!instance && String(instance.instanceId || "").trim().length > 0
    }

    function syncFlatpakPlanSelection() {
        if (!softwareModel)
            return
        var instance = selectedDetailInstance()
        var flatpakInstanceId = instance && instance.identityManager === "flatpak"
                ? (instance.instanceId || "") : ""
        if (typeof softwareModel.selectFlatpakPlanInstance === "function")
            softwareModel.selectFlatpakPlanInstance(flatpakInstanceId)
        var pipxInstanceId = instance && instance.identityManager === "pipx"
                ? (instance.instanceId || "") : ""
        if (typeof softwareModel.selectPipxPlanInstance === "function")
            softwareModel.selectPipxPlanInstance(pipxInstanceId)
        var npmGlobalInstanceId = instance && instance.identityManager === "npm"
                ? (instance.instanceId || "") : ""
        if (typeof softwareModel.selectNpmGlobalPlanInstance === "function")
            softwareModel.selectNpmGlobalPlanInstance(npmGlobalInstanceId)
        var aurInstanceId = instance && instance.identityManager === "pacman"
                ? (instance.instanceId || "") : ""
        if (typeof softwareModel.selectAurPlanInstance === "function")
            softwareModel.selectAurPlanInstance(aurInstanceId)
        var desktopInstanceId = instance && instance.identityManager === "xdg-desktop"
                ? (instance.instanceId || "") : ""
        if (typeof softwareModel.selectDesktopUpdatePlanInstance === "function")
            softwareModel.selectDesktopUpdatePlanInstance(desktopInstanceId)
    }

    function selectedInstanceOffset(record, instances) { return Logic.selectedInstanceOffset(record, instances); }

    function npmGlobalIdentity(record) { return Logic.npmGlobalIdentity(record); }

    function npmAuthorizationState(record) {
        if (!npmGlobalIdentity(record))
            return "not_applicable"
        var authorizationRevision = npmAuthorizationStore.revision
        return npmAuthorizationStore.authorizationStatus(
            record.instanceId, record.identityPackageId, record.querySourceUri,
            record.queryChannel, record.querySourceFingerprint)
    }

    function comparisonFieldCategory(key) { return Logic.comparisonFieldCategory(key); }

    function comparisonCommandOwnership(record, command) { return Logic.comparisonCommandOwnership(record, command); }

    function comparisonCommandEvidence(record) {
        if (softwareModel.scanRunning || !record || !record.instanceId
                || !record.identityManager || !record.installRoot)
            return { known: false, value: "未知；没有当前实例的命令入口证据" }
        const matches = root.comparisonCliRecords.filter(r => r.instanceId === record.instanceId
            && r.softwareId === record.softwareId && r.manager === record.identityManager
            && r.managerInstallRoot === record.installRoot)
        if (matches.length !== 1 || matches[0].executableMetadataState !== "observed"
                || !matches[0].commands || matches[0].commands.length === 0)
            return { known: false, value: "未知；未取得与该实例绑定的完整命令入口证据" }
        var parts = []
        var known = true
        for (const command of matches[0].commands) {
            if (command.searchComplete === true && command.pathState === "hit" && command.resolvedPath) {
                const ownership = comparisonCommandOwnership(record, command)
                known = known && ownership.known
                parts.push(command.command + " → " + command.resolvedPath
                    + "（" + ownership.label + (command.conflict ? "；PATH 存在冲突" : "") + "）")
            } else if (command.searchComplete === true && command.pathState === "not_on_path") {
                parts.push(command.command + "：当前 GUI PATH 未命中")
            } else {
                known = false
                parts.push(command.command + "：未知；" + (command.pathReason || "解析证据不足"))
            }
        }
        return { known: known, value: parts.join("；") + " · "
            + (softwareModel.agentCliPathContextLabel || "仅当前 GUI 进程 PATH") }
    }

    function comparisonFieldState(instances, key) {
        if (instances.length < 2) return "unknown"
        // Equality is only a display comparison, never version ordering or authorization.
        // Local facts without an explicit freshness proof stay visible even when equal.
        var values = []
        var fresh = true
        for (let i = 0; i < instances.length; ++i) {
            let record = instances[i] || ({})
            const commandEvidence = key === "comparisonCommandPath"
                ? comparisonCommandEvidence(record) : null
            let value = commandEvidence ? commandEvidence.value : record[key]
            if (commandEvidence && !commandEvidence.known) return "unknown"
            if (value === undefined || value === null || String(value).length === 0)
                return "unknown"
            if (["未知", "未提供", "未登记", "未检查", "unknown", "unspecified", "not_checked"].indexOf(String(value)) >= 0)
                return "unknown"
            if (record.updateFreshness === "stale" &&
                    (key === "latestVersion" || (key.indexOf("update") === 0
                        && key !== "updateExecutionAuthorization")))
                return "stale"
            if (key === "latestVersion" && (record.updateCheckReason === "cancelled"
                    || ["candidate", "up_to_date"].indexOf(record.coreUpdateStatus) < 0))
                return "unknown"
            if (record.updateCheckReason === "cancelled" ||
                    ["cancelled", "unavailable", "unknown"].indexOf(record.coreUpdateStatus) >= 0)
                fresh = false
            fresh = fresh && record.updateFreshness === "fresh"
            values.push(String(value))
        }
        if (key === "currentVersion" || key === "latestVersion") {
            const manager = instances[0].identityManager
            if (!manager || instances.some(r => r.identityManager !== manager))
                return "incomparable"
            if (key === "latestVersion" && instances.some(r =>
                    !r.updateSourceUri || r.updateSourceUri !== instances[0].updateSourceUri
                    || r.updateChannel !== instances[0].updateChannel))
                return "incomparable"
        }
        if (values.some(v => v !== values[0])) return "different"
        // Only query metadata has a field-specific freshness marker in the current model.
        // Do not use it to prove local versions, historical origins, PATH or constraints fresh.
        const queryField = ["latestVersion", "updateSource", "updateSourceUri", "updateChannel",
            "updateRemoteRef", "updateInstallationScope", "updateInstallationRoot",
            "updateCheckReason", "updateCheckDetail", "updateCheckedAtUtc",
            "updateMetadataRevision", "updateFreshness", "updateMetadataCacheState"].indexOf(key) >= 0
        return fresh && queryField ? "same" : "equal_unverified"
    }

    function comparisonStateLabel(state) { return Logic.comparisonStateLabel(state); }

    function projectComparisonFields(instances, fields, mode, category) {
        var result = []
        for (let i = 0; i < fields.length; ++i) {
            const field = fields[i]
            if (category !== "all" && comparisonFieldCategory(field.key) !== category) continue
            const state = comparisonFieldState(instances, field.key)
            if (mode !== "full" && state === "same") continue
            result.push({ key: field.key, label: field.label, state: state })
        }
        return result
    }

    function comparisonFieldValue(record, key) {
        var value = record ? record[key] : undefined
        if (key === "comparisonCommandPath")
            return comparisonCommandEvidence(record).value
        if (key === "latestVersion" && !root.visualReferenceMode && record) {
            if (record.updateCheckReason === "cancelled") return "已取消"
            if (["candidate", "up_to_date"].indexOf(record.coreUpdateStatus) < 0)
                return root.instanceUpdateCheckLabel(record)
        }
        if (value === undefined || value === null || String(value).length === 0)
            return "未提供"
        if (key === "updateCheckReason") {
            if (value === "foreign_package_outside_sync_databases")
                return "不在当前同步仓库中；历史来源未知"
            if (value === "cancelled") return "检查已取消"
            if (value === "unspecified") return "未提供"
        }
        if (key === "updateFreshness") {
            if (value === "fresh") return "新鲜"
            if (value === "stale") return "已过期"
            if (value === "unknown") return record.coreUpdateStatus === "unknown" ? "未检查" : "未知"
        }
        return String(value)
    }

    function updateCheckSummaryForInstances(instances) { return Logic.updateCheckSummaryForInstances(instances); }

    function detailUpdateStatusKind(record) {
        if (!record)
            return "unknown"
        if (root.visualReferenceMode) {
            if (record.status === "可更新" || record.status === "最新")
                return "positive"
            return record.status === "需手动确认" ? "caution" : "unknown"
        }
        const state = String(record.coreUpdateStatus || "unknown")
        if (state === "up_to_date")
            return "positive"
        if (state === "candidate" && String(record.latestVersion || "").length > 0)
            return "candidate"
        if (state === "no_candidate" || state === "observed_revision_matches")
            return "neutral"
        if (state === "unavailable")
            return "caution"
        if (state === "unknown" || state === "cancelled"
                || !record.latestVersion || record.status === "未检查" || record.status === "未知")
            return "unknown"
        return "caution"
    }

    function detailUpdateStatusBackground(record) {
        const kind = root.detailUpdateStatusKind(record)
        return kind === "positive" ? "#ddf6eb"
            : kind === "candidate" ? "#e9f2ff"
            : kind === "caution" ? "#fff3df" : "#edf0f7"
    }

    function detailUpdateStatusInk(record) {
        const kind = root.detailUpdateStatusKind(record)
        return kind === "positive" ? root.mint
            : kind === "candidate" ? "#4c73c9"
            : kind === "caution" ? "#a56b12" : "#63708e"
    }

    function instanceUpdateCheckLabel(record) { return Logic.instanceUpdateCheckLabel(record); }

    function detailHeaderCheckLabel(record) {
        if (root.visualReferenceMode)
            return record && record.status || "参考"
        if (record && record.coreUpdateStatus === "candidate" && record.latestVersion)
            return "有候选"
        return instanceUpdateCheckLabel(record)
    }

    function managerInventoryCountLabel(manager, fallbackCount) {
        if (root.visualReferenceMode)
            return String(fallbackCount)
        return root.inventoryModel.managerInventoryCountLabel(manager)
    }

    function compactInventoryStatus(status) { return Logic.compactInventoryStatus(status); }

    function managerOrbitSummary(manager, count, status, noun) {
        const compactStatus = root.compactInventoryStatus(status)
        const countLabel = root.managerInventoryCountLabel(manager, count)
        if (compactStatus === "不可用" || compactStatus === "读取失败" || compactStatus === "未安装") {
            return countLabel !== "未知" && countLabel !== "0" && countLabel !== "未安装"
                ? compactStatus + " · " + countLabel + " 个" + noun : compactStatus
        }
        if (compactStatus.indexOf("部分 ·") === 0 || compactStatus.indexOf("不完整 ·") === 0)
            return compactStatus + " 个" + noun
        if (countLabel !== "未知")
            return countLabel + " 个" + noun
        return compactStatus
    }

    function compactOrbitCount(manager, count) {
        const label = root.managerInventoryCountLabel(manager, count)
        return label
    }

    function orbitCountEvidence(manager, count) {
        const label = root.managerInventoryCountLabel(manager, count)
        return manager + " " + (label === "未知" ? "数量未知" : label + " 个")
    }

    function npmFamilyOrbitSummary() {
        const npm = root.compactOrbitCount("npm", softwareModel.npmGlobalPackageCount)
        const pnpm = root.compactOrbitCount("pnpm", softwareModel.pnpmGlobalPackageCount)
        const bun = root.compactOrbitCount("bun", softwareModel.bunGlobalPackageCount)
        return "npm " + npm + " · pnpm " + pnpm + "\nBun " + bun
            + (bun === "未知" || bun === "未安装" ? "" : " 个包")
    }

    function npmFamilyOrbitCompactSummary() {
        const npm = root.compactOrbitCount("npm", softwareModel.npmGlobalPackageCount)
        const pnpm = root.compactOrbitCount("pnpm", softwareModel.pnpmGlobalPackageCount)
        const bun = root.compactOrbitCount("bun", softwareModel.bunGlobalPackageCount)
        return "npm " + npm + " · pnpm " + pnpm + " · Bun " + bun
    }

    function npmFamilyOrbitDetail() {
        return [root.orbitCountEvidence("npm", softwareModel.npmGlobalPackageCount),
                root.orbitCountEvidence("pnpm", softwareModel.pnpmGlobalPackageCount),
                root.orbitCountEvidence("Bun", softwareModel.bunGlobalPackageCount)].join(" · ")
    }

    function pythonManagerOrbitSummary() {
        return "uv " + root.compactOrbitCount("uv", softwareModel.uvInstanceCount)
            + "\npipx " + root.compactOrbitCount("pipx", softwareModel.pipxInstanceCount)
    }

    function pythonManagerOrbitDetail() {
        return [root.orbitCountEvidence("uv", softwareModel.uvInstanceCount),
                root.orbitCountEvidence("pipx", softwareModel.pipxInstanceCount)].join(" · ")
    }

    function additionalSourceFilterLabel() {
        switch (root.inventoryModel.filterMode) {
        case 3: return "npm　" + root.managerInventoryCountLabel("npm", root.inventoryModel.npmGlobalPackageCount)
        case 4: return "RPM　" + root.managerInventoryCountLabel("rpm", root.inventoryModel.rpmInstanceCount)
        case 5: return "Flatpak　" + root.managerInventoryCountLabel("flatpak", root.inventoryModel.flatpakInstanceCount)
        case 6: return "dpkg　" + root.managerInventoryCountLabel("dpkg", root.inventoryModel.dpkgInstanceCount)
        case 7: return "pipx　" + root.managerInventoryCountLabel("pipx", root.inventoryModel.pipxInstanceCount)
        case 8: return "mise　" + root.managerInventoryCountLabel("mise", root.inventoryModel.miseInstanceCount)
        case 9: return "uv　" + root.managerInventoryCountLabel("uv", root.inventoryModel.uvInstanceCount)
        case 10: return "pnpm　" + root.managerInventoryCountLabel("pnpm", root.inventoryModel.pnpmGlobalPackageCount)
        case 11: return "Bun　" + root.managerInventoryCountLabel("bun", root.inventoryModel.bunGlobalPackageCount)
        default: return "更多来源　⋯"
        }
    }

    function setSelected(index, openPanel, userInitiated) {
        if (openPanel === undefined)
            openPanel = true
        if (userInitiated === undefined)
            userInitiated = true
        if (index < 0 || index >= softwareModel.visibleCount) {
            selectedIndex = -1
            tableSelectionIndex = -1
            detailPanelOpen = false
            selectedRecord = ({})
            selectedInstances = []
            selectedInstanceIndex = 0
            compareMode = false
            if (userInitiated)
                compareModeLaunchPending = false
            syncFlatpakPlanSelection()
            return
        }
        selectedIndex = index
        // Programmatic detail binding is not a visual table selection.
        tableSelectionIndex = userInitiated ? index : -1
        detailPanelOpen = openPanel
        if (userInitiated && openPanel) {
            detailPanelExplicitlyOpened = true
            detailPanelUserDismissed = false
        }
        selectedRecord = softwareModel.recordAt(index)
        selectedInstances = instancesForSelected(selectedRecord)
        selectedInstanceIndex = selectedInstanceOffset(selectedRecord, selectedInstances)
        compareMode = !userInitiated && compareModeLaunchPending
            && selectedInstances.length > 1
        if (compareMode)
            compareModeLaunchPending = false
        else if (userInitiated)
            compareModeLaunchPending = false
        syncFlatpakPlanSelection()
        if (detailTabIndex === 3)
            Qt.callLater(root.ensureDetailPlanForSelected)
    }

    function shouldAutoOpenDetailAfterInventory(detailWasOpen) {
        return detailWasOpen
            || (!detailPanelUserDismissed && !detailPanelExplicitlyOpened
                && currentPageId === "workbench"
                && width >= 1320 && height >= 800
                && softwareModel.visibleCount > 0)
    }

    function autoOpenDetailForWideViewport() {
        if (detailPanelOpen || detailPanelUserDismissed || detailPanelExplicitlyOpened
                || !shouldAutoOpenDetailAfterInventory(false))
            return false

        var row = selectedIndex >= 0 && selectedIndex < softwareModel.visibleCount
            ? selectedIndex : 0
        setSelected(row, true, false)
        return true
    }

    function focusOpenInventoryDetail() {
        if (currentPageId === "workbench" && detailPanelOpen && detailPanelFullPage)
            closeDetailButton.forceActiveFocus()
    }

    function openInventoryDetail(index, tabIndex) {
        if (currentPageId !== "workbench") {
            currentPageId = "workbench"
            currentPageTitle = "工作台"
        }
        setSelected(index)
        if (tabIndex !== undefined)
            detailTabIndex = tabIndex
        if (detailPanelOpen && detailPanelFullPage)
            Qt.callLater(focusOpenInventoryDetail)
    }

    function focusInventoryRow(view, index) {
        if (!view.visible || index < 0 || index >= view.count)
            return false
        view.currentIndex = index
        view.positionViewAtIndex(index, view === softwareGrid ? GridView.Contain : ListView.Contain)
        view.forceLayout()
        const target = view.currentItem || view
        target.forceActiveFocus()
        return true
    }

    function restoreInventoryFocus() {
        if (currentPageId === "workbench" && !detailPanelOpen)
            focusInventoryRow(gridViewMode ? softwareGrid : softwareList, selectedIndex)
    }

    function dismissDetailPanel() {
        const returnToInventory = currentPageId === "workbench"
            && detailPanelFullPage && tableSelectionIndex >= 0
        detailPanelOpen = false
        detailPanelExplicitlyOpened = false
        detailPanelUserDismissed = true
        if (returnToInventory)
            Qt.callLater(restoreInventoryFocus)
    }

    function miseCheckEligibility(record, instances) { return Logic.miseCheckEligibility(record, instances); }

    function uvCheckEligibility(record, instances) { return Logic.uvCheckEligibility(record, instances); }

    function uvCheckResultText(record) { return Logic.uvCheckResultText(record); }

    function tableColumnWidth(availableWidth, weight, enabled) {
        return enabled ? availableWidth * weight / tableColumnWeight : 0
    }

    function identityScopeLabel(scope) { return Logic.identityScopeLabel(scope); }

    function evidenceScopeLabel(scope) {
        return root.identityScopeLabel(scope)
            || (scope && scope !== "unknown" ? scope : "范围未记录")
    }

    function sourceRoleLabel(role) { return Logic.sourceRoleLabel(role); }

    function batchTargetLabel(row) { return Logic.batchTargetLabel(row); }

    function sourceWithIdentityScope(source, scope) { return Logic.sourceWithIdentityScope(source, scope); }

    function inventorySourceLabel(source, scope) { return Logic.inventorySourceLabel(source, scope); }

    function batchChoiceSelectable(instanceId) {
        const selection = root.safeBatchUpdateVisibleSelectionState
        return !!instanceId && selection.canSelect === true
            && !!selection.ambiguousIds && selection.ambiguousIds.indexOf(instanceId) < 0
    }

    function orbitSubtitleForKey(key) {
        if (root.visualReferenceMode) {
            return ({agent: "86 个软件", pacman: "356 个包", flatpak: "124 个应用",
                     npm: "320 个包", python: "86 个包", mise: "52 个工具", rpm: "210 个组件"})[key] || "未知"
        }
        switch (key) {
        case "agent": return root.agentCliOrbitSummary()
        case "pacman": {
            if (softwareModel.stressTest)
                return "压力测试数据"
            const count = root.managerInventoryCountLabel("pacman", softwareModel.packageCount)
            return count === "未知" ? count : count + " 个包"
        }
        case "flatpak": {
            const summary = root.managerOrbitSummary("flatpak", softwareModel.flatpakInstanceCount,
                                                     softwareModel.flatpakStatus, "实例")
            return summary === "未安装" ? "未安装\n本机无命令" : summary
        }
        case "npm": return root.npmFamilyOrbitSummary()
        case "python": return root.pythonManagerOrbitSummary()
        case "mise": return root.managerOrbitSummary("mise", softwareModel.miseInstanceCount,
                                                     softwareModel.miseStatus, "实例")
        case "rpm": {
            const summary = root.managerOrbitSummary("rpm", softwareModel.rpmInstanceCount,
                                                     softwareModel.rpmStatus, "包")
            if (summary !== "未安装")
                return "RPM · " + summary
            return softwareModel.packageCount > 0 ? "RPM 未安装\n由 pacman 管理" : "RPM 未安装"
        }
        default: return "未知"
        }
    }

    function orbitSubtitleEvidenceForKey(key) {
        if (root.visualReferenceMode)
            return ""
        switch (key) {
        case "agent": return root.agentCliOrbitEvidenceDetail()
        case "mise": return "数量按 Core 提供的安装实例记录统计；同一工具的不同版本或安装路径分别计数，不代表工具种类数。读取不完整时可能只保留部分记录，未知来源不填数。"
        case "flatpak": return "Flatpak 是 Linux 桌面应用的沙箱分发系统（Flathub 等远程仓库）。数量表示已发现的 Flatpak 安装实例；安装范围、完整 ref 或安装根不同的记录分别计数，不代表唯一应用数。本机 PATH 中没有 flatpak 命令时显示未安装，不推断总数。"
        case "npm": return root.npmFamilyOrbitDetail()
        case "python": return root.pythonManagerOrbitDetail()
        case "rpm": return "RPM 是 Red Hat 系发行版（Fedora / RHEL / openSUSE）的包管理器；本机是 Arch 系，系统包由 pacman 管理，因此 RPM 数据库未安装。"
        default: return ""
        }
    }

    function orbitStatusEvidenceForKey(key) {
        if (root.visualReferenceMode)
            return ""
        switch (key) {
        case "flatpak": return softwareModel.flatpakStatus
        case "mise": return softwareModel.miseStatus
        case "rpm": return softwareModel.rpmStatus
        default: return ""
        }
    }

    function orbitNodeRects(excludeIndex) {
        var rectangles = []
        for (let i = 0; i < orbitNodes.count; ++i) {
            let node = orbitNodes.itemAt(i)
            if (!node || !node.layoutVisible || i === excludeIndex)
                continue
            rectangles.push({ x: node.layoutX, y: node.layoutY, width: node.width, height: node.height })
        }
        return rectangles
    }

    function saveOrbitPosition(index, x, y) {
        var positions = Object.assign({}, root.savedOrbitPositions)
        var node = orbitNodes.itemAt(index)
        if (!node)
            return
        positions[node.modelData.key] = {
            x: x,
            y: y,
            scale: node.layoutScale,
            visible: node.layoutVisible,
            stageWidth: orbitalStage.width,
            stageHeight: Math.max(orbitalStage.height, root.orbitLayoutContentHeight),
            nodeWidth: node.width,
            nodeHeight: node.height
        }
        root.savedOrbitPositions = positions
        ++root.orbitLayoutRevision
        root.recordOrbitEditChange(root.orbitEditChangeLabel
            || "移动「" + node.modelData.label + "」", index, false)
    }

    function captureOrbitLayout() {
        var positions = {}
        for (let i = 0; i < orbitNodes.count; ++i) {
            let node = orbitNodes.itemAt(i)
            if (node)
                positions[node.modelData.key] = {
                    x: node.layoutX,
                    y: node.layoutY,
                    scale: node.layoutScale,
                    visible: node.layoutVisible,
                    stageWidth: orbitalStage.width,
                    stageHeight: Math.max(orbitalStage.height, root.orbitLayoutContentHeight),
                    nodeWidth: node.width,
                    nodeHeight: node.height
                }
        }
        return positions
    }

    function captureOrbitEditState() {
        return {
            positions: root.captureOrbitLayout(),
            saved: JSON.parse(JSON.stringify(root.savedOrbitPositions)),
            layoutName: workbenchLayoutStore.currentName,
            legacyWidth: root.orbitLegacyStageWidth,
            legacyHeight: root.orbitLegacyStageHeight,
            selectedIndex: root.selectedOrbitNodeIndex
        }
    }

    function refreshAcceptedOrbitEditState() {
        if (!root.workbenchEditMode || root.orbitRestoringEditState)
            return
        for (let i = 0; i < orbitNodes.count; ++i) {
            const node = orbitNodes.itemAt(i)
            if (node && node.dragging)
                return
        }
        root.orbitLastAcceptedState = root.captureOrbitEditState()
    }

    function orbitEditGeometryEqual(a, b) { return Logic.orbitEditGeometryEqual(a, b); }

    function recordOrbitEditChange(label, selectedIndex, includeSavedState) {
        if (!root.workbenchEditMode || root.orbitRestoringEditState)
            return
        const previous = root.orbitLastAcceptedState
        const current = root.captureOrbitEditState()
        const changed = previous && (previous.layoutName !== current.layoutName
            || !root.orbitEditGeometryEqual(previous.positions, current.positions)
            || (includeSavedState && JSON.stringify(previous.saved) !== JSON.stringify(current.saved)))
        if (changed) {
            root.orbitUndoStates = root.orbitUndoStates.concat([{
                state: previous, label: label, selectedIndex: selectedIndex
            }])
        }
        root.orbitLastAcceptedState = current
    }

    function restoreOrbitEditState(state) {
        if (!state)
            return
        root.orbitRestoringEditState = true
        workbenchLayoutStore.select(state.layoutName)
        root.activeWorkbenchLayout = workbenchLayoutStore.currentName
        root.orbitLegacyStageWidth = state.legacyWidth
        root.orbitLegacyStageHeight = state.legacyHeight
        root.savedOrbitPositions = JSON.parse(JSON.stringify(state.saved))
        for (let i = 0; i < orbitNodes.count; ++i) {
            const node = orbitNodes.itemAt(i)
            const position = node ? state.positions[node.modelData.key] : null
            if (!position)
                continue
            node.setLayoutScale(position.scale)
            node.layoutVisible = position.visible
            node.layoutX = position.x
            node.layoutY = position.y
        }
        root.selectedOrbitNodeIndex = state.selectedIndex
        ++root.orbitLayoutRevision
        root.orbitRestoringEditState = false
        root.requestOrbitReflow()
    }

    function undoWorkbenchEdit() {
        if (!root.canUndoWorkbenchEdit)
            return false
        const entry = root.orbitUndoStates[root.orbitUndoStates.length - 1]
        root.orbitUndoStates = root.orbitUndoStates.slice(0, -1)
        root.restoreOrbitEditState(entry.state)
        if (entry.selectedIndex >= 0 && entry.selectedIndex < orbitNodes.count)
            root.selectedOrbitNodeIndex = entry.selectedIndex
        root.refreshAcceptedOrbitEditState()
        root.workbenchLayoutMessage = "已撤销：" + entry.label + "；已保存方案保留"
        Qt.callLater(function() { orbitViewport.revealNode(root.selectedOrbitNodeItem) })
        return true
    }

    function applyWorkbenchLayout(name) {
        var positions = workbenchLayoutStore.select(name)
        root.activeWorkbenchLayout = workbenchLayoutStore.currentName
        root.orbitLegacyStageWidth = orbitalStage.width
        root.orbitLegacyStageHeight = orbitalStage.height
        root.savedOrbitPositions = positions
        for (let i = 0; i < orbitNodes.count; ++i) {
            let node = orbitNodes.itemAt(i)
            if (!node)
                continue
            let position = positions[node.modelData.key]
            if (position) {
                node.setLayoutScale(position.scale)
                node.layoutVisible = position.visible !== false
                node.layoutX = position.x
                node.layoutY = position.y
                node.clampLayout()
            } else {
                node.restoreInitialPosition()
            }
        }
        ++root.orbitLayoutRevision
        root.recordOrbitEditChange("切换方案「" + workbenchLayoutStore.currentName + "」",
                                   root.selectedOrbitNodeIndex, true)
        root.requestOrbitReflow()
    }

    function saveCurrentWorkbenchLayout() {
        const positions = root.captureOrbitLayout()
        if (workbenchLayoutStore.saveCurrent(positions)) {
            root.savedOrbitPositions = positions
            root.workbenchLayoutMessage = "已保存「" + workbenchLayoutStore.currentName + "」"
            root.refreshAcceptedOrbitEditState()
            return true
        }
        root.workbenchLayoutMessage = "默认布局不可覆盖；请另存为新名称"
        return false
    }

    function saveWorkbenchLayoutAs(name) {
        const positions = root.captureOrbitLayout()
        if (!workbenchLayoutStore.saveAs(name, positions)) {
            root.workbenchLayoutMessage = "名称为空、保留或已存在"
            return false
        }
        root.savedOrbitPositions = positions
        root.activeWorkbenchLayout = workbenchLayoutStore.currentName
        root.workbenchLayoutMessage = "已另存为「" + workbenchLayoutStore.currentName + "」"
        root.refreshAcceptedOrbitEditState()
        return true
    }

    function enterWorkbenchEditMode() {
        const state = root.captureOrbitEditState()
        root.orbitEditSnapshot = state.positions
        root.orbitEditSavedPositions = state.saved
        root.orbitEditEntryState = state
        root.orbitUndoStates = []
        root.orbitLastAcceptedState = state
        root.workbenchEditMode = true
    }

    function finishWorkbenchEditMode() {
        if (workbenchLayoutStore.currentName !== "默认")
            root.saveCurrentWorkbenchLayout()
        else
            root.workbenchLayoutMessage = "默认布局不会覆盖；如需跨重启保存，请另存为新方案"
        root.workbenchEditMode = false
        root.orbitUndoStates = []
        root.orbitLastAcceptedState = null
        root.orbitEditEntryState = null
    }

    function cancelWorkbenchEditMode() {
        const state = root.orbitEditEntryState
        root.workbenchEditMode = false
        root.restoreOrbitEditState(state)
        root.orbitUndoStates = []
        root.orbitLastAcceptedState = null
        root.orbitEditEntryState = null
        root.workbenchLayoutMessage = state
            ? "已取消本次编辑，恢复「" + workbenchLayoutStore.currentName + "」的编辑前显示；已保存方案保留"
            : "当前没有进行中的布局编辑"
    }

    function restoreDefaultOrbitLayout() {
        workbenchLayoutStore.select("默认")
        root.activeWorkbenchLayout = "默认"
        root.workbenchLayoutMessage = "已恢复默认布局"
        root.savedOrbitPositions = ({})
        for (let i = 0; i < orbitNodes.count; ++i) {
            let node = orbitNodes.itemAt(i)
            if (node)
                node.restoreInitialPosition()
        }
        ++root.orbitLayoutRevision
        root.recordOrbitEditChange("恢复默认布局", root.selectedOrbitNodeIndex, true)
        root.requestOrbitReflow()
    }

    function selectedOrbitNode() {
        return orbitNodes.itemAt(root.selectedOrbitNodeIndex)
    }

    function setSelectedOrbitScale(scale) {
        var node = root.selectedOrbitNode()
        if (!node)
            return
        root.orbitEditChangeLabel = "调整「" + node.modelData.label + "」大小"
        const accepted = node.resizeInGrid(scale)
        root.orbitEditChangeLabel = ""
        if (!accepted) {
            root.workbenchLayoutMessage = "可用网格空间不足；已保留上一次有效大小和位置"
            return
        }
        root.workbenchLayoutMessage = !node.layoutVisible
            ? "已调整隐藏模块大小；重新显示时将核对网格空间"
            : node.dropFeedback === "adjusted"
                ? "已调整模块大小，并避让相邻模块"
                : "已调整模块大小"
        ++root.orbitLayoutRevision
    }

    function setSelectedOrbitVisible(visible) {
        var node = root.selectedOrbitNode()
        if (!node)
            return
        root.orbitEditChangeLabel = (visible ? "显示「" : "隐藏「") + node.modelData.label + "」"
        node.layoutVisible = visible
        if (visible && !node.resizeInGrid(node.layoutScale)) {
            node.layoutVisible = false
            root.saveOrbitPosition(root.selectedOrbitNodeIndex, node.layoutX, node.layoutY)
            root.orbitEditChangeLabel = ""
            root.workbenchLayoutMessage = "网格空间不足，模块保持隐藏；请先移动或缩小相邻模块"
            return
        }
        if (!visible)
            root.saveOrbitPosition(root.selectedOrbitNodeIndex, node.layoutX, node.layoutY)
        root.orbitEditChangeLabel = ""
        root.workbenchLayoutMessage = visible
            ? node.dropFeedback === "adjusted" ? "已显示模块，并避让相邻模块" : "已显示模块"
            : "已隐藏模块，安装实例和来源记录保留"
        ++root.orbitLayoutRevision
    }

    function requestRunSnapshotExport() {
        root.snapshotExportExpectedRunId = softwareModel.completedRunId
        if (softwareModel.scanRunning || !root.snapshotExportExpectedRunId) {
            root.snapshotExportMessage = "当前没有可导出的完成运行快照。"
            snapshotExportResultDialog.open()
            return
        }
        snapshotPrivacyDialog.open()
    }

    WorkbenchLayoutStore {
        id: workbenchLayoutStore
    }

    Dialog {
        id: localScanDiagnosticsDialog
        objectName: "localScanDiagnosticsDialog"
        title: "本机读取诊断"
        anchors.centerIn: Overlay.overlay
        popupType: Popup.Item
        width: Math.min(510, root.width - 32)
        modal: true
        standardButtons: Dialog.Close
        Material.elevation: 0
        Material.accent: root.indigo
        background: Rectangle {
            radius: 18
            color: (root.darkMode ? root.nightSurface : "#f7f8ff")
            border.color: root.line
        }
        onAboutToShow: {
            const closeButton = standardButton(Dialog.Close)
            if (closeButton)
                closeButton.text = "关闭"
        }
        contentItem: ScrollView {
            implicitHeight: Math.min(diagnosticRows.implicitHeight, root.height * 0.45)
            contentWidth: availableWidth
            ColumnLayout {
                id: diagnosticRows
                width: parent.width
                spacing: 8
                LiteralText {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: root.mutedInk
                    text: "最近完成的本机只读扫描。候选查询状态见「来源与适配器」。"
                }
                Repeater {
                    model: root.diagnosticsForScan || []
                    delegate: LiteralText {
                        required property string modelData
                        required property int index
                        objectName: "localScanDiagnosticLine_" + index
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: root.ink
                        text: modelData
                    }
                }
                MotionButton {
                    text: "打开来源与适配器"
                    onClicked: {
                        localScanDiagnosticsDialog.close()
                        root.openSummaryDestination(0)
                    }
                }
            }
        }
    }

    Dialog {
        id: pacmanSystemConfirmationDialog
        objectName: "pacmanSystemConfirmationDialog"
        title: "确认 pacman 完整系统升级事务？"
        modal: true
        closePolicy: Popup.CloseOnEscape
        anchors.centerIn: parent
        width: Math.min(720, root.width - 48)
        height: Math.min(680, root.height - 48)
        property var planSnapshot: ({})
        property var preflightSnapshot: ({})
        property string capturedRunId: ""
        property string capturedPlanFingerprint: ""
        property string capturedPreflightId: ""
        property bool decisionRecorded: false
        readonly property int displayedCandidateCount:
            planSnapshot.candidates ? planSnapshot.candidates.length : 0

        // A hidden dialog has no decision to validate. Share the page's
        // current plan rather than materializing all candidates per button.
        readonly property bool identityMatches: visible && currentIdentityMatches()
        function currentIdentityMatches() {
            const plan = updateTasksPage.pacmanPlan
            const report = softwareModel.pacmanPreflight
            return !softwareModel.scanRunning
                && plan.runId === capturedRunId
                && plan.planFingerprint === capturedPlanFingerprint
                && report.runId === capturedRunId
                && report.preflightId === capturedPreflightId
                && updateTasksPage.pacmanConfirmationBlockReason().length === 0
        }

        function submitDecision(decision) {
            if (decisionRecorded)
                return
            decisionRecorded = true
            softwareModel.decidePacmanUpdateConfirmation(
                capturedRunId, capturedPlanFingerprint, capturedPreflightId, decision)
            close()
        }

        onClosed: {
            if (!decisionRecorded)
                submitDecision("cancel")
        }

        contentItem: ColumnLayout {
            spacing: 8

            Label {
                Layout.fillWidth: true
                text: "事务范围：完整 pacman 系统升级。下列候选只用于说明本轮影响；不构成单包升级计划。"
                wrapMode: Text.Wrap
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                text: "扫描运行：%1\n预检身份：%2\n候选：%3；本轮检查：%4/%5；不可用：%6；取消：%7；结果不完整：%8；来源诊断：%9。"
                        .arg(pacmanSystemConfirmationDialog.capturedRunId)
                        .arg(pacmanSystemConfirmationDialog.capturedPreflightId)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.candidateCount || 0)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.checkedCount || 0)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.installedCount || 0)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.unavailableCount || 0)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.cancelledCount || 0)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.incompleteCount || 0)
                        .arg(pacmanSystemConfirmationDialog.planSnapshot.sourceErrorCount || 0)
                wrapMode: Text.Wrap
                color: root.mutedInk
            }
            Label {
                objectName: "pacmanConfirmationRiskNotice"
                Layout.fillWidth: true
                text: "潜在风险：系统级更新可能涉及内核、系统库、驱动或启动配置；仅显示有证据的候选，不将未知风险标成低风险。"
                wrapMode: Text.Wrap
                color: root.ink
            }
            Label {
                objectName: "pacmanConfirmationRestartNotice"
                Layout.fillWidth: true
                text: "重启/重新登录：当前候选和本地预检不能确定最终要求；不会由确认操作自动重启或登出。"
                wrapMode: Text.Wrap
                color: root.mutedInk
            }
            Label {
                objectName: "pacmanConfirmationBackupNotice"
                Layout.fillWidth: true
                text: "备份建议：更新前确认重要数据备份及实际恢复路径；本地快照或预检证据不代表恢复流程已验证。"
                wrapMode: Text.Wrap
                color: root.mutedInk
            }
            Label {
                Layout.fillWidth: true
                text: "预检：阻断 %1，待核实 %2；%3"
                        .arg(pacmanSystemConfirmationDialog.preflightSnapshot.blockedCount || 0)
                        .arg(pacmanSystemConfirmationDialog.preflightSnapshot.unknownCount || 0)
                        .arg(pacmanSystemConfirmationDialog.preflightSnapshot.executionAvailable
                             ? "执行条件可用" : "执行条件不可用")
                wrapMode: Text.Wrap
                font.bold: true
            }
            Label {
                objectName: "pacmanConfirmationStaleWarning"
                Layout.fillWidth: true
                visible: !pacmanSystemConfirmationDialog.identityMatches
                text: "扫描、候选或预检已变化；当前摘要已过期，确认与拒绝操作均已停用。"
                wrapMode: Text.Wrap
                color: "#b4233c"
            }

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentHeight: confirmationContent.implicitHeight
                ColumnLayout {
                    id: confirmationContent
                    width: parent.width
                    spacing: 5
                    Label {
                        Layout.fillWidth: true
                        text: "本轮候选（软件包 · 已安装版本 → 候选版本 · 来源/通道 · 风险）"
                        font.bold: true
                    }
                    Repeater {
                        objectName: "pacmanConfirmationCandidates"
                        model: pacmanSystemConfirmationDialog.planSnapshot.candidates || []
                        delegate: Label {
                            required property var modelData
                            objectName: "pacmanConfirmationCandidate_" + modelData.packageId
                            Layout.fillWidth: true
                            text: "%1 · %2 → %3 · %4%5 · 风险：%6"
                                    .arg(modelData.packageId || "包身份未知")
                                    .arg(modelData.installedVersion || "版本未知")
                                    .arg(modelData.candidateVersion || "候选未知")
                                    .arg(modelData.sourceName || "来源未知")
                                    .arg(modelData.channel ? " / " + modelData.channel : "")
                                    .arg(modelData.risk === "unknown" || !modelData.risk
                                         ? "未知" : modelData.risk)
                            wrapMode: Text.Wrap
                            color: root.mutedInk
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: updateTasksPage.pacmanPreflightCheckText(
                                  pacmanSystemConfirmationDialog.preflightSnapshot)
                        wrapMode: Text.Wrap
                        font.pixelSize: 11
                        color: root.mutedInk
                    }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                MotionButton {
                    objectName: "pacmanConfirmationRejectButton"
                    text: "拒绝"
                    enabled: pacmanSystemConfirmationDialog.identityMatches
                    onClicked: pacmanSystemConfirmationDialog.submitDecision("reject")
                }
                MotionButton {
                    objectName: "pacmanConfirmationCancelButton"
                    text: "取消"
                    onClicked: pacmanSystemConfirmationDialog.submitDecision("cancel")
                }
                MotionButton {
                    objectName: "pacmanConfirmationAcceptButton"
                    text: "确认本次完整事务"
                    enabled: pacmanSystemConfirmationDialog.identityMatches
                    highlighted: true
                    onClicked: pacmanSystemConfirmationDialog.submitDecision("confirm")
                }
            }
            Label {
                Layout.fillWidth: true
                text: "Core 会在调用执行器前再次核验当前事务与预检。阻断、未知、过期或缺少受控执行器时不会启动；确认不会自动提权、重启或登出。"
                wrapMode: Text.Wrap
                color: root.mutedInk
                font.pixelSize: 11
            }
        }
    }

    Dialog {
        id: pacmanActiveCloseDialog
        objectName: "pacmanActiveCloseDialog"
        title: "系统事务仍在运行"
        modal: true
        standardButtons: Dialog.Ok
        anchors.centerIn: parent
        width: Math.min(480, root.width - 48)
        contentItem: Label {
            text: root.pacmanCloseGuardMessage
            wrapMode: Text.Wrap
            padding: 16
        }
    }

    Dialog {
        id: npmAuthorizationConfirmDialog
        objectName: "npmAuthorizationConfirmDialog"
        title: "批准此 npm 实例的只读检查？"
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        anchors.centerIn: parent
        width: Math.min(500, root.width - 48)

        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: "允许当前安装实例从以下精确 Registry 读取 dist-tag 版本信息吗？授权只允许只读查询，不允许安装或执行更新。保存授权不会立即联网；需另行点击“只读检查此实例”。"
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: "包：%1　渠道：%2\nRegistry：%3"
                        .arg(root.selectedRecord.identityPackageId || "未提供")
                        .arg(root.selectedRecord.queryChannel || "未提供")
                        .arg(root.selectedRecord.querySourceUri || "未提供")
                wrapMode: Text.Wrap
                color: root.mutedInk
            }
            Label {
                Layout.fillWidth: true
                text: "更改实例、包身份、Registry 或渠道后，原授权会失效。"
                wrapMode: Text.Wrap
                color: root.mutedInk
            }
        }

        onAccepted: {
            var record = root.selectedRecord
            if (softwareModel.scanRunning) {
                root.npmAuthorizationMessage = "扫描或检查正在进行；授权未更改。"
                return
            }
            if (!npmAuthorizationStore.ready || !record.queryEligible) {
                root.npmAuthorizationMessage = "当前授权状态或 Registry 不可验证；未保存授权。"
                return
            }
            if (npmAuthorizationStore.grantReadOnlyQuery(
                    record.instanceId, record.identityPackageId,
                    record.querySourceUri, record.queryChannel,
                    record.querySourceFingerprint)) {
                root.npmAuthorizationMessage = "只读检查授权已保存；尚未发起网络请求。"
            } else {
                root.npmAuthorizationMessage = npmAuthorizationStore.storageStatus
            }
        }
    }

    Dialog {
        id: snapshotPrivacyDialog
        objectName: "snapshotPrivacyDialog"
        title: "导出本次运行快照？"
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        anchors.centerIn: parent
        width: Math.min(520, root.width - 48)

        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: "JSON 将保存这一轮的已发现软件、安装实例、版本、来源证据、查询状态、时间和诊断信息。"
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "snapshotPrivacyDisclosure"
                Layout.fillWidth: true
                text: "其中可能包含本机用户名、安装路径和 Registry/仓库地址。保存或分享前请检查内容。导出仅写入报告，不会执行更新。"
                color: root.mutedInk
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: "运行 ID：%1".arg(root.snapshotExportExpectedRunId)
                color: root.mutedInk
                wrapMode: Text.WrapAnywhere
                font.pixelSize: 11
            }
        }

        onAccepted: {
            if (softwareModel.scanRunning
                    || softwareModel.completedRunId !== root.snapshotExportExpectedRunId) {
                root.snapshotExportMessage = "运行结果已变化；为避免混合两轮数据，本次导出已拒绝。"
                snapshotExportResultDialog.open()
                return
            }
            snapshotFileDialog.open()
        }
    }

    FileDialog {
        id: snapshotFileDialog
        objectName: "snapshotFileDialog"
        title: "保存运行快照"
        fileMode: FileDialog.SaveFile
        nameFilters: ["JSON 快照 (*.json)"]
        defaultSuffix: "json"

        onAccepted: {
            const result = softwareModel.exportCompletedRunSnapshot(
                selectedFile, root.snapshotExportExpectedRunId)
            root.snapshotExportMessage = result.message
            snapshotExportResultDialog.open()
        }
    }

    Dialog {
        id: snapshotExportResultDialog
        objectName: "snapshotExportResultDialog"
        title: root.snapshotExportMessage.startsWith("已导出") ? "快照已保存" : "未能导出快照"
        modal: true
        standardButtons: Dialog.Ok
        anchors.centerIn: parent
        width: Math.min(460, root.width - 48)

        contentItem: Label {
            text: root.snapshotExportMessage
            wrapMode: Text.Wrap
        }
    }

    Dialog {
        id: diagnosticPrivacyDialog
        objectName: "diagnosticPrivacyDialog"
        title: "导出诊断信息？"
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        anchors.centerIn: parent
        width: Math.min(540, root.width - 48)

        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: "诊断可能包含本机路径、来源地址和经过脱敏的执行输出。保存前请检查内容；导出不会查询来源或执行软件事务。"
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "diagnosticPrivacyIdentity"
                Layout.fillWidth: true
                text: "%1：%2".arg(root.diagnosticExportKind === "task"
                    ? "任务 ID" : "运行 ID").arg(root.diagnosticExportIdentity)
                color: root.mutedInk
                wrapMode: Text.WrapAnywhere
                font.pixelSize: 11
            }
        }

        onAccepted: {
            if (root.diagnosticExportKind === "run"
                    && (softwareModel.scanRunning
                        || softwareModel.completedRunId !== root.diagnosticExportIdentity)) {
                root.showDiagnosticActionResult({
                    success: false,
                    message: "运行结果已变化；为避免复用旧诊断，本次导出已拒绝。"})
                return
            }
            diagnosticFileDialog.open()
        }
    }

    FileDialog {
        id: diagnosticFileDialog
        objectName: "diagnosticFileDialog"
        title: "保存脱敏诊断"
        fileMode: FileDialog.SaveFile
        nameFilters: ["诊断 JSON (*.json)"]
        defaultSuffix: "json"

        onAccepted: {
            root.saveDiagnosticFile(selectedFile)
        }
    }

    Dialog {
        id: diagnosticResultDialog
        objectName: "diagnosticResultDialog"
        title: root.diagnosticActionSucceeded ? "诊断操作已完成" : "诊断操作未完成"
        modal: true
        standardButtons: Dialog.Ok
        anchors.centerIn: parent
        width: Math.min(500, root.width - 48)

        contentItem: Label {
            objectName: "diagnosticActionResult"
            text: root.diagnosticActionMessage
            color: root.diagnosticActionSucceeded ? root.ink : "#a56b12"
            wrapMode: Text.Wrap
        }
    }

    Dialog {
        id: projectAuditReportPrivacyDialog
        objectName: "projectAuditReportPrivacyDialog"
        title: "导出项目依赖审计报告？"
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        anchors.centerIn: parent
        width: Math.min(560, root.width - 48)

        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: "将保存当前选中项目、本次审计请求和登记根目录下 npm 直接依赖的 JSON 报告。声明约束、锁定版本、本地安装版本及未知原因分别记录。"
                wrapMode: Text.Wrap
            }
            Label {
                objectName: "projectAuditReportPrivacyDisclosure"
                Layout.fillWidth: true
                text: "报告不包含绝对项目路径或原始诊断。可能包含 URL、凭据、路径或非安全版本文本的值会显示为明确脱敏标记；保存到本机时使用仅当前用户可读写的权限，已存在的目标文件不会覆盖。"
                color: root.mutedInk
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                text: "项目 ID：%1 · 请求 ID：%2".arg(
                    root.projectAuditReportExpectedProjectId,
                    root.projectAuditReportExpectedRequestId)
                color: root.mutedInk
                wrapMode: Text.WrapAnywhere
                font.pixelSize: 10
            }
        }

        onAccepted: projectAuditReportFileDialog.open()
        onRejected: root.cancelProjectAuditReportExport()
    }

    FileDialog {
        id: projectAuditReportFileDialog
        objectName: "projectAuditReportFileDialog"
        title: "保存脱敏项目审计报告"
        fileMode: FileDialog.SaveFile
        nameFilters: ["脱敏项目审计报告 (*.json)"]
        defaultSuffix: "json"

        onAccepted: root.saveSelectedProjectAuditReport(selectedFile)
        onRejected: root.cancelProjectAuditReportExport()
    }

    Dialog {
        id: projectAuditReportResultDialog
        objectName: "projectAuditReportResultDialog"
        title: root.projectAuditReportSucceeded ? "报告已保存" : "报告未保存"
        modal: true
        standardButtons: Dialog.Ok
        anchors.centerIn: parent
        width: Math.min(500, root.width - 48)

        contentItem: Label {
            objectName: "projectAuditReportResultText"
            text: root.projectAuditReportMessage
            color: root.projectAuditReportSucceeded ? root.ink : "#a56b12"
            wrapMode: Text.Wrap
        }
    }

    Connections {
        target: softwareModel
        function onInventoryChanged() {
            root.displayClockMs = Date.now()
            var detailWasOpen = root.detailPanelOpen
            var detailShouldRemainOpen = root.shouldAutoOpenDetailAfterInventory(detailWasOpen)
            if (!searchField.activeFocus && !searchDebounce.running)
                searchField.searchDraft = softwareModel.searchText
            // The detail panel can select one installation instance among
            // several records for the same software. Preserve that stable
            // instance across model notifications instead of snapping back
            // to the row's first instance when an instance-scoped action
            // (such as a Flatpak plan) emits inventoryChanged.
            const preserveTableSelection = root.tableSelectionIndex >= 0
            var selectedInstanceId = root.selectedDetailInstance().instanceId
                    || root.selectedRecord.instanceId || ""
            var selectedRow = -1
            if (selectedInstanceId.length)
                selectedRow = softwareModel.visibleRowForInstance(selectedInstanceId)
            root.setSelected(selectedRow >= 0 ? selectedRow
                              : (softwareModel.visibleCount > 0 ? 0 : -1),
                             detailShouldRemainOpen, false)
            if (preserveTableSelection && selectedRow >= 0)
                root.tableSelectionIndex = selectedRow
            if (root.miseCheckPending && !softwareModel.scanRunning) {
                root.miseCheckPending = false
                root.miseUpdateCheckMessage = "只读检查已完成；结果仅对应当前所选工具。"
            }
            if (root.uvCheckPending && !softwareModel.scanRunning) {
                root.uvCheckPending = false
                root.uvUpdateCheckMessage = "检查流程已结束；请核对该实例的结果和来源时效。"
            }
        }
    }

    Component.onCompleted: {
        root.lazyPagesInitiallyDeferred = !sourceAdapterCenterPageLoader.active
            && !updateCheckPolicyPageLoader.active && !evidencePageLoader.active
        root.detailPanelOpen = root.width >= 1320 && root.height >= 800
        // Component completion order is undefined. Do not select the default
        // and overwrite currentLayoutName before the child store has restored
        // its Settings aliases. All child completion handlers finish first.
        Qt.callLater(function() {
            workbenchLayoutStore.restore()
            root.applyWorkbenchLayout(workbenchLayoutStore.currentName)
        })
        if (softwareModel.visibleCount > 0) {
            setSelected(0, root.width >= 1320 && root.height >= 800, false)
        }
    }

    onWidthChanged: {
        if (width >= 1100)
            compactOrbitExpanded = false
        detailContentLayoutTimer.restart()
        if ((width < 1320 || height < 800) && !detailPanelExplicitlyOpened)
            detailPanelOpen = false
        else
            autoOpenDetailForWideViewport()
    }
    onHeightChanged: {
        detailContentLayoutTimer.restart()
        if ((width < 1320 || height < 800) && !detailPanelExplicitlyOpened)
            detailPanelOpen = false
        else
            autoOpenDetailForWideViewport()
    }

    function commitWorkbenchSearch() {
        searchDebounce.stop()
        softwareModel.setSearchText(searchField.searchDraft)
    }

    onCurrentPageIdChanged: {
        if (currentPageId !== "workbench" && searchDebounce.running)
            commitWorkbenchSearch()
    }

    Shortcut {
        sequence: "Ctrl+F"
        enabled: root.currentPageId === "workbench"
            || root.currentPageId === "agents" || root.currentPageId === "sources"
            || (root.currentPageId === "software-list" && root.softwareListView === "inventory")
        onActivated: {
            if (root.currentPageId === "agents") {
                agentCliPage.focusSearch()
                return
            }
            if (root.currentPageId === "sources") {
                if (sourceAdapterCenterPageLoader.item)
                    sourceAdapterCenterPageLoader.item.focusAdapterSearch()
                return
            }
            const target = root.currentPageId === "workbench" ? searchField : pageSearch
            target.forceActiveFocus()
            target.selectAll()
        }
    }

    Dialog {
        id: pacmanHistoryDialog
        objectName: "pacmanHistoryDialog"
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 32, 980)
        height: Math.min(root.height - 32, 720)
        title: "软件更新历史筛选"
        standardButtons: Dialog.Close

        onOpened: {
            const filters = softwareModel.pacmanUpdateHistoryFilters
            const options = root.historyChoices
            historyInstanceFilter.currentIndex = root.pacmanHistoryOptionIndex(
                options.instances || [], filters.instanceId || "")
            historySourceFilter.currentIndex = root.pacmanHistoryOptionIndex(
                options.sources || [], filters.source || "")
            historyPhaseFilter.currentIndex = root.pacmanHistoryOptionIndex(
                options.phases || [], filters.phase || "")
            historyErrorFilter.currentIndex = root.pacmanHistoryOptionIndex(
                options.errorTypes || [], filters.errorType || "")
            historyRebootFilter.currentIndex = root.pacmanHistoryOptionIndex(
                options.boolean || [], filters.requiresReboot || "all")
            historyInterventionFilter.currentIndex = root.pacmanHistoryOptionIndex(
                options.boolean || [], filters.needsUserIntervention || "all")
            historyDateFilter.text = filters.date || ""
        }

        contentItem: ColumnLayout {
            spacing: 8

            GridLayout {
                Layout.fillWidth: true
                columns: 4
                columnSpacing: 8
                rowSpacing: 6

                Label { text: "软件实例" }
                MotionComboBox {
                    id: historyInstanceFilter
                    objectName: "pacmanHistoryInstanceFilter"
                    Layout.fillWidth: true
                    model: root.historyChoices.instances || []
                    textRole: "label"
                    valueRole: "value"
                    onActivated: root.updatePacmanHistoryFilter("instanceId", currentValue)
                }
                Label { text: "来源" }
                MotionComboBox {
                    id: historySourceFilter
                    objectName: "pacmanHistorySourceFilter"
                    Layout.fillWidth: true
                    model: root.historyChoices.sources || []
                    textRole: "label"
                    valueRole: "value"
                    onActivated: root.updatePacmanHistoryFilter("source", currentValue)
                }

                Label { text: "任务阶段" }
                MotionComboBox {
                    id: historyPhaseFilter
                    objectName: "pacmanHistoryPhaseFilter"
                    Layout.fillWidth: true
                    model: root.historyChoices.phases || []
                    textRole: "label"
                    valueRole: "value"
                    onActivated: root.updatePacmanHistoryFilter("phase", currentValue)
                }
                Label { text: "错误类型" }
                MotionComboBox {
                    id: historyErrorFilter
                    objectName: "pacmanHistoryErrorFilter"
                    Layout.fillWidth: true
                    model: root.historyChoices.errorTypes || []
                    textRole: "label"
                    valueRole: "value"
                    onActivated: root.updatePacmanHistoryFilter("errorType", currentValue)
                }

                Label { text: "任务日期（本地）" }
                MotionTextField {
                    id: historyDateFilter
                    objectName: "pacmanHistoryDateFilter"
                    Layout.fillWidth: true
                    placeholderText: "YYYY-MM-DD"
                    maximumLength: 10
                    onEditingFinished: root.updatePacmanHistoryFilter("date", text)
                }
                Label { text: "需要重启" }
                MotionComboBox {
                    id: historyRebootFilter
                    objectName: "pacmanHistoryRebootFilter"
                    Layout.fillWidth: true
                    model: root.historyChoices.boolean || []
                    textRole: "label"
                    valueRole: "value"
                    onActivated: root.updatePacmanHistoryFilter("requiresReboot", currentValue)
                }

                Label { text: "需要用户介入" }
                MotionComboBox {
                    id: historyInterventionFilter
                    objectName: "pacmanHistoryInterventionFilter"
                    Layout.fillWidth: true
                    model: root.historyChoices.boolean || []
                    textRole: "label"
                    valueRole: "value"
                    onActivated: root.updatePacmanHistoryFilter(
                        "needsUserIntervention", currentValue)
                }
                MotionButton {
                    objectName: "pacmanHistoryClearFilters"
                    text: "清除筛选"
                    onClicked: {
                        softwareModel.clearPacmanUpdateHistoryFilters()
                        historyDateFilter.text = ""
                        historyInstanceFilter.currentIndex = 0
                        historySourceFilter.currentIndex = 0
                        historyPhaseFilter.currentIndex = 0
                        historyErrorFilter.currentIndex = 0
                        historyRebootFilter.currentIndex = 0
                        historyInterventionFilter.currentIndex = 0
                    }
                }
            }

            Label {
                objectName: "pacmanHistoryFilterCount"
                text: "%1 / %2 条任务记录".arg(softwareModel.pacmanUpdateHistoryCount)
                    .arg(softwareModel.pacmanUpdateHistoryTotalCount)
                color: root.mutedInk
            }
            Label {
                objectName: "pacmanHistoryFilterStatus"
                visible: softwareModel.pacmanHistoryFilterStatus.length > 0
                text: softwareModel.pacmanHistoryFilterStatus
                color: "#a56b12"
            }
            Label {
                visible: softwareModel.pacmanUpdateHistoryCount === 0
                text: "没有符合筛选条件的持久任务记录。"
                color: root.mutedInk
            }
            ListView {
                id: pacmanHistoryList
                objectName: "pacmanHistoryFilteredList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 200
                clip: true
                spacing: 6
                model: softwareModel.pacmanUpdateHistory
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: pacmanHistoryList.width
                    height: 186
                    radius: 8
                    color: index % 2 === 0 ? (root.darkMode ? root.nightSurface : "#f7f9ffff") : (root.darkMode ? root.nightSurface : "#eef2fb")
                    border.color: (root.darkMode ? root.nightInset : "#d4def4")
                    Column {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 2
                        LiteralText {
                            objectName: "pacmanHistoryFilteredEntry_" + index
                            width: parent.width
                            text: "%1 · %2 · %3"
                                .arg(new Date(modelData.createdAtUtc).toLocaleString())
                                .arg(modelData.displayState || modelData.taskState || "状态待核实")
                                .arg(modelData.displayFailureStage || "完整事务")
                            color: modelData.resolved ? root.ink : "#986f22"
                            font.pixelSize: 11
                            font.bold: true
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            width: parent.width
                            text: modelData.displaySummary || modelData.displayDetail || ""
                            color: root.mutedInk
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            objectName: "pacmanHistoryChanges_" + index
                            width: parent.width
                            text: modelData.displayComponentChanges || "组件变化待核实。"
                            color: root.mutedInk
                            font.pixelSize: 9
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            objectName: "pacmanHistoryIntervention_" + index
                            width: parent.width
                            text: modelData.displayManualIntervention || "人工处理判断待核实。"
                            color: modelData.manualInterventionState === "required"
                                ? "#b4233c" : root.mutedInk
                            font.pixelSize: 9
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            objectName: "pacmanHistoryRecovery_" + index
                            width: parent.width
                            text: modelData.displayRecovery || "恢复能力待核实。"
                            color: root.mutedInk
                            font.pixelSize: 9
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            width: parent.width
                            text: modelData.displayDiagnostics || ""
                            color: root.mutedInk
                            font.pixelSize: 9
                            maximumLineCount: 2
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                        }
                        Row {
                            spacing: 6
                            MotionButton {
                                objectName: "copyPacmanTaskDiagnostics_" + modelData.taskId
                                text: "复制诊断"
                                font.pixelSize: 9
                                enabled: !!modelData.taskId
                                Accessible.name: "复制任务 %1 的脱敏诊断".arg(modelData.taskId || "")
                                onClicked: root.copyPacmanTaskDiagnostics(modelData.taskId)
                            }
                            MotionButton {
                                objectName: "exportPacmanTaskDiagnostics_" + modelData.taskId
                                text: "导出诊断"
                                font.pixelSize: 9
                                enabled: !!modelData.taskId
                                Accessible.name: "导出任务 %1 的脱敏诊断".arg(modelData.taskId || "")
                                onClicked: root.requestPacmanTaskDiagnosticExport(modelData.taskId)
                            }
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: notificationHistoryDialog
        objectName: "notificationHistoryDialog"
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 32, 980)
        height: Math.min(root.height - 32, 720)
        title: "通知事件历史"
        standardButtons: Dialog.Close
        Material.elevation: 0
        background: Rectangle {
            radius: 26
            antialiasing: true
            color: (root.darkMode ? root.nightSurface : "#f7f8ff")
            border.color: (root.darkMode ? root.nightInset : "#c7d3f0")
        }

        function prepareCloseCaption() {
            const closeButton = standardButton(Dialog.Close)
            if (closeButton)
                closeButton.text = "关闭"
        }
        onAboutToShow: prepareCloseCaption()
        enter: Transition {
            NumberAnimation {
                objectName: "notificationHistoryEnterOpacity"
                property: "opacity"; from: 0; to: 1
                duration: root.reducedMotion ? 0 : 120
            }
            NumberAnimation {
                property: "scale"; from: 0.97; to: 1
                duration: root.reducedMotion ? 0 : 180
                easing.type: Easing.OutCubic
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "opacity"; from: 1; to: 0
                duration: root.reducedMotion ? 0 : 100
            }
        }
        onOpened: {
            prepareCloseCaption()
            const filters = softwareModel.notificationHistoryFilters
            notificationReadFilter.currentIndex = root.pacmanHistoryOptionIndex(
                notificationReadFilter.model, filters.readState || "all")
            notificationPendingFilter.currentIndex = root.pacmanHistoryOptionIndex(
                notificationPendingFilter.model, filters.pendingState || "all")
            notificationCategoryFilter.currentIndex = root.pacmanHistoryOptionIndex(
                notificationCategoryFilter.model, filters.sourceCategory || "")
            notificationOutcomeFilter.currentIndex = root.pacmanHistoryOptionIndex(
                notificationOutcomeFilter.model, filters.outcome || "")
            notificationDateFilter.text = filters.date || ""
            notificationSourceFilter.text = filters.source || ""
            notificationSoftwareFilter.text = filters.software || ""
            const currentDays = Number(softwareModel.notificationHistoryRetentionDays)
            let matched = false
            for (let index = 0; index < notificationRetention.model.length; ++index) {
                if (Number(notificationRetention.model[index].value) === currentDays) {
                    notificationRetention.currentIndex = index
                    matched = true
                    break
                }
            }
            if (!matched) {
                notificationRetention.currentIndex = notificationRetention.model.length - 1
                notificationCustomDays.text = String(currentDays)
            } else {
                notificationCustomDays.text = ""
            }
        }

        contentItem: ColumnLayout {
            spacing: 8

            ScrollView {
                id: notificationFiltersViewport
                objectName: "notificationFiltersViewport"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                Layout.preferredHeight: notificationFiltersGrid.implicitHeight
                Layout.maximumHeight: notificationFiltersGrid.implicitHeight
                clip: true
                contentWidth: availableWidth
                contentHeight: notificationFiltersGrid.implicitHeight
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                function revealFocusedFilter() {
                    const focused = root.activeFocusItem
                    const flickable = contentItem
                    if (!notificationHistoryDialog.opened || !focused || !notificationFiltersGrid
                            || !flickable || flickable.contentY === undefined || flickable.height <= 0)
                        return
                    let control = focused
                    let ancestor = focused.parent
                    while (ancestor && ancestor !== notificationFiltersGrid) {
                        if (ancestor.activeFocus && ancestor.focusPolicy !== undefined)
                            control = ancestor
                        ancestor = ancestor.parent
                    }
                    if (ancestor !== notificationFiltersGrid)
                        return
                    const point = control.mapToItem(notificationFiltersGrid, 0, 0)
                    let next = flickable.contentY
                    if (point.y - 4 < next)
                        next = point.y - 4
                    else if (point.y + control.height + 4 > next + flickable.height)
                        next = point.y + control.height + 4 - flickable.height
                    flickable.contentY = Math.max(0,
                        Math.min(Math.max(0, flickable.contentHeight - flickable.height), next))
                }
                onHeightChanged: revealFocusedFilter()
                Connections {
                    target: root
                    enabled: notificationHistoryDialog.opened
                    function onActiveFocusItemChanged() { notificationFiltersViewport.revealFocusedFilter() }
                }
                GridLayout {
                    id: notificationFiltersGrid
                    width: notificationFiltersViewport.availableWidth
                    columns: 4
                    columnSpacing: 8
                    rowSpacing: 6

                    Label { text: "消息状态" }
                    MotionComboBox {
                        id: notificationReadFilter
                        objectName: "notificationReadFilter"
                        Layout.fillWidth: true
                        model: [
                            { label: "全部", value: "all" },
                            { label: "未读", value: "unread" },
                            { label: "已读", value: "read" }
                        ]
                        textRole: "label"
                        valueRole: "value"
                        onActivated: root.updateNotificationHistoryFilter("readState", currentValue)
                    }
                    Label { text: "事实状态" }
                    MotionComboBox {
                        id: notificationPendingFilter
                        objectName: "notificationPendingFilter"
                        Layout.fillWidth: true
                        model: [
                            { label: "全部", value: "all" },
                            { label: "待处理", value: "pending" },
                            { label: "已解决", value: "resolved" }
                        ]
                        textRole: "label"
                        valueRole: "value"
                        onActivated: root.updateNotificationHistoryFilter("pendingState", currentValue)
                    }

                    Label { text: "来源类别" }
                    MotionComboBox {
                        id: notificationCategoryFilter
                        objectName: "notificationCategoryFilter"
                        Layout.fillWidth: true
                        model: [
                            { label: "全部", value: "" },
                            { label: "系统", value: "system" },
                            { label: "Agent", value: "agent" },
                            { label: "CLI", value: "cli" },
                            { label: "普通应用", value: "application" },
                            { label: "来源未分类", value: "unknown" }
                        ]
                        textRole: "label"
                        valueRole: "value"
                        onActivated: root.updateNotificationHistoryFilter("sourceCategory", currentValue)
                    }
                    Label { text: "结果" }
                    MotionComboBox {
                        id: notificationOutcomeFilter
                        objectName: "notificationOutcomeFilter"
                        Layout.fillWidth: true
                        model: [
                            { label: "全部", value: "" },
                            { label: "待处理", value: "pending" },
                            { label: "失败", value: "failed" },
                            { label: "已完成", value: "completed" }
                        ]
                        textRole: "label"
                        valueRole: "value"
                        onActivated: root.updateNotificationHistoryFilter("outcome", currentValue)
                    }

                    Label { text: "发生日期（本地）" }
                    MotionTextField {
                        id: notificationDateFilter
                        objectName: "notificationDateFilter"
                        Layout.fillWidth: true
                        placeholderText: "YYYY-MM-DD"
                        maximumLength: 10
                        onEditingFinished: root.updateNotificationHistoryFilter("date", text)
                    }
                    Label { text: "来源" }
                    MotionTextField {
                        id: notificationSourceFilter
                        objectName: "notificationSourceFilter"
                        Layout.fillWidth: true
                        placeholderText: "按来源名称筛选"
                        maximumLength: 128
                        onEditingFinished: root.updateNotificationHistoryFilter("source", text)
                    }

                    Label { text: "软件名称" }
                    MotionTextField {
                        id: notificationSoftwareFilter
                        objectName: "notificationSoftwareFilter"
                        Layout.fillWidth: true
                        placeholderText: "按软件名称筛选"
                        maximumLength: 128
                        onEditingFinished: root.updateNotificationHistoryFilter("software", text)
                    }
                    MotionButton {
                        objectName: "notificationHistoryClearFilters"
                        text: "清除筛选"
                        onClicked: {
                            softwareModel.clearNotificationHistoryFilters()
                            notificationDateFilter.text = ""
                            notificationSourceFilter.text = ""
                            notificationSoftwareFilter.text = ""
                            notificationReadFilter.currentIndex = 0
                            notificationPendingFilter.currentIndex = 0
                            notificationCategoryFilter.currentIndex = 0
                            notificationOutcomeFilter.currentIndex = 0
                        }
                    }
                    Label { text: "" }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label { text: "已解决通知保留" }
                MotionComboBox {
                    id: notificationRetention
                    objectName: "notificationHistoryRetention"
                    Layout.preferredWidth: 170
                    model: root.notificationHistoryRetentionOptions
                    textRole: "label"
                    valueRole: "value"
                }
                MotionTextField {
                    id: notificationCustomDays
                    objectName: "notificationHistoryCustomDays"
                    visible: notificationRetention.currentValue === -1
                    Layout.preferredWidth: 130
                    placeholderText: "自定义天数"
                    validator: IntValidator { bottom: 1; top: 2147483647 }
                }
                MotionButton {
                    objectName: "notificationHistoryRetentionSave"
                    text: "保存保留设置"
                    onClicked: {
                        const days = notificationRetention.currentValue === -1
                            ? Number(notificationCustomDays.text)
                            : Number(notificationRetention.currentValue)
                        if (Number.isInteger(days) && days >= 0)
                            softwareModel.setNotificationHistoryRetentionDays(days)
                    }
                }
                Label {
                    objectName: "notificationHistoryRetentionStatus"
                    text: softwareModel.notificationHistoryStatus
                    color: softwareModel.notificationHistoryStatus.indexOf("失败") >= 0
                           || softwareModel.notificationHistoryStatus.indexOf("不可用") >= 0
                        ? "#a56b12" : root.mutedInk
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                }
            }

            Label {
                objectName: "notificationHistoryFilterCount"
                text: "%1 / %2 条事件 · %3 未读 · %4 待处理"
                    .arg(softwareModel.notificationHistoryCount)
                    .arg(softwareModel.notificationHistoryTotalCount)
                    .arg(softwareModel.notificationUnreadCount)
                    .arg(softwareModel.notificationPendingCount)
                color: root.mutedInk
            }
            Label {
                id: notificationHistoryStatusLabel
                objectName: "notificationHistoryStatus"
                text: softwareModel.notificationHistoryStatus
                color: text.indexOf("失败") >= 0 || text.indexOf("不可用") >= 0
                    ? "#a56b12" : root.mutedInk
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
            Label {
                visible: softwareModel.notificationHistoryCount === 0
                text: "没有符合筛选条件的持久通知事件。"
                color: root.mutedInk
            }
            ListView {
                id: notificationHistoryList
                objectName: "notificationHistoryList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 64
                Layout.preferredHeight: 220
                clip: true
                spacing: 6
                model: notificationHistoryDialog.visible ? softwareModel.notificationHistory : []
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: notificationHistoryList.width
                    height: 92
                    radius: 8
                    color: index % 2 === 0 ? (root.darkMode ? root.nightSurface : "#f7f9ffff") : (root.darkMode ? root.nightSurface : "#eef2fb")
                    border.color: (root.darkMode ? root.nightInset : "#d4def4")
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 8
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            LiteralText {
                                objectName: "notificationHistoryEntry_" + index
                                Layout.fillWidth: true
                                text: "%1 · %2 · %3 · %4"
                                    .arg(new Date(modelData.occurredAtUtc).toLocaleString())
                                    .arg(root.notificationSourceCategoryLabel(modelData.sourceCategory))
                                    .arg(modelData.pending ? "待处理" : "已解决")
                                    .arg(modelData.read ? "已读" : "未读")
                                color: modelData.pending ? "#986f22" : root.ink
                                font.pixelSize: 11
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            LiteralText {
                                objectName: "notificationHistoryDetails_" + index
                                Layout.fillWidth: true
                                text: "%1 · %2 · %3 → %4 · %5"
                                    .arg(modelData.summary || "通知事件")
                                    .arg(modelData.softwareName || modelData.sourceName || modelData.sourceId)
                                    .arg(modelData.currentVersion || "")
                                    .arg(modelData.candidateVersion || "")
                                    .arg(root.notificationOutcomeLabel(modelData.outcome))
                                color: root.mutedInk
                                font.pixelSize: 10
                                elide: Text.ElideRight
                            }
                            LiteralText {
                                objectName: "notificationHistoryDelivery_" + index
                                Layout.fillWidth: true
                                text: "桌面投递：%1%2"
                                    .arg(root.notificationDeliveryStateLabel(
                                        modelData.desktopDeliveryState))
                                    .arg(modelData.desktopDeliveryReason
                                        ? " · " + modelData.desktopDeliveryReason : "")
                                color: root.mutedInk
                                font.pixelSize: 9
                                elide: Text.ElideRight
                            }
                        }
                        MotionButton {
                            visible: !modelData.read
                            text: "标记已读"
                            onClicked: softwareModel.markNotificationRead(modelData.eventId, true)
                        }
                    }
                }
            }
        }
    }

    Dialog {
        id: pacmanHistoryRetentionDialog
        objectName: "pacmanHistoryRetentionDialog"
        modal: true
        anchors.centerIn: Overlay.overlay
        width: Math.min(root.width - 40, 620)
        title: "历史保留设置"

        onOpened: {
            const settings = softwareModel.pacmanHistoryRetentionSettings
            const days = Number(settings.taskSummaryRetentionDays)
            let found = false
            for (let index = 0; index < summaryRetentionFilter.model.length; ++index) {
                if (Number(summaryRetentionFilter.model[index].value) === days) {
                    summaryRetentionFilter.currentIndex = index
                    found = true
                    break
                }
            }
            if (!found) {
                summaryRetentionFilter.currentIndex = summaryRetentionFilter.model.length - 1
                customSummaryRetention.text = String(days)
            } else {
                customSummaryRetention.text = ""
            }
            diagnosticRetentionDays.text = String(settings.diagnosticRetentionDays)
            diagnosticCapacityBytes.text = String(settings.diagnosticCapacityBytes)
        }

        contentItem: ColumnLayout {
            spacing: 10
            Label { text: "已完成任务摘要保留期限" }
            MotionComboBox {
                id: summaryRetentionFilter
                objectName: "pacmanHistorySummaryRetention"
                Layout.fillWidth: true
                model: root.pacmanHistorySummaryRetentionOptions
                textRole: "label"
                valueRole: "value"
            }
            MotionTextField {
                id: customSummaryRetention
                objectName: "pacmanHistoryCustomSummaryDays"
                visible: summaryRetentionFilter.currentValue === -1
                Layout.fillWidth: true
                placeholderText: "自定义摘要天数"
                validator: IntValidator { bottom: 1; top: 2147483647 }
            }
            Label { text: "普通诊断日志最长保留天数" }
            MotionTextField {
                id: diagnosticRetentionDays
                objectName: "pacmanHistoryDiagnosticRetentionDays"
                Layout.fillWidth: true
                placeholderText: "默认 30 天，可自定义"
                validator: IntValidator { bottom: 1; top: 2147483647 }
            }
            Label { text: "诊断日志累计上限（字节，最多 1 GiB；0 表示仅保留摘要）" }
            MotionTextField {
                id: diagnosticCapacityBytes
                objectName: "pacmanHistoryDiagnosticCapacityBytes"
                Layout.fillWidth: true
                placeholderText: "默认 1073741824"
                validator: IntValidator { bottom: 0; top: 1073741824 }
            }
            Label {
                Layout.fillWidth: true
                text: softwareModel.pacmanHistoryPersistenceStatus
                color: text.indexOf("失败") >= 0 || text.indexOf("未完成") >= 0
                    ? "#a56b12" : root.mutedInk
                wrapMode: Text.Wrap
            }
        }

        footer: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            MotionButton {
                text: "取消"
                onClicked: pacmanHistoryRetentionDialog.close()
            }
            MotionButton {
                objectName: "pacmanHistoryRetentionSave"
                text: "保存设置"
                enabled: diagnosticRetentionDays.acceptableInput
                    && diagnosticCapacityBytes.acceptableInput
                    && (summaryRetentionFilter.currentValue !== -1
                        || customSummaryRetention.acceptableInput)
                onClicked: {
                    const summaryDays = summaryRetentionFilter.currentValue === -1
                        ? Number(customSummaryRetention.text)
                        : Number(summaryRetentionFilter.currentValue)
                    const saved = softwareModel.setPacmanHistoryRetentionSettings({
                        taskSummaryRetentionDays: summaryDays,
                        diagnosticRetentionDays: Number(diagnosticRetentionDays.text),
                        diagnosticCapacityBytes: Number(diagnosticCapacityBytes.text)
                    })
                    if (saved)
                        pacmanHistoryRetentionDialog.close()
                }
            }
        }
    }

    Timer {
        id: searchDebounce
        interval: 350
        repeat: false
        onTriggered: root.commitWorkbenchSearch()
    }

    Image {
        id: workbenchSceneArt
        objectName: "workbenchSceneArt"
        anchors.fill: parent
        visible: root.currentPageId === "workbench"
        source: Qt.resolvedUrl("assets/floating-city-railing-restored-20261203.png")
        fillMode: Image.PreserveAspectCrop
        asynchronous: true
        mipmap: true
    }

    // Atmospheric perspective belongs behind the foreground artwork. Fade
    // only the distant skyline, preserving the railing, eyes and cat fur.
    Rectangle {
        objectName: "workbenchSkyDepth"
        x: root.navWidth
        width: root.width - x
        height: Math.max(0, root.height - root.tableHeight)
        z: 0.025
        visible: workbenchSceneArt.visible && !root.compactInventoryFirst && !root.lowEffects
        gradient: Gradient {
            GradientStop { position: 0; color: "#24e9efff" }
            GradientStop { position: 0.34; color: "#60fff1fa" }
            GradientStop { position: 0.66; color: "#20eeeaff" }
            GradientStop { position: 1; color: "#00fff5ff" }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: root.compactInventoryFirst
        color: (root.darkMode ? root.nightInset : "#eaf0ff")
        z: 0.05
    }

    Item {
        id: compactWorkbenchBanner
        objectName: "compactWorkbenchBanner"
        x: root.navWidth + 12
        y: 55
        width: root.width - x - 12
        // A tiled 917 × 1030 window is compact by width, but has room for
        // a taller hero. Bound the artwork by both axes, not height alone.
        height: Math.max(144, Math.min(216, Math.round(width * 0.26), Math.round(root.height * 0.28)))
        z: 3
        visible: root.compactInventoryFirst && !root.compactDetailCoversScene
        clip: true
        Rectangle {
            anchors.fill: parent
            color: (root.darkMode ? root.nightInset : "#dbeafe")
        }
        Image {
            anchors.fill: parent
            source: compactWorkbenchBanner.visible ? workbenchSceneArt.source : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            mipmap: true
            Accessible.ignored: true
        }
        Rectangle {
            anchors.fill: parent
            z: 1
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: (root.darkMode ? root.nightSurface : "#f1f1f6ff") }
                GradientStop { position: 0.38; color: (root.darkMode ? root.nightSurface : "#d5ecf3ff") }
                GradientStop { position: 0.61; color: "#3ceaf2ff" }
                GradientStop { position: 0.82; color: "#00ffffff" }
            }
        }
    }

    Image {
        id: heroineTrain
        objectName: "workbenchHeroineTrain"
        // Controlled reconstruction of the occluded lower costume, kept as
        // an independent transparent layer. It is not a recovered source PSD.
        x: heroineLayer.x - heroineLayer.width * 46 / 835.5
        y: heroineLayer.y + heroineLayer.height * 289 / 470.5
        width: heroineLayer.width * 760.2 / 835.5
        height: width * 724 / 2172
        z: 0.1
        visible: heroineLayer.visible && !root.compactInventoryFirst
        opacity: heroineLayer.opacity
        source: visible ? Qt.resolvedUrl("assets/hero/dress-train-reference-restoration-20261203.png") : ""
        sourceSize: Qt.size(Math.min(2172, Math.ceil(width * Screen.devicePixelRatio * 2)),
                            Math.min(724, Math.ceil(height * Screen.devicePixelRatio * 2)))
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
    }

    Image {
        id: heroineLayer
        objectName: "workbenchHeroine"
        // Reference-derived local restoration: appearance and pose were
        // compared in the real Main scene. Hidden pixels are reconstructed,
        // not an approved original transparent source or a full-page UI crop.
        // Head/shoulder geometry and masked unobscured facial pixels are
        // registered separately; the previously reviewed hand stays intact.
        parent: root.compactInventoryFirst ? compactWorkbenchBanner : root.contentItem
        x: root.compactInventoryFirst ? compactWorkbenchBanner.width - width * 0.79
            : root.width * (root.compactOrbit ? 0.20 : 416 / 1672)
        y: root.compactInventoryFirst ? -width * 0.04
            : root.height * (root.shortViewport || root.compactOrbit ? 0.05 : 88 / 941)
        width: root.compactInventoryFirst ? compactWorkbenchBanner.height * 2.23
            : root.width * (root.compactOrbit ? 0.56 : 835.5 / 1672)
        height: width * 941 / 1671
        z: 0.2
        // Ambient motion belongs to the core, crystal, nodes and petals;
        // the large character texture stays anchored and does not redraw.
        readonly property real floatOffsetY: 0
        readonly property point crystalPixelAnchor: Qt.point(637.478254794145, 295.972699742201)
        visible: root.currentPageId === "workbench"
        opacity: root.compactOrbit && !root.compactInventoryFirst ? 0.82 : 1
        source: visible ? Qt.resolvedUrl("assets/hero/heroine-head-visible-restoration-20261203.png") : ""
        // Supersample small displays, never upscale the source on high-DPR
        // screens: extra decoded pixels cannot create missing art detail.
        sourceSize: Qt.size(Math.min(1671, Math.ceil(width * Screen.devicePixelRatio * 2)),
                            Math.min(941, Math.ceil(height * Screen.devicePixelRatio * 2)))
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
    }

    Image {
        id: workbenchCat
        objectName: "workbenchCat"
        z: 0.3
        // Reference-derived cat and its embroidered cloth are one independent
        // foreground layer. Hidden fur/cloth was reconstructed, not recovered
        // from an original transparent source. Keep the reviewed proportions
        // and stop before the native list's hit area.
        parent: root.compactInventoryFirst ? compactWorkbenchBanner : root.contentItem
        x: root.compactInventoryFirst ? compactWorkbenchBanner.width * 0.52 - width / 2
            : root.navWidth + (root.width - root.navWidth) * 26 / 1410
        y: root.compactInventoryFirst ? compactWorkbenchBanner.height - height + 6
            : root.height - root.tableHeight - height - 22
        width: root.compactInventoryFirst ? compactWorkbenchBanner.height * 0.76
            : Math.min(250, Math.max(200, (root.width - root.navWidth) * 250 / 1410))
        height: width * 830 / 1683
        visible: root.currentPageId === "workbench"
            && (root.compactInventoryFirst || !root.compactOrbit)
        source: visible ? Qt.resolvedUrl("assets/hero/cat-pose-registered-20261203.png") : ""
        sourceSize: Qt.size(Math.min(1683, Math.ceil(width * Screen.devicePixelRatio * 2)),
                            Math.min(830, Math.ceil(height * Screen.devicePixelRatio * 2)))
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
    }

    // A fixed-size, cached rim light. No per-frame blur of the scene.
    component SceneLight: Canvas {
        renderTarget: Canvas.Image
        canvasSize: Qt.size(192, 192)
        canvasWindow: Qt.rect(0, 0, 192, 192)
        Accessible.ignored: true
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, 192, 192)
            const wash = ctx.createRadialGradient(96, 96, 0, 96, 96, 96)
            wash.addColorStop(0, "rgba(255,249,235,0.66)")
            wash.addColorStop(0.45, "rgba(255,216,237,0.26)")
            wash.addColorStop(1, "rgba(237,219,255,0)")
            ctx.fillStyle = wash
            ctx.fillRect(0, 0, 192, 192)
        }
    }

    SceneLight {
        objectName: "portraitRim"
        visible: heroineLayer.visible && !root.compactInventoryFirst && !root.lowEffects
        z: 0.24
        width: heroineLayer.width * 0.33
        height: width * 1.32
        x: heroineLayer.x + heroineLayer.width * 0.29
        y: heroineLayer.y - height * 0.25
    }
    SceneLight {
        objectName: "catRim"
        visible: workbenchCat.visible && !root.compactInventoryFirst && !root.lowEffects
        z: 0.31
        x: workbenchCat.x + workbenchCat.width * 0.08
        y: workbenchCat.y - workbenchCat.height * 0.46
        width: workbenchCat.width * 0.79
        height: workbenchCat.height * 1.32
        opacity: 0.66
    }

    Image {
        id: workbenchForegroundRailing
        objectName: "workbenchForegroundRailing"
        // The visible rail crosses the skirt in the approved composition.
        // Keep it above the character art and below the live nodes and list.
        readonly property real referenceScale: Math.min(root.width / 1672, root.height / 941)
        x: root.width - width - workbenchRailingContinuation.width
        y: softwareTable.y - height
        width: 378 * referenceScale
        height: 90 * referenceScale
        z: 0.4
        visible: root.currentPageId === "workbench" && !root.compactOrbit
        source: Qt.resolvedUrl("assets/workbench-foreground-railing-20261205.png")
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
        Accessible.ignored: true
    }

    Image {
        id: workbenchRailingContinuation
        objectName: "workbenchRailingContinuation"
        // The reconstructed part is revealed by the same transition as the
        // detail card. Both sections keep their positions when it closes.
        x: workbenchForegroundRailing.x + workbenchForegroundRailing.width
        y: softwareTable.y - height
        width: 528 * workbenchForegroundRailing.referenceScale
        height: 206 * workbenchForegroundRailing.referenceScale
        z: workbenchForegroundRailing.z
        visible: workbenchForegroundRailing.visible
        opacity: 1 - detailPanel.opacity
        source: Qt.resolvedUrl("assets/workbench-railing-continuation-20261205.png")
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
        Accessible.ignored: true
    }

    Rectangle {
        anchors.fill: parent
        visible: root.currentPageId !== "workbench"
        gradient: Gradient {
            GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#edf4ff") }
            GradientStop { position: 0.48; color: (root.darkMode ? root.nightSurface : "#f5f2ff") }
            GradientStop { position: 1.0; color: (root.darkMode ? root.nightSurface : "#edf7ff") }
        }
    }

    LightMotes {
        parent: root.compactInventoryFirst ? compactWorkbenchBanner : root.contentItem
        x: root.compactInventoryFirst ? 0 : root.navWidth
        y: 0
        width: root.compactInventoryFirst ? compactWorkbenchBanner.width : root.width - root.navWidth
        height: root.compactInventoryFirst ? compactWorkbenchBanner.height : root.height
        z: 2
        running: root.sceneRunning && !root.reducedMotion && !root.lowEffects
            && root.currentPageId === "workbench"
        density: root.softwareOpenGLRenderer ? 3 : 4
        softwareRendererMode: root.softwareOpenGLRenderer
    }

    Item {
        id: foregroundPetals
        objectName: "workbenchForegroundPetals"
        z: 2
        width: root.navWidth + 100
        height: root.height
        visible: !root.lowEffects && root.currentPageId === "workbench" && !root.compactSidebar
            && root.height >= 800
        Accessible.ignored: true
        readonly property bool motionRunning: visible && root.sceneRunning && !root.reducedMotion
        property real drift: 0
        SequentialAnimation on drift {
            running: foregroundPetals.motionRunning
            loops: Animation.Infinite
            NumberAnimation { from: 0; to: -5; duration: 10000; easing.type: Easing.InOutSine }
            NumberAnimation { from: -5; to: 0; duration: 10000; easing.type: Easing.InOutSine }
            onRunningChanged: if (!running) foregroundPetals.drift = 0
        }
        Image {
            objectName: "workbenchForegroundPetalLarge"
            x: root.navWidth - 46
            y: 554 / 941 * root.height + foregroundPetals.drift
            width: 100
            height: width
            source: Qt.resolvedUrl("assets/petal-v4-clean-272.png")
            sourceSize: Qt.size(272, 272)
            fillMode: Image.PreserveAspectFit
            rotation: -70
            mipmap: true
        }
        Image {
            objectName: "workbenchForegroundPetalSmall"
            x: root.navWidth * 0.25
            y: 626 / 941 * root.height - foregroundPetals.drift * 0.4
            width: 34
            height: width
            source: Qt.resolvedUrl("assets/petal-v4-clean-272.png")
            sourceSize: Qt.size(136, 136)
            fillMode: Image.PreserveAspectFit
            rotation: -5
            mipmap: true
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: root.darkMode
        color: root.currentPageId === "workbench" ? "#7010203e" : "#bf101c38"
        z: 0.45
    }
    Rectangle {
        id: sidebar
        objectName: "sidebar"
        x: 0
        y: 0
        z: 8
        width: root.navWidth
        height: root.height
        readonly property real navigationBottom: sidebarNavigation.y + sidebarNavigation.implicitHeight
        readonly property real glassFadeStart: Math.max(0.36, Math.min(0.90,
            (navigationBottom - 40) / Math.max(1, height)))
        readonly property real glassFadeEnd: Math.max(glassFadeStart, Math.min(1,
            (navigationBottom + 30) / Math.max(1, height)))
        gradient: Gradient {
            GradientStop { position: 0.0; color: root.currentPageId === "workbench" ? "#00ffffff" : (root.darkMode ? root.nightSurface : "#e8f1f5ff") }
            GradientStop { position: 0.36; color: root.currentPageId === "workbench" ? "#00ffffff" : (root.darkMode ? root.nightSurface : "#e6f3edff") }
            GradientStop { position: 0.56; color: root.currentPageId === "workbench" ? "#00ffffff" : (root.darkMode ? root.nightInset : "#edf4eaff") }
            GradientStop { position: 0.66; color: root.currentPageId === "workbench" ? "#00ffffff" : (root.darkMode ? root.nightSurface : "#adf5ecff") }
            GradientStop { position: 0.8; color: root.currentPageId === "workbench" ? "#00ffffff" : "#28f5eeff" }
            GradientStop { position: 1.0; color: root.currentPageId === "workbench" ? "#00ffffff" : "#20f1f5ff" }
        }
        border.color: (root.darkMode ? root.nightInset : "#d2daf2")
        border.width: 1

        SceneBackdropBlur {
            objectName: "sidebarBackdropBlur"
            effectEnabled: true
            anchors.fill: parent
            anchors.margins: 1
            backdropSource: workbenchSceneArt
            geometryItem: sidebar
            cornerRadius: 0
            bottomFadeStart: sidebar.glassFadeStart
            bottomFadeEnd: sidebar.glassFadeEnd
        }
        Rectangle {
            objectName: "sidebarGlassTint"
            anchors.fill: parent
            anchors.margins: 1
            visible: root.currentPageId === "workbench"
            gradient: Gradient {
                GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#e8f1f5ff") }
                GradientStop { position: 0.36; color: root.compactSidebar ? (root.darkMode ? root.nightSurface : "#e6f3edff") : (root.darkMode ? root.nightInset : "#e6dce4fb") }
                GradientStop { position: sidebar.glassFadeStart; color: root.compactSidebar ? (root.darkMode ? root.nightSurface : "#e6f3edff") : (root.darkMode ? root.nightSurface : "#e6f3edfb") }
                GradientStop { position: sidebar.glassFadeEnd; color: root.compactSidebar ? "#00f5eeff" : (root.darkMode ? root.nightSurface : "#a6faf7fc") }
                GradientStop { position: 1.0; color: "#00f1f5ff" }
            }
        }

        Column {
            id: sidebarNavigation
            anchors.fill: parent
            anchors.margins: root.ultraCompactSidebar ? 6 : root.compactSidebar ? 8 : 26
            anchors.topMargin: root.compactSidebar ? 8 : 12
            spacing: root.ultraCompactSidebar ? 3 : 6

            Row {
                x: root.compactWorkbench ? (parent.width - 36) / 2 : 0
                width: parent.width - x
                height: root.compactWorkbench ? 46 : root.ultraCompactSidebar ? 54 : 70
                spacing: root.compactSidebar ? 10 : 14
                Image {
                    objectName: "brandMark"
                    width: root.compactSidebar ? 36 : 48
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    source: Qt.resolvedUrl("assets/nav/brand_mark.png")
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                }
                Column {
                    visible: !root.compactSidebar
                    anchors.verticalCenter: parent.verticalCenter
                    LiteralText {
                        objectName: "brandName"
                        text: "Linux 全生态"
                        color: root.ink
                        font.pixelSize: 16
                        font.bold: true
                    }
                    LiteralText {
                        objectName: "brandProduct"
                        text: "软件版本管理中心"
                        color: root.ink
                        font.pixelSize: 14
                        font.bold: true
                    }
                }
            }

            Rectangle { width: parent.width; height: 1; color: (root.darkMode ? root.nightInset : "#d5dcf3"); opacity: 0.9 }
            Item { width: 1; height: root.ultraCompactSidebar ? 3 : 7 }

            Repeater {
                model: [
                    { pageId: "workbench", label: "工作台" },
                    { pageId: "software-list", label: "软件清单", countKind: "inventory" },
                    { pageId: "agents", label: "AI Agent / CLI", countKind: "agents" },
                    { pageId: "updates", label: "更新任务" },
                    { pageId: "sources", label: "来源与适配器", countKind: "adapters" },
                    { spacer: true },
                    { pageId: "insights", label: "系统洞察" },
                    { pageId: "recovery", label: "故障恢复" },
                    { pageId: "settings", label: "设置与偏好" }
                ]
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    id: routeButton
                    objectName: modelData.spacer ? "navSpacer" : "navItem_" + modelData.pageId
                    readonly property string navCountText:
                        modelData.countKind === "inventory"
                            ? root.visualReferenceMode ? "1,248"
                                : Number(softwareModel.displayTotal).toLocaleString(Qt.locale("en_US"), "f", 0)
                        : modelData.countKind === "agents"
                            ? root.visualReferenceMode ? "86"
                                : softwareModel.scanRunning ? "—" : root.cliCountLabel
                        : modelData.countKind === "adapters"
                            ? root.visualReferenceMode ? "9" : root.registeredSourceAdapterCountText()
                        : ""
                    activeFocusOnTab: !modelData.spacer
                    Accessible.role: Accessible.Button
                    Accessible.name: modelData.label || ""
                    Accessible.description: modelData.countKind === "agents" && !root.visualReferenceMode
                        ? root.agentCliOrbitEvidenceDetail() : ""
                    readonly property bool selectedPage: modelData.pageId === root.currentPageId
                    width: parent.width + (root.compactSidebar ? 0 : 14)
                    height: modelData.spacer
                        ? root.ultraCompactSidebar ? 8
                          : root.compactSidebar || root.height < 800 ? 18 : 30
                        : root.ultraCompactSidebar ? 42
                          : root.compactSidebar || root.height < 800 ? 50
                          : index === 0 ? 58 : 50
                    radius: selectedPage ? 15 : 19
                    property bool navHovered: false
                    scale: navHovered && !selectedPage && !root.reducedMotion ? 1.012 : 1.0
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop {
                            position: 0.0
                            color: selectedPage ? "#9652fa" : navHovered ? (root.darkMode ? root.nightInset : "#e9eaff") : "#00ffffff"
                            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 220 } }
                        }
                        GradientStop {
                            position: 0.48
                            color: selectedPage ? "#5868ff" : navHovered ? (root.darkMode ? root.nightSurface : "#eff0ff") : "#00ffffff"
                            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 220 } }
                        }
                        GradientStop {
                            position: 1.0
                            color: selectedPage ? "#63d8fb" : navHovered ? (root.darkMode ? root.nightInset : "#e5f6ff") : "#00ffffff"
                            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 220 } }
                        }
                    }
                    border.color: activeFocus ? root.cyan : selectedPage ? "#a79cff" : "transparent"
                    Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 160 } }
                    Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 120; easing.type: Easing.OutCubic } }

                    Canvas {
                        objectName: "navGlow_" + (modelData.pageId || "spacer")
                        x: -10
                        y: -10
                        width: parent.width + 20
                        height: parent.height + 20
                        opacity: selectedPage ? 1 : 0
                        visible: selectedPage && !root.lowEffects
                        // Painted only when geometry changes; no perpetual repaint timer.
                        onWidthChanged: requestPaint()
                        onHeightChanged: requestPaint()
                        onVisibleChanged: if (visible) requestPaint()
                        onPaint: {
                            const ctx = getContext("2d")
                            ctx.clearRect(0, 0, width, height)
                            const gradient = ctx.createLinearGradient(10, 0, width - 10, 0)
                            gradient.addColorStop(0, "#aa43ff")
                            gradient.addColorStop(0.48, "#6278ff")
                            gradient.addColorStop(1, "#31daff")
                            ctx.strokeStyle = gradient
                            for (let spread = 8; spread >= 0; --spread) {
                                const inset = 10 - spread
                                const radius = 15 + spread
                                const right = width - inset
                                const bottom = height - inset
                                ctx.globalAlpha = spread === 0 ? 0.85 : 0.03 + (8 - spread) * 0.014
                                ctx.lineWidth = spread === 0 ? 1.5 : 2
                                ctx.beginPath()
                                ctx.moveTo(inset + radius, inset)
                                ctx.lineTo(right - radius, inset)
                                ctx.quadraticCurveTo(right, inset, right, inset + radius)
                                ctx.lineTo(right, bottom - radius)
                                ctx.quadraticCurveTo(right, bottom, right - radius, bottom)
                                ctx.lineTo(inset + radius, bottom)
                                ctx.quadraticCurveTo(inset, bottom, inset, bottom - radius)
                                ctx.lineTo(inset, inset + radius)
                                ctx.quadraticCurveTo(inset, inset, inset + radius, inset)
                                ctx.closePath()
                                ctx.stroke()
                            }
                            ctx.globalAlpha = 1
                        }
                        Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 160 } }
                    }
                    Rectangle {
                        objectName: "navHighlight_" + (modelData.pageId || "spacer")
                        x: 1
                        y: 1
                        width: Math.max(0, parent.width - 2)
                        height: Math.max(0, parent.height - 2)
                        radius: Math.max(0, parent.radius - 1)
                        color: "transparent"
                        border.color: selectedPage ? "#e8fbffff" : "transparent"
                        border.width: selectedPage ? 1.25 : 0
                        opacity: selectedPage ? 0.92 : 0
                        visible: selectedPage
                        Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 140 } }
                        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 140 } }
                    }

                    Shortcut {
                        sequence: routeButton.modelData.spacer ? "" : "Ctrl+" + (routeButton.index < 5 ? routeButton.index + 1 : routeButton.index)
                        enabled: !routeButton.modelData.spacer && root.visible && !root.Overlay.overlay.visible
                        onActivated: routeButton.activatePage()
                    }
                    function activatePage() {
                        if (modelData.spacer)
                            return
                        root.currentPageId = modelData.pageId
                        root.currentPageTitle = modelData.label
                    }

                    Keys.onReturnPressed: event => { activatePage(); event.accepted = true }
                    Keys.onEnterPressed: event => { activatePage(); event.accepted = true }
                    Keys.onSpacePressed: event => { activatePage(); event.accepted = true }
                    Rectangle {
                        objectName: "navGlassSheen_" + (modelData.pageId || "spacer")
                        visible: selectedPage
                        x: 2; y: 2
                        width: parent.width - 4
                        height: (parent.height - 4) * 0.52
                        radius: 13
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#23ffffff" }
                            GradientStop { position: 1; color: "#00ffffff" }
                        }
                    }
                    Shape {
                        id: navGlassReflection
                        objectName: "navGlassReflection_" + (modelData.pageId || "spacer")
                        visible: selectedPage && !root.compactSidebar && !root.lowEffects
                        anchors.fill: parent
                        ShapePath {
                            strokeColor: "#55d4faff"
                            strokeWidth: 1
                            fillColor: "transparent"
                            startX: navGlassReflection.width - 33; startY: 11
                            PathCubic {
                                x: navGlassReflection.width - 28; y: navGlassReflection.height - 11
                                control1X: navGlassReflection.width - 9; control1Y: 22
                                control2X: navGlassReflection.width - 15; control2Y: navGlassReflection.height - 22
                            }
                        }
                    }
                    NavGlyph {
                        visible: !modelData.spacer
                        x: root.compactSidebar ? (parent.width - width) / 2 : 22
                        anchors.verticalCenter: parent.verticalCenter
                        pageId: modelData.pageId || ""
                        active: selectedPage
                        stroke: selectedPage ? "#ffffff"
                            : navHovered ? "#5852ef" : (root.darkMode ? root.ink : "#344185")
                    }
                    Row {
                        id: navContents
                        visible: !modelData.spacer && !root.compactSidebar
                        anchors.fill: parent
                        anchors.leftMargin: 66
                        anchors.rightMargin: 6
                        spacing: 8
                        LiteralText {
                            anchors.verticalCenter: parent.verticalCenter
                            width: navCountText.length > 0
                                   ? Math.max(54, navContents.width - navCount.implicitWidth - 10)
                                   : Math.max(70, navContents.width - 10)
                            text: modelData.label || ""
                            color: selectedPage ? "#ffffff" : (root.darkMode ? root.ink : "#34477c")
                            font.pixelSize: 15
                            font.bold: selectedPage
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            id: navCount
                            objectName: "navCount_" + (modelData.pageId || "")
                            visible: navCountText.length > 0
                            anchors.verticalCenter: parent.verticalCenter
                            text: navCountText
                            color: selectedPage ? "#f4f4ff" : root.mutedInk
                            font.pixelSize: 13
                        }
                    }
                    MouseArea {
                        objectName: "navMouseArea_" + modelData.pageId
                        anchors.fill: parent
                        enabled: !modelData.spacer
                        hoverEnabled: true
                        onEntered: parent.navHovered = true
                        onExited: parent.navHovered = false
                        onClicked: parent.activatePage()
                    }
                }
            }

        }

        Rectangle {
            id: systemHealthCard
            objectName: "systemHealthCard"
            readonly property bool compactLayout: root.compactSidebar
                || sidebar.height - sidebar.navigationBottom < 220
            readonly property bool minimalLayout: root.ultraCompactSidebar
                || sidebar.height - sidebar.navigationBottom < 84
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: systemHealthCard.compactLayout ? 8 : 15
            anchors.rightMargin: systemHealthCard.compactLayout ? 8 : 1
            anchors.bottomMargin: systemHealthCard.minimalLayout ? 6 : systemHealthCard.compactLayout ? 10 : 20
            height: systemHealthCard.minimalLayout ? 38
                : systemHealthCard.compactLayout ? 52 : 188
            radius: 19
            gradient: root.compactSidebar ? null : scanCardGradient
            Gradient {
                id: scanCardGradient
                GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#eff9faff") }
                GradientStop { position: 1.0; color: (root.darkMode ? root.nightInset : "#e5eaf0ff") }
            }
            border.color: (root.darkMode ? root.nightInset : "#cbd4f2")
            // The compact toggle has its own glass background and border.
            border.width: root.compactSidebar ? 0 : 1
            color: "transparent"

            Column {
                id: sidebarScanContent
                anchors.fill: parent
                anchors.margins: systemHealthCard.minimalLayout ? 5 : systemHealthCard.compactLayout ? 8 : 14
                anchors.topMargin: systemHealthCard.compactLayout && !root.compactSidebar
                    ? Math.max(5, (parent.height - sidebarScanTitle.implicitHeight) / 2)
                    : systemHealthCard.minimalLayout ? 5 : systemHealthCard.compactLayout ? 8 : 14
                spacing: systemHealthCard.compactLayout ? 4 : 7
                visible: !root.visualReferenceMode && !root.compactSidebar
                readonly property var health: softwareModel.systemHealth || ({})
                readonly property bool hasScanEvidence: softwareModel.completedRunId.length > 0
                readonly property int healthScore: health.score !== undefined ? health.score : 0
                readonly property int healthPassed: health.passed !== undefined ? health.passed : 0
                readonly property int healthTotal: health.total !== undefined ? health.total : 0
                readonly property bool sourcesOk: health.sourcesOk === true
                readonly property bool storageOk: health.storageOk === true
                readonly property string healthTone: !hasScanEvidence ? root.mutedInk
                    : healthScore >= 90 ? "#17a778" : healthScore >= 70 ? "#a56b12" : "#c94b3d"
                readonly property string sourcesValue: !hasScanEvidence ? "未扫描"
                    : sourcesOk ? "正常"
                    : (softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount) + " 项异常"
                readonly property string storageValue: health.storageOk === true ? "正常"
                    : health.storageOk === false ? "偏低" : "未取得"
                readonly property string storageDetail: health.storageTotalBytes > 0
                    ? "主目录分区剩余 " + (health.storageFreeBytes / 1073741824).toFixed(1) + " GiB / "
                        + (health.storageTotalBytes / 1073741824).toFixed(1) + " GiB（"
                        + health.storageFreePercent + "%）"
                    : "无法读取主目录分区容量"
                readonly property string lastScanValue: root.relativeTimeText(health.lastScanMs,
                    root.displayClockMs)
                readonly property string lastScanDetail: health.lastScanMs > 0
                    ? "最近一次本机只读扫描完成于 "
                        + root.formatPlanTimestamp(new Date(health.lastScanMs).toISOString())
                    : "尚未完成本机只读扫描"
                readonly property string scanCountOrigin: !hasScanEvidence ? "尚无完成的本机扫描。"
                    : softwareModel.scanRunning ? "来自上一轮完成的 Core 只读扫描。"
                    : "来自最近完成的 Core 只读扫描。"
                readonly property string scanEvidence: scanCountOrigin + (hasScanEvidence
                    ? " 软件记录 " + root.inventoryRecordCountText() + " 条；来源错误 "
                        + softwareModel.sourceErrorCount + " 项；来源不可用 "
                        + softwareModel.sourceUnavailableCount + " 项；未安装 "
                        + softwareModel.sourceNotInstalledCount + " 项。"
                    : "软件记录和来源诊断数量未知。")
                Row {
                    width: parent.width
                    spacing: 4
                    LiteralText {
                        id: sidebarScanTitle
                        objectName: "sidebarHealthTitle"
                        visible: !root.compactSidebar
                        width: Math.max(0, parent.width
                            - (systemHealthCard.compactLayout ? compactMotionToggle.width + 10 : 0)
                            - (sidebarHealthScore.visible
                               ? sidebarHealthScore.width + sidebarHealthCheck.width + 8 : 0))
                        text: systemHealthCard.compactLayout
                            ? "系统健康 " + sidebarScanContent.healthScore + "%"
                            : "系统健康"
                        color: root.ink
                        font.pixelSize: 14
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        id: sidebarHealthScore
                        objectName: "sidebarHealthScore"
                        visible: !systemHealthCard.minimalLayout && !systemHealthCard.compactLayout
                        text: sidebarScanContent.hasScanEvidence
                            ? sidebarScanContent.healthScore + "%" : "--"
                        color: sidebarScanContent.healthTone
                        font.pixelSize: 14
                        font.bold: true
                        horizontalAlignment: Text.AlignRight
                    }
                    Rectangle {
                        id: sidebarHealthCheck
                        objectName: "sidebarHealthCheck"
                        visible: !systemHealthCard.minimalLayout && !systemHealthCard.compactLayout
                        width: 15; height: 15
                        radius: 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: sidebarScanContent.healthTone
                        LiteralText {
                            anchors.centerIn: parent
                            text: "✓"
                            color: "#ffffff"
                            font.pixelSize: 10
                            font.bold: true
                        }
                    }
                }
                Item {
                    objectName: "sidebarHealthProgress"
                    visible: !systemHealthCard.compactLayout
                    width: parent.width
                    height: 14
                    Rectangle {
                        width: parent.width - 34
                        height: 4
                        radius: 2
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        color: (root.darkMode ? root.nightInset : "#dbe6f7")
                        Rectangle {
                            width: parent.width * (sidebarScanContent.healthTotal > 0
                                ? sidebarScanContent.healthPassed / sidebarScanContent.healthTotal : 0)
                            height: parent.height
                            radius: 2
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: "#35d6a4" }
                                GradientStop { position: 1; color: "#17a778" }
                            }
                        }
                    }
                    LiteralText {
                        objectName: "sidebarHealthCoverage"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: sidebarScanContent.hasScanEvidence
                            ? sidebarScanContent.healthPassed + "/" + sidebarScanContent.healthTotal
                            : "--"
                        color: "#4b75a8"
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                    }
                }
                Rectangle {
                    visible: !systemHealthCard.compactLayout
                    width: parent.width; height: 1
                    color: (root.darkMode ? root.nightInset : "#d4dcf3")
                    opacity: 0.9
                }
                Item {
                    id: sidebarSourceDetailsLink
                    objectName: "sidebarSourceDetailsLink"
                    visible: !systemHealthCard.compactLayout
                    width: parent.width
                    height: 24
                    activeFocusOnTab: visible
                    Accessible.role: Accessible.Button
                    Accessible.name: "查看本机读取诊断"
                    Accessible.description: sidebarScanContent.scanEvidence
                    Keys.onReturnPressed: event => { openDetails(); event.accepted = true }
                    Keys.onSpacePressed: event => { openDetails(); event.accepted = true }
                    function openDetails() {
                        if ((root.diagnosticsForScan || []).length > 0)
                            localScanDiagnosticsDialog.open()
                        else
                            root.openSummaryDestination(0)
                    }
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -3
                        radius: 8
                        color: sidebarSourceDetailsHover.hovered
                            ? (root.darkMode ? root.nightInset : "#eef3ff") : "transparent"
                    }
                    Row {
                        anchors.fill: parent
                        spacing: 6
                        LiteralText {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "●"
                            color: sidebarScanContent.sourcesOk ? "#17a778" : "#a56b12"
                            font.pixelSize: 10
                        }
                        LiteralText {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(0, parent.width - 20 - sidebarHealthSourcesValue.width - 12)
                            text: "来源连接"
                            color: root.ink
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            id: sidebarHealthSourcesValue
                            objectName: "sidebarHealthSourcesValue"
                            anchors.verticalCenter: parent.verticalCenter
                            text: sidebarScanContent.sourcesValue
                            color: sidebarScanContent.sourcesOk ? "#17a778" : "#a56b12"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignRight
                        }
                        LiteralText {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "›"
                            color: root.mutedInk
                            font.pixelSize: 12
                        }
                    }
                    TapHandler { onTapped: sidebarSourceDetailsLink.openDetails() }
                    HoverHandler { id: sidebarSourceDetailsHover; cursorShape: Qt.PointingHandCursor }
                    ToolTip.visible: sidebarSourceDetailsHover.hovered
                    ToolTip.text: sidebarScanContent.scanEvidence
                    ToolTip.delay: 400
                }
                Row {
                    objectName: "sidebarHealthStorageRow"
                    visible: !systemHealthCard.compactLayout
                    width: parent.width
                    height: 24
                    spacing: 6
                    LiteralText {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "▣"
                        color: "#4b75a8"
                        font.pixelSize: 11
                    }
                    LiteralText {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(0, parent.width - 20 - sidebarHealthStorageValue.width - 12)
                        text: "存储空间"
                        color: root.ink
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        id: sidebarHealthStorageValue
                        objectName: "sidebarHealthStorageValue"
                        anchors.verticalCenter: parent.verticalCenter
                        text: sidebarScanContent.storageValue
                        color: sidebarScanContent.storageOk ? "#17a778" : "#a56b12"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    HoverHandler { id: sidebarStorageHover }
                    ToolTip.visible: sidebarStorageHover.hovered
                    ToolTip.text: sidebarScanContent.storageDetail
                    ToolTip.delay: 350
                }
                Row {
                    objectName: "sidebarHealthLastScanRow"
                    visible: !systemHealthCard.compactLayout
                    width: parent.width
                    height: 24
                    spacing: 6
                    LiteralText {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "◷"
                        color: "#4b75a8"
                        font.pixelSize: 11
                    }
                    LiteralText {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(0, parent.width - 20 - sidebarHealthLastScanValue.width - 12)
                        text: "最后检查"
                        color: root.ink
                        font.pixelSize: 12
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        id: sidebarHealthLastScanValue
                        objectName: "sidebarHealthLastScanValue"
                        anchors.verticalCenter: parent.verticalCenter
                        text: sidebarScanContent.lastScanValue
                        color: "#4b75a8"
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                    }
                    HoverHandler { id: sidebarLastScanHover }
                    ToolTip.visible: sidebarLastScanHover.hovered
                    ToolTip.text: sidebarScanContent.lastScanDetail
                    ToolTip.delay: 350
                }
            }

            Column {
                anchors.fill: parent
                anchors.margins: 14
                anchors.topMargin: 20
                spacing: 9
                visible: root.visualReferenceMode && !systemHealthCard.compactLayout
                Row {
                    width: parent.width
                    LiteralText { objectName: "referenceSystemHealthTitle"; text: "系统健康 · 合成样例"; color: root.ink; font.pixelSize: 11; font.bold: true }
                    Item { width: Math.max(0, parent.width - 128); height: 1 }
                    LiteralText { text: "92%"; color: "#17a778"; font.pixelSize: 12; font.bold: true }
                    LiteralText { text: "♥"; color: "#17a778"; font.pixelSize: 12 }
                }
                Item {
                    objectName: "referenceHealthProgress"
                    width: parent.width
                    height: 14
                    Rectangle {
                        width: parent.width - 29
                        height: 4
                        radius: 2
                        anchors.left: parent.left
                        anchors.verticalCenter: parent.verticalCenter
                        color: (root.darkMode ? root.nightInset : "#dbe6f7")
                        Rectangle {
                            width: parent.width * 0.92
                            height: parent.height
                            radius: 2
                            color: "#24c896"
                        }
                    }
                    LiteralText {
                        objectName: "referenceHealthCoverageText"
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        text: "9/9"
                        color: "#4b75a8"
                        font.pixelSize: 10
                    }
                }
                Row {
                    width: parent.width
                    LiteralText { width: parent.width * 0.66; text: "●  同步连接"; color: "#4b75a8"; font.pixelSize: 10 }
                    LiteralText { width: parent.width * 0.34; text: "正常"; color: "#4b75a8"; font.pixelSize: 10; horizontalAlignment: Text.AlignRight }
                }
                Row {
                    width: parent.width
                    LiteralText { width: parent.width * 0.66; text: "▰  存储空间"; color: "#4b75a8"; font.pixelSize: 10 }
                    LiteralText { width: parent.width * 0.34; text: "正常"; color: "#4b75a8"; font.pixelSize: 10; horizontalAlignment: Text.AlignRight }
                }
                Row {
                    width: parent.width
                    LiteralText { width: parent.width * 0.66; text: "◷  最后检查"; color: "#4b75a8"; font.pixelSize: 10 }
                    LiteralText { width: parent.width * 0.34; text: "2 分钟前"; color: "#4b75a8"; font.pixelSize: 10; horizontalAlignment: Text.AlignRight }
                }
            }

            MotionToolButton {
                id: compactMotionToggle
                objectName: "compactMotionToggle"
                visible: systemHealthCard.compactLayout
                x: root.compactSidebar ? (parent.width - width) / 2 : parent.width - width - 8
                y: (parent.height - height) / 2
                width: systemHealthCard.minimalLayout ? 34 : 38
                height: systemHealthCard.minimalLayout ? 24 : 28
                Accessible.name: root.reducedMotion ? "开启动态效果" : "减少动态"
                onClicked: root.setMotionPreference(!root.reducedMotion)
                background: Rectangle {
                    radius: 14
                    color: parent.hovered ? (root.darkMode ? root.nightInset : "#e2e9ff") : root.reducedMotion ? (root.darkMode ? root.nightInset : "#e9eef8") : (root.darkMode ? root.nightSurface : "#eef3ff")
                    border.color: (root.darkMode ? root.nightInset : "#c9d5ef")
                }
                contentItem: LiteralText {
                    text: root.reducedMotion ? "静态" : "动态"
                    color: root.reducedMotion ? root.mutedInk : root.indigo
                    font.pixelSize: 10
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }

    Rectangle {
        id: routedPage
        x: root.navWidth
        y: 0
        width: root.width - root.navWidth
        height: root.height
        z: 2000
        objectName: "routedPage"
        visible: root.currentPageId !== "workbench"
        clip: true
        transform: Translate { y: routedPage.routeOffset }
        property real routeOpacity: 1
        gradient: Gradient {
            GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#eff4ff") }
            GradientStop { position: 0.58; color: (root.darkMode ? root.nightSurface : "#f8f5ff") }
            GradientStop { position: 1.0; color: (root.darkMode ? root.nightSurface : "#edf7ff") }
        }
        readonly property bool shortPage: height < 740
        readonly property int gutter: shortPage ? 14 : 24
        readonly property int bannerHeight: shortPage ? 80 : Math.min(172, height * 0.18)
        readonly property bool splitInventory: root.currentPageId === "software-list"
            && root.softwareListView === "inventory" && root.detailPanelOpen && !root.detailPanelFullPage
        readonly property int inventoryWidth: splitInventory
            ? detailPanel.x - x - gutter - 14 : width - gutter * 2
        Image {
            anchors.fill: parent
            source: routedPage.visible ? workbenchSceneArt.source : ""
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            opacity: root.lowEffects ? 0 : 0.78
        }
        Item {
            width: parent.width
            visible: !root.lowEffects
            height: routedPage.bannerHeight + 40
            clip: true
            Image {
                width: Math.min(parent.width * 0.6, parent.height * 3.7)
                height: width * 941 / 1671
                x: parent.width * (routedPage.splitInventory ? 0.55 : 0.67) - width * 0.52
                y: -height * 0.032
                source: routedPage.visible ? heroineLayer.source : ""
                sourceSize.width: 980
                asynchronous: true
                fillMode: Image.PreserveAspectFit
            }
            Rectangle {
                anchors.fill: parent
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: (root.darkMode ? "#d3172542" : "#f1f4f7ff") }
                    GradientStop { position: 0.34; color: (root.darkMode ? "#95172542" : "#caf3f6ff") }
                    GradientStop { position: 0.62; color: "#00eef5ff" }
                }
            }
        }
        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0.0; color: "#00eaf3ff" }
                GradientStop { position: routedPage.bannerHeight / routedPage.height + 0.03; color: (root.darkMode ? "#9e293959" : "#95eaf2ff") }
                GradientStop { position: 0.78; color: (root.darkMode ? "#90293959" : "#7beaf1ff") }
                GradientStop { position: 1.0; color: "#54e8eeff" }
            }
        }
        property real routeOffset: 0
        property var pageModel: softwareModel
        function playEntrance() {
            if (!root.sceneRunning || !visible) {
                routeEnterAnimation.stop()
                routeFadeAnimation.stop()
                routeOffset = 0
                routeOpacity = 1
                return
            }
            routeOffset = 14
            routeOpacity = 0
            routeEnterAnimation.restart()
            routeFadeAnimation.restart()
        }

        Connections {
            target: root
            function onCurrentPageIdChanged() {
                routedPage.playEntrance()
            }
            function onSceneRunningChanged() {
                if (!root.sceneRunning) routedPage.playEntrance()
            }
        }

        NumberAnimation {
            id: routeEnterAnimation
            target: routedPage
            property: "routeOffset"
            from: 14
            to: 0
            duration: root.reducedMotion ? 0 : 300
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            id: routeFadeAnimation
            target: routedPage
            property: "routeOpacity"
            from: 0
            to: 1
            duration: root.reducedMotion ? 0 : 240
            easing.type: Easing.OutCubic
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: routedPage.gutter
            spacing: routedPage.shortPage ? 8 : 12
            opacity: routedPage.routeOpacity

            ColumnLayout {
                id: routedPageHeader
                objectName: "routedPageHeader"
                Layout.fillWidth: true
                Layout.fillHeight: false
                readonly property int headerHeight: routedPage.shortPage ? 56 : 98
                Layout.minimumHeight: headerHeight
                Layout.preferredHeight: headerHeight
                Layout.maximumHeight: headerHeight
                Layout.alignment: Qt.AlignTop | Qt.AlignLeft
                readonly property bool fullToolbar: !routedPage.shortPage && root.width >= 1210
                spacing: fullToolbar ? 5 : 0
                RowLayout {
                    visible: routedPageHeader.fullToolbar
                    Layout.fillWidth: true
                    Layout.preferredHeight: 34
                    spacing: 10
                    MotionTextField {
                        id: globalInventoryQuery
                        objectName: "globalInventoryQuery"
                        Layout.preferredWidth: Math.min(480, routedPage.width * 0.38)
                        Layout.preferredHeight: 34
                        placeholderText: "搜索全部软件、包名、命令…     Enter"
                        Accessible.name: "在本机清单中搜索"
                        onAccepted: {
                            const query = text.trim()
                            if (!query) return
                            root.softwareListView = "inventory"
                            softwareModel.setFilterMode(0)
                            softwareModel.setSearchText(query)
                            root.currentPageTitle = "软件清单"
                            root.currentPageId = "software-list"
                            clear()
                            pageSearch.forceActiveFocus()
                            pageSearch.selectAll()
                        }
                    }
                    Item { Layout.fillWidth: true }
                    MotionButton {
                        text: "本机清单  " + root.inventoryRecordCountText()
                        onClicked: {
                            root.softwareListView = "inventory"
                            root.currentPageTitle = "软件清单"
                            root.currentPageId = "software-list"
                        }
                    }
                    MotionButton {
                        text: "更新候选  " + root.overviewCandidateMetricText()
                        onClicked: root.openSummaryDestination(2)
                    }
                    MotionButton {
                        text: "来源  " + root.registeredSourceAdapterCountText()
                        onClicked: root.openSummaryDestination(0)
                    }
                    MotionButton {
                        objectName: "routedNotificationHistory"
                        text: "通知记录"
                        onClicked: notificationHistoryDialog.open()
                    }
                }
                RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 12
                Rectangle {
                    Layout.preferredWidth: 46
                    Layout.preferredHeight: 46
                    radius: 16
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#f5f1ff") }
                        GradientStop { position: 1.0; color: (root.darkMode ? root.nightInset : "#e9f8ff") }
                    }
                    border.color: (root.darkMode ? root.nightInset : "#d2d7f8")
                    NavGlyph {
                        anchors.centerIn: parent
                        pageId: root.currentPageId
                        active: true
                        opticalAligned: false
                        stroke: root.indigo
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    LiteralText {
                        visible: false
                        text: ""
                        color: root.cyan
                        font.pixelSize: 9
                        font.weight: Font.DemiBold
                        font.letterSpacing: 1.1
                    }
                    LiteralText {
                        id: routedPageTitle
                        text: root.currentPageTitle
                        color: root.ink
                        font.pixelSize: routedPage.shortPage ? 24 : 31
                        font.weight: Font.DemiBold
                    }
                    LiteralText {
                        objectName: "routedPageDescription"
                        Layout.fillWidth: true
                        text: root.routeDescription()
                        color: root.mutedInk
                        font.pixelSize: routedPage.shortPage ? 12 : 14
                        elide: Text.ElideRight
                    }
                }

                StatusPill {
                    id: localScanStatusPill
                    objectName: "routedPageStatusPill"
                    Layout.alignment: Qt.AlignVCenter
                    label: root.routeStatusLabel()
                    tone: root.routeStatusTone()
                    pulse: softwareModel.scanRunning
                    readonly property bool hasDiagnostics: !root.visualReferenceMode
                        && (root.diagnosticsForScan || []).length > 0
                    activeFocusOnTab: hasDiagnostics
                    Accessible.role: hasDiagnostics ? Accessible.Button : Accessible.StaticText
                    Accessible.name: label
                    Keys.onReturnPressed: if (hasDiagnostics) localScanDiagnosticsDialog.open()
                    Keys.onSpacePressed: if (hasDiagnostics) localScanDiagnosticsDialog.open()
                    TapHandler {
                        enabled: localScanStatusPill.hasDiagnostics
                        onTapped: localScanDiagnosticsDialog.open()
                    }
                    HoverHandler {
                        enabled: localScanStatusPill.hasDiagnostics
                        cursorShape: Qt.PointingHandCursor
                    }
                }
                }
            }

            RowLayout {
                id: softwareListSections
                objectName: "softwareListSections"
                visible: root.currentPageId === "software-list"
                Layout.maximumWidth: routedPage.inventoryWidth
                Layout.minimumWidth: 0
                Layout.fillWidth: true
                Layout.fillHeight: false
                Layout.minimumHeight: visible ? 42 : 0
                Layout.preferredHeight: visible ? 42 : 0
                Layout.maximumHeight: visible ? 42 : 0
                spacing: 8

                MotionButton {
                    objectName: "softwareInventoryTab"
                    text: "本机软件"
                    highlighted: root.softwareListView === "inventory"
                    onClicked: root.softwareListView = "inventory"
                }
                MotionButton {
                    objectName: "projectDependencyAuditTab"
                    text: "项目依赖审计"
                    highlighted: root.softwareListView === "projects"
                    onClicked: root.softwareListView = "projects"
                }
                Item { Layout.fillWidth: true }
                LiteralText {
                    visible: root.softwareListView === "projects"
                    text: "项目只在明确登记并手动审计后读取"
                    color: root.mutedInk
                    font.pixelSize: 12
                }
            }

            RowLayout {
                id: inventoryChipFilters
                readonly property bool tiles: !routedPage.shortPage && routedPage.inventoryWidth >= 740
                objectName: "inventoryChipFilters"
                z: 1
                visible: root.currentPageId === "software-list"
                    && root.softwareListView === "inventory"
                Layout.maximumWidth: routedPage.inventoryWidth
                Layout.minimumWidth: 0
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? (tiles ? 76 : 36) : 0
                Layout.minimumHeight: visible ? (tiles ? 76 : 36) : 0
                Layout.maximumHeight: visible ? (tiles ? 76 : 36) : 0
                spacing: 8

                Flickable {
                    id: chipViewport
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    clip: true
                    contentWidth: chipStrip.implicitWidth
                    contentHeight: height
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                    Row {
                        id: chipStrip
                        spacing: 5
                        Repeater {
                            model: [
                                { mode: 0, label: "全部软件" },
                                { mode: 12, label: "可更新" },
                                { mode: 15, label: "AI Agent" },
                                { mode: 16, label: "开发工具" },
                                { mode: 14, label: "系统包与内核" },
                                { mode: 2, label: "桌面应用" }
                            ]
                            delegate: MotionButton {
                                required property var modelData
                                objectName: "inventoryChip_" + modelData.mode
                                readonly property int filterTotal: softwareModel.inventoryFilterCounts[modelData.mode]
                                text: modelData.label + "  " + (modelData.mode === 12 && root.unresolvedChecks > 0
                                    ? (filterTotal > 0 ? "≥" + filterTotal : "待查") : filterTotal)
                                highlighted: softwareModel.filterMode === modelData.mode
                                id: categoryChip
                                leftPadding: 2; rightPadding: 2
                                height: inventoryChipFilters.tiles ? 72 : 32
                                width: inventoryChipFilters.tiles ? Math.max(99, (chipViewport.width - 32) / 6)
                                    : Math.max(91, chipSize.advanceWidth + 28)
                                TextMetrics { id: chipSize; font.pixelSize: 11; text: categoryChip.text }
                                contentItem: Column {
                                    Item {
                                        width: parent.width; height: 32
                                        NavGlyph {
                                            id: categoryGlyph
                                            opticalAligned: false
                                            scale: 0.74
                                            visible: inventoryChipFilters.tiles && parent.width >= 80
                                            width: 17; height: 17
                                            y: 8
                                            x: Math.max(0, (parent.width - chipCaption.contentWidth - 29) / 2)
                                            pageId: ({0:"software-list", 12:"updates", 15:"agents", 16:"settings", 14:"sources", 2:"workbench"})[categoryChip.modelData.mode]
                                            stroke: categoryChip.highlighted ? "white" : categoryChip.modelData.mode === 12 ? root.mint : root.indigo
                                        }
                                    LiteralText {
                                        id: chipCaption
                                        leftPadding: categoryGlyph.visible ? 26 : 0
                                        width: parent.width; height: 32
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                        font.pixelSize: inventoryChipFilters.tiles && categoryChip.width >= 104 ? 12 : 11
                                        color: categoryChip.highlighted ? "white" : root.mutedInk
                                        text: inventoryChipFilters.tiles ? categoryChip.modelData.label : categoryChip.text
                                        elide: Text.ElideRight
                                    }
                                    }
                                    LiteralText {
                                        visible: inventoryChipFilters.tiles
                                        width: parent.width
                                        horizontalAlignment: Text.AlignHCenter
                                        font.pixelSize: 21
                                        font.weight: Font.Bold
                                        color: categoryChip.highlighted ? "white"
                                            : categoryChip.modelData.mode === 12 ? (root.darkMode ? root.mint : "#057f83") : root.ink
                                        text: categoryChip.text.split("  ").pop()
                                    }
                                }
                                onClicked: softwareModel.setFilterMode(modelData.mode)
                                Accessible.name: text + "，筛选"
                            }
                        }
                    }
                }
                MotionButton {
                    objectName: "inventoryCheckUpdatesButton"
                    Layout.preferredHeight: 32
                    leftPadding: 14; rightPadding: 14
                    Layout.preferredWidth: 106
                    text: softwareModel.scanRunning ? "正在检查…" : "检查更新"
                    enabled: !softwareModel.scanRunning
                    Accessible.name: softwareModel.scanRunning
                        ? "更新检查进行中" : "检查全部管理器的只读更新候选"
                    Accessible.description: "对 pacman、Flatpak、npm、pipx 执行只读候选查询；不安装、不更新，结果写入候选列。"
                    onClicked: softwareModel.checkForUpdates()
                }

            }
            RowLayout {
                Layout.maximumWidth: routedPage.inventoryWidth
                Layout.fillWidth: true
                Layout.preferredHeight: 40
                visible: inventoryChipFilters.visible
                spacing: 9
                MotionTextField {
                    id: pageSearch
                    objectName: "inventorySearchField"
                    visible: root.currentPageId === "software-list"
                        && root.softwareListView === "inventory"
                    Layout.preferredWidth: Math.min(195, routedPage.inventoryWidth * 0.25)
                    Layout.minimumWidth: 0
                    Layout.fillWidth: false
                    Layout.maximumHeight: visible ? 1000000 : 0
                    Layout.preferredHeight: visible ? -1 : 0
                    Layout.minimumHeight: visible ? -1 : 0
                    placeholderText: "搜索本机已发现的软件"
                    text: routedPage.pageModel.searchText
                    onTextEdited: routedPage.pageModel.setSearchText(pageSearch.text)
                }

                Flickable {
                    id: inventoryManagerFilters
                    objectName: "inventoryManagerFilters"
                    visible: root.currentPageId === "software-list"
                        && root.softwareListView === "inventory"
                    Layout.maximumWidth: routedPage.inventoryWidth
                    Layout.minimumWidth: 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? 40 : 0
                    Layout.maximumHeight: visible ? 40 : 0
                    Layout.minimumHeight: visible ? 40 : 0
                    clip: true
                    contentWidth: inventoryManagerFilterRow.implicitWidth
                    contentHeight: height
                    flickableDirection: Flickable.HorizontalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                    Row {
                        id: inventoryManagerFilterRow
                        spacing: 7
                        height: parent.height
                        Repeater {
                            model: [
                                { mode: 0, label: "全部软件" },
                                { mode: 1, label: "pacman" },
                                { mode: 2, label: "桌面应用" },
                                { mode: 3, label: "npm" },
                                { mode: 4, label: "RPM" },
                                { mode: 5, label: "Flatpak" },
                                { mode: 6, label: "dpkg" },
                                { mode: 7, label: "pipx" },
                                { mode: 8, label: "mise" },
                                { mode: 9, label: "uv" },
                                { mode: 10, label: "pnpm" },
                                { mode: 11, label: "Bun" }
                            ]
                            delegate: MotionButton {
                                required property var modelData
                                leftPadding: 5; rightPadding: 5
                                font.pixelSize: 12
                                width: Math.max(78, (inventoryManagerFilters.width + 7) / Math.max(1, Math.floor((inventoryManagerFilters.width + 7) / 85)) - 7)
                                objectName: "inventoryFilter_" + modelData.mode
                                text: modelData.label
                                highlighted: softwareModel.filterMode === modelData.mode
                                height: 32
                                onClicked: softwareModel.setFilterMode(modelData.mode)
                            }
                        }
                    }
                }

            }

            LiteralText {
                visible: root.currentPageId === "software-list"
                    && root.softwareListView === "inventory"
                    && routedPage.pageModel.visibleCount === 0
                Layout.preferredHeight: visible ? -1 : 0
                Layout.maximumHeight: visible ? 1000000 : 0
                Layout.minimumHeight: visible ? -1 : 0
                text: routedPage.pageModel.recordCount === 0 ? "尚未发现软件记录" : "没有匹配的软件"
                color: root.mutedInk
                font.pixelSize: 15
            }

            Rectangle {
                id: inventoryListSurface
                objectName: "inventoryListSurface"
                visible: root.currentPageId === "software-list"
                    && root.softwareListView === "inventory"
                    && routedPage.pageModel.visibleCount > 0
                Layout.maximumWidth: routedPage.inventoryWidth
                Layout.minimumWidth: 0
                Layout.fillWidth: true
                Layout.maximumHeight: visible ? 1000000 : 0
                Layout.fillHeight: visible
                Layout.preferredHeight: visible
                    ? (routedPage.pageModel.visibleCount > 7 ? -1
                        : Math.max(220, Math.min(475, root.height - 330)))
                    : 0
                Layout.minimumHeight: visible ? 180 : 0
                Layout.alignment: Qt.AlignTop
                radius: 18
                color: root.lowEffects ? (root.darkMode ? root.nightSurface : "#ffffff") : (root.darkMode ? root.nightSurface : "#eff8f9ff")
                border.color: root.line

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 28
                        LiteralText {
                            Layout.fillWidth: true
                            text: "%1 项软件    /    安装版本与渠道候选".arg(softwareModel.visibleCount)
                            color: root.mutedInk
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MotionButton {
                            objectName: "inventorySortButton"
                            Layout.preferredWidth: 120
                            Layout.preferredHeight: 28
                            text: softwareModel.sortDescending ? "更新优先 ↓" : "更新优先 ↑"
                            onClicked: softwareModel.toggleSortOrder()
                        }
                        MotionButton {
                            id: inventoryColumnsButton
                            objectName: "inventoryColumnsButton"
                            Layout.preferredWidth: 84
                            Layout.preferredHeight: 28
                            text: "列设置"
                            onClicked: inventoryColumns.open()
                            InventoryColumns {
                                id: inventoryColumns
                                objectName: "inventoryColumns"
                                y: inventoryColumnsButton.height
                            }
                        }
                        MotionButton {
                            objectName: "inventorySelectionReview"
                            text: "预检选择  " + root.safeBatchUpdateSelection.length
                            Layout.preferredHeight: 28
                            enabled: root.safeBatchUpdateSelection.length > 0
                            Accessible.description: "进入更新任务核对选择，不自动生成或执行计划"
                            onClicked: root.openSummaryDestination(2)
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: root.line
                    }

                    ListView {
                        id: inventoryPageList
                        reuseItems: true
                        objectName: "inventoryPageList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: inventoryListSurface.visible ? routedPage.pageModel : null
                        readonly property bool wide: width >= 712
                        readonly property bool medium: width >= 548
                        readonly property int versionWidth: wide ? 90 : 118
                        readonly property int targetWidth: wide && root.showLatestVersionColumn ? 95 : 0
                        readonly property int managerWidth: medium && root.showSourceColumn ? 94 : 0
                        readonly property int copiesWidth: wide && root.showInstanceColumn ? 62 : 0
                        readonly property int riskWidth: wide && root.showRiskColumn ? 63 : 0
                        readonly property int dateWidth: width >= 918 && root.showLastCheckedColumn ? 92 : 0
                        readonly property int statusWidth: root.showStatusColumn ? 90 : 0
                        readonly property int nameWidth: Math.max(82, width - 118 - versionWidth - targetWidth
                            - managerWidth - copiesWidth - riskWidth - dateWidth - statusWidth)
                        headerPositioning: ListView.OverlayHeader
                        header: Rectangle {
                            z: 2
                            objectName: "inventoryLedgerHeader"
                            width: inventoryPageList.width
                            height: 32
                            radius: 8
                            color: (root.darkMode ? root.nightInset : "#e8edff")
                            Row {
                                x: 41
                                anchors.verticalCenter: parent.verticalCenter
                                Repeater {
                                    model: [
                                        ["软件名称", inventoryPageList.nameWidth],
                                        [inventoryPageList.wide || !root.showLatestVersionColumn ? "当前版本" : "本机 / 渠道候选", inventoryPageList.versionWidth],
                                        ["渠道候选", inventoryPageList.targetWidth],
                                        ["管理器", inventoryPageList.managerWidth],
                                        ["实例", inventoryPageList.copiesWidth],
                                        ["风险", inventoryPageList.riskWidth],
                                        ["最后检查", inventoryPageList.dateWidth],
                                        ["检查状态", inventoryPageList.statusWidth],
                                        ["操作", 62]
                                    ]
                                    delegate: LiteralText {
                                        required property var modelData
                                        text: modelData[0]
                                        width: modelData[1]
                                        visible: width > 0
                                        color: root.mutedInk
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }
                        }
                        activeFocusOnTab: visible && count > 0
                        keyNavigationEnabled: true
                        Keys.onReturnPressed: if (currentIndex >= 0) root.openInventoryDetail(currentIndex)
                        Keys.onEnterPressed: if (currentIndex >= 0) root.openInventoryDetail(currentIndex)
                        Keys.onSpacePressed: if (currentIndex >= 0) root.openInventoryDetail(currentIndex)
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                        delegate: Rectangle {
                            id: inventoryRow
                            objectName: "inventoryPageRow_" + index
                            required property int index
                            required property string displayName
                            required property string category
                            required property string currentVersion
                            required property string latestVersion
                            required property string source
                            required property string identityManager
                            required property string identityScope
                            required property string iconName
                            required property string status
                            required property string instances
                            required property string softwareId
                            required property string instanceId
                            required property string updateStatus
                            required property string risk
                            required property string updateCheckedAtUtc
                            width: inventoryPageList.width
                            height: appearance.denseRows ? 46 : inventoryPageList.wide ? 52 : 58
                            radius: 10
                            property bool rowHovered: false
                            ListView.onPooled: rowHovered = false
                            readonly property bool selected: root.selectedIndex === inventoryRow.index
                            readonly property bool keyboardCurrent: inventoryPageList.activeFocus
                                && inventoryPageList.currentIndex === index
                            Accessible.role: Accessible.Button
                            Accessible.name: displayName + "，当前版本 " + currentVersion
                            Accessible.onPressAction: root.openInventoryDetail(index)
                            color: selected ? (root.darkMode ? root.nightInset : "#e5e5ff") : rowHovered ? (root.darkMode ? root.nightSurface : "#f0f4ff") : index % 2 ? (root.darkMode ? root.nightSurface : "#6dffffff") : (root.darkMode ? root.nightSurface : "#acffffff")
                            border.width: keyboardCurrent ? 2 : selected || rowHovered ? 1 : 0
                            border.color: keyboardCurrent ? root.indigo
                                : selected ? "#7467f3" : rowHovered ? "#b7c8f5" : (root.darkMode ? root.nightInset : "#d6dff2")
                            scale: rowHovered && !root.reducedMotion ? 1.004 : 1
                            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                            Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 150; easing.type: Easing.OutCubic } }

                            MouseArea {
                                anchors.fill: parent
                                anchors.leftMargin: 41
                                anchors.rightMargin: 73
                                onClicked: root.openInventoryDetail(inventoryRow.index)
                            }
                            Row {
                                x: 9
                                height: parent.height
                                MotionCheckBox {
                                    objectName: "inventorySelect_" + inventoryRow.index
                                    width: 32; height: parent.height
                                    padding: 0
                                    checked: root.safeBatchUpdateSelection.indexOf(inventoryRow.instanceId) >= 0
                                    enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                        && root.batchChoiceSelectable(inventoryRow.instanceId)
                                    Accessible.name: "选择安装实例 " + inventoryRow.displayName
                                    Accessible.description: inventoryRow.source + " · " + inventoryRow.currentVersion
                                    onClicked: softwareModel.setBatchUpdateInstanceSelected(inventoryRow.instanceId, checked)
                                }
                                Rectangle {
                                    width: 37
                                    height: 37; anchors.verticalCenter: parent.verticalCenter
                                    radius: 13
                                    color: (root.darkMode ? root.nightSurface : "#ffffffff")
                                    border.width: 1
                                    border.color: (root.darkMode ? root.nightInset : "#d9dff3")
                                    Image {
                                        id: inventoryItemIcon
                                        sourceSize.width: source.toString().endsWith(".svg") ? 96 : -1
                                        anchors.fill: parent
                                        anchors.margins: 2
                                        source: root.appIconForRecord({ displayName: inventoryRow.displayName,
                                                                       iconName: inventoryRow.iconName })
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        mipmap: true
                                        visible: status === Image.Ready
                                    }
                                    Image {
                                        anchors.centerIn: parent
                                        width: 25
                                        height: 25
                                        source: root.packageFallbackIcon
                                        visible: inventoryItemIcon.status !== Image.Ready
                                        Accessible.name: "通用软件包图标；未提供专属图标"
                                    }
                                }

                                Column {
                                    width: inventoryPageList.nameWidth - 37
                                    anchors.verticalCenter: parent.verticalCenter
                                    LiteralText {
                                        width: parent.width - 5
                                        leftPadding: 6
                                        text: inventoryRow.displayName
                                        color: root.ink
                                        font.pixelSize: 13; font.weight: Font.DemiBold
                                        elide: Text.ElideRight
                                    }
                                    LiteralText {
                                        width: parent.width - 5; leftPadding: 6
                                        text: [inventoryRow.category,
                                            !inventoryPageList.medium && root.showSourceColumn ? inventoryRow.source : "",
                                            !inventoryPageList.wide && root.showInstanceColumn ? inventoryRow.instances : ""].filter(Boolean).join(" · ")
                                        color: root.mutedInk; font.pixelSize: 11; elide: Text.ElideRight
                                    }
                                }
                                Column {
                                    width: inventoryPageList.versionWidth
                                    anchors.verticalCenter: parent.verticalCenter
                                    LiteralText { width: parent.width - 5; text: inventoryRow.currentVersion || "未登记"; color: root.ink; font.pixelSize: 12; elide: Text.ElideRight }
                                    LiteralText {
                                        visible: !inventoryPageList.wide && root.showLatestVersionColumn
                                        width: parent.width - 4; text: "渠道候选 " + inventoryRow.latestVersion
                                        color: root.mutedInk; font.pixelSize: 11; elide: Text.ElideRight
                                    }
                                }
                                LedgerValue {
                                    width: inventoryPageList.targetWidth
                                    text: inventoryRow.latestVersion || "未检查"
                                    color: inventoryRow.updateStatus === "candidate" ? "#007e73" : root.mutedInk
                                    font.weight: Font.DemiBold
                                }
                                Item {
                                    width: inventoryPageList.managerWidth
                                    height: parent.height
                                    visible: width > 0
                                    ManagerIdentityBadge {
                                        anchors.verticalCenter: parent.verticalCenter
                                        markSize: 18
                                        managerId: inventoryRow.identityManager
                                    }
                                    LedgerValue {
                                        x: 23
                                        width: Math.max(0, parent.width - x)
                                        text: root.managerIdentityLabel(inventoryRow.identityManager)
                                             || root.inventorySourceLabel(inventoryRow.source, inventoryRow.identityScope)
                                    }
                                }
                                LedgerValue {
                                    width: inventoryPageList.copiesWidth
                                    text: inventoryRow.instances.replace(/^(\d+)\s*个.*$/, "$1")
                                    leftPadding: 7
                                }
                                LedgerValue { width: inventoryPageList.riskWidth; text: inventoryRow.risk && inventoryRow.risk !== "未知" ? inventoryRow.risk : "未评估"; font.pixelSize: 11 }
                                LedgerValue { width: inventoryPageList.dateWidth; text: inventoryRow.updateCheckedAtUtc.substring(0,10) || "未检查"; font.pixelSize: 11 }
                                Item {
                                    width: inventoryPageList.statusWidth
                                    height: parent.height
                                    visible: width > 0
                                    Rectangle {
                                        visible: root.showStatusColumn
                                        width: 79
                                        height: 23; anchors.verticalCenter: parent.verticalCenter
                                        radius: 12
                                        color: inventoryRow.updateStatus === "candidate" ? (root.darkMode ? root.nightInset : "#d9f8ee")
                                            : inventoryRow.updateStatus === "up_to_date" ? (root.darkMode ? root.nightInset : "#e7ebf4") : inventoryRow.updateStatus === "unavailable" ? "#ffe3d8" : (root.darkMode ? root.nightInset : "#e7ebf6")
                                        border.color: inventoryRow.updateStatus === "candidate" ? "#afe8d4" : "#e5dece"
                                        LiteralText {
                                            anchors.centerIn: parent
                                            width: parent.width - 10
                                            text: inventoryRow.status || "状态未知"
                                            color: inventoryRow.updateStatus === "candidate" ? "#147b5c" : root.mutedInk
                                            font.pixelSize: 10
                                            font.weight: Font.DemiBold
                                            horizontalAlignment: Text.AlignHCenter
                                            elide: Text.ElideRight
                                        }
                                    }

                                }
                                MotionButton {
                                    objectName: "inventoryRowOpen_" + inventoryRow.index
                                    highlighted: inventoryRow.selected
                                    width: 62
                                    height: 29; anchors.verticalCenter: parent.verticalCenter
                                    text: "详情"
                                    onClicked: {
                                        if (root.detailPanelFullPage) root.openInventoryDetail(inventoryRow.index)
                                        else root.setSelected(inventoryRow.index)
                                    }
                                    Accessible.name: "打开 " + inventoryRow.displayName + " 详情"
                                }
                            }

                            HoverHandler { onHoveredChanged: inventoryRow.rowHovered = hovered }
                        }
                    }
                }
            }

            ColumnLayout {
                id: projectAuditPage
                objectName: "projectDependencyAuditPage"
                visible: root.currentPageId === "software-list"
                    && root.softwareListView === "projects"
                Layout.fillWidth: true
                Layout.maximumHeight: visible ? 1000000 : 0
                Layout.fillHeight: visible
                Layout.preferredHeight: visible ? -1 : 0
                Layout.minimumHeight: visible ? -1 : 0
                spacing: 10

                RowLayout {
                    Layout.fillHeight: false
                    Layout.fillWidth: true
                    spacing: 8
                    MotionTextField {
                        id: projectRootInput
                        objectName: "projectRootPathInput"
                        Layout.fillWidth: true
                        placeholderText: "选择或输入已登记项目的绝对路径"
                        onAccepted: {
                            const result = softwareModel.registerProject(text, ["npm"])
                            root.projectRegistrationMessage = result.detail || "项目登记失败。"
                            if (result.success)
                                text = ""
                        }
                    }
                    MotionButton {
                        objectName: "browseProjectRootButton"
                        text: "选择项目目录"
                        onClicked: projectRootPicker.open()
                    }
                    MotionButton {
                        objectName: "registerProjectButton"
                        text: "登记 npm 项目"
                        onClicked: {
                            const result = softwareModel.registerProject(
                                        projectRootInput.text, ["npm"])
                            root.projectRegistrationMessage = result.detail || "项目登记失败。"
                            if (result.success)
                                projectRootInput.text = ""
                        }
                    }
                }

                FolderDialog {
                    id: projectRootPicker
                    title: "选择要登记的项目根目录"
                    onAccepted: projectRootInput.text = selectedFolder.toLocalFile()
                }

                LiteralText {
                    objectName: "registeredProjectsStatusText"
                    Layout.fillHeight: false
                    Layout.fillWidth: true
                    text: (softwareModel.registeredProjectsStatus
                        || "尚未登记项目；不会自动搜索工作目录。")
                        + (root.projectRegistrationMessage.length > 0
                           ? "\n" + root.projectRegistrationMessage : "")
                    color: root.mutedInk
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: root.registeredProjectRows.length > 0
                    Layout.preferredHeight: root.registeredProjectRows.length === 0 ? 300 : -1
                    Layout.minimumHeight: root.registeredProjectRows.length === 0 ? 260 : 0
                    Layout.alignment: Qt.AlignTop
                    spacing: 12

                    Item {
                        id: registeredProjectListSurface
                        Layout.preferredWidth: Math.max(300, projectAuditPage.width * 0.38)
                        Layout.fillHeight: true
                        Layout.preferredHeight: root.registeredProjectRows.length === 0 ? 300 : -1

                        MotionSurface {
                            anchors.fill: parent
                            surfaceColor: (root.darkMode ? root.nightSurface : "#ffffff")
                        }

                        ListView {
                            id: registeredProjectList
                            objectName: "registeredProjectList"
                            anchors.fill: parent
                            anchors.margins: 8
                            clip: true
                            spacing: 7
                            model: root.registeredProjectRows
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                id: registeredProjectRow
                                required property string projectId
                                required property string displayName
                                required property string rootPath
                                required property string auditState
                                required property bool paused
                                required property int dependencyCount
                                objectName: "registeredProjectRow_" + projectId
                                width: registeredProjectList.width
                                height: 122
                                radius: 13
                                property bool rowHovered: false
                                color: softwareModel.selectedRegisteredProjectId === projectId
                                    ? (root.darkMode ? root.nightInset : "#e9eaff") : rowHovered ? (root.darkMode ? root.nightSurface : "#ffffff") : (root.darkMode ? root.nightSurface : "#f9ffffff")
                                border.color: softwareModel.selectedRegisteredProjectId === projectId
                                    ? root.indigo : rowHovered ? "#bdc8dc" : root.line
                                scale: rowHovered && !root.reducedMotion ? 1.006 : 1
                                Behavior on color {
                                    ColorAnimation { duration: root.reducedMotion ? 0 : 130 }
                                }
                                Behavior on border.color {
                                    ColorAnimation { duration: root.reducedMotion ? 0 : 130 }
                                }
                                Behavior on scale {
                                    NumberAnimation { duration: root.reducedMotion ? 0 : 120; easing.type: Easing.OutCubic }
                                }

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 4
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: registeredProjectRow.displayName + " · npm"
                                        color: root.ink
                                        font.pixelSize: 13
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: registeredProjectRow.rootPath
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        elide: Text.ElideMiddle
                                    }
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: registeredProjectRow.auditState
                                            + " · " + registeredProjectRow.dependencyCount + " 个直接依赖"
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        MotionButton {
                                            objectName: "auditRegisteredProject_"
                                                + registeredProjectRow.projectId
                                            text: "只读审计"
                                            enabled: !registeredProjectRow.paused
                                            onClicked: {
                                                softwareModel.selectRegisteredProject(
                                                    registeredProjectRow.projectId)
                                                softwareModel.auditRegisteredProject(
                                                    registeredProjectRow.projectId)
                                            }
                                        }
                                        MotionButton {
                                            objectName: "pauseRegisteredProject_"
                                                + registeredProjectRow.projectId
                                            text: registeredProjectRow.paused ? "恢复" : "暂停"
                                            onClicked: softwareModel.setRegisteredProjectPaused(
                                                registeredProjectRow.projectId,
                                                !registeredProjectRow.paused)
                                        }
                                        MotionButton {
                                            objectName: "removeRegisteredProject_"
                                                + registeredProjectRow.projectId
                                            text: "移除"
                                            onClicked: softwareModel.removeRegisteredProject(
                                                registeredProjectRow.projectId)
                                        }
                                    }
                                }

                                TapHandler {
                                    onTapped: softwareModel.selectRegisteredProject(
                                        registeredProjectRow.projectId)
                                }
                                HoverHandler { onHoveredChanged: registeredProjectRow.rowHovered = hovered }
                            }
                        }

                        ColumnLayout {
                            anchors.centerIn: parent
                            width: Math.min(parent.width - 40, 360)
                            visible: root.registeredProjectRows.length === 0
                            spacing: 9
                            PageStateIllustration {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 142
                                Layout.preferredHeight: 104
                                variant: "project"
                            }
                            LiteralText {
                                objectName: "registeredProjectsEmptyText"
                                Layout.fillWidth: true
                                text: "登记一个项目开始"
                                color: root.ink
                                font.pixelSize: 16
                                font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "不会自动扫描工作目录。只审计所选根目录下受支持的 npm 直接依赖文件。"
                                color: root.mutedInk
                                font.pixelSize: 12
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    Rectangle {
                        id: projectDependencyDetailSurface
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: root.registeredProjectRows.length === 0 ? 360 : -1
                        radius: 14
                        color: (root.darkMode ? root.nightSurface : "#ffffff")
                        border.color: root.line

                        ColumnLayout {
                        objectName: "projectDependencyDetail"
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            spacing: 10
                            LiteralText {
                                Layout.fillWidth: true
                                text: root.selectedProjectAuditData.rootPath
                                    || (root.selectedProjectId.length > 0
                                        ? "已登记项目 · 尚未审计" : "尚未选择项目")
                                color: root.ink
                                font.pixelSize: 14
                                font.bold: true
                                elide: Text.ElideMiddle
                            }
                            MotionButton {
                                objectName: "exportSelectedProjectAuditReportButton"
                                text: root.selectedProjectId.length > 0
                                    && root.selectedProjectAuditData.state === "complete"
                                    ? "导出脱敏报告" : "检查导出条件"
                                onClicked: root.requestSelectedProjectAuditReportExport()
                            }
                        }
                        LiteralText {
                            objectName: "projectAuditReportAvailabilityText"
                            visible: root.selectedProjectId.length === 0
                                || root.selectedProjectAuditData.state !== "complete"
                            Layout.fillWidth: true
                            text: root.selectedProjectId.length === 0
                                ? "当前没有项目或有效审计结果；不会生成报告。"
                                : "当前项目没有仍有效的本次审计结果；完成审计后才能导出。"
                            color: root.mutedInk
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                        LiteralText {
                            objectName: "projectAuditEvidenceStatus"
                            visible: root.selectedProjectId.length > 0
                                && root.selectedProjectAuditData.state !== "not_started"
                            Layout.fillHeight: false
                            Layout.fillWidth: true
                            text: (root.selectedProjectAuditData.stateLabel || "未知")
                                + " · " + (root.selectedProjectAuditData.detail || "")
                                + "\n范围：" + (root.selectedProjectAuditData.workspaceScope
                                    || "仅登记根目录")
                                + "\n清单：" + (root.selectedProjectAuditData.manifestStateLabel
                                    || "未检查")
                                + " · 锁文件：" + (root.selectedProjectAuditData.lockStateLabel
                                    || "未检查")
                                + "\n文件证据：" + (root.selectedProjectAuditData.manifestEvidence
                                    || "package.json") + " · "
                                + (root.selectedProjectAuditData.lockEvidence
                                    || "package-lock.json 未检查")
                                + " · 上游版本：未检查"
                            color: root.mutedInk
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: false
                            visible: root.projectAuditReportMessage.length > 0
                            spacing: 8
                            LiteralText {
                                objectName: "projectAuditReportStatusText"
                                Layout.fillWidth: true
                                text: root.projectAuditReportMessage
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.WordWrap
                            }
                        }
                        LiteralText {
                            objectName: "projectDependenciesEmptyText"
                            visible: root.selectedProjectId.length > 0
                                && root.selectedProjectDependencyRows.length === 0
                                && root.selectedProjectAuditData.state === "complete"
                            Layout.fillHeight: false
                            Layout.fillWidth: true
                            text: "审计已完成；登记根目录下没有可展示的直接依赖。"
                            color: root.mutedInk
                            font.pixelSize: 12
                            wrapMode: Text.WordWrap
                        }
                        ColumnLayout {
                            visible: String(root.selectedProjectAuditData.rootPath || "").length === 0
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 8
                            Item {
                                Layout.fillHeight: true
                                Layout.fillWidth: true
                            }
                            PageStateIllustration {
                                Layout.alignment: Qt.AlignHCenter
                                Layout.preferredWidth: 170
                                Layout.preferredHeight: 124
                                variant: "project"
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: root.selectedProjectId.length > 0
                                    ? "项目已登记，等待审计" : "选择一个已登记项目"
                                color: root.ink
                                font.pixelSize: 17
                                font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: root.selectedProjectId.length > 0
                                    ? "点击左侧“只读审计”后读取本项目；报告仅在存在有效的本次结果时可导出。"
                                    : "审计只读取登记根目录下受支持的 npm 直接依赖文件；不会扫描工作区或访问网络。"
                                color: root.mutedInk
                                font.pixelSize: 12
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.WordWrap
                            }
                            Item {
                                Layout.fillHeight: true
                                Layout.fillWidth: true
                            }
                        }
                        LiteralText {
                            visible: false
                            Layout.fillHeight: false
                            Layout.fillWidth: true
                            text: ""
                            color: root.mutedInk
                            font.pixelSize: 12
                        }

                        ListView {
                            id: projectDependencyList
                            objectName: "projectDependencyList"
                            visible: root.selectedProjectDependencyRows.length > 0
                            Layout.fillWidth: true
                            Layout.fillHeight: visible
                            Layout.alignment: Qt.AlignTop
                            Layout.preferredHeight: visible ? -1 : 0
                            clip: true
                            spacing: 6
                            model: root.selectedProjectDependencyRows
                            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                            delegate: Rectangle {
                                id: projectDependencyRow
                                required property string name
                                required property string dependencyKind
                                required property string declaredConstraint
                                required property string lockedVersion
                                required property string installedVersion
                                required property string latestVersion
                                required property string lockEvidence
                                required property string installedEvidence
                                required property string installedEvidenceStateLabel
                                required property string installedEvidenceDetail
                                width: projectDependencyList.width
                                height: 132
                                radius: 11
                                color: (root.darkMode ? root.nightSurface : "#f9ffffff")
                                border.color: root.line
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 3
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: projectDependencyRow.name + " · "
                                            + projectDependencyRow.dependencyKind
                                        color: root.ink
                                        font.pixelSize: 12
                                        font.bold: true
                                        elide: Text.ElideRight
                                    }
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: "声明 " + projectDependencyRow.declaredConstraint
                                            + " · 锁定 " + projectDependencyRow.lockedVersion
                                        color: root.mutedInk
                                        font.pixelSize: 11
                                        elide: Text.ElideRight
                                    }
                                    LiteralText {
                                        objectName: "projectDependencyInstalledVersion_"
                                            + projectDependencyRow.name
                                        Layout.fillWidth: true
                                        text: "本地安装版本 " + projectDependencyRow.installedVersion
                                            + " · 上游 " + projectDependencyRow.latestVersion
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: "锁文件证据：" + projectDependencyRow.lockEvidence
                                        color: root.mutedInk
                                        font.pixelSize: 9
                                        elide: Text.ElideMiddle
                                    }
                                    LiteralText {
                                        objectName: "projectDependencyInstalledEvidence_"
                                            + projectDependencyRow.name
                                        Layout.fillWidth: true
                                        text: "本地安装证据：" + projectDependencyRow.installedEvidence
                                            + " · " + projectDependencyRow.installedEvidenceStateLabel
                                            + "\n" + projectDependencyRow.installedEvidenceDetail
                                        color: root.mutedInk
                                        font.pixelSize: 9
                                        wrapMode: Text.WordWrap
                                        maximumLineCount: 2
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }
                        }
                    }
                }

            }

            AgentCliPage {
                id: agentCliPage
                objectName: "agentCliPage"
                visible: root.currentPageId === "agents"
                Layout.fillWidth: true
                Layout.fillHeight: visible
                Layout.maximumHeight: visible ? 1000000 : 0
                Layout.preferredHeight: visible ? -1 : 0
                Layout.minimumHeight: visible ? 0 : 0
                records: root.agentCliPageRecords
                inventoryCountLabel: visible ? root.cliCountLabel : "未知"
                sourceEvidenceItems: visible ? root.visibleSourceEvidence : []
                scanStatus: softwareModel.agentCliStatus || ""
                pathContextLabel: softwareModel.agentCliPathContextLabel || ""
                appIconSource: root.appIconForRecord
                metricGlyph: Component {
                    AgentMetricGlyph {
                        glyphId: parent ? parent.glyphPage : ""
                        stroke: root.indigo
                    }
                }
                selectedInstanceId: root.selectedAgentCliInstanceId
                reducedMotion: root.reducedMotion
                sceneRunning: root.sceneRunning && root.currentPageId === "agents" && !root.lowEffects
                lowEffects: root.lowEffects
                darkMode: root.darkMode
                nightSurface: root.nightSurface
                nightInset: root.nightInset
                ink: root.ink
                mutedInk: root.mutedInk
                indigo: root.indigo
                violet: root.violet
                cyan: root.cyan
                mint: root.mint
                line: root.line
                planMessage: root.agentCliPlanMessage
                activePlan: root.selectedAgentCliRecord.manager === "flatpak" ? root.flatpakPlan
                    : root.selectedAgentCliRecord.manager === "pipx" ? root.pipxPlan
                    : root.selectedAgentCliRecord.manager === "npm" ? root.npmGlobalPlan : ({})
                autoUpdateEnabled: softwareModel.agentCliAutoUpdateEnabled
                autoUpdateStatus: softwareModel.agentCliAutoUpdateStatus
                autoUpdateBusy: softwareModel.agentCliAutoUpdateBusy
                updateRecords: softwareModel.agentCliUpdateRecords
                onSelectInstanceRequested: function(instanceId) {
                    root.selectedAgentCliInstanceId = instanceId
                    root.agentCliPlanMessage = ""
                }
                onPlanRequested: function(manager, instanceId) {
                    root.selectedAgentCliInstanceId = instanceId
                    root.generateAgentCliReadOnlyPlan()
                }
                onUpdateInstanceRequested: function(instanceId) {
                    softwareModel.updateAgentCliInstanceNow(instanceId)
                }
            }

            Item {
                id: sourceAdapterCenterPageHost
                objectName: "sourceAdapterCenterPageHost"
                readonly property bool pageVisible: root.currentPageId === "sources"
                visible: true
                function applyImmediateSize() {
                    width = Math.max(0, routedPage.width - routedPage.gutter * 2)
                    height = Math.max(390, root.height - 190)
                }
                Layout.fillWidth: true
                Layout.fillHeight: sourceAdapterCenterPageHost.pageVisible
                Layout.preferredHeight: sourceAdapterCenterPageHost.pageVisible ? Math.max(390, root.height - 190) : 0
                Layout.minimumHeight: sourceAdapterCenterPageHost.pageVisible ? 390 : 0
                Layout.maximumHeight: sourceAdapterCenterPageHost.pageVisible ? 1000000 : 0
                Layout.alignment: Qt.AlignTop

            Loader {
                id: sourceAdapterCenterPageLoader
                objectName: "sourceAdapterCenterPageLoader"
                anchors.fill: parent
                readonly property bool pageVisible: sourceAdapterCenterPageHost.pageVisible
                active: false
                visible: pageVisible
                Component.onCompleted: if (pageVisible) {
                    sourceAdapterCenterPageHost.applyImmediateSize()
                    active = true
                }
                Connections {
                    target: root
                    function onCurrentPageIdChanged() {
                        if (root.currentPageId === "sources") {
                            sourceAdapterCenterPageHost.applyImmediateSize()
                            sourceAdapterCenterPageLoader.active = true
                        }
                    }
                }
                sourceComponent: Component {
                    ColumnLayout {
                        id: sourceAdapterCenterPage
                        objectName: "sourceAdapterCenterPage"
                        anchors.fill: parent
                        visible: sourceAdapterCenterPageLoader.pageVisible
                        spacing: 10
                        function focusAdapterSearch() {
                            adapterSearch.forceActiveFocus()
                            adapterSearch.selectAll()
                        }
                        Connections {
                            target: root
                            function onAdapterSearchClearRevisionChanged() {
                                adapterSearch.clear()
                            }
                        }
                property bool showScanEvidence: false
                readonly property var inspected: visible && root.selectedSourceAdapterId
                    ? root.adapterSummaries.find(item => item.manager === root.selectedSourceAdapterId)
                    : null
                readonly property bool hasSourceCenterRows:
                    root.adapterSummaries.length > 0
                    || root.sourceEvidenceForAdapter(root.selectedSourceAdapterId).length > 0

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: sourceAdapterCenterIntro.implicitHeight + 20
                    radius: 12
                    color: root.lowEffects ? (root.darkMode ? root.nightSurface : "#f4f6ff") : (root.darkMode ? root.nightSurface : "#ebf5f8ff")
                    border.color: (root.darkMode ? root.nightInset : "#d6e0ed")
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 11
                        Rectangle {
                            Layout.preferredWidth: 3
                            Layout.fillHeight: true
                            radius: 2
                            color: root.cyan
                        }
                        ColumnLayout {
                            id: sourceAdapterCenterIntro
                            Layout.fillWidth: true
                            spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                LiteralText {
                                    Layout.fillWidth: true
                                    text: softwareModel.scanRunning ? "正在读取本机来源"
                                        : !sourceAdapterCenterPage.hasSourceCenterRows ? softwareModel.sourceCenterStatus
                                        : "来源错误 " + root.overviewSourceDiagnosticText(softwareModel.sourceErrorCount)
                                            + " · 不可用 " + root.overviewSourceDiagnosticText(softwareModel.sourceUnavailableCount)
                                            + " · 未安装 " + root.overviewSourceDiagnosticText(softwareModel.sourceNotInstalledCount)
                                    color: root.ink
                                    font.pixelSize: 13
                                    font.bold: true
                                    elide: Text.ElideRight
                                }
                                MotionButton {
                                    objectName: "sourceAdapterScanEvidenceToggle"
                                    text: sourceAdapterCenterPage.showScanEvidence ? "收起扫描证据" : "查看扫描证据"
                                    onClicked: sourceAdapterCenterPage.showScanEvidence = !sourceAdapterCenterPage.showScanEvidence
                                }
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: softwareModel.sourceAdapterEnablementStatus
                                color: root.mutedInk
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                            }
                            LiteralText {
                                id: sourceAdapterCenterStatus
                                objectName: "sourceAdapterCenterStatus"
                                Layout.fillWidth: true
                                visible: sourceAdapterCenterPage.showScanEvidence
                                text: softwareModel.sourceCenterStatus
                                    + "\n启停控制所选适配器的新检查、未派发更新及 pacman 新事务。普通只读清单刷新与更新后核验仍可用。"
                                    + "\n重新检查仅读取所选适配器的本机清单。"
                                color: root.mutedInk
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                RowLayout {
                    id: sourceAdapterCenterRows
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: sourceAdapterCenterPage.hasSourceCenterRows
                        ? -1 : Math.max(360, root.height - 370)
                    Layout.alignment: Qt.AlignTop
                    spacing: 12

                    MotionSurface {
                        Layout.preferredWidth: Math.max(320, parent.width * 0.5)
                        Layout.minimumWidth: 0
                        Layout.fillHeight: true
                        Layout.preferredHeight: sourceAdapterCenterPage.hasSourceCenterRows
                            ? -1 : Math.max(360, root.height - 370)
                        Layout.alignment: Qt.AlignTop
                        surfaceColor: (root.darkMode ? root.nightSurface : "#e5faffff")

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            MotionTextField {
                                id: adapterSearch
                                objectName: "adapterSearch"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 38
                                placeholderText: "搜索适配器、管理器或标识"
                            }
                            LiteralText {
                                text: "适配器能力与本次状态"
                                color: root.ink
                                font.pixelSize: 15
                                font.bold: true
                            }

                            ListView {
                                id: sourceAdapterCenterAdapterList
                                reuseItems: true
                                objectName: "sourceAdapterCenterAdapterList"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 7
                                model: {
                                    if (!sourceAdapterCenterPage.visible) return []
                                    const key = adapterSearch.text.trim().toLowerCase()
                                    const items = root.adapterSummaries
                                    return !key ? items : items.filter(item =>
                                        [item.manager, item.label, item.adapterId].join(" ").toLowerCase().includes(key))
                                }
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                Column {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 36, 430)
                                    spacing: 12
                                    visible: sourceAdapterCenterAdapterList.count === 0
                                    PageStateIllustration {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: Math.min(220, parent.width * 0.72)
                                        height: 146
                                        variant: "sources"
                                    }
                                    LiteralText {
                                        width: parent.width
                                        text: adapterSearch.text.trim() ? "没有匹配的适配器" : "适配器记录尚未取得"
                                        color: root.ink
                                        font.pixelSize: 19
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    LiteralText {
                                        width: parent.width
                                        text: adapterSearch.text.trim() ? "请更换关键词或清空搜索。" : "不会按管理器名称推断已安装能力。扫描状态和本次失败原因以上方 Core 记录为准。"
                                        color: root.mutedInk
                                        font.pixelSize: 12
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.WordWrap
                                    }
                                    Row {
                                        width: parent.width
                                        spacing: 8
                                        Repeater {
                                            model: [
                                                { title: "能力", value: "未知" },
                                                { title: "版本", value: "未取得" },
                                                { title: "本次检查", value: "无记录" }
                                            ]
                                            delegate: Rectangle {
                                                required property var modelData
                                                width: (parent.width - 16) / 3
                                                height: 52
                                                radius: 10
                                                color: modelData.title === "版本" ? (root.darkMode ? root.nightSurface : "#f7f3ff") : (root.darkMode ? root.nightSurface : "#f2faff")
                                                border.color: modelData.title === "版本" ? (root.darkMode ? root.nightInset : "#e0d4ff") : (root.darkMode ? root.nightInset : "#cee8f5")
                                                Column {
                                                    anchors.centerIn: parent
                                                    spacing: 2
                                                    LiteralText {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: modelData.title
                                                        color: root.mutedInk
                                                        font.pixelSize: 9
                                                    }
                                                    LiteralText {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: modelData.value
                                                        color: root.ink
                                                        font.pixelSize: 11
                                                        font.bold: true
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                delegate: Rectangle {
                                    id: sourceAdapterCenterAdapter
                                    readonly property bool expanded: root.selectedSourceAdapterId === modelData.manager
                                    HoverHandler { id: sourceHover }
                                    activeFocusOnTab: true
                                    function inspect() {
                                        root.selectedSourceAdapterId = modelData.manager
                                        root.selectedSourceEvidenceId = ""
                                    }
                                    Keys.onReturnPressed: inspect()
                                    Keys.onSpacePressed: inspect()
                                    required property var modelData
                                    objectName: "sourceAdapterCenterAdapter_" + modelData.manager
                                    width: sourceAdapterCenterAdapterList.width
                                    height: sourceAdapterCardContent.implicitHeight + 22
                                    radius: 11
                                    color: root.selectedSourceAdapterId === modelData.manager
                                        ? (root.darkMode ? root.nightInset : "#e9eaff") : (root.darkMode ? root.nightSurface : "#f4f6ff")
                                    border.color: expanded || activeFocus || sourceHover.hovered
                                        ? root.indigo : root.line
                                    Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                                    Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }

                                    ColumnLayout {
                                        id: sourceAdapterCardContent
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 4

                                        RowLayout {
                                            Layout.fillWidth: true
                                            ManagerIdentityBadge {
                                                managerId: modelData.manager || ""
                                                markSize: 32
                                            }
                                            LiteralText {
                                                Layout.fillWidth: true
                                                text: sourceAdapterCenterAdapter.width < 460 && modelData.registered ? modelData.manager : modelData.label
                                                Accessible.name: modelData.label
                                                color: root.ink
                                                font.pixelSize: 13
                                                font.bold: true
                                                elide: Text.ElideRight
                                            }
                                            LiteralText {
                                                visible: sourceAdapterCenterAdapter.width >= 460
                                                text: modelData.available
                                                color: modelData.available === "未安装"
                                                    ? root.mutedInk : root.indigo
                                                font.pixelSize: 10
                                            }
                                            MotionButton {
                                                objectName: "sourceAdapterCenterToggle_"
                                                    + (modelData.adapterId || modelData.manager)
                                                visible: modelData.registered
                                                enabled: modelData.enablementEditable
                                                text: modelData.adapterEnabled ? "停用" : "启用"
                                                Accessible.name: (modelData.adapterEnabled ? "停用 " : "启用 ")
                                                    + modelData.label
                                                onClicked: softwareModel.setSourceAdapterEnabled(
                                                    modelData.adapterId, !modelData.adapterEnabled)
                                            }
                                            MotionToolButton {
                                                objectName: "sourceAdapterCenterRecheck_"
                                                    + (modelData.adapterId || modelData.manager)
                                                text: modelData.recheckStatus === "检查中"
                                                    ? "取消" : "重新检查"
                                                Accessible.name: modelData.recheckStatus === "检查中"
                                                    ? "取消此适配器的本机重新检查"
                                                    : "重新检查 " + modelData.label
                                                enabled: modelData.recheckSupported
                                                    && !softwareModel.scanRunning
                                                    && (!softwareModel.sourceAdapterRecheckBusy
                                                        || modelData.recheckStatus === "检查中")
                                                onClicked: {
                                                    if (modelData.recheckStatus === "检查中")
                                                        softwareModel.cancelSourceAdapterRecheck(
                                                            modelData.adapterId)
                                                    else
                                                        softwareModel.recheckSourceAdapter(
                                                            modelData.adapterId)
                                                }
                                            }
                                        }

                                        LiteralText {
                                            Layout.fillWidth: true
                                            text: (sourceAdapterCenterAdapter.width < 460 && modelData.available ? modelData.available + " · " : "")
                                                + modelData.scanStatus
                                                + (modelData.scanLabel ? " · " + modelData.scanLabel : "")
                                                + " · 安装实例 " + modelData.instanceCount
                                                + " · scope/root 组 " + modelData.scopeCount
                                            color: root.mutedInk
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }

                                        LiteralText {
                                            objectName: "sourceAdapterCenterManagerVersion_" + modelData.manager
                                            Layout.fillWidth: true
                                            text: "管理器 CLI 版本：" + modelData.managerVersion
                                                + " · 本次证据：" + modelData.managerVersionStatus
                                                + (modelData.managerVersionEvidenceSource
                                                    ? " · 固定接口 " + modelData.managerVersionEvidenceSource : "")
                                            color: root.mutedInk
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }

                                        LiteralText {
                                            visible: sourceAdapterCenterAdapter.expanded || !!modelData.recheckBaseRunId || modelData.recheckStatus === "检查中"
                                            objectName: "sourceAdapterCenterCompatibility_" + modelData.manager
                                            Layout.fillWidth: true
                                            text: "启用状态：" + modelData.enabledState
                                                + " · 兼容性：" + modelData.compatibility
                                                + "\n" + modelData.compatibilityEvidence
                                            color: root.mutedInk
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }

                                        LiteralText {
                                            visible: sourceAdapterCenterAdapter.expanded || !!modelData.recheckBaseRunId || modelData.recheckStatus === "检查中"
                                            objectName: "sourceAdapterCenterRecheckStatus_"
                                                + (modelData.adapterId || modelData.manager)
                                            Layout.fillWidth: true
                                            text: "本机重新检查：" + modelData.recheckStatus
                                                + (modelData.recheckDetail
                                                    ? " · " + modelData.recheckDetail : "")
                                                + (modelData.recheckBaseRunId
                                                    ? " · 基于 Run " + modelData.recheckBaseRunId
                                                      + " / Capture " + modelData.recheckBaseCaptureId
                                                    : "")
                                            color: modelData.recheckStatus === "失败"
                                                || modelData.recheckStatus === "不可用"
                                                || modelData.recheckStatus === "结果已丢弃"
                                                || modelData.recheckStatus === "身份不匹配"
                                                ? "#a56b12" : root.mutedInk
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }

                                        LiteralText {
                                            Layout.fillWidth: true
                                            visible: sourceAdapterCenterAdapter.expanded
                                            text: "最近本地发现成功：" + modelData.lastSuccessfulLocalDiscovery
                                            color: root.mutedInk
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }

                                        LiteralText {
                                            Layout.fillWidth: true
                                            visible: sourceAdapterCenterAdapter.expanded && modelData.diagnosticCount > 0
                                            text: modelData.diagnosticCount > 0
                                                ? "诊断：" + modelData.diagnostics[0].operation
                                                  + " · " + modelData.diagnostics[0].code
                                                  + " · " + modelData.diagnostics[0].detail
                                                : "诊断：本次未记录适配器错误"
                                            color: modelData.diagnosticCount > 0 ? "#a56b12" : root.mutedInk
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        z: -1
                                        onClicked: sourceAdapterCenterAdapter.inspect()
                                    }
                                }
                            }
                        }
                    }

                    MotionSurface {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Layout.fillHeight: true
                        Layout.preferredHeight: sourceAdapterCenterPage.hasSourceCenterRows
                            ? -1 : Math.max(360, root.height - 370)
                        Layout.alignment: Qt.AlignTop
                        surfaceColor: (root.darkMode ? root.nightSurface : "#e5faffff")

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                id: sourcePolicyRow
                                Layout.fillWidth: true
                                LiteralText {
                                    Layout.fillWidth: true
                                    text: "来源证据"
                                    color: root.ink
                                    font.pixelSize: 15
                                    font.bold: true
                                }
                                MotionToolButton {
                                    objectName: "sourceAdapterCenterClearFilter"
                                    text: "全部"
                                    Accessible.name: "显示全部管理器来源"
                                    onClicked: root.selectedSourceAdapterId = ""
                                }
                            }

                            LiteralText {
                                Layout.fillWidth: true
                                text: root.selectedSourceAdapterId
                                    ? "筛选管理器：" + root.selectedSourceAdapterId
                                    : "按证据角色分开显示：当前管理器元数据、历史安装来源、候选查询来源及未知来源。"
                                color: root.mutedInk
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                visible: !!sourceAdapterCenterPage.inspected
                                spacing: 4
                                Repeater {
                                    model: {
                                        const row = sourceAdapterCenterPage.inspected
                                        return row ? [["D 发现", row.scanStatus], ["V 版本", row.versionStatus],
                                            ["P 计划", row.planCapability], ["E 执行", row.executionCapability],
                                            ["A 核验", row.verificationCapability]] : []
                                    }
                                    delegate: Rectangle {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        Layout.preferredWidth: 1
                                        Layout.preferredHeight: 64
                                        radius: 10
                                        color: (root.darkMode ? root.nightInset : "#dfe6eeff")
                                        border.color: (root.darkMode ? root.nightInset : "#ccd6fa")
                                        Column {
                                            anchors.centerIn: parent
                                            width: parent.width - 5
                                            spacing: 4
                                            LiteralText {
                                                width: parent.width
                                                text: modelData[0]
                                                horizontalAlignment: Text.AlignHCenter
                                                color: root.indigo; font.bold: true; font.pixelSize: 12
                                            }
                                            LiteralText {
                                                width: parent.width
                                                text: modelData[1] || "未取得"
                                                wrapMode: Text.WrapAnywhere
                                                maximumLineCount: 2; elide: Text.ElideRight
                                                horizontalAlignment: Text.AlignHCenter
                                                color: root.ink; font.pixelSize: 11
                                            }
                                        }
                                        HoverHandler { id: capabilityHover }
                                        ToolTip.visible: capabilityHover.hovered
                                        ToolTip.text: modelData[1] || "未取得"
                                    }
                                }
                            }
                            ListView {
                                id: sourceAdapterCenterEvidenceList
                                reuseItems: true
                                objectName: "sourceAdapterCenterEvidenceList"
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                clip: true
                                spacing: 7
                                model: root.sourceEvidenceForAdapter(root.selectedSourceAdapterId)
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                                Column {
                                    anchors.centerIn: parent
                                    width: Math.min(parent.width - 36, 430)
                                    spacing: 12
                                    visible: root.sourceEvidenceForAdapter(root.selectedSourceAdapterId).length === 0
                                    PageStateIllustration {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: Math.min(220, parent.width * 0.72)
                                        height: 146
                                        variant: "sources"
                                    }
                                    LiteralText {
                                        width: parent.width
                                        text: "暂无可绑定来源证据"
                                        color: root.ink
                                        font.pixelSize: 19
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                    LiteralText {
                                        width: parent.width
                                        text: "来源身份只从可验证的 Core 证据取得；未知值不会按显示名、包名或当前配置补全。"
                                        color: root.mutedInk
                                        font.pixelSize: 12
                                        horizontalAlignment: Text.AlignHCenter
                                        wrapMode: Text.WordWrap
                                    }
                                    Row {
                                        width: parent.width
                                        spacing: 8
                                        Repeater {
                                            model: [
                                                { title: "历史安装来源", value: "不推断" },
                                                { title: "查询来源", value: "待证据" },
                                                { title: "来源信任", value: "独立核验" }
                                            ]
                                            delegate: Rectangle {
                                                required property var modelData
                                                width: (parent.width - 16) / 3
                                                height: 52
                                                radius: 10
                                                color: modelData.title === "来源信任" ? (root.darkMode ? root.nightSurface : "#f7f3ff") : (root.darkMode ? root.nightSurface : "#f2faff")
                                                border.color: modelData.title === "来源信任" ? (root.darkMode ? root.nightInset : "#e0d4ff") : (root.darkMode ? root.nightInset : "#cee8f5")
                                                Column {
                                                    anchors.centerIn: parent
                                                    spacing: 2
                                                    LiteralText {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: modelData.title
                                                        color: root.mutedInk
                                                        font.pixelSize: 9
                                                    }
                                                    LiteralText {
                                                        anchors.horizontalCenter: parent.horizontalCenter
                                                        text: modelData.value
                                                        color: root.ink
                                                        font.pixelSize: 11
                                                        font.bold: true
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                delegate: Rectangle {
                                    required property var modelData
                                    objectName: "sourceAdapterCenterEvidence_" + modelData.sourceId
                                    width: sourceAdapterCenterEvidenceList.width
                                    height: sourceEvidenceCardContent.implicitHeight + 20
                                    radius: 11
                                    color: root.selectedSourceEvidenceId === modelData.sourceId
                                        ? (root.darkMode ? root.nightInset : "#e9eaff") : (root.darkMode ? root.nightSurface : "#f4f6ff")
                                    border.color: root.selectedSourceEvidenceId === modelData.sourceId
                                        ? root.indigo : root.line

                                    ColumnLayout {
                                        id: sourceEvidenceCardContent
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 3
                                        LiteralText {
                                            Layout.fillWidth: true
                                            text: modelData.managerLabel + " · " + modelData.sourceType
                                                + " · " + modelData.sourceName
                                            color: root.ink
                                            font.pixelSize: 12
                                            font.bold: true
                                            elide: Text.ElideRight
                                        }
                                        LiteralText {
                                            Layout.fillWidth: true
                                            text: root.sourceRoleLabel(modelData.role) + " · " + modelData.evidenceState
                                                + " · 信任 " + modelData.trust
                                            color: root.mutedInk
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                        }
                                        LiteralText {
                                            Layout.fillWidth: true
                                            text: (modelData.sourceUri || "来源 URI 未提供")
                                                + (modelData.channel ? " · 通道 " + modelData.channel : "")
                                            color: root.mutedInk
                                            font.pixelSize: 10
                                            elide: Text.ElideRight
                                        }
                                        LiteralText {
                                            Layout.fillWidth: true
                                            text: root.evidenceScopeLabel(modelData.scope) + " · " + modelData.installRoot
                                                + " · 关联实例 " + modelData.instanceCount
                                                + " · 时效 " + modelData.freshness
                                                + " · " + modelData.checkStatus
                                            color: root.mutedInk
                                            font.pixelSize: 10
                                            elide: Text.ElideRight
                                        }
                                    }

                                    MouseArea {
                                        anchors.fill: parent
                                        onClicked: root.selectedSourceEvidenceId = modelData.sourceId
                                    }
                                }
                            }

                            Rectangle {
                                visible: String(root.sourceEvidenceById(
                                    root.selectedSourceEvidenceId).sourceId || "").length > 0
                                Layout.fillWidth: true
                                Layout.preferredHeight: root.sourceEvidenceById(
                                    root.selectedSourceEvidenceId).sourceId ? 200 : 120
                                radius: 10
                                color: (root.darkMode ? root.nightSurface : "#eef2fa")
                                border.color: root.line
                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 9
                                    spacing: 4
                                    LiteralText {
                                        text: "来源详情"
                                        color: root.ink
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                    LiteralText {
                                        objectName: "sourceAdapterCenterEvidenceDetail"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        text: {
                                            const evidence = root.sourceEvidenceById(root.selectedSourceEvidenceId)
                                            if (!evidence.sourceId)
                                                return "选择来源记录查看完整的已知身份、scope、来源角色和关联实例。"
                                            return evidence.managerLabel + " · " + evidence.role
                                                + "\n来源：" + evidence.sourceName
                                                + "\nURI：" + (evidence.sourceUri || "未提供")
                                                + "\n通道：" + (evidence.channel || "未知")
                                                + " · 信任：" + evidence.trust
                                                + " · 时效：" + evidence.freshness
                                                + "\nscope/root：" + evidence.scope + " · " + evidence.installRoot
                                                + "\n实例 ID：" + (evidence.instanceIds || []).join("、")
                                                + "\n逐实例状态：\n" + (evidence.instanceEvidence || []).map(
                                                    function (item) {
                                                        return item.instanceId + " · " + item.evidenceState
                                                            + " · 信任 " + item.trust
                                                            + " · 时效 " + item.freshness
                                                            + (item.checkedAt ? " · " + item.checkedAt : "")
                                                            + " · " + item.checkStatus
                                                            + (item.diagnostic ? " · 诊断 " + item.diagnostic : "")
                                                    }).join("\n")
                                                + "\n查询状态：" + evidence.checkStatus
                                                + "\nRun/Capture：" + evidence.runId + " / " + evidence.captureId
                                        }
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.WrapAnywhere
                                    }
                                }
                            }
                        }
                    }
                }
            }
                }
            }
            }

            ColumnLayout {
                id: updateTasksPage
                objectName: "updateTasksPage"
                readonly property var pacmanPlan: visible || pacmanSystemConfirmationDialog.visible
                    ? softwareModel.pacmanUpdatePlan : ({ state: "not_started", candidates: [], runId: "", checkedCount: 0, candidateCount: 0 })
                property var pacmanPreflight: softwareModel.pacmanPreflight
                property var pacmanConfirmation: softwareModel.pacmanUpdateConfirmation
                property var pacmanExecution: softwareModel.pacmanUpdateExecution
                property var pacmanVerification: softwareModel.pacmanUpdateVerification || ({state: "not_started"})
                property string pacmanConfirmationMessage: ""
                property string pacmanFailureAckMessage: ""
                property var batchPreflight: softwareModel.batchUpdatePreflight || ({state: "not_generated"})
                visible: root.currentPageId === "updates"
                Layout.fillWidth: true
                Layout.maximumHeight: visible ? 1000000 : 0
                Layout.fillHeight: visible
                Layout.preferredHeight: visible ? -1 : 0
                Layout.minimumHeight: 0
                Layout.alignment: Qt.AlignTop
                spacing: 12

                function pacmanPreflightCheckText(report) {
                    if (!report || !report.checks || report.checks.length === 0)
                        return "当前没有预检结果。"
                    const lines = []
                    if (report.recoveryLevelLabel) {
                        lines.push("恢复能力 " + report.recoveryLevelLabel
                                   + " — " + (report.recoveryDetail || "恢复证据待核实。"))
                        const points = report.recoveryPoints || []
                        for (let pointIndex = 0; pointIndex < points.length; ++pointIndex)
                            lines.push("恢复点：" + points[pointIndex])
                    }
                    for (let i = 0; i < report.checks.length; ++i) {
                        const check = report.checks[i]
                        const status = check.status === "passed" ? "已核验"
                                     : check.status === "blocked" ? "阻断" : "待核实"
                        lines.push(check.label + " · " + status + " — " + check.detail)
                    }
                    return lines.join("\n")
                }

                function pacmanConfirmationBlockReason() {
                    const plan = pacmanPlan
                    const report = pacmanPreflight
                    if (!softwareModel.pacmanAdapterEnabled)
                        return "pacman 适配器已停用或设置不可用；不能继续预检或确认新的系统事务。"
                    if (softwareModel.scanRunning || plan.state === "running")
                        return "扫描正在运行；本轮事务尚未完成。"
                    if (plan.state !== "candidate_preview" || plan.candidateCount <= 0)
                        return "当前没有可确认的 pacman 更新候选。"
                    if (!plan.runId || !plan.planFingerprint
                            || (plan.checkedCount + (plan.foreignCount || 0)) !== plan.installedCount
                            || plan.unavailableCount !== 0 || plan.cancelledCount !== 0
                            || plan.incompleteCount !== 0 || plan.sourceErrorCount !== 0
                            || !plan.candidates || plan.candidates.length !== plan.candidateCount)
                        return "本轮事务计划不完整（已检查 %1/%2，外部/本地包 %3，不可用 %4，取消 %5，结果不完整 %6，来源诊断 %7）；不能确认。"
                            .arg(plan.checkedCount || 0).arg(plan.installedCount || 0)
                            .arg(plan.foreignCount || 0)
                            .arg(plan.unavailableCount || 0).arg(plan.cancelledCount || 0)
                            .arg(plan.incompleteCount || 0).arg(plan.sourceErrorCount || 0)
                    if (!report.preflightId || report.runId !== plan.runId)
                        return "请先完成与本轮事务绑定的预检。"
                    if (report.blockedCount > 0)
                        return "预检有 %1 项阻断；不能确认。".arg(report.blockedCount)
                    if (report.unknownCount > 0)
                        return "预检有 %1 项待核实；未知不能视为通过。".arg(report.unknownCount)
                    if (report.executionAvailable !== true)
                        return "当前执行条件尚未具备；不能授予更新执行授权。"
                    if (!report.checks || report.checks.length === 0)
                        return "预检没有可核对的检查项；不能确认。"
                    for (let i = 0; i < report.checks.length; ++i) {
                        if (report.checks[i].status !== "passed")
                            return "预检仍有未通过或未知的检查项；不能确认。"
                    }
                    return ""
                }

                function acknowledgePacmanFailure() {
                    const result = softwareModel.acknowledgePacmanFailedTransaction()
                    pacmanFailureAckMessage = result && result.detail ? result.detail : ""
                }

                function openPacmanConfirmation() {
                    const reason = pacmanConfirmationBlockReason()
                    if (reason.length > 0) {
                        pacmanConfirmationMessage = reason + " 未授予更新执行授权。"
                        return
                    }
                    pacmanConfirmationMessage = ""
                    pacmanSystemConfirmationDialog.planSnapshot =
                            JSON.parse(JSON.stringify(pacmanPlan))
                    pacmanSystemConfirmationDialog.preflightSnapshot =
                            JSON.parse(JSON.stringify(pacmanPreflight))
                    pacmanSystemConfirmationDialog.capturedRunId = pacmanPlan.runId
                    pacmanSystemConfirmationDialog.capturedPlanFingerprint = pacmanPlan.planFingerprint
                    pacmanSystemConfirmationDialog.capturedPreflightId = pacmanPreflight.preflightId
                    pacmanSystemConfirmationDialog.decisionRecorded = false
                    pacmanSystemConfirmationDialog.open()
                }

                function pacmanConfirmationStatusText() {
                    if (pacmanConfirmationMessage.length > 0)
                        return pacmanConfirmationMessage
                    const decision = pacmanConfirmation
                    if (decision.state === "confirmed")
                        return "已确认本次完整事务；" + pacmanExecutionStatusText()
                    if (decision.state === "rejected")
                        return "已拒绝本次事务；未授予更新执行授权。"
                    if (decision.state === "cancelled")
                        return "已取消确认；未授予更新执行授权。"
                    if (decision.state === "stale")
                        return "事务或预检已变化；旧确认已失效，未授予执行授权。"
                    if (decision.state === "blocked")
                        return decision.detail || "当前事务不能确认。"
                    const reason = pacmanConfirmationBlockReason()
                    if (reason.length === 0)
                        return "本轮计划与预检已就绪；请打开确认摘要并明确选择。"
                    const report = pacmanPreflight
                    const preflightNote = report.preflightId && report.runId === pacmanPlan.runId
                        && ((report.blockedCount || 0) > 0 || (report.unknownCount || 0) > 0)
                        ? " 预检阻断 " + (report.blockedCount || 0) + " 项、待核实 " + (report.unknownCount || 0) + " 项（明细见下方预检结果）。"
                        : ""
                    return "确认未开放：" + reason + preflightNote + " 未授予更新执行授权。"
                }

                function pacmanExecutionStatusText() {
                    const execution = pacmanExecution
                    const prefix = execution.simulated === true
                        ? "隔离 fake executor" : "更新执行"
                    if (execution.state === "running")
                        return prefix + "正在运行；完整系统事务不支持可靠取消，请等待完成。"
                    if (execution.state === "starting")
                        return execution.detail || "正在准备当前事务的任务级权限。"
                    if (execution.state === "succeeded")
                        return prefix + " 报告完成：" + (execution.detail || "结果已记录。")
                    if (execution.state === "cancelled")
                        return "Omarchy 已报告取消：" + (execution.detail || "未报告更新完成。")
                    if (execution.state === "failed") {
                        let text = prefix + " 失败：" + (execution.detail || "失败原因未知。")
                        if (execution.brokerPreflightStatus === "passed"
                                && execution.brokerFailureAcknowledged !== true)
                            text += " Broker 已记录该失败事务并阻断新事务；核实系统状态后可解除阻断。"
                        return text
                    }
                    if (execution.state === "outcome_unknown")
                        return "事务结果未知：" + (execution.detail || "请先重新扫描，不要自动重试。")
                    if (execution.state === "blocked")
                        return "执行未启动：" + (execution.detail || "当前事务不满足执行条件。")
                    if (execution.state === "stale")
                        return "执行状态已过期；必须重新扫描和预检。"
                    return "尚未启动软件更新。"
                }

                function pacmanVerificationStatusText() {
                    const verification = pacmanVerification
                    const prefix = verification.simulated === true
                        ? "隔离回读夹具" : "更新后回读"
                    if (verification.state === "verifying")
                        return prefix + "正在读取 pacman 本地安装状态；执行结果仍单独显示。"
                    if (verification.state === "verified_complete")
                        return prefix + "已匹配本次计划的全部 %1 个目标版本。"
                            .arg(verification.verifiedCount || 0)
                    if (verification.state === "verified_with_identity_transitions")
                        return prefix + "已匹配本次计划的全部 %1 个目标版本，其中 %2 个为有证据的实例身份迁移（架构变化）。"
                            .arg((verification.verifiedCount || 0)
                                 + (verification.identityTransitionVerifiedCount || 0))
                            .arg(verification.identityTransitionVerifiedCount || 0)
                    if (verification.state === "partially_verified")
                        return "部分完成：%1/%2 个计划目标在新回读快照中匹配。"
                            .arg(verification.verifiedCount || 0)
                            .arg(verification.candidateCount || 0)
                    if (verification.state === "not_verified")
                        return "验证不一致：未能确认计划中的目标版本已全部安装。"
                    if (verification.state === "execution_failed")
                        return "执行器报告失败；已回读本地版本，但事务未标记为成功。"
                    if (verification.state === "execution_cancelled")
                        return "执行器报告取消；已回读本地版本，但事务未标记为成功。"
                    if (verification.state === "unknown")
                        return "状态待核实：" + (verification.detail || "回读依据不足。")
                    if (verification.state === "cancelled")
                        return "更新后只读验证已取消；未宣告成功。"
                    if (verification.state === "stale")
                        return "验证身份过期或不匹配；该结果未关联到当前事务。"
                    return "尚无本次事务的更新后回读结果。"
                }

                function pacmanVerificationPackageStateLabel(state) {
                    if (state === "verified") return "版本已匹配"
                    if (state === "identity_transition_verified") return "身份迁移已核验（架构变化）"
                    if (state === "unchanged") return "版本未变化"
                    if (state === "version_mismatch") return "版本不匹配"
                    if (state === "missing") return "实例缺失"
                    if (state === "identity_mismatch") return "身份不匹配"
                    if (state === "ambiguous") return "身份不唯一"
                    if (state === "not_checked") return "未检查"
                    return state || "未知"
                }

                function pacmanVerificationDetailsText() {
                    const verification = pacmanVerification
                    if (!verification || verification.state === "not_started")
                        return ""
                    let text = "事务 run：%1\n计划指纹：%2\n预检：%3\n执行：%4\n回读扫描：%5 · capture：%6"
                        .arg(verification.runId || "—")
                        .arg(verification.planFingerprint || "—")
                        .arg(verification.preflightId || "—")
                        .arg(verification.executionId || "—")
                        .arg(verification.verificationRunId || "—")
                        .arg(verification.verificationCaptureId || "—")
                    if (verification.detail)
                        text += "\n" + verification.detail
                    const interventionState = verification.manualInterventionState || "unknown"
                    const interventionLabel = interventionState === "required" ? "需要人工核实/处理"
                        : interventionState === "not_required" ? "未见未完成包事务证据"
                        : "人工处理判断待核实"
                    text += "\n" + interventionLabel + "："
                        + (verification.manualInterventionDetail || "证据不足。")
                    text += "\n组件变化范围：仅覆盖本次计划候选包；文件、钩子及候选外系统变化不在本回读证明范围内。"
                    text += "\n候选包回读：已确认变化 %1，未变化 %2，待核实 %3。"
                        .arg(verification.changedCount || 0)
                        .arg(verification.unchangedCount || 0)
                        .arg(verification.unknownChangeCount || 0)
                    const recovery = verification
                    text += "\n恢复能力：%1 — %2"
                        .arg(recovery.recoveryLevelLabel || "待核实")
                        .arg(recovery.recoveryDetail || "恢复方式盘点不完整。")
                    const recoveryPoints = recovery.recoveryPoints || []
                    for (let pointIndex = 0; pointIndex < recoveryPoints.length; ++pointIndex)
                        text += "\n恢复点：" + recoveryPoints[pointIndex]
                    const packages = verification.packages || []
                    for (let i = 0; i < packages.length; ++i) {
                        const item = packages[i]
                        const actual = item.actualVersion || "未发现实例"
                        const changeLabel = item.changeState === "changed" ? "已确认版本变化"
                            : item.changeState === "unchanged" ? "回读未见版本变化"
                            : "版本变化待核实"
                        text += "\n%1 · %2 → 目标 %3 · 实际 %4 · %5"
                            .arg(item.packageId || item.instanceId)
                            .arg(item.previousVersion || "未知")
                            .arg(item.expectedVersion || "未知")
                            .arg(actual)
                            .arg(changeLabel + " · " + pacmanVerificationPackageStateLabel(item.state))
                        if (item.previousArchitecture || item.actualArchitecture)
                            text += " · 架构 " + (item.previousArchitecture || "未知")
                                + " → " + (item.actualArchitecture || "未知")
                        if (item.identityTransitionDetail)
                            text += "\n  迁移证据：" + item.identityTransitionDetail
                    }
                    if (verification.simulated === true)
                        text += "\n此结果来自隔离测试扫描，不代表真实宿主安装状态。"
                    return text
                }

                function pacmanBrokerPreflightText() {
                    const execution = pacmanExecution
                    const status = execution.brokerPreflightStatus || "not_checked"
                    if (status === "not_checked")
                        return ""
                    const label = status === "passed" ? "已通过"
                                : status === "blocked" ? "明确阻断"
                                : status === "unknown" ? "未知，未授权"
                                : "状态无效"
                    let text = "系统 Broker 预检：" + label
                             + " · 阻断 " + (execution.brokerPreflightBlockedCount || 0)
                             + " 项 · 未知 " + (execution.brokerPreflightUnknownCount || 0) + " 项"
                    if (execution.brokerPreflightCheckedAtUtc)
                        text += " · " + execution.brokerPreflightCheckedAtUtc
                    if (execution.brokerPreflightEvidenceDigest)
                        text += " · SHA-256 " + execution.brokerPreflightEvidenceDigest
                    if (execution.brokerPreflightDetail)
                        text += "\n" + execution.brokerPreflightDetail
                    return text
                }

                function batchStateLabel(state) {
                    if (state === "checks_passed") return "只读检查通过（仍需单独审核）"
                    if (state === "preview_incomplete") return "计划不完整"
                    if (state === "blocked") return "阻断"
                    if (state === "unknown") return "待核实"
                    if (state === "not_supported") return "未接入计划"
                    if (state === "adapter_disabled") return "适配器已停用"
                    if (state === "transaction_active") return "完整事务正在运行"
                    if (state === "no_candidate") return "当前快照没有候选"
                    if (state === "unavailable") return "检查不可用"
                    if (state === "cancelled") return "检查已取消"
                    if (state === "identity_mismatch") return "身份不匹配"
                    if (state === "stale") return "结果已失效"
                    if (state === "incomplete") return "证据不完整"
                    return state || "未知"
                }

                function batchPreflightText(report) {
                    if (!report || report.state === "not_generated")
                        return "明确选择安装实例后生成预检。此操作只读取当前快照和本地预检事实。"
                    if (report.state === "stale")
                        return "本次选择或 Run/Capture 已变化；旧逐项结果已失效，请重新选择并预检。"
                    if (report.state !== "generated")
                        return (report.stateLabel || "未生成") + " · "
                            + (report.reason || "没有可用于当前批次的结果。")

                    const lines = [report.stateLabel + " · %1 个所选实例 · %2 个更新单元"
                        .arg(report.selectedCount || 0).arg(report.unitCount || 0),
                        "Run/Capture：%1 / %2".arg(report.runId || "—").arg(report.captureId || "—"),
                        report.summary || "本结果仅用于只读复核。"]
                    const items = report.items || []
                    for (let i = 0; i < items.length; ++i) {
                        const item = items[i]
                        const title = item.label || (item.manager || "实例")
                            + " · " + (item.packageId || item.instanceId || item.unitId)
                        lines.push("\n" + title + " · " + batchStateLabel(item.state))
                        if (item.reason)
                            lines.push(item.reason)
                        if (item.evidenceScope)
                            lines.push("证据范围：" + item.evidenceScope)
                        if (item.transactionScope === "full_system") {
                            const candidates = item.candidatePackages || []
                            lines.push("pacman 完整事务候选（%1）：%2"
                                .arg(item.candidateCount || 0)
                                .arg(candidates.map(function (candidate) {
                                    return candidate.packageId + " "
                                        + candidate.installedVersion + " → "
                                        + candidate.candidateVersion
                                }).join("；") || "无候选明细"))
                        }
                        const plan = item.plan || ({})
                        if (plan.manager === "flatpak") {
                            lines.push("ref：%1 · scope：%2 · remote：%3 · 目标 commit：%4 · freshness：%5"
                                .arg(plan.ref || "未知").arg(plan.scope || "未知")
                                .arg(plan.remote || "未知").arg(plan.targetCommit || "未知")
                                .arg(plan.candidateFreshness || "unknown"))
                            lines.push("影响证据：下载量 %1 · Runtime %2 · 权限 %3 · 完整受影响项 %4"
                                .arg(plan.downloadSizeState || "unknown")
                                .arg(plan.runtimeImpactState || "unknown")
                                .arg(plan.permissionImpactState || "unknown")
                                .arg(plan.affectedItemsState || "unknown"))
                        }
                        const checks = item.preflight && item.preflight.checks
                            ? item.preflight.checks : []
                        for (let checkIndex = 0; checkIndex < checks.length; ++checkIndex) {
                            const check = checks[checkIndex]
                            lines.push("  · %1：%2 — %3".arg(check.label || check.id)
                                .arg(batchStateLabel(check.status)).arg(check.detail || ""))
                        }
                    }
                    return lines.join("\n")
                }

                // Current evidence only. A step number conveys no percentage or permission.
                readonly property int phaseIndex: {
                    const v = pacmanVerification.state
                    if (v && v !== "not_started" && v !== "stale") return 6
                    if (pacmanExecution.state && !["not_started", "stale"].includes(pacmanExecution.state)) return 5
                    if (["confirmed", "rejected", "cancelled", "blocked"].includes(pacmanConfirmation.state)) return 4
                    if (pacmanPreflight.preflightId && pacmanPreflight.runId === pacmanPlan.runId) return 3
                    if (pacmanPlan.state === "candidate_preview") return 2
                    return pacmanPlan.checkedCount > 0 ? 1 : 0
                }
                Rectangle {
                    objectName: "updatesAgentCard"
                    Layout.fillWidth: true
                    implicitHeight: updatesAgentContent.implicitHeight + 24
                    radius: 16
                    color: (root.darkMode ? root.nightSurface : "#f4f7ffff")
                    border.color: (root.darkMode ? root.nightInset : "#cfd9f5")
                    ColumnLayout {
                        id: updatesAgentContent
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            StateGlyph {
                                Layout.preferredWidth: 40
                                Layout.preferredHeight: 40
                                tone: root.indigo
                                variant: "terminal"
                                animate: false
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 2
                                LiteralText {
                                    text: "AI Agent 自动更新"
                                    color: root.ink
                                    font.pixelSize: 16
                                    font.bold: true
                                }
                                LiteralText {
                                    Layout.fillWidth: true
                                    text: "让 AI Agent 自动检查并更新 npm / pnpm / Bun / pipx / uv / mise 的 AI Agent CLI 实例，更新后自动重新扫描核验；pacman 完整系统升级需要系统 Broker 授权，仍由人工确认。"
                                    color: root.mutedInk
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }
                            MotionSwitch {
                                id: updatesAgentAutoSwitch
                                objectName: "updatesAgentAutoSwitch"
                                text: "自动更新"
                                checked: softwareModel.agentCliAutoUpdateEnabled
                                onToggled: softwareModel.setAgentCliAutoUpdateEnabled(checked)
                            }
                            MotionButton {
                                objectName: "updatesAgentRunNowButton"
                                text: softwareModel.agentCliAutoUpdateBusy ? "正在更新…" : "让 AI Agent 立即更新"
                                enabled: !softwareModel.scanRunning && !softwareModel.agentCliAutoUpdateBusy
                                onClicked: softwareModel.runAgentCliAutoUpdateNow()
                            }
                        }
                        LiteralText {
                            objectName: "updatesAgentStatus"
                            Layout.fillWidth: true
                            text: softwareModel.agentCliAutoUpdateStatus || "等待检查结果"
                            color: root.historyStatusTone(softwareModel.agentCliAutoUpdateStatus)
                            font.pixelSize: 11
                            wrapMode: Text.WordWrap
                        }
                        Repeater {
                            model: softwareModel.agentCliUpdateRecords.slice(0, 3)
                            delegate: LiteralText {
                                required property var modelData
                                required property int index
                                objectName: "updatesAgentRecord_" + index
                                Layout.fillWidth: true
                                text: "%1 · %2 %3 → %4 · %5%6"
                                    .arg(new Date(modelData.finishedAtUtc || modelData.startedAtUtc).toLocaleString())
                                    .arg(modelData.displayName)
                                    .arg(modelData.fromVersion)
                                    .arg(modelData.toVersion)
                                    .arg(modelData.verified ? "已更新" : (modelData.stateLabel || modelData.state))
                                    .arg(modelData.detail ? " · " + modelData.detail : "")
                                color: modelData.verified || modelData.state === "succeeded" ? root.ink : "#a56b12"
                                font.pixelSize: 10
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
                Rectangle {
                    objectName: "transactionRail"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 32
                    radius: 10
                    color: (root.darkMode ? root.nightSurface : "#eef3ffff")
                    border.color: (root.darkMode ? root.nightInset : "#d5ddf5")
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 12
                        anchors.rightMargin: 12
                        spacing: 8
                        LiteralText {
                            objectName: "transactionPhaseLabel"
                            text: "当前阶段：" + ["发现 · 安装清单", "查询 · 渠道候选", "规划 · 事务边界", "预检 · 风险与依赖", "确认 · 用户审阅", "执行 · 权限与执行", "验证 · 安装回读", "留痕 · 任务历史"][updateTasksPage.phaseIndex]
                            color: root.indigo
                            font.pixelSize: 12
                            font.bold: true
                        }
                        LiteralText {
                            Layout.fillWidth: true
                            text: "流程：发现 → 查询 → 规划 → 预检 → 确认 → 执行 → 验证 → 留痕"
                            color: root.mutedInk
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                    }
                }
                Rectangle {
                    objectName: "updatesPageHelp"
                    Layout.fillWidth: true
                    implicitHeight: updatesHelpText.implicitHeight + 12
                    radius: 10
                    color: (root.darkMode ? root.nightSurface : "#f2f6ffff")
                    border.color: (root.darkMode ? root.nightInset : "#dbe4f7")
                    LiteralText {
                        id: updatesHelpText
                        anchors.fill: parent
                        anchors.margins: 6
                        text: "这一页是更新任务中心：AI Agent 自动更新负责 npm / pnpm / Bun / pipx / uv / mise 的 CLI 实例；下方是系统级 pacman 完整升级事务（需人工确认，当前未开放执行）。本页只做只读预检与事务状态展示，不查询来源、不申请授权、不执行更新。"
                        textFormat: Text.PlainText
                        color: root.mutedInk
                        font.pixelSize: 10
                        wrapMode: Text.WordWrap
                    }
                }
                LiteralText {
                    objectName: "updatesSystemSectionTitle"
                    Layout.fillWidth: true
                    text: "系统级事务（pacman）· 需人工确认"
                    color: root.ink
                    font.pixelSize: 13
                    font.bold: true
                }
                ScrollView {
                    id: taskScroll
                    objectName: "taskScroll"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumWidth: 0
                    Layout.minimumHeight: 0
                    clip: true
                    contentWidth: availableWidth
                    contentHeight: taskColumns.implicitHeight
                    ScrollBar.vertical.policy: ScrollBar.AsNeeded
                    GridLayout {
                        id: taskColumns
                        width: taskScroll.availableWidth - 8
                        columns: width >= 780 ? 2 : 1
                        columnSpacing: 12
                        rowSpacing: 10
                        Rectangle {
                            objectName: "unifiedTaskQueueCard"
                            Layout.fillWidth: true
                            Layout.columnSpan: taskColumns.columns
                            Layout.preferredHeight: unifiedTaskQueueContent.implicitHeight + 24
                            radius: 16
                            color: (root.darkMode ? root.nightSurface : "#f4f7ffff")
                            border.color: (root.darkMode ? root.nightInset : "#cfd9f5")
                            ColumnLayout {
                                id: unifiedTaskQueueContent
                                anchors.fill: parent
                                anchors.margins: 12
                                spacing: 5
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 10
                                    LiteralText {
                                        text: "统一任务队列（暂停派发 / 取消 / 重试预算）"
                                        color: root.ink
                                        font.pixelSize: 14
                                        font.bold: true
                                        Layout.fillWidth: true
                                    }
                                    MotionButton {
                                        objectName: "unifiedTaskQueuePauseButton"
                                        text: softwareModel.unifiedTaskQueue
                                              && softwareModel.unifiedTaskQueue.paused === true
                                            ? "恢复派发" : "暂停派发"
                                        enabled: !root.visualReferenceMode
                                                 && typeof softwareModel.setUnifiedTaskQueuePaused === "function"
                                        onClicked: softwareModel.setUnifiedTaskQueuePaused(
                                            !(softwareModel.unifiedTaskQueue
                                              && softwareModel.unifiedTaskQueue.paused === true))
                                    }
                                }
                                LiteralText {
                                    objectName: "unifiedTaskQueueState"
                                    Layout.fillWidth: true
                                    text: {
                                        var queue = softwareModel.unifiedTaskQueue || ({})
                                        var counts = queue.counts || ({})
                                        return (queue.paused === true ? "已暂停派发" : "正常派发")
                                            + " · 排队 " + (counts.queued || 0)
                                            + " · 执行中 " + (counts.running || 0)
                                            + " · 验证中 " + (counts.verifying || 0)
                                            + " · 等待重试 " + (counts.waitingRetry || 0)
                                            + " · 待核实 " + (counts.stateUnknown || 0)
                                    }
                                    color: softwareModel.unifiedTaskQueue
                                           && softwareModel.unifiedTaskQueue.paused === true
                                        ? "#a56b12" : root.ink
                                    font.pixelSize: 11
                                    font.bold: true
                                    wrapMode: Text.WordWrap
                                }
                                LiteralText {
                                    objectName: "unifiedTaskQueueStatus"
                                    Layout.fillWidth: true
                                    text: softwareModel.unifiedTaskQueueStatus || "统一任务队列空闲"
                                    color: root.mutedInk
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }
                                LiteralText {
                                    objectName: "unifiedTaskQueueRetryBudget"
                                    Layout.fillWidth: true
                                    text: {
                                        var budget = (softwareModel.unifiedTaskQueue || ({})).retryBudget || ({})
                                        return "R2-N1 重试预算：只读查询额外 "
                                            + (budget.readOnlyExtra !== undefined ? budget.readOnlyExtra : 3)
                                            + " 次（最多 " + (budget.readOnlyMaxAttempts || 4)
                                            + " 次尝试）· 可信下载额外 "
                                            + (budget.downloadExtra !== undefined ? budget.downloadExtra : 2)
                                            + " 次 · 安装写入自动重试 0 次（仅首次已批准执行）"
                                    }
                                    color: root.mutedInk
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }
                                LiteralText {
                                    objectName: "unifiedTaskQueueReadOnlySummary"
                                    Layout.fillWidth: true
                                    text: {
                                        var queue = softwareModel.unifiedTaskQueue || ({})
                                        var count = queue.readOnlyQueuedCount || 0
                                        return count > 0
                                            ? "自动只读检查队列：待派发 " + count + " 项（"
                                              + (queue.checkScheduleStatus || "") + "）"
                                            : "自动只读检查队列：当前无待派发项"
                                    }
                                    color: root.mutedInk
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: ((softwareModel.unifiedTaskQueue || ({})).tasks || []).slice(-8)
                                    delegate: RowLayout {
                                        required property var modelData
                                        required property int index
                                        Layout.fillWidth: true
                                        spacing: 8
                                        LiteralText {
                                            objectName: "unifiedTaskQueueRow_" + index
                                            Layout.fillWidth: true
                                            text: {
                                                var line = (modelData.kindLabel || "任务") + " · "
                                                    + (modelData.title || modelData.target || "未命名任务")
                                                    + " · " + (modelData.stateLabel || modelData.state || "状态未知")
                                                    + " · 尝试 " + (modelData.attempts || 0)
                                                    + "/" + (modelData.maxAttempts || 1)
                                                if (modelData.nextAttemptUtc)
                                                    line += " · 最早重试 " + modelData.nextAttemptUtc
                                                if (modelData.cancellable !== true && modelData.cancelBlockedReason)
                                                    line += " · " + modelData.cancelBlockedReason
                                                else if (modelData.detail)
                                                    line += " · " + modelData.detail
                                                return line
                                            }
                                            color: modelData.state === "failed"
                                                   || modelData.state === "state_unknown"
                                                ? "#a56b12" : root.ink
                                            font.pixelSize: 10
                                            elide: Text.ElideRight
                                        }
                                        MotionButton {
                                            objectName: "unifiedTaskCancel_" + index
                                            text: modelData.cancellable === true ? "取消排队" : "不可取消"
                                            enabled: modelData.cancellable === true
                                                     && typeof softwareModel.cancelUnifiedTaskQueueTask === "function"
                                            onClicked: softwareModel.cancelUnifiedTaskQueueTask(modelData.taskId)
                                        }
                                    }
                                }
                                LiteralText {
                                    objectName: "unifiedTaskQueueNotice"
                                    Layout.fillWidth: true
                                    text: "暂停只停止本应用后续自动派发与待派发重试；正在执行的更新与系统事务继续，不会被强杀或回滚。取消仅对尚未派发的排队任务开放并保留审计记录；重启后未派发任务不会自动恢复。"
                                    color: root.mutedInk
                                    font.pixelSize: 10
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 46
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignTop
                            spacing: 10
                            MotionSurface {
                                id: batchUpdatePreflightCard
                                objectName: "batchUpdatePreflightCard"
                                Layout.fillHeight: false
                                Layout.fillWidth: true
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredHeight: root.safeBatchUpdateChoices.length > 0
                                    ? (routedPage.shortPage ? 392 : 490) : 240
                                radius: 18
                                surfaceColor: (root.darkMode ? root.nightSurface : "#f3ffffff")
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 15
                                    width: 2
                                    radius: 1
                                    color: root.indigo
                                    opacity: 0.76
                                }

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 14
                                    anchors.leftMargin: 30
                                    spacing: 7

                                    RowLayout {
                                        Layout.fillWidth: true
                                        StateGlyph {
                                            visible: batchUpdatePreflightCard.width > 500
                                            Layout.preferredWidth: 42
                                            Layout.preferredHeight: 42
                                            tone: root.indigo
                                            variant: "project"
                                            animate: false
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 2
                                            LiteralText {
                                                text: "批量只读预检"
                                                color: root.ink
                                                font.pixelSize: 16
                                                font.bold: true
                                            }
                                            LiteralText {
                                                text: "按更新单元逐项核对，不启动事务"
                                                color: root.mutedInk
                                                font.pixelSize: 10
                                            }
                                        }
                                        Item { Layout.fillWidth: true }
                                        MotionButton {
                                            objectName: "batchUpdatePreflightButton"
                                            text: batchUpdatePreflightCard.width < 540 ? "生成预检" : "生成所选项只读预检"
                                            enabled: root.safeBatchUpdateSelection.length > 0
                                                && !softwareModel.scanRunning
                                            onClicked: softwareModel.generateBatchUpdatePreflight()
                                        }
                                    }

                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: "选择具体安装实例。pacman 候选合并为完整系统事务。仅核对本机证据，不查询来源、不请求授权、不执行更新。"
                                        color: root.mutedInk
                                        font.pixelSize: 12
                                        wrapMode: Text.WordWrap
                                    }

                                    RowLayout {
                                        visible: root.safeBatchUpdateChoices.length > 0
                                        Layout.fillWidth: true
                                        TextField {
                                            id: batchQuery
                                            objectName: "batchInstanceSearch"
                                            Layout.minimumWidth: 70
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 34
                                            placeholderText: "筛选包名、管理器或实例"
                                            Accessible.name: placeholderText
                                            selectByMouse: true
                                            color: root.ink
                                            background: Rectangle {
                                                radius: 10; color: (root.darkMode ? root.nightSurface : "#f8faff")
                                                border.color: batchQuery.activeFocus ? root.indigo : root.line
                                            }
                                        }
                                        MotionCheckBox {
                                            id: batchSelectedOnly
                                            objectName: "batchSelectedOnly"
                                            text: "仅已选  " + root.safeBatchUpdateSelection.length
                                        }
                                    }
                                    ListView {
                                        id: batchUpdateChoiceList
                                        reuseItems: true
                                        objectName: "batchUpdateChoiceList"
                                        Layout.fillWidth: true
                                        Layout.preferredHeight: root.safeBatchUpdateChoices.length > 0 ? (routedPage.shortPage ? 116 : 200) : 0
                                        visible: root.safeBatchUpdateChoices.length > 0
                                        clip: true
                                        model: {
                                            const key = batchQuery.text.trim().toLowerCase()
                                            const selectedOnly = batchSelectedOnly.checked
                                            if (!key && !selectedOnly) return root.safeBatchUpdateChoices
                                            const selected = selectedOnly ? new Set(root.safeBatchUpdateSelection) : null
                                            return root.safeBatchUpdateChoices.filter(row =>
                                                (!selected || selected.has(row.instanceId))
                                                && (!key || [row.manager, row.packageId, row.instanceId].some(
                                                    part => String(part || "").toLowerCase().includes(key))))
                                        }
                                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                        LiteralText {
                                            anchors.centerIn: parent
                                            visible: batchUpdateChoiceList.count === 0
                                            text: "当前筛选下没有实例"
                                            color: root.mutedInk
                                        }
                                        delegate: RowLayout {
                                            required property var modelData
                                            required property int index
                                            width: batchUpdateChoiceList.width - 12
                                            height: 28
                                            MotionCheckBox {
                                                objectName: "batchUpdateChoiceCheckbox_" + index
                                                Layout.preferredWidth: 30
                                                enabled: !softwareModel.scanRunning && modelData.selectable
                                                checked: root.safeBatchUpdateSelection.indexOf(
                                                    modelData.instanceId) >= 0
                                                onClicked: softwareModel.setBatchUpdateInstanceSelected(
                                                    modelData.instanceId, checked)
                                            }
                                            ManagerIdentityBadge {
                                                managerId: modelData.manager || ""
                                                markSize: 21
                                            }
                                            LiteralText {
                                                Layout.fillWidth: true
                                                elide: Text.ElideRight
                                                color: root.ink
                                                font.pixelSize: 12
                                                text: "%1 · %2 · %3 · %4  %5"
                                                    .arg(modelData.manager || "未知管理器")
                                                    .arg(modelData.packageId || "未知实例")
                                                    .arg(root.evidenceScopeLabel(modelData.scope))
                                                    .arg(modelData.currentVersion || "未记录版本")
                                                    .arg(root.batchTargetLabel(modelData))
                                                EvidenceToolTip {
                                                    visible: mouseArea.containsMouse
                                                    text: parent.text + "\n" + (modelData.instanceId || "") + "\n" + (modelData.checkDetail || "")
                                                    + (modelData.checkedAtUtc
                                                        ? " · 检查时间 " + modelData.checkedAtUtc : "")
                                                }
                                                MouseArea {
                                                    id: mouseArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    acceptedButtons: Qt.NoButton
                                                }
                                            }
                                        }
                                    }

                                    LiteralText {
                                        visible: root.safeBatchUpdateChoices.length === 0
                                        Layout.fillWidth: true
                                        text: "当前没有可选择的更新实例。"
                                        color: root.mutedInk
                                        font.pixelSize: 11
                                    }

                                    Flickable {
                                        objectName: "batchUpdatePreflightResultViewport"
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        contentWidth: width
                                        contentHeight: batchUpdatePreflightResultText.implicitHeight
                                        LiteralText {
                                            id: batchUpdatePreflightResultText
                                            objectName: "batchUpdatePreflightResult"
                                            width: parent.width
                                            color: root.mutedInk
                                            font.pixelSize: 11
                                            wrapMode: Text.WordWrap
                                            text: updateTasksPage.batchPreflightText(
                                                softwareModel.batchUpdatePreflight)
                                        }
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                LiteralText {
                                    text: updateTasksPage.pacmanPlan.checkedCount > 0
                                            ? "系统事务候选  " + updateTasksPage.pacmanPlan.candidateCount
                                            : "系统事务候选待检查"
                                    color: root.ink
                                    font.bold: true
                                    Layout.fillWidth: true
                                }
                                MotionButton {
                                    objectName: "tasksOpenHistory"
                                    text: "任务历史"
                                    onClicked: pacmanHistoryDialog.open()
                                }
                            }
                            ListView {
                                id: pacmanPlanCandidates
                                objectName: "pacmanPlanCandidates"
                                Layout.fillWidth: true
                                Layout.fillHeight: visible
                                Layout.preferredHeight: visible ? 228 : 0
                                Layout.maximumHeight: visible ? 1000000 : 0
                                reuseItems: true
                                clip: true
                                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                spacing: 8
                                visible: updateTasksPage.pacmanPlan.candidateCount > 0
                                model: updateTasksPage.pacmanPlan.candidates

                                delegate: Rectangle {
                                    objectName: "pacmanPlanCandidate_" + packageId
                                    required property string packageId
                                    required property string installedVersion
                                    required property string candidateVersion
                                    required property string sourceName
                                    required property string channel
                                    required property string checkedAtUtc
                                    width: pacmanPlanCandidates.width
                                    height: 66
                                    radius: 12
                                    color: (root.darkMode ? root.nightSurface : "#f9ffffff")
                                    border.color: root.line

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 14
                                        spacing: 16

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4
                                            LiteralText {
                                                objectName: "pacmanPlanPackage"
                                                text: packageId
                                                color: root.ink
                                                font.bold: true
                                                font.pixelSize: 14
                                            }
                                            LiteralText {
                                                objectName: "pacmanPlanSource"
                                                text: (sourceName || "来源未注明")
                                                      + (channel ? " · " + channel : "")
                                                color: root.mutedInk
                                                font.pixelSize: 11
                                            }
                                        }

                                        LiteralText {
                                            objectName: "pacmanPlanVersion"
                                            text: installedVersion + "  →  " + candidateVersion
                                            color: root.ink
                                            font.pixelSize: 13
                                        }

                                        LiteralText {
                                            objectName: "pacmanPlanCheckedAt"
                                            text: checkedAtUtc || "检查时间未知"
                                            color: root.mutedInk
                                            font.pixelSize: 10
                                        }
                                    }
                                }
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 54
                            Layout.minimumWidth: 0
                            Layout.alignment: Qt.AlignTop
                            spacing: 10
                            Rectangle {
                                id: pacmanPlanCard
                                Layout.fillWidth: true
                                Layout.fillHeight: false
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredHeight: planContents.implicitHeight + 36
                                radius: 16
                                color: (root.darkMode ? root.nightSurface : "#ecffffff")
                                border.color: root.line
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 16
                                    width: 2
                                    radius: 1
                                    color: "#5ab8de"
                                    opacity: 0.76
                                }

                                ColumnLayout {
                                    id: planContents
                                    anchors.fill: parent
                                    anchors.margins: 16
                                    anchors.leftMargin: 30
                                    spacing: 10

                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 12
                                        ManagerIdentityBadge {
                                            managerId: "pacman"
                                            markSize: 44
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 3
                                            LiteralText {
                                                text: "pacman 完整系统升级事务"
                                                color: root.ink
                                                font.pixelSize: 18
                                                font.bold: true
                                            }
                                            StatusPill {
                                                label: "单一完整事务边界"
                                                tone: root.indigo
                                            }
                                        }
                                    }

                                    LiteralText {
                                        objectName: "pacmanPlanStatus"
                                        Layout.fillWidth: true
                                        color: root.ink
                                        wrapMode: Text.WordWrap
                                        text: {
                                            const plan = updateTasksPage.pacmanPlan
                                            if (plan.state === "running")
                                                return "扫描正在运行；为避免混合两轮结果，暂不展示上轮候选。"
                                            if (plan.state === "no_instances")
                                                return "本轮清单没有 pacman 安装实例。"
                                            if (plan.state === "partial" && plan.installedCount === 0)
                                                return "pacman 清单或检查存在 %1 项来源诊断；无法确认安装实例为空。"
                                                    .arg(plan.sourceErrorCount)
                                            if (plan.state === "candidate_preview") {
                                                let text = "本轮观察到 %1 个 pacman 候选；有效检查 %2/%3 个实例，候选清单只是影响范围提示。"
                                                    .arg(plan.candidateCount).arg(plan.checkedCount).arg(plan.installedCount)
                                                if (plan.foreignCount > 0)
                                                    text += " 外部/本地包 %1 个不在同步仓库中，不参与 pacman 事务。".arg(plan.foreignCount)
                                                if (plan.unavailableCount > 0 || plan.cancelledCount > 0
                                                        || plan.incompleteCount > 0 || plan.sourceErrorCount > 0) {
                                                    text += " 检查不完整：不可用 %1，取消 %2，结果不完整 %3，pacman 来源诊断 %4。"
                                                        .arg(plan.unavailableCount).arg(plan.cancelledCount)
                                                        .arg(plan.incompleteCount).arg(plan.sourceErrorCount)
                                                }
                                                return text
                                            }
                                            if (plan.state === "no_candidates")
                                                return "已检查 %1 个 pacman 实例，本轮未发现候选；这不代表后续检查时仍无更新。"
                                                    .arg(plan.checkedCount)
                                            if (plan.state === "partial")
                                                return "检查结果不完整：已检查 %1/%2，不可用 %3，取消 %4，结果不完整 %5，pacman 来源诊断 %6；未确认的实例状态仍未知。"
                                                    .arg(plan.checkedCount).arg(plan.installedCount)
                                                    .arg(plan.unavailableCount).arg(plan.cancelledCount)
                                                    .arg(plan.incompleteCount).arg(plan.sourceErrorCount)
                                            return "尚无 pacman 更新检查结果；未知不能视为没有更新。"
                                        }
                                    }

                                    LiteralText {
                                        objectName: "pacmanPlanTransactionBoundary"
                                        Layout.fillWidth: true
                                        color: root.mutedInk
                                        wrapMode: Text.WordWrap
                                        text: "事务边界：这些候选只归入一项完整系统升级。单个软件包不能作为独立 pacman 升级；确认必须绑定本轮完整计划和预检。本页不会执行更新。"
                                    }

                                    LiteralText {
                                        objectName: "pacmanPlanRunId"
                                        Layout.fillWidth: true
                                        elide: Text.ElideMiddle
                                        color: root.mutedInk
                                        font.pixelSize: 11
                                        text: updateTasksPage.pacmanPlan.runId
                                              ? "检查运行：" + updateTasksPage.pacmanPlan.runId
                                              : "尚无已完成检查运行"
                                    }
                                }
                            }

                            MotionSurface {
                                id: pacmanPreflightCard
                                objectName: "pacmanPreflightCard"
                                Layout.fillWidth: true
                                Layout.fillHeight: false
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredHeight: preflightContents.implicitHeight + 34
                                radius: 18
                                surfaceColor: (root.darkMode ? root.nightSurface : "#f4ffffff")
                                Rectangle {
                                    anchors.left: parent.left
                                    anchors.top: parent.top
                                    anchors.bottom: parent.bottom
                                    anchors.margins: 15
                                    width: 2
                                    radius: 1
                                    color: root.cyan
                                    opacity: 0.76
                                }

                                ColumnLayout {
                                    id: preflightContents
                                    anchors.fill: parent
                                    anchors.margins: 14
                                    anchors.leftMargin: 30
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        StateGlyph {
                                            visible: pacmanPreflightCard.width >= 580
                                            Layout.preferredWidth: 42
                                            Layout.preferredHeight: 42
                                            tone: root.cyan
                                            variant: "terminal"
                                            animate: false
                                        }
                                        LiteralText {
                                            text: "执行前预检"
                                            color: root.ink
                                            font.pixelSize: 15
                                            font.bold: true
                                            Layout.fillWidth: true
                                        }
                                        MotionButton {
                                            objectName: "pacmanPreflightButton"
                                            text: pacmanPreflightCard.width < 500 ? "只读预检" : "运行本地只读预检"
                                            enabled: softwareModel.pacmanAdapterEnabled
                                                     && updateTasksPage.pacmanPlan.runId.length > 0
                                                     && updateTasksPage.pacmanPlan.state !== "running"
                                                     && !softwareModel.scanRunning
                                            onClicked: softwareModel.runPacmanPreflight(
                                                           updateTasksPage.pacmanPlan.runId)
                                        }
                                        MotionButton {
                                            objectName: "pacmanConfirmButton"
                                            text: pacmanPreflightCard.width < 500 ? "审阅确认" : "审阅并确认事务"
                                            enabled: updateTasksPage.pacmanConfirmationBlockReason().length === 0
                                            onClicked: updateTasksPage.openPacmanConfirmation()
                                        }
                                    }

                                    LiteralText {
                                        objectName: "pacmanPreflightStatus"
                                        Layout.fillWidth: true
                                        color: root.ink
                                        wrapMode: Text.WordWrap
                                        text: {
                                            const report = updateTasksPage.pacmanPreflight
                                            if (report.state === "running")
                                                return "扫描运行中，预检暂停。"
                                            if (report.state === "not_run")
                                                return "尚未运行。预检只读取本机状态，不访问软件源或执行更新。"
                                            if (report.state === "adapter_disabled")
                                                return "pacman 适配器已停用；本轮未运行预检，也不能跳过必要安全证据。重新启用后请重新预检并确认。"
                                            if (report.state === "blocked")
                                                return "预检未就绪：阻断 %1 项，待核实 %2 项；本报告不能授权或执行更新。"
                                                    .arg(report.blockedCount).arg(report.unknownCount)
                                            if (report.state === "ready")
                                                return "本轮预检各项已核验。确认后 Broker 仍会独立复核，并仅为本次事务申请一次权限；当前尚未取得执行授权。"
                                            return "预检仍有 %1 项待核实；本报告不能授权或执行更新。"
                                                .arg(report.unknownCount)
                                        }
                                    }

                                    LiteralText {
                                        objectName: "pacmanConfirmationStatus"
                                        Layout.fillWidth: true
                                        color: root.mutedInk
                                        wrapMode: Text.WordWrap
                                        text: updateTasksPage.pacmanConfirmationStatusText()
                                    }

                                    LiteralText {
                                        objectName: "pacmanExecutionStatus"
                                        Layout.fillWidth: true
                                        color: root.ink
                                        wrapMode: Text.WordWrap
                                        text: updateTasksPage.pacmanExecutionStatusText()
                                    }

                                    MotionButton {
                                        objectName: "pacmanAcknowledgeFailureButton"
                                        visible: updateTasksPage.pacmanExecution.state === "failed"
                                                 && updateTasksPage.pacmanExecution.brokerPreflightStatus === "passed"
                                                 && updateTasksPage.pacmanExecution.brokerFailureAcknowledged !== true
                                        text: "已核实失败，允许新事务"
                                        onClicked: updateTasksPage.acknowledgePacmanFailure()
                                    }

                                    LiteralText {
                                        objectName: "pacmanFailureAckStatus"
                                        Layout.fillWidth: true
                                        visible: updateTasksPage.pacmanFailureAckMessage.length > 0
                                        color: root.mutedInk
                                        wrapMode: Text.WordWrap
                                        text: updateTasksPage.pacmanFailureAckMessage
                                    }

                                    LiteralText {
                                        objectName: "pacmanVerificationStatus"
                                        Layout.fillWidth: true
                                        visible: updateTasksPage.pacmanVerification.state !== "not_started"
                                        color: root.ink
                                        wrapMode: Text.WordWrap
                                        text: updateTasksPage.pacmanVerificationStatusText()
                                    }

                                    LiteralText {
                                        objectName: "pacmanVerificationDetails"
                                        Layout.fillWidth: true
                                        visible: updateTasksPage.pacmanVerification.state !== "not_started"
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                        text: updateTasksPage.pacmanVerificationDetailsText()
                                    }

                                    MotionButton {
                                        objectName: "pacmanCancelVerificationButton"
                                        visible: updateTasksPage.pacmanVerification.state === "verifying"
                                        text: "停止回读验证"
                                        onClicked: softwareModel.cancelPacmanPostUpdateVerification()
                                    }

                                    Flickable {
                                        objectName: "pacmanPreflightDetailsViewport"
                                        Layout.preferredHeight: Math.min(182, Math.max(46, contentHeight))
                                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        clip: true
                                        contentHeight: pacmanExecutionDetails.implicitHeight
                                        contentWidth: width
                                        Column {
                                            id: pacmanExecutionDetails
                                            width: parent.width
                                            spacing: 6
                                            LiteralText {
                                                id: pacmanPreflightDetails
                                                objectName: "pacmanPreflightDetails"
                                                width: parent.width
                                                text: updateTasksPage.pacmanPreflightCheckText(
                                                          updateTasksPage.pacmanPreflight)
                                                color: root.mutedInk
                                                font.pixelSize: 10
                                                wrapMode: Text.WordWrap
                                            }
                                            LiteralText {
                                                objectName: "pacmanBrokerPreflightDetails"
                                                width: parent.width
                                                visible: updateTasksPage.pacmanBrokerPreflightText().length > 0
                                                text: updateTasksPage.pacmanBrokerPreflightText()
                                                color: root.mutedInk
                                                font.pixelSize: 10
                                                wrapMode: Text.WordWrap
                                            }
                                            LiteralText {
                                                objectName: "pacmanExecutionOutput"
                                                width: parent.width
                                                visible: updateTasksPage.pacmanExecution.output
                                                        && updateTasksPage.pacmanExecution.output.length > 0
                                                text: updateTasksPage.pacmanExecution.output
                                                        ? "执行输出：\n"
                                                          + updateTasksPage.pacmanExecution.output.join("\n")
                                                        : ""
                                                color: root.mutedInk
                                                font.pixelSize: 10
                                                wrapMode: Text.WordWrap
                                            }
                                        }
                                    }

                                    RowLayout {
                                        objectName: "pacmanExecutionInteractionRow"
                                        Layout.fillWidth: true
                                        visible: updateTasksPage.pacmanExecution.interactionAvailable === true
                                        spacing: 8

                                        MotionTextField {
                                            id: pacmanExecutionInput
                                            objectName: "pacmanExecutionInput"
                                            Layout.fillWidth: true
                                            enabled: updateTasksPage.pacmanExecution.interactionAvailable === true
                                            placeholderText: "仅回复当前事务的可见提示；不要输入密码"
                                            maximumLength: 1024
                                            onAccepted: {
                                                if (softwareModel.sendPacmanUpdateExecutionInput(text))
                                                    clear()
                                            }
                                        }

                                        MotionButton {
                                            objectName: "pacmanExecutionSendInputButton"
                                            text: "发送回复"
                                            enabled: updateTasksPage.pacmanExecution.interactionAvailable === true
                                                     && pacmanExecutionInput.text.length > 0
                                            onClicked: {
                                                if (softwareModel.sendPacmanUpdateExecutionInput(
                                                            pacmanExecutionInput.text))
                                                    pacmanExecutionInput.clear()
                                            }
                                        }
                                    }
                                }
                            }

                        }
                    }
                }
            }

            Item {
                id: updateCheckPolicyPageHost
                objectName: "updateCheckPolicyPageHost"
                readonly property bool pageVisible: root.currentPageId === "settings"
                visible: true
                function applyImmediateSize() {
                    width = Math.max(0, routedPage.width - routedPage.gutter * 2)
                    height = Math.max(390, root.height - 190)
                }
                Layout.fillWidth: true
                Layout.fillHeight: updateCheckPolicyPageHost.pageVisible
                Layout.preferredHeight: updateCheckPolicyPageHost.pageVisible ? Math.max(390, root.height - 190) : 0
                Layout.minimumHeight: updateCheckPolicyPageHost.pageVisible ? 390 : 0
                Layout.maximumHeight: updateCheckPolicyPageHost.pageVisible ? 1000000 : 0
                Layout.alignment: Qt.AlignTop

            Loader {
                id: updateCheckPolicyPageLoader
                objectName: "updateCheckPolicyPageLoader"
                anchors.fill: parent
                readonly property bool pageVisible: updateCheckPolicyPageHost.pageVisible
                active: false
                visible: pageVisible
                Component.onCompleted: if (pageVisible) {
                    updateCheckPolicyPageHost.applyImmediateSize()
                    active = true
                }
                Connections {
                    target: root
                    function onCurrentPageIdChanged() {
                        if (root.currentPageId === "settings") {
                            updateCheckPolicyPageHost.applyImmediateSize()
                            updateCheckPolicyPageLoader.active = true
                        }
                    }
                }
                sourceComponent: Component {
                    ScrollView {
                        id: updateCheckPolicyPage
                        objectName: "updateCheckPolicySettingsPage"
                        anchors.fill: parent
                        visible: updateCheckPolicyPageLoader.pageVisible
                        implicitWidth: parent ? parent.width : 0
                        implicitHeight: parent ? parent.height : 0
                        clip: true
                contentWidth: availableWidth
                ScrollBar.vertical.policy: ScrollBar.AsNeeded
                property int calendarEditorWeekdayMask: 0
                Component.onCompleted: syncCalendarEditor()

                function calendarTargetKey() {
                    const level = checkPolicyCalendarLevel.currentValue
                    if (level === "category") return checkPolicyCalendarCategory.currentValue || ""
                    if (level === "source") return checkPolicyCalendarSource.currentValue || ""
                    if (level === "instance") return checkPolicyCalendarInstance.currentValue || ""
                    return ""
                }

                function calendarTargetRecord() {
                    const settings = root.policyOverview
                    const level = checkPolicyCalendarLevel.currentValue
                    if (level === "global") {
                        return {
                            hasOverride: settings.globalHasOverride,
                            overrideScheduleKind: settings.globalScheduleKind,
                            overrideCalendarWeekdayMask: settings.globalCalendarWeekdayMask,
                            overrideCalendarMinuteOfDay: settings.globalCalendarMinuteOfDay,
                            effectiveScheduleKind: settings.globalScheduleKind,
                            effectiveCalendarWeekdayMask: settings.globalCalendarWeekdayMask,
                            effectiveCalendarMinuteOfDay: settings.globalCalendarMinuteOfDay,
                            effectiveIntervalSeconds: settings.globalIntervalSeconds
                        }
                    }
                    let collection = level === "category" ? softwareModel.updateCheckPolicyCategories
                        : (level === "source" ? root.policySources
                           : root.updateCheckPolicyInstanceItems)
                    const key = calendarTargetKey()
                    for (let index = 0; index < collection.length; ++index) {
                        const entry = collection[index]
                        if ((level === "category" && entry.id === key)
                            || (level === "source" && entry.key === key)
                            || (level === "instance" && entry.instanceId === key))
                            return entry
                    }
                    return ({hasOverride: false, overrideScheduleKind: "inherit",
                        overrideCalendarWeekdayMask: 0, overrideCalendarMinuteOfDay: -1,
                        effectiveScheduleKind: "interval", effectiveCalendarWeekdayMask: 0,
                        effectiveCalendarMinuteOfDay: -1, effectiveIntervalSeconds: 0})
                }

                function syncCalendarEditor() {
                    if (!checkPolicyCalendarTime || !checkPolicyCalendarLevel) return
                    const rule = calendarTargetRecord()
                    let mask = rule.overrideScheduleKind === "weekly"
                        ? Number(rule.overrideCalendarWeekdayMask)
                        : (rule.effectiveScheduleKind === "weekly"
                            ? Number(rule.effectiveCalendarWeekdayMask) : 0)
                    calendarEditorWeekdayMask = Number.isFinite(mask) ? mask : 0
                    const minute = rule.overrideScheduleKind === "weekly"
                        ? Number(rule.overrideCalendarMinuteOfDay)
                        : (rule.effectiveScheduleKind === "weekly"
                            ? Number(rule.effectiveCalendarMinuteOfDay) : -1)
                    checkPolicyCalendarTime.text = minute >= 0 && minute < 1440
                        ? (minute < 600 ? "0" : "") + Math.floor(minute / 60) + ":"
                            + (minute % 60 < 10 ? "0" : "") + (minute % 60)
                        : ""
                }

                function updateCalendarDay(index, checked) {
                    const bit = 1 << index
                    calendarEditorWeekdayMask = checked
                        ? (calendarEditorWeekdayMask | bit)
                        : (calendarEditorWeekdayMask & ~bit)
                }

                function saveCalendarRule() {
                    const level = checkPolicyCalendarLevel.currentValue
                    const timeMatch = /^(?:[01][0-9]|2[0-3]):[0-5][0-9]$/.test(
                        checkPolicyCalendarTime.text)
                    if (!timeMatch || calendarEditorWeekdayMask <= 0) return false
                    const saved = softwareModel.setWeeklyCheckPolicyRule(
                        level, calendarTargetKey(), calendarEditorWeekdayMask,
                        checkPolicyCalendarTime.text)
                    if (saved) syncCalendarEditor()
                    return saved
                }

                function clearCalendarRule() {
                    const rule = calendarTargetRecord()
                    if (!rule.hasOverride) return false
                    const cleared = softwareModel.clearUpdateCheckPolicyRule(
                        checkPolicyCalendarLevel.currentValue, calendarTargetKey())
                    if (cleared) syncCalendarEditor()
                    return cleared
                }

                RowLayout {
                    width: updateCheckPolicyPage.availableWidth
                    spacing: 16
                    ColumnLayout {
                    Layout.minimumWidth: 0
                    Layout.fillWidth: true
                    spacing: 14

                    MotionSurface {
                        objectName: "displayPreferences"
                        Layout.fillWidth: true
                        implicitHeight: routedPage.shortPage ? 64 : 100
                        surfaceColor: (root.darkMode ? root.nightSurface : "#ecffffff")
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 16
                            ColumnLayout {
                                Layout.fillWidth: true
                                LiteralText { text: "界面与动效"; font.pixelSize: 17; font.bold: true; color: root.ink }
                                LiteralText {
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                    text: root.lowEffects ? "实底显示，关闭背景模糊与粒子" : "玻璃质感   ·   原生动效与清单密度"
                                    visible: !routedPage.shortPage
                                    font.pixelSize: 12
                                    color: root.mutedInk
                                }
                            }
                            MotionCheckBox {
                                objectName: "settingsReduceMotion"
                                text: "减少动态"
                                checked: root.reducedMotion
                                onToggled: root.setMotionPreference(checked)
                            }
                            MotionCheckBox {
                                objectName: "settingsDenseRows"
                                text: "紧凑清单"
                                checked: appearance.denseRows
                                onToggled: appearance.denseRows = checked
                            }
                            MotionCheckBox {
                                objectName: "settingsSolidSurfaces"
                                text: "低特效"
                                checked: appearance.solidSurfaces
                                Accessible.description: "实底表格与详情，关闭背景模糊、粒子与导航光晕"
                                onToggled: appearance.solidSurfaces = checked
                            }
                        }
                    }
                    MotionSurface {
                        objectName: "themeNetworkPreferences"
                        Layout.fillWidth: true
                        implicitHeight: preferenceRows.implicitHeight + 24
                        ColumnLayout {
                            id: preferenceRows
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 6
                            RowLayout {
                                Layout.fillWidth: true
                                LiteralText { text: "界面主题"; font.bold: true; color: root.ink; Layout.fillWidth: true }
                                ComboBox {
                                    objectName: "settingsTheme"
                                    Accessible.name: "界面主题"
                                    model: ["浅色", "深色", "跟随系统"]
                                    currentIndex: Math.max(0, ["light", "dark", "system"].indexOf(appearance.colorMode))
                                    onActivated: function(index) { appearance.colorMode = ["light", "dark", "system"][index]; appearance.sync() }
                                }
                            }
                            QueryPortEditor { manager: false; Layout.fillWidth: true }
                            QueryPortEditor { manager: true; Layout.fillWidth: true }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "填 0 恢复默认。管理器端口仅传给 mise、Flatpak 和 checkupdates 的只读查询进程。是否采用由工具和 NO_PROXY 决定，其他渠道保持原设置。"
                                color: root.mutedInk
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                        }
                    }
                    MotionSurface {
                        objectName: "desktopNotificationSettingsCard"
                        Layout.fillWidth: true
                        implicitHeight: desktopNotificationSettings.implicitHeight + 28
                        radius: 18
                        surfaceColor: (root.darkMode ? root.nightSurface : "#ffffff")

                        ColumnLayout {
                            id: desktopNotificationSettings
                            property bool rulesExpanded: false
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 8
                            LiteralText {
                                text: "桌面通知"
                                color: root.ink
                                font.pixelSize: 17
                                font.bold: true
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                MotionSwitch {
                                    objectName: "desktopNotificationsEnabledSwitch"
                                    text: "启用桌面通知"
                                checked: softwareModel.desktopNotificationsEnabled === true
                                    onToggled: softwareModel.setDesktopNotificationsEnabled(checked)
                                }
                                LiteralText {
                                    text: "启用桌面通知"
                                    color: root.ink
                                    font.pixelSize: 12
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                MotionSwitch {
                                    objectName: "doNotDisturbEnabledSwitch"
                                    text: "免打扰"
                                checked: softwareModel.doNotDisturbEnabled === true
                                    onToggled: softwareModel.setDoNotDisturbEnabled(checked)
                                }
                                LiteralText {
                                    text: "免打扰"
                                    color: root.ink
                                    font.pixelSize: 12
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                Item { Layout.fillWidth: true }
                            }
                            LiteralText {
                                objectName: "desktopNotificationStatus"
                                Layout.fillWidth: true
                                text: softwareModel.desktopNotificationStatus || "桌面通知状态未知"
                                color: text.indexOf("失败") >= 0 || text.indexOf("不可用") >= 0
                                    || text.indexOf("损坏") >= 0 ? "#9a6315" : root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "免打扰期间，事件仍保存在通知历史中。解除后不会补发，紧急例外当前关闭。"
                                color: root.mutedInk
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }
                            MotionButton {
                                objectName: "notificationRuleEditorToggle"
                                text: desktopNotificationSettings.rulesExpanded
                                    ? "收起细粒度投递规则" : "编辑细粒度投递规则"
                                onClicked: desktopNotificationSettings.rulesExpanded =
                                    !desktopNotificationSettings.rulesExpanded
                            }
                            Rectangle {
                                visible: desktopNotificationSettings.rulesExpanded
                                Layout.fillWidth: true
                                implicitHeight: notificationRuleEditor.implicitHeight + 20
                                radius: 10
                                color: (root.darkMode ? root.nightSurface : "#f1f4fb")
                                border.color: root.line

                                ColumnLayout {
                                    id: notificationRuleEditor
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 7

                                    LiteralText {
                                        text: "细粒度投递规则"
                                        color: root.ink
                                        font.pixelSize: 14
                                        font.bold: true
                                    }
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: "事件类型、适配器 ID 和实例 ID 来自 Core 稳定身份；npm 的具体 Registry 仅在当前候选查询提供精确证据时显示为不含 URL 的指纹。适配器规则覆盖该适配器，Registry 指纹规则只匹配该具体来源。名称不会参与匹配。多个匹配规则结论冲突时安全静默并记录原因；系统事务不会猜测包实例或 Registry。设置变更只影响新事件，不会补发历史。"
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                    }
                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 2
                                        columnSpacing: 8
                                        rowSpacing: 6

                                        MotionComboBox {
                                            id: notificationRuleEventType
                                            objectName: "notificationRuleEventType"
                                            Layout.fillWidth: true
                                            model: [
                                                { label: "发现可更新", value: "update_available" },
                                                { label: "来源不可用", value: "source_unavailable" },
                                                { label: "来源检查失败", value: "source_check_failed" },
                                                { label: "系统事务失败", value: "system_update_failed" },
                                                { label: "系统事务核验完成", value: "system_update_completed" },
                                                { label: "系统事务待核实", value: "system_update_unknown" }
                                            ]
                                            textRole: "label"
                                            valueRole: "value"
                                        }
                                        MotionComboBox {
                                            id: notificationRuleAction
                                            objectName: "notificationRuleAction"
                                            Layout.fillWidth: true
                                            model: [
                                                { label: "允许桌面提醒", value: "notify" },
                                                { label: "静默桌面提醒", value: "mute" }
                                            ]
                                            textRole: "label"
                                            valueRole: "value"
                                        }
                                        MotionTextField {
                                            id: notificationRuleSourceId
                                            objectName: "notificationRuleSourceId"
                                            Layout.fillWidth: true
                                            placeholderText: "适配器 ID（如 npm-global；留空不限定）"
                                            selectByMouse: true
                                        }
                                        MotionComboBox {
                                            id: notificationRuleQuerySourceIdentity
                                            objectName: "notificationRuleQuerySourceIdentity"
                                            Layout.fillWidth: true
                                            Layout.columnSpan: 2
                                            model: root.currentPageId === "settings" && notificationRuleEditor.visible
                                                ? root.notificationRegistryIdentityOptions() : []
                                            textRole: "label"
                                            valueRole: "value"
                                        }
                                        MotionTextField {
                                            id: notificationRuleInstanceId
                                            objectName: "notificationRuleInstanceId"
                                            Layout.fillWidth: true
                                            Layout.columnSpan: 2
                                            placeholderText: "安装实例稳定 ID（留空表示所有实例）"
                                            selectByMouse: true
                                        }
                                    }
                                    MotionButton {
                                        objectName: "notificationRuleSave"
                                        text: "保存或更新规则"
                                        onClicked: softwareModel.setDesktopNotificationRule(
                                            notificationRuleEventType.currentValue,
                                            notificationRuleSourceId.text,
                                            notificationRuleQuerySourceIdentity.currentValue,
                                            notificationRuleInstanceId.text,
                                            notificationRuleAction.currentValue)
                                    }
                                    Repeater {
                                        objectName: "notificationRuleList"
                                        model: softwareModel.desktopNotificationRules
                                        delegate: RowLayout {
                                            required property var modelData
                                            required property int index
                                            Layout.fillWidth: true
                                            spacing: 6
                                            LiteralText {
                                                objectName: "notificationRuleEntry_" + index
                                                Layout.fillWidth: true
                                                text: "%1 · %2 · %3"
                                                    .arg(root.notificationEventTypeLabel(modelData.eventType))
                                                    .arg(root.notificationRuleScopeLabel(modelData))
                                                    .arg(modelData.action === "notify" ? "允许" : "静默")
                                                color: root.ink
                                                font.pixelSize: 10
                                                wrapMode: Text.WrapAnywhere
                                            }
                                            MotionButton {
                                                objectName: "notificationRuleRemove_" + index
                                                text: "移除"
                                                onClicked: softwareModel.removeDesktopNotificationRule(
                                                    modelData.eventType, modelData.sourceId,
                                                    modelData.querySourceIdentityId,
                                                    modelData.instanceId)
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        objectName: "systemUpdateRouteCard"
                        Layout.fillWidth: true
                        implicitHeight: systemUpdateRouteCardContent.implicitHeight + 28
                        radius: 16
                        color: (root.darkMode ? root.nightSurface : "#f7ffffff")
                        border.color: root.line

                        ColumnLayout {
                            id: systemUpdateRouteCardContent
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 10

                            LiteralText {
                                text: "系统更新路径"
                                color: root.ink
                                font.pixelSize: 18
                                font.bold: true
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "决定 pacman 完整系统事务使用哪条路径。自动模式在 Omarchy 上优先 Omarchy 标准流程；选择 pacman 完整系统事务时直接执行 pacman -Syu（经系统 Broker 授权与人工确认）。"
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                LiteralText {
                                    text: "当前路径"
                                    color: root.ink
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                ComboBox {
                                    objectName: "systemUpdateRouteCombo"
                                    Accessible.name: "系统更新路径"
                                    Layout.preferredWidth: 320
                                    model: ["自动（Omarchy 标准流程优先）", "pacman 完整系统事务（pacman -Syu）"]
                                    currentIndex: softwareModel.pacmanRoutePreference === "pacman_full_system" ? 1 : 0
                                    onActivated: function(index) {
                                        softwareModel.setPacmanRoutePreference(index === 1 ? "pacman_full_system" : "auto")
                                    }
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: globalPolicyCard.implicitHeight + 28
                        radius: 16
                        color: (root.darkMode ? root.nightSurface : "#f7ffffff")
                        border.color: root.line

                        ColumnLayout {
                            id: globalPolicyCard
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 10

                            LiteralText {
                                text: "自动检查"
                                color: root.ink
                                font.pixelSize: 18
                                font.bold: true
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "只安排只读版本检查；每次软件更新仍需单独确认。没有全局覆盖时，系统类别默认 %1 小时，其余类别默认 %2 小时。"
                                    .arg(Number(root.policyOverview.factorySystemIntervalSeconds) / 3600)
                                    .arg(Number(root.policyOverview.factoryOtherIntervalSeconds) / 3600)
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                MotionSwitch {
                                    id: pausePeriodicChecks
                                    objectName: "checkPolicyPauseSwitch"
                                    text: "暂停所有定期前台检查"
                                    checked: root.policyOverview.paused
                                    enabled: root.policyOverview.storageReady
                                    onToggled: softwareModel.setUpdateCheckPolicyPaused(checked)
                                }
                                LiteralText {
                                    text: "暂停所有定期前台检查"
                                    color: root.ink
                                    font.pixelSize: 12
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                Item { Layout.fillWidth: true }
                                MotionButton {
                                    objectName: "checkPolicyManualCheckButton"
                                    text: "立即检查"
                                enabled: !softwareModel.scanRunning
                                    onClicked: softwareModel.checkForUpdates()
                                }
                            }
                            LiteralText {
                                objectName: "checkPolicyStorageStatus"
                                Layout.fillWidth: true
                                text: softwareModel.updateCheckPolicyStatus
                                color: text.indexOf("失败") >= 0 || text.indexOf("不可用") >= 0
                                    || text.indexOf("损坏") >= 0 ? "#9a6315" : root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            LiteralText {
                                objectName: "checkScheduleStatus"
                                Layout.fillWidth: true
                                text: softwareModel.checkScheduleStatus || "检查计划状态未知"
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            ColumnLayout {
                                objectName: "queuedReadOnlyChecks"
                                Layout.fillWidth: true
                                visible: root.safeQueuedReadOnlyCheckItems.length > 0
                                LiteralText {
                                    Layout.fillWidth: true
                                    text: "等待派发的只读检查（%1）"
                                        .arg(root.safeQueuedReadOnlyCheckItems.length)
                                    color: root.ink
                                    font.bold: true
                                }
                                Repeater {
                                    model: root.safeQueuedReadOnlyCheckItems
                                    delegate: LiteralText {
                                        objectName: "queuedReadOnlyCheckItem"
                                        Layout.fillWidth: true
                                        text: "%1 · %2 · %3 · %4"
                                            .arg(modelData.adapterId)
                                            .arg(modelData.packageId || modelData.instanceId)
                                            .arg(modelData.stateLabel)
                                            .arg(modelData.reason)
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "后台检查：关闭（C2）。本页不会启用后台服务；AI Agent CLI 自动更新见下方卡片。"
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                Layout.minimumHeight: 1
                                Layout.maximumHeight: 1
                                color: root.line
                            }

                            LiteralText {
                                text: "全局默认规则"
                                color: root.ink
                                font.bold: true
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: root.policyOverview.globalHasOverride
                                    ? "全局覆盖当前为：%1 · %2。未设置全局覆盖的类别会继承此规则。"
                                        .arg(root.policyOverview.globalEnabled
                                            ? "启用" : "从不自动检查")
                                        .arg(root.checkPolicyScheduleLabel(
                                            root.policyOverview.globalScheduleKind,
                                            root.policyOverview.globalCalendarWeekdayMask,
                                            root.policyOverview.globalCalendarMinuteOfDay,
                                            root.policyOverview.globalIntervalSeconds))
                                    : "当前由出厂类别默认值生效：系统 %1 小时，其余类别 %2 小时。"
                                        .arg(Number(root.policyOverview.factorySystemIntervalSeconds) / 3600)
                                        .arg(Number(root.policyOverview.factoryOtherIntervalSeconds) / 3600)
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                MotionCheckBox {
                                    id: globalPolicyEnabled
                                    objectName: "checkPolicyGlobalEnabled"
                                    text: "未覆盖类别启用定期检查"
                                    checked: root.policyOverview.globalHasOverride
                                        ? root.policyOverview.globalEnabled : true
                                }
                                MotionTextField {
                                    id: globalPolicyHours
                                    objectName: "checkPolicyGlobalHours"
                                    Layout.preferredWidth: 130
                                    placeholderText: "间隔小时"
                                    text: root.policyOverview.globalHasOverride
                                        && root.policyOverview.globalScheduleKind === "interval"
                                        ? String(Number(root.policyOverview.globalIntervalSeconds) / 3600)
                                        : ""
                                    validator: IntValidator { bottom: 1; top: 2147483647 }
                                }
                                LiteralText { text: "小时"; color: root.mutedInk }
                                Item { Layout.fillWidth: true }
                                MotionButton {
                                    objectName: "checkPolicySaveGlobal"
                                    text: "保存全局规则"
                                    enabled: root.policyOverview.storageReady
                                        && (!globalPolicyEnabled.checked
                                            || (globalPolicyHours.text.length > 0
                                                && globalPolicyHours.acceptableInput))
                                    onClicked: softwareModel.setUpdateCheckPolicyRule(
                                        "global", "", globalPolicyEnabled.checked,
                                        globalPolicyEnabled.checked ? globalPolicyHours.text : "0")
                                }
                                MotionButton {
                                    objectName: "checkPolicyInheritGlobal"
                                    text: "恢复出厂继承"
                                    enabled: root.policyOverview.storageReady
                                        && root.policyOverview.globalHasOverride
                                    onClicked: {
                                        if (softwareModel.clearUpdateCheckPolicyRule("global", ""))
                                            globalPolicyHours.text = ""
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: calendarRuleCard.implicitHeight + 26
                                radius: 12
                                color: (root.darkMode ? root.nightSurface : "#eff5ffff")
                                border.color: root.line

                                ColumnLayout {
                                    id: calendarRuleCard
                                    anchors.fill: parent
                                    anchors.margins: 13
                                    spacing: 8
                                    LiteralText {
                                        text: "每周指定时间"
                                        color: root.ink
                                        font.bold: true
                                    }
                                    LiteralText {
                                        Layout.fillWidth: true
                                        text: "同一继承层级可选择固定小时或周计划。周计划跟随当前系统本地时区；时区变化后重新计算。恢复时合并一次逾期检查，不重放所有错过时点。夏令时重复或不存在的本地时刻仍会阻断派发。"
                                        color: root.mutedInk
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 11
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        MotionComboBox {
                                            id: checkPolicyCalendarLevel
                                            objectName: "checkPolicyCalendarLevel"
                                            Layout.preferredWidth: 160
                                            model: [
                                                {label: "全局", value: "global"},
                                                {label: "类别", value: "category"},
                                                {label: "更新来源", value: "source"},
                                                {label: "软件实例", value: "instance"}
                                            ]
                                            textRole: "label"
                                            valueRole: "value"
                                            onCurrentIndexChanged: updateCheckPolicyPage.syncCalendarEditor()
                                        }
                                        MotionComboBox {
                                            id: checkPolicyCalendarCategory
                                            objectName: "checkPolicyCalendarCategory"
                                            Layout.fillWidth: true
                                            visible: checkPolicyCalendarLevel.currentValue === "category"
                                            model: softwareModel.updateCheckPolicyCategories
                                            textRole: "label"
                                            valueRole: "id"
                                            enabled: count > 0
                                            onCurrentIndexChanged: updateCheckPolicyPage.syncCalendarEditor()
                                        }
                                        MotionComboBox {
                                            id: checkPolicyCalendarSource
                                            objectName: "checkPolicyCalendarSource"
                                            Layout.fillWidth: true
                                            visible: checkPolicyCalendarLevel.currentValue === "source"
                                            model: root.policySources
                                            textRole: "selectionLabel"
                                            valueRole: "key"
                                            enabled: count > 0
                                            onCurrentIndexChanged: updateCheckPolicyPage.syncCalendarEditor()
                                        }
                                        MotionComboBox {
                                            id: checkPolicyCalendarInstance
                                            objectName: "checkPolicyCalendarInstance"
                                            Layout.fillWidth: true
                                            visible: checkPolicyCalendarLevel.currentValue === "instance"
                                            model: root.updateCheckPolicyInstanceItems
                                            textRole: "selectionLabel"
                                            valueRole: "instanceId"
                                            enabled: count > 0
                                            onCurrentIndexChanged: updateCheckPolicyPage.syncCalendarEditor()
                                        }
                                    }
                                    LiteralText {
                                        objectName: "checkPolicyCalendarEffective"
                                        Layout.fillWidth: true
                                        property var selectedRule: updateCheckPolicyPage.calendarTargetRecord()
                                        text: "当前：%1 · 继承自：%2 · 覆盖：%3"
                                            .arg(root.checkPolicyScheduleLabel(
                                                selectedRule.effectiveScheduleKind,
                                                selectedRule.effectiveCalendarWeekdayMask,
                                                selectedRule.effectiveCalendarMinuteOfDay,
                                                selectedRule.effectiveIntervalSeconds))
                                            .arg(root.checkPolicyInheritanceLabel(
                                                selectedRule.inheritedFrom || "factory"))
                                            .arg(selectedRule.hasOverride
                                                ? (selectedRule.overrideScheduleKind === "weekly"
                                                    ? root.checkPolicyScheduleLabel("weekly",
                                                        selectedRule.overrideCalendarWeekdayMask,
                                                        selectedRule.overrideCalendarMinuteOfDay, 0)
                                                    : root.checkPolicyScheduleLabel("interval", 0, -1,
                                                        selectedRule.overrideIntervalSeconds))
                                                : "继承")
                                        color: root.mutedInk
                                        wrapMode: Text.WordWrap
                                        font.pixelSize: 11
                                    }
                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Repeater {
                                            model: ["周一", "周二", "周三", "周四", "周五", "周六", "周日"]
                                            delegate: MotionCheckBox {
                                                required property string modelData
                                                required property int index
                                                objectName: "checkPolicyCalendarDay" + (index + 1)
                                                text: modelData
                                                width: implicitWidth
                                                checked: (updateCheckPolicyPage.calendarEditorWeekdayMask
                                                    & (1 << index)) !== 0
                                                onToggled: updateCheckPolicyPage.updateCalendarDay(index, checked)
                                            }
                                        }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 8
                                        MotionTextField {
                                            id: checkPolicyCalendarTime
                                            objectName: "checkPolicyCalendarTime"
                                            Layout.preferredWidth: 100
                                            placeholderText: "HH:mm"
                                        }
                                        LiteralText { text: "本地时间"; color: root.mutedInk }
                                        Item { Layout.fillWidth: true }
                                    }
                                    RowLayout {
                                        Layout.fillWidth: true
                                        MotionButton {
                                            objectName: "checkPolicyCalendarSave"
                                            text: "保存周计划"
                                            enabled: root.policyOverview.storageReady
                                                && updateCheckPolicyPage.calendarEditorWeekdayMask > 0
                                                && /^(?:[01][0-9]|2[0-3]):[0-5][0-9]$/.test(
                                                    checkPolicyCalendarTime.text)
                                                && (checkPolicyCalendarLevel.currentValue === "global"
                                                    || (checkPolicyCalendarLevel.currentValue === "category"
                                                        && checkPolicyCalendarCategory.currentIndex >= 0)
                                                    || (checkPolicyCalendarLevel.currentValue === "source"
                                                        && checkPolicyCalendarSource.currentIndex >= 0)
                                                    || (checkPolicyCalendarLevel.currentValue === "instance"
                                                        && checkPolicyCalendarInstance.currentIndex >= 0))
                                            onClicked: updateCheckPolicyPage.saveCalendarRule()
                                        }
                                        MotionButton {
                                            objectName: "checkPolicyCalendarInherit"
                                            text: "恢复上级或出厂继承"
                                            property var selectedRule: updateCheckPolicyPage.calendarTargetRecord()
                                            visible: selectedRule.hasOverride === true
                                            enabled: root.policyOverview.storageReady
                                            onClicked: updateCheckPolicyPage.clearCalendarRule()
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                Layout.minimumHeight: 1
                                Layout.maximumHeight: 1
                                color: root.line
                            }
                            LiteralText {
                                text: "类别规则"
                                color: root.ink
                                font.bold: true
                            }

                            Repeater {
                                model: softwareModel.updateCheckPolicyCategories
                                delegate: Rectangle {
                                    required property var modelData
                                    required property int index
                                    objectName: "checkPolicyCategory_" + modelData.id
                                    width: globalPolicyCard.width
                                    Layout.fillWidth: true
                                    implicitHeight: 74
                                    radius: 10
                                    color: (root.darkMode ? root.nightSurface : "#eff5ffff")
                                    border.color: root.line

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.margins: 9
                                        spacing: 8
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 3
                                            LiteralText {
                                                text: modelData.label
                                                color: root.ink
                                                font.bold: true
                                            }
                                            LiteralText {
                                                objectName: "checkPolicyCategoryEffective_" + modelData.id
                                                text: "当前：%1 · 继承自：%2"
                                                    .arg(root.checkPolicyScheduleLabel(
                                                        modelData.effectiveScheduleKind,
                                                        modelData.effectiveCalendarWeekdayMask,
                                                        modelData.effectiveCalendarMinuteOfDay,
                                                        modelData.effectiveIntervalSeconds))
                                                    .arg(root.checkPolicyInheritanceLabel(
                                                        modelData.inheritedFrom))
                                                color: root.mutedInk
                                                font.pixelSize: 11
                                            }
                                        }
                                        MotionCheckBox {
                                            id: categoryPolicyEnabled
                                            objectName: "checkPolicyCategoryEnabled_" + modelData.id
                                            text: "定期检查"
                                            checked: modelData.hasOverride
                                                ? modelData.overrideEnabled : modelData.effectiveEnabled
                                        }
                                        MotionTextField {
                                            id: categoryPolicyHours
                                            objectName: "checkPolicyCategoryHours_" + modelData.id
                                            Layout.preferredWidth: 105
                                            placeholderText: String(Number(modelData.effectiveIntervalSeconds) / 3600)
                                            text: modelData.hasOverride && modelData.overrideEnabled
                                                && modelData.overrideScheduleKind === "interval"
                                                ? String(Number(modelData.overrideIntervalSeconds) / 3600) : ""
                                            validator: IntValidator { bottom: 1; top: 2147483647 }
                                        }
                                        LiteralText { text: "小时"; color: root.mutedInk }
                                        MotionButton {
                                            objectName: "checkPolicySaveCategory_" + modelData.id
                                            text: "保存覆盖"
                                            enabled: root.policyOverview.storageReady
                                                && (!categoryPolicyEnabled.checked
                                                    || (categoryPolicyHours.text.length > 0
                                                        && categoryPolicyHours.acceptableInput))
                                            onClicked: softwareModel.setUpdateCheckPolicyRule(
                                                "category", modelData.id,
                                                categoryPolicyEnabled.checked,
                                                categoryPolicyEnabled.checked
                                                    ? categoryPolicyHours.text : "0")
                                        }
                                        MotionButton {
                                            objectName: "checkPolicyInheritCategory_" + modelData.id
                                            text: "恢复继承"
                                            visible: modelData.hasOverride
                                            enabled: root.policyOverview.storageReady
                                            onClicked: softwareModel.clearUpdateCheckPolicyRule(
                                                "category", modelData.id)
                                        }
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                Layout.minimumHeight: 1
                                Layout.maximumHeight: 1
                                color: root.line
                            }
                            LiteralText {
                                text: "来源级规则"
                                color: root.ink
                                font.bold: true
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "来源规则只对 Core 能精确绑定到该来源的实例生效；共享多个类别且没有来源覆盖时，具体间隔按每个实例的类别规则计算。"
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                MotionComboBox {
                                    id: checkPolicySourceSelector
                                    objectName: "checkPolicySourceSelector"
                                    Layout.fillWidth: true
                                    model: root.policySources
                                    textRole: "selectionLabel"
                                    valueRole: "key"
                                    enabled: count > 0
                                }
                            }
                            RowLayout {
                                id: checkPolicySourceRuleRow
                                Layout.fillWidth: true
                                visible: checkPolicySourceSelector.count > 0
                                    && checkPolicySourceSelector.currentIndex >= 0
                                property var sourceRule: checkPolicySourceSelector.count > 0
                                    && checkPolicySourceSelector.currentIndex >= 0
                                    ? root.policySources[checkPolicySourceSelector.currentIndex]
                                    : ({label: "", mixedCategories: false, hasOverride: false,
                                        overrideEnabled: true, effectiveEnabled: true,
                                        effectiveIntervalSeconds: 0, overrideIntervalSeconds: 0,
                                        inheritedFrom: "factory"})
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    LiteralText {
                                        text: checkPolicySourceRuleRow.sourceRule.label || "来源身份未知"
                                        color: root.ink
                                        font.bold: true
                                    }
                                    LiteralText {
                                        objectName: "checkPolicySourceRuleDetails"
                                        text: checkPolicySourceRuleRow.sourceRule.mixedCategories
                                            && !checkPolicySourceRuleRow.sourceRule.hasOverride
                                            ? "当前继承：各关联实例的类别规则"
                                            : "当前：%1 · 继承自：%2"
                                                .arg(root.checkPolicyScheduleLabel(
                                                    checkPolicySourceRuleRow.sourceRule.effectiveScheduleKind,
                                                    checkPolicySourceRuleRow.sourceRule.effectiveCalendarWeekdayMask,
                                                    checkPolicySourceRuleRow.sourceRule.effectiveCalendarMinuteOfDay,
                                                    checkPolicySourceRuleRow.sourceRule.effectiveIntervalSeconds))
                                                .arg(root.checkPolicyInheritanceLabel(
                                                    checkPolicySourceRuleRow.sourceRule.inheritedFrom))
                                        color: root.mutedInk
                                        font.pixelSize: 11
                                    }
                                }
                                MotionCheckBox {
                                    id: sourcePolicyEnabled
                                    text: "定期检查"
                                    checked: !checkPolicySourceSelector.currentValue
                                        ? true : (checkPolicySourceRuleRow.sourceRule.hasOverride
                                            ? checkPolicySourceRuleRow.sourceRule.overrideEnabled
                                            : checkPolicySourceRuleRow.sourceRule.effectiveEnabled !== false)
                                }
                                MotionTextField {
                                    id: sourcePolicyHours
                                    objectName: "checkPolicySourceHours"
                                    Layout.preferredWidth: 105
                                    placeholderText: checkPolicySourceRuleRow.sourceRule.effectiveIntervalSeconds
                                        ? String(Number(checkPolicySourceRuleRow.sourceRule.effectiveIntervalSeconds) / 3600)
                                        : "输入间隔"
                                    text: checkPolicySourceRuleRow.sourceRule.hasOverride
                                        && checkPolicySourceRuleRow.sourceRule.overrideEnabled
                                        && checkPolicySourceRuleRow.sourceRule.overrideScheduleKind === "interval"
                                        ? String(Number(checkPolicySourceRuleRow.sourceRule.overrideIntervalSeconds) / 3600) : ""
                                    validator: IntValidator { bottom: 1; top: 2147483647 }
                                }
                                LiteralText { text: "小时"; color: root.mutedInk }
                                MotionButton {
                                    objectName: "checkPolicySaveSource"
                                    text: "保存覆盖"
                                    enabled: root.policyOverview.storageReady
                                        && checkPolicySourceSelector.currentIndex >= 0
                                        && (!sourcePolicyEnabled.checked
                                            || (sourcePolicyHours.text.length > 0
                                                && sourcePolicyHours.acceptableInput))
                                    onClicked: softwareModel.setUpdateCheckPolicyRule(
                                        "source", checkPolicySourceSelector.currentValue,
                                        sourcePolicyEnabled.checked,
                                        sourcePolicyEnabled.checked ? sourcePolicyHours.text : "0")
                                }
                                MotionButton {
                                    objectName: "checkPolicyInheritSource"
                                    text: "恢复继承"
                                    visible: checkPolicySourceRuleRow.sourceRule.hasOverride
                                    enabled: root.policyOverview.storageReady
                                    onClicked: softwareModel.clearUpdateCheckPolicyRule(
                                        "source", checkPolicySourceSelector.currentValue)
                                }
                            }
                            LiteralText {
                                visible: root.policySources.length === 0
                                text: "当前完成扫描没有可精确绑定的更新来源。"
                                color: root.mutedInk
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                Layout.minimumHeight: 1
                                Layout.maximumHeight: 1
                                color: root.line
                            }
                            LiteralText {
                                text: "安装实例级规则"
                                color: root.ink
                                font.bold: true
                            }
                            MotionComboBox {
                                id: checkPolicyInstanceSelector
                                objectName: "checkPolicyInstanceSelector"
                                Layout.fillWidth: true
                                model: root.updateCheckPolicyInstanceItems
                                textRole: "selectionLabel"
                                valueRole: "instanceId"
                                enabled: count > 0
                            }
                            RowLayout {
                                id: instancePolicyRow
                                Layout.fillWidth: true
                                visible: checkPolicyInstanceSelector.count > 0
                                    && checkPolicyInstanceSelector.currentIndex >= 0
                                property var instanceRule: checkPolicyInstanceSelector.count > 0
                                    && checkPolicyInstanceSelector.currentIndex >= 0
                                    ? root.updateCheckPolicyInstanceItems[checkPolicyInstanceSelector.currentIndex]
                                    : ({displayName: "", hasOverride: false, overrideEnabled: true,
                                        effectiveEnabled: true, effectiveIntervalSeconds: 0,
                                        overrideIntervalSeconds: 0, inheritedFrom: "factory",
                                        decision: "状态待核实"})
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    LiteralText {
                                        text: instancePolicyRow.instanceRule.displayName || "安装实例"
                                        color: root.ink
                                        font.bold: true
                                    }
                                    LiteralText {
                                        objectName: "checkPolicyInstanceRuleDetails"
                                        text: "当前：%1 · 继承自：%2 · %3"
                                            .arg(root.checkPolicyScheduleLabel(
                                                instancePolicyRow.instanceRule.effectiveScheduleKind,
                                                instancePolicyRow.instanceRule.effectiveCalendarWeekdayMask,
                                                instancePolicyRow.instanceRule.effectiveCalendarMinuteOfDay,
                                                instancePolicyRow.instanceRule.effectiveIntervalSeconds))
                                            .arg(root.checkPolicyInheritanceLabel(
                                                instancePolicyRow.instanceRule.inheritedFrom))
                                            .arg(instancePolicyRow.instanceRule.decision || "状态待核实")
                                        color: root.mutedInk
                                        font.pixelSize: 11
                                    }
                                    LiteralText {
                                        objectName: "checkPolicyPreviousOutcome"
                                        Layout.fillWidth: true
                                        readonly property var rule: instancePolicyRow.instanceRule
                                        visible: !!rule.lastAttemptEpochSeconds && !!rule.lastOutcome
                                        color: root.mutedInk
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                        text: {
                                            if (!rule.lastAttemptEpochSeconds || !rule.lastOutcome) return ""
                                            const labels = { success: "查询成功", cancelled: "取消",
                                                failed: "失败", retry_budget_exhausted: "重试耗尽",
                                                authorization_required: "等待授权", rate_limit_unknown: "限流时间不明" }
                                            const origin = String(rule.runId || "").startsWith("headless-update-report-")
                                                ? "无头报告" : "检查记录"
                                            return origin + "  ·  " + (labels[rule.lastOutcome] || rule.lastOutcome)
                                                + "  ·  " + Qt.formatDateTime(new Date(Number(rule.lastAttemptEpochSeconds) * 1000),
                                                    "yyyy-MM-dd hh:mm") + "  ·  仅上次尝试"
                                        }
                                    }
                                    LiteralText {
                                        objectName: "checkPolicySourceLimitDetails"
                                        Layout.fillWidth: true
                                        text: "来源约束：%1%2 · 只读尝试：%3/%4 · %5%6"
                                            .arg(instancePolicyRow.instanceRule.sourceLimitStatus
                                                || "来源限制待核实")
                                            .arg(instancePolicyRow.instanceRule.sourceLimitNextAllowedAtUtc
                                                ? " · 最早允许时间：" + instancePolicyRow.instanceRule.sourceLimitNextAllowedAtUtc
                                                : "")
                                            .arg(instancePolicyRow.instanceRule.readOnlyAttemptsUsed || 0)
                                            .arg(instancePolicyRow.instanceRule.readOnlyMaxAttempts || 4)
                                            .arg(instancePolicyRow.instanceRule.retryStatus
                                                || "无待执行重试")
                                            .arg(instancePolicyRow.instanceRule.retryPending
                                                && instancePolicyRow.instanceRule.retryAtUtc
                                                ? " · 只读重试不早于：" + instancePolicyRow.instanceRule.retryAtUtc
                                                : "")
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                    }
                                    LiteralText {
                                        objectName: "checkPolicyCalendarStatusDetails"
                                        Layout.fillWidth: true
                                        text: instancePolicyRow.instanceRule.effectiveScheduleKind === "weekly"
                                            ? "%1 · 下次计划时间：%2"
                                                .arg(instancePolicyRow.instanceRule.calendarPlanStatus
                                                    || "计划状态待核实")
                                                .arg(instancePolicyRow.instanceRule.nextPlannedAtLocal
                                                    || "待核实")
                                            : "当前使用固定小时频率；来源约束时间单独显示。"
                                        color: root.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.WordWrap
                                    }
                                }
                                MotionCheckBox {
                                    id: instancePolicyEnabled
                                    text: "定期检查"
                                    checked: !checkPolicyInstanceSelector.currentValue
                                        ? true : (instancePolicyRow.instanceRule.hasOverride
                                            ? instancePolicyRow.instanceRule.overrideEnabled
                                            : instancePolicyRow.instanceRule.effectiveEnabled)
                                }
                                MotionTextField {
                                    id: instancePolicyHours
                                    objectName: "checkPolicyInstanceHours"
                                    Layout.preferredWidth: 105
                                    placeholderText: String(Number(instancePolicyRow.instanceRule.effectiveIntervalSeconds) / 3600)
                                    text: instancePolicyRow.instanceRule.hasOverride
                                        && instancePolicyRow.instanceRule.overrideEnabled
                                        && instancePolicyRow.instanceRule.overrideScheduleKind === "interval"
                                        ? String(Number(instancePolicyRow.instanceRule.overrideIntervalSeconds) / 3600) : ""
                                    validator: IntValidator { bottom: 1; top: 2147483647 }
                                }
                                LiteralText { text: "小时"; color: root.mutedInk }
                                MotionButton {
                                    objectName: "checkPolicySaveInstance"
                                    text: "保存覆盖"
                                    enabled: root.policyOverview.storageReady
                                        && checkPolicyInstanceSelector.currentIndex >= 0
                                        && (!instancePolicyEnabled.checked
                                            || (instancePolicyHours.text.length > 0
                                                && instancePolicyHours.acceptableInput))
                                    onClicked: softwareModel.setUpdateCheckPolicyRule(
                                        "instance", checkPolicyInstanceSelector.currentValue,
                                        instancePolicyEnabled.checked,
                                        instancePolicyEnabled.checked ? instancePolicyHours.text : "0")
                                }
                                MotionButton {
                                    objectName: "checkPolicyInheritInstance"
                                    text: "恢复继承"
                                    visible: instancePolicyRow.instanceRule.hasOverride
                                    enabled: root.policyOverview.storageReady
                                    onClicked: softwareModel.clearUpdateCheckPolicyRule(
                                        "instance", checkPolicyInstanceSelector.currentValue)
                                }
                            }
                            LiteralText {
                                visible: root.updateCheckPolicyInstanceItems.length === 0
                                text: "没有当前 Core 安装实例；实例级规则不会按名称猜测。"
                                color: root.mutedInk
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 1
                                Layout.minimumHeight: 1
                                Layout.maximumHeight: 1
                                color: root.line
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                MotionButton {
                                    objectName: "checkPolicyRestoreDefaults"
                                    text: "恢复建议设置"
                                    enabled: root.policyOverview.storageReady
                                        || softwareModel.updateCheckPolicyStatus.indexOf("损坏") >= 0
                                    onClicked: softwareModel.restoreUpdateCheckPolicyDefaults()
                                }
                                Item { Layout.fillWidth: true }
                                LiteralText {
                                    Layout.fillWidth: true
                                    text: "手动检查不受“从不自动检查”或定期暂停影响，但仍受来源可用性和查询授权约束。"
                                    color: root.mutedInk
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        implicitHeight: agentCliAutoUpdateCard.implicitHeight + 28
                        radius: 16
                        color: (root.darkMode ? root.nightSurface : "#f7ffffff")
                        border.color: root.line

                        ColumnLayout {
                            id: agentCliAutoUpdateCard
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 10

                            LiteralText {
                                text: "AI Agent CLI 自动更新"
                                color: root.ink
                                font.pixelSize: 18
                                font.bold: true
                            }
                            LiteralText {
                                Layout.fillWidth: true
                                text: "开启后，每次只读检查发现 AI Agent CLI 实例（npm / pnpm / Bun / pipx / uv / mise）有新版本时，会自动调用对应管理器升级并重新扫描核验，无需人工确认。mise 管理的语言运行时（如 node、python）不自动升级，避免破坏依赖它们的全局包；可在 AI Agent CLI 页面手动更新。"
                                color: root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                MotionSwitch {
                                    id: agentCliAutoUpdateSwitch
                                    objectName: "agentCliAutoUpdateSwitch"
                                    text: "自动更新 AI Agent CLI"
                                    checked: softwareModel.agentCliAutoUpdateEnabled
                                    onToggled: softwareModel.setAgentCliAutoUpdateEnabled(checked)
                                }
                                LiteralText {
                                    text: "自动更新 AI Agent CLI"
                                    color: root.ink
                                    font.pixelSize: 12
                                    Layout.alignment: Qt.AlignVCenter
                                }
                                Item { Layout.fillWidth: true }
                                MotionButton {
                                    objectName: "agentCliAutoUpdateRunNowButton"
                                    text: softwareModel.agentCliAutoUpdateBusy ? "正在更新…" : "立即执行一次"
                                    enabled: !softwareModel.scanRunning && !softwareModel.agentCliAutoUpdateBusy
                                    onClicked: softwareModel.runAgentCliAutoUpdateNow()
                                }
                            }
                            LiteralText {
                                objectName: "agentCliAutoUpdateStatus"
                                Layout.fillWidth: true
                                text: softwareModel.agentCliAutoUpdateStatus
                                color: root.historyStatusTone(softwareModel.agentCliAutoUpdateStatus)
                                wrapMode: Text.WordWrap
                            }
                            Repeater {
                                model: softwareModel.agentCliUpdateRecords.slice(0, 5)
                                delegate: LiteralText {
                                    required property var modelData
                                    required property int index
                                    objectName: "agentCliUpdateRecord_" + index
                                    Layout.fillWidth: true
                                    text: "%1 · %2 %3 → %4 · %5%6"
                                        .arg(new Date(modelData.finishedAtUtc || modelData.startedAtUtc).toLocaleString())
                                        .arg(modelData.displayName)
                                        .arg(modelData.fromVersion)
                                        .arg(modelData.toVersion)
                                        .arg(modelData.verified ? "已更新" : (modelData.stateLabel || modelData.state))
                                        .arg(modelData.detail ? " · " + modelData.detail : "")
                                    color: modelData.verified || modelData.state === "succeeded" ? root.ink : "#a56b12"
                                    font.pixelSize: 11
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                    MotionSurface {
                        id: notificationDigestSettingsCard
                        objectName: "notificationDigestSettingsCard"
                        Layout.fillWidth: true
                        implicitHeight: notificationDigestSettingsContent.implicitHeight + 28
                        radius: 18
                        surfaceColor: (root.darkMode ? root.nightSurface : "#ffffff")
                        property string copyMessage: ""

                        function commitSchedule() {
                            var settings = softwareModel.notificationDigestSettings || {}
                            if (settings.storageReady !== true || settings.invalid === true)
                                return
                            var period = periodCombo.currentIndex === 1 ? "weekly" : "daily"
                            var hour = hourCombo.currentIndex >= 0
                                ? hourCombo.currentIndex : Number(settings.hour || 0)
                            var minute = minuteCombo.currentIndex >= 0
                                ? minuteCombo.currentIndex : Number(settings.minute || 0)
                            var weekday = weekdayCombo.currentIndex >= 0
                                ? weekdayCombo.currentIndex
                                : Number(settings.weekdayIndex >= 0 ? settings.weekdayIndex : 0)
                            softwareModel.saveNotificationDigestSchedule(
                                period, hour * 60 + minute, 1 << weekday)
                        }

                        ColumnLayout {
                            id: notificationDigestSettingsContent
                            anchors.fill: parent
                            anchors.margins: 16
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                LiteralText {
                                    text: "更新摘要 / 日报"
                                    color: root.ink
                                    font.pixelSize: 17
                                    font.bold: true
                                }
                                Item { Layout.fillWidth: true }
                                MotionSwitch {
                                    objectName: "notificationDigestEnabledSwitch"
                                    text: "启用定时摘要"
                                    checked: softwareModel.notificationDigestSettings.enabled === true
                                    enabled: softwareModel.notificationDigestSettings.storageReady === true
                                        && softwareModel.notificationDigestSettings.invalid !== true
                                    onToggled: softwareModel.setNotificationDigestEnabled(checked)
                                }
                                LiteralText {
                                    text: "启用定时摘要"
                                    color: root.ink
                                    font.pixelSize: 12
                                    Layout.alignment: Qt.AlignVCenter
                                }
                            }
                            LiteralText {
                                objectName: "notificationDigestNotice"
                                Layout.fillWidth: true
                                text: softwareModel.notificationDigestSettings.notice
                                    || "可选日报/周报，默认关闭；不改变后台检查 C2、自动更新或系统配置。"
                                color: root.mutedInk
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                LiteralText {
                                    text: "周期"
                                    color: root.ink
                                    font.pixelSize: 12
                                }
                                ComboBox {
                                    id: periodCombo
                                    objectName: "notificationDigestPeriodCombo"
                                    Accessible.name: "摘要周期"
                                    Layout.preferredWidth: 110
                                    model: ["每日", "每周"]
                                    currentIndex: softwareModel.notificationDigestSettings.period === "weekly" ? 1 : 0
                                    enabled: softwareModel.notificationDigestSettings.storageReady === true
                                        && softwareModel.notificationDigestSettings.invalid !== true
                                    onActivated: function(index) {
                                        currentIndex = index
                                        notificationDigestSettingsCard.commitSchedule()
                                    }
                                }
                                RowLayout {
                                    visible: softwareModel.notificationDigestSettings.period === "weekly"
                                    spacing: 6
                                    LiteralText {
                                        text: "星期"
                                        color: root.ink
                                        font.pixelSize: 12
                                    }
                                    ComboBox {
                                        id: weekdayCombo
                                        objectName: "notificationDigestWeekdayCombo"
                                        Accessible.name: "每周摘要星期"
                                        Layout.preferredWidth: 96
                                        model: root.notificationDigestWeekdayOptions
                                        currentIndex: {
                                            var index = Number(softwareModel.notificationDigestSettings.weekdayIndex)
                                            return index >= 0 && index < 7 ? index : 0
                                        }
                                        enabled: softwareModel.notificationDigestSettings.storageReady === true
                                            && softwareModel.notificationDigestSettings.invalid !== true
                                        onActivated: function(index) {
                                            currentIndex = index
                                            notificationDigestSettingsCard.commitSchedule()
                                        }
                                    }
                                }
                                LiteralText {
                                    text: "时间"
                                    color: root.ink
                                    font.pixelSize: 12
                                }
                                ComboBox {
                                    id: hourCombo
                                    objectName: "notificationDigestHourCombo"
                                    Accessible.name: "摘要小时"
                                    Layout.preferredWidth: 74
                                    model: root.notificationDigestHourOptions
                                    currentIndex: Math.max(0, Math.min(23,
                                        Number(softwareModel.notificationDigestSettings.hour || 0)))
                                    enabled: softwareModel.notificationDigestSettings.storageReady === true
                                        && softwareModel.notificationDigestSettings.invalid !== true
                                    onActivated: function(index) {
                                        currentIndex = index
                                        notificationDigestSettingsCard.commitSchedule()
                                    }
                                }
                                LiteralText {
                                    text: ":"
                                    color: root.ink
                                    font.pixelSize: 12
                                }
                                ComboBox {
                                    id: minuteCombo
                                    objectName: "notificationDigestMinuteCombo"
                                    Accessible.name: "摘要分钟"
                                    Layout.preferredWidth: 74
                                    model: root.notificationDigestMinuteOptions
                                    currentIndex: Math.max(0, Math.min(59,
                                        Number(softwareModel.notificationDigestSettings.minute || 0)))
                                    enabled: softwareModel.notificationDigestSettings.storageReady === true
                                        && softwareModel.notificationDigestSettings.invalid !== true
                                    onActivated: function(index) {
                                        currentIndex = index
                                        notificationDigestSettingsCard.commitSchedule()
                                    }
                                }
                                Item { Layout.fillWidth: true }
                                MotionButton {
                                    objectName: "notificationDigestSaveScheduleButton"
                                    text: "保存摘要计划"
                                    enabled: softwareModel.notificationDigestSettings.storageReady === true
                                        && softwareModel.notificationDigestSettings.invalid !== true
                                    onClicked: notificationDigestSettingsCard.commitSchedule()
                                }
                            }
                            LiteralText {
                                objectName: "notificationDigestScheduleSummary"
                                Layout.fillWidth: true
                                text: "计划：" + (softwareModel.notificationDigestSettings.scheduleLabel || "—")
                                    + " · 上次生成：" + (softwareModel.notificationDigestSettings.lastGeneratedLabel || "尚未生成")
                                    + " · 本地时区：" + (softwareModel.notificationDigestSettings.localTimeZoneId || "系统时区")
                                color: root.ink
                                font.pixelSize: 12
                                wrapMode: Text.WordWrap
                            }
                            LiteralText {
                                objectName: "notificationDigestStatus"
                                Layout.fillWidth: true
                                text: softwareModel.notificationDigestStatus || "更新摘要状态未知"
                                color: text.indexOf("失败") >= 0 || text.indexOf("不可用") >= 0
                                    || text.indexOf("损坏") >= 0 ? "#9a6315" : root.mutedInk
                                wrapMode: Text.WordWrap
                            }
                            Rectangle {
                                Layout.fillWidth: true
                                implicitHeight: notificationDigestPreviewColumn.implicitHeight + 20
                                radius: 10
                                color: (root.darkMode ? root.nightSurface : "#f1f4fb")
                                border.color: root.line

                                ColumnLayout {
                                    id: notificationDigestPreviewColumn
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 6
                                    LiteralText {
                                        text: "只读摘要预览"
                                        color: root.ink
                                        font.pixelSize: 14
                                        font.bold: true
                                    }
                                    GridLayout {
                                        objectName: "notificationDigestPreviewGrid"
                                        Layout.fillWidth: true
                                        columns: 3
                                        columnSpacing: 14
                                        rowSpacing: 4
                                        LiteralText {
                                            objectName: "notificationDigestPendingCount"
                                            text: "待处理更新实例：" + Number(softwareModel.notificationDigestPreview.pendingUpdateInstances || 0) + " 个"
                                            color: root.ink
                                            font.pixelSize: 11
                                        }
                                        LiteralText {
                                            objectName: "notificationDigestTransactionCount"
                                            text: "完整系统升级事务：" + Number(softwareModel.notificationDigestPreview.systemUpdateTransactions || 0) + " 个"
                                            color: root.ink
                                            font.pixelSize: 11
                                        }
                                        LiteralText {
                                            objectName: "notificationDigestFailureCount"
                                            text: "操作失败：" + Number(softwareModel.notificationDigestPreview.operationFailures || 0) + " 项"
                                            color: root.ink
                                            font.pixelSize: 11
                                        }
                                        LiteralText {
                                            objectName: "notificationDigestSourceIssueCount"
                                            text: "来源异常：" + Number(softwareModel.notificationDigestPreview.sourceIssues || 0) + " 项"
                                            color: root.ink
                                            font.pixelSize: 11
                                        }
                                        LiteralText {
                                            objectName: "notificationDigestUnreadCount"
                                            text: "未读通知：" + Number(softwareModel.notificationDigestPreview.unreadEvents || 0) + " 条"
                                            color: root.ink
                                            font.pixelSize: 11
                                        }
                                        LiteralText {
                                            objectName: "notificationDigestWindowEventCount"
                                            text: "窗口内事件：" + Number(softwareModel.notificationDigestPreview.eventsInWindow || 0) + " 条"
                                            color: root.ink
                                            font.pixelSize: 11
                                        }
                                    }
                                    LiteralText {
                                        objectName: "notificationDigestPreviewTitle"
                                        Layout.fillWidth: true
                                        text: softwareModel.notificationDigestPreview.title || "暂无摘要"
                                        color: root.ink
                                        font.pixelSize: 12
                                        font.bold: true
                                        wrapMode: Text.WordWrap
                                    }
                                    LiteralText {
                                        objectName: "notificationDigestPreviewBody"
                                        Layout.fillWidth: true
                                        text: softwareModel.notificationDigestPreview.body || ""
                                        color: root.mutedInk
                                        font.pixelSize: 11
                                        wrapMode: Text.WordWrap
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                MotionButton {
                                    objectName: "notificationDigestGenerateNowButton"
                                    text: "立即生成并记录摘要"
                                    enabled: softwareModel.notificationDigestSettings.storageReady === true
                                        && softwareModel.notificationDigestSettings.invalid !== true
                                    onClicked: softwareModel.generateNotificationDigestNow()
                                }
                                MotionButton {
                                    objectName: "notificationDigestCopyButton"
                                    text: "复制摘要文本"
                                    onClicked: {
                                        var result = softwareModel.copyNotificationDigestPreview()
                                        notificationDigestSettingsCard.copyMessage =
                                            result && result.message ? result.message : ""
                                    }
                                }
                                Item { Layout.fillWidth: true }
                                LiteralText {
                                    objectName: "notificationDigestDeliveryState"
                                    text: "最近投递：" + (softwareModel.notificationDigestDeliveryState || "not_attempted")
                                    color: root.mutedInk
                                    font.pixelSize: 11
                                }
                            }
                            LiteralText {
                                objectName: "notificationDigestCopyStatus"
                                Layout.fillWidth: true
                                visible: notificationDigestSettingsCard.copyMessage.length > 0
                                text: notificationDigestSettingsCard.copyMessage
                                color: root.mutedInk
                                font.pixelSize: 11
                                wrapMode: Text.WordWrap
                            }
                        }
                    }

                    }
                    MotionSurface {
                        visible: updateCheckPolicyPage.availableWidth >= 1100
                        Layout.preferredWidth: Math.min(372, updateCheckPolicyPage.availableWidth * 0.28)
                        Layout.preferredHeight: previewContents.implicitHeight + 40
                        Layout.alignment: Qt.AlignTop
                        radius: 20
                        surfaceColor: (root.darkMode ? root.nightSurface : "#eaf8faff")
                        ColumnLayout {
                            id: previewContents
                            anchors.fill: parent
                            anchors.margins: 20
                            spacing: 14
                            LiteralText { text: "视觉预览"; color: root.ink; font.bold: true; font.pixelSize: 18 }
                            Item {
                                Layout.fillWidth: true
                                Layout.preferredHeight: width * 0.6
                                clip: true
                                Image {
                                    anchors.fill: parent
                                    source: visible ? workbenchSceneArt.source : ""
                                    sourceSize.width: 680
                                    asynchronous: true; fillMode: Image.PreserveAspectCrop
                                }
                                Image {
                                    anchors.centerIn: parent
                                    height: parent.height - 4; width: height
                                    source: visible ? Qt.resolvedUrl("assets/magic-cube-v3-reference-glow.png") : ""
                                    fillMode: Image.PreserveAspectFit
                                    SequentialAnimation on scale {
                                        running: !root.lowEffects && updateCheckPolicyPage.visible && updateCheckPolicyPage.availableWidth >= 1100 && root.sceneRunning && !root.reducedMotion
                                        loops: Animation.Infinite
                                        NumberAnimation { to: 1.05; duration: 1700; easing.type: Easing.InOutSine }
                                        NumberAnimation { to: 1; duration: 1700; easing.type: Easing.InOutSine }
                                    }
                                }
                            }
                            LiteralText {
                                text: (root.lowEffects ? "低特效" : "玻璃") + "   ·   " + (root.reducedMotion ? "减少动态" : "标准动效") + "   ·   " + (appearance.denseRows ? "紧凑清单" : "标准清单")
                                color: root.indigo; font.bold: true
                            }
                            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: root.line }
                            LiteralText { text: "常用快捷键"; color: root.ink; font.bold: true; font.pixelSize: 17 }
                            Repeater {
                                model: [["工作台、清单与命令搜索","Ctrl + F"],["移至下一控件","Tab"],["返回上一控件","Shift + Tab"],["关闭当前弹窗","Esc"],["按导航顺序切换页面","Ctrl + 1–8"]]
                                delegate: RowLayout {
                                    required property var modelData
                                    Layout.fillWidth: true
                                    LiteralText { Layout.fillWidth: true; text: modelData[0]; color: root.mutedInk; font.pixelSize: 12 }
                                    LiteralText { text: modelData[1]; color: root.indigo; font.bold: true }
                                }
                            }
                        }
                    }
                }
            }
                }
            }
            }

            Item {
                id: evidencePageHost
                objectName: "evidencePageHost"
                readonly property bool pageVisible: root.currentPageId === "insights"
                    || root.currentPageId === "recovery"
                visible: true
                function applyImmediateSize() {
                    width = Math.max(0, routedPage.width - routedPage.gutter * 2)
                    height = Math.max(390, root.height - 190)
                }
                Layout.fillWidth: true
                Layout.fillHeight: evidencePageHost.pageVisible
                Layout.preferredHeight: evidencePageHost.pageVisible ? Math.max(390, root.height - 190) : 0
                Layout.minimumHeight: evidencePageHost.pageVisible ? 390 : 0
                Layout.maximumHeight: evidencePageHost.pageVisible ? 1000000 : 0
                Layout.alignment: Qt.AlignTop

            Loader {
                id: evidencePageLoader
                objectName: "evidencePageLoader"
                anchors.fill: parent
                readonly property bool pageVisible: evidencePageHost.pageVisible
                active: false
                visible: pageVisible
                Component.onCompleted: if (pageVisible) {
                    evidencePageHost.applyImmediateSize()
                    active = true
                }
                Connections {
                    target: root
                    function onCurrentPageIdChanged() {
                        if (root.currentPageId === "insights" || root.currentPageId === "recovery") {
                            evidencePageHost.applyImmediateSize()
                            evidencePageLoader.active = true
                        }
                    }
                }
                sourceComponent: Component {
                    Rectangle {
                        id: evidencePage
                        objectName: "unavailablePageState"
                        anchors.fill: parent
                        visible: evidencePageLoader.pageVisible
                        radius: 22
                readonly property bool insights: root.currentPageId === "insights"
                property var resourceReading: ({})
                property var memorySamples: []
                function usage(value) {
                    return typeof value === "number" ? Math.round(value) + "%" : "未读到数据"
                }
                function gib(value, unit) {
                    return typeof value === "number" ? (value / unit).toFixed(2) + " GiB" : "未采集"
                }
                function resetSamples() {
                    resourceReading = ({})
                    memorySamples = []
                }
                onVisibleChanged: if (!visible) resetSamples()
                onInsightsChanged: if (!insights) resetSamples()
                Timer {
                    interval: 8000
                    repeat: true
                    triggeredOnStart: true
                    running: evidencePage.visible && evidencePage.insights && root.visible
                        && root.visibility !== Window.Minimized && !root.visualReferenceMode
                        && typeof softwareModel.sampleLocalResources === "function"
                    onRunningChanged: if (!running) evidencePage.resetSamples()
                    onTriggered: {
                        const reading = softwareModel.sampleLocalResources()
                        evidencePage.resourceReading = reading
                        if (typeof reading.memoryPercent === "number")
                            evidencePage.memorySamples = evidencePage.memorySamples.slice(-11).concat([reading.memoryPercent])
                        else evidencePage.memorySamples = []
                    }
                }
                color: "transparent"
                border.width: 0
                readonly property var rankedAdapters: {
                    if (!insights || !visible) return []
                    return root.adapterSummaries.filter(a => a.registered && a.instanceCount > 0)
                        .sort((a,b) => b.instanceCount - a.instanceCount)
                }
                readonly property int sampleTotal: rankedAdapters.reduce((sum, a) => sum + a.instanceCount, 0)
                readonly property var history: visible && !insights ? softwareModel.pacmanUpdateHistory.slice(0, 5) : []
                ColumnLayout {
                    anchors.fill: parent
                    spacing: routedPage.shortPage ? 9 : 18
                    MotionSurface {
                        visible: evidencePage.insights
                        Layout.fillWidth: true
                        Layout.preferredHeight: routedPage.shortPage ? 60 : 90
                        surfaceColor: (root.darkMode ? root.nightSurface : "#e5ffffff")
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: 10
                            Repeater {
                                model: evidencePage.visible && evidencePage.insights ? [
                                    ["本机清单", root.inventoryRecordCountText()],
                                    ["管理器实例", evidencePage.sampleTotal ? Number(evidencePage.sampleTotal).toLocaleString(Qt.locale("en_US"), "f", 0) : "未取得"],
                                    ["候选", !softwareModel.scanRunning && root.unresolvedChecks > 0
                                        && !root.observedCandidates ? "待核实" : root.overviewCandidateMetricText()],
                                    ["已登记适配器", root.registeredSourceAdapterCountText()],
                                    ["来源诊断", softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount]
                                ] : []
                                delegate: Item {
                                    required property int index
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.preferredWidth: 1
                                    Layout.fillHeight: true
                                    Rectangle {
                                        visible: index > 0
                                        x: 0
                                        width: 1
                                        height: parent.height * 0.75
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: root.line
                                    }
                                    LiteralText {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        y: (parent.height - height) / 2 - (routedPage.shortPage ? 11 : 15)
                                        text: modelData[0]; color: root.mutedInk; font.pixelSize: 12
                                    }
                                    LiteralText {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        y: (parent.height - height) / 2 + 8
                                        text: String(modelData[1]); font.bold: true
                                        color: index === 4 && Number(modelData[1]) > 0 ? "#ab5512" : root.ink
                                        font.pixelSize: routedPage.shortPage ? 18 : 24
                                    }
                                }
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 14
                        MotionSurface {
                            Layout.fillHeight: true
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            Layout.minimumWidth: 0
                            surfaceColor: (root.darkMode ? root.nightSurface : "#e6faffff")
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: routedPage.shortPage ? 15 : 24
                                spacing: 10
                                LiteralText {
                                    text: evidencePage.insights ? "软件管理器分布" : "恢复概览"
                                    color: root.ink; font.bold: true; font.pixelSize: 20
                                }
                                LiteralText {
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: evidencePage.insights ? "仅统计已登记管理器的实例，不含独立桌面入口。选择一行查看来源。"
                                        : "当前仅提供只读诊断，不会自动回滚或修改系统。"
                                    color: root.mutedInk; font.pixelSize: 12
                                }
                                ListView {
                                    id: ecosystemBars
                                    objectName: "ecosystemBars"
                                    visible: evidencePage.insights
                                    Layout.fillHeight: true
                                    Layout.fillWidth: true
                                    reuseItems: true
                                    clip: true
                                    model: evidencePage.rankedAdapters
                                    ScrollBar.vertical: ScrollBar {}
                                    LiteralText {
                                        visible: ecosystemBars.count === 0
                                        text: softwareModel.scanRunning ? "正在读取安装清单" : "尚无可统计的实例"
                                        color: root.mutedInk
                                    }
                                    delegate: Item {
                                        id: barRow
                                        objectName: "ecosystemShare_" + modelData.manager
                                        required property var modelData
                                        width: ecosystemBars.width - 12
                                        height: Math.min(72, Math.max(44, ecosystemBars.height / Math.max(1, ecosystemBars.count)))
                                        readonly property real share: modelData.instanceCount / Math.max(1, evidencePage.sampleTotal)
                                        activeFocusOnTab: true
                                        Accessible.role: Accessible.Button
                                        Accessible.name: modelData.manager + "，" + modelData.instanceCount + " 个实例，查看来源证据"
                                        function inspectAdapter() {
                                            root.selectedSourceAdapterId = modelData.manager
                                            root.selectedSourceEvidenceId = ""
                                            root.openSummaryDestination(0)
                                            root.adapterSearchClearRevision += 1
                                        }
                                        Keys.onReturnPressed: inspectAdapter()
                                        Keys.onSpacePressed: inspectAdapter()
                                        TapHandler { onTapped: barRow.inspectAdapter() }
                                        HoverHandler { id: barHover; cursorShape: Qt.PointingHandCursor }
                                        Rectangle {
                                            z: 0
                                            x: -4; y: 4
                                            width: parent.width + 8; height: parent.height - 8
                                            radius: 12
                                            color: barHover.hovered || parent.activeFocus ? (root.darkMode ? root.nightInset : "#dee8ff") : "transparent"
                                            border.color: parent.activeFocus ? root.indigo : "transparent"
                                            Behavior on color { ColorAnimation { duration: root.sceneRunning ? 130 : 0 } }
                                        }
                                        RowLayout {
                                            anchors.fill: parent
                                            spacing: 10
                                            ManagerIdentityBadge {
                                                managerId: modelData.manager || ""
                                                markSize: 30
                                            }
                                            LiteralText {
                                                text: modelData.manager
                                                Layout.preferredWidth: ecosystemBars.width < 440 ? 58 : 86
                                                elide: Text.ElideRight
                                                color: root.ink; font.bold: true
                                            }
                                            Rectangle {
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: routedPage.shortPage ? 13 : 22
                                                radius: 6; color: (root.darkMode ? root.nightInset : "#dfe6ff")
                                                Rectangle {
                                                    width: parent.width * modelData.instanceCount / Math.max(1, evidencePage.sampleTotal)
                                                    height: parent.height
                                                    radius: parent.radius
                                                    gradient: Gradient {
                                                        orientation: Gradient.Horizontal
                                                        GradientStop { position: 0; color: root.indigo }
                                                        GradientStop { position: 1; color: "#549bff" }
                                                    }
                                                    Behavior on width {
                                                        enabled: ecosystemBars.visible && root.sceneRunning
                                                        NumberAnimation { duration: 250; easing.type: Easing.OutCubic }
                                                    }
                                                }
                                            }
                                            LiteralText {
                                                Layout.preferredWidth: ecosystemBars.width < 440 ? 100 : 126
                                                text: Number(modelData.instanceCount).toLocaleString(Qt.locale("en_US"), "f", 0)
                                                    + "  (" + (barRow.share * 100).toFixed(1) + "%)"
                                                font.pixelSize: ecosystemBars.width < 440 ? 11 : 14
                                                color: root.ink; font.bold: true
                                                horizontalAlignment: Text.AlignRight
                                            }
                                        }
                                    }
                                }
                                PageStateIllustration {
                                    visible: !evidencePage.insights
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.maximumHeight: evidencePage.history.length ? 132 : 260
                                    variant: "recovery"
                                }
                                LiteralText {
                                    visible: !evidencePage.insights
                                    Layout.fillWidth: true
                                    wrapMode: Text.Wrap
                                    text: evidencePage.history.length ? "近期任务记录  ·  当前筛选下最近 5 条"
                                        : "当前筛选下暂无事务记录。可在任务历史中调整筛选条件，查看本地留存的记录。"
                                    color: root.mutedInk
                                }
                                ListView {
                                    visible: !evidencePage.insights && count > 0
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    Layout.minimumHeight: 50
                                    clip: true
                                    spacing: 5
                                    model: evidencePage.history
                                    delegate: MotionButton {
                                        required property var modelData
                                        width: ListView.view.width - 8
                                        height: 42
                                        text: [modelData.createdAtUtc, modelData.displayState, modelData.displaySummary].filter(Boolean).join("   ·   ")
                                        onClicked: pacmanHistoryDialog.open()
                                    }
                                }
                            }
                        }
                        MotionSurface {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 1
                            surfaceColor: (root.darkMode ? root.nightSurface : "#e8f9faff")
                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: routedPage.shortPage ? 15 : 24
                                spacing: 10
                                LiteralText {
                                    text: evidencePage.insights ? "内存使用   " + evidencePage.usage(evidencePage.resourceReading.memoryPercent)
                                         : "故障与恢复证据"
                                    font.pixelSize: 20; font.bold: true; color: root.ink
                                }
                                LiteralText {
                                    objectName: "memoryCapacity"
                                    visible: evidencePage.insights && !routedPage.shortPage
                                    color: root.ink; font.bold: true; font.pixelSize: 15
                                    text: "已用  " + evidencePage.gib(evidencePage.resourceReading.memoryUsedKiB, 1048576)
                                        + "    /    " + evidencePage.gib(evidencePage.resourceReading.memoryTotalKiB, 1048576)
                                }
                                Canvas {
                                    id: memoryPlot
                                    objectName: "memoryPlot"
                                    visible: evidencePage.insights
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    property var values: evidencePage.memorySamples
                                    onValuesChanged: requestPaint()
                                    onWidthChanged: requestPaint()
                                    onHeightChanged: requestPaint()
                                    LiteralText {
                                        anchors.centerIn: parent
                                        visible: memoryPlot.values.length < 2
                                        color: root.mutedInk
                                        text: memoryPlot.values.length ? "已采集首个样本，等待下一次采样" : "未取得内存数据"
                                        font.pixelSize: 12
                                    }
                                    onPaint: {
                                        const ctx = getContext("2d")
                                        ctx.reset()
                                        ctx.strokeStyle = "#dce2f8"
                                        for (let i = 0; i <= 4; ++i) {
                                            ctx.beginPath()
                                            ctx.moveTo(0, 5+(height-10)*i/4)
                                            ctx.lineTo(width, 5+(height-10)*i/4)
                                            ctx.stroke()
                                        }
                                        if (!values.length) return
                                        ctx.lineWidth = 2
                                        ctx.strokeStyle = "#6956f4"
                                        ctx.beginPath()
                                        for (let k = 0; k < values.length; ++k) {
                                            const x = 5+(width-10)*k/Math.max(1, values.length-1)
                                            const y = 5+(height-10)*(1-values[k]/100)
                                            if (!k) ctx.moveTo(x,y)
                                            else ctx.lineTo(x,y)
                                        }
                                        ctx.stroke()
                                        ctx.beginPath()
                                        ctx.arc(values.length > 1 ? width-5 : 5,
                                            5+(height-10)*(1-values[values.length-1]/100),4,0,2*Math.PI)
                                        ctx.fillStyle = "#694afa"; ctx.fill()
                                    }
                                }
                                LiteralText {
                                    visible: evidencePage.insights
                                    color: root.mutedInk; font.pixelSize: 12
                                    text: "本页最近 " + evidencePage.memorySamples.length + " 个样本   ·   每 8 秒   ·   0–100%"
                                }
                                ScrollView {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: !evidencePage.insights
                                    Layout.preferredHeight: evidencePage.insights ? 118 : 290
                                    contentWidth: availableWidth
                                    clip: true
                                    Column {
                                        width: parent.width
                                        spacing: 8
                                        Repeater {
                                            model: evidencePage.insights ? [
                                                ["根文件系统可用", (evidencePage.resourceReading.storageTotalBytes
                                                ? evidencePage.gib(evidencePage.resourceReading.storageAvailableBytes, 1073741824)
                                                + " / " + evidencePage.gib(evidencePage.resourceReading.storageTotalBytes, 1073741824) + "  ·  " : "")
                                                + evidencePage.usage(evidencePage.resourceReading.storageAvailablePercent)],
                                                ["来源诊断", "错误 " + softwareModel.sourceErrorCount + " 项   ·   不可用 " + softwareModel.sourceUnavailableCount + " 项"]
                                            ] : []
                                            delegate: Rectangle {
                                                required property var modelData
                                                width: parent.width
                                                height: Math.max(50, evidenceLine.implicitHeight + 22)
                                            Rectangle {
                                                visible: modelData[0] === "根文件系统可用" && evidencePage.resourceReading.storageTotalBytes > 0
                                                anchors.left: parent.left; anchors.leftMargin: 12
                                                anchors.bottom: parent.bottom; anchors.bottomMargin: 5
                                                width: parent.width - 24; height: 4; radius: 2; color: (root.darkMode ? root.nightInset : "#dce2fa")
                                                Rectangle {
                                                    width: parent.width * (evidencePage.resourceReading.storageAvailablePercent || 0) / 100
                                                    height: 4; radius: 2; color: "#487fec"
                                                }
                                            }
                                                radius: 12; color: (root.darkMode ? root.nightSurface : "#bdffffff"); border.color: root.line
                                                RowLayout {
                                                    id: evidenceLine
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    LiteralText { text: modelData[0]; font.bold: true; color: root.ink }
                                                    LiteralText {
                                                        Layout.fillWidth: true
                                                        text: modelData[1]; color: root.mutedInk
                                                        wrapMode: Text.Wrap; horizontalAlignment: Text.AlignRight
                                                    }
                                                }
                                            }
                                        }
                                        Column {
                                            visible: !evidencePage.insights
                                            width: parent.width
                                            spacing: 8
                                            Rectangle {
                                                objectName: "recoverySubjectSelectorCard"
                                                visible: root.recoverySubjects.length > 1
                                                width: parent.width
                                                height: visible ? recoverySubjectColumn.implicitHeight + 22 : 0
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: recoverySubjectColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 6
                                                    LiteralText {
                                                        text: "只读诊断对象（" + root.recoverySubjects.length + " 项）"
                                                        color: root.ink; font.bold: true; font.pixelSize: 12
                                                    }
                                                    Flow {
                                                        id: recoverySubjectFlow
                                                        Layout.fillWidth: true
                                                        spacing: 6
                                                        Repeater {
                                                            model: root.recoverySubjects
                                                            delegate: MotionButton {
                                                                required property var modelData
                                                                required property int index
                                                                objectName: "recoverySubjectButton_" + index
                                                                height: 30
                                                                text: modelData.kindLabel + " · " + (modelData.title || modelData.target || modelData.subjectId)
                                                                highlighted: root.recoveryReport.subjectId === modelData.subjectId
                                                                onClicked: root.selectRecoverySubject(modelData.subjectId)
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                objectName: "recoveryDiagnosisSummary"
                                                width: parent.width
                                                height: recoverySummaryColumn.implicitHeight + 22
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: recoverySummaryColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 4
                                                    LiteralText {
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.Wrap
                                                        text: "故障诊断 · " + (root.recoveryReport.kindLabel || "故障类型待核实")
                                                        color: root.ink; font.bold: true
                                                    }
                                                    LiteralText {
                                                        objectName: "recoveryDiagnosisIdentity"
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.Wrap
                                                        color: root.mutedInk; font.pixelSize: 12
                                                        text: [
                                                            root.recoveryReport.taskId ? "任务 ID：" + root.recoveryReport.taskId : "",
                                                            root.recoveryReport.sourceLabel || root.recoveryReport.manager || "",
                                                            root.recoveryReport.target ? "目标：" + root.recoveryReport.target : "",
                                                            root.recoveryReport.updatedAtUtc || root.recoveryReport.createdAtUtc || ""
                                                        ].filter(Boolean).join(" · ") || "当前没有待核实的故障记录"
                                                    }
                                                    LiteralText {
                                                        objectName: "recoveryDiagnosisNotice"
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.Wrap
                                                        color: "#a56b12"; font.pixelSize: 12
                                                        text: root.recoveryReport.notice || "只读诊断：不会自动回滚、不会重放写入、不会清除包锁或强杀进程。"
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                objectName: "recoveryKnownFactsBlock"
                                                width: parent.width
                                                height: knownFactsColumn.implicitHeight + 22
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: knownFactsColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 4
                                                    LiteralText { text: "已知事实"; color: root.ink; font.bold: true }
                                                    Repeater {
                                                        model: root.recoveryReport.knownFacts || []
                                                        delegate: LiteralText {
                                                            required property var modelData
                                                            required property int index
                                                            objectName: "recoveryKnownFact_" + index
                                                            Layout.fillWidth: true
                                                            wrapMode: Text.Wrap
                                                            color: root.mutedInk; font.pixelSize: 12
                                                            text: "· " + modelData
                                                        }
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                objectName: "recoveryUncertaintiesBlock"
                                                width: parent.width
                                                height: uncertaintiesColumn.implicitHeight + 22
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: uncertaintiesColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 4
                                                    LiteralText { text: "尚不确定"; color: root.ink; font.bold: true }
                                                    Repeater {
                                                        model: root.recoveryReport.uncertainties || []
                                                        delegate: LiteralText {
                                                            required property var modelData
                                                            required property int index
                                                            objectName: "recoveryUncertainty_" + index
                                                            Layout.fillWidth: true
                                                            wrapMode: Text.Wrap
                                                            color: root.mutedInk; font.pixelSize: 12
                                                            text: "· " + modelData
                                                        }
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                objectName: "recoveryActionsBlock"
                                                width: parent.width
                                                height: recoveryActionsColumn.implicitHeight + 22
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: recoveryActionsColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 6
                                                    LiteralText {
                                                        Layout.fillWidth: true
                                                        wrapMode: Text.Wrap
                                                        text: "可执行操作（只读诊断 / 人工指导）"
                                                        color: root.ink; font.bold: true
                                                    }
                                                    Repeater {
                                                        model: root.recoveryReport.actions || []
                                                        delegate: Rectangle {
                                                            required property var modelData
                                                            required property int index
                                                            objectName: "recoveryAction_" + index
                                                            Layout.fillWidth: true
                                                            height: recoveryActionColumn.implicitHeight + 18
                                                            radius: 9
                                                            color: root.darkMode ? root.nightInset : "#f4f7ff"
                                                            border.color: root.line
                                                            ColumnLayout {
                                                                id: recoveryActionColumn
                                                                anchors.fill: parent
                                                                anchors.margins: 9
                                                                spacing: 3
                                                                LiteralText {
                                                                    objectName: "recoveryActionTitle_" + index
                                                                    Layout.fillWidth: true; wrapMode: Text.Wrap
                                                                    text: modelData.title + "（仅人工指导 · 不可自动执行）"
                                                                    color: root.ink; font.bold: true
                                                                }
                                                                LiteralText { objectName: "recoveryActionFact_" + index; Layout.fillWidth: true; wrapMode: Text.Wrap; color: root.mutedInk; font.pixelSize: 12; text: "已确认事实：" + (modelData.confirmedFact || "") }
                                                                LiteralText { objectName: "recoveryActionBasis_" + index; Layout.fillWidth: true; wrapMode: Text.Wrap; color: root.mutedInk; font.pixelSize: 12; text: "诊断依据：" + (modelData.diagnosticBasis || "") }
                                                                LiteralText { objectName: "recoveryActionScope_" + index; Layout.fillWidth: true; wrapMode: Text.Wrap; color: root.mutedInk; font.pixelSize: 12; text: "影响范围：" + (modelData.impactScope || "") }
                                                                LiteralText { objectName: "recoveryActionRisk_" + index; Layout.fillWidth: true; wrapMode: Text.Wrap; color: root.mutedInk; font.pixelSize: 12; text: "风险等级：" + (modelData.riskLabel || "待核实") + " · 是否改变系统：" + (modelData.changesSystem ? "是（需另行批准）" : "否") + " · 是否需要管理员权限：" + (modelData.requiresAdmin ? "是（本应用不执行）" : "否") }
                                                                LiteralText { objectName: "recoveryActionGuidance_" + index; Layout.fillWidth: true; wrapMode: Text.Wrap; color: root.mutedInk; font.pixelSize: 12; text: "人工指导：" + (modelData.guidance || "") }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                objectName: "recoveryPotentialImpactsBlock"
                                                width: parent.width
                                                height: potentialImpactsColumn.implicitHeight + 22
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: potentialImpactsColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 4
                                                    LiteralText { text: "潜在影响"; color: root.ink; font.bold: true }
                                                    Repeater {
                                                        model: root.recoveryReport.potentialImpacts || []
                                                        delegate: LiteralText {
                                                            required property var modelData
                                                            required property int index
                                                            objectName: "recoveryImpact_" + index
                                                            Layout.fillWidth: true
                                                            wrapMode: Text.Wrap
                                                            color: root.mutedInk; font.pixelSize: 12
                                                            text: "· " + modelData
                                                        }
                                                    }
                                                }
                                            }
                                            Rectangle {
                                                objectName: "recoveryLogBlock"
                                                visible: (root.recoveryReport.logLines || []).length > 0
                                                width: parent.width
                                                height: visible ? recoveryLogColumn.implicitHeight + 22 : 0
                                                radius: 12
                                                color: (root.darkMode ? root.nightSurface : "#bdffffff")
                                                border.color: root.line
                                                ColumnLayout {
                                                    id: recoveryLogColumn
                                                    anchors.fill: parent
                                                    anchors.margins: 11
                                                    spacing: 4
                                                    LiteralText { text: "最近诊断输出（已脱敏）"; color: root.ink; font.bold: true }
                                                    Repeater {
                                                        model: root.recoveryReport.logLines || []
                                                        delegate: LiteralText {
                                                            required property var modelData
                                                            required property int index
                                                            objectName: "recoveryLogLine_" + index
                                                            Layout.fillWidth: true
                                                            wrapMode: Text.Wrap
                                                            color: root.mutedInk; font.pixelSize: 11
                                                            text: modelData
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                MotionButton {
                                    objectName: "evidenceAction"
                                    Layout.fillWidth: true
                                    text: evidencePage.insights ? "查看来源与适配器" : "查看任务历史和脱敏诊断"
                                    highlighted: true
                                    onClicked: {
                                        if (evidencePage.insights) root.openSummaryDestination(0)
                                        else pacmanHistoryDialog.open()
                                    }
                                }
                            }
                        }
                    }
                }
            }
                }
            }
            }

        }
    }

    Row {
        id: topBar
        x: root.navWidth + (root.compactWorkbench ? 12 : 16)
        y: root.compactWorkbench ? 5 : 7
        z: 7
        width: root.width - root.navWidth - (root.compactWorkbench ? 24 : 32)
        height: root.compactWorkbench ? 44 : 58
        spacing: root.compactWorkbench ? 8 : 12
        readonly property real searchWidth: root.compactWorkbench
            ? Math.min(496, Math.max(180, width - statsWidth - controlsWidth - spacing * 4))
            : Math.min(496, width * (root.width < 1100 ? 0.43 : 0.36))
        readonly property real statsWidth: Math.min(root.width < 1100 ? 220 : 478,
            width * (root.width < 1100 ? 0.31 : root.width < 1320 ? 0.42 : 0.35))
        readonly property real controlsWidth: root.width >= 1320 && root.height >= 800 ? 84 : 72

        Rectangle {
            id: searchShell
            objectName: "homeSearchShell"
            enabled: root.currentPageId === "workbench"
            width: parent.searchWidth
            height: root.compactWorkbench ? 36 : 44
            anchors.verticalCenter: parent.verticalCenter
            radius: 22
            gradient: Gradient {
                GradientStop { position: 0.0; color: (root.darkMode ? root.nightInset : "#efdfeaff") }
                GradientStop { position: 1.0; color: (root.darkMode ? root.nightInset : "#e8eaf3ff") }
            }
            property bool hovered: false
            border.color: searchField.activeFocus ? root.indigo
                : hovered ? "#95baf5" : "#a7c6f5"
            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 130 } }
            HoverHandler { onHoveredChanged: searchShell.hovered = hovered }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: parent.radius - 1
                color: "transparent"
                border.color: (root.darkMode ? root.nightSurface : "#66ffffff")
                Accessible.ignored: true
            }
            Row {
                anchors.fill: parent
                anchors.leftMargin: 20
                spacing: 10
                Canvas {
                    width: 20
                    height: 20
                    anchors.verticalCenter: parent.verticalCenter
                    onPaint: {
                        const ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        ctx.strokeStyle = "#536da5"
                        ctx.lineWidth = 2
                        ctx.beginPath()
                        ctx.arc(8, 8, 6, 0, Math.PI * 2)
                        ctx.moveTo(12.5, 12.5)
                        ctx.lineTo(19, 19)
                        ctx.stroke()
                    }
                }
                MotionTextField {
                    id: searchField
                    objectName: "homeSearchField"
                    property string searchDraft: ""
                    Component.onCompleted: searchDraft = softwareModel.searchText
                    // Reserve the larger glyph without moving Ctrl/clear.
                    width: Math.max(96, parent.width - 109)
                    anchors.verticalCenter: parent.verticalCenter
                    placeholderText: searchDraft.length === 0
                        ? "搜索软件、包名、命令、描述…" : ""
                    text: searchDraft
                    onTextEdited: { searchDraft = text; searchDebounce.restart() }
                    onAccepted: { searchDraft = text; root.commitWorkbenchSearch() }
                    color: root.ink
                    placeholderTextColor: root.mutedInk
                    leftPadding: 0
                    rightPadding: 0
                    background: Item {}
                    font.pixelSize: 13
                    selectByMouse: true
                    Accessible.name: "搜索软件名称、包名、命令名、来源、版本和安装路径"
                }
                Row {
                    objectName: "homeSearchActions"
                    spacing: 4
                    anchors.verticalCenter: parent.verticalCenter
                    Rectangle {
                        objectName: "homeSearchShortcut"
                        width: 29
                        height: 23
                        radius: 6
                        color: (root.darkMode ? root.nightSurface : "#f8f9fd")
                        border.color: (root.darkMode ? root.nightInset : "#cbd5ed")
                        anchors.verticalCenter: parent.verticalCenter
                        property bool hovered: false
                        HoverHandler { onHoveredChanged: parent.hovered = hovered }
                        LiteralText {
                            objectName: "homeSearchShortcutLabel"
                            anchors.centerIn: parent
                            width: parent.width - 4
                            text: "Ctrl+F"
                            color: root.mutedInk
                            font.pixelSize: 10
                            fontSizeMode: Text.HorizontalFit
                            minimumPixelSize: 8
                            horizontalAlignment: Text.AlignHCenter
                        }
                        ToolTip.visible: hovered && !root.visualReferenceMode
                        ToolTip.text: "按 Ctrl+F 聚焦搜索"
                    }
                    MotionToolButton {
                        id: clearSearchButton
                        objectName: "clearSearchButton"
                        width: 20
                        height: 23
                        text: "×"
                        visible: true
                        hoverEnabled: true
                        Accessible.name: "清除搜索"
                        onClicked: {
                            searchField.searchDraft = ""
                            root.commitWorkbenchSearch()
                        }
                        background: Rectangle {
                            radius: 8
                            color: parent.down ? (root.darkMode ? root.nightInset : "#e8eaff") : parent.hovered ? (root.darkMode ? root.nightSurface : "#f0efff") : (root.darkMode ? root.nightSurface : "#f8f9fd")
                            border.color: parent.activeFocus ? root.indigo : (root.darkMode ? root.nightInset : "#cbd5ed")
                        }
                        contentItem: LiteralText { text: parent.text; color: root.mutedInk; font.pixelSize: 18; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    }
                }
            }
        }

        Item {
            width: Math.max(0, parent.width - parent.searchWidth - parent.statsWidth - parent.controlsWidth - parent.spacing * 3)
            height: 1
        }

        Rectangle {
            objectName: "workbenchTopSummaryPanel"
            width: parent.statsWidth
            height: parent.height
            radius: 18
            gradient: Gradient {
                GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#f9faff") }
                GradientStop { position: 1.0; color: (root.darkMode ? root.nightSurface : "#edf1ff") }
            }
            border.color: (root.darkMode ? root.nightInset : "#c7d1f2")
            Row {
                anchors.fill: parent
                anchors.margins: 8
                spacing: 0
                Repeater {
                    model: root.visualReferenceMode
                           ? [
                               { title: "系统健康", value: "良好", color: "#159a73", glyph: "health" },
                               { title: "待更新", value: "12", color: "#e34d3d", glyph: "updates" },
                               { title: "风险项", value: "2", color: "#e34d3d", glyph: "risk" },
                               { title: "运行中", value: "3", color: "#2676c8", glyph: "activity" }
                           ]
                           : root.width < 1100
                           ? [
                               { title: "条目", value: softwareModel.displayTotal.toString(), color: "#4f46e5" },
                               { title: "检查", value: softwareModel.stressTest ? "压力" : "未检查", color: "#a56b12" }
                           ]
                           : [
                               { title: "来源错误", value: root.overviewSourceDiagnosticText(softwareModel.sourceErrorCount),
                                 color: !softwareModel.completedRunId.length || softwareModel.scanRunning
                                     ? root.mutedInk : softwareModel.sourceErrorCount > 0 ? "#e34d3d" : "#159a73",
                                 glyph: "risk" },
                               { title: "不可用源", value: root.overviewSourceDiagnosticText(softwareModel.sourceUnavailableCount),
                                 color: !softwareModel.completedRunId.length || softwareModel.scanRunning
                                     ? root.mutedInk : softwareModel.sourceUnavailableCount > 0 ? "#a56b12" : "#159a73",
                                 glyph: "sourceUnavailable" },
                               { title: "更新候选", value: root.overviewCandidateMetricText(),
                                 color: softwareModel.scanRunning ? "#2676c8"
                                     : softwareModel.completedRunId.length === 0
                                         || root.unresolvedChecks > 0
                                         ? "#a56b12"
                                         : root.observedCandidates > 0
                                             ? "#159a73" : root.mutedInk,
                                 glyph: "updates" },
                               { title: "本机扫描",
                                 value: root.overviewScanStateLabel(),
                                 color: softwareModel.scanRunning ? "#2676c8"
                                     : !softwareModel.completedRunId.length ? root.mutedInk
                                     : softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount > 0
                                         ? "#a56b12" : "#159a73",
                                 glyph: "running" }
                           ]
                    delegate: Item {
                        required property var modelData
                        required property int index
                        objectName: "topSummaryItem_" + index
                        visible: root.width >= 1100
                        width: parent.width / 4
                        height: parent.height
                        readonly property bool hasDestination: index < 3 && !root.visualReferenceMode
                        activeFocusOnTab: hasDestination
                        Accessible.role: hasDestination ? Accessible.Button : Accessible.StaticText
                        Accessible.name: modelData.title + "：" + modelData.value
                        Accessible.description: root.overviewSummaryDetail(index)
                            + (hasDestination ? "；按 Enter 或点击查看相关证据。" : "")

                        function activateDestination() {
                            if (hasDestination)
                                root.openSummaryDestination(index)
                        }

                        Keys.onReturnPressed: event => {
                            activateDestination()
                            event.accepted = hasDestination
                        }
                        Keys.onSpacePressed: event => {
                            activateDestination()
                            event.accepted = hasDestination
                        }

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 2
                            radius: 10
                            color: summaryStatusHover.hovered && parent.hasDestination
                                ? (root.darkMode ? root.nightInset : "#dce5ff") : "transparent"
                        }
                        SummaryStatusGlyph {
                            id: summaryGlyph
                            objectName: "topSummaryGlyph_" + index
                            glyphName: modelData.glyph || ""
                            tone: modelData.color
                            visible: !!modelData.glyph
                            x: visible ? 10 : 0
                            width: visible ? 24 : 0
                            height: 24
                            anchors.verticalCenter: parent.verticalCenter
                        }
                        Column {
                            objectName: "topSummaryContent_" + index
                            anchors.verticalCenter: parent.verticalCenter
                            x: summaryGlyph.width > 0 ? summaryGlyph.x + summaryGlyph.width + 6 : 0
                            width: parent.width - x - 4
                            LiteralText { objectName: "topSummaryTitle_" + index; text: modelData.title; color: root.mutedInk; font.pixelSize: 12; elide: Text.ElideRight; width: parent.width }
                            LiteralText { objectName: "topSummaryValue_" + index; text: modelData.value; color: modelData.color; font.pixelSize: 14; font.bold: true; elide: Text.ElideRight; width: parent.width }
                        }
                        ToolTip.visible: summaryStatusHover.hovered
                        ToolTip.text: root.overviewSummaryDetail(index)
                        ToolTip.delay: 350
                        HoverHandler {
                            id: summaryStatusHover
                            cursorShape: parent.hasDestination ? Qt.PointingHandCursor : Qt.ArrowCursor
                        }
                        TapHandler {
                            enabled: parent.hasDestination
                            onTapped: parent.activateDestination()
                        }
                        Rectangle { visible: index < 3; x: parent.width - 1; y: 6; width: 1; height: parent.height - 12; color: root.line }
                    }
                }
            }
            Item {
                objectName: "compactWorkbenchSummary"
                visible: root.width < 1100
                anchors.centerIn: parent
                width: parent.width - 16
                height: parent.height - 8

                LiteralText {
                    objectName: "compactWorkbenchSummaryReference"
                    visible: root.visualReferenceMode
                    anchors.fill: parent
                    text: "视觉预览 · 合成数据"
                    color: root.indigo
                    font.pixelSize: 11
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    Accessible.name: "视觉预览状态"
                    Accessible.description: "此处使用合成参考数据，不代表本机扫描结果。"
                }

                Column {
                    objectName: "compactWorkbenchSummaryDetails"
                    visible: !root.visualReferenceMode
                    anchors.centerIn: parent
                    width: parent.width
                    spacing: 2
                    Accessible.name: "本机来源与候选检查状态"
                    Accessible.description: root.compactOverviewSummaryDetails()
                    HoverHandler {
                        id: compactSummaryHover
                        cursorShape: Qt.ArrowCursor
                    }
                    ToolTip.visible: compactSummaryHover.hovered
                    ToolTip.text: root.compactOverviewSummaryDetails()
                    ToolTip.delay: 350

                    LiteralText {
                        objectName: "compactWorkbenchSourceSummary"
                        width: parent.width
                        text: "来源错误 " + root.overviewSourceDiagnosticText(softwareModel.sourceErrorCount)
                            + " · 不可用 " + root.overviewSourceDiagnosticText(softwareModel.sourceUnavailableCount)
                            + " · 未安装 " + root.overviewSourceDiagnosticText(softwareModel.sourceNotInstalledCount)
                        color: !softwareModel.completedRunId.length || softwareModel.scanRunning ? root.mutedInk
                            : softwareModel.sourceErrorCount > 0 ? "#c94b3d"
                            : softwareModel.sourceUnavailableCount > 0 ? "#a56b12" : root.mutedInk
                        font.pixelSize: root.width < 780 ? 9 : 10
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "compactWorkbenchCandidateSummary"
                        width: parent.width
                        text: "候选 " + root.overviewCandidateMetricText()
                            + " · 扫描 " + root.overviewScanStateLabel()
                        color: root.mutedInk
                        font.pixelSize: root.width < 780 ? 9 : 10
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                    }
                }
            }
        }

        Row {
            objectName: "workbenchTopActions"
            width: parent.controlsWidth
            height: parent.height
            spacing: root.width >= 1320 && root.height >= 800 ? 10 : 6
            MotionToolButton {
                objectName: "workbenchMoreActionsButton"
                width: 30; height: 36
                anchors.verticalCenter: parent.verticalCenter
                text: "›"
                Accessible.name: "工作台操作菜单"
                onClicked: workbenchHeaderMenu.open()
                background: Rectangle {
                    radius: width / 2
                    color: parent.down ? (root.darkMode ? root.nightInset : "#dbe6ff") : parent.hovered ? (root.darkMode ? root.nightSurface : "#edf2ff") : (root.darkMode ? root.nightSurface : "#f5f7ff")
                    border.color: parent.hovered ? "#aebcf0" : root.line
                }
                contentItem: LiteralText {
                    text: "›"
                    color: root.indigo
                    font.pixelSize: 24
                    font.bold: true
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
            MotionToolButton {
                id: workbenchHeaderActionButton
                objectName: "workbenchHeaderActionButton"
                readonly property bool showsNotifications: root.currentPageId === "workbench"
                width: root.width >= 1320 && root.height >= 800 ? 44 : 36
                height: showsNotifications ? width : 36
                padding: 0
                anchors.verticalCenter: parent.verticalCenter
                Accessible.name: showsNotifications ? "通知历史" : "返回工作台"
                Accessible.description: showsNotifications ? softwareModel.notificationHistoryStatus : "返回工作台"
                readonly property alias evidenceToolTip: workbenchNotificationsTip
                EvidenceToolTip {
                    id: workbenchNotificationsTip
                    visible: workbenchHeaderActionButton.hovered
                    text: workbenchHeaderActionButton.showsNotifications
                        ? "通知历史\n" + softwareModel.notificationHistoryStatus : "返回工作台"
                }
                onClicked: {
                    if (showsNotifications) {
                        notificationHistoryDialog.open()
                    } else {
                        root.currentPageId = "workbench"
                        root.currentPageTitle = "工作台"
                    }
                }
                background: Item {
                    Rectangle {
                        visible: workbenchHeaderActionButton.showsNotifications
                        anchors.centerIn: parent
                        width: parent.width + 8
                        height: width
                        radius: width / 2
                        color: "#a8dfff"
                        opacity: workbenchHeaderActionButton.hovered ? 0.28 : 0.15
                        antialiasing: true
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        antialiasing: true
                        gradient: Gradient {
                            GradientStop {
                                position: 0
                                color: !workbenchHeaderActionButton.showsNotifications ? "#6656ee"
                                    : workbenchHeaderActionButton.down ? "#3930ce" : "#5546ff"
                            }
                            GradientStop {
                                position: 1
                                color: !workbenchHeaderActionButton.showsNotifications ? "#8558ff"
                                    : workbenchHeaderActionButton.down ? "#4533db" : "#4030f6"
                            }
                        }
                        border.width: workbenchHeaderActionButton.activeFocus ? 2 : 1
                        border.color: workbenchHeaderActionButton.activeFocus ? "#6be9ff" : (root.darkMode ? root.nightInset : "#d0d8ff")
                    }
                }
                contentItem: Item {
                    NotificationBellGlyph {
                        objectName: "workbenchNotificationGlyph"
                        anchors.centerIn: parent
                        width: 24; height: 24
                        visible: workbenchHeaderActionButton.showsNotifications
                    }
                    Image {
                        anchors.centerIn: parent
                        width: 22; height: 22
                        visible: !workbenchHeaderActionButton.showsNotifications
                        source: Qt.resolvedUrl("assets/nav/nav_icon_workbench_active.svg")
                        fillMode: Image.PreserveAspectFit
                        sourceSize.width: 22
                        sourceSize.height: 22
                    }
                }
            }
        }
    }

    Menu {
        id: workbenchHeaderMenu
        objectName: "workbenchHeaderMenu"
        x: topBar.x + topBar.width - topBar.controlsWidth
        y: topBar.y + topBar.height
        MenuItem {
            objectName: "exportCompletedRunSnapshotButton"
            text: "导出当前完成运行快照"
            enabled: !root.visualReferenceMode && !root.stressEnabled
                     && !softwareModel.scanRunning
                     && softwareModel.completedRunId.length > 0
            Accessible.name: "导出当前完成运行的 CoverageSnapshot JSON"
            onTriggered: root.requestRunSnapshotExport()
        }
        MenuItem {
            objectName: "workbenchLayoutsButton"
            text: "工作台布局与模块编辑"
            onTriggered: workbenchLayoutsDialog.open()
        }
    }

    Rectangle {
        id: workbenchHeroSurface
        objectName: "workbenchHeroSurface"
        visible: !root.compactInventoryFirst
        x: root.navWidth + 18
        y: 68
        z: 3
        // Keep the title's readability veil away from the registered portrait.
        // Recalculate against the same art coordinates in compact layouts.
        width: Math.min(520, Math.max(0, heroineLayer.x
            + heroineLayer.width * 830 / 1671 - x - 16))
        height: root.height < 700 ? 150 : 170
        radius: 26
        border.color: "transparent"
        gradient: Gradient {
            GradientStop { position: 0.0; color: root.darkMode ? "#78172542" : "#3cffffff" }
            GradientStop { position: 0.52; color: "#22dce8ff" }
            GradientStop { position: 1.0; color: "#00ffffff" }
        }
    }
    LiteralText {
        x: root.navWidth + 30
        y: 71
        z: 4
        text: ""
        color: root.indigo
        font.pixelSize: 10
        font.weight: Font.DemiBold
        font.letterSpacing: 1.15
    }
    LiteralText {
        id: workbenchHeading
        objectName: "workbenchHeading"
        visible: !root.compactDetailCoversScene
        x: root.compactInventoryFirst ? compactWorkbenchBanner.x + 14 : root.navWidth + 30
        y: root.compactInventoryFirst ? compactWorkbenchBanner.y + 7 : root.shortViewport ? 66 : 72
        z: 4
        text: "版本中枢"
        style: root.darkMode ? Text.Raised : Text.Normal
        styleColor: "#192653"
        color: (root.darkMode ? root.ink : "#08154f")
        font.letterSpacing: root.compactSidebar ? 0 : 1.1
        font.pixelSize: root.compactInventoryFirst
            ? Math.min(36, Math.round(compactWorkbenchBanner.height * 0.166))
            : root.shortViewport ? 29 : root.height < 700 ? 31 : 45
        font.weight: Font.Bold
    }
    LiteralText {
        id: workbenchSubtitle
        objectName: "pageSubtitle"
        visible: !root.compactDetailCoversScene
        x: root.compactInventoryFirst ? workbenchHeading.x + 1 : root.navWidth + 32
        y: root.compactInventoryFirst ? workbenchHeading.y + workbenchHeading.height + 1
            : root.shortViewport ? 105 : root.height < 700 ? 121 : 133
        z: 4
        text: root.stressEnabled ? "显式压力测试 · 合成数据不代表已安装软件"
              : root.visualReferenceMode ? "连接 Linux 全生态 · 掌控每一个软件的版本轨迹"
              : "连接 Linux 全生态 · 掌控每一个软件的版本轨迹"
        width: root.compactInventoryFirst ? compactWorkbenchBanner.width * 0.57
            : Math.max(0, (root.detailPanelOpen && !root.detailPanelFullPage
                            ? detailPanel.x : root.width) - x - 16)
        color: root.ink
        font.pixelSize: root.compactInventoryFirst ? (compactWorkbenchBanner.height >= 190 ? 14 : 12)
            : root.shortViewport ? 14 : 17
        elide: Text.ElideRight
        Accessible.name: text
    }

    Item {
        id: workbenchOverviewMetrics
        objectName: "workbenchOverviewMetricsRow"
        visible: !root.compactDetailCoversScene
        x: root.compactInventoryFirst ? workbenchHeading.x : root.navWidth + 30
        y: root.compactInventoryFirst
            ? Math.round((workbenchSubtitle.y + workbenchSubtitle.height + compactSourcesButton.y - height) / 2)
            : root.shortViewport ? 132 : root.height < 700 ? 155 : 169
        z: 4
        readonly property bool referenceColumns: root.width >= 1320 && root.height >= 800
        readonly property int preferredColumnWidth: root.height < 700 ? 108 : 116
        readonly property real portraitClearance: workbenchHeroSurface.x + workbenchHeroSurface.width - x
        readonly property bool showAllMetrics: referenceColumns || (!root.compactInventoryFirst
            && root.width >= 1000 && 4 * preferredColumnWidth <= portraitClearance)
        readonly property real columnWidth: root.compactInventoryFirst ? 93 : showAllMetrics || root.visualReferenceMode
            ? preferredColumnWidth : Math.min(preferredColumnWidth, portraitClearance / 2)
        readonly property var inventoryMetric: ({
            value: root.inventoryRecordCountText(),
            label: root.stressEnabled ? "压力测试行" : "软件记录",
            description: root.stressEnabled ? "当前压力测试的合成记录数。"
                : "当前清单共有 " + softwareModel.recordCount
                    + " 条软件记录，包含安装实例及单列的桌面入口。"
        })
        readonly property var candidateMetric: ({
            value: root.overviewCandidateMetricText(), label: "更新候选",
            description: root.overviewSummaryDetail(2)
        })
        width: referenceColumns ? root.wideOverviewMetricWidths.reduce((sum, n) => sum + n, 0)
            : overviewMetrics.count * columnWidth
        height: root.compactInventoryFirst ? 46 : 54

        Rectangle {
            objectName: "workbenchCompactMetricsSurface"
            anchors.fill: parent
            visible: !root.compactInventoryFirst
                && !workbenchOverviewMetrics.referenceColumns && !root.visualReferenceMode
            radius: 12
            border.color: (root.darkMode ? root.nightInset : "#c7d4f2")
            gradient: Gradient {
                GradientStop { position: 0; color: (root.darkMode ? root.nightSurface : "#edf8fbff") }
                GradientStop { position: 1; color: (root.darkMode ? root.nightInset : "#e2e9efff") }
            }
        }

        Repeater {
            id: overviewMetrics
            model: root.visualReferenceMode || workbenchOverviewMetrics.showAllMetrics ? 4 : 2
            readonly property var entries: root.visualReferenceMode
                   ? [
                       { value: "1,248", label: "已收录软件" },
                       { value: "286", label: "可更新" },
                       { value: "12", label: "待处理任务" },
                       { value: "9", label: "来源适配器" }
                   ]
                   : [
                       workbenchOverviewMetrics.inventoryMetric, workbenchOverviewMetrics.candidateMetric,
                       { value: softwareModel.scanRunning ? "扫描中"
                             : softwareModel.completedRunId.length === 0 ? "未知"
                             : String(softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount),
                         label: "来源诊断",
                         description: softwareModel.scanRunning || softwareModel.completedRunId.length === 0
                             ? "当前扫描尚未提供完整的来源诊断摘要。"
                             : "来源错误 " + softwareModel.sourceErrorCount + " 项，可用性问题 "
                               + softwareModel.sourceUnavailableCount + " 项。此处合计诊断项。" },
                       { value: root.registeredSourceAdapterCountText(), label: "已接入适配器",
                         description: "Core 已登记的适配器数量，包含当前不可用的适配器。" }
                   ]
            delegate: Item {
                id: overviewMetric
                required property int index
                readonly property int statIndex: index
                readonly property var modelData: overviewMetrics.entries[statIndex]
                readonly property bool pulseAnimationRunning: overviewPulse.running
                objectName: "workbenchOverviewMetric_" + statIndex
                x: workbenchOverviewMetrics.referenceColumns
                   ? root.wideOverviewMetricOffsets[statIndex]
                   : statIndex * workbenchOverviewMetrics.columnWidth
                width: workbenchOverviewMetrics.referenceColumns
                       ? root.wideOverviewMetricWidths[statIndex]
                       : workbenchOverviewMetrics.columnWidth
                height: workbenchOverviewMetrics.height
                Rectangle {
                    objectName: "workbenchOverviewSeparator_" + statIndex
                    visible: statIndex > 0
                    x: 0
                    y: 7
                    width: 1
                    height: parent.height - 14
                    color: "#bdc9eb"
                }
                Column {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.leftMargin: workbenchOverviewMetrics.referenceColumns
                                       ? statIndex === 0 ? 4 : statIndex === 3 ? 24 : 23
                                       : root.compactInventoryFirst ? 5 : 13
                    anchors.rightMargin: 5
                    spacing: root.compactInventoryFirst ? 0 : 2
                    LiteralText {
                        id: overviewValue
                        objectName: "workbenchOverviewValue_" + statIndex
                        width: parent.width
                        text: modelData.value
                        color: root.ink
                        font.pixelSize: root.compactInventoryFirst ? 19 : 24
                        font.weight: Font.DemiBold
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: 18
                        elide: Text.ElideRight
                        Accessible.name: modelData.label + "：" + text
                        Accessible.description: modelData.description || ""
                        onTextChanged: {
                            if (root.sceneRunning && root.currentPageId === "workbench"
                                && !root.visualReferenceMode && !root.softwareOpenGLRenderer)
                                overviewValueChange.restart()
                        }
                        NumberAnimation {
                            id: overviewValueChange
                            target: overviewValue
                            property: "opacity"
                            from: 0.68
                            to: 1
                            duration: 180
                            easing.type: Easing.OutCubic
                        }
                        Connections {
                            target: root
                            function onSceneRunningChanged() {
                                if (!root.sceneRunning) {
                                    overviewValueChange.stop()
                                    overviewValue.opacity = 1
                                }
                            }
                        }
                        readonly property alias evidenceToolTip: overviewValueEvidenceTip
                        EvidenceToolTip {
                            id: overviewValueEvidenceTip
                            visible: overviewValueHover.hovered
                                && (parent.truncated || !!modelData.description)
                            text: parent.truncated ? parent.text : modelData.description || ""
                        }
                        HoverHandler { id: overviewValueHover }
                    }
                    LiteralText {
                        objectName: "workbenchOverviewLabel_" + statIndex
                        text: modelData.label
                        color: workbenchOverviewMetrics.referenceColumns ? root.mutedInk : (root.darkMode ? root.ink : "#334671")
                        font.pixelSize: root.compactInventoryFirst ? 11 : 12
                    }
                }
                scale: 1
                SequentialAnimation on scale {
                    id: overviewPulse
                    running: !root.reducedMotion && root.sceneRunning
                        && root.currentPageId === "workbench"
                        && !root.softwareOpenGLRenderer
                    onStopped: overviewMetric.scale = 1
                    loops: Animation.Infinite
                    PauseAnimation { duration: 7000 + statIndex * 360 }
                    NumberAnimation { from: 1; to: 1.025; duration: 550; easing.type: Easing.InOutSine }
                    NumberAnimation { from: 1.025; to: 1; duration: 550; easing.type: Easing.InOutSine }
                }
            }
        }
    }

    MotionToolButton {
        id: workbenchOverviewInsightsButton
        objectName: "workbenchOverviewInsightsButton"
        visible: root.width >= 1320 && root.height >= 800
        x: root.navWidth + 408
        y: root.height < 700 ? 163 : 177
        z: 4
        width: 38
        height: 38
        text: "›"
        hoverEnabled: true
        Accessible.name: "打开系统洞察"
        ToolTip.visible: hovered
        ToolTip.text: "查看系统洞察"
        onClicked: {
            root.currentPageId = "insights"
            root.currentPageTitle = "系统洞察"
        }
        background: Rectangle {
            radius: width / 2
            color: parent.down ? (root.darkMode ? root.nightInset : "#e5edff") : parent.hovered ? (root.darkMode ? root.nightSurface : "#f4f6ff") : (root.darkMode ? root.nightSurface : "#eef2ff")
            border.color: parent.hovered ? "#adbdf0" : (root.darkMode ? root.nightInset : "#d1d9f3")
        }
        contentItem: LiteralText {
            text: parent.text
            color: root.indigo
            font.pixelSize: 24
            font.bold: true
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }

    MotionButton {
        id: compactSourcesButton
        objectName: "compactWorkbenchSourcesButton"
        visible: root.compactWorkbench && root.currentPageId === "workbench"
            && !root.workbenchEditMode && !(root.detailPanelOpen && root.detailPanelFullPage)
        z: 6
        x: root.compactInventoryFirst ? workbenchHeading.x : softwareTable.x + softwareTable.width - width
        y: root.compactInventoryFirst ? compactWorkbenchBanner.y + compactWorkbenchBanner.height - height - 7
            : (root.shortViewport ? 143 : 154)
        width: 98
        height: 26
        text: root.compactOrbitExpanded ? "返回清单" : "生态来源 ›"
        highlighted: false
        Accessible.name: root.compactOrbitExpanded ? "收起生态来源，返回清单" : "展开工作台生态来源"
        onClicked: root.compactOrbitExpanded = !root.compactOrbitExpanded
    }

    Item {
        id: orbitalStage
        objectName: "orbitalStage"
        visible: !root.compactInventoryFirst
        x: root.navWidth + 18
        y: root.shortViewport ? 190
            : root.height < 700 ? 228
            : root.compactOrbit && root.height <= 760 ? 224 : 245
        z: 3
        // A compact grid uses all three columns; keep them left of a side
        // detail card instead of placing its right column underneath the card.
        width: root.compactOrbit && root.detailPanelOpen && !root.detailPanelFullPage
            ? Math.max(340, detailPanel.x - x - 18) : root.wideOrbitStageWidth
        height: Math.max(0, (root.shortViewport
            ? softwareTable.y - y - 10
            : root.height - root.tableHeight - y - 23))

        Repeater {
            model: root.workbenchEditMode ? Math.ceil(orbitalStage.width / 48) : 0
            delegate: Rectangle {
                required property int index
                x: index * 48
                width: 1
                height: orbitalStage.height
                color: "#557d9de8"
                opacity: 0.18
            }
        }
        Repeater {
            model: root.workbenchEditMode ? Math.ceil(orbitalStage.height / 48) : 0
            delegate: Rectangle {
                required property int index
                y: index * 48
                width: orbitalStage.width
                height: 1
                color: "#557d9de8"
                opacity: 0.18
            }
        }

        Item {
            objectName: "workbenchFloatingOrb"
            id: handCrystal
            // Source-space crystal center of the reference-derived artwork;
            // the bloom must follow this image, never the retired pose anchor.
            x: heroineLayer.x + heroineLayer.width * heroineLayer.crystalPixelAnchor.x / 1671
                - orbitalStage.x - width * 0.5
            y: heroineLayer.y + heroineLayer.height * heroineLayer.crystalPixelAnchor.y / 941
                - orbitalStage.y - height * 0.5 + heroineLayer.floatOffsetY
            width: heroineLayer.width * 0.112
            height: heroineLayer.height * 0.16
            visible: root.currentPageId === "workbench"
            property bool crystalMotionRunning: crystalBreath.running
            opacity: 0.82
            z: 2

            Canvas {
                objectName: "workbenchHandCrystalGlow"
                anchors.fill: parent
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    const radius = Math.min(width, height) * 0.48
                    const glow = ctx.createRadialGradient(width / 2, height / 2,
                        1, width / 2, height / 2, radius)
                    glow.addColorStop(0.0, "rgba(244,252,255,0.28)")
                    glow.addColorStop(0.24, "rgba(111,226,255,0.24)")
                    glow.addColorStop(0.62, "rgba(117,145,255,0.14)")
                    glow.addColorStop(1.0, "rgba(146,117,255,0.0)")
                    ctx.fillStyle = glow
                    ctx.fillRect(0, 0, width, height)
                }
            }

            SequentialAnimation {
                id: crystalBreath
                objectName: "workbenchHandCrystalBreath"
                running: handCrystal.visible && root.sceneRunning && !root.reducedMotion
                    && !root.softwareOpenGLRenderer
                loops: Animation.Infinite
                NumberAnimation {
                    target: handCrystal
                    property: "opacity"
                    to: 0.98
                    duration: 1850
                    easing.type: Easing.InOutSine
                }
                NumberAnimation {
                    target: handCrystal
                    property: "scale"
                    to: 1.015
                    duration: 1850
                    easing.type: Easing.InOutSine
                }
                NumberAnimation {
                    target: handCrystal
                    property: "opacity"
                    to: 0.82
                    duration: 1850
                    easing.type: Easing.InOutSine
                }
                NumberAnimation {
                    target: handCrystal
                    property: "scale"
                    to: 1.0
                    duration: 1850
                    easing.type: Easing.InOutSine
                }
                onStopped: {
                    handCrystal.scale = 1.0
                    handCrystal.opacity = 0.82
                }
            }
        }

        MagicCore {
            id: workbenchCore
            parent: root.compactInventoryFirst ? compactWorkbenchBanner : orbitalStage
            z: root.compactInventoryFirst ? 2.5 : 0
            visible: root.currentPageId === "workbench"
            width: root.compactInventoryFirst ? Math.round(compactWorkbenchBanner.height * 0.63)
                : root.ultraCompactDetail
                ? Math.min(88, Math.max(72, orbitalStage.height * 0.58))
                : Math.min(210, Math.max(120, orbitalStage.height
                    * (root.compactOrbit ? 0.48 : 0.55)))
            height: width
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            anchors.horizontalCenterOffset: root.compactInventoryFirst ? parent.width * 0.185
                : root.compactOrbit ? 0 : -orbitalStage.width * 0.023
            anchors.verticalCenterOffset: root.compactInventoryFirst ? parent.height * 0.16
                : root.ultraCompactDetail
                ? 18
                : root.compactOrbit ? 0 : -orbitalStage.height * 0.041
            running: visible && root.sceneRunning && !root.reducedMotion && !root.lowEffects && root.currentPageId === "workbench"
            compact: root.ultraCompactDetail
            badgeAnchor: root.compactOrbit ? Qt.point(0.67, 0.67) : Qt.point(0.604, 0.672)
            badgeSizeRatio: root.compactOrbit ? 0.20 : 0.17
            badgeTextRatio: root.compactOrbit ? 0.11 : 0.115
            badgeGlassEnabled: !root.compactOrbit
            glowArtworkSource: Qt.resolvedUrl("assets/magic-cube-v3-thin-flow-20261204.png")
            showPrism: true
            softwareRendererOverride: root.softwareOpenGLRenderer
        }

        Flickable {
            id: orbitViewport
            objectName: "workbenchOrbitViewport"
            anchors.fill: parent
            contentWidth: width
            contentHeight: Math.max(height, root.orbitLayoutContentHeight)
            clip: contentHeight > height + 0.5
            interactive: contentHeight > height + 0.5 && !root.workbenchEditMode
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar {
                policy: orbitViewport.contentHeight > orbitViewport.height + 0.5
                    ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            }
            function revealNode(node) {
                if (!node || !node.layoutVisible)
                    return
                if (node.layoutY < contentY)
                    contentY = node.layoutY
                else if (node.layoutY + node.height > contentY + height)
                    contentY = node.layoutY + node.height - height
                contentY = Math.max(0, Math.min(contentHeight - height, contentY))
            }
            Repeater {
                id: orbitNodes
                onItemAdded: (index, item) => {
                    if (index === root.selectedOrbitNodeIndex)
                        root.selectedOrbitNodeItem = item
                    root.requestOrbitReflow()
                }
                onItemRemoved: (index, item) => {
                    if (root.selectedOrbitNodeItem === item)
                        root.selectedOrbitNodeItem = null
                }
                // Module identity is independent of changing Core statistics.
                // Bind live evidence inside each delegate rather than replacing
                // this array (and its focused/edited objects) on every scan.
                model: [
                    { key: "agent", label: "AI Agent / CLI", color: "#3b72c9" },
                    { key: "pacman", label: "pacman", color: "#3089a8" },
                    { key: "flatpak", label: "Flatpak", color: "#7665c5" },
                    { key: "npm", label: "npm / pnpm / Bun", color: "#b95c65" },
                    { key: "python", label: "uv / pipx", color: "#d89b22" },
                    { key: "mise", label: "mise", color: "#6d5ce8" },
                    { key: "rpm", label: "系统工具", color: "#3c7d96" }
                ]
                delegate: WorkbenchOrbitNode {
                    id: orbitNode
                    required property var modelData
                    required property int index
                    objectName: "orbitNode_" + index
                    property var savedPosition: root.savedOrbitPositions[modelData.key] || null
                    readonly property string subtitleText: root.orbitSubtitleForKey(modelData.key)
                    readonly property string subtitleEvidence: root.orbitSubtitleEvidenceForKey(modelData.key)
                    readonly property string statusEvidence: root.orbitStatusEvidenceForKey(modelData.key)
                    property bool nodeHovered: false
                    readonly property bool compactWorkbenchGrid: root.compactOrbit
                    readonly property real baseNodeWidth: compactWorkbenchGrid
                        ? Math.max(150, Math.min(250, (orbitalStage.width - 36) / 3))
                        : root.wideOrbitRect(index, orbitalStage.width, orbitalStage.height).width
                    // A wide window can still have a short node viewport.
                    // Reuse the existing short-node variant when three 48px
                    // rows plus their two 4px gaps no longer fit.
                    readonly property real baseNodeHeight: compactWorkbenchGrid
                        ? (root.shortViewport || orbitalStage.height < 3 * 48 + 2 * 4
                            ? Math.min(42, Math.max(32, orbitalStage.height - 96)) : 48) : 60
                    // A smaller module may narrow its text column, but must
                    // keep its existing readable font and content height.
                    readonly property real contentScale: Math.max(1, layoutScale)
                    width: baseNodeWidth * layoutScale
                    height: baseNodeHeight * contentScale
                    scale: nodeHovered && !root.reducedMotion ? 1.008 : 1.0
                    Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 130; easing.type: Easing.OutCubic } }
                    initialVisible: savedPosition ? savedPosition.visible !== false : true
                    managedResponsiveLayout: true
                    stageWidth: orbitalStage.width
                    stageHeight: Math.max(orbitalStage.height, root.orbitLayoutContentHeight)
                    onWidthChanged: root.requestOrbitReflow()
                    onHeightChanged: root.requestOrbitReflow()
                    onLayoutVisibleChanged: root.requestOrbitReflow()
                    onActiveFocusChanged: if (activeFocus) orbitViewport.revealNode(orbitNode)
                    gridSize: 16
                    editMode: root.workbenchEditMode
                    restoreSavedPosition: savedPosition !== null
                    savedX: savedPosition ? savedPosition.x : 0
                    savedY: savedPosition ? savedPosition.y : 0
                    occupiedRects: root.orbitLayoutRevision >= 0 ? root.orbitNodeRects(index) : []
                    readonly property var compactX: [0.0, 0.5, 1.0, 0.0, 0.0, 1.0, 1.0]
                    readonly property var compactY: [0.0, 0.0, 0.0, 0.5, 1.0, 0.5, 1.0]
                    readonly property var wideRect:
                        root.wideOrbitRect(index, orbitalStage.width, orbitalStage.height)
                    // Use the same bounded grid extent as WorkbenchOrbitNode;
                    // otherwise the bottom row clamps up and closes the middle gap.
                    initialX: compactWorkbenchGrid
                        ? Math.max(0, (orbitalStage.width - width) * compactX[index]) : wideRect.x
                    initialY: compactWorkbenchGrid
                        ? Math.floor(Math.max(0, orbitalStage.height - height) / 16) * 16 * compactY[index]
                        : wideRect.y
                    readonly property real artworkOffsetX: compactWorkbenchGrid ? 0
                        : ({pacman: -5, python: -4, rpm: -2})[modelData.key] || 0
                    readonly property real artworkOffsetY: compactWorkbenchGrid ? 0
                        : ({agent: -4, pacman: -1, flatpak: 3, npm: 3, rpm: 4})[modelData.key] || 0
                    Accessible.name: modelData.label
                    readonly property string fullEvidence: statusEvidence && subtitleEvidence
                        ? statusEvidence + "。 " + subtitleEvidence : statusEvidence || subtitleEvidence
                    Accessible.description: fullEvidence || subtitleText
                    onPositionCommitted: (x, y) => {
                        root.saveOrbitPosition(index, x, y)
                        orbitViewport.revealNode(orbitNode)
                    }
                    floatOffsetY: root.sceneRunning && !root.reducedMotion
                        && root.currentPageId === "workbench" && !root.workbenchEditMode
                        ? Math.sin(workbenchCore.phase * 3.75 + index * 0.55)
                            * (compactWorkbenchGrid ? 1.1 : 2.4) : 0
                    readonly property bool compactEvidenceStyle:
                        compactWorkbenchGrid && !root.visualReferenceMode

                    Rectangle {
                        objectName: "orbitNodeCapsule_" + orbitNode.modelData.key
                        anchors.fill: parent
                        radius: height / 2
                        gradient: Gradient {
                            GradientStop {
                                position: 0.0
                                color: orbitNode.compactEvidenceStyle
                                    ? (orbitNode.nodeHovered ? (root.darkMode ? root.nightSurface : "#eff5ffff") : (root.darkMode ? root.nightSurface : "#e4f3f7ff"))
                                    : (orbitNode.nodeHovered ? "#db89a4f7" : "#c488a5e4")
                            }
                            GradientStop {
                                position: 1.0
                                color: orbitNode.compactEvidenceStyle
                                    ? (orbitNode.nodeHovered ? (root.darkMode ? root.nightInset : "#e2e2f4ff") : (root.darkMode ? root.nightInset : "#d8dfe7ff"))
                                    : (orbitNode.nodeHovered ? "#dd606cc7" : "#b9586cb3")
                            }
                        }
                        border.color: orbitNode.nodeHovered ? modelData.color : (root.darkMode ? root.nightInset : "#7ee5f4ff")
                        border.width: 1
                        Rectangle {
                            objectName: "orbitNodeGlassSheen_" + orbitNode.modelData.key
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.margins: 1
                            height: parent.height * 0.42
                            radius: 22
                            opacity: orbitNode.nodeHovered ? 0.52 : 0.23
                            gradient: Gradient {
                                GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#d9f4ffff") }
                                GradientStop { position: 1.0; color: "#16ffffff" }
                            }
                        }
                        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                        Rectangle {
                            objectName: "orbitNodeOuterGlow_" + orbitNode.modelData.key
                            x: (orbitNode.compactWorkbenchGrid ? 1 : -5) + orbitNode.artworkOffsetX
                            y: (orbitNode.compactWorkbenchGrid ? (orbitNode.height - height) / 2 : 0) + orbitNode.artworkOffsetY
                            width: orbitNode.compactWorkbenchGrid ? Math.min(46, orbitNode.height + 4) : 60
                            height: width
                            radius: width / 2
                            color: modelData.color
                            opacity: 0.16
                        }
                        Rectangle {
                            objectName: "orbitNodePrimaryOrb_" + orbitNode.modelData.key
                            x: (orbitNode.compactWorkbenchGrid ? 4 : -2) + orbitNode.artworkOffsetX
                            y: (orbitNode.compactWorkbenchGrid ? (orbitNode.height - height) / 2 : 3) + orbitNode.artworkOffsetY
                            width: orbitNode.compactWorkbenchGrid ? Math.min(42, orbitNode.height) : 54
                            height: width
                            radius: width / 2
                            color: modelData.color
                            border.color: (root.darkMode ? root.nightSurface : "#ffffff")
                            border.width: 1.5
                            Image {
                                objectName: "orbitNodeImage_" + orbitNode.modelData.key
                                anchors.fill: parent
                                anchors.margins: orbitNode.compactWorkbenchGrid
                                    ? (({pacman: -10, flatpak: -9, npm: -10, rpm: -8})[orbitNode.modelData.key] || -6)
                                        * Math.min(1, orbitNode.height / 42)
                                    : ({pacman: -22, flatpak: -20, npm: -21, rpm: -18})[orbitNode.modelData.key] || -12
                                transform: Translate {
                                    x: orbitNode.compactWorkbenchGrid ? 0
                                        : ({agent: 2})[orbitNode.modelData.key] || 0
                                }
                                readonly property string cleanOrbFile: ({
                                    pacman: "node_pacman_orb_clean_20261203.png",
                                    flatpak: "node_flatpak_orb_clean_alpha_20261203.png",
                                    npm: "node_npm_orb_clean_alpha_20261203.png",
                                    rpm: "node_gear_orb_clean_20261203.png",
                                    agent: "node_agent_orb_clean_20261202.png",
                                    mise: "node_mise_orb_clean_20261202.png",
                                    python: "node_python_orb_clean_20261202.png"
                                })[orbitNode.modelData.key] || ""
                                source: cleanOrbFile.length
                                    ? Qt.resolvedUrl("assets/orbit-icons/" + cleanOrbFile) : ""
                                // Trim only transparent padding in the independent
                                // generated orb; never crop a page or a glyph.
                                readonly property real opticalCropSide:
                                    ({pacman: 954, flatpak: 1054, npm: 1054, rpm: 1054})[orbitNode.modelData.key] || 896
                                // Decode before clipping: Qt's software renderer otherwise
                                // minifies a ~900px texture straight to a ~70px orb. Keep
                                // about two physical pixels per displayed pixel and scale
                                // the clip into that decoded coordinate system as required
                                // by Image.sourceClipRect. This does not edit the PNG.
                                readonly property int decodedFullSide: cleanOrbFile.length
                                    ? Math.min(1254, Math.max(256, Math.ceil(width
                                        * Screen.devicePixelRatio * 2 * 1254 / opticalCropSide))) : 0
                                readonly property int decodedCropSide:
                                    Math.round(opticalCropSide * decodedFullSide / 1254)
                                sourceSize: Qt.size(decodedFullSide, decodedFullSide)
                                sourceClipRect: cleanOrbFile.length
                                    ? Qt.rect(Math.floor((decodedFullSide - decodedCropSide) / 2),
                                              Math.floor((decodedFullSide - decodedCropSide) / 2),
                                              decodedCropSide, decodedCropSide) : Qt.rect(0, 0, 0, 0)
                                fillMode: Image.PreserveAspectFit
                                mipmap: true
                            }
                            Image {
                                objectName: orbitNode.modelData.key === "npm"
                                    ? "orbitNodeNpmOfficialMark" : ""
                                visible: orbitNode.modelData.key === "npm"
                                anchors.centerIn: parent
                                width: orbitNode.compactWorkbenchGrid ? 22 : 32
                                height: width
                                source: Qt.resolvedUrl(orbitNode.compactWorkbenchGrid
                                    ? "assets/logos/npm-square-white-mark.svg"
                                    : "assets/logos/npm-wordmark-white.svg")
                                sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio * 2),
                                                    Math.ceil(height * Screen.devicePixelRatio * 2))
                                fillMode: Image.PreserveAspectFit
                                mipmap: true
                                Accessible.ignored: true
                            }
                            Canvas {
                                visible: false
                                objectName: "orbitNodeGlyph_" + orbitNode.modelData.key
                                anchors.centerIn: parent
                                width: 32
                                height: 32
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.clearRect(0, 0, width, height)
                                    ctx.strokeStyle = "#ffffff"
                                    ctx.lineWidth = 2.2
                                    ctx.lineCap = "round"
                                    ctx.lineJoin = "round"
                                    ctx.beginPath()
                                    switch (orbitNode.modelData.key) {
                                    case "agent":
                                        ctx.rect(5, 6, 22, 20)
                                        ctx.moveTo(10, 11); ctx.lineTo(15, 16); ctx.lineTo(10, 21)
                                        ctx.moveTo(18, 21); ctx.lineTo(23, 21)
                                        break
                                    case "pacman":
                                        ctx.moveTo(5, 26); ctx.lineTo(16, 6); ctx.lineTo(27, 26)
                                        ctx.moveTo(10, 18); ctx.lineTo(22, 18)
                                        break
                                    case "flatpak":
                                        ctx.moveTo(16, 5); ctx.lineTo(27, 11); ctx.lineTo(16, 17); ctx.lineTo(5, 11); ctx.closePath()
                                        ctx.moveTo(5, 11); ctx.lineTo(5, 23); ctx.lineTo(16, 29); ctx.lineTo(16, 17)
                                        ctx.moveTo(27, 11); ctx.lineTo(27, 23); ctx.lineTo(16, 29)
                                        break
                                    case "npm":
                                        ctx.rect(5, 8, 22, 16)
                                        ctx.moveTo(12, 8); ctx.lineTo(12, 18); ctx.lineTo(17, 18); ctx.lineTo(17, 12); ctx.lineTo(22, 12); ctx.lineTo(22, 24)
                                        break
                                    case "python":
                                        ctx.arc(16, 16, 11, 0, Math.PI * 2)
                                        ctx.moveTo(11, 11); ctx.lineTo(11, 21); ctx.lineTo(21, 21); ctx.lineTo(21, 11)
                                        ctx.moveTo(21, 16); ctx.lineTo(26, 16)
                                        break
                                    case "mise":
                                        ctx.moveTo(5, 9); ctx.lineTo(27, 9)
                                        ctx.moveTo(5, 16); ctx.lineTo(27, 16)
                                        ctx.moveTo(5, 23); ctx.lineTo(27, 23)
                                        ctx.moveTo(12, 6); ctx.arc(12, 9, 3, -Math.PI / 2, Math.PI / 2)
                                        ctx.moveTo(21, 13); ctx.arc(21, 16, 3, -Math.PI / 2, Math.PI / 2)
                                        ctx.moveTo(15, 20); ctx.arc(15, 23, 3, -Math.PI / 2, Math.PI / 2)
                                        break
                                    default:
                                        ctx.moveTo(16, 5); ctx.lineTo(27, 11); ctx.lineTo(16, 17); ctx.lineTo(5, 11); ctx.closePath()
                                        ctx.moveTo(5, 11); ctx.lineTo(5, 23); ctx.lineTo(16, 29); ctx.lineTo(16, 17)
                                        ctx.moveTo(27, 11); ctx.lineTo(27, 23); ctx.lineTo(16, 29)
                                    }
                                    ctx.stroke()
                                }
                            }
                        }
                    }

                    HoverHandler { onHoveredChanged: orbitNode.nodeHovered = hovered }

                    Item {
                        width: orbitNode.width / orbitNode.contentScale
                        height: orbitNode.baseNodeHeight
                        scale: orbitNode.contentScale
                        transformOrigin: Item.TopLeft
                        Column {
                            id: orbitNodeLabelColumn
                            objectName: "orbitNodeLabelColumn_" + orbitNode.modelData.key
                            x: orbitNode.compactWorkbenchGrid ? 53 : orbitNode.modelData.key === "pacman" ? 72 : 67
                            width: Math.max(0, parent.width - (orbitNode.compactWorkbenchGrid ? 60
                                : orbitNode.modelData.key === "pacman" ? 79 : 74))
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            // Keep all three observed counts visible when the compact
                            // node cannot fit both its heading and the one-line summary.
                            readonly property bool compactNpm: orbitNode.compactWorkbenchGrid
                                && orbitNode.modelData.key === "npm" && !root.visualReferenceMode
                            readonly property string npmSummary: compactNpm
                                ? root.npmFamilyOrbitCompactSummary() : ""
                            readonly property bool splitNpmCounts: compactNpm
                                && npmCompactTextMetrics.advanceWidth > width
                            TextMetrics {
                                id: npmCompactTextMetrics
                                font: orbitNodeSubtitleLabel.font
                                text: orbitNodeLabelColumn.npmSummary
                            }
                            LiteralText {
                                objectName: "orbitNodeTitle_" + orbitNode.modelData.key
                                text: orbitNodeLabelColumn.splitNpmCounts
                                    ? orbitNode.subtitleText.split("\n")[0] : modelData.label
                                color: orbitNode.compactEvidenceStyle ? root.ink : "#ffffff"
                                font.pixelSize: orbitNode.compactWorkbenchGrid
                                    ? (orbitNode.baseNodeHeight < 38 ? 12 : 13) : 14
                                font.bold: true
                                style: orbitNode.compactEvidenceStyle ? Text.Normal : Text.Raised
                                styleColor: "#47506c"
                                elide: Text.ElideRight
                                width: parent.width
                                fontSizeMode: orbitNodeLabelColumn.splitNpmCounts
                                    ? Text.HorizontalFit : Text.FixedSize
                                minimumPixelSize: 10
                            }
                            LiteralText {
                                id: orbitNodeSubtitleLabel
                                objectName: "orbitNodeSubtitle_" + orbitNode.modelData.key
                                text: orbitNodeLabelColumn.splitNpmCounts
                                    ? orbitNode.subtitleText.split("\n")[1]
                                    : orbitNode.compactWorkbenchGrid
                                    && orbitNode.modelData.key === "npm"
                                    ? root.npmFamilyOrbitCompactSummary()
                                    : orbitNode.compactWorkbenchGrid
                                        ? String(orbitNode.subtitleText).replace(/\n/g, " · ") : orbitNode.subtitleText
                                color: orbitNode.compactEvidenceStyle ? root.mutedInk : "#f3f5ff"
                                font.pixelSize: orbitNode.compactWorkbenchGrid
                                    ? (orbitNode.baseNodeHeight < 38 ? 10 : 11) : 13
                                style: orbitNode.compactEvidenceStyle ? Text.Normal : Text.Raised
                                styleColor: "#47506c"
                                elide: Text.ElideRight
                                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                                maximumLineCount: orbitNode.compactWorkbenchGrid ? 1 : 2
                                width: parent.width
                                Accessible.name: orbitNode.fullEvidence || text
                                property string evidenceDetail: orbitNode.fullEvidence
                                property bool fullTextTooltipVisible:
                                    orbitNodeSubtitleHover.hovered && (truncated || evidenceDetail.length > 0)
                                ToolTip.visible: fullTextTooltipVisible
                                ToolTip.text: evidenceDetail || text
                                ToolTip.delay: 450
                                HoverHandler { id: orbitNodeSubtitleHover }
                            }
                        }
                    }

                    Rectangle {
                        objectName: "orbitNodeEditOutline_" + orbitNode.modelData.key
                        anchors.fill: parent
                        z: 10
                        radius: 16
                        color: "transparent"
                        border.width: root.workbenchEditMode && orbitNode.activeFocus ? 3
                            : root.workbenchEditMode || orbitNode.dragging ? 2 : 0
                        border.color: orbitNode.dropFeedback === "rejected" ? "#e5526b"
                                      : orbitNode.dropFeedback === "adjusted" ? "#d89028"
                                      : root.workbenchEditMode && orbitNode.activeFocus
                                          ? root.indigo : "#6b6df2"
                    }
                }
            }
        }
        onWidthChanged: root.requestOrbitReflow()
        onHeightChanged: root.requestOrbitReflow()
    }

    Dialog {
        id: workbenchLayoutsDialog
        objectName: "workbenchLayoutsDialog"
        title: "工作台布局方案"
        modal: true
        standardButtons: Dialog.Close
        anchors.centerIn: parent
        width: Math.min(460, root.width - 32)
        // The Material shadow uses a ShaderEffect layer. Retain the native
        // solid background when the software adaptation cannot draw it.
        Material.elevation: root.backdropBlurEnabled ? 6 : 0
        Overlay.modal: Rectangle {
            objectName: "workbenchLayoutsDimmer"
            color: workbenchLayoutsDialog.Material.backgroundDimColor
            Behavior on opacity {
                NumberAnimation { duration: root.reducedMotion ? 0 : 150 }
            }
        }
        enter: Transition {
            NumberAnimation {
                property: "scale"; from: 0.9; to: 1.0
                easing.type: Easing.OutQuint
                duration: root.reducedMotion ? 0 : 220
            }
            NumberAnimation {
                property: "opacity"; from: 0.0; to: 1.0
                easing.type: Easing.OutCubic
                duration: root.reducedMotion ? 0 : 150
            }
        }
        exit: Transition {
            NumberAnimation {
                property: "scale"; from: 1.0; to: 0.9
                easing.type: Easing.OutQuint
                duration: root.reducedMotion ? 0 : 220
            }
            NumberAnimation {
                property: "opacity"; from: 1.0; to: 0.0
                easing.type: Easing.OutCubic
                duration: root.reducedMotion ? 0 : 150
            }
        }
        onAboutToShow: {
            const closeButton = standardButton(Dialog.Close)
            if (closeButton)
                closeButton.text = "关闭"
        }

        contentItem: ScrollView {
            id: workbenchLayoutViewport
            objectName: "workbenchLayoutViewport"
            clip: true
            implicitHeight: workbenchLayoutContents.implicitHeight
            contentWidth: availableWidth
            contentHeight: workbenchLayoutContents.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            function revealFocusedControl() {
                const focused = root.activeFocusItem
                const flickable = contentItem
                if (!workbenchLayoutsDialog.visible || !focused
                        || !workbenchLayoutContents || !flickable
                        || flickable.contentY === undefined || flickable.height <= 0)
                    return
                let control = focused
                let ancestor = focused.parent
                while (ancestor && ancestor !== workbenchLayoutContents) {
                    if (ancestor.activeFocus && ancestor.focusPolicy !== undefined)
                        control = ancestor
                    ancestor = ancestor.parent
                }
                if (ancestor !== workbenchLayoutContents)
                    return
                const position = control.mapToItem(workbenchLayoutContents, 0, 0)
                let nextY = flickable.contentY
                if (position.y - 8 < nextY)
                    nextY = position.y - 8
                else if (position.y + control.height + 8 > nextY + flickable.height)
                    nextY = position.y + control.height + 8 - flickable.height
                flickable.contentY = Math.max(0,
                    Math.min(Math.max(0, flickable.contentHeight - flickable.height), nextY))
            }
            onHeightChanged: revealFocusedControl()
            onContentHeightChanged: revealFocusedControl()
            Connections {
                target: root
                enabled: workbenchLayoutsDialog.visible
                function onActiveFocusItemChanged() {
                    workbenchLayoutViewport.revealFocusedControl()
                }
            }

            ColumnLayout {
                id: workbenchLayoutContents
                objectName: "workbenchLayoutContents"
                width: workbenchLayoutViewport.availableWidth
                spacing: 10

                RowLayout {
                    MotionButton {
                        objectName: "workbenchEditToggle"
                        text: root.workbenchEditMode ? "完成布局" : "编辑布局"
                        onClicked: {
                            if (root.workbenchEditMode)
                                root.finishWorkbenchEditMode()
                            else
                                root.enterWorkbenchEditMode()
                            workbenchLayoutsDialog.close()
                        }
                    }
                    MotionButton {
                        objectName: "workbenchEditCancel"
                        visible: root.workbenchEditMode
                        text: "取消"
                        onClicked: {
                            root.cancelWorkbenchEditMode()
                            workbenchLayoutsDialog.close()
                        }
                    }
                    MotionButton {
                        id: workbenchUndoButton
                        objectName: "workbenchEditUndo"
                        visible: root.workbenchEditMode
                        enabled: root.canUndoWorkbenchEdit
                        text: "撤销上一步"
                        Accessible.description: root.workbenchUndoDescription
                        readonly property alias evidenceToolTip: workbenchUndoTip
                        EvidenceToolTip {
                            id: workbenchUndoTip
                            visible: workbenchUndoButton.hovered
                            text: root.workbenchUndoDescription
                        }
                        onClicked: root.undoWorkbenchEdit()
                    }
                    MotionButton {
                        objectName: "workbenchEditReset"
                        visible: root.workbenchEditMode
                        text: "恢复默认"
                        onClicked: root.restoreDefaultOrbitLayout()
                    }
                }

                Label { text: "编辑模块" }
                MotionComboBox {
                    objectName: "workbenchModuleSelector"
                    Layout.fillWidth: true
                    model: orbitNodes.model
                    textRole: "label"
                    currentIndex: root.selectedOrbitNodeIndex
                    enabled: root.workbenchEditMode
                    onActivated: index => root.selectedOrbitNodeIndex = index
                }
                RowLayout {
                    Label { text: "模块大小" }
                    MotionSpinBox {
                        id: workbenchModuleScaleControl
                        objectName: "workbenchModuleScale"
                        Accessible.name: "模块大小"
                        Accessible.description: "缩小受内容最小高度与字号约束；放大仍须通过网格避让"
                        ToolTip.visible: hovered
                        ToolTip.text: Accessible.description
                        from: 75
                        to: 150
                        stepSize: 5
                        editable: false
                        enabled: root.workbenchEditMode && !!root.selectedOrbitNodeItem
                        readonly property int acceptedValue: root.selectedOrbitNodeItem
                            ? Math.round(root.selectedOrbitNodeItem.layoutScale * 100) : 100
                        value: acceptedValue
                        textFromValue: function(value, locale) { return value + "%" }
                        onValueModified: {
                            root.setSelectedOrbitScale(value / 100)
                            // Keep the control bound to accepted geometry, including
                            // a rejected request that leaves the scale unchanged.
                            value = Qt.binding(function() {
                                return workbenchModuleScaleControl.acceptedValue
                            })
                        }
                    }
                    MotionCheckBox {
                        id: workbenchModuleVisibilityControl
                        objectName: "workbenchModuleVisible"
                        text: "显示"
                        enabled: root.workbenchEditMode && !!root.selectedOrbitNodeItem
                        readonly property bool acceptedVisible: root.selectedOrbitNodeItem
                            ? root.selectedOrbitNodeItem.layoutVisible : true
                        checked: acceptedVisible
                        onClicked: {
                            root.setSelectedOrbitVisible(checked)
                            checked = Qt.binding(function() {
                                return workbenchModuleVisibilityControl.acceptedVisible
                            })
                        }
                    }
                }

                Label { text: "当前方案" }
                MotionComboBox {
                    objectName: "workbenchLayoutSelector"
                    Layout.fillWidth: true
                    model: root.workbenchLayoutNames
                    enabled: !root.workbenchEditMode
                    currentIndex: Math.max(0, root.workbenchLayoutNames.indexOf(root.activeWorkbenchLayout))
                    onActivated: index => root.applyWorkbenchLayout(currentText)
                }
                MotionTextField {
                    id: workbenchLayoutName
                    objectName: "workbenchLayoutName"
                    Layout.fillWidth: true
                    placeholderText: "输入新布局名称"
                    onAccepted: {
                        if (root.saveWorkbenchLayoutAs(text))
                            clear()
                    }
                }
                RowLayout {
                    MotionButton {
                        objectName: "workbenchLayoutSaveCurrent"
                        text: "保存当前"
                        enabled: root.activeWorkbenchLayout !== "默认"
                        onClicked: root.saveCurrentWorkbenchLayout()
                    }
                    MotionButton {
                        objectName: "workbenchLayoutSaveAs"
                        text: "另存为"
                        onClicked: {
                            if (root.saveWorkbenchLayoutAs(workbenchLayoutName.text))
                                workbenchLayoutName.clear()
                        }
                    }
                }
                Label {
                    Layout.fillWidth: true
                    objectName: "workbenchLayoutMessage"
                    text: root.workbenchLayoutMessage
                    textFormat: Text.PlainText
                    color: root.mutedInk
                    wrapMode: Text.Wrap
                }
            }
        }
    }

    Rectangle {
        id: detailPanel
        objectName: "detailPanel"
        z: routedPage.splitInventory ? 2001 : 9
        x: root.detailPanelFullPage ? root.navWidth + 16 : root.width - width - 16
        // Compact full-page details replace the workbench heading below the
        // top bar; start at its lower edge so no clipped heading fragment
        // remains visible above the sheet.
        y: routedPage.splitInventory ? routedPageHeader.height + routedPage.gutter + 12 : root.detailPanelFullPage ? 64 : 84
        width: root.detailPanelFullPage
            ? Math.max(0, root.width - root.navWidth - 32)
            : Math.min(512, root.width * 0.39)
        // Use the main content area when a side card would overlap the table.
        // This keeps the controls from sitting underneath the detail surface.
        height: root.detailPanelFullPage || routedPage.splitInventory
            ? Math.max(0, root.height - y - 16)
            : Math.max(0, Math.min(544, root.height - y - 16))
        visible: (root.currentPageId === "workbench"
                  || root.currentPageId === "software-list"
                  || root.currentPageId === "updates")
            && (root.detailPanelOpen || opacity > 0)
        enabled: (root.currentPageId === "workbench"
                  || root.currentPageId === "software-list"
                  || root.currentPageId === "updates") && root.detailPanelOpen
        Keys.onEscapePressed: root.dismissDetailPanel()
        opacity: (root.currentPageId === "workbench"
                  || root.currentPageId === "software-list"
                  || root.currentPageId === "updates") && root.detailPanelOpen ? 1 : 0
        radius: 24
        color: root.lowEffects ? (root.darkMode ? root.nightSurface : "#f4f6ff") : root.backdropBlurEnabled && root.currentPageId === "workbench"
            ? "#00ffffff"
            : root.currentPageId === "workbench" ? (root.darkMode ? root.nightSurface : "#f0eef1fd") : (root.darkMode ? root.nightSurface : "#f0f3f5ff")
        border.color: "#b5c5e8"
        border.width: 1
        clip: true
        scale: root.detailPanelOpen ? 1.0 : 0.985
        transformOrigin: Item.TopRight
        // These are responsive geometry bindings. Animating them leaves the panel
        // outside the resized window while a compact breakpoint is settling.
        Behavior on opacity { NumberAnimation { duration: root.reducedMotion ? 0 : 250 } }
        Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 220; easing.type: Easing.OutCubic } }
        Behavior on height { NumberAnimation { duration: root.reducedMotion ? 0 : 220; easing.type: Easing.OutCubic } }

        SceneBackdropBlur {
            objectName: "detailPanelBackdropBlur"
            anchors.fill: parent
            anchors.margins: 1
            backdropSource: workbenchSceneArt
            geometryItem: detailPanel
            cornerRadius: detailPanel.radius - 1
        }
        Rectangle {
            objectName: "detailPanelGlassTint"
            anchors.fill: parent
            anchors.margins: 1
            radius: detailPanel.radius - 1
            visible: !root.lowEffects && root.currentPageId === "workbench"
            // Keep the blue cast of the approved detail glass, including its bottom edge.
            gradient: Gradient {
                GradientStop { position: 0.0; color: (root.darkMode ? root.nightSurface : "#e6edf6ff") }
                GradientStop { position: 0.40; color: (root.darkMode ? root.nightSurface : "#e3edf2ff") }
                GradientStop { position: 0.72; color: (root.darkMode ? root.nightInset : "#e6eaf0ff") }
                GradientStop { position: 1.0; color: (root.darkMode ? root.nightInset : "#f4e2e9fb") }
            }
        }

        MotionToolButton {
            id: closeDetailButton
            objectName: "detailPanelClose"
            z: 3
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.topMargin: 3
            anchors.rightMargin: 3
            text: root.detailPanelFullPage ? "返回" : "×"
            Accessible.name: root.detailPanelFullPage ? "返回软件列表" : "关闭详情"
            implicitWidth: root.detailPanelFullPage ? 58 : 34
            implicitHeight: 34
            onClicked: root.dismissDetailPanel()
            background: Rectangle {
                radius: root.detailPanelFullPage ? 9 : width / 2
                color: closeDetailButton.down ? (root.darkMode ? root.nightInset : "#dce6ff")
                     : closeDetailButton.hovered ? (root.darkMode ? root.nightInset : "#eaf0ff") : "transparent"
            }
            contentItem: LiteralText {
                text: closeDetailButton.text
                color: root.mutedInk
                font.pixelSize: root.detailPanelFullPage ? 12 : 22
                font.bold: root.detailPanelFullPage
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        Column {
            objectName: "softwareTableContentColumn"
            z: 2
            anchors.fill: parent
            anchors.leftMargin: root.height < 800 ? 12 : 22
            anchors.rightMargin: root.height < 800 ? 12 : 22
            anchors.topMargin: root.ultraCompactDetail ? 8 : root.height < 800 ? 12 : 24
            anchors.bottomMargin: root.ultraCompactDetail ? 8 : root.height < 800 ? 12 : 22
            spacing: root.ultraCompactDetail ? 4 : root.height < 800 ? 6 : 8
            visible: !!root.selectedRecord.displayName

            Row {
                id: detailHeaderRow
                width: parent.width
                height: root.ultraCompactDetail ? 48 : root.height < 800 ? 58 : 68
                spacing: 15
                Image {
                    id: detailHeaderIcon
                    sourceSize.width: source.toString().endsWith(".svg") ? 192 : -1
                    objectName: "detailHeaderAppIcon"
                    width: root.ultraCompactDetail ? 42 : 64
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    source: root.appIconForRecord(root.selectedRecord)
                    fillMode: Image.PreserveAspectFit
                    mipmap: true
                    Image {
                        anchors.fill: parent
                        source: root.packageFallbackIcon
                        fillMode: Image.PreserveAspectFit
                        visible: detailHeaderIcon.status !== Image.Ready
                        Accessible.name: "通用软件包图标；未提供专属图标"
                    }
                }
                Column {
                    objectName: "detailHeaderWideStack"
                    width: detailHeaderRow.width - detailHeaderIcon.width
                           - detailHeaderRow.spacing
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: detailHeaderWideDescription.needsTwoLines ? 2 : 10
                    visible: root.detailRoomyTypography
                    Row {
                        id: detailHeaderTitleRow
                        width: parent.width
                        height: 24
                        spacing: 5
                        LiteralText {
                            id: detailHeaderWideTitle
                            objectName: "detailHeaderWideTitle"
                            text: root.selectedRecord.displayName || "选择一个软件条目"
                            property string fullNameTooltipText: text
                            property bool fullNameTooltipVisible: detailHeaderWideTitleHover.hovered && truncated
                            Accessible.name: text
                            Accessible.description: truncated ? "名称已截断；可悬停查看完整名称。" : text
                            color: root.ink
                            font.pixelSize: 20
                            font.bold: true
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                            width: Math.max(72, Math.min(implicitWidth,
                                parent.width - detailHeaderBadgeItem.width
                                - detailHeaderMoreButton.width - parent.spacing * 2))
                            height: parent.height
                            verticalAlignment: Text.AlignVCenter
                            EvidenceToolTip {
                                visible: parent.fullNameTooltipVisible
                                text: parent.fullNameTooltipText
                                delay: 450
                            }
                            HoverHandler {
                                id: detailHeaderWideTitleHover
                                objectName: "detailHeaderWideTitleHover"
                            }
                        }
                        Item {
                            id: detailHeaderBadgeItem
                            readonly property int visibleBadgeCount:
                                (detailHeaderWideCategoryPill.visible ? 1 : 0)
                                + (detailHeaderWideInstanceCountPill.visible ? 1 : 0)
                                + (detailHeaderWideStatusPill.visible ? 1 : 0)
                            readonly property real minimumBadgeWidth:
                                (detailHeaderWideCategoryPill.visible ? detailHeaderWideCategoryPill.width : 0)
                                + (detailHeaderWideInstanceCountPill.visible ? detailHeaderWideInstanceCountPill.width : 0)
                                + (detailHeaderWideStatusPill.visible ? detailHeaderWideStatusPill.width : 0)
                                + Math.max(0, visibleBadgeCount - 1) * detailHeaderWideBadges.spacing
                            width: Math.max(minimumBadgeWidth, detailHeaderTitleRow.width
                                - detailHeaderWideTitle.implicitWidth - detailHeaderMoreButton.width
                                - detailHeaderTitleRow.spacing * 2)
                            height: parent.height
                            Row {
                                id: detailHeaderWideBadges
                                objectName: "detailHeaderWideBadges"
                                width: parent.width
                                height: parent.height
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4
                                Rectangle {
                                    id: detailHeaderWideCategoryPill
                                    visible: !!root.selectedRecord.category
                                        && detailHeaderWideTitle.implicitWidth
                                           <= detailHeaderTitleRow.width
                                              - detailHeaderMoreButton.width
                                              - detailHeaderTitleRow.spacing * 2
                                              - detailHeaderWideStatusPill.width
                                              - (detailHeaderWideInstanceCountPill.visible
                                                   ? detailHeaderWideInstanceCountPill.width
                                                     + detailHeaderWideBadges.spacing : 0)
                                              - detailHeaderWideBadges.spacing - preferredWidth
                                    readonly property real preferredWidth:
                                        Math.min(92, wideCategoryLabel.implicitWidth + 12)
                                    width: visible ? preferredWidth : 0
                                    height: 18; radius: 9; color: (root.darkMode ? root.nightInset : "#f0e7ff")
                                    LiteralText {
                                        id: wideCategoryLabel
                                        objectName: "detailHeaderWideCategory"
                                        anchors.centerIn: parent
                                        text: root.selectedRecord.category === "AI Agent / CLI"
                                                || root.selectedRecord.category === "AI Agent CLI"
                                              ? "AI Agent" : root.selectedRecord.category || ""
                                        color: root.violet
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                }
                                Rectangle {
                                    id: detailHeaderWideInstanceCountPill
                                    visible: root.selectedInstances.length > 1
                                    width: visible ? 54 : 0; height: 18; radius: 9; color: (root.darkMode ? root.nightInset : "#e9f2ff")
                                    LiteralText {
                                        objectName: "detailHeaderWideInstanceCount"
                                        anchors.centerIn: parent
                                        text: "多实例"
                                        color: "#4c73c9"
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                }
                                Item {
                                    visible: width > 0
                                    width: Math.max(0, detailHeaderBadgeItem.width
                                        - detailHeaderBadgeItem.minimumBadgeWidth
                                        - (detailHeaderBadgeItem.visibleBadgeCount > 0
                                            ? detailHeaderWideBadges.spacing : 0))
                                    height: 1
                                }
                                Rectangle {
                                    id: detailHeaderWideStatusPill
                                    visible: !!root.selectedRecord.displayName
                                    width: Math.min(100, wideStatusLabel.implicitWidth + 25)
                                    height: 18; radius: 9
                                    color: root.detailUpdateStatusBackground(root.selectedRecord)
                                    Rectangle {
                                        x: 8; width: 6; height: 6; radius: 3
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: root.detailUpdateStatusInk(root.selectedRecord)
                                        Accessible.ignored: true
                                    }
                                    LiteralText {
                                        id: wideStatusLabel
                                        objectName: "detailHeaderWideStatus"
                                        x: 19
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: root.detailHeaderCheckLabel(root.selectedRecord)
                                        color: root.detailUpdateStatusInk(root.selectedRecord)
                                        font.pixelSize: 11
                                        font.bold: true
                                    }
                                }
                            }
                        }
                        MotionToolButton {
                            id: detailHeaderMoreButton
                            objectName: "detailHeaderMoreButton"
                            width: 26
                            height: 24
                            text: "⋯"
                            Accessible.name: "打开软件详情分区菜单"
                            ToolTip.visible: hovered && !root.detailPanelFullPage
                            ToolTip.text: "概览、安装实例、来源、更新计划和历史"
                            background: Rectangle {
                                radius: 8
                                color: detailHeaderMoreButton.down ? (root.darkMode ? root.nightInset : "#e5e9ff")
                                    : detailHeaderMoreButton.hovered ? (root.darkMode ? root.nightSurface : "#f1f4ff") : (root.darkMode ? root.nightSurface : "#ffffff")
                                border.color: detailHeaderMoreButton.activeFocus ? root.indigo : (root.darkMode ? root.nightInset : "#d7ddf2")
                            }
                            contentItem: LiteralText {
                                text: "⋯"
                                color: root.indigo
                                font.pixelSize: 18
                                font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            onClicked: detailHeaderMoreMenu.open()
                            Menu {
                                id: detailHeaderMoreMenu
                                objectName: "detailHeaderMoreMenu"
                                x: detailHeaderMoreButton.x + detailHeaderMoreButton.width - width
                                y: detailHeaderMoreButton.y + detailHeaderMoreButton.height
                                MenuItem {
                                    objectName: "detailHeaderOverviewMenuItem"
                                    text: "概览"
                                    onTriggered: root.detailTabIndex = 0
                                }
                                MenuItem {
                                    objectName: "detailHeaderInstancesMenuItem"
                                    text: "安装实例"
                                    onTriggered: root.detailTabIndex = 1
                                }
                                MenuItem {
                                    objectName: "detailHeaderSourcesMenuItem"
                                    text: "来源与信任"
                                    onTriggered: root.detailTabIndex = 2
                                }
                                MenuItem {
                                    objectName: "detailHeaderPlanMenuItem"
                                    text: "更新计划"
                                    onTriggered: root.detailTabIndex = 3
                                }
                                MenuItem {
                                    objectName: "detailHeaderHistoryMenuItem"
                                    text: "历史与诊断"
                                    onTriggered: root.detailTabIndex = 4
                                }
                            }
                        }
                    }
                    LiteralText {
                        id: detailHeaderWideDescription
                        objectName: "detailHeaderWideDescription"
                        readonly property bool needsTwoLines: wideDescriptionMetrics.advanceWidth > width
                        property string fullDescriptionTooltipText:
                            (root.selectedRecord.description || root.selectedRecord.category
                             || softwareModel.scanStatus).split(/\r?\n/)[0]
                        property bool fullDescriptionTooltipVisible:
                            detailHeaderWideDescriptionHover.hovered && truncated
                        text: fullDescriptionTooltipText
                        textFormat: Text.PlainText
                        color: root.ink
                        font.pixelSize: 14
                        elide: Text.ElideRight
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: 2
                        lineHeightMode: Text.FixedHeight
                        lineHeight: 18
                        height: needsTwoLines ? 36 : 18
                        width: parent.width
                        TextMetrics {
                            id: wideDescriptionMetrics
                            font: detailHeaderWideDescription.font
                            text: detailHeaderWideDescription.text
                        }
                        Accessible.name: fullDescriptionTooltipText
                        Accessible.description: truncated
                            ? "说明已截断；悬停可查看完整内容。" : fullDescriptionTooltipText
                        EvidenceToolTip {
                            visible: parent.fullDescriptionTooltipVisible
                            text: parent.fullDescriptionTooltipText
                            delay: 450
                        }
                        HoverHandler {
                            id: detailHeaderWideDescriptionHover
                            objectName: "detailHeaderWideDescriptionHover"
                        }
                    }
                }
                Column {
                    objectName: "detailHeaderCompactStack"
                    width: detailHeaderRow.width - detailHeaderIcon.width
                           - detailHeaderRow.spacing
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 0
                    visible: !root.detailRoomyTypography
                    LiteralText {
                        id: detailHeaderCompactTitle
                        objectName: "detailHeaderCompactTitle"
                        text: root.selectedRecord.displayName || "选择一个软件条目"
                        property string fullNameTooltipText: text
                        property bool fullNameTooltipVisible:
                            detailHeaderCompactTitleHover.hovered && truncated
                        Accessible.name: text
                        Accessible.description: truncated
                            ? "名称已截断；可悬停查看完整名称。" : text
                        color: root.ink
                        font.pixelSize: 19
                        font.bold: true
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                        width: parent.width
                        height: 24
                        verticalAlignment: Text.AlignVCenter
                        EvidenceToolTip {
                            visible: parent.fullNameTooltipVisible
                            text: parent.fullNameTooltipText
                            delay: 450
                        }
                        HoverHandler {
                            id: detailHeaderCompactTitleHover
                            objectName: "detailHeaderCompactTitleHover"
                        }
                    }
                    LiteralText {
                        objectName: "detailHeaderCompactDescription"
                        property string fullDescriptionTooltipText:
                            (root.selectedRecord.description || root.selectedRecord.category
                             || softwareModel.scanStatus).split(/\r?\n/)[0]
                        property bool fullDescriptionTooltipVisible:
                            detailHeaderCompactDescriptionHover.hovered && truncated
                        text: fullDescriptionTooltipText
                        color: root.mutedInk
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                        height: 14
                        width: parent.width
                        Accessible.name: fullDescriptionTooltipText
                        Accessible.description: truncated
                            ? "说明已截断；悬停可查看完整内容。" : fullDescriptionTooltipText
                        EvidenceToolTip {
                            visible: parent.fullDescriptionTooltipVisible
                            text: parent.fullDescriptionTooltipText
                            delay: 450
                        }
                        HoverHandler {
                            id: detailHeaderCompactDescriptionHover
                            objectName: "detailHeaderCompactDescriptionHover"
                        }
                    }
                    Row {
                        spacing: 5
                        Rectangle {
                            visible: !!root.selectedRecord.category
                            width: Math.min(120, categoryLabel.implicitWidth + 16)
                            height: 18; radius: 9; color: (root.darkMode ? root.nightInset : "#f0e7ff")
                            LiteralText {
                                id: categoryLabel
                                anchors.centerIn: parent
                                text: root.visualReferenceMode
                                      && (root.selectedRecord.category === "AI Agent / CLI"
                                          || root.selectedRecord.category === "AI Agent CLI")
                                      ? "AI Agent" : root.selectedRecord.category || ""
                                color: root.violet
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }
                        Rectangle {
                            visible: !!root.selectedRecord.scope
                            width: 74; height: 18; radius: 9
                            color: root.visualReferenceMode ? (root.darkMode ? root.nightInset : "#e5efff") : (root.darkMode ? root.nightInset : "#e9f2ff")
                            LiteralText {
                                anchors.centerIn: parent
                                text: root.visualReferenceMode && root.selectedInstances.length > 1
                                      ? "多实例" : root.selectedRecord.scope || ""
                                color: "#4c73c9"
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }
                        Rectangle {
                            objectName: "detailHeaderCompactStatusPill"
                            visible: !!root.selectedRecord.displayName
                            width: Math.min(90, compactHeaderStatusLabel.implicitWidth + 12)
                            height: 18; radius: 9
                            color: root.detailUpdateStatusBackground(root.selectedRecord)
                            LiteralText {
                                id: compactHeaderStatusLabel
                                objectName: "detailHeaderCompactStatus"
                                anchors.centerIn: parent
                                text: root.detailHeaderCheckLabel(root.selectedRecord)
                                color: root.detailUpdateStatusInk(root.selectedRecord)
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }
                    }
                }
            }

            Item { width: 1; height: root.height < 800 ? 0 : 9 }

            TabBar {
                id: detailTabs
                objectName: "detailTabs"
                width: parent.width
                height: root.ultraCompactDetail ? 24 : root.height < 800 ? 28 : 34
                background: Rectangle { color: "transparent" }
                contentItem: ListView {
                    objectName: "detailTabsNativeContent"
                    model: detailTabs.contentModel
                    currentIndex: detailTabs.currentIndex
                    spacing: detailTabs.spacing
                    orientation: ListView.Horizontal
                    boundsBehavior: Flickable.StopAtBounds
                    flickableDirection: Flickable.AutoFlickIfNeeded
                    snapMode: ListView.SnapToItem
                    highlight: Item {}
                }
                currentIndex: root.detailTabIndex
                onCurrentIndexChanged: {
                    if (root.detailTabIndex !== currentIndex)
                        root.detailTabIndex = currentIndex
                }

                Connections {
                    target: root
                    function onDetailTabIndexChanged() {
                        if (detailTabs.currentIndex !== root.detailTabIndex)
                            detailTabs.currentIndex = root.detailTabIndex
                    }
                }

                Repeater {
                    model: ["概览", "安装实例", "来源与信任", "更新计划", "历史与诊断"]
                    delegate: TabButton {
                        required property string modelData
                        required property int index
                        objectName: "detailTab_" + index
                        implicitWidth: detailTabs.width * [60, 100, 108, 96, 104][index] / 468
                        implicitHeight: detailTabs.height
                        padding: 2
                        Accessible.name: modelData
                        Accessible.description: index === root.detailTabIndex
                            ? "当前详情页"
                            : "切换到" + modelData + "详情页"
                        onClicked: root.detailTabIndex = index
                        Keys.onReturnPressed: event => {
                            root.detailTabIndex = index
                            event.accepted = true
                        }
                        Keys.onEnterPressed: event => {
                            root.detailTabIndex = index
                            event.accepted = true
                        }
                        background: Item {
                            Rectangle {
                                anchors.fill: parent
                                anchors.bottomMargin: 2
                                radius: 14
                                color: parent.parent.checked ? (root.darkMode ? root.nightSurface : "#bfffffff")
                                    : parent.parent.hovered ? (root.darkMode ? root.nightSurface : "#66f5f7ff") : "transparent"
                                border.width: parent.parent.activeFocus ? 1 : 0
                                border.color: root.indigo
                                Behavior on color {
                                    ColorAnimation { duration: root.reducedMotion ? 0 : 115 }
                                }
                            }
                            Rectangle {
                                objectName: "detailTabUnderline_" + index
                                anchors.bottom: parent.bottom
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: parent.parent.checked ? Math.min(34, parent.width - 16) : 0
                                height: 3
                                radius: 2
                                color: root.indigo
                                Behavior on width {
                                    NumberAnimation { duration: root.reducedMotion ? 0 : 150; easing.type: Easing.OutCubic }
                                }
                            }
                        }
                        contentItem: LiteralText {
                            text: modelData
                            color: index === root.detailTabIndex ? root.indigo : root.mutedInk
                            font.pixelSize: root.detailRoomyTypography ? 14 : 12
                            font.bold: index === root.detailTabIndex
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: root.line }
            Item { width: 1; height: 1 }

            Flickable {
                id: detailContentScroll
                objectName: "detailContentScroll"
                width: parent.width
                height: Math.max(0, parent.height - y
                    - (detailEvidenceFooter.visible ? detailEvidenceFooter.height + parent.spacing : 0))
                contentWidth: width
                contentHeight: detailContentColumn.implicitHeight
                flickableDirection: Flickable.VerticalFlick
                boundsBehavior: Flickable.StopAtBounds
                clip: true
                Accessible.name: "软件详情内容"
                Accessible.description: contentHeight > height
                    ? "详情内容可在此区域内滚动，页面顶部和底部软件列表保持可见。"
                    : "详情内容在可视区域内完整显示。"

                function revealFocusedControl() {
                    const target = root.activeFocusItem
                    if (!visible || !detailPanel.enabled || height <= 0
                            || !target || !target.visible)
                        return
                    let ancestor = target.parent
                    while (ancestor && ancestor !== detailContentColumn)
                        ancestor = ancestor.parent
                    if (!ancestor)
                        return
                    const top = target.mapToItem(contentItem, 0, 0).y
                    const bottom = top + target.height
                    let next = contentY
                    if (top < next)
                        next = top
                    else if (bottom > next + height)
                        next = Math.min(top, bottom - height)
                    contentY = Math.max(originY, Math.min(originY + Math.max(0, contentHeight - height), next))
                }
                onHeightChanged: Qt.callLater(revealFocusedControl)
                Connections {
                    target: root
                    enabled: detailPanel.enabled
                    function onActiveFocusItemChanged() {
                        Qt.callLater(detailContentScroll.revealFocusedControl)
                    }
                }

                ScrollBar.vertical: ScrollBar {
                    objectName: "detailContentScrollBar"
                    policy: detailContentScroll.contentHeight > detailContentScroll.height
                        ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                    width: 5
                    active: hovered || pressed
                    background: Rectangle { color: "transparent" }
                    contentItem: Rectangle {
                        objectName: "detailContentScrollThumb"
                        radius: width / 2
                        color: parent.pressed ? "#8c5bff"
                             : parent.hovered ? "#72b9f4" : "#806f89d8"
                        Behavior on color {
                            ColorAnimation { duration: root.reducedMotion ? 0 : 120 }
                        }
                    }
                }

                Column {
                    id: detailContentColumn
                    objectName: "detailContentColumn"
                    width: Math.max(0, detailContentScroll.width
                        - (detailContentScroll.contentHeight > detailContentScroll.height ? 8 : 0))
                    height: implicitHeight
                    spacing: root.ultraCompactDetail ? 4 : root.height < 800 ? 6 : 8

            Column {
                visible: root.detailTabIndex === 0
                width: parent.width
                spacing: 8
                Rectangle {
                    width: parent.width
                    height: root.height < 800 ? 58 : 76
                    radius: 14
                    color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                    border.color: (root.darkMode ? root.nightInset : "#d4def4")
                    Row {
                        anchors.fill: parent
                        anchors.margins: 12
                        spacing: 18
                        Column {
                            width: (parent.width - 36) / 3
                            LiteralText { text: "本机版本"; color: root.mutedInk; font.pixelSize: 10 }
                            LiteralText { text: root.selectedRecord.currentVersion || "未登记"; color: root.ink; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; width: parent.width }
                        }
                        Column {
                            width: (parent.width - 36) / 3
                            LiteralText { text: "渠道候选 / 检查状态"; color: root.mutedInk; font.pixelSize: 10 }
                            LiteralText {
                                objectName: "detailOverviewCandidateEvidence"
                                width: parent.width
                                text: root.visualReferenceMode ? root.selectedRecord.latestVersion || "未检查"
                                    : root.instanceUpdateCheckLabel(root.selectedRecord)
                                color: root.detailUpdateStatusInk(root.selectedRecord)
                                font.pixelSize: 13
                                font.bold: true
                                elide: Text.ElideMiddle
                                Accessible.name: text
                                EvidenceToolTip {
                                    visible: overviewCandidateHover.hovered && parent.truncated
                                    text: parent.text
                                }
                                HoverHandler { id: overviewCandidateHover }
                            }
                        }
                        Column {
                            width: (parent.width - 36) / 3
                            LiteralText { text: "安装范围"; color: root.mutedInk; font.pixelSize: 10 }
                            LiteralText { text: root.selectedRecord.scope || "未登记"; color: root.ink; font.pixelSize: 13; font.bold: true; elide: Text.ElideRight; width: parent.width }
                        }
                    }
                }
                LiteralText {
                    width: parent.width
                    text: root.selectedRecord.description || root.selectedRecord.detailLine || "没有更多已读取的条目说明。"
                    color: root.mutedInk
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                }
                Rectangle {
                    objectName: "detailOverviewEvidenceCard"
                    visible: !root.visualReferenceMode
                    width: parent.width
                    height: root.height < 800 ? 104 : 112
                    radius: 12
                    color: (root.darkMode ? root.nightSurface : "#eaf7fbf7")
                    border.color: (root.darkMode ? root.nightInset : "#cbdcf0")
                    Column {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 6
                        LiteralText {
                            text: "本机扫描证据"
                            color: root.ink
                            font.pixelSize: 12
                            font.bold: true
                        }
                        Row {
                            width: parent.width
                            spacing: 16
                            Column {
                                width: (parent.width - 16) / 2
                                LiteralText { text: "管理器身份"; color: root.mutedInk; font.pixelSize: 10 }
                                LiteralText {
                                    objectName: "detailOverviewManagerEvidence"
                                    width: parent.width
                                    text: root.selectedRecord.identityManager || "未知"
                                    color: root.ink
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                            Column {
                                width: (parent.width - 16) / 2
                                LiteralText { text: "软件分类"; color: root.mutedInk; font.pixelSize: 10 }
                                LiteralText {
                                    objectName: "detailOverviewCategoryEvidence"
                                    width: parent.width
                                    text: root.selectedRecord.category || "未知"
                                    color: root.ink
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        Row {
                            width: parent.width
                            spacing: 16
                            Column {
                                width: (parent.width - 16) / 2
                                LiteralText { text: "关联记录"; color: root.mutedInk; font.pixelSize: 10 }
                                LiteralText {
                                    objectName: "detailOverviewInstanceEvidence"
                                    width: parent.width
                                    text: root.selectedInstances.length > 0
                                        ? root.selectedInstances.length + " 条当前记录" : "未知"
                                    color: root.ink
                                    font.pixelSize: 11
                                    elide: Text.ElideRight
                                }
                            }
                            Column {
                                width: (parent.width - 16) / 2
                                LiteralText { text: "候选检查时间（UTC）"; color: root.mutedInk; font.pixelSize: 10 }
                                LiteralText {
                                    objectName: "detailOverviewCheckTimeEvidence"
                                    width: parent.width
                                    text: root.selectedRecord.updateCheckedAtUtc
                                        || "尚未记录"
                                    color: root.ink
                                    font.pixelSize: 11
                                    elide: Text.ElideMiddle
                                }
                            }
                        }
                    }
                }
            }

            Row {
                visible: root.detailTabIndex === 1
                width: parent.width
                LiteralText {
                    objectName: "detailInstanceComparisonTitle"
                    Accessible.name: text
                    Accessible.description: root.updateCheckSummaryForInstances(root.selectedInstances)
                    EvidenceToolTip {
                        visible: !root.visualReferenceMode && instanceSummaryHover.hovered
                        text: parent.Accessible.description
                    }
                    HoverHandler { id: instanceSummaryHover }
                    width: Math.max(120, parent.width - (root.comparisonHeaderToolbarVisible ? 272 : 132))
                    text: root.visualReferenceMode ? "安装实例比较"
                        : root.compareMode || root.selectedInstances.length > 1
                            ? "安装实例比较 · " + root.selectedInstances.length
                            : "已发现的本机实例 · " + root.selectedInstances.length
                    color: root.ink
                    font.pixelSize: 16
                    font.bold: true
                    elide: Text.ElideRight
                }
                Row {
                    objectName: "detailComparisonHeaderToolbar"
                    visible: root.comparisonHeaderToolbarVisible
                    width: visible ? 272 : 0
                    height: 30
                    spacing: 6
                    DetailPillButton {
                        objectName: "detailComparisonDifferencesButton"
                        width: 86; height: 30; text: "差异优先"
                        leftPadding: 6; rightPadding: 6
                        highlighted: true
                        enabled: !root.visualReferenceMode && root.selectedInstances.length > 1
                        Accessible.description: "只读比较；未知、过期和不可比较字段保留。"
                        onClicked: { root.comparisonViewMode = "differences"; root.compareMode = true }
                    }
                    DetailPillButton {
                        objectName: "detailComparisonFullMatrixButton"
                        width: 82; height: 30; text: "完整矩阵"
                        leftPadding: 6; rightPadding: 6
                        enabled: !root.visualReferenceMode && root.selectedInstances.length > 1
                        Accessible.description: "打开完整字段矩阵；不会发起检查或更新。"
                        onClicked: { root.comparisonViewMode = "full"; root.compareMode = true }
                    }
                    LiteralText {
                        objectName: "detailComparisonFilterCount"
                        width: 50; height: 30
                        text: root.visualReferenceMode ? "筛选 2"
                            : "筛选" + (root.comparisonCategory === "all" ? "" : " 1")
                        color: root.indigo
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                    DetailPillButton {
                        id: headerComparisonFilterButton
                        objectName: "detailComparisonFilterButton"
                        width: 36; height: 24
                        leftPadding: 0; rightPadding: 0
                        anchors.verticalCenter: parent.verticalCenter
                        enabled: !root.visualReferenceMode && root.selectedInstances.length > 1
                        text: "⌄"
                        Accessible.name: "筛选安装实例比较字段"
                        onClicked: headerComparisonCategoryMenu.open()
                        background: Rectangle {
                            radius: height / 2
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: headerComparisonFilterButton.down ? "#5539e5" : "#7652ff" }
                                GradientStop { position: 1; color: headerComparisonFilterButton.hovered ? "#65d8ff" : "#3d9aff" }
                            }
                            border.width: headerComparisonFilterButton.activeFocus ? 2 : 1
                            border.color: headerComparisonFilterButton.activeFocus ? root.indigo : "#a9d9ff"
                        }
                        contentItem: LiteralText {
                            text: headerComparisonFilterButton.text
                            color: "white"
                            font.pixelSize: 13
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        Menu {
                            id: headerComparisonCategoryMenu
                            objectName: "detailComparisonCategoryMenu"
                            y: parent.height
                            popupType: Popup.Item
                            enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: root.reducedMotion ? 0 : 120 } }
                            exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: root.reducedMotion ? 0 : 100 } }
                            Repeater {
                                model: root.comparisonCategories
                                MenuItem {
                                    required property var modelData
                                    objectName: "detailComparisonCategory_" + modelData.key
                                    text: modelData.label
                                    checkable: true
                                    checked: root.comparisonCategory === modelData.key
                                    onTriggered: {
                                        root.comparisonCategory = modelData.key
                                        root.comparisonViewMode = "differences"
                                        root.compareMode = true
                                    }
                                }
                            }
                        }
                    }
                }
                DetailPillButton {
                    objectName: "compareModeToggle"
                    visible: !root.visualReferenceMode && !root.comparisonHeaderToolbarVisible
                    width: root.selectedInstances.length > 1 ? 126 : 104
                    height: 30
                    padding: 4
                    text: root.selectedInstances.length > 1
                        ? (root.compareMode ? "返回实例列表" : "比较安装实例")
                        : "仅 1 个实例"
                    enabled: root.selectedInstances.length > 1
                    highlighted: enabled && root.compareMode
                    Accessible.name: enabled ? text : "实例比较需要至少两个安装实例"
                    ToolTip.visible: !enabled && hovered
                    ToolTip.text: "当前只读取到一个本机实例；比较功能需要至少两个实例。"
                    onClicked: {
                        if (!root.compareMode) root.comparisonViewMode = "differences"
                        root.compareMode = !root.compareMode
                    }
                }
            }

            Column {
                objectName: "detailUpdateCheckSection"
                visible: root.detailTabIndex === 1 && !root.compareMode
                width: parent.width
                // childrenRect also sees the fixed-height hidden manager cards
                // parked at (0, 0), which reserves a blank region for ordinary
                // instances. The Column's implicit size follows visible items.
                height: implicitHeight
                spacing: root.ultraCompactDetail ? 4 : root.height < 800 ? 8 : 6
                LiteralText {
                    objectName: "updateCheckSummary"
                    // Wide instance cards already show each check state; keep
                    // their aggregate available on the section heading.
                    visible: !root.visualReferenceMode && !root.detailRoomyTypography
                    width: parent.width
                    text: root.updateCheckSummaryForInstances(root.selectedInstances)
                    color: root.mutedInk
                    font.pixelSize: root.detailRoomyTypography ? 12 : 11
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Rectangle {
                    objectName: "miseUpdateCheckCard"
                    visible: !root.compareMode && !root.visualReferenceMode
                             && root.selectedRecord.identityManager === "mise"
                    width: parent.width
                    height: 140
                    radius: 14
                    color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                    border.color: (root.darkMode ? root.nightInset : "#d4def4")
                    Column {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 4
                        LiteralText {
                            text: "mise 实例只读更新检查"
                            color: root.ink
                            font.pixelSize: 11
                            font.bold: true
                        }
                        LiteralText {
                            width: parent.width
                            text: "%1 · 已装 %2 · 请求 %3"
                                    .arg(root.selectedRecord.identityPackageId || "工具未知")
                                    .arg(root.selectedRecord.currentVersion || "版本未知")
                                    .arg(root.selectedRecord.channel || "渠道未知")
                            color: root.mutedInk
                            font.pixelSize: 9
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            width: parent.width
                            text: "配置来源 · " + (root.selectedRecord.origin || "未提供")
                            color: root.mutedInk
                            font.pixelSize: 9
                            elide: Text.ElideMiddle
                        }
                        LiteralText {
                            objectName: "miseUpdateCheckState"
                            width: parent.width
                            text: root.miseCheckEligibility(root.selectedRecord,
                                                            root.selectedInstances).length
                                  ? root.miseCheckEligibility(root.selectedRecord,
                                                              root.selectedInstances)
                                  : (root.selectedRecord.coreUpdateStatus === "candidate"
                                         ? "本次观测到候选版本 %1 · 来源时效 %2"
                                               .arg(root.selectedRecord.latestVersion)
                                               .arg(root.selectedRecord.updateFreshness === "fresh"
                                                    ? "新鲜"
                                                    : root.selectedRecord.updateFreshness === "stale"
                                                        ? "可能过期" : "未知")
                                         : (root.selectedRecord.coreUpdateStatus === "unavailable"
                                                ? "检查不可用；原因见状态详情。"
                                                : "尚未查询；时效未知不代表软件已是最新。"))
                            color: root.selectedRecord.coreUpdateStatus === "candidate"
                                   ? root.mint : root.mutedInk
                            font.pixelSize: 9
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 5
                            MotionButton {
                                objectName: "miseCheckSingleInstanceButton"
                                Layout.preferredWidth: 128
                                Accessible.name: "只读检查当前选中的 mise 工具"
                                enabled: !softwareModel.scanRunning
                                         && root.miseCheckEligibility(root.selectedRecord,
                                                                      root.selectedInstances).length === 0
                                text: softwareModel.scanRunning
                                      ? "检查进行中" : "只读检查此工具"
                                onClicked: {
                                    root.miseCheckPending = true
                                    if (softwareModel.checkMiseInstanceForUpdates(
                                                root.selectedRecord.instanceId)) {
                                        root.miseUpdateCheckMessage = "正在只读检查当前选中的 mise 工具。"
                                    } else {
                                        root.miseCheckPending = false
                                        root.miseUpdateCheckMessage = softwareModel.scanStatus
                                    }
                                }
                            }
                            LiteralText {
                                objectName: "miseUpdateCheckMessage"
                                Layout.fillWidth: true
                                text: root.miseUpdateCheckMessage
                                color: root.mutedInk
                                font.pixelSize: 8
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
                Rectangle {
                    objectName: "uvUpdateCheckCard"
                    visible: !root.compareMode && !root.visualReferenceMode
                             && root.selectedRecord.identityManager === "uv"
                    width: parent.width
                    height: 170
                    radius: 14
                    color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                    border.color: (root.darkMode ? root.nightInset : "#d4def4")
                    Column {
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 4
                        LiteralText {
                            text: "独立 uv 工具只读候选检查"
                            color: root.ink
                            font.pixelSize: 11
                            font.bold: true
                        }
                        LiteralText {
                            width: parent.width
                            text: "%1 · 已装 %2%3"
                                    .arg(root.selectedRecord.identityPackageId || "工具未知")
                                    .arg(root.selectedRecord.currentVersion || "版本未知")
                                    .arg(root.selectedRecord.installedVersionSpecifier
                                         ? " · 约束 " + root.selectedRecord.installedVersionSpecifier : "")
                            color: root.mutedInk
                            font.pixelSize: 9
                            elide: Text.ElideRight
                        }
                        LiteralText {
                            objectName: "uvUpdateSource"
                            width: parent.width
                            text: root.selectedRecord.updateSourceUri
                                    ? "本次查询来源 · %1 · %2 · 历史安装来源 %3"
                                          .arg(root.selectedRecord.updateSource || "未知")
                                          .arg(root.selectedRecord.updateSourceUri)
                                          .arg(root.selectedRecord.historicalInstallSourceState === "user_confirmed"
                                               ? "用户确认"
                                               : root.selectedRecord.historicalInstallSourceState === "manager_metadata_observed"
                                                   ? "管理器元数据" : "未知")
                                    : "候选查询目标 · https://pypi.org/simple · 尚未查询 · 历史安装来源未知"
                            color: root.mutedInk
                            font.pixelSize: 9
                            wrapMode: Text.Wrap
                        }
                        LiteralText {
                            objectName: "uvUpdateCheckState"
                            width: parent.width
                            text: root.uvCheckEligibility(root.selectedRecord,
                                                          root.selectedInstances).length
                                  ? root.uvCheckEligibility(root.selectedRecord,
                                                            root.selectedInstances)
                                  : root.uvCheckResultText(root.selectedRecord)
                            color: root.selectedRecord.coreUpdateStatus === "candidate"
                                   ? root.mint : root.mutedInk
                            font.pixelSize: 9
                            wrapMode: Text.Wrap
                        }
                        LiteralText {
                            objectName: "uvUpdateCheckTimestamp"
                            width: parent.width
                            text: root.selectedRecord.updateCheckedAtUtc
                                    ? "检查时间 · " + root.selectedRecord.updateCheckedAtUtc
                                    : "检查时间 · 尚未查询"
                            color: root.mutedInk
                            font.pixelSize: 8
                            elide: Text.ElideRight
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 5
                            MotionButton {
                                objectName: "uvCheckSingleInstanceButton"
                                Layout.preferredWidth: 128
                                Accessible.name: "只读检查当前选中的 uv 工具"
                                enabled: !softwareModel.scanRunning
                                         && root.uvCheckEligibility(root.selectedRecord,
                                                                    root.selectedInstances).length === 0
                                text: softwareModel.scanRunning ? "检查进行中" : "只读检查此工具"
                                onClicked: {
                                    root.uvCheckPending = true
                                    if (softwareModel.checkUvInstanceForUpdates(
                                                root.selectedRecord.instanceId)) {
                                        root.uvUpdateCheckMessage = "正在检查当前选中的 uv 工具。"
                                    } else {
                                        root.uvCheckPending = false
                                        root.uvUpdateCheckMessage = softwareModel.scanStatus
                                    }
                                }
                            }
                            LiteralText {
                                objectName: "uvUpdateCheckMessage"
                                Layout.fillWidth: true
                                text: root.uvUpdateCheckMessage
                                color: root.mutedInk
                                font.pixelSize: 8
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
                Repeater {
                    model: root.selectedInstances
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        objectName: "instanceRow_" + index
                        property bool selected: index === root.selectedInstanceIndex
                        property bool hovered: instanceRowHover.hovered
                        width: parent.width
                        height: root.ultraCompactDetail ? 54 : root.height < 800 ? 56 : 80
                        radius: 14
                        color: root.visualReferenceMode ? (root.darkMode ? root.nightSurface : "#f7f9ffff")
                            : hovered ? (root.darkMode ? root.nightSurface : "#ddf8f6ff")
                            : selected ? (root.darkMode ? root.nightSurface : "#d8fbfdff") : (root.darkMode ? root.nightSurface : "#ccf0f2fd")
                        border.color: root.visualReferenceMode ? (root.darkMode ? root.nightInset : "#e9edfb")
                            : hovered ? "#b9c6f3"
                            : selected ? (root.darkMode ? root.nightInset : "#cdd6f2") : (root.darkMode ? root.nightInset : "#d4def4")
                        scale: hovered && !root.reducedMotion ? 1.004 : 1
                        Behavior on color {
                            ColorAnimation { duration: root.reducedMotion ? 0 : 130 }
                        }
                        Behavior on border.color {
                            ColorAnimation { duration: root.reducedMotion ? 0 : 130 }
                        }
                        Behavior on scale {
                            NumberAnimation { duration: root.reducedMotion ? 0 : 130; easing.type: Easing.OutCubic }
                        }
                        HoverHandler {
                            id: instanceRowHover
                            cursorShape: Qt.PointingHandCursor
                        }
                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: root.detailRoomyTypography ? 20 : 12
                            anchors.rightMargin: 11
                            anchors.topMargin: root.ultraCompactDetail ? 3 : root.height < 800 ? 5 : 11
                            anchors.bottomMargin: root.ultraCompactDetail ? 3 : root.height < 800 ? 5 : 11
                            spacing: 9
                            ManagerIdentityBadge {
                                id: instanceManagerBadge
                                objectName: "detailInstanceManagerBadge_" + index
                                glyphObjectName: "detailInstanceManualPackageGlyph_" + index
                                managerId: String(modelData.identityManager || "")
                                useNpmWordmark: root.currentPageId === "workbench"
                                markSize: root.width >= 1440 ? 30 : root.width < 1024 ? 24 : 32
                                slotSize: root.width >= 1440 ? 42 : root.width < 1024 ? 24 : 32
                                anchors.verticalCenter: parent.verticalCenter
                            }
                            Column {
                                width: Math.max(70, parent.width - instanceManagerBadge.width
                                                - instanceScopeColumn.width - 51)
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                LiteralText {
                                    id: detailInstanceSourceLabel
                                    objectName: "detailInstanceSource_" + index
                                    text: root.visualReferenceMode
                                        ? modelData.source || "参考来源未知"
                                        : root.managerIdentityLabel(modelData.identityManager)
                                        !== "未知"
                                        ? root.managerIdentityLabel(modelData.identityManager)
                                        : modelData.source || "来源未登记"
                                    color: root.ink
                                    font.pixelSize: root.detailRoomyTypography ? 14 : 12
                                    font.bold: true
                                    width: parent.width
                                    elide: Text.ElideRight
                                    EvidenceToolTip {
                                        visible: sourceNameHover.hovered && parent.truncated
                                        text: parent.text
                                        delay: 450
                                    }
                                    HoverHandler { id: sourceNameHover }
                                    Accessible.name: text
                                    Accessible.description:
                                        "管理器身份；来源配置与信任证据见“来源与信任”标签。"
                                }
                                Row {
                                    width: parent.width
                                    spacing: root.detailRoomyTypography ? 6 : 4
                                    LiteralText {
                                        id: instanceCurrentVersionCaption
                                        objectName: "detailInstanceCurrentVersionLabel_" + index
                                        text: "当前版本"
                                        color: root.mutedInk
                                        font.pixelSize: root.detailRoomyTypography ? 12 : 10
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    LiteralText {
                                        id: instanceCurrentVersionText
                                        objectName: "detailInstanceVersion_" + index
                                        text: modelData.currentVersion || "未登记"
                                        width: Math.min(implicitWidth, Math.max(0,
                                            parent.width - instanceCurrentVersionCaption.width
                                            - instanceVersionStatusBadge.width
                                            - (instanceVersionSeparator.visible
                                                ? instanceVersionSeparator.width + parent.spacing : 0)
                                            - parent.spacing * 2))
                                        elide: Text.ElideMiddle
                                        Accessible.name: text
                                        EvidenceToolTip {
                                            visible: instanceVersionHover.hovered && parent.truncated
                                            text: parent.text
                                            delay: 450
                                        }
                                        HoverHandler { id: instanceVersionHover }
                                        color: root.ink; font.pixelSize: root.detailRoomyTypography ? 13 : 11; font.bold: true; anchors.verticalCenter: parent.verticalCenter
                                    }
                                    LiteralText {
                                        id: instanceVersionSeparator
                                        objectName: "detailInstanceUpdateSeparator_" + index
                                        visible: root.visualReferenceMode
                                                 && modelData.status === "可更新"
                                                 && !!modelData.latestVersion
                                        text: "+"
                                        color: root.ink
                                        font.pixelSize: root.detailRoomyTypography ? 13 : 11
                                        font.bold: true
                                        anchors.verticalCenter: parent.verticalCenter
                                    }
                                    Rectangle {
                                        id: instanceVersionStatusBadge
                                        width: Math.min(132, Math.max(58, instanceStatus.implicitWidth + 14))
                                        height: 18; radius: 9
                                        color: !root.visualReferenceMode ? root.detailUpdateStatusBackground(modelData)
                                            : root.visualReferenceMode && modelData.status === "需手动确认" ? (root.darkMode ? root.nightSurface : "#edf0f8") : (root.darkMode ? root.nightInset : "#e6f5ee")
                                        LiteralText {
                                            id: instanceStatus
                                            objectName: "detailInstanceStatus_" + index
                                            anchors.centerIn: parent
                                            text: root.visualReferenceMode
                                                  && modelData.status === "可更新"
                                                  && !!modelData.latestVersion
                                                ? "可更新 → " + modelData.latestVersion
                                                : root.visualReferenceMode ? modelData.status
                                                : root.instanceUpdateCheckLabel(modelData)
                                            width: parent.width - 14
                                            elide: Text.ElideMiddle
                                            horizontalAlignment: Text.AlignHCenter
                                            Accessible.name: text
                                            EvidenceToolTip {
                                                visible: candidateStatusHover.hovered && parent.truncated
                                                text: parent.text
                                                delay: 450
                                            }
                                            HoverHandler { id: candidateStatusHover }
                                            color: !root.visualReferenceMode
                                                ? root.detailUpdateStatusInk(modelData)
                                                : root.visualReferenceMode && modelData.status === "需手动确认" ? root.mutedInk : root.mint
                                            font.pixelSize: root.detailRoomyTypography ? 12 : 9; font.bold: true
                                        }
                                    }
                                }
                                LiteralText {
                                    id: detailInstancePathText
                                    objectName: "detailInstancePath_" + index
                                    visible: true
                                    property string fullDetailText:
                                        modelData.detailLine || "来源未提供更多实例信息"
                                    property string fullDetailTooltipText: fullDetailText
                                    property bool fullDetailTooltipVisible:
                                        detailInstancePathHover.hovered && truncated
                                    text: fullDetailText
                                    Accessible.name: fullDetailText
                                    Accessible.description: truncated
                                        ? "安装信息已截断；悬停可查看完整路径。"
                                        : fullDetailText
                                    readonly property alias evidenceToolTip: detailPathEvidenceTip
                                    EvidenceToolTip {
                                        id: detailPathEvidenceTip
                                        visible: parent.fullDetailTooltipVisible
                                        text: parent.fullDetailTooltipText
                                        delay: 450
                                    }
                                    color: root.mutedInk
                                    font.pixelSize: root.detailRoomyTypography ? 12 : 9
                                    elide: Text.ElideMiddle
                                    width: parent.width
                                    HoverHandler {
                                        id: detailInstancePathHover
                                        cursorShape: Qt.PointingHandCursor
                                    }
                                }
                            }
                            Column {
                                id: instanceScopeColumn
                                width: root.detailRoomyTypography ? 78 : 68
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 4
                                LiteralText {
                                    id: detailInstanceScopeLabel
                                    objectName: "detailInstanceSourceContext_" + index
                                    readonly property string scopeIdentityLabel:
                                        root.identityScopeLabel(modelData.identityScope)
                                    readonly property string fullScopeText:
                                        modelData.scope || scopeIdentityLabel || "范围未登记"
                                    readonly property alias evidenceTooltip: scopeTooltip
                                    text: scopeIdentityLabel.length && scopeTextMetrics.advanceWidth > width
                                        ? scopeIdentityLabel : fullScopeText
                                    color: root.mutedInk
                                    font.pixelSize: root.detailRoomyTypography ? 13 : 10
                                    elide: Text.ElideRight
                                    width: parent.width
                                    Accessible.name: "安装范围：" + fullScopeText
                                    Accessible.description: fullScopeText
                                    TextMetrics {
                                        id: scopeTextMetrics
                                        font: detailInstanceScopeLabel.font
                                        text: detailInstanceScopeLabel.fullScopeText
                                    }
                                    EvidenceToolTip {
                                        id: scopeTooltip
                                        visible: scopeHover.hovered && (parent.truncated
                                            || parent.text !== parent.fullScopeText)
                                        text: parent.fullScopeText
                                    }
                                    HoverHandler { id: scopeHover }
                                }
                                Row {
                                    width: parent.width
                                    spacing: 3
                                    LiteralText {
                                        objectName: "detailInstanceScopeEvidence_" + index
                                        visible: root.visualReferenceMode
                                                 && modelData.scope === "用户级"
                                        text: "PATH 命中"
                                        color: root.mutedInk
                                        font.pixelSize: root.detailRoomyTypography ? 12 : 9
                                        elide: Text.ElideRight
                                    }
                                    Rectangle {
                                        objectName: "detailInstancePathHitMark_" + index
                                        visible: root.visualReferenceMode
                                                 && modelData.scope === "用户级"
                                        width: 9
                                        height: 9
                                        radius: width / 2
                                        color: "#8755f6"
                                        anchors.verticalCenter: parent.verticalCenter
                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 3
                                            height: 3
                                            radius: width / 2
                                            color: (root.darkMode ? root.nightSurface : "#ffffff")
                                        }
                                    }
                                    Rectangle {
                                        objectName: "detailInstanceScopeSwitchArtwork_" + index
                                        visible: root.visualReferenceMode
                                                 && modelData.scope !== "用户级"
                                        width: 32
                                        height: 16
                                        radius: 8
                                        color: (root.darkMode ? root.nightInset : "#c8d1e5")
                                        Accessible.ignored: true
                                        Rectangle {
                                            anchors.left: parent.left
                                            anchors.leftMargin: 2
                                            anchors.verticalCenter: parent.verticalCenter
                                            width: 12
                                            height: 12
                                            radius: 6
                                            color: "#8895b1"
                                        }
                                    }
                                }
                            }
                            LiteralText { text: "›"; anchors.verticalCenter: parent.verticalCenter; color: root.indigo; font.pixelSize: 20; font.bold: true }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                root.selectedInstanceIndex = index
                                root.syncFlatpakPlanSelection()
                            }
                        }
                    }
                }
            }

            Rectangle {
                objectName: "singleInstanceEmptyCard"
                visible: root.detailTabIndex === 1 && !root.compareMode
                         && root.selectedInstances.length === 0 && !!root.selectedRecord.displayName
                width: parent.width
                height: root.height < 800 ? 54 : 64
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 4
                    LiteralText {
                        text: "本次扫描未关联到本机安装实例"
                        color: root.ink
                        font.pixelSize: root.detailRoomyTypography ? 14 : 12
                        font.bold: true
                    }
                    LiteralText {
                        width: parent.width
                        text: "本机来源、安装版本和实例比较结果保持未知。"
                        color: root.mutedInk
                        font.pixelSize: root.detailRoomyTypography ? 12 : 11
                        wrapMode: Text.Wrap
                    }
                }
            }

            Rectangle {
                objectName: "singleInstanceSnapshotScopeCard"
                visible: root.detailTabIndex === 1 && !root.compareMode
                         && root.selectedInstances.length === 1
                         && !!root.selectedRecord.softwareId
                         && root.selectedInstanceHasStableIdentity()
                         && root.height >= 680 && !root.visualReferenceMode
                width: parent.width
                height: root.height < 800 ? 48 : 48
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    LiteralText {
                        objectName: "singleInstanceSnapshotScopeTitle"
                        text: "本次扫描未发现其他同名安装实例"
                        color: root.ink
                        font.pixelSize: root.detailRoomyTypography ? 14 : 12
                        font.bold: true
                    }
                    LiteralText {
                        objectName: "singleInstanceSnapshotScopeEvidence"
                        width: parent.width
                        text: "仅覆盖当前扫描结果；未检查或不可用来源可能未包含。"
                        color: root.mutedInk
                        font.pixelSize: root.detailRoomyTypography ? 12 : 10
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                    }
                }
            }

            Rectangle {
                objectName: "selectedInstanceInfoCard"
                visible: root.detailTabIndex === 1 && !root.compareMode
                         && root.height >= 680 && !!root.selectedRecord.displayName && !root.visualReferenceMode
                width: parent.width
                height: Math.max(selectedInstanceInfoContent.implicitHeight + 20,
                    root.selectedInstances.length === 1
                        && root.selectedInstanceHasStableIdentity() ? 92
                        : root.selectedInstances.length > 1
                            ? 54 : root.height < 800 ? 68 : 96)
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    id: selectedInstanceInfoContent
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 4
                    Row {
                        width: parent.width
                        LiteralText {
                            objectName: "selectedInstanceInfoTitle"
                            width: parent.width - 64
                            text: root.selectedInstances.length === 1
                                  && root.selectedInstanceHasStableIdentity()
                                ? "本机安装信息"
                                : root.selectedInstances.length > 0
                                    ? "本次检查状态" : "本机安装信息"
                            color: root.ink
                            font.pixelSize: root.detailRoomyTypography ? 14 : 12
                            font.bold: true
                        }
                        LiteralText { text: "只读记录"; color: root.mutedInk; font.pixelSize: root.detailRoomyTypography ? 12 : 10; horizontalAlignment: Text.AlignRight; width: 64 }
                    }
                    LiteralText {
                        id: selectedInstanceSourceEvidence
                        objectName: "selectedInstanceSourceEvidence"
                        visible: root.selectedInstances.length === 0
                                 || (root.selectedInstances.length === 1
                                     && root.selectedInstanceHasStableIdentity())
                        width: parent.width
                        property string fullEvidenceText:
                            root.localInstallEvidenceText(root.selectedInstances.length === 1
                                                          && root.selectedInstanceHasStableIdentity()
                                                          ? root.selectedDetailInstance()
                                                          : root.selectedRecord)
                        text: fullEvidenceText
                        color: root.mutedInk
                        font.pixelSize: root.detailRoomyTypography ? 12 : 10
                        elide: Text.ElideRight
                        Accessible.name: "本机来源、范围与版本"
                        Accessible.description: fullEvidenceText
                        EvidenceToolTip {
                            visible: selectedInstanceSourceHover.hovered && parent.truncated
                            text: parent.fullEvidenceText
                        }
                        HoverHandler { id: selectedInstanceSourceHover }
                    }
                    LiteralText {
                        id: selectedInstancePathEvidence
                        objectName: "selectedInstancePathEvidence"
                        visible: root.selectedInstances.length === 0
                                 || (root.selectedInstances.length === 1
                                     && root.selectedInstanceHasStableIdentity())
                        width: parent.width
                        property string fullEvidenceText:
                            (root.selectedInstances.length === 1
                                && root.selectedInstanceHasStableIdentity()
                                ? root.selectedDetailInstance().detailLine
                                : root.selectedRecord.detailLine)
                            || "当前来源没有提供更细的本机路径信息。"
                        text: fullEvidenceText
                        color: root.mutedInk
                        font.pixelSize: root.detailRoomyTypography ? 12 : 10
                        elide: Text.ElideMiddle
                        Accessible.name: "本机实例位置与身份"
                        Accessible.description: fullEvidenceText
                        EvidenceToolTip {
                            visible: selectedInstancePathHover.hovered && parent.truncated
                            text: parent.fullEvidenceText
                        }
                        HoverHandler { id: selectedInstancePathHover }
                    }
                    LiteralText {
                        objectName: "selectedInstanceUpdateStatus"
                        text: "更新状态：" + (root.selectedRecord.status || "未知")
                        color: root.detailUpdateStatusInk(root.selectedRecord)
                        font.pixelSize: root.detailRoomyTypography ? 12 : 10
                        font.bold: true
                    }
                }
            }

            MotionSurface {
                objectName: "inventoryVersionEvidence"
                visible: routedPage.splitInventory && root.detailTabIndex === 1 && !root.compareMode
                    && !!root.selectedRecord.instanceId && !root.visualReferenceMode
                width: parent.width
                height: evidenceRows.implicitHeight + 24
                radius: 14
                Column {
                    id: evidenceRows
                    x: 14; y: 12
                    width: parent.width - 28
                    spacing: 9
                    LiteralText { text: "版本与核验"; color: root.ink; font.pixelSize: 14; font.bold: true }
                    Row {
                        width: parent.width; spacing: 10
                        Repeater {
                            model: [
                                ["本机版本", root.selectedRecord.currentVersion || "未登记"],
                                ["渠道候选", root.selectedRecord.coreUpdateStatus === "candidate"
                                    ? root.selectedRecord.latestVersion || "缺少版本" : root.selectedRecord.status || "未检查"],
                                ["最后检查", root.selectedRecord.updateCheckedAtUtc
                                    ? root.lastCheckTimeLabel(root.selectedRecord.updateCheckedAtUtc, root.displayClockMs) : "无检查记录"]
                            ]
                            delegate: Column {
                                required property var modelData
                                width: (parent.width - 20) / 3; spacing: 3
                                LiteralText { text: modelData[0]; color: root.mutedInk; font.pixelSize: 11 }
                                LiteralText {
                                    width: parent.width; text: modelData[1]; font.bold: true
                                    font.pixelSize: 13; elide: Text.ElideRight; color: root.ink
                                    EvidenceToolTip { visible: valueHover.hovered && parent.truncated; text: parent.text }
                                    HoverHandler { id: valueHover }
                                }
                            }
                        }
                    }
                    LiteralText {
                        width: parent.width; wrapMode: Text.Wrap; color: root.mutedInk; font.pixelSize: 12
                        text: root.selectedRecord.identityManager === "pacman"
                            ? root.installCheckSummary(root.selectedRecord)
                            : root.updateStatusHint(root.selectedRecord, root.selectedRecord.status)
                    }
                    RowLayout {
                        width: parent.width
                        Repeater {
                            model: [["来源与信任", 2], ["只读计划", 3], ["历史与诊断", 4]]
                            delegate: MotionButton {
                                required property var modelData
                                objectName: "inventoryEvidenceTab_" + modelData[1]
                                Layout.fillWidth: true
                                Layout.preferredWidth: 100
                                text: modelData[0]
                                font.pixelSize: 12
                                highlighted: modelData[1] === 3
                                onClicked: root.detailTabIndex = modelData[1]
                            }
                        }
                    }
                }
            }
            Rectangle {
                objectName: "npmAuthorizationCard"
                visible: root.detailTabIndex === 1 && !root.compareMode
                         && !root.visualReferenceMode
                         && root.npmGlobalIdentity(root.selectedRecord)
                width: parent.width
                height: softwareModel.scanRunning ? 176 : 156
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 5

                    LiteralText {
                        text: "npm 实例只读检查授权"
                        color: root.ink
                        font.pixelSize: 11
                        font.bold: true
                    }
                    LiteralText {
                        width: parent.width
                        text: root.selectedRecord.queryEligible
                              ? "%1 · %2".arg(root.selectedRecord.identityPackageId || "包身份未知")
                                  .arg(root.selectedRecord.queryChannel || "渠道未知")
                              : "当前 Registry 未通过安全校验，不能查询。"
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        width: parent.width
                        text: root.selectedRecord.queryEligible && root.selectedRecord.querySourceUri
                            ? root.selectedRecord.querySourceUri : "Registry：没有通过核对的地址"
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideMiddle
                    }
                    LiteralText {
                        objectName: "npmAuthorizationState"
                        width: parent.width
                        text: {
                            var state = root.npmAuthorizationState(root.selectedRecord)
                            if (!npmAuthorizationStore.ready)
                                return "授权状态不可读取；查询保持关闭。"
                            if (!root.selectedRecord.queryEligible)
                                return "来源未通过安全校验；未授权、未查询。"
                            if (state === "authorized")
                                return "已保存此实例的只读查询授权。"
                            if (state === "stale")
                                return "绑定已变化；旧授权已失效，请重新确认。"
                            return "来源已配置但未授权；更新状态仍未知。"
                        }
                        color: root.npmAuthorizationState(root.selectedRecord) === "authorized"
                               ? root.mint : "#a56b12"
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                    }
                    LiteralText {
                        objectName: "npmAuthorizationConcurrencyNotice"
                        visible: softwareModel.scanRunning
                        width: parent.width
                        text: softwareModel.scanCancelRequested
                              ? "已请求取消；已发出的只读请求会完成，后续请求将停止。"
                              : "扫描期间无法更改授权；可取消后续只读请求。已发出的请求会完成；撤销只影响之后的扫描。"
                        color: "#a56b12"
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                    }
                    LiteralText {
                        width: parent.width
                        text: root.npmAuthorizationMessage.length
                              ? root.npmAuthorizationMessage : npmAuthorizationStore.storageStatus
                        color: root.mutedInk
                        font.pixelSize: 8
                        elide: Text.ElideRight
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        MotionButton {
                            objectName: "npmGrantAuthorizationButton"
                            visible: root.npmAuthorizationState(root.selectedRecord) !== "authorized"
                            enabled: npmAuthorizationStore.ready
                                     && !softwareModel.scanRunning
                                     && !!root.selectedRecord.queryEligible
                                     && !!root.selectedRecord.querySourceUri
                                     && !!root.selectedRecord.querySourceFingerprint
                            text: root.npmAuthorizationState(root.selectedRecord) === "stale"
                                  ? "重新授权" : "批准只读查询"
                            onClicked: npmAuthorizationConfirmDialog.open()
                        }
                        MotionButton {
                            objectName: "npmRevokeAuthorizationButton"
                            visible: root.npmAuthorizationState(root.selectedRecord) === "authorized"
                                     || root.npmAuthorizationState(root.selectedRecord) === "stale"
                            enabled: npmAuthorizationStore.ready && !softwareModel.scanRunning
                            text: "撤销授权"
                            onClicked: {
                                if (npmAuthorizationStore.revoke(root.selectedRecord.instanceId))
                                    root.npmAuthorizationMessage = "此安装实例的授权已撤销。"
                                else
                                    root.npmAuthorizationMessage = npmAuthorizationStore.storageStatus
                            }
                        }
                        MotionButton {
                            objectName: "npmCheckSingleInstanceButton"
                            visible: root.npmAuthorizationState(root.selectedRecord) === "authorized"
                            enabled: !softwareModel.scanRunning
                            text: "只读检查此实例"
                            onClicked: {
                                if (softwareModel.checkNpmInstanceForUpdates(root.selectedRecord.instanceId))
                                    root.npmAuthorizationMessage = "只检查当前实例；未授权的其他 npm 包不会查询。"
                                else
                                    root.npmAuthorizationMessage = softwareModel.scanStatus
                            }
                        }
                    }
                }
            }

            Column {
                id: instanceComparison
                visible: root.detailTabIndex === 1 && root.compareMode
                width: parent.width
                spacing: 6

                Flow {
                    id: comparisonControls
                    objectName: "comparisonControls"
                    width: parent.width
                    spacing: 6
                    DetailPillButton {
                        objectName: "comparisonDifferencesButton"
                        width: 86; height: 30; text: "差异优先"
                        highlighted: root.comparisonViewMode === "differences"
                        onClicked: root.comparisonViewMode = "differences"
                    }
                    DetailPillButton {
                        objectName: "comparisonFullMatrixButton"
                        width: 86; height: 30; text: "完整矩阵"
                        highlighted: root.comparisonViewMode === "full"
                        onClicked: root.comparisonViewMode = "full"
                    }
                    DetailPillButton {
                        objectName: "comparisonCategoryButton"
                        width: 128; height: 30
                        text: "筛选 · " + (root.comparisonCategories.filter(c => c.key === root.comparisonCategory)[0] || {label: "未知分类"}).label
                        highlighted: root.comparisonCategory !== "all"
                        onClicked: comparisonCategoryMenu.open()
                        Menu {
                            id: comparisonCategoryMenu
                            objectName: "comparisonCategoryMenu"
                            y: parent.height
                            popupType: Popup.Item
                            enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: root.reducedMotion ? 0 : 120 } }
                            exit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: root.reducedMotion ? 0 : 100 } }
                            Repeater {
                                model: root.comparisonCategories
                                MenuItem {
                                    required property var modelData
                                    objectName: "comparisonCategory_" + modelData.key
                                    text: modelData.label
                                    checkable: true
                                    checked: root.comparisonCategory === modelData.key
                                    onTriggered: root.comparisonCategory = modelData.key
                                }
                            }
                        }
                    }
                }
                LiteralText {
                    id: comparisonVisibleFieldCount
                    objectName: "comparisonVisibleFieldCount"
                    width: parent.width
                    text: "显示 " + root.comparisonRowsProjection.length + " / " + root.comparisonFields.length
                        + " 字段 · 未知、过期及不可比较项保留；筛选只影响显示"
                    font.pixelSize: 10
                    color: root.mutedInk
                    wrapMode: Text.Wrap
                }
                Flickable {
                    id: comparisonViewport
                    objectName: "comparisonViewport"
                    width: parent.width
                    height: Math.min(210, Math.max(88, detailContentScroll.height
                        - instanceComparison.y - comparisonControls.height
                        - comparisonVisibleFieldCount.height - comparisonNote.height
                        - instanceComparison.spacing * 3))
                    clip: true
                    contentWidth: Math.max(width, 112 + root.selectedInstances.length * 155)
                    contentHeight: comparisonRows.implicitHeight
                    flickableDirection: Flickable.HorizontalAndVerticalFlick
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.horizontal: ScrollBar { policy: ScrollBar.AsNeeded }
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

                    Column {
                        id: comparisonRows
                        width: comparisonViewport.contentWidth
                        spacing: 5

                        Row {
                            objectName: "comparisonIdentityHeader"
                            width: parent.width
                            height: 50
                            spacing: 5
                            z: 4
                            transform: Translate { y: comparisonViewport.contentY }

                            Item {
                                width: 112
                                height: parent.height
                                z: 2
                                Rectangle {
                                    x: comparisonViewport.contentX
                                    width: parent.width
                                    height: parent.height
                                    radius: 8
                                    color: (root.darkMode ? root.nightInset : "#e9f4f3")
                                    LiteralText { anchors.centerIn: parent; text: "安装实例"; color: root.mutedInk; font.pixelSize: 11; font.bold: true }
                                }
                            }

                            Repeater {
                                model: root.selectedInstances
                                delegate: Rectangle {
                                    required property var modelData
                                            required property int index
                                    width: (comparisonRows.width - 112 - root.selectedInstances.length * comparisonRows.spacing)
                                           / Math.max(1, root.selectedInstances.length)
                                    height: 50
                                    radius: 8
                                    color: (root.darkMode ? root.nightSurface : "#edf6f5")
                                    Accessible.name: String(modelData.instanceId || "实例身份未知")
                                    Accessible.description: String(modelData.installRoot || "安装根未知")
                                    EvidenceToolTip {
                                        visible: comparisonIdentityHover.hovered
                                        text: parent.Accessible.name + "\n" + parent.Accessible.description
                                    }
                                    HoverHandler { id: comparisonIdentityHover }
                                    Column {
                                        anchors.centerIn: parent
                                        width: parent.width - 10
                                        LiteralText { width: parent.width; text: modelData.source || "来源未登记"; color: root.ink; font.pixelSize: 11; font.bold: true; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter }
                                        LiteralText { width: parent.width; text: modelData.scope || "范围未登记"; color: root.mutedInk; font.pixelSize: 10; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter }
                                        LiteralText { width: parent.width; text: modelData.instanceId || "实例身份未知"; color: root.mutedInk; font.pixelSize: 9; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignHCenter }
                                    }
                                }
                            }
                        }

                        Repeater {
                            model: root.comparisonRowsProjection
                            delegate: Row {
                                id: comparisonFieldRow
                                objectName: "comparisonField_" + modelData.key
                                required property var modelData
                                width: comparisonRows.width
                                height: 44
                                spacing: 5

                                Item {
                                    width: 112
                                    height: parent.height
                                    z: 2
                                    Rectangle {
                                        objectName: "comparisonFieldLabel_" + comparisonFieldRow.modelData.key
                                        x: comparisonViewport.contentX
                                        width: parent.width
                                        height: parent.height
                                        radius: 8
                                        color: (root.darkMode ? root.nightSurface : "#f4f8f8")
                                        Column {
                                            anchors.centerIn: parent
                                            width: parent.width - 8
                                            LiteralText { text: comparisonFieldRow.modelData.label; color: root.mutedInk; font.pixelSize: 10; elide: Text.ElideRight; width: parent.width; horizontalAlignment: Text.AlignHCenter }
                                            LiteralText {
                                                objectName: "comparisonState_" + comparisonFieldRow.modelData.key
                                                text: root.comparisonStateLabel(comparisonFieldRow.modelData.state)
                                                color: comparisonFieldRow.modelData.state === "same" ? root.mint : root.indigo
                                                font.pixelSize: 9
                                                width: parent.width
                                                elide: Text.ElideRight
                                                horizontalAlignment: Text.AlignHCenter
                                                EvidenceToolTip {
                                                    visible: comparisonStateHover.hovered
                                                    text: parent.text
                                                }
                                                HoverHandler { id: comparisonStateHover }
                                            }
                                        }
                                    }
                                }

                                Repeater {
                                    model: root.selectedInstances
                                    delegate: Rectangle {
                                        required property var modelData
                                        required property int index
                                        width: (comparisonRows.width - 112 - root.selectedInstances.length * comparisonRows.spacing)
                                               / Math.max(1, root.selectedInstances.length)
                                        height: 44
                                        radius: 8
                                        color: index % 2 === 0 ? (root.darkMode ? root.nightSurface : "#f7f9ffff") : (root.darkMode ? root.nightSurface : "#ffffff")
                                        border.color: (root.darkMode ? root.nightInset : "#e0e6f5")
                                        LiteralText {
                                            anchors.fill: parent
                                            anchors.leftMargin: 6
                                            anchors.rightMargin: 6
                                            verticalAlignment: Text.AlignVCenter
                                            horizontalAlignment: Text.AlignHCenter
                                            color: root.ink
                                            font.pixelSize: 11
                                            elide: Text.ElideMiddle
                                            EvidenceToolTip {
                                                visible: comparisonValueHover.hovered && parent.truncated
                                                text: parent.text
                                            }
                                            HoverHandler { id: comparisonValueHover }
                                            objectName: "comparisonValue_" + comparisonFieldRow.modelData.key + "_" + index
                                            text: root.comparisonFieldValue(
                                                modelData, comparisonFieldRow.modelData.key)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                LiteralText {
                    id: comparisonNote
                    width: parent.width
                    text: root.visualReferenceMode ? "固定参考数据仅用于视觉核对，不代表本机状态。"
                          : "仅并排显示已读取的信息；版本字符串不用于判断更新。"
                    color: root.mutedInk
                    font.pixelSize: 10
                    wrapMode: Text.Wrap
                }
            }

            Rectangle {
                visible: root.detailTabIndex === 2 && !root.ultraCompactDetail && !!root.selectedRecord.displayName
                width: parent.width
                height: root.visualReferenceMode ? (root.height < 800 ? 44 : 78)
                        : (root.height < 800 ? 62 : 118)
                radius: 13
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: root.height < 800 ? 8 : 11
                    spacing: 3
                    LiteralText { text: root.selectedRecord.identityManager === "pacman"
                        ? root.installCheckSummary(root.selectedRecord) : "本机来源记录"; color: root.ink; font.pixelSize: 11; font.bold: true }
                    LiteralText {
                        text: "%1 · %2".arg(root.selectedRecord.source || "来源未登记").arg(root.selectedRecord.scope || "范围未登记")
                        color: root.mutedInk
                        font.pixelSize: 10
                        elide: Text.ElideRight
                        width: parent.width
                    }
                    LiteralText {
                        visible: root.visualReferenceMode && root.height >= 800
                        text: root.selectedRecord.detailLine || "当前来源没有提供更细的路径信息"
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideMiddle
                        width: parent.width
                    }
                    LiteralText {
                        visible: !root.visualReferenceMode && !!root.selectedRecord.installRoot
                        text: "安装根目录 · " + (root.selectedRecord.installRoot || "未提供")
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideMiddle
                        width: parent.width
                    }
                    LiteralText {
                        visible: !root.visualReferenceMode
                        text: {
                            var fields = []
                            if (root.selectedRecord.identityManager) fields.push(root.selectedRecord.identityManager)
                            if (root.selectedRecord.identityScope) fields.push(root.selectedRecord.identityScope)
                            if (root.selectedRecord.channel) fields.push("渠道 " + root.selectedRecord.channel)
                            if (root.selectedRecord.architecture) fields.push(root.selectedRecord.architecture)
                            if (root.selectedRecord.branch) fields.push("分支 " + root.selectedRecord.branch)
                            if (root.selectedRecord.origin) fields.push("来源 " + root.selectedRecord.origin)
                            return fields.length ? fields.join(" · ") : "来源未提供结构化安装身份"
                        }
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideRight
                        width: parent.width
                    }
                    LiteralText {
                        visible: !root.visualReferenceMode && root.height >= 800
                        text: root.selectedRecord.detailLine || "当前来源没有额外安装证据"
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideMiddle
                        width: parent.width
                    }
                }
            }
            Rectangle {
                visible: root.detailTabIndex === 3
                         && root.selectedDetailInstance().identityManager === "flatpak"
                width: parent.width
                height: root.height < 800 ? 414 : 460
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: 11
                    spacing: 4
                    LiteralText {
                        text: "Flatpak 用户范围更新计划"
                        color: root.ink
                        font.pixelSize: 13
                        font.bold: true
                    }
                    LiteralText {
                        width: parent.width
                        text: "%1 · %2 · %3 · %4"
                            .arg(root.selectedDetailInstance().scope || "安装范围未知")
                            .arg(root.selectedDetailInstance().origin || "remote 未知")
                            .arg(root.selectedDetailInstance().identityPackageId || "App ID 未知")
                            .arg((root.selectedDetailInstance().branch || "branch 未知")
                                 + " / " + (root.selectedDetailInstance().architecture || "arch 未知"))
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanState"
                        width: parent.width
                        text: root.flatpakPlan.stateLabel || "尚未生成计划"
                        color: root.flatpakPlan.state === "preview_incomplete"
                            ? "#a56b12" : root.ink
                        font.pixelSize: 11
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanTarget"
                        width: parent.width
                        text: "当前版本 %1 · 已装 commit %2\n目标版本 %3 · 目标 commit %4"
                            .arg(root.flatpakPlan.currentVersion || "未知")
                            .arg(root.flatpakPlan.currentCommit || "未知")
                            .arg(root.flatpakPlan.targetVersion || "未知")
                            .arg(root.flatpakPlan.targetCommit || "未知")
                        color: root.mutedInk
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanEvidence"
                        width: parent.width
                        text: "计划来源 · %1 · %2 · 查询时间 %3 · 上游时效 %4"
                            .arg(root.flatpakPlan.remote || "remote 未知")
                            .arg(root.flatpakPlan.ref || "完整 ref 未知")
                            .arg(root.flatpakPlan.checkedAtUtc || "未知")
                            .arg(root.flatpakPlan.candidateFreshness === "fresh"
                                ? "已知新鲜"
                                : root.flatpakPlan.candidateFreshness === "stale"
                                    ? "已过期" : "未知")
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanFreshnessBoundary"
                        width: parent.width
                        text: root.flatpakPlan.freshnessEvidenceBoundary || "查询时间不等于来源元数据发布时间；来源时效未知。"
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanReason"
                        width: parent.width
                        text: root.flatpakPlan.reason || "计划只基于当前扫描证据。"
                        color: root.mutedInk
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanImpact"
                        width: parent.width
                        text: ("候选 ref 下载量 · %1\nruntime 声明 · %2\n应用包权限声明 · %3\n完整事务下载量、依赖及受影响项、runtime 部署变化、本机 override 与最终生效权限仍未知；"
                               + (root.flatpakPlan.executionAvailable === true
                                  ? "执行仅针对所选用户范围应用 ref 并锁定目标 commit，完整事务影响仍未知。"
                                  : "计划不可执行。"))
                            .arg(root.flatpakPlan.downloadSize || "未知")
                            .arg(root.flatpakPlan.runtimeAssociation || "未知")
                            .arg(root.flatpakPlan.permissionImpact || "未知")
                        color: "#a56b12"
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 5
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakUpdatePlanImpactSources"
                        width: parent.width
                        text: "证据来源：候选 ref 下载量 %1；runtime 声明 %2；权限声明对照 %3"
                            .arg(root.flatpakPlan.downloadSizeSource || "未取得")
                            .arg(root.flatpakPlan.runtimeAssociationSource || "未取得")
                            .arg(root.flatpakPlan.permissionImpactSource || "未取得")
                        color: root.mutedInk
                        font.pixelSize: 7
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        MotionButton {
                            objectName: "checkFlatpakCandidatesButton"
                            Layout.fillWidth: true
                            text: softwareModel.scanRunning ? "检查中…" : "检查此实例候选"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && typeof softwareModel.checkFlatpakCandidatesForSelectedInstance === "function"
                            font.pixelSize: 9
                            onClicked: softwareModel.checkFlatpakCandidatesForSelectedInstance()
                        }
                        MotionButton {
                            objectName: "generateFlatpakUpdatePlanButton"
                            Layout.fillWidth: true
                            text: softwareModel.scanRunning ? "扫描刷新中" : "生成只读计划"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && typeof softwareModel.generateFlatpakUpdatePlanForSelectedInstance === "function"
                            font.pixelSize: 9
                            onClicked: softwareModel.generateFlatpakUpdatePlanForSelectedInstance()
                        }
                    }
                    MotionButton {
                        objectName: "executeFlatpakUpdateButton"
                        width: parent.width
                        text: softwareModel.flatpakUpdateExecutionBusy
                            ? "Flatpak 用户更新执行中…" : "执行用户范围更新（锁定 commit）"
                        enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                 && !softwareModel.flatpakUpdateExecutionBusy
                                 && root.flatpakPlan.executionAvailable === true
                                 && typeof softwareModel.executeFlatpakUpdateForSelectedInstance === "function"
                        font.pixelSize: 9
                        onClicked: softwareModel.executeFlatpakUpdateForSelectedInstance()
                    }
                    LiteralText {
                        objectName: "flatpakCandidateCheckStatus"
                        width: parent.width
                        text: softwareModel.flatpakCandidateCheckStatus || "候选检查尚未发起"
                        color: text.indexOf("失败") >= 0 || text.indexOf("阻止") >= 0
                            || text.indexOf("未发起") >= 0 ? "#a56b12" : root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakUpdateExecutionStatus"
                        width: parent.width
                        text: softwareModel.flatpakUpdateExecutionStatus || "尚未执行 Flatpak 用户范围更新"
                        color: text.indexOf("失败") >= 0 || text.indexOf("未通过") >= 0
                            || text.indexOf("超时") >= 0 || text.indexOf("未执行") >= 0
                            ? "#a56b12" : root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "flatpakPlanNoWriteNotice"
                        width: parent.width
                        text: "候选检查只查询所选安装实例的 remote / ref；上游时效可能未知。计划与更新执行分离；仅计划可用时执行所选用户范围应用 ref 并锁定目标 commit，系统范围不在此路径执行。"
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                    }
                }
            }
            Rectangle {
                visible: root.detailTabIndex === 3
                         && root.selectedDetailInstance().identityManager === "pipx"
                width: parent.width
                height: root.height < 800 ? 238 : 258
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f8f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 5
                    LiteralText {
                        text: "pipx 用户范围更新计划"
                        color: root.ink
                        font.pixelSize: 13
                        font.bold: true
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanState"
                        width: parent.width
                        text: root.pipxPlan.stateLabel || "尚未生成计划"
                        color: root.pipxPlan.state === "preview_incomplete"
                            || root.pipxPlan.state === "blocked"
                            || root.pipxPlan.state === "stale" ? "#a56b12" : root.ink
                        font.pixelSize: 11
                        font.bold: true
                        wrapMode: Text.Wrap
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanIdentity"
                        width: parent.width
                        text: "%1 · %2 · venv %3\n安装根 %4"
                            .arg(root.pipxPlan.scope || root.selectedDetailInstance().scope || "范围未知")
                            .arg(root.pipxPlan.packageName || root.selectedDetailInstance().identityPackageId || "包名未知")
                            .arg(root.pipxPlan.venvKey || "未知")
                            .arg(root.pipxPlan.installRoot || "未知")
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanVersions"
                        width: parent.width
                        text: "当前版本 %1 · 候选版本 %2 · Python 元数据 %3"
                            .arg(root.pipxPlan.currentVersion || "未知")
                            .arg(root.pipxPlan.targetVersion || "未知")
                            .arg(root.pipxPlan.runtimeVersion || "未知")
                        color: root.mutedInk
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanEvidence"
                        width: parent.width
                        text: "查询证据 %1 · 查询方式 %2 · 时间 %3 · 来源时效 %4 · 安装来源未知"
                            .arg(root.pipxPlan.sourceName || "未知")
                            .arg(root.pipxPlan.queryMethod || "未知")
                            .arg(root.pipxPlan.checkedAtUtc || "未知")
                            .arg(root.pipxPlan.sourceFreshness === "fresh" ? "已标记新鲜"
                                : root.pipxPlan.sourceFreshness === "stale" ? "已过期" : "未知")
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanPinEvidence"
                        width: parent.width
                        text: "pin：%1 · 证据：%2"
                            .arg(root.pipxPlan.pinState || "未知")
                            .arg(root.pipxPlan.pinEvidenceSource || "未知")
                        color: root.pipxPlan.pinState === "已 pin" ? "#a33b2d" : root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanImpact"
                        width: parent.width
                        text: "注入包清单 · %1\n清单证据 · %2\n候选升级影响 · %3\n依赖变化及完整受影响范围 · %4 / %5"
                            .arg(root.pipxPlan.injectedPackageList || "未知")
                            .arg(root.pipxPlan.injectedPackageListSource || "未知")
                            .arg(root.pipxPlan.injectedPackageImpact || "未知")
                            .arg(root.pipxPlan.dependencyImpact || "未知")
                            .arg(root.pipxPlan.affectedItems || "未知")
                        color: "#a56b12"
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 5
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        MotionButton {
                            objectName: "generatePipxUpdatePlanButton"
                            Layout.preferredWidth: 148
                            text: softwareModel.scanRunning ? "扫描刷新中" : "生成只读计划"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && typeof softwareModel.generatePipxUpdatePlanForSelectedInstance === "function"
                            font.pixelSize: 9
                            onClicked: softwareModel.generatePipxUpdatePlanForSelectedInstance()
                        }
                        LiteralText {
                            objectName: "pipxUpdatePlanReason"
                            Layout.fillWidth: true
                            text: root.pipxPlan.reason || "计划仅读取当前快照，不执行更新。"
                            color: root.mutedInk
                            font.pixelSize: 8
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                        }
                    }
                    LiteralText {
                        objectName: "pipxUpdatePlanNoWriteNotice"
                        width: parent.width
                        text: "候选不等于可信安装来源或授权；本计划不可执行，不运行 pipx，也不修改 venv。"
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                    }
                }
            }
            Rectangle {
                objectName: "npmGlobalUpdatePlanCard"
                visible: root.detailTabIndex === 3
                         && root.selectedDetailInstance().identityManager === "npm"
                width: parent.width
                height: root.height < 800 ? 296 : 332
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f8f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 7
                    Column {
                        id: npmGlobalPlanHeader
                        width: parent.width
                        spacing: 4
                        LiteralText {
                            text: "npm Global 用户范围更新计划"
                            color: root.ink
                            font.pixelSize: 14
                            font.bold: true
                        }
                        LiteralText {
                            objectName: "npmGlobalUpdatePlanState"
                            width: parent.width
                            text: root.npmGlobalPlan.stateLabel || "尚未生成计划"
                            color: root.npmGlobalPlan.state === "preview_incomplete"
                                || root.npmGlobalPlan.state === "blocked"
                                || root.npmGlobalPlan.state === "stale" ? "#a56b12" : root.ink
                            font.pixelSize: 12
                            font.bold: true
                            wrapMode: Text.Wrap
                        }
                    }
                    Flickable {
                        id: npmGlobalPlanEvidenceScroll
                        objectName: "npmGlobalUpdatePlanEvidenceScroll"
                        width: parent.width
                        height: Math.max(72, parent.height - npmGlobalPlanHeader.implicitHeight
                                         - npmGlobalPlanActions.height
                                         - npmGlobalPlanNoWriteNotice.implicitHeight
                                         - parent.spacing * 3)
                        clip: true
                        contentWidth: width
                        contentHeight: npmGlobalPlanEvidenceColumn.implicitHeight
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        Column {
                            id: npmGlobalPlanEvidenceColumn
                            width: npmGlobalPlanEvidenceScroll.width
                            spacing: 8
                            LiteralText {
                                objectName: "npmGlobalUpdatePlanIdentity"
                                width: parent.width
                                text: "%1 · %2\nnpm prefix %3"
                                    .arg(root.npmGlobalPlan.scope || root.selectedDetailInstance().scope || "范围未知")
                                    .arg(root.npmGlobalPlan.packageName || root.selectedDetailInstance().identityPackageId || "包名未知")
                                    .arg(root.npmGlobalPlan.installRoot || root.selectedDetailInstance().installRoot || "未知")
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                            LiteralText {
                                objectName: "npmGlobalUpdatePlanVersions"
                                width: parent.width
                                text: "当前版本 %1 · 候选 %2\n当前约束 / pin %3"
                                    .arg(root.npmGlobalPlan.currentVersion || "未知")
                                    .arg(root.npmGlobalPlan.targetVersion
                                         && root.npmGlobalPlan.targetVersion !== "未知"
                                         ? root.npmGlobalPlan.targetVersion
                                         : (root.npmGlobalPlan.reasonCode === "candidate_absent"
                                            ? "无（已是渠道最新）" : "未取得"))
                                    .arg(root.npmGlobalPlan.versionConstraint || "未记录")
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                            LiteralText {
                                objectName: "npmGlobalUpdatePlanQueryEvidence"
                                width: parent.width
                                text: "本次查询 Registry %1 · dist-tag %2 · %3 · 来源时效 %4"
                                    .arg(root.npmGlobalPlan.queryRegistry || "未查询")
                                    .arg(root.npmGlobalPlan.targetChannel || "未取得")
                                    .arg(root.npmGlobalPlan.checkedAtUtc
                                         ? root.formatPlanTimestamp(root.npmGlobalPlan.checkedAtUtc)
                                         : "查询时间未记录")
                                    .arg(root.npmGlobalPlan.candidateFreshness === "fresh" ? "已标记新鲜"
                                        : root.npmGlobalPlan.candidateFreshness === "stale" ? "已过期"
                                        : "本次实时查询（无过期标记）")
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                            LiteralText {
                                objectName: "npmGlobalUpdatePlanHistoricalSource"
                                width: parent.width
                                text: "历史安装来源 %1：%2\n%3"
                                    .arg(root.npmPlanHistoryStateLabel(root.npmGlobalPlan.historicalInstallSourceState))
                                    .arg(root.npmGlobalPlan.historicalInstallSource || "未记录")
                                    .arg(root.npmGlobalPlan.historicalInstallSourceBoundary || "查询来源不代表安装来源。")
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                            LiteralText {
                                objectName: "npmGlobalUpdatePlanImpact"
                                width: parent.width
                                text: "依赖影响 %1\n脚本影响 %2\n完整变更范围 %3\n%4"
                                    .arg(root.npmGlobalPlan.dependencyImpact || "未评估")
                                    .arg(root.npmGlobalPlan.scriptImpact || "未评估")
                                    .arg(root.npmGlobalPlan.affectedItems || "未评估")
                                    .arg(root.npmGlobalPlan.executionEligibility || "只读计划不执行更新")
                                color: "#a56b12"
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                            LiteralText {
                                objectName: "npmGlobalUpdatePlanReason"
                                width: parent.width
                                text: "计划状态说明：%1"
                                    .arg(root.npmGlobalPlan.reason || "仅读取当前快照，不查询 Registry 或执行更新。")
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                    RowLayout {
                        id: npmGlobalPlanActions
                        width: parent.width
                        spacing: 8
                        MotionButton {
                            id: generateNpmGlobalUpdatePlanButton
                            objectName: "generateNpmGlobalUpdatePlanButton"
                            Layout.preferredWidth: 158
                            text: softwareModel.scanRunning ? "扫描刷新中" : "生成只读计划"
                            Accessible.name: text
                            Accessible.description: "只使用当前 CoreSnapshot 生成计划，不运行 npm，不查询 Registry，不申请授权，也不执行更新。"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && typeof softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance === "function"
                            font.pixelSize: 11
                            onClicked: softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance()
                        }
                        LiteralText {
                            id: npmGlobalPlanActionHint
                            objectName: "npmGlobalUpdatePlanActionHint"
                            Layout.fillWidth: true
                            text: root.npmGlobalPlan.executionAvailable
                                ? "计划可用性由 Core 证据决定。"
                                : "生成计划不会授权或执行更新。"
                            color: root.mutedInk
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                    LiteralText {
                        id: npmGlobalPlanNoWriteNotice
                        objectName: "npmGlobalUpdatePlanNoWriteNotice"
                        width: parent.width
                        text: "只读计划：不访问 Registry、不申请授权、不派发事务。"
                        color: root.mutedInk
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                    }
                }
            }
            Rectangle {
                objectName: "aurDelegatedUpdatePanel"
                visible: root.detailTabIndex === 3
                         && root.selectedDetailInstance().identityManager === "pacman"
                width: parent.width
                height: root.height < 800 ? 372 : 410
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: 11
                    spacing: 4
                    LiteralText {
                        text: "AUR 委托 helper 更新（yay / paru）"
                        color: root.ink
                        font.pixelSize: 13
                        font.bold: true
                    }
                    LiteralText {
                        width: parent.width
                        text: "%1 · %2 · 已装 %3 → 目标 %4"
                            .arg(root.aurPlan.scope || "范围未知")
                            .arg(root.aurPlan.packageId || "包名未知")
                            .arg(root.aurPlan.installedVersion || "未知")
                            .arg(root.aurPlan.targetVersion || "未知")
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "aurDelegatedUpdatePlanState"
                        width: parent.width
                        text: root.aurPlan.stateLabel || "尚未生成 AUR 委托计划"
                        color: root.aurPlan.executionAvailable === true ? root.ink : "#a56b12"
                        font.pixelSize: 11
                        font.bold: true
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "aurDelegatedUpdatePlanEvidence"
                        width: parent.width
                        text: "AUR 来源 · %1 · 查询时间 %2 · 上游时效 %3"
                            .arg(root.aurPlan.sourceUri || "来源未知")
                            .arg(root.aurPlan.checkedAtUtc || "未知")
                            .arg(root.aurPlan.candidateFreshness === "fresh" ? "已知新鲜"
                                 : root.aurPlan.candidateFreshness === "stale" ? "已过期" : "未知")
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "aurDelegatedUpdatePlanReason"
                        width: parent.width
                        text: root.aurPlan.reason || "计划只基于当前扫描与 AUR 候选证据。"
                        color: root.mutedInk
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "aurDelegatedUpdatePlanCommand"
                        width: parent.width
                        text: root.aurPlan.executionAvailable === true
                            ? "委托命令 · %1\n终端启动 · %2"
                                .arg(root.aurPlan.commandLabel || "未知")
                                .arg(root.aurPlan.launchCommandLabel || "未知")
                            : "未生成可执行委托；不运行 yay / paru，不获取 root。"
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        MotionButton {
                            objectName: "generateAurDelegatedUpdatePlanButton"
                            Layout.fillWidth: true
                            text: softwareModel.scanRunning ? "扫描刷新中" : "生成 AUR 委托计划"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && typeof softwareModel.generateAurDelegatedUpdatePlanForSelectedInstance === "function"
                            font.pixelSize: 9
                            onClicked: softwareModel.generateAurDelegatedUpdatePlanForSelectedInstance()
                        }
                        MotionButton {
                            objectName: "openAurPackagePageButton"
                            Layout.fillWidth: true
                            text: "打开 AUR 页面"
                            enabled: String(root.aurPlan.sourceUri || "")
                                .indexOf("https://aur.archlinux.org/packages/") === 0
                            font.pixelSize: 9
                            onClicked: Qt.openUrlExternally(root.aurPlan.sourceUri)
                        }
                    }
                    MotionButton {
                        objectName: "executeAurDelegatedUpdateButton"
                        width: parent.width
                        text: root.aurPlan.executionAvailable === true
                            ? "委托 " + (root.aurPlan.helper || "helper") + " 在终端中更新（需审阅 PKGBUILD）"
                            : "委托 helper 在终端中更新"
                        enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                 && root.aurPlan.executionAvailable === true
                                 && typeof softwareModel.executeAurDelegatedUpdateForSelectedInstance === "function"
                        font.pixelSize: 9
                        onClicked: softwareModel.executeAurDelegatedUpdateForSelectedInstance()
                    }
                    LiteralText {
                        objectName: "aurDelegatedUpdateStatus"
                        width: parent.width
                        text: softwareModel.aurDelegatedUpdateStatus || "尚未委托 AUR helper 更新"
                        color: text.indexOf("失败") >= 0 || text.indexOf("未委托") >= 0
                            || text.indexOf("未确认") >= 0 || text.indexOf("观察到") >= 0
                            ? "#a56b12" : root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "aurDelegatedPlanNotice"
                        width: parent.width
                        text: "AUR 是第三方构建脚本来源；委托仅在终端中交互执行（不传 --noconfirm，需审阅 PKGBUILD 并确认），GUI 不获取 root；Omarchy 标准更新覆盖 AUR 时不会重复派发。"
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
            }
            Rectangle {
                objectName: "desktopUpdateSourcePanel"
                visible: root.detailTabIndex === 3
                         && root.selectedDetailInstance().identityManager === "xdg-desktop"
                width: parent.width
                height: root.height < 800 ? 372 : 410
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    anchors.fill: parent
                    anchors.margins: 11
                    spacing: 4
                    LiteralText {
                        text: "桌面入口更新源（只读检查）"
                        color: root.ink
                        font.pixelSize: 13
                        font.bold: true
                    }
                    LiteralText {
                        objectName: "desktopUpdateSourceSummary"
                        width: parent.width
                        text: "%1 · 已装 %2"
                            .arg(root.desktopUpdatePlan.sourceKindLabel || "更新源类型未知")
                            .arg(root.desktopUpdatePlan.installedVersion || "未登记")
                        color: root.mutedInk
                        font.pixelSize: 9
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "desktopUpdatePlanState"
                        width: parent.width
                        text: root.desktopUpdatePlan.stateLabel || "尚未生成桌面入口只读检查计划"
                        color: root.desktopUpdatePlan.canCheck === true ? root.ink : "#a56b12"
                        font.pixelSize: 11
                        font.bold: true
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "desktopUpdatePlanTarget"
                        width: parent.width
                        text: root.desktopUpdatePlan.apiUrl
                            ? "只读 API · " + root.desktopUpdatePlan.apiUrl
                            : (root.desktopUpdatePlan.sourceTarget
                               || root.desktopUpdatePlan.detail || "未发现受支持的更新源")
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "desktopUpdatePlanReason"
                        width: parent.width
                        text: root.desktopUpdatePlan.canCheck === true
                            ? "资产模式 · " + (root.desktopUpdatePlan.assetPattern
                                              || "未指定（仅核对最新发布版本）")
                            : (root.desktopUpdatePlan.checkBlockedReason
                               || root.desktopUpdatePlan.reason
                               || "计划只基于当前扫描结果。")
                        color: root.mutedInk
                        font.pixelSize: 9
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    RowLayout {
                        width: parent.width
                        spacing: 8
                        MotionButton {
                            objectName: "generateDesktopUpdatePlanButton"
                            Layout.fillWidth: true
                            text: softwareModel.scanRunning ? "扫描刷新中" : "生成只读检查计划"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && typeof softwareModel.generateDesktopUpdatePlanForSelectedInstance === "function"
                            font.pixelSize: 9
                            onClicked: softwareModel.generateDesktopUpdatePlanForSelectedInstance()
                        }
                        MotionButton {
                            objectName: "checkDesktopUpdateSourceButton"
                            Layout.fillWidth: true
                            text: softwareModel.desktopUpdateCheckBusy
                                ? "只读查询中…" : "只读检查 GitHub Releases"
                            enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                     && root.desktopUpdatePlan.canCheck === true
                                     && !softwareModel.desktopUpdateCheckBusy
                                     && typeof softwareModel.checkDesktopUpdateSourceForSelectedInstance === "function"
                            font.pixelSize: 9
                            onClicked: softwareModel.checkDesktopUpdateSourceForSelectedInstance()
                        }
                    }
                    LiteralText {
                        objectName: "desktopUpdateStatus"
                        width: parent.width
                        text: softwareModel.desktopUpdateStatus || "尚未检查桌面入口更新源"
                        color: text.indexOf("未检查") >= 0 || text.indexOf("失败") >= 0
                            || text.indexOf("限流") >= 0 || text.indexOf("超时") >= 0
                            || text.indexOf("无效") >= 0
                            ? "#a56b12" : root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "desktopUpdateReadOnlyNotice"
                        width: parent.width
                        text: root.desktopUpdatePlan.readOnlyNotice
                            || "只读检查：仅查询 GitHub Releases latest 元数据；不下载资产、不替换文件、不执行 AppImage 或安装程序。"
                        color: root.mutedInk
                        font.pixelSize: 8
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                }
            }
            Rectangle {
                visible: root.detailTabIndex === 3
                         && root.selectedDetailInstance().identityManager !== "flatpak"
                         && root.selectedDetailInstance().identityManager !== "pipx"
                         && root.selectedDetailInstance().identityManager !== "npm"
                         && root.selectedDetailInstance().identityManager !== "pacman"
                         && root.selectedDetailInstance().identityManager !== "xdg-desktop"
                width: parent.width
                height: root.height < 800 ? 62 : 82
                radius: 14
                color: (root.darkMode ? root.nightInset : "#fff8eaff")
                border.color: "#f1d9ae"
                Column {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 5
                    LiteralText { text: "未检查更新"; color: "#a56b12"; font.pixelSize: 13; font.bold: true }
                    LiteralText { text: "当前只显示本机读取到的安装信息，没有查询远端版本，也没有执行更新。"; color: root.mutedInk; font.pixelSize: 10; wrapMode: Text.Wrap; width: parent.width }
                }
            }
            Rectangle {
                visible: root.detailTabIndex === 4
                width: parent.width
                height: historyDiagnosticsCardContent.implicitHeight + 24
                radius: 14
                color: (root.darkMode ? root.nightSurface : "#f7f9ffff")
                border.color: (root.darkMode ? root.nightInset : "#d4def4")
                Column {
                    id: historyDiagnosticsCardContent
                    x: 12
                    y: 12
                    width: parent.width - 24
                    spacing: 10
                    LiteralText {
                        text: "历史与本机扫描诊断"
                        color: root.ink
                        font.pixelSize: 13
                        font.bold: true
                    }
                    Column {
                        width: parent.width
                        spacing: 4
                        LiteralText {
                            text: "本机扫描"
                            color: root.indigo
                            font.pixelSize: 11
                            font.bold: true
                        }
                        LiteralText {
                            objectName: "historyDiagnosticsScanStatus"
                            width: parent.width
                            text: softwareModel.scanStatus
                            color: softwareModel.sourceErrorCount > 0 || softwareModel.sourceUnavailableCount > 0
                                ? "#a56b12" : root.ink
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                        LiteralText {
                            objectName: "historyDiagnosticsSourceCounts"
                            width: parent.width
                            text: root.historyDiagnosticsSourceCountText()
                            color: root.mutedInk
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        LiteralText {
                            visible: softwareModel.sourceErrorCount > 0
                            width: parent.width
                            text: "来源错误：" + softwareModel.sourceErrorSummary
                            color: "#a56b12"
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        LiteralText {
                            visible: softwareModel.sourceUnavailableCount > 0
                            width: parent.width
                            text: "来源不可用：" + softwareModel.sourceUnavailableSummary
                            color: "#986f22"
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: softwareModel.localScanDiagnosticLines.slice(0, 6)
                            delegate: LiteralText {
                                required property string modelData
                                required property int index
                                objectName: "historyDiagnosticsLine_" + index
                                width: parent.width
                                text: "· " + modelData
                                color: root.mutedInk
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                        }
                        LiteralText {
                            visible: softwareModel.localScanDiagnosticLines.length > 6
                            width: parent.width
                            text: "另有 " + (softwareModel.localScanDiagnosticLines.length - 6)
                                + " 项诊断；可复制或导出本轮诊断查看全部。"
                            color: root.mutedInk
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 6
                            MotionButton {
                                objectName: "copyCurrentRunDiagnosticsButton"
                                Layout.fillWidth: true
                                text: "复制本轮诊断"
                                font.pixelSize: 10
                                enabled: !root.visualReferenceMode && !root.stressEnabled
                                    && !softwareModel.scanRunning
                                    && softwareModel.completedRunId.length > 0
                                Accessible.name: "复制当前完成运行的脱敏诊断"
                                onClicked: root.copyCurrentRunDiagnostics()
                            }
                            MotionButton {
                                objectName: "exportCurrentRunDiagnosticsButton"
                                Layout.fillWidth: true
                                text: "导出本轮诊断"
                                font.pixelSize: 10
                                enabled: !root.visualReferenceMode && !root.stressEnabled
                                    && !softwareModel.scanRunning
                                    && softwareModel.completedRunId.length > 0
                                Accessible.name: "导出当前完成运行的脱敏诊断"
                                onClicked: root.requestCurrentRunDiagnosticExport()
                            }
                        }
                        LiteralText {
                            objectName: "diagnosticActionStatusInline"
                            visible: root.diagnosticActionMessage.length > 0
                            text: root.diagnosticActionMessage
                            color: root.diagnosticActionSucceeded ? root.mutedInk : "#a56b12"
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                            width: parent.width
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 1
                        color: root.line
                    }
                    Column {
                        width: parent.width
                        spacing: 4
                        LiteralText {
                            text: "更新历史（pacman 事务）"
                            color: root.indigo
                            font.pixelSize: 11
                            font.bold: true
                        }
                        LiteralText {
                            objectName: "pacmanHistoryPersistenceStatus"
                            width: parent.width
                            text: softwareModel.pacmanHistoryPersistenceStatus
                            color: root.historyStatusTone(softwareModel.pacmanHistoryPersistenceStatus)
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        RowLayout {
                            width: parent.width
                            spacing: 6
                            MotionButton {
                                objectName: "pacmanHistoryFilterButton"
                                Layout.fillWidth: true
                                text: "筛选历史（%1/%2）"
                                    .arg(softwareModel.pacmanUpdateHistoryCount)
                                    .arg(softwareModel.pacmanUpdateHistoryTotalCount)
                                font.pixelSize: 10
                                onClicked: pacmanHistoryDialog.open()
                            }
                            MotionButton {
                                objectName: "pacmanHistoryRetentionButton"
                                Layout.fillWidth: true
                                text: "保留设置"
                                font.pixelSize: 10
                                onClicked: pacmanHistoryRetentionDialog.open()
                            }
                        }
                        LiteralText {
                            visible: softwareModel.pacmanUpdateHistory.length === 0
                            width: parent.width
                            text: "尚无已确认的 pacman 事务记录；执行并核实系统更新后会出现在这里。"
                            color: root.mutedInk
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: softwareModel.pacmanUpdateHistory.slice(0, 3)
                            delegate: LiteralText {
                                required property var modelData
                                required property int index
                                objectName: "pacmanTransactionHistoryEntry_" + index
                                width: parent.width
                                text: "%1 · %2\n%3\n%4\n%5"
                                    .arg(new Date(modelData.createdAtUtc).toLocaleString())
                                    .arg(modelData.displayState || modelData.taskState || "状态待核实")
                                    .arg(modelData.displaySummary || modelData.failureStage || "完整系统事务")
                                    .arg(modelData.displayDetail || "")
                                    .arg(modelData.displayDiagnostics || "")
                                color: modelData.resolved ? root.ink : "#986f22"
                                font.pixelSize: 10
                                lineHeight: 1.25
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 1
                        color: root.line
                    }
                    Column {
                        width: parent.width
                        spacing: 4
                        LiteralText {
                            text: "通知历史"
                            color: root.indigo
                            font.pixelSize: 11
                            font.bold: true
                        }
                        MotionButton {
                            objectName: "notificationHistoryButton"
                            text: "通知历史（%1 未读 · %2 待处理）"
                                .arg(softwareModel.notificationUnreadCount)
                                .arg(softwareModel.notificationPendingCount)
                            font.pixelSize: 10
                            onClicked: notificationHistoryDialog.open()
                        }
                        LiteralText {
                            objectName: "notificationHistoryPersistenceStatus"
                            width: parent.width
                            text: softwareModel.notificationHistoryStatus
                            color: root.historyStatusTone(softwareModel.notificationHistoryStatus)
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                    }
                    Rectangle {
                        width: parent.width
                        height: 1
                        color: root.line
                    }
                    Column {
                        width: parent.width
                        spacing: 4
                        LiteralText {
                            text: "AI Agent CLI 自动更新"
                            color: root.indigo
                            font.pixelSize: 11
                            font.bold: true
                        }
                        LiteralText {
                            objectName: "historyDiagnosticsAutoUpdateStatus"
                            width: parent.width
                            text: softwareModel.agentCliAutoUpdateStatus
                            color: root.historyStatusTone(softwareModel.agentCliAutoUpdateStatus)
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        LiteralText {
                            visible: softwareModel.agentCliUpdateRecords.length === 0
                            width: parent.width
                            text: "尚无 AI Agent CLI 自动更新记录。"
                            color: root.mutedInk
                            font.pixelSize: 10
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: softwareModel.agentCliUpdateRecords.slice(0, 3)
                            delegate: LiteralText {
                                required property var modelData
                                required property int index
                                objectName: "historyDiagnosticsAutoUpdateRecord_" + index
                                width: parent.width
                                text: "%1 · %2 %3 → %4 · %5%6"
                                    .arg(new Date(modelData.finishedAtUtc || modelData.startedAtUtc).toLocaleString())
                                    .arg(modelData.displayName)
                                    .arg(modelData.fromVersion)
                                    .arg(modelData.toVersion)
                                    .arg(modelData.verified ? "已更新" : (modelData.stateLabel || modelData.state))
                                    .arg(modelData.detail ? " · " + modelData.detail : "")
                                color: modelData.verified || modelData.state === "succeeded" ? root.ink : "#a56b12"
                                font.pixelSize: 10
                                wrapMode: Text.Wrap
                            }
                        }
                    }
                }
            }
            LiteralText { visible: root.height >= 800 && root.detailTabIndex >= 3; text: root.stressEnabled ? "压力测试数据 · 不代表真实软件" : root.visualReferenceMode ? "V3.0 视觉参考 · 固定样例数据" : (softwareModel.agentCliAutoUpdateEnabled ? "只读扫描 · AI Agent CLI 自动更新已开启" : "只读扫描 · 不连接软件源，不执行更新"); color: root.mutedInk; font.pixelSize: 11 }
                }

                Timer {
                    id: detailContentLayoutTimer
                    interval: 0
                    repeat: false
                    onTriggered: {
                        detailContentColumn.forceLayout()
                        detailContentScroll.returnToBounds()
                    }
                }

                Connections {
                    target: root
                    function onSelectedRecordChanged() {
                        detailContentScroll.contentY = 0
                        detailContentLayoutTimer.restart()
                    }
                    function onDetailTabIndexChanged() {
                        detailContentScroll.contentY = 0
                        detailContentLayoutTimer.restart()
                    }
                    function onCompareModeChanged() {
                        detailContentScroll.contentY = 0
                        detailContentLayoutTimer.restart()
                    }
                }
            }
            MotionButton {
                id: detailEvidenceFooter
                objectName: "singleInstanceEvidenceFooter"
                visible: root.detailTabIndex === 1 && !root.ultraCompactDetail
                width: parent.width
                height: root.height < 800 ? 28 : 44
                leftPadding: 8
                rightPadding: 8
                topPadding: 0
                bottomPadding: 0
                enabled: !root.compareMode
                Accessible.name: text
                background: Rectangle {
                    radius: 12
                    color: detailEvidenceFooter.down ? (root.darkMode ? root.nightInset : "#dce3ff")
                         : detailEvidenceFooter.hovered ? (root.darkMode ? root.nightSurface : "#f9fbff") : (root.darkMode ? root.nightSurface : "#f2f4ff")
                    border.color: detailEvidenceFooter.activeFocus ? root.indigo : (root.darkMode ? root.nightInset : "#d2d9fb")
                    Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                }
                text: root.compareMode
                          ? ("%1 项%2字段 · %3".arg(root.comparisonFields.length)
                             .arg(root.visualReferenceMode ? "参考" : "实读")
                             .arg(root.visualReferenceMode ? "不代表本机状态" : "不推断更新"))
                          : root.selectedInstances.length > 1
                            ? ("查看完整比较矩阵（%1 个%2字段）　›".arg(root.comparisonFields.length)
                               .arg(root.visualReferenceMode ? "参考" : "实读"))
                            : "仅显示已读取的本机来源与安装信息　›"
                contentItem: Item {
                    LiteralText {
                        objectName: "detailEvidenceFooterLabel"
                        anchors.fill: parent
                        anchors.leftMargin: 20
                        anchors.rightMargin: 20
                        text: detailEvidenceFooter.text.replace(/\s*›$/, "")
                        color: root.indigo
                        font.pixelSize: root.detailRoomyTypography ? 13 : 11
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        elide: Text.ElideRight
                    }
                    LiteralText {
                        objectName: "detailEvidenceFooterArrow"
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !root.compareMode
                        text: "›"
                        color: root.indigo
                        font.pixelSize: 22
                    }
                }
                onClicked: {
                    if (root.selectedInstances.length > 1) {
                        root.comparisonViewMode = "full"
                        root.compareMode = true
                    } else {
                        root.detailTabIndex = 2
                    }
                }
            }
        }
        LiteralText {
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

    Rectangle {
        id: softwareTable
        objectName: "softwareTable"
        visible: !(root.detailPanelOpen && root.detailPanelFullPage)
        enabled: root.currentPageId === "workbench"
        x: root.compactInventoryFirst ? compactWorkbenchBanner.x
            : root.navWidth + (root.width >= 1320 && root.height >= 800 ? 16 : 18)
        y: root.height - height - (root.compactInventoryFirst ? 12
            : root.width >= 1320 && root.height >= 800 ? 20 : 18)
        z: 7
        width: root.compactInventoryFirst ? compactWorkbenchBanner.width
            : root.width - root.navWidth - (root.width >= 1320 && root.height >= 800 ? 32 : 34)
        height: root.tableHeight
        radius: root.compactInventoryFirst ? 16 : 22
        color: root.lowEffects || root.compactInventoryFirst ? (root.darkMode ? root.nightSurface : "#fafbff")
            : root.backdropBlurEnabled && root.currentPageId === "workbench"
                ? "#00ffffff" : (root.darkMode ? root.nightSurface : "#f2f8f8ff")
        gradient: root.lowEffects || root.compactInventoryFirst || root.backdropBlurEnabled ? null : tableSoftwareGlass
        Gradient {
            id: tableSoftwareGlass
            GradientStop { position: 0; color: (root.darkMode ? root.nightSurface : "#f2f8f8ff") }
            GradientStop { position: 1; color: (root.darkMode ? root.nightSurface : "#f2ffffff") }
        }
        border.color: "#bac9e9"

        SceneBackdropBlur {
            objectName: "softwareTableBackdropBlur"
            effectEnabled: false
            anchors.fill: parent
            anchors.margins: 1
            backdropSource: workbenchSceneArt
            geometryItem: softwareTable
            cornerRadius: softwareTable.radius - 1
        }
        Rectangle {
            objectName: "softwareTableGlassTint"
            anchors.fill: parent
            anchors.margins: 1
            radius: softwareTable.radius - 1
            visible: root.backdropBlurEnabled && root.currentPageId === "workbench"
            gradient: Gradient {
                GradientStop { position: 0; color: (root.darkMode ? root.nightSurface : "#f0f5f5fd") }
                GradientStop { position: 1; color: (root.darkMode ? root.nightSurface : "#f0fafaff") }
            }
        }

        Column {
            z: 2
            anchors.fill: parent
            anchors.leftMargin: root.compactInventoryFirst ? 12 : 20
            anchors.rightMargin: root.compactInventoryFirst ? 12 : 20
            anchors.topMargin: !root.compactNav && root.height >= 800 ? 12 : 8
            anchors.bottomMargin: 8
            spacing: !root.compactNav && root.height >= 800 ? 12 : 6
            Flow {
                id: softwareFilterFlow
                objectName: "softwareFilterFlow"
                width: parent.width
                height: implicitHeight
                spacing: root.visualReferenceMode && root.width >= 1320 && root.height >= 800 ? 11 : 7
                Repeater {
                    model: root.visualReferenceMode
                           ? [
                               { label: "全部软件　1,248", filter: 0, visualWidth: 128 },
                               { label: "可更新　286", filter: -1, visualWidth: 103 },
                               { label: "AI Agent　86", filter: -3, visualWidth: 110 },
                               { label: "开发工具　320", filter: -4, visualWidth: 122 },
                               { label: "运行时　152", filter: -5, visualWidth: 112 },
                               { label: "系统工具　210", filter: -6, visualWidth: 117 },
                               { label: "桌面应用　124", filter: -7, visualWidth: 121 },
                               { label: "···", filter: -2, visualWidth: 32 }
                           ]
                           : root.width < 1000
                           ? [
                               { label: "全部软件", filter: 0 },
                               { label: "CLI 工具", filter: 13 },
                               { label: "桌面应用", filter: 2 }
                           ]
                           : root.width < 1440 ? [
                               { label: "全部软件", filter: 0 },
                               { label: "更新候选", filter: 12 },
                               { label: "CLI 工具", filter: 13 },
                               { label: "桌面应用", filter: 2 }
                           ] : [
                               { label: "全部软件", filter: 0 },
                               { label: "更新候选", filter: 12 },
                               { label: "CLI 工具", filter: 13 },
                               { label: "系统包", filter: 14 },
                               { label: "桌面应用", filter: 2 },
                           ]
                    delegate: MotionButton {
                        id: filterButton
                        required property var modelData
                        required property int index
                        objectName: "softwareFilterButton_" + modelData.filter
                        visible: !root.compactInventoryFirst || modelData.filter === 0
                        readonly property string categoryGlyphId:
                            modelData.filter === 0 ? "all"
                            : modelData.filter === 2 || modelData.filter === -7 ? "desktop"
                            : modelData.filter === 12 || modelData.filter === -1 ? "updates"
                            : modelData.filter === 13 || modelData.filter === -3 ? "cli"
                            : modelData.filter === 14 || modelData.filter <= -4 ? "system" : ""
                        width: root.visualReferenceMode
                               ? root.width >= 1320 && root.height >= 800
                                   ? modelData.visualWidth
                                   : modelData.filter === 0 ? 124
                                     : modelData.filter === -2 ? 34 : 84
                               : index === 0 ? 126
                                 : modelData.filter === 12 ? 116
                                 : modelData.filter === 14 ? 104 : 110
                        height: !root.compactNav && root.height >= 800 ? 30 : 28
                        // Refresh the label without replacing the focused filter delegate.
                        readonly property string countText: {
                            switch (modelData.filter) {
                            case 0: return root.inventoryRecordCountText()
                            case 12: return root.overviewCandidateMetricText()
                            case 13: return String(softwareModel.cliToolFilterCount)
                            case 14: return String(softwareModel.systemPackageFilterCount)
                            case 2: return String(softwareModel.desktopSoftwareCount)
                            default: return ""
                            }
                        }
                        text: root.visualReferenceMode ? modelData.label : modelData.label + "　" + countText
                        readonly property string evidenceDescription:
                            modelData.filter === 13
                                ? "此数统计清单中归类为 CLI 软件的记录；工作台 AI Agent / CLI 轨道统计扫描到的 PATH 工具实例，两者口径不同。"
                                : modelData.filter === 12
                                    ? root.overviewSummaryDetail(2)
                                    : modelData.filter === 14
                                        ? "此数统计当前清单中的系统包记录，不代表更新候选或风险数量。"
                                        : modelData.filter === 2
                                            ? "此数统计当前清单中有桌面应用入口的记录。"
                                            : "此数统计当前清单中符合该分类的记录。"
                        highlighted: false
                        font.pixelSize: root.compactNav ? 11 : 12
                        font.bold: root.visualReferenceMode
                            ? modelData.filter === 0
                            : softwareModel.filterMode === modelData.filter
                        enabled: !root.visualReferenceMode || modelData.filter === 0
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus
                        function activateFilter() {
                            if (!root.visualReferenceMode)
                                softwareModel.setFilterMode(modelData.filter)
                        }
                        onClicked: activateFilter()
                        Accessible.name: text + (root.visualReferenceMode ? "，视觉参考分类" : "，筛选软件清单")
                        Accessible.description: root.visualReferenceMode
                            ? "已批准效果图中的示意分类；不是本机扫描数量。"
                            : evidenceDescription
                        ToolTip.visible: hovered && !root.visualReferenceMode
                            && modelData.filter !== 0
                        ToolTip.text: evidenceDescription
                        background: Rectangle {
                            id: filterBackground
                            readonly property bool activeFilter: root.visualReferenceMode
                                ? filterButton.modelData.filter === 0
                                : softwareModel.filterMode === filterButton.modelData.filter
                            radius: 14
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop {
                                    position: 0
                                    color: filterBackground.activeFilter ? "#5755f4"
                                        : filterButton.down ? (root.darkMode ? root.nightInset : "#e4e7ff")
                                        : filterButton.hovered ? (root.darkMode ? root.nightSurface : "#f0f7ff") : (root.darkMode ? root.nightSurface : "#ffffff")
                                }
                                GradientStop {
                                    position: 1
                                    color: filterBackground.activeFilter ? "#9a67f8"
                                        : filterButton.down ? (root.darkMode ? root.nightInset : "#dfe4ff")
                                        : filterButton.hovered ? (root.darkMode ? root.nightSurface : "#f0f7ff") : (root.darkMode ? root.nightSurface : "#f5f6ff")
                                }
                            }
                            Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                            border.color: root.visualReferenceMode
                                          ? (filterButton.modelData.filter === 0 ? "#b7b5f7" : (root.darkMode ? root.nightInset : "#d7ddf2"))
                                          : softwareModel.filterMode === filterButton.modelData.filter ? "#b7b5f7" : (root.darkMode ? root.nightInset : "#d7ddf2")
                            Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                            Row {
                                anchors.centerIn: parent
                                spacing: categoryIcon.visible ? 4 : 0
                                Item {
                                    id: categoryIcon
                                    objectName: "softwareCategoryIcon_" + filterButton.modelData.filter
                                    visible: filterButton.categoryGlyphId.length > 0
                                    width: visible ? 12 : 0
                                    height: 12
                                    CategoryGlyph {
                                        objectName: "softwareCategoryVector_" + filterButton.modelData.filter
                                        anchors.centerIn: parent
                                        glyphId: filterButton.categoryGlyphId
                                        stroke: filterBackground.activeFilter ? "#ffffff"
                                            : glyphId === "updates" ? "#d88713" : "#42518f"
                                        Accessible.ignored: true
                                    }
                                }
                                LiteralText {
                                    width: Math.max(0, filterButton.width - (categoryIcon.visible ? 24 : 8))
                                    text: filterButton.text
                                    color: filterBackground.activeFilter ? "#ffffff" : root.mutedInk
                                    font.pixelSize: root.compactNav ? 11 : 12
                                    font.bold: root.visualReferenceMode
                                        ? filterButton.modelData.filter === 0
                                        : softwareModel.filterMode === filterButton.modelData.filter
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        contentItem: Item { }
                    }
                }
                MotionButton {
                    id: additionalSourceFilterButton
                    objectName: "additionalSourceFilterButton"
                    visible: !root.visualReferenceMode
                    width: root.compactInventoryFirst ? 82
                        : root.shortViewport ? 58 : sourceFilterActive ? 108 : 32
                    height: !root.compactNav && root.height >= 800 ? 30 : 28
                    readonly property bool sourceFilterActive:
                        root.inventoryModel.filterMode >= 3 && root.inventoryModel.filterMode <= 11
                    text: root.compactInventoryFirst
                        ? ({ 2: "桌面应用", 12: "更新候选", 13: "CLI 工具", 14: "系统包" }[root.inventoryModel.filterMode]
                            || (sourceFilterActive ? root.additionalSourceFilterLabel() : "筛选 ▾"))
                        : sourceFilterActive ? root.additionalSourceFilterLabel()
                            : root.shortViewport ? "更多" : "···"
                    // Material's inherited vertical padding can consume all
                    // 28px when contentItem is a zero-implicit-height wrapper.
                    // Keep the label and vector dots inside a real content box.
                    topPadding: 0
                    bottomPadding: 0
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    onClicked: additionalSourceFilterMenu.open()
                    ToolTip.visible: hovered
                    ToolTip.text: additionalSourceFilterButton.sourceFilterActive
                        ? "当前来源：" + root.additionalSourceFilterLabel() + "；点击切换来源"
                        : root.compactInventoryFirst ? "按软件类别或管理器筛选" : "筛选其他软件来源"
                    Accessible.name: root.compactInventoryFirst
                        ? "筛选软件清单，当前：" + text
                        : additionalSourceFilterButton.sourceFilterActive
                            ? "当前来源筛选：" + text + "，打开来源菜单"
                            : "打开其他软件来源筛选菜单"
                    background: Rectangle {
                        radius: 14
                        color: additionalSourceFilterButton.sourceFilterActive ? (root.darkMode ? root.nightInset : "#e9eaff")
                               : additionalSourceFilterButton.hovered ? (root.darkMode ? root.nightSurface : "#f0f7ff") : (root.darkMode ? root.nightSurface : "#f5f6ff")
                        border.color: additionalSourceFilterButton.sourceFilterActive ? "#b7b5f7" : (root.darkMode ? root.nightInset : "#d7ddf2")
                    }
                    contentItem: Item {
                        Row {
                            objectName: "additionalSourceFilterDots"
                            visible: !root.compactInventoryFirst
                                && !additionalSourceFilterButton.sourceFilterActive && !root.shortViewport
                            anchors.centerIn: parent
                            spacing: 3
                            Repeater {
                                model: 3
                                delegate: Rectangle {
                                    width: 3; height: 3; radius: 1.5
                                    color: root.indigo
                                }
                            }
                        }
                        LiteralText {
                            objectName: "additionalSourceFilterLabel"
                            anchors.fill: parent
                            visible: root.compactInventoryFirst || additionalSourceFilterButton.sourceFilterActive
                                || root.shortViewport
                            text: additionalSourceFilterButton.text
                            color: additionalSourceFilterButton.sourceFilterActive ? root.indigo : root.mutedInk
                            font.pixelSize: 11
                            font.bold: additionalSourceFilterButton.sourceFilterActive
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            elide: Text.ElideRight
                        }
                    }
                    Menu {
                        id: additionalSourceFilterMenu
                        objectName: "additionalSourceFilterMenu"
                        y: additionalSourceFilterButton.height
                        MenuItem {
                            objectName: "compactCategoryFilter_12"
                            visible: root.compactInventoryFirst
                            text: "更新候选　" + root.overviewCandidateMetricText()
                            checkable: true
                            checked: root.inventoryModel.filterMode === 12
                            onTriggered: root.inventoryModel.setFilterMode(12)
                        }
                        MenuItem {
                            objectName: "compactCategoryFilter_13"
                            visible: root.compactInventoryFirst
                            text: "CLI 工具　" + softwareModel.cliToolFilterCount
                            checkable: true
                            checked: root.inventoryModel.filterMode === 13
                            onTriggered: root.inventoryModel.setFilterMode(13)
                        }
                        MenuItem {
                            objectName: "compactCategoryFilter_14"
                            visible: root.compactInventoryFirst
                            text: "系统包　" + softwareModel.systemPackageFilterCount
                            checkable: true
                            checked: root.inventoryModel.filterMode === 14
                            onTriggered: root.inventoryModel.setFilterMode(14)
                        }
                        MenuItem {
                            objectName: "compactCategoryFilter_2"
                            visible: root.compactInventoryFirst
                            text: "桌面应用　" + softwareModel.desktopSoftwareCount
                            checkable: true
                            checked: root.inventoryModel.filterMode === 2
                            onTriggered: root.inventoryModel.setFilterMode(2)
                        }
                        MenuSeparator { visible: root.compactInventoryFirst }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_npm"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 3
                            text: "npm 全局　" + root.managerInventoryCountLabel(
                                "npm", root.inventoryModel.npmGlobalPackageCount)
                            onTriggered: root.inventoryModel.setFilterMode(3)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_rpm"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 4
                            text: "RPM　" + root.managerInventoryCountLabel(
                                "rpm", root.inventoryModel.rpmInstanceCount)
                            onTriggered: root.inventoryModel.setFilterMode(4)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_flatpak"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 5
                            text: "Flatpak　" + root.managerInventoryCountLabel(
                                "flatpak", root.inventoryModel.flatpakInstanceCount)
                            onTriggered: root.inventoryModel.setFilterMode(5)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_dpkg"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 6
                            text: "dpkg　" + root.managerInventoryCountLabel(
                                "dpkg", root.inventoryModel.dpkgInstanceCount)
                            onTriggered: root.inventoryModel.setFilterMode(6)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_pipx"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 7
                            text: "pipx　" + root.managerInventoryCountLabel(
                                "pipx", root.inventoryModel.pipxInstanceCount)
                            onTriggered: root.inventoryModel.setFilterMode(7)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_mise"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 8
                            text: "mise　" + root.managerInventoryCountLabel(
                                "mise", root.inventoryModel.miseInstanceCount)
                            onTriggered: root.inventoryModel.setFilterMode(8)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_uv"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 9
                            text: "uv　" + root.managerInventoryCountLabel(
                                "uv", root.inventoryModel.uvInstanceCount)
                            onTriggered: root.inventoryModel.setFilterMode(9)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_pnpm"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 10
                            text: "pnpm 全局　" + root.managerInventoryCountLabel(
                                "pnpm", root.inventoryModel.pnpmGlobalPackageCount)
                            onTriggered: root.inventoryModel.setFilterMode(10)
                        }
                        MenuItem {
                            objectName: "additionalSourceFilterItem_bun"
                            checkable: true
                            checked: root.inventoryModel.filterMode === 11
                            text: "Bun 全局　" + root.managerInventoryCountLabel(
                                "bun", root.inventoryModel.bunGlobalPackageCount)
                            onTriggered: root.inventoryModel.setFilterMode(11)
                        }
                    }
                }
                MotionButton {
                    id: npmPipxUpdateCheckButton
                    objectName: "npmPipxUpdateCheckButton"
                    visible: !root.visualReferenceMode
                    width: root.compactInventoryFirst ? 62 : root.shortViewport ? 50 : 118
                    height: !root.compactNav && root.height >= 800 ? 30 : 28
                    text: softwareModel.scanRunning
                          ? !softwareModel.scanUpdateCheckRequested ? "读取中…"
                            : softwareModel.scanCancelRequested ? "正在取消…" : "取消检查"
                          : root.shortViewport || root.compactInventoryFirst ? "检查" : "检查 npm / pipx"
                    enabled: !root.visualReferenceMode && !softwareModel.stressTest
                             && (!softwareModel.scanRunning
                                 || (softwareModel.scanUpdateCheckRequested
                                     && !softwareModel.scanCancelRequested))
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    onClicked: softwareModel.scanRunning
                               ? softwareModel.cancelUpdateChecks()
                               : softwareModel.checkForUpdates()
                    ToolTip.visible: (root.shortViewport || root.compactInventoryFirst) && hovered
                    ToolTip.text: "只读检查 npm 与 pipx 更新候选"
                    Accessible.name: softwareModel.scanRunning
                                     ? softwareModel.scanUpdateCheckRequested
                                         ? "取消后续只读更新请求"
                                         : "正在读取本机软件清单"
                                     : "只读检查 npm 与 pipx 更新候选"
                    background: Rectangle {
                        radius: 14
                        color: npmPipxUpdateCheckButton.enabled
                               ? npmPipxUpdateCheckButton.hovered ? (root.darkMode ? root.nightSurface : "#eef7f6") : (root.darkMode ? root.nightSurface : "#ffffff")
                               : (root.darkMode ? root.nightSurface : "#f0f1f5")
                        border.color: npmPipxUpdateCheckButton.activeFocus ? root.indigo : root.line
                        border.width: npmPipxUpdateCheckButton.activeFocus ? 2 : 1
                        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                    }
                    contentItem: LiteralText {
                        text: npmPipxUpdateCheckButton.text
                        color: npmPipxUpdateCheckButton.enabled ? root.ink : "#687588"
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                Item {
                    id: toolbarFlexibleSpace
                    objectName: "visualReferenceToolbarSpacer"
                    readonly property real remainingWidth: {
                        let occupied = 0
                        let itemCount = 0
                        for (const item of softwareFilterFlow.children) {
                            if (item === toolbarFlexibleSpace || !item.visible
                                || item.width <= 0 || item.height <= 0)
                                continue
                            occupied += item.width
                            ++itemCount
                        }
                        return Math.max(0, softwareFilterFlow.width - occupied
                                        - itemCount * softwareFilterFlow.spacing)
                    }
                    visible: (root.compactInventoryFirst || (root.width >= 1320 && root.height >= 800))
                        && (root.visualReferenceMode || remainingWidth > 0)
                    width: visible ? root.visualReferenceMode ? 37 : remainingWidth : 0
                    height: 1
                }
                MotionButton {
                    id: sortButton
                    objectName: "softwareSortButton"
                    width: root.shortViewport || root.compactInventoryFirst ? 84
                         : root.visualReferenceMode && root.width >= 1320 ? 154 : 132
                    height: !root.compactNav && root.height >= 800 ? 30 : 28
                    text: root.shortViewport || root.compactInventoryFirst
                          ? softwareModel.sortDescending ? "更新优先 ↓" : "更新优先 ↑"
                          : softwareModel.sortDescending ? "排序：更新优先　↓" : "排序：更新优先　↑"
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus
                    onClicked: softwareModel.toggleSortOrder()
                    ToolTip.visible: root.shortViewport && hovered
                    ToolTip.text: "更新候选优先；同组内按名称切换升序或降序"
                    Accessible.name: text + "，切换排序方向"
                    background: Rectangle {
                        radius: 14
                        color: sortButton.hovered || sortButton.activeFocus ? (root.darkMode ? root.nightSurface : "#eef7f6") : (root.darkMode ? root.nightSurface : "#ffffff")
                        border.color: sortButton.activeFocus ? root.indigo : root.line
                        border.width: sortButton.activeFocus ? 2 : 1
                        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                    }
                    contentItem: LiteralText {
                        text: sortButton.text
                        color: root.mutedInk
                        font.pixelSize: 11
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
                MotionButton {
                    id: listModeButton
                    objectName: "softwareListModeButton"
                    width: root.shortViewport ? 44 : 40
                    height: !root.compactNav && root.height >= 800 ? 30 : 28; padding: 0
                    hoverEnabled: true
                    onClicked: root.gridViewMode = false
                    Accessible.name: "列表视图"
                    text: "列表"
                    highlighted: !root.gridViewMode
                    ToolTip.visible: hovered
                    ToolTip.text: "切换到列表视图"
                    background: Rectangle {
                        radius: 7
                        color: !root.gridViewMode ? (root.darkMode ? root.nightSurface : "#f5f4ff") : parent.hovered ? (root.darkMode ? root.nightSurface : "#f5f6ff") : (root.darkMode ? root.nightSurface : "#ffffff")
                        border.color: !root.gridViewMode ? "#b7b5f7" : root.line
                        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                    }
                    contentItem: Item {
                        id: listModeGlyphItem
                        objectName: "softwareListModeGlyph"
                        property color glyphColor: !root.gridViewMode ? root.indigo : root.mutedInk
                        Item {
                            anchors.centerIn: parent
                            width: 17
                            height: 17
                            Repeater {
                                model: 3
                                Rectangle {
                                    x: 0
                                    y: 2 + index * 5
                                    width: 2.5
                                    height: 2.5
                                    radius: 1.25
                                    color: listModeGlyphItem.glyphColor
                                }
                            }
                            Repeater {
                                model: 3
                                Rectangle {
                                    x: 5
                                    y: 2.5 + index * 5
                                    width: 11
                                    height: 1.5
                                    radius: 0.75
                                    color: listModeGlyphItem.glyphColor
                                }
                            }
                        }
                    }
                }
                MotionButton {
                    id: gridModeButton
                    objectName: "softwareGridModeButton"
                    width: root.shortViewport ? 44 : 40
                    height: !root.compactNav && root.height >= 800 ? 30 : 28; padding: 0
                    hoverEnabled: true
                    onClicked: root.gridViewMode = true
                    Accessible.name: "网格视图"
                    text: "网格"
                    highlighted: root.gridViewMode
                    ToolTip.visible: hovered
                    ToolTip.text: "切换到网格视图"
                    background: Rectangle {
                        radius: 7
                        color: root.gridViewMode ? (root.darkMode ? root.nightSurface : "#f5f4ff") : parent.hovered ? (root.darkMode ? root.nightSurface : "#f5f6ff") : (root.darkMode ? root.nightSurface : "#ffffff")
                        border.color: root.gridViewMode ? "#b7b5f7" : root.line
                        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 110 } }
                    }
                    contentItem: Item {
                        id: gridModeGlyphItem
                        objectName: "softwareGridModeGlyph"
                        property color glyphColor: root.gridViewMode ? root.indigo : root.mutedInk
                        Item {
                            anchors.centerIn: parent
                            width: 17
                            height: 17
                            Repeater {
                                model: 4
                                Rectangle {
                                    x: 2 + (index % 2) * 7
                                    y: 2 + Math.floor(index / 2) * 7
                                    width: 5
                                    height: 5
                                    radius: 0.8
                                    color: "transparent"
                                    border.width: 1.25
                                    border.color: gridModeGlyphItem.glyphColor
                                }
                            }
                        }
                    }
                }
                MotionButton {
                    id: columnSettingsButton
                    objectName: "softwareColumnSettingsButton"
                    width: root.shortViewport || root.compactInventoryFirst ? 40 : 88
                    height: !root.compactNav && root.height >= 800 ? 30 : 28; padding: 0
                    hoverEnabled: true
                    enabled: !root.gridViewMode
                    onClicked: columnMenu.open()
                    Accessible.name: "列设置"
                    text: root.shortViewport || root.compactInventoryFirst ? "列" : "列设置"
                    ToolTip.visible: root.shortViewport && hovered
                    ToolTip.text: "选择清单中显示的列"
                    background: Rectangle {
                        radius: 14
                        color: root.darkMode
                            ? (columnSettingsButton.hovered ? root.nightInset : root.nightSurface)
                            : (columnSettingsButton.hovered ? "#f3f5fa" : "white")
                        border.color: root.line
                    }
                    contentItem: LiteralText { text: columnSettingsButton.text; color: columnSettingsButton.enabled ? root.mutedInk : "#9aa5b4"; font.pixelSize: 11; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    InventoryColumns { id: columnMenu; y: columnSettingsButton.height }
                }
            }

            Item {
                id: softwareItemsViewport
                objectName: "softwareItemsViewport"
                width: parent.width
                height: Math.max(0, parent.height - softwareFilterFlow.height - parent.spacing)

                Rectangle {
                    anchors.fill: softwareColumnHeaderRow
                    anchors.leftMargin: -9
                    anchors.rightMargin: -8
                    visible: root.compactInventoryFirst && !root.gridViewMode
                    radius: 7
                    color: (root.darkMode ? root.nightSurface : "#edf0fb")
                }
                Row {
                    id: softwareColumnHeaderRow
                    objectName: "softwareColumnHeaderRow"
                    visible: !root.gridViewMode
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 9
                    anchors.rightMargin: 8
                    height: Math.min(parent.height,
                        !root.compactNav && root.height >= 800 ? 26 : 25)
                    spacing: 0
                    Repeater {
                        model: [
                            { label: "软件名称", factor: root.compactInventoryFirst ? 0.47 : root.compactNav ? 0.44 : root.inventoryWideColumnFactors[0], enabled: true },
                            { label: "当前版本", factor: root.compactInventoryFirst ? 0.18 : root.compactNav ? 0.20 : root.inventoryWideColumnFactors[1], enabled: true },
                            { label: "渠道候选版本", factor: root.inventoryWideColumnFactors[2], enabled: !root.compactNav && root.showLatestVersionColumn },
                            { label: "来源 / 管理器", factor: root.inventoryWideColumnFactors[3], enabled: !root.compactNav && root.showSourceColumn },
                            { label: "安装实例", factor: root.inventoryWideColumnFactors[4], enabled: !root.compactNav && root.showInstanceColumn },
                            { label: "更新状态", factor: root.compactInventoryFirst ? 0.19 : root.compactNav ? 0.22 : root.inventoryWideColumnFactors[5], enabled: root.showStatusColumn },
                            { label: "风险", factor: root.inventoryWideColumnFactors[6], enabled: !root.compactNav && root.showRiskColumn },
                            { label: "最后检查", factor: root.inventoryWideColumnFactors[7], enabled: !root.compactNav && root.showLastCheckedColumn },
                            { label: "操作", factor: root.compactInventoryFirst ? 0.16 : root.compactNav ? 0.14 : root.inventoryWideColumnFactors[8], enabled: true }
                        ]
                        delegate: Item {
                            required property int index
                            required property var modelData
                            width: root.tableColumnWidth(parent.width, modelData.factor, modelData.enabled)
                            height: parent.height
                            Rectangle {
                                objectName: "softwareColumnDivider_" + index
                                visible: !root.compactNav && index > 0 && parent.width > 0
                                x: -16
                                width: 1
                                height: 12
                                anchors.verticalCenter: parent.verticalCenter
                                color: (root.darkMode ? root.nightInset : "#dfe3f4")
                                Accessible.ignored: true
                            }
                            LiteralText {
                                id: softwareColumnHeaderText
                                objectName: "softwareColumnHeader_" + index
                                anchors.fill: parent
                                leftPadding: index === 0 ? (root.compactInventoryFirst ? 70 : 46) : 0
                                horizontalAlignment: root.compactInventoryFirst && index === 5
                                    ? Text.AlignHCenter : Text.AlignLeft
                                verticalAlignment: Text.AlignVCenter
                                text: modelData.label
                                color: root.mutedInk
                                font.pixelSize: 12
                                font.weight: root.compactNav ? Font.Normal : Font.DemiBold
                                elide: Text.ElideRight
                            }
                            MotionCheckBox {
                                id: softwareSelectAllCheckbox
                                objectName: "softwareSelectAllCheckbox"
                                visible: index === 0
                                width: 18
                                height: 18
                                padding: 0
                                anchors.left: parent.left
                                anchors.leftMargin: !root.compactNav ? 4 : 0
                                anchors.verticalCenter: parent.verticalCenter
                                tristate: true
                                checkState: root.safeBatchUpdateVisibleSelectionState.partiallySelected
                                    ? Qt.PartiallyChecked
                                    : root.safeBatchUpdateVisibleSelectionState.allSelected
                                        ? Qt.Checked : Qt.Unchecked
                                enabled: visible && !root.visualReferenceMode
                                    && !softwareModel.scanRunning
                                    && root.safeBatchUpdateVisibleSelectionState.canSelect === true
                                Accessible.name: "选择当前清单中可识别的全部安装实例"
                                Accessible.description: "仅改变批量只读预检的实例选择，不查询来源、申请授权或执行软件事务。"
                                ToolTip.visible: hovered
                                ToolTip.text: "全选或取消当前清单中身份可核验的安装实例"
                                onClicked: softwareModel.setBatchUpdateVisibleInstancesSelected(
                                    !root.safeBatchUpdateVisibleSelectionState.allSelected)
                            }
                        }
                    }
                }

                ListView {
                    id: softwareList
                    objectName: "softwareList"
                    visible: !root.gridViewMode
                    anchors.top: softwareColumnHeaderRow.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    // Align the inventory viewport to complete rows while retaining the
                    // ordinary scrollable, recycled model for subsequent rows.
                    readonly property real availableRowHeight:
                        Math.max(0, parent.height - softwareColumnHeaderRow.height)
                    readonly property int rowHeight: root.compactInventoryFirst ? 33
                        : root.height < 800 || root.compactNav ? 31 : 38
                    readonly property int wholeRowCount:
                        Math.floor((availableRowHeight + spacing) / (rowHeight + spacing))
                    anchors.bottomMargin: root.compactInventoryFirst || (!root.compactNav && root.height >= 800)
                        ? Math.max(0, availableRowHeight - (wholeRowCount > 0
                            ? wholeRowCount * rowHeight + (wholeRowCount - 1) * spacing : 0)) : 0
                    clip: true
                    model: root.gridViewMode ? null : softwareModel
                    reuseItems: true
                    cacheBuffer: Math.max(0, height * 2)
                    spacing: root.shortViewport || root.compactInventoryFirst ? 2
                        : !root.compactNav && root.height >= 800 ? 0.5 : 4
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    function revealFocusedRow() {
                        if (!visible || !enabled || height <= 0)
                            return
                        let row = root.activeFocusItem
                        while (row && row.parent !== contentItem)
                            row = row.parent
                        if (!row || row.index === undefined || row.index < 0)
                            return
                        const y = row.mapToItem(softwareList, 0, 0).y
                        if (y < -0.5 || y + row.height > height + 0.5)
                            positionViewAtIndex(row.index, ListView.Contain)
                    }
                    onHeightChanged: revealFocusedRow()
                    Connections {
                        target: root
                        enabled: softwareList.visible && softwareList.enabled
                        function onActiveFocusItemChanged() { softwareList.revealFocusedRow() }
                    }
                    delegate: Rectangle {
                        required property int index
                        required property string instanceId
                        objectName: "softwareRow_" + index
                        required property string displayName
                        required property string category
                        required property string productCategory
                        required property string currentVersion
                        required property string latestVersion
                        required property string source
                        required property string instances
                        required property string status
                        required property string updateStatus
                        required property string risk
                        required property string iconName
                        required property string updateCheckedAtUtc
                        required property string identityManager
                        required property string identityScope
                        readonly property string sourceDisplayLabel:
                            root.inventorySourceLabel(source, identityScope)
                        readonly property bool genericAppIcon: iconName === "application-x-executable"
                            || iconName === "package-x-generic"
                        property bool selected: index === root.tableSelectionIndex
                        property bool rowHovered: false
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: displayName + "，当前版本 " + currentVersion
                        Accessible.description: "选择此软件安装记录，打开详情面板。"
                        Accessible.onPressAction: activateRow()
                        width: softwareList.width
                        height: softwareList.rowHeight
                        radius: 10
                        scale: rowHovered && !root.reducedMotion ? 1.003 : 1.0
                        color: selected ? (root.darkMode ? root.nightInset : "#e9eaff") : rowHovered ? (root.darkMode ? root.nightSurface : "#ffffff") : (root.darkMode ? root.nightSurface : "#f9f8f9fe")
                        border.color: activeFocus ? root.indigo : selected ? "#b7b5f7" : rowHovered ? (root.darkMode ? root.nightInset : "#c5c8e7") : (root.darkMode ? root.nightInset : "#e6e9f7")
                        border.width: activeFocus ? 2 : 1
                        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 100 } }
                        Behavior on border.color { ColorAnimation { duration: root.reducedMotion ? 0 : 100 } }
                        Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 115; easing.type: Easing.OutCubic } }
                        function activateRow() {
                            root.openInventoryDetail(index)
                        }
                        function openDetailTab(tabIndex) {
                            root.openInventoryDetail(index, tabIndex)
                        }
                        Keys.onReturnPressed: activateRow()
                        Keys.onEnterPressed: activateRow()
                        Keys.onSpacePressed: activateRow()
                        Keys.onUpPressed: event => {
                            event.accepted = activeFocus && root.focusInventoryRow(softwareList, index - 1)
                        }
                        Keys.onDownPressed: event => {
                            event.accepted = activeFocus && root.focusInventoryRow(softwareList, index + 1)
                        }

                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: 9
                            anchors.rightMargin: 8
                            spacing: 0
                            Row {
                                width: root.tableColumnWidth(parent.width, root.compactInventoryFirst ? 0.47 : root.compactNav ? 0.44 : root.inventoryWideColumnFactors[0], true)
                                height: parent.height
                                spacing: 7
                                MotionCheckBox {
                                    id: softwareRowSelector
                                    objectName: "softwareRowSelector_" + index
                                    z: 2
                                    width: 18
                                    height: 18
                                    padding: 0
                                    transform: Translate { x: !root.compactNav ? 4 : 0 }
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: !root.visualReferenceMode
                                        && root.safeBatchUpdateSelection.indexOf(instanceId) >= 0
                                    enabled: !root.visualReferenceMode && !softwareModel.scanRunning
                                        && root.batchChoiceSelectable(instanceId)
                                    Accessible.name: "选择软件安装实例 " + displayName
                                    Accessible.description: "加入或移出批量只读预检选择，不会执行软件事务。"
                                    onClicked: softwareModel.setBatchUpdateInstanceSelected(
                                        instanceId, checked)
                                }
                                Item {
                                    objectName: "softwareRowIconSpacer_" + index
                                    visible: softwareRowIconSlot.width > 3
                                    width: visible ? (root.compactInventoryFirst ? 5 : 14) : 0
                                    height: 1
                                }
                                Image {
                                    id: softwareRowIconSlot
                                    sourceSize.width: source.toString().endsWith(".svg") ? 96 : -1
                                    objectName: "softwareRowAppIcon_" + index
                                    width: root.visualReferenceMode ? 30 : root.compactNav ? 28 : 32
                                    height: root.visualReferenceMode ? 30
                                        : root.compactNav ? 28 : 32
                                    anchors.verticalCenter: parent.verticalCenter
                                    source: root.appIconForRecord({ displayName: displayName, iconName: iconName })
                                    fillMode: Image.PreserveAspectFit
                                    mipmap: true
                                    // Unknown product art is still a valid visual fallback. Keep its
                                    // package mark fully legible; opacity must not imply a disabled row.
                                    opacity: 1
                                    Accessible.name: genericAppIcon || status !== Image.Ready
                                        ? "通用软件包图标；未提供专属图标"
                                        : source.toString().length ? displayName + " 图标" : ""
                                    ToolTip.visible: (genericAppIcon || status !== Image.Ready) && softwareRowIconHover.hovered
                                    ToolTip.text: "未读取到此条目的专属图标；当前显示通用软件包图标。"
                                    HoverHandler { id: softwareRowIconHover }
                                    Image {
                                        anchors.fill: parent
                                        source: root.packageFallbackIcon
                                        fillMode: Image.PreserveAspectFit
                                        visible: softwareRowIconSlot.status !== Image.Ready
                                    }
                                }
                                Column {
                                width: parent.width - (softwareRowIconSlot.width > 3
                                    ? (root.compactInventoryFirst ? 80 : root.compactNav ? 81 : 85) : 38)
                                    anchors.verticalCenter: parent.verticalCenter
                                    LiteralText {
                                        objectName: "softwareRowName_" + index
                                        text: displayName
                                        property string fullNameTooltipText: displayName
                                        property bool fullNameTooltipVisible:
                                            softwareRowNameHover.hovered && truncated
                                        Accessible.name: displayName
                                        Accessible.description: truncated
                                            ? "名称已截断；可悬停查看完整名称。" : displayName
                                        color: root.ink
                                        font.pixelSize: 13
                                        font.bold: true
                                        elide: Text.ElideMiddle
                                        width: parent.width
                                        EvidenceToolTip {
                                            visible: parent.fullNameTooltipVisible
                                            text: parent.fullNameTooltipText
                                            delay: 450
                                        }
                                        HoverHandler {
                                            id: softwareRowNameHover
                                        }
                                    }
                                    LiteralText {
                                        objectName: "softwareRowSubtitle_" + index
                                        text: root.compactInventoryFirst
                                            ? (source || "来源未知") + (productCategory ? " · " + productCategory : "")
                                            : root.compactNav ? productCategory + " · " + source : productCategory
                                        color: root.mutedInk
                                        font.pixelSize: root.compactNav ? 11 : 12
                                        elide: Text.ElideRight
                                        width: parent.width
                                    }
                                }
                            }
                            LiteralText {
                                objectName: "softwareRowCurrentVersion_" + index
                                width: root.tableColumnWidth(parent.width, root.compactInventoryFirst ? 0.18 : root.compactNav ? 0.20 : root.inventoryWideColumnFactors[1], true)
                                height: parent.height
                                verticalAlignment: Text.AlignVCenter
                                text: currentVersion
                                textFormat: Text.PlainText
                                color: root.ink
                                font.pixelSize: root.compactNav ? 12 : 13
                                elide: Text.ElideRight
                                Accessible.name: text
                                Accessible.description: "本机安装版本：" + text
                                readonly property alias evidenceToolTip: currentVersionEvidenceTip
                                EvidenceToolTip {
                                    id: currentVersionEvidenceTip
                                    visible: parent.truncated && currentVersionHover.hovered
                                    text: parent.text
                                }
                                HoverHandler { id: currentVersionHover }
                            }
                            LiteralText {
                                objectName: "softwareRowCandidateVersion_" + index
                                width: root.tableColumnWidth(parent.width, root.inventoryWideColumnFactors[2], !root.compactNav && root.showLatestVersionColumn)
                                height: parent.height
                                verticalAlignment: Text.AlignVCenter
                                text: latestVersion
                                textFormat: Text.PlainText
                                color: root.visualReferenceMode
                                    ? (status === "可更新" ? root.mint : root.ink)
                                    : updateStatus === "candidate" ? root.mint : root.mutedInk
                                font.pixelSize: root.compactNav ? 12 : 13
                                elide: Text.ElideRight
                                Accessible.name: text
                                Accessible.description: "渠道候选或检查状态：" + text
                                readonly property alias evidenceToolTip: candidateVersionEvidenceTip
                                EvidenceToolTip {
                                    id: candidateVersionEvidenceTip
                                    visible: parent.truncated && candidateVersionHover.hovered
                                    text: parent.text
                                }
                                HoverHandler { id: candidateVersionHover }
                            }
                            Item {
                                id: softwareRowSourceCell
                                objectName: "softwareRowSource_" + index
                                property string text: sourceDisplayLabel
                                width: root.tableColumnWidth(parent.width, root.inventoryWideColumnFactors[3], !root.compactNav && root.showSourceColumn)
                                height: parent.height
                                Accessible.name: sourceDisplayLabel || "来源未知"
                                Accessible.description: "适配器身份：" + (identityManager || "未知")
                                    + "；安装范围：" + (identityScope || "未知")
                                Rectangle {
                                    objectName: "softwareRowSourcePill_" + index
                                    x: 1
                                    width: Math.max(0, Math.min(parent.width - 10,
                                        Math.max(74, softwareRowSourceText.implicitWidth
                                            + (softwareRowSourceIdentity.visible ? 36 : 12))))
                                    height: 27
                                    radius: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    // The approved table uses a quiet manager mark and label
                                    // inside the row, not a second nested badge. Keep this
                                    // geometry for stable hit/column diagnostics while the row
                                    // itself supplies the glass surface.
                                    color: "transparent"
                                    border.color: "transparent"
                                }
                                ManagerIdentityBadge {
                                    id: softwareRowSourceIdentity
                                    objectName: "softwareRowSourceIdentity_" + index
                                    visible: identityManager.length > 0
                                    managerId: identityManager
                                    useNpmWordmark: root.currentPageId === "workbench"
                                    markSize: root.compactNav ? 16 : 18
                                    slotSize: root.compactNav ? 18 : 22
                                    width: root.compactNav ? 18 : 22
                                    height: parent.height
                                }
                                LiteralText {
                                    id: softwareRowSourceText
                                    objectName: "softwareRowSourceText_" + index
                                    x: softwareRowSourceIdentity.visible
                                        ? (root.compactNav ? 22 : 26) : 0
                                    width: Math.max(0, parent.width - x)
                                    height: parent.height
                                    verticalAlignment: Text.AlignVCenter
                                    text: sourceDisplayLabel
                                    color: root.ink
                                    font.pixelSize: root.compactNav ? 11 : 13
                                    elide: Text.ElideMiddle
                                    HoverHandler { id: softwareRowSourceHover }
                                    readonly property alias evidenceToolTip: sourceEvidenceTip
                                    EvidenceToolTip {
                                        id: sourceEvidenceTip
                                        visible: softwareRowSourceHover.hovered
                                            && (identityManager.length > 0 || identityScope.length > 0)
                                        text: "适配器身份：" + (identityManager || "未知")
                                            + " · 安装范围：" + (identityScope || "未知")
                                    }
                                }
                            }
                            LiteralText { objectName: "softwareRowInstances_" + index; width: root.tableColumnWidth(parent.width, root.inventoryWideColumnFactors[4], !root.compactNav && root.showInstanceColumn); height: parent.height; verticalAlignment: Text.AlignVCenter; text: instances; color: root.ink; font.pixelSize: root.compactNav ? 12 : 13; elide: Text.ElideRight }
                            Item {
                                visible: root.showStatusColumn
                                objectName: "softwareRowStatus_" + index
                                width: root.tableColumnWidth(parent.width, root.compactInventoryFirst ? 0.19 : root.compactNav ? 0.22 : root.inventoryWideColumnFactors[5], root.showStatusColumn)
                                height: parent.height
                                Rectangle {
                                    id: softwareRowStatusChip
                                    objectName: "softwareRowStatusChip_" + index
                                    readonly property bool uncheckedState: status === "未检查"
                                    readonly property bool unknownState: status === "未知"
                                        || (!root.visualReferenceMode
                                            && updateStatus === "unknown" && !uncheckedState)
                                    readonly property bool positiveState: status === "可更新"
                                        || status === "最新"
                                    readonly property string stateKind: uncheckedState ? "unchecked"
                                        : unknownState ? "unknown"
                                        : positiveState ? "positive" : "caution"
                                    width: Math.max(0, Math.min(parent.width - 6,
                                        Math.max(58, softwareRowStatusLabel.implicitWidth
                                            + (stateKind === "positive" ? 28 : 18))))
                                    height: root.compactNav ? 21 : 23
                                    radius: 11
                                    anchors.centerIn: parent
                                    color: uncheckedState ? (root.compactInventoryFirst ? (root.darkMode ? root.nightInset : "#e9edf7") : "#fff0d8")
                                        : unknownState ? (root.darkMode ? root.nightSurface : "#edf0f7")
                                        : positiveState ? (root.darkMode ? root.nightInset : "#ddf6eb") : "#fff3df"
                                    readonly property string evidenceHint:
                                        root.updateStatusHint({ coreUpdateStatus: updateStatus }, status)
                                    Accessible.name: "更新状态：" + status
                                    Accessible.description: evidenceHint
                                    readonly property alias evidenceToolTip: statusEvidenceTip
                                    EvidenceToolTip {
                                        id: statusEvidenceTip
                                        visible: softwareRowStatusHover.hovered
                                        text: parent.evidenceHint
                                    }
                                    HoverHandler { id: softwareRowStatusHover }
                                    Rectangle {
                                        objectName: "softwareRowStatusDot_" + index
                                        visible: softwareRowStatusChip.stateKind === "positive"
                                        width: 6; height: 6; radius: 3
                                        x: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: root.mint
                                        Accessible.ignored: true
                                    }

                                LiteralText {
                                    id: softwareRowStatusLabel
                                    objectName: "softwareRowStatusLabel_" + index
                                    anchors.fill: parent
                                    leftPadding: softwareRowStatusChip.stateKind === "positive" ? 18 : 8
                                    rightPadding: 8
                                    text: status
                                    color: softwareRowStatusChip.uncheckedState
                                        ? (root.compactInventoryFirst ? "#516382" : "#a56b12")
                                        : softwareRowStatusChip.unknownState ? "#63708e"
                                        : softwareRowStatusChip.positiveState ? root.mint : "#a56b12"
                                    font.pixelSize: root.compactNav ? 10 : 12
                                    font.bold: true
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }
                                }
                            }
                            Row {
                                id: softwareRowRiskCell
                                objectName: "softwareRowRisk_" + index
                                width: root.tableColumnWidth(parent.width, root.inventoryWideColumnFactors[6], !root.compactNav && root.showRiskColumn)
                                height: parent.height
                                readonly property string displayedRisk: root.visualReferenceMode
                                    ? index === 1 ? "无" : index === 2 ? "中" : "低"
                                    : ["低", "中", "高", "无"].indexOf(risk) >= 0 ? risk : "未评估"
                                Accessible.name: "风险状态：" + displayedRisk
                                Accessible.description: displayedRisk === "未评估"
                                    ? "现有来源和版本证据不足以评估风险。还需核对安全公告、签名和事务影响。"
                                    : "当前模型提供的风险状态：" + displayedRisk
                                readonly property alias evidenceToolTip: riskEvidenceTip
                                EvidenceToolTip {
                                    id: riskEvidenceTip
                                    visible: softwareRowRiskHover.hovered
                                    text: parent.Accessible.description
                                }
                                HoverHandler { id: softwareRowRiskHover }
                                Rectangle {
                                    id: softwareRowRiskChip
                                    objectName: "softwareRowRiskChip_" + index
                                    readonly property bool unknownRisk: softwareRowRiskCell.displayedRisk === "未评估"
                                    readonly property bool cautionRisk: softwareRowRiskCell.displayedRisk === "中"
                                    readonly property bool highRisk: softwareRowRiskCell.displayedRisk === "高"
                                    readonly property color riskTone: unknownRisk ? "#8997b3"
                                        : highRisk ? "#dd4960" : cautionRisk ? "#e99b36" : root.mint
                                    width: Math.max(44, Math.min(parent.width - 6,
                                        softwareRowRiskContent.implicitWidth + 18))
                                    height: root.compactNav ? 20 : 22
                                    radius: 11
                                    anchors.verticalCenter: parent.verticalCenter
                                    // Known risks use the approved quiet jewel and text.
                                    // Unknown stays a distinct neutral badge, never a low-risk mark.
                                    color: unknownRisk ? (root.darkMode ? root.nightSurface : "#edf0f7") : "transparent"
                                    border.color: unknownRisk ? (root.darkMode ? root.nightInset : "#d9e0ed") : "transparent"
                                    Row {
                                        id: softwareRowRiskContent
                                        anchors.centerIn: parent
                                        spacing: 4
                                        Item {
                                            objectName: "softwareRowRiskMark_" + index
                                            width: 10
                                            height: 12
                                            anchors.verticalCenter: parent.verticalCenter
                                            Rectangle {
                                                anchors.centerIn: parent
                                                visible: !softwareRowRiskChip.unknownRisk
                                                width: 8; height: 8; radius: 1
                                                rotation: 45
                                                color: softwareRowRiskChip.riskTone
                                                opacity: 0.18
                                            }
                                            Rectangle {
                                                anchors.centerIn: parent
                                                width: 5; height: 5
                                                radius: softwareRowRiskChip.unknownRisk ? 2.5 : 0.7
                                                rotation: softwareRowRiskChip.unknownRisk ? 0 : 45
                                                color: softwareRowRiskChip.riskTone
                                            }
                                        }
                                        LiteralText {
                                            objectName: "softwareRowRiskLabel_" + index
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: softwareRowRiskCell.displayedRisk
                                            color: softwareRowRiskChip.unknownRisk ? "#63708e"
                                                : softwareRowRiskChip.highRisk ? "#c73550"
                                                : softwareRowRiskChip.cautionRisk ? "#a56b12" : "#14835d"
                                            font.pixelSize: root.compactNav ? 11 : 12
                                            font.bold: softwareRowRiskChip.unknownRisk
                                        }
                                    }
                                }
                            }
                            LiteralText {
                                id: lastCheckedLabel
                                objectName: "softwareRowLastChecked_" + index
                                width: root.tableColumnWidth(parent.width, root.inventoryWideColumnFactors[7], !root.compactNav && root.showLastCheckedColumn)
                                height: parent.height
                                verticalAlignment: Text.AlignVCenter
                                text: root.visualReferenceMode
                                    ? ["2 小时前", "1 小时前", "3 小时前", "1 天前", "4 小时前"][index] || "未检查"
                                    : updateCheckedAtUtc.length > 0
                                        ? root.lastCheckTimeLabel(updateCheckedAtUtc, root.displayClockMs)
                                    : status === "未检查"
                                        ? "未检查" : "时间未知"
                                color: root.mutedInk
                                font.pixelSize: root.compactNav ? 11 : 12
                                elide: Text.ElideRight
                                Accessible.name: text
                                Accessible.description: updateCheckedAtUtc.length > 0
                                    ? "候选检查记录时间（UTC）：" + updateCheckedAtUtc
                                        + "；时间不代表查询成功或来源元数据新鲜。"
                                    : "当前实例尚无可信的候选检查时间。"
                                readonly property alias evidenceToolTip: timeEvidenceTip
                                EvidenceToolTip {
                                    id: timeEvidenceTip
                                    visible: lastCheckedHover.hovered && !root.visualReferenceMode
                                    text: updateCheckedAtUtc.length > 0
                                        ? parent.Accessible.description
                                        : status === "未检查"
                                            ? "当前实例尚无候选检查记录。"
                                            : "本次检查没有可信的时间证据。"
                                }
                                HoverHandler { id: lastCheckedHover }
                            }
                            Row {
                                id: rowActions
                                objectName: "softwareRowActions_" + index
                                width: root.tableColumnWidth(parent.width, root.compactInventoryFirst ? 0.16 : root.compactNav ? 0.14 : root.inventoryWideColumnFactors[8], true)
                                height: parent.height
                                spacing: root.compactNav ? 6 : 12
                                Item {
                                    objectName: "softwareRowActionsSpacer_" + index
                                    visible: root.compactNav
                                    width: Math.max(0, (parent.width - rowAction.width
                                        - rowActionMore.width - parent.spacing * 3) / 2)
                                    height: 1
                                }
                                MotionButton {
                                    id: rowAction
                                    objectName: "softwareRowDetailsButton_" + index
                                    z: 2
                                    width: Math.max(36, Math.min(root.compactNav ? 66 : 80,
                                        parent.width - rowActionMore.width - parent.spacing))
                                    height: 30
                                    padding: 2
                                    anchors.verticalCenter: parent.verticalCenter
                                    readonly property bool rowHasCandidate:
                                        !root.visualReferenceMode && updateStatus === "candidate"
                                    text: root.visualReferenceMode
                                        ? (status === "最新" ? "打开" : "更新")
                                        : rowHasCandidate ? "更新"
                                        : updateStatus === "up_to_date" ? "打开" : "详情"
                                    font.pixelSize: root.compactNav ? 11 : 12
                                    enabled: !root.visualReferenceMode
                                    opacity: root.visualReferenceMode ? 1 : enabled ? 1 : 0.65
                                    Accessible.name: root.visualReferenceMode
                                        ? "合成示例中的禁用操作；不会执行更新"
                                        : rowHasCandidate
                                            ? "打开 " + displayName + " 的只读更新计划；不会执行更新或申请授权"
                                            : "选择 " + displayName + " 并查看已知详情"
                                    ToolTip.visible: hovered && !root.visualReferenceMode
                                    ToolTip.text: rowHasCandidate
                                        ? "查看只读更新计划，不执行软件更新"
                                        : "查看安装与来源详情"
                                    background: Rectangle {
                                        id: rowActionSurface
                                        objectName: "softwareRowActionSurface_" + index
                                        readonly property bool accented: rowAction.rowHasCandidate
                                            || (root.visualReferenceMode && status !== "最新")
                                        radius: 10
                                        function fillAt(baseColor) {
                                            if (!accented)
                                                return rowAction.down ? "#e7eaff"
                                                    : rowAction.hovered ? "#f6f7ff" : "#ffffff"
                                            return rowAction.down ? Qt.darker(baseColor, 1.10)
                                                : rowAction.hovered ? Qt.lighter(baseColor, 1.06) : baseColor
                                        }
                                        gradient: Gradient {
                                            orientation: Gradient.Horizontal
                                            GradientStop {
                                                position: 0
                                                color: rowActionSurface.fillAt("#4d4cfc")
                                                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                                            }
                                            GradientStop {
                                                position: 0.35
                                                color: rowActionSurface.fillAt("#4f4cfc")
                                                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                                            }
                                            GradientStop {
                                                position: 0.65
                                                color: rowActionSurface.fillAt("#6b5dfd")
                                                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                                            }
                                            GradientStop {
                                                position: 1
                                                color: rowActionSurface.fillAt("#9c78fd")
                                                Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 120 } }
                                            }
                                        }
                                        border.width: rowAction.activeFocus ? 2 : 1
                                        border.color: rowAction.activeFocus ? root.cyan
                                            : rowActionSurface.accented ? "#8a79ff"
                                            : rowAction.hovered ? "#6556ff" : "#8a85ff"
                                        Behavior on border.color {
                                            ColorAnimation { duration: root.reducedMotion ? 0 : 120 }
                                        }
                                    }
                                    contentItem: LiteralText {
                                        text: rowAction.text
                                        color: rowAction.rowHasCandidate
                                            || (root.visualReferenceMode && status !== "最新")
                                            ? (root.darkMode ? root.nightSurface : "#ffffff") : "#493cff"
                                        font.pixelSize: root.compactNav ? 12 : 13
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    onClicked: rowAction.rowHasCandidate
                                        ? openDetailTab(3) : openDetailTab(0)
                                }
                                MotionToolButton {
                                    id: rowActionMore
                                    objectName: "softwareRowMoreButton_" + index
                                    z: 2
                                    width: root.compactNav ? 28 : 38
                                    height: 30
                                    enabled: !root.visualReferenceMode
                                    readonly property bool helpTooltipVisible: ToolTip.visible
                                    property var actionMenuObject: rowActionMenu
                                    readonly property bool actionMenuVisible: rowActionMenu.visible
                                    text: "⋯"
                                    Accessible.name: "打开 " + displayName + " 的详情分区菜单"
                                    ToolTip.visible: hovered && !root.detailPanelFullPage
                                    ToolTip.text: "概览、安装实例、来源、更新计划和历史"
                                    background: Rectangle {
                                        radius: 9
                                        color: rowActionMore.down ? (root.darkMode ? root.nightInset : "#e5e9ff")
                                            : rowActionMore.hovered ? (root.darkMode ? root.nightSurface : "#f1f4ff") : (root.darkMode ? root.nightSurface : "#ffffff")
                                        border.color: rowActionMore.activeFocus ? root.indigo : (root.darkMode ? root.nightInset : "#d7ddf2")
                                        border.width: rowActionMore.activeFocus ? 2 : 1
                                    }
                                    contentItem: LiteralText {
                                        text: "⋯"
                                        color: root.indigo
                                        font.pixelSize: 19
                                        font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    onClicked: rowActionMenu.open()
                                    Menu {
                                        id: rowActionMenu
                                        objectName: "softwareRowMoreMenu_" + index
                                        x: rowActionMore.x + rowActionMore.width - width
                                        y: rowActionMore.y + rowActionMore.height
                                        MenuItem {
                                            objectName: "softwareRowOverviewMenuItem_" + index
                                            text: "概览"
                                            onTriggered: openDetailTab(0)
                                        }
                                        MenuItem {
                                            objectName: "softwareRowInstancesMenuItem_" + index
                                            text: "安装实例"
                                            onTriggered: openDetailTab(1)
                                        }
                                        MenuItem {
                                            objectName: "softwareRowSourcesMenuItem_" + index
                                            text: "来源与信任"
                                            onTriggered: openDetailTab(2)
                                        }
                                        MenuItem {
                                            objectName: "softwareRowPlanMenuItem_" + index
                                            text: "更新计划"
                                            onTriggered: openDetailTab(3)
                                        }
                                        MenuItem {
                                            objectName: "softwareRowHistoryMenuItem_" + index
                                            text: "历史与诊断"
                                            onTriggered: openDetailTab(4)
                                        }
                                    }
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            z: -1
                            onClicked: {
                                parent.activateRow()
                                parent.forceActiveFocus()
                            }
                        }
                        HoverHandler { onHoveredChanged: parent.rowHovered = hovered }
                    }
                }

                GridView {
                    id: softwareGrid
                    objectName: "softwareGrid"
                    visible: root.gridViewMode
                    anchors.fill: parent
                    clip: true
                    model: root.gridViewMode ? softwareModel : null
                    activeFocusOnTab: visible && count > 0
                    keyNavigationEnabled: true
                    Keys.onReturnPressed: if (currentIndex >= 0) root.openInventoryDetail(currentIndex)
                    Keys.onEnterPressed: if (currentIndex >= 0) root.openInventoryDetail(currentIndex)
                    Keys.onSpacePressed: if (currentIndex >= 0) root.openInventoryDetail(currentIndex)
                    reuseItems: true
                    cacheBuffer: Math.max(0, height * 2)
                    cellWidth: Math.max(210, Math.floor(width / 4))
                    // Keep one complete card row available in a short window.
                    cellHeight: Math.min(78, Math.max(58, height))
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                    function revealCurrentCard() {
                        if (visible && enabled && activeFocus && currentIndex >= 0)
                            positionViewAtIndex(currentIndex, GridView.Contain)
                    }
                    onCurrentIndexChanged: revealCurrentCard()
                    onActiveFocusChanged: revealCurrentCard()
                    onWidthChanged: Qt.callLater(revealCurrentCard)
                    onHeightChanged: Qt.callLater(revealCurrentCard)
                    delegate: Rectangle {
                        id: softwareGridRow
                        objectName: "softwareGridRow_" + index
                        required property int index
                        required property string displayName
                        required property string category
                        required property string currentVersion
                        required property string latestVersion
                        required property string source
                        required property string status
                        required property string updateStatus
                        required property string iconName
                        width: softwareGrid.cellWidth - 8
                        height: softwareGrid.cellHeight - 8
                        radius: 12
                        property bool rowHovered: false
                        readonly property bool keyboardCurrent: softwareGrid.activeFocus
                            && softwareGrid.currentIndex === index
                        Accessible.role: Accessible.Button
                        Accessible.name: displayName + "，当前版本 " + currentVersion
                        Accessible.onPressAction: root.openInventoryDetail(index)
                        scale: rowHovered && !root.reducedMotion ? 1.008 : 1.0
                        color: index === root.tableSelectionIndex ? (root.darkMode ? root.nightInset : "#e8edff") : rowHovered ? (root.darkMode ? root.nightSurface : "#ffffff") : (root.darkMode ? root.nightSurface : "#f9fbffff")
                        border.width: keyboardCurrent ? 2 : 1
                        border.color: keyboardCurrent ? root.indigo
                            : index === root.tableSelectionIndex ? "#b1c0fa" : (root.darkMode ? root.nightInset : "#e1e8f6")
                        Behavior on color { ColorAnimation { duration: root.reducedMotion ? 0 : 100 } }
                        Behavior on scale { NumberAnimation { duration: root.reducedMotion ? 0 : 120; easing.type: Easing.OutCubic } }
                        Row {
                            anchors.fill: parent
                            anchors.margins: softwareGrid.cellHeight < 70 ? 6 : 9
                            spacing: 8
                            Rectangle {
                                width: 3; height: 28; radius: 2
                                anchors.verticalCenter: parent.verticalCenter
                                color: root.indigo
                            }
                            Column {
                                width: parent.width - 21
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 2
                                LiteralText {
                                    objectName: "softwareGridRowName_" + index
                                    width: parent.width
                                    text: displayName
                                    property string fullNameTooltipText: displayName
                                    property bool fullNameTooltipVisible:
                                        softwareGridRow.rowHovered && truncated
                                    Accessible.name: displayName
                                    Accessible.description: truncated
                                        ? "名称已截断；可悬停查看完整名称。" : displayName
                                    color: root.ink
                                    font.pixelSize: 12
                                    font.bold: true
                                    elide: Text.ElideRight
                                    ToolTip.visible: fullNameTooltipVisible
                                    ToolTip.text: fullNameTooltipText
                                    ToolTip.delay: 450
                                }
                                LiteralText { width: parent.width; text: currentVersion + " · " + source; color: root.mutedInk; font.pixelSize: 10; elide: Text.ElideRight }
                                LiteralText {
                                    width: parent.width
                                    text: latestVersion && latestVersion !== status
                                          && (root.visualReferenceMode || updateStatus === "candidate")
                                        ? latestVersion + " · " + status
                                        : status || latestVersion
                                    color: status === "可更新" ? root.mint : "#a56b12"
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                softwareGrid.currentIndex = index
                                root.openInventoryDetail(index)
                            }
                        }
                        HoverHandler { onHoveredChanged: parent.rowHovered = hovered }
                    }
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
