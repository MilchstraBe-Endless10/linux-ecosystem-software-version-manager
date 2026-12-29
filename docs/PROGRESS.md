# 开发进度记录

本文件记录每一项已完成的工作、改动内容、验证证据、当前进度与下一步。每次完成任务后更新并推送到 GitHub（分支 `codex/frontend-complete-v3`，PR #23）。时间均为 Asia/Shanghai（UTC+8）。

## 当前进度（2026-12-29 18:30）

| 阶段 | 状态 |
|---|---|
| R13.2 Arch 打包 / 安装 / 升级 / 卸载 / 安装后审计 | 已完成并验证（`5d57e69`） |
| PR #23 CI `flatpak-real-cli` 排障与恢复 | 已完成，CI 通过（`f9769f5`） |
| P1-1 Flatpak 用户范围更新执行 | 已完成并验证（`59d8950`，CI 运行 52497300272 success） |
| P1-2 AUR 委托 yay/paru 更新 | 进行中 |
| P1-3 桌面入口更新源只读检查（GitHub Releases / AppImage updinfo） | 待开始 |
| P1-4 真实事务 GUI 输入框链路复测 | 待下次真实系统更新时执行 |
| P2 统一任务队列、故障恢复诊断增强、页面懒加载 / Main.qml 拆分、性能、无头 CLI 扩展、通知摘要 / 日报、B3 自动更新白名单、AppImage 安全替换 | 待开始 |
| 暂不做 / 后续：Snap / Homebrew / Nix、源码构建自动更新、fwupd、AUR 内置构建、通用回滚 | 后续按需 |

## 完成记录

### 2026-12-29 18:05 · P1-1 Flatpak 用户范围更新执行（提交 `59d8950`）

- **改动文件**
  - 新增 `src/core/flatpak/flatpak_update_execution.hpp`、`src/core/flatpak/flatpak_update_execution.cpp`、`src/core/flatpak/update_execution_tests.cpp`
  - 修改 `src/core/flatpak/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`
  - 修改 `tests/flatpak_cli_real_integration.cpp`、`tests/flatpak_cli_real_integration.py`、`tests/software_model_broker_e2e.cpp`
- **做了什么**
  - 仅支持 `scope == "user"` 的 Flatpak 应用更新：校验 App ID / arch / branch / remote 白名单、拒绝 `local` remote、要求当前与目标 commit 为不同的 64 位小写十六进制标识。
  - 更新命令固定为 `flatpak update --user --noninteractive --app --arch=<arch> --commit=<target64hex> <appId>//<branch>`，锁定候选检查时观察到的目标 commit；退出码 0 后必须用 `flatpak info --show-commit --arch=<arch> --user <appId> <branch>` 回读，回读失败 / 超时 / commit 不等于目标一律记 `verification_failed`，不宣称更新生效。
  - GUI 模型新增 `flatpakUpdateExecutionBusy/Status/Records` 与 `executeFlatpakUpdateForSelectedInstance()`：重新生成当前计划 → 校验 → 异步执行更新 → 异步回读 → 记录并持久化 `flatpak-updates.json` → 实际启动过更新时触发重新扫描。系统范围仍被阻断。
  - Main.qml 新增「执行用户范围更新（锁定 commit）」按钮与执行状态文本，仅当计划 `executionAvailable === true` 且非扫描 / 非合成视图时可用；计划影响文案区分可执行与不可执行。
- **验证**
  - 本地核心测试 10/10 通过（含新增 `flatpak_update_execution_tests`），无编译警告；GUI 应用构建通过。
  - CI 运行 52497300272（Flatpak 1.18.6）success：10/10 核心测试通过；真实集成输出 `user stable update applied and verified; beta/system refs preserved`，后续断网检查确认 commit 不再变化；system stable 与 user beta 未被改动；system scope 与同 commit 请求被拒且不调用进程。
- **当时进度**：P1 第 1 项完成，下一步进入 P1-2 AUR 委托 yay/paru 更新。

### 2026-12-29 17:00 · PR #23 CI `flatpak-real-cli` 排障（提交 `731c5be` … `f9769f5`）

- **改动文件**：`.github/workflows/flatpak-cli-integration.yml`、`tests/flatpak_cli_real_integration.py`、`src/core/project/project_dependency_audit.cpp`、`src/core/flatpak/flatpak_cli_adapter.cpp`、`src/qtquick/main.cpp`。
- **做了什么**
  - 适配 PPA 当前 Flatpak 1.18.x（patch ≥ 4）；Qt 6.8 无 `QJsonObject::cbegin/cend` 改用 `constBegin/constEnd`；GCC 13 C++17 无 `unordered_set::contains` 改用 `count()/find`。
  - 按 Flatpak 1.18.6 行为调整隔离合成仓库：先导出 runtime stable + beta 分支并 `build-update-repo`，通过同一 HTTP 测试 remote 安装 runtime 后再构建 / 安装应用；system 安装前先安装 system runtime；reexport 时跳过已 finalize 的 `build-finish`。
- **验证**：CI 运行 52486709744 success；集成断言全部通过（冷缓存 `--cached` 预期失败、candidate 查询只写 summary 缓存、已安装 commit 不变、断网 unavailable 等）。
- **当时进度**：PR #23 CI 恢复全绿，下一步开始 P1-1 Flatpak 更新执行。

### 2026-12-29 16:32 · R13.2 Arch 包安装 / 升级 / 卸载与安装后审计（提交 `5d57e69`）

- **改动文件**：`packaging/PKGBUILD`、`packaging/cosmos-software-version-manager.install`、`packaging/audit-install.sh`、`src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`.agents/skills/cosmos-cli-update/SKILL.md`。
- **做了什么**
  - 正式化 PKGBUILD（真实 Arch 依赖、optdepends、install 脚本、`!lto` / `!debug`），新增安装 / 升级 / 卸载钩子；新增 33 项安装后权限审计脚本（包归属、权限属主、无 setuid/setgid、无 world-writable、无 file capabilities、D-Bus / Polkit 配置、CLI `--version` 与 `--agent-cli status` 等）。
  - 新增 `cosmos_software_version_manager --version`（`0.1.0`）。
- **验证**
  - `makepkg` Release 构建成功；真实 `pacman -U` 安装、`0.1.0-1 → 0.1.0-2` 升级、卸载、重装全部通过；审计 33 项 0 失败；安装版 GUI 与 CLI 真机验证通过；Release 测试 `pacman_update_verification_tests`、`pacman_update_history_store_tests` 通过。
- **当时进度**：R13.2 完成，下一步处理 PR #23 CI 与 P1。

### 2026-12-29 15:07 · 公开仓库初始导入（提交 `6375269`）

- **改动**：将 R13.1 项目快照（`src/`、`tests/`、`tools/`、`packaging/`、`assets`、`experiments/` 原型与 `.agents/skills/cosmos-cli-update/`）导入公开分支并开启 PR #23（draft，base `main`）；个人与内部记录保留在本地工作区，不进入公开仓库。

## 约定

- 每完成一项开发：更新本文件（时间、提交、改动文件、做了什么、验证证据、当时进度），随代码一起提交并推送到 PR #23。
- 只记录已验证的事实；未验证或失败项明确标注。
