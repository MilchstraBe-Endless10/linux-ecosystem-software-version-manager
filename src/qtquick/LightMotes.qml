pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Particles

Item {
    id: root
    objectName: "lightMotes"
    property bool running: false
    property int density: 9
    property bool softwareRendererMode: false
    readonly property int boundedDensity: Math.max(0, Math.min(density, 12))
    readonly property bool particleMotionEnabled: running && boundedDensity > 0
        && !softwareRendererMode
    readonly property bool softwareFallbackActive: running && boundedDensity > 0
        && softwareRendererMode
    property real softwareFallbackPhase: 0
    visible: running && boundedDensity > 0

    Timer {
        objectName: "softwarePetalFallbackTimer"
        interval: 80
        repeat: true
        running: root.softwareFallbackActive
        onTriggered: root.softwareFallbackPhase = (root.softwareFallbackPhase + 0.0125) % 1
    }

    ParticleSystem {
        id: petalSystem
        objectName: "petalParticleSystem"
        anchors.fill: parent
        running: root.particleMotionEnabled
    }

    Emitter {
        id: petalEmitter
        objectName: "petalEmitter"
        system: petalSystem
        group: "petals"
        x: 0
        y: root.height + 24
        width: root.width
        height: 1
        emitRate: root.particleMotionEnabled ? 0.85 : 0
        maximumEmitted: root.boundedDensity
        lifeSpan: 15000
        size: 19
        sizeVariation: 10
        velocity: AngleDirection {
            angle: 270
            angleVariation: 18
            magnitude: 58
            magnitudeVariation: 20
        }
        acceleration: AngleDirection {
            angle: 0
            angleVariation: 12
            magnitude: 7
        }
    }

    Wander {
        system: petalSystem
        groups: ["petals"]
        xVariance: 28
        yVariance: 9
        pace: 38
        affectedParameter: Wander.Position
    }

    ImageParticle {
        objectName: "petalImageParticle"
        system: petalSystem
        groups: ["petals"]
        source: Qt.resolvedUrl("assets/petal-v4-clean-272.png")
        alpha: root.particleMotionEnabled
            ? Math.min(0.85, 0.12 + root.boundedDensity * 0.08) : 0
        alphaVariation: 0.14
        rotation: 0
        rotationVariation: 140
        rotationVelocity: 22
        rotationVelocityVariation: 42
        entryEffect: ImageParticle.Fade
    }

    Repeater {
        model: 3
        delegate: Image {
            required property int index
            objectName: "softwarePetalFallback_" + index
            readonly property real staggeredPhase:
                (root.softwareFallbackPhase + index / 3) % 1
            visible: root.softwareFallbackActive
            width: 18
            height: 18
            x: root.width * (0.12 + index * 0.32)
                + Math.sin(staggeredPhase * Math.PI * 2) * root.width * 0.035
            y: root.height * (1 - staggeredPhase)
            rotation: -32 + staggeredPhase * 72
            opacity: 0.66
            source: Qt.resolvedUrl("assets/petal-v4-clean-272.png")
            fillMode: Image.PreserveAspectFit
            smooth: true
        }
    }
}
