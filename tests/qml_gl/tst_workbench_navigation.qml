import QtQuick
import QtQuick.Shapes
import QtTest
import "../../src/qtquick" as App

TestCase {
    name: "NavigationAntialiasing"
    when: windowShown
    property var mainWindow: null

    Component { id: factory; App.Main {} }
    Component {
        id: plateFactory
        Rectangle { width: 32; height: 32; color: "#ffffff"; z: -1 }
    }
    Component {
        id: darkPlateFactory
        Rectangle { width: 26; height: 26; color: "#000000"; z: -1 }
    }

    function named(name) {
        const item = findChild(mainWindow.contentItem, name) || findChild(mainWindow, name)
        verify(item !== null, name)
        return item
    }

    function cleanup() {
        if (mainWindow) {
            mainWindow.close()
            mainWindow.destroy()
            mainWindow = null
        }
    }

    function verifyCoverage(id, shape, foreground, background, inset, size) {
        const point = shape.mapToItem(mainWindow.contentItem, inset, inset)
        const end = shape.mapToItem(mainWindow.contentItem, inset + size, inset + size)
        const pixels = windowRenderProbe.twoColorCoverage(
            mainWindow, point.x, point.y, end.x - point.x, end.y - point.y,
            foreground, background)
        verify(pixels.ok)
        verify(pixels.foregroundPixels > 0 && pixels.backgroundPixels > 0,
               id + " must render against its calibrated opaque background")
        console.info("NAVIGATION_EDGE_COVERAGE", JSON.stringify({
            id: id, renderer: shape.rendererType, point: point, pixels: pixels
        }))
        verify(pixels.intermediatePixels > 0,
               id + " needs rendered edge coverage; antialiasing:true alone is insufficient")
    }

    function test_native_edge_coverage() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow = factory.createObject(null, {
            width: 1672, height: 941, reducedMotion: true
        })
        verify(mainWindow !== null)
        mainWindow.show()
        tryCompare(mainWindow.contentItem, "width", 1672)
        tryCompare(mainWindow.contentItem, "height", 941)
        verify(waitForPolish(mainWindow))
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        if (uiCaptureDirectory.length) {
            const normal = windowRenderProbe.capture(
                mainWindow, 0, 0, "navigation-native-aa.png")
            verify(normal.ok && normal.saved)
        }
        const pages = ["software-list", "agents", "updates", "sources",
                       "insights", "recovery", "settings"]
        for (const id of pages) {
            // Calibrate beneath the actual production Shape; do not substitute
            // a test copy of its geometry or change its rendering preference.
            const shape = named("navigationVector_" + id)
            verify(plateFactory.createObject(shape, {x: 0, y: 0}) !== null)
        }
        const bell = named("notificationBellVector")
        verify(darkPlateFactory.createObject(bell, {x: -1, y: -1}) !== null)
        verify(waitForPolish(mainWindow))
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        compare(mainWindow.contentItem.GraphicsInfo.api, GraphicsInfo.OpenGL)
        const shot = windowRenderProbe.capture(mainWindow, 0, 0,
            uiCaptureDirectory.length ? "navigation-edge-coverage.png" : "")
        verify(shot.ok)
        if (uiCaptureDirectory.length)
            verify(shot.saved)
        for (const id of pages)
            verifyCoverage(id, named("navigationVector_" + id),
                           named("navGlyph_" + id).stroke, "#ffffff", 2, 28)
        verifyCoverage("notification-bell", bell, "#ffffff", "#000000", 1, 22)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }
}
