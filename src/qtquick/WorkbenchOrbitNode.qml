import QtQuick

Item {
    id: node

    default property alias contentData: visualRoot.data

    property real stageWidth: 0
    property real stageHeight: 0
    property real gridSize: 16
    property real layoutScale: 1
    property real minimumScale: 0.75
    property real maximumScale: 1.5
    property bool layoutVisible: true
    property bool initialVisible: true
    property real initialX: 0
    property real initialY: 0
    // A containing scene may project all nodes together to avoid collisions.
    property bool managedResponsiveLayout: false
    property bool restoreSavedPosition: false
    property real savedX: 0
    property real savedY: 0
    property bool editMode: false
    property var occupiedRects: []
    property real floatOffsetY: 0
    property bool dragging: dragHandler.active
    property string dropFeedback: ""

    property real layoutX: 0
    property real layoutY: 0
    property real dragStartX: 0
    property real dragStartY: 0
    property real lastAvailableWidth: 0
    property real lastAvailableHeight: 0

    signal positionCommitted(real x, real y)

    x: layoutX
    y: layoutY + (editMode ? 0 : floatOffsetY)
    focus: editMode
    activeFocusOnTab: editMode
    Accessible.role: Accessible.ListItem
    Accessible.name: "可移动的生态节点"
    Accessible.description: editMode ? "编辑布局：使用方向键移动，或拖拽后按网格吸附" : "生态管理器节点"
    visible: layoutVisible

    Component.onCompleted: {
        layoutVisible = initialVisible
        layoutX = restoreSavedPosition ? savedX : initialX
        layoutY = restoreSavedPosition ? savedY : initialY
        lastAvailableWidth = Math.max(0, stageWidth - width)
        lastAvailableHeight = Math.max(0, stageHeight - height)
        clampLayout()
    }

    onStageWidthChanged: updateResponsiveBounds()
    onStageHeightChanged: updateResponsiveBounds()
    onInitialXChanged: updateResponsiveBounds()
    onInitialYChanged: updateResponsiveBounds()
    onWidthChanged: updateResponsiveBounds()
    onHeightChanged: updateResponsiveBounds()
    onRestoreSavedPositionChanged: applySavedPosition()
    onSavedXChanged: applySavedPosition()
    onSavedYChanged: applySavedPosition()
    onInitialVisibleChanged: {
        if (restoreSavedPosition)
            layoutVisible = initialVisible
    }

    function applySavedPosition() {
        if (managedResponsiveLayout || !restoreSavedPosition)
            return
        layoutX = savedX
        layoutY = savedY
        clampLayout()
    }

    function updateResponsiveBounds() {
        if (managedResponsiveLayout)
            return
        var nextAvailableWidth = Math.max(0, stageWidth - width)
        var nextAvailableHeight = Math.max(0, stageHeight - height)
        if (restoreSavedPosition && gridSize > 0) {
            if (lastAvailableWidth > 0 && nextAvailableWidth >= 0)
                layoutX = Math.round((layoutX / lastAvailableWidth * nextAvailableWidth) / gridSize) * gridSize
            if (lastAvailableHeight > 0 && nextAvailableHeight >= 0)
                layoutY = Math.round((layoutY / lastAvailableHeight * nextAvailableHeight) / gridSize) * gridSize
        } else if (!editMode) {
            layoutX = initialX
            layoutY = initialY
        }
        lastAvailableWidth = nextAvailableWidth
        lastAvailableHeight = nextAvailableHeight
        clampLayout()
    }

    function maxGridX() {
        return Math.max(0, Math.floor(Math.max(0, stageWidth - width) / gridSize) * gridSize)
    }

    function maxGridY() {
        return Math.max(0, Math.floor(Math.max(0, stageHeight - height) / gridSize) * gridSize)
    }

    function clampLayout() {
        if (gridSize <= 0)
            return
        layoutX = Math.min(maxGridX(), Math.max(0, layoutX))
        layoutY = Math.min(maxGridY(), Math.max(0, layoutY))
    }

    function setLayoutScale(value) {
        if (!Number.isFinite(value))
            return
        layoutScale = Math.max(minimumScale, Math.min(maximumScale, value))
        clampLayout()
    }

    function resizeInGrid(value) {
        if (!Number.isFinite(value))
            return false
        const previousScale = layoutScale
        const previousX = layoutX
        const previousY = layoutY
        setLayoutScale(value)
        const position = width <= stageWidth && height <= stageHeight
            ? layoutVisible ? nearestFreePosition(previousX, previousY)
                            : { x: layoutX, y: layoutY }
            : null
        if (!position) {
            setLayoutScale(previousScale)
            layoutX = previousX
            layoutY = previousY
            dropFeedback = "rejected"
            feedbackTimer.restart()
            return false
        }
        layoutX = position.x
        layoutY = position.y
        dropFeedback = position.x === previousX && position.y === previousY
            ? "placed" : "adjusted"
        feedbackTimer.restart()
        positionCommitted(layoutX, layoutY)
        return true
    }

    function overlaps(candidate, other) {
        var gap = gridSize / 2
        return candidate.x < other.x + other.width + gap
                && candidate.x + width + gap > other.x
                && candidate.y < other.y + other.height + gap
                && candidate.y + height + gap > other.y
    }

    function isFree(candidate) {
        for (var i = 0; i < occupiedRects.length; ++i) {
            if (overlaps(candidate, occupiedRects[i]))
                return false
        }
        return true
    }

    function nearestFreePosition(requestedX, requestedY) {
        var requested = {
            x: Math.min(maxGridX(), Math.max(0, Math.round(requestedX / gridSize) * gridSize)),
            y: Math.min(maxGridY(), Math.max(0, Math.round(requestedY / gridSize) * gridSize))
        }
        if (isFree(requested))
            return requested

        var startColumn = Math.round(requested.x / gridSize)
        var startRow = Math.round(requested.y / gridSize)
        var columns = Math.floor(maxGridX() / gridSize)
        var rows = Math.floor(maxGridY() / gridSize)
        var maxDistance = columns + rows
        for (var distance = 1; distance <= maxDistance; ++distance) {
            for (var row = 0; row <= rows; ++row) {
                for (var column = 0; column <= columns; ++column) {
                    if (Math.abs(column - startColumn) + Math.abs(row - startRow) !== distance)
                        continue
                    var candidate = { x: column * gridSize, y: row * gridSize }
                    if (isFree(candidate))
                        return candidate
                }
            }
        }
        return null
    }

    function commitDrop(requestedX, requestedY) {
        var result = nearestFreePosition(requestedX, requestedY)
        if (!result) {
            layoutX = dragStartX
            layoutY = dragStartY
            dropFeedback = "rejected"
        } else {
            layoutX = result.x
            layoutY = result.y
            dropFeedback = result.x === requestedX && result.y === requestedY ? "placed" : "adjusted"
            positionCommitted(layoutX, layoutY)
        }
        feedbackTimer.restart()
    }

    function restoreInitialPosition() {
        layoutScale = 1
        layoutVisible = true
        layoutX = initialX
        layoutY = initialY
        clampLayout()
    }

    Keys.onPressed: event => {
        if (!editMode || gridSize <= 0) {
            event.accepted = false
            return
        }
        var nextX = layoutX
        var nextY = layoutY
        switch (event.key) {
        case Qt.Key_Left: nextX -= gridSize; break
        case Qt.Key_Right: nextX += gridSize; break
        case Qt.Key_Up: nextY -= gridSize; break
        case Qt.Key_Down: nextY += gridSize; break
        default:
            event.accepted = false
            return
        }
        // Defaults can sit on a fractional viewport edge beyond the last
        // full grid cell. An outward key must not snap backwards or search
        // for an unrelated free position in another row.
        const gridX = Math.min(maxGridX(), Math.max(0, Math.round(nextX / gridSize) * gridSize))
        const gridY = Math.min(maxGridY(), Math.max(0, Math.round(nextY / gridSize) * gridSize))
        const blocked = event.key === Qt.Key_Left ? gridX >= layoutX
            : event.key === Qt.Key_Right ? gridX <= layoutX
            : event.key === Qt.Key_Up ? gridY >= layoutY : gridY <= layoutY
        if (blocked) {
            event.accepted = true
            return
        }
        dragStartX = layoutX
        dragStartY = layoutY
        commitDrop(nextX, nextY)
        event.accepted = true
    }

    Item {
        id: visualRoot
        anchors.fill: parent
    }

    DragHandler {
        id: dragHandler
        target: null
        enabled: node.editMode
        cursorShape: active ? Qt.ClosedHandCursor : node.editMode ? Qt.OpenHandCursor : Qt.ArrowCursor

        onActiveChanged: {
            if (active) {
                node.dragStartX = node.layoutX
                node.dragStartY = node.layoutY
                node.forceActiveFocus()
            } else if (node.editMode) {
                node.commitDrop(node.layoutX, node.layoutY)
            }
        }

        onTranslationChanged: {
            if (!active)
                return
            node.layoutX = Math.min(node.maxGridX(), Math.max(0, node.dragStartX + translation.x))
            node.layoutY = Math.min(node.maxGridY(), Math.max(0, node.dragStartY + translation.y))
        }
    }

    Timer {
        id: feedbackTimer
        interval: 420
        repeat: false
        onTriggered: node.dropFeedback = ""
    }
}
