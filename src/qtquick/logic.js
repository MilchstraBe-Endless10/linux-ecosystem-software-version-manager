.pragma library


var wideOrbitGeometry = [
    { width: 198, x: 0.676, y: 0.178, dx: 0, dy: -2 },
    { width: 150, x: 0.321, y: 0.273, dx: -14, dy: -3 },
    { width: 150, x: 0.185, y: 0.50, dx: 6.6, dy: 0 },
    { width: 202, x: 0.274, y: 0.79, dx: 5.5, dy: 0 },
    { width: 154, x: 0.519, y: 0.92, dx: -21, dy: -4 },
    { width: 154, x: 0.715, y: 0.44, dx: 14, dy: -3 },
    { width: 184, x: 0.683, y: 0.70, dx: 11, dy: 3 }
]

function checkPolicyInheritanceLabel(level) {
    if (level === "factory") return "出厂默认"
    if (level === "global") return "全局规则"
    if (level === "category") return "类别规则"
    if (level === "source") return "来源规则"
    if (level === "instance") return "实例规则"
    if (level === "mixed_categories") return "按各关联实例的类别规则"
    return "继承来源待核实"
}

function checkPolicyIntervalLabel(seconds) {
    const hours = Number(seconds) / 3600
    if (!Number.isFinite(hours) || hours <= 0) return "从不自动检查"
    return hours % 24 === 0 ? (hours / 24) + " 天" : hours + " 小时"
}

function checkPolicyScheduleLabel(kind, weekdayMask, minuteOfDay, intervalSeconds) {
    if (kind !== "weekly") return checkPolicyIntervalLabel(intervalSeconds)
    const days = ["一", "二", "三", "四", "五", "六", "日"]
    const mask = Number(weekdayMask) || 0
    const selected = []
    for (let index = 0; index < days.length; ++index) {
        if ((mask & (1 << index)) !== 0) selected.push("周" + days[index])
    }
    const minute = Number(minuteOfDay)
    if (selected.length === 0 || !Number.isFinite(minute) || minute < 0 || minute >= 1440)
        return "周计划待核实"
    const hourText = String(Math.floor(minute / 60)).padStart(2, "0")
    const minuteText = String(minute % 60).padStart(2, "0")
    return selected.join("、") + " " + hourText + ":" + minuteText + "（系统本地时间）"
}

function relativeTimeText(ms, clockTick) {
    if (!ms)
        return "尚未扫描"
    void clockTick
    const diff = Math.max(0, Date.now() - Number(ms))
    const minutes = Math.floor(diff / 60000)
    if (minutes < 1)
        return "刚刚"
    if (minutes < 60)
        return minutes + " 分钟前"
    const hours = Math.floor(minutes / 60)
    if (hours < 24)
        return hours + " 小时前"
    return Math.floor(hours / 24) + " 天前"
}

function formatPlanTimestamp(value) {
    if (!value)
        return "未记录"
    const date = new Date(value)
    if (isNaN(date.getTime()))
        return String(value)
    return date.toLocaleString(Qt.locale(), "yyyy-MM-dd HH:mm:ss")
}

function npmPlanHistoryStateLabel(state) {
    switch (state) {
    case "user_confirmed": return "用户确认"
    case "manager_metadata_observed": return "管理器元数据观测"
    case "not_recorded": return "未记录"
    default: return "未记录"
    }
}

function agentCliCommandSummary(commands) {
    if (!commands || commands.length === 0)
        return "命令入口未知"
    const command = commands[0]
    if (command.pathState === "hit")
        return command.command + " → " + (command.resolvedPath || "路径命中")
    if (command.pathState === "not_on_path")
        return command.command + " · 当前 GUI PATH 未命中"
    if (command.pathState === "uncertain")
        return command.command + " · 首个命中待核实"
    return command.command + " · PATH 上下文未知"
}

