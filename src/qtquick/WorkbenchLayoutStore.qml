import QtCore
import QtQuick

Item {
    id: store

    visible: false

    property string settingsCategory: "Workbench"
    property var layouts: ({})
    property var layoutNames: ["默认"]
    property string currentName: "默认"
    property string storedLayoutsJson: "{}"
    property string storedCurrentName: "默认"

    Settings {
        category: store.settingsCategory
        property alias layoutsJson: store.storedLayoutsJson
        property alias currentLayoutName: store.storedCurrentName
    }

    Component.onCompleted: restore()

    function restore() {
        var parsed = {}
        try {
            const value = JSON.parse(storedLayoutsJson)
            if (value && typeof value === "object" && !Array.isArray(value))
                parsed = value
        } catch (error) {
            parsed = {}
        }

        var clean = {}
        Object.keys(parsed).forEach(function(name) {
            if (!name || name === "默认" || !parsed[name]
                    || typeof parsed[name] !== "object" || Array.isArray(parsed[name]))
                return
            clean[name] = normalizeLayout(parsed[name])
        })

        layouts = clean
        refreshNames()
        currentName = layoutNames.indexOf(storedCurrentName) >= 0
                ? storedCurrentName : "默认"
    }

    function refreshNames() {
        layoutNames = ["默认"].concat(Object.keys(layouts).sort())
    }

    function select(name) {
        currentName = layoutNames.indexOf(name) >= 0 ? name : "默认"
        storedCurrentName = currentName
        return currentName === "默认" ? ({}) : layouts[currentName]
    }

    function saveCurrent(positions) {
        if (currentName === "默认")
            return false
        var next = Object.assign({}, layouts)
        next[currentName] = normalizeLayout(positions)
        layouts = next
        storeToSettings()
        return true
    }

    function saveAs(name, positions) {
        var cleanName = String(name || "").trim()
        if (!cleanName || cleanName === "默认" || layoutNames.indexOf(cleanName) >= 0)
            return false
        var next = Object.assign({}, layouts)
        next[cleanName] = normalizeLayout(positions)
        layouts = next
        refreshNames()
        currentName = cleanName
        storedCurrentName = cleanName
        storeToSettings()
        return true
    }

    function storeToSettings() {
        storedLayoutsJson = JSON.stringify(layouts)
        storedCurrentName = currentName
    }

    function normalizeLayout(value) {
        var clean = {}
        if (!value || typeof value !== "object" || Array.isArray(value))
            return clean

        Object.keys(value).forEach(function(key) {
            const state = value[key]
            if (!state || !Number.isFinite(state.x) || !Number.isFinite(state.y))
                return
            const scale = Number.isFinite(state.scale)
                    ? Math.max(0.75, Math.min(1.5, state.scale)) : 1
            const visible = typeof state.visible === "boolean" ? state.visible : true
            clean[key] = { x: state.x, y: state.y, scale: scale, visible: visible }
            // Optional coordinate basis. Legacy layouts keep their original
            // pixels; the scene supplies a session-local basis when selected.
            if (Number.isFinite(state.stageWidth) && state.stageWidth > 0
                    && Number.isFinite(state.stageHeight) && state.stageHeight > 0) {
                clean[key].stageWidth = state.stageWidth
                clean[key].stageHeight = state.stageHeight
                clean[key].nodeWidth = Number.isFinite(state.nodeWidth) && state.nodeWidth > 0
                    ? state.nodeWidth : 0
                clean[key].nodeHeight = Number.isFinite(state.nodeHeight) && state.nodeHeight > 0
                    ? state.nodeHeight : 0
            }
        })
        return clean
    }
}
