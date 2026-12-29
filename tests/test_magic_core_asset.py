import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MAGIC_CORE = ROOT / "src/qtquick/MagicCore.qml"
MAIN_QML = ROOT / "src/qtquick/Main.qml"
LIGHT_MOTES_QML = ROOT / "src/qtquick/LightMotes.qml"


class MagicCoreAssetTests(unittest.TestCase):
    def test_core_uses_blender_crystal_with_native_qt_orbits(self):
        source = MAGIC_CORE.read_text(encoding="utf-8")
        artwork_start = source.index('objectName: "magicCoreArtwork"')
        match = re.search(r'source:\s*Qt\.resolvedUrl\("([^\"]+)"\)', source[artwork_start:])
        self.assertIsNotNone(match)
        asset = match.group(1)
        self.assertEqual(asset, "assets/magic-cube-v3-blender-core-v4.png")
        self.assertTrue((MAGIC_CORE.parent / asset).is_file())
        self.assertIn('objectName: "magicCoreReferenceGlowOverlay"', source)
        self.assertIn('assets/magic-cube-v3-reference-glow.png', source)
        self.assertIn('objectName: "magicCoreCanvasOrbitBack"\n        z: 0', source)
        self.assertIn('objectName: "magicCoreArtwork"\n        z: 1', source)
        self.assertIn('objectName: "magicCoreReferenceGlowOverlay"\n        z: 2', source)
        self.assertIn('objectName: "magicCoreCanvasOrbitFront"\n        z: 3', source)
        self.assertIn("scale: root.breatheScale", source)
        self.assertNotIn("magic-cube-v3-blender-core-v2.png", source)
        self.assertNotIn("magic-cube-v3-blender-core-v3.png", source)
        self.assertIn('objectName: "magicCoreCanvasOrbitBack"', source)
        self.assertIn('objectName: "magicCoreCanvasOrbitFront"', source)
        self.assertIn('objectName: "magicCoreCanvasOrbitBack"', source)
        self.assertIn('objectName: "magicCoreCanvasOrbitFront"', source)
        self.assertIn('import QtQuick', source)
        self.assertIn(
            "readonly property bool softwareRenderer: softwareRendererOverride\n        || GraphicsInfo.api === GraphicsInfo.Software",
            source,
        )
        self.assertIn(
            "readonly property int phaseIntervalMs: softwareRenderer ? 32 : 24",
            source,
        )
        self.assertIn("readonly property real orbitShadowBlur: softwareRendererOverride", source)
        self.assertIn("Math.max(1, width * 0.01)", source)
        self.assertIn("interval: root.phaseIntervalMs", source)
        self.assertIn("root.phase = (root.phase + Math.PI * 2 * interval / 24000)", source)
        self.assertNotIn("NumberAnimation on phase", source)
        self.assertIn("readonly property real breatheScale", source)
        self.assertIn("readonly property real floatAmplitude: compact ? 1 : 2", source)
        self.assertIn("readonly property real breatheAmplitude: compact ? 0.018 : 0.03", source)
        self.assertIn("1 + Math.sin(phase * 4) * breatheAmplitude", source)
        self.assertIn("onPhaseChanged()", source)
        self.assertIn("running: root.running\n        onTriggered:", source)
        self.assertNotIn("running: root.running && !root.compact", source)
        main = MAIN_QML.read_text(encoding="utf-8")
        self.assertIn("id: workbenchCore", main)
        self.assertIn("Math.sin(workbenchCore.phase * 3.75 + index * 0.55)", main)
        self.assertIn("readonly property real floatOffsetY: 0", main)
        self.assertNotIn("SequentialAnimation on floatOffsetY", main)
        self.assertIn("running: handCrystal.visible && root.sceneRunning && !root.reducedMotion\n                    && !root.softwareOpenGLRenderer", main)
        self.assertIn("property bool softwareOpenGLRenderer: false", main)
        self.assertIn("softwareRendererOverride: root.softwareOpenGLRenderer", main)
        self.assertIn("density: root.softwareOpenGLRenderer ? 3 : 4", main)
        cpp = (ROOT / "src/qtquick/main.cpp").read_text(encoding="utf-8")
        self.assertIn('if (!qEnvironmentVariableIsSet("LP_NUM_THREADS"))', cpp)
        self.assertIn('qputenv("LP_NUM_THREADS", QByteArrayLiteral("6"))', cpp)
        self.assertIn('qEnvironmentVariable("LP_NUM_THREADS")', cpp)

    def test_workbench_glass_blur_is_scene_scoped_and_backend_gated(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        self.assertIn("import QtQuick.Effects", source)
        self.assertIn("component SceneBackdropBlur: Item", source)
        self.assertIn("property bool effectEnabled: true", source)
        self.assertIn("effectEnabled: false", source)
        self.assertIn("source: sceneBackdropTexture", source)
        self.assertIn("sourceItem: sceneBackdropBlur.backdropSource", source)
        self.assertIn('readonly property bool backdropBlurEnabled: appBackdropBlurEnabled === true', source)
        self.assertIn('objectName: "sidebarBackdropBlur"', source)
        self.assertIn('objectName: "detailPanelBackdropBlur"', source)
        self.assertIn('objectName: "softwareTableBackdropBlur"', source)
        cpp = (ROOT / "src/qtquick/main.cpp").read_text(encoding="utf-8")
        self.assertIn("graphicsApi == QSGRendererInterface::GraphicsApi::OpenGL", cpp)
        self.assertIn("graphicsApi == QSGRendererInterface::GraphicsApi::Vulkan", cpp)
        self.assertIn("backdropBlurRequested && graphicsApiSupportsEffects", cpp)

    def test_initial_selection_preserves_requested_compare_mode(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        self.assertIn("property bool compareModeLaunchPending: appCompareMode", source)
        selection_start = source.index("function setSelected(index, openPanel, userInitiated)")
        selection_end = source.index("function miseCheckEligibility", selection_start)
        selection = source[selection_start:selection_end]
        startup_match = re.search(r"^    Component\.onCompleted:\s*\{", source, re.MULTILINE)
        self.assertIsNotNone(startup_match, "the root window startup block must exist")
        start = startup_match.start()
        end = source.index("\n    Shortcut {", start)
        startup = source[start:end]
        select_at = startup.index("setSelected(0, root.width >= 1320 && root.height >= 800, false)")
        self.assertIn("compareMode = !userInitiated && compareModeLaunchPending", selection)
        self.assertIn("selectedInstances.length > 1", selection)
        self.assertIn("compareModeLaunchPending = false", selection)
        self.assertTrue(select_at >= 0)

    def test_automatic_detail_binding_does_not_select_table_row(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        selection_start = source.index("function setSelected(index, openPanel, userInitiated)")
        selection_end = source.index("function miseCheckEligibility", selection_start)
        selection = source[selection_start:selection_end]
        self.assertIn("tableSelectionIndex = userInitiated ? index : -1", selection)
        startup_match = re.search(r"^    Component\.onCompleted:\s*\{", source, re.MULTILINE)
        self.assertIsNotNone(startup_match, "the root window startup block must exist")
        start = startup_match.start()
        end = source.index("\n    Shortcut {", start)
        startup = source[start:end]
        self.assertIn("setSelected(0, root.width >= 1320 && root.height >= 800, false)", startup)
        self.assertNotIn("tableSelectionIndex =", startup)

    def test_three_instance_comparison_fits_the_detail_panel(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        viewport_at = source.index("id: comparisonViewport")
        rows_at = source.index("id: comparisonRows", viewport_at)
        viewport = source[viewport_at:rows_at]
        self.assertIn("root.selectedInstances.length <= 3", viewport)
        self.assertIn("? width", viewport)
        self.assertIn("root.selectedInstances.length * 150", viewport)
        self.assertIn("comparisonRows.width - 77 - root.selectedInstances.length * comparisonRows.spacing", source)

    def test_detail_card_has_accessible_close_and_reopens_on_selection(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        start = source.index("function setSelected(index, openPanel, userInitiated)")
        end = source.index("function miseCheckEligibility", start)
        selection = source[start:end]

        self.assertIn("detailPanelOpen = false", selection)
        self.assertIn("openPanel = true", selection)
        self.assertIn("detailPanelOpen = openPanel", selection)
        self.assertIn('objectName: "detailPanelClose"', source)
        self.assertIn('text: "×"', source)
        self.assertIn('Accessible.name: root.detailPanelFullPage ? "返回软件列表" : "关闭详情"', source)
        self.assertIn("onClicked: root.dismissDetailPanel()", source)
        dismiss_start = source.index("function dismissDetailPanel()")
        dismiss_end = source.index("function miseCheckEligibility", dismiss_start)
        self.assertIn("detailPanelUserDismissed = true", source[dismiss_start:dismiss_end])
        panel_start = source.index("id: detailPanel\n")
        panel_end = source.index("radius: 24", panel_start)
        panel = source[panel_start:panel_end]
        self.assertIn("(root.detailPanelOpen || opacity > 0)", panel)
        self.assertIn("&& root.detailPanelOpen", panel)

    def test_petals_use_v3_transparent_sprite_and_bounded_particle_system(self):
        source = LIGHT_MOTES_QML.read_text(encoding="utf-8")
        self.assertIn('groups: ["petals"]', source)
        self.assertIn('Qt.resolvedUrl("assets/petal-v4-clean-272.png")', source)
        self.assertIn('group: "petals"', source)
        self.assertIn("maximumEmitted: root.boundedDensity", source)
        self.assertIn("emitRate: root.particleMotionEnabled ? 0.85 : 0", source)
        self.assertIn("ParticleSystem", source)
        self.assertIn("Wander", source)
        self.assertIn("readonly property bool particleMotionEnabled: running && boundedDensity > 0", source)
        self.assertIn("readonly property bool softwareFallbackActive: running && boundedDensity > 0", source)
        self.assertIn('objectName: "softwarePetalFallbackTimer"', source)
        self.assertIn('objectName: "softwarePetalFallback_" + index', source)
        self.assertIn("interval: 80", source)
        self.assertTrue((LIGHT_MOTES_QML.parent / "assets/petal-v4-clean-272.png").is_file())
        main = MAIN_QML.read_text(encoding="utf-8")
        self.assertIn('running: root.sceneRunning && !root.reducedMotion\n            && root.currentPageId === "workbench"', main)
        self.assertIn("density: root.softwareOpenGLRenderer ? 3 : 4", main)


    def test_inventory_refresh_preserves_only_an_existing_user_row_selection(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        start = source.index("function onInventoryChanged()")
        end = source.index("    Component.onCompleted:", start)
        handler = source[start:end]
        self.assertIn("root.setSelected(selectedRow >= 0 ? selectedRow", handler)
        self.assertIn("(softwareModel.visibleCount > 0 ? 0 : -1)", handler)
        self.assertIn("const preserveTableSelection = root.tableSelectionIndex >= 0", handler)
        self.assertIn("if (preserveTableSelection && selectedRow >= 0)", handler)
        self.assertIn("root.tableSelectionIndex = selectedRow", handler)

    def test_row_delegate_caches_selection_state(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        start = source.index("id: softwareList\n")
        end = source.index("id: softwareGrid\n", start)
        delegate = source[start:end]
        self.assertIn("property bool selected: index === root.tableSelectionIndex", delegate)
        self.assertIn('color: selected ? "#e9eaff"', delegate)
        self.assertIn('border.color: activeFocus ? root.indigo : selected ? "#b7b5f7"', delegate)
        self.assertIn("checked: !root.visualReferenceMode", delegate)
        self.assertIn("root.safeBatchUpdateSelection.indexOf(instanceId) >= 0", delegate)
        self.assertIn("setBatchUpdateInstanceSelected(", delegate)
        self.assertIn("function activateRow()", delegate)
        self.assertIn("root.tableSelectionIndex = index", delegate)
        self.assertIn("Keys.onReturnPressed: activateRow()", delegate)
        self.assertIn('readonly property bool rowHasCandidate:', delegate)
        self.assertIn('updateStatus === "candidate"', delegate)
        self.assertIn('onClicked: rowAction.rowHasCandidate', delegate)
        self.assertIn('openDetailTab(3) : openDetailTab(0)', delegate)
        # Pixel geometry and actual hit targets are checked by the formal QML
        # test_home_row_actions_open_existing_detail_without_querying test.
        self.assertIn('softwareRowActionsSpacer_', delegate)
        self.assertIn('objectName: "softwareRowMoreButton_" + index', delegate)
        self.assertIn('text: "更新计划"', delegate)
        self.assertIn('onTriggered: openDetailTab(2)', delegate)

    def test_home_search_retains_keyboard_shortcut_and_visible_clear_control(self):
        source = MAIN_QML.read_text(encoding="utf-8")
        self.assertIn('sequence: "Ctrl+F"', source)
        self.assertIn('objectName: "homeSearchField"', source)
        self.assertIn('objectName: "homeSearchShortcut"', source)
        self.assertIn('objectName: "clearSearchButton"', source)
        # The formal QML search test measures the field/action positions and
        # exercises typing and clearing; an old padding literal proves neither.
        self.assertIn('width: 20', source)
        self.assertIn('height: 23', source)
        self.assertIn('text: "×"', source)
        self.assertIn('visible: true', source)
        self.assertIn('Accessible.name: "清除搜索"', source)
        self.assertIn('searchField.searchDraft = ""', source)
        self.assertIn('softwareModel.setSearchText("")', source)


if __name__ == "__main__":
    unittest.main()