function agentCliCompetingPathSummary(hits) {
    if (!hits || hits.length === 0)
        return ""
    var paths = []
    for (let i = 0; i < hits.length; ++i) {
        let hit = hits[i] || ({})
        let owners = hit.ownerInstanceIds || []
        paths.push("PATH #" + (hit.pathOrder || "?") + " " + (hit.path || "路径未知")
                   + " → " + (owners.length > 0 ? owners.join(", ") : "实例归属未知"))
    }
    return paths.join("；")
}

function agentCliPathStateText(command) {
    if (!command)
        return "无命令路径证据"
    if (command.pathState === "hit")
        return "已命中当前 GUI PATH"
    if (command.pathState === "not_on_path")
        return "已知命令不在当前 GUI PATH"
    if (command.pathState === "uncertain")
        return "PATH 首个命中待核实"
    return "PATH 上下文未知"
}

function notificationSourceCategoryLabel(value) {
    return ({ system: "系统", agent: "Agent", cli: "CLI", application: "普通应用" })[value]
        || "来源未分类"
}

function notificationOutcomeLabel(value) {
    return ({ pending: "待处理", failed: "失败", completed: "已完成",
              unknown: "状态待核实", resolved: "已解决" })[value]
        || "状态待核实"
}

function notificationDeliveryStateLabel(value) {
    return ({
        not_attempted: "尚未请求",
        attempting: "请求结果待核实",
        accepted: "服务已接受请求（不代表已显示）",
        service_unavailable: "通知服务不可用",
        request_failed: "通知请求失败",
        outcome_unknown: "请求结果待核实（不会自动重发）",
        suppressed_disabled: "总开关关闭时静默",
        suppressed_dnd: "免打扰时静默",
        silent_policy: "按通知规则静默",
        suppressed_rule_conflict: "规则冲突，安全静默"
    })[value] || "旧记录没有投递结果"
}

function notificationEventTypeLabel(value) {
    return ({
        update_available: "发现可更新",
        source_unavailable: "来源不可用",
        source_check_failed: "来源检查失败",
        system_update_failed: "系统事务失败",
        system_update_completed: "系统事务核验完成",
        system_update_unknown: "系统事务待核实"
    })[value] || "未知事件"
}

function notificationRuleScopeLabel(rule) {
    var scope = []
    if (rule.querySourceIdentityId)
        scope.push("具体 npm 查询 Registry=" + rule.querySourceIdentityId)
    else if (rule.sourceId)
        scope.push("整个适配器=" + rule.sourceId)
    else
        scope.push("所有适配器")
    if (rule.querySourceIdentityId && rule.sourceId)
        scope.push("适配器=" + rule.sourceId)
    if (rule.instanceId) scope.push("实例 ID=" + rule.instanceId)
    else scope.push("所有实例")
    return scope.join(" · ")
}

function pacmanHistoryOptionIndex(options, value) {
    for (let index = 0; index < options.length; ++index) {
        if (options[index].value === value)
            return index
    }
    return 0
}

function installCheckSummary(record) {
    const methods = record.installationValidation || []
    const label = methods.length === 0 ? "无记录" : methods[0] === "none" ? "未校验" : methods.join(" + ")
    return "安装时校验 · " + label + "   当前文件未复核"
}

function lastCheckTimeLabel(timestamp, nowMs) {
    const value = String(timestamp || "")
    const parts = value.match(/^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})(?:\.\d{1,3})?Z$/)
    const checked = Date.parse(value)
    if (!parts || !Number.isFinite(checked) || !Number.isFinite(nowMs))
        return "时间未知"
    const date = new Date(checked)
    if (date.getUTCFullYear() !== Number(parts[1])
            || date.getUTCMonth() + 1 !== Number(parts[2])
            || date.getUTCDate() !== Number(parts[3])
            || date.getUTCHours() !== Number(parts[4])
            || date.getUTCMinutes() !== Number(parts[5])
            || date.getUTCSeconds() !== Number(parts[6]))
        return "时间未知"
    const elapsed = nowMs - checked
    if (elapsed < 0) return "时间待核实"
    const minutes = Math.floor(elapsed / 60000)
    if (minutes === 0) return "刚刚"
    if (minutes < 60) return minutes + " 分钟前"
    const hours = Math.floor(minutes / 60)
    if (hours < 24) return hours + " 小时前"
    const days = Math.floor(hours / 24)
    return days < 30 ? days + " 天前" : value.slice(0, 10)
}

