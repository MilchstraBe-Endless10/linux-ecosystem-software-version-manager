import QtQuick
import QtQuick.Window

Item {
    id: root
    objectName: "magicCore"
    property bool running: false
    property bool compact: false
    property bool showPrism: true
    // Reusable defaults remain unchanged; the wide workbench can register
    // its identity marker independently from the larger crystal silhouette.
    property point badgeAnchor: Qt.point(0.67, 0.67)
    property real badgeSizeRatio: 0.20
    property real badgeTextRatio: 0.11
    property bool badgeGlassEnabled: false
    property url glowArtworkSource: Qt.resolvedUrl("assets/magic-cube-v3-reference-glow.png")
    property real phase: 0
    property bool softwareRendererOverride: false
    readonly property bool softwareRenderer: softwareRendererOverride
        || GraphicsInfo.api === GraphicsInfo.Software
    readonly property int phaseIntervalMs: softwareRenderer ? 32 : 33
    readonly property real floatAmplitude: compact ? 1 : 2
    readonly property real breatheAmplitude: compact ? 0.018 : 0.03
    readonly property real orbitShadowBlur: softwareRendererOverride
        ? Math.max(1, width * 0.01)
        : softwareRenderer
        ? Math.max(2, width * 0.018) : Math.max(5, width * 0.04)
    readonly property real floatOffset: running
        ? -floatAmplitude + floatAmplitude * Math.cos(phase * 3.75) : 0
    readonly property real breatheScale: running
        ? 1 + Math.sin(phase * 4) * breatheAmplitude : 1
    onRunningChanged: if (!running) phase = 0
    implicitWidth: 210
    implicitHeight: 210

    // Qt Quick Context2D.ellipse takes a bounding rectangle, unlike the
    // browser Canvas API. Trace a centered open arc with cubic segments so
    // its phase and angular endpoints are real, without scaling the stroke.
    function traceOrbitArc(context, rx, ry, start, end) {
        const count = Math.max(1, Math.ceil(Math.abs(end - start) / (Math.PI / 2)))
        const step = (end - start) / count
        context.moveTo(rx * Math.cos(start), ry * Math.sin(start))
        for (let index = 0; index < count; ++index) {
            const a = start + step * index
            const b = a + step
            const tangent = 4 / 3 * Math.tan(step / 4)
            context.bezierCurveTo(
                rx * (Math.cos(a) - tangent * Math.sin(a)),
                ry * (Math.sin(a) + tangent * Math.cos(a)),
                rx * (Math.cos(b) + tangent * Math.sin(b)),
                ry * (Math.sin(b) - tangent * Math.cos(b)),
                rx * Math.cos(b), ry * Math.sin(b))
        }
    }

    Timer {
        interval: root.phaseIntervalMs
        repeat: true
        running: root.running
        onTriggered: root.phase = (root.phase + Math.PI * 2 * interval / 24000) % (Math.PI * 2)
    }

    Item {
        id: coreVisualAssembly
        objectName: "magicCoreVisualAssembly"
        anchors.fill: parent
        scale: root.breatheScale
        transform: Translate { y: root.floatOffset }

    Canvas {
        id: softwareOrbitBack
        objectName: "magicCoreCanvasOrbitBack"
        z: 0
        anchors.fill: parent
        visible: root.showPrism
        antialiasing: true
        renderTarget: Canvas.Image
        canvasSize: Qt.size(Math.max(64, Math.round(width * 0.75)),
                            Math.max(64, Math.round(height * 0.75)))

        function strokeOrbit(context, rx, ry, tilt, start, end, offset, strength, roseBias) {
            context.save()
            context.translate(width * 0.5, height * 0.5)
            context.rotate(tilt)
            const gradient = context.createLinearGradient(-rx, -ry, rx, ry)
            gradient.addColorStop(0.0, "#57eaff")
            gradient.addColorStop(0.47, "#bfabff")
            gradient.addColorStop(0.78, roseBias ? "#ff89d6" : "#b9f9ff")
            gradient.addColorStop(1.0, "#64eaff")
            context.beginPath()
            root.traceOrbitArc(context, rx, ry, start + offset, end + offset)
            context.lineCap = "round"
            context.strokeStyle = gradient
            context.globalAlpha = strength * 0.15
            context.lineWidth = Math.max(4.0, width * 0.035)
            context.stroke()
            context.globalAlpha = strength
            context.lineWidth = Math.max(1.0, width * 0.008)
            context.stroke()
            context.restore()
        }

        onPaint: {
            const context = getContext("2d")
            context.clearRect(0, 0, width, height)
            const scale = Math.min(width, height)
            // Rear halves are occulted by the crystal. Leave a fine orbit
            // visible at rest as well as in reduced-motion mode.
            strokeOrbit(context, scale * 0.475, scale * 0.235, -0.42,
                        Math.PI, 2 * Math.PI, 0, 0.82, true)
            strokeOrbit(context, scale * 0.455, scale * 0.145, 0.66,
                        Math.PI, 2 * Math.PI, 0, 0.68, false)
            strokeOrbit(context, scale * 0.392, scale * 0.338, -1.04,
                        0, 2 * Math.PI, 0, 0.52, false)
        }
    }

    Image {
        objectName: "magicCoreReferenceGlowOverlay"
        z: 2
        anchors.fill: parent
        visible: root.showPrism
        source: root.glowArtworkSource
        // Decode with two texture samples per physical display pixel. The
        // full-size matte has fine alpha speckle that aliases when the software
        // renderer compresses all 1254 pixels into a small workbench core.
        readonly property int decodedSide: Math.max(256, Math.min(1254,
            Math.ceil(width * Screen.devicePixelRatio * 2)))
        sourceSize: Qt.size(decodedSide, decodedSide)
        fillMode: Image.PreserveAspectFit
        opacity: 0.92
        // Keep the reference-derived glyph and crystal highlights in
        // front of the generated volume so the terminal mark stays crisp.
        mipmap: true
        asynchronous: true
    }

    Image {
        objectName: "magicCoreArtwork"
        z: 1
        anchors.centerIn: parent
        // An odd texture width otherwise rounds its center by half a pixel;
        // breathing magnifies that error relative to the full-size overlay.
        anchors.alignWhenCentered: false
        width: parent.width * 0.9
        height: parent.height * 0.9
        visible: root.showPrism
        source: Qt.resolvedUrl("assets/magic-cube-v3-blender-core-v4.png")
        sourceSize: Qt.size(Math.max(128, Math.ceil(width * Screen.devicePixelRatio * 1.5)),
                            Math.max(128, Math.ceil(height * Screen.devicePixelRatio * 1.5)))
        fillMode: Image.PreserveAspectFit
        // Give the rendered glass body enough weight to shape the crystal;
        // the approved reference overlay above it keeps the terminal glyph
        // and high-frequency glow details crisp.
        opacity: 0.46
        mipmap: true
    }

    // Keep the four blurred arcs in a retained layer. Only the two moving
    // highlights and the spark need new pixels on a phase tick.
    Canvas {
        id: fixedFrontTracks
        objectName: "magicCoreFixedFrontTracks"
        z: 3
        anchors.fill: parent
        visible: root.showPrism
        antialiasing: true
        renderTarget: Canvas.Image

        onPaint: {
            const context = getContext("2d")
            context.clearRect(0, 0, width, height)
            const scale = Math.min(width, height)
            softwareOrbitFront.strokeOrbit(context, scale * 0.475, scale * 0.235, -0.42, 0, 0.82, 0, 0.86, true)
            softwareOrbitFront.strokeOrbit(context, scale * 0.475, scale * 0.235, -0.42, 1.49, Math.PI, 0, 0.81, true)
            softwareOrbitFront.strokeOrbit(context, scale * 0.455, scale * 0.145, 0.66, 0, 0.92, 0, 0.80, false)
            softwareOrbitFront.strokeOrbit(context, scale * 0.455, scale * 0.145, 0.66, 2.34, Math.PI, 0, 0.70, false)
        }
    }

    Canvas {
        id: softwareOrbitFront
        objectName: "magicCoreCanvasOrbitFront"
        z: 3
        anchors.fill: parent
        visible: root.showPrism
        antialiasing: true
        renderTarget: Canvas.Image
        canvasSize: Qt.size(Math.max(64, Math.round(width * 0.75)),
                            Math.max(64, Math.round(height * 0.75)))

        function strokeOrbit(context, rx, ry, tilt, start, end, offset, strength, roseBias, moving = false) {
            context.save()
            context.translate(width * 0.5, height * 0.5)
            context.rotate(tilt)
            const gradient = context.createLinearGradient(-rx, -ry, rx, ry)
            gradient.addColorStop(0.0, "#67f2ff")
            gradient.addColorStop(0.48, "#e1d7ff")
            gradient.addColorStop(0.82, roseBias ? "#ff91dc" : "#9af7ff")
            gradient.addColorStop(1.0, "#66eaff")
            context.beginPath()
            root.traceOrbitArc(context, rx, ry, start + offset, end + offset)
            context.lineCap = "round"
            context.strokeStyle = gradient
            context.shadowColor = "rgba(82, 220, 255, 0.72)"
            context.shadowBlur = moving ? 0 : root.orbitShadowBlur
            context.globalAlpha = strength * 0.30
            context.lineWidth = Math.max(4.0, width * 0.03)
            context.stroke()
            context.globalAlpha = strength
            context.lineWidth = Math.max(1.0, width * 0.007)
            context.stroke()
            context.shadowBlur = 0
            context.restore()
        }

        onPaint: {
            const context = getContext("2d")
            context.clearRect(0, 0, width, height)
            const scale = Math.min(width, height)
            strokeOrbit(context, scale * 0.475, scale * 0.235, -0.42,
                        -0.22, 0.22, root.phase * 0.72,
                        root.running ? 0.34 : 0.0, false, true)
            strokeOrbit(context, scale * 0.455, scale * 0.145, 0.66,
                        -0.18, 0.18, -root.phase * 0.21,
                        root.running ? 0.24 : 0.0, true, true)

            if (root.running) {
                const angle = root.phase * 0.72 + 0.34
                const orbitX = scale * 0.475 * Math.cos(angle)
                const orbitY = scale * 0.235 * Math.sin(angle)
                const tilt = -0.42
                const x = width * 0.5 + orbitX * Math.cos(tilt) - orbitY * Math.sin(tilt)
                const y = height * 0.5 + orbitX * Math.sin(tilt) + orbitY * Math.cos(tilt)
                const radius = Math.max(5, scale * 0.055)
                const spark = context.createRadialGradient(x, y, 0, x, y, radius)
                spark.addColorStop(0.0, "#f4ffff")
                spark.addColorStop(0.22, "#c9fbff")
                spark.addColorStop(0.55, "rgba(130, 234, 255, 0.55)")
                spark.addColorStop(1.0, "rgba(130, 234, 255, 0)")
                context.fillStyle = spark
                context.beginPath()
                context.arc(x, y, radius, 0, Math.PI * 2)
                context.fill()
            }
        }
    }

    Item {
        id: coreIdentityBadge
        objectName: "magicCoreIdentityBadge"
        visible: root.showPrism
        z: 4
        x: root.width * root.badgeAnchor.x
        y: root.height * root.badgeAnchor.y
        width: root.width * root.badgeSizeRatio
        height: width
        Accessible.ignored: true

        Canvas {
            x: -8; y: -8
            width: coreIdentityBadge.width + 16
            height: width
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                const glow = ctx.createRadialGradient(width / 2, height / 2, 0,
                                                      width / 2, height / 2, width / 2)
                glow.addColorStop(0, "rgba(142,106,255,0.60)")
                glow.addColorStop(0.60, "rgba(180,154,255,0.40)")
                glow.addColorStop(1, "rgba(212,196,255,0)")
                ctx.fillStyle = glow
                ctx.fillRect(0, 0, width, height)
            }
        }
        Rectangle {
            id: badgeSurface
            objectName: "magicCoreBadgeSurface"
            anchors.fill: parent
            radius: width / 2
            border.width: root.badgeGlassEnabled ? 1 : Math.max(1, root.width * 0.007)
            border.color: root.badgeGlassEnabled ? "#bac9ff" : "#f2eaff"
            gradient: Gradient {
                GradientStop { position: 0; color: root.badgeGlassEnabled ? "#a493f2" : "#b99aff" }
                GradientStop { position: 0.48; color: root.badgeGlassEnabled ? "#8266e8" : "#9775fa" }
                GradientStop { position: 1; color: root.badgeGlassEnabled ? "#5945d4" : "#8555ed" }
            }
            Canvas {
                objectName: "magicCoreBadgeGlassHighlights"
                anchors.fill: parent
                visible: root.badgeGlassEnabled
                antialiasing: true
                renderTarget: Canvas.Image
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onVisibleChanged: if (visible) requestPaint()
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    ctx.save()
                    ctx.beginPath()
                    ctx.arc(width / 2, height / 2, Math.max(0, width / 2 - 1), 0, Math.PI * 2)
                    ctx.clip()
                    const sheen = ctx.createLinearGradient(0, 0, width, height)
                    sheen.addColorStop(0, "rgba(235,247,255,0.32)")
                    sheen.addColorStop(0.5, "rgba(220,224,255,0.08)")
                    sheen.addColorStop(1, "rgba(173,185,255,0)")
                    ctx.fillStyle = sheen
                    ctx.beginPath()
                    ctx.moveTo(-width * 0.1, height * 0.68)
                    ctx.lineTo(width * 1.1, height * 0.15)
                    ctx.lineTo(width * 1.1, height * 0.31)
                    ctx.lineTo(-width * 0.1, height * 0.87)
                    ctx.closePath()
                    ctx.fill()
                    ctx.beginPath()
                    ctx.arc(width / 2, height / 2, Math.max(0, width / 2 - 1.5), -Math.PI * 0.95, -Math.PI * 0.18)
                    ctx.strokeStyle = "rgba(233,248,255,0.65)"
                    ctx.lineWidth = 0.8
                    ctx.stroke()
                    ctx.restore()
                }
            }
            Text {
                objectName: "magicCoreIdentityText"
                anchors.centerIn: parent
                text: "AI"
                color: "#ffffff"
                font.pixelSize: Math.max(9, root.width * root.badgeTextRatio)
                font.weight: Font.DemiBold
            }
        }
    }

    } // coreVisualAssembly

    Connections {
        target: root
        function onPhaseChanged() {
            // Both sets of fixed tracks keep their textures between ticks.
            softwareOrbitFront.requestPaint()
        }
    }
}
