import QtQuick
import QtQuick.Controls
import QtTest
import "../../src/qtquick" as App

TestCase {
    id: testCase
    name: "MainWindowInteractions"
    when: windowShown

    property var mainWindow: null
    property int mainWindowsDestroyed: 0
    property int uvButtonClickedCount: 0
    property var observedUvButton: null
    property int miseButtonClickedCount: 0
    property var observedMiseButton: null
    property int sortButtonClickedCount: 0
    property var observedSortButton: null

    Connections {
        target: testCase.observedUvButton
        function onClicked() { ++testCase.uvButtonClickedCount }
    }

    Connections {
        target: testCase.observedMiseButton
        function onClicked() { ++testCase.miseButtonClickedCount }
    }

    Connections {
        target: testCase.observedSortButton
        function onClicked() { ++testCase.sortButtonClickedCount }
    }

    Component {
        id: mainWindowComponent
        App.Main {
            // Wayland compositors may allocate less than the app's size hint.
            minimumWidth: 640
            minimumHeight: 480
            Component.onDestruction: ++testCase.mainWindowsDestroyed
        }
    }

    function init() {
        uvButtonClickedCount = 0
        observedUvButton = null
        miseButtonClickedCount = 0
        observedMiseButton = null
        sortButtonClickedCount = 0
        observedSortButton = null
        softwareModel.clearMiseFixturesForTest()
        softwareModel.clearUvFixturesForTest()
        softwareModel.clearBatchUpdateSelectionForTest()
        softwareModel.setRowUpdateEvidenceForTest(0, "未检查", "unknown", "未检查")
        softwareModel.setInstanceCountForTest(3)
        softwareModel.setScanRunningForTest(false)
        softwareModel.resetAgentCliForTest()
        softwareModel.setLocalScanDiagnosticLinesForTest([])
        softwareModel.resetPacmanForTest()
        npmAuthorizationStore.setAuthorizedForTest(false)
        softwareModel.setVisualReferenceForTest(false)
        softwareModel.resetUpdateCheckPolicyItemsReadCountForTest()
        mainWindow = mainWindowComponent.createObject(null)
        verify(mainWindow !== null, "formal Main.qml should load with fixture context")
        mainWindow.show()
        tryCompare(mainWindow, "visible", true)
        // Each ordinary test starts from its documented default UI fixture.
        // Persistence tests below recreate a window without this reset.
        mainWindow.restoreDefaultOrbitLayout()
        wait(50)
    }

    function cleanup() {
        observedUvButton = null
        softwareModel.restoreDefaultHomepageFixtureForE2e()
        if (mainWindow) {
            mainWindow.close()
            mainWindow.destroy()
            mainWindow = null
        }
    }

    function findVisualItem(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const contentItem = item.contentItem || null
        if (contentItem && contentItem !== item) {
            const contentResult = findVisualItem(contentItem, name)
            if (contentResult)
                return contentResult
        }
        const children = item.children || []
        for (let i = 0; i < children.length; ++i) {
            const result = findVisualItem(children[i], name)
            if (result)
                return result
        }
        return null
    }

    function named(name) {
        let item = findVisualItem(mainWindow.contentItem, name)
        if (!item)
            item = findChild(mainWindow, name)
        verify(item !== null, "missing UI object: " + name)
        return item
    }

    property int capturedWindowCount: 0

    function captureMainWindow(filename) {
        verify(filename.indexOf("/") < 0)
        verify(waitForPolish(mainWindow))
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const uniqueName = "capture-" + (++capturedWindowCount) + "-" + filename
        const result = windowRenderProbe.capture(mainWindow, 0, 0, uniqueName)
        verify(result.ok && result.saved)
        compare(result.logicalWidth, mainWindow.contentItem.width)
        compare(result.logicalHeight, mainWindow.contentItem.height)
        console.info("ALLOCATED_WINDOW_CAPTURE", JSON.stringify({
            file: uniqueName, logical: [result.logicalWidth, result.logicalHeight],
            physical: [result.physicalWidth, result.physicalHeight]
        }))
    }

    function waitForWorkbenchArtwork() {
        for(const name of ["workbenchSceneArt","workbenchHeroine","workbenchHeroineTrain","workbenchCat"])
            tryCompare(named(name),"status",Image.Ready)
        const images=[]
        function collect(item) {
            if(item.source !== undefined && String(item.source).length>0 && typeof item.status === "number")
                images.push(item)
            for(const child of item.children || []) collect(child)
        }
        collect(named("orbitalStage"))
        verify(images.length>0)
        for(const image of images) tryCompare(image,"status",Image.Ready)
    }

    function canvasBitmapSize(canvas) {
        const encoded=canvas.toDataURL("image/png").split(",")[1]
        const alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
        const bytes=[]
        // Qt.atob decodes text and can replace non-UTF-8 PNG bytes. Decode
        // only the binary header explicitly; never sample an unverified extent.
        for(let offset=0;offset<32;offset+=4) {
            let value=0
            for(let i=0;i<4;++i) {
                const digit=alphabet.indexOf(encoded[offset+i])
                verify(digit>=0)
                value=value*64+digit
            }
            bytes.push((value>>>16)&255,(value>>>8)&255,value&255)
        }
        compare(bytes[0],137); compare(bytes[1],80); compare(bytes[2],78); compare(bytes[3],71)
        function uint32(offset) {
            return bytes[offset]*16777216 + bytes[offset+1]*65536
                + bytes[offset+2]*256 + bytes[offset+3]
        }
        const result={width:uint32(16),height:uint32(20)}
        const dpr=pointerInputDriver.geometryFor(canvas).devicePixelRatio
        compare(result.width,Math.round(canvas.width*dpr))
        compare(result.height,Math.round(canvas.height*dpr))
        return result
    }

    function resizeMainWindowToActual(width, height) {
        mainWindow.width = width
        mainWindow.height = height
        tryCompare(mainWindow.contentItem, "width", width)
        tryCompare(mainWindow.contentItem, "height", height)
        verify(waitForPolish(mainWindow))
    }

    function openWorkbenchActions() {
        mouseClick(named("workbenchMoreActionsButton"))
        tryCompare(named("workbenchHeaderMenu"), "visible", true)
    }

    function openWorkbenchLayouts() {
        openWorkbenchActions()
        mouseClick(named("workbenchLayoutsButton"))
        tryCompare(named("workbenchLayoutsDialog"), "visible", true)
        tryCompare(named("workbenchLayoutsDialog"), "opacity", 1)
    }

    function clickWorkbenchCancel() {
        verify(waitForPolish(mainWindow))
        const control = named("workbenchEditCancel")
        const viewport = named("workbenchLayoutViewport")
        const position = control.mapToItem(viewport, 0, 0)
        const toggle = named("workbenchEditToggle")
        const togglePosition = toggle.mapToItem(viewport, 0, 0)
        verify(control.visible && control.enabled)
        verify(position.x >= togglePosition.x + toggle.width,
               "the button row must finish layout before mapping a pointer click")
        verify(position.y >= 0 && position.y + control.height <= viewport.height
               && position.x + control.width <= viewport.width,
               "the cancel button must be entirely inside the viewport before clicking")
        let clicks = 0
        control.clicked.connect(function() { ++clicks })
        mouseClick(control)
        console.info("LAYOUT_CANCEL_VERIFIED", JSON.stringify({
            clicks: clicks, editMode: mainWindow.workbenchEditMode, position: position
        }))
        compare(clicks, 1, "cancel must receive a real button click")
        tryCompare(mainWindow, "workbenchEditMode", false)
    }

    function revealInFlickable(item) {
        let viewport = item.parent
        while (viewport && viewport.contentY === undefined)
            viewport = viewport.parent
        if (viewport) {
            viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height,
                item.mapToItem(viewport.contentItem, 0, 0).y - 20))
            verify(waitForPolish(viewport))
        }
        return viewport
    }

    function revealAndClick(item) {
        revealInFlickable(item)
        mouseClick(item)
    }

    function countOccurrences(text, needle) {
        let count = 0
        let index = 0
        while ((index = text.indexOf(needle, index)) >= 0) {
            ++count
            index += needle.length
        }
        return count
    }

    function clickComparisonReturn() {
        verify(waitForPolish(mainWindow))
        const button = named("compareModeToggle")
        tryVerify(() => button.visible && button.enabled
            && pointerInputDriver.geometryFor(button).targetOwnsHit,2000)
        let clicks = 0
        button.clicked.connect(() => ++clicks)
        const dispatch = pointerInputDriver.clickItemCenter(button)
        console.info("COMPARISON_RETURN",JSON.stringify({clicks:clicks,
            eventSent:dispatch.eventSent,targetOwnsHit:dispatch.targetOwnsHit,
            center:[dispatch.centerWindowX,dispatch.centerWindowY],
            dpr:dispatch.devicePixelRatio,mode:mainWindow.compareMode}))
        verify(dispatch.eventSent)
        compare(clicks,1)
        tryCompare(mainWindow,"compareMode",false)
    }

    function collectTexts(item, result) {
        result = result || []
        if (!item)
            return result
        if (typeof item.text === "string")
            result.push(item.text)
        const contentItem = item.contentItem || null
        if (contentItem && contentItem !== item)
            collectTexts(contentItem, result)
        const children = item.children || []
        for (let i = 0; i < children.length; ++i)
            collectTexts(children[i], result)
        return result
    }

    function collectImages(item, result) {
        result = result || []
        if (!item)
            return result
        const source = item.source === undefined ? "" : String(item.source)
        if (item.visible && item.width > 0 && item.height > 0
                && (source.indexOf("file:") === 0 || source.indexOf("image:") === 0)
                && typeof item.status === "number")
            result.push(item)
        const children = item.children || []
        for (let i = 0; i < children.length; ++i)
            collectImages(children[i], result)
        return result
    }

    function test_detail_panel_closes_and_reopens_from_a_software_row() {
        verify(mainWindow.detailPanelOpen)
        mouseClick(named("detailPanelClose"))
        tryCompare(mainWindow, "detailPanelOpen", false)
        verify(mainWindow.detailPanelUserDismissed,
               "closing the panel should be remembered across inventory refreshes")

        mouseClick(named("softwareRow_0"))
        tryCompare(mainWindow, "detailPanelOpen", true)
        verify(!mainWindow.detailPanelUserDismissed,
               "choosing a software row should clear the dismissed state")
        compare(mainWindow.selectedIndex, 0)
    }

    function test_detail_comparison_entry_stays_reachable_at_allocated_sizes() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        const previousMotion = mainWindow.reducedMotion
        mainWindow.reducedMotion = true
        softwareModel.setInstanceCountForTest(3)
        for (const size of [[1672, 941], [1280, 720], [900, 600]]) {
            mainWindow.width = size[0]
            mainWindow.height = size[1]
            // Window allocation and content polish are separate. Checking the
            // old geometry can otherwise "pass" a hidden compact footer.
            tryCompare(mainWindow.contentItem, "width", size[0])
            tryCompare(mainWindow.contentItem, "height", size[1])
            verify(waitForPolish(mainWindow))
            mainWindow.setSelected(0)
            mainWindow.detailTabIndex = 1
            mainWindow.compareMode = false
            const footer = named("singleInstanceEvidenceFooter")
            const scroll = named("detailContentScroll")
            const panel = named("detailPanel")
            const compact = size[1] < 680
            tryCompare(mainWindow, "ultraCompactDetail", compact)
            tryCompare(footer, "visible", !compact)
            // Preserve the existing compact design: its heading provides the
            // same comparison action without reserving another footer row.
            const entry = compact ? named("compareModeToggle") : footer
            tryVerify(() => entry.visible && entry.enabled)
            verify(waitForPolish(mainWindow))
            if (size[0] === 1672) {
                compare(named("detailInstanceComparisonTitle").Accessible.description,
                        mainWindow.updateCheckSummaryForInstances(mainWindow.selectedInstances))
                const last = named("instanceRow_2")
                verify(last.mapToItem(scroll, 0, last.height).y <= scroll.height,
                       "the three real instance cards must fit above the fixed matrix action")
            }
            const position = entry.mapToItem(panel, 0, 0)
            verify(position.x >= 0 && position.y >= 0
                   && position.x + entry.width <= panel.width
                   && position.y + entry.height <= panel.height,
                   "the actual comparison control must stay inside the allocated panel")
            if (!compact) {
                verify(entry.mapToItem(mainWindow.contentItem, 0, 0).y
                           >= scroll.mapToItem(mainWindow.contentItem, 0, scroll.height).y,
                       "the footer must remain outside the scrolling evidence")
                const label = named("detailEvidenceFooterLabel")
                const arrow = named("detailEvidenceFooterArrow")
                verify(label.height >= label.implicitHeight)
                verify(!label.text.endsWith("›"))
                verify(arrow.mapToItem(footer, 0, 0).x
                           >= label.mapToItem(footer, 0, 0).x + label.width)
            }
            scroll.contentY = Math.max(0, scroll.contentHeight - scroll.height)
            verify(waitForPolish(mainWindow))
            compare(entry.mapToItem(panel, 0, 0).y, position.y)
            let clicks = 0
            const clicked = function() { ++clicks }
            entry.clicked.connect(clicked)
            entry.forceActiveFocus()
            tryCompare(entry, "activeFocus", true)
            keyClick(Qt.Key_Space)
            compare(clicks, 1, "the visible comparison entry must receive real activation")
            entry.clicked.disconnect(clicked)
            tryCompare(mainWindow, "compareMode", true)
            compare(mainWindow.comparisonViewMode, compact ? "differences" : "full",
                    "the full-matrix footer must open the complete matrix directly")
            verify(waitForPolish(mainWindow))
            const fullMatrix = named("comparisonFullMatrixButton")
            revealAndClick(fullMatrix)
            tryCompare(mainWindow,"comparisonViewMode","full")
            const controls = named("comparisonControls")
            const controlsPoint = controls.mapToItem(mainWindow.contentItem,0,0)
            verify(controlsPoint.x >= 0 && controlsPoint.x+controls.width <= mainWindow.width)
            if (uiCaptureDirectory.length) captureMainWindow("cmp3-full-"+size[0]+"x"+size[1]+".png")
            tryCompare(scroll, "contentY", 0)
            console.info("DETAIL_COMPARISON_ENTRY", JSON.stringify({
                size: size, actual: [mainWindow.contentItem.width, mainWindow.contentItem.height],
                entry: entry.objectName, footerVisible: footer.visible, clicks: clicks
            }))
            if (uiCaptureDirectory.length > 0) {
                mainWindow.compareMode = false
                verify(waitForPolish(mainWindow))
                mainWindow.update()
                verify(waitForRendering(mainWindow.contentItem))
                verify(windowRenderProbe.capture(mainWindow, 0, 0,
                    "detail-comparison-entry-" + size[0] + "x" + size[1] + ".png").saved)
            }
        }
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        mainWindow.reducedMotion = previousMotion
    }

    function test_homepage_metadata_is_rendered_as_literal_text() {
        const beforeQueries = softwareModel.manualCheckRequestCount
        const rawName = "GUI <b>literal</b>"
        const rawPath = "/fixture/<b>literal</b>/bin/tool"
        softwareModel.setInstanceCountForTest(1)
        verify(softwareModel.setDisplayNameForTest(0, rawName))
        verify(softwareModel.setDetailLineForTest(0, rawPath))
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.setSelected(0, true, false)
        mainWindow.detailTabIndex = 1
        tryCompare(mainWindow, "detailRoomyTypography", true)
        const title = named("detailHeaderWideTitle")
        tryCompare(title, "text", rawName)
        const metrics = Qt.createQmlObject("import QtQuick; TextMetrics {}", mainWindow.contentItem)
        metrics.font = title.font
        metrics.text = rawName
        console.log("[LITERAL_METADATA]", JSON.stringify({format: title.textFormat,
            renderedImplicitWidth:title.implicitWidth,plainAdvanceWidth:metrics.advanceWidth}))
        compare(title.textFormat, Text.PlainText,
                "a package or desktop name must not become rich-text markup")
        verify(title.implicitWidth >= metrics.advanceWidth - 2,
               "literal angle-bracket text must retain its visible glyph width")
        compare(named("softwareRowName_0").text, rawName)
        compare(named("softwareRowName_0").textFormat, Text.PlainText)
        compare(named("detailInstancePath_0").textFormat, Text.PlainText)
        compare(named("detailInstancePath_0").fullDetailText, rawPath)
        for (const size of [[1280,720],[900,600]]) {
            mainWindow.width = size[0]
            mainWindow.height = size[1]
            tryCompare(mainWindow.contentItem,"width",size[0])
            tryCompare(mainWindow.contentItem,"height",size[1])
            tryCompare(mainWindow,"detailRoomyTypography",false)
            const compactTitle = named("detailHeaderCompactTitle")
            compare(compactTitle.text,rawName)
            compare(compactTitle.textFormat,Text.PlainText)
            compare(compactTitle.fullNameTooltipText,rawName)
            mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord,
                {description:"Metadata <i>literal</i>"})
            compare(named("detailHeaderCompactDescription").textFormat,Text.PlainText)
        }
        if (uiCaptureDirectory.length > 0) {
            verify(waitForPolish(mainWindow.contentItem))
            grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/metadata-literal-900.png")
        }
        compare(softwareModel.manualCheckRequestCount,beforeQueries)
        compare(softwareModel.updateExecutionCallCount,0)
        metrics.destroy()
    }

    function test_long_detail_text_is_recoverable_and_stays_inside_panel() {
        resizeMainWindowToActual(1672, 941)
        tryCompare(mainWindow, "width", 1672)
        tryCompare(mainWindow, "height", 941)

        const longName = Array(6).join("Long Agent Display Name ")
        const longPath = "/home/fixture/" + Array(15).join("nested-install-root/")
            + "lib/node_modules/@private-scope/long-cli-package/bin/command.js"
        softwareModel.setInstanceCountForTest(1)
        verify(softwareModel.setDisplayNameForTest(0, longName))
        verify(softwareModel.setDetailLineForTest(0, longPath))
        mainWindow.setSelected(0)
        mainWindow.detailTabIndex = 1

        compare(mainWindow.selectedInstances.length, 1,
                "the single-instance case must remain a single real fixture row")
        const title = named("detailHeaderWideTitle")
        compare(title.text, longName)
        compare(title.fullNameTooltipText, longName)
        verify(title.truncated,
               "long display names should remain bounded while preserving full text")

        let path = named("detailInstancePath_0")
        compare(path.fullDetailText, longPath)
        compare(path.elide, Text.ElideMiddle,
                "narrow instance rows should retain both path endpoints around an ellipsis")
        compare(path.fullDetailTooltipText, longPath,
                "a visually elided path must remain recoverable from its tooltip")
        compare(path.Accessible.name, longPath,
                "assistive technology must receive the full installation detail")
        compare(path.Accessible.description, "安装信息已截断；悬停可查看完整路径。")
        verify(path.truncated,
               "long install detail should not expand the instance row beyond its card")
        mouseMove(path, path.width / 2, path.height / 2, 0)
        tryCompare(path, "fullDetailTooltipVisible", true, 1000,
                   "hovering the elided installation path should expose its full tooltip")
        tryCompare(path.evidenceToolTip, "visible", true, 1500)
        tryCompare(path.evidenceToolTip, "opacity", 1)
        compare(path.evidenceToolTip.text, longPath)
        compare(path.evidenceToolTip.contentItem.textFormat, Text.PlainText)
        compare(path.evidenceToolTip.background.color.toString(), "#f4f7ff")

        const panel = named("detailPanel")
        const table = named("softwareTable")
        const scroll = named("detailContentScroll")
        verify(panel.clip && scroll.clip)
        verify(scroll.height > 0 && scroll.contentHeight > 0)
        compare(panel.height, 544,
                "wide detail panel geometry should not collapse when real data has one instance")
        verify(scroll.mapToItem(mainWindow.contentItem, 0, scroll.height).y <= table.y,
               "the detail viewport must end before the interactive software list")
        verify(panel.y + panel.height <= table.y,
               "long content must not move the wide detail card over the table")

        const compareButton = named("compareModeToggle")
        verify(!compareButton.enabled,
               "one instance must not enable an instance comparison")
        softwareModel.setInstanceCountForTest(3)
        tryVerify(() => mainWindow.selectedInstances.length === 3,
                  1000, "the same software row can expose its three related instances")
        const multiEntry = named(mainWindow.comparisonEntryObjectName)
        verify(multiEntry.enabled && multiEntry.visible,
               "the visible comparison entry becomes available only with multiple instances")

        for (const size of [[1280, 720], [900, 600]]) {
            resizeMainWindowToActual(size[0], size[1])
            tryCompare(mainWindow, "width", size[0])
            tryCompare(mainWindow, "height", size[1])
            tryCompare(mainWindow, "detailPanelFullPage", true)
            path = named("detailInstancePath_0")
            const row = named("instanceRow_0")
            verify(path.visible,
                   "compact installed-instance path should be visible at " + size[0] + "x"
                       + size[1] + " (row visible=" + row.visible + ", ultraCompact="
                       + mainWindow.ultraCompactDetail + ")")
            verify(path.truncated)
            compare(path.Accessible.name, longPath)
            compare(path.fullDetailTooltipText, longPath)
            verify(path.mapToItem(row, 0, 0).y + path.height <= row.height,
                   "the compact path line must remain inside its instance card")
            verify(scroll.mapToItem(panel, 0, scroll.height).y <= panel.height,
                   "compact detail scrolling must remain inside the full-page panel")
            mouseMove(path, path.width / 2, path.height / 2, 0)
            tryCompare(path, "fullDetailTooltipVisible", true, 1000,
                       "the full path remains discoverable when elided at compact sizes")
        }
    }

    function test_wide_workbench_opens_detail_when_initial_inventory_arrives_late() {
        verify(mainWindow.width >= 1320 && mainWindow.height >= 800,
               "the late-arrival behavior is specific to the approved wide split view")
        mainWindow.detailPanelOpen = false
        mainWindow.detailPanelExplicitlyOpened = false
        mainWindow.detailPanelUserDismissed = false
        mainWindow.selectedRecord = ({})
        // The QuickTest model exposes inventoryChanged but its setSearchText()
        // intentionally does not filter rows. Toggle its test scan signal to
        // deliver the first-row model notification after Main.qml completion.
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "detailPanelOpen", true)
        verify(mainWindow.selectedRecord.displayName.length > 0,
               "the automatically opened panel must be bound to an actual model row")
        compare(mainWindow.tableSelectionIndex, -1,
                "automatic detail binding must not imply a user-selected table row")

        mouseClick(named("detailPanelClose"))
        tryCompare(mainWindow, "detailPanelOpen", false)
        softwareModel.setVisualReferenceForTest(false)
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "detailPanelOpen", false)

        mouseClick(named("softwareRow_0"))
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(mainWindow.tableSelectionIndex, 0,
                "an explicit row click should highlight the selected row")
        verify(!mainWindow.detailPanelUserDismissed,
               "opening a row after dismissal should restore the user-selected detail view")
        softwareModel.setVisualReferenceForTest(false)
        softwareModel.setVisualReferenceForTest(true)
        compare(mainWindow.tableSelectionIndex, 0,
                "inventory refresh should preserve an existing row selection")
    }

    function test_wide_workbench_opens_existing_inventory_after_resizing_to_reference_size() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        softwareModel.setVisualReferenceForTest(true)
        tryVerify(() => softwareModel.visibleCount > 0,
                  1000, "the inventory fixture must exist before the resize")
        mainWindow.currentPageId = "workbench"
        mainWindow.detailPanelOpen = false
        mainWindow.detailPanelExplicitlyOpened = false
        mainWindow.detailPanelUserDismissed = false
        mainWindow.width = 1280
        mainWindow.height = 720
        tryCompare(mainWindow, "detailPanelOpen", false)

        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "detailPanelOpen", true)
        verify(mainWindow.selectedRecord.displayName.length > 0,
               "the resized wide panel must bind to a current model record")
        compare(mainWindow.tableSelectionIndex, -1,
                "opening details after a resize must not invent a row selection")

        mouseClick(named("detailPanelClose"))
        tryCompare(mainWindow, "detailPanelOpen", false)
        mainWindow.width = 1280
        mainWindow.height = 720
        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "detailPanelOpen", false)

        softwareModel.setVisualReferenceForTest(false)
        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
    }

    function test_responsive_detail_and_toolbar_never_overlap_after_resize() {
        const panel = named("detailPanel")
        const table = named("softwareTable")
        verify(!mainWindow.detailPanelFullPage,
               "the approved wide V3.0 layout should keep its right detail panel")
        const workbenchHeading = named("workbenchHeading")
        compare(workbenchHeading.font.pixelSize, 45,
                "the wide homepage heading should match the approved title scale")
        compare(workbenchHeading.font.weight, Font.Bold,
                "the wide homepage heading should match the approved title weight")
        compare(Math.round(panel.x), 1144,
                "the wide detail panel should align to the approved V3.0 right inset")
        compare(Math.round(panel.width), 512,
                "the wide detail panel should keep the approved V3.0 width")
        const brand = named("brandMark")
        compare(brand.width, 48)
        compare(Math.round(brand.mapToItem(mainWindow.contentItem, 0, 0).x), 26)
        compare(named("brandName").font.pixelSize, 16,
                "the wide brand heading should match the approved sidebar hierarchy")
        compare(named("brandProduct").font.pixelSize, 14,
                "the wide brand subtitle should remain legible at the approved scale")
        verify(table.visible)
        const detailScroll = named("detailContentScroll")
        verify(panel.clip && detailScroll.clip,
               "detail content must be clipped to its card and scroll viewport")
        verify(detailScroll.height > 0,
               "the detail body must retain a usable viewport below the tabs")
        verify(detailScroll.mapToItem(mainWindow.contentItem, 0, detailScroll.height).y <= table.y,
               "the detail scroll viewport must end above the interactive software list")
        verify(panel.y + panel.height <= table.y,
               "wide detail and software table should occupy separate vertical regions")
        mainWindow.setSelected(0)

        resizeMainWindowToActual(1280, 720)
        tryCompare(mainWindow, "width", 1280)
        tryCompare(mainWindow, "height", 720)
        tryCompare(mainWindow, "detailPanelFullPage", true)
        tryCompare(table, "visible", false)
        verify(panel.x >= mainWindow.navWidth
               && panel.x + panel.width <= mainWindow.width,
               "compact detail should fit between the sidebar and window edge")
        verify(panel.y + panel.height <= mainWindow.height,
               "compact detail should stay inside the resized window")
        compare(named("detailPanelClose").text, "返回")

        mouseClick(named("detailPanelClose"))
        tryCompare(mainWindow, "detailPanelOpen", false)
        tryCompare(table, "visible", true)
        tryCompare(panel, "visible", false, 1000)
        const sortButton = named("softwareSortButton")
        const sortPosition = sortButton.mapToItem(table, 0, 0)
        verify(sortButton.visible && sortPosition.x >= 0 && sortPosition.y >= 0
               && sortPosition.x + sortButton.width <= table.width
               && sortPosition.y + sortButton.height <= table.height,
               "sort control must remain inside the table after the detail page closes")
        const sortGeometry = pointerInputDriver.geometryFor(sortButton)
        verify(sortGeometry.targetOwnsHit,
               "the resized sort button must own its hit target: " + JSON.stringify(sortGeometry))
        observedSortButton = sortButton
        const sortClick = pointerInputDriver.clickItemCenter(sortButton)
        verify(sortClick.eventSent,
               "the resized sort button must receive a window pointer event: " + JSON.stringify(sortClick))
        tryCompare(testCase, "sortButtonClickedCount", 1, 1000)

        resizeMainWindowToActual(900, 600)
        tryCompare(mainWindow, "width", 900)
        tryCompare(mainWindow, "height", 600)
        tryCompare(mainWindow, "detailPanelFullPage", true)
        mainWindow.detailPanelOpen = true
        tryCompare(table, "visible", false)
        tryCompare(panel, "x", mainWindow.navWidth + 16)
        tryCompare(panel, "width", mainWindow.width - mainWindow.navWidth - 32)
        tryCompare(panel, "height", mainWindow.height - panel.y - 16)
        verify(panel.x >= mainWindow.navWidth
               && panel.x + panel.width <= mainWindow.width
               && panel.y + panel.height <= mainWindow.height,
               "minimum supported detail layout must remain within the window")

        mainWindow.detailPanelOpen = false
        tryCompare(table, "visible", true)
        const filterFlow = named("softwareFilterFlow")
        tryVerify(() => filterFlow.height <= 29,
                  1000, "the 900x600 compact toolbar should remain on one row")
        const list = named("softwareList")
        const listPosition = list.mapToItem(table, 0, 0)
        verify(listPosition.y + list.height <= table.height - 7,
               "the list viewport must use the space left after wrapped controls")
        list.positionViewAtBeginning()
        tryCompare(list, "contentY", 0)
        const fifthCompactRow = named("softwareRow_4")
        tryVerify(() => fifthCompactRow.visible, 1000,
                  "the fifth compact inventory row must be instantiated")
        const fifthCompactRowPosition = fifthCompactRow.mapToItem(list, 0, 0)
        verify(fifthCompactRowPosition.y >= 0
               && fifthCompactRowPosition.y + fifthCompactRow.height <= list.height,
               "all five compact inventory rows must fit without cutting the last row")
        compare(fifthCompactRow.height, 33,
                "the compact inventory layout keeps both lines and the action within each row")
        compare(named("softwareRowAppIcon_4").height, 28,
                "compact row icons must retain their legible size")
        const compactSort = named("softwareSortButton")
        const compactSortPosition = compactSort.mapToItem(table, 0, 0)
        verify(compactSort.visible && compactSortPosition.x >= 0
               && compactSortPosition.x + compactSort.width <= table.width
               && compactSortPosition.y + compactSort.height <= table.height,
               "compact sorting controls must remain inside the table")

        resizeMainWindowToActual(689, 507)
        tryCompare(mainWindow, "width", 689)
        tryCompare(mainWindow, "height", 507)
        tryCompare(mainWindow, "detailPanelFullPage", true)
        mainWindow.detailPanelOpen = true
        tryCompare(table, "visible", false)
        tryCompare(panel, "x", mainWindow.navWidth + 16)
        tryCompare(panel, "width", mainWindow.width - mainWindow.navWidth - 32)
        tryCompare(panel, "height", mainWindow.height - panel.y - 16)
        verify(panel.x >= mainWindow.navWidth
               && panel.x + panel.width <= mainWindow.width
               && panel.y + panel.height <= mainWindow.height,
               "detail page must fit the 689x507 native compositor allocation: "
               + JSON.stringify({x: panel.x, y: panel.y, width: panel.width,
                                 height: panel.height, windowWidth: mainWindow.width,
                                 windowHeight: mainWindow.height, navWidth: mainWindow.navWidth,
                                 fullPage: mainWindow.detailPanelFullPage}))
        mainWindow.detailPanelOpen = false
        tryCompare(table, "visible", true)
        const tinyFilterFlow = named("softwareFilterFlow")
        tryVerify(() => tinyFilterFlow.height <= 29,
                  1000, "filter and view controls must share one row at 689×507")
        const tinyList = named("softwareList")
        tinyList.positionViewAtBeginning()
        tinyList.forceLayout()
        const lastCompleteRow = named("softwareRow_4")
        verify(lastCompleteRow.mapToItem(tinyList, 0, lastCompleteRow.height).y
               <= tinyList.height + 0.5,
               "reflow must leave at least five complete inventory rows at 689×507")
        const tinySort = named("softwareSortButton")
        const tinySortPosition = tinySort.mapToItem(table, 0, 0)
        verify(tinySort.visible && tinySortPosition.x >= 0
               && tinySortPosition.x + tinySort.width <= table.width
               && tinySortPosition.y + tinySort.height <= table.height,
               "sorting controls must remain inside the table at 689x507")

        resizeMainWindowToActual(1672, 941)
        mainWindow.detailPanelOpen = true
        tryCompare(mainWindow, "width", 1672)
        tryCompare(mainWindow, "height", 941)
        tryCompare(mainWindow, "detailPanelFullPage", false)
        tryCompare(table, "visible", true)
        verify(panel.y + panel.height + 7 <= table.y,
               "returning to the approved wide size must restore the reference's 7px panel/table gap")
    }

    function test_wide_detail_breakpoint_uses_the_actual_table_inset() {
        const panel = named("detailPanel")
        const table = named("softwareTable")
        mainWindow.width = 1672
        mainWindow.detailPanelOpen = true
        mainWindow.setSelected(0, true, false)
        tryCompare(mainWindow, "width", 1672)

        for (let height = 928; height <= 941; ++height) {
            mainWindow.height = height
            tryCompare(mainWindow, "height", height)
            verify(waitForPolish(mainWindow.contentItem),
                   "the responsive detail geometry should polish at height " + height)

            if (mainWindow.detailPanelFullPage) {
                verify(!table.visible,
                       "full-page detail must hide the table it covers at height " + height)
            } else {
                tryCompare(table, "visible", true)
                verify(panel.y + panel.height + 7 <= table.y,
                       "side details must end above the table at " + height + " px: panelBottom="
                           + (panel.y + panel.height) + ", tableTop=" + table.y)
            }
        }

        mainWindow.height = 941
        mainWindow.width = 1672
    }

    function test_long_inventory_row_name_shows_full_tooltip_when_elided() {
        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "width", 1672)
        tryCompare(mainWindow, "height", 941)

        const rowName = named("softwareRowName_0")
        compare(rowName.elide, Text.ElideMiddle,
                "a long inventory name should preserve useful leading and trailing identity")
        tryCompare(rowName, "text", "Claude Code")
        verify(waitForPolish(mainWindow.contentItem))
        verify(!rowName.truncated && !rowName.fullNameTooltipVisible,
               "a fitting name should not display an unnecessary tooltip")

        verify(softwareModel.setDisplayNameForTest(0, "Mem Reduct Linux (Zamak)"))
        tryCompare(rowName, "text", "Mem Reduct Linux (Zamak)")
        verify(waitForPolish(mainWindow.contentItem))
        verify(!rowName.truncated,
               "the real long app title visible in the homepage audit should fit at 1672px")
        verify(softwareModel.setDisplayNameForTest(0, "Claude Code"))
        tryCompare(rowName, "text", "Claude Code")

        let longName = ""
        for (let i = 0; i < 14; ++i)
            longName += "Very long locally discovered package name "
        verify(softwareModel.setDisplayNameForTest(0, longName))

        tryCompare(rowName, "text", longName)
        verify(waitForPolish(mainWindow.contentItem))
        compare(rowName.Accessible.name, longName)
        compare(rowName.fullNameTooltipText, longName)
        verify(rowName.truncated,
               "a long software name should be visually elided in its bounded table column")
        compare(rowName.Accessible.description, "名称已截断；可悬停查看完整名称。")

        mouseMove(rowName, rowName.width / 2, rowName.height / 2, 0)
        tryCompare(rowName, "fullNameTooltipVisible", true)

        mainWindow.gridViewMode = true
        const gridName = named("softwareGridRowName_0")
        const gridRow = named("softwareGridRow_0")
        tryCompare(gridName, "text", longName)
        verify(waitForPolish(mainWindow.contentItem))
        verify(gridName.visible && gridRow.visible,
               "grid view should expose the first real software card")
        verify(gridName.truncated,
               "the same long name should also be elided in the bounded grid card")
        compare(gridName.Accessible.name, longName)
        compare(gridName.fullNameTooltipText, longName)
        const gridPosition = gridRow.mapToItem(mainWindow.contentItem, 0, 0)
        const gridView = named("softwareGrid")
        const filterFlow = named("softwareFilterFlow")
        const viewport = named("softwareItemsViewport")
        const filterPosition = filterFlow.mapToItem(mainWindow.contentItem, 0, 0)
        const gridViewPosition = gridView.mapToItem(mainWindow.contentItem, 0, 0)
        const viewportPosition = viewport.mapToItem(mainWindow.contentItem, 0, 0)
        verify(!named("softwareColumnHeaderRow").visible,
               "grid mode should hide the list-only column headings")
        verify(viewportPosition.y >= filterPosition.y + filterFlow.height,
               "the item viewport must start below the filter and action controls")
        compare(gridViewPosition.y, viewportPosition.y)
        compare(gridPosition.y, viewportPosition.y)
        mouseMove(mainWindow.contentItem, gridPosition.x + gridRow.width / 2,
                  gridPosition.y + gridRow.height / 2, 0)
        tryCompare(gridRow, "rowHovered", true)
        tryCompare(gridName, "fullNameTooltipVisible", true)
    }

    function test_detail_scroll_contains_long_record_fields_and_unknowns() {
        const panel = named("detailPanel")
        const table = named("softwareTable")
        const scroll = named("detailContentScroll")
        verify(!mainWindow.detailPanelFullPage && table.visible,
               "the wide layout must preserve both the side detail card and inventory table")

        let longName = ""
        let longPath = "/home/local-user/.local/share/cosmos/"
        let longDescription = ""
        let longDescriptionLine = "Read-only installation evidence from the selected instance."
        for (let i = 0; i < 18; ++i) {
            longName += "Very long locally discovered package name "
            longPath += "nested-install-location-" + i + "/"
        }
        for (let i = 0; i < 8; ++i)
            longDescriptionLine += " Additional trusted local evidence stays bound to this selected software record."
        for (let i = 0; i < 70; ++i)
            longDescription += (i ? "\n" : "")
                + longDescriptionLine + " " + i + "."

        for (const instanceCount of [1, 3]) {
            softwareModel.setInstanceCountForTest(instanceCount)
            mainWindow.setSelected(0, true, false)
            compare(mainWindow.selectedInstances.length, instanceCount,
                    "the layout fixture must cover single and multiple installed instances")
            mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord, {
                displayName: longName,
                description: longDescription,
                detailLine: longPath,
                currentVersion: "",
                latestVersion: "",
                scope: ""
            })
            const wideTitle = named("detailHeaderWideTitle")
            verify(waitForPolish(mainWindow.contentItem))
            compare(wideTitle.text, longName)
            compare(wideTitle.Accessible.name, longName)
            verify(wideTitle.truncated,
                   "long detail titles may elide visually only while preserving the full accessible name")
            compare(wideTitle.fullNameTooltipText, longName)
            mouseMove(wideTitle, wideTitle.width / 2, wideTitle.height / 2, 0)
            tryCompare(named("detailHeaderWideTitleHover"), "hovered", true)
            tryCompare(wideTitle, "fullNameTooltipVisible", true, 1000,
                      "hovering a truncated detail title should reveal its full name")
            const wideDescription = named("detailHeaderWideDescription")
            compare(wideDescription.Accessible.name, longDescriptionLine + " 0.")
            compare(wideDescription.height, 36,
                    "the roomy detail header should reserve two readable description lines")
            compare(wideDescription.maximumLineCount, 2)
            compare(wideDescription.wrapMode, Text.WrapAtWordBoundaryOrAnywhere)
            compare(wideDescription.lineCount, 2,
                    "wide headers should use both lines before the remaining evidence elides")
            verify(wideDescription.truncated,
                   "overflow beyond the two visible lines must remain explicitly available in the full tooltip")
            compare(wideDescription.fullDescriptionTooltipText, longDescriptionLine + " 0.")
            compare(wideDescription.Accessible.description,
                    "说明已截断；悬停可查看完整内容。")
            mouseMove(wideDescription, wideDescription.width / 2, wideDescription.height / 2, 0)
            tryCompare(named("detailHeaderWideDescriptionHover"), "hovered", true)
            tryCompare(wideDescription, "fullDescriptionTooltipVisible", true, 1000,
                       "hovering a truncated wide description should reveal its full value")
            mainWindow.detailTabIndex = 0
            scroll.contentY = 0
            tryVerify(() => scroll.contentHeight > scroll.height,
                1000, "long fields should expand scroll content without expanding the card")
            verify(scroll.mapToItem(mainWindow.contentItem, 0, scroll.height).y <= table.y,
                   "long details must not move the viewport over the software table")
            const maxContentY = scroll.contentHeight - scroll.height
            compare(named("detailContentScrollThumb").color.toString(), "#806f89d8",
                    "the detail scrollbar should use the homepage indigo palette")
            scroll.contentY = maxContentY
            tryCompare(scroll, "contentY", maxContentY, 1000)
            verify(scroll.contentY <= scroll.contentHeight - scroll.height,
                   "the detail content must stop at its valid scroll boundary")
            scroll.contentY = 0

            for (const size of [[1280, 720], [900, 600]]) {
                resizeMainWindowToActual(size[0], size[1])
                tryCompare(mainWindow, "width", size[0])
                tryCompare(mainWindow, "height", size[1])
                tryCompare(mainWindow, "detailPanelFullPage", true)
                verify(waitForPolish(mainWindow.contentItem))
                tryCompare(panel, "y", 64)
                const expectedPanelHeight = Math.max(0, size[1] - 64 - 16)
                tryCompare(panel, "height", expectedPanelHeight, 1000,
                           "the detail panel must follow the resized viewport")
                // Responsive policy closes an automatic split-view card when
                // the viewport shrinks. Reopen it through the same user path
                // before checking the compact title.
                mainWindow.setSelected(0, true, true)
                mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord, {
                    displayName: longName,
                    description: longDescription
                })
                tryCompare(mainWindow, "detailPanelOpen", true)
                tryCompare(table, "visible", false)
                tryCompare(panel, "visible", true)
                verify(waitForPolish(mainWindow.contentItem))
                const compactTitle = named("detailHeaderCompactTitle")
                verify(compactTitle.visible,
                       "the compact detail header should retain the selected name at "
                           + size[0] + "x" + size[1])
                compare(compactTitle.Accessible.name, longName,
                        "assistive technology must receive the complete compact title")
                compare(compactTitle.Accessible.description,
                        "名称已截断；可悬停查看完整名称。")
                compare(compactTitle.fullNameTooltipText, longName)
                verify(compactTitle.truncated,
                       "the stress title should elide within the compact header bounds")
                compare(compactTitle.wrapMode, Text.NoWrap,
                        "a long compact title must elide on one line, not expand the header")
                compare(compactTitle.height, 24)
                const compactDescription = named("detailHeaderCompactDescription")
                compare(compactDescription.height, 14)
                verify(compactDescription.wrapMode === Text.NoWrap
                           && compactDescription.text.indexOf("\n") < 0,
                       "the compact header summary must not grow into multiline content")
                compare(compactDescription.Accessible.name, longDescriptionLine + " 0.")
                compare(compactDescription.fullDescriptionTooltipText, longDescriptionLine + " 0.")
                verify(compactDescription.truncated,
                       "a compact header description must preserve its full source text")
                mouseMove(compactDescription,
                          compactDescription.width / 2,
                          compactDescription.height / 2, 0)
                tryCompare(named("detailHeaderCompactDescriptionHover"), "hovered", true)
                tryCompare(compactDescription, "fullDescriptionTooltipVisible", true, 1000,
                           "hovering a truncated compact description should reveal its full value")
                const compactTitleGeometry = pointerInputDriver.geometryFor(compactTitle)
                verify(compactTitleGeometry.targetOwnsHit,
                       "the visible compact title center must remain in the real pointer hit path: "
                           + JSON.stringify(compactTitleGeometry))
                verify(compactTitleGeometry.centerWindowY >= panel.y
                           && compactTitleGeometry.centerWindowY < panel.y + panel.height,
                       "the long compact title must remain inside the visible detail panel")
                mouseMove(mainWindow.contentItem, compactTitleGeometry.centerWindowX,
                          compactTitleGeometry.centerWindowY, 0)
                tryVerify(() => named("detailHeaderCompactTitleHover").hovered,
                          1000, "the pointer should enter the compact title at "
                              + size[0] + "x" + size[1])
                tryCompare(compactTitle, "fullNameTooltipVisible", true, 1000,
                           "hovering the compact title should reveal its full value")
                verify(panel.y + panel.height <= mainWindow.height,
                       "compact detail bounds at " + size[0] + "x" + size[1] + ": "
                           + JSON.stringify({panelY: panel.y, panelHeight: panel.height,
                               windowHeight: mainWindow.height, fullPage: mainWindow.detailPanelFullPage,
                               panelOpen: mainWindow.detailPanelOpen, tableVisible: table.visible}))
            }
            resizeMainWindowToActual(1672, 941)
            tryCompare(mainWindow, "width", 1672)
            tryCompare(mainWindow, "height", 941)
            tryCompare(mainWindow, "detailPanelFullPage", false)
        }

        // Reopening after responsive resize restores the real record. Reapply
        // the long-value fixture before continuing the scroll-boundary checks.
        mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord, {
            displayName: longName,
            description: longDescription,
            detailLine: longPath,
            currentVersion: "",
            latestVersion: "",
            scope: ""
        })
        mainWindow.detailTabIndex = 0
        tryVerify(() => scroll.contentHeight > scroll.height,
                  1000, "restoring the wide viewport should preserve the long detail fixture")
        let contentEnd = scroll.contentHeight - scroll.height
        verify(contentEnd > 0,
               "the long detail fixture should leave a real scroll range for selection changes")
        scroll.contentY = contentEnd
        tryCompare(scroll, "contentY", contentEnd, 1000)
        mainWindow.setSelected(1, true, false)
        tryCompare(scroll, "contentY", 0,
                   1000, "selecting another inventory row should reset detail scroll")
        mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord, {
            description: longDescription,
            detailLine: longPath
        })
        mainWindow.detailTabIndex = 0
        tryVerify(() => scroll.contentHeight > scroll.height,
                  1000, "the selected record fixture should restore long detail content")
        contentEnd = scroll.contentHeight - scroll.height
        scroll.contentY = contentEnd
        tryCompare(scroll, "contentY", contentEnd, 1000)
        mainWindow.selectedRecord = {
            displayName: "Second long record",
            description: longDescription,
            detailLine: longPath,
            currentVersion: "",
            latestVersion: "",
            scope: ""
        }
        tryCompare(scroll, "contentY", 0,
                   1000, "selecting another software record should return its detail view to the top")
        contentEnd = scroll.contentHeight - scroll.height
        verify(contentEnd > 0,
               "the second record should still have overflow after its details are laid out")
        scroll.contentY = contentEnd
        tryCompare(scroll, "contentY", contentEnd, 1000)
        mainWindow.detailTabIndex = 1
        tryCompare(scroll, "contentY", 0,
                   1000, "switching detail tabs should begin at the top of the new tab")

        mainWindow.selectedRecord = {
            displayName: "Unknown evidence sample",
            description: "",
            detailLine: "",
            currentVersion: "",
            latestVersion: "",
            scope: ""
        }
        mainWindow.detailTabIndex = 0
        const labels = collectTexts(panel).join("\n")
        verify(labels.indexOf("未登记") >= 0 && labels.indexOf("未检查") >= 0,
               "missing version and scope evidence must remain explicitly unknown")
        verify(scroll.mapToItem(mainWindow.contentItem, 0, scroll.height).y <= table.y
               && panel.y + panel.height <= table.y,
               "unknown detail fields must preserve the same no-overlap bounds")
    }

    function test_overview_projects_current_scan_evidence_and_keeps_unknowns() {
        mainWindow.detailTabIndex = 0
        mainWindow.selectedRecord = {
            displayName: "Evidence sample",
            identityManager: "flatpak",
            category: "桌面应用",
            updateCheckedAtUtc: "2026-11-30T02:15:00.000Z",
            currentVersion: "1.0",
            latestVersion: "1.1",
            scope: "用户级"
        }
        mainWindow.selectedInstances = [
            { instanceId: "flatpak-user:sample/stable/x86_64" },
            { instanceId: "flatpak-system:sample/stable/x86_64" }
        ]

        compare(named("detailInstanceSource_0").text, "来源未登记",
                "missing source identity must remain explicit, not flow as undefined")
        compare(named("detailInstanceSourceContext_0").text, "范围未登记",
                "the secondary identity line must show install scope instead of repeating source")
        verify(!named("detailInstanceScopeEvidence_0").visible,
               "the production instance row must not repeat scope in the visual-reference-only path marker")
        mainWindow.selectedInstances = [
            { instanceId: "flatpak-user:sample/stable/x86_64",
              identityManager: "flatpak", source: "Flatpak · 用户级", scope: "用户级" },
            { instanceId: "flatpak-system:sample/stable/x86_64",
              identityManager: "flatpak", source: "Flatpak · 系统级", scope: "系统级" }
        ]
        tryCompare(named("detailInstanceSourceContext_0"), "text", "用户级")
        tryCompare(named("detailInstanceSource_0"), "text", "Flatpak")
        verify(named("detailInstanceSource_0").Accessible.description
               .indexOf("来源与信任") >= 0,
               "the detail row should keep source trust details on their dedicated tab")

        const card = named("detailOverviewEvidenceCard")
        tryCompare(card, "visible", true)
        compare(named("detailOverviewManagerEvidence").text, "flatpak")
        compare(named("detailOverviewCategoryEvidence").text, "桌面应用")
        compare(named("detailOverviewInstanceEvidence").text, "2 条当前记录")
        compare(named("detailOverviewCheckTimeEvidence").text,
                "2026-11-30T02:15:00.000Z")

        mainWindow.selectedRecord = {
            displayName: "Unknown evidence sample",
            identityManager: "",
            category: "",
            updateCheckedAtUtc: "",
            currentVersion: "",
            latestVersion: "",
            scope: ""
        }
        mainWindow.selectedInstances = []
        tryCompare(named("detailOverviewManagerEvidence"), "text", "未知")
        compare(named("detailOverviewCategoryEvidence").text, "未知")
        compare(named("detailOverviewInstanceEvidence").text, "未知")
        compare(named("detailOverviewCheckTimeEvidence").text, "尚未记录")

        softwareModel.setVisualReferenceForTest(true)
        tryCompare(card, "visible", false,
                   1000, "synthetic reference mode must not show production evidence")
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(card, "visible", true)
    }

    function test_homepage_evidence_hovers_share_readable_plain_text_style() {
        const queries = softwareModel.manualCheckRequestCount
        const cases = [
            ["softwareRowSourceText_0", "适配器身份"],
            ["softwareRowStatusChip_0", "未检查"],
            ["softwareRowRisk_0", "安全公告、签名和事务影响"],
            ["softwareRowLastChecked_0", "尚无候选检查记录"]
        ]
        for (const entry of cases) {
            const owner = named(entry[0])
            mouseMove(owner, owner.width / 2, owner.height / 2)
            const tip = owner.evidenceToolTip
            verify(tip !== null)
            tryCompare(tip, "visible", true, 1500)
            tryCompare(tip, "opacity", 1)
            verify(tip.text.includes(entry[1]), tip.text)
            compare(tip.contentItem.textFormat, Text.PlainText)
            compare(tip.background.color.toString(), "#f4f7ff")
            const point = tip.contentItem.mapToItem(mainWindow.contentItem, 0, 0)
            verify(point.x >= 0 && point.x + tip.contentItem.width <= mainWindow.width)
            if (uiCaptureDirectory.length > 0 && entry[0] === "softwareRowRisk_0") {
                verify(waitForPolish(mainWindow.contentItem))
                grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/risk-evidence-tooltip.png")
            }
        }
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_inventory_last_check_column_uses_core_timestamp_evidence() {
        const rows = named("softwareList")
        const checkTime = named("softwareRowLastChecked_0")
        verify(rows.visible && checkTime.visible,
               "the wide workbench must show the last-check column")
        compare(checkTime.text, "未检查")

        const instanceId = softwareModel.recordAt(0).instanceId
        const timestamp = "2026-11-26T03:15:00.000Z"
        verify(softwareModel.setUpdateCheckedAtForTest(instanceId, timestamp),
               "the isolated model should attach the test timestamp to one stable instance")
        const previousClock = mainWindow.displayClockMs
        mainWindow.displayClockMs = Date.parse("2026-11-26T05:15:00.000Z")
        tryCompare(checkTime, "text", "2 小时前")
        verify(checkTime.Accessible.description.includes(timestamp)
               && checkTime.Accessible.description.includes("不代表查询成功"))
        compare(softwareModel.recordAt(0).updateCheckedAtUtc, timestamp,
                "the visual label must remain backed by the model's exact UTC observation")
        const now = mainWindow.displayClockMs
        compare(mainWindow.lastCheckTimeLabel("2026-11-26T05:14:50Z", now), "刚刚")
        compare(mainWindow.lastCheckTimeLabel("2026-11-26T05:10:00Z", now), "5 分钟前")
        compare(mainWindow.lastCheckTimeLabel("2026-11-25T05:15:00Z", now), "1 天前")
        compare(mainWindow.lastCheckTimeLabel("2026-10-01T23:00:00Z", now), "2026-10-01")
        compare(mainWindow.lastCheckTimeLabel("2026-11-26T05:16:00Z", now), "时间待核实")
        compare(mainWindow.lastCheckTimeLabel("2026-02-30T00:00:00Z", now), "时间未知")
        compare(mainWindow.lastCheckTimeLabel("not-a-date", now), "时间未知")
        verify(softwareModel.setUpdateCheckedAtForTest(instanceId, "invalid"))
        tryCompare(checkTime, "text", "时间未知")
        if (uiCaptureDirectory.length > 0) {
            verify(softwareModel.setUpdateCheckedAtForTest(instanceId, timestamp))
            verify(waitForRendering(mainWindow.contentItem))
            grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/inventory-last-check-time.png")
        }
        verify(softwareModel.setUpdateCheckedAtForTest(instanceId, ""))
        tryCompare(checkTime, "text", "未检查")
        mainWindow.displayClockMs = previousClock
    }

    function test_inventory_long_candidate_retains_readable_evidence() {
        const original = softwareModel.recordAt(0)
        const queryCount = softwareModel.manualCheckRequestCount
        const version = "2026.12.02-preview-with-long-version-and-build-metadata"
        verify(softwareModel.setRowUpdateEvidenceForTest(0, "可更新", "candidate", version))
        tryCompare(named("softwareRowCandidateVersion_0"), "text", version)
        const candidate = named("softwareRowCandidateVersion_0")
        const installed = named("softwareRowCurrentVersion_0")
        verify(candidate.truncated)
        compare(candidate.Accessible.name, version)
        verify(candidate.Accessible.description.includes("渠道候选"))
        compare(installed.Accessible.name, original.currentVersion)
        compare(installed.textFormat, Text.PlainText)
        compare(candidate.textFormat, Text.PlainText)
        compare(candidate.color.toString(), mainWindow.mint.toString())
        mouseMove(candidate, candidate.width / 2, candidate.height / 2)
        tryVerify(() => candidate.evidenceToolTip.visible, 1500,
                  "hovering the truncated version must reveal its full evidence")
        tryCompare(candidate.evidenceToolTip, "opacity", 1)
        compare(candidate.evidenceToolTip.text, version)
        compare(candidate.evidenceToolTip.contentItem.textFormat, Text.PlainText)
        verify(candidate.evidenceToolTip.width <= mainWindow.width - 32)
        if (uiCaptureDirectory.length > 0) {
            verify(waitForPolish(mainWindow.contentItem))
            const capture = grabImage(mainWindow.contentItem)
            compare(capture.width, mainWindow.width)
            capture.save(uiCaptureDirectory + "/inventory-long-candidate.png")
        }
        compare(softwareModel.manualCheckRequestCount, queryCount)
        compare(softwareModel.updateExecutionCallCount, 0)
        verify(softwareModel.setRowUpdateEvidenceForTest(0, "不可用", "unavailable", "不可用"))
        tryVerify(() => candidate.color.toString() === mainWindow.mutedInk.toString(),
                  1000, "an unavailable check must not retain candidate emphasis")
        verify(softwareModel.setRowUpdateEvidenceForTest(0, original.status,
                        original.coreUpdateStatus || "unknown", original.latestVersion))
    }

    function test_snapshot_export_captures_run_and_requires_privacy_confirmation() {
        softwareModel.setCompletedRunIdForTest("")
        openWorkbenchActions()
        const button = named("exportCompletedRunSnapshotButton")
        verify(!button.enabled,
               "snapshot export must stay disabled until a completed run exists")

        softwareModel.setCompletedRunIdForTest("run-fixture-001")
        tryCompare(button, "enabled", true)
        mouseClick(button)

        const privacyDialog = named("snapshotPrivacyDialog")
        tryCompare(privacyDialog, "visible", true)
        compare(mainWindow.snapshotExportExpectedRunId, "run-fixture-001",
                "the export flow must bind to the run visible when the user starts it")
        const privacyText = named("snapshotPrivacyDisclosure").text
        verify(privacyText.indexOf("安装路径") >= 0
               && privacyText.indexOf("Registry") >= 0,
               "the confirmation must disclose local paths and source addresses")
        verify(!named("snapshotFileDialog").visible,
               "a save location must not be requested before privacy confirmation")
    }

    function test_production_npm_identity_and_inventory_evidence_actions() {
        const requests = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.selectedRecord = Object.assign({}, softwareModel.recordAt(0), {identityManager:"npm"})
        verify(named("npmAuthorizationCard").visible)
        verify(!mainWindow.npmGlobalIdentity({identityManager:"pnpm"}))
        mainWindow.currentPageId = "software-list"
        const evidence = named("inventoryVersionEvidence")
        tryVerify(() => evidence.visible && evidence.height > 100)
        const action = named("inventoryEvidenceTab_3")
        verify(waitForPolish(mainWindow))
        tryVerify(() => action.visible && action.width > 50 && evidence.width > 300)
        revealInFlickable(action)
        tryVerify(() => pointerInputDriver.geometryFor(action).targetOwnsHit, 3000,
                  JSON.stringify(pointerInputDriver.geometryFor(action)))
        mouseClick(action)
        tryCompare(mainWindow, "detailTabIndex", 3)
        compare(softwareModel.manualCheckRequestCount, requests)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_npm_authorization_panel_shows_unapproved_target_without_querying() {
        compare(mainWindow.selectedRecord.identityManager, "npm-global")
        const card = named("npmAuthorizationCard")
        verify(card.visible, "selected npm instance should expose its query authorization state")
        verify(!named("miseUpdateCheckCard").visible,
               "a mise query action must not appear for a selected npm instance")
        const state = named("npmAuthorizationState")
        verify(state.text.indexOf("未授权") >= 0,
               "configured Registry must remain unknown until this instance is authorized")
        const grant = named("npmGrantAuthorizationButton")
        verify(grant.visible && grant.enabled,
               "an eligible unapproved instance should offer an explicit approval action")
        const query = named("npmCheckSingleInstanceButton")
        verify(!query.visible,
               "unapproved instances must not expose a query action")
    }

    function test_local_scan_diagnostics_explain_failures_from_both_pages() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        softwareModel.setLocalScanDiagnosticLinesForTest([
            "flatpak · 当前 PATH 中找不到本机命令", "Bun 全局安装目录缺少 package.json"
        ])
        const queryCount = softwareModel.manualCheckRequestCount
        const dialog = findChild(mainWindow, "localScanDiagnosticsDialog")
        verify(dialog)

        mouseClick(named("sidebarSourceDetailsLink"))
        tryCompare(dialog, "opened", true)
        const firstDiagnosis = findChild(dialog.contentItem, "localScanDiagnosticLine_0")
        verify(firstDiagnosis)
        compare(firstDiagnosis.text, "flatpak · 当前 PATH 中找不到本机命令")
        dialog.close()
        tryCompare(dialog, "visible", false)

        mouseClick(named("navItem_agents"))
        tryCompare(mainWindow, "currentPageId", "agents")
        const pill = named("routedPageStatusPill")
        verify(pill.label.includes("2 项"))
        pill.forceActiveFocus()
        keyClick(Qt.Key_Return)
        tryCompare(dialog, "opened", true)
        const secondDiagnosis = findChild(dialog.contentItem, "localScanDiagnosticLine_1")
        verify(secondDiagnosis)
        compare(secondDiagnosis.text, "Bun 全局安装目录缺少 package.json")
        compare(softwareModel.manualCheckRequestCount, queryCount)
        dialog.close()
        tryCompare(dialog, "visible", false)
    }

    function test_agent_cli_details_are_lazy_and_keep_selection_between_pages() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        const agentPage = named("agentCliPage")
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        compare(mainWindow.currentPageId, "workbench")
        compare(agentPage.records.length, 0, "workbench must not prepare hidden Agent PATH details")
        compare(softwareModel.agentCliInstancesReadCountForTest(), 0)

        mouseClick(named("navItem_agents"))
        tryCompare(agentPage, "visible", true)
        tryVerify(() => agentPage.records.length === 2)
        tryCompare(named("agentCliPageList"), "count", 2)
        softwareModel.setAgentCliInventoryCountLabelForTest("≥2")
        compare(agentPage.metricRows[0].value, "≥2")
        tryVerify(() => findVisualItem(mainWindow.contentItem,
                            "agentCliRowMouseArea_mise:project:claude-code") !== null)
        const result = pointerInputDriver.clickItemCenter(
            named("agentCliRowMouseArea_mise:project:claude-code"))
        verify(result.eventSent, JSON.stringify(result))
        tryCompare(mainWindow, "selectedAgentCliInstanceId", "mise:project:claude-code")
        mouseClick(named("agentCliTab_path"))
        tryCompare(agentPage, "activeTab", "path")

        mouseClick(named("navItem_workbench"))
        tryCompare(mainWindow, "currentPageId", "workbench")
        tryVerify(() => agentPage.records.length === 0)
        verify(waitForPolish(mainWindow))
        compare(mainWindow.selectedAgentCliInstanceId, "mise:project:claude-code")
        const priorReadCount = softwareModel.agentCliInstancesReadCountForTest()
        verify(priorReadCount > 0)
        const priorRunId = softwareModel.completedRunId
        softwareModel.setCompletedRunIdForTest("inventory-refreshed-with-agent-page-hidden")
        softwareModel.setCompletedRunIdForTest(priorRunId)
        verify(waitForPolish(mainWindow))
        compare(softwareModel.agentCliInstancesReadCountForTest(), priorReadCount)
        mouseClick(named("navItem_agents"))
        tryCompare(agentPage, "visible", true)
        tryVerify(() => agentPage.records.length === 2)
        compare(mainWindow.selectedAgentCliInstanceId, "mise:project:claude-code")
        compare(agentPage.activeTab, "path")
        verify(named("agentCliCompetingHits").text.includes("PATH #2"))
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_agent_cli_page_renders_instances_path_conflict_and_separate_versions() {
        const authorizationCalls = softwareModel.pacmanConfirmationCallCount
        const executions = softwareModel.updateExecutionCallCount
        const fakeExecutions = softwareModel.fakeExecutionCallCount
        compare(softwareModel.agentCliInstances.length, 2,
                "same-name manager installs must remain separate rows")

        mouseClick(named("navItem_agents"))
        tryCompare(named("agentCliPage"), "visible", true)
        const agentPage = named("agentCliPage")
        compare(named("agentCliPageList").count, 2)
        tryVerify(function() {
            return findVisualItem(mainWindow.contentItem,
                    "agentCliRow_npm:user:claude-code") !== null
                && findVisualItem(mainWindow.contentItem,
                    "agentCliRow_mise:project:claude-code") !== null
        }, 1000, "both Agent/CLI delegates must be materialized before reading their row state")
        verify(named("agentCliRow_npm:user:claude-code").visible)
        verify(named("agentCliRow_mise:project:claude-code").visible)

        tryVerify(function() {
            const row = named("agentCliRow_mise:project:claude-code")
            const mouseArea = named("agentCliRowMouseArea_mise:project:claude-code")
            return agentPage.width > mainWindow.width / 2
                && agentPage.height > mainWindow.height / 2
                && row.width > 0 && row.height > 0
                && mouseArea.width > 0 && mouseArea.height > 0
        }, 1000, "Agent/CLI page and row hit target must finish layout before pointer input; page=%1x%2"
            .arg(agentPage.width).arg(agentPage.height))
        const pointerResult = pointerInputDriver.clickItemCenter(
            named("agentCliRowMouseArea_mise:project:claude-code"))
        verify(pointerResult.eventSent,
               "Agent/CLI row pointer must hit its own QML MouseArea: " + JSON.stringify(pointerResult))
        tryCompare(mainWindow, "selectedAgentCliInstanceId", "mise:project:claude-code")
        verify(named("agentCliDetailsTitle").text.indexOf("Claude Code") >= 0)
        verify(named("agentCliInstanceIdentity").text.indexOf("管理器 mise") >= 0)
        compare(named("agentCliInstalledVersion").text, "1.0.21")
        compare(named("agentCliCandidateVersion").text, "未检查")
        compare(named("agentCliUpstreamLatestVersion").text, "未检查")
        verify(named("agentCliInstanceCandidateButton").visible,
               "the instance channel must stay visible when there is no publisher release action")
        verify(!named("agentCliPublisherReleaseButton").visible)
        verify(named("agentCliHistoricalSource").text.indexOf("历史安装来源未知") >= 0)
        verify(named("agentCliClassification").text.indexOf("Agent 类型未知") >= 0)
        mouseClick(named("agentCliTab_path"))
        tryVerify(function() { return named("agentCliPathTab").visible },
                  1000, "PATH evidence must be available on its own detail tab")
        verify(named("agentCliCompetingHits").text.indexOf("PATH #2") >= 0)
        verify(named("agentCliPathOwner").text.indexOf("其他实例") >= 0)
        verify(named("agentCliEffectiveVersion").text.indexOf("未探测") >= 0)
        verify(named("agentCliPathContextLabel").text.indexOf("隔离 PATH 夹具") >= 0)

        mouseClick(named("agentCliTab_topology"))
        tryVerify(function() { return named("agentCliTopologyTab").visible },
                  1000, "the topology tab should expose Core identity and command nodes")
        const agentCore = named("agentCliTopologyCore")
        compare(agentCore.badgeGlassEnabled, false,
                "homepage material calibration must not restyle the existing Agent page")
        verify(agentCore.glowArtworkSource.toString().endsWith("magic-cube-v3-reference-glow.png"),
               "the Agent page retains its original core artwork")
        verify(collectTexts(named("agentCliTopologyTab")).join(" ").indexOf(
                   "不代表依赖") >= 0)

        named("agentCliPage").filterManager = "mise"
        tryCompare(named("agentCliPageList"), "count", 1)
        named("agentCliPage").filterManager = ""
        tryCompare(named("agentCliPageList"), "count", 2)
        mouseClick(named("agentCliTab_plan"))
        verify(!named("agentCliGenerateReadOnlyPlanButton").enabled,
               "unsupported managers must not get a generic plan shortcut")
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")

        mouseClick(named("navMouseArea_software-list"))
        tryVerify(function() {
            return collectTexts(named("inventoryPageList")).join("\n").indexOf("渠道候选") >= 0
        }, 1000, "inventory version must be labeled as a channel candidate")
        compare(softwareModel.pacmanConfirmationCallCount, authorizationCalls)
        compare(softwareModel.updateExecutionCallCount, executions)
        compare(softwareModel.fakeExecutionCallCount, fakeExecutions)
    }

    function test_mise_check_targets_one_selected_tool_and_preserves_its_result_row() {
        const row = softwareModel.addMiseFixtureForTest(false, false)
        mainWindow.setSelected(row)
        compare(mainWindow.selectedRecord.identityManager, "mise")
        compare(mainWindow.selectedRecord.identityPackageId, "uv")

        const card = named("miseUpdateCheckCard")
        verify(card.visible, "the selected mise instance should expose its scoped check")
        verify(!named("npmAuthorizationCard").visible,
               "the mise action must not expose npm authorization controls")
        const button = named("miseCheckSingleInstanceButton")
        verify(revealInFlickable(button) !== null,
               "the selected-instance action must be reachable through its detail scroller")
        verify(button.visible && button.enabled,
               "one complete mise instance with an explicit config source should be selectable")
        tryVerify(function() {
            return pointerInputDriver.geometryFor(button).targetOwnsHit
        }, 1000, "the mise button's production layout must own its actual pointer hit")
        verify(button.width > 0 && button.height > 0)
        const buttonPosition = button.mapToItem(mainWindow.contentItem, 0, 0)
        verify(buttonPosition.x >= 0 && buttonPosition.y >= 0
               && buttonPosition.x + button.width <= mainWindow.width
               && buttonPosition.y + button.height <= mainWindow.height,
               "mise button must be within the test window: %1,%2 %3x%4 in %5x%6"
                   .arg(buttonPosition.x).arg(buttonPosition.y).arg(button.width)
                   .arg(button.height).arg(mainWindow.width).arg(mainWindow.height))
        compare(mainWindow.miseCheckEligibility(mainWindow.selectedRecord,
                                                 mainWindow.selectedInstances), "")

        const selectedId = mainWindow.selectedRecord.instanceId
        observedMiseButton = button
        let previousMiseGeometry = null
        let stableMiseGeometrySamples = 0
        tryVerify(function() {
            const current = pointerInputDriver.geometryFor(button)
            const unchanged = previousMiseGeometry
                    && Math.abs(current.itemX - previousMiseGeometry.itemX) < 0.01
                    && Math.abs(current.itemY - previousMiseGeometry.itemY) < 0.01
                    && current.itemWidth === previousMiseGeometry.itemWidth
                    && current.itemHeight === previousMiseGeometry.itemHeight
            stableMiseGeometrySamples = current.targetOwnsHit && unchanged
                    ? stableMiseGeometrySamples + 1 : 0
            previousMiseGeometry = current
            return stableMiseGeometrySamples >= 2
        }, 1000, "the detail panel and mise button must finish animating before pointer input")
        const miseInput = pointerInputDriver.clickItemCenter(button)
        verify(miseInput.eventSent,
               "the actual pointer driver must deliver the mise action to its own hit target")
        tryCompare(testCase, "miseButtonClickedCount", 1, 1000)
        tryVerify(function() { return mainWindow.miseUpdateCheckMessage.length > 0 }, 1000,
                  "the mise button should invoke the selected-instance check handler")
        tryCompare(softwareModel, "scanRunning", false)
        compare(mainWindow.miseUpdateCheckMessage, "只读检查已完成；结果仅对应当前所选工具。",
                "the test runner should accept the exact selected tool")
        compare(softwareModel.miseCheckCallCountForTest(), 1)
        compare(softwareModel.miseToolsRequestedForTest().join(","), "uv",
                "only the selected tool name should be passed to the mise query")
        compare(mainWindow.selectedRecord.instanceId, selectedId,
                "the inventory refresh must retain the selected installation instance")
        compare(mainWindow.selectedRecord.coreUpdateStatus, "candidate")
        compare(mainWindow.selectedRecord.latestVersion, "0.13.6")
        verify(named("miseUpdateCheckState").text.indexOf("0.13.6") >= 0
               && named("miseUpdateCheckState").text.indexOf("来源时效 未知") >= 0,
               "the selected row should display its candidate and unknown source freshness")
        verify(named("miseUpdateCheckMessage").text.indexOf("已完成") >= 0,
               "the UI should report the completed read-only query")
    }

    function test_mise_check_refuses_missing_source_and_allows_multi_version_tool_instances() {
        let row = softwareModel.addMiseFixtureForTest(false, true)
        mainWindow.setSelected(row)
        let button = named("miseCheckSingleInstanceButton")
        verify(button.visible && !button.enabled,
               "a missing mise config source must disable the query")
        verify(named("miseUpdateCheckState").text.indexOf("配置来源") >= 0,
               "the disabled state should explain the missing source evidence")

        softwareModel.clearMiseFixturesForTest()
        row = softwareModel.addMiseFixtureForTest(true, false)
        mainWindow.setSelected(row)
        button = named("miseCheckSingleInstanceButton")
        compare(mainWindow.selectedInstances.length, 2)
        verify(button.visible && button.enabled,
               "several installed versions of one mise tool are queried once for the whole tool")
        compare(named("miseUpdateCheckState").text.indexOf("多个安装实例"), -1,
                "a multi-version mise tool must not be reported as an ambiguous selection")
        compare(softwareModel.miseCheckCallCountForTest(), 0,
                "the missing-source fixture must not issue a mise query")
    }

    function test_uv_check_targets_one_selected_tool_and_displays_observed_source() {
        const row = softwareModel.addUvFixtureForTest(false, false)
        const fixture = softwareModel.recordAt(row)
        const selectedId = fixture.instanceId
        compare(fixture.softwareId, "uv:browser-use")
        compare(fixture.identityManager, "uv")
        compare(fixture.identityPackageId, "browser-use")
        compare(selectedId, "uv:user:browser-use:0.13.11")
        compare(softwareModel.instancesForSoftwareId(fixture.softwareId).length, 1)
        let matchingIds = 0
        for (let index = 0; index < softwareModel.visibleCount; ++index) {
            if (softwareModel.recordAt(index).instanceId === selectedId)
                ++matchingIds
        }
        compare(matchingIds, 1, "the fixture must contain exactly one row with the target instance ID")

        mainWindow.close()
        mainWindow.destroy()
        mainWindow = mainWindowComponent.createObject(null)
        verify(mainWindow !== null, "Main should load with the uv instance already present")
        mainWindow.show()
        tryCompare(mainWindow, "visible", true)
        tryVerify(function() {
            return softwareModel.visibleCount > row
                && softwareModel.recordAt(row).instanceId === selectedId
        }, 1000, "wait for the loaded model to contain the exact uv instance")
        mainWindow.setSelected(row)
        tryVerify(function() {
            return mainWindow.selectedRecord.instanceId === selectedId
                && mainWindow.selectedRecord.identityManager === "uv"
                && mainWindow.selectedRecord.identityPackageId === "browser-use"
        }, 1000, "the exact uv instance must be selected before pointer input")

        softwareModel.refreshUvRowsForTest()
        tryVerify(function() {
            return mainWindow.selectedRecord.instanceId === selectedId
                && mainWindow.selectedIndex === 0
        }, 1000, "a model reset/reorder must restore selection by instance ID")
        compare(mainWindow.selectedInstances.length, 1)
        compare(softwareModel.visibleCount, 6,
                "the interaction fixture has five unrelated instances plus the exact uv target")
        compare(softwareModel.uvModelResetCount, 1,
                "record the model refresh generation before pointer input")

        const card = named("uvUpdateCheckCard")
        verify(card.visible, "the selected standalone uv instance should expose its check")
        verify(!named("miseUpdateCheckCard").visible,
               "a uv-managed tool must not expose the mise action")
        verify(!named("npmAuthorizationCard").visible,
               "the uv action must not expose npm authorization controls")
        const button = named("uvCheckSingleInstanceButton")
        verify(button.visible && button.enabled,
               "one unconstrained uv instance should allow an explicit read-only check")
        const detailScrollForGeometry = named("detailContentScroll")
        const detailColumn = named("detailContentColumn")
        tryVerify(function() {
            return detailColumn.implicitHeight > 0
                    && detailScrollForGeometry.contentHeight === detailColumn.implicitHeight
        }, 1000, "the production layout update must publish the laid out scroll height")
        const visibleContent = (detailColumn.children || []).filter(item => item.visible && item.height > 0)
        for (let index = 1; index < visibleContent.length; ++index) {
            verify(visibleContent[index].y >= visibleContent[index - 1].y
                   + visibleContent[index - 1].height,
                   "visible detail sections must stack vertically without overlap")
        }
        observedUvButton = button

        // Exercise the compact mapped geometry observed after Wayland configure.
        // The previous QML TestCase helper retained two independent top-level windows;
        // this makes the target item's owning window and its fresh geometry explicit.
        const wideGeometry = pointerInputDriver.geometryFor(button)
        compare(wideGeometry.windowObjectName, "mainWindow",
                "pointer input must be routed to the actual Main ApplicationWindow")
        verify(wideGeometry.valid && wideGeometry.visible && wideGeometry.enabled
               && wideGeometry.targetOwnsHit,
               "wide-layout button geometry/hit test: %1,%2 %3x%4 in %5x%6; hit=%7 (%8)"
                   .arg(wideGeometry.itemX).arg(wideGeometry.itemY)
                   .arg(wideGeometry.itemWidth).arg(wideGeometry.itemHeight)
                   .arg(wideGeometry.windowWidth).arg(wideGeometry.windowHeight)
                   .arg(wideGeometry.deepestHitObjectName).arg(wideGeometry.deepestHitType)
                   + " hitPath=" + wideGeometry.hitPath
                   + " targetPath=" + wideGeometry.targetPath)
        mainWindow.width = 941
        mainWindow.height = 508
        tryCompare(mainWindow, "width", 941)
        tryCompare(mainWindow, "height", 508)
        verify(revealInFlickable(button) !== null,
               "the selected uv action must stay reachable after the responsive resize")

        let previousGeometry = null
        let stableSamples = 0
        let readyGeometry = null
        tryVerify(function() {
            const current = pointerInputDriver.geometryFor(button)
            const validHit = current.valid && current.visible && current.enabled
                    && current.targetOwnsHit
            const unchanged = previousGeometry
                    && current.windowWidth === previousGeometry.windowWidth
                    && current.windowHeight === previousGeometry.windowHeight
                    && current.devicePixelRatio === previousGeometry.devicePixelRatio
                    && Math.abs(current.itemX - previousGeometry.itemX) < 0.01
                    && Math.abs(current.itemY - previousGeometry.itemY) < 0.01
                    && current.itemWidth === previousGeometry.itemWidth
                    && current.itemHeight === previousGeometry.itemHeight
            stableSamples = validHit && unchanged ? stableSamples + 1 : 0
            previousGeometry = current
            readyGeometry = current
            return stableSamples >= 2
                    && mainWindow.selectedRecord.instanceId === selectedId
                    && softwareModel.uvModelResetCount === 1
        }, 1500, "the resized detail button must settle above the compact software table")

        verify(Math.abs(readyGeometry.itemX - wideGeometry.itemX) > 0.5
               || Math.abs(readyGeometry.itemY - wideGeometry.itemY) > 0.5,
               "the fixture must move the button and then remeasure it: before=%1,%2 after=%3,%4"
                   .arg(wideGeometry.itemX).arg(wideGeometry.itemY)
                   .arg(readyGeometry.itemX).arg(readyGeometry.itemY))
        compare(readyGeometry.windowWidth, 941)
        compare(readyGeometry.windowHeight, 508)
        pointerInputDriver.reportGeometryTransition(wideGeometry, readyGeometry,
                selectedId, softwareModel.visibleCount, softwareModel.uvModelResetCount)

        const otherLatestVersions = ({})
        for (let index = 0; index < softwareModel.visibleCount; ++index) {
            const record = softwareModel.recordAt(index)
            if (record.instanceId !== selectedId)
                otherLatestVersions[record.instanceId] = record.latestVersion
        }
        compare(softwareModel.uvCheckEntryCountForTest(), 0)
        compare(softwareModel.uvFakeRunnerCallCountForTest(), 0)

        const click = pointerInputDriver.clickItemCenter(button)
        verify(click.eventSent,
               "send one fresh QWindow-local logical-coordinate click only after hit test: %1,%2 %3x%4 window=%5x%6 dpr=%7 deepest=%8 (%9)"
                   .arg(click.centerWindowX).arg(click.centerWindowY)
                   .arg(click.itemWidth).arg(click.itemHeight)
                   .arg(click.windowWidth).arg(click.windowHeight)
                   .arg(click.devicePixelRatio)
                   .arg(click.deepestHitObjectName).arg(click.deepestHitType))
        compare(uvButtonClickedCount, 1,
                "the actual QML Button.onClicked signal must fire exactly once")
        compare(softwareModel.uvCheckEntryCountForTest(), 1,
                "the QML handler must reach the C++ check entry exactly once")
        compare(softwareModel.uvFakeRunnerCallCountForTest(), 1,
                "the valid selected instance must reach the fake runner exactly once")
        tryVerify(function() { return softwareModel.uvCheckCallCountForTest() === 1 },
                  1000, "the selected-instance click should reach the uv query action")
        tryCompare(softwareModel, "scanRunning", false)
        compare(softwareModel.uvToolsRequestedForTest().join(","), "browser-use",
                "only the selected uv tool name should be sent to the query")
        compare(mainWindow.selectedRecord.instanceId, selectedId,
                "the result must remain attached to the same installation instance")
        compare(mainWindow.selectedRecord.currentVersion, "0.13.11")
        compare(mainWindow.selectedRecord.latestVersion, "0.13.14")
        compare(mainWindow.selectedRecord.coreUpdateStatus, "candidate")
        compare(mainWindow.selectedRecord.updateFreshness, "unknown")
        let unchangedOtherInstances = 0
        for (let index = 0; index < softwareModel.visibleCount; ++index) {
            const record = softwareModel.recordAt(index)
            if (record.instanceId === selectedId)
                continue
            compare(record.latestVersion, otherLatestVersions[record.instanceId],
                    "a click for the selected uv instance must not update any other row")
            ++unchangedOtherInstances
        }
        compare(unchangedOtherInstances, 5)
        verify(named("uvUpdateCheckState").text.indexOf("0.13.14") >= 0
               && named("uvUpdateCheckState").text.indexOf("PyPI") >= 0
               && named("uvUpdateCheckState").text.indexOf("时效 未知") >= 0
               && named("uvUpdateCheckState").text.indexOf("历史安装来源未知") >= 0,
               "the candidate must remain point-in-time evidence with unknown freshness and install origin")
        verify(named("uvUpdateSource").text.indexOf("https://pypi.org/simple") >= 0
               && named("uvUpdateSource").text.indexOf("历史安装来源 未知") >= 0,
               "the detail card should show the precise query URI and unknown historical origin")
        verify(named("uvUpdateCheckTimestamp").text.indexOf("2026-11-04T09:15:00.000Z") >= 0,
               "the detail card should show when the candidate was observed")
        verify(mainWindow.uvUpdateCheckMessage.indexOf("检查流程已结束") >= 0,
               "the user should see that the selected-tool read-only check finished")
    }

    function test_uv_check_refuses_stale_instance_and_manager_mismatch_without_dispatch() {
        let row = softwareModel.addUvFixtureForTest(false, false)
        mainWindow.setSelected(row)
        let selectedId = mainWindow.selectedRecord.instanceId
        let button = named("uvCheckSingleInstanceButton")
        observedUvButton = button

        softwareModel.setUvFixtureManagerForTest("mise")
        tryVerify(function() {
            return mainWindow.selectedRecord.instanceId === selectedId
                    && mainWindow.selectedRecord.identityManager === "mise"
        }, 1000, "the fixture must expose a stable ID with a mismatched manager identity")
        verify(!button.visible,
               "a source/manager identity mismatch must hide the uv action")
        verify(!pointerInputDriver.clickItemCenter(button).eventSent,
               "the test driver must not send input to a hidden action")
        compare(uvButtonClickedCount, 0)
        compare(softwareModel.uvCheckEntryCountForTest(), 0)
        compare(softwareModel.uvFakeRunnerCallCountForTest(), 0)

        softwareModel.clearUvFixturesForTest()
        row = softwareModel.addUvFixtureForTest(false, false)
        mainWindow.setSelected(row)
        selectedId = mainWindow.selectedRecord.instanceId
        button = named("uvCheckSingleInstanceButton")
        observedUvButton = button
        softwareModel.setUvFixtureInstanceIdForTest("uv:user:browser-use:stale")
        tryVerify(function() {
            return mainWindow.selectedRecord.instanceId !== selectedId
        }, 1000, "removing the selected instance ID must invalidate the current selection")
        verify(!button.visible,
               "a stale instance selection must not leave an actionable uv check")
        verify(!pointerInputDriver.clickItemCenter(button).eventSent,
               "the stale selection must not receive pointer input")
        compare(uvButtonClickedCount, 0)
        compare(softwareModel.uvCheckEntryCountForTest(), 0)
        compare(softwareModel.uvFakeRunnerCallCountForTest(), 0)
    }

    function test_uv_check_refuses_version_pins_and_allows_multi_version_tool_instances() {
        let row = softwareModel.addUvFixtureForTest(false, true)
        mainWindow.setSelected(row)
        let button = named("uvCheckSingleInstanceButton")
        verify(button.visible && !button.enabled,
               "an explicit installed-version constraint must disable the candidate query")
        verify(named("uvUpdateCheckState").text.indexOf("版本约束") >= 0,
               "the disabled pinned state should explain why no query will run")

        softwareModel.clearUvFixturesForTest()
        row = softwareModel.addUvFixtureForTest(true, false)
        mainWindow.setSelected(row)
        button = named("uvCheckSingleInstanceButton")
        compare(mainWindow.selectedInstances.length, 2)
        verify(button.visible && button.enabled,
               "several installed versions of one uv tool are queried once for the whole tool")
        compare(named("uvUpdateCheckState").text.indexOf("多个安装实例"), -1,
                "a multi-version uv tool must not be reported as an ambiguous selection")
        compare(softwareModel.uvCheckCallCountForTest(), 0,
                "pinned selections must issue no uv query")
    }

    function test_npm_authorization_mutations_pause_while_scan_is_running() {
        const grant = named("npmGrantAuthorizationButton")
        verify(grant.visible && grant.enabled)

        softwareModel.setScanRunningForTest(true)
        tryCompare(grant, "enabled", false)

        npmAuthorizationStore.setAuthorizedForTest(true)
        const revoke = named("npmRevokeAuthorizationButton")
        const query = named("npmCheckSingleInstanceButton")
        verify(revoke.visible && !revoke.enabled,
               "a running query must not race with revocation of its captured grant")
        verify(query.visible && !query.enabled,
               "a running scan must not start a second instance query")
        const notice = named("npmAuthorizationConcurrencyNotice")
        verify(notice.visible
               && notice.text.indexOf("可取消后续只读请求") >= 0
               && notice.text.indexOf("已发出的请求会完成") >= 0
               && notice.text.indexOf("之后的扫描") >= 0,
               "the UI must explain cancellation and keep revocation scoped to later scans")
        const cancelButton = named("npmPipxUpdateCheckButton")
        verify(cancelButton.enabled && cancelButton.text === "取消检查",
               "an active update scan exposes an explicit cancel action")
        mouseClick(cancelButton)
        tryCompare(softwareModel, "scanCancelRequested", true)
        tryCompare(cancelButton, "text", "正在取消…")
        verify(!cancelButton.enabled
               && notice.text.indexOf("后续请求将停止") >= 0,
               "after cancellation the UI prevents duplicate requests and reports the in-flight boundary")

        softwareModel.setScanRunningForTest(false)
        tryCompare(softwareModel, "scanCancelRequested", false)
        softwareModel.setScanRunningForTest(true)
        verify(cancelButton.enabled && cancelButton.text === "取消检查"
               && !softwareModel.scanCancelRequested,
               "a subsequent update scan starts with a clear cancellation state")
    }

    function test_update_check_summary_keeps_candidate_unknown_and_cancelled_counts_separate() {
        const summary = mainWindow.updateCheckSummaryForInstances([
            { coreUpdateStatus: "candidate" },
            { coreUpdateStatus: "no_candidate" },
            { coreUpdateStatus: "up_to_date" },
            { coreUpdateStatus: "observed_revision_matches" },
            { coreUpdateStatus: "unavailable" },
            { coreUpdateStatus: "unknown", updateCheckReason: "cancelled" },
            { coreUpdateStatus: "unknown", updateCheckReason: "unspecified" }
        ])
        compare(summary, "7 个实例 · 候选 1 · 无候选 1 · 渠道最新 1 · 修订一致 1 · 不可用 1 · 已取消 1 · 未检查 1")
        compare(mainWindow.comparisonFieldValue(
                    { updateCheckReason: "cancelled" }, "updateCheckReason"), "检查已取消")
        compare(mainWindow.detailUpdateStatusKind(
                    { coreUpdateStatus: "unknown", latestVersion: "未检查", status: "未检查" }),
                "unknown")
        compare(mainWindow.detailUpdateStatusKind(
                    { coreUpdateStatus: "candidate", latestVersion: "1.2.3", status: "可更新" }),
                "candidate")
        compare(mainWindow.detailUpdateStatusKind(
                    { coreUpdateStatus: "up_to_date", latestVersion: "1.2.3", status: "最新" }),
                "positive")
        compare(mainWindow.detailUpdateStatusKind(
                    { coreUpdateStatus: "cancelled", latestVersion: "1.2.3", status: "最新" }),
                "unknown", "an old display label must not override cancellation")
        compare(mainWindow.detailUpdateStatusKind(
                    { coreUpdateStatus: "unavailable", latestVersion: "1.2.3", status: "最新" }),
                "caution", "an old display label must not override source failure")
        compare(mainWindow.updateCheckSummaryForInstances([
                    { coreUpdateStatus: "cancelled" }]), "1 个实例 · 已取消 1")
    }

    function test_homepage_candidate_metric_shows_scan_state_before_current_results_exist() {
        const previousRunId = softwareModel.completedRunId
        const previousScanRunning = softwareModel.scanRunning
        const previousVisualReference = softwareModel.visualReferenceMode
        const previousWidth = mainWindow.width
        const previousHeight = mainWindow.height
        try {
            mainWindow.width = 1672
            mainWindow.height = 941
            softwareModel.setVisualReferenceForTest(false)
            softwareModel.setScanRunningForTest(false)
            softwareModel.setCompletedRunIdForTest("")
            compare(named("workbenchOverviewValue_1").text, "未知",
                    "an empty model without a completed run is not evidence of zero candidates")
            compare(named("topSummaryTitle_2").text, "更新候选",
                    "the top summary must describe the same update-candidate evidence")
            compare(named("topSummaryValue_2").text, "未知",
                    "the top summary must not turn unqueried instances into zero candidates")

            softwareModel.setScanRunningForTest(true)
            tryCompare(named("workbenchOverviewValue_1"), "text", "扫描中")
            tryCompare(named("topSummaryValue_2"), "text", "扫描中")
            softwareModel.setCompletedRunIdForTest("previous-completed-run")
            tryCompare(named("workbenchOverviewValue_1"), "text", "刷新中")
            tryCompare(named("topSummaryValue_2"), "text", "刷新中")
        } finally {
            softwareModel.setScanRunningForTest(false)
            softwareModel.setCompletedRunIdForTest(previousRunId)
            softwareModel.setVisualReferenceForTest(previousVisualReference)
            mainWindow.width = previousWidth
            mainWindow.height = previousHeight
            if (previousScanRunning)
                softwareModel.setScanRunningForTest(true)
        }
    }

    function test_reduced_motion_control_is_hidden_in_visual_reference_mode() {
        compare(mainWindow.visualReferenceMode, false)
        verify(named("sidebarHealthTitle").visible)
        verify(findVisualItem(mainWindow.contentItem, "normalMotionToggle") === null,
               "the sidebar health card must not duplicate the reduced-motion control")

        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        tryCompare(named("sidebarHealthTitle"), "visible", false)
    }

    function test_source_filter_content_remains_drawable_after_resizing_and_filtering() {
        const queries = softwareModel.manualCheckRequestCount
        const sizes = [
            { width: 1672, height: 941, filter: 0 },
            { width: 900, height: 600, filter: 0 },
            { width: 900, height: 600, filter: 3 },
            { width: 1280, height: 720, filter: 8 },
            { width: 1672, height: 941, filter: 0 }
        ]
        const button = named("additionalSourceFilterButton")
        const label = named("additionalSourceFilterLabel")
        for (const size of sizes) {
            mainWindow.width = size.width
            mainWindow.height = size.height
            softwareModel.setFilterMode(size.filter)
            tryCompare(mainWindow.contentItem, "width", size.width)
            tryCompare(mainWindow.contentItem, "height", size.height)
            verify(waitForPolish(mainWindow.contentItem))
            if (label.visible) {
                compare(label.text, button.text)
                verify(label.height >= label.implicitHeight,
                       "Material padding must not collapse the actual source-label glyph area")
                verify(label.width > 0)
                if (size.width === 900 && size.filter === 0) {
                    compare(label.text, "筛选 ▾")
                    verify(label.width >= label.implicitWidth)
                }
            } else {
                verify(named("additionalSourceFilterDots").visible)
            }
            mouseClick(button)
            tryCompare(named("additionalSourceFilterMenu"), "visible", true)
            keyClick(Qt.Key_Escape)
            tryCompare(named("additionalSourceFilterMenu"), "visible", false)
        }
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, 0)
        softwareModel.setFilterMode(0)
    }

    function test_reference_status_chips_do_not_borrow_production_unknown_state() {
        const queries = softwareModel.manualCheckRequestCount
        verify(softwareModel.setRowUpdateEvidenceForTest(0, "可更新", "unknown", "1.0.32"))
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        tryCompare(named("softwareRowStatusLabel_0"), "text", "可更新")
        compare(named("softwareRowStatusChip_0").stateKind, "positive",
                "the explicit composition fixture must use its own declared status")
        compare(named("softwareRowStatusChip_0").color, Qt.color("#ddf6eb"))
        compare(named("softwareRowStatusDot_0").visible, true)
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)
        verify(softwareModel.setRowUpdateEvidenceForTest(0, "未检查", "unknown", "未检查"))
        tryCompare(named("softwareRowStatusLabel_0"), "text", "未检查")
        compare(named("softwareRowStatusChip_0").stateKind, "unchecked",
                "reference presentation must not turn real unchecked evidence positive")
        compare(named("softwareRowStatusDot_0").visible, false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_visual_reference_subtitle_matches_v30_master() {
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        compare(named("pageSubtitle").text,
                "连接 Linux 全生态 · 掌控每一个软件的版本轨迹")
    }

    function test_wide_homepage_overview_metrics_match_approved_columns() {
        mainWindow.width = 1672
        mainWindow.height = 941
        verify(named("additionalSourceFilterButton").visible,
               "production source filtering remains connected")
        compare(named("additionalSourceFilterButton").text, "···",
                "the wide production filter uses the approved ellipsis affordance")
        const toolbar = named("softwareFilterFlow")
        const columnsButton = named("softwareColumnSettingsButton")
        tryVerify(() => Math.abs(columnsButton.mapToItem(toolbar, 0, 0).x
                     + columnsButton.width - toolbar.width) <= 1, 2000,
                  "wide production sort/view/column controls must stay aligned to the toolbar right edge")
        compare(named("additionalSourceFilterButton").width, 32,
                "an inactive source filter must keep the compact ellipsis silhouette")
        verify(named("additionalSourceFilterDots").visible)
        const beforeMenuQueries = softwareModel.manualCheckRequestCount
        mouseClick(named("additionalSourceFilterButton"))
        tryCompare(named("additionalSourceFilterMenu"), "visible", true)
        named("additionalSourceFilterMenu").close()
        compare(softwareModel.manualCheckRequestCount, beforeMenuQueries,
                "the vector ellipsis opens source filtering without starting queries")
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        compare(named("softwareFilterButton_0").background.radius, 14,
                "homepage filter chips should keep the approved capsule silhouette")
        const visualReferenceMore = named("softwareFilterButton_-2")
        verify(visualReferenceMore !== null,
               "the approved wide toolbar includes its ellipsis slot")
        verify(visualReferenceMore.visible)
        verify(!visualReferenceMore.enabled,
               "the synthetic reference ellipsis must not claim production behavior")
        compare(visualReferenceMore.width, 32)
        compare(named("softwareFilterButton_0").width, 128)
        compare(named("softwareFilterButton_-1").width, 103)
        compare(named("softwareFilterButton_-3").width, 110)
        compare(named("softwareFilterButton_-4").width, 122)
        compare(named("softwareFilterButton_-5").width, 112)
        compare(named("softwareFilterButton_-6").width, 117)
        compare(named("softwareFilterButton_-7").width, 121)
        verify(named("softwareCategoryIcon_0").visible)
        verify(named("softwareCategoryIcon_-1").visible)
        verify(named("softwareCategoryIcon_-3").visible)
        verify(named("softwareCategoryIcon_-4").visible)
        const referenceGlyphs = { "0": "all", "-1": "updates", "-3": "cli", "-4": "system", "-5": "system", "-6": "system", "-7": "desktop" }
        for (const filter of [0, -1, -3, -4, -5, -6, -7]) {
            const vector = named("softwareCategoryVector_" + filter)
            verify(vector.vectorPath.length > 0,
                   "visible category icons need an actual native path: " + filter)
            compare(vector.glyphId, referenceGlyphs[filter],
                    "approved reference chip " + filter + " must use its own category mark")
        }
        verify(named("softwareCategoryVector_0").glyphId !== named("softwareCategoryVector_-7").glyphId,
               "all-software and desktop-app chips must not share one glyph")
        verify(!named("softwareCategoryIcon_-2").visible,
               "the ellipsis slot must remain an ellipsis rather than a fabricated category")
        verify(named("visualReferenceToolbarSpacer").visible)
        compare(named("softwareFilterFlow").spacing, 11)
        compare(named("visualReferenceToolbarSpacer").width, 37)
        compare(named("softwareSortButton").width, 154,
                "the wide reference sort control matches the approved column")
        compare(named("softwareListModeButton").width, 40)
        compare(named("softwareGridModeButton").width, 40)
        compare(named("softwareColumnSettingsButton").width, 88)
        verify(named("softwareListModeGlyph").width > 0)
        verify(named("softwareGridModeGlyph").width > 0)

        const valueStarts = [296, 405, 492, 592]
        const separatorStarts = [382, 469, 568]
        for (let i = 0; i < valueStarts.length; ++i) {
            const value = named("workbenchOverviewValue_" + i)
            const position = value.mapToItem(mainWindow.contentItem, 0, 0)
            compare(Math.round(position.x), valueStarts[i],
                    "wide overview value " + i + " should align with the approved reference")
        }
        for (let i = 0; i < separatorStarts.length; ++i) {
            const separator = named("workbenchOverviewSeparator_" + (i + 1))
            const position = separator.mapToItem(mainWindow.contentItem, 0, 0)
            compare(Math.round(position.x), separatorStarts[i],
                    "wide overview divider " + i + " should align with the approved reference")
        }

        const topSummary = named("workbenchTopSummaryPanel")
        const topSummaryPosition = topSummary.mapToItem(mainWindow.contentItem, 0, 0)
        compare(Math.round(topSummaryPosition.x), 1082)
        compare(topSummary.width, 478)
        const topActions = named("workbenchTopActions")
        const topActionsPosition = topActions.mapToItem(mainWindow.contentItem, 0, 0)
        compare(Math.round(topActionsPosition.x), 1572)
        compare(topActions.width, 84)
        const notificationsButton = named("workbenchHeaderActionButton")
        const notificationsPosition = notificationsButton.mapToItem(mainWindow.contentItem, 0, 0)
        compare(Math.round(notificationsPosition.x), 1612)
        compare(notificationsButton.width, 44)
        compare(notificationsButton.height, 44)
        verify(notificationsButton.visible)
        compare(notificationsButton.Accessible.name, "通知历史")

        const insights = named("workbenchOverviewInsightsButton")
        verify(insights.visible,
               "the wide reference layout includes an overview-to-insights affordance")
        compare(insights.Accessible.name, "打开系统洞察")
        mouseClick(insights)
        tryCompare(mainWindow, "currentPageId", "insights")
    }

    function test_workbench_notification_entry_opens_existing_history_without_checking() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        const historyCount = softwareModel.notificationHistoryTotalCount
        mainWindow.reducedMotion = true
        for (const size of [[1672, 941], [1280, 720], [900, 600], [941, 508], [640, 480]]) {
            resizeMainWindowToActual(size[0], size[1])
            mainWindow.currentPageId = "workbench"
            const entry = named("workbenchHeaderActionButton")
            const dialog = named("notificationHistoryDialog")
            verify(entry.visible && entry.enabled)
            compare(entry.Accessible.name, "通知历史")
            let clicks = 0
            const clicked = function() { ++clicks }
            entry.clicked.connect(clicked)
            entry.forceActiveFocus()
            tryCompare(entry, "activeFocus", true)
            keyClick(Qt.Key_Space)
            compare(clicks, 1)
            entry.clicked.disconnect(clicked)
            tryCompare(dialog, "visible", true)
            tryCompare(dialog, "opened", true)
            compare(named("notificationHistoryEnterOpacity").duration, 0)
            verify(waitForPolish(mainWindow))
            verify(dialog.x >= 0 && dialog.y >= 0
                   && dialog.x + dialog.width <= mainWindow.width
                   && dialog.y + dialog.height <= mainWindow.height)
            verify(named("notificationHistoryList").height > 0,
                   "the existing event history must retain a visible list viewport")
            const softwareFilter = named("notificationSoftwareFilter")
            softwareFilter.forceActiveFocus()
            tryCompare(softwareFilter, "activeFocus", true)
            verify(waitForPolish(mainWindow))
            const filterView = named("notificationFiltersViewport")
            const filterAt = softwareFilter.mapToItem(filterView, 0, 0)
            verify(filterAt.y >= 0 && filterAt.y + softwareFilter.height <= filterView.height,
                   "keyboard focus must reveal filters inside the allocated scrolling area")
            if (uiCaptureDirectory.length)
                captureMainWindow("notification-history-" + size[0] + "x" + size[1] + ".png")
            const close = dialog.standardButton(Dialog.Close)
            verify(close !== null)
            compare(close.text, "关闭")
            const closeAt = close.mapToItem(mainWindow.contentItem, 0, 0)
            const list = named("notificationHistoryList")
            const listAt = list.mapToItem(mainWindow.contentItem, 0, 0)
            verify(closeAt.x >= 0 && closeAt.y >= 0
                   && closeAt.x + close.width <= mainWindow.width
                   && closeAt.y + close.height <= mainWindow.height)
            console.info("NOTIFICATION_HISTORY_GEOMETRY", JSON.stringify({
                size: size, popup: [dialog.x, dialog.y, dialog.width, dialog.height],
                contentHeight: dialog.contentItem.height,
                filtersHeight: named("notificationFiltersViewport").height,
                listTop: listAt.y, listHeight: list.height, closeTop: closeAt.y
            }))
            verify(listAt.y >= dialog.y && listAt.y + list.height <= closeAt.y,
                   "the event viewport must remain above the fixed close action")
            close.forceActiveFocus()
            tryCompare(close, "activeFocus", true)
            keyClick(Qt.Key_Space)
            tryCompare(dialog, "visible", false)
            compare(softwareModel.notificationHistoryTotalCount, historyCount)
        }
        // Other pages retain their existing return-to-workbench action.
        mainWindow.currentPageId = "settings"
        const home = named("workbenchHeaderActionButton")
        verify(home.visible)
        compare(home.Accessible.name, "返回工作台")
        home.forceActiveFocus()
        tryCompare(home, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(mainWindow, "currentPageId", "workbench")
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_wide_inventory_columns_align_with_approved_reference() {
        mainWindow.width = 1672
        mainWindow.height = 941
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        verify(waitForPolish(mainWindow.contentItem))

        const expectedTextStarts = [356, 566, 687, 813, 956, 1099, 1240, 1348, 1490]
        for (let i = 0; i < expectedTextStarts.length; ++i) {
            const header = named("softwareColumnHeader_" + i)
            verify(header !== null && header.visible,
                   "approved list column " + i + " should be visible at 1672px")
            const position = header.mapToItem(mainWindow.contentItem, 0, 0)
            const textStart = Math.round(position.x + (i === 0 ? header.leftPadding : 0))
            verify(Math.abs(textStart - expectedTextStarts[i]) <= 4,
                   "column " + i + " should align with the approved header start: expected "
                       + expectedTextStarts[i] + ", got " + textStart)
        }
        compare(named("softwareRowName_0").font.pixelSize, 13,
                "wide inventory names should use the approved compact row typography")
    }

    function test_homepage_semantic_filters_use_core_evidence() {
        mainWindow.width = 1672
        mainWindow.height = 941
        const fixture = softwareModel.installHomepageCategoryFixtureForE2e()
        compare(fixture.candidateCount, 1,
                "candidate pill count comes from the matching Core status")
        compare(fixture.cliCount, 1,
                "CLI classification requires observed executable metadata")
        compare(fixture.systemCount, 1,
                "system package classification comes from the Core manager category")
        compare(fixture.desktopCount, 1,
                "desktop classification comes from the captured desktop entry category")
        tryCompare(mainWindow, "visualReferenceMode", false)
        verify(waitForPolish(mainWindow.contentItem))
        verify(waitForRendering(mainWindow.contentItem))

        const candidateButton = named("softwareFilterButton_12")
        verify(candidateButton !== null && candidateButton.visible)
        candidateButton.forceActiveFocus()
        tryCompare(candidateButton, "activeFocus", true)
        const previousRunId = softwareModel.completedRunId
        softwareModel.setCompletedRunIdForTest("completed-homepage-category-fixture")
        try {
            verify(softwareModel.unresolvedUpdateCheckCount > 0)
            tryCompare(candidateButton, "text", "更新候选　≥1")
            compare(named("softwareFilterButton_12"), candidateButton,
                    "scan evidence should update the same filter control")
            compare(candidateButton.activeFocus, true,
                    "updating the candidate count must preserve keyboard focus")
        } finally {
            softwareModel.setCompletedRunIdForTest(previousRunId)
        }
        mouseClick(candidateButton)
        tryCompare(softwareModel, "filterMode", 12)
        verify(!named("additionalSourceFilterButton").sourceFilterActive,
               "candidate filtering must not select the unrelated source menu")
        compare(softwareModel.visibleCount, 1)
        compare(softwareModel.recordAt(0).displayName, "fixture-cli")

        const cliButton = named("softwareFilterButton_13")
        verify(cliButton !== null && cliButton.visible)
        mouseClick(cliButton)
        tryCompare(softwareModel, "filterMode", 13)
        verify(!named("additionalSourceFilterButton").sourceFilterActive)
        compare(softwareModel.visibleCount, 1)
        compare(softwareModel.recordAt(0).productCategory, "CLI 工具")

        const systemButton = named("softwareFilterButton_14")
        verify(systemButton !== null && systemButton.visible)
        mouseClick(systemButton)
        tryCompare(softwareModel, "filterMode", 14)
        verify(!named("additionalSourceFilterButton").sourceFilterActive)
        compare(softwareModel.visibleCount, 1)
        compare(softwareModel.recordAt(0).productCategory, "系统包与内核")

        const desktopButton = named("softwareFilterButton_2")
        verify(desktopButton !== null && desktopButton.visible)
        mouseClick(desktopButton)
        tryCompare(softwareModel, "filterMode", 2)
        compare(softwareModel.visibleCount, 1)
        compare(softwareModel.recordAt(0).productCategory, "桌面应用")

        const productionGlyphs = { 0: "all", 12: "updates", 13: "cli", 14: "system", 2: "desktop" }
        for (const filter of [0, 12, 13, 14, 2]) {
            const vector = named("softwareCategoryVector_" + filter)
            verify(vector.vectorPath.length > 0,
                   "visible production category icons need an actual native path: " + filter)
            compare(vector.glyphId, productionGlyphs[filter],
                    "production chip " + filter + " must use its own category mark")
        }
        verify(named("softwareCategoryVector_0").glyphId !== named("softwareCategoryVector_2").glyphId,
               "all-software and desktop-app chips must not share one glyph")

        softwareModel.setFilterMode(0)
        compare(softwareModel.visibleCount, 4,
                "unclassified packages remain in the all software view")
        compare(softwareModel.recordAt(0).displayName, "fixture-cli",
                "the default order leads with the row that has an update candidate")
        compare(softwareModel.recordAt(1).displayName, "fixture-system-package",
                "checked rows without a candidate follow the candidate rows")
        let unclassifiedRow = -1
        for (let row = 0; row < softwareModel.visibleCount; ++row) {
            if (softwareModel.recordAt(row).productCategory === "未分类")
                unclassifiedRow = row
        }
        verify(unclassifiedRow >= 2,
               "absence of executable metadata is not promoted to CLI")
        compare(softwareModel.recordAt(unclassifiedRow).displayName, "fixture-library",
                "the unclassified fixture record keeps its identity")
    }

    function test_homepage_manager_counts_preserve_incomplete_source_state() {
        softwareModel.setCompletedRunIdForTest("confirmed-sidebar-scan-fixture")
        mainWindow.width = 1672
        mainWindow.height = 941
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)

        compare(mainWindow.localInstallEvidenceText({
            identityManager: "pacman",
            source: "pacman · 系统级",
            scope: "系统级",
            currentVersion: "20261201.0-1"
        }), "pacman · 系统级 · 20261201.0-1",
               "local install evidence should not repeat scope already embedded in the source label")

        compare(named("orbitNodeSubtitle_npm").text,
                "npm 3 · pnpm 0\nBun 未知",
                "orbit counts must label each manager and spell unknown explicitly")
        compare(named("orbitNodeSubtitle_npm").evidenceDetail,
                "npm 3 个 · pnpm 0 个 · Bun 数量未知",
                "the compact ecosystem label must retain all manager-specific evidence")
        compare(named("orbitNodeSubtitle_npm").lineCount, 2,
                "manager labels should use both lines of the orbit capsule")
        verify(!named("orbitNodeSubtitle_npm").truncated,
               "the npm ecosystem orbit summary must fit its approved capsule width")
        compare(named("orbitNodeSubtitle_python").text,
                "uv 0\npipx 未知",
                "each Python manager count should remain attached to its own identity")
        compare(named("orbitNodeSubtitle_python").evidenceDetail,
                "uv 0 个 · pipx 数量未知",
                "the compact orbit label must preserve the full per-manager evidence on hover")
        compare(named("orbitNodeSubtitle_python").lineCount, 2,
                "the uv/pipx capsule should display both manager counts")
        verify(!named("orbitNodeSubtitle_python").truncated,
               "the Python manager orbit summary must fit its approved capsule width")
        const cliFilterButton = named("softwareFilterButton_13")
        verify(cliFilterButton !== null && cliFilterButton.visible)
        verify(cliFilterButton.evidenceDescription.indexOf("口径不同") >= 0
               && cliFilterButton.Accessible.description.indexOf("口径不同") >= 0,
               "the CLI row filter must explain why its product-record count differs from PATH instances")
        const healthTitle = named("sidebarHealthTitle")
        compare(healthTitle.text, "系统健康")
        const healthScore = named("sidebarHealthScore")
        compare(healthScore.text, softwareModel.systemHealth.score + "%",
                "the sidebar health card must show the real computed health score")
        compare(named("sidebarHealthCoverage").text,
                softwareModel.systemHealth.passed + "/" + softwareModel.systemHealth.total,
                "the sidebar progress must show passed/total real checks")
        compare(named("sidebarHealthSourcesValue").text,
                softwareModel.systemHealth.sourcesOk ? "正常"
                    : (softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount) + " 项异常")
        compare(named("sidebarHealthStorageValue").text, "正常")
        verify(named("sidebarHealthLastScanValue").text.length > 0,
               "the sidebar must show when the last real scan completed")
        verify(!healthTitle.truncated && healthTitle.font.pixelSize >= 13
               && healthScore.font.pixelSize >= 13,
               "the health card headline must stay readable at first glance")
        compare(mainWindow.compactInventoryStatus("来源不可用 · 未读取到 RPM 包"), "不可用")
        compare(mainWindow.compactInventoryStatus("部分读取 · 3 个Flatpak 应用"), "部分 · ≥3")
        compare(mainWindow.compactInventoryStatus("已扫描 · 未发现 Flatpak 应用"), "已扫描0")
        verify(named("sidebarSourceDetailsLink").Accessible.description.indexOf("来源错误") >= 0,
               "the sidebar diagnostics row must expose the real scan evidence")
        const flatpakOrbitSubtitle = named("orbitNodeSubtitle_flatpak")
        const rpmOrbitSubtitle = named("orbitNodeSubtitle_rpm")
        const miseOrbitSubtitle = named("orbitNodeSubtitle_mise")
        compare(named("orbitNodeTitle_agent").font.pixelSize, 14)
        compare(named("orbitNodeSubtitle_agent").font.pixelSize, 13)
        compare(flatpakOrbitSubtitle.font.pixelSize, 13)
        compare(flatpakOrbitSubtitle.text,
                mainWindow.managerOrbitSummary("flatpak", softwareModel.flatpakInstanceCount,
                                               softwareModel.flatpakStatus, "实例"))
        compare(rpmOrbitSubtitle.text,
                "RPM · " + mainWindow.managerOrbitSummary("rpm", softwareModel.rpmInstanceCount,
                                                         softwareModel.rpmStatus, "包"))
        compare(miseOrbitSubtitle.text, "1 个实例",
                "the Core instance counter must not be presented as distinct tools")
        verify(mainWindow.orbitSubtitleEvidenceForKey("mise").indexOf("不同版本")>=0)
        verify(mainWindow.orbitSubtitleEvidenceForKey("flatpak").indexOf("完整 ref")>=0)
        verify(!flatpakOrbitSubtitle.truncated && !rpmOrbitSubtitle.truncated
               && !miseOrbitSubtitle.truncated,
               "manager status summaries in the orbit must not cut off their evidence state")
        verify(named("orbitNodeGlassSheen_agent").opacity > 0
               && named("orbitNodeGlassSheen_mise").opacity > 0
               && named("orbitNodeGlassSheen_python").opacity > 0,
               "highlighted ecosystem nodes must retain the approved glass highlight layer")
        verify(named("orbitNodeSubtitle_npm").wrapMode === Text.WrapAtWordBoundaryOrAnywhere
               && named("orbitNodeSubtitle_python").maximumLineCount === 2,
               "long live manager evidence may wrap inside the capsule instead of being cut off")

        const firstSourceCell = named("softwareRowSource_0")
        const firstSourcePill = named("softwareRowSourcePill_0")
        verify(firstSourceCell !== null && firstSourcePill !== null
               && firstSourcePill.width <= firstSourceCell.width
               && firstSourcePill.x + firstSourcePill.width <= firstSourceCell.width - 8,
               "the source/manager label geometry must stay contained and leave a clear gap before the next column")
        compare(firstSourcePill.color.a, 0,
                "the source cell must not add a nested filled badge inside the inventory row")
        compare(firstSourcePill.border.color.a, 0,
                "the source cell must not add a second outline around its manager mark")
        const firstRecordStatus = String(softwareModel.recordAt(0).status || "")
        const firstStatusChip = named("softwareRowStatusChip_0")
        verify(firstStatusChip !== null)
        if (firstRecordStatus === "未检查") {
            compare(firstStatusChip.stateKind, "unchecked",
                    "not checked must remain distinct from an unknown check result")
        }

        softwareModel.setFilterMode(11)
        compare(mainWindow.additionalSourceFilterLabel(), "Bun　未知",
                "source filters must use the same evidence-aware count label")
        softwareModel.setFilterMode(0)

        mainWindow.width = 1280
        mainWindow.height = 720
        tryCompare(mainWindow, "width", 1280)
        const moreSources = named("additionalSourceFilterButton")
        mouseClick(moreSources)
        const sourceMenu = named("additionalSourceFilterMenu")
        tryCompare(sourceMenu, "visible", true)
        const npmMenuItem = named("additionalSourceFilterItem_npm")
        compare(named("additionalSourceFilterItem_npm").text, "npm 全局　3",
                "the homepage source menu should retain a complete npm count")
        compare(named("additionalSourceFilterItem_pnpm").text, "pnpm 全局　0",
                "a complete empty pnpm scan should remain an exact zero")
        compare(named("additionalSourceFilterItem_bun").text, "Bun 全局　未知",
                "the homepage menu must not turn an incomplete Bun scan into zero")
        compare(named("additionalSourceFilterItem_pipx").text, "pipx　未知",
                "the homepage menu must preserve unavailable pipx as unknown")
        mouseClick(named("additionalSourceFilterItem_bun"))
        tryCompare(softwareModel, "filterMode", 11, 1000)
        tryCompare(sourceMenu, "visible", false, 1000)
        verify(moreSources.sourceFilterActive)
        compare(moreSources.text, "Bun　未知")
        verify(named("additionalSourceFilterItem_bun").checked)
        if (uiCaptureDirectory.length > 0) {
            verify(waitForRendering(mainWindow.contentItem))
            grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/source-filter-bun-1280.png")
        }
        softwareModel.setFilterMode(0)
        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "compactNav", false)
        for (const source of [["npm", 3], ["rpm", 4]]) {
            mouseClick(moreSources)
            tryCompare(sourceMenu, "visible", true)
            const item = named("additionalSourceFilterItem_" + source[0])
            verify(item.visible && item.enabled,
                   "npm and RPM need a reachable source filter at wide sizes")
            mouseClick(item)
            tryCompare(softwareModel, "filterMode", source[1])
            verify(moreSources.sourceFilterActive && item.checked)
            compare(moreSources.text, mainWindow.additionalSourceFilterLabel())
            tryCompare(sourceMenu, "visible", false)
        }
        softwareModel.setFilterMode(0)
        compare(moreSources.text, "···")
        verify(!moreSources.sourceFilterActive)
        softwareModel.setCompletedRunIdForTest("")
    }

    function test_1280_homepage_toolbar_keeps_actions_on_primary_row() {
        mainWindow.width = 1280
        mainWindow.height = 720
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)

        const flow = named("softwareFilterFlow")
        const firstFilterY = named("softwareFilterButton_0").mapToItem(flow, 0, 0).y
        for (const objectName of ["softwareSortButton", "softwareListModeButton",
                                  "softwareGridModeButton", "softwareColumnSettingsButton"]) {
            compare(named(objectName).mapToItem(flow, 0, 0).y, firstFilterY,
                    objectName + " should stay with the category filters at 1280x720")
        }
    }

    function expandCompactSources() {
        if (!mainWindow.compactInventoryFirst)
            return
        const button = named("compactWorkbenchSourcesButton")
        verify(button.visible)
        mouseClick(button)
        tryCompare(mainWindow, "compactInventoryFirst", false)
    }

    function test_compact_workbench_orbit_evidence_stays_readable() {
        mainWindow.reducedMotion = true
        for (const size of [[900, 600], [640, 480], [1672, 941]]) {
            resizeMainWindowToActual(size[0], size[1])
            expandCompactSources()
            for (const key of ["agent", "npm", "python", "mise"]) {
                const count = named("orbitNodeSubtitle_" + key)
                const title = named("orbitNodeTitle_" + key)
                const capsule = named("orbitNodeCapsule_" + key)
                if (size[0] < 1000) {
                    compare(title.style, Text.Normal)
                    compare(count.style, Text.Normal)
                    compare(count.color, mainWindow.mutedInk)
                    verify(capsule.gradient.stops[1].color.a >= 0.8)
                } else {
                    compare(title.style, Text.Raised)
                    compare(count.style, Text.Raised)
                }
                verify(count.text.length > 0 && !count.truncated,
                       key + " inventory evidence should remain readable at " + size[0])
            }
        }
    }

    function test_homepage_actual_metrics_reflect_core_candidate_coverage() {
        mainWindow.width = 1672
        mainWindow.height = 941
        const previousFilterMode = softwareModel.filterMode
        const previousCompletedRunId = softwareModel.completedRunId
        softwareModel.setFilterMode(0)
        softwareModel.setCompletedRunIdForTest("completed-homepage-metric-fixture")
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)

        const rows = []
        for (let row = 0; row < softwareModel.visibleCount; ++row)
            rows.push(softwareModel.recordAt(row))

        function candidateMetricText() {
            const metric = named("workbenchOverviewValue_1")
            return metric ? metric.text : ""
        }

        try {
            verify(rows.length >= 3,
                   "the isolated inventory fixture needs enough rows to cover partial candidate evidence")
            compare(named("workbenchOverviewValue_0").text,
                    String(softwareModel.recordCount))
            compare(named("workbenchOverviewLabel_0").text, "软件记录")
            const countLabel = Number(softwareModel.recordCount)
                .toLocaleString(Qt.locale("en_US"), "f", 0)
            compare(named("softwareFilterButton_0").text, "全部软件　" + countLabel)
            verify(named("sidebarHealthScore").text === softwareModel.systemHealth.score + "%")
            verify(named("workbenchOverviewValue_0").Accessible.description.includes("桌面入口"))
            compare(named("workbenchOverviewLabel_1").text, "更新候选")
            compare(candidateMetricText(), "未知",
                    "unqueried instances must not be presented as zero update candidates")
            compare(named("softwareFilterButton_12").text, "更新候选　未知")
            softwareModel.setCompletedRunIdForTest("")
            tryCompare(named("topSummaryValue_2"), "text", "未知")
            softwareModel.setScanRunningForTest(true)
            tryCompare(named("softwareFilterButton_12"), "text", "更新候选　扫描中")
            softwareModel.setScanRunningForTest(false)
            softwareModel.setCompletedRunIdForTest("completed-homepage-metric-fixture")
            compare(softwareModel.observedUpdateCandidateCount, 0)
            verify(softwareModel.unresolvedUpdateCheckCount > 0,
                   "unqueried fixture instances must remain unresolved in Core")

            for (let row = 0; row < rows.length; ++row)
                verify(softwareModel.setRowUpdateEvidenceForTest(
                    row, "最新", "no_candidate", ""))
            tryCompare(softwareModel, "unresolvedUpdateCheckCount", 0)
            tryVerify(() => candidateMetricText() === "0", 1000,
                      "the current overview delegate should show zero only after all checks resolve")
            compare(softwareModel.observedUpdateCandidateCount, 0)

            compare(named("softwareFilterButton_12").text, "更新候选　0")
            softwareModel.setCompletedRunIdForTest("")
            tryCompare(named("softwareFilterButton_12"), "text", "更新候选　未知")
            softwareModel.setCompletedRunIdForTest("completed-homepage-metric-fixture")

            if (rows.length >= 2) {
                verify(softwareModel.setRowUpdateEvidenceForTest(
                    0, "可更新", "candidate", "2.0"))
                verify(softwareModel.setRowUpdateEvidenceForTest(
                    1, "可更新", "candidate", "3.0"))
                tryCompare(softwareModel, "observedUpdateCandidateCount", 2)
                tryVerify(() => candidateMetricText() === "2", 1000,
                          "the current overview delegate should reflect Core candidate evidence")
            }

            compare(named("softwareFilterButton_12").text, "更新候选　2")

            if (rows.length >= 3) {
                verify(softwareModel.setRowUpdateEvidenceForTest(
                    2, "未检查", "unknown", "未检查"))
                tryCompare(softwareModel, "unresolvedUpdateCheckCount", 1)
                tryVerify(() => candidateMetricText() === "≥2", 1000,
                          "unresolved checks must make the observed candidate count a lower bound")
            }

            compare(named("softwareFilterButton_12").text, "更新候选　≥2")
            for (const size of [[1280, 720], [1672, 941]]) {
                resizeMainWindowToActual(size[0], size[1])
                const candidateFilter = named("softwareFilterButton_12")
                compare(candidateFilter.text, "更新候选　≥2")
                verify(candidateFilter.Accessible.description.includes("仍未解决"))
            }
            const candidateFilter = named("softwareFilterButton_12")
            mouseClick(candidateFilter)
            tryCompare(softwareModel, "filterMode", 12)
            compare(candidateFilter.text, "更新候选　≥2")
            softwareModel.setFilterMode(0)

            compare(named("workbenchOverviewValue_2").text,
                    String(softwareModel.sourceErrorCount
                           + softwareModel.sourceUnavailableCount))
            compare(named("workbenchOverviewLabel_2").text, "来源诊断")
            const sourceMetric = named("workbenchOverviewValue_2")
            verify(sourceMetric.Accessible.description.includes("合计诊断项"))
            mouseMove(sourceMetric, sourceMetric.width / 2, sourceMetric.height / 2)
            tryCompare(sourceMetric.evidenceToolTip, "visible", true)
            compare(sourceMetric.evidenceToolTip.text, sourceMetric.Accessible.description)
            softwareModel.setScanRunningForTest(true)
            tryCompare(named("softwareFilterButton_12"), "text", "更新候选　刷新中")
            tryCompare(named("workbenchOverviewValue_2"), "text", "扫描中")
            softwareModel.setScanRunningForTest(false)
            let registeredAdapterCount = 0
            for (let adapterIndex = 0;
                 adapterIndex < softwareModel.sourceAdapterItems.length;
                 ++adapterIndex) {
                if (softwareModel.sourceAdapterItems[adapterIndex].registered === true)
                    ++registeredAdapterCount
            }
            const expectedAdapterCount = softwareModel.sourceAdapterItems.length > 0
                    ? String(registeredAdapterCount) : "未知"
            compare(named("workbenchOverviewValue_3").text, expectedAdapterCount,
                    "the overview must count only Core-registered adapters")
            compare(named("workbenchOverviewLabel_3").text, "已接入适配器")
            compare(named("navCount_sources").text, expectedAdapterCount,
                    "the source navigation badge must use the same Core-backed adapter count")
            compare(named("softwareFilterButton_12").text, "更新候选　≥2")
        } finally {
            softwareModel.setScanRunningForTest(false)
            for (let row = 0; row < rows.length; ++row) {
                const prior = rows[row]
                softwareModel.setRowUpdateEvidenceForTest(
                    row,
                    String(prior.status || "未检查"),
                    String(prior.coreUpdateStatus || "unknown"),
                    String(prior.latestVersion || ""))
            }
            softwareModel.setFilterMode(previousFilterMode)
            softwareModel.setCompletedRunIdForTest(previousCompletedRunId)
        }
    }

    function test_visual_reference_counts_and_matrix_control_match_approved_reference() {
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        compare(named("navCount_software-list").text, "1,248")
        compare(named("navCount_agents").text, "86",
                "the synthetic reference navigation count should match the approved board")
        const wideNavPositions = [
            ["workbench", 108, 58], ["software-list", 172, 50],
            ["agents", 228, 50], ["updates", 284, 50],
            ["sources", 340, 50], ["insights", 432, 50],
            ["recovery", 488, 50], ["settings", 544, 50]
        ]
        for (let index = 0; index < wideNavPositions.length; ++index) {
            const [pageId, expectedY, expectedHeight] = wideNavPositions[index]
            const item = named("navItem_" + pageId)
            compare(item.mapToItem(mainWindow.contentItem, 0, 0).y, expectedY,
                    "wide navigation vertical anchor must follow the approved V3.0 image: " + pageId)
            compare(item.height, expectedHeight,
                    "wide navigation row height must not accumulate vertical drift: " + pageId)
        }
        compare(named("navSpacer").mapToItem(mainWindow.contentItem, 0, 0).y, 396)
        compare(named("navSpacer").height, 30)
        const table = named("softwareTable")
        compare(table.x, 278, "wide table left inset should match the approved homepage")
        compare(table.y, 635, "wide table baseline should align with the approved homepage")
        compare(table.width, 1378, "wide table right edge should remain aligned with the approved homepage")
        compare(table.height, 286)
        compare(named("orbitNodeSubtitle_agent").text, "86 个软件",
                "the synthetic node label should remain tied to the reference fixture")
        compare(named("referenceSystemHealthTitle").text, "系统健康 · 合成样例")
        verify(named("referenceHealthProgress").visible)
        compare(named("referenceHealthCoverageText").text, "9/9",
                "the reference-only sidebar should match the approved health-card annotation")

        const matrixButton = named("detailComparisonFullMatrixButton")
        tryCompare(matrixButton, "visible", true)
        compare(matrixButton.text, "完整矩阵")
        compare(matrixButton.width, 82,
                "the full matrix label needs enough width to avoid truncation")

        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)
        verify(!named("referenceHealthProgress").visible,
               "synthetic health values must never replace the production sidebar evidence")
        compare(named("navCount_agents").text,
                softwareModel.agentCliInventoryCountLabel,
                "the production navigation count must continue to come from the model")
        compare(named("orbitNodeSubtitle_agent").text, "未知",
                "the reference fixture's count must not leak into the production homepage")
        if (softwareModel.completedRunId.length > 0) {
            verify(named("orbitNodeSubtitle_agent").evidenceDetail
                   .includes("CLI 工具”筛选按产品分类记录数统计，口径不同"),
                   "the orbit must explain why Core tool instances and inventory CLI rows can differ")
            compare(named("orbitNodeSubtitle_agent").Accessible.name,
                    named("orbitNodeSubtitle_agent").evidenceDetail,
                    "assistive technology should receive the same count-scope explanation")
        }
    }

    function test_homepage_agent_count_preserves_source_coverage_and_focus() {
        const priorRunId = softwareModel.completedRunId
        const priorScanRunning = softwareModel.scanRunning
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        try {
            softwareModel.setCompletedRunIdForTest("")
            softwareModel.setScanRunningForTest(true)
            const subtitle = named("orbitNodeSubtitle_agent")
            const badge = named("navCount_agents")
            const node = named("orbitNode_0")
            node.forceActiveFocus()
            tryCompare(node, "activeFocus", true)
            compare(subtitle.text, "扫描中")
            compare(badge.text, "—")

            softwareModel.setCompletedRunIdForTest("agent-coverage")
            softwareModel.setAgentCliInventoryCountLabelForTest("≥4")
            tryCompare(subtitle, "text", "刷新中")
            softwareModel.setScanRunningForTest(false)
            tryCompare(subtitle, "text", "≥4 个实例")
            compare(badge.text, "≥4")
            verify(subtitle.evidenceDetail.includes("下界"))
            compare(named("orbitNode_0"), node)
            compare(node.activeFocus, true)
            verify(named("orbitNodeSubtitle_mise").evidenceDetail.includes(softwareModel.miseStatus))
            for (const size of [[1280, 720], [900, 600], [640, 480]]) {
                resizeMainWindowToActual(size[0], size[1])
                compare(subtitle.text, "≥4 个实例")
                verify(!subtitle.truncated)
            }

            softwareModel.setAgentCliInventoryCountLabelForTest("未知")
            tryCompare(subtitle, "text", "未知")
            verify(subtitle.evidenceDetail.includes("实例数未知"))
            softwareModel.setAgentCliInventoryCountLabelForTest("0")
            tryCompare(subtitle, "text", "未发现可匹配实例")
            softwareModel.setAgentCliInventoryCountLabelForTest("79")
            tryCompare(subtitle, "text", "79 个实例")
            compare(badge.text, "79")
        } finally {
            softwareModel.resetAgentCliForTest()
            softwareModel.setCompletedRunIdForTest(priorRunId)
            softwareModel.setScanRunningForTest(priorScanRunning)
        }
    }

    function test_homepage_large_counts_stay_inside_metric_columns() {
        softwareModel.setVisualReferenceForTest(true)
        const queries = softwareModel.manualCheckRequestCount
        const metric = named("workbenchOverviewMetric_0")
        const value = named("workbenchOverviewValue_0")
        // Exercise the real text item with the largest signed model count.
        // The disposable window is rebuilt after this presentation probe.
        const largeCount = "2,147,483,647"
        value.text = largeCount
        for (const size of [[1672, 941], [1280, 720], [900, 600]]) {
            mainWindow.width = size[0]
            mainWindow.height = size[1]
            tryCompare(mainWindow.contentItem, "width", size[0])
            tryCompare(mainWindow.contentItem, "height", size[1])
            verify(waitForPolish(mainWindow.contentItem))
            const subtitle = named("pageSubtitle")
            const metricsRow = named("workbenchOverviewMetricsRow")
            verify(subtitle.y + subtitle.height <= metricsRow.y,
                   "the restored subtitle must not overlap the metrics at any size")
            verify(subtitle.x + subtitle.width <= mainWindow.width - 16)
            console.info("[LARGE_METRIC_COUNT]", JSON.stringify({size: size,
                width: value.width, paintedWidth: value.paintedWidth,
                allottedWidth: value.parent.width, truncated: value.truncated}))
            verify(value.width <= value.parent.width + 0.5,
                   "large counts must not paint into the adjacent metric")
            verify(value.paintedWidth <= value.width + 0.5)
            compare(value.text, largeCount,
                    "fitting must not round or replace the actual count")
            verify(value.Accessible.name.includes(largeCount),
                    "the full count remains available beyond visual fitting")
            mouseMove(value, value.width / 2, value.height / 2, 0)
            tryCompare(value.evidenceToolTip, "visible", true)
            tryCompare(value.evidenceToolTip, "opacity", 1)
            compare(value.evidenceToolTip.text, largeCount)
            compare(value.evidenceToolTip.contentItem.textFormat, Text.PlainText)
            if (uiCaptureDirectory.length > 0)
                grabImage(mainWindow.contentItem).save(uiCaptureDirectory
                    + "/large-count-" + size[0] + "x" + size[1] + ".png")
            mouseMove(mainWindow.contentItem, mainWindow.width - 2,
                      mainWindow.height - 2, 0)
            tryCompare(value.evidenceToolTip, "visible", false)
        }
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_compact_homepage_metrics_stay_readable_without_covering_portrait() {
        mainWindow.reducedMotion = true
        for (const size of [[1672, 941, 4], [1280, 720, 4], [1100, 720, 2], [900, 600, 2], [640, 480, 2]]) {
            resizeMainWindowToActual(size[0], size[1])
            const metrics = named("workbenchOverviewMetricsRow")
            const surface = named("workbenchCompactMetricsSurface")
            const stage = named("orbitalStage")
            const titleVeil = named("workbenchHeroSurface")
            compare(surface.visible, size[0] >= 1100 && size[0] < 1320)
            if (mainWindow.compactInventoryFirst) {
                const banner = named("compactWorkbenchBanner")
                verify(metrics.x >= banner.x && metrics.x + metrics.width < banner.x + banner.width * 0.6)
                verify(metrics.y >= banner.y && metrics.y + metrics.height < banner.y + banner.height)
            }
            if (surface.visible) {
                verify(metrics.x + surface.width <= titleVeil.x + titleVeil.width)
                verify(metrics.y + surface.height <= stage.y)
            }
            for (let index = 0; index < size[2]; ++index) {
                const label = named("workbenchOverviewLabel_" + index)
                verify(label.visible && label.paintedWidth <= label.parent.width)
                verify(label.mapToItem(metrics, 0, label.height).y <= metrics.height)
            }
            compare(!!findVisualItem(metrics, "workbenchOverviewValue_2"), size[2] === 4)
        }
    }

    function test_narrow_npm_orbit_keeps_each_manager_count_visible() {
        mainWindow.reducedMotion = true
        for (const size of [[640, 480], [900, 600], [1672, 941], [640, 480]]) {
            resizeMainWindowToActual(size[0], size[1])
            expandCompactSources()
            const title = named("orbitNodeTitle_npm")
            const subtitle = named("orbitNodeSubtitle_npm")
            const column = named("orbitNodeLabelColumn_npm")
            const node = named("orbitNode_3")
            if (size[0] === 640) {
                verify(column.splitNpmCounts)
                compare(title.text, "npm 3 · pnpm 0")
                compare(subtitle.text, "Bun 未知")
                verify(!title.truncated && !subtitle.truncated)
                verify(column.implicitHeight <= node.height)
            } else {
                verify(!column.splitNpmCounts)
                compare(title.text, "npm / pnpm / Bun")
            }
            verify(node.Accessible.description.includes("Bun 数量未知"))
        }
    }

    function test_workbench_railing_occludes_art_below_interactive_nodes() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        const railing = named("workbenchForegroundRailing")
        const continuation = named("workbenchRailingContinuation")
        const heroine = named("workbenchHeroine")
        const detail = named("detailPanel")
        const table = named("softwareTable")
        verify(railing.visible)
        tryCompare(railing, "status", Image.Ready)
        tryCompare(continuation, "status", Image.Ready)
        verify(railing.z > heroine.z && railing.z < named("orbitalStage").z)
        compare(Math.round(railing.y + railing.height), Math.round(table.y))
        verify(railing.x < heroine.x + heroine.width)
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(railing.x + railing.width, detail.x)
        compare(continuation.opacity, 0)
        const origin = Qt.point(railing.x, railing.y)
        const extensionOrigin = Qt.point(continuation.x, continuation.y)
        if (uiCaptureDirectory.length) {
            waitForWorkbenchArtwork()
            captureMainWindow("rail-detail-open.png")
        }

        const opacitySamples = []
        continuation.opacityChanged.connect(() => opacitySamples.push(continuation.opacity))
        mainWindow.reducedMotion = false
        mouseClick(named("detailPanelClose"))
        tryCompare(mainWindow, "detailPanelOpen", false)
        tryCompare(continuation, "opacity", 1)
        compare(Qt.point(railing.x, railing.y), origin)
        compare(Qt.point(continuation.x, continuation.y), extensionOrigin)
        verify(opacitySamples.some(value => value > 0 && value < 1),
               "the newly uncovered rail must follow the drawer fade")
        compare(continuation.x, railing.x + railing.width)
        compare(continuation.x + continuation.width, mainWindow.width)
        mainWindow.reducedMotion = true
        if (uiCaptureDirectory.length) {
            waitForWorkbenchArtwork()
            captureMainWindow("rail-detail-closed.png")
        }
        mouseClick(named("softwareRowDetailsButton_0"))
        tryCompare(mainWindow, "detailPanelOpen", true)
        tryCompare(continuation, "opacity", 0)
        compare(Qt.point(railing.x, railing.y), origin)
        compare(Qt.point(continuation.x, continuation.y), extensionOrigin)

        resizeMainWindowToActual(1280, 720)
        compare(railing.visible, false)
        compare(continuation.visible, false)
        resizeMainWindowToActual(900, 600)
        compare(railing.visible, false)
    }

    function test_homepage_instance_checkboxes_feed_batch_preflight_selection() {
        const rowCheckbox = named("softwareRowSelector_0")
        const selectAll = named("softwareSelectAllCheckbox")
        const instanceId = softwareModel.recordAt(0).instanceId
        const detailPanelWasOpen = mainWindow.detailPanelOpen
        verify(rowCheckbox.enabled, "a stable fixture instance should be selectable")
        verify(selectAll.enabled, "the current fixture list should expose select-all")
        const table = named("softwareTable")
        const rowCheckboxPosition = rowCheckbox.mapToItem(table, 0, 0)
        const headerCheckboxPosition = selectAll.mapToItem(table, 0, 0)
        const rowIconPosition = named("softwareRowAppIcon_0").mapToItem(table, 0, 0)
        compare(Math.round(headerCheckboxPosition.x), Math.round(rowCheckboxPosition.x),
                "the header and row selection boxes should align in one column")
        compare(Math.round(rowIconPosition.x - rowCheckboxPosition.x), mainWindow.compactNav ? 46 : 42,
                "the app icon should retain the approved gap after its row checkbox")
        const softwareNameHeader = named("softwareColumnHeader_0")
        const softwareNameHeaderPosition = softwareNameHeader.mapToItem(table, 0, 0)
        compare(Math.round(softwareNameHeaderPosition.x + softwareNameHeader.leftPadding),
                Math.round(rowIconPosition.x),
                "the software-name heading should align with the first row icon")

        mouseClick(rowCheckbox)
        compare(softwareModel.batchUpdateSelection.length, 1)
        verify(softwareModel.batchUpdateSelection.indexOf(instanceId) >= 0)
        compare(mainWindow.detailPanelOpen, detailPanelWasOpen,
                "clicking the row checkbox must not change detail-panel visibility")
        compare(softwareModel.batchUpdateVisibleSelectionState.partiallySelected, true)

        mouseClick(selectAll)
        compare(softwareModel.batchUpdateSelection.length, softwareModel.rowCount())
        compare(softwareModel.batchUpdateVisibleSelectionState.allSelected, true)
        mouseClick(selectAll)
        compare(softwareModel.batchUpdateSelection.length, 0)
        compare(softwareModel.batchUpdateVisibleSelectionState.allSelected, false)

        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        verify(!named("softwareSelectAllCheckbox").enabled,
               "the reference fixture must not expose real batch actions")
        verify(!named("softwareRowSelector_0").enabled,
               "synthetic rows must not be selectable as real instances")
    }

    function test_homepage_risk_roles_do_not_render_high_or_unknown_as_low() {
        mainWindow.width = 1672
        mainWindow.height = 941
        verify(waitForPolish(mainWindow.contentItem))
        const queryCount = softwareModel.manualCheckRequestCount
        const row = named("softwareRow_0")
        const label = named("softwareRowRiskLabel_0")
        const chip = named("softwareRowRiskChip_0")
        // Exercise the formal delegate with the strings produced by
        // coreRiskLabel, plus malformed/missing evidence. No Core risk inference.
        const cases = [
            { value: "高", label: "高", color: "#c73550", unknown: false },
            { value: "中", label: "中", color: "#a56b12", unknown: false },
            { value: "低", label: "低", color: "#14835d", unknown: false },
            { value: "未知", label: "未评估", color: "#63708e", unknown: true },
            { value: "", label: "未评估", color: "#63708e", unknown: true },
            { value: "unsupported-risk", label: "未评估", color: "#63708e", unknown: true }
        ]
        for (const entry of cases) {
            row.risk = entry.value
            tryCompare(label, "text", entry.label)
            compare(label.color.toString(), entry.color,
                    "risk tone must preserve the model's severity: " + entry.value)
            compare(chip.unknownRisk, entry.unknown)
            verify(chip.width <= named("softwareRowRisk_0").width - 6)
            if (uiCaptureDirectory.length > 0)
                grabImage(mainWindow.contentItem).save(uiCaptureDirectory
                    + "/risk-" + (entry.value || "missing") + ".png")
        }
        compare(softwareModel.manualCheckRequestCount, queryCount)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_production_status_strip_uses_distinct_core_evidence() {
        softwareModel.setCompletedRunIdForTest("confirmed-sidebar-scan-fixture")
        mainWindow.width = 1672
        mainWindow.height = 941
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)
        compare(named("topSummaryTitle_0").text, "来源错误")
        compare(named("topSummaryTitle_1").text, "不可用源")
        compare(named("topSummaryTitle_2").text, "更新候选")
        compare(named("topSummaryTitle_3").text, "本机扫描")
        const hasCompletedScan = softwareModel.completedRunId.length > 0
        compare(named("topSummaryValue_0").text, hasCompletedScan ? String(softwareModel.sourceErrorCount) : "未知")
        compare(named("topSummaryValue_1").text, hasCompletedScan ? String(softwareModel.sourceUnavailableCount) : "未知")
        compare(named("topSummaryValue_2").text,
                mainWindow.overviewCandidateMetricText())
        const expectedScanState = softwareModel.scanRunning ? "进行中"
            : !hasCompletedScan ? "未完成"
            : softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount > 0
                ? "部分读取" : softwareModel.recordCount === 0 ? "空清单" : "完成"
        compare(named("topSummaryValue_3").text, expectedScanState)
        verify(!named("topSummaryValue_3").truncated,
               "the scan status must remain fully readable in the wide status strip")
        mainWindow.width = 1280
        verify(waitForPolish(mainWindow.contentItem))
        compare(named("workbenchTopSummaryPanel").width, 478,
                "the compact four-state strip must use enough width to preserve all evidence labels")
        verify(!named("topSummaryValue_3").truncated,
               "the full scan status must fit in the responsive top strip at 1280px")
        mainWindow.width = 1100
        verify(waitForPolish(mainWindow.contentItem))
        verify(!named("topSummaryTitle_3").truncated
               && !named("topSummaryValue_3").truncated,
               "the four-state strip must remain legible at its narrowest visible breakpoint")
        mainWindow.width = 1672
        verify(waitForPolish(mainWindow.contentItem))
        const productionGlyphNames = ["risk", "sourceUnavailable", "updates", "running"]
        for (let index = 0; index < productionGlyphNames.length; ++index) {
            const glyph = named("topSummaryGlyph_" + index)
            verify(glyph.visible,
                   "real status evidence should have a matching visual symbol")
            compare(glyph.glyphName, productionGlyphNames[index])
            compare(glyph.readyForVisuals, true)
            compare(glyph.width, 24)
            verify(glyph.tone.toString().length > 0,
                   "the vector status glyph must follow the actual evidence color")
            const symbolNames = [
                "summaryRiskGlyphShape", "summarySourceNetworkGlyph",
                "summaryUpdatesGlyphShape", "summaryScanGlyph"
            ]
            const symbol = findVisualItem(glyph, symbolNames[index])
            verify(symbol !== null && symbol.visible,
                   "the status icon must have a visible native Qt Quick shape")
            compare(glyph.x, 10)
            compare(named("topSummaryContent_" + index).x, 40)
        }

        const statusCard = named("systemHealthCard")
        verify(statusCard.visible, "production scan evidence must remain visible in the sidebar")
        compare(named("workbenchTopSummaryPanel").width, 478,
                "the wide evidence strip must retain its approved edge anchor while the metrics grow")
        compare(named("topSummaryTitle_0").font.pixelSize, 12)
        compare(named("topSummaryValue_0").font.pixelSize, 14)
        compare(named("topSummaryItem_2").Accessible.description,
                mainWindow.overviewSummaryDetail(2) + "；按 Enter 或点击查看相关证据。")
        const sourceDetailsLink = named("sidebarSourceDetailsLink")
        verify(sourceDetailsLink.visible && sourceDetailsLink.activeFocusOnTab,
               "the health card needs a visible, keyboard-accessible route to source diagnostics")
        compare(sourceDetailsLink.Accessible.name, "查看本机读取诊断")
        verify(sourceDetailsLink.Accessible.description.indexOf(
                   String(softwareModel.sourceErrorCount)) >= 0
               && sourceDetailsLink.Accessible.description.indexOf(
                   String(softwareModel.sourceUnavailableCount)) >= 0,
               "the health card must expose both error and unavailable-source evidence")
        compare(named("sidebarHealthTitle").text, "系统健康")
        compare(named("sidebarHealthScore").text, softwareModel.systemHealth.score + "%")
        compare(named("sidebarHealthCoverage").text,
                softwareModel.systemHealth.passed + "/" + softwareModel.systemHealth.total)
        compare(named("sidebarHealthSourcesValue").text,
                softwareModel.systemHealth.sourcesOk ? "正常"
                    : (softwareModel.sourceErrorCount + softwareModel.sourceUnavailableCount) + " 项异常")
        compare(named("sidebarHealthStorageValue").text, "正常")
        verify(named("sidebarHealthLastScanValue").text.length > 0)
        const sidebarEvidenceNames = [
            "sidebarHealthTitle", "sidebarHealthScore", "sidebarHealthCoverage",
            "sidebarSourceDetailsLink", "sidebarHealthSourcesValue",
            "sidebarHealthStorageValue", "sidebarHealthLastScanValue"
        ]
        for (let i = 0; i < sidebarEvidenceNames.length; ++i) {
            const evidence = named(sidebarEvidenceNames[i])
            const position = evidence.mapToItem(statusCard, 0, 0)
            verify(position.x >= 0 && position.y >= 0
                   && position.x + evidence.width <= statusCard.width
                   && position.y + evidence.height <= statusCard.height,
                   "sidebar evidence must stay within its card: " + sidebarEvidenceNames[i]
                       + " at (" + position.x + "," + position.y + ") size "
                       + evidence.width + "x" + evidence.height + " card "
                       + statusCard.width + "x" + statusCard.height)
        }

        const sourceCell = named("softwareRowSource_0")
        const sourceBadge = named("softwareRowSourceIdentity_0")
        const sourceText = named("softwareRowSourceText_0")
        const identity = softwareModel.recordAt(0)
        compare(mainWindow.identityScopeLabel("user"), "用户级")
        compare(mainWindow.identityScopeLabel("system"), "系统级")
        compare(mainWindow.identityScopeLabel("project"), "项目级")
        compare(mainWindow.identityScopeLabel("unknown"), "",
                "unknown install scope must not be guessed into a visible label")
        compare(mainWindow.sourceWithIdentityScope("pacman · 系统级", "system"),
                "pacman · 系统级",
                "a scope already present in the source label must not be duplicated")
        compare(mainWindow.sourceWithIdentityScope("XDG Desktop", "system"),
                "XDG Desktop · 系统级")
        compare(mainWindow.sourceWithIdentityScope("npm 全局", "user"),
                "npm 全局 · 用户级")
        compare(mainWindow.sourceWithIdentityScope("来源未知", "unknown"), "来源未知")
        compare(mainWindow.inventorySourceLabel("pacman · 系统级", "system"), "pacman",
                "the manager column must not repeat the verified scope shown in the instance column")
        compare(mainWindow.inventorySourceLabel("npm 全局 · 用户级", "user"), "npm 全局")
        compare(mainWindow.inventorySourceLabel("Custom Registry · team scope", "unknown"),
                "Custom Registry · team scope",
                "unknown scope must not remove unverified source text")
        compare(named("softwareRow_0").height, 38,
                "wide inventory rows need enough vertical room for the larger verified icon")
        compare(named("softwareRowAppIcon_0").width, 32)
        verify(sourceCell.width >= 140 && !sourceText.truncated,
               "the approved-width source column must keep the current adapter identity readable")
        verify(named("softwareRowStatus_0").width >= 140,
               "unknown and checked states need room to remain distinct")
        verify(named("softwareRowRisk_0").width >= 108,
               "the risk state must not be compressed into the last-check column")
        const riskChip = named("softwareRowRiskChip_0")
        const riskCell = named("softwareRowRisk_0")
        compare(riskChip.unknownRisk,
                !mainWindow.visualReferenceMode
                    && (identity.risk === "未知" || !identity.risk),
                "unknown risk must stay an explicit neutral chip instead of a bullet")
        verify(riskChip.width <= riskCell.width - 6 && riskChip.height < riskCell.height,
               "risk chips must remain inside the risk column without touching row edges")
        compare(named("softwareRowRiskLabel_0").text,
                mainWindow.visualReferenceMode ? "无" : riskChip.unknownRisk ? "未评估" : identity.risk)
        compare(sourceBadge.slotSize, 22)
        compare(sourceText.font.pixelSize, 13)
        const expectedSourceLabel = mainWindow.inventorySourceLabel(
            identity.source, identity.identityScope)
        compare(sourceCell.text, expectedSourceLabel,
                "the source column should show the source once; install scope is already shown in the instance column")
        compare(sourceText.text, expectedSourceLabel)
        compare(sourceCell.Accessible.name, expectedSourceLabel)
        verify(sourceCell.Accessible.description.indexOf("安装范围：" + identity.identityScope) >= 0,
               "the adapter cell must retain the verified scope in its accessible description")
        if (identity.identityManager) {
            compare(sourceBadge.managerId, identity.identityManager,
                    "the manager mark must use the stable Core identity")
            verify(sourceBadge.visible)
            if (identity.identityManager === "xdg-desktop") {
                compare(sourceBadge.managerKind, "desktop")
                const desktopMark = findVisualItem(sourceBadge, "managerCategoryGlyph")
                verify(desktopMark !== null && desktopMark.visible)
                compare(desktopMark.manager, "desktop")
                verify(desktopMark.width >= 12)
                verify(!findVisualItem(sourceBadge, "managerIdentityBadgeLabel"))
            }
        }

        const appIcon = named("softwareRowAppIcon_0")
        if (appIcon.genericAppIcon) {
            compare(appIcon.opacity, 1,
                    "a generic fallback must remain legible instead of looking disabled")
        }
        const statusCell = named("softwareRowStatus_0")
        const statusChip = named("softwareRowStatusChip_0")
        verify(statusChip.width < statusCell.width,
               "the update state should read as a compact chip, not a full-column warning bar")
        compare(statusChip.Accessible.description, statusChip.evidenceHint,
                "the row status must explain the evidence behind its visible state")
        if (named("softwareRowStatusLabel_0").text === "未知")
            compare(statusChip.stateKind, "unknown",
                    "unknown update evidence must use a neutral state")
        if (named("softwareRowStatusLabel_0").text === "未检查")
            compare(statusChip.stateKind, "unchecked",
                    "an unchecked instance must stay distinct from an unknown result")
        if (named("softwareRowStatusLabel_0").text === "未检查")
            verify(statusChip.evidenceHint.indexOf("不代表没有更新") >= 0,
                   "an unchecked instance must not be presented as up to date")
        compare(named("orbitNodeTitle_agent").font.pixelSize, 14)
        compare(named("orbitNodeSubtitle_mise").font.pixelSize, 13)
        compare(named("selectedInstanceUpdateStatus").font.pixelSize, 12,
                "wide detail evidence should be legible without inventing missing versions")
        const detailStatus = named("selectedInstanceUpdateStatus")
        const selectedRecord = mainWindow.selectedRecord
        compare(detailStatus.text, "更新状态：" + (selectedRecord.status || "未知"),
                "detail evidence must follow the selected Core record")
        verify(detailStatus.font.pixelSize >= 10)
        const sourceEvidence = named("selectedInstanceSourceEvidence")
        const pathEvidence = named("selectedInstancePathEvidence")
        compare(sourceEvidence.Accessible.description, sourceEvidence.fullEvidenceText,
                "the detail card must expose its unelided source, scope and version evidence")
        compare(pathEvidence.Accessible.description, selectedRecord.detailLine,
                "the detail card must retain the complete instance identity when its path is shortened")
        softwareModel.setCompletedRunIdForTest("")
    }

    function test_compact_workbench_summary_keeps_source_and_unknown_evidence() {
        const previousWidth = mainWindow.width
        const previousHeight = mainWindow.height
        const previousPageId = mainWindow.currentPageId
        const previousVisualReference = softwareModel.visualReferenceMode
        const previousCompletedRunId = softwareModel.completedRunId
        const previousScanRunning = softwareModel.scanRunning
        const previousDetailPanelOpen = mainWindow.detailPanelOpen
        const previousDetailPanelExplicit = mainWindow.detailPanelExplicitlyOpened
        const previousDetailPanelDismissed = mainWindow.detailPanelUserDismissed

        try {
            mainWindow.width = 900
            mainWindow.height = 600
            mainWindow.currentPageId = "workbench"
            softwareModel.setVisualReferenceForTest(false)
            tryCompare(mainWindow, "visualReferenceMode", false)
            softwareModel.setScanRunningForTest(false)
            softwareModel.setCompletedRunIdForTest("")

            const compactSummary = named("compactWorkbenchSummary")
            const compactSummaryDetails = named("compactWorkbenchSummaryDetails")
            const sourceLine = named("compactWorkbenchSourceSummary")
            const candidateLine = named("compactWorkbenchCandidateSummary")
            tryCompare(mainWindow, "width", 900)
            tryCompare(mainWindow, "compactSidebar", true)
            verify(!named("sidebarHealthProgress").visible
                   && !named("sidebarSourceDetailsLink").visible,
                   "folded sidebar health rows must not leak below the motion control")
            tryCompare(compactSummary, "visible", true)
            compare(named("compactWorkbenchSummaryReference").visible, false,
                    "synthetic reference wording must not show in the production summary")
            compare(sourceLine.text, "来源错误 未知 · 不可用 未知 · 未安装 未知",
                    "missing scan evidence must not render two zero counts")
            compare(candidateLine.text,
                    "候选 未知 · 扫描 " + mainWindow.overviewScanStateLabel(),
                    "a missing completed candidate run must stay unknown in the compact summary")
            verify(compactSummaryDetails.Accessible.description.indexOf(
                       mainWindow.overviewSummaryDetail(0)) >= 0
                   && compactSummaryDetails.Accessible.description.indexOf(
                       mainWindow.overviewSummaryDetail(1)) >= 0,
                   "the compact summary must expose full source diagnostics to assistive technology")

            softwareModel.setScanRunningForTest(true)
            tryCompare(candidateLine, "text", "候选 扫描中 · 扫描 进行中")
        } finally {
            softwareModel.setScanRunningForTest(false)
            softwareModel.setCompletedRunIdForTest(previousCompletedRunId)
            softwareModel.setVisualReferenceForTest(previousVisualReference)
            mainWindow.width = previousWidth
            mainWindow.height = previousHeight
            mainWindow.currentPageId = previousPageId
            mainWindow.detailPanelExplicitlyOpened = previousDetailPanelExplicit
            mainWindow.detailPanelUserDismissed = previousDetailPanelDismissed
            mainWindow.detailPanelOpen = previousDetailPanelOpen
            if (previousScanRunning)
                softwareModel.setScanRunningForTest(true)
        }
    }

    function test_homepage_distinguishes_empty_completed_scan_from_missing_scan() {
        const previousRunId = softwareModel.completedRunId
        const previousScanRunning = softwareModel.scanRunning
        mainWindow.reducedMotion = true
        try {
            resizeMainWindowToActual(1672, 941)
            softwareModel.setCompletedRunIdForTest("")
            softwareModel.installEmptyOverviewInventoryForTest(0, 0)
            softwareModel.setScanRunningForTest(true)
            tryVerify(() => named("topSummaryValue_3").text === "进行中")
            compare(named("topSummaryValue_0").text, "未知")
            compare(named("topSummaryValue_1").text, "未知")

            compare(named("sidebarHealthScore").text, "--",
                    "the health card cannot report a score before the first capture")
            compare(named("sidebarHealthCoverage").text, "--")
            compare(named("sidebarHealthSourcesValue").text, "未扫描")
            verify(named("sidebarSourceDetailsLink").Accessible.description.includes("尚无完成"))

            softwareModel.setScanRunningForTest(false)
            tryVerify(() => named("topSummaryValue_3").text === "未完成")
            softwareModel.setCompletedRunIdForTest("finished-empty-scan")
            tryVerify(() => named("topSummaryValue_3").text === "空清单")
            compare(named("topSummaryValue_0").text, "0")
            compare(named("topSummaryValue_1").text, "0")

            compare(named("sidebarHealthSourcesValue").text, "正常")
            compare(named("sidebarHealthScore").text, softwareModel.systemHealth.score + "%")
            compare(named("sidebarHealthCoverage").text,
                    softwareModel.systemHealth.passed + "/" + softwareModel.systemHealth.total)

            softwareModel.installEmptyOverviewInventoryForTest(1, 2)
            tryVerify(() => named("topSummaryValue_3").text === "部分读取")
            compare(named("topSummaryValue_0").text, "1")
            compare(named("topSummaryValue_1").text, "2")
            softwareModel.setScanRunningForTest(true)
            tryVerify(() => named("topSummaryItem_0").Accessible.description.includes("上一轮"))

            compare(named("sidebarHealthSourcesValue").text, "3 项异常")
            verify(named("sidebarSourceDetailsLink").Accessible.description.includes("上一轮完成"))

            resizeMainWindowToActual(900, 600)
            softwareModel.setScanRunningForTest(false)
            compare(named("compactWorkbenchSourceSummary").text, "来源错误 1 · 不可用 2 · 未安装 0")
            verify(named("compactWorkbenchCandidateSummary").text.endsWith("扫描 部分读取"))
            softwareModel.installEmptyOverviewInventoryForTest(0, 0)
            tryVerify(() => named("compactWorkbenchCandidateSummary").text.endsWith("扫描 空清单"))
        } finally {
            softwareModel.restoreDefaultHomepageFixtureForE2e()
            softwareModel.setCompletedRunIdForTest(previousRunId)
            softwareModel.setScanRunningForTest(previousScanRunning)
        }
    }

    function test_header_status_controls_keep_focus_during_core_evidence_refresh() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        mainWindow.currentPageId = "workbench"
        const before = named("topSummaryItem_2")
        before.forceActiveFocus()
        tryCompare(before, "activeFocus", true)
        const fixture = softwareModel.installHomepageCategoryFixtureForE2e()
        compare(fixture.candidateCount, 1)
        verify(waitForPolish(mainWindow))
        const after = named("topSummaryItem_2")
        console.info("HEADER_SUMMARY_CORE_REFRESH", JSON.stringify({
            sameItem: before === after,
            focusedItem: mainWindow.activeFocusItem ? mainWindow.activeFocusItem.objectName : "none"
        }))
        compare(after, before, "evidence refresh must not replace a focused status control")
        verify(after.activeFocus)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_home_status_summaries_open_their_evidence_pages() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)
        mainWindow.currentPageId = "workbench"
        verify(waitForPolish(mainWindow))
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))

        const sourceSummary = named("topSummaryItem_0")
        verify(sourceSummary.hasDestination && sourceSummary.activeFocusOnTab,
               "source-error summary must be exposed as an actionable status control")
        verify(pointerInputDriver.clickItemCenter(sourceSummary).eventSent,
               "source-error summary click must be delivered to its QML target")
        compare(mainWindow.currentPageId, "sources")
        compare(mainWindow.currentPageTitle, "来源与适配器")

        mainWindow.currentPageId = "workbench"
        verify(waitForPolish(mainWindow))
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const hoverSource = named("topSummaryItem_0")
        mouseMove(hoverSource, hoverSource.width / 2, hoverSource.height / 2)
        const sharedTip = hoverSource.ToolTip.toolTip
        verify(sharedTip !== null)
        tryCompare(sharedTip, "visible", true)
        tryCompare(sharedTip, "opacity", 1)
        const candidateSummary = named("topSummaryItem_2")
        verify(pointerInputDriver.clickItemCenter(candidateSummary).eventSent,
               "candidate summary click must be delivered to its QML target")
        compare(mainWindow.currentPageId, "updates")
        compare(mainWindow.currentPageTitle, "更新任务")

        mainWindow.currentPageId = "workbench"
        verify(waitForPolish(mainWindow))
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const scanSummary = named("topSummaryItem_3")
        verify(!scanSummary.hasDestination && !scanSummary.activeFocusOnTab,
               "the scan completion summary is informational and must not promise an action")

        mouseMove(mainWindow.contentItem, mainWindow.width - 2, mainWindow.height - 2)
        tryCompare(sharedTip, "visible", false)
        const history = named("notificationHistoryDialog")
        history.dim = false
        const entry = named("workbenchHeaderActionButton")
        entry.forceActiveFocus()
        tryCompare(entry, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(history, "opened", true)
        const protectedSummary = named("topSummaryItem_2")
        const modalHit = pointerInputDriver.geometryFor(protectedSummary)
        console.info("SUMMARY_UNDIMMED_MODAL_GUARD", JSON.stringify(modalHit))
        verify(!modalHit.targetOwnsHit,
               "a modal popup must still block its empty overlay without a dimmer")
        verify(!pointerInputDriver.clickItemCenter(protectedSummary).eventSent)
        compare(mainWindow.currentPageId, "workbench")
        const close = history.standardButton(Dialog.Close)
        close.forceActiveFocus()
        tryCompare(close, "activeFocus", true)
        keyClick(Qt.Key_Space)
        tryCompare(history, "visible", false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)

    }

    function test_workbench_layout_has_no_floating_overlay() {
        compare(findVisualItem(mainWindow.contentItem, "workbenchCard"), null)
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        compare(findVisualItem(mainWindow.contentItem, "workbenchCard"), null)
    }

    function test_workbench_scene_art_is_scoped_to_homepage() {
        const scene = named("workbenchSceneArt")
        compare(mainWindow.currentPageId, "workbench")
        tryCompare(scene, "visible", true)

        mainWindow.currentPageId = "settings"
        tryCompare(scene, "visible", false)

        mainWindow.currentPageId = "workbench"
        tryCompare(scene, "visible", true)
    }

    function test_visible_selection_does_not_materialize_the_task_catalog() {
        verify(waitForRendering(named("softwareRowSelector_0")))
        compare(softwareModel.batchReadsForTest(), 0)
        mouseClick(named("softwareRowSelector_0"))
        compare(softwareModel.batchReadsForTest(), 0)
        compare(softwareModel.batchUpdateSelection.length, 1)
        mouseClick(named("navItem_updates"))
        tryVerify(() => softwareModel.batchReadsForTest() > 0)
        verify(mainWindow.safeBatchUpdateChoices.length > 0)
        const only = named("batchSelectedOnly")
        verify(waitForRendering(only))
        mouseClick(only)
        const choices = named("batchUpdateChoiceList")
        tryCompare(choices, "count", 1)
        compare(choices.model[0].instanceId, softwareModel.batchUpdateSelection[0])
        const filter = named("batchInstanceSearch")
        filter.text = "does-not-match-any-installed-instance"
        tryCompare(choices, "count", 0)
        compare(softwareModel.batchUpdateSelection.length, 1)
        filter.clear()
        tryCompare(choices, "count", 1)
        mouseClick(named("navItem_workbench"))
        tryVerify(() => mainWindow.safeBatchUpdateChoices.length === 0)
    }

    function test_insight_bar_layout_and_source_drilldown() {
        resizeMainWindowToActual(900, 600)
        mainWindow.reducedMotion = true
        mouseClick(named("navItem_insights"))
        const bars = named("ecosystemBars")
        bars.model = [{manager: "mise", instanceCount: 2}]
        tryVerify(() => bars.itemAtIndex(0) !== null)
        const bar = bars.itemAtIndex(0)
        verify(waitForRendering(bar))
        const mark = findVisualItem(bar, "managerCategoryGlyph")
        verify(mark && mark.visible && mark.width > 0)
        const origin = mark.mapToItem(bars, 0, 0)
        verify(origin.x >= 0 && origin.x + mark.width <= bars.width)
        mouseClick(bar)
        tryCompare(mainWindow, "currentPageId", "sources")
        compare(mainWindow.selectedSourceAdapterId, "mise")
        compare(mainWindow.selectedSourceEvidenceId, "")
    }

    function test_theme_proxy_and_historical_verification() {
        resizeMainWindowToActual(900, 600)
        mainWindow.currentPageId = "settings"
        const selector = named("settingsTheme")
        const port = named("settingsReleasePort")
        const save = named("settingsApplyProxy")
        const mode = selector.currentIndex
        const before = port.text
        try {
            selector.activated(1)
            tryCompare(mainWindow, "darkMode", true)
            verify(mainWindow.ink.r > 0.8)
            const columnAction = named("softwareColumnSettingsButton")
            verify(columnAction.background.color.r < 0.3)
            verify(columnAction.contentItem.color.r > 0.55)
            selector.activated(2)
            compare(mainWindow.darkMode, Qt.styleHints.colorScheme === Qt.ColorScheme.Dark)
            port.text = "65536"
            tryCompare(save, "enabled", false)
            port.text = "3128"
            tryCompare(save, "enabled", true)
            save.click()
            compare(softwareModel.releaseProxyPort, 3128)
            const managerPort = named("settingsManagerPort")
            const original = managerPort.text
            managerPort.text = "8877"
            named("settingsApplyManagerProxy").click()
            compare(softwareModel.managerProxyPort, 8877)
            compare(softwareModel.releaseProxyPort, 3128)
            managerPort.text = original
            named("settingsApplyManagerProxy").click()
            verify(mainWindow.installCheckSummary({installationValidation: ["PGP","SHA-256"]}).includes("当前文件未复核"))
            verify(mainWindow.installCheckSummary({}).includes("无记录"))
        } finally {
            selector.activated(mode)
            port.text = before
            save.click()
        }
    }

    function test_low_effects_and_keyboard_navigation() {
        resizeMainWindowToActual(900, 600)
        mainWindow.requestActivate()
        tryCompare(mainWindow, "active", true)
        keyClick(Qt.Key_8, Qt.ControlModifier)
        tryCompare(mainWindow, "currentPageId", "settings")
        const toggle = named("settingsSolidSurfaces")
        verify(waitForRendering(toggle))
        const initial = toggle.checked
        const motion = mainWindow.reducedMotion
        try {
            if (!initial) mouseClick(toggle)
            tryCompare(mainWindow, "lowEffects", true)
            compare(mainWindow.reducedMotion, motion)
            keyClick(Qt.Key_5, Qt.ControlModifier)
            tryCompare(mainWindow, "currentPageId", "sources")
            keyClick(Qt.Key_F, Qt.ControlModifier)
            tryCompare(named("adapterSearch"), "activeFocus", true)
            keyClick(Qt.Key_1, Qt.ControlModifier)
            tryCompare(mainWindow, "currentPageId", "workbench")
            compare(named("softwareTable").color.a, 1)
            compare(named("navGlow_workbench").visible, false)
            compare(named("detailPanelBackdropBlur").visible, false)
        } finally {
            mainWindow.currentPageId = "settings"
            if (toggle.checked !== initial) toggle.click()
        }
        compare(mainWindow.lowEffects, initial)
    }

    function test_settings_only_policy_projection_is_deferred_on_homepage() {
        compare(mainWindow.currentPageId, "workbench")
        compare(softwareModel.updateCheckPolicyItemsReadCountForTest(), 0,
                "homepage bindings must not read the full per-instance policy projection")

        mainWindow.currentPageId = "settings"
        tryVerify(() => softwareModel.updateCheckPolicyItemsReadCountForTest() > 0,
                  1500, "opening Settings must load its real model policy rows")
        const settingsReadCount = softwareModel.updateCheckPolicyItemsReadCountForTest()
        verify(settingsReadCount > 0)

        mainWindow.currentPageId = "workbench"
        tryCompare(mainWindow, "currentPageId", "workbench")
        wait(80)
        compare(softwareModel.updateCheckPolicyItemsReadCountForTest(), settingsReadCount,
                "leaving Settings must stop reevaluating its per-instance rows")
    }

    function test_backdrop_blur_uses_frosted_scene_on_software_test_backend() {
        compare(mainWindow.backdropBlurEnabled, false)
        const panel = named("detailPanel")
        const panelBlur = named("detailPanelBackdropBlur")
        const panelTint = named("detailPanelGlassTint")
        compare(panelBlur.effectEnabled, true)
        compare(panelBlur.visible, true)
        compare(panelTint.visible, true)
        compare(panel.color.toString(), "#f0eef1fd",
                "the no-blur homepage fallback should match the approved cool lavender glass")
        const tableBlur = named("softwareTableBackdropBlur")
        compare(tableBlur.effectEnabled, false)
        compare(tableBlur.visible, false)
        const sidebarBlur = named("sidebarBackdropBlur")
        compare(sidebarBlur.effectEnabled, true)
        compare(sidebarBlur.visible, true)
        for (const surface of [panelBlur, sidebarBlur]) {
            const fallback = findVisualItem(surface, "frostedSceneFallback")
            verify(fallback !== null && fallback.visible)
            verify(fallback.sceneImage.toString().indexOf("floating-city-v3-frosted-scene.png") >= 0)
            tryVerify(() => fallback.isImageLoaded(fallback.sceneImage), 3000)
            fallback.requestPaint()
            tryVerify(() => fallback.getContext("2d").getImageData(40, 40, 1, 1).data[3] > 0,
                      3000, "the clipped native panel must actually paint its scene derivative")
        }
    }

    function test_sidebar_scene_remains_clear_below_navigation() {
        const calls = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        for (const size of [[1672,941],[1280,720],[900,600],[941,508],[640,480]]) {
            mainWindow.width = size[0]
            mainWindow.height = size[1]
            tryCompare(mainWindow.contentItem,"width",size[0])
            tryCompare(mainWindow.contentItem,"height",size[1])
            verify(waitForPolish(mainWindow))
            const blur = named("sidebarBackdropBlur")
            console.info("SIDEBAR_FADE",JSON.stringify({size:size,start:blur.bottomFadeStart,end:blur.bottomFadeEnd,height:blur.height,navBottom:named("sidebar").navigationBottom}))
            if(!mainWindow.backdropBlurEnabled) {
                const fallback = findVisualItem(blur,"frostedSceneFallback")
                tryVerify(() => fallback.isImageLoaded(fallback.sceneImage),3000)
                fallback.requestPaint()
                tryVerify(() => fallback.getContext("2d").getImageData(20,20,1,1).data[3]>0,3000)
                const bitmap=canvasBitmapSize(fallback)
                console.info("SIDEBAR_CANVAS_BITMAP",JSON.stringify({logical:[fallback.width,fallback.height],bitmap:bitmap,
                    alphaAtLogicalBottom:fallback.getContext("2d").getImageData(20,Math.floor(fallback.height-5),1,1).data[3]}))
                tryVerify(() => fallback.getContext("2d").getImageData(20,bitmap.height-5,1,1).data[3]===0,
                          3000,"the sidebar must reveal the sharp scene below its navigation")
            }
            const petals = named("workbenchForegroundPetals")
            compare(petals.visible,size[0]>=1320 && size[1]>=800)
            compare(petals.motionRunning,false)
            compare(petals.drift,0)
            if(petals.visible) {
                for(const name of ["workbenchForegroundPetalLarge","workbenchForegroundPetalSmall"])
                    tryCompare(named(name),"status",Image.Ready)
                verify(blur.bottomFadeEnd * blur.height < named("systemHealthCard").y)
            }
            if(uiCaptureDirectory.length) {
                waitForWorkbenchArtwork()
                captureMainWindow("sidebar-scene-"+size[0]+"x"+size[1]+".png")
            }
        }
        mainWindow.width=1672; mainWindow.height=941
        tryCompare(mainWindow.contentItem,"width",1672)
        tryCompare(mainWindow.contentItem,"height",941)
        verify(waitForPolish(mainWindow))
        const petals=named("workbenchForegroundPetals")
        mainWindow.reducedMotion=false
        mainWindow.sceneRunning=true
        tryCompare(petals,"motionRunning",true)
        tryVerify(() => petals.drift < -0.005,2500,"the foreground uses a live native animation")
        mainWindow.sceneRunning=false
        tryCompare(petals,"motionRunning",false)
        compare(petals.drift,0)
        mainWindow.currentPageId="software-list"
        tryCompare(petals,"visible",false)
        compare(softwareModel.manualCheckRequestCount,calls)
        compare(softwareModel.updateExecutionCallCount,executions)
    }

    function test_native_front_and_back_orbits_share_core_phase() {
        mainWindow.currentPageId = "workbench"
        tryCompare(mainWindow, "currentPageId", "workbench")
        const core = named("magicCore")
        const orbitBack = findVisualItem(core, "magicCoreCanvasOrbitBack")
        const orbitFront = findVisualItem(core, "magicCoreCanvasOrbitFront")
        verify(orbitBack !== null)
        verify(orbitFront !== null)
        compare(orbitBack.visible, true)
        compare(orbitFront.visible, true)
        verify(waitForPolish(orbitBack))
        verify(waitForPolish(orbitFront))
        const tracks = findVisualItem(core, "magicCoreFixedFrontTracks")
        verify(tracks && tracks.visible)
        verify(waitForPolish(tracks))
        tryVerify(() => tracks.available && String(tracks.toDataURL("image/png")).length > 100,
                  2000, "wait for the first cached track pixels")
        const fixedPixels = String(tracks.toDataURL("image/png"))
        const initialFrontFrame = orbitFront.toDataURL("image/png")
        const firstOrbitNode = named("orbitNode_0")
        const initialNodeOffset = firstOrbitNode.floatOffsetY

        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = true
        tryVerify(() => core.phase > 0.02, 2000,
                  "native orbit trails must use the same live phase as the core")
        tryVerify(() => Math.abs(firstOrbitNode.floatOffsetY - initialNodeOffset) > 0.02, 2000,
                  "orbit nodes must derive their float from the shared core clock")
        tryVerify(() => orbitFront.toDataURL("image/png") !== initialFrontFrame, 2000,
                  "the orbit Canvas must repaint as its phase advances")
        compare(String(tracks.toDataURL("image/png")), fixedPixels,
                "the blurred front arcs remain fixed while the highlights move")
    }

    function test_native_short_allocation_keeps_rows_and_detail_interactive() {
        const queryCount = softwareModel.manualCheckRequestCount
        mainWindow.detailPanelOpen = false
        mainWindow.reducedMotion = true
        for (const size of [{ width: 941, height: 508 }, { width: 640, height: 480 }]) {
            resizeMainWindowToActual(size.width, size.height)
            verify(waitForPolish(mainWindow.contentItem))
            tryCompare(mainWindow.contentItem, "height", size.height)
            const table = named("softwareTable")
            const list = named("softwareList")
            const filters = named("softwareFilterFlow")
            const viewport = named("softwareItemsViewport")
            verify(table.visible && list.visible)
            verify(list.height >= 31,
                   "an allocated short viewport must retain at least one complete scrollable row")
            verify(filters.mapToItem(table, 0, filters.height).y
                   <= viewport.mapToItem(table, 0, 0).y)
            verify(viewport.mapToItem(table, 0, viewport.height).y <= table.height,
                   "the list viewport must not overflow the reduced table")
            list.positionViewAtBeginning()
            const button = named("softwareRowDetailsButton_0")
            const identity = softwareModel.recordAt(0).instanceId
            const buttonPosition = button.mapToItem(mainWindow.contentItem, 0, 0)
            verify(buttonPosition.y >= 0
                   && buttonPosition.y + button.height <= mainWindow.height)
            mouseClick(button)
            tryCompare(mainWindow, "detailPanelOpen", true)
            compare(mainWindow.selectedRecord.instanceId, identity)
            const panel = named("detailPanel")
            verify(panel.y + panel.height <= mainWindow.height)
            mouseClick(named("detailPanelClose"))
            tryCompare(mainWindow, "detailPanelOpen", false)
            tryCompare(table, "visible", true)
            compare(mainWindow.currentPageId, "workbench")
            // A resize or detail transition can restart asynchronous decoding.
            // Capture the actual workbench instance only after its art is ready.
            for (const name of ["workbenchSceneArt", "workbenchHeroine", "workbenchHeroineTrain"]) {
                const image = named(name)
                if (image.visible)
                    tryCompare(image, "status", Image.Ready)
                else
                    compare(image.status, Image.Null)
            }
            const core = named("magicCore")
            for (const name of ["magicCoreReferenceGlowOverlay", "magicCoreArtwork"])
                tryCompare(findVisualItem(core, name), "status", Image.Ready)
            for (const manager of ["agent", "pacman", "flatpak", "npm", "python", "mise", "rpm"])
                tryCompare(named("orbitNodeImage_" + manager), "status", Image.Ready)
            if (uiCaptureDirectory.length > 0)
                captureMainWindow("short-native-repair-" + size.width + "x" + size.height + ".png")
        }
        compare(softwareModel.manualCheckRequestCount, queryCount)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_workbench_core_remains_visible_and_fits_responsive_stage() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(mainWindow, "visualReferenceMode", false)
        const sizes = [
            { width: 1672, height: 941, suffix: "1672x941" },
            { width: 1280, height: 720, suffix: "1280x720" },
            { width: 1024, height: 600, suffix: "1024x600" },
            { width: 900, height: 600, suffix: "900x600" },
            { width: 941, height: 508, suffix: "941x508-native-allocation" },
            { width: 640, height: 480, suffix: "640x480-minimum-fixture" }
        ]
        const stage = named("orbitalStage")
        const core = named("magicCore")
        const heroine = named("workbenchHeroine")
        const handCrystal = named("workbenchFloatingOrb")
        const cat = named("workbenchCat")
        const sidebar = named("sidebar")
        const table = named("softwareTable")
        mainWindow.applyWorkbenchLayout("默认")

        for (let i = 0; i < sizes.length; ++i) {
            mainWindow.width = sizes[i].width
            mainWindow.height = sizes[i].height
            verify(waitForPolish(mainWindow.contentItem))
            tryCompare(mainWindow, "width", sizes[i].width)
            tryCompare(mainWindow, "height", sizes[i].height)
            tryCompare(mainWindow.contentItem, "width", sizes[i].width)
            tryCompare(mainWindow.contentItem, "height", sizes[i].height)
            expandCompactSources()
            tryCompare(mainWindow, "compactOrbit", sizes[i].width < 1320)
            tryCompare(mainWindow, "shortViewport", sizes[i].height < 640)
            tryCompare(sidebar, "width", mainWindow.navWidth)
            verify(sidebar.x + sidebar.width <= mainWindow.width,
                   "the sidebar must not cover the resized content at " + sizes[i].suffix)
            compare(findVisualItem(mainWindow.contentItem, "workbenchCard"), null,
                    "layout editing must not add a floating pill at " + sizes[i].suffix)
            tryCompare(core, "visible", true)
            verify(core.width > 0 && core.height > 0,
                   "the central energy core must render at " + sizes[i].suffix)
            compare(Math.round(core.width), Math.round(mainWindow.ultraCompactDetail
                       ? Math.min(88, Math.max(72, stage.height * 0.58))
                       : Math.min(210, Math.max(120, stage.height
                           * (mainWindow.compactOrbit ? 0.48 : 0.55)))),
                    "the core must use its approved responsive scale at " + sizes[i].suffix)
            const actualCoreOverlay = findVisualItem(core, "magicCoreReferenceGlowOverlay")
            const actualCoreVolume = findVisualItem(core, "magicCoreArtwork")
            const actualCoreBadge = findVisualItem(core, "magicCoreIdentityBadge")
            const actualCoreBadgeText = findVisualItem(core, "magicCoreIdentityText")
            verify(actualCoreOverlay !== null && actualCoreVolume !== null
                   && actualCoreBadge !== null && actualCoreBadgeText !== null)
            tryCompare(actualCoreOverlay, "status", Image.Ready)
            tryCompare(actualCoreVolume, "status", Image.Ready)
            verify(actualCoreOverlay.source.toString().endsWith("magic-cube-v3-thin-flow-20261204.png"),
                   "the homepage must use its reviewed thin-flow layer without replacing the Blender volume")
            compare(core.badgeAnchor.x, mainWindow.compactOrbit ? 0.67 : 0.604)
            compare(core.badgeAnchor.y, mainWindow.compactOrbit ? 0.67 : 0.672)
            compare(Math.round(actualCoreBadge.width),
                    Math.round(core.width * (mainWindow.compactOrbit ? 0.20 : 0.17)))
            compare(actualCoreBadgeText.font.pixelSize,
                    Math.max(9, Math.round(core.width * (mainWindow.compactOrbit ? 0.11 : 0.115))))
            compare(findVisualItem(core, "magicCoreBadgeGlassHighlights").visible,
                    !mainWindow.compactOrbit,
                    "the calibrated glass badge must not alter compact core styling")
            if (sizes[i].suffix === "1672x941") {
                const corePosition = core.mapToItem(mainWindow.contentItem, 0, 0)
                verify(Math.abs(corePosition.x - 699) < 2
                       && Math.abs(corePosition.y - 318) < 2,
                       "the registered wide crystal must align with the reviewed reference region")
                compare(Math.round(core.width), 210)
                const badgePosition = actualCoreBadge.mapToItem(mainWindow.contentItem, 0, 0)
                verify(Math.abs(badgePosition.x - 826) < 2
                       && Math.abs(badgePosition.y - 459) < 2,
                       "the wide AI marker must keep the reviewed reference position")
                compare(Math.round(actualCoreBadge.width), 36)
                verify(actualCoreBadgeText.implicitWidth <= actualCoreBadge.width - 6,
                       "the enlarged AI letters must retain their glass rim")
            }
            tryCompare(cat, "visible", sizes[i].width >= 1320)
            if (sizes[i].width >= 1320) {
                const referenceCatWidth = Math.min(250, Math.max(200,
                    (mainWindow.width - mainWindow.navWidth) * 250 / 1410))
                compare(Math.round(cat.width), Math.round(referenceCatWidth))
                compare(Math.round(cat.height), Math.round(referenceCatWidth * 830 / 1683),
                        "the reviewed cat-and-cloth asset must keep its actual source proportions")
                compare(Math.round(cat.x), Math.round(mainWindow.navWidth
                            + (mainWindow.width - mainWindow.navWidth) * 26 / 1410))
                tryCompare(cat, "status", Image.Ready)
                verify(cat.source.toString().indexOf(
                           "cat-pose-registered-20261203.png") >= 0)
                verify(cat.sourceSize.width <= 1683 && cat.sourceSize.height <= 830,
                       "high-DPR decoding must not upscale the restored source")
                const visibleCatLeft = cat.x + cat.width * 64 / 1683
                const visibleCatWidth = cat.width * 1459 / 1683
                verify(visibleCatLeft >= mainWindow.navWidth,
                       "the measured alpha bounds must remain inside the scene")
                if (sizes[i].suffix === "1672x941") {
                    compare(Math.round(cat.x), 288)
                    compare(Math.round(cat.y), 510)
                    verify(visibleCatWidth > 215 && visibleCatWidth < 220,
                           "the reviewed foreground includes both the cat and its cloth")
                }
                compare(Math.round(cat.y + cat.height),
                        Math.round(mainWindow.height - mainWindow.tableHeight - 22))
                verify(cat.y + cat.height < table.y,
                       "the decorative cloth must stop before the real list controls")
            }
            tryCompare(heroine, "visible", true)
            verify(heroine.width > 0 && heroine.height > 0,
                   "the approved character layer must remain available at " + sizes[i].suffix)
            compare(heroine.opacity, sizes[i].width < 1320 ? 0.82 : 1,
                    "the heroine must keep enough contrast at " + sizes[i].suffix)
            tryCompare(heroine, "status", Image.Ready)
            const readabilitySurface = named("workbenchHeroSurface")
            verify(readabilitySurface.x + readabilitySurface.width
                   <= heroine.x + heroine.width * 830 / 1671,
                   "the title veil must not whiten the registered face region at "
                   + sizes[i].suffix)
            verify(heroine.source.toString().indexOf(
                       "heroine-head-visible-restoration-20261203.png") >= 0,
                   "the reviewed reference-derived restoration must be the rendered hero layer")
            compare(Math.round(heroine.height / heroine.width * 10000),
                    Math.round(941 / 1671 * 10000),
                    "the transparent art must preserve its actual source proportions")
            compare(Math.round(heroine.width), Math.round(mainWindow.width
                        * (mainWindow.compactOrbit ? 0.56 : 835.5 / 1672)))
            compare(Math.round(heroine.x), Math.round(mainWindow.compactOrbit
                        ? mainWindow.compactHeroineX : mainWindow.width * 416 / 1672))
            compare(Math.round(heroine.y), Math.round(mainWindow.height
                        * (mainWindow.shortViewport || mainWindow.compactOrbit ? 0.05 : 88 / 941)))
            const train = named("workbenchHeroineTrain")
            verify(train !== null)
            tryCompare(train, "status", Image.Ready)
            compare(train.visible, heroine.visible)
            compare(train.opacity, heroine.opacity)
            verify(heroine.sourceSize.width > 0 && heroine.sourceSize.width <= 1671
                   && heroine.sourceSize.height > 0 && heroine.sourceSize.height <= 941,
                   "high-DPR displays must not decode an upscaled character texture")
            verify(train.sourceSize.width > 0 && train.sourceSize.width <= 2172
                   && train.sourceSize.height > 0 && train.sourceSize.height <= 724,
                   "the costume texture must also stay within its native resolution")
            verify(train.source.toString().indexOf(
                       "dress-train-reference-restoration-20261203.png") >= 0)
            verify(train.z < heroine.z && heroine.z < cat.z,
                   "the train must stay behind the character and the foreground cat")
            compare(Math.round(train.height / train.width * 10000),
                    Math.round(724 / 2172 * 10000))
            verify(train.x >= mainWindow.navWidth && train.x + train.width <= mainWindow.width,
                   "the independently layered costume must remain within the scene")
            verify(train.y + train.height < mainWindow.height,
                   "the costume must not grow beyond the application viewport")
            tryCompare(handCrystal, "visible", true)
            compare(Math.round(handCrystal.width), Math.round(heroine.width * 0.112))
            compare(Math.round(handCrystal.height), Math.round(heroine.height * 0.16))
            verify(Math.abs(stage.x + handCrystal.x + handCrystal.width * 0.5
                            - heroine.x - heroine.width * 637.478254794145 / 1671) < 1,
                   "the native bloom must follow the restored crystal, not the retired pose")
            verify(Math.abs(stage.y + handCrystal.y + handCrystal.height * 0.5
                            - heroine.y - heroine.height * 295.972699742201 / 941 - heroine.floatOffsetY) < 1)
            if (sizes[i].suffix === "1672x941") {
                compare(Math.round(heroine.x), 416)
                compare(Math.round(heroine.y), 88)
                compare(Math.round(train.x), 370)
                compare(Math.round(train.y), 377)
                verify(Math.abs(train.y + train.height - 630.4) < 1,
                       "the reviewed independent train must reach the reference lower scene")
            }
            tryVerify(function() {
                return heroine.x >= 0
                    && heroine.x + heroine.width <= mainWindow.width
                    && heroine.y >= 0
                    && heroine.y + heroine.height <= mainWindow.height
            }, 1000, "the scaled character layer must remain within the work area at "
               + sizes[i].suffix + " (x=" + heroine.x + ", y=" + heroine.y
               + ", width=" + heroine.width + ", height=" + heroine.height + ")")

            const corePosition = core.mapToItem(stage, 0, 0)
            verify(corePosition.x >= 0 && corePosition.y >= 0
                   && corePosition.x + core.width <= stage.width
                   && corePosition.y + core.height <= stage.height,
                   "the central energy core must remain inside the hero stage at " + sizes[i].suffix)
            if (sizes[i].suffix === "1672x941") {
                verify(Math.abs(corePosition.x
                                - ((stage.width - core.width) * 0.5 - stage.width * 0.023)) <= 1,
                       "the wide-screen core center must follow the approved V3.0 composition")
                verify(Math.abs(corePosition.y
                                - ((stage.height - core.height) * 0.5 - stage.height * 0.041)) <= 1,
                       "the wide-screen core vertical center must follow the approved V3.0 composition")
            }

            const columnPairs = [
                ["softwareColumnHeader_1", "softwareRowCurrentVersion_0"],
                ["softwareColumnHeader_2", "softwareRowCandidateVersion_0"],
                ["softwareColumnHeader_3", "softwareRowSource_0"],
                ["softwareColumnHeader_4", "softwareRowInstances_0"],
                ["softwareColumnHeader_5", "softwareRowStatus_0"],
                ["softwareColumnHeader_6", "softwareRowRisk_0"],
                ["softwareColumnHeader_7", "softwareRowLastChecked_0"],
                ["softwareColumnHeader_8", "softwareRowActions_0"]
            ]
            for (let columnIndex = 0; columnIndex < columnPairs.length; ++columnIndex) {
                const header = named(columnPairs[columnIndex][0])
                const body = named(columnPairs[columnIndex][1])
                if (header.width <= 0 || body.width <= 0)
                    continue
                compare(Math.round(header.mapToItem(table, 0, 0).x),
                        Math.round(body.mapToItem(table, 0, 0).x),
                        "table header and row column must stay aligned at " + sizes[i].suffix
                            + " for " + columnPairs[columnIndex][0])
            }
            const softwareNameHeader = named("softwareColumnHeader_0")
            const softwareNameHeaderPosition = softwareNameHeader.mapToItem(table, 0, 0)
            const softwareRowIconPosition = named("softwareRowAppIcon_0").mapToItem(table, 0, 0)
            compare(Math.round(softwareNameHeaderPosition.x + softwareNameHeader.leftPadding),
                    Math.round(softwareRowIconPosition.x),
                    "the software-name header should align with the first row icon at "
                        + sizes[i].suffix)

            if (mainWindow.compactOrbit) {
                for (let nodeIndex = 0; nodeIndex < 7; ++nodeIndex) {
                    const node = named("orbitNode_" + nodeIndex)
                    if (!node.visible)
                        continue
                    const nodePosition = node.mapToItem(stage, 0, 0)
                    const overlaps = corePosition.x < nodePosition.x + node.width
                        && corePosition.x + core.width > nodePosition.x
                        && corePosition.y < nodePosition.y + node.height
                        && corePosition.y + core.height > nodePosition.y
                    verify(!overlaps,
                           "the compact central energy core must not cover visible orbit node "
                               + nodeIndex + " at " + sizes[i].suffix)
                    verify(nodePosition.x >= 0 && nodePosition.y >= -2
                           && nodePosition.x + node.width <= stage.width
                           && nodePosition.y + node.height <= stage.height + 2,
                           "every compact ecosystem node must fit the available stage")
                    for (let otherIndex = 0; otherIndex < nodeIndex; ++otherIndex) {
                        const other = named("orbitNode_" + otherIndex)
                        if (!other.visible)
                            continue
                        const otherPosition = other.mapToItem(stage, 0, 0)
                        verify(nodePosition.x + node.width <= otherPosition.x
                               || otherPosition.x + other.width <= nodePosition.x
                               || nodePosition.y + node.height <= otherPosition.y
                               || otherPosition.y + other.height <= nodePosition.y,
                               "compact nodes " + nodeIndex + " and " + otherIndex
                                   + " must not overlap at " + sizes[i].suffix)
                    }
                }
            } else {
                if (sizes[i].suffix === "1672x941") {
                    const agentNode = named("orbitNode_0")
                    const pacmanNode = named("orbitNode_1")
                    const systemNode = named("orbitNode_6")
                    const agentPosition = agentNode.mapToItem(stage, 0, 0)
                    const pacmanPosition = pacmanNode.mapToItem(stage, 0, 0)
                    const systemPosition = systemNode.mapToItem(stage, 0, 0)
                    const approvedNodeWidths = [198, 150, 150, 202, 154, 154, 184]
                    for (let nodeIndex = 0; nodeIndex < approvedNodeWidths.length; ++nodeIndex) {
                        const node = named("orbitNode_" + nodeIndex)
                        compare(Math.round(node.width), approvedNodeWidths[nodeIndex],
                                "wide orbit capsule width should match the approved reference for node "
                                    + nodeIndex)
                    }
                    compare(Math.round(agentPosition.y), 56,
                            "the AI Agent node should align with its approved wide-screen anchor")
                    compare(Math.round(pacmanPosition.y), 86,
                            "the pacman node should align with its approved wide-screen anchor")
                    verify(systemPosition.y >= stage.height * 0.58,
                           "the system-tools node should align with the lower-right reference orbit")
                    verify(systemPosition.y - agentPosition.y >= stage.height * 0.44,
                           "the two right-side reference nodes should keep their separated vertical positions")
                }
                const cat = named("workbenchCat")
                tryCompare(cat, "visible", true)
                const expectedReferenceCatWidth = Math.min(250,
                    Math.max(200, (mainWindow.width - mainWindow.navWidth) * 250 / 1410))
                tryVerify(function() { return Math.abs(cat.width - expectedReferenceCatWidth) < 1 })
                tryVerify(function() { return Math.abs(cat.height - expectedReferenceCatWidth * 830 / 1683) < 1 })
                tryVerify(function() {
                    return Math.abs(cat.x - mainWindow.navWidth
                                    - (mainWindow.width - mainWindow.navWidth) * 26 / 1410) < 1
                })
                tryCompare(cat, "status", Image.Ready)
                const expectedCatY = mainWindow.height - mainWindow.tableHeight
                    - expectedReferenceCatWidth * 830 / 1683 - 22
                tryVerify(function() { return Math.abs(cat.y - expectedCatY) < 1 })
                verify(cat.x >= mainWindow.navWidth
                       && cat.x + cat.width > mainWindow.navWidth
                       && cat.y + cat.height <= mainWindow.height - mainWindow.tableHeight,
                       "the cat subject must stay clear of the sidebar and above the table")
            }

            if (sizes[i].suffix === "1280x720") {
                compare(table.height, 250,
                        "the 720px workbench must reserve enough height for the inventory list")
                const list = named("softwareList")
                compare(list.spacing, 4,
                        "the medium viewport must preserve the compact-design row gap")
                list.positionViewAtBeginning()
                tryCompare(list, "contentY", 0)
                const fifthRow = named("softwareRow_4")
                tryVerify(() => fifthRow.visible, 1000,
                          "the fifth inventory row must be materialized at 1280x720")
                const fifthRowPosition = fifthRow.mapToItem(list, 0, 0)
                verify(fifthRowPosition.y >= 0
                       && fifthRowPosition.y + fifthRow.height <= list.height,
                       "the fifth row must not be clipped at the 1280x720 list edge")
                compare(fifthRow.height, 31,
                        "the 720px viewport must retain the two-line row height")
            }

            if (sizes[i].suffix === "900x600") {
                tryCompare(mainWindow, "shortViewport", true)
                compare(table.height, 242)
                const overview = named("workbenchOverviewMetricsRow")
                verify(overview.y + overview.height <= stage.y - 4,
                       "compact source counts must not share space with the first orbit row")
                const npmSubtitle = named("orbitNodeSubtitle_npm")
                const pythonSubtitle = named("orbitNodeSubtitle_python")
                compare(pythonSubtitle.lineCount, 1,
                        "uv/pipx evidence must fit its compact node without touching adjacent nodes")
                verify(pythonSubtitle.evidenceDetail.indexOf("pipx") >= 0)
                compare(npmSubtitle.lineCount, 1,
                        "compact npm counts must stay on one line above the uv/pipx node")
                verify(npmSubtitle.text.indexOf("Bun") >= 0
                       && npmSubtitle.evidenceDetail.indexOf("Bun") >= 0,
                       "the compact npm summary and its full evidence must retain Bun coverage")
                const filterFlow = named("softwareFilterFlow")
                verify(filterFlow.height <= 29,
                       "compact table controls must stay on one row at 900x600")
                const compactControls = [
                    "additionalSourceFilterButton",
                    "npmPipxUpdateCheckButton",
                    "softwareSortButton",
                    "softwareListModeButton",
                    "softwareGridModeButton",
                    "softwareColumnSettingsButton"
                ]
                for (let controlIndex = 0; controlIndex < compactControls.length; ++controlIndex) {
                    const control = named(compactControls[controlIndex])
                    verify(control.visible && control.Accessible.name.length > 0,
                           "compact controls must stay visible and accessible: "
                               + compactControls[controlIndex])
                }
                const list = named("softwareList")
                const fourthRow = named("softwareRow_3")
                const fourthRowPosition = fourthRow.mapToItem(list, 0, 0)
                verify(fourthRowPosition.y + fourthRow.height <= list.height,
                       "the fourth software row must remain fully visible at 900x600")
                verify(stage.y + stage.height <= table.y - 10,
                       "the short-viewport orbital stage must leave a clear gap before the software table")
                verify(heroine.width <= mainWindow.width * 0.65
                       && heroine.x >= mainWindow.navWidth
                       && heroine.x + heroine.width <= mainWindow.width,
                       "the compact heroine art must remain bounded inside the responsive work area")
            }
        }

        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
    }

    function test_orbit_node_art_scale_preserves_wide_and_compact_geometry() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        const originalReducedMotion = mainWindow.reducedMotion
        const originalDetailPanelOpen = mainWindow.detailPanelOpen
        const node = named("orbitNode_5")
        const orb = named("orbitNodePrimaryOrb_mise")
        const outerGlow = named("orbitNodeOuterGlow_mise")
        const icon = named("orbitNodeImage_mise")
        const label = named("orbitNodeLabelColumn_mise")

        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = true
        mainWindow.detailPanelOpen = false
        mainWindow.applyWorkbenchLayout("默认")

        const sizes = [
            { width: 1672, height: 941, compact: false, orbSize: 54, iconSize: 78,
              glowSize: 60, labelX: 67, labelInset: 74 },
            { width: 1280, height: 720, compact: true, orbSize: 42, iconSize: 54,
              glowSize: 46, labelX: 53, labelInset: 60 },
            { width: 900, height: 600, compact: true, orbSize: 42, iconSize: 54,
              glowSize: 46, labelX: 53, labelInset: 60 }
        ]

        for (let i = 0; i < sizes.length; ++i) {
            mainWindow.width = sizes[i].width
            mainWindow.height = sizes[i].height
            verify(waitForPolish(mainWindow.contentItem))
            tryCompare(mainWindow, "compactOrbit", sizes[i].compact)
            tryCompare(node, "compactWorkbenchGrid", sizes[i].compact)
            compare(Math.round(orb.width), sizes[i].orbSize,
                    "the primary orb should use its reference scale at " + sizes[i].width)
            compare(Math.round(orb.height), sizes[i].orbSize)
            compare(Math.round(icon.width), sizes[i].iconSize,
                    "the icon canvas should stay centered in its orb at " + sizes[i].width)
            compare(Math.round(icon.height), sizes[i].iconSize)
            compare(Math.round(outerGlow.width), sizes[i].glowSize)
            compare(Math.round(outerGlow.height), sizes[i].glowSize)
            compare(Math.round(label.x), sizes[i].labelX)
            compare(Math.round(label.width), Math.round(node.baseNodeWidth - sizes[i].labelInset))
            verify(label.x + label.width <= node.baseNodeWidth,
                   "the node label must remain inside its capsule at " + sizes[i].width)
            verify(label.x >= orb.x + orb.width,
                   "the label must not overlap the enlarged orb at " + sizes[i].width)
            for (const key of ["agent", "pacman", "flatpak", "npm", "python", "mise", "rpm"]) {
                const cleanIcon = named("orbitNodeImage_" + key)
                tryCompare(cleanIcon, "status", Image.Ready)
                verify(cleanIcon.cleanOrbFile.length > 0,
                       "the red-box nodes must load standalone clean artwork: " + key)
                verify(cleanIcon.sourceSize.width >= 256 && cleanIcon.sourceSize.width <= 1254,
                       "the decoded source must stay bounded at actual physical resolution: " + key)
                compare(cleanIcon.sourceSize.width, cleanIcon.sourceSize.height)
                verify(cleanIcon.sourceClipRect.x >= 0 && cleanIcon.sourceClipRect.y >= 0
                       && cleanIcon.sourceClipRect.x + cleanIcon.sourceClipRect.width <= cleanIcon.sourceSize.width
                       && cleanIcon.sourceClipRect.y + cleanIcon.sourceClipRect.height <= cleanIcon.sourceSize.height,
                       "the clip must use decoded coordinates, not the original 1254px coordinates: " + key)
                verify(cleanIcon.sourceClipRect.width > 0
                       && cleanIcon.sourceClipRect.width === cleanIcon.sourceClipRect.height,
                       "the independent orb must keep a square optical crop: " + key)
            }
            const npmMark = named("orbitNodeNpmOfficialMark")
            verify(npmMark !== null && npmMark.visible,
                   "the review must target the visible npm mark, not a hidden sibling")
            compare(npmMark.parent, named("orbitNodePrimaryOrb_npm"))
            tryCompare(npmMark, "status", Image.Ready)
            verify(String(npmMark.source).endsWith(sizes[i].compact
                       ? "/assets/logos/npm-square-white-mark.svg"
                       : "/assets/logos/npm-wordmark-white.svg"))
            compare(npmMark.width, sizes[i].compact ? 22 : 32)
            if (!sizes[i].compact)
                verify(Math.abs(npmMark.paintedWidth / npmMark.paintedHeight - 780 / 250) < 0.06,
                       "the npm wordmark must preserve its official aspect ratio")
        }
        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
        mainWindow.detailPanelOpen = originalDetailPanelOpen
        mainWindow.reducedMotion = originalReducedMotion
        verify(waitForPolish(mainWindow.contentItem))
    }

    function test_wide_npm_and_python_orbit_capsules_keep_a_clear_gap() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        const originalReducedMotion = mainWindow.reducedMotion
        const originalDetailPanelOpen = mainWindow.detailPanelOpen
        const npmNode = named("orbitNode_3")
        const pythonNode = named("orbitNode_4")
        const agentNode = named("orbitNode_0")
        const miseNode = named("orbitNode_5")

        mainWindow.currentPageId = "workbench"
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.reducedMotion = true
        mainWindow.detailPanelOpen = true
        mainWindow.applyWorkbenchLayout("默认")
        verify(waitForPolish(mainWindow.contentItem))
        tryCompare(mainWindow, "detailPanelFullPage", false)
        tryCompare(mainWindow, "compactOrbit", false)

        const horizontalGap = pythonNode.layoutX - (npmNode.layoutX + npmNode.width)
        verify(horizontalGap >= 12,
               "npm and uv/pipx glass capsules must not overlap at 1672x941; gap was "
               + horizontalGap)
        verify(npmNode.x >= 0 && npmNode.x + npmNode.width <= npmNode.stageWidth)
        verify(pythonNode.x >= 0 && pythonNode.x + pythonNode.width <= pythonNode.stageWidth)
        const agentMiseGap = miseNode.layoutY - (agentNode.layoutY + agentNode.height)
        verify(agentMiseGap >= 24,
               "the AI Agent and mise capsules need visual breathing room beyond their glow; gap was "
                   + agentMiseGap)
        const pythonBottomGap = pythonNode.stageHeight - (pythonNode.layoutY + pythonNode.height)
        verify(pythonBottomGap >= 24,
               "the uv/pipx capsule must keep a clear bottom margin above the inventory toolbar; gap was "
                   + pythonBottomGap)

        const statusTitle = named("topSummaryTitle_0")
        const statusValue = named("topSummaryValue_0")
        verify(!statusTitle.truncated && !statusValue.truncated,
               "the four live evidence metrics should fit in the approved wide status strip")

        mainWindow.applyWorkbenchLayout("默认")
        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
        mainWindow.detailPanelOpen = originalDetailPanelOpen
        mainWindow.reducedMotion = originalReducedMotion
        verify(waitForPolish(mainWindow.contentItem))
    }

    function test_all_visible_orbit_capsules_keep_clearance_at_supported_sizes() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        const originalReducedMotion = mainWindow.reducedMotion
        const originalDetailPanelOpen = mainWindow.detailPanelOpen
        const stage = named("orbitalStage")
        const sizes = [
            { width: 1672, height: 941, compact: false, detailOpen: true },
            { width: 1580, height: 941, compact: true, detailOpen: true },
            { width: 1440, height: 941, compact: true, detailOpen: true },
            { width: 1320, height: 941, compact: true, detailOpen: true },
            { width: 1672, height: 720, compact: true, detailOpen: false },
            { width: 1280, height: 720, compact: true, detailOpen: false },
            { width: 900, height: 600, compact: true, detailOpen: false },
            { width: 1672, height: 941, compact: false, detailOpen: true }
        ]

        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = true
        mainWindow.applyWorkbenchLayout("默认")
        for (let sizeIndex = 0; sizeIndex < sizes.length; ++sizeIndex) {
            const size = sizes[sizeIndex]
            const overlaps = []
            let observedNodes = 0
            resizeMainWindowToActual(size.width, size.height)
            mainWindow.detailPanelOpen = size.detailOpen
            expandCompactSources()
            tryCompare(mainWindow, "width", size.width)
            tryCompare(mainWindow, "height", size.height)
            tryCompare(mainWindow.contentItem, "width", size.width)
            tryCompare(mainWindow.contentItem, "height", size.height)
            tryCompare(mainWindow, "shortViewport", size.height < 640)
            const expectedNavWidth = size.width < 1000 ? (size.compact ? 56 : 76)
                : size.width < 1320 ? 212 : 262
            const expectedStageWidth = size.compact && size.detailOpen
                ? Math.max(340, size.width - Math.min(512, size.width * 0.39) - 16
                           - expectedNavWidth - 18 - 18)
                : Math.max(340, size.width - expectedNavWidth
                    - (size.detailOpen ? Math.min(512, size.width * 0.39) * 0.5 : 0) - 56)
            tryCompare(stage, "width", expectedStageWidth)
            tryCompare(mainWindow, "compactOrbit", size.compact)
            const expectedStageY = size.height < 640 ? 190
                : size.height < 700 ? 228 : size.compact && size.height <= 760 ? 224 : 245
            const expectedStageHeight = size.height < 640
                ? size.height - 242 - 18 - expectedStageY - 10
                : size.height - mainWindow.tableHeight - expectedStageY - 23
            tryCompare(stage, "height", expectedStageHeight)
            tryCompare(named("orbitNode_0"), "height", size.compact
                       ? (size.height < 640 ? 42 : 48) : 60)
            verify(waitForPolish(mainWindow))
            tryCompare(mainWindow, "orbitReflowPending", false)
            if (uiCaptureDirectory.length > 0) {
                const geometry = []
                for (let index = 0; index < 7; ++index) {
                    const item = named("orbitNode_" + index)
                    const point = item.mapToItem(stage, 0, 0)
                    geometry.push({ key: item.modelData.key, x: point.x, y: point.y,
                                    width: item.width, height: item.height })
                }
                console.log("[ORBIT_LAYOUT]", JSON.stringify({ width: mainWindow.width,
                    height: mainWindow.height, stageWidth: stage.width, stageHeight: stage.height,
                    compact: mainWindow.compactOrbit, nodes: geometry }))
                captureMainWindow("orbit-layout-" + size.width + "x" + size.height + ".png")
            }
            for (let leftIndex = 0; leftIndex < 7; ++leftIndex) {
                const left = named("orbitNode_" + leftIndex)
                if (!left.visible || !left.layoutVisible)
                    continue
                ++observedNodes
                const leftRect = left.mapToItem(stage, 0, 0)
                if (size.detailOpen) {
                    const windowRect = left.mapToItem(mainWindow.contentItem, 0, 0)
                    verify(windowRect.x + left.width + 6 <= named("detailPanel").x,
                           "the detail card must not cover any visible capsule: " + left.modelData.key)
                }
                for (let rightIndex = leftIndex + 1; rightIndex < 7; ++rightIndex) {
                    const right = named("orbitNode_" + rightIndex)
                    if (!right.visible || !right.layoutVisible)
                        continue
                    const rightRect = right.mapToItem(stage, 0, 0)
                    const separated = leftRect.x + left.width + 6 <= rightRect.x
                        || rightRect.x + right.width + 6 <= leftRect.x
                        || leftRect.y + left.height + 6 <= rightRect.y
                        || rightRect.y + right.height + 6 <= leftRect.y
                    if (!separated) {
                        overlaps.push("nodes " + leftIndex + "/" + rightIndex
                            + " at " + leftRect.x + "," + leftRect.y + " ("
                            + left.width + "x" + left.height + ") vs "
                            + rightRect.x + "," + rightRect.y + " ("
                            + right.width + "x" + right.height + ")")
                    }
                }
            }
            compare(observedNodes, 7,
                    "clearance must inspect all seven actual visible capsules, not an empty scene")
            compare(overlaps.length, 0,
                    "orbit capsules must stay visually separate at "
                        + size.width + "x" + size.height + ":\n" + overlaps.join("\n"))
        }

        resizeMainWindowToActual(originalWidth, originalHeight)
        mainWindow.detailPanelOpen = originalDetailPanelOpen
        mainWindow.reducedMotion = originalReducedMotion
        mainWindow.applyWorkbenchLayout("默认")
        verify(waitForPolish(mainWindow.contentItem))
    }

    function test_compact_workbench_layout_remains_reachable_from_header_menu() {
        mainWindow.width = 900
        mainWindow.height = 600
        tryCompare(mainWindow, "shortViewport", true)
        compare(findVisualItem(mainWindow.contentItem, "workbenchCard"), null)
        openWorkbenchLayouts()
        tryCompare(named("workbenchLayoutsDialog"), "visible", true)
        named("workbenchLayoutsDialog").close()
        mainWindow.width = 1672
        mainWindow.height = 941
    }

    function test_system_tools_orbit_preserves_category_and_identifies_rpm_evidence() {
        const originalVisualReference = softwareModel.visualReference
        const labelTexts = collectTexts(named("orbitNodeLabelColumn_rpm"))

        compare(labelTexts.length, 2)
        compare(labelTexts[0], "系统工具")
        verify(labelTexts[1].startsWith("RPM · "),
               "the production system-tools orbit must disclose that its evidence is RPM-specific")

        softwareModel.setVisualReferenceForTest(true)
        tryCompare(softwareModel, "visualReference", true)
        tryCompare(named("orbitNodeSubtitle_rpm"), "text", "210 个组件")
        softwareModel.setVisualReferenceForTest(false)
        tryCompare(softwareModel, "visualReference", false)
        tryVerify(() => named("orbitNodeSubtitle_rpm").text.startsWith("RPM · "),
                  1000, "the production subtitle should restore after leaving reference mode")

        softwareModel.setVisualReferenceForTest(originalVisualReference)
        verify(waitForPolish(mainWindow.contentItem))
    }

    function test_detail_panel_switches_to_full_page_without_losing_controls() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        const sizes = [
            { width: 1672, height: 941, fullPage: false },
            { width: 1280, height: 720, fullPage: true },
            { width: 900, height: 600, fullPage: true }
        ]
        const panel = named("detailPanel")
        const table = named("softwareTable")
        const closeButton = named("detailPanelClose")
        mainWindow.currentPageId = "workbench"

        for (let i = 0; i < sizes.length; ++i) {
            mainWindow.width = sizes[i].width
            mainWindow.height = sizes[i].height
            tryCompare(mainWindow.contentItem, "width", sizes[i].width)
            tryCompare(mainWindow.contentItem, "height", sizes[i].height)
            tryCompare(mainWindow, "compactWorkbench", sizes[i].width < 1100)
            mainWindow.setSelected(0, true, true)
            tryCompare(mainWindow, "detailPanelOpen", true)
            tryCompare(mainWindow, "detailPanelFullPage", sizes[i].fullPage)
            const expectedPanelWidth = sizes[i].fullPage
                ? mainWindow.width - mainWindow.navWidth - 32
                : Math.min(512, mainWindow.width * 0.39)
            const expectedPanelY = sizes[i].fullPage ? 64 : 84
            const expectedPanelHeight = Math.max(0, sizes[i].fullPage
                ? mainWindow.height - expectedPanelY - 16
                : Math.min(544, mainWindow.height - expectedPanelY - 16))
            tryCompare(panel, "width", expectedPanelWidth)
            tryCompare(panel, "height", expectedPanelHeight)
            tryCompare(panel, "x", sizes[i].fullPage
                       ? mainWindow.navWidth + 16
                       : mainWindow.width - expectedPanelWidth - 16)
            tryCompare(panel, "y", expectedPanelY)
            if (sizes[i].fullPage) {
                const heading = named("workbenchHeading")
                if (mainWindow.compactWorkbench) {
                    verify(!heading.visible && !named("compactWorkbenchBanner").visible,
                           "the compact detail sheet must replace the scene behind it")
                } else {
                    verify(panel.y <= heading.y && panel.z > heading.z,
                           "full-page details must cover the workbench heading")
                }
            }
            tryCompare(panel, "visible", true)
            tryCompare(closeButton, "visible", true)
            verify(panel.width > 0 && panel.height > 0,
                   "the detail surface must remain usable at " + sizes[i].width
                       + "x" + sizes[i].height)
            const closeCenterInPanel = closeButton.mapToItem(
                panel, closeButton.width / 2, closeButton.height / 2)
            verify(Math.abs(closeCenterInPanel.y - 20) <= 1,
                   "the detail close control should stay at the approved top inset at "
                       + sizes[i].width + "x" + sizes[i].height)

            const panelInside = panel.x >= mainWindow.navWidth
                && panel.x + panel.width <= mainWindow.width
                && panel.y >= 0
                && panel.y + panel.height <= mainWindow.height
            verify(panelInside,
                   "detail panel bounds at " + sizes[i].width + "x" + sizes[i].height
                       + ": x=" + panel.x + ", y=" + panel.y
                       + ", width=" + panel.width + ", height=" + panel.height
                       + ", nav=" + mainWindow.navWidth
                       + ", window=" + mainWindow.width + "x" + mainWindow.height)
            compare(table.visible, !sizes[i].fullPage,
                    "full-page detail must hide the table it covers")

            mouseClick(closeButton)
            tryCompare(mainWindow, "detailPanelOpen", false)
        }

        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
    }

    function test_all_five_detail_tabs_receive_real_clicks() {
        const tabBar = named("detailTabs")
        verify(tabBar.background !== null,
               "the detail tabs should use an explicit local background")
        compare(tabBar.background.color.a, 0,
                "the approved tab row sits directly on the glass panel")
        for (let index = 0; index < 5; ++index) {
            mouseClick(named("detailTab_" + index))
            compare(mainWindow.detailTabIndex, index)
            compare(Math.round(named("detailTabUnderline_" + index).width), 34,
                    "the selected tab should use the compact indigo underline")
        }
        const firstTab = named("detailTab_0")
        firstTab.forceActiveFocus()
        keyClick(Qt.Key_Return)
        compare(mainWindow.detailTabIndex, 0)
        const fourthTab = named("detailTab_3")
        fourthTab.forceActiveFocus()
        keyClick(Qt.Key_Space)
        compare(mainWindow.detailTabIndex, 3)
        compare(tabBar.currentIndex, 3,
                "the custom native strip must preserve keyboard activation and model synchronization")
    }

    function test_desktop_update_source_panel_is_read_only_and_requires_plan() {
        mainWindow.reducedMotion = true
        compare(softwareModel.installDesktopUpdateSourceRowForTest(), 0)
        mainWindow.setSelected(0, true, true)
        mainWindow.detailTabIndex = 3
        tryVerify(() => mainWindow.selectedDetailInstance().identityManager === "xdg-desktop")
        tryCompare(named("desktopUpdateSourcePanel"), "visible", true)
        tryCompare(named("detailPanel"), "opacity", 1)
        softwareModel.setDesktopUpdatePlanForTest(false)
        tryCompare(named("desktopUpdatePlanState"), "text", "不可执行只读检查")
        const checkButton = named("checkDesktopUpdateSourceButton")
        verify(checkButton !== null)
        compare(checkButton.enabled, false,
                "a blocked desktop update source must not start a network check")
        verify(named("desktopUpdatePlanReason").text.indexOf("网页应用") >= 0,
               "the blocked reason must stay visible")
        const detailScroll = named("detailContentScroll")
        const generateButton = named("generateDesktopUpdatePlanButton")
        verify(generateButton !== null)
        detailScroll.contentY = Math.max(0, detailScroll.contentHeight - detailScroll.height)
        wait(50)
        mouseClick(generateButton)
        compare(mainWindow.selectedDetailInstance().identityManager, "xdg-desktop",
                "the desktop plan button click must stay on the selected desktop entry")
        compare(softwareModel.desktopUpdateCheckCallCount, 0,
                "generating a plan must not query GitHub")
        softwareModel.setDesktopUpdatePlanForTest(true)
        tryCompare(named("desktopUpdatePlanState"), "text", "可只读检查 GitHub Releases latest")
        tryCompare(checkButton, "enabled", true)
        verify(named("desktopUpdatePlanTarget").text
                   .indexOf("https://api.github.com/repos/fixture/app/releases/latest") >= 0,
               "the panel must show the exact read-only GitHub Releases API URL")
        verify(named("desktopUpdateReadOnlyNotice").text.indexOf("不下载") >= 0
                   && named("desktopUpdateReadOnlyNotice").text.indexOf("不替换") >= 0,
               "the panel must state the read-only boundary")
        detailScroll.contentY = Math.max(0, detailScroll.contentHeight - detailScroll.height)
        wait(50)
        mouseClick(checkButton)
        compare(softwareModel.desktopUpdateCheckCallCount, 1)
        verify(softwareModel.desktopUpdateStatus.indexOf("只读检查") >= 0)
        tryCompare(named("desktopUpdateStatus"), "text", softwareModel.desktopUpdateStatus)
    }

    function test_appimage_safe_replacement_requires_prepare_and_confirmation() {
        mainWindow.reducedMotion = true
        compare(softwareModel.installDesktopUpdateSourceRowForTest(), 0)
        mainWindow.setSelected(0, true, true)
        mainWindow.detailTabIndex = 3
        tryVerify(() => mainWindow.selectedDetailInstance().identityManager === "xdg-desktop")
        tryCompare(named("desktopUpdateSourcePanel"), "visible", true)
        tryCompare(named("detailPanel"), "opacity", 1)
        const queries = softwareModel.manualCheckRequestCount
        const confirmations = softwareModel.pacmanConfirmationCallCount
        const executions = softwareModel.updateExecutionCallCount
        softwareModel.setAppImageReplacePlanForTest(false)
        verify(waitForPolish(mainWindow))
        tryCompare(named("appImageReplacePanel"), "visible", true)
        tryCompare(named("appImageReplacePlanState"), "text", "尚无候选检查记录")
        const prepareButton = named("prepareAppImageReplaceButton")
        compare(prepareButton.enabled, false,
                "an AppImage without a candidate check record must not be replaceable")
        verify(named("appImageReplaceReason").text.indexOf("只读检查") >= 0)
        verify(named("appImageReplaceBoundaryNotice").text.indexOf("不绕过系统级") >= 0)
        verify(named("appImageReplaceBoundaryNotice").text.indexOf("0700") >= 0)
        compare(named("rollbackAppImageReplacementButton").visible, false)

        softwareModel.setAppImageReplacePlanForTest(true)
        tryCompare(named("appImageReplacePlanState"), "text", "可准备安全替换（需显式确认）")
        tryVerify(() => prepareButton.enabled)
        tryVerify(() => named("appImageReplaceDigest").text.indexOf("0123456789abcdef") >= 0)
        verify(named("appImageReplaceTarget").text.indexOf("Fixture-1.0.0-x86_64.AppImage") >= 0)
        revealAndClick(prepareButton)
        tryVerify(() => softwareModel.appImagePrepareCallCountForTest() === 1)
        const dialog = named("appImageReplaceDialog")
        tryCompare(dialog, "opened", true)
        verify(waitForPolish(mainWindow))
        verify(named("appImageReplaceDialogTarget").text.indexOf("Fixture-1.0.0-x86_64.AppImage") >= 0)
        verify(named("appImageReplaceDialogDigest").text.indexOf("0123456789abcdef") >= 0)
        verify(named("appImageReplaceDialogNotice").text.indexOf("0700") >= 0)
        verify(named("appImageReplaceDialogNotice").text.indexOf("不绕过系统级") >= 0)
        compare(softwareModel.appImageConfirmCallCountForTest(), 0)
        mouseClick(named("cancelAppImageReplaceButton"))
        tryVerify(() => !dialog.opened)
        verify(waitForPolish(mainWindow))
        wait(300)
        compare(softwareModel.appImageConfirmCallCountForTest(), 0)
        compare(softwareModel.appImageReplaceRecords.length, 0)

        revealInFlickable(prepareButton)
        verify(pointerInputDriver.clickItemCenter(prepareButton).eventSent)
        tryVerify(() => softwareModel.appImagePrepareCallCountForTest() === 2)
        tryCompare(dialog, "opened", true)
        verify(waitForPolish(mainWindow))
        mouseClick(named("confirmAppImageReplaceButton"))
        tryVerify(() => softwareModel.appImageConfirmCallCountForTest() === 1)
        tryVerify(() => !dialog.opened)
        verify(waitForPolish(mainWindow))
        wait(300)
        tryVerify(() => softwareModel.appImageReplaceRecords.length === 1)
        verify(softwareModel.appImageReplaceStatus.indexOf("已安全替换") >= 0)
        tryVerify(() => named("appImageReplaceLastRecord").visible)
        tryVerify(() => named("rollbackAppImageReplacementButton").visible)
        revealAndClick(named("rollbackAppImageReplacementButton"))
        tryVerify(() => softwareModel.appImageRollbackCallCountForTest() === 1)
        tryVerify(() => softwareModel.appImageReplaceRecords[0].state === "rolled_back")
        verify(softwareModel.appImageReplaceStatus.indexOf("已回滚") >= 0)
        compare(softwareModel.desktopUpdateCheckCallCount, 0)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.pacmanConfirmationCallCount, confirmations)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_aur_delegated_plan_panel_requires_available_plan_and_delegates_to_helper() {
        mainWindow.reducedMotion = true
        compare(softwareModel.installAurDelegatedPlanRowForTest(), 0)
        mainWindow.setSelected(0, true, true)
        mainWindow.detailTabIndex = 3
        tryVerify(() => mainWindow.selectedDetailInstance().identityManager === "pacman")
        tryCompare(named("aurDelegatedUpdatePanel"), "visible", true)
        tryCompare(named("detailPanel"), "opacity", 1)
        softwareModel.setAurDelegatedUpdatePlanForTest(false)
        tryCompare(named("aurDelegatedUpdatePlanState"), "text", "没有可用 AUR 候选")
        const executeButton = named("executeAurDelegatedUpdateButton")
        verify(executeButton !== null)
        compare(executeButton.enabled, false,
                "a blocked AUR plan must not launch a terminal helper")
        const detailScroll = named("detailContentScroll")
        const generateButton = named("generateAurDelegatedUpdatePlanButton")
        verify(generateButton !== null)
        detailScroll.contentY = Math.max(0, detailScroll.contentHeight - detailScroll.height)
        wait(50)
        mouseClick(generateButton)
        compare(mainWindow.selectedDetailInstance().identityManager, "pacman",
                "the AUR plan button click must stay on the selected pacman instance")
        softwareModel.setAurDelegatedUpdatePlanForTest(true)
        tryCompare(named("aurDelegatedUpdatePlanState"), "text",
                   "可委托 helper 更新 · 需终端交互审阅")
        tryCompare(executeButton, "enabled", true)
        verify(named("aurDelegatedUpdatePlanCommand").text
                   .indexOf("yay -S --aur fixture-pkg") >= 0,
               "the panel must show the exact helper command without --noconfirm")
        verify(named("aurDelegatedUpdatePlanCommand").text.indexOf("--noconfirm") < 0,
               "the displayed helper command must remain interactive")
        detailScroll.contentY = Math.max(0, detailScroll.contentHeight - detailScroll.height)
        wait(50)
        mouseClick(executeButton)
        compare(softwareModel.aurDelegatedExecuteCallCount, 1)
        verify(softwareModel.aurDelegatedUpdateStatus.indexOf("已委托 yay") >= 0)
        tryCompare(named("aurDelegatedUpdateStatus"), "text",
                   softwareModel.aurDelegatedUpdateStatus)
    }

    function test_home_row_actions_open_existing_detail_without_querying() {
        verify(softwareModel.setRowUpdateEvidenceForTest(
                   0, "可更新", "candidate", "1.0.32"),
               "the Core-backed row fixture should expose candidate status")
        const actionRow = named("softwareRowActions_0")
        const updateButton = named("softwareRowDetailsButton_0")
        const moreButton0 = named("softwareRowMoreButton_0")
        tryCompare(updateButton, "text", "更新")
        compare(updateButton.width, mainWindow.compactNav ? 66 : 80,
                "the primary row action should keep the reference button width")
        compare(moreButton0.width, mainWindow.compactNav ? 28 : 38,
                "the overflow control should keep the reference button width")
        if (mainWindow.compactNav) {
            verify(Math.abs((updateButton.x + moreButton0.x + moreButton0.width) / 2
                            - actionRow.width / 2) <= 1)
        } else {
            compare(updateButton.x, 0,
                    "the primary action must align with the approved operation-column edge")
            compare(moreButton0.x, updateButton.width + 12)
            verify(moreButton0.x + moreButton0.width <= actionRow.width)
        }

        const queryCountBefore = softwareModel.manualCheckRequestCount
        const surface = named("softwareRowActionSurface_0")
        verify(surface.accented)
        mouseMove(updateButton, updateButton.width / 2, updateButton.height / 2)
        tryCompare(updateButton, "hovered", true)
        mousePress(updateButton, updateButton.width / 2, updateButton.height / 2)
        tryCompare(updateButton, "down", true)
        tryVerify(() => Math.abs(updateButton.scale - (mainWindow.reducedMotion ? 1 : 0.965)) < 0.001,
                  1500, "the real pressed button must reach its native motion endpoint")
        if (uiCaptureDirectory.length > 0) {
            verify(waitForPolish(mainWindow.contentItem))
            grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/row-update-pressed.png")
        }
        mouseRelease(updateButton, updateButton.width / 2, updateButton.height / 2)
        tryCompare(updateButton, "down", false)
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(mainWindow.selectedIndex, 0)
        compare(mainWindow.detailTabIndex, 3,
                "the candidate action must open the existing read-only plan tab")
        compare(softwareModel.manualCheckRequestCount, queryCountBefore,
                "opening a plan must not start a candidate query")
        compare(softwareModel.updateExecutionCallCount, 0,
                "opening a plan must not execute software updates")

        mainWindow.detailPanelOpen = false
        const moreButton = named("softwareRowMoreButton_1")
        mouseClick(moreButton)
        tryCompare(moreButton, "actionMenuVisible", true)
        const actionMenu = moreButton.actionMenuObject
        verify(actionMenu && actionMenu.count === 5,
               "the row overflow should expose the five existing detail sections")
        mouseClick(actionMenu.itemAt(2))
        compare(mainWindow.selectedIndex, 1)
        compare(mainWindow.detailPanelOpen, true)
        compare(mainWindow.detailTabIndex, 2,
                "the overflow menu must route only to the existing source evidence tab")
        compare(softwareModel.manualCheckRequestCount, queryCountBefore,
                "navigating detail sections must not query software sources")
        compare(softwareModel.updateExecutionCallCount, 0,
                "navigating detail sections must not dispatch a transaction")
    }

    function test_search_shortcut_targets_only_the_current_search_surface() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        const home = named("homeSearchField")
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        keyClick(Qt.Key_F, Qt.ControlModifier)
        tryCompare(home, "activeFocus", true)
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
        keyClick(Qt.Key_F, Qt.ControlModifier)
        verify(!home.activeFocus, "Ctrl+F must never focus a search field covered by the current route")
        const inventory = named("inventorySearchField")
        tryCompare(inventory, "activeFocus", true)
        keyClick(Qt.Key_M)
        tryCompare(softwareModel, "searchText", "m")
        mouseClick(named("projectDependencyAuditTab"))
        const audit = named("projectDependencyAuditTab")
        audit.forceActiveFocus()
        tryCompare(audit, "activeFocus", true)
        keyClick(Qt.Key_F, Qt.ControlModifier)
        verify(audit.activeFocus && !home.activeFocus && !inventory.activeFocus)
        mouseClick(named("navItem_agents"))
        tryCompare(mainWindow, "currentPageId", "agents")
        keyClick(Qt.Key_F, Qt.ControlModifier)
        const agentSearch = named("agentCliSearchField")
        tryCompare(agentSearch, "activeFocus", true)
        keyClick(Qt.Key_C)
        tryCompare(agentSearch, "text", "c")
        compare(softwareModel.searchText, "m",
                "the Agent page filter must remain separate from the shared software inventory query")
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_home_search_preserves_pending_input_during_refresh_and_routing() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        const previousRun = softwareModel.completedRunId
        const home = named("homeSearchField")
        try {
            home.forceActiveFocus()
            keyClick(Qt.Key_C)
            compare(home.text, "c")
            named("navItem_workbench").forceActiveFocus()
            verify(!home.activeFocus)
            softwareModel.setCompletedRunIdForTest("refresh-while-search-draft-is-pending")
            compare(home.text, "c", "a model refresh must not overwrite uncommitted user input")
            tryCompare(softwareModel, "searchText", "c")
            keyClick(Qt.Key_F, Qt.ControlModifier)
            tryCompare(home, "activeFocus", true)
            keyClick(Qt.Key_N)
            compare(home.text, "n")
            mouseClick(named("navItem_software-list"))
            tryCompare(mainWindow, "currentPageId", "software-list")
            compare(softwareModel.searchText, "n", "the shared query must be committed when leaving the workbench")
            const inventory = named("inventorySearchField")
            tryCompare(inventory, "text", "n")
            keyClick(Qt.Key_F, Qt.ControlModifier)
            keyClick(Qt.Key_M)
            tryCompare(softwareModel, "searchText", "m")
            mouseClick(named("navItem_workbench"))
            tryCompare(mainWindow, "currentPageId", "workbench")
            tryCompare(home, "text", "m")
        } finally {
            softwareModel.setCompletedRunIdForTest(previousRun)
            softwareModel.setSearchText("")
        }
    }

    function test_tiled_workbench_title_stack_uses_rendered_text_bounds() {
        const heading = named("workbenchHeading")
        const subtitle = named("pageSubtitle")
        const metrics = named("workbenchOverviewMetricsRow")
        const sources = named("compactWorkbenchSourcesButton")
        const banner = named("compactWorkbenchBanner")
        for (const size of [[917,1030], [640,480], [900,600], [941,640], [1024,768], [1099,1030]]) {
            resizeMainWindowToActual(size[0], size[1])
            tryCompare(banner, "visible", true)
            verify(waitForPolish(mainWindow.contentItem))
            verify(heading.y >= banner.y && heading.visible && subtitle.visible)
            verify(heading.y + heading.height <= subtitle.y, "heading overlaps subtitle at " + size)
            verify(subtitle.y + subtitle.height <= metrics.y, "subtitle overlaps counts at " + size)
            verify(metrics.y + metrics.height <= sources.y, "counts overlap action at " + size)
            verify(sources.y + sources.height <= banner.y + banner.height)
            verify(banner.y + banner.height <= named("softwareTable").y)
            verify(named("compactMotionToggle").visible)
            compare(named("sidebarHealthProgress").visible,
                    !named("systemHealthCard").compactLayout && !mainWindow.compactSidebar,
                    "health evidence rows follow the condensed sidebar card at " + size)
        }
    }

    function test_compact_workbench_prioritizes_inventory_and_keeps_sources_reachable() {
        mainWindow.reducedMotion = true
        const queryCount = softwareModel.manualCheckRequestCount
        const executionCount = softwareModel.updateExecutionCallCount
        const banner = named("compactWorkbenchBanner")
        const table = named("softwareTable")
        const list = named("softwareList")
        const stage = named("orbitalStage")
        for (const size of [[640, 480], [941, 508], [900, 600]]) {
            resizeMainWindowToActual(size[0], size[1])
            tryCompare(banner, "visible", true)
            compare(stage.visible, false)
            verify(banner.clip && banner.x === table.x && banner.width === table.width)
            verify(table.y >= banner.y + banner.height && table.y < mainWindow.height / 2)
            verify(table.height > mainWindow.height / 2, "inventory must own most of the compact viewport")
            verify(named("softwareFilterFlow").height <= 29, "inventory controls must stay on one line")
            list.positionViewAtBeginning()
            list.forceLayout()
            const fifth = named("softwareRow_4")
            const rowY = fifth.mapToItem(list, 0, 0).y
            verify(rowY >= 0 && rowY + fifth.height <= list.height + 0.5,
                   "the first five records must remain fully visible")
        }

        const sources = named("compactWorkbenchSourcesButton")
        mouseClick(sources)
        tryCompare(stage, "visible", true)
        compare(banner.visible, false)
        compare(sources.text, "返回清单")
        mouseClick(sources)
        tryCompare(banner, "visible", true)
        compare(stage.visible, false)

        mouseClick(named("additionalSourceFilterButton"))
        tryCompare(named("additionalSourceFilterMenu"), "visible", true)
        mouseClick(named("compactCategoryFilter_13"))
        tryCompare(softwareModel, "filterMode", 13)
        compare(named("additionalSourceFilterButton").text, "CLI 工具")
        mouseClick(named("softwareFilterButton_0"))
        tryCompare(softwareModel, "filterMode", 0)

        resizeMainWindowToActual(1672, 941)
        tryCompare(banner, "visible", false)
        verify(stage.visible)
        resizeMainWindowToActual(640, 480)
        tryCompare(stage, "visible", false)
        verify(banner.visible)
        compare(softwareModel.manualCheckRequestCount, queryCount)
        compare(softwareModel.updateExecutionCallCount, executionCount)
    }

    function test_compact_workbench_grid_supports_keyboard_details_and_focus_return() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(900, 600)
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        const toggle = named("softwareGridModeButton")
        toggle.forceActiveFocus()
        keyClick(Qt.Key_Space)
        tryCompare(mainWindow, "gridViewMode", true)
        const grid = named("softwareGrid")
        verify(grid.visible && grid.activeFocusOnTab, "the grid must be reachable from keyboard navigation")
        for (let tab = 0; tab < 6 && !grid.activeFocus; ++tab)
            keyClick(Qt.Key_Tab)
        tryCompare(grid, "activeFocus", true)
        tryCompare(grid, "currentIndex", 0)
        keyClick(Qt.Key_Right)
        tryCompare(grid, "currentIndex", 1)
        const id = softwareModel.recordAt(1).instanceId
        keyClick(Qt.Key_Return)
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(mainWindow.selectedRecord.instanceId, id)
        verify(!named("softwareTable").visible)
        tryCompare(named("detailPanelClose"), "activeFocus", true)
        if (uiCaptureDirectory.length)
            captureMainWindow("keyboard-opened-details-900x600.png")
        keyClick(Qt.Key_Escape)
        tryCompare(mainWindow, "detailPanelOpen", false)
        tryCompare(grid, "activeFocus", true)
        compare(softwareModel.recordAt(grid.currentIndex).instanceId, id)
        if (uiCaptureDirectory.length)
            captureMainWindow("keyboard-focus-returned-to-grid-900x600.png")
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_full_page_detail_restores_table_focus_after_model_reorder() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(900, 600)
        const row = named("softwareRow_1")
        row.forceActiveFocus()
        const id = softwareModel.recordAt(1).instanceId
        keyClick(Qt.Key_Return)
        tryCompare(mainWindow, "detailPanelOpen", true)
        verify(!named("softwareTable").visible)
        const close = named("detailPanelClose")
        tryCompare(close, "activeFocus", true)
        compare(mainWindow.selectedRecord.instanceId, id)
        softwareModel.toggleSortOrder()
        tryCompare(close, "activeFocus", true)
        compare(mainWindow.selectedRecord.instanceId, id)
        keyClick(Qt.Key_Escape)
        tryCompare(mainWindow, "detailPanelOpen", false)
        const index = mainWindow.selectedIndex
        const returnedRow = named("softwareRow_" + index)
        tryCompare(returnedRow, "activeFocus", true)
        compare(softwareModel.recordAt(index).instanceId, id)
        const view = named("softwareList")
        const position = returnedRow.mapToItem(view, 0, 0)
        verify(position.y >= 0 && position.y + returnedRow.height <= view.height + 0.5)
    }

    function test_routed_inventory_list_works_with_the_keyboard() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(900, 600)
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
        const view = named("inventoryPageList")
        verify(view.visible && view.activeFocusOnTab, "software inventory must be reachable by Tab")
        view.forceActiveFocus()
        tryCompare(view, "currentIndex", 0)
        keyClick(Qt.Key_Down)
        tryCompare(view, "currentIndex", 1)
        keyClick(Qt.Key_Return)
        tryCompare(mainWindow, "currentPageId", "workbench")
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(mainWindow.selectedRecord.instanceId, softwareModel.recordAt(1).instanceId)
        tryCompare(named("detailPanelClose"), "activeFocus", true)
    }

    function test_ultra_compact_table_reveals_keyboard_rows_as_the_view_scrolls() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(640, 480)
        expandCompactSources()
        const list = named("softwareList")
        verify(list.height > 31 && softwareModel.visibleCount >= 5)
        const first = named("softwareRow_0")
        first.forceActiveFocus()
        compare(first.activeFocus, true)

        for (let index = 1; index <= 4; ++index) {
            keyClick(Qt.Key_Down)
            tryCompare(list, "currentIndex", index)
            const row = named("softwareRow_" + index)
            tryCompare(row, "activeFocus", true)
            const y = row.mapToItem(list, 0, 0).y
            verify(y >= -0.5 && y + row.height <= list.height + 0.5,
                   "focused row " + index + " must be scrolled fully into view")
            verify(!mainWindow.detailPanelOpen,
                   "moving keyboard focus must not activate a detail row")
        }
        verify(list.contentY > 0)
        keyClick(Qt.Key_Up)
        tryCompare(named("softwareRow_3"), "activeFocus", true)
        if (uiCaptureDirectory.length)
            captureMainWindow("keyboard-list-scrolled-640x480.png")
    }

    function test_table_tab_reveals_the_focused_row_control() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(640, 480)
        expandCompactSources()
        const view = named("softwareList")
        const first = named("softwareRow_0")
        first.forceActiveFocus()
        tryCompare(first, "activeFocus", true)
        const initialContentY = view.contentY
        let rowCount = 0
        for (let step = 0; step < 12; ++step) {
            keyClick(Qt.Key_Tab)
            const target = mainWindow.activeFocusItem
            let row = target
            while (row && row.parent !== view.contentItem)
                row = row.parent
            if (!row || !row.objectName.startsWith("softwareRow_"))
                continue
            ++rowCount
            const y = target.mapToItem(view, 0, 0).y
            verify(y >= -0.5 && y + target.height <= view.height + 0.5,
                   "Tab reached a clipped table target " + target.objectName
                   + " y=" + y + " height=" + target.height + " viewport=" + view.height)
        }
        verify(rowCount >= 4 && view.contentY > initialContentY,
               "keyboard Tab should have reached multiple rows and moved the viewport")
    }

    function test_ultra_compact_grid_keeps_focused_cards_inside_its_viewport() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(640, 480)
        expandCompactSources()
        const toggle = named("softwareGridModeButton")
        toggle.forceActiveFocus()
        keyClick(Qt.Key_Space)
        const grid = named("softwareGrid")
        tryCompare(grid, "visible", true)
        grid.forceActiveFocus()
        tryVerify(() => grid.currentItem !== null)
        const card = grid.currentItem
        const y = card.mapToItem(grid, 0, 0).y
        verify(y >= -0.5 && y + card.height <= grid.height + 0.5,
               "full focused card must be visible: card height="
               + card.height + " and view height=" + grid.height)
        keyClick(Qt.Key_Down)
        tryVerify(() => grid.currentIndex > 0)
        tryVerify(() => {
            const focusedCard = grid.currentItem
            if (!focusedCard)
                return false
            const after = focusedCard.mapToItem(grid, 0, 0).y
            return after >= -0.5 && after + focusedCard.height <= grid.height + 0.5
        }, 1000, "keyboard navigation must reveal the next complete card")
        if (uiCaptureDirectory.length)
            captureMainWindow("keyboard-grid-full-card-640x480.png")
    }

    function test_detail_scroll_reveals_keyboard_focused_authorization_control() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(640, 480)
        const row = named("softwareRow_0")
        row.forceActiveFocus()
        keyClick(Qt.Key_Return)
        tryCompare(mainWindow, "detailPanelOpen", true)
        mainWindow.detailTabIndex = 1
        const close = named("detailPanelClose")
        tryCompare(close, "activeFocus", true)
        verify(waitForPolish(mainWindow))
        const viewport = named("detailContentScroll")
        const grant = named("npmGrantAuthorizationButton")
        const initialY = grant.mapToItem(viewport, 0, 0).y
        verify(grant.enabled && grant.visible
                && initialY + grant.height > viewport.height,
               "the actual authorization control should begin below the short detail viewport; y="
               + initialY + " height=" + grant.height + " viewport=" + viewport.height)
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        for (let step = 0; step < 26 && !grant.activeFocus; ++step)
            keyClick(Qt.Key_Tab)
        tryCompare(grant, "activeFocus", true)
        tryVerify(() => {
            const y = grant.mapToItem(viewport, 0, 0).y
            return y >= -0.5 && y + grant.height <= viewport.height + 0.5
        }, 1000, "Tab reached the authorization control but left it hidden by the detail scroll clip")
        verify(viewport.contentY > 0)
        if (uiCaptureDirectory.length)
            captureMainWindow("keyboard-detail-authorization-visible-640x480.png")
        verify(!named("npmAuthorizationConfirmDialog").visible)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_workbench_grid_distinguishes_candidates_from_check_status() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(640, 480)
        mouseClick(named("softwareGridModeButton"))
        tryCompare(mainWindow, "gridViewMode", true)
        const card = named("softwareGridRow_0")
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount

        function containsText(item, value) {
            if (item.text === value)
                return true
            for (const child of item.children) {
                if (containsText(child, value))
                    return true
            }
            return false
        }

        const states = [
            { state: "unknown", label: "未检查", version: "未检查", shown: "未检查" },
            { state: "unknown", label: "未检查", version: "1.8.0", shown: "未检查" },
            { state: "candidate", label: "可更新", version: "1.9.0", shown: "1.9.0 · 可更新" },
            { state: "candidate", label: "候选信息不完整", version: "候选信息不完整", shown: "候选信息不完整" },
            { state: "unavailable", label: "检查已取消", version: "1.9.0", shown: "检查已取消" },
            { state: "unavailable", label: "检查不可用", version: "1.9.0", shown: "检查不可用" },
            { state: "up_to_date", label: "所查渠道无更新", version: "所查渠道无更新", shown: "所查渠道无更新" }
        ]
        for (const entry of states) {
            verify(softwareModel.setRowUpdateEvidenceForTest(0, entry.label, entry.state, entry.version))
            tryVerify(() => containsText(card, entry.shown), 1500,
                      "grid must show exactly the state and candidate evidence for " + entry.label)
            if (entry.state !== "candidate") {
                verify(!containsText(card, entry.version + " · " + entry.label))
            }
        }
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_home_search_clear_control_matches_reference_and_clears_model() {
        mainWindow.width = 1672
        mainWindow.height = 941
        const searchShell = named("homeSearchShell")
        const searchField = named("homeSearchField")
        const shortcut = named("homeSearchShortcut")
        const clearButton = named("clearSearchButton")
        verify(searchShell && searchField && shortcut && clearButton,
               "the homepage search and its clear control must be discoverable")
        tryCompare(searchShell, "width", 496)
        const shortcutPosition = shortcut.mapToItem(searchShell, 0, 0)
        const clearPosition = clearButton.mapToItem(searchShell, 0, 0)
        compare(Math.round(shortcutPosition.x), 427,
                "the Ctrl keycap should align with the approved reference inset")
        compare(Math.round(clearPosition.x), 460,
                "the clear control should sit beside Ctrl with the approved gap")
        compare(clearButton.width, 20)
        compare(clearButton.height, 23)
        const shortcutLabel = named("homeSearchShortcutLabel")
        compare(shortcutLabel.text, "Ctrl+F")
        verify(shortcutLabel.contentWidth <= shortcutLabel.width)
        compare(Math.round(searchShell.width - clearPosition.x - clearButton.width), 16,
                "the search action group should retain the reference right inset")
        verify(clearButton.visible,
               "the approved search chrome keeps the clear control visible while empty")
        compare(searchField.placeholderText, "搜索软件、包名、命令、描述…")

        const queryCountBefore = softwareModel.manualCheckRequestCount
        searchField.forceActiveFocus()
        keyClick(Qt.Key_C)
        keyClick(Qt.Key_L)
        keyClick(Qt.Key_A)
        keyClick(Qt.Key_U)
        keyClick(Qt.Key_D)
        keyClick(Qt.Key_E)
        tryCompare(searchField, "text", "claude")
        compare(searchField.placeholderText, "",
                "the search hint must disappear as soon as a query is visible")
        tryCompare(softwareModel, "searchText", "claude", 1500)
        mouseClick(clearButton)
        tryCompare(searchField, "text", "")
        compare(searchField.placeholderText, "搜索软件、包名、命令、描述…",
                "clearing the query should restore the search hint inside its field")
        tryCompare(softwareModel, "searchText", "", 1500)
        verify(clearButton.visible,
               "the clear control remains available after clearing the text")
        compare(softwareModel.manualCheckRequestCount, queryCountBefore,
                "editing and clearing search must not query update sources")
    }

    function test_navigation_glyphs_use_scalable_native_marks() {
        resizeMainWindowToActual(1672, 941)
        const pageIds = ["workbench", "software-list", "agents", "updates",
                         "sources", "insights", "recovery", "settings"]
        for (let index = 0; index < pageIds.length; ++index) {
            const glyph = named("navGlyph_" + pageIds[index])
            compare(glyph.width, 20)
            compare(glyph.height, 20)
            const artwork = named("navigationArtwork_" + pageIds[index])
            if (pageIds[index] === "workbench") {
                tryCompare(artwork, "status", Image.Ready)
                console.info("NAVIGATION_HOME_DECODE", JSON.stringify({
                    width: artwork.width, height: artwork.height,
                    sourceWidth: artwork.sourceSize.width,
                    sourceHeight: artwork.sourceSize.height,
                    dpr: pointerInputDriver.geometryFor(artwork).devicePixelRatio
                }))
                const dpr = pointerInputDriver.geometryFor(artwork).devicePixelRatio
                verify(artwork.sourceSize.width >= Math.ceil(artwork.width * dpr)
                       && artwork.sourceSize.height >= Math.ceil(artwork.height * dpr),
                       "the home SVG must decode enough pixels for its actual screen size")
                verify(artwork.source.toString().indexOf("assets/nav/") >= 0)
            } else {
                verify(!artwork.visible,
                       "screen-crop pixels must not be layered behind a native navigation mark")
                verify(glyph.vectorPath.length > 0)
                verify(named("navigationVector_" + pageIds[index]).visible)
            }
            verify(artwork.source.toString().indexOf("approved_reference_1672x941.png") < 0,
                   "the full-page reference must not be an interactive icon source")
            compare(findVisualItem(mainWindow.contentItem, "navGlyphImage_" + pageIds[index]), null,
                    "legacy image layers must not be stacked over the custom vector mark")
        }
        if (uiCaptureDirectory.length) {
            mainWindow.reducedMotion = true
            captureMainWindow("navigation-native-strokes.png")
        }

    }

    function test_reference_art_and_icons_remain_decorative_while_controls_work() {
        const inventoryNavBeforeReference = named("navMouseArea_software-list")
        const scene = named("workbenchSceneArt")
        tryVerify(() => scene.status === Image.Ready, 4000,
                  "recreated scene failed to load from " + scene.source.toString())
        verify(scene.source.toString().indexOf("floating-city-railing-restored-20261203.png") >= 0,
               "the workbench should use the newly redrawn reference-matched illustration")
        verify(scene.visible, "the recreated scene belongs behind the workbench content")
        verify(scene.width === mainWindow.width && scene.height === mainWindow.height,
               "the hero illustration must stay in the central workbench art area")
        verify(findVisualItem(mainWindow.contentItem, "workbenchFloatingOrb") !== null,
               "the reference hero includes a separate floating orb")
        verify(findVisualItem(mainWindow.contentItem, "orbitNodeGlyph_flatpak") !== null,
               "the Flatpak node uses a purpose-drawn vector glyph")
        const images = collectImages(mainWindow.contentItem)
        verify(images.length >= 1,
               "the workbench should render its hero illustration")
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(named("topSummaryTitle_0"), "text", "系统健康")
        tryCompare(named("topSummaryValue_0"), "text", "良好")
        tryCompare(named("topSummaryTitle_1"), "text", "待更新")
        tryCompare(named("topSummaryValue_1"), "text", "12")
        tryCompare(named("topSummaryTitle_2"), "text", "风险项")
        tryCompare(named("topSummaryValue_2"), "text", "2")
        tryCompare(named("topSummaryTitle_3"), "text", "运行中")
        tryCompare(named("topSummaryValue_3"), "text", "3")
        const summaryGlyphNames = ["health", "updates", "risk", "activity"]
        for (let index = 0; index < summaryGlyphNames.length; ++index) {
            const glyph = named("topSummaryGlyph_" + index)
            const content = named("topSummaryContent_" + index)
            const title = named("topSummaryTitle_" + index)
            verify(glyph.visible, "approved summary icon %1 must be rendered".arg(index))
            compare(glyph.glyphName, summaryGlyphNames[index])
            compare(glyph.readyForVisuals, true)
            const symbolNames = [
                "summaryHealthGlyphShape", "summaryUpdatesGlyphShape",
                "summaryRiskGlyphShape", "summaryActivityGlyphShape"
            ]
            const symbol = findVisualItem(glyph, symbolNames[index])
            verify(symbol !== null && symbol.visible,
                   "reference status icon must use the native shape for " + summaryGlyphNames[index])
            compare(glyph.x, 10)
            compare(glyph.width, 24)
            compare(content.x, 40,
                    "status copy must sit beside the icon within its own summary column")
            compare(title.font.pixelSize, 12)
            compare(named("topSummaryValue_" + index).font.pixelSize, 14)
            verify(!title.truncated,
                   "summary label %1 must remain legible at the approved wide viewport".arg(index))
        }
        verify(named("navMouseArea_software-list") === inventoryNavBeforeReference,
               "reference-only count changes must not recreate navigation hit targets")
        compare(named("detailPanel").x, 1144)
        compare(named("detailPanel").width, 512)
        compare(named("detailHeaderAppIcon").width, 64)
        compare(named("softwareRowAppIcon_0").width, 30)
        verify(named("detailHeaderAppIcon").source.toString().indexOf(
                   "app_icon_claude_code_reference_crop.png") >= 0,
               "the approved Claude reference icon should be used by the visual fixture: "
                   + named("detailHeaderAppIcon").source)
        verify(mainWindow.appIconForRecord({ displayName: "Cursor", iconName: "cursor" }).toString().indexOf(
                   "app_icon_cursor_reference_crop.png") >= 0)
        verify(mainWindow.appIconForRecord({ displayName: "Unknown app" }).toString().length === 0,
               "unknown applications must not borrow another application's icon")
        compare(mainWindow.appIconForRecord({ displayName: "Mnemon", iconName: "utilities-terminal" }), "")
        const verifiedAssets = {
            "cosmos-brand-python": "python-logo-only.svg",
            "cosmos-brand-git": "Git-Icon-1788C.svg",
            "cosmos-brand-nodejs": "jsIconGreen.svg",
            "cosmos-brand-mnemon": "mnemon-official.svg",
            "cosmos-brand-zamak": "zamak-official.png",
            "cosmos-local-antigravity-cli": "antigravity-cli-local.svg"
        }
        for (const iconName in verifiedAssets)
            verify(mainWindow.appIconForRecord({ iconName: iconName }).toString().endsWith(verifiedAssets[iconName]))
        verify(mainWindow.packageFallbackIcon.toString().endsWith("software-package-fallback.svg"))
        verify(named("detailHeaderAppIcon").source.toString().indexOf(
                   "approved_reference_1672x941.png") < 0)
        compare(mainWindow.currentPageId, "workbench")
        verify(waitForPolish(mainWindow.contentItem))
        const inventoryNavInput = named("navMouseArea_software-list")
        verify(inventoryNavInput.enabled && inventoryNavInput.width > 0
               && inventoryNavInput.height > 0)
        mouseClick(inventoryNavInput)
        tryCompare(mainWindow, "currentPageId", "software-list")
        verify(named("navItem_workbench").visible)
        verify(named("softwareInventoryTab").visible)
    }

    function test_ambient_motion_runs_and_stops_with_reduced_motion() {
        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = true
        const motionButton = named("softwareSortButton")
        const motionToolButton = named("workbenchMoreActionsButton")
        const orbitNode = named("orbitNode_0")
        const softwareRow = named("softwareRow_0")
        const homeGlyph = named("navGlyph_workbench")
        homeGlyph.active = true
        compare(motionButton.motionTransitionDuration, 165)
        compare(motionToolButton.motionTransitionDuration, 120)
        tryCompare(homeGlyph, "scale", 1.08, 500)
        mouseMove(motionButton, motionButton.width / 2, motionButton.height / 2, 0)
        tryCompare(motionButton, "hovered", true)
        tryVerify(() => motionButton.scale > 1.0, 500,
                  "normal motion mode should animate button hover scale")
        const core = named("magicCore")
        const coreGlow = findVisualItem(core, "magicCoreReferenceGlowOverlay")
        const coreArtwork = findVisualItem(core, "magicCoreArtwork")
        const coreAssembly = findVisualItem(core, "magicCoreVisualAssembly")
        const coreOrbitFront = findVisualItem(core, "magicCoreCanvasOrbitFront")
        const handCrystal = named("workbenchFloatingOrb")
        const heroine = named("workbenchHeroine")
        verify(coreGlow !== null)
        verify(coreArtwork !== null)
        verify(coreOrbitFront !== null)
        compare(core.softwareRenderer,
                GraphicsInfo.api === GraphicsInfo.Software || mainWindow.softwareOpenGLRenderer,
                "the core should adapt to Qt Quick's backend and detected software OpenGL renderer")
        compare(core.phaseIntervalMs, core.softwareRenderer ? 32 : 24,
                "software rendering should use a lighter orbit update cadence")
        compare(core.orbitShadowBlur, core.softwareRenderer
                    ? Math.max(2, core.width * 0.018) : Math.max(5, core.width * 0.04),
                "software orbit glow should use a smaller blur while the GPU path stays unchanged")
        core.softwareRendererOverride = true
        compare(core.softwareRenderer, true,
                "a detected llvmpipe/SwiftShader renderer should use the lightweight core path")
        compare(core.phaseIntervalMs, 32,
                "software OpenGL should keep a responsive low-cost core cadence")
        compare(core.orbitShadowBlur, Math.max(1, core.width * 0.01))
        core.softwareRendererOverride = false
        compare(core.softwareRenderer,
                GraphicsInfo.api === GraphicsInfo.Software || mainWindow.softwareOpenGLRenderer)
        compare(core.phaseIntervalMs, core.softwareRenderer ? 32 : 24)
        compare(coreArtwork.opacity, 0.46,
                "the Blender volume should contribute visibly to the crystal body")
        verify(coreArtwork.z < coreGlow.z && coreGlow.z < coreOrbitFront.z,
               "the Blender volume must stay behind the crisp approved glyph and front orbit")
        tryCompare(heroine, "status", Image.Ready)
        tryCompare(handCrystal, "crystalMotionRunning", true)
        const initialCrystalOpacity = handCrystal.opacity
        const initialHeroineOffset = heroine.floatOffsetY
        tryVerify(() => Math.abs(handCrystal.opacity - initialCrystalOpacity) > 0.01, 3000,
                  "the palm crystal glow should breathe while scene motion is enabled")
        compare(initialHeroineOffset, 0,
                "the large character artwork should remain anchored to the reference composition")
        const heroineStationaryStart = Date.now()
        tryVerify(() => Date.now() - heroineStationaryStart >= 2200
                      && heroine.floatOffsetY === initialHeroineOffset, 3000,
                  "scene motion should not translate the large character texture")
        tryCompare(core, "running", true)
        tryVerify(() => core.floatOffset < -0.02, 2000,
                  "the crystal must actually animate, not merely expose a running flag")
        tryVerify(() => core.breatheScale > 1.025, 6500,
                  "the Blender crystal must reach the visible crest of its slow breathing cycle")
        tryVerify(() => coreAssembly.scale > 1.025, 6500,
                  "the complete core assembly must reach the same breathing crest")
        const volumeCenter = coreArtwork.mapToItem(core,
                                                   coreArtwork.width / 2, coreArtwork.height / 2)
        const glowCenter = coreGlow.mapToItem(core, coreGlow.width / 2, coreGlow.height / 2)
        console.info("[CORE_LAYER_ALIGNMENT]", JSON.stringify({
            phase: core.phase, scale: coreAssembly.scale, floatOffset: core.floatOffset,
            volumeCenter: {x: volumeCenter.x, y: volumeCenter.y},
            overlayCenter: {x: glowCenter.x, y: glowCenter.y}
        }))
        verify(Math.abs(volumeCenter.x - glowCenter.x) < 0.5
               && Math.abs(volumeCenter.y - glowCenter.y) < 0.5,
               "volume and prompt overlay must stay registered during floating motion")
        if (uiCaptureDirectory.length > 0)
            grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/core-motion-crest.png")
        tryVerify(() => core.breatheScale < 0.975, 6500,
                  "the Blender crystal must return through the low point of its breathing cycle")
        tryVerify(() => coreAssembly.scale < 0.975, 6500,
                  "the complete core assembly must return through its breathing low point")
        if (uiCaptureDirectory.length > 0)
            grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/core-motion-trough.png")
        tryVerify(() => core.phase > 0.02, 2000,
                  "the QSB orbit phase must advance while motion is enabled")
        tryCompare(named("petalParticleSystem"), "running", true)
        mainWindow.setMotionPreference(true)
        tryCompare(mainWindow, "reducedMotion", true)
        tryCompare(motionButton, "motionTransitionDuration", 0)
        tryCompare(motionToolButton, "motionTransitionDuration", 0)
        tryCompare(homeGlyph, "scale", 1.0, 500,
                   "reduced motion should keep the selected navigation glyph at its base scale")
        mouseMove(motionButton, motionButton.width / 2, motionButton.height / 2, 0)
        tryCompare(motionButton, "hovered", true)
        compare(motionButton.scale, 1.0,
                "reduced motion should retain hover feedback without scaling the button")
        mouseMove(motionToolButton, motionToolButton.width / 2,
                  motionToolButton.height / 2, 0)
        tryCompare(motionToolButton, "hovered", true)
        compare(motionToolButton.scale, 1.0,
                "reduced motion should retain hover feedback without scaling the tool button")
        orbitNode.nodeHovered = true
        compare(orbitNode.scale, 1.0,
                "reduced motion should keep hovered orbit nodes stationary")
        orbitNode.nodeHovered = false
        softwareRow.rowHovered = true
        compare(softwareRow.scale, 1.0,
                "reduced motion should keep hovered software rows stationary")
        softwareRow.rowHovered = false
        tryCompare(core, "running", false)
        tryCompare(core, "floatOffset", 0)
        tryCompare(core, "breatheScale", 1)
        tryCompare(coreGlow, "scale", 1)
        tryCompare(coreArtwork, "scale", 1)
        tryCompare(core, "phase", 0)
        tryCompare(handCrystal, "crystalMotionRunning", false)
        tryCompare(handCrystal, "scale", 1)
        tryCompare(handCrystal, "opacity", 0.82)
        tryCompare(heroine, "floatOffsetY", 0)
        tryCompare(named("petalParticleSystem"), "running", false)
        mainWindow.setMotionPreference(false)
        tryCompare(mainWindow, "reducedMotion", false)
        tryCompare(motionButton, "motionTransitionDuration", 165)
        tryCompare(motionToolButton, "motionTransitionDuration", 120)
        mainWindow.setMotionPreference(true)
        tryCompare(mainWindow, "reducedMotion", true)
        mainWindow.currentPageId = "settings"
        const page = named("routedPage")
        tryCompare(page, "routeOpacity", 1)
        tryCompare(page, "routeOffset", 0)
    }

    function test_overview_pulse_stops_on_other_pages_and_resets_scale() {
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = false
        mainWindow.softwareOpenGLRenderer = false
        mainWindow.sceneRunning = true
        const metric = named("workbenchOverviewMetric_0")
        const queries = softwareModel.manualCheckRequestCount
        tryCompare(metric, "pulseAnimationRunning", true)
        tryVerify(() => metric.scale > 1.008, 9000,
                  "observe the actual overview pulse before exercising its stop gate")
        console.info("[OVERVIEW_PULSE_BEFORE_PAGE_CHANGE]", metric.scale)
        mainWindow.currentPageId = "settings"
        tryCompare(metric, "pulseAnimationRunning", false)
        tryCompare(metric, "scale", 1)
        mainWindow.currentPageId = "workbench"
        tryCompare(metric, "pulseAnimationRunning", true)
        mainWindow.reducedMotion = true
        tryCompare(metric, "pulseAnimationRunning", false)
        compare(metric.scale, 1)
        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = false
        tryCompare(metric, "pulseAnimationRunning", false)
        compare(metric.scale, 1)
        mainWindow.sceneRunning = true
        mainWindow.softwareOpenGLRenderer = true
        tryCompare(metric, "pulseAnimationRunning", false)
        compare(metric.scale, 1)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_ambient_motion_gate_tracks_hidden_minimized_and_reduced_motion() {
        const applicationIsActive = Qt.application.state === Qt.ApplicationActive
        mainWindow.reducedMotion = false
        mainWindow.showNormal()
        tryCompare(mainWindow, "sceneRunning", applicationIsActive)

        mainWindow.hide()
        tryCompare(mainWindow, "sceneRunning", false, 1000,
                   "hidden workbench windows must stop decorative animation")

        mainWindow.showNormal()
        mainWindow.showMinimized()
        tryCompare(mainWindow, "visibility", Window.Minimized, 1000,
                   "the test window must enter the minimized state")
        tryCompare(mainWindow, "sceneRunning", false, 1000,
                   "minimized workbench windows must stop decorative animation")

        mainWindow.showNormal()
        mainWindow.reducedMotion = true
        tryCompare(mainWindow, "sceneRunning", false, 1000,
                   "reduced motion must stop decorative animation")

        mainWindow.reducedMotion = false
        tryCompare(mainWindow, "sceneRunning", applicationIsActive, 1000,
                   "restoring the window must follow the active application state")
    }

    function test_sidebar_scan_pulse_stops_when_scene_motion_is_paused() {
        const healthCard = named("systemHealthCard")
        softwareModel.setScanRunningForTest(true)
        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = true
        tryCompare(healthCard, "visible", true)
        verify(named("sidebarHealthTitle").text === "系统健康",
               "the sidebar health card stays visible while a scan is running")
        mainWindow.sceneRunning = false
        mainWindow.reducedMotion = true
        compare(named("sidebarHealthTitle").text, "系统健康")
        mainWindow.sceneRunning = false
        softwareModel.setScanRunningForTest(false)
    }

    function test_software_renderer_keeps_core_motion_with_low_cost_petals() {
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = true
        mainWindow.softwareOpenGLRenderer = true

        const core = named("magicCore")
        const handCrystal = named("workbenchFloatingOrb")
        const firstOrbitNode = named("orbitNode_0")
        const petals = named("lightMotes")

        tryCompare(core, "running", true)
        compare(petals.running, true,
                "the software fallback should retain an ambient motion layer")
        compare(petals.softwareFallbackActive, true)
        compare(petals.particleMotionEnabled, false,
                "the particle engine must be stopped on software OpenGL")
        tryCompare(named("softwarePetalFallbackTimer"), "running", true)
        tryCompare(named("petalParticleSystem"), "running", false)
        compare(petals.density, 3,
                "software rendering should use the existing bounded particle density")
        tryVerify(() => !handCrystal.crystalMotionRunning, 1000,
                  "secondary crystal breathing should yield to the core on software OpenGL")
        tryVerify(() => core.phase > 0.02, 2500,
                  "the energy core and orbit must remain animated in the software fallback")
        tryVerify(() => Math.abs(firstOrbitNode.floatOffsetY) > 0.02, 2000,
                  "orbit nodes should retain their shared-clock float animation")
        const firstFallbackPetal = named("softwarePetalFallback_0")
        verify(firstFallbackPetal !== null)
        const initialPetalY = firstFallbackPetal.y
        tryVerify(() => firstFallbackPetal.y !== initialPetalY, 2500,
                  "the low-rate software-renderer petal layer should remain animated")

        mainWindow.softwareOpenGLRenderer = false
        compare(petals.density, 4,
                "the normal renderer should restore the full ambient particle density")
        tryCompare(petals, "particleMotionEnabled", true)
        tryCompare(named("petalParticleSystem"), "running", true)
        tryCompare(handCrystal, "crystalMotionRunning", true)
    }

    function test_compact_core_keeps_motion_and_respects_scene_gates() {
        const previousWidth = mainWindow.width
        const previousHeight = mainWindow.height
        const previousPage = mainWindow.currentPageId
        const previousReducedMotion = mainWindow.reducedMotion
        const previousRenderer = mainWindow.softwareOpenGLRenderer
        const previousSceneRunning = mainWindow.sceneRunning
        const core = named("magicCore")

        mainWindow.sceneRunning = false
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = false
        mainWindow.softwareOpenGLRenderer = true
        mainWindow.width = 900
        mainWindow.height = 600
        tryCompare(core, "compact", true)
        compare(core.phase, 0,
                "the compact core should start from a stable stopped phase")
        compare(core.floatAmplitude, 1)
        compare(core.breatheAmplitude, 0.018)
        compare(core.phaseIntervalMs, 32,
                "compact software rendering keeps the bounded 32 ms phase cadence")

        mainWindow.sceneRunning = true
        tryCompare(core, "running", true)
        tryVerify(() => core.phase > 0.02, 1500,
                  "the central core and orbit must animate at 900×600")
        tryVerify(() => core.breatheScale > 1.004, 2500,
                  "compact core breathing remains visible at its reduced amplitude")
        tryVerify(() => core.floatOffset < -0.1, 2500,
                  "compact core retains a small vertical float")

        mainWindow.currentPageId = "software-list"
        tryCompare(core, "running", false)
        compare(core.phase, 0,
                "leaving the workbench stops and resets the core animation")
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = true
        tryCompare(core, "running", false)
        compare(core.phase, 0,
                "reduced motion stops the compact core")

        mainWindow.sceneRunning = false
        mainWindow.currentPageId = previousPage
        mainWindow.reducedMotion = previousReducedMotion
        mainWindow.softwareOpenGLRenderer = previousRenderer
        mainWindow.width = previousWidth
        mainWindow.height = previousHeight
        mainWindow.sceneRunning = previousSceneRunning
    }

    function test_workbench_petals_stop_on_other_pages() {
        const petals = named("lightMotes")
        const particleSystem = named("petalParticleSystem")
        verify(petals !== null)
        verify(particleSystem !== null)
        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = true
        mainWindow.currentPageId = "workbench"
        mainWindow.softwareOpenGLRenderer = true
        mainWindow.reducedMotion = false
        mainWindow.sceneRunning = true
        tryCompare(petals, "softwareFallbackActive", true)
        tryCompare(named("softwarePetalFallbackTimer"), "running", true)
        mainWindow.reducedMotion = true
        tryCompare(petals, "softwareFallbackActive", false)
        tryCompare(named("softwarePetalFallbackTimer"), "running", false)
        mainWindow.softwareOpenGLRenderer = false
        mainWindow.reducedMotion = false
        tryCompare(petals, "running", true)
        tryCompare(particleSystem, "running", true)

        mainWindow.currentPageId = "agents"
        tryCompare(petals, "running", false)
        tryCompare(particleSystem, "running", false)

        mainWindow.currentPageId = "settings"
        tryCompare(petals, "running", false)
        tryCompare(particleSystem, "running", false)

        mainWindow.currentPageId = "workbench"
        tryCompare(petals, "running", true)
        tryCompare(particleSystem, "running", true)
    }

    function test_recovery_compact_history_is_read_only() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(900, 600)
        const queries = softwareModel.manualCheckRequestCount
        const confirmations = softwareModel.pacmanConfirmationCallCount
        const executions = softwareModel.updateExecutionCallCount
        mouseClick(named("navItem_recovery"))
        tryCompare(mainWindow, "currentPageId", "recovery")
        const history = named("evidenceAction")
        verify(waitForRendering(history))
        mouseClick(history)
        const dialog = named("pacmanHistoryDialog")
        tryCompare(dialog, "opened", true)
        verify(dialog.width <= mainWindow.width && dialog.height <= mainWindow.height)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.pacmanConfirmationCallCount, confirmations)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_lazy_pages_load_on_first_visit_and_stay_alive() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        verify(mainWindow.lazyPagesInitiallyDeferred,
               "sources, settings and insights/recovery pages must not be instantiated at startup")
        const evidenceLoader = named("evidencePageLoader")
        const settingsLoader = named("updateCheckPolicyPageLoader")
        const sourcesLoader = named("sourceAdapterCenterPageLoader")
        mouseClick(named("navItem_insights"))
        tryCompare(mainWindow, "currentPageId", "insights")
        tryCompare(evidenceLoader, "active", true)
        verify(evidenceLoader.item !== null && evidenceLoader.item.visible)
        verify(evidenceLoader.active)
        verify(named("ecosystemBars").visible)
        const evidenceItem = evidenceLoader.item
        mouseClick(named("navItem_workbench"))
        tryCompare(mainWindow, "currentPageId", "workbench")
        tryCompare(evidenceLoader, "visible", false)
        compare(evidenceLoader.item, evidenceItem, "visited pages stay loaded to keep state")
        mouseClick(named("navItem_recovery"))
        tryCompare(mainWindow, "currentPageId", "recovery")
        tryCompare(evidenceLoader, "visible", true)
        compare(evidenceLoader.item, evidenceItem)
        mouseClick(named("navItem_settings"))
        tryCompare(mainWindow, "currentPageId", "settings")
        tryCompare(settingsLoader, "active", true)
        verify(settingsLoader.item !== null && settingsLoader.item.visible)
        verify(named("settingsDenseRows").visible)
        mouseClick(named("navItem_sources"))
        tryCompare(mainWindow, "currentPageId", "sources")
        tryCompare(sourcesLoader, "active", true)
        verify(sourcesLoader.item !== null && sourcesLoader.item.visible)
        verify(named("sourceAdapterCenterPage").visible)
        verify(waitForPolish(mainWindow.contentItem))
        mouseClick(named("navItem_workbench"))
        tryCompare(mainWindow, "currentPageId", "workbench")
        tryCompare(sourcesLoader, "visible", false)
        tryCompare(settingsLoader, "visible", false)
        tryCompare(evidenceLoader, "visible", false)
    }

    function test_recovery_diagnostics_four_blocks_are_read_only() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        softwareModel.setRecoveryDiagnosticsForTest(true)
        const queries = softwareModel.manualCheckRequestCount
        const confirmations = softwareModel.pacmanConfirmationCallCount
        const executions = softwareModel.updateExecutionCallCount
        const fakeExecutions = softwareModel.fakeExecutionCallCount
        mouseClick(named("navItem_recovery"))
        tryCompare(mainWindow, "currentPageId", "recovery")
        tryVerify(() => mainWindow.recoveryReport.kind === "interrupted_state_unknown")
        for (const block of ["recoveryDiagnosisSummary", "recoveryKnownFactsBlock",
                             "recoveryUncertaintiesBlock", "recoveryActionsBlock",
                             "recoveryPotentialImpactsBlock", "recoveryLogBlock"]) {
            const item = named(block)
            tryVerify(() => item.visible && item.height > 0)
        }
        verify(named("recoveryKnownFact_0").text.indexOf("任务 ID：task-unknown") >= 0)
        verify(named("recoveryDiagnosisNotice").text.indexOf("不会自动回滚") >= 0)
        const report = mainWindow.recoveryReport
        verify(report.readOnly === true && report.autoRollback === false
               && report.hasExecutableRecovery === false)
        compare(report.actions.length, 1)
        verify(report.actions[0].executable === false)
        verify(named("recoveryActionTitle_0").text.indexOf("仅人工指导") >= 0)
        verify(named("recoveryActionFact_0").text.indexOf("已确认事实：") === 0)
        verify(named("recoveryActionBasis_0").text.indexOf("诊断依据：") === 0)
        verify(named("recoveryActionScope_0").text.indexOf("影响范围：") === 0)
        verify(named("recoveryActionRisk_0").text.indexOf("是否改变系统：否") >= 0)
        verify(named("recoveryActionRisk_0").text.indexOf("是否需要管理员权限：否") >= 0)
        verify(named("recoveryActionGuidance_0").text.indexOf("人工指导：") === 0)
        const subjectButton = named("recoverySubjectButton_1")
        verify(waitForRendering(subjectButton))
        mouseClick(subjectButton)
        tryCompare(softwareModel, "recoveryDiagnosticSelectCallCount", 1)
        tryVerify(() => mainWindow.recoveryReport.kind === "write_failed")
        verify(named("recoveryDiagnosisIdentity").text.indexOf("任务 ID：task-failed") >= 0)
        verify(named("recoveryActionRisk_0").text.indexOf("是否改变系统：是（需另行批准）") >= 0)
        verify(named("recoveryActionRisk_0").text.indexOf("是否需要管理员权限：是（本应用不执行）") >= 0)
        const history = named("evidenceAction")
        verify(waitForRendering(history))
        mouseClick(history)
        const dialog = named("pacmanHistoryDialog")
        tryCompare(dialog, "opened", true)
        keyClick(Qt.Key_Escape)
        tryCompare(dialog, "visible", false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.pacmanConfirmationCallCount, confirmations)
        compare(softwareModel.updateExecutionCallCount, executions)
        compare(softwareModel.fakeExecutionCallCount, fakeExecutions)
        softwareModel.setRecoveryDiagnosticsForTest(false)
    }

    function test_notification_digest_card_default_off_and_manual_actions() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        const queries = softwareModel.manualCheckRequestCount
        const confirmations = softwareModel.pacmanConfirmationCallCount
        const executions = softwareModel.updateExecutionCallCount
        const fakeExecutions = softwareModel.fakeExecutionCallCount
        mouseClick(named("navItem_settings"))
        tryCompare(mainWindow, "currentPageId", "settings")
        verify(waitForPolish(mainWindow))
        const card = named("notificationDigestSettingsCard")
        tryVerify(() => card.visible && card.width > 0 && card.height > 0, 3000)
        const toggle = named("notificationDigestEnabledSwitch")
        revealInFlickable(toggle)
        tryVerify(() => toggle.visible && toggle.enabled && toggle.width > 0)
        compare(toggle.checked, false, "digest schedule must default to disabled")
        verify(named("notificationDigestNotice").text.indexOf("默认关闭") >= 0)
        verify(named("notificationDigestNotice").text.indexOf("C2") >= 0)
        compare(named("notificationDigestPendingCount").text, "待处理更新实例：2 个")
        compare(named("notificationDigestTransactionCount").text, "完整系统升级事务：1 个")
        compare(named("notificationDigestFailureCount").text, "操作失败：1 项")
        compare(named("notificationDigestSourceIssueCount").text, "来源异常：1 项")
        verify(named("notificationDigestPreviewBody").text.indexOf("统计口径：") >= 0)
        verify(named("notificationDigestPreviewBody").text.indexOf("只读汇总：") >= 0)
        verify(named("notificationDigestPreviewBody").text.indexOf("不执行更新") >= 0)
        verify(pointerInputDriver.clickItemCenter(toggle).eventSent)
        tryVerify(() => softwareModel.notificationDigestSaveCallCountForTest() === 1)
        tryVerify(() => softwareModel.notificationDigestSettings.enabled === true)
        verify(named("notificationDigestStatus").text.indexOf("C2") >= 0)

        const periodCombo = named("notificationDigestPeriodCombo")
        const weekdayCombo = named("notificationDigestWeekdayCombo")
        const hourCombo = named("notificationDigestHourCombo")
        const minuteCombo = named("notificationDigestMinuteCombo")
        periodCombo.currentIndex = 1
        weekdayCombo.currentIndex = 2
        hourCombo.currentIndex = 10
        minuteCombo.currentIndex = 30
        revealAndClick(named("notificationDigestSaveScheduleButton"))
        tryVerify(() => softwareModel.notificationDigestSaveCallCountForTest() === 2)
        compare(softwareModel.notificationDigestSettings.period, "weekly")
        compare(softwareModel.notificationDigestSettings.weekdayIndex, 2)
        compare(softwareModel.notificationDigestSettings.minuteOfDay, 630)
        compare(softwareModel.notificationDigestSettings.scheduleLabel, "每周三 10:30")
        tryCompare(named("notificationDigestScheduleSummary"), "text",
                   "计划：每周三 10:30 · 上次生成：尚未生成 · 本地时区：UTC")

        revealAndClick(named("notificationDigestGenerateNowButton"))
        tryVerify(() => softwareModel.notificationDigestGenerateCallCountForTest() === 1)
        verify(named("notificationDigestStatus").text.indexOf("已手动生成每周摘要") >= 0)
        verify(named("notificationDigestDeliveryState").text.indexOf("suppressed_dnd") >= 0)
        verify(named("notificationDigestScheduleSummary").text.indexOf("上次生成：2026-12-29 09:00") >= 0)

        revealAndClick(named("notificationDigestCopyButton"))
        tryVerify(() => softwareModel.notificationDigestCopyCallCountForTest() === 1)
        tryVerify(() => named("notificationDigestCopyStatus").visible)
        verify(named("notificationDigestCopyStatus").text.indexOf("已复制") >= 0)

        revealInFlickable(toggle)
        tryVerify(() => toggle.visible && toggle.enabled)
        verify(pointerInputDriver.clickItemCenter(toggle).eventSent)
        tryVerify(() => softwareModel.notificationDigestSaveCallCountForTest() === 3)
        tryVerify(() => softwareModel.notificationDigestSettings.enabled === false)
        verify(named("notificationDigestStatus").text.indexOf("已关闭") >= 0)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.pacmanConfirmationCallCount, confirmations)
        compare(softwareModel.updateExecutionCallCount, executions)
        compare(softwareModel.fakeExecutionCallCount, fakeExecutions)
    }

    function test_auto_update_whitelist_default_off_and_management() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        const queries = softwareModel.manualCheckRequestCount
        const confirmations = softwareModel.pacmanConfirmationCallCount
        const executions = softwareModel.updateExecutionCallCount
        const fakeExecutions = softwareModel.fakeExecutionCallCount
        mouseClick(named("navItem_settings"))
        tryCompare(mainWindow, "currentPageId", "settings")
        verify(waitForPolish(mainWindow))
        const card = named("agentCliAutoUpdateCard")
        tryVerify(() => card.visible && card.width > 0 && card.height > 0, 3000)
        const toggle = named("agentCliAutoUpdateSwitch")
        revealInFlickable(toggle)
        tryVerify(() => toggle.visible && toggle.enabled && toggle.width > 0)
        compare(toggle.checked, false, "B3 auto-update whitelist must default to disabled")
        verify(named("autoUpdateWhitelistNotice").text.indexOf("默认关闭") >= 0)
        verify(named("autoUpdateWhitelistNotice").text.indexOf("C2") >= 0)
        verify(named("autoUpdateWhitelistNotice").text.indexOf("系统包") >= 0)
        verify(named("autoUpdateWhitelistCandidate_0").text.indexOf("B3 总开关关闭") >= 0)
        verify(named("autoUpdateWhitelistCandidate_1").text.indexOf("system") >= 0)
        verify(named("autoUpdateWhitelistReason_1").text.indexOf("不可加入") >= 0)
        const add0 = named("autoUpdateWhitelistAdd_0")
        const add1 = named("autoUpdateWhitelistAdd_1")
        revealInFlickable(add0)
        compare(add0.enabled, true, "verified user-scope candidate must be addable")
        compare(add1.enabled, false, "system-scope candidate must never be addable")
        revealAndClick(add0)
        tryVerify(() => softwareModel.autoUpdateWhitelist.whitelistedCount === 1)
        tryVerify(() => softwareModel.autoUpdateWhitelistMutationCountForTest() === 1)
        tryVerify(() => named("autoUpdateWhitelistEntry_0") !== null)
        verify(named("autoUpdateWhitelistEntryLabel_0").text.indexOf("fixture-cli") >= 0)
        verify(named("autoUpdateWhitelistStatus").text.indexOf("已加入 B3 白名单") >= 0)
        tryVerify(() => named("autoUpdateWhitelistAdd_0").text.indexOf("已在白名单") >= 0)

        revealInFlickable(toggle)
        tryVerify(() => toggle.visible && toggle.enabled)
        verify(pointerInputDriver.clickItemCenter(toggle).eventSent)
        tryVerify(() => softwareModel.autoUpdateWhitelist.enabled === true)
        tryVerify(() => softwareModel.autoUpdateWhitelist.eligibleCount === 1)
        tryVerify(() => named("autoUpdateWhitelistCandidate_0").text.indexOf("符合自动更新条件") >= 0)
        verify(named("autoUpdateWhitelistStatus").text.indexOf("C2") >= 0)

        revealAndClick(named("autoUpdateWhitelistPause_0"))
        tryVerify(() => softwareModel.autoUpdateWhitelist.pausedCount === 1)
        tryVerify(() => named("autoUpdateWhitelistCandidate_0").text.indexOf("已暂停") >= 0)
        revealAndClick(named("autoUpdateWhitelistPause_0"))
        tryVerify(() => softwareModel.autoUpdateWhitelist.pausedCount === 0)
        tryVerify(() => named("autoUpdateWhitelistCandidate_0").text.indexOf("符合自动更新条件") >= 0)

        const entryPolicy = named("autoUpdateWhitelistEntryPolicy_0")
        revealInFlickable(entryPolicy)
        entryPolicy.currentIndex = 0
        entryPolicy.activated(0)
        tryVerify(() => softwareModel.autoUpdateWhitelist.entries[0].versionPolicy === "patch")

        revealAndClick(named("autoUpdateWhitelistRemove_0"))
        tryVerify(() => softwareModel.autoUpdateWhitelist.whitelistedCount === 0)
        verify(named("autoUpdateWhitelistStatus").text.indexOf("不会卸载") >= 0)
        tryVerify(() => named("autoUpdateWhitelistCandidate_0").text.indexOf("规则不匹配") >= 0)

        revealInFlickable(toggle)
        tryVerify(() => toggle.visible && toggle.enabled)
        verify(pointerInputDriver.clickItemCenter(toggle).eventSent)
        tryVerify(() => softwareModel.autoUpdateWhitelist.enabled === false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.pacmanConfirmationCallCount, confirmations)
        compare(softwareModel.updateExecutionCallCount, executions)
        compare(softwareModel.fakeExecutionCallCount, fakeExecutions)
    }

    function test_batch_target_never_borrows_an_unbound_version() {
        compare(mainWindow.batchTargetLabel({ checkState: "identity_mismatch", candidateVersion: "9" }),
                "候选身份不符")
        compare(mainWindow.batchTargetLabel({ checkState: "unknown", candidateVersion: "9" }),
                "暂无候选证据")
        compare(mainWindow.batchTargetLabel({ checkState: "candidate", candidateVersion: "9" }),
                "→ 9")
        compare(mainWindow.sourceRoleLabel("historical_install_source"), "历史安装来源")
        compare(mainWindow.sourceRoleLabel("current_update_query_source"), "本次查询来源")
    }

    function test_routed_global_search_enters_inventory_with_real_filter() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        mouseClick(named("navItem_settings"))
        const query = named("globalInventoryQuery")
        tryVerify(() => query.visible && query.width > 0)
        verify(waitForRendering(query))
        mouseClick(query)
        tryCompare(query, "activeFocus", true)
        keyClick(Qt.Key_C)
        keyClick(Qt.Key_Return)
        tryCompare(mainWindow, "currentPageId", "software-list")
        tryCompare(softwareModel, "searchText", "c")
        compare(softwareModel.filterMode, 0)
        tryCompare(named("inventorySearchField"), "text", "c")
        compare(softwareModel.pacmanPreflightCallCount, 0)
        compare(softwareModel.fakeExecutionCallCount, 0)
    }

    function test_frontend_real_controls_and_stable_wide_detail() {
        mainWindow.reducedMotion = true
        resizeMainWindowToActual(1672, 941)
        mouseClick(named("navItem_software-list"))
        const list = named("inventoryPageList")
        verify(list.reuseItems)
        tryVerify(() => list.itemAtIndex(1) !== null)
        const action = named("inventoryRowOpen_1")
        tryVerify(() => action.width > 0 && action.contentItem.height > 0)
        mouseClick(action)
        tryCompare(mainWindow, "currentPageId", "software-list")
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(mainWindow.selectedRecord.instanceId, softwareModel.recordAt(1).instanceId)
        verify(named("detailPanel").z > named("routedPage").z)
        verify(waitForPolish(mainWindow.contentItem))
        const panel = named("detailPanel")
        verify(list.mapToItem(mainWindow.contentItem, list.width, 0).x <= panel.x)
        mouseClick(named("navItem_updates"))
        compare(named("updateTasksPage").phaseIndex, 0)
        softwareModel.setPacmanUpdatePlanForTest()
        tryCompare(named("updateTasksPage"), "phaseIndex", 2)
        verify(waitForPolish(mainWindow.contentItem))
        tryVerify(() => named("pacmanPreflightButton").visible && named("pacmanPreflightButton").enabled)
        const preflight = named("pacmanPreflightButton")
        tryVerify(() => preflight.mapToItem(mainWindow.contentItem, 0, 0).x > mainWindow.width / 2)
        mouseClick(named("pacmanPreflightButton"))
        compare(softwareModel.pacmanPreflightCallCount, 1)
        tryCompare(named("updateTasksPage"), "phaseIndex", 3)
        verify(!named("pacmanConfirmButton").enabled)
        mouseClick(named("navItem_insights"))
        tryCompare(named("ecosystemBars"), "visible", true)
        const sourcesLink = named("evidenceAction")
        tryVerify(() => sourcesLink.width > 100 && sourcesLink.mapToItem(mainWindow.contentItem,0,0).x > mainWindow.width / 2)
        verify(waitForRendering(sourcesLink))
        mouseClick(sourcesLink)
        tryCompare(mainWindow, "currentPageId", "sources")
        named("adapterSearch").text = "cannot-match-a-manager"
        tryCompare(named("sourceAdapterCenterAdapterList"), "count", 0)
        mouseClick(named("navItem_settings"))
        const density = named("settingsDenseRows")
        tryVerify(() => density.visible && density.width > 0)
        verify(waitForRendering(density))
        const initial = density.checked
        mouseClick(density)
        tryCompare(density, "checked", !initial)
        mouseClick(density)
        tryCompare(density, "checked", initial)
    }

    function test_all_pages_share_navigation_and_fit_the_content_area() {
        const pages = ["workbench", "software-list", "agents", "updates",
                       "sources", "insights", "recovery", "settings"]
        for (let index = 0; index < pages.length; ++index) {
            mouseClick(named("navItem_" + pages[index]))
            tryCompare(mainWindow, "currentPageId", pages[index])
            verify(waitForPolish(mainWindow.contentItem))
            if (pages[index] !== "workbench") {
                const page = named("routedPage")
                tryCompare(page, "routeOpacity", 1)
                compare(page.x + page.width, mainWindow.width)
                compare(page.height, mainWindow.height)
                verify(named("routedPageHeader").visible)
            }
            if (pages[index] === "sources") {
                const evidence = named("sourceAdapterCenterStatus")
                const toggle = named("sourceAdapterScanEvidenceToggle")
                verify(!evidence.visible)
                mouseClick(toggle)
                tryCompare(evidence, "visible", true)
                verify(evidence.text.indexOf(softwareModel.sourceCenterStatus) >= 0)
                mouseClick(toggle)
                tryCompare(evidence, "visible", false)
            }
            if (uiCaptureDirectory.length && pages[index] !== "workbench") {
                verify(waitForRendering(mainWindow.contentItem),
                       "failed to render routed page: " + pages[index])
                grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/page-" + pages[index] + ".png")
            }
        }
    }

    function test_agent_cli_overview_topology_and_compact_detail_remain_interactive() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        const confirmations = softwareModel.pacmanConfirmationCallCount
        mainWindow.reducedMotion = true
        mouseClick(named("navItem_agents"))
        const agent = named("agentCliPage")
        tryCompare(agent, "visible", true)
        const glyph = named("agentCliMetricGlyph_0")
        tryCompare(glyph, "status", Loader.Ready)
        verify(glyph.item.width > 0 && glyph.item.height > 0)
        tryCompare(mainWindow, "selectedAgentCliInstanceId", "npm:user:claude-code")
        const planLink = named("agentCliOverviewPlanLink")
        tryCompare(planLink, "visible", true)
        tryCompare(planLink, "enabled", true)
        mouseClick(planLink)
        tryCompare(agent, "activeTab", "plan")
        verify(!named("agentCliGenerateReadOnlyPlanButton").enabled)
        mouseClick(named("agentCliTab_overview"))
        const links = named("agentCliOverviewTopologyLinks")
        tryCompare(links, "linkCount", 2)
        compare(agent.relatedInstances.length, 2)
        const mise = named("agentCliOverviewRelated_mise:project:claude-code")
        verify(mise.visible)
        mouseClick(mise)
        tryCompare(mainWindow, "selectedAgentCliInstanceId", "mise:project:claude-code")
        compare(named("agentCliInstalledVersion").text, "1.0.21")

        resizeMainWindowToActual(640, 480)
        tryCompare(agent, "narrow", true)
        const list = named("agentCliPageList")
        tryCompare(list, "visible", true)
        compare(named("agentCliDetails").visible, false)
        list.currentIndex = 0
        list.forceActiveFocus()
        keyClick(Qt.Key_Down)
        tryCompare(list, "currentIndex", 1)
        keyClick(Qt.Key_Return)
        tryCompare(named("agentCliDetails"), "visible", true)
        tryCompare(named("agentCliDetailsBack"), "activeFocus", true)
        compare(mainWindow.selectedAgentCliInstanceId, "mise:project:claude-code")
        keyClick(Qt.Key_Escape)
        tryCompare(list, "visible", true)
        tryCompare(list, "activeFocus", true)
        compare(list.currentItem.instanceId, mainWindow.selectedAgentCliInstanceId)

        resizeMainWindowToActual(900, 600)
        tryCompare(agent, "narrow", false)
        verify(list.visible && named("agentCliDetails").visible)
        for (const tab of ["overview", "topology", "path", "source", "plan"]) {
            const label = named("agentCliTab_" + tab).contentItem
            tryVerify(() => label.width > 0 && label.height >= label.implicitHeight && !label.truncated,
                      1000, "900×600 must render the entire label for " + tab)
        }
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.pacmanConfirmationCallCount, confirmations)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_agent_cli_responsive_layout_and_rendered_sizes() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        const sizes = [
            { width: 1672, height: 941, suffix: "1672x941" },
            { width: 1280, height: 720, suffix: "1280x720" },
            { width: 1024, height: 600, suffix: "1024x600" },
            { width: 900, height: 600, suffix: "900x600" }
        ]
        mouseClick(named("navItem_agents"))
        tryCompare(mainWindow, "currentPageId", "agents")
        tryCompare(named("agentCliPage"), "visible", true)
        for (let i = 0; i < sizes.length; ++i) {
            mainWindow.width = sizes[i].width
            mainWindow.height = sizes[i].height
            verify(waitForPolish(mainWindow.contentItem))
            verify(waitForRendering(mainWindow.contentItem))
            const page = named("agentCliPage")
            const list = named("agentCliPageList")
            const details = named("agentCliDetails")
            verify(page.width > 0 && page.height > 0,
                   "Agent/CLI page must keep a real layout at " + sizes[i].suffix)
            console.log("[AGENT_CLI_LAYOUT]", sizes[i].suffix, "page", page.width, page.height,
                        "narrow", page.narrow, "list", list.x, list.y, list.width, list.height,
                        "details", details.visible, details.x, details.y, details.width, details.height)
            verify(list.width > 0 && list.height > 0 && details.width > 0 && details.height > 0,
                   "list and details must remain usable at " + sizes[i].suffix)
            const listPosition = list.mapToItem(mainWindow.contentItem, 0, 0)
            const detailPosition = details.mapToItem(mainWindow.contentItem, 0, 0)
            verify(listPosition.x >= 0 && listPosition.y >= 0
                   && listPosition.x + list.width <= mainWindow.width
                   && listPosition.y + list.height <= mainWindow.height,
                   "instance list must stay within the window at " + sizes[i].suffix)
            verify(detailPosition.x >= 0 && detailPosition.y >= 0
                   && detailPosition.x + details.width <= mainWindow.width
                   && detailPosition.y + details.height <= mainWindow.height,
                   "detail panel must stay within the window at " + sizes[i].suffix)
            if (uiCaptureDirectory.length) {
                verify(waitForRendering(mainWindow.contentItem))
                const capturePath = uiCaptureDirectory + "/agent-cli-" + sizes[i].suffix + ".png"
                const captureImage = grabImage(mainWindow.contentItem)
                captureImage.save(capturePath)
                verify(captureImage.width > 0 && captureImage.height > 0,
                       "rendered frame is empty at " + sizes[i].suffix)
            }
        }
        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
    }

    function test_instance_selection_and_three_way_comparison_toggle() {
        compare(mainWindow.selectedRecord.softwareId, "claude-code")
        compare(mainWindow.selectedInstances.length, 3)
        mouseClick(named("detailTab_1"))
        const firstInstanceRow = named("instanceRow_0")
        const secondInstanceRow = named("instanceRow_1")
        verify(firstInstanceRow.selected)
        verify(!secondInstanceRow.selected)
        verify(firstInstanceRow.color.g > secondInstanceRow.color.g,
               "the selected instance card should use the lighter approved glass surface")
        revealAndClick(named("instanceRow_1"))
        compare(mainWindow.selectedInstanceIndex, 1)
        tryVerify(() => secondInstanceRow.selected
                   && secondInstanceRow.color.g > firstInstanceRow.color.g)

        revealAndClick(named(mainWindow.comparisonEntryObjectName))
        tryCompare(mainWindow, "compareMode", true)
        verify(named("comparisonViewport").visible)

        clickComparisonReturn()
        tryCompare(mainWindow, "compareMode", false)
    }

    function test_cmp3_real_controls_filter_fields_without_changing_instances_or_tasks() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        const tasks = JSON.stringify(softwareModel.batchUpdateSelection)
        const identities = mainWindow.selectedInstances.map(r => r.instanceId).join("|")
        mainWindow.detailTabIndex = 1
        revealAndClick(named(mainWindow.comparisonEntryObjectName))
        tryCompare(mainWindow, "compareMode", true)
        compare(mainWindow.comparisonViewMode, "differences")
        verify(named("comparisonDifferencesButton").highlighted)
        verify(waitForPolish(mainWindow))
        const fullButton = named("comparisonFullMatrixButton")
        let fullClicks = 0
        fullButton.clicked.connect(() => ++fullClicks)
        revealAndClick(fullButton)
        console.info("CMP3_FULL_CLICK", JSON.stringify({clicks:fullClicks,
            x:fullButton.x,y:fullButton.y,width:fullButton.width,height:fullButton.height,
            scene:fullButton.mapToItem(mainWindow.contentItem,0,0)}))
        compare(fullClicks,1)
        tryCompare(mainWindow, "comparisonViewMode", "full")
        compare(mainWindow.comparisonRowsProjection.length, mainWindow.comparisonFields.length)
        verify(waitForPolish(mainWindow))
        const viewport = named("comparisonViewport")
        const header = named("comparisonIdentityHeader")
        const label = named("comparisonFieldLabel_currentVersion")
        const headerY = header.mapToItem(viewport,0,0).y
        const labelX = label.mapToItem(viewport,0,0).x
        verify(viewport.contentHeight > viewport.height && viewport.contentWidth > viewport.width)
        verify((viewport.contentWidth-112-mainWindow.selectedInstances.length*5)
               / mainWindow.selectedInstances.length >= 150)
        viewport.contentX = Math.min(45,viewport.contentWidth-viewport.width)
        viewport.contentY = 65
        verify(waitForPolish(mainWindow))
        fuzzyCompare(header.mapToItem(viewport,0,0).y,headerY,0.01,
                     "instance identity must remain fixed during vertical scrolling")
        fuzzyCompare(label.mapToItem(viewport,0,0).x,labelX,0.01,
                     "field names must remain fixed during horizontal scrolling")
        viewport.contentX = 0
        viewport.contentY = 0
        revealAndClick(named("comparisonCategoryButton"))
        tryCompare(named("comparisonCategoryMenu"), "visible", true)
        tryCompare(named("comparisonCategoryMenu"), "opacity", 1)
        let selected = 0
        const menu = named("comparisonCategoryMenu")
        console.info("CMP3_MENU",JSON.stringify({count:menu.count,
            names:Array.from({length:menu.count},(_,i)=>menu.itemAt(i).objectName)}))
        compare(menu.count,mainWindow.comparisonCategories.length)
        const item = menu.itemAt(1)
        compare(item.objectName,"comparisonCategory_version")
        item.triggered.connect(() => ++selected)
        mouseClick(item)
        tryCompare(mainWindow, "comparisonCategory", "version")
        compare(selected, 1, "the real menu item must be activated")
        tryCompare(menu,"visible",false)
        verify(mainWindow.comparisonRowsProjection.length > 0)
        verify(mainWindow.comparisonRowsProjection.every(f =>
            mainWindow.comparisonFieldCategory(f.key) === "version"))
        revealAndClick(named("comparisonDifferencesButton"))
        tryCompare(mainWindow, "comparisonViewMode", "differences")
        compare(mainWindow.comparisonCategory, "version", "mode switching retains the active filter")
        compare(mainWindow.selectedInstances.map(r => r.instanceId).join("|"), identities)
        compare(JSON.stringify(softwareModel.batchUpdateSelection), tasks)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        if (uiCaptureDirectory.length) captureMainWindow("cmp3-filtered-real-controls.png")
    }

    function test_cmp3_keeps_unknown_stale_incomparable_and_old_failure_visible() {
        const base = { instanceId: "a", identityManager: "npm", currentVersion: "1.0",
            latestVersion: "2.0", updateSourceUri: "https://registry.invalid/",
            updateChannel: "latest", coreUpdateStatus: "candidate", updateFreshness: "fresh" }
        const other = Object.assign({}, base, {instanceId: "b"})
        const fields = [{key:"latestVersion",label:"候选"}, {key:"installedVersionSpecifier",label:"约束"}]
        compare(mainWindow.comparisonFieldState([base,other], "latestVersion"), "same")
        compare(mainWindow.projectComparisonFields([base,other],fields,"differences","all").length,1)
        compare(mainWindow.projectComparisonFields([base,other],fields,"full","all").length,2)
        for (const freshness of ["unknown","stale"]) {
            const changed = Object.assign({}, other, {updateFreshness:freshness})
            verify(mainWindow.comparisonFieldState([base,changed],"latestVersion") !== "same")
            compare(mainWindow.projectComparisonFields([base,changed],fields,"differences","all").length,2)
        }
        const foreign = Object.assign({}, other, {identityManager:"pipx"})
        compare(mainWindow.comparisonFieldState([base,foreign],"currentVersion"),"incomparable")
        const cancelled = Object.assign({}, other, {coreUpdateStatus:"cancelled"})
        compare(mainWindow.comparisonFieldState([base,cancelled],"latestVersion"),"unknown")
        compare(mainWindow.comparisonFieldValue(cancelled,"latestVersion"),"已取消")
        const cancelledReason = Object.assign({},other,{updateCheckReason:"cancelled"})
        compare(mainWindow.comparisonFieldValue(cancelledReason,"latestVersion"),"已取消")
        compare(mainWindow.comparisonFieldState([base,cancelledReason],"latestVersion"),"unknown")
        const authA = Object.assign({},base,{updateExecutionAuthorization:"not_authorized",updateFreshness:"stale"})
        const authB = Object.assign({},other,{updateExecutionAuthorization:"not_authorized",updateFreshness:"stale"})
        compare(mainWindow.comparisonFieldState([authA,authB],"updateExecutionAuthorization"),"equal_unverified",
                "query freshness must not manufacture an expired execution authorization")
        const unavailable = Object.assign({}, other, {coreUpdateStatus:"unavailable"})
        compare(mainWindow.comparisonFieldValue(unavailable,"latestVersion"),"检查不可用")
        compare(mainWindow.comparisonFieldState([base,other],"installedVersionSpecifier"),"unknown")
        compare(mainWindow.comparisonFieldState([base,other],"currentVersion"),"equal_unverified")
        const otherSource = Object.assign({},other,{updateSourceUri:"https://other.invalid/"})
        compare(mainWindow.comparisonFieldState([base,otherSource],"latestVersion"),"incomparable")
    }

    function test_cmp3_first_screen_toolbar_uses_real_modes_and_category() {
        const calls = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        const selection = JSON.stringify(softwareModel.batchUpdateSelection)
        mainWindow.reducedMotion = true
        mainWindow.detailTabIndex = 1
        verify(waitForPolish(mainWindow))
        verify(mainWindow.comparisonHeaderToolbarVisible)
        const full = named("detailComparisonFullMatrixButton")
        verify(full.enabled && full.visible && full.contentItem.width >= full.contentItem.implicitWidth)
        let clicks = 0
        full.clicked.connect(() => ++clicks)
        mouseClick(full)
        tryCompare(mainWindow,"compareMode",true)
        compare(mainWindow.comparisonViewMode,"full")
        compare(clicks,1)
        verify(waitForPolish(mainWindow))
        clickComparisonReturn()
        tryCompare(mainWindow,"compareMode",false)
        verify(waitForPolish(mainWindow))
        const filter = named("detailComparisonFilterButton")
        mouseClick(filter)
        const menu = named("detailComparisonCategoryMenu")
        tryCompare(menu,"visible",true)
        tryCompare(menu,"opacity",1)
        compare(menu.count,mainWindow.comparisonCategories.length)
        const source = menu.itemAt(2)
        compare(source.text,"安装来源")
        let selections = 0
        source.triggered.connect(() => ++selections)
        mouseClick(source)
        tryCompare(mainWindow,"comparisonCategory","source")
        tryCompare(mainWindow,"compareMode",true)
        tryCompare(menu,"visible",false)
        compare(selections,1)
        compare(mainWindow.comparisonViewMode,"differences")
        verify(mainWindow.comparisonRowsProjection.every(f =>
            mainWindow.comparisonFieldCategory(f.key)==="source"))
        compare(JSON.stringify(softwareModel.batchUpdateSelection),selection)
        compare(softwareModel.manualCheckRequestCount,calls)
        compare(softwareModel.updateExecutionCallCount,executions)
        clickComparisonReturn()
        tryCompare(mainWindow,"compareMode",false)
        compare(named("detailComparisonFilterCount").text,"筛选 1")
        verify(waitForPolish(mainWindow))
        full.forceActiveFocus()
        tryCompare(full,"activeFocus",true)
        keyClick(Qt.Key_Space)
        tryCompare(mainWindow,"compareMode",true)
        compare(mainWindow.comparisonViewMode,"full")
        compare(clicks,2,"the same first-screen action accepts real keyboard activation")
        clickComparisonReturn()
        compare(softwareModel.manualCheckRequestCount,calls)
        compare(softwareModel.updateExecutionCallCount,executions)
        if(uiCaptureDirectory.length) {
            waitForWorkbenchArtwork()
            captureMainWindow("cmp3-first-screen-toolbar.png")
        }
    }

    function test_cmp3_path_hit_does_not_invent_an_owner() {
        const record = {instanceId:"a"}
        const unknown = mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:[],ownedByThisInstance:false})
        verify(!unknown.known)
        compare(unknown.label,"归属未知")
        const self = mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:["a"],ownedByThisInstance:true})
        verify(self.known && self.label==="本实例")
        const other = mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:["b"],ownedByThisInstance:false})
        verify(other.known && other.label==="其他已知实例")
        const conflict = mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:["a","b"],ownedByThisInstance:true})
        verify(!conflict.known && conflict.label.indexOf("冲突")>=0)
        verify(!mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:["b"],ownedByThisInstance:true}).known)
        verify(!mainWindow.comparisonCommandOwnership(record,{ownerInstanceIds:["a"]}).known)
        verify(!mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:"a",ownedByThisInstance:true}).known)
        verify(!mainWindow.comparisonCommandOwnership(record,
            {ownerInstanceIds:[7],ownedByThisInstance:false}).known)
    }

    function test_cmp3_path_evidence_requires_exact_identity_and_current_context() {
        mainWindow.compareMode = true
        const cli = softwareModel.agentCliInstances[0]
        const record = { instanceId:cli.instanceId, softwareId:cli.softwareId,
            identityManager:cli.manager, installRoot:cli.managerInstallRoot }
        const evidence = mainWindow.comparisonCommandEvidence(record)
        verify(evidence.known && evidence.value.indexOf("/fixture/npm/bin/claude") >= 0)
        for (const change of [{instanceId:"other"},{softwareId:"other"},
                              {identityManager:"other"},{installRoot:"/other"}]) {
            verify(!mainWindow.comparisonCommandEvidence(Object.assign({},record,change)).known)
        }
        softwareModel.setScanRunningForTest(true)
        verify(!mainWindow.comparisonCommandEvidence(record).known,
               "a new scan invalidates old PATH evidence immediately")
    }

    function test_manual_instance_package_mark_has_a_filled_native_face() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.setSelected(0)
        mainWindow.detailTabIndex = 1
        mainWindow.detailPanelOpen = true
        verify(waitForPolish(mainWindow))
        tryCompare(named("detailPanel"), "x", 1144)
        const badge = named("detailInstanceManagerBadge_2")
        const glyph = named("detailInstanceManualPackageGlyph_2")
        compare(badge.managerId, "manual")
        compare(badge.managerKind, "manual")
        verify(badge.visible && glyph.visible && glyph.facetedPackage)
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const point = glyph.mapToItem(mainWindow.contentItem,
                                      glyph.width * 0.69, glyph.height * 0.60)
        verify(point.x >= 0 && point.x < mainWindow.width
               && point.y >= 0 && point.y < mainWindow.height)
        const pixel = windowRenderProbe.capture(mainWindow, point.x, point.y,
            uiCaptureDirectory.length ? "manual-package-filled-face.png" : "")
        verify(pixel.ok)
        verify(pixel.blue - pixel.red > 0.25 && pixel.green - pixel.red > 0.08,
               "the manual package mark needs the approved filled cyan-blue face")
        const darkPoint = glyph.mapToItem(mainWindow.contentItem,
                                          glyph.width * 0.31, glyph.height * 0.60)
        const darkFace = windowRenderProbe.capture(mainWindow, darkPoint.x, darkPoint.y, "")
        verify(darkFace.ok)
        verify(darkFace.red < 0.25 && darkFace.green < 0.28 && darkFace.blue < 0.35,
               "the left facet must stay dark with only a narrow reflective bevel")
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_instance_manager_marks_follow_stable_identity_and_adapt_to_width() {
        mainWindow.currentPageId = "workbench"
        mainWindow.detailTabIndex = 1
        mainWindow.compareMode = false
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.setSelected(0, true, false)
        compare(mainWindow.selectedInstances.length, 3)
        verify(waitForPolish(mainWindow.contentItem))

        const npmMark = named("detailInstanceManagerBadge_0")
        const miseMark = named("detailInstanceManagerBadge_1")
        const manualMark = named("detailInstanceManagerBadge_2")
        compare(npmMark.managerId, "npm")
        compare(npmMark.managerKind, "npm")
        verify(!findVisualItem(npmMark, "managerIdentityBadgeLabel"))
        compare(npmMark.hasCategoryMark, false)
        const npmMarkImage = findVisualItem(npmMark, "managerIdentityBadgeNpmImage")
        verify(npmMarkImage !== null && npmMarkImage.visible)
        tryCompare(npmMarkImage, "status", Image.Ready)
        compare(npmMark.useNpmWordmark, true)
        verify(String(npmMarkImage.source).endsWith("/assets/logos/npm-wordmark-white.svg"))
        compare(npmMarkImage.width, npmMark.markSize * 0.84)
        compare(npmMarkImage.anchors.leftMargin, npmMark.markSize * 0.08)
        verify(npmMarkImage.sourceSize.width >= npmMarkImage.width * 2,
               "small manager badges must decode the actual vector at physical resolution")
        compare(miseMark.managerId, "mise")
        compare(miseMark.managerKind, "mise")
        const miseGlyph = findVisualItem(miseMark, "managerCategoryGlyph")
        verify(miseGlyph.visible)
        compare(miseGlyph.manager, "mise")
        compare(manualMark.managerId, "manual")
        compare(manualMark.managerKind, "manual")
        compare(manualMark.hasCategoryMark, false)
        compare(npmMark.markSize, 30)
        compare(npmMark.width, 42)
        compare(named("instanceRow_0").height, 80)

        mainWindow.width = 1280
        mainWindow.height = 720
        tryCompare(mainWindow, "width", 1280)
        tryCompare(mainWindow, "height", 720)
        tryCompare(mainWindow, "detailRoomyTypography", false)
        tryCompare(npmMark, "markSize", 32)
        compare(named("detailInstanceManagerBadge_0").width, 32)
        verify(named("instanceRow_0").width > 0)

        mainWindow.width = 900
        mainWindow.height = 600
        tryCompare(mainWindow, "width", 900)
        tryCompare(mainWindow, "height", 600)
        tryCompare(npmMark, "markSize", 24)
        compare(named("detailInstanceManagerBadge_0").width, 24)
        verify(named("instanceRow_0").width > 0)

        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.selectedInstances = [Object.assign({}, mainWindow.selectedInstances[0], {
            identityManager: "pacman",
            instanceId: "fixture-pacman-badge"
        })]
        mainWindow.selectedInstanceIndex = 0
        mainWindow.detailPanelUserDismissed = false
        mainWindow.detailPanelExplicitlyOpened = true
        mainWindow.detailPanelOpen = true
        tryCompare(mainWindow, "detailPanelOpen", true)
        const pacmanMark = named("detailInstanceManagerBadge_0")
        tryCompare(pacmanMark, "managerKind", "pacman")
        const pacmanImage = findVisualItem(pacmanMark, "managerIdentityBadgePacmanImage")
        verify(pacmanImage !== null,
               "the pacman manager badge must expose its image item")
        tryVerify(() => pacmanMark.visible && pacmanImage.visible,
                  5000, "the reopened selected detail row must display the pacman identity asset")
        tryCompare(pacmanImage, "status", Image.Ready)
        verify(String(pacmanImage.source).indexOf("node_pacman_orb_clean_20261203.png") >= 0,
               "the pacman manager badge must load the independent transparent asset: "
                   + String(pacmanImage.source))
        const pacmanMonogram = findVisualItem(pacmanMark, "managerIdentityBadgeLabel")
        verify(!pacmanMonogram,
               "pacman identity must not fall back to an unexplained P monogram")
    }

    function test_requested_compare_mode_waits_for_multi_instance_selection() {
        mainWindow.compareModeLaunchPending = true
        mainWindow.setSelected(-1, false, false)
        compare(mainWindow.compareMode, false)
        compare(mainWindow.compareModeLaunchPending, true)

        mainWindow.setSelected(0, false, false)
        compare(mainWindow.selectedInstances.length, 3)
        compare(mainWindow.compareMode, true)
        compare(mainWindow.compareModeLaunchPending, false)
    }

    function test_cmp3_matrix_renders_three_instance_values_without_inferring_updates() {
        mouseClick(named("detailTab_1"))
        revealAndClick(named("detailComparisonFullMatrixButton"))
        tryCompare(mainWindow, "compareMode", true)

        const viewport = named("comparisonViewport")
        verify(viewport.visible)
        const renderedText = collectTexts(viewport.parent).join("\n")
        const expectedValues = [
            "npm 全局", "用户级", "1.0.28", "1.0.32", "可更新",
            "mise（复用）", "项目级", "1.0.21", "未检查", "需手动确认",
            "官方包（手动）", "系统级", "最新"
        ]
        for (let i = 0; i < expectedValues.length; ++i)
            verify(renderedText.indexOf(expectedValues[i]) >= 0,
                   "comparison matrix must render fixture value: " + expectedValues[i])
        verify(renderedText.indexOf("版本字符串不用于判断更新") >= 0,
               "comparison matrix must explain that version strings do not establish update state")
    }

    function test_cmp3_matrix_shows_registry_channel_and_check_evidence() {
        mouseClick(named("detailTab_1"))
        revealAndClick(named("detailComparisonFullMatrixButton"))
        tryCompare(mainWindow, "compareMode", true)

        const viewport = named("comparisonViewport")
        const renderedText = collectTexts(viewport.parent).join("\n")
        const expectedEvidence = [
            "registry.npmjs.org", "latest", "2026-11-01T12:00:00.000Z",
            "fixture-packument", "未知", "是"
        ]
        for (let i = 0; i < expectedEvidence.length; ++i)
            verify(renderedText.indexOf(expectedEvidence[i]) >= 0,
                   "comparison matrix must expose source evidence: " + expectedEvidence[i])
        verify(renderedText.indexOf("更新来源 URI") >= 0,
               "production comparison fields should expose the candidate source URI")
    }

    function test_comparison_stays_disabled_for_one_instance() {
        softwareModel.setInstanceCountForTest(1)
        mainWindow.setSelected(0)
        mouseClick(named("detailTab_1"))
        mouseClick(named("compareModeToggle"))
        compare(mainWindow.compareMode, false)
    }

    function test_workbench_controls_save_and_restore_a_named_layout() {
        const layoutName = "WB3-test-" + Date.now()
        const node = named("orbitNode_1")
        compare(node.layoutScale, 1)
        verify(node.layoutVisible)

        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        openWorkbenchLayouts()

        const scaleControl = named("workbenchModuleScale")
        scaleControl.forceActiveFocus()
        keyClick(Qt.Key_Up)
        tryCompare(node, "layoutScale", 1.05)
        compare(scaleControl.value, 105)

        mouseClick(named("workbenchModuleVisible"))
        tryCompare(node, "layoutVisible", false)

        named("workbenchLayoutName").text = layoutName
        mouseClick(named("workbenchLayoutSaveAs"))
        verify(mainWindow.workbenchLayoutNames.indexOf(layoutName) >= 0)
        compare(mainWindow.activeWorkbenchLayout, layoutName)

        const savedX = node.layoutX
        const savedY = node.layoutY
        mainWindow.applyWorkbenchLayout("默认")
        compare(node.layoutScale, 1)
        verify(node.layoutVisible)

        mainWindow.applyWorkbenchLayout(layoutName)
        compare(node.layoutScale, 1.05)
        verify(!node.layoutVisible)
        compare(node.layoutX, savedX)
        compare(node.layoutY, savedY)
    }

    function verifyOrbitPresentation() {
        const stage = named("orbitalStage")
        const viewport = named("workbenchOrbitViewport")
        const rectangles = []
        for (let i = 0; i < 7; ++i) {
            const node = findVisualItem(stage, "orbitNode_" + i)
            verify(node !== null)
            if (!node.layoutVisible)
                continue
            verify(node.layoutX >= 0 && node.layoutY >= 0)
            verify(node.layoutX + node.width <= stage.width + 0.01)
            verify(node.layoutY + node.height <= viewport.contentHeight + 0.01)
            for (let r of rectangles) {
                verify(node.layoutX >= r.x + r.width
                       || node.layoutX + node.width <= r.x
                       || node.layoutY >= r.y + r.height
                       || node.layoutY + node.height <= r.y,
                       "resized modules overlap: " + node.modelData.key + "/" + r.key)
            }
            rectangles.push({key: node.modelData.key, x: node.layoutX,
                             y: node.layoutY, width: node.width, height: node.height})
        }
        return rectangles
    }

    function test_workbench_saved_layout_restores_before_default_selection() {
        mainWindow.reducedMotion = true
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.detailPanelUserDismissed = true
        mainWindow.detailPanelOpen = false
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        mainWindow.selectedOrbitNodeIndex = 1
        mainWindow.setSelectedOrbitScale(1.25)
        tryCompare(mainWindow, "orbitReflowPending", false)
        const name = "WB3-reopen-" + Date.now()
        verify(mainWindow.saveWorkbenchLayoutAs(name))
        const saved = JSON.stringify(mainWindow.savedOrbitPositions)
        const destroyed = mainWindowsDestroyed
        mainWindow.close()
        mainWindow.destroy()
        mainWindow = null
        tryCompare(testCase, "mainWindowsDestroyed", destroyed + 1)
        // No fixture reset here: load the actual saved current layout in a
        // fresh formal Main, including its startup completion ordering.
        mainWindow = mainWindowComponent.createObject(null, {
            width: 900, height: 600, reducedMotion: true
        })
        verify(mainWindow !== null)
        mainWindow.show()
        tryCompare(mainWindow, "activeWorkbenchLayout", name)
        tryCompare(mainWindow, "orbitReflowPending", false)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), saved)
        compare(named("orbitNode_1").layoutScale, 1.25)
        compare(verifyOrbitPresentation().length, 7)
        mainWindow.restoreDefaultOrbitLayout()
    }

    function test_workbench_saved_layout_resize_uses_saved_basis_without_drift() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "detailPanelOpen", true)
        mouseClick(named("detailPanelClose"))
        tryCompare(mainWindow, "detailPanelOpen", false)
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        const original = mainWindow.captureOrbitLayout()
        const name = "WB3-resize-" + Date.now()
        verify(mainWindow.saveWorkbenchLayoutAs(name))
        mainWindow.applyWorkbenchLayout("默认")
        mainWindow.applyWorkbenchLayout(name)
        const saved = JSON.stringify(mainWindow.savedOrbitPositions)
        const sizes = [[1672, 941], [1280, 720], [900, 600], [941, 508],
                       [640, 480], [1672, 941], [900, 600], [1672, 941]]
        for (let n = 0; n < sizes.length; ++n) {
            mainWindow.width = sizes[n][0]
            mainWindow.height = sizes[n][1]
            tryCompare(mainWindow.contentItem, "width", sizes[n][0])
            tryCompare(mainWindow.contentItem, "height", sizes[n][1])
            verify(waitForPolish(mainWindow))
            tryCompare(mainWindow, "orbitReflowPending", false)
            const boxes = verifyOrbitPresentation()
            compare(boxes.length, 7)
            compare(JSON.stringify(mainWindow.savedOrbitPositions), saved,
                    "responsive presentation must not rewrite persisted user coordinates")
            console.info("SAVED_LAYOUT_RESIZE_VERIFIED", JSON.stringify({
                size: sizes[n], boxes: boxes,
                contentHeight: named("workbenchOrbitViewport").contentHeight
            }))
        }
        const current = mainWindow.captureOrbitLayout()
        for (let key of Object.keys(original)) {
            verify(Math.abs(current[key].x - original[key].x) < 0.01, key + " x drift")
            verify(Math.abs(current[key].y - original[key].y) < 0.01, key + " y drift")
            compare(current[key].scale, original[key].scale)
        }
        compare(named("workbenchOrbitViewport").contentY, 0)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        mainWindow.restoreDefaultOrbitLayout()
    }

    function test_workbench_enlarged_saved_modules_keep_size_and_keyboard_access() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "detailPanelOpen", true)
        mouseClick(named("detailPanelClose"))
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        mainWindow.selectedOrbitNodeIndex = 1
        mainWindow.setSelectedOrbitScale(1.5)
        const enlarged = named("orbitNode_1")
        compare(enlarged.layoutScale, 1.5)
        tryCompare(mainWindow, "orbitReflowPending", false)
        const name = "WB3-overflow-" + Date.now()
        verify(mainWindow.saveWorkbenchLayoutAs(name))
        mainWindow.applyWorkbenchLayout("默认")
        mainWindow.applyWorkbenchLayout(name)
        const saved = JSON.stringify(mainWindow.savedOrbitPositions)
        mainWindow.width = 640
        mainWindow.height = 480
        tryCompare(mainWindow.contentItem, "width", 640)
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        compare(enlarged.layoutScale, 1.5, "do not silently reduce a user module scale")
        compare(verifyOrbitPresentation().length, 7)
        const viewport = named("workbenchOrbitViewport")
        verify(viewport.contentHeight > viewport.height)
        mainWindow.enterWorkbenchEditMode()
        const last = named("orbitNode_6")
        last.forceActiveFocus()
        tryCompare(last, "activeFocus", true)
        tryVerify(() => last.layoutY >= viewport.contentY
                  && last.layoutY + last.height <= viewport.contentY + viewport.height + 0.01)
        const previousY = last.layoutY
        keyClick(Qt.Key_Up)
        verify(last.layoutY <= previousY)
        compare(verifyOrbitPresentation().length, 7)
        // Cancel must restore the saved state, including coordinate basis.
        mainWindow.cancelWorkbenchEditMode()
        compare(JSON.stringify(mainWindow.savedOrbitPositions), saved)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        mainWindow.restoreDefaultOrbitLayout()
    }

    function clickWorkbenchUndo(useKeyboard) {
        const control = named("workbenchEditUndo")
        control.forceActiveFocus()
        tryCompare(control, "activeFocus", true)
        verify(waitForPolish(mainWindow))
        const viewport = named("workbenchLayoutViewport")
        const position = control.mapToItem(viewport, 0, 0)
        verify(control.visible && control.enabled)
        verify(position.x >= 0 && position.y >= 0
               && position.x + control.width <= viewport.width
               && position.y + control.height <= viewport.height)
        let clicks = 0
        control.clicked.connect(function() { ++clicks })
        if (useKeyboard) {
            control.forceActiveFocus()
            tryCompare(control, "activeFocus", true)
            keyClick(Qt.Key_Space)
        } else {
            mouseClick(control)
        }
        compare(clicks, 1, "undo must receive an actual control activation")
        tryCompare(mainWindow, "orbitReflowPending", false)
    }

    function chooseWorkbenchPreset(name) {
        const combo = named("workbenchLayoutSelector")
        const index = mainWindow.workbenchLayoutNames.indexOf(name)
        verify(index >= 0)
        verify(combo.enabled, "preset switching is only available outside edit mode")
        combo.forceActiveFocus()
        tryCompare(combo, "activeFocus", true)
        verify(waitForPolish(mainWindow))
        const viewport = named("workbenchLayoutViewport")
        tryVerify(() => {
            const point = combo.mapToItem(viewport, 0, 0)
            return point.y >= 0 && point.y + combo.height <= viewport.height
        })
        mouseClick(combo)
        tryCompare(combo.popup, "visible", true)
        const view = combo.popup.contentItem
        verify(view && typeof view.positionViewAtIndex === "function")
        view.positionViewAtIndex(index, ListView.Center)
        verify(waitForPolish(mainWindow))
        let delegate = null
        tryVerify(() => {
            delegate = view.itemAtIndex(index)
            return delegate !== null && delegate.visible && delegate.height > 0
        })
        mouseClick(delegate)
        tryCompare(combo.popup, "visible", false)
        tryCompare(mainWindow, "activeWorkbenchLayout", name)
        tryCompare(mainWindow, "orbitReflowPending", false)
    }

    function test_workbench_cancel_restores_preset_after_reset() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        mainWindow.setSelectedOrbitScale(1.05)
        tryCompare(mainWindow, "orbitReflowPending", false)
        const name = "<b>WB3-cancel</b>-" + Date.now()
        verify(mainWindow.saveWorkbenchLayoutAs(name))
        const saved = JSON.stringify(mainWindow.savedOrbitPositions)
        const before = mainWindow.captureOrbitLayout()
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditReset"))
        tryCompare(mainWindow, "activeWorkbenchLayout", "默认")
        compare(mainWindow.orbitUndoStates.length, 1)
        clickWorkbenchCancel()
        compare(mainWindow.activeWorkbenchLayout, name)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), saved)
        compare(mainWindow.canUndoWorkbenchEdit, false)
        compare(mainWindow.undoWorkbenchEdit(), false)
        const after = mainWindow.captureOrbitLayout()
        for (let key of Object.keys(before)) {
            verify(Math.abs(before[key].x - after[key].x) < 0.01)
            verify(Math.abs(before[key].y - after[key].y) < 0.01)
            compare(before[key].scale, after[key].scale)
            compare(before[key].visible, after[key].visible)
        }
        compare(named("workbenchLayoutMessage").textFormat, Text.PlainText)
        verify(mainWindow.workbenchLayoutMessage.indexOf(name) >= 0)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        mainWindow.restoreDefaultOrbitLayout()
    }

    function test_workbench_undo_restores_scale_visibility_and_pointer_move() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        const before = mainWindow.captureOrbitLayout()
        const raw = JSON.stringify(mainWindow.savedOrbitPositions)
        const node = named("orbitNode_1")
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        openWorkbenchLayouts()
        verify(!named("workbenchEditUndo").enabled)
        const scale = named("workbenchModuleScale")
        scale.forceActiveFocus()
        keyClick(Qt.Key_Up)
        tryCompare(node, "layoutScale", 1.05)
        tryCompare(mainWindow, "orbitReflowPending", false)
        compare(mainWindow.orbitUndoStates.length, 1)
        mouseClick(named("workbenchModuleVisible"))
        tryCompare(node, "layoutVisible", false)
        tryCompare(mainWindow, "orbitReflowPending", false)
        compare(mainWindow.orbitUndoStates.length, 2)
        clickWorkbenchUndo(false)
        verify(node.layoutVisible)
        compare(node.layoutScale, 1.05)
        compare(mainWindow.orbitUndoStates.length, 1)
        clickWorkbenchUndo(true)
        compare(node.layoutScale, 1)
        compare(scale.value, 100)
        verify(named("workbenchModuleVisible").checked)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), raw)
        verify(!named("workbenchEditUndo").enabled)
        keyClick(Qt.Key_Escape)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        mouseDrag(node, node.width / 2, node.height / 2, 37, 29)
        tryVerify(() => Math.abs(node.layoutX - before.pacman.x) > 0.01
                    || Math.abs(node.layoutY - before.pacman.y) > 0.01)
        compare(mainWindow.orbitUndoStates.length, 1)
        openWorkbenchLayouts()
        clickWorkbenchUndo(false)
        verify(Math.abs(node.layoutX - before.pacman.x) < 0.01)
        verify(Math.abs(node.layoutY - before.pacman.y) < 0.01)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), raw)
        compare(mainWindow.orbitUndoStates.length, 0)
        compare(verifyOrbitPresentation().length, 7)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        clickWorkbenchCancel()
    }

    function test_workbench_undo_reset_and_visibility_preserves_presets_on_resize() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.detailPanelUserDismissed = true
        mainWindow.detailPanelOpen = false
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        mainWindow.setSelectedOrbitScale(1.05)
        tryCompare(mainWindow, "orbitReflowPending", false)
        const nameA = "WB3-undo-A-" + Date.now()
        const nameB = "WB3-undo-B-" + Date.now()
        verify(mainWindow.saveWorkbenchLayoutAs(nameA))
        const stateA = JSON.stringify(mainWindow.savedOrbitPositions)
        const geometryA = mainWindow.captureOrbitLayout()
        mainWindow.setSelectedOrbitVisible(false)
        tryCompare(mainWindow, "orbitReflowPending", false)
        verify(mainWindow.saveWorkbenchLayoutAs(nameB))
        const stateB = JSON.stringify(mainWindow.savedOrbitPositions)
        // Preset selection keeps its existing browse-only gate. Select A
        // through the real popup before entering the edit session.
        openWorkbenchLayouts()
        chooseWorkbenchPreset(nameA)
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        openWorkbenchLayouts()
        verify(!named("workbenchLayoutSelector").enabled)
        mouseClick(named("workbenchModuleVisible"))
        tryCompare(named("orbitNode_1"), "layoutVisible", false)
        tryCompare(mainWindow, "orbitReflowPending", false)
        const hiddenStateA = JSON.stringify(mainWindow.savedOrbitPositions)
        compare(mainWindow.orbitUndoStates.length, 1)
        const reset = named("workbenchEditReset")
        reset.forceActiveFocus()
        tryCompare(reset, "activeFocus", true)
        verify(waitForPolish(mainWindow))
        mouseClick(reset)
        tryCompare(mainWindow, "activeWorkbenchLayout", "默认")
        compare(mainWindow.orbitUndoStates.length, 2)
        mainWindow.width = 900
        mainWindow.height = 600
        tryCompare(mainWindow.contentItem, "width", 900)
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        clickWorkbenchUndo(false)
        compare(mainWindow.activeWorkbenchLayout, nameA)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), hiddenStateA)
        compare(named("orbitNode_1").layoutVisible, false)
        compare(verifyOrbitPresentation().length, 6)
        clickWorkbenchUndo(true)
        compare(mainWindow.activeWorkbenchLayout, nameA)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), stateA)
        verify(named("orbitNode_1").layoutVisible)
        compare(verifyOrbitPresentation().length, 7)
        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow.contentItem, "width", 1672)
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        const restored = mainWindow.captureOrbitLayout()
        for (let key of Object.keys(geometryA)) {
            verify(Math.abs(restored[key].x - geometryA[key].x) < 0.01)
            verify(Math.abs(restored[key].y - geometryA[key].y) < 0.01)
        }
        clickWorkbenchCancel()
        verify(mainWindow.workbenchLayoutNames.indexOf(nameB) >= 0)
        openWorkbenchLayouts()
        chooseWorkbenchPreset(nameB)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), stateB)
        compare(mainWindow.canUndoWorkbenchEdit, false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        mainWindow.restoreDefaultOrbitLayout()
    }

    function test_workbench_boundary_keys_and_rejected_resize_do_not_create_undo_steps() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.width = 900
        mainWindow.height = 600
        mainWindow.detailPanelOpen = false
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        for (let action of [
            {index: 0, key: Qt.Key_Left}, {index: 2, key: Qt.Key_Right},
            {index: 0, key: Qt.Key_Up}, {index: 6, key: Qt.Key_Down}
        ]) {
            const node = named("orbitNode_" + action.index)
            const before = {x: node.layoutX, y: node.layoutY}
            node.forceActiveFocus()
            tryCompare(node, "activeFocus", true)
            keyClick(action.key)
            compare(node.layoutX, before.x, "an outward key cannot snap the module backwards")
            compare(node.layoutY, before.y, "an outward key cannot relocate it into another row")
            compare(mainWindow.orbitUndoStates.length, 0)
        }
        const before = JSON.stringify(mainWindow.captureOrbitLayout())
        mainWindow.selectedOrbitNodeIndex = 1
        mainWindow.setSelectedOrbitScale(1.5)
        tryCompare(mainWindow, "orbitReflowPending", false)
        verify(mainWindow.workbenchLayoutMessage.indexOf("不足") >= 0)
        compare(JSON.stringify(mainWindow.captureOrbitLayout()), before)
        compare(mainWindow.orbitUndoStates.length, 0)
        compare(mainWindow.undoWorkbenchEdit(), false)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        openWorkbenchLayouts()
        clickWorkbenchCancel()
    }

    function test_workbench_keyboard_focus_has_a_real_visible_outline() {
        mainWindow.reducedMotion = true
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        const first = named("orbitNode_0"), next = named("orbitNode_1")
        const outline = findVisualItem(first, "orbitNodeEditOutline_agent")
        verify(outline !== null)
        const point = first.mapToItem(mainWindow.contentItem, first.width / 2, 1)
        first.forceActiveFocus()
        tryCompare(first, "activeFocus", true)
        compare(outline.border.width, 3)
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const focused = windowRenderProbe.capture(mainWindow, point.x, point.y,
            uiCaptureDirectory.length ? "workbench-keyboard-focused.png" : "")
        verify(focused.ok)
        compare(focused.color, mainWindow.indigo.toString())
        next.forceActiveFocus()
        tryCompare(next, "activeFocus", true)
        compare(first.activeFocus, false)
        compare(outline.border.width, 2)
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const unfocused = windowRenderProbe.capture(mainWindow, point.x, point.y,
            uiCaptureDirectory.length ? "workbench-keyboard-unfocused.png" : "")
        verify(unfocused.ok)
        compare(unfocused.color, "#6b6df2")
        verify(focused.color !== unfocused.color,
               "actual pixels, not only focus metadata, must distinguish the selected module")
        mainWindow.cancelWorkbenchEditMode()
        compare(outline.border.width, 0)
    }

    function test_workbench_live_summary_update_keeps_focused_edit_and_undo() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        openWorkbenchLayouts()
        const scale = named("workbenchModuleScale")
        scale.forceActiveFocus()
        keyClick(Qt.Key_Up)
        const node = named("orbitNode_1")
        tryCompare(node, "layoutScale", 1.05)
        tryCompare(mainWindow, "orbitReflowPending", false)
        compare(mainWindow.orbitUndoStates.length, 1)
        const raw = JSON.stringify(mainWindow.savedOrbitPositions)
        keyClick(Qt.Key_Escape)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        node.forceActiveFocus()
        tryCompare(node, "activeFocus", true)
        const oldSummary = named("orbitNodeSubtitle_agent").text
        // This is an explicit UI fixture update, separate from the real Core
        // count-changing integration regression in software_model_broker_e2e.
        softwareModel.setVisualReferenceForTest(true)
        tryCompare(mainWindow, "visualReferenceMode", true)
        tryCompare(named("orbitNodeSubtitle_agent"), "text", "86 个软件")
        verify(named("orbitNodeSubtitle_agent").text !== oldSummary)
        compare(named("orbitNode_1"), node, "live evidence must not replace the focused module")
        verify(node.activeFocus)
        compare(node.layoutScale, 1.05)
        compare(JSON.stringify(mainWindow.savedOrbitPositions), raw)
        compare(mainWindow.orbitUndoStates.length, 1, "data refresh is not a user edit")
        openWorkbenchLayouts()
        clickWorkbenchUndo(true)
        compare(node.layoutScale, 1)
        compare(named("orbitNodeSubtitle_agent").text, "86 个软件",
                "undo restores layout only, never old count evidence")
        compare(mainWindow.orbitUndoStates.length, 0)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        clickWorkbenchCancel()
        softwareModel.setVisualReferenceForTest(false)
    }

    function test_workbench_node_drag_snaps_and_commits_position() {
        const node = named("orbitNode_1")
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)

        const oldX = node.layoutX
        const oldY = node.layoutY
        mouseDrag(node, node.width / 2, node.height / 2, 37, 29)

        tryVerify(() => node.layoutX !== oldX || node.layoutY !== oldY)
        compare(node.layoutX % node.gridSize, 0)
        compare(node.layoutY % node.gridSize, 0)
        verify(node.layoutX >= 0 && node.layoutX <= node.maxGridX())
        verify(node.layoutY >= 0 && node.layoutY <= node.maxGridY())
        tryCompare(node, "layoutX", mainWindow.savedOrbitPositions.pacman.x)
        tryCompare(node, "layoutY", mainWindow.savedOrbitPositions.pacman.y)
        compare(mainWindow.savedOrbitPositions.pacman.x, node.layoutX)
        compare(mainWindow.savedOrbitPositions.pacman.y, node.layoutY)
    }

    function test_workbench_minimum_scale_keeps_readable_content_data() {
        return [
            {tag: "wide", width: 1672, height: 941},
            {tag: "compact", width: 900, height: 600},
            {tag: "short", width: 640, height: 480}
        ]
    }

    function test_workbench_minimum_scale_keeps_readable_content(data) {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion = true
        mainWindow.width = data.width
        mainWindow.height = data.height
        mainWindow.detailPanelUserDismissed = true
        mainWindow.detailPanelOpen = false
        tryCompare(mainWindow.contentItem, "width", data.width)
        tryCompare(mainWindow.contentItem, "height", data.height)
        expandCompactSources()
        mainWindow.restoreDefaultOrbitLayout()
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        const node = named("orbitNode_1")
        const title = findVisualItem(node, "orbitNodeTitle_pacman")
        const subtitle = findVisualItem(node, "orbitNodeSubtitle_pacman")
        verify(title !== null && subtitle !== null)
        const before = {height: node.height, titleFont: title.font.pixelSize,
                        subtitleFont: subtitle.font.pixelSize, width: node.width}
        mainWindow.selectedOrbitNodeIndex = 1
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        openWorkbenchLayouts()
        const size = named("workbenchModuleScale")
        size.forceActiveFocus()
        tryCompare(size, "activeFocus", true)
        for (let i = 0; i < 5; ++i)
            keyClick(Qt.Key_Down)
        tryCompare(node, "layoutScale", 0.75)
        compare(size.value, 75)
        keyClick(Qt.Key_Escape)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        verify(waitForPolish(mainWindow))
        tryCompare(mainWindow, "orbitReflowPending", false)
        const origin = title.mapToItem(mainWindow.contentItem, 0, 0)
        const unit = title.mapToItem(mainWindow.contentItem, 1, 0)
        const effectiveScale = Math.hypot(unit.x - origin.x, unit.y - origin.y)
        verify(title.font.pixelSize * effectiveScale >= before.titleFont - 0.01)
        verify(subtitle.font.pixelSize * effectiveScale >= before.subtitleFont - 0.01)
        compare(node.height, before.height, "respect the existing content height at minimum scale")
        verify(Math.abs(node.width - before.width * 0.75) < 0.01)
        for (let label of [title, subtitle]) {
            const p = label.mapToItem(node, 0, 0)
            const bottomRight = label.mapToItem(node, label.width, label.height)
            verify(p.x >= 0 && p.y >= 0)
            verify(bottomRight.x <= node.width + 0.01 && bottomRight.y <= node.height + 0.01,
                   "readable text must stay inside the actual module hit region")
        }
        compare(verifyOrbitPresentation().length, 7)
        console.info("MINIMUM_SCALE_VERIFIED", JSON.stringify({size: [data.width, data.height],
            titleFont: title.font.pixelSize * effectiveScale,
            subtitleFont: subtitle.font.pixelSize * effectiveScale,
            height: node.height, width: node.width}))
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
        mainWindow.cancelWorkbenchEditMode()
        mainWindow.restoreDefaultOrbitLayout()
    }

    function test_workbench_scale_control_cannot_cover_neighboring_nodes() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = true
        mainWindow.width = 900
        mainWindow.height = 600
        mainWindow.detailPanelOpen = false
        mainWindow.restoreDefaultOrbitLayout()
        tryCompare(mainWindow.contentItem, "width", 900)
        tryCompare(mainWindow, "compactOrbit", true)
        verify(waitForPolish(mainWindow.contentItem))
        const node = named("orbitNode_1")
        const stage = named("orbitalStage")
        const before = mainWindow.captureOrbitLayout()
        mainWindow.selectedOrbitNodeIndex = 1
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        openWorkbenchLayouts()
        const sizeControl = named("workbenchModuleScale")
        sizeControl.forceActiveFocus()
        tryCompare(sizeControl, "activeFocus", true)
        for (let step = 0; step < 10; ++step)
            keyClick(Qt.Key_Up)
        compare(sizeControl.value, Math.round(node.layoutScale * 100),
                "the control must show the actual accepted size after a rejected request")
        if (node.layoutScale < 1.5)
            compare(node.dropFeedback, "rejected")
        if (uiCaptureDirectory.length > 0) {
            mainWindow.update()
            verify(waitForRendering(mainWindow.contentItem))
            verify(windowRenderProbe.capture(mainWindow, 0, 0, "layout-scale-feedback-900x600.png").ok)
        }
        keyClick(Qt.Key_Escape)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        verify(waitForPolish(mainWindow.contentItem))
        if (uiCaptureDirectory.length > 0) {
            for (const name of ["workbenchSceneArt", "workbenchHeroine", "workbenchHeroineTrain"])
                tryCompare(named(name), "status", Image.Ready)
            const core = findVisualItem(stage, "magicCore")
            verify(core !== null)
            tryCompare(findVisualItem(core, "magicCoreArtwork"), "status", Image.Ready)
            tryCompare(findVisualItem(core, "magicCoreReferenceGlowOverlay"), "status", Image.Ready)
            mainWindow.update()
            verify(waitForRendering(mainWindow.contentItem))
            verify(windowRenderProbe.capture(mainWindow, 0, 0, "layout-scale-900x600.png").ok)
        }
        const position = node.mapToItem(stage, 0, 0)
        verify(position.x >= 0 && position.y >= 0
               && position.x + node.width <= stage.width
               && position.y + node.height <= stage.height,
               "resizing through the real control must stay inside the stage")
        for (let index = 0; index < 7; ++index) {
            if (index === 1)
                continue
            const neighbor = named("orbitNode_" + index)
            if (!neighbor.visible)
                continue
            const other = neighbor.mapToItem(stage, 0, 0)
            const intersects = position.x < other.x + neighbor.width
                && position.x + node.width > other.x
                && position.y < other.y + neighbor.height
                && position.y + node.height > other.y
            verify(!intersects, "resizing pacman must not cover node " + index
                   + "; scale=" + node.layoutScale + ", position=" + JSON.stringify(position))
        }
        if (node.layoutScale < 1.5) {
            verify(mainWindow.workbenchLayoutMessage.length > 0,
                   "a rejected size must explain why the last valid size was retained")
        }
        openWorkbenchLayouts()
        clickWorkbenchCancel()
        compare(node.layoutScale, before.pacman.scale)
        compare(node.layoutX, before.pacman.x)
        compare(node.layoutY, before.pacman.y)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_workbench_show_control_cannot_cover_a_moved_neighbor() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = true
        mainWindow.width = 900
        mainWindow.height = 600
        mainWindow.detailPanelOpen = false
        mainWindow.restoreDefaultOrbitLayout()
        tryCompare(mainWindow.contentItem, "width", 900)
        tryCompare(mainWindow, "compactOrbit", true)
        verify(waitForPolish(mainWindow.contentItem))
        const node = named("orbitNode_1")
        const neighbor = named("orbitNode_2")
        const stage = named("orbitalStage")
        const originalX = node.layoutX
        const originalY = node.layoutY
        mainWindow.selectedOrbitNodeIndex = 1
        openWorkbenchLayouts()
        mouseClick(named("workbenchEditToggle"))
        tryCompare(mainWindow, "workbenchEditMode", true)
        openWorkbenchLayouts()
        mouseClick(named("workbenchModuleVisible"))
        tryCompare(node, "layoutVisible", false)
        keyClick(Qt.Key_Escape)
        tryCompare(named("workbenchLayoutsDialog"), "visible", false)
        const oldNeighborX = neighbor.layoutX
        mouseDrag(neighbor, neighbor.width / 2, neighbor.height / 2,
                  originalX - neighbor.layoutX, originalY - neighbor.layoutY)
        tryVerify(() => neighbor.layoutX !== oldNeighborX)
        verify(neighbor.layoutX < originalX + node.width
               && neighbor.layoutX + neighbor.width > originalX
               && neighbor.layoutY < originalY + node.height
               && neighbor.layoutY + neighbor.height > originalY,
               "the real drag must occupy part of the hidden module's previous region")
        mainWindow.selectedOrbitNodeIndex = 1
        openWorkbenchLayouts()
        const showControl = named("workbenchModuleVisible")
        compare(showControl.checked, false)
        mouseClick(showControl)
        compare(showControl.checked, node.layoutVisible,
                "the checkbox must show the actual result of revealing a module")
        if (node.layoutVisible) {
            const position = node.mapToItem(stage, 0, 0)
            const other = neighbor.mapToItem(stage, 0, 0)
            verify(position.x >= other.x + neighbor.width
                   || position.x + node.width <= other.x
                   || position.y >= other.y + neighbor.height
                   || position.y + node.height <= other.y,
                   "showing a module must not cover a neighbor moved into its old region")
        } else {
            verify(mainWindow.workbenchLayoutMessage.length > 0,
                   "a module that cannot fit must remain hidden with an explanation")
        }
        if (uiCaptureDirectory.length > 0) {
            mainWindow.update()
            verify(waitForRendering(mainWindow.contentItem))
            verify(windowRenderProbe.capture(mainWindow, 0, 0, "layout-show-feedback-900x600.png").ok)
        }
        clickWorkbenchCancel()
        verify(node.layoutVisible)
        compare(node.layoutX, originalX)
        compare(node.layoutY, originalY)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_workbench_layout_dialog_preserves_surface_and_short_window_access() {
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mainWindow.currentPageId = "workbench"
        mainWindow.reducedMotion = true
        mainWindow.width = 900
        mainWindow.height = 600
        mainWindow.detailPanelOpen = false
        mainWindow.restoreDefaultOrbitLayout()
        tryCompare(mainWindow.contentItem, "width", 900)
        const dialog = named("workbenchLayoutsDialog")
        dialog.open()
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        compare(dialog.opacity, 1, "reduced motion must reach the visible state on the first rendered frame")
        compare(dialog.scale, 1)
        const overlay = mainWindow.Overlay.overlay
        tryVerify(() => findVisualItem(overlay, "workbenchLayoutsDimmer") !== null)
        compare(findVisualItem(overlay, "workbenchLayoutsDimmer").opacity, 1)
        mainWindow.update()
        verify(waitForRendering(mainWindow.contentItem))
        const sample = dialog.background.mapToItem(mainWindow.contentItem, 8, dialog.background.height / 2)
        const probe = windowRenderProbe.capture(mainWindow, sample.x, sample.y, "layout-dialog-surface.png")
        verify(probe.ok)
        console.info("WORKBENCH_DIALOG_SURFACE_PIXEL", JSON.stringify(probe))
        verify(Math.abs(probe.red - 248 / 255) < 0.01
               && Math.abs(probe.green - 249 / 255) < 0.01
               && Math.abs(probe.blue - 1) < 0.01,
               "the software backend must paint the dialog body, not only its header and footer")
        mainWindow.width = 640
        mainWindow.height = 480
        tryCompare(mainWindow.contentItem, "width", 640)
        verify(waitForPolish(mainWindow.contentItem))
        verify(dialog.x >= 0 && dialog.y >= 0
               && dialog.x + dialog.width <= mainWindow.width
               && dialog.y + dialog.height <= mainWindow.height)
        const viewport = named("workbenchLayoutViewport")
        const flickable = viewport.contentItem
        verify(flickable.contentHeight > flickable.height,
               "short-window content must scroll instead of losing the bottom controls")
        mouseWheel(viewport, viewport.width - 12, viewport.height / 2, 0, -240)
        tryVerify(() => flickable.contentY > 0)
        flickable.contentY = 0
        named("workbenchLayoutSelector").forceActiveFocus()
        keyClick(Qt.Key_Tab)
        const nameField = named("workbenchLayoutName")
        tryVerify(() => nameField.activeFocus || nameField.contentItem.activeFocus)
        const position = nameField.mapToItem(viewport, 0, 0)
        verify(position.y >= 0 && position.y + nameField.height <= flickable.height,
               "keyboard focus must reveal the complete field inside the scroll viewport")
        keyClick(Qt.Key_Tab)
        const saveAs = named("workbenchLayoutSaveAs")
        tryCompare(saveAs, "activeFocus", true)
        const savePosition = saveAs.mapToItem(viewport, 0, 0)
        verify(savePosition.y >= 0 && savePosition.y + saveAs.height <= flickable.height,
               "keyboard focus must reveal the complete save action inside the scroll viewport")
        dialog.close()
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_homepage_table_typography_respects_compact_breakpoint() {
        resizeMainWindowToActual(1672, 941)
        tryCompare(mainWindow, "width", 1672)
        tryCompare(mainWindow, "height", 941)
        tryCompare(mainWindow, "compactNav", false)
        compare(named("softwareColumnHeader_0").font.pixelSize, 12)
        compare(named("softwareRowName_0").font.pixelSize, 13)
        compare(named("softwareRowSubtitle_0").font.pixelSize, 12)
        compare(named("softwareRow_0").height, 38)
        compare(named("softwareList").spacing, 0.5)
        verify(waitForPolish(mainWindow.contentItem))
        const list = named("softwareList")
        compare(named("softwareRow_0").mapToItem(mainWindow.contentItem, 0, 0).y, 715)
        compare(named("softwareRow_4").mapToItem(mainWindow.contentItem, 0, 0).y, 869)
        compare(list.height, 192,
                "five complete reference-height rows must fit without a clipped sixth row")
        verify(named("softwareRow_4").mapToItem(list, 0, 38).y <= list.height)
        compare(named("softwareSelectAllCheckbox").mapToItem(mainWindow.contentItem, 0, 0).x, 311)
        compare(named("softwareRowSelector_0").mapToItem(mainWindow.contentItem, 0, 0).x, 311)

        resizeMainWindowToActual(1280, 720)
        tryCompare(mainWindow, "width", 1280)
        tryCompare(mainWindow, "height", 720)
        tryCompare(mainWindow, "compactNav", true)
        compare(named("softwareColumnHeader_0").font.pixelSize, 12)
        compare(named("softwareRowName_0").font.pixelSize, 13)
        compare(named("softwareRowSubtitle_0").font.pixelSize, 11)
        compare(named("softwareRow_0").height, 31)
        compare(named("softwareList").spacing, 4)
        compare(named("orbitalStage").y, 224,
                "the 720px orbital stage must retain clearance above the taller inventory")

        resizeMainWindowToActual(900, 600)
        tryCompare(mainWindow, "width", 900)
        tryCompare(mainWindow, "height", 600)
        compare(named("softwareColumnHeader_0").font.pixelSize, 12)
        compare(named("softwareRowName_0").font.pixelSize, 13)
        compare(named("softwareRowSubtitle_0").font.pixelSize, 11)
        const compactRowMore = named("softwareRowMoreButton_0")
        verify(compactRowMore,
               "the compact layout must retain the row detail menu button")
        compare(compactRowMore.helpTooltipVisible, false,
                "the full-page compact layout must not let the row hint cover table content")

        resizeMainWindowToActual(1672, 941)
    }

    function test_long_instance_version_keeps_scope_column_clear() {
        mainWindow.currentPageId = "workbench"
        mainWindow.detailTabIndex = 1
        mainWindow.setSelected(0, true, true)
        const originalInstances = mainWindow.selectedInstances
        const longVersion = "2026.12.02-development-build-" + Array(24).join("abcdef0123456789")
        const instance = Object.assign({}, originalInstances[0], {
            currentVersion: longVersion, coreUpdateStatus: "candidate", latestVersion: "2027.1.0"
        })
        mainWindow.selectedInstances = [instance]
        for (const size of [[1672, 941], [1280, 720], [900, 600]]) {
            resizeMainWindowToActual(size[0], size[1])
            verify(waitForPolish(mainWindow.contentItem))
            verify(named("detailPanel").visible && mainWindow.detailPanelOpen,
                   "the candidate and failure states must be checked in an open detail panel")
            const version = named("detailInstanceVersion_0")
            const scope = named("detailInstanceSourceContext_0")
            const row = named("instanceRow_0")
            compare(version.text, longVersion)
            compare(version.Accessible.name, longVersion)
            compare(named("detailInstanceStatus_0").text, "候选 → 2027.1.0",
                    "a production candidate must appear beside its installed version")
            console.info("LONG_VERSION_ACTUAL_GEOMETRY", JSON.stringify({
                size: size, naturalWidth: version.implicitWidth, width: version.width,
                truncated: version.truncated,
                right: version.mapToItem(row, version.width, 0).x,
                scopeLeft: scope.mapToItem(row, 0, 0).x
            }))
            if (uiCaptureDirectory.length) {
                mainWindow.update()
                verify(waitForRendering(mainWindow.contentItem))
                verify(windowRenderProbe.capture(mainWindow, 0, 0,
                    "measured-version-" + size[0] + "x" + size[1] + ".png").saved)
            }
            verify(version.implicitWidth > version.width,
                   "the overflow fixture must exceed the allocated version column at " + size[0])
            verify(version.truncated, "long versions must stay bounded at " + size[0])
            verify(version.mapToItem(row, version.width, 0).x
                   < scope.mapToItem(row, 0, 0).x,
                   "the installed version must not obscure the scope at " + size[0])
            if (uiCaptureDirectory.length > 0)
                captureMainWindow("long-instance-version-" + size[0] + "x" + size[1] + ".png")
        }
        mainWindow.selectedInstances = [Object.assign({}, instance, {coreUpdateStatus: "cancelled"})]
        compare(named("detailInstanceStatus_0").text, "已取消",
                "an old candidate must not override explicit cancellation")
        if (uiCaptureDirectory.length > 0) {
            verify(waitForRendering(mainWindow.contentItem))
            captureMainWindow("instance-check-cancelled.png")
        }
        mainWindow.selectedInstances = [Object.assign({}, instance,
            {coreUpdateStatus: "unavailable", status: "最新"})]
        compare(named("detailInstanceStatus_0").text, "检查不可用")
        if (uiCaptureDirectory.length > 0) {
            verify(waitForRendering(mainWindow.contentItem))
            captureMainWindow("instance-check-unavailable.png")
        }
        mainWindow.selectedInstances = originalInstances
        resizeMainWindowToActual(1672, 941)
    }

    function test_homepage_detail_typography_respects_wide_split_view() {
        mainWindow.currentPageId = "workbench"
        mainWindow.detailTabIndex = 1
        softwareModel.setInstanceCountForTest(3)
        mainWindow.setSelected(0, true, false)

        resizeMainWindowToActual(1672, 941)
        tryCompare(mainWindow, "detailPanelFullPage", false)
        tryCompare(mainWindow, "detailRoomyTypography", true)
        compare(named("detailTab_1").contentItem.font.pixelSize, 14)
        compare(named("detailInstanceSource_0").font.pixelSize, 14)
        compare(named("detailInstanceVersion_0").font.pixelSize, 13)
        compare(named("detailInstancePath_0").font.pixelSize, 12)
        compare(named("detailInstanceStatus_0").font.pixelSize, 12)
        const footer = named("singleInstanceEvidenceFooter")
        verify(footer.contentItem.height >= footer.contentItem.implicitHeight,
               "wide footer text must have real drawable height")
        const panel = named("detailPanel")
        const closeButton = named("detailPanelClose")
        const closeCenter = closeButton.mapToItem(panel, closeButton.width / 2,
                                                   closeButton.height / 2).x
        verify(Math.abs(panel.width - closeCenter - 20) <= 1,
               "the wide detail close glyph should align with the approved right inset")
        verify(named("detailPanel").y + named("detailPanel").height <= named("softwareTable").y,
               "wide detail typography must remain in the side-panel region above the list")

        resizeMainWindowToActual(1280, 720)
        tryCompare(mainWindow, "detailPanelFullPage", true)
        tryCompare(mainWindow, "detailRoomyTypography", false)
        compare(named("detailTab_1").contentItem.font.pixelSize, 12)
        compare(named("detailInstanceSource_0").font.pixelSize, 12)
        compare(named("detailInstanceVersion_0").font.pixelSize, 11)
        compare(named("detailInstancePath_0").font.pixelSize, 9)
        compare(named("detailInstanceStatus_0").font.pixelSize, 9)
        verify(waitForPolish(mainWindow.contentItem))
        verify(footer.contentItem.height >= footer.contentItem.implicitHeight,
               "the compact footer must not inherit padding that clips its label")

        resizeMainWindowToActual(900, 600)
        tryCompare(mainWindow, "detailPanelFullPage", true)
        tryCompare(mainWindow, "detailRoomyTypography", false)
        compare(named("detailInstanceSource_0").font.pixelSize, 12)
        compare(named("detailInstanceVersion_0").font.pixelSize, 11)
        compare(named("detailInstancePath_0").font.pixelSize, 9)
        compare(named("detailInstanceStatus_0").font.pixelSize, 9)
        verify(named("detailContentScroll").height > 0)

        resizeMainWindowToActual(1672, 941)
    }

    function test_detail_header_badges_align_with_title_in_wide_split_view() {
        mainWindow.currentPageId = "workbench"
        mainWindow.detailTabIndex = 1
        softwareModel.setInstanceCountForTest(3)
        mainWindow.setSelected(0, true, false)
        resizeMainWindowToActual(1672, 941)
        tryCompare(mainWindow, "detailRoomyTypography", true)
        verify(waitForPolish(mainWindow.contentItem))

        const wideStack = named("detailHeaderWideStack")
        const title = named("detailHeaderWideTitle")
        const badges = named("detailHeaderWideBadges")
        const description = named("detailHeaderWideDescription")
        tryCompare(description, "lineCount", 1)
        compare(description.height, 18,
                "a short description must not reserve an empty second line")
        tryCompare(wideStack, "visible", true)
        verify(title.visible && badges.visible && description.visible)
        compare(named("detailHeaderWideInstanceCount").text, "多实例")
        const availableTitleWidth = title.parent.width - badges.implicitWidth - title.parent.spacing
        const expectedTitleWidth = Math.max(72, Math.min(title.implicitWidth, availableTitleWidth))
        verify(Math.abs(title.width - expectedTitleWidth) <= 1,
               "a short wide-screen title must not reserve blank space before its badges")
        const badgePosition = badges.mapToItem(title.parent, 0, 0)
        verify(badgePosition.x >= title.x + title.width
               && badgePosition.x - (title.x + title.width) <= title.parent.spacing + 1,
               "wide-screen category, instance, and status badges should follow the title")
        const titleCenter = title.mapToItem(mainWindow.contentItem, title.width / 2, title.height / 2)
        const badgesCenter = badges.mapToItem(mainWindow.contentItem, badges.width / 2, badges.height / 2)
        verify(Math.abs(titleCenter.y - badgesCenter.y) <= 2,
               "wide header category/status badges must share the title line")
        verify(description.mapToItem(mainWindow.contentItem, 0, 0).y
               >= title.mapToItem(mainWindow.contentItem, 0, 0).y + title.height,
               "the description must remain below the title and evidence badges")
        const headerMore = named("detailHeaderMoreButton")
        tryCompare(headerMore, "visible", true)
        mouseClick(headerMore)
        tryCompare(named("detailHeaderMoreMenu"), "visible", true)
        mouseClick(named("detailHeaderHistoryMenuItem"))
        compare(mainWindow.detailTabIndex, 4,
                "the reference-aligned header overflow opens the actual history detail tab")

        softwareModel.setInstanceCountForTest(1)
        mainWindow.setSelected(0, true, false)
        mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord, {
            displayName: "Mem Reduct Linux (Zamak)",
            category: "桌面应用入口",
            latestVersion: "未检查"
        })
        verify(waitForPolish(mainWindow.contentItem))
        verify(!title.truncated,
               "a medium-length software title should remain readable in the header")
        verify(!named("detailHeaderWideCategory").parent.visible,
               "the category capsule yields space when the title needs it")
        compare(named("detailHeaderWideStatus").text, "未检查",
                "showing a longer name must preserve its actual check state")

        resizeMainWindowToActual(900, 600)
        tryCompare(mainWindow, "detailRoomyTypography", false)
        mainWindow.detailPanelOpen = true
        tryCompare(named("detailPanel"), "visible", true)
        tryCompare(named("detailHeaderCompactStack"), "visible", true)
        verify(!wideStack.visible,
               "the compact viewport must retain its stacked header")

        resizeMainWindowToActual(1672, 941)
    }

    function test_v30_detail_instance_cards_follow_approved_version_and_scope_visuals() {
        softwareModel.setVisualReferenceForTest(true)
        mainWindow.currentPageId = "workbench"
        mainWindow.detailTabIndex = 1
        softwareModel.setInstanceCountForTest(3)
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.setSelected(0, true, false)
        verify(waitForPolish(mainWindow.contentItem))

        compare(named("detailHeaderWideCategory").text, "AI Agent",
                "the approved header badge is AI Agent for both Core category spellings")
        compare(named("detailInstanceComparisonTitle").text, "安装实例比较",
                "the approved section heading does not add a redundant instance count")
        compare(named("detailInstanceCurrentVersionLabel_0").text, "当前版本")
        compare(named("detailInstanceVersion_0").text, "1.0.28",
                "the installed version stays separate from its channel candidate")
        compare(named("detailInstanceStatus_0").text, "可更新 → 1.0.32",
                "the candidate belongs in the status pill, not the installed-version value")
        verify(named("detailInstanceUpdateSeparator_0").visible)
        verify(named("detailInstancePathHitMark_0").visible)
        verify(named("detailInstanceScopeSwitchArtwork_1").visible
               && named("detailInstanceScopeSwitchArtwork_2").visible,
               "project and system scope artwork follows the approved comparison cards")
        verify(!named("detailInstanceScopeSwitchArtwork_0").visible,
               "the user PATH-hit instance must keep its own evidence mark")
        verify(named("detailInstanceManualPackageGlyph_2").visible,
               "the manual package instance uses a package glyph rather than a letter badge")
        const matrix = named("detailComparisonFullMatrixButton")
        tryVerify(() => Math.abs(matrix.mapToItem(mainWindow.contentItem, 0, 0).x - 1454) < 0.5,
                  5000, "comparison controls must preserve the approved heading's breathing room after panel entry")
        if (uiCaptureDirectory.length > 0) {
            verify(waitForRendering(mainWindow.contentItem))
            grabImage(named("detailPanel")).save(uiCaptureDirectory
                + "/reference-detail-controls-1672x941.png")
        }
    }

    function test_detail_header_uses_check_state_without_leaking_old_or_long_candidates() {
        softwareModel.setVisualReferenceForTest(false)
        mainWindow.currentPageId = "workbench"
        mainWindow.setSelected(0, true, true)
        const original = mainWindow.selectedRecord
        const previousTab = mainWindow.detailTabIndex
        mainWindow.detailTabIndex = 0
        try {
            const evidence = [
                ["candidate", "有候选"], ["cancelled", "已取消"],
                ["unavailable", "检查不可用"], ["unknown", "未检查"],
                ["up_to_date", "渠道最新"], ["no_candidate", "未见候选"],
                ["observed_revision_matches", "修订一致"]
            ]
            for (const size of [[1672, 941], [900, 600]]) {
                mainWindow.width = size[0]
                mainWindow.height = size[1]
                tryCompare(mainWindow, "detailRoomyTypography", size[0] === 1672)
                tryCompare(mainWindow, "detailPanelFullPage", size[0] !== 1672)
                for (const pair of evidence) {
                    mainWindow.selectedRecord = Object.assign({}, original, {
                        currentVersion: "1.0.0", status: "最新",
                        coreUpdateStatus: pair[0], updateCheckReason: "unspecified",
                        latestVersion: "99.0.0-an-extremely-long-old-candidate+metadata"
                    })
                    verify(waitForPolish(mainWindow.contentItem))
                    const label = named(size[0] === 1672
                                        ? "detailHeaderWideStatus" : "detailHeaderCompactStatus")
                    compare(label.text, pair[1])
                    const overview = named("detailOverviewCandidateEvidence")
                    compare(overview.text, pair[0] === "candidate"
                            ? "候选 → 99.0.0-an-extremely-long-old-candidate+metadata"
                            : pair[1])
                    verify(overview.width <= overview.parent.width)
                    compare(overview.Accessible.name, overview.text)
                    verify(label.visible, "header must be visible at " + size[0]
                           + " state " + pair[0] + " panelOpen=" + mainWindow.detailPanelOpen
                           + " fullPage=" + mainWindow.detailPanelFullPage
                           + " roomy=" + mainWindow.detailRoomyTypography)
                    verify(label.width <= label.parent.width,
                           "the status label must stay inside its pill at both breakpoints")
                    verify(label.parent.mapToItem(named("detailPanel"), 0, 0).x
                               + label.parent.width <= named("detailPanel").width,
                           "status must not overrun the actual panel")
                    if (uiCaptureDirectory.length > 0) {
                        verify(waitForRendering(mainWindow.contentItem))
                        grabImage(mainWindow.contentItem).save(uiCaptureDirectory
                            + "/header-" + pair[0] + "-" + size[0] + "x" + size[1] + ".png")
                    }
                }
            }
        } finally {
            mainWindow.selectedRecord = original
            mainWindow.detailTabIndex = previousTab
            mainWindow.width = 1672
            mainWindow.height = 941
        }
    }

    function test_single_instance_detail_shows_snapshot_scope_and_install_evidence() {
        mainWindow.width = 1672
        mainWindow.height = 941
        mainWindow.currentPageId = "workbench"
        mainWindow.detailTabIndex = 1
        softwareModel.setInstanceCountForTest(1)
        mainWindow.setSelected(0, true, false)
        compare(mainWindow.selectedInstances.length, 1,
                "the compact panel fixture must contain exactly one installed instance")
        const selectedInstance = Object.assign({}, mainWindow.selectedInstances[0], {
            instanceId: "fixture-xdg-desktop-memreduct",
            identityManager: "xdg-desktop",
            source: "XDG Desktop",
            scope: "系统级入口",
            currentVersion: "未登记",
            coreUpdateStatus: "unknown", latestVersion: "未检查", status: "未检查",
            detailLine: "memreduct-zamak.desktop · /usr/share/applications/memreduct-zamak.desktop"
        })
        mainWindow.selectedInstances = [selectedInstance]
        mainWindow.selectedInstanceIndex = 0
        mainWindow.selectedRecord = Object.assign({}, mainWindow.selectedRecord, {
            softwareId: "fixture-software-memreduct",
            displayName: "Mem Reduct Linux (Zamak)",
            category: "桌面应用入口",
            identityManager: "xdg-desktop",
            latestVersion: "未检查", coreUpdateStatus: "unknown", status: "未检查"
        })
        verify(waitForPolish(mainWindow.contentItem))
        verify(waitForRendering(mainWindow.contentItem))

        const row = named("instanceRow_0")
        const emptyCard = named("singleInstanceEmptyCard")
        const snapshotScopeCard = named("singleInstanceSnapshotScopeCard")
        const infoCard = named("selectedInstanceInfoCard")
        const detailPanel = named("detailPanel")
        const evidenceFooter = named("singleInstanceEvidenceFooter")
        tryCompare(emptyCard, "visible", false)
        tryCompare(snapshotScopeCard, "visible", true)
        tryCompare(infoCard, "visible", true)
        tryCompare(detailPanel, "height", 544)
        const rowY = row.mapToItem(mainWindow.contentItem, 0, 0).y
        const scopeY = snapshotScopeCard.mapToItem(mainWindow.contentItem, 0, 0).y
        const infoY = infoCard.mapToItem(mainWindow.contentItem, 0, 0).y
        const infoBottom = infoCard.mapToItem(detailPanel, 0, infoCard.height).y
        const footerBottom = evidenceFooter.mapToItem(detailPanel, 0, evidenceFooter.height).y
        verify(scopeY - rowY - row.height <= 16,
               "single-instance scope note should follow the evidence row")
        verify(infoY >= scopeY + snapshotScopeCard.height,
               "the single-instance evidence card must follow its scan-scope note")
        verify(infoBottom <= footerBottom - 8,
               "the local installation evidence must remain above the panel footer")
        verify(footerBottom <= detailPanel.height - 12,
               "the reference-height single-instance panel must retain its evidence footer without clipping")
        const updateStatus=named("selectedInstanceUpdateStatus")
        const statusBottom=updateStatus.mapToItem(infoCard,0,updateStatus.height).y
        console.info("DETAIL_CARD_BOUNDARY",JSON.stringify({cardHeight:infoCard.height,statusHeight:updateStatus.height,statusBottom:statusBottom,remaining:infoCard.height-statusBottom}))
        verify(statusBottom <= infoCard.height-8,
               "the actual status text must retain bottom padding inside its evidence card")
        if(uiCaptureDirectory.length) captureMainWindow("single-instance-info-card.png")

        compare(snapshotScopeCard.height, 48)
        compare(named("selectedInstanceInfoTitle").text, "本机安装信息")
        compare(named("selectedInstanceSourceEvidence").fullEvidenceText,
                "XDG Desktop · 系统级入口 · 未登记",
                "the information card must use the same selected stable instance evidence")
        compare(named("selectedInstancePathEvidence").fullEvidenceText,
                selectedInstance.detailLine,
                "the information card must retain the full local launcher path")
        verify(named("selectedInstanceUpdateStatus").text.indexOf("未检查") >= 0,
               "the information card must retain the actual unchecked state")
        compare(named("detailInstanceSource_0").text, "XDG Desktop",
                "the instance row must retain the source after removing the duplicate card")
        compare(named("detailInstanceVersion_0").text, "未登记",
                "the instance row must retain the version evidence")
        compare(named("detailInstanceSourceContext_0").text, "系统级入口",
                "the instance row must retain the installation scope")
        compare(named("detailInstancePath_0").fullDetailText,
                selectedInstance.detailLine,
                "the instance row must retain the path from the same stable identity")
        verify(named("singleInstanceSnapshotScopeTitle").text.indexOf("本次扫描") >= 0)
        verify(named("singleInstanceSnapshotScopeEvidence").text.indexOf("不可用来源") >= 0,
               "the no-other-instance statement must remain scoped to this possibly partial scan")
        compare(named("updateCheckSummary").text,
                mainWindow.updateCheckSummaryForInstances(mainWindow.selectedInstances),
                "the check summary must preserve this instance's real state without repeating install facts")
        compare(named("detailInstanceComparisonTitle").Accessible.description,
                mainWindow.updateCheckSummaryForInstances(mainWindow.selectedInstances))
        verify(waitForPolish(mainWindow.contentItem))
        const info = named("selectedInstanceInfoCard")
        const viewport = named("detailContentScroll")
        verify(info.mapToItem(viewport, 0, info.height).y <= viewport.height,
               "single-instance evidence must fit without a clipped status line at wide size")
    }

    function test_instance_scope_uses_core_identity_without_losing_full_evidence() {
        const calls=softwareModel.manualCheckRequestCount
        const executions=softwareModel.updateExecutionCallCount
        softwareModel.setInstanceCountForTest(1)
        mainWindow.setSelected(0,true,true)
        const instance=mainWindow.selectedInstances[0]
        for(const size of [[1672,941],[1280,720],[900,600]]) {
            resizeMainWindowToActual(size[0],size[1])
            mainWindow.detailPanelOpen=true
            mainWindow.detailTabIndex=1
            for(const entry of [
                {identityScope:"user",scope:"用户级全局安装",expected:"用户级"},
                {identityScope:"system",scope:"系统级入口",expected:"系统级入口"},
                {identityScope:"",scope:"自定义范围（未提供规范身份）",expected:"自定义范围（未提供规范身份）"}
            ]) {
                mainWindow.selectedInstances=[Object.assign({},instance,entry)]
                verify(waitForPolish(mainWindow))
                const label=named("detailInstanceSourceContext_0")
                tryCompare(label,"text",entry.expected)
                compare(label.Accessible.description,entry.scope)
                compare(label.fullScopeText,entry.scope)
                if(entry.identityScope==="user" || !entry.identityScope.length) {
                    mouseMove(label,label.width/2,label.height/2)
                    tryCompare(label.evidenceTooltip,"visible",true,2000)
                    tryCompare(label.evidenceTooltip,"opacity",1)
                    compare(label.evidenceTooltip.text,entry.scope)
                    compare(label.evidenceTooltip.contentItem.textFormat,Text.PlainText)
                    mouseMove(named("detailPanel"),2,2)
                    tryCompare(label.evidenceTooltip,"visible",false)
                }
            }
        }
        compare(softwareModel.manualCheckRequestCount,calls)
        compare(softwareModel.updateExecutionCallCount,executions)
    }

    function test_wide_short_sidebar_keeps_settings_above_footer() {
        const calls=softwareModel.manualCheckRequestCount
        const executions=softwareModel.updateExecutionCallCount
        mainWindow.reducedMotion=true
        for(const size of [[1672,720],[1672,680],[1440,700],[1320,640],[1672,600]]) {
            mainWindow.width=size[0]; mainWindow.height=size[1]
            tryCompare(mainWindow.contentItem,"width",size[0]); tryCompare(mainWindow.contentItem,"height",size[1])
            verify(waitForPolish(mainWindow))
            const settings=named("navItem_settings"); const card=named("systemHealthCard")
            const bottom=settings.mapToItem(named("sidebar"),0,settings.height).y
            console.info("WIDE_SHORT_SIDEBAR",JSON.stringify({size:size,navBottom:bottom,footerY:card.y,footerHeight:card.height}))
            verify(bottom+8<=card.y,"the scan footer must not cover the settings navigation")
            if(uiCaptureDirectory.length) {
                waitForWorkbenchArtwork()
                captureMainWindow("sidebar-wide-short-"+size[0]+"x"+size[1]+".png")
            }
            tryVerify(() => !mainWindow.orbitReflowPending)
            verify(waitForPolish(mainWindow))
            const orbitViewport=named("workbenchOrbitViewport")
            if(orbitViewport.height >= 3*32+8) {
                for(let index=0;index<7;++index) {
                    const node=named("orbitNode_"+index)
                    console.info("WIDE_SHORT_NODE",JSON.stringify({size:size,index:index,y:node.layoutY,height:node.height,viewportHeight:orbitViewport.height}))
                    verify(node.layoutY+node.height <= orbitViewport.height+0.5,
                           "default compact nodes must fit when the available stage can hold three readable rows")
                }
            }
            mouseClick(settings)
            tryCompare(mainWindow,"currentPageId","settings")
            mouseClick(named("navItem_workbench"))
            tryCompare(mainWindow,"currentPageId","workbench")
        }
        compare(softwareModel.manualCheckRequestCount,calls)
        compare(softwareModel.updateExecutionCallCount,executions)
    }

    function test_navigation_routes_pages_at_wide_and_compact_widths() {
        const pages = [
            ["software-list", "软件清单"],
            ["agents", "AI Agent / CLI"],
            ["updates", "更新任务"],
            ["sources", "来源与适配器"],
            ["insights", "系统洞察"],
            ["recovery", "故障恢复"],
            ["settings", "设置与偏好"],
            ["workbench", "工作台"]
        ]

        compare(mainWindow.width, 1672)
        compare(mainWindow.navWidth, 262)
        for (let i = 0; i < pages.length; ++i) {
            const id = pages[i][0]
            mouseClick(named("navItem_" + id))
            compare(mainWindow.currentPageId, id)
            compare(mainWindow.currentPageTitle, pages[i][1])
            compare(named("navItem_" + id).selectedPage, true)
            compare(named("navGlyph_" + id).stroke.toString(), "#ffffff",
                    "selected native marks must follow the white navigation foreground")
            verify(named("navGlow_" + id).visible
                   && named("navHighlight_" + id).visible,
                   "the selected navigation route must show its glow and inner highlight")
            compare(named("routedPage").visible, id !== "workbench")
            if (uiCaptureDirectory.length > 0 && (id === "sources" || id === "workbench")) {
                verify(waitForRendering(mainWindow.contentItem))
                grabImage(mainWindow.contentItem).save(uiCaptureDirectory + "/nav-selected-" + id + ".png")
            }
        }

        mainWindow.width = 1280
        tryCompare(mainWindow, "width", 1280)
        tryCompare(mainWindow, "compactNav", true)
        tryCompare(mainWindow, "condensedSidebar", true)
        tryCompare(mainWindow, "navWidth", 212)
        verify(named("brandName").visible && named("brandProduct").visible,
               "the condensed sidebar must keep its labeled brand at 1280")
        verify(named("sidebarHealthTitle").visible,
               "the condensed sidebar must keep its health evidence at 1280")
        mouseClick(named("navItem_software-list"))
        compare(mainWindow.currentPageId, "software-list")
        verify(named("navGlow_software-list").visible
               && named("navHighlight_software-list").visible,
               "the compact selected route must retain its selected glow")
        verify(named("routedPage").visible)

        mainWindow.width = 900
        mainWindow.height = 600
        tryCompare(mainWindow, "width", 900)
        tryCompare(mainWindow, "height", 600)
        for (const [id, title] of pages) {
            mouseClick(named("navItem_" + id))
            tryCompare(mainWindow, "currentPageId", id)
            compare(mainWindow.currentPageTitle, title)
            if (id !== "workbench") {
                const compactPage = named("routedPage")
                tryCompare(compactPage, "routeOpacity", 1)
                tryVerify(() => compactPage.x + compactPage.width === 900,
                          1500, "route must reflow to the current window after resize")
            }
        }

        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "width", 1672)
        tryCompare(mainWindow, "height", 941)
        tryCompare(mainWindow, "compactNav", false)
        tryCompare(mainWindow, "navWidth", 262)
    }

    function test_software_list_row_opens_selected_instance_details() {
        const expectedRecord = softwareModel.recordAt(1)
        mouseClick(named("navItem_software-list"))
        compare(mainWindow.currentPageId, "software-list")

        const list = named("inventoryPageList")
        tryVerify(function() { return list.itemAtIndex(1) !== null })
        // The first 41 px belong to the independent batch selection control.
        const row = list.itemAtIndex(1)
        mouseClick(row, 78, row.height / 2)

        tryCompare(mainWindow, "currentPageId", "workbench")
        tryCompare(mainWindow, "detailPanelOpen", true)
        compare(mainWindow.selectedIndex, 1)
        compare(mainWindow.selectedRecord.instanceId, expectedRecord.instanceId)
        compare(mainWindow.selectedRecord.displayName, expectedRecord.displayName)
        verify(named("detailPanel").visible && named("detailPanel").enabled,
               "the selected software detail panel must be visible after opening a list row")
        verify(!named("routedPage").visible,
               "the routed list must no longer cover the selected detail panel")
    }

    function test_inventory_selection_and_columns_follow_the_visible_instance() {
        resizeMainWindowToActual(900, 600)
        mainWindow.reducedMotion = true
        const queries = softwareModel.manualCheckRequestCount
        const executions = softwareModel.updateExecutionCallCount
        mouseClick(named("navItem_software-list"))
        const view = named("inventoryPageList")
        tryVerify(() => view.itemAtIndex(1) !== null)
        const selector = named("inventorySelect_1")
        verify(waitForRendering(selector))
        const expected = softwareModel.recordAt(1).instanceId
        mouseClick(selector)
        tryVerify(() => softwareModel.batchUpdateSelection.indexOf(expected) >= 0)
        compare(mainWindow.currentPageId, "software-list")
        mouseClick(named("inventoryColumnsButton"))
        const menu = named("inventoryColumns")
        tryCompare(menu, "opened", true)
        const initial = mainWindow.showLatestVersionColumn
        mouseClick(menu.itemAt(0))
        tryCompare(mainWindow, "showLatestVersionColumn", !initial)
        tryCompare(menu, "visible", false)
        mouseClick(named("inventorySelectionReview"))
        tryCompare(mainWindow, "currentPageId", "updates")
        compare(softwareModel.batchUpdateSelection.length, 1)
        compare(softwareModel.batchUpdateSelection[0], expected)
        compare(softwareModel.manualCheckRequestCount, queries)
        compare(softwareModel.updateExecutionCallCount, executions)
    }

    function test_inventory_filters_and_summary_follow_the_formal_model() {
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
        tryVerify(function() { return named("inventoryChipFilters").visible })
        tryVerify(function() { return named("inventoryChip_0").text.indexOf(String(softwareModel.inventoryFilterCounts[0])) >= 0 },
                  1200, "category chip must show the real model count for all software")
        tryVerify(function() { return named("inventoryListSurface").visible })
        verify(waitForPolish(mainWindow.contentItem))
        tryVerify(function() { return named("inventoryManagerFilters").height >= 32 },
                  1200, "manager filter strip must finish layout before accepting input")

        const npmFilterClick = pointerInputDriver.clickItemCenter(named("inventoryFilter_3"))
        verify(npmFilterClick.eventSent,
               "inventory manager filter must receive a real click: " + JSON.stringify(npmFilterClick))
        tryCompare(softwareModel, "filterMode", 3)
        tryVerify(function() { return named("inventoryChip_0").text.indexOf(String(softwareModel.inventoryFilterCounts[0])) >= 0 })
        mouseClick(named("inventoryFilter_0"))
        tryCompare(softwareModel, "filterMode", 0)

        const agentChipClick = pointerInputDriver.clickItemCenter(named("inventoryChip_15"))
        verify(agentChipClick.eventSent,
               "category chip must receive a real click: " + JSON.stringify(agentChipClick))
        tryCompare(softwareModel, "filterMode", 15)
        tryCompare(softwareModel, "visibleCount", softwareModel.inventoryFilterCounts[15])
        mouseClick(named("inventoryChip_0"))
        tryCompare(softwareModel, "filterMode", 0)

        const originalOrder = softwareModel.sortDescending
        mouseClick(named("inventorySortButton"))
        tryCompare(softwareModel, "sortDescending", !originalOrder)
        mouseClick(named("inventorySortButton"))
        tryCompare(softwareModel, "sortDescending", originalOrder)

        const beforeManualChecks = softwareModel.manualCheckRequestCount
        const checkUpdatesClick = pointerInputDriver.clickItemCenter(named("inventoryCheckUpdatesButton"))
        verify(checkUpdatesClick.eventSent,
               "check-updates button must receive a real click: " + JSON.stringify(checkUpdatesClick))
        tryCompare(softwareModel, "manualCheckRequestCount", beforeManualChecks + 1)
    }

    function test_inventory_sort_keeps_detail_bound_to_selected_instance() {
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
        const originalOrder = softwareModel.sortDescending
        const selectedIdentity = softwareModel.recordAt(0).instanceId
        verify(selectedIdentity.length > 0)
        mainWindow.setSelected(0, true, true)

        const sort = named("inventorySortButton")
        const detail = named("detailPanel")
        const surface = named("inventoryListSurface")
        verify(waitForPolish(mainWindow.contentItem))
        tryVerify(function() {
            return surface.width > 0 && surface.height > 0
                && sort.mapToItem(mainWindow.contentItem, sort.width, 0).x <= detail.x
        }, 1500, "sorting must remain reachable beside the open details panel")
        const sortClick = pointerInputDriver.clickItemCenter(sort)
        verify(sortClick.eventSent, "sort click did not reach the window: " + JSON.stringify(sortClick))
        tryCompare(softwareModel, "sortDescending", !originalOrder)
        compare(mainWindow.selectedRecord.instanceId, selectedIdentity,
                "sorting must preserve the open detail instance identity")

        let selectedRow = -1
        for (let row = 0; row < softwareModel.visibleCount; ++row) {
            if (softwareModel.recordAt(row).instanceId === selectedIdentity) {
                selectedRow = row
                break
            }
        }
        compare(selectedRow, mainWindow.tableSelectionIndex,
                "the highlighted table row must follow the selected instance after sorting")

        verify(pointerInputDriver.clickItemCenter(sort).eventSent)
        tryCompare(softwareModel, "sortDescending", originalOrder)
        mainWindow.detailPanelOpen = false
        mainWindow.detailPanelExplicitlyOpened = false
        mainWindow.detailPanelUserDismissed = false
        mainWindow.tableSelectionIndex = -1
    }

    function test_inventory_responsive_layout_and_rendered_sizes() {
        const originalWidth = mainWindow.width
        const originalHeight = mainWindow.height
        const sizes = [
            { width: 1672, height: 941, suffix: "1672x941" },
            { width: 1280, height: 720, suffix: "1280x720" },
            { width: 1024, height: 600, suffix: "1024x600" },
            { width: 900, height: 600, suffix: "900x600" }
        ]
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
        tryVerify(function() { return named("inventoryListSurface").visible })
        for (let i = 0; i < sizes.length; ++i) {
            mainWindow.width = sizes[i].width
            mainWindow.height = sizes[i].height
            verify(waitForPolish(mainWindow.contentItem))
            verify(waitForRendering(mainWindow.contentItem))
            const surface = named("inventoryListSurface")
            const position = surface.mapToItem(mainWindow.contentItem, 0, 0)
            verify(surface.width > 0 && surface.height > 0,
                   "inventory list must remain usable at " + sizes[i].suffix)
            verify(position.x >= 0 && position.y >= 0
                   && position.x + surface.width <= mainWindow.width
                   && position.y + surface.height <= mainWindow.height,
                   "inventory list must stay inside the window at " + sizes[i].suffix)
            if (uiCaptureDirectory.length) {
                verify(waitForRendering(mainWindow.contentItem))
                grabImage(mainWindow.contentItem).save(
                    uiCaptureDirectory + "/software-list-" + sizes[i].suffix + ".png")
            }
        }
        mainWindow.width = originalWidth
        mainWindow.height = originalHeight
    }

    function test_inventory_column_settings_label_compacts_accessibly() {
        mouseClick(named("navItem_software-list"))
        tryCompare(mainWindow, "currentPageId", "software-list")
        const button = named("softwareColumnSettingsButton")
        tryVerify(function() { return button.visible })

        mainWindow.width = 1672
        mainWindow.height = 941
        tryCompare(mainWindow, "shortViewport", false)
        tryCompare(button, "text", "列设置")
        compare(button.text, "列设置")
        compare(button.Accessible.name, "列设置")

        mainWindow.width = 900
        mainWindow.height = 600
        tryCompare(mainWindow, "height", 600)
        tryCompare(mainWindow, "shortViewport", true)
        tryCompare(button, "text", "列")
        compare(button.text, "列")
        compare(button.Accessible.name, "列设置")
        compare(button.width, 40)

        mainWindow.width = 1672
        mainWindow.height = 941
    }

    function test_navigation_activates_with_keyboard() {
        const agents = named("navItem_agents")
        verify(agents.activeFocusOnTab)
        agents.forceActiveFocus()
        verify(agents.activeFocus)
        keyClick(Qt.Key_Space)
        compare(mainWindow.currentPageId, "agents")
        compare(mainWindow.currentPageTitle, "AI Agent / CLI")

        const settings = named("navItem_settings")
        settings.forceActiveFocus()
        verify(settings.activeFocus)
        keyClick(Qt.Key_Return)
        compare(mainWindow.currentPageId, "settings")
        compare(mainWindow.currentPageTitle, "设置与偏好")
    }

    function test_update_check_policy_settings_are_connected_to_software_model() {
        mouseClick(named("navItem_settings"))
        compare(mainWindow.currentPageId, "settings")
        verify(named("updateCheckPolicySettingsPage").visible)
        verify(named("checkPolicyStorageStatus").text.indexOf("隔离 UI 交互夹具") >= 0)
        verify(named("checkPolicyPauseSwitch").enabled)
        verify(named("checkPolicyManualCheckButton").enabled)
        compare(softwareModel.updateCheckPolicySettings.backgroundChecksEnabled, false)
        compare(softwareModel.updateCheckPolicySettings.automaticUpdatesEnabled, false)

        const pauseSwitch = named("checkPolicyPauseSwitch")
        compare(pauseSwitch.checked, false)
        verify(waitForPolish(mainWindow))
        const pauseSwitchGeometry = pointerInputDriver.geometryFor(pauseSwitch)
        verify(pauseSwitchGeometry.targetOwnsHit,
               "pause switch center must hit its control: " + JSON.stringify(pauseSwitchGeometry))
        verify(pointerInputDriver.clickItemCenter(pauseSwitch).eventSent,
               "pause switch pointer event must be delivered to its window")
        tryCompare(pauseSwitch, "checked", true)
        tryVerify(function() { return softwareModel.updateCheckPolicySettings.paused })
        verify(pointerInputDriver.clickItemCenter(pauseSwitch).eventSent,
               "pause switch resume pointer event must be delivered to its window")
        tryCompare(pauseSwitch, "checked", false)
        tryVerify(function() { return !softwareModel.updateCheckPolicySettings.paused })

        const globalHours = named("checkPolicyGlobalHours")
        globalHours.text = "4"
        revealAndClick(named("checkPolicySaveGlobal"))
        tryVerify(function() { return softwareModel.updateCheckPolicySettings.globalHasOverride })
        compare(softwareModel.updateCheckPolicySettings.globalIntervalSeconds, "14400")
        revealAndClick(named("checkPolicyInheritGlobal"))
        tryVerify(function() { return !softwareModel.updateCheckPolicySettings.globalHasOverride })

        const categoryHours = named("checkPolicyCategoryHours_system")
        categoryHours.text = "36"
        const saveCategory = named("checkPolicySaveCategory_system")
        let viewport = saveCategory.parent
        while (viewport && viewport.contentY === undefined)
            viewport = viewport.parent
        verify(viewport !== null, "category editor must belong to a scrollable settings viewport")
        viewport.contentY = Math.max(0, Math.min(viewport.contentHeight - viewport.height,
            saveCategory.mapToItem(viewport.contentItem, 0, 0).y - 20))
        verify(waitForPolish(viewport))
        mouseClick(saveCategory)
        let systemRule = softwareModel.updateCheckPolicyCategories[0]
        compare(systemRule.id, "system")
        compare(systemRule.effectiveIntervalSeconds, "129600")
        compare(systemRule.inheritedFrom, "category")
        verify(named("checkPolicyInheritCategory_system").visible)
        const inheritSystemCategory = named("checkPolicyInheritCategory_system")
        revealAndClick(inheritSystemCategory)
        tryVerify(function() {
            return softwareModel.updateCheckPolicyCategories[0].inheritedFrom === "factory"
        })
        systemRule = softwareModel.updateCheckPolicyCategories[0]
        compare(systemRule.effectiveIntervalSeconds, "86400")
        compare(systemRule.inheritedFrom, "factory")
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.pacmanPreflightCallCount, 0)
    }

    function test_unified_task_queue_pause_cancel_and_retry_budget() {
        mainWindow.reducedMotion = true
        mouseClick(named("navItem_updates"))
        tryCompare(mainWindow, "currentPageId", "updates")
        tryCompare(named("unifiedTaskQueueCard"), "visible", true)
        softwareModel.setUnifiedTaskQueueForTest(false, true)
        tryVerify(() => named("unifiedTaskQueueState").text.indexOf("正常派发") === 0)
        verify(named("unifiedTaskQueueState").text.indexOf("排队 1") >= 0)
        verify(named("unifiedTaskQueueState").text.indexOf("执行中 1") >= 0)
        verify(named("unifiedTaskQueueRetryBudget").text.indexOf("只读查询额外 3 次") >= 0
               && named("unifiedTaskQueueRetryBudget").text.indexOf("安装写入自动重试 0 次") >= 0,
               "the R2-N1 retry budget must be visible with install auto-retry 0")
        verify(named("unifiedTaskQueueNotice").text.indexOf("不会被强杀或回滚") >= 0,
               "the queue notice must explain that running tasks are not killed")
        const taskScroll = named("taskScroll")
        verify(taskScroll !== null)
        taskScroll.contentItem.contentY = 0
        wait(50)
        const pauseButton = named("unifiedTaskQueuePauseButton")
        verify(pauseButton !== null)
        tryCompare(pauseButton, "text", "暂停派发")
        mouseClick(pauseButton)
        compare(softwareModel.unifiedTaskQueuePauseCallCount, 1)
        tryVerify(() => named("unifiedTaskQueueState").text.indexOf("已暂停派发") === 0)
        tryCompare(pauseButton, "text", "恢复派发")
        tryCompare(named("unifiedTaskQueueStatus"), "text", softwareModel.unifiedTaskQueueStatus)
        verify(softwareModel.unifiedTaskQueueStatus.indexOf("正在执行的任务继续") >= 0)
        mouseClick(pauseButton)
        compare(softwareModel.unifiedTaskQueuePauseCallCount, 2)
        tryVerify(() => named("unifiedTaskQueueState").text.indexOf("正常派发") === 0)
        const cancelQueued = named("unifiedTaskCancel_0")
        const cancelRunning = named("unifiedTaskCancel_1")
        verify(cancelQueued !== null && cancelRunning !== null)
        compare(cancelQueued.enabled, true,
                "a queued task must be cancellable before dispatch")
        compare(cancelRunning.enabled, false,
                "a running install write must not expose a fake cancel action")
        verify(named("unifiedTaskQueueRow_1").text.indexOf("不能安全取消") >= 0,
               "the blocked cancel reason must stay visible")
        mouseClick(cancelRunning)
        compare(softwareModel.unifiedTaskQueueCancelCallCount, 0,
                "a disabled cancel action must not be dispatched")
        taskScroll.contentItem.contentY = 0
        wait(50)
        mouseClick(cancelQueued)
        compare(softwareModel.unifiedTaskQueueCancelCallCount, 1)
        verify(softwareModel.unifiedTaskQueueStatus.indexOf("已取消排队任务") >= 0)
        tryCompare(named("unifiedTaskQueueStatus"), "text", softwareModel.unifiedTaskQueueStatus)
        tryVerify(() => named("unifiedTaskQueueRow_0").text.indexOf("已取消") >= 0)
    }

    function test_updates_page_previews_pacman_candidates_as_one_system_transaction() {
        mouseClick(named("navItem_updates"))
        compare(mainWindow.currentPageId, "updates")
        verify(named("updateTasksPage").visible)
        verify(named("pacmanPlanStatus").text.indexOf("尚无") >= 0
               || named("pacmanPlanStatus").text.indexOf("未知") >= 0,
               "an unchecked inventory must not be described as having no updates")

        softwareModel.setPacmanUpdatePlanForTest()
        tryVerify(function() {
            return named("pacmanPlanStatus").text.indexOf("2 个 pacman 候选") >= 0
        })
        verify(named("pacmanPlanStatus").text.indexOf("有效检查 3/5 个实例") >= 0,
               "the summary must distinguish candidates from the number of completed checks")
        const candidateList = named("pacmanPlanCandidates")
        compare(candidateList.count, 2)
        tryVerify(function() { return candidateList.itemAtIndex(0) !== null })
        const firstCandidate = candidateList.itemAtIndex(0)
        compare(findVisualItem(firstCandidate, "pacmanPlanPackage").text, "bash")
        compare(findVisualItem(firstCandidate, "pacmanPlanVersion").text, "5.2.21-1  →  5.3-2")
        compare(findVisualItem(firstCandidate, "pacmanPlanSource").text, "omarchy · stable")
        compare(named("pacmanPlanRunId").text, "检查运行：pacman-plan-fixture-run")
        verify(named("pacmanPlanStatus").text.indexOf("检查不完整") >= 0,
               "partial unavailable checks must remain visible next to candidates")
        verify(named("pacmanPlanStatus").text.indexOf("结果不完整 1") >= 0
               && named("pacmanPlanStatus").text.indexOf("pacman 来源诊断 2") >= 0,
               "inconsistent result payloads and pacman-specific errors must be visible")
        verify(named("pacmanPlanTransactionBoundary").text.indexOf("完整系统升级") >= 0
               && named("pacmanPlanTransactionBoundary").text.indexOf("不能作为独立") >= 0,
               "pacman candidate rows must remain inside a full-system transaction")
        verify(named("pacmanPreflightButton").enabled,
               "a completed run should allow a local read-only preflight")
        verify(named("pacmanPreflightStatus").text.indexOf("尚未运行") >= 0,
               "preflight must begin explicitly and must not run during page display")
        verify(!named("pacmanConfirmButton").enabled,
               "an incomplete plan must not expose transaction confirmation")
        mouseClick(named("pacmanPreflightButton"))
        compare(softwareModel.pacmanPreflightCallCount, 1)
        compare(softwareModel.pacmanPreflight.runId, "pacman-plan-fixture-run")
        compare(softwareModel.pacmanPreflight.executionAvailable, false)
        verify(named("pacmanPreflightStatus").text.indexOf("阻断 2 项") >= 0
               && named("pacmanPreflightStatus").text.indexOf("待核实 6 项") >= 0,
               "preflight must expose blocked and unknown checks without implying readiness")
        verify(!named("pacmanConfirmButton").enabled
               && softwareModel.pacmanConfirmationCallCount === 0
               && softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted === false,
               "blocked and unknown checks must prevent confirmation and authorization")
        verify(named("pacmanPreflightDetails").text.indexOf("来源与网络时效") >= 0
               && named("pacmanPreflightDetails").text.indexOf("历史安装来源") >= 0
               && named("pacmanPreflightDetails").text.indexOf("发行版版本与通道") >= 0
               && named("pacmanPreflightDetails").text.indexOf("pacman 进程快照") >= 0
               && named("pacmanPreflightDetails").text.indexOf("Omarchy 运行锁") >= 0
               && named("pacmanPreflightDetails").text.indexOf("恢复快照") >= 0
               && named("pacmanPreflightDetails").text.indexOf("人工介入阶段") >= 0
               && named("pacmanPreflightDetails").text.indexOf("更新执行器") >= 0,
               "the report must distinguish historical provenance, source checks, recovery evidence, and manual stages")
        verify(!softwareModel.runPacmanPreflight("stale-run-id")
               && softwareModel.pacmanPreflightCallCount === 1,
               "a preflight request for another run must be rejected")
        verify(findVisualItem(mainWindow.contentItem, "pacmanPlanExecuteButton") === null,
               "a read-only preview must not expose an execution action")
    }

    function clickTransactionReview() {
        const review = named("pacmanConfirmButton")
        // A newly exposed ScrollView must finish the responsive column layout
        // before mapping a button to window coordinates.
        tryVerify(() => review.visible && review.enabled && review.width > 0)
        verify(waitForPolish(review))
        tryVerify(() => pointerInputDriver.geometryFor(review).targetOwnsHit, 3000,
                  "transaction review must be hit-testable after navigation")
        const point = review.mapToItem(mainWindow.contentItem, review.width / 2, review.height / 2)
        verify(point.x >= 0 && point.x < mainWindow.width && point.y >= 0 && point.y < mainWindow.height)
        mouseClick(review)
    }

    function test_pacman_confirmation_uses_current_plan_and_core_model() {
        softwareModel.setPacmanReadyConfirmationForTest()
        mouseClick(named("navItem_updates"))
        tryVerify(function() { return named("pacmanConfirmButton").enabled })
        clickTransactionReview()

        const dialog = named("pacmanSystemConfirmationDialog")
        tryVerify(function() { return dialog.visible })
        compare(dialog.capturedRunId, "pacman-plan-fixture-run")
        compare(dialog.capturedPlanFingerprint, "pacman-plan-ready-fingerprint")
        compare(dialog.capturedPreflightId, "pacman-preflight-ready-id")
        compare(dialog.displayedCandidateCount, 2)
        verify(findVisualItem(dialog.contentItem, "pacmanConfirmationCandidate_bash") !== null,
               "the confirmation must list the real current candidate identity")
        verify(findVisualItem(dialog.contentItem, "pacmanConfirmationCandidate_python") !== null,
               "the confirmation must retain every candidate in this system transaction")
        verify(named("pacmanConfirmationRiskNotice").text.indexOf("未知风险") >= 0
               && named("pacmanConfirmationRestartNotice").text.indexOf("不会由确认操作自动重启") >= 0
               && named("pacmanConfirmationBackupNotice").text.indexOf("备份建议") >= 0
               && named("pacmanConfirmationBackupNotice").text.indexOf("不代表恢复流程已验证") >= 0,
               "system confirmation must show risk, restart uncertainty, and the PRD backup/recovery notice")
        compare(named("pacmanConfirmationStaleWarning").visible, false)

        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanConfirmationCallCount, 1)
        compare(softwareModel.pacmanUpdateConfirmation.state, "confirmed")
        compare(softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted, true)
        let lastExecutionDiagnostic = ""
        tryVerify(function() {
            const execution = softwareModel.pacmanUpdateExecution
            const diagnostic = [execution.state, execution.detail,
                execution.permissionState, execution.brokerPreflightStatus].join(" | ")
            if (diagnostic !== lastExecutionDiagnostic) {
                console.log("[PACMAN_TEST_DIAGNOSTIC] confirmation " + diagnostic)
                lastExecutionDiagnostic = diagnostic
            }
            return execution.state === "blocked"
        })
        const execution = softwareModel.pacmanUpdateExecution
        const blocked = execution.state === "blocked"
        if (!blocked) {
            console.log("[PACMAN_TEST_DIAGNOSTIC] confirmation state="
                + execution.state + " detail=" + execution.detail + " permission="
                + execution.permissionState)
        }
        verify(blocked, "the confirmed request must reach a terminal blocked state")
        compare(execution.state, "blocked")
        verify(execution.detail.indexOf("操作系统任务授权服务") >= 0)
        compare(execution.permissionState, "unavailable")
        compare(softwareModel.updateExecutionCallCount, 0)
        verify(named("pacmanExecutionStatus").text.indexOf("执行未启动") >= 0,
               "production flow must show that no controlled executor is configured")
    }

    function test_pacman_confirm_runs_bound_fake_executor_and_projects_output() {
        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanFakeExecutorForTest(true)
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        const dialog = named("pacmanSystemConfirmationDialog")
        const bashCandidate = findVisualItem(dialog.contentItem,
                                             "pacmanConfirmationCandidate_bash")
        verify(bashCandidate !== null
               && bashCandidate.text.indexOf("5.2.21-1 → 5.3-2") >= 0
               && bashCandidate.text.indexOf("omarchy / stable") >= 0,
               "the confirmed transaction must keep the candidate version and source evidence")
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        compare(softwareModel.pacmanConfirmationCallCount, 1)
        compare(softwareModel.fakeExecutionCallCount, 1)
        compare(softwareModel.updateExecutionCallCount, 0,
                "the isolated fake runner must not count as real update execution")
        compare(softwareModel.pacmanUpdateConfirmation.state, "confirmed")
        compare(softwareModel.pacmanUpdateExecution.state, "succeeded")
        compare(softwareModel.fakeExecutionCommand.route, "omarchy_standard")
        compare(softwareModel.fakeExecutionCommand.program, "/usr/bin/omarchy-update")
        compare(softwareModel.fakeExecutionCommand.arguments.length, 0)
        compare(softwareModel.fakeExecutionCommand.requiresPrivilege, true)
        compare(softwareModel.pacmanUpdateExecution.runId, "pacman-plan-fixture-run")
        compare(softwareModel.pacmanUpdateExecution.planFingerprint,
                "pacman-plan-ready-fingerprint")
        compare(softwareModel.pacmanUpdateExecution.preflightId,
                "pacman-preflight-ready-id")
        verify(softwareModel.pacmanUpdateExecution.simulated)
        verify(named("pacmanConfirmationStatus").text.indexOf("已确认") >= 0)
        verify(named("pacmanExecutionStatus").text.indexOf("隔离 fake executor 报告完成") >= 0)
        verify(named("pacmanExecutionOutput").text.indexOf("FAKE: package results recorded") >= 0)
        verify(named("pacmanPlanTransactionBoundary").text.indexOf("完整系统升级") >= 0
               && named("pacmanPlanCandidates").count === 2,
               "the displayed candidate set remains the complete transaction context")
    }

    function test_pacman_independent_worker_interaction_reaches_core_and_qml() {
        softwareModel.setPacmanProcessFixtureForTest()
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        let lastWorkerDiagnostic = ""
        tryVerify(function() {
            const execution = softwareModel.pacmanUpdateExecution
            const diagnostic = [execution.state, execution.detail,
                execution.permissionState, execution.brokerPreflightStatus].join(" | ")
            if (diagnostic !== lastWorkerDiagnostic) {
                console.log("[PACMAN_TEST_DIAGNOSTIC] worker " + diagnostic)
                lastWorkerDiagnostic = diagnostic
            }
            return execution.state === "running"
        })
        const workerStarted = softwareModel.pacmanUpdateExecution.state === "running"
        if (!workerStarted) {
            console.log("[PACMAN_TEST_DIAGNOSTIC] worker state="
                + softwareModel.pacmanUpdateExecution.state + " detail="
                + softwareModel.pacmanUpdateExecution.detail + " permission="
                + softwareModel.pacmanUpdateExecution.permissionState)
        }
        verify(workerStarted, "the isolated worker should enter the running state")
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        })
        named("pacmanExecutionInput").text = "y"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting input") >= 0
        })
        compare(softwareModel.pacmanUpdateExecution.runId, "pacman-plan-fixture-run")
        compare(softwareModel.pacmanUpdateExecution.planFingerprint,
                "pacman-plan-ready-fingerprint")
        compare(softwareModel.pacmanUpdateExecution.preflightId,
                "pacman-preflight-ready-id")
        compare(softwareModel.pacmanUpdateExecution.interactionAvailable, true)
        verify(softwareModel.pacmanUpdateExecution.simulated,
               "the cross-process fixture must remain visibly marked as simulated")
        verify(named("pacmanExecutionInput").visible)
        verify(named("pacmanExecutionOutput").text.indexOf("alice:secret") < 0
               && named("pacmanExecutionOutput").text.indexOf("fixture-secret") < 0,
               "subprocess output must be redacted before it reaches the Qt model")

        mainWindow.close()
        tryVerify(function() { return named("pacmanActiveCloseDialog").visible })
        verify(mainWindow.visible
               && named("pacmanActiveCloseDialog").contentItem.text.indexOf("不能关闭窗口") >= 0,
               "the GUI must remain attached while the non-cancellable transaction is active")
        named("pacmanActiveCloseDialog").close()
        tryCompare(named("pacmanActiveCloseDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateExecution.state, "running")

        named("pacmanExecutionInput").text = "continue"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() { return softwareModel.pacmanUpdateExecution.state === "succeeded" },
                  5000)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE: completed") >= 0)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.pacmanUpdateExecution.interactionAvailable, false)
    }

    function test_pacman_broker_worker_qt_state_roundtrip() {
        verify(softwareModel.setPacmanBrokerFixtureForTest(),
               "an isolated session D-Bus Broker fixture must start before confirmation")
        compare(softwareModel.pacmanUpdatePlan.planFingerprint, "a".repeat(64))
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        let lastBrokerWorkerDiagnostic = ""
        tryVerify(function() {
            const execution = softwareModel.pacmanUpdateExecution
            const diagnostic = [execution.state, execution.detail,
                execution.permissionState, execution.brokerPreflightStatus,
                execution.interactionAvailable].join(" | ")
            if (diagnostic !== lastBrokerWorkerDiagnostic) {
                console.log("[PACMAN_TEST_DIAGNOSTIC] broker worker " + diagnostic)
                lastBrokerWorkerDiagnostic = diagnostic
            }
            return execution.state === "running" && execution.interactionAvailable
        }, 5000)
        const workerExecution = softwareModel.pacmanUpdateExecution
        const workerStarted = workerExecution.state === "running"
            && workerExecution.interactionAvailable
        if (!workerStarted) {
            console.log("[PACMAN_TEST_DIAGNOSTIC] broker worker state="
                + softwareModel.pacmanUpdateExecution.state + " detail="
                + softwareModel.pacmanUpdateExecution.detail + " permission="
                + softwareModel.pacmanUpdateExecution.permissionState + " broker="
                + softwareModel.pacmanUpdateExecution.brokerPreflightStatus)
        }
        verify(workerStarted, "the isolated Broker worker should become interactive")
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        }, 5000)
        named("pacmanExecutionInput").text = "y"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting input") >= 0
        }, 5000)
        verify(softwareModel.pacmanUpdateExecution.simulated,
               "the test Broker must remain visibly isolated and simulated")
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.brokerPreflightStatus === "passed"
                && softwareModel.pacmanUpdateExecution.brokerPreflightEvidenceDigest.length === 64
                && softwareModel.pacmanUpdateExecution.brokerPreflightCheckedAtUtc.length > 0
        }, 3000, "Broker preflight evidence should traverse the worker protocol")
        verify(named("pacmanBrokerPreflightDetails").text.indexOf("系统 Broker 预检：已通过") >= 0
               && named("pacmanBrokerPreflightDetails").text.indexOf("SHA-256") >= 0,
               "Qt should present the same Broker preflight evidence returned to Core")
        verify(named("pacmanExecutionOutput").text.indexOf("alice:secret") < 0
               && named("pacmanExecutionOutput").text.indexOf("fixture-secret") < 0,
               "Broker output must remain redacted through Core and Qt")

        named("pacmanExecutionInput").text = "continue"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() { return softwareModel.pacmanUpdateExecution.state === "succeeded" },
                  5000)
        tryVerify(function() {
            return softwareModel.pacmanBrokerFixtureStateForTest() === "succeeded"
        }, 3000)
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 1)
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 1)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE: completed") >= 0)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)

        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateExecution.state, "blocked")
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 1)
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 1)
        softwareModel.stopPacmanBrokerFixtureForTest()
    }

    // GUI 输入 IPC 集成测试（隔离 Broker fixture + 受控子进程夹具，不是真实 pacman 事务）：
    // 覆盖中文、换行终止、连续输入、重复消息与进程退出后的输入拒绝。
    function test_pacman_gui_input_ipc_chinese_continuous_duplicate_and_process_exit() {
        verify(softwareModel.setPacmanBrokerFixtureForTest())
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "running"
                && softwareModel.pacmanUpdateExecution.interactionAvailable
                && named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        }, 5000)

        named("pacmanExecutionInput").text = "y"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting input") >= 0
        }, 5000)

        named("pacmanExecutionInput").text = "echo"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE: echo mode enabled") >= 0
        }, 5000)

        // 中文：UTF-8 经 GUI → worker → Broker SendInput → 子进程 stdin 原样到达；
        // 子进程用 getline 读行，回显本身证明执行器追加了换行终止符。
        const chineseLine = "中文输入：确认继续 ✓"
        named("pacmanExecutionInput").text = chineseLine
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf(
                "PROCESS_FIXTURE_ECHO:" + chineseLine) >= 0
        }, 5000)

        // 连续输入：不等待回显，连续发送三行，按发送顺序到达子进程。
        const continuousLines = ["first-line", "second-line", "third-line"]
        for (let i = 0; i < continuousLines.length; ++i) {
            named("pacmanExecutionInput").text = continuousLines[i]
            revealAndClick(named("pacmanExecutionSendInputButton"))
        }
        tryVerify(function() {
            const output = named("pacmanExecutionOutput").text
            return output.indexOf("PROCESS_FIXTURE_ECHO:first-line") >= 0
                && output.indexOf("PROCESS_FIXTURE_ECHO:second-line") >= 0
                && output.indexOf("PROCESS_FIXTURE_ECHO:third-line") >= 0
        }, 5000)
        const continuousOutput = named("pacmanExecutionOutput").text
        verify(continuousOutput.indexOf("PROCESS_FIXTURE_ECHO:first-line")
               < continuousOutput.indexOf("PROCESS_FIXTURE_ECHO:second-line")
               && continuousOutput.indexOf("PROCESS_FIXTURE_ECHO:second-line")
               < continuousOutput.indexOf("PROCESS_FIXTURE_ECHO:third-line"),
               "连续输入必须按发送顺序到达子进程 stdin")

        // 重复消息：同一行发送两次，子进程恰好收到两次（不吞、不放大）。
        named("pacmanExecutionInput").text = "duplicate-line"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        named("pacmanExecutionInput").text = "duplicate-line"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return countOccurrences(named("pacmanExecutionOutput").text,
                                    "PROCESS_FIXTURE_ECHO:duplicate-line") === 2
        }, 5000)
        wait(300)
        compare(countOccurrences(named("pacmanExecutionOutput").text,
                                 "PROCESS_FIXTURE_ECHO:duplicate-line"), 2,
                "重复发送同一行必须恰好传递两次")

        // 换行/控制字符在 GUI 客户端即被拒绝，不会到达子进程 stdin。
        verify(!softwareModel.sendPacmanUpdateExecutionInput("bad\nline"))
        verify(!softwareModel.sendPacmanUpdateExecutionInput("bad\rline"))
        verify(!softwareModel.sendPacmanUpdateExecutionInput("bad\u0007line"))
        verify(!softwareModel.sendPacmanUpdateExecutionInput(""))
        wait(300)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE_ECHO:bad") < 0,
               "包含换行或控制字符的输入不得到达子进程 stdin")

        // 进程退出：子进程退出后交互窗口关闭，后续输入被拒绝且不重放。
        named("pacmanExecutionInput").text = "continue"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "succeeded"
        }, 5000)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE: completed") >= 0)
        compare(softwareModel.pacmanUpdateExecution.interactionAvailable, false)
        verify(!softwareModel.sendPacmanUpdateExecutionInput("after-exit"))
        wait(300)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE_ECHO:after-exit") < 0,
               "子进程退出后的输入不得被排队或重放")
        tryVerify(function() {
            return softwareModel.pacmanBrokerFixtureStateForTest() === "succeeded"
        }, 3000)
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 1)
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 1)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
        softwareModel.stopPacmanBrokerFixtureForTest()
    }

    // GUI 输入 IPC 集成测试（隔离 worker fixture + 受控子进程夹具，不是真实 pacman 事务）：
    // 覆盖等待输入不提前超时、终态后输入拒绝，以及 worker 进程中断（IPC 断连）。
    function test_pacman_gui_input_ipc_waiting_timeout_and_worker_disconnect() {
        softwareModel.setPacmanProcessFixtureForTest()
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "running"
                && softwareModel.pacmanUpdateExecution.interactionAvailable
                && named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        }, 5000)
        named("pacmanExecutionInput").text = "y"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting input") >= 0
        }, 5000)

        // 超时：等待输入超过 1.5 秒，事务保持 running 且交互可用，不提前超时或误判完成。
        wait(1500)
        compare(softwareModel.pacmanUpdateExecution.state, "running")
        compare(softwareModel.pacmanUpdateExecution.interactionAvailable, true)
        verify(named("pacmanExecutionInput").visible && named("pacmanExecutionInput").enabled)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE: completed") < 0)

        named("pacmanExecutionInput").text = "continue"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "succeeded"
        }, 5000)
        verify(!softwareModel.sendPacmanUpdateExecutionInput("late-input"),
               "终态后交互窗口关闭，GUI 客户端必须拒绝输入")
        wait(300)
        verify(named("pacmanExecutionOutput").text.indexOf("late-input") < 0)

        // 断连：worker 在事务中退出，GUI 必须报告 outcome_unknown 且禁止自动重试。
        softwareModel.setPacmanProcessFixtureForTest()
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "running"
                && softwareModel.pacmanUpdateExecution.interactionAvailable
                && named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        }, 5000)
        named("pacmanExecutionInput").text = "y"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return named("pacmanExecutionOutput").text.indexOf("awaiting input") >= 0
        }, 5000)

        let childPid = 0
        const output = softwareModel.pacmanUpdateExecution.output
        for (let i = 0; i < output.length; ++i) {
            const match = /PROCESS_FIXTURE_PID:(\d+)/.exec(output[i])
            if (match) {
                childPid = Number(match[1])
                break
            }
        }
        verify(childPid > 1, "受控子进程 PID 应出现在测试输出中")
        named("pacmanExecutionInput").text = "__test_worker_crash__"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "outcome_unknown"
        }, 5000)
        verify(named("pacmanExecutionStatus").text.indexOf("事务结果未知") >= 0
               && named("pacmanExecutionStatus").text.indexOf("禁止自动重试") >= 0,
               "worker IPC 断连必须显示结果未知并禁止自动重试")
        verify(!softwareModel.sendPacmanUpdateExecutionInput("after-disconnect"),
               "worker 断连后不得再接受输入")
        tryVerify(function() {
            return !softwareModel.processFixtureRunningForTest(childPid)
        }, 5000, "worker 退出后受控子进程必须随之停止")
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_pacman_verification_identity_transition_is_displayed() {
        softwareModel.setPacmanVerificationForTest({
            state: "verified_with_identity_transitions",
            simulated: false,
            runId: "pacman-plan-fixture-run",
            planFingerprint: "a".repeat(64),
            preflightId: "pacman-preflight-ready-id",
            executionId: "execution-fixture",
            verificationRunId: "verification-fixture",
            verificationCaptureId: "capture-fixture",
            candidateCount: 494,
            verifiedCount: 493,
            identityTransitionVerifiedCount: 1,
            changedCount: 494,
            unchangedCount: 0,
            unknownChangeCount: 0,
            manualInterventionState: "not_required",
            manualInterventionDetail: "执行器报告成功；完整候选计划均与新 pacman 回读匹配。",
            detail: "执行器报告成功；其中 1 个候选发生有证据的实例身份迁移（架构变化）。",
            packages: [{
                instanceId: "vi1:6:pacman;6:system;1:/;0:;12:omarchy-nvim;37:core-instance-v1|0:|3:any|0:|5:local|;",
                packageId: "omarchy-nvim",
                previousVersion: "2026.9.21-5",
                expectedVersion: "2026.9.21-8",
                actualVersion: "2026.9.21-8",
                changeState: "changed",
                state: "identity_transition_verified",
                previousArchitecture: "any",
                actualArchitecture: "x86_64",
                identityTransitionDetail: "实例身份发生架构迁移（any → x86_64）；包名一致、pacman 事务日志记录升级、新版本达到计划目标、架构变化有包元数据证据。"
            }]
        })
        mouseClick(named("navItem_updates"))
        tryVerify(function() {
            return named("pacmanVerificationStatus").visible
                && named("pacmanVerificationStatus").text.indexOf("身份迁移") >= 0
        })
        verify(named("pacmanVerificationStatus").text.indexOf("494") >= 0
               && named("pacmanVerificationStatus").text.indexOf("1 个为有证据的实例身份迁移") >= 0,
               "the verification summary must count the identity transition as matched")
        const details = named("pacmanVerificationDetails").text
        verify(details.indexOf("身份迁移已核验（架构变化）") >= 0
               && details.indexOf("架构 any → x86_64") >= 0
               && details.indexOf("迁移证据：实例身份发生架构迁移（any → x86_64）") >= 0,
               "the package details must show the architecture transition and its evidence")
    }

    function test_pacman_broker_unknown_preflight_reaches_qt_without_authorization() {
        verify(softwareModel.setPacmanBrokerFixtureOutcomeForTest("allow", "unknown"))
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        let lastPreflightDiagnostic = ""
        tryVerify(function() {
            const execution = softwareModel.pacmanUpdateExecution
            const diagnostic = [execution.state, execution.detail,
                execution.permissionState, execution.brokerPreflightStatus].join(" | ")
            if (diagnostic !== lastPreflightDiagnostic) {
                console.log("[PACMAN_TEST_DIAGNOSTIC] unknown preflight " + diagnostic)
                lastPreflightDiagnostic = diagnostic
            }
            return execution.state === "blocked"
                && execution.brokerPreflightStatus === "unknown"
        }, 5000)
        const preflightExecution = softwareModel.pacmanUpdateExecution
        const preflightUnknown = preflightExecution.state === "blocked"
            && preflightExecution.brokerPreflightStatus === "unknown"
        if (!preflightUnknown) {
            console.log("[PACMAN_TEST_DIAGNOSTIC] unknown preflight state="
                + softwareModel.pacmanUpdateExecution.state + " detail="
                + softwareModel.pacmanUpdateExecution.detail + " permission="
                + softwareModel.pacmanUpdateExecution.permissionState + " broker="
                + softwareModel.pacmanUpdateExecution.brokerPreflightStatus)
        }
        verify(preflightUnknown, "unknown preflight must block before authorization")
        compare(softwareModel.pacmanUpdateExecution.permissionState, "not_requested")
        compare(softwareModel.pacmanUpdateExecution.brokerPreflightUnknownCount, 1)
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 0,
                "an unknown Broker preflight must not reserve a transaction")
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 0,
                "an unknown Broker preflight must not ask for task authorization")
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
        verify(named("pacmanBrokerPreflightDetails").text.indexOf("未知，未授权") >= 0
               && named("pacmanBrokerPreflightDetails").text.indexOf("isolated fixture reports preflight unknown") >= 0,
               "Qt must preserve the Broker unknown status and its diagnostic")
        softwareModel.stopPacmanBrokerFixtureForTest()
    }

    function test_pacman_broker_authorization_denial_reaches_qt_without_child_start() {
        verify(softwareModel.setPacmanBrokerFixtureOutcomeForTest("deny", "pass"))
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        let lastAuthorizationDiagnostic = ""
        tryVerify(function() {
            const execution = softwareModel.pacmanUpdateExecution
            const diagnostic = [execution.state, execution.detail,
                execution.permissionState, execution.brokerPreflightStatus].join(" | ")
            if (diagnostic !== lastAuthorizationDiagnostic) {
                console.log("[PACMAN_TEST_DIAGNOSTIC] authorization " + diagnostic)
                lastAuthorizationDiagnostic = diagnostic
            }
            return execution.state === "blocked" && execution.permissionState === "denied"
        }, 5000)
        const deniedExecution = softwareModel.pacmanUpdateExecution
        const authorizationDenied = deniedExecution.state === "blocked"
            && deniedExecution.permissionState === "denied"
        if (!authorizationDenied) {
            console.log("[PACMAN_TEST_DIAGNOSTIC] authorization state="
                + softwareModel.pacmanUpdateExecution.state + " detail="
                + softwareModel.pacmanUpdateExecution.detail + " permission="
                + softwareModel.pacmanUpdateExecution.permissionState + " broker="
                + softwareModel.pacmanUpdateExecution.brokerPreflightStatus)
        }
        verify(authorizationDenied, "Broker denial must reach the formal execution state")
        tryVerify(function() {
            return softwareModel.pacmanBrokerFixtureStateForTest() === "denied"
        }, 3000)
        compare(softwareModel.pacmanUpdateExecution.brokerPreflightStatus, "passed")
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 1)
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 1)
        verify(named("pacmanExecutionOutput").text.indexOf("PROCESS_FIXTURE") < 0,
               "authorization denial must not start the isolated child process")
        verify(named("pacmanExecutionStatus").text.indexOf("执行未启动：") >= 0
               && softwareModel.pacmanUpdateExecution.detail
                    === "isolated authorization fixture denied the task",
               "Qt should retain the Broker's denial reason")
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
        softwareModel.stopPacmanBrokerFixtureForTest()
    }

    function test_pacman_broker_crash_reports_unknown_and_prevents_replay() {
        verify(softwareModel.setPacmanBrokerFixtureForTest())
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        let lastCrashWorkerDiagnostic = ""
        tryVerify(function() {
            const execution = softwareModel.pacmanUpdateExecution
            const diagnostic = [execution.state, execution.detail,
                execution.permissionState, execution.brokerPreflightStatus].join(" | ")
            if (diagnostic !== lastCrashWorkerDiagnostic) {
                console.log("[PACMAN_TEST_DIAGNOSTIC] crash worker " + diagnostic)
                lastCrashWorkerDiagnostic = diagnostic
            }
            return execution.state === "running"
                && named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        }, 5000)
        const crashExecution = softwareModel.pacmanUpdateExecution
        const crashTestWorkerStarted = crashExecution.state === "running"
            && named("pacmanExecutionOutput").text.indexOf("awaiting confirm key") >= 0
        if (!crashTestWorkerStarted) {
            console.log("[PACMAN_TEST_DIAGNOSTIC] crash-test worker state="
                + softwareModel.pacmanUpdateExecution.state + " detail="
                + softwareModel.pacmanUpdateExecution.detail + " permission="
                + softwareModel.pacmanUpdateExecution.permissionState + " broker="
                + softwareModel.pacmanUpdateExecution.brokerPreflightStatus)
        }
        verify(crashTestWorkerStarted, "the crash fixture worker should start before termination")
        named("pacmanExecutionInput").text = "y"
        revealAndClick(named("pacmanExecutionSendInputButton"))
        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "running"
                && named("pacmanExecutionOutput").text.indexOf("awaiting input") >= 0
        }, 5000)

        let childPid = 0
        const output = softwareModel.pacmanUpdateExecution.output
        for (let i = 0; i < output.length; ++i) {
            const match = /PROCESS_FIXTURE_PID:(\d+)/.exec(output[i])
            if (match) {
                childPid = Number(match[1])
                break
            }
        }
        verify(childPid > 1, "the Broker's isolated child PID should be visible in test output")
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 1)
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 1)
        softwareModel.crashPacmanBrokerFixtureForTest()

        tryVerify(function() {
            return softwareModel.pacmanUpdateExecution.state === "outcome_unknown"
                && softwareModel.pacmanUpdateExecution.brokerPreflightStatus === "passed"
        }, 5000)
        verify(named("pacmanExecutionStatus").text.indexOf("事务结果未知") >= 0
               && named("pacmanExecutionStatus").text.indexOf("禁止自动重试") >= 0,
               "Qt must label a Broker disconnect as an unknown outcome and forbid retry")
        tryVerify(function() {
            return !softwareModel.processFixtureRunningForTest(childPid)
        }, 5000, "the Broker child must stop after its parent process crashes")

        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateExecution.state, "blocked")
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 1,
                "the same unknown transaction must not reach Broker a second time")
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 1)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
        softwareModel.stopPacmanBrokerFixtureForTest()
    }

    function test_pacman_broker_stale_confirmation_never_crosses_ipc() {
        verify(softwareModel.setPacmanBrokerFixtureForTest())
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        softwareModel.changePacmanPlanFingerprintForTest("changed-after-confirm-dialog")
        verify(!named("pacmanConfirmationAcceptButton").enabled)
        mouseClick(named("pacmanConfirmationCancelButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        compare(softwareModel.pacmanUpdateConfirmation.state, "stale")
        compare(softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted, false)
        compare(softwareModel.pacmanBrokerFixtureEntryCountForTest(), 0)
        compare(softwareModel.pacmanBrokerFixtureAuthorizationCountForTest(), 0)
        compare(softwareModel.updateExecutionCallCount, 0)
        softwareModel.stopPacmanBrokerFixtureForTest()
    }

    function test_pacman_same_confirmed_transaction_cannot_start_twice() {
        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanFakeExecutorForTest(true)
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.fakeExecutionCallCount, 1)
        compare(softwareModel.pacmanUpdateExecution.state, "succeeded")

        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.fakeExecutionCallCount, 1)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.pacmanUpdateExecution.state, "blocked")
        verify(softwareModel.pacmanUpdateExecution.detail.indexOf("已有执行尝试") >= 0)
    }

    function test_pacman_fake_executor_failure_and_output_are_preserved() {
        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanFakeExecutorForTest(false)
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationAcceptButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)

        compare(softwareModel.fakeExecutionCallCount, 1)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.fakeExecutionCommand.route, "omarchy_standard")
        compare(softwareModel.fakeExecutionCommand.arguments.length, 0)
        compare(softwareModel.pacmanUpdateExecution.state, "failed")
        compare(softwareModel.pacmanUpdateExecution.detail, "fake exit status 1")
        verify(named("pacmanExecutionStatus").text.indexOf("隔离 fake executor 失败") >= 0)
        verify(named("pacmanExecutionOutput").text.indexOf("FAKE: full-system transaction started") >= 0)
        verify(named("pacmanExecutionOutput").text.indexOf("package results recorded") < 0)
    }

    function test_pacman_reject_and_cancel_never_authorize_execution() {
        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanFakeExecutorForTest(true)
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationRejectButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateConfirmation.state, "rejected")
        compare(softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted, false)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.pacmanUpdateExecution.state, "not_started")

        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanFakeExecutorForTest(true)
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        mouseClick(named("pacmanConfirmationCancelButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateConfirmation.state, "cancelled")
        compare(softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted, false)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.pacmanUpdateExecution.state, "not_started")
    }

    function test_pacman_blocked_and_unknown_preflight_never_reach_fake_executor() {
        softwareModel.setPacmanUpdatePlanForTest()
        verify(softwareModel.runPacmanPreflight("pacman-plan-fixture-run"))
        softwareModel.setPacmanFakeExecutorForTest(true)
        const blockedPlan = softwareModel.pacmanUpdatePlan
        const blockedPreflight = softwareModel.pacmanPreflight
        const blocked = softwareModel.decidePacmanUpdateConfirmation(
                    blockedPlan.runId, blockedPlan.planFingerprint,
                    blockedPreflight.preflightId, "confirm")
        compare(blocked.state, "blocked")
        compare(blocked.executionAuthorizationGranted, false)
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)

        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanUnknownPreflightForTest()
        softwareModel.setPacmanFakeExecutorForTest(true)
        const unknownPlan = softwareModel.pacmanUpdatePlan
        const unknownPreflight = softwareModel.pacmanPreflight
        const unknown = softwareModel.decidePacmanUpdateConfirmation(
                    unknownPlan.runId, unknownPlan.planFingerprint,
                    unknownPreflight.preflightId, "confirm")
        compare(unknown.state, "blocked")
        compare(unknown.executionAuthorizationGranted, false)
        compare(softwareModel.pacmanUpdateExecution.state, "blocked")
        compare(softwareModel.fakeExecutionCallCount, 0)
        compare(softwareModel.updateExecutionCallCount, 0)
    }

    function test_pacman_confirmation_stales_when_candidates_or_preflight_change() {
        softwareModel.setPacmanReadyConfirmationForTest()
        softwareModel.setPacmanFakeExecutorForTest(true)
        mouseClick(named("navItem_updates"))
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        softwareModel.changePacmanPlanFingerprintForTest("changed-candidate-plan")
        verify(!named("pacmanConfirmationAcceptButton").enabled,
               "candidate changes must disable the stale confirmation")
        verify(named("pacmanConfirmationStaleWarning").visible)
        mouseClick(named("pacmanConfirmationCancelButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateConfirmation.state, "stale")
        compare(softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted, false)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.fakeExecutionCallCount, 0)

        softwareModel.setPacmanReadyConfirmationForTest()
        clickTransactionReview()
        tryCompare(named("pacmanSystemConfirmationDialog"), "opened", true)
        softwareModel.changePacmanPreflightIdForTest("refreshed-preflight")
        verify(!named("pacmanConfirmationAcceptButton").enabled,
               "a refreshed preflight must invalidate the captured confirmation")
        mouseClick(named("pacmanConfirmationCancelButton"))
        tryCompare(named("pacmanSystemConfirmationDialog"), "visible", false)
        compare(softwareModel.pacmanUpdateConfirmation.state, "stale")
        compare(softwareModel.pacmanUpdateConfirmation.executionAuthorizationGranted, false)
        compare(softwareModel.updateExecutionCallCount, 0)
        compare(softwareModel.fakeExecutionCallCount, 0)
    }
}
