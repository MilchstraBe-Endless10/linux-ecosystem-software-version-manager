---
name: cosmos-cli-update
description: 用「Linux 全生态软件版本管理中心」的无头接口检查并更新本机所有 AI Agent CLI / 全局命令行工具（npm、pnpm、Bun、pipx、uv、mise）。当用户要求「更新所有 CLI」「升级 AI Agent 工具」「检查哪些命令行工具有新版本」「用版本管理中心更新软件」时使用。触发词：更新 CLI、升级 Agent CLI、cosmos-cli-update、agent-cli、update-all、更新所有命令行工具。
---

# Cosmos CLI 更新 Skill（任意 AI Agent 可调用）

本 Skill 调用本机「Linux 全生态软件版本管理中心」的无头接口（`--agent-cli`），复用软件内真实适配器与更新引擎，检查并更新 npm / pnpm / Bun / pipx / uv / mise 管理的 CLI 工具。不需要打开图形界面，不需要 sudo。

## 可执行文件

```bash
COSMOS_BIN="$(command -v cosmos_software_version_manager || true)"
[ -z "$COSMOS_BIN" ] && [ -x /usr/bin/cosmos_software_version_manager ] && COSMOS_BIN=/usr/bin/cosmos_software_version_manager
if [ -z "$COSMOS_BIN" ]; then echo "cosmos_software_version_manager 未安装（Arch 包：cosmos-software-version-manager）" >&2; exit 2; fi
```

## 统一只读命令（`cosmos` 启动器）

安装后提供 `cosmos` 命令（未安装时可设 `COSMOS_BIN=/path/to/cosmos_software_version_manager`）：

| 目的 | 命令 | 说明 |
|---|---|---|
| 只读状态（离线） | `cosmos status` | 本机清单计数与来源诊断；不联网、不修改系统 |
| 只读任务队列 | `cosmos queue` | 只读 `task-queue.json` 快照（暂停意图、预算、任务、审计），不派发/不取消/不写文件 |
| 只读故障诊断 | `cosmos recovery` | 从持久化任务队列生成 FR-17 四块只读诊断（已知事实 / 尚不确定 / 可执行操作 / 潜在影响），不自动回滚 |
| Agent CLI 接口 | `cosmos agent-cli status\|check\|update-all\|update` | 等价于 `cosmos_software_version_manager --agent-cli ...` |

统一只读命令输出 `schema: "cosmos.cli.v1"`；可用 `--cli-output <path>` 另存 JSON。只读命令不提供 pacman / flatpak 等系统级执行入口，系统级更新只能走 GUI 受控流程。

## 命令（直接调用可执行文件）

| 目的 | 命令 | 说明 |
|---|---|---|
| 只读状态（不联网） | `"$COSMOS_BIN" --agent-cli status` | 列出所有 AI Agent CLI 实例与当前版本 |
| 只读检查（联网查询候选） | `"$COSMOS_BIN" --agent-cli check` | 查询 npm/pnpm/Bun/pipx/uv/mise 候选版本，不执行更新 |
| 更新全部 | `"$COSMOS_BIN" --agent-cli update-all` | 检查并更新所有有候选的 CLI，更新后自动重新扫描核验 |
| 更新单个实例 | `"$COSMOS_BIN" --agent-cli update --agent-cli-instance <instanceId>` | 只更新指定实例 |
| 同时写入文件 | 追加 `--agent-cli-output /path/result.json` | 把同一份 JSON 写入文件 |

所有命令输出 JSON（`schema: "cosmos.agent-cli.v1"`）。退出码：`0` 成功；`1` 有更新失败；`2` 参数错误。

## 推荐流程

1. 先 `status` 看当前版本（不联网，秒级）。
2. 需要更新时直接 `update-all`（内部先检查候选，再逐个更新，最后重新扫描核验版本）。
3. 读取 JSON：
   - `summary`：`total` / `candidates` / `upToDate` / `unavailable` / `unknown`
   - `updates[]`：`instanceId`、`manager`、`packageId`、`fromVersion`、`toVersion`、`command`、`state`（`succeeded` / `failed` / `skipped`）、`verified`（重新扫描是否核验到目标版本）、`detail`、`outputTail`
   - `skipped[]`：被跳过的实例及原因（例如 mise 语言运行时）
   - `instances[]`：更新后重新扫描得到的实例列表
4. 向用户汇报：更新成功数量、失败项及 `detail`/`outputTail`、仍不可用或未授权的实例。

## 示例

```bash
COSMOS_BIN=/usr/bin/cosmos_software_version_manager
"$COSMOS_BIN" --version
"$COSMOS_BIN" --agent-cli status | python3 -c 'import json,sys; d=json.load(sys.stdin); print(d["summary"])'
"$COSMOS_BIN" --agent-cli update-all --agent-cli-output /var/tmp/cosmos-cli-update.json
```

## 规则

- 只处理 AI Agent CLI 来源（npm / pnpm / Bun / pipx / uv / mise）；mise 语言运行时（node / python / go / rust 等）默认跳过，需要时用 `update --agent-cli-instance <id>` 显式更新。
- 不运行 sudo，不修改系统包（pacman 等由软件 GUI 的受控流程处理）。
- npm 查询沿用软件已保存的只读查询授权；未授权的 npm 实例显示 `unavailable`，不会绕过授权。
- 单条更新命令超时 300 秒；`outputTail` 已脱敏并截断到 1200 字符。
- 更新命令：npm `install -g pkg@ver`、pnpm `add -g pkg@ver`、Bun `add -g pkg@ver`、pipx `upgrade pkg`、uv `tool upgrade pkg`、mise `upgrade tool@ver`。
