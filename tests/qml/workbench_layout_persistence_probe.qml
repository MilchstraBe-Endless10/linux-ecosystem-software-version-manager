import QtQuick
import "../../src/qtquick" as Product

Item {
    id: root
    width: 1
    height: 1
    property int exitCode: 20

    Product.WorkbenchLayoutStore {
        id: layoutStore
        settingsCategory: "WB3CrossProcessPersistenceTest"
    }

    function runPhase() {
        layoutStore.restore()
        const name = "跨进程验收布局"
        const expected = {
            pacman: { x: 64, y: 48, scale: 1.25, visible: false }
        }

        if (persistenceMode === "save") {
            if (layoutStore.layoutNames.indexOf(name) >= 0) {
                layoutStore.select(name)
                root.exitCode = layoutStore.saveCurrent(expected) ? 0 : 21
            } else {
                root.exitCode = layoutStore.saveAs(name, expected) ? 0 : 22
            }
            return
        }

        if (persistenceMode === "verify") {
            const restored = layoutStore.select(name)
            const node = restored.pacman
            if (layoutStore.currentName !== name)
                root.exitCode = 30
            else if (!node)
                root.exitCode = 31
            else if (node.x !== expected.pacman.x)
                root.exitCode = 32
            else if (node.y !== expected.pacman.y)
                root.exitCode = 33
            else if (node.scale !== expected.pacman.scale)
                root.exitCode = 34
            else if (node.visible !== expected.pacman.visible)
                root.exitCode = 35
            else
                root.exitCode = 0
            return
        }

        root.exitCode = 24
    }
}
