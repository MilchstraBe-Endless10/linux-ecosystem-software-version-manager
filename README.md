# Linux Ecosystem Software Version Manager

Linux 全生态软件版本管理中心：发现本机所有软件与安装实例，统一管理版本、来源、更新计划与执行。Qt 6 Qt Quick/QML + C++ 桌面应用，配套只读无头 CLI 与项目级 Agent Skill。

## 当前状态

- 8 个页面：工作台、软件清单、AI Agent / CLI、更新任务、来源与适配器、系统洞察、故障恢复、设置与偏好；另有项目依赖审计子页。设置 / 来源 / 洞察与恢复页按需懒加载，纯逻辑辅助函数拆入 `src/qtquick/logic.js`。
- 10 个适配器：pacman、apt/dpkg、rpm、flatpak、npm 全局、pnpm 全局、Bun 全局、pipx、uv、mise；只读盘点与候选检查，区分用户级 / 系统级范围。
- 系统级更新边界：GUI 不直接获取 root；系统更新经任务级权限服务 / Broker / Polkit 且需要显式计划与确认，不静默执行。AUR 更新委托 `yay` / `paru` 在交互终端执行（不使用 `--noconfirm`）；Omarchy 标准更新覆盖 AUR 时阻止重复派发。
- Flatpak 用户范围更新执行：计划可用时锁定候选 commit 执行 `flatpak update --user --noninteractive --app`，更新后回读 `flatpak info --show-commit` 核验，记录写入 `flatpak-updates.json`。
- 桌面入口只读更新源检查：解析 AppImage `.upd_info`（`gh-releases-zsync`）与 Electron `app-update.yml`，只读检查不下载、不替换、不执行 AppImage。
- AppImage 安全替换（显式确认）：仅对带候选检查记录、精确 GitHub Releases HTTPS 资产 URL、大小上限与 SHA-256 摘要的 `gh-releases-zsync` 目标可用；下载后校验哈希与 `.upd_info` 同源，同目录备份 + 原子替换 + 核验，失败自动恢复，支持按新旧哈希校验的显式回滚；不改桌面入口、不改文件名。
- 统一任务队列：排队、并发上限、暂停 / 恢复、取消、R2-N1 重试预算、审计与持久化（`task-queue.json`）；失败后提供 FR-17 四块只读故障恢复诊断（已知事实 / 尚不确定 / 可执行操作 / 潜在影响），不做自动回滚、不提供未经验证的恢复按钮。
- AI Agent CLI 更新：支持 npm / pnpm / Bun / pipx / uv / mise 的用户级 CLI 检查、手动更新、排队与取消；更新后重新扫描核验。B3 高级自动更新默认关闭，采用独立 `auto-update-whitelist.json` 精确实例白名单，仅允许用户级 CLI 与已验证来源；系统包、AUR、语言运行时、固定版本、项目依赖与来源变化等一律 fail-closed。
- 通知摘要 / 日报：默认关闭的可选每日 / 每周只读摘要（`notification-digest.json`），仅应用前台运行时按计划生成；不改变后台检查或自动更新设置，桌面通知不可用或关闭时如实记录，不伪造成功。
- 无头 CLI：`cosmos status|queue|recovery|agent-cli ...`（或 `--cli` / `--agent-cli`），只读查看本地清单、队列、恢复诊断与 Agent CLI 状态 / 检查 / 更新；不开放 pacman / flatpak / AUR 系统级执行入口。配套项目 Skill `cosmos-cli-update`。
- 只读能力：候选检查、只读更新计划、批量只读预检、PATH 冲突、多实例拓扑、项目依赖审计、快照 / 诊断导出、通知历史与免打扰、更新检查策略、适配器启停。

### 已知验证边界

- **P1-4 真实事务 GUI 输入框链路复测**：不能通过人为重复执行真实系统更新来复测，只能等本机下一次真实系统更新时执行；当前状态为「待下次真实系统更新时复测」，详见 [开发进度记录](docs/PROGRESS.md) 的「验证边界说明」。
- 其他真实端到端边界（AUR 真机构建安装、真实桌面通知投递、真实 GitHub Releases 下载替换 AppImage、Omarchy 标准更新路径等）与逐项验证证据同样记录在 [docs/PROGRESS.md](docs/PROGRESS.md)；未验证项不宣称已通过。
- 暂不做：Snap / Homebrew / Nix、源码构建自动更新、fwupd、AUR 内置构建、通用回滚。
- 本仓库为公开快照；本地开发工作区中的内部记录、未脱敏文档与视觉素材不在此提交。

## 文档

- [开发进度记录](docs/PROGRESS.md)
- [PRD V3.3](docs/Linux全生态软件版本管理中心_PRD_V3.3_Relay已联通_首轮审查与开发基线准备.md)
- [ADR-001 · Qt Quick 与 Flutter 架构评估](docs/ADR-001%20·%20Qt%20Quick%20与%20Flutter%20架构评估.md)
- [GUI 框架选型研究报告](docs/Linux全生态软件版本管理中心_2026_GUI框架选型研究报告.md)

## 构建与验证

Requirements: Qt 6.8 with Core, Gui, Qml, Quick, QuickControls2, DBus, Network; CMake 3.21 or newer; C++17 compiler.

```bash
cmake -S src/qtquick -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target cosmos_software_version_manager --parallel 1
./build/cosmos_software_version_manager --self-test
./build/cosmos_software_version_manager --cli status
```

开发构建可加 `-DCOSMOS_FAST_DEV_BUILD=ON`（`main.cpp` 使用 `-O1`，默认 Release 仍为 `-O3`）。核心模块测试位于各 `src/core/*` 目录，可使用 CMake / `ctest` 单独构建运行；GUI / QML 交互测试目标为 `workbench_interaction_tests`。

Arch 打包脚本与安装后审计位于 `packaging/`（`makepkg`、`audit-install.sh`、`cosmos` 启动器）。