function managerIdentityLabel(managerId) {
    switch (String(managerId || "")) {
    case "npm-global": return "npm Global"
    case "pnpm-global": return "pnpm Global"
    case "bun-global": return "Bun Global"
    case "pacman": return "pacman"
    case "flatpak": return "Flatpak"
    case "mise": return "mise"
    case "uv": return "uv"
    case "pipx": return "pipx"
    case "rpm": return "RPM"
    case "dpkg": return "dpkg"
    case "apt": return "APT"
    case "xdg-desktop": return "XDG Desktop"
    case "manual": return "手动登记"
    default: return String(managerId || "未知")
    }
}

function selectedInstanceOffset(record, instances) {
    if (record && record.instanceId) {
        for (let i = 0; i < instances.length; ++i) {
            if (instances[i].instanceId === record.instanceId)
                return i
        }
    }
    return 0
}

function npmGlobalIdentity(record) {
    return !!record && (record.identityManager === "npm" || record.identityManager === "npm-global")
}

function comparisonFieldCategory(key) {
    if (["currentVersion", "latestVersion", "installedSourceRevision"].indexOf(key) >= 0)
        return "version"
    if (key === "comparisonCommandPath" || key === "detailLine") return "path"
    if (["status", "risk", "installedVersionSpecifier", "updateExecutionAuthorization"].indexOf(key) >= 0)
        return "eligibility"
    if (["source", "scope", "identityManager", "identityScope", "installRoot",
         "identityPackageId", "channel", "qualifier", "architecture", "branch", "origin",
         "installedSourceUri", "updateSource", "updateSourceUri", "updateChannel",
         "updateRemoteRef", "updateInstallationScope", "updateInstallationRoot"].indexOf(key) >= 0)
        return "source"
    return key.indexOf("update") === 0 ? "evidence" : "other"
}

function comparisonCommandOwnership(record, command) {
    const owners = command && command.ownerInstanceIds
    if (!record || typeof record.instanceId !== "string" || !record.instanceId
            || !owners || typeof owners === "string" || typeof owners.length !== "number"
            || owners.length === 0 || typeof command.ownedByThisInstance !== "boolean")
        return { known: false, label: "归属未知" }
    var containsInstance = false
    for (let i = 0; i < owners.length; ++i) {
        if (typeof owners[i] !== "string" || owners[i].length === 0)
            return { known: false, label: "归属未知" }
        containsInstance = containsInstance || owners[i] === record.instanceId
    }
    if (containsInstance !== command.ownedByThisInstance)
        return { known: false, label: "归属证据不一致" }
    if (owners.length > 1)
        return { known: false, label: containsInstance ? "包含本实例；归属冲突" : "多个已知归属；存在冲突" }
    return { known: true, label: containsInstance ? "本实例" : "其他已知实例" }
}

function comparisonStateLabel(state) {
    return ({ unknown: "未知", stale: "证据过期", incomparable: "不可比较",
              different: "不同", same: "一致", equal_unverified: "同值 · 时效未核实" })[state] || "未知"
}

