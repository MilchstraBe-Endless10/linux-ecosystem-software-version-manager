import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: page
    objectName: "agentCliPage"

    property var records: []
    property string inventoryCountLabel: "未知"
    property var sourceEvidenceItems: []
    property string scanStatus: ""
    property string pathContextLabel: ""
    property var appIconSource: function(record) { return "" }
    readonly property url packageFallbackIcon: Qt.resolvedUrl("assets/logos/software-package-fallback.svg")
    property string selectedInstanceId: ""
    property string channelRequestFeedback: ""
    property string planMessage: ""
    property var activePlan: ({})
    property Component metricGlyph
    property bool reducedMotion: false
    property bool sceneRunning: false
    property bool lowEffects: false
    property bool darkMode: false
    property color nightSurface: "#172542"
    property color nightInset: "#293959"
    property color ink: "#13235f"
    property color mutedInk: "#6374a0"
    property color indigo: "#5852ef"
    property color violet: "#8c5bff"
    property color cyan: "#72ddf8"
    property color mint: "#16b77e"
    property color line: (page.darkMode ? page.nightInset : "#cdd6f2")
    property string filterText: ""
    property string filterCategory: ""
    property string filterManager: ""
    property string activeTab: "overview"
    property real tabOpacity: 1
    property bool autoUpdateEnabled: false
    property string autoUpdateStatus: ""
    property bool autoUpdateBusy: false
    property bool autoUpdatePaused: false
    property var updateRecords: []

    signal selectInstanceRequested(string instanceId)
    signal planRequested(string manager, string instanceId)
    signal updateInstanceRequested(string instanceId)

    readonly property bool narrow: width < 780
    readonly property bool shortMetrics: width < 950
    property bool narrowDetailOpen: false
    readonly property var selectedCommand: (selectedRecord.commands || [])[0] || ({})
    readonly property var visibleTopologyInstances: relatedInstances.slice(0, 3)
    readonly property int versionColumnWidth: agentCliPageList.width < 430 ? 57 : 78
    readonly property int stateColumnWidth: agentCliPageList.width < 430 ? 68 : 88
    readonly property var selectedRecord: recordForId(selectedInstanceId)
    readonly property var filteredRows: {
        const needle = filterText.trim().toLocaleLowerCase()
        return records.filter(function(record) {
            if (filterCategory.length > 0 && record.category !== filterCategory)
                return false
            if (filterManager.length > 0 && record.manager !== filterManager)
                return false
            if (needle.length === 0)
                return true
            const values = [record.displayName, record.manager, record.managerPackageId,
                            record.instanceId, record.managerInstallRoot]
            const commands = record.commands || []
            for (let i = 0; i < commands.length; ++i)
                values.push(commands[i].command, commands[i].resolvedPath,
                            commands[i].canonicalTarget)
            for (let j = 0; j < values.length; ++j) {
                if (String(values[j] || "").toLocaleLowerCase().indexOf(needle) >= 0)
                    return true
            }
            return false
        })
    }
    readonly property var metricRows: [
        { title: "安装实例", value: inventoryCountLabel, icon: "instances" },
        { title: "管理器", value: observedCount(distinctCount("manager")), icon: "managers" },
        { title: "已观察命令", value: observedCount(commandCount("all")), icon: "commands" },
        { title: "多实例软件", value: observedCount(multipleInstallCount()), icon: "multi" },
        { title: "PATH 冲突 / 待核实", value: observedCount(commandCount("issues")), icon: "path" }
    ]
    readonly property var categoryOptions: filterValues("category", "全部分类")
    readonly property var managerOptions: filterValues("manager", "全部管理器")
    readonly property var relatedInstances: {
        if (!selectedRecord.instanceId || !selectedRecord.softwareId)
            return []
        return records.filter(function(record) {
            return record.softwareId === selectedRecord.softwareId
        })
    }
    readonly property var currentQueryEvidence:
        evidenceForRole("current_update_query_source")
    readonly property var managerEvidence:
        evidenceForRole("manager_metadata_affiliation")
    readonly property var historyEvidence:
        evidenceForRole("historical_install_source")
    readonly property bool planAvailable:
        (selectedRecord.manager === "flatpak"
            && typeof softwareModel.generateFlatpakUpdatePlanForSelectedInstance === "function")
        || (selectedRecord.manager === "pipx"
            && typeof softwareModel.generatePipxUpdatePlanForSelectedInstance === "function")
        || (selectedRecord.manager === "npm"
            && typeof softwareModel.generateNpmGlobalUpdatePlanForSelectedInstance === "function")

    function focusSearch() {
        narrowDetailOpen = false
        Qt.callLater(function() {
            agentCliSearchField.forceActiveFocus()
            agentCliSearchField.selectAll()
        })
    }

    function observedCount(count) {
        return inventoryCountLabel === "未知" && records.length === 0 ? "未知" : String(count)
    }

    function multipleInstallCount() {
        const counts = new Map()
        for (const record of records) {
            if (record.softwareId)
                counts.set(record.softwareId, (counts.get(record.softwareId) || 0) + 1)
        }
        return Array.from(counts.values()).filter(count => count > 1).length
    }

    function candidateState(record) {
        switch (record.candidateStatus) {
        case "candidate": return record.candidateVersion ? "已观察候选" : "候选信息不全"
        case "up_to_date": return "所查渠道无更新"
        case "no_candidate": return "未发现候选"
        case "observed_revision_matches": return "观测修订一致"
        case "unavailable": return "检查不可用"
        case "cancelled": return "检查已取消"
        default: return record.candidateVersion ? "候选待核实" : "未检查"
        }
    }

    function publisherReleaseText(record) {
        switch (record.publisherReleaseState) {
        case "running": return "正在读取 GitHub 发布页"
        case "proxy_invalid": return "代理配置损坏，请在设置中重新保存"
        case "blocked": return "GitHub 拒绝或限制了本次读取"
        case "unavailable": return "本次未取得可核验的发行标签"
        default: return record.upstreamLatestVersion || "未检查"
        }
    }

    function recordForId(instanceId) {
        for (let i = 0; i < records.length; ++i) {
            if (records[i].instanceId === instanceId)
                return records[i]
        }
        return ({})
    }

    function filterValues(field, allLabel) {
        const seen = ({})
        const values = [allLabel]
        for (let i = 0; i < records.length; ++i) {
            const value = String(records[i][field] || "").trim()
            if (value.length > 0 && !seen[value]) {
                seen[value] = true
                values.push(value)
            }
        }
        return values
    }

    function distinctCount(field) {
        const seen = ({})
        for (let i = 0; i < records.length; ++i) {
            const value = String(records[i][field] || "").trim()
            if (value.length > 0)
                seen[value] = true
        }
        return Object.keys(seen).length
    }

    function commandCount(kind) {
        var count = 0
        for (let i = 0; i < records.length; ++i) {
            const commands = records[i].commands || []
            for (let j = 0; j < commands.length; ++j) {
                if (kind === "all" || commands[j].conflict || !commands[j].searchComplete)
                    ++count
            }
        }
        return count
    }

    function evidenceForRole(role) {
        if (!selectedRecord.instanceId)
            return []
        return sourceEvidenceItems.filter(function(item) {
            return item.role === role
                && (item.instanceIds || []).indexOf(selectedRecord.instanceId) >= 0
        })
    }

    function pathStateLabel(command) {
        if (command.pathState === "hit")
            return "首个 PATH 命中"
        if (command.pathState === "not_on_path")
            return "当前 PATH 未命中"
        if (command.pathState === "uncertain")
            return "PATH 顺序待核实"
        return "PATH 上下文未知"
    }

    function tabHelp(key) {
        switch (key) {
        case "overview":
            return "概览：这个实例的版本、候选、上游发行、命令入口与运行时证据。"
        case "topology":
            return "安装拓扑：这个软件身份对应哪些安装实例、命令入口和 PATH 命中；连线只表示归属关系，不代表依赖或调用。"
        case "path":
            return "PATH 与运行时：在 GUI 进程的 PATH 里输入命令时，实际会执行哪个文件、属于哪个实例、有没有同名冲突。"
        case "source":
            return "来源与信任：本次候选查询来源、管理器归属和历史安装来源分开核对。"
        case "plan":
            return "只读更新计划：把当前快照里的版本、来源、依赖和脚本影响投影成计划；不联网、不授权、不执行。真正执行用「立即更新此实例」或 AI Agent CLI 自动更新。"
        }
        return ""
    }

    function shortInstanceLabel(instanceId) {
        const record = recordForId(instanceId)
        if (!record.instanceId)
            return "未知实例"
        return (record.displayName || record.managerPackageId || "实例")
            + " · " + (record.manager || "管理器未知")
            + " · " + (record.scope || "范围未知")
    }

    function ownerLabels(ownerInstanceIds) {
        const labels = []
        const ids = ownerInstanceIds || []
        for (let i = 0; i < ids.length; ++i) {
            const label = shortInstanceLabel(ids[i])
            if (labels.indexOf(label) < 0)
                labels.push(label)
        }
        return labels.join("、")
    }

    function planCandidateText(record) {
        const current = record.installedVersion || "未知"
        if (record.candidateStatus === "candidate" && record.candidateVersion)
            return current + " → " + record.candidateVersion
        if (record.candidateStatus === "up_to_date" || record.candidateStatus === "no_candidate"
                || record.candidateStatus === "observed_revision_matches")
            return current + " → 已是最新（无更新候选）"
        if (record.candidateStatus === "unavailable")
            return current + " → 检查不可用"
        if (record.candidateStatus === "cancelled")
            return current + " → 检查已取消"
        return current + " → 尚未检查"
    }

    function runtimeDerivedHint(record) {
        const association = record.runtimeAssociation || ""
        if (association.length > 0 && association.indexOf("未从本次安装清单证明") < 0)
            return ""
        const root = record.managerInstallRoot || ""
        const mise = root.match(/\/mise\/installs\/([^/]+)\/([^/]+)\//)
        if (mise)
            return "路径推断：运行时 " + mise[1] + " " + mise[2] + "（来自 mise 安装根路径；未执行运行时探测）"
        if (root.indexOf("/pipx/venvs/") >= 0)
            return "路径推断：Python 虚拟环境（pipx venv；未执行运行时探测）"
        if (root.indexOf("/uv/tools/") >= 0)
            return "路径推断：Python 工具环境（uv tool；未执行运行时探测）"
        return ""
    }

    function planDetailLines(plan) {
        if (!plan || !plan.state || plan.state === "not_generated"
                || plan.state === "no_instance_selected" || plan.state === "not_available")
            return []
        const lines = []
        if (plan.packageName) lines.push("包名：" + plan.packageName + (plan.scope ? " · " + plan.scope : ""))
        if (plan.installRoot) lines.push("安装根：" + plan.installRoot)
        if (plan.currentVersion || plan.targetVersion) {
            const target = plan.targetVersion && plan.targetVersion !== "未知" ? plan.targetVersion
                : (plan.stateLabel === "当前已是渠道最新" ? "无更新候选（已是渠道最新）" : "未知")
            lines.push("版本：" + (plan.currentVersion || "未知") + " → " + target)
        }
        if (plan.versionConstraint) lines.push("版本约束 / pin：" + plan.versionConstraint)
        if (plan.queryRegistry || plan.targetChannel)
            lines.push("查询渠道：" + (plan.queryRegistry || "未记录")
                + (plan.targetChannel ? " · " + plan.targetChannel : "")
                + (plan.checkedAtUtc ? " · " + plan.checkedAtUtc : ""))
        if (plan.ref) lines.push("ref：" + plan.ref + (plan.remote ? " · remote " + plan.remote : ""))
        if (plan.historicalInstallSource) lines.push("历史安装来源：" + plan.historicalInstallSource)
        if (plan.dependencyImpact) lines.push("依赖影响：" + plan.dependencyImpact)
        if (plan.scriptImpact) lines.push("脚本影响：" + plan.scriptImpact)
        if (plan.affectedItems) lines.push("完整变更范围：" + plan.affectedItems)
        if (plan.downloadSizeState) lines.push("下载量：" + plan.downloadSizeState
            + (plan.downloadSize ? " · " + plan.downloadSize : ""))
        if (plan.runtimeImpactState) lines.push("Runtime 影响：" + plan.runtimeImpactState)
        if (plan.permissionImpactState) lines.push("权限影响：" + plan.permissionImpactState)
        if (plan.pinState) lines.push("pin 状态：" + plan.pinState)
        if (plan.executionEligibility) lines.push("执行资格：" + plan.executionEligibility)
        return lines
    }

    function chooseInstance(instanceId) {
        if (!instanceId)
            return
        if (selectedInstanceId !== instanceId) {
            selectInstanceRequested(instanceId)
            activeTab = "overview"
        }
        if (narrow) {
            narrowDetailOpen = true
            Qt.callLater(function() { detailsBackButton.forceActiveFocus() })
        }
    }

    function returnToInstances() {
        narrowDetailOpen = false
        Qt.callLater(function() {
            const index = filteredRows.findIndex(record => record.instanceId === selectedInstanceId)
            if (index >= 0) {
                agentCliPageList.currentIndex = index
                agentCliPageList.positionViewAtIndex(index, ListView.Contain)
            }
            agentCliPageList.forceActiveFocus()
        })
    }

    function selectVisibleFallback() {
        if (!visible)
            return
        if (filteredRows.length === 0) {
            if (selectedInstanceId.length > 0)
                selectInstanceRequested("")
            narrowDetailOpen = false
            return
        }
        if (filteredRows.length > 0
                && filteredRows.every(function(record) {
                    return record.instanceId !== selectedInstanceId
                }))
            selectInstanceRequested(filteredRows[0].instanceId || "")
    }

    onRecordsChanged: Qt.callLater(selectVisibleFallback)
    onSelectedInstanceIdChanged: channelRequestFeedback = ""
    onVisibleChanged: if (visible) Qt.callLater(selectVisibleFallback)
    onFilterTextChanged: Qt.callLater(selectVisibleFallback)
    onFilterCategoryChanged: Qt.callLater(selectVisibleFallback)
    onFilterManagerChanged: Qt.callLater(selectVisibleFallback)

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Rectangle {
            objectName: "agentCliStatusCard"
            Layout.fillWidth: true
            Layout.preferredHeight: statusContent.implicitHeight + 12
            visible: !page.narrow || !page.narrowDetailOpen
            radius: 14
            gradient: Gradient {
                GradientStop { position: 0; color: (page.darkMode ? page.nightSurface : "#e9ffffff") }
                GradientStop { position: 1; color: (page.darkMode ? page.nightSurface : "#d9f4ffff") }
            }
            border.color: "#b9d5f2"
            RowLayout {
                id: statusContent
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                spacing: 10
                Rectangle {
                    Layout.preferredWidth: page.width < 950 ? 25 : 34
                    Layout.preferredHeight: width
                    radius: 12
                    color: (page.darkMode ? page.nightInset : "#e6e8ff")
                    border.color: (page.darkMode ? page.nightInset : "#c6caf7")
                    Text {
                        anchors.centerIn: parent
                        text: "›_"
                        color: page.indigo
                        font.pixelSize: 18
                        font.bold: true
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Text {
                        objectName: "agentCliStatusText"
                        visible: page.width >= 950
                        Layout.fillWidth: true
                        text: scanStatus || "等待 Core 快照"
                        color: page.ink
                        font.pixelSize: 12
                        font.bold: true
                        elide: Text.ElideRight
                    }
                    Text {
                        objectName: "agentCliPathContextLabel"
                        Layout.fillWidth: true
                        text: pathContextLabel || "PATH 上下文未知"
                        color: page.mutedInk
                        font.pixelSize: 10
                        elide: Text.ElideRight
                    }
                }
                Rectangle {
                    Layout.preferredWidth: 8
                    Layout.preferredHeight: 8
                    radius: 4
                    color: records.length > 0 ? page.indigo : page.cyan
                    opacity: records.length > 0 ? 1 : 0.72
                    SequentialAnimation on opacity {
                        running: page.sceneRunning && !page.reducedMotion
                        loops: Animation.Infinite
                        NumberAnimation { from: 0.68; to: 1; duration: 1300; easing.type: Easing.InOutSine }
                        NumberAnimation { from: 1; to: 0.68; duration: 1300; easing.type: Easing.InOutSine }
                    }
                }
            }
        }

        GridLayout {
            id: agentMetrics
            objectName: "agentCliMetrics"
            Layout.fillWidth: true
            visible: !page.narrow || !page.narrowDetailOpen
            columns: page.narrow ? 3 : 5
            columnSpacing: 7
            rowSpacing: 6
            Repeater {
                model: page.narrow ? [page.metricRows[0], page.metricRows[1], page.metricRows[4]] : page.metricRows
                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredHeight: page.shortMetrics ? 43 : 58
                    radius: 13
                    gradient: Gradient {
                        GradientStop { position: 0; color: (page.darkMode ? page.nightSurface : "#f7faff") }
                        GradientStop { position: 1; color: index % 2 ? (page.darkMode ? page.nightSurface : "#efedff") : (page.darkMode ? page.nightSurface : "#ecf6ff") }
                    }
                    border.color: (page.darkMode ? page.nightInset : "#d4def5")
                    Accessible.name: modelData.title + " " + modelData.value
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 9
                        anchors.rightMargin: 8
                        spacing: 8
                        Rectangle {
                            Layout.preferredWidth: page.narrow ? 25 : 34
                            Layout.preferredHeight: width
                            radius: width / 2
                            color: index % 2 ? (page.darkMode ? page.nightInset : "#e9deff") : (page.darkMode ? page.nightInset : "#deebff")
                            Loader {
                                objectName: "agentCliMetricGlyph_" + index
                                anchors.centerIn: parent
                                width: page.narrow ? 17 : 22
                                height: width
                                readonly property string glyphPage: modelData.icon
                                sourceComponent: page.metricGlyph
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Text {
                                Layout.fillWidth: true
                                text: String(modelData.value)
                                color: page.ink
                                font.pixelSize: page.shortMetrics ? 17 : 22
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.fillWidth: true
                                text: modelData.title
                                color: page.mutedInk
                                font.pixelSize: page.shortMetrics ? 10 : 11
                                elide: Text.ElideRight
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            objectName: "agentCliAutoUpdateBanner"
            Layout.fillWidth: true
            Layout.preferredHeight: autoUpdateBannerContent.implicitHeight + 12
            visible: !page.narrow || !page.narrowDetailOpen
            radius: 12
            color: (page.darkMode ? page.nightSurface : "#f3f6ff")
            border.color: page.line
            RowLayout {
                id: autoUpdateBannerContent
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                anchors.topMargin: 6
                anchors.bottomMargin: 6
                spacing: 8
                Text {
                    objectName: "agentCliAutoUpdateBannerState"
                    text: page.autoUpdateEnabled ? "自动更新：已开启" : "自动更新：已关闭"
                    color: page.autoUpdateEnabled ? page.indigo : page.mutedInk
                    font.pixelSize: 11
                    font.bold: true
                }
                Text {
                    objectName: "agentCliAutoUpdateBannerStatus"
                    Layout.fillWidth: true
                    text: page.autoUpdateStatus || "等待检查结果"
                    color: page.mutedInk
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
                Button {
                    objectName: "agentCliUpdateSelectedButton"
                    visible: !!page.selectedRecord.instanceId
                        && page.selectedRecord.candidateStatus === "candidate"
                        && typeof softwareModel.updateAgentCliInstanceNow === "function"
                    enabled: !page.autoUpdateBusy
                    text: page.autoUpdateBusy
                        ? (page.autoUpdatePaused ? "等待派发…" : "更新中…") : "立即更新此实例"
                    onClicked: page.updateInstanceRequested(page.selectedRecord.instanceId)
                    background: Rectangle {
                        radius: 9
                        color: parent.enabled ? (page.darkMode ? page.nightInset : "#e5e8ff") : "transparent"
                        border.color: parent.enabled ? "#a8aef5" : page.line
                    }
                    contentItem: Text {
                        text: parent.text
                        color: parent.enabled ? page.indigo : page.mutedInk
                        font.pixelSize: 10
                        font.bold: true
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }

        GridLayout {
            id: agentCliWorkspaceGrid
            objectName: "agentCliWorkspaceGrid"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            columns: page.narrow ? 1 : 2
            columnSpacing: 10
            rowSpacing: 8

            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: page.narrow ? 0 : 325
                Layout.preferredWidth: page.narrow ? page.width : page.width * 0.46
                visible: !page.narrow || !page.narrowDetailOpen
                Rectangle {
                    anchors.fill: parent
                    radius: 16
                    color: (page.darkMode ? page.nightSurface : "#f6f8ff")
                    border.color: page.line
                }
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 5
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        TextField {
                            id: agentCliSearchField
                            objectName: "agentCliSearchField"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 92
                            Layout.preferredHeight: 38
                            placeholderText: "搜索工具、包名、命令或路径…"
                            leftPadding: 12
                            rightPadding: 12
                            font.pixelSize: 11
                            color: page.ink
                            onTextChanged: page.filterText = text
                            background: Rectangle {
                                radius: 10
                                color: agentCliSearchField.activeFocus ? (page.darkMode ? page.nightSurface : "#ffffff") : (page.darkMode ? page.nightSurface : "#ecffffff")
                                border.width: agentCliSearchField.activeFocus ? 2 : 1
                                border.color: agentCliSearchField.activeFocus ? page.indigo : page.line
                                Behavior on border.color { ColorAnimation { duration: page.reducedMotion ? 0 : 140 } }
                            }
                        }
                        ComboBox {
                            id: agentCliCategoryFilter
                            objectName: "agentCliCategoryFilter"
                            Layout.preferredWidth: 105
                            Layout.preferredHeight: 38
                            model: page.categoryOptions
                            currentIndex: Math.max(0, page.categoryOptions.indexOf(
                                page.filterCategory.length > 0 ? page.filterCategory : "全部分类"))
                            onActivated: page.filterCategory = currentIndex === 0 ? "" : currentText
                            font.pixelSize: 10
                            background: Rectangle {
                                radius: 10
                                color: agentCliCategoryFilter.activeFocus ? (page.darkMode ? page.nightSurface : "#ffffff") : (page.darkMode ? page.nightSurface : "#ecffffff")
                                border.color: agentCliCategoryFilter.activeFocus ? page.indigo : page.line
                            }
                        }
                        ComboBox {
                            id: agentCliManagerFilter
                            objectName: "agentCliManagerFilter"
                            Layout.preferredWidth: 116
                            Layout.preferredHeight: 38
                            model: page.managerOptions
                            currentIndex: Math.max(0, page.managerOptions.indexOf(
                                page.filterManager.length > 0 ? page.filterManager : "全部管理器"))
                            onActivated: page.filterManager = currentIndex === 0 ? "" : currentText
                            font.pixelSize: 10
                            background: Rectangle {
                                radius: 10
                                color: agentCliManagerFilter.activeFocus ? (page.darkMode ? page.nightSurface : "#ffffff") : (page.darkMode ? page.nightSurface : "#ecffffff")
                                border.color: agentCliManagerFilter.activeFocus ? page.indigo : page.line
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 10
                        Layout.rightMargin: 8
                        spacing: 9
                        Text {
                            Layout.fillWidth: true
                            text: "软件 / 工具"
                            color: page.mutedInk
                            font.pixelSize: 11
                            font.bold: true
                        }
                        Text { Layout.preferredWidth: page.versionColumnWidth; text: "安装版本"; color: page.mutedInk; font.pixelSize: 11 }
                        Text { Layout.preferredWidth: page.stateColumnWidth; text: "检查状态"; color: page.mutedInk; font.pixelSize: 11 }
                    }
                    ListView {
                        id: agentCliPageList
                        reuseItems: true
                        objectName: "agentCliPageList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: page.filteredRows.length > 0
                        clip: true
                        spacing: 6
                        model: page.filteredRows
                        keyNavigationEnabled: true
                        activeFocusOnTab: visible
                        focus: page.visible && visible
                        Keys.onReturnPressed: if (currentItem) page.chooseInstance(currentItem.instanceId)
                        Keys.onEnterPressed: if (currentItem) page.chooseInstance(currentItem.instanceId)
                        Keys.onSpacePressed: if (currentItem) page.chooseInstance(currentItem.instanceId)
                        ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                        onCountChanged: Qt.callLater(page.selectVisibleFallback)

                        delegate: Rectangle {
                            id: agentCliRow
                            required property var modelData
                            required property int index
                            readonly property string instanceId: modelData.instanceId || ""
                            objectName: "agentCliRow_" + instanceId
                            width: agentCliPageList.width
                            height: page.narrow ? 52 : 55
                            radius: 11
                            property bool rowHovered: false
                            ListView.onPooled: rowHovered = false
                            color: page.selectedInstanceId === instanceId
                                ? (page.darkMode ? page.nightInset : "#e9e6ff") : rowHovered ? (page.darkMode ? page.nightSurface : "#f7fbff") : (page.darkMode ? page.nightSurface : "#f8f9ff")
                            readonly property bool keyboardCurrent: ListView.isCurrentItem && agentCliPageList.activeFocus
                            border.width: keyboardCurrent ? 2 : 1
                            border.color: keyboardCurrent ? page.indigo
                                : page.selectedInstanceId === instanceId ? "#a49bee" : (page.darkMode ? page.nightInset : "#dbe2f6")
                            scale: rowHovered && !page.reducedMotion ? 1.006 : 1
                            Behavior on color { ColorAnimation { duration: page.reducedMotion ? 0 : 140 } }
                            Behavior on border.color { ColorAnimation { duration: page.reducedMotion ? 0 : 140 } }
                            Behavior on scale { NumberAnimation { duration: page.reducedMotion ? 0 : 170; easing.type: Easing.OutCubic } }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 8
                                anchors.rightMargin: 8
                                spacing: 9
                                Rectangle {
                                    Layout.preferredWidth: 34
                                    Layout.preferredHeight: 34
                                    radius: 12
                                    color: (page.darkMode ? page.nightSurface : "#ffffff")
                                    border.color: (page.darkMode ? page.nightInset : "#d6ddf6")
                                    Image {
                                        id: rowAppIcon
                                        sourceSize.width: source.toString().endsWith(".svg") ? 96 : -1
                                        anchors.fill: parent
                                        anchors.margins: 5
                                        source: page.appIconSource(agentCliRow.modelData)
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        mipmap: true
                                        visible: status === Image.Ready
                                    }
                                    Image {
                                        anchors.fill: parent
                                        anchors.margins: 5
                                        source: page.packageFallbackIcon
                                        fillMode: Image.PreserveAspectFit
                                        visible: rowAppIcon.status !== Image.Ready
                                        Accessible.name: "通用软件包图标；未提供专属图标"
                                    }
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 1
                                    Text {
                                        Layout.fillWidth: true
                                        text: agentCliRow.modelData.displayName || "名称未知"
                                        textFormat: Text.PlainText
                                        color: page.ink
                                        font.pixelSize: 13
                                        font.bold: true
                                        fontSizeMode: Text.HorizontalFit
                                        minimumPixelSize: 11
                                        elide: Text.ElideRight
                                        ToolTip.visible: rowNameHover.hovered && truncated
                                        ToolTip.text: text
                                        HoverHandler { id: rowNameHover }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: (agentCliRow.modelData.manager || "管理器未知")
                                            + " · " + (agentCliRow.modelData.scope || "范围未知")
                                        textFormat: Text.PlainText
                                        color: page.mutedInk
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }
                                Text {
                                    Layout.preferredWidth: page.versionColumnWidth
                                    text: agentCliRow.modelData.installedVersion || "未知"
                                    textFormat: Text.PlainText
                                    color: page.ink
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideMiddle
                                    ToolTip.visible: rowVersionHover.hovered && truncated
                                    ToolTip.text: text
                                    HoverHandler { id: rowVersionHover }
                                }
                                Text {
                                    Layout.preferredWidth: page.stateColumnWidth
                                    text: page.candidateState(agentCliRow.modelData)
                                    color: agentCliRow.modelData.candidateStatus === "candidate" ? "#137b63" : page.mutedInk
                                    font.pixelSize: 10
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: agentCliRowMouseArea
                                objectName: "agentCliRowMouseArea_" + agentCliRow.instanceId
                                anchors.fill: parent
                                onClicked: {
                                    agentCliPageList.currentIndex = index
                                    page.chooseInstance(agentCliRow.instanceId)
                                    if (!page.narrow)
                                        agentCliPageList.forceActiveFocus()
                                }
                            }
                            HoverHandler { onHoveredChanged: agentCliRow.rowHovered = hovered }
                            Accessible.role: Accessible.ListItem
                            Accessible.name: (agentCliRow.modelData.displayName || "软件") + "，"
                                + (agentCliRow.modelData.manager || "管理器未知")
                            Accessible.onPressAction: page.chooseInstance(agentCliRow.instanceId)
                        }
                    }
                    Text {
                        objectName: "agentCliListEmpty"
                        visible: page.filteredRows.length === 0
                        Layout.fillHeight: true
                        Layout.fillWidth: true
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignHCenter
                        text: page.records.length ? "没有匹配的安装实例" : "暂无可展示的安装实例"
                        color: page.mutedInk
                        font.pixelSize: 13
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 3
                        text: "当前列表 " + page.filteredRows.length + " 条"
                        color: page.mutedInk
                        font.pixelSize: 10
                    }
                }
            }

            Rectangle {
                id: agentCliDetails
                objectName: "agentCliDetails"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: page.narrow ? 0 : 385
                Layout.preferredWidth: page.narrow ? page.width : page.width * 0.54
                visible: page.filteredRows.length > 0 && (!page.narrow || page.narrowDetailOpen)
                Keys.onEscapePressed: if (page.narrow) page.returnToInstances()
                radius: 18
                color: page.lowEffects ? (page.darkMode ? page.nightSurface : "#ffffff") : (page.darkMode ? page.nightSurface : "#e8ffffff")
                border.width: 1
                border.color: (page.darkMode ? page.nightInset : "#c5d1f1")
                clip: true
                Behavior on border.color { ColorAnimation { duration: page.reducedMotion ? 0 : 180 } }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: page.narrow ? 10 : 13
                    spacing: 7

                    Button {
                        id: detailsBackButton
                        objectName: "agentCliDetailsBack"
                        visible: page.narrow
                        Layout.alignment: Qt.AlignLeft
                        Layout.preferredHeight: 30
                        text: "‹ 返回实例列表"
                        onClicked: page.returnToInstances()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 9
                        Rectangle {
                            Layout.preferredWidth: page.narrow ? 38 : 46
                            Layout.preferredHeight: page.narrow ? 38 : 46
                            radius: 14
                            color: (page.darkMode ? page.nightSurface : "#f2efff")
                            border.color: (page.darkMode ? page.nightInset : "#d9d1ff")
                            Image {
                                anchors.fill: parent
                                anchors.margins: 5
                                id: detailAppIcon
                                sourceSize.width: source.toString().endsWith(".svg") ? 192 : -1
                                source: page.appIconSource(page.selectedRecord)
                                fillMode: Image.PreserveAspectFit
                                visible: status === Image.Ready
                            }
                            Image {
                                anchors.fill: parent
                                anchors.margins: 5
                                source: page.packageFallbackIcon
                                fillMode: Image.PreserveAspectFit
                                visible: detailAppIcon.status !== Image.Ready
                                Accessible.name: "通用软件包图标；未提供专属图标"
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text {
                                objectName: "agentCliDetailsTitle"
                                Layout.fillWidth: true
                                text: page.selectedRecord.instanceId
                                    ? page.selectedRecord.displayName : "选择一个安装实例"
                                color: page.ink
                                font.pixelSize: page.narrow ? 15 : 18
                                font.bold: true
                                elide: Text.ElideRight
                            }
                            Text {
                                objectName: "agentCliInstanceIdentity"
                                Layout.fillWidth: true
                                text: page.selectedRecord.instanceId
                                    ? "管理器 " + (page.selectedRecord.manager || "未知")
                                        + " · " + (page.selectedRecord.scope || "范围未知")
                                    : "选择一个 Core 安装实例"
                                textFormat: Text.PlainText
                                Accessible.description: page.selectedRecord.instanceId || ""
                                color: page.mutedInk
                                font.pixelSize: 11
                                elide: Text.ElideMiddle
                            }
                        }
                        Rectangle {
                            visible: !!page.selectedRecord.instanceId
                            Layout.preferredHeight: 25
                            Layout.preferredWidth: stateLabel.implicitWidth + 22
                            radius: 13
                            color: (page.selectedRecord.candidateVersion || "").length > 0
                                ? (page.darkMode ? page.nightInset : "#ddf8f0") : (page.darkMode ? page.nightSurface : "#edf1fb")
                            border.color: (page.selectedRecord.candidateVersion || "").length > 0
                                ? "#ace7d2" : (page.darkMode ? page.nightInset : "#d3dcef")
                            Text {
                                id: stateLabel
                                anchors.centerIn: parent
                                text: page.candidateState(page.selectedRecord)
                                color: (page.selectedRecord.candidateVersion || "").length > 0
                                    ? "#147c60" : page.mutedInk
                                font.pixelSize: 9
                                font.bold: true
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        Repeater {
                            model: [
                                { key: "overview", label: "概览" },
                                { key: "topology", label: "安装拓扑" },
                                { key: "path", label: "PATH 与运行时" },
                                { key: "source", label: "来源与信任" },
                                { key: "plan", label: "只读更新计划" }
                            ]
                            delegate: Button {
                                required property var modelData
                                objectName: "agentCliTab_" + modelData.key
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.preferredWidth: 1
                                Layout.preferredHeight: 33
                                text: modelData.key === "path" && agentCliDetails.width < 475
                                    ? "PATH / 运行" : modelData.label
                                Accessible.name: modelData.label
                                checkable: true
                                checked: page.activeTab === modelData.key
                                hoverEnabled: true
                                leftPadding: 2
                                rightPadding: 2
                                topPadding: 2
                                bottomPadding: 2
                                topInset: 0
                                bottomInset: 0
                                leftInset: 0
                                rightInset: 0
                                font.pixelSize: 11
                                onClicked: {
                                    page.activeTab = modelData.key
                                    if (!page.reducedMotion) {
                                        page.tabOpacity = 0.62
                                        tabFade.restart()
                                    }
                                }
                                background: Rectangle {
                                    radius: 9
                                    color: parent.checked ? (page.darkMode ? page.nightInset : "#e9e9ffff")
                                        : parent.hovered ? (page.darkMode ? page.nightSurface : "#f5f9ffff") : "transparent"
                                    border.width: parent.checked || parent.activeFocus ? 1 : 0
                                    border.color: parent.activeFocus ? page.cyan : (page.darkMode ? page.nightInset : "#c9c9f5")
                                    Behavior on color { ColorAnimation { duration: page.reducedMotion ? 0 : 130 } }
                                }
                                contentItem: Text {
                                    text: parent.text
                                    color: parent.checked ? page.indigo : page.mutedInk
                                    font.pixelSize: parent.font.pixelSize
                                    font.weight: parent.checked ? Font.DemiBold : Font.Normal
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 2
                        radius: 2
                        color: (page.darkMode ? page.nightInset : "#dce3f6")
                        Rectangle {
                            width: Math.max(42, parent.width / 5)
                            height: parent.height
                            radius: 2
                            x: page.activeTab === "overview" ? 0
                                : page.activeTab === "topology" ? parent.width * 0.2
                                : page.activeTab === "path" ? parent.width * 0.4
                                : page.activeTab === "source" ? parent.width * 0.6
                                : parent.width * 0.8
                            gradient: Gradient {
                                GradientStop { position: 0; color: page.violet }
                                GradientStop { position: 1; color: page.cyan }
                            }
                            Behavior on x { NumberAnimation { duration: page.reducedMotion ? 0 : 230; easing.type: Easing.OutCubic } }
                        }
                    }

                    Rectangle {
                        objectName: "agentCliTabHelp"
                        Layout.fillWidth: true
                        implicitHeight: tabHelpText.implicitHeight + 10
                        radius: 9
                        color: (page.darkMode ? page.nightSurface : "#f2f6ffff")
                        border.color: (page.darkMode ? page.nightInset : "#dbe4f7")
                        Text {
                            id: tabHelpText
                            objectName: "agentCliTabHelpText"
                            anchors.fill: parent
                            anchors.margins: 5
                            text: page.tabHelp(page.activeTab)
                            textFormat: Text.PlainText
                            color: page.mutedInk
                            font.pixelSize: 9
                            wrapMode: Text.WordWrap
                        }
                    }

                    StackLayout {
                        id: agentCliDetailStack
                        objectName: "agentCliDetailStack"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        currentIndex: ["overview", "topology", "path", "source", "plan"].indexOf(page.activeTab)
                        opacity: page.tabOpacity
                        NumberAnimation {
                            id: tabFade
                            target: page
                            property: "tabOpacity"
                            from: 0.62
                            to: 1
                            duration: 180
                            easing.type: Easing.OutCubic
                        }

                        ScrollView {
                            id: overviewTab
                            objectName: "agentCliOverviewTab"
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded
                            ColumnLayout {
                                width: overviewTab.availableWidth
                                spacing: 9
                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: width >= 360 ? 2 : 1
                                    columnSpacing: 8
                                    rowSpacing: 8
                                    EvidenceGroup {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        heading: "版本与状态"
                                        EvidenceField {
                                            objectName: "agentCliInstalledVersion"
                                            label: "安装版本"
                                            value: page.selectedRecord.installedVersion || "未知"
                                        }
                                        EvidenceField {
                                            objectName: "agentCliCandidateVersion"
                                            label: "渠道候选"
                                            value: page.selectedRecord.candidateStatus === "candidate"
                                                && page.selectedRecord.candidateVersion
                                                ? page.selectedRecord.candidateVersion
                                                : page.candidateState(page.selectedRecord)
                                        }
                                        EvidenceField {
                                            objectName: "agentCliUpstreamLatestVersion"
                                            label: "上游版本"
                                            value: page.publisherReleaseText(page.selectedRecord)
                                        }
                                        EvidenceField {
                                            label: "检查渠道"
                                            value: page.selectedRecord.channel || "未取得查询渠道证据"
                                        }
                                        EvidenceField {
                                            visible: !!(page.channelRequestFeedback || page.selectedRecord.candidateCheckDetail
                                                || page.selectedRecord.candidateGate)
                                            label: "渠道状态说明"
                                            value: page.channelRequestFeedback || page.selectedRecord.candidateCheckDetail
                                                || page.selectedRecord.candidateGate || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.candidateCheckedAt
                                            label: "渠道检查时间"
                                            value: page.selectedRecord.candidateCheckedAt || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.publisherReleaseUri
                                            label: "上游来源"
                                            value: page.selectedRecord.publisherReleaseUri || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.publisherReleaseCheckedAt
                                            label: "上游读取时间"
                                            value: page.selectedRecord.publisherReleaseCheckedAt || ""
                                        }
                                        Flow {
                                            id: lookupActions
                                            visible: !!page.selectedRecord.canReadPublisherRelease
                                                || page.selectedRecord.manager === "mise"
                                                || page.selectedRecord.manager === "npm"
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: childrenRect.height
                                            spacing: 6
                                            readonly property real buttonWidth: Math.min(112,
                                                Math.max(76, Math.floor((width - spacing) / 2)))
                                            Button {
                                                objectName: "agentCliPublisherReleaseButton"
                                                width: lookupActions.buttonWidth
                                                height: 32
                                                font.pixelSize: 11
                                                leftPadding: 5
                                                rightPadding: 5
                                                visible: !!page.selectedRecord.canReadPublisherRelease
                                                text: "查官方发行"
                                                enabled: !softwareModel.scanRunning
                                                    && page.selectedRecord.publisherReleaseState !== "running"
                                                    && typeof softwareModel.readPublisherRelease === "function"
                                                onClicked: softwareModel.readPublisherRelease(page.selectedInstanceId)
                                            }
                                            Button {
                                                objectName: "agentCliInstanceCandidateButton"
                                                width: lookupActions.buttonWidth
                                                height: 32
                                                font.pixelSize: 11
                                                leftPadding: 5
                                                rightPadding: 5
                                                visible: page.selectedRecord.manager === "mise"
                                                    || page.selectedRecord.manager === "npm"
                                                text: "查实例渠道"
                                                enabled: !softwareModel.scanRunning
                                                    && !page.selectedRecord.candidateGate
                                                    && (page.selectedRecord.manager === "mise"
                                                        ? typeof softwareModel.checkMiseInstanceForUpdates === "function"
                                                        : page.selectedRecord.manager === "npm"
                                                            && typeof softwareModel.checkNpmInstanceForUpdates === "function")
                                                onClicked: {
                                                    const started = page.selectedRecord.manager === "mise"
                                                        ? softwareModel.checkMiseInstanceForUpdates(page.selectedInstanceId)
                                                        : softwareModel.checkNpmInstanceForUpdates(page.selectedInstanceId)
                                                    page.channelRequestFeedback = started ? "" : (softwareModel.scanStatus || "请求未发出")
                                                }
                                            }
                                        }
                                    }
                                    EvidenceGroup {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        heading: "运行时与 PATH"
                                        EvidenceField {
                                            label: "命令入口"
                                            value: page.selectedCommand.command
                                                || page.selectedRecord.executableMetadataDetail || "未取得命令入口证据"
                                        }
                                        EvidenceField {
                                            label: "PATH 首选"
                                            value: page.selectedCommand.pathState === "hit"
                                                && page.selectedCommand.pathOrder > 0
                                                ? "#" + page.selectedCommand.pathOrder
                                                    + (page.selectedCommand.ownedByThisInstance
                                                       ? " · 当前实例" : " · 未归属当前实例")
                                                : page.pathStateLabel(page.selectedCommand)
                                        }
                                        EvidenceField {
                                            label: "命中路径"
                                            value: page.selectedCommand.pathState === "hit"
                                                ? page.selectedCommand.resolvedPath : "未核实"
                                        }
                                        EvidenceField {
                                            label: "运行时"
                                            value: page.selectedRecord.runtimeAssociation || "待核实"
                                        }
                                    }
                                }
                                EvidenceGroup {
                                    Layout.fillWidth: true
                                    heading: "安装实例拓扑"
                                        + (page.relatedInstances.length ? " · " + page.relatedInstances.length + " 条" : "")
                                    RowLayout {
                                        Layout.fillWidth: true
                                        spacing: 0
                                        MotionSurfacePlaceholder {
                                            coreName: "agentCliOverviewTopologyCore"
                                            Layout.preferredWidth: page.narrow || agentCliDetails.width < 475 ? 64 : 94
                                            Layout.preferredHeight: width
                                            coreRunning: visible && page.sceneRunning && !page.reducedMotion
                                        }
                                        Canvas {
                                            id: overviewTopologyLinks
                                            objectName: "agentCliOverviewTopologyLinks"
                                            Layout.preferredWidth: page.narrow ? 21 : 34
                                            Layout.preferredHeight: relatedRows.height
                                            readonly property int linkCount: page.visibleTopologyInstances.length
                                            Accessible.ignored: true
                                            onWidthChanged: requestPaint()
                                            onHeightChanged: requestPaint()
                                            onLinkCountChanged: requestPaint()
                                            onPaint: {
                                                const ctx = getContext("2d")
                                                ctx.clearRect(0, 0, width, height)
                                                ctx.strokeStyle = "#7598e6"
                                                ctx.lineWidth = 1.35
                                                for (let i = 0; i < linkCount; ++i) {
                                                    const endpoint = 22 + i * 49
                                                    ctx.beginPath()
                                                    ctx.moveTo(0, height / 2)
                                                    ctx.bezierCurveTo(width * 0.54, height / 2,
                                                        width * 0.48, endpoint, width, endpoint)
                                                    ctx.stroke()
                                                }
                                            }
                                        }
                                        ColumnLayout {
                                            id: relatedRows
                                            Layout.fillWidth: true
                                            spacing: 5
                                            Repeater {
                                                model: page.visibleTopologyInstances
                                                delegate: Button {
                                                    id: installationNode
                                                    required property var modelData
                                                    objectName: "agentCliOverviewRelated_" + modelData.instanceId
                                                    Layout.fillWidth: true
                                                    Layout.minimumWidth: 0
                                                    Layout.preferredHeight: 44
                                                    topPadding: 4
                                                    bottomPadding: 4
                                                    leftPadding: 8
                                                    rightPadding: 8
                                                    topInset: 0
                                                    bottomInset: 0
                                                    leftInset: 0
                                                    rightInset: 0
                                                    hoverEnabled: true
                                                    text: (modelData.manager || "管理器未知") + " · " + (modelData.scope || "范围未知")
                                                    Accessible.name: text + "，" + (modelData.installedVersion || "版本未知")
                                                    onClicked: page.chooseInstance(modelData.instanceId)
                                                    background: Rectangle {
                                                        radius: 9
                                                        color: installationNode.down ? (page.darkMode ? page.nightInset : "#dedcfa")
                                                            : installationNode.hovered ? (page.darkMode ? page.nightSurface : "#f2efff") : (page.darkMode ? page.nightSurface : "#fafbff")
                                                        border.color: installationNode.activeFocus
                                                            || installationNode.modelData.instanceId === page.selectedInstanceId
                                                            ? "#a29aee" : (page.darkMode ? page.nightInset : "#d4def5")
                                                    }
                                                    contentItem: RowLayout {
                                                        spacing: 6
                                                        ColumnLayout {
                                                            Layout.fillWidth: true
                                                            spacing: 1
                                                            Text {
                                                                Layout.fillWidth: true
                                                                text: installationNode.text
                                                                textFormat: Text.PlainText
                                                                color: page.ink
                                                                font.pixelSize: 11
                                                                font.bold: true
                                                                elide: Text.ElideRight
                                                            }
                                                            Text {
                                                                Layout.fillWidth: true
                                                                text: installationNode.modelData.managerInstallRoot || "安装位置未知"
                                                                textFormat: Text.PlainText
                                                                color: page.mutedInk
                                                                font.pixelSize: 9
                                                                elide: Text.ElideMiddle
                                                            }
                                                        }
                                                        Text {
                                                            Layout.preferredWidth: 55
                                                            text: installationNode.modelData.installedVersion || "未知"
                                                            textFormat: Text.PlainText
                                                            color: page.ink
                                                            font.pixelSize: 11
                                                            horizontalAlignment: Text.AlignRight
                                                            elide: Text.ElideMiddle
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "连线仅表示同一 Core 软件身份。"
                                            + (page.relatedInstances.length > page.visibleTopologyInstances.length
                                                ? " 其余实例见安装拓扑标签。" : "")
                                        color: page.mutedInk
                                        font.pixelSize: 10
                                        wrapMode: Text.Wrap
                                    }
                                }
                                GridLayout {
                                    Layout.fillWidth: true
                                    columns: width >= 360 ? 2 : 1
                                    columnSpacing: 8
                                    rowSpacing: 8
                                    EvidenceGroup {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        heading: "来源与信任"
                                        Text {
                                            objectName: "agentCliHistoricalSource"
                                            Layout.fillWidth: true
                                            text: page.selectedRecord.historicalInstallSourceLabel || "历史安装来源未知"
                                            textFormat: Text.PlainText
                                            color: page.ink; font.pixelSize: 11; elide: Text.ElideRight
                                        }
                                        EvidenceField {
                                            label: "查询来源"
                                            value: page.selectedRecord.updateSource
                                                || page.candidateState(page.selectedRecord)
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.configuredQueryUri
                                            label: "已配置 Registry"
                                            value: page.selectedRecord.configuredQueryUri || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.configuredQueryChannel
                                            label: "配置查询标签"
                                            value: page.selectedRecord.configuredQueryChannel || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.managerConfigurationPath
                                            label: "当前 mise 配置"
                                            value: page.selectedRecord.managerConfigurationPath || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.toolBackendState
                                            label: "工具后端收据"
                                            value: ({
                                                "verified": "已核实",
                                                "absent": "收据缺失",
                                                "unreadable": "收据不可读",
                                                "malformed": "收据格式异常",
                                                "mismatched": "收据身份不符",
                                                "unknown": "未知"
                                            })[page.selectedRecord.toolBackendState]
                                                + (page.selectedRecord.toolBackend ? " · " + page.selectedRecord.toolBackend : "")
                                            Accessible.description: "同一 mise 工具的多个版本共享此收据。"
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.toolBackendDetail
                                            label: "收据说明"
                                            value: page.selectedRecord.toolBackendDetail || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.upstreamIdentityState
                                            label: "上游项目身份"
                                            value: ({
                                                "verified": "已核实",
                                                "mapping_missing": "缺少映射",
                                                "ambiguous": "无法唯一识别",
                                                "unknown": "未知"
                                            })[page.selectedRecord.upstreamIdentityState]
                                                + (page.selectedRecord.upstreamIdentity ? " · " + page.selectedRecord.upstreamIdentity : "")
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.upstreamIdentityBasis
                                            label: "上游身份依据"
                                            value: page.selectedRecord.upstreamIdentityBasis || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.requestedVersion
                                            label: "配置版本要求"
                                            value: page.selectedRecord.requestedVersion || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.publisherReference
                                            label: "发行方参考"
                                            value: page.selectedRecord.publisherReference || ""
                                        }
                                        EvidenceField {
                                            visible: !!page.selectedRecord.publisherRepositoryUri
                                            label: "官方仓库"
                                            value: page.selectedRecord.publisherRepositoryUri || ""
                                        }
                                    }
                                    EvidenceGroup {
                                        Layout.fillWidth: true
                                        Layout.fillHeight: true
                                        heading: "安装环境"
                                        Text {
                                            objectName: "agentCliClassification"
                                            Layout.fillWidth: true
                                            text: page.selectedRecord.classification || "工具类型未知"
                                            textFormat: Text.PlainText
                                            color: page.ink; font.pixelSize: 11; elide: Text.ElideRight
                                        }
                                        EvidenceField {
                                            label: "安装范围"
                                            value: page.selectedRecord.scope || "未知"
                                        }
                                    }
                                }
                            }
                        }

                        ScrollView {
                            objectName: "agentCliTopologyTab"
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded
                            ColumnLayout {
                                width: parent.width
                                spacing: 8
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    MotionSurfacePlaceholder {
                                        Layout.preferredWidth: 150
                                        Layout.preferredHeight: 144
                                        coreRunning: visible && page.sceneRunning && !page.reducedMotion
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 3
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 63
                                            radius: 12
                                            color: (page.darkMode ? page.nightSurface : "#eef1ffff")
                                            border.color: (page.darkMode ? page.nightInset : "#d2d6f4")
                                            Column {
                                                anchors.fill: parent
                                                anchors.margins: 9
                                                spacing: 3
                                                Text { text: "当前安装实例"; color: page.mutedInk; font.pixelSize: 9 }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: (page.selectedRecord.displayName || "名称未知")
                                                        + " · " + (page.selectedRecord.installedVersion || "版本未知")
                                                    color: page.ink; font.pixelSize: 12; font.bold: true
                                                    elide: Text.ElideRight
                                                }
                                                Text {
                                                    Layout.fillWidth: true
                                                    text: (page.selectedRecord.manager || "管理器未知")
                                                        + " · " + (page.selectedRecord.scope || "范围未知")
                                                    color: page.mutedInk; font.pixelSize: 9
                                                    elide: Text.ElideRight
                                                }
                                            }
                                        }
                                        Rectangle {
                                            Layout.fillWidth: true
                                            Layout.preferredHeight: 2
                                            radius: 1
                                            gradient: Gradient {
                                                GradientStop { position: 0; color: page.violet }
                                                GradientStop { position: 1; color: page.cyan }
                                            }
                                            opacity: 0.65
                                            SequentialAnimation on opacity {
                                                running: page.sceneRunning && !page.reducedMotion
                                                loops: Animation.Infinite
                                                NumberAnimation { from: 0.35; to: 0.8; duration: 2100; easing.type: Easing.InOutSine }
                                                NumberAnimation { from: 0.8; to: 0.35; duration: 2100; easing.type: Easing.InOutSine }
                                            }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: "从软件身份到运行时：软件身份 → 安装实例 → 命令入口 → PATH 命中 → 运行时。连线只表示归属关系，不代表依赖或调用。"
                                            color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                                Rectangle {
                                    objectName: "agentCliTopologyIdentityNode"
                                    Layout.fillWidth: true
                                    implicitHeight: identityNodeContent.implicitHeight + 16
                                    radius: 11
                                    color: (page.darkMode ? page.nightSurface : "#f3f6ffff")
                                    border.color: (page.darkMode ? page.nightInset : "#d2d6f4")
                                    ColumnLayout {
                                        id: identityNodeContent
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 2
                                        Text { text: "① 软件身份"; color: page.mutedInk; font.pixelSize: 9 }
                                        Text {
                                            Layout.fillWidth: true
                                            text: (page.selectedRecord.displayName || "名称未知")
                                                + " · " + (page.selectedRecord.softwareId || "软件 ID 未知")
                                            textFormat: Text.PlainText
                                            color: page.ink; font.pixelSize: 10; font.bold: true
                                            elide: Text.ElideMiddle
                                        }
                                    }
                                }
                                Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 2; Layout.preferredHeight: 8; color: page.line }
                                Rectangle {
                                    objectName: "agentCliTopologyInstanceNode"
                                    Layout.fillWidth: true
                                    implicitHeight: instanceNodeContent.implicitHeight + 16
                                    radius: 11
                                    color: (page.darkMode ? page.nightSurface : "#faf9ffff")
                                    border.color: (page.darkMode ? page.nightInset : "#ded8f1")
                                    ColumnLayout {
                                        id: instanceNodeContent
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: "② 安装实例 · 同一 softwareId 共 " + page.relatedInstances.length + " 个"
                                            color: page.ink; font.pixelSize: 10; font.bold: true
                                        }
                                        Repeater {
                                            model: page.relatedInstances
                                            delegate: Button {
                                                id: topologyInstanceRow
                                                required property var modelData
                                                objectName: "agentCliRelatedInstance_" + modelData.instanceId
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                Layout.preferredHeight: 40
                                                topPadding: 3
                                                bottomPadding: 3
                                                leftPadding: 7
                                                rightPadding: 7
                                                topInset: 0
                                                bottomInset: 0
                                                leftInset: 0
                                                rightInset: 0
                                                hoverEnabled: true
                                                text: (modelData.displayName || modelData.managerPackageId || "实例")
                                                    + " · " + (modelData.manager || "管理器未知")
                                                    + " · " + (modelData.scope || "范围未知")
                                                    + " · " + (modelData.installedVersion || "版本未知")
                                                Accessible.name: text
                                                onClicked: page.chooseInstance(modelData.instanceId)
                                                background: Rectangle {
                                                    radius: 8
                                                    color: topologyInstanceRow.down ? (page.darkMode ? page.nightInset : "#dedcfa")
                                                        : topologyInstanceRow.hovered ? (page.darkMode ? page.nightSurface : "#f2efff") : "transparent"
                                                    border.color: topologyInstanceRow.modelData.instanceId === page.selectedInstanceId
                                                        ? "#a29aee" : (page.darkMode ? page.nightInset : "#d4def5")
                                                }
                                                contentItem: RowLayout {
                                                    spacing: 6
                                                    ColumnLayout {
                                                        Layout.fillWidth: true
                                                        spacing: 1
                                                        Text {
                                                            Layout.fillWidth: true
                                                            text: topologyInstanceRow.text
                                                            textFormat: Text.PlainText
                                                            color: page.ink; font.pixelSize: 10; font.bold: true
                                                            elide: Text.ElideRight
                                                        }
                                                        Text {
                                                            Layout.fillWidth: true
                                                            text: topologyInstanceRow.modelData.managerInstallRoot || "安装位置未知"
                                                            textFormat: Text.PlainText
                                                            color: page.mutedInk; font.pixelSize: 8
                                                            elide: Text.ElideMiddle
                                                        }
                                                    }
                                                    Text {
                                                        visible: topologyInstanceRow.modelData.instanceId === page.selectedInstanceId
                                                        text: "当前"
                                                        color: page.indigo; font.pixelSize: 8; font.bold: true
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 2; Layout.preferredHeight: 8; color: page.line }
                                Rectangle {
                                    objectName: "agentCliTopologyCommandNode"
                                    Layout.fillWidth: true
                                    implicitHeight: commandNodeContent.implicitHeight + 16
                                    radius: 11
                                    color: (page.darkMode ? page.nightSurface : "#f8fbffff")
                                    border.color: (page.darkMode ? page.nightInset : "#d5e4f4")
                                    ColumnLayout {
                                        id: commandNodeContent
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: "③ 命令入口 · " + (page.selectedRecord.commands || []).length + " 个"
                                            color: page.ink; font.pixelSize: 10; font.bold: true
                                        }
                                        Text {
                                            visible: (page.selectedRecord.commands || []).length === 0
                                            Layout.fillWidth: true
                                            text: page.selectedRecord.executableMetadataDetail
                                                || "没有可信命令入口元数据；不会按包名猜测命令。"
                                            color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                        }
                                        Repeater {
                                            model: page.selectedRecord.commands || []
                                            delegate: Rectangle {
                                                required property var modelData
                                                objectName: "agentCliTopologyCommand_" + modelData.command
                                                Layout.fillWidth: true
                                                Layout.preferredHeight: 34
                                                radius: 8
                                                color: (page.darkMode ? page.nightSurface : "#ffffff")
                                                border.color: (page.darkMode ? page.nightInset : "#d5e4f4")
                                                RowLayout {
                                                    anchors.fill: parent
                                                    anchors.leftMargin: 8
                                                    anchors.rightMargin: 8
                                                    spacing: 6
                                                    Text { text: ">_"; color: page.indigo; font.pixelSize: 9; font.bold: true }
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: modelData.command
                                                        textFormat: Text.PlainText
                                                        color: page.ink; font.pixelSize: 10; font.bold: true
                                                        elide: Text.ElideRight
                                                    }
                                                    Text {
                                                        text: modelData.metadataSource || "命令元数据"
                                                        color: page.mutedInk; font.pixelSize: 8
                                                        elide: Text.ElideRight
                                                    }
                                                    Text {
                                                        text: modelData.pathState === "hit"
                                                            ? "PATH #" + modelData.pathOrder : page.pathStateLabel(modelData)
                                                        color: modelData.pathState === "hit" ? "#168666" : page.mutedInk
                                                        font.pixelSize: 8
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                                Rectangle { Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 2; Layout.preferredHeight: 8; color: page.line }
                                Rectangle {
                                    objectName: "agentCliTopologyRuntimeNode"
                                    Layout.fillWidth: true
                                    implicitHeight: runtimeNodeContent.implicitHeight + 16
                                    radius: 11
                                    color: (page.darkMode ? page.nightSurface : "#f6fbf8ff")
                                    border.color: (page.darkMode ? page.nightInset : "#cfe6da")
                                    ColumnLayout {
                                        id: runtimeNodeContent
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        spacing: 2
                                        Text { text: "④ 运行时"; color: page.mutedInk; font.pixelSize: 9 }
                                        Text {
                                            Layout.fillWidth: true
                                            text: page.runtimeDerivedHint(page.selectedRecord).length > 0
                                                ? page.runtimeDerivedHint(page.selectedRecord)
                                                : (page.selectedRecord.runtimeAssociation || "待核实")
                                            color: page.ink; font.pixelSize: 9; wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: technicalIdText.implicitHeight + 12
                                    radius: 9
                                    color: (page.darkMode ? page.nightSurface : "#f7f8fc")
                                    border.color: (page.darkMode ? page.nightInset : "#e0e5f2")
                                    Text {
                                        id: technicalIdText
                                        anchors.fill: parent
                                        anchors.margins: 6
                                        objectName: "agentCliCoreIdentity"
                                        text: "技术标识（供诊断，界面不直接展示）：软件 ID " + (page.selectedRecord.softwareId || "未知")
                                            + " · 实例 ID " + (page.selectedRecord.instanceId || "未知")
                                        textFormat: Text.PlainText
                                        color: page.mutedInk; font.pixelSize: 8
                                        elide: Text.ElideMiddle
                                        ToolTip.visible: technicalIdHover.hovered
                                        ToolTip.text: text
                                        HoverHandler { id: technicalIdHover }
                                    }
                                }
                            }
                        }

                        ScrollView {
                            objectName: "agentCliPathTab"
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded
                            ColumnLayout {
                                width: parent.width
                                spacing: 7
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: pathHeader.implicitHeight + 18
                                    radius: 12
                                    color: (page.darkMode ? page.nightSurface : "#f0f8ffff")
                                    border.color: (page.darkMode ? page.nightInset : "#d4e7f4")
                                    ColumnLayout {
                                        id: pathHeader
                                        anchors.fill: parent
                                        anchors.margins: 9
                                        spacing: 3
                                        Text {
                                            Layout.fillWidth: true
                                            text: "这一页回答：在 GUI 进程的 PATH 里输入命令时，实际会执行哪个文件、属于哪个安装实例、有没有同名冲突。"
                                            color: page.ink; font.pixelSize: 10; font.bold: true
                                            wrapMode: Text.WordWrap
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: "PATH 命中依据本次扫描的进程 PATH 与工作目录。当前 GUI 进程 PATH（仅本进程上下文）；不代表登录 Shell、其他 Shell 或项目目录解析。"
                                            color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: "命令入口与 PATH 命中顺序"
                                    color: page.ink; font.pixelSize: 11; font.bold: true
                                }
                                Text {
                                    objectName: "agentCliCommandsEmpty"
                                    visible: (page.selectedRecord.commands || []).length === 0
                                    Layout.fillWidth: true
                                    text: page.selectedRecord.executableMetadataDetail
                                        || "没有可信命令入口元数据；不会按包名猜测命令。"
                                    color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: page.selectedRecord.commands || []
                                    delegate: Rectangle {
                                        required property var modelData
                                        objectName: "agentCliCommand_" + modelData.command
                                        Layout.fillWidth: true
                                        implicitHeight: commandEvidenceColumn.implicitHeight + 16
                                        radius: 11
                                        color: (page.darkMode ? page.nightSurface : "#f7f9ffff")
                                        border.color: modelData.conflict ? "#e4bd79" : page.line
                                        ColumnLayout {
                                            id: commandEvidenceColumn
                                            anchors.fill: parent
                                            anchors.margins: 8
                                            spacing: 3
                                            RowLayout {
                                                Layout.fillWidth: true
                                                spacing: 6
                                                Text {
                                                    objectName: "agentCliCommandName"
                                                    Layout.fillWidth: true
                                                    text: modelData.command + " · " + page.pathStateLabel(modelData)
                                                    color: page.ink; font.pixelSize: 10; font.bold: true
                                                    wrapMode: Text.WordWrap
                                                }
                                                Text {
                                                    text: modelData.pathState === "hit"
                                                        ? "PATH #" + modelData.pathOrder : "未知"
                                                    color: modelData.pathState === "hit" ? "#167a66" : page.mutedInk
                                                    font.pixelSize: 9; font.bold: true
                                                }
                                            }
                                            Text {
                                                objectName: "agentCliResolvedPath"
                                                Layout.fillWidth: true
                                                text: modelData.pathState === "hit" && modelData.resolvedPath
                                                    ? "首个命中：" + modelData.resolvedPath
                                                        + " · PATH 顺序 " + modelData.pathOrder
                                                    : (modelData.pathReason || "未找到可证明路径")
                                                color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WrapAnywhere
                                            }
                                            Text {
                                                visible: !!modelData.canonicalTarget
                                                Layout.fillWidth: true
                                                text: "符号链接目标：" + modelData.canonicalTarget
                                                color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WrapAnywhere
                                            }
                                            Text {
                                                objectName: "agentCliPathOwner"
                                                Layout.fillWidth: true
                                                text: modelData.pathState === "hit"
                                                    && (modelData.ownerInstanceIds || []).length > 0
                                                    ? "首个命中实例：" + page.ownerLabels(modelData.ownerInstanceIds)
                                                        + (modelData.ownedByThisInstance ? "（当前实例）" : "（其他实例）")
                                                    : (modelData.pathState === "hit"
                                                        ? "路径已知，安装实例归属未知"
                                                        : "当前 PATH 首个命中或归属待核实")
                                                color: modelData.conflict ? "#a56b12" : page.mutedInk
                                                font.pixelSize: 8; wrapMode: Text.WrapAnywhere
                                            }
                                            Text {
                                                objectName: "agentCliCompetingHits"
                                                visible: !!modelData.conflict || (modelData.competingHits || []).length > 1
                                                Layout.fillWidth: true
                                                text: page.competingPathSummary(modelData.competingHits || [])
                                                color: "#a56b12"; font.pixelSize: 8; wrapMode: Text.WrapAnywhere
                                            }
                                            Text {
                                                objectName: "agentCliEffectiveVersion"
                                                Layout.fillWidth: true
                                                text: "生效命令版本：" + (modelData.effectiveVersion || "未探测")
                                                    + "（为避免执行未知程序，本软件不运行 CLI 探测版本；以安装实例版本为准）"
                                                color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                            }
                                            Text {
                                                visible: modelData.conflict || !modelData.searchComplete
                                                Layout.fillWidth: true
                                                text: (modelData.conflict ? "存在同名路径/实例冲突：PATH 中还有同名命令，实际执行哪一个取决于 PATH 顺序。 " : "")
                                                    + (!modelData.searchComplete ? "后续 PATH 目录未能全部核验。" : "")
                                                color: "#a56b12"; font.pixelSize: 8; wrapMode: Text.WordWrap
                                            }
                                        }
                                    }
                                }
                                Text {
                                    objectName: "agentCliRuntimeAssociationEvidence"
                                    Layout.fillWidth: true
                                    text: "运行时关联：" + (page.selectedRecord.runtimeAssociation || "待核实")
                                        + " · " + (page.selectedRecord.runtimeAssociationEvidence
                                            || "没有可核验的运行时元数据")
                                    color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                }
                                Text {
                                    objectName: "agentCliRuntimeDerivedHint"
                                    visible: page.runtimeDerivedHint(page.selectedRecord).length > 0
                                    Layout.fillWidth: true
                                    text: page.runtimeDerivedHint(page.selectedRecord)
                                    color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                }
                            }
                        }

                        ScrollView {
                            objectName: "agentCliSourceTab"
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded
                            ColumnLayout {
                                width: parent.width
                                spacing: 7
                                Text {
                                    Layout.fillWidth: true
                                    text: "来源规则按 Core 稳定实例身份匹配；查询来源与历史安装来源分开展示。"
                                    color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                }
                                Repeater {
                                    model: [
                                        { key: "current_update_query_source", label: "本次候选查询来源", rows: page.currentQueryEvidence },
                                        { key: "manager_metadata_affiliation", label: "管理器实例归属", rows: page.managerEvidence },
                                        { key: "historical_install_source", label: "历史安装来源", rows: page.historyEvidence }
                                    ]
                                    delegate: ColumnLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.label
                                            color: page.ink; font.pixelSize: 10; font.bold: true
                                        }
                                        Repeater {
                                            model: modelData.rows
                                            delegate: Rectangle {
                                                required property var modelData
                                                objectName: "agentCliSourceEvidence_" + modelData.role
                                                    + "_" + modelData.sourceId
                                                Layout.fillWidth: true
                                                implicitHeight: sourceEvidenceContent.implicitHeight + 18
                                                radius: 11
                                                color: (page.darkMode ? page.nightSurface : "#fafbffff")
                                                border.color: (page.darkMode ? page.nightInset : "#d3def2")
                                                ColumnLayout {
                                                    id: sourceEvidenceContent
                                                    anchors.fill: parent
                                                    anchors.margins: 9
                                                    spacing: 3
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: (modelData.sourceName || "来源身份未知")
                                                            + " · " + (modelData.evidenceState || "状态未知")
                                                        color: page.ink; font.pixelSize: 9; font.bold: true
                                                        wrapMode: Text.WordWrap
                                                    }
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: (modelData.sourceType || "来源类型未知")
                                                            + " · 信任 " + (modelData.trust || "未知")
                                                            + " · 新鲜度 " + (modelData.freshness || "未知")
                                                        color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                                    }
                                                    Text {
                                                        visible: !!modelData.sourceUri
                                                        Layout.fillWidth: true
                                                        text: "来源地址：" + modelData.sourceUri
                                                        color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WrapAnywhere
                                                    }
                                                    Text {
                                                        Layout.fillWidth: true
                                                        text: "检查：" + (modelData.checkStatus || "未知")
                                                            + (modelData.checkedAt ? " · " + modelData.checkedAt : "")
                                                        color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                                    }
                                                    Text {
                                                        visible: !!modelData.diagnostic
                                                        Layout.fillWidth: true
                                                        text: "诊断：" + modelData.diagnostic
                                                        color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                                    }
                                                }
                                            }
                                        }
                                        Text {
                                            visible: modelData.rows.length === 0
                                            Layout.fillWidth: true
                                            text: "没有与当前稳定实例身份匹配的此类来源证据。"
                                            color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: "历史安装来源不会由当前配置或本次候选查询反推。"
                                    color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                }
                            }
                        }

                        ScrollView {
                            objectName: "agentCliPlanTab"
                            clip: true
                            contentWidth: availableWidth
                            ScrollBar.vertical.policy: ScrollBar.AsNeeded
                            ColumnLayout {
                                width: parent.width
                                spacing: 8
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: planIntro.implicitHeight + 18
                                    radius: 13
                                    gradient: Gradient {
                                        GradientStop { position: 0; color: (page.darkMode ? page.nightSurface : "#f0eeffff") }
                                        GradientStop { position: 1; color: (page.darkMode ? page.nightSurface : "#ecfbffff") }
                                    }
                                    border.color: (page.darkMode ? page.nightInset : "#d4d5f5")
                                    ColumnLayout {
                                        id: planIntro
                                        anchors.fill: parent
                                        anchors.margins: 10
                                        spacing: 4
                                        Text {
                                            Layout.fillWidth: true
                                            text: "只读更新计划"
                                            color: page.ink; font.pixelSize: 12; font.bold: true
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: "只读计划 = 先看清要改什么：目标版本、来源、依赖与脚本影响，全部来自当前快照和已完成的查询证据。此操作不查询来源、不申请授权、不执行安装或更新。"
                                            color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: "确认计划无误后，用「立即更新此实例」执行（npm/pnpm/Bun/pipx/uv/mise），或开启 AI Agent CLI 自动更新；pacman 完整系统升级需要系统 Broker 授权，当前未开放执行。"
                                            color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Rectangle {
                                        Layout.preferredWidth: 40
                                        Layout.preferredHeight: 40
                                        radius: 13
                                        color: (page.darkMode ? page.nightInset : "#e5e8ffff")
                                        Text { anchors.centerIn: parent; text: "◇"; color: page.indigo; font.pixelSize: 23 }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: "目标实例：" + page.shortInstanceLabel(page.selectedRecord.instanceId)
                                            color: page.ink; font.pixelSize: 9; elide: Text.ElideRight
                                            ToolTip.visible: targetInstanceHover.hovered
                                            ToolTip.text: page.selectedRecord.instanceId || ""
                                            HoverHandler { id: targetInstanceHover }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: "当前 → 候选：" + page.planCandidateText(page.selectedRecord)
                                            color: page.mutedInk; font.pixelSize: 9; elide: Text.ElideRight
                                        }
                                    }
                                    Button {
                                        objectName: "agentCliGenerateReadOnlyPlanButton"
                                        text: "生成计划"
                                        enabled: page.planAvailable && !!page.selectedRecord.instanceId
                                        onClicked: page.planRequested(page.selectedRecord.manager,
                                                                      page.selectedRecord.instanceId)
                                        background: Rectangle {
                                            radius: 10
                                            gradient: Gradient {
                                                GradientStop { position: 0; color: parent.parent.enabled ? "#6d5ef2" : (page.darkMode ? page.nightInset : "#d4d9e8") }
                                                GradientStop { position: 1; color: parent.parent.enabled ? "#488cde" : "#c8d0e1" }
                                            }
                                            border.color: parent.parent.activeFocus ? page.cyan : "#b8b4f1"
                                        }
                                        contentItem: Text {
                                            text: parent.text
                                            color: parent.enabled ? "white" : page.mutedInk
                                            font.pixelSize: 9; font.bold: true
                                            horizontalAlignment: Text.AlignHCenter
                                            verticalAlignment: Text.AlignVCenter
                                        }
                                    }
                                }
                                Button {
                                    objectName: "agentCliPlanUpdateButton"
                                    visible: !!page.selectedRecord.instanceId
                                        && page.selectedRecord.candidateStatus === "candidate"
                                        && !!page.selectedRecord.candidateVersion
                                        && typeof softwareModel.updateAgentCliInstanceNow === "function"
                                    Layout.fillWidth: true
                                    Layout.preferredHeight: 34
                                    enabled: !page.autoUpdateBusy
                                    text: page.autoUpdateBusy
                                        ? (page.autoUpdatePaused ? "等待派发…" : "更新中…")
                                        : "立即更新此实例（" + (page.selectedRecord.installedVersion || "?")
                                            + " → " + (page.selectedRecord.candidateVersion || "?") + "）"
                                    onClicked: page.updateInstanceRequested(page.selectedRecord.instanceId)
                                    background: Rectangle {
                                        radius: 10
                                        gradient: Gradient {
                                            GradientStop { position: 0; color: parent.parent.enabled ? "#16a37a" : (page.darkMode ? page.nightInset : "#d4d9e8") }
                                            GradientStop { position: 1; color: parent.parent.enabled ? "#2f8fd8" : "#c8d0e1" }
                                        }
                                        border.color: parent.parent.activeFocus ? page.cyan : "#9fd8c4"
                                    }
                                    contentItem: Text {
                                        text: parent.text
                                        color: parent.enabled ? "white" : page.mutedInk
                                        font.pixelSize: 10; font.bold: true
                                        horizontalAlignment: Text.AlignHCenter
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                }
                                Text {
                                    objectName: "agentCliPlanAvailability"
                                    Layout.fillWidth: true
                                    text: page.planAvailable
                                        ? (page.activePlan.stateLabel || page.activePlan.state || "尚未生成本次计划")
                                        : "当前管理器没有已接入的专用计划入口；不生成通用假计划。"
                                    color: page.ink; font.pixelSize: 10; font.bold: true; wrapMode: Text.WordWrap
                                }
                                Text {
                                    objectName: "agentCliPlanReason"
                                    Layout.fillWidth: true
                                    text: page.planMessage.length > 0 ? page.planMessage
                                        : (page.activePlan.reason || "候选和完整影响范围仍以 Core 提供的证据为准。")
                                    color: page.mutedInk; font.pixelSize: 9; wrapMode: Text.WordWrap
                                }
                                Rectangle {
                                    visible: page.planDetailLines(page.activePlan).length > 0
                                    Layout.fillWidth: true
                                    implicitHeight: planDetailText.implicitHeight + 16
                                    radius: 11
                                    color: (page.darkMode ? page.nightSurface : "#f7f9ffff")
                                    border.color: (page.darkMode ? page.nightInset : "#d5e4f4")
                                    Text {
                                        id: planDetailText
                                        objectName: "agentCliPlanDetails"
                                        anchors.fill: parent
                                        anchors.margins: 8
                                        text: page.planDetailLines(page.activePlan).join("\n")
                                        textFormat: Text.PlainText
                                        color: page.mutedInk; font.pixelSize: 8; wrapMode: Text.WordWrap
                                    }
                                }
                                Rectangle {
                                    Layout.fillWidth: true
                                    implicitHeight: planCaveat.implicitHeight + 18
                                    radius: 11
                                    color: (page.darkMode ? page.nightSurface : "#fff9efff")
                                    border.color: "#eddcb7"
                                    Text {
                                        id: planCaveat
                                        anchors.fill: parent
                                        anchors.margins: 9
                                        text: "计划通过只表示只读证据已投影。未知依赖、脚本或影响范围继续保持未知；任何执行仍须经过现有安全门控。"
                                        color: "#795a2e"; font.pixelSize: 8; wrapMode: Text.WordWrap
                                    }
                                }
                            }
                        }

                    }

                    RowLayout {
                        Layout.fillWidth: true
                        visible: page.activeTab === "overview" && !!page.selectedRecord.instanceId
                        spacing: 6
                        Button {
                            id: overviewPlanLink
                            objectName: "agentCliOverviewPlanLink"
                            text: "查看只读计划"
                            Layout.preferredHeight: 35
                            horizontalPadding: 14
                            padding: 6
                            topInset: 0
                            bottomInset: 0
                            hoverEnabled: true
                            onClicked: page.activeTab = "plan"
                            background: Rectangle {
                                radius: 9
                                border.color: parent.activeFocus ? page.cyan : "#a8aef5"
                                gradient: Gradient {
                                    orientation: Gradient.Horizontal
                                    GradientStop { position: 0; color: overviewPlanLink.enabled ? "#6552f5" : (page.darkMode ? page.nightInset : "#e7e8f4") }
                                    GradientStop { position: 1; color: overviewPlanLink.enabled ? "#4b83eb" : (page.darkMode ? page.nightInset : "#e7e8f4") }
                                }
                            }
                            contentItem: Text {
                                text: parent.text
                                color: parent.enabled ? "white" : page.mutedInk
                                font.pixelSize: 11
                                font.bold: true
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                        Text {
                            visible: !page.planAvailable
                            Layout.fillWidth: true
                            text: "此管理器暂无专用计划"
                            color: page.mutedInk
                            font.pixelSize: 10
                            elide: Text.ElideRight
                        }
                        Item { visible: page.planAvailable; Layout.fillWidth: true }
                    }
                }
            }
        }

    }

    component EvidenceGroup: Rectangle {
        id: group
        property string heading: ""
        default property alias fields: body.data
        implicitWidth: 155
        implicitHeight: body.implicitHeight + 18
        radius: 12
        gradient: Gradient {
            GradientStop { position: 0; color: (page.darkMode ? page.nightSurface : "#eef2ff") }
            GradientStop { position: 1; color: (page.darkMode ? page.nightSurface : "#f7fbff") }
        }
        border.color: (page.darkMode ? page.nightInset : "#d8e1f6")
        property Item content: ColumnLayout {
            id: body
            parent: group
            anchors.fill: parent
            anchors.margins: 9
            spacing: 5
            Text {
                Layout.fillWidth: true
                text: group.heading
                color: page.ink
                font.pixelSize: 13
                font.bold: true
                elide: Text.ElideRight
            }
        }
    }

    component EvidenceField: RowLayout {
        id: field
        property string label
        property alias text: reading.text
        property alias value: reading.text
        Layout.fillWidth: true
        spacing: 6
        Text { text: field.label; color: page.mutedInk; font.pixelSize: page.shortMetrics ? 11 : 12 }
        Text {
            id: reading
            Layout.fillWidth: true
            textFormat: Text.PlainText
            color: page.ink
            font.pixelSize: page.shortMetrics ? 11 : 13
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
            ToolTip.visible: readingHover.hovered && truncated
            ToolTip.text: text
            HoverHandler { id: readingHover }
        }
    }

    component MotionSurfacePlaceholder: Rectangle {
        id: placeholder
        property bool coreRunning: false
        property string coreName: "agentCliTopologyCore"
        radius: 20
        color: (page.darkMode ? page.nightSurface : "#dfffffff")
        border.color: (page.darkMode ? page.nightInset : "#bfd0f3")
        clip: true
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) * 0.82
            height: width
            radius: width / 2
            color: "#27caeaff"
            border.color: "#8cb9f1"
            SequentialAnimation on rotation {
                running: placeholder.coreRunning
                loops: Animation.Infinite
                NumberAnimation { from: 0; to: 360; duration: 24000; easing.type: Easing.Linear }
            }
        }
        MagicCore {
            objectName: placeholder.coreName
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) * 0.76
            height: width
            running: placeholder.coreRunning
            compact: false
            showPrism: true
        }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width, parent.height) * 0.94
            height: width * 0.36
            radius: width / 2
            color: "transparent"
            border.color: "#6e8ee7"
            opacity: 0.48
            rotation: -28
        }
    }

    function commandSummary(commands) {
        if (!commands || commands.length === 0)
            return "命令入口未知"
        const command = commands[0]
        if (command.pathState === "hit")
            return command.command + " → " + (command.resolvedPath || "PATH 命中")
        if (command.pathState === "not_on_path")
            return command.command + " · 当前 PATH 未命中"
        if (command.pathState === "uncertain")
            return command.command + " · 首个命中待核实"
        return command.command + " · PATH 上下文未知"
    }

    function competingPathSummary(hits) {
        if (!hits || hits.length === 0)
            return ""
        const paths = []
        const seen = ({})
        for (let i = 0; i < hits.length; ++i) {
            const hit = hits[i] || ({})
            const owners = hit.ownerInstanceIds || []
            const ownerText = owners.length > 0 ? page.ownerLabels(owners) : "实例归属未知"
            const line = "PATH #" + (hit.pathOrder || "?") + " " + (hit.path || "路径未知")
                + " → " + ownerText
            if (seen[line])
                continue
            seen[line] = true
            paths.push(line)
        }
        return paths.join("；")
    }
}
