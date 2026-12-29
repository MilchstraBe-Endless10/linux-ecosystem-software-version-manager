# Linux Ecosystem Software Version Manager

Linux 全生态软件版本管理中心：发现本机所有软件与安装实例，统一管理版本、来源、更新计划与执行。

## 当前状态

- 8 个页面：工作台、软件清单、AI Agent / CLI、更新任务、来源与适配器、系统洞察、故障恢复、设置与偏好；另有项目依赖审计子页。
- 10 个适配器：pacman、apt/dpkg、rpm、flatpak、npm 全局、pnpm 全局、Bun 全局、pipx、uv、mise。
- AI Agent CLI 自动更新（npm / pnpm / Bun / pipx / uv / mise），更新后自动重扫核验。
- 无头 CLI（`--agent-cli status/check/update-all/update`）与 Skill `cosmos-cli-update`，任意 AI Agent 可调用。
- 只读能力：候选检查、只读更新计划、批量只读预检、PATH 冲突、多实例拓扑、项目依赖审计、快照/诊断导出、通知历史与免打扰、更新检查策略、适配器启停。
- Flatpak 用户范围更新执行：计划可用时锁定候选 commit 执行 `flatpak update --user --noninteractive --app`，更新后回读 `flatpak info --show-commit` 核验，记录写入 `flatpak-updates.json`。
- 本仓库为公开快照；完整生产源码与视觉素材在本地开发工作区。

## 文档

- [开发进度记录](docs/PROGRESS.md)
- [PRD V3.3](docs/Linux全生态软件版本管理中心_PRD_V3.3_Relay已联通_首轮审查与开发基线准备.md)
- [ADR-001 · Qt Quick 与 Flutter 架构评估](docs/ADR-001%20·%20Qt%20Quick%20与%20Flutter%20架构评估.md)
- [GUI 框架选型研究报告](docs/Linux全生态软件版本管理中心_2026_GUI框架选型研究报告.md)

## 构建 GUI 原型

Requirements: Qt 6.8 with Core, Gui, Qml, Quick, and QuickControls2; CMake 3.21 or newer; and a C++17 compiler.

    cmake -S experiments/gui-qtquick -B experiments/gui-qtquick/cmake-build -DCMAKE_BUILD_TYPE=Release
    cmake --build experiments/gui-qtquick/cmake-build --parallel
    experiments/gui-qtquick/cmake-build/gui_qtquick_poc --self-test