function updateCheckSummaryForInstances(instances) {
    var candidates = 0
    var noCandidate = 0
    var upToDate = 0
    var sameRevision = 0
    var unavailable = 0
    var cancelled = 0
    var notChecked = 0
    for (let i = 0; i < instances.length; ++i) {
        let instance = instances[i] || ({})
        let status = instance.coreUpdateStatus || "unknown"
        if (status === "candidate") ++candidates
        else if (status === "no_candidate") ++noCandidate
        else if (status === "up_to_date") ++upToDate
        else if (status === "observed_revision_matches") ++sameRevision
        else if (status === "unavailable") ++unavailable
        else if (status === "cancelled" || instance.updateCheckReason === "cancelled") ++cancelled
        else ++notChecked
    }
    var parts = [instances.length + " 个实例"]
    if (candidates > 0) parts.push("候选 " + candidates)
    if (noCandidate > 0) parts.push("无候选 " + noCandidate)
    if (upToDate > 0) parts.push("渠道最新 " + upToDate)
    if (sameRevision > 0) parts.push("修订一致 " + sameRevision)
    if (unavailable > 0) parts.push("不可用 " + unavailable)
    if (cancelled > 0) parts.push("已取消 " + cancelled)
    if (notChecked > 0) parts.push("未检查 " + notChecked)
    return parts.join(" · ")
}

function instanceUpdateCheckLabel(record) {
    const state = String(record && record.coreUpdateStatus || "unknown")
    if (state === "candidate" && record.latestVersion)
        return "候选 → " + record.latestVersion
    if (state === "up_to_date") return "渠道最新"
    if (state === "no_candidate") return "未见候选"
    if (state === "observed_revision_matches") return "修订一致"
    if (state === "unavailable") return "检查不可用"
    if (state === "cancelled" || record && record.updateCheckReason === "cancelled")
        return "已取消"
    return record && record.currentVersion === "未登记" ? "入口已登记" : "未检查"
}

function compactInventoryStatus(status) {
    const value = String(status || "未知")
    const partial = value.match(/(?:部分读取|部分来源不可用|状态不完整|管理器不可用|未安装) · (?:保留 )?(\d+) 个/)
    if (partial)
        return (value.indexOf("状态不完整") >= 0 ? "不完整"
            : value.indexOf("管理器不可用") >= 0 || value.indexOf("未安装") >= 0 ? "未安装" : "部分") + " · ≥" + partial[1]
    if (value.indexOf("管理器不可用") >= 0 || value.indexOf("未安装") >= 0)
        return "未安装"
    if (value.indexOf("来源不可用") >= 0)
        return "不可用"
    if (value.indexOf("读取失败") >= 0)
        return "读取失败"
    if (value.indexOf("读取状态不完整") >= 0 || value.indexOf("状态不完整") >= 0)
        return "不完整"
    if (value.indexOf("已扫描 · 未发现") >= 0)
        return "已扫描0"
    const count = value.match(/^(\d+) 个/)
    return count ? count[1] : value
}

function miseCheckEligibility(record, instances) {
    if (!record || record.identityManager !== "mise")
        return "所选条目不是 mise 安装实例。"
    if (!record.instanceId || !record.identityPackageId
            || record.identityPackageId.indexOf("-") === 0
            || !record.installRoot || !record.currentVersion
            || !record.channel || !record.origin)
        return "工具身份、已装版本或 mise 配置来源不完整，未查询。"
    return ""
}

function uvCheckEligibility(record, instances) {
    if (!record || record.identityManager !== "uv")
        return "所选条目不是独立 uv 安装实例。"
    if (!record.instanceId || !record.identityPackageId
            || record.identityPackageId.indexOf("-") === 0
            || !record.installRoot || !record.currentVersion)
        return "工具身份、安装路径或已装版本不完整，未查询。"
    if (record.installedVersionSpecifier)
        return "安装需求含版本约束；为避免越过固定版本，本次不查询候选。"
    return ""
}

function uvCheckResultText(record) {
    if (!record)
        return "尚未查询；候选状态未知。"
    if (record.coreUpdateStatus === "candidate") {
        let freshness = record.updateFreshness === "fresh" ? "新鲜"
                : record.updateFreshness === "stale" ? "可能过期" : "未知"
        let sourceName = record.updateSource || "PyPI"
        return "本次观测候选 %1 · 来源 %2 · 时效 %3 · 历史安装来源未知"
                .arg(record.latestVersion || "版本未知")
                .arg(sourceName)
                .arg(freshness)
    }
    if (record.coreUpdateStatus === "no_candidate")
        return "本次 PyPI 查询未发现候选；不能据此证明其他来源或渠道已是最新。"
    if (record.coreUpdateStatus === "unavailable")
        return "检查不可用：" + (record.updateCheckDetail || "原因未知")
    if (record.coreUpdateStatus === "cancelled")
        return "本次检查已取消；候选状态未知。"
    return "尚未查询 PyPI；候选状态未知，不代表已是最新。"
}

