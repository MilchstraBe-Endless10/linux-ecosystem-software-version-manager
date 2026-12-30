import QtQuick
import QtTest
import "../../src/qtquick" as Product

Item {
    id: testRoot
    width: 500
    height: 360

    Component {
        id: nodeComponent

        Product.WorkbenchOrbitNode {
            width: 80 * layoutScale
            height: 48 * layoutScale
            stageWidth: 240
            stageHeight: 180
            gridSize: 16
            initialX: 16
            initialY: 16
            Rectangle {
                anchors.fill: parent
                radius: 8
                color: "#dfeaff"
            }
        }
    }

    Component {
        id: layoutStoreComponent
        Product.WorkbenchLayoutStore {}
    }

    TestCase {
        name: "WorkbenchOrbitNode"
        when: windowShown

        function test_pointer_drag_snaps_and_stays_in_stage() {
            var node = createTemporaryObject(nodeComponent, testRoot, { editMode: true })
            verify(node !== null)

            mouseDrag(node, 20, 20, 300, 240)

            compare(node.layoutX % node.gridSize, 0)
            compare(node.layoutY % node.gridSize, 0)
            verify(node.layoutX >= 0)
            verify(node.layoutY >= 0)
            verify(node.layoutX + node.width <= node.stageWidth)
            verify(node.layoutY + node.height <= node.stageHeight)
        }

        function test_drag_is_disabled_outside_edit_mode() {
            var node = createTemporaryObject(nodeComponent, testRoot, { editMode: false })
            verify(node !== null)
            var initialX = node.layoutX
            var initialY = node.layoutY

            mouseDrag(node, 20, 20, 100, 70)

            compare(node.layoutX, initialX)
            compare(node.layoutY, initialY)
        }

        function test_pointer_drop_avoids_occupied_panel_region() {
            var blocker = { x: 80, y: 64, width: 64, height: 48 }
            var node = createTemporaryObject(nodeComponent, testRoot, {
                editMode: true,
                occupiedRects: [blocker]
            })
            verify(node !== null)

            mouseDrag(node, 20, 20, 80, 48)

            verify(!node.overlaps({ x: node.layoutX, y: node.layoutY }, blocker))
            compare(node.layoutX % node.gridSize, 0)
            compare(node.layoutY % node.gridSize, 0)
        }

        function test_keyboard_move_uses_same_grid_and_collision_rules() {
            var node = createTemporaryObject(nodeComponent, testRoot, { editMode: true })
            verify(node !== null)
            node.forceActiveFocus()
            var initialX = node.layoutX

            keyClick(Qt.Key_Right)

            compare(node.layoutX, initialX + node.gridSize)
            compare(node.layoutX % node.gridSize, 0)
        }

        function test_outward_key_at_fractional_edge_does_not_commit_data() {
            return [
                {tag: "left", x: 0, y: 16, key: Qt.Key_Left, opposite: Qt.Key_Right},
                {tag: "right-fractional", x: 165, y: 16, key: Qt.Key_Right, opposite: Qt.Key_Left},
                {tag: "top", x: 16, y: 0, key: Qt.Key_Up, opposite: Qt.Key_Down},
                {tag: "bottom-fractional", x: 16, y: 133, key: Qt.Key_Down, opposite: Qt.Key_Up}
            ]
        }

        function test_outward_key_at_fractional_edge_does_not_commit(data) {
            const node = createTemporaryObject(nodeComponent, testRoot, {
                editMode: true, stageWidth: 245, stageHeight: 181
            })
            verify(node !== null)
            // The containing Main projects valid defaults onto viewport edges,
            // which may not be multiples of the edit grid size.
            node.layoutX = data.x
            node.layoutY = data.y
            let commits = 0
            node.positionCommitted.connect(function() { ++commits })
            node.forceActiveFocus()
            keyClick(data.key)
            compare(node.layoutX, data.x)
            compare(node.layoutY, data.y)
            compare(commits, 0)
            keyClick(data.opposite)
            compare(commits, 1)
            verify(node.layoutX !== data.x || node.layoutY !== data.y)
        }

        function test_named_layouts_save_and_restore() {
            var category = "WorkbenchTest_" + Math.random().toString(16).slice(2)
            var store = createTemporaryObject(layoutStoreComponent, testRoot, {
                settingsCategory: category
            })
            verify(store !== null)
            verify(!store.saveCurrent({ pacman: { x: 16, y: 32 } }))
            verify(store.saveAs("演示布局", {
                pacman: { x: 64, y: 48, scale: 1.25, visible: false },
                legacy: { x: 16, y: 16 }
            }))
            verify(!store.saveAs("演示布局", { pacman: { x: 0, y: 0 } }))
            compare(store.currentName, "演示布局")
            verify(store.saveCurrent({
                pacman: { x: 80, y: 64, scale: 1.4, visible: false },
                legacy: { x: 16, y: 16 }
            }))
            compare(store.select("默认").pacman, undefined)
            store.select("演示布局")

            store.destroy()
            wait(50)
            var restored = createTemporaryObject(layoutStoreComponent, testRoot, {
                settingsCategory: category
            })
            verify(restored !== null)
            compare(restored.currentName, "演示布局")
            compare(restored.select("演示布局").pacman.x, 80)
            compare(restored.select("演示布局").pacman.y, 64)
            compare(restored.select("演示布局").pacman.scale, 1.4)
            compare(restored.select("演示布局").pacman.visible, false)
            compare(restored.select("演示布局").legacy.scale, 1)
            compare(restored.select("演示布局").legacy.visible, true)
        }

        function test_layout_coordinate_basis_roundtrip_and_legacy_compatibility() {
            const store = createTemporaryObject(layoutStoreComponent, testRoot, {
                settingsCategory: "WorkbenchBasis_" + Date.now()
            })
            const state = {x: 64, y: 48, scale: 1.25, visible: false,
                           stageWidth: 1200, stageHeight: 400, nodeWidth: 100, nodeHeight: 60}
            verify(store.saveAs("带坐标依据", {pacman: state, legacy: {x: 16, y: 32}}))
            const json = store.storedLayoutsJson
            store.restore()
            const restored = store.select("带坐标依据")
            compare(JSON.stringify(restored.pacman), JSON.stringify(state))
            compare(restored.legacy.stageWidth, undefined)
            compare(restored.legacy.x, 16)
            compare(restored.legacy.scale, 1)
            const invalid = store.normalizeLayout({pacman: {
                x: 64, y: 48, stageWidth: -1, stageHeight: "400"
            }})
            compare(invalid.pacman.stageWidth, undefined)
            compare(invalid.pacman.x, 64)
            compare(store.storedLayoutsJson, json)
        }

        function test_layout_scale_is_bounded_and_resizes_hit_region() {
            var node = createTemporaryObject(nodeComponent, testRoot, { editMode: true })
            verify(node !== null)

            node.setLayoutScale(2)

            compare(node.layoutScale, node.maximumScale)
            compare(node.width, 80 * node.maximumScale)
            compare(node.height, 48 * node.maximumScale)
            verify(node.layoutX + node.width <= node.stageWidth)
            verify(node.layoutY + node.height <= node.stageHeight)
        }

        function test_resize_avoids_neighbor_and_commits_only_accepted_position() {
            const blocker = { x: 112, y: 16, width: 64, height: 64 }
            const node = createTemporaryObject(nodeComponent, testRoot, {
                editMode: true, occupiedRects: [blocker]
            })
            verify(node !== null)
            let commits = 0
            node.positionCommitted.connect(function() { ++commits })
            const previousY = node.layoutY
            verify(node.resizeInGrid(1.5))
            compare(node.layoutScale, 1.5)
            compare(commits, 1)
            verify(node.layoutY !== previousY)
            verify(node.layoutX >= 0 && node.layoutY >= 0
                   && node.layoutX + node.width <= node.stageWidth
                   && node.layoutY + node.height <= node.stageHeight)
            verify(node.layoutX >= blocker.x + blocker.width
                   || node.layoutX + node.width <= blocker.x
                   || node.layoutY >= blocker.y + blocker.height
                   || node.layoutY + node.height <= blocker.y)
            compare(node.dropFeedback, "adjusted")
        }

        function test_resize_without_free_space_keeps_last_valid_geometry() {
            const node = createTemporaryObject(nodeComponent, testRoot, {
                editMode: true, stageWidth: 160, stageHeight: 96,
                occupiedRects: [{ x: 112, y: 0, width: 48, height: 96 }]
            })
            verify(node !== null)
            let commits = 0
            node.positionCommitted.connect(function() { ++commits })
            const previousX = node.layoutX
            const previousY = node.layoutY
            verify(!node.resizeInGrid(1.5))
            compare(commits, 0)
            compare(node.layoutScale, 1)
            compare(node.width, 80)
            compare(node.height, 48)
            compare(node.layoutX, previousX)
            compare(node.layoutY, previousY)
            compare(node.dropFeedback, "rejected")
        }

        function test_hidden_module_retains_editable_state() {
            var node = createTemporaryObject(nodeComponent, testRoot, { editMode: true })
            verify(node !== null)

            node.layoutVisible = false
            verify(node.resizeInGrid(1.25))

            verify(!node.visible)
            compare(node.layoutScale, 1.25)
            node.layoutVisible = true
            verify(node.visible)
        }
    }
}
