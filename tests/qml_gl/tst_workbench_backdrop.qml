import QtQuick
import QtTest
import "../../src/qtquick" as App

TestCase {
    name: "WorkbenchBackdropRhi"
    when: windowShown
    property var windowRef: null
    Component {
        id: mainComponent
        // Exercise the production shader on a private OpenGL display, even
        // when that display uses Mesa software GL. This is not a GPU benchmark.
        App.Main { property bool appBackdropBlurEnabled: false }
    }
    Component {
        id: calibrationComponent
        Image {
            width: 1672
            height: 941
            visible: false
            source: Qt.resolvedUrl("backdrop_calibration.svg")
        }
    }
    function named(item, name) {
        if (item.objectName === name)
            return item
        for (const child of item.children || []) {
            const found = named(child, name)
            if (found)
                return found
        }
        return null
    }
    function cleanup() {
        if (windowRef) {
            windowRef.close()
            windowRef.destroy()
            windowRef = null
        }
    }
    function renderFrame() {
        windowRef.update()
        verify(waitForRendering(windowRef.contentItem))
        windowRef.update()
        verify(waitForRendering(windowRef.contentItem))
        return grabImage(windowRef.contentItem)
    }
    function sceneEdgeEnergy(image) {
        let energy = 0
        for (let x = 1170; x < 1618; x += 2) {
            const a = image.pixel(x, 180)
            const b = image.pixel(x + 2, 180)
            energy += Math.abs(a.r - b.r) + Math.abs(a.g - b.g) + Math.abs(a.b - b.b)
        }
        return energy
    }
    function test_production_blur_outputs_texture_and_preserves_round_mask() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        softwareModel.setVisualReferenceForTest(true)
        windowRef = mainComponent.createObject(null, {
            width: 1672, height: 941, reducedMotion: true
        })
        verify(windowRef !== null)
        windowRef.show()
        tryCompare(windowRef.contentItem, "width", 1672)
        // The production host enables effects from sceneGraphInitialized,
        // after the window has acquired its real graphics backend.
        windowRef.update()
        verify(waitForRendering(windowRef.contentItem))
        windowRef.appBackdropBlurEnabled = true
        tryCompare(windowRef, "backdropBlurEnabled", true)
        compare(windowRef.contentItem.GraphicsInfo.api, GraphicsInfo.OpenGL,
                "the regression must execute the real RHI shader path")
        for (const name of ["workbenchSceneArt", "workbenchHeroine",
                            "workbenchHeroineTrain", "workbenchCat"])
            tryCompare(named(windowRef.contentItem, name), "status", Image.Ready)
        const panel = named(windowRef.contentItem, "detailPanel")
        const surface = named(panel, "detailPanelBackdropBlur")
        const initialFrame = renderFrame()
        if (uiCaptureDirectory.length > 0)
            initialFrame.save(uiCaptureDirectory + "/rhi-glass-scene.png")
        named(panel, "softwareTableContentColumn").visible = false
        named(panel, "detailPanelGlassTint").visible = false
        const blurredEnergy = sceneEdgeEnergy(renderFrame())
        surface.visible = false
        const sharpEnergy = sceneEdgeEnergy(renderFrame())
        surface.visible = true
        console.info("RHI_SCENE_BLUR_ENERGY", blurredEnergy, sharpEnergy)
        verify(sharpEnergy > 0.1, "the scene probe must contain real spatial detail")
        verify(blurredEnergy < sharpEnergy * 0.65,
               "initial real scene output must be blurred before calibration replaces its source")
        const pattern = calibrationComponent.createObject(windowRef.contentItem)
        tryCompare(pattern, "status", Image.Ready)
        surface.backdropSource = pattern
        // Render the complete window: effects sample other items and a local
        // effect-only grab does not reliably reproduce that render pass.
        windowRef.update()
        verify(waitForRendering(windowRef.contentItem))
        windowRef.update()
        verify(waitForRendering(windowRef.contentItem))
        const image = grabImage(windowRef.contentItem)
        compare(image.width, 1672)
        compare(image.height, 941)
        const origin = surface.mapToItem(windowRef.contentItem, 0, 0)
        const center = image.pixel(Math.round(origin.x + surface.width / 2),
                                   Math.round(origin.y + surface.height / 2))
        const corner = image.pixel(Math.round(origin.x + 3), Math.round(origin.y + 3))
        const edge = image.pixel(1405, 351)
        console.info("RHI_GLASS_CALIBRATION", JSON.stringify({
            center: center.toString(), corner: corner.toString(), edge: edge.toString()
        }))
        if (uiCaptureDirectory.length > 0)
            image.save(uiCaptureDirectory + "/rhi-glass-calibration.png")
        verify(center.g < 0.02 && center.r + center.b > 0.90,
               "the production blur must actually cover the sharp scene with the calibration texture")
        verify(corner.g > 0.50,
               "the rounded mask must leave the corner's original scene visible")
        verify(edge.r > 0.08 && edge.b > 0.08 && edge.g < 0.02,
               "the shader must smooth a checker boundary beyond bilinear sampling")

        const sidebar = named(windowRef.contentItem, "sidebar")
        const sidebarSurface = named(sidebar, "sidebarBackdropBlur")
        for (const child of sidebar.children)
            if (child !== sidebarSurface)
                child.visible = false
        sidebarSurface.backdropSource = pattern
        const sidebarImage = renderFrame()
        const upper = sidebarImage.pixel(120, 200)
        const lower = sidebarImage.pixel(120, 900)
        console.info("RHI_SIDEBAR_CALIBRATION", upper.toString(), lower.toString())
        if (uiCaptureDirectory.length > 0)
            sidebarImage.save(uiCaptureDirectory + "/rhi-sidebar-calibration.png")
        verify(upper.g < 0.02, "the upper sidebar must render its blurred texture")
        verify(lower.g > 0.20,
               "the sidebar mask must fade back to the scene below its approved fade boundary")

        surface.visible = false
        pattern.source = Qt.resolvedUrl("backdrop_uniform.svg")
        tryCompare(pattern, "status", Image.Ready)
        surface.visible = true
        const refreshed = renderFrame()
        const refreshedCenter = refreshed.pixel(Math.round(origin.x + surface.width / 2),
                                                Math.round(origin.y + surface.height / 2))
        verify(refreshedCenter.g > 0.98 && refreshedCenter.r + refreshedCenter.b < 0.02,
               "reopening must refresh the cached source, not retain the old checker texture")
        // An automatically opened wide pane intentionally collapses in compact
        // mode. Preserve the pane through the actual user-selection entry point.
        windowRef.setSelected(windowRef.selectedIndex, true, true)
        windowRef.width = 1280
        tryCompare(windowRef.contentItem, "width", 1280)
        tryCompare(windowRef, "detailPanelOpen", true)
        const resized = renderFrame()
        const resizedOrigin = surface.mapToItem(windowRef.contentItem, 0, 0)
        const resizedCenter = resized.pixel(Math.round(resizedOrigin.x + surface.width / 2),
                                            Math.round(resizedOrigin.y + surface.height / 2))
        verify(resizedCenter.g > 0.98 && resizedCenter.r + resizedCenter.b < 0.02,
               "responsive panel geometry must not clear or misregister the cached blur")
        const roundedFill = resized.pixel(Math.round(resizedOrigin.x + surface.cornerRadius / 2),
                                          Math.round(resizedOrigin.y + surface.cornerRadius / 2))
        verify(roundedFill.g > 0.98 && roundedFill.r + roundedFill.b < 0.02,
               "resizing must rebuild the rounded mask instead of stretching the old corner radius")
        const dialog = findChild(windowRef, "workbenchLayoutsDialog")
        verify(dialog !== null)
        dialog.open()
        tryCompare(dialog, "opacity", 1)
        tryCompare(dialog.background.layer, "enabled", true)
        renderFrame()
        const dialogPoint = dialog.background.mapToItem(windowRef.contentItem, 8, dialog.background.height / 2)
        const dialogProbe = windowRenderProbe.capture(windowRef, dialogPoint.x, dialogPoint.y,
                                                       "rhi-layout-dialog.png")
        verify(dialogProbe.ok)
        console.info("RHI_LAYOUT_DIALOG", JSON.stringify(dialogProbe))
        verify(Math.abs(dialogProbe.red - 248 / 255) < 0.01
               && Math.abs(dialogProbe.green - 249 / 255) < 0.01
               && Math.abs(dialogProbe.blue - 1) < 0.01,
               "the RHI path must retain its opaque Material dialog and shadow layer")
        dialog.close()
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }
}
