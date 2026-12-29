import QtQuick
import QtTest
import "../../src/qtquick" as Product

Item {
    id: testRoot
    width: 240
    height: 240

    Component {
        id: coreComponent
        Product.MagicCore { width: 200; height: 200; running: false }
    }

    TestCase {
        name: "MagicCoreOrbits"
        when: windowShown

        function findCanvas(item, name) {
            if (item.objectName === name)
                return item
            for (let i = 0; i < item.children.length; ++i) {
                const match = findCanvas(item.children[i], name)
                if (match)
                    return match
            }
            return null
        }

        function alphaAt(canvas, x, y) {
            return canvas.getContext("2d").getImageData(x, y, 1, 1).data[3]
        }

        function test_actual_arc_pixels_data() {
            return [
                { tag: "back-first-quadrant", front: false, offset: 0 },
                { tag: "front-first-quadrant", front: true, offset: 0 },
                { tag: "back-opposite-phase", front: false, offset: Math.PI },
                { tag: "front-opposite-phase", front: true, offset: Math.PI }
            ]
        }

        function test_actual_arc_pixels(data) {
            const core = createTemporaryObject(coreComponent, testRoot)
            verify(core !== null)
            const canvas = findCanvas(core, data.front
                ? "magicCoreCanvasOrbitFront" : "magicCoreCanvasOrbitBack")
            verify(canvas !== null)
            tryCompare(canvas, "available", true)
            let paintCount = 0
            const paintProbe = function() {
                const ctx = canvas.getContext("2d")
                ctx.clearRect(0, 0, canvas.width, canvas.height)
                canvas.strokeOrbit(ctx, 70, 35, 0, 0, Math.PI / 2,
                                   data.offset, 1, false)
                ++paintCount
            }
            canvas.paint.connect(paintProbe)
            canvas.requestPaint()
            tryVerify(() => paintCount > 0)
            // Inspect the actual production Canvas, not a second path generator.
            const direction = data.offset === 0 ? 1 : -1
            verify(alphaAt(canvas, 100 + direction * 70, 100) > 100,
                   "the arc must start at its centered ellipse radius")
            verify(alphaAt(canvas, 100 + direction * 49, 100 + direction * 25) > 50,
                   "the quarter arc must pass through the expected ellipse quadrant")
            verify(alphaAt(canvas, 100, 100 + direction * 35) > 100,
                   "the arc must end at its vertical radius")
            compare(alphaAt(canvas, 100 - direction * 70, 100), 0,
                    "the opposite half must remain empty instead of becoming a closed ellipse")
            compare(alphaAt(canvas, 100, 100 - direction * 35), 0)
            compare(alphaAt(canvas, 100, 100), 0)
            if (uiCaptureDirectory.length > 0) {
                const image = grabImage(canvas)
                compare(image.width, 200)
                image.save(uiCaptureDirectory + "/orbit-" + data.tag + ".png")
            }
            canvas.paint.disconnect(paintProbe)
        }
    }
}