function identityScopeLabel(scope) {
    switch (String(scope || "")) {
    case "user": return "用户级"
    case "system": return "系统级"
    case "project": return "项目级"
    default: return ""
    }
}

function sourceRoleLabel(role) {
    switch (role) {
    case "historical_install_source": return "历史安装来源"
    case "current_update_query_source": return "本次查询来源"
    case "manager_metadata_affiliation": return "管理器元数据归属"
    default: return "来源角色待核实"
    }
}

function batchTargetLabel(row) {
    switch (row.checkState) {
    case "candidate": return row.candidateVersion ? "→ " + row.candidateVersion : "目标版本待核实"
    case "identity_mismatch": return "候选身份不符"
    case "no_candidate": return "未发现候选"
    case "observed_revision_matches": return "观测修订一致"
    case "up_to_date": return "渠道版本一致"
    case "unavailable": return "检查不可用"
    case "cancelled": return "检查已取消"
    default: return "暂无候选证据"
    }
}

function sourceWithIdentityScope(source, scope) {
    const label = String(source || "")
    const scopeLabel = identityScopeLabel(scope)
    if (!label.length || !scopeLabel.length || label.indexOf(scopeLabel) >= 0)
        return label
    return label + " · " + scopeLabel
}

function inventorySourceLabel(source, scope) {
    const label = String(source || "来源未知")
    const scopeLabel = identityScopeLabel(scope)
    const suffix = scopeLabel.length ? " · " + scopeLabel : ""
    return suffix.length && label.endsWith(suffix)
        ? label.slice(0, label.length - suffix.length) : label
}

function orbitEditGeometryEqual(a, b) {
    const keys = Object.keys(a)
    if (keys.length !== Object.keys(b).length)
        return false
    for (let key of keys) {
        const left = a[key], right = b[key]
        if (!right || Math.abs(left.x - right.x) > 0.01
                || Math.abs(left.y - right.y) > 0.01
                || left.scale !== right.scale || left.visible !== right.visible)
            return false
    }
    return true
}

function wideOrbitRect(index, stageWidth, stageHeight) {
    const spec = wideOrbitGeometry[index]
    const w = Math.max(index === 3 ? 190 : 150,
        Math.min(260, spec.width * stageWidth / 1098))
    const h = 60
    const x = Math.max(0, (stageWidth - w) * spec.x + spec.dx * stageWidth / 1098)
    const y = Math.max(0, (stageHeight - h) * spec.y + spec.dy * stageHeight / 387)
    return { x: Math.min(Math.floor(Math.max(0, stageWidth - w) / 16) * 16, x),
             y: Math.min(Math.floor(Math.max(0, stageHeight - h) / 16) * 16, y),
             width: w, height: h }
}

function wideOrbitLayoutFits(stageWidth, stageHeight, visibleWidth) {
    const rects = []
    for (let i = 0; i < wideOrbitGeometry.length; ++i) {
        const a = wideOrbitRect(i, stageWidth, stageHeight)
        rects.push(a)
        if (a.width > stageWidth || a.height > stageHeight
            || a.x + a.width > visibleWidth)
            return false
        for (let j = 0; j < i; ++j) {
            const b = rects[j]
            const gap = i === 4 && j === 3 ? 12 : 6
            if (!(a.x + a.width + gap <= b.x || b.x + b.width + gap <= a.x
                  || a.y + a.height + gap <= b.y || b.y + b.height + gap <= a.y))
                return false
        }
    }
    return rects[5].y - (rects[0].y + rects[0].height) >= 24
        && stageHeight - (rects[4].y + rects[4].height) >= 24
}
