# 开发进度记录

本文件记录每一项已完成的工作、改动内容、验证证据、当前进度与下一步。每次完成任务后更新并推送到 GitHub（PR #23 已合并到 `main`，合并提交 `b8c6b06`；后续记录推送到 `main`）。时间均为 Asia/Shanghai（UTC+8）。

## 验证边界说明（2026-12-30）

### P1-4 真实事务 GUI 输入框链路复测：只能等下次真实系统更新时复测

- **结论**：P1-4 目前**不能也不应通过人为重复执行真实系统更新来复测**；它只能在本机下一次真实、由用户主动发起的系统更新事务中，按真实 GUI 输入框链路完成复测。在下次真实系统更新发生前，P1-4 状态保持「待下次真实系统更新时执行」，不宣称已通过。
- **原因**：
  - 该链路验证的是「真实系统更新事务进行中，GUI 的确认 / 密码 / 人工介入输入框与 Broker / Polkit / 终端交互链路是否按预期出现、接收输入并回传结果」。这要求真实 `pacman` / Omarchy 更新事务处于进行中，无法用离线 stub、self-check 或 QML 测试替代。
  - 本项目的测试边界明确禁止把真实系统更新（如 `pacman -Syu`、Omarchy 标准更新）当作测试步骤运行；在本机生产环境人为制造系统更新事务会改变系统状态，且可能因中断、锁冲突、部分升级或快照回滚造成真实风险。
  - 使用合成事务、假输入框或伪造 Broker 响应只能证明局部映射与状态机，不足以证明真实事务中的权限交互、输入焦点、终端 / 图形确认与服务端响应一致；把这些当作 P1-4 通过会误导验收。
- **下次真实系统更新时的复测清单**（届时按实际事务记录证据并更新本文件）：
  1. 在 GUI 发起或由用户触发的真实系统更新中，确认更新预检、计划指纹、确认对话框与密码 / 人工介入输入框按设计出现，输入焦点与控件可用。
  2. 验证确认后 Broker / Polkit / 终端交互确实收到输入并继续事务；取消或拒绝时不授予执行权限、不启动事务。
  3. 验证真实事务完成 / 失败 / 中断后，GUI 与统一任务队列、故障恢复只读诊断、历史记录一致；如实记录退出码、输出与核验结果。
  4. 复测只在用户主动进行的真实系统更新窗口执行，不为此额外触发系统更新；不把该次真实更新之外的合成验证记作 P1-4 已复测。
- **现有已覆盖范围（不等同于 P1-4 通过）**：预检投影 / 确认状态机 / 取消与 stale 检查由 `--self-test` 与核心 / QML 测试覆盖；真实 GUI 中的输入框链路仍未在真实事务中验证。

## 当前进度（2026-12-30 17:08）

| 阶段 | 状态 |
|---|---|
| R13.2 Arch 打包 / 安装 / 升级 / 卸载 / 安装后审计 | 已完成并验证（`5d57e69`） |
| PR #23 合并到 main | 已合并（`b8c6b06`；合并前 CI `flatpak-real-cli` 在 `ae76b21` 通过；PR 标题/描述已更新为最终交付状态） |
| 最新 main 重打包 / 安装 / 安装后审计 / 真实桌面冒烟 | 已完成并验证（`0.1.0-1` 重装；`audit-install.sh` 35 checks / 0 failures；安装版 GUI 在真实 Hyprland/Wayland 以目标 1440×900 复验通过；1030 宽为 Hyprland 自动列宽、仅紧凑布局，不作为目标尺寸验收） |
| 小宽度前端自适应布局修复（QML） | 已完成并验证（提交 `8a8870e`；17 项响应式 QML 测试通过；系统包重装后 `Main.qml` 哈希一致，`audit-install.sh` 35 checks / 0 failures，`--self-test` 29 passed；安装版视觉预览 1030×1030 真实桌面冒烟通过；真实扫描冒烟出现既有启动 ANR 观察，见下） |
| 1030 紧凑工作台与预览模式重排（QML） | 已完成源码修复与 24 项 QML 测试（提交 `87abb6e`；新包 sha256 `7f16a6f3...` 已构建；解包版真实数据 1030×1030 冒烟无 ANR）；系统安装待本次 sudo `pacman -U` 完成 |
| PR #23 CI `flatpak-real-cli` 排障与恢复 | 已完成，CI 通过（`f9769f5`） |
| P1-1 Flatpak 用户范围更新执行 | 已完成并验证（`59d8950`，CI 运行 52497300272 success） |
| P1-2 AUR 委托 yay/paru 更新 | 已完成并本地验证（`838179c`；未在真机执行真实 AUR 构建安装） |
| P1-3 桌面入口更新源只读检查（GitHub Releases / AppImage updinfo） | 已完成并本地验证（`0b65114`；未在真实 GUI 中点击检查，真实 GitHub API 解析用本地只读请求验证） |
| P1-4 真实事务 GUI 输入框链路复测 | 待下次真实系统更新时执行 |
| P2-1 统一任务队列（排队 / 暂停 / 取消 / R2-N1 重试预算） | 已完成并本地验证（`9ce03c0`；2026-12-30 已用真实 GUI + 用户级 uv 工具 `pygments` 验证更新、排队、暂停、取消、重扫与核验，见 `cc14410`） |
| P2-2 故障恢复只读诊断增强（FR-17 四块信息：已知事实 / 尚不确定 / 可执行操作 / 潜在影响） | 已完成并本地验证（`0f99cad`；只读诊断，不做自动回滚，未提供可执行恢复按钮） |
| P2-3 页面懒加载 / Main.qml 拆分 / 性能（设置 / 来源 / 洞察与恢复页懒加载；纯逻辑拆入 `logic.js`） | 已完成并本地验证（`ffa3850`；未做全部页面文件级拆分与受控性能基准） |
| P2-4 无头 CLI 扩展（统一只读 `--cli status / queue / recovery` 与 `cosmos` 启动器） | 已完成并本地验证（`0607c7f`；未重新安装 Arch 包验证 `/usr/bin/cosmos` 落盘） |
| P2-5 通知摘要 / 日报（默认关闭的可选每日/每周只读摘要） | 已完成并本地验证（`1ff2dd9`；仅应用前台运行时按计划生成，未在真实桌面通知服务上验证投递） |
| P2-6 B3 自动更新白名单 | 已完成并本地验证（`1de4aaf`；未在真实 GUI 中驱动真实自动更新全链路，未在真实桌面窗口截图检查） |
| P2-7 AppImage 安全替换 | 已完成并本地验证（`743a263`；核心原子替换 / 校验 / 回滚有测试覆盖，未在真机对真实 AppImage 执行网络下载与替换） |
| 自检 6 项失败与设置页 QML 基线 | 已完成并本地验证（`06986f7`；`--self-test` 全部 32 项 passed，设置页 QML 基线 passed） |
| 全量 GUI/Broker 测试与真实 AI Agent CLI 更新链路 | 已完成并本地验证（`cc14410`；172 个 QML 测试函数覆盖、`software_model_broker_e2e` passed、真实 GUI 更新/排队/暂停/取消/重扫核验 passed；P1-4 仍待下次真实系统更新） |
| 暂不做 / 后续：Snap / Homebrew / Nix、源码构建自动更新、fwupd、AUR 内置构建、通用回滚 | 后续按需 |

## 完成记录

### 2026-12-30 16:17（16:35 更新） · 小宽度前端自适应布局修复（QML，提交 `8a8870e`）

- **改动文件**：`src/qtquick/Main.qml`、`tests/qml/tst_main_window_interactions.qml`、`docs/PROGRESS.md`。
- **做了什么**
  - 新增 `condensedSidebar` 断点：`1000 <= width < 1320` 使用 212px 侧栏，保留品牌文字、导航标签与系统健康卡；`width < 1000` 保持 icon-only 紧凑侧栏（`compactSidebar` 断点由 `< 1320` 调整为 `< 1000`），并为图标导航项增加名称与计数的 ToolTip。
  - 修复紧凑侧栏品牌 Row 的 `x`/`width` 绑定循环，改为紧凑时固定 36px 宽度并居中；调整 condensed 下侧栏边距、字号、间距和导航内容偏移。
  - 新增 `compactHeroineX`：`compactOrbit` 布局下人物/服装图层按侧栏实际宽度避让（`max(width * 0.20, navWidth + width * 0.56 * 46 / 835.5 + 2)`），避免加宽侧栏后压住人物。
  - 工作台概览指标在 condensed 断点下使用 88px 列宽与字号 20/11，使 1280 宽仍保留 4 个指标。
- **验证**
  - QML 响应式定向测试 13 个函数 + 4 data 项全部通过（`/tmp/qml-responsive-3.log`，17 passed / 0 failed，无 QWARN / binding loop）。
  - 17 个响应式/几何 QML 测试全量通过（`/tmp/qml-responsive-5.log`，19 passed / 0 failed，含 init/cleanup）；修复 `test_all_visible_orbit_capsules_keep_clearance_at_supported_sizes` 中 1280 宽 navWidth 期望为 212 后通过（`/tmp/qml-orbit-fix.log`）。
  - `git diff --check` 通过。
  - 重打包产物 `/tmp/cosmos-pkg-src/packaging/cosmos-software-version-manager-0.1.0-1-x86_64.pkg.tar.zst`（sha256 `b09a59ec6b373aef81fbcac8d51212351478c4e4c278769a2ed3122541c79ae6`）包内 `Main.qml` sha256 `0823d060ad91e96f3f2b9bdb9f03fc80c70d55fbdc14cb2e0abce95cbfb104b4` 与仓库一致；解包到 `/tmp/cosmos-pkg-newroot` 后验证：
    - 隔离 XDG + offscreen + `dbus-run-session` 的 `--self-test`：29 项 self-check passed / 0 failed（`/tmp/cosmos-selftest-new/selftest.log`）。
    - 真实 Hyprland/Wayland 桌面冒烟 1030×1030（`--fixed-size-hints --reduced-motion`）：窗口 `[445,38] 1030x1030`，condensed 212px 侧栏显示品牌、导航标签与健康卡，只读扫描 1313 pacman / 4 npm 全局 / 76 桌面入口 / 0 errors，OpenGL AMD RX 550 radeonsi，无 QML 错误/警告、无 Hyprland ANR；截图 `/tmp/cosmos-layout-new-1030/screenshot.png`。
    - 真实 Hyprland/Wayland 桌面冒烟 1280×720（`--fixed-size-hints --reduced-motion`）：窗口 `[320,193] 1280x720`，condensed 侧栏与 4 个概览指标正常，只读扫描 1313 pacman / 4 npm 全局 / 76 桌面入口 / 0 errors，无 Hyprland ANR；截图 `/tmp/cosmos-layout-new-1280/screenshot.png`。
  - 系统安装（16:28 完成）：通过 `request_terminal` 输入 sudo 密码执行 `sudo pacman -U --noconfirm /tmp/cosmos-pkg-src/packaging/cosmos-software-version-manager-0.1.0-1-x86_64.pkg.tar.zst`，退出码 0；`0.1.0-1 → 0.1.0-1` 重装，Net Upgrade Size 0.00 MiB，Build Date 2026-12-30 16:07:05，Install Date 2026-12-30 16:28:37，post-transaction hooks 完成 system bus / icon cache / desktop MIME cache 更新。系统 `/usr/share/cosmos-software-version-manager/qml/Main.qml` sha256 `0823d060ad91e96f3f2b9bdb9f03fc80c70d55fbdc14cb2e0abce95cbfb104b4` 与仓库/包内一致；`/usr/bin/cosmos_software_version_manager` sha256 `879393c5748b39a7efafc29df650c05bd5c849c63333a2140ff23cdebe25206f` 与包内一致。
  - 安装后 `packaging/audit-install.sh`：退出码 0，`35 checks, 0 failures`（`/tmp/cosmos-audit-install-adaptive.log`）；安装版 `--self-test`（隔离 XDG + offscreen + `dbus-run-session`）：退出码 0，29 passed / 0 failed（`/tmp/cosmos-selftest-installed/selftest.log`）。
  - 安装版真实桌面视觉验证：`/usr/bin/cosmos_software_version_manager --visual-reference --size 1030x1030 --fixed-size-hints --reduced-motion` 在 Hyprland/Wayland 工作区 9 启动，窗口 `[445,38] 1030x1030`，日志确认加载 `/usr/share/cosmos-software-version-manager/qml/Main.qml`，无 QML 错误、无 Hyprland ANR 对话框；截图 `/tmp/cosmos-installed-visualref-1030/screenshot.png` 显示 condensed 212px 侧栏（品牌/导航标签/健康卡）与紧凑工作台正常。
  - 安装版真实数据冒烟（1030×1030 / 1280×720）：加载新 QML，只读扫描 1313 pacman / 4 npm 全局 / 76 桌面入口 / 0 errors，新侧栏与 4 指标正常渲染；但两次启动中 Hyprland 出现「Application Not Responding」对话框（日志显示扫描 5.1–8.3 s 与启动阶段主线程持久化耗时，疑似既有启动主线程阻塞/ANR 观察，非本次布局断言失败；`--capture` 的既有 ANR 观察也未修改）。同一包二进制与 QML 的解包版（`/tmp/cosmos-pkg-newroot`）真实数据 1030×1030 / 1280×720 冒烟均无 ANR，截图 `/tmp/cosmos-layout-new-1030/screenshot.png`、`/tmp/cosmos-layout-new-1280/screenshot.png`。
- **未验证边界**：安装版真实数据冒烟出现启动阶段 Hyprland ANR 对话框（布局与新 QML 加载正常；解包版同文件真实数据冒烟无 ANR）；P1-4 等真实环境边界不变；`--capture` 在真实 Wayland 触发 ANR 的观察未修改。

### 2026-12-30 17:05 · 1030 紧凑工作台与预览模式重排（提交 `87abb6e`）

- **改动文件**：`src/qtquick/Main.qml`、`tests/qml/tst_main_window_interactions.qml`。
- **做了什么**
  - `compactWorkbench` 去掉 `!visualReferenceMode && !stressEnabled` 例外，`--visual-reference` 与压力测试在 `width < 1100` 也使用 inventory-first 紧凑工作台，不再把宽屏主视觉与轨道胶囊硬压进小窗口。
  - 紧凑横幅高度上限 216 → 224、宽高比 0.26 → 0.29；人物图层右裁切从 21% 降到 12%，猫位置从 0.52 移到 0.44，标题顶部内边距在高度 >= 200 时 7 → 12，减少小宽度裁切与拥挤。
  - condensed 侧栏健康卡保留完整证据，同时恢复 `compactMotionToggle`（右上角 38×28，标题行预留宽度）；`visualReferenceMode` 下隐藏该开关避免与合成健康卡重叠。
- **验证**
  - 24 项响应式/紧凑/预览 QML 测试全量通过（`/tmp/qml-responsive-rework.log`，含 init/cleanup，0 failed）；`test_tiled_workbench_title_stack_uses_rendered_text_bounds` 对 condensed 健康卡与 motion toggle 的期望已同步更新并复跑通过（`/tmp/qml-compact-rework2.log`）。
  - 重打包产物 `/tmp/cosmos-pkg-src/packaging/cosmos-software-version-manager-0.1.0-1-x86_64.pkg.tar.zst` sha256 `7f16a6f30886f0348d8a9615cce38ddf304f69fdfacd6e57db64413fd8a36836`，包内 `Main.qml` sha256 `b65c3cea685d597452e7eced64de097b2f40d364b0e32c684ecfb1ce5a24de40` 与仓库一致。
  - 解包版真实数据 1030×1030 冒烟：窗口 `[445,38] 1030x1030`，扫描 1313 pacman / 4 npm / 76 桌面入口 / 0 errors，新横幅人物完整、布局正常，无 ANR；截图 `/tmp/cosmos-compact2-real-1030/screenshot.png`。
  - 解包版 `--visual-reference` 1030×1030 已走紧凑横幅与 inventory-first，不再出现宽屏轨道布局，截图 `/tmp/cosmos-visualref-compact2-1030/screenshot.png`；预览夹具只有 5 行合成数据，因此表格下方留白是预览数据量所致。
  - 系统安装：待本次 sudo `pacman -U` 完成；安装后需核对系统 `Main.qml` 哈希并重跑 `packaging/audit-install.sh`、安装版 `--self-test` 与 1030 真实桌面冒烟。
- **未验证边界**：系统安装版尚未替换为本次重排后的 QML；P1-4 等真实环境边界不变；`--capture` 在真实 Wayland 触发 ANR 的观察未修改。

### 2026-12-30 14:26（15:27 更新） · 合并 PR #23、最新 main 重打包、系统安装审计与真实桌面冒烟

- **合并**：PR #23 从草稿转 ready，按 `--match-head-commit ae76b21` 合并到 `main`（合并提交 `b8c6b06`）；合并前 `flatpak-real-cli` CI 通过、Capy review findings 0、mergeable clean；PR 标题/描述已更新为最终交付状态。
- **改动文件**：本轮未改源码；更新 `docs/PROGRESS.md`。
- **打包**：
  - 从 `origin/main`（`b8c6b06`）导出干净归档到 `/tmp/cosmos-pkg-src`，在 `/tmp/cosmos-pkg-src/packaging` 执行 `env -u MAKEFLAGS makepkg -f --noconfirm`，退出码 0，产物 `cosmos-software-version-manager-0.1.0-1-x86_64.pkg.tar.zst`（23M，sha256 `ca1e943aaf726c115a3daf3b9455ac0edf33ac0e97689411fcf224cb97998729`）。
  - 说明：当前宿主内存/CPU 压力较大，默认 `-O3` 编译 `main.cpp` 超过 15 分钟被工具超时中止；随后仅在 `/tmp/cosmos-pkg-src/packaging/PKGBUILD` 临时加入 `-DCOSMOS_FAST_DEV_BUILD=ON`（`main.cpp` 使用 `-O1`）完成本地打包，仓库 `packaging/PKGBUILD` 未改动，默认 Release `-O3` 仍保留。`makepkg` 输出 `WARNING: Package contains reference to $srcdir`（GUI 二进制内嵌编译期 `pacman_update_worker` 路径 `/tmp/cosmos-pkg-src/packaging/src/build/pacman-core/pacman_update_worker`），未影响包内验证。
- **系统安装与安装后审计（15:25 完成）**：通过 `request_terminal` 由用户输入 sudo 密码执行 `sudo pacman -U --noconfirm /tmp/cosmos-pkg-src/packaging/cosmos-software-version-manager-0.1.0-1-x86_64.pkg.tar.zst`，退出码 0；输出 `warning: ... is up to date -- reinstalling`，`0.1.0-1 → 0.1.0-1` 重装，Net Upgrade Size +1.43 MiB，Installed Size 29.97 MiB，Build Date 2026-12-30 14:08:50，Install Date 2026-12-30 15:25:07；post-transaction hooks 完成 system bus / icon cache / desktop MIME cache 更新。系统 `/usr/bin/cosmos_software_version_manager` sha256 `879393c5748b39a7efafc29df650c05bd5c849c63333a2140ff23cdebe25206f` 与包内二进制一致（旧为 `f84a414307efe38d20083abb6a1b5b300dcc55765ac9eb37259ba4b0dd81a72c`）。
  - `packaging/audit-install.sh`：退出码 0，`35 checks, 0 failures`（`/tmp/cosmos-audit-install-final.log`）；包归属、权限属主、无 setuid/setgid/world-writable/file capabilities、无 test/fixture 产物、D-Bus/Polkit 配置、`--version`、headless `--agent-cli status`、system D-Bus activation probe 等全部 PASS。宿主既有 system broker PID 1689509 未停止/未修改。
- **包内容验证（不依赖系统安装）**：将产物解包到 `/tmp/cosmos-pkg-root` 验证安装布局：
  - `--version` → `cosmos_software_version_manager 0.1.0`；`packaging/cosmos --version`（`COSMOS_BIN` 指向包内二进制）→ 同上。
  - `--self-test`（隔离 XDG + offscreen + `dbus-run-session` + `QT_LOGGING_TO_CONSOLE=1`）：退出码 0，29 项 `self-check passed`、0 项 failed（`/tmp/cosmos-staged-selftest-final.log`）。
  - `--agent-cli status`：退出码 0，`schema=cosmos.agent-cli.v1`，`summary={total:4, unknown:4, candidates:0, unavailable:0, upToDate:0}`。
  - 包内 QML 为新版：`AgentCliPage.qml` 含 `autoUpdatePaused` 3 处（旧系统安装 0 处）；包内二进制 sha256 `879393c5748b39a7efafc29df650c05bd5c849c63333a2140ff23cdebe25206f` 与旧系统二进制不同；包文件权限无 setuid/setgid/world-writable，无 test/fixture 产物。
- **真实桌面冒烟（包内二进制）**：Hyprland 0.57.2 / Wayland `wayland-1`，HDMI-A-1 1920x1080，切换到空工作区 9，隔离 XDG 后启动 `/tmp/cosmos-pkg-root/usr/bin/cosmos_software_version_manager --size 1440x900 --reduced-motion`：
  - 窗口 class `cosmos_software_version_manager`、标题「Linux 全生态软件版本管理中心」、几何 `[445,38] 1030x1030`，`visible=true mapped=true`；未出现 Hyprland ANR 对话框。
  - 只读扫描完成：1313 pacman 包、4 npm 全局包、76 桌面入口、0 errors，用时 6733 ms；渲染器 `opengl` / `AMD Radeon RX 550 Series (radeonsi, polaris11, ACO, DRM 3.64, 7.3.11-1-omarchy)`、`software OpenGL: false`、`backdrop blur: enabled`；日志无 QML 错误/警告。
  - 外部 `grim -g "445,38 1030x1030"` 截图 `/tmp/cosmos-desktop-smoke3/desktop-smoke.png`（566K），工作台、软件清单 1318 行与真实数据正常显示；随后关闭进程并恢复工作区 8。
  - 系统安装后使用安装版 `/usr/bin/cosmos_software_version_manager` 在同一 Hyprland/Wayland 工作区 9 再次冒烟：窗口 class/title 与尺寸 `[445,38] 1030x1030` 相同，扫描 1313 pacman / 4 npm 全局 / 76 桌面入口 / 0 errors（7109 ms），OpenGL AMD RX 550 radeonsi、backdrop blur enabled；外部 `grim` 截图 `/tmp/cosmos-desktop-smoke-installed/desktop-smoke.png`（584K），无 Hyprland ANR、日志无 QML 错误/警告；随后关闭进程并恢复工作区 8。
  - **宽度纠正（15:48）**：上述 1030×1030 是 Hyprland scrolling 布局 `column_width = 0.49` 自动列宽（约 0.49 × 2100），不是请求的 1440×900；1030 宽在 QML 中触发 `compactSidebar`（width < 1320）与 `compactWorkbench`（width < 1100）紧凑布局（侧栏仅图标、无右侧详情），不能当作目标尺寸视觉验收。已改用 `--size 1440x900 --fixed-size-hints` 在真实 Hyprland/Wayland 复验：窗口浮动为 1440×900（位置 `[240,103]`），完整侧栏标签、顶部状态卡与详情面板正常显示；扫描 1313 pacman / 4 npm / 76 桌面入口 / 0 errors（7558 ms 与 6193 ms 两次），OpenGL AMD RX 550 radeonsi、backdrop blur enabled，无 ANR、日志无 QML 错误/警告；截图 `/tmp/cosmos-desktop-smoke-1440/desktop-smoke.png`、`/tmp/cosmos-desktop-smoke-1440b/desktop-workbench.png`。后续真实桌面冒烟必须断言实际窗口几何等于目标尺寸，不再把合成器自动列宽当作通过。
  - 观察（未修改）：带 `--capture` 的两次真实 Wayland 启动均触发 Hyprland「Application Not Responding」对话框（疑似 `QQuickWindow::grabWindow()` 抓取路径阻塞主线程）；普通启动不受影响，本轮真实桌面冒烟改用外部 `grim` 截图。
- **未验证边界**：P1-4 仍待下次真实系统更新；AUR 真机构建安装、真实桌面通知投递、真实 AppImage 联网替换、Omarchy 标准更新路径未执行；`--capture` 在真实 Wayland 触发 ANR 的观察未修改；其余真实端到端边界不变。

### 2026-12-30 12:20 · 全量 GUI/Broker 测试收尾与真实 AI Agent CLI 更新链路验证（提交 `cc14410`）

- **改动文件**：`src/qtquick/AgentCliPage.qml`、`src/qtquick/MagicCore.qml`、`src/qtquick/Main.qml`、`src/qtquick/main.cpp`、`tests/qml/tst_main_window_interactions.qml`、`tests/qtquick_test_main.cpp`、`tests/software_model_broker_e2e.cpp`、`docs/PROGRESS.md`。
- **做了什么（逐项根因与修复）**
  - **设置页 QML 基线布局**：把「界面与动效」`displayPreferences` 卡片移到「更新检查策略」`globalPolicyCard` 之前，使 `settingsDenseRows` / `settingsSolidSurfaces` / 更新检查暂停开关都位于首屏视口内；QML 设置页测试保留布局 polish 等待与真实鼠标命中验证。
  - **MagicCore 轨道 Canvas 冻结**：移除 `softwareOrbitFront` 的动态 `canvasSize` 绑定（保留 `renderTarget: Canvas.Image`），修复 phase 变化时 Canvas 先按 64 后按 158 尺寸初始化导致 onPaint 执行但 `toDataURL` 画面冻结；`test_native_front_and_back_orbits_share_core_phase` 通过。
  - **短视口 workbench 图片就绪断言**：紧凑布局下隐藏的 `workbenchHeroineTrain` 按设计 `source=""`，测试改为可见图片要求 `Image.Ready`、隐藏图片要求 `Image.Null`；不削弱视觉/安全断言。
  - **QML 测试宿主 Broker 隔离**：`tests/qtquick_test_main.cpp` 在无 fake/process/broker fixture 的测试分支改用 `PACMAN_WORKER_BROKER_TEST`，避免 QML stub 访问宿主真实 system bus 上已安装的 `pacman_update_broker`；`test_pacman_confirmation_uses_current_plan_and_core_model` 通过。
  - **E2E 隔离与测试夹具修复（不削弱断言）**：
    - `pacmanUpdateWorkerExecutablePath()` 在 `COSMOS_SOFTWAREMODEL_BROKER_E2E` 下直接返回编译期 `PACMAN_UPDATE_WORKER_PATH`（隔离 session-bus 测试 worker），不再被构建目录遗留的同名 `pacman_update_worker` 抢占；这是历史 Broker-unknown 失败的真实根因（E2E 误连宿主真实 system broker，返回 Omarchy 根上下文拒绝而非隔离 Broker 的 unknown 预检）。
    - `clickNamed` 在发送真实鼠标点击前自动把目标滚动到 Flickable / ScrollView 视口内（模拟用户滚动），修复设置页通知开关等屏幕外控件点击落到窗口外导致的测试假失败。
    - npm 只读计划测试断言同步到当前更明确的产品文案（`versionConstraint` 为「未记录（npm 全局安装不保存版本约束或 pin）」、`dependencyImpact` / `scriptImpact` 为「未读取到已安装 package.json；…未评估」），保留「必须显式表达未知 / 未评估」的要求；阻塞计划兼容「未知」或「未记录」前缀。
    - T3 批量选择测试按 QML `safeBatchUpdateChoices` 的过滤与排序计算 UI 索引（不再用未排序模型索引点击错误复选框）；首页 npm 轨道摘要期望同步为当前文案「Bun ≥2 个包」。
  - **真实 AI Agent CLI 更新、排队、暂停、取消、重扫、核验验证**：
    - 无头接口：本机用户级 uv 工具 `pygments` 2.19.2（无版本约束 receipt）被 `--agent-cli check` 识别为 candidate 2.21.1；`--agent-cli update --agent-cli-instance <pygments>` 执行 `uv tool upgrade pygments`，结果 `state=succeeded`、`fromVersion=2.19.2`、`toVersion=2.21.1`、`verified=true`、`verifiedVersion=2.21.1`；重扫实例 `currentVersion=2.21.1`、`status=up_to_date`。
    - 真实 GUI（`/var/tmp/cosmos-build/cosmos_software_version_manager --size 1440x900 --reduced-motion --no-backdrop-blur`，Xvfb + 隔离 XDG，`UV_TOOL_DIR` 指向真实用户 uv 工具；pygments 重新降级到 2.19.2 后由真实 GUI 检查得到候选 2.21.1）：
      1. 点击「暂停派发」→ `task-queue.json` `paused=true`，审计 `queue_paused`。
      2. 在 AI Agent / CLI 页选中 pygments 点击「立即更新此实例」→ `task-1` 入队 `queued`，pygments 保持 2.19.2。
      3. 在更新任务页点击「取消排队」→ `task-1` 状态 `cancelled`，审计保留 `cancelled`，pygments 保持 2.19.2；取消后暂停状态文案同步为「当前没有待派发更新」。
      4. 再次入队 `task-2`；点击「恢复派发」后立即点击「暂停派发」→ 审计 `queue_resumed` / `revalidated` / `started` / `queue_paused`；`task-2` 在暂停状态下继续执行并进入 `verifying`；重新扫描约 19 秒后 `task-2` `succeeded`（`已更新并核验：2.19.2 → 2.21.1`），`agent-cli-updates.json` 记录 `verified=true`，`uv tool list` 显示 `pygments v2.21.1`，审计最终包含 `verified`。
    - 真实 GUI 观察到的队列 UI 小缺陷同步修正：暂停且有排队任务时更新按钮显示「等待派发…」而非「正在更新…」（`Main.qml` / `AgentCliPage.qml`）；更新记录不再重复显示「已更新 · 已更新并核验」；暂停时取消排队任务后顶部状态同步为暂停等待计数或「当前没有待派发更新」。
- **验证**
  - QML `workbench_interaction_tests`：全量 172 个非 data 测试函数全部覆盖、0 产品失败（第一批 119 个通过、`/tmp/qml-full2.log` 在 600 秒超时前无失败；剩余 53 个在 `/tmp/qml-remain.log` 通过；唯一 `cleanupTestCase` 失败是命令误传 `_data` 函数名，已单独重跑 `test_workbench_minimum_scale_keeps_readable_content`：`Totals: 5 passed, 0 failed`、`EXIT=0`，`/tmp/qml-last.log`）。
  - `software_model_broker_e2e`（`ctest -R '^software_model_broker_e2e$'`）：`1/1 Test #1: software_model_broker_e2e ........ Passed 25.10 sec`，`100% tests passed`，`EXIT=0`（`/tmp/e2e-run9.log`）；覆盖真实 SoftwareModel → Core 门控 → session-bus 测试 worker → 隔离 Broker → Main.qml 全链路（含 Broker-unknown 无授权阻断、npm 只读计划、T3 批量预检、通知设置、首页语义筛选等）。
  - 主应用最终重建（`/tmp/build-main-final.log`）：`EXIT=0`；`--self-test`（隔离 XDG + offscreen + `dbus-run-session`）：`EXIT=0`，29 项 self-check 输出 `passed`、无失败项（`/tmp/selftest-final3.log`）。
  - 真实 GUI 证据：`/tmp/agent-cli-check.json`、`/tmp/agent-cli-update.json`、`/tmp/cosmos-gui-final.png`、`/tmp/cosmos-gui-cancelled.png`、`/tmp/cosmos-gui-queued-paused.png`；隔离数据 `/tmp/cosmos-gui-real/data/Cosmos/cosmos-software-version-manager/task-queue.json` 与 `agent-cli-updates.json`。
  - 未验证边界：P1-4 仍只能等下次真实系统更新复测；AUR 真机构建安装、真实桌面通知投递、真实 AppImage 联网替换、Omarchy 标准更新路径未在本轮执行；打包文件本轮未改动，未重新执行 `makepkg` / `pacman -U` 安装审计（保留 R13.2 `5d57e69` 证据，避免再次改动系统已安装包）；CI 仍只覆盖 flatpak 核心。
- **当时进度**：全量 GUI/Broker 测试与真实 Agent CLI 更新 / 排队 / 暂停 / 取消 / 重扫 / 核验完成；P1-4 保持「待下次真实系统更新时复测」，其余真实端到端边界按需复测。

### 2026-12-30 11:05 · 修复剩余 6 项 self-check 失败与设置页 QML 基线（提交 `06986f7`）

- **改动文件**：`src/qtquick/main.cpp`、`src/qtquick/Main.qml`、`tests/qml/tst_main_window_interactions.qml`。
- **做了什么（逐项根因与修复）**
  - **Pacman read-only preflight**：raw 脚本夹具 `printf` 格式串中的双反斜杠转义改为单反斜杠，避免脚本输出错误格式导致只读预检夹具解析失败。
  - **Coverage report**：取消扫描夹具补充 `SoftwareRecord cancelledRecord`（`softwareId=pacman:cancelled-self-check`、`instanceId=pacman-cancelled-self-check-instance`），覆盖报告与模型行重新对齐。
  - **Pacman confirmation Core bridge**：旧 self-check 直接调用已移除的 `execute_confirmed_system_update` 执行器签名且没有路由/程序夹具，无法证明新 worker 架构的权限门控；改为在临时目录创建私有可执行 `pacman` 夹具与 `SystemUpdateExecutablePolicy`（仅测试可注入、`require_root_owned=false`），断言 `prepare_confirmed_system_update` 返回 `ready`，而 `SystemUpdateProcessExecutor(make_unavailable_system_update_authorization_provider(), corePolicy).start(...)` 返回 `blocked` / `executor_available=false` / `permission_state=unavailable` / 详情含「任务级系统权限服务」/ 无 `execution_id` 与输出；同时修复 `pacmanUpdateExecution()` 的 `hasBoundVerification` 要求 `m_pacmanVerification.executionId` 非空，避免空 `executionId` 被误判为绑定而返回旧 `blocked` 而非 `stale`。
  - **Async cancellation timing**：`findRow` 原来只匹配 `InstanceIdRole`（稳定 ID 为 `vi1:...`），但调用传入 `flatpak:org.example.AppA/B` 软件 ID，导致行号为 -1；改为同时匹配 `InstanceIdRole` 或 `SoftwareIdRole`。首轮取消期望按当前 Flatpak 适配器契约修正：取消发生在 remote-ls 查询进行中时，AppA/AppB 都未发起候选查询并标记 `cancelled`（`coreUpdateStatus=unknown`、`updateCheckReason=cancelled`、`updateCheckDetail=检查已取消，未发起后续查询`、`latestVersion=检查已取消`、覆盖报告 `candidate_count=0`、`cancelled_check_count=2`、`update_checks=partial`）。
  - **Completed-run snapshot persistence**：UV 夹具改为真实临时安装目录（`uv-tools/browser-use`，含 `bin` / `lib` / `pyvenv.cfg` / `uv-receipt.toml`）并让 inventory runner 输出该真实安装路径；`targetIdentity` 补齐 `channel=latest` 与 `origin=https://pypi.org/simple`，使稳定实例 ID 与 UvAdapter 实际生成 ID 一致，候选隔离查询与第二轮策略重扫均可执行。权限断言不再要求 Qt 权限枚举与 `ReadOwner|WriteOwner` 完全相等（Qt 6.12 同时报告 `ReadOwner|WriteOwner|ReadUser|WriteUser`），改为要求 owner/user 读写位存在、无组/其他权限位、无任何执行位。
  - **Flatpak Core adapter**：`coreStatusLabel` 增加 `installedVersion` 参数并在两处调用点传入（`record.currentVersion` 与 `InstalledVersionRole`）；当来源修订变化且版本关系为 `incomparable`/`unknown` 但已装版本号与候选版本号相同（均为 opaque `"1.0"`）时返回「版本号相同 · 来源修订不同」，不再误报「存在新来源修订 · 版本关系未知」。
  - **URL 脱敏破坏实例 ID（新发现产品缺陷）**：self-check 诊断发现 `redactSensitiveUrlsInText` 会把包含 `https://pypi.org/simple|;` 的 UV 稳定实例 ID 中 `|` 贪婪并入 URL，经 `QUrl::FullyEncoded` 变为 `%7C`，导致覆盖报告 `instance_id` 与模型/候选对账 ID 不一致（`only_in_report` / `only_in_inventory` 非空、`uvInstanceEvidence` 查找为空）。修复为把 `|` 视为 URL 尾部分隔符保留在 URL 外，脱敏后实例 ID 保持原样，同时仍去除 URL 用户信息 / 查询串 / 片段。
  - **设置页 QML 基线**：`Main.qml` 设置页左列把「更新检查策略 / 自动检查」卡片移到最上方（暂停开关位于首屏视口内，仍保持原有控件与绑定），`tests/qml/tst_main_window_interactions.qml` 在读取暂停开关几何前增加 `verify(waitForPolish(mainWindow))`（P2-3 懒加载页首次切换需要一帧完成布局 polish，不改断言与交互步骤）。
- **验证**
  - 主应用构建 `/var/tmp/cosmos-build` 目标 `cosmos_software_version_manager`：`EXIT=0`。
  - `--self-test`（全新隔离 XDG + `QT_QPA_PLATFORM=offscreen` + `dbus-run-session`）：退出码 0，全部 32 项 self-check 输出 passed（含本次修复的 Coverage report、Pacman read-only preflight projection、Pacman confirmation Core bridge、Async cancellation timing、Completed-run snapshot persistence、Flatpak Core adapter；以及既有 Unified task queue / Recovery diagnostics / Notification digest / Auto-update whitelist / AppImage replacement 等）。
  - `MainWindowInteractions::test_update_check_policy_settings_are_connected_to_software_model`：`Totals: 3 passed, 0 failed, 0 skipped`（真实鼠标点击暂停开关，窗口坐标 `itemOriginWindowLogical=(302,229)` 位于视口命中区）。
- **下一步**：全量 `workbench_interaction_tests` 复测、构建并运行 `software_model_broker_e2e` 排查历史 Broker-unknown 失败、真实 AI Agent CLI 更新 / 排队 / 取消 / 暂停 / 重扫核验测试。

### 2026-12-29 22:04 · P2-7 AppImage 安全替换（提交 `743a263`）

- **改动文件**
  - 新增 `src/core/appimage/CMakeLists.txt`、`src/core/appimage/appimage_replace.hpp`、`src/core/appimage/appimage_replace.cpp`、`src/core/appimage/appimage_replace_tests.cpp`
  - 修改 `src/core/desktop/desktop_update_source.hpp`、`src/core/desktop/desktop_update_source.cpp`、`src/core/desktop/desktop_update_source_tests.cpp`、`src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`、`tests/qtquick_test_main.cpp`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - 新增 `appimage_replace` 核心模块（Qt6::Core，fail-closed、不执行 AppImage）：
    - 替换请求严格校验：仅 `source_kind=appimage-gh-releases-zsync`、`check_state/relation=candidate`、精确版本 / 资产名 / 资产大小（>0 且 ≤1 GiB）/ SHA-256（64 位十六进制或 `sha256:<hex>`）；下载地址必须为 HTTPS `github.com/<owner>/<repo>/releases/download/<tag>/<asset>`，无用户信息 / 查询串 / 片段且 owner/repo/asset 与检查记录完全一致。
    - 目标路径安全校验：必须是规范绝对路径；拒绝 `/usr`、`/opt`、`/etc`、`/var`、`/bin`、`/sbin`、`/lib*`、`/boot`、`/root`、`/proc`、`/sys`、`/dev`、`/run`、`/snap`、`/nix`、`/lost+found` 等受保护系统目录；目标必须是当前用户拥有的普通文件、非符号链接、硬链接数 1、非空；父目录必须是当前用户拥有的真实目录且不允许组 / 其他用户写入（系统级或 root 拥有目标一律阻止，不绕过系统级人工确认）。
    - 下载文件校验 `verify_downloaded_appimage`：位于目标目录内的普通暂存文件、当前用户所有、硬链接数 1；大小与 SHA-256 必须匹配；必须识别为 AppImage 且 `.upd_info` 为受支持的 `gh-releases-zsync`，owner/repo 与资产模式均与检查记录同源。
    - 原子替换 `replace_appimage_file`：暂存文件权限固定 0700（不继承旧文件权限位 / 扩展属性）；旧文件先原子重命名到同目录隐藏备份 `.<name>.cosmos-backup-...`；fsync 目录；暂存文件原子重命名为目标；再次 fsync 并核验新目标大小 / SHA-256；任何步骤失败均尝试恢复旧版，无法恢复时保留备份路径并如实报错，不宣称成功。
    - 显式回滚 `rollback_appimage_file`：仅接受本应用生成的备份文件名与同目录备份；要求当前目标 SHA-256 等于替换记录的新哈希、备份 SHA-256 等于旧哈希；原子恢复旧版、核验旧哈希、设置 0700 并清理回滚暂存文件；哈希不一致或备份异常一律拒绝且不改动文件。
  - 扩展 `desktop_update_source`：解析 GitHub Releases API 资产 `digest` 字段的 `sha256:<64hex>` 为 `matched_asset_sha256`（非法或缺失保持为空）；只读检查记录新增持久化 `matchedAssetSize` 与 `matchedAssetSha256`。
  - GUI 模型集成（`src/qtquick/main.cpp`）：
    - 新增属性 `appImageReplacePreview`、`appImageReplacePending`、`appImageReplaceStatus`、`appImageReplaceBusy`、`appImageReplaceRecords`。
    - 预览 `buildAppImageReplacePreview` 仅在以下条件满足时可准备：选中唯一 `xdg-desktop` 记录、`desktopUpdateKind=appimage-gh-releases-zsync` 且有 `appImagePath`、存在匹配该实例 / 来源坐标 / 资产模式的候选检查记录、检查记录已装版本与当前版本一致、请求与目标路径校验通过、统一任务队列无同目标 / 同资源活动任务、该检查记录未被已完成的替换消费；缺失候选记录、缺失 SHA-256 摘要、系统路径、来源不一致等均返回阻断原因（保持只读）。
    - `prepareAppImageReplacement()` 只保存待确认计划并提示，不下载不替换；`cancelAppImageReplacement()` 清除待确认计划（执行中不可取消）；`confirmAppImageReplacement()` 重新计算预览并核对实例 / 检查 ID / 目标 / 来源 / 资产名 / URL / SHA-256 / 大小 / 版本等未变化后才开始：在目标目录创建 0600 `NewOnly` 暂存文件，HTTPS 手动重定向最多 5 次且仅允许 `github.com`（重新按资产 URL 校验）、`objects.githubusercontent.com`、`release-assets.githubusercontent.com`；不发送 cookie / auth；120 秒超时；流式写入并严格限制不超过预期大小；完成后校验大小 / SHA-256 / `.upd_info` 同源，再调用核心原子替换。
    - 成功 / 失败 / 自动恢复旧版均写入 `appimage-replacements.json`（AppDataLocation，QSaveFile 原子写 + 0600；加载时超过 1 MiB、非 JSON 对象或缺少 records 数组 fail-closed 不加载不覆盖）；记录包含替换 ID、实例、检查 ID、目标、备份路径、来源、资产名 / 大小 / SHA-256、版本、新旧哈希与大小、新权限 0700、`verifiedByHash` / `verifiedByUpdinfo`、状态与时间；成功后触发本机重新扫描。下载失败、校验失败、替换失败或自动回滚均保留历史并清理暂存文件，目标未改动或已恢复旧版。
    - `rollbackAppImageReplacement(replacementId)` 仅对状态为 `replaced` 的记录执行，调用核心校验新旧哈希与备份路径后恢复旧版，更新记录为 `rolled_back` 并触发本机重新扫描；失败记录错误但不改状态。记录 getter 动态附加 `backupAvailable` / `rollbackAvailable`。
    - `--self-test` 新增 `appImageReplaceSelfCheck`（摘要解析、受保护路径、下载 URL 校验、请求校验拒绝缺失摘要 / 系统目标 / 非 gh-releases-zsync），输出 `AppImage replacement self-check passed`（失败位 268435456）。
  - `Main.qml`：在详情「更新计划」页为带 `appImagePath` 的 `xdg-desktop` 实例新增「AppImage 安全替换（显式确认）」面板：状态、目标路径、资产名 / 大小 / 版本、SHA-256（缺失时显示保持只读）、阻断 / 就绪原因、准备按钮（仅 `canPrepare=true` 且非扫描 / 非执行中可用）、按哈希核验的恢复旧版按钮（仅存在可回滚备份记录时可见）、状态文本、最近替换记录与边界声明；新增确认对话框 `appImageReplaceDialog`，显示目标、版本 / 来源 / 资产 / 大小、SHA-256 与完整边界说明（0700 不继承旧权限、备份保留、不执行 AppImage、不授予 B3、不绕过系统级人工确认），只有点击「确认下载并安全替换」才调用 `confirmAppImageReplacement()`，取消调用 `cancelAppImageReplacement()`。只读检查面板与既有测试契约保持不变。
  - `tests/qtquick_test_main.cpp` 新增 AppImage 替换 stub（预览阻断 / 就绪、准备 / 取消 / 确认 / 回滚调用计数与替换记录）；`tests/qml/tst_main_window_interactions.qml` 新增 `test_appimage_safe_replacement_requires_prepare_and_confirmation`。
- **验证**
  - 核心模块：独立构建 `/var/tmp/cosmos-appimage-test` 并运行 `appimage_replace_tests` 全部通过（`appimage_replace_tests: all checks passed`，覆盖请求 / URL / 摘要 / 受保护路径校验、符号链接 / 硬链接 / 组可写父目录拒绝、下载文件大小 / 哈希 / 非 AppImage / 不同源 / 不同目录 / 符号链接拒绝、原子替换成功且新文件 0700 不继承旧 0777、备份内容与路径、显式回滚恢复旧版并清理临时文件、哈希不符 / 非法备份路径拒绝回滚、校验失败与目录不可写时保留旧版且不留备份）；独立构建 `/var/tmp/cosmos-desktop-test` 并运行 `desktop_update_source_tests` 全部通过（含 digest 解析与非法摘要）；主构建 `ctest -R '^(appimage_replace_tests|desktop_update_source_tests|auto_update_whitelist_tests)$'` 3/3 通过。
  - 主应用构建 `/var/tmp/cosmos-build` 目标 `cosmos_software_version_manager` EXIT=0，无编译警告。
  - QML：新增 `MainWindowInteractions::test_appimage_safe_replacement_requires_prepare_and_confirmation` 通过（无候选检查记录时准备按钮禁用且显示只读检查原因；边界声明含「不绕过系统级」与「0700」；就绪后点击准备只保存待确认计划并打开确认对话框；对话框显示目标 / SHA-256 / 权限与边界；取消不确认、不产生记录；再次准备并确认后产生 `replaced` 记录与「已安全替换」状态；回滚按钮出现，点击后记录变为 `rolled_back` 且状态为「已回滚」；桌面更新检查 / 手动检查 / pacman 确认 / 执行计数均未变化）。
  - 相关既有 QML 回归批量通过（12 passed，0 failed）：`test_appimage_safe_replacement_requires_prepare_and_confirmation`、`test_desktop_update_source_panel_is_read_only_and_requires_plan`、`test_all_five_detail_tabs_receive_real_clicks`、`test_detail_panel_switches_to_full_page_without_losing_controls`、`test_notification_digest_card_default_off_and_manual_actions`、`test_auto_update_whitelist_default_off_and_management`、`test_lazy_pages_load_on_first_visit_and_stay_alive`、`test_recovery_diagnostics_four_blocks_are_read_only`、`test_settings_only_policy_projection_is_deferred_on_homepage`、`test_workbench_notification_entry_opens_existing_history_without_checking`。
  - `--self-test`：`AppImage replacement self-check passed`、`Auto-update whitelist self-check passed`、`Notification digest self-check passed`；既有 6 项环境相关失败项不变。
  - 隔离 XDG 离屏真实应用冒烟 15s：加载 `Main.qml`，只读扫描 1313 pacman 包 / 4 npm 全局包 / 76 桌面入口 / 0 errors，无 QML 报错 / Binding loop。
  - 损坏 `appimage-replacements.json` 启动 8s：文件 SHA-256 前后一致（未覆盖），无 QML 报错。
  - 未验证边界：未在真机对真实 AppImage 执行一次真实 GitHub Releases 下载 + 替换（不以系统更新或替换真实软件作为测试；核心下载后校验 / 原子替换 / 自动恢复 / 显式回滚由合成 ELF AppImage 夹具单测覆盖，模型网络下载与重定向链路由代码审查 + QML stub 测试覆盖，未做真实联网端到端）；真实 GitHub 资产若 API 未提供 `digest: sha256:...` 摘要会按 fail-closed 保持只读阻止替换（需重新检查且 API 返回摘要后才可用）；替换采用同路径原子覆盖，保留原文件名，桌面入口版本启发式仍可能从旧文件名读取旧版本号，替换记录以 SHA-256 / `.upd_info` 与 `latestVersion` 证明已替换（不改写桌面入口、不改名文件以避免系统 / 桌面文件副作用）；未做真实桌面窗口截图检查；CI 仍只覆盖 flatpak 核心，不编译 appimage / desktop / GUI。
- **当时进度**：P2 第 7 项完成，P2 全部 7 项完成；剩余 P1-4 真实事务 GUI 输入框链路复测（等下次真实系统更新）及非开发 / 待产品确认项。

### 2026-12-29 21:43 · P2-6 B3 自动更新白名单（提交 `1de4aaf`）

- **改动文件**
  - 新增 `src/core/autoupdate/CMakeLists.txt`、`src/core/autoupdate/auto_update_whitelist.hpp`、`src/core/autoupdate/auto_update_whitelist.cpp`、`src/core/autoupdate/auto_update_whitelist_tests.cpp`
  - 修改 `src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`、`tests/qtquick_test_main.cpp`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - 新增纯逻辑核心模块 `auto_update_whitelist`（Qt6::Core，确定性、fail-closed）：
    - 白名单默认关闭（`enabled=false`）；每条白名单项精确绑定 `instance_id + manager + scope + package_id + source_identity_id`，`entry_id = manager|scope|instance|package`；`schemaVersion=1` JSON 往返与严格校验（entry_id 一致性、仅允许用户级 CLI 管理器 npm / pnpm / bun / pipx / mise / uv、`scope=user`、来源身份非空、时间 / 结果字段合法），非法 JSON / 字段 / 超大文件一律重置为默认关闭并返回错误。
    - 资格校验 `can_add_whitelist_entry` 拒绝：系统 / 管理员权限 / 完整系统升级 / Omarchy / AUR 人工审核 / 语言运行时 / 固定版本 / 项目级依赖 / 未知资产 / 锁文件变更 / 来源变化 / 未验证来源 / 预发布 / 跨主版本 / 无更高版本；版本策略仅允许 `patch`（仅补丁）或 `minor`（次版本与补丁，默认）。
    - 评估顺序 `evaluate_candidate`：总开关关闭 → 未命中白名单 → 白名单项暂停 → 高风险阻止 → 来源变化 / 未验证来源（等待人工授权）→ 来源不可达 → 管理器冲突 → 版本策略（跨主版本 / patch 策略遇到 minor / 预发布阻止）→ `eligible`；`upsert_entry` 显式重新确认可覆盖同项并重置结果；`set_entry_paused`、`set_entry_version_policy`、`remove_entry`（删除规则不卸载软件）、`record_entry_result`（succeeded / failed / verification_mismatch / partial / skipped）。
  - GUI 模型集成（`src/qtquick/main.cpp`）：
    - `auto-update-whitelist.json` 持久化于 AppDataLocation；QSaveFile 原子写入并设 0600 权限；非普通文件 / 符号链接 / 超过大小上限 / JSON 或字段非法时 fail-closed 保持关闭且不覆盖原文件。
    - 新增属性 `autoUpdateWhitelist`（enabled、storageReady、invalid、status、notice、entries、candidates、计数）与 `autoUpdateWhitelistStatus`；新增 `setAutoUpdateWhitelistEnabled`、`addAutoUpdateWhitelistEntry(instanceId, versionPolicy)`、`setAutoUpdateWhitelistEntryPaused`、`setAutoUpdateWhitelistEntryPolicy`、`removeAutoUpdateWhitelistEntry`；`setAgentCliAutoUpdateEnabled` 转发到白名单总开关以保持 API 兼容；旧的宽泛 `agentCliAutoUpdate/enabled` QSettings 不再作为自动更新门控，由新白名单文件取代。
    - 自动模式更新任务 `agentCliUpdateJobs` 仅保留 `evaluate_candidate == eligible` 的候选并记录 `whitelistEntryId`；`maybeRunAgentCliAutoUpdate` 要求白名单开启且 entries 非空；`startAgentCliAutoUpdatePass` 对自动模式检查开关 / 空名单 / 无符合项并给出状态；命令失败与重新扫描核验结果回写白名单项 `lastResult / lastDetail / lastAttemptAtUtc`。手动 `runAgentCliAutoUpdateNow()` 仍为显式手动操作，不受 B3 自动门控授权范围影响。
    - 候选安全事实由真实扫描记录构造：来源身份取 `query:` 查询指纹或非 `unknown` 的 URI / 来源依据；未验证来源标记 `source_verified=false` 并进入等待人工授权（不加入白名单）；来源身份变化标记 `source_changed`；与统一任务队列活跃任务（同 target / resource）或 Agent CLI 更新队列同实例标记 `manager_conflict`；系统包 / 管理员权限 / 完整升级 / AUR / 语言运行时 / 固定版本按规则阻止。
    - `--self-test` 新增 `autoUpdateWhitelistSelfCheck`（默认关闭、白名单命中、来源变化等待人工授权、系统包不可加入、固定版本不可加入、JSON 往返），输出 `Auto-update whitelist self-check passed`（失败位 134217728）。
  - `Main.qml` 设置页将原「AI Agent CLI 自动更新」卡片替换为「B3 高级自动更新（白名单）」卡片（位于更新摘要 / 日报卡片之前）：默认关闭开关（`agentCliAutoUpdateSwitch`，storageReady / invalid 控制可用）、手动按钮（`agentCliAutoUpdateRunNowButton`，文案「手动立即更新全部候选」）、白名单状态与 C2 / 系统边界声明（`autoUpdateWhitelistStatus` / `autoUpdateWhitelistNotice`）、计数摘要（`autoUpdateWhitelistSummary`）、白名单项列表（策略切换、暂停 / 恢复、移除、最近结果）、待更新候选列表（候选版本 / 管理器 / scope / 评估结果、加入策略选择、加入白名单按钮、不可加入原因）；列表使用 `Column` 容器承载 Repeater 行，避免行重叠；明确开启 B3 不改变后台检查 C2、不预存 root 权限、删除白名单不卸载软件。
  - `tests/qtquick_test_main.cpp` 新增 B3 stub：2 个候选（`npm:fixture-cli` 用户级已验证可加入；`npm:fixture-system` 系统级被阻止不可加入）、白名单增删改暂停策略状态重算与变更计数；`tests/qml/tst_main_window_interactions.qml` 新增 `test_auto_update_whitelist_default_off_and_management`。
- **验证**
  - 核心模块：独立构建 `/var/tmp/cosmos-autoupdate-test` 并运行 `auto_update_whitelist_tests` 全部通过（`auto_update_whitelist_tests: all checks passed`）；主构建 `ctest -R '^auto_update_whitelist_tests$'` 1/1 通过。
  - 主应用构建 `/var/tmp/cosmos-build` 目标 `cosmos_software_version_manager` EXIT=0，无编译警告。
  - QML：新增 `MainWindowInteractions::test_auto_update_whitelist_default_off_and_management` 通过（默认关闭与 C2 / 系统包说明；候选 0 可加入、候选 1 系统级不可加入；点击加入 → 白名单项出现；开启 → eligible；暂停 / 恢复；策略切换为 patch；移除 → 不卸载且回到规则不匹配；关闭开关；manualCheck / 确认 / 执行 / 假执行计数均未变化）。
  - 相关既有 QML 回归批量通过（9 passed，0 failed）：`test_auto_update_whitelist_default_off_and_management`、`test_agent_cli_details_are_lazy_and_keep_selection_between_pages`、`test_workbench_notification_entry_opens_existing_history_without_checking`、`test_settings_only_policy_projection_is_deferred_on_homepage`、`test_lazy_pages_load_on_first_visit_and_stay_alive`、`test_recovery_diagnostics_four_blocks_are_read_only`、`test_notification_digest_card_default_off_and_manual_actions`。
  - `--self-test`：`Auto-update whitelist self-check passed`、`Notification digest self-check passed`；既有 6 项环境相关失败项（Coverage report、Pacman read-only preflight、Pacman confirmation Core bridge、Async cancellation timing、Completed-run snapshot persistence、Flatpak Core adapter）保持不变。
  - 隔离 XDG 离屏真实应用冒烟 15s：加载 `Main.qml`，只读扫描 1313 pacman 包 / 4 npm 全局包 / 76 桌面入口 / 0 errors，无 QML 报错；默认关闭启动未创建 `auto-update-whitelist.json`。
  - 损坏白名单 fail-closed：写入非法 `auto-update-whitelist.json` 后离屏启动 8s，文件 SHA-256 前后一致（未覆盖），无 QML 报错。
  - 已开启但无匹配项集成：写入 `enabled=true` + 非匹配条目的合法 `auto-update-whitelist.json`，离屏启动 22s，文件 SHA-256 前后一致，未生成 `agent-cli` 更新记录，只读扫描 1313 pacman 包 / 4 npm 全局包 / 76 桌面入口 / 0 errors，无 QML 报错（启动不自动执行任何更新）。
  - 未验证边界：未在真实 GUI 中驱动一次真实 Agent CLI 自动更新全链路（真实 npm 记录的来源身份 / scope 若为未验证或非用户级，会按 fail-closed 显示等待人工授权 / 不可加入，不放宽核验）；`AgentCliUpdateRecord` 持久化尚未保存 / 恢复 `whitelistEntryId`，重启后历史记录不关联白名单项（同会话内已回写）；旧 `agentCliAutoUpdate/enabled` 设置文件仍留在本机但被忽略，未做迁移提示；Flatpak / AppImage 自动更新资格按 PRD §12.7 待产品确认，当前 fail-closed 阻止；未在真实桌面窗口截图检查卡片视觉；CI 仍只覆盖 flatpak 核心，不编译 autoupdate / GUI。
- **当时进度**：P2 第 6 项完成；P2 剩余 AppImage 安全替换。

### 2026-12-29 21:20 · P2-5 通知摘要 / 日报（提交 `1ff2dd9`）

- **改动文件**
  - 新增 `src/core/notify/CMakeLists.txt`、`src/core/notify/notification_digest.hpp`、`src/core/notify/notification_digest.cpp`、`src/core/notify/notification_digest_tests.cpp`
  - 修改 `src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`、`tests/qtquick_test_main.cpp`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - 新增纯逻辑核心模块 `notification_digest`（Qt6::Core，确定性、只读）：
    - `DigestSettings` 默认 `enabled=false`（可选每日/每周日报）；字段包含周期（daily/weekly）、本地时刻 `minute_of_day`（0–1439）、每周掩码 `weekday_mask`（1–127）、可选时区（空为系统本地时区）、上次生成时间 / 标题 / 正文 / 是否有内容。
    - `validate_digest_settings` 与 schemaVersion=1 的 JSON 往返；非法字段、错误类型、不支持的 schema、超大内容、非法时区或时间一律 fail-closed 重置为默认关闭并返回错误。
    - `digest_due`：按本地时区计算到期；每日同日不重复、每周同 ISO 周不重复、未到计划时刻或非选定星期不触发；非法时区 / 时间返回未到期。
    - `build_digest`：只读汇总通知历史，按 PRD §12.11.12 第 6 点分离计数——`pending_update_instances`（未解决 `update_available` 按实例 ID 去重，跨统计窗口保留待办）、`system_update_transactions`（窗口内 `system_update_*` 按 `related_run_id` 去重，不按软件包计数）、`operation_failures`（未解决失败事件，排除来源类）、`source_issues`（未解决来源不可用 / 来源检查失败）、`unread_events`、`resolved_in_window`、`events_in_window`；无变化 `has_content=false`；标题与正文明确「统计口径」与「只读汇总：不执行更新、不触发后台检查、不改变自动检查或自动更新设置」；`mark_digest_generated` 记录本次生成；`format_digest_schedule_label` 生成计划标签。
  - 模型集成（`src/qtquick/main.cpp`）：
    - `notification-digest.json` 持久化于 AppDataLocation；QSaveFile 原子写入并设 0600 权限；文件非普通文件 / 符号链接 / 超过 64 KiB / JSON 或字段非法时 fail-closed 保持默认关闭且不覆盖原文件。
    - 新增属性 `notificationDigestSettings`、`notificationDigestPreview`、`notificationDigestStatus`、`notificationDigestDeliveryState`；新增 `setNotificationDigestEnabled`、`saveNotificationDigestSchedule`（校验失败不修改设置）、`generateNotificationDigestNow`（手动生成并记录）、`copyNotificationDigestPreview`（复制只读摘要文本）。
    - 独立前台单次定时器仅在摘要启用时调度；应用启动 / 设置变更 / 保存计划后检查到期，到期生成摘要并保存 `lastGeneratedAtUtc` 与上次摘要标题 / 正文；不开启、不修改后台检查 C2、自动更新或系统配置；应用关闭期间不运行后台定时任务。
    - 投递如实记录：无变化不发送桌面提醒；有内容且桌面通知总开关开启、未免打扰时复用现有 freedesktop `org.freedesktop.Notifications`（GetCapabilities + Notify，1500ms Block），区分 `accepted` / `service_unavailable` / `outcome_unknown` / `request_failed`；桌面通知关闭或免打扰时标记 `suppressed_disabled` / `suppressed_dnd` 并仅保留应用内记录，不伪造成功。
    - `--self-test` 新增 `notificationDigestSelfCheck`（默认关闭、到期判断、JSON 往返与 fail-closed、四类计数分离、统计口径与只读声明、设置 / 预览映射），输出 `Notification digest self-check passed`（失败位 67108864）。
  - `Main.qml` 设置页新增「更新摘要 / 日报」卡片（位于设置左列底部）：默认关闭开关（`notificationDigestEnabledSwitch`）、周期 / 星期 / 小时 / 分钟选择、保存摘要计划、计划摘要与上次生成 / 本地时区、状态文本、只读摘要预览（待处理更新实例 / 完整系统升级事务 / 操作失败 / 来源异常 / 未读通知 / 窗口内事件 + 标题 + 正文）、立即生成并记录、复制摘要文本、最近投递状态；卡片明确默认关闭、不改变后台检查 C2、不执行更新。
  - 顺带修复 P2-3 懒加载页布局时机：为三个懒加载页增加始终可见的 host Item（`sourceAdapterCenterPageHost` / `updateCheckPolicyPageHost` / `evidencePageHost`）承载 Layout 尺寸，进入页面时立即同步 host 尺寸，Loader 填充 host；避免懒加载页首次进入同一 tick 内尺寸为 0；懒加载语义不变（启动仍延迟实例化，离开保留实例）。
- **验证**
  - 核心模块：独立构建 `/var/tmp/cosmos-notify-test` 并运行 `notification_digest_tests` 全部通过；主构建 `ctest -R '^notification_digest_tests$'` 1/1 通过（默认关闭、校验、JSON fail-closed、每日 / 每周 / 时区本地时刻到期、同日 / 同周重复抑制、实例与事务去重、四类计数分离、空摘要、手动记录转换）。
  - 真实应用集成（隔离 XDG + fixture 通知历史 3 条事件：`update_available` / `system_update_failed` / `source_unavailable`；`notification-digest.json` 启用 daily 00:00 UTC）：离屏运行 15s 后自动生成并写回文件——`lastGeneratedAtUtc=2026-12-29T13:19:18.501Z`、`lastDigestTitle=每日更新摘要 · 2026-12-29`、`lastDigestHadContent=true`，正文为 `待处理更新实例：1 个`、`完整系统升级事务：1 个`、`操作失败：1 项`、`来源异常：1 项`、`未读通知：3 条`、`统计窗口（最近 24 小时）：事件 3 条，已解决 0 条`，并含统计口径与只读汇总说明；通知历史 `events.json` 保持 3 条原始未读未解决记录（只读读取，未写入）。
  - 损坏设置 fail-closed：`minuteOfDay=1440` 的 `notification-digest.json` 启动 9s 后文件 SHA-256 前后一致（未覆盖）、无 QML 报错。
  - QML：新增 `MainWindowInteractions::test_notification_digest_card_default_off_and_manual_actions` 通过（默认关闭与 C2 说明、预览四项计数与统计口径、开启 → 保存每周三 10:30 → 立即生成记录 → 复制文本 → 关闭；期间 manualCheck / 确认 / 执行 / 假执行计数均未变化）。
  - 相关既有 QML 测试批量通过：`test_lazy_pages_load_on_first_visit_and_stay_alive`、`test_recovery_diagnostics_four_blocks_are_read_only`、`test_settings_only_policy_projection_is_deferred_on_homepage`、`test_workbench_notification_entry_opens_existing_history_without_checking`（合计 7 passed）。
  - 真实应用构建 EXIT=0 无编译警告；`--self-test` 输出 `Notification digest self-check passed`（其余既有 6 项环境相关失败项不变）；隔离 XDG 离屏 15s 冒烟无 QML 报错，只读扫描 1313 pacman 包 / 76 桌面入口 / 0 errors。
  - 未验证边界：未在真实桌面通知服务上验证摘要通知实际投递（离屏会话无通知服务，走 `service_unavailable` 分支，摘要仍保存在应用内）；摘要仅在应用前台运行时由定时器触发，应用关闭期间不后台运行、不创建 systemd timer（默认关闭且不强制 C2）；`weekdayMask` 核心支持多选，UI 目前单选一个星期；未在真实桌面窗口截图检查底部卡片视觉；既有基线 QML 测试 `test_update_check_policy_settings_are_connected_to_software_model` 在改动前基线 `ffa3850^` 同样因设置页内容高度超过视口而失败（pauseSwitch 不在命中区），与本项无关；CI 仍只覆盖 flatpak 核心，不编译主应用。
- **当时进度**：P2 第 5 项完成；P2 剩余 B3 自动更新白名单、AppImage 安全替换。

### 2026-12-29 20:54 · P2-4 无头 CLI 扩展（提交 `0607c7f`）

- **改动文件**
  - 新增 `packaging/cosmos`
  - 修改 `src/qtquick/main.cpp`、`src/qtquick/CMakeLists.txt`、`packaging/audit-install.sh`、`.agents/skills/cosmos-cli-update/SKILL.md`
- **做了什么**
  - 新增统一只读无头接口 `--cli <action>`（`--cli-output <path>` 可另存 JSON，schema `cosmos.cli.v1`）；argv 检测到 `--cli` 时未设置 `QT_QPA_PLATFORM` 自动使用 offscreen，无需图形会话：
    - `status`：离线只读本地清单扫描（不联网），输出 `scanStatus` / `scanDurationMs` / 来源错误、不可用、未安装计数 / `instanceCount` / 按管理器排序的 `managers` 计数；附带只读 `task-queue.json` 摘要（`available` / `state` / `paused` / `counts`）；明确 `readOnly: true`、`networkUsed: false`、`writesSystem: false`，不提供系统级执行入口。
    - `queue`：只读加载 `task-queue.json`（上限 4 MiB，`QJsonDocument` + `TaskQueue::from_json` fail-closed），输出 `paused`、`maxConcurrentReadOnly`、R2-N1 `retryBudget`、`counts`、`tasks`（标题 / 目标 / 错误 / 详情经 URL 脱敏）、最近 20 条 `audit`；不派发、不暂停、不取消、不写文件；文件损坏 `ok: false` 退出 1；缺失时 `ok: true` + `state: missing`。
    - `recovery`：从持久化任务队列的 `state_unknown` / `failed` / `waiting_retry` 任务生成 FR-17 四块只读诊断（复用 `recovery_diagnostics` 核心），输出 `subjects[]`：`kind` / `kindLabel` / `stateLabel` / `failureStageLabel` / `errorDetail` / `readOnly: true` / `autoRollback: false` / `hasExecutableRecovery: false` / `knownFacts` / `uncertainties` / `potentialImpacts` / `actions`（六字段齐全且 `executable: false`）/ `logLines`；队列损坏 `ok: false` 退出 1，缺失时 `subjects: []` 且 `queueAvailable: false`。
  - 新增 `cosmos` 启动器（`packaging/cosmos`）：`cosmos status|queue|recovery` → `--cli ...`，`cosmos agent-cli ...` → `--agent-cli ...`，支持 `--help` / `--version` 与 `COSMOS_BIN` 覆盖；CMake `install(PROGRAMS ../../packaging/cosmos DESTINATION bin)`；`audit-install.sh` 允许 `/usr/bin/cosmos` 并检查其 755 权限与 `$QML_DIR/logic.js` 644 权限。
  - 更新 `.agents/skills/cosmos-cli-update/SKILL.md`：新增统一只读命令表（`cosmos status` / `queue` / `recovery` / `agent-cli`）与只读边界说明；原有 `--agent-cli` 直接调用方式保留。
  - 不开放 pacman / flatpak / AUR 等系统级执行入口（遵守 PRD 约束）。
- **验证**
  - 构造隔离 XDG 与 fixture `task-queue.json`（`state_unknown` 写任务 + `failed` 写任务 + `succeeded` 只读任务 + 带 `token=` 的 audit/detail）：
    - `--cli queue` 退出 0：`schema=cosmos.cli.v1`、`ok=true`、`readOnly=true`、`state=ok`、`paused=false`、`counts` 中 `stateUnknown=1` / `failed=1` / `succeeded=1`、`tasks=3`、`audit=1` 且 URL query 已去除、`retryBudget` 3/2/0；`task-queue.json` SHA-256 前后不变。
    - `--cli recovery` 退出 0：`ok=true`、`readOnly=true`、`autoRollback=false`、`hasExecutableRecovery=false`、`subjectCount=2`（`task-1 interrupted_state_unknown`、`task-2 write_failed`）；每个 subject 四块齐全、`actions=3` 均 `executable=false` 且六字段齐全（task-1 facts 11 / uncertainties 4 / impacts 2；task-2 facts 11 / uncertainties 2 / impacts 1）；detail 中 URL query 已脱敏。
    - `--cli status` 退出 0：离线扫描 `instanceCount=1318`（pacman 1313 / npm 4 / xdg-desktop 1）、`scanStatus=部分清单 · 1 项来源不可用`、`sourceErrorCount=0` / `sourceUnavailableCount=1` / `sourceNotInstalledCount=4`、`networkUsed=false`、`writesSystem=false`、`taskQueue.state=ok`。
    - `--cli queue --cli-output <path>` stdout 与写入文件逐字节一致；未知动作退出 2 且 `ok=false` 提示支持 `status / queue / recovery`。
    - 损坏 `task-queue.json`：`queue` / `recovery` 均退出 1、`ok=false`、`state` / `queueState=unreadable` 并提示未恢复任何任务；缺失文件：`queue` 退出 0 `available=false` `state=missing`，`recovery` 退出 0 `queueAvailable=false` `subjectCount=0`。
    - `packaging/cosmos` 启动器：`--version` 输出 `cosmos_software_version_manager 0.1.0`；`queue` 正常转发；空参数退出 2 并打印用法；`cosmos agent-cli status` 转发 `--agent-cli status` 退出 0（`schema=cosmos.agent-cli.v1`、`summary.total=4`）。
  - 应用构建 EXIT=0 无编译警告；`--self-test` 通过（统一任务队列、恢复诊断等 self-check passed；既有 6 项环境相关失败项不变）；隔离 XDG 离屏真实应用 15s 冒烟无 QML 报错、只读扫描 1313 pacman 包 / 76 桌面入口 / 0 errors。
  - 未验证边界：未重新打包安装 Arch 包验证 `/usr/bin/cosmos` 实际落盘与更新后的 `audit-install.sh`（仅修改 CMake 安装规则与审计脚本，未执行 makepkg / 系统安装）；`--cli` 只提供只读命令，不含 pacman / flatpak 执行入口；CI 不编译主应用，未在 CI 中运行 CLI 契约测试。
- **当时进度**：P2 第 4 项完成；P2 剩余通知摘要 / 日报、B3 自动更新白名单、AppImage 安全替换。

### 2026-12-29 20:47 · P2-3 页面懒加载 / Main.qml 拆分 / 性能（提交 `ffa3850`）

- **改动文件**
  - 新增 `src/qtquick/logic.js`
  - 修改 `src/qtquick/Main.qml`、`src/qtquick/CMakeLists.txt`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - Main.qml 拆分：将 37 个纯格式化 / 标签 / 几何辅助函数与 `wideOrbitGeometry` 常量移入 `src/qtquick/logic.js`（`.pragma library`），Main.qml 保留同名薄封装函数，所有调用点、测试 API 与行为不变；`logic.js` 加入 QML 安装文件清单。Main.qml 从 18041 行降到 17707 行（净减 334 行）。
  - 页面懒加载：`sourceAdapterCenterPage`（来源与适配器）、`updateCheckPolicyPage`（设置与偏好）、`evidencePage`（系统洞察 + 故障恢复）由启动即实例化改为 `Loader + Component`：
    - 启动时只有当前路由对应的页面才创建；三页在启动默认工作台路由下均未实例化，由根属性 `lazyPagesInitiallyDeferred` 记录并可验证。
    - 首次进入才实例化；离开后保留实例仅隐藏（`visible` 跟随当前路由），以保留页面状态并避免在页面自身点击处理中同步销毁页面。
  - 修复跨页 id 耦合：来源页的 `adapterSearch` 不再被洞察柱状图与 Ctrl+F 直接引用；改为根属性 `adapterSearchClearRevision` 信号清空搜索，Ctrl+F 通过 Loader item 调用 `focusAdapterSearch()`；柱状图点击改为先切换页面再清空搜索。
  - 未改动正式视觉、布局令牌与主界面样式；`AgentCliPage` 保持常驻（既有测试契约要求隐藏时 `named("agentCliPage")` 仍存在并保留 `activeTab` 等状态）。
- **验证**
  - 新增 QML 测试 `MainWindowInteractions::test_lazy_pages_load_on_first_visit_and_stay_alive` 通过：启动时三页均未实例化；首次进入 insights / settings / sources 后 Loader active、item 存在且可见；离开后 Loader 隐藏但 item 保留；再次进入使用同一 item。
  - 既有相关 QML 测试 30+ 项通过，覆盖：全部页面导航与内容适配、真实控件与宽详情、恢复诊断四块与紧凑历史、洞察柱状图与来源钻取、主题代理与历史校验、Ctrl+F 搜索目标、设置策略投影延迟、来源过滤、本地扫描诊断、批量目标标签、更新检查摘要、三方比较、更新任务页 pacman 预览、桌面更新源面板、AUR 委托面板、五个详情 tab、统一任务队列、运动门控、通知历史、Agent/CLI 懒数据与状态保留。
  - 真实应用构建成功且无编译警告；`--self-test` 通过（统一任务队列、恢复诊断等 self-check passed；其余 6 项既有环境相关失败项不变）；隔离 XDG 离屏真实应用 15s 冒烟：加载 `Main.qml`、只读扫描 1313 pacman 包 / 76 桌面入口 / 0 errors、无 QML 报错 / ReferenceError / Binding loop；单次冒烟日志 `[ANR-STAGE]` 观测 `model_apply_ms 3`、`model_reset_ms 42`、`persist_notify_ms 114`（仅为单次隔离冒烟观测，不是受控 A/B 基准）。
  - 未验证边界：`software-list`、`updates`、`agents` 页仍常驻（更新任务页被顶部系统确认对话框直接引用 `updateTasksPage.pacmanPlan` / 校验函数；Agent/CLI 页由既有测试契约要求隐藏时仍存在并保留状态）；未做全部页面的文件级拆分（页面大量依赖 Main.qml 内联组件与布局令牌，避免破坏正式视觉）；未运行完整 `workbench_interaction_tests` 全量（既有 3 项环境失败且全套超时 300 秒），只运行新增与相关用例；未做真实桌面窗口截图对比。
- **当时进度**：P2 第 3 项完成；P2 剩余无头 CLI 扩展、通知摘要 / 日报、B3 自动更新白名单、AppImage 安全替换。

### 2026-12-29 20:38 · P2-2 故障恢复只读诊断增强（FR-17）（提交 `0f99cad`）

- **改动文件**
  - 新增 `src/core/recovery/CMakeLists.txt`、`src/core/recovery/recovery_diagnostics.hpp`、`src/core/recovery/recovery_diagnostics.cpp`、`src/core/recovery/recovery_diagnostics_tests.cpp`
  - 修改 `src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`、`tests/qtquick_test_main.cpp`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - 新增纯逻辑核心模块 `recovery_diagnostics`（Qt6::Core，确定性、只读）：
    - 故障分型 `classify_failure`：签名 / 校验和失败、包数据库锁冲突、状态待核实（安装中断 / 异常退出）、更新后运行异常、验证不一致（版本 / PATH）、需要重启、下载失败（未写入）、写入失败、只读检查失败、未知；按 PRD FR-17 优先级判定。
    - `build_diagnostic_report` 生成 PRD 要求的四块信息：**已知事实**（任务 ID、来源 / 管理器、目标 / 安装包、状态、故障阶段、错误细节、版本、时间、写入尝试、退出码 0 不等于成功、锁占用信息、恢复能力 / 恢复点、额外事实）、**尚不确定**、**可执行操作**、**潜在影响**，并附最近 20 行脱敏日志。
    - 每个可执行操作（均为人工指导）强制带齐 PRD §12.21.3 字段：`title`、`confirmed_fact`、`diagnostic_basis`、`impact_scope`、`risk_level`（low / medium / high）、`changes_system`、`requires_admin`、`executable=false`、`guidance`；`read_only=true`、`auto_rollback=false`、`has_executable_recovery=false`，不提供未经验证的恢复按钮。
    - 脱敏：`redact_sensitive_text` 去除 URL 查询串与 userinfo，遮蔽 `Authorization` / `Proxy-Authorization` / `Cookie` / `Set-Cookie` 行；`sanitize_diagnostic_line` 去除控制字符并截断；`validate_diagnostic_report` 校验四块非空、操作字段完整、风险等级合法、只读与无自动回滚。
  - GUI 模型集成（`main.cpp`）：
    - 新增 `recoveryDiagnostics` / `recoveryDiagnosticSubjects` 属性与 `selectRecoveryDiagnosticSubject(subjectId)`（只切换只读诊断对象，不触发任何查询 / 确认 / 执行）；`recoveryDiagnosticsSelfCheck()`。
    - 汇总真实故障来源为诊断对象（按严重度排序）：统一任务队列 `state_unknown` / `failed` / `waiting_retry` 任务；未解决的 pacman 历史事务（含状态待核实、执行失败、部分核验、人工介入、锁 / 验签阻断）；Flatpak 更新失败 / 回读核验失败记录；Agent CLI 更新失败 / 待核验记录；AUR 观察到其他版本记录；桌面入口只读检查失败记录。
    - 无故障时返回「当前无待处理故障」只读报告（四块齐全）。
    - `--self-test` 新增 `recoveryDiagnosticsSelfCheck` 并输出 `Recovery diagnostics self-check passed`。
  - `Main.qml` 故障恢复页：
    - 右侧「故障与恢复证据」改为四块只读诊断：诊断摘要（故障类型、任务 ID、来源、目标、时间、只读声明）、**已知事实**、**尚不确定**、**可执行操作**（每项显示仅人工指导 / 不可自动执行 + 已确认事实 / 诊断依据 / 影响范围 / 风险等级 / 是否改变系统 / 是否需要管理员权限 / 人工指导）、**潜在影响**、最近脱敏诊断输出。
    - 多诊断对象时显示只读对象选择按钮（`recoverySubjectButton_<i>`），点击只调用只读选择；保留 `evidenceAction`「查看任务历史和脱敏诊断」只打开只读历史对话框；不新增任何提权 / 重装 / 降级 / 快照恢复按钮。
- **验证**
  - 新增 `recovery_diagnostics_tests` 全部通过（分型优先级、10 类故障报告、四块非空、操作字段完整、无自动回滚 / 无可执行按钮、脱敏与截断、日志上限、校验拒绝不完整报告）；独立构建通过，主构建 `ctest -R '^recovery_diagnostics_tests$'` 通过。
  - 新增 QML 交互测试 `MainWindowInteractions::test_recovery_diagnostics_four_blocks_are_read_only` 通过（真实点击导航、四块可见、操作六字段可见、点击诊断对象按钮只切换只读报告且计数为 1、打开历史对话框后查询 / 确认 / 执行计数均未变化）。
  - 相关既有 QML 测试（`test_recovery_compact_history_is_read_only`、`test_frontend_real_controls_and_stable_wide_detail`、`test_all_pages_share_navigation_and_fit_the_content_area`、统一任务队列、pacman 候选预览、AUR 委托面板、桌面更新源面板、五个详情 tab）全部通过。
  - 真实应用构建成功且无编译警告；`--self-test` 输出 `Recovery diagnostics self-check passed`（其余 6 项既有环境相关失败项与本项无关）；隔离 XDG 离屏真实应用启动加载 `Main.qml` 并完成只读扫描（1313 pacman 包、76 个桌面入口、0 errors、无 QML 报错）。
  - 未验证边界：未在真实桌面窗口中人工点击查看故障恢复页的视觉排版（已由离屏 QML 夹具测试覆盖交互与可见性）；诊断对象来自本地持久记录，未覆盖「真实断电 / 崩溃后」的现场记录（崩溃恢复路径由统一任务队列单测的 `state_unknown` 覆盖）；当前没有已验证的恢复操作，因此所有操作均为人工指导、不可自动执行；CI 仍只覆盖 flatpak 核心，不编译 recovery / task_queue / desktop / GUI。
- **当时进度**：P2 第 2 项完成；P2 剩余页面懒加载 / Main.qml 拆分 / 性能、无头 CLI 扩展、通知摘要 / 日报、B3 自动更新白名单、AppImage 安全替换。

### 2026-12-29 20:22 · P2-1 统一任务队列（排队 / 暂停 / 取消 / R2-N1 重试预算）（提交 `9ce03c0`）

- **改动文件**
  - 新增 `src/core/task_queue/CMakeLists.txt`、`src/core/task_queue/task_queue.hpp`、`src/core/task_queue/task_queue.cpp`、`src/core/task_queue/task_queue_tests.cpp`
  - 修改 `src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`、`tests/qtquick_test_main.cpp`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - 新增纯逻辑核心模块 `task_queue`（Qt6::Core，可确定性测试）：
    - 任务种类 `read_only_check` / `trusted_download` / `install_write` / `delegated_external`，状态 `queued` / `running` / `verifying` / `waiting_retry` / `succeeded` / `failed` / `cancelled` / `blocked` / `state_unknown`；写任务（install_write / delegated_external）强制串行且与同资源运行中任务互斥，只读任务按并发上限（默认 2，可设 1–8）与资源键互斥；用户主动任务优先于自动任务（Q2+）。
    - R2-N1 重试预算：只读查询额外 3 次（最多 4 次尝试）、可信下载额外 2 次（最多 3 次）、安装写入自动重试 0 次；支持在安全范围（只读 0–5、下载 0–3）内调整，越界 / 无界拒绝且保留旧值；已有任务保留各自预算，不重置已消耗次数；失败按退避（只读 30s / 60s / 120s ±25% 稳定抖动，下载 15s / 30s ±25%）或 `Retry-After` 记录最早重试时间；预算耗尽 / 不可重试 / 写入失败分别以 `retry_budget_exhausted` / `not_retryable` / `install_no_auto_retry` 终止。
    - 暂停 / 恢复：暂停只阻止新任务派发与待派发重试，运行中任务与验证继续；恢复时对排队任务设置「须重新核验」，`next_dispatchable` 返回 `revalidation_required`，由调用方 `revalidate`（仍有效则放行，否则取消并审计）。
    - 取消语义：排队 / 等待重试任务可直接取消并保留审计；运行中的只读任务仅当声明支持安全取消且调用方确认底层已停止才标记取消；运行 / 验证中的安装写入返回 `not_safe_to_cancel`；状态待核实任务不可当作已取消。
    - 验证阶段：写入命令退出码 0 只进入 `verifying`，重新扫描后 `record_verification` 才转 `succeeded` 或 `failed`；崩溃 / 重启加载时 `running` / `verifying` 转 `state_unknown`（不自动重试），未派发任务不自动恢复（D-060/G2），审计记录保留（上限 200）。
    - JSON 持久化（`schema_version=1`、暂停意图、重试预算、并发上限、任务与审计），加载时 fail-closed 校验，损坏文件不恢复任何任务。
  - GUI 模型集成：
    - 新增属性 `unifiedTaskQueue`（暂停状态、计数、预算、任务、审计、待派发只读检查摘要）与 `unifiedTaskQueueStatus`；新增 `setUnifiedTaskQueuePaused(bool)`（持久化到 `task-queue.json`，恢复时重新核验排队 Agent CLI 任务：实例 / 适配器 / 候选变化或目标已安装则取消，否则放行）、`cancelUnifiedTaskQueueTask(taskId)`。
    - AI Agent CLI 更新队列接入：每个 job 入队时写入统一队列（`agent-cli:<manager>:<packageId>` 资源键，`install_write`，手动 / 自动标记）；`startNextAgentCliUpdateJob` 受暂停门控并通过 `mark_running` 派发；命令成功进入 `verifying`、失败直接 `failed`（写入不自动重试）；重新扫描核验结果通过 `record_verification` 回写任务；暂停时手动更新请求入队等待、自动更新不启动；取消排队 job 会真实从待执行队列移除并保留审计，运行中的安装写入不可取消。
    - 自动只读检查调度（`runScheduledUpdateCheckCycle`）在队列暂停时不再派发新的自动检查或待派发重试，返回 `status=queue_paused`，已排队项保留；恢复后重新调度。
  - Main.qml「更新任务」页新增「统一任务队列（暂停派发 / 取消 / 重试预算）」卡片：暂停 / 恢复按钮、状态计数、状态文本、R2-N1 重试预算文案、自动只读检查队列摘要、最近 8 条任务（状态、尝试次数、最早重试时间、取消或不可取消原因、取消排队按钮）、只读边界与暂停语义声明。
  - `--self-test` 新增 `unifiedTaskQueueSelfCheck`：真实 SoftwareModel 上核对默认预算（3/2/0、只读 4 次）、暂停 / 恢复投影与 `task-queue.json` 持久化。
- **验证**
  - 新增 `task_queue_tests` 全部通过（预算校验与调整、去重、Q2+ 派发 / 并发 / 写串行 / 资源冲突 / 手动优先、退避与 Retry-After、预算耗尽、写入不自动重试、暂停 / 恢复重核验、取消语义、验证阶段、崩溃恢复、JSON 往返与非法输入 fail-closed、审计上限）；主构建 `ctest -R '^task_queue_tests$'` 通过。
  - 新增 QML 交互测试 `MainWindowInteractions::test_unified_task_queue_pause_cancel_and_retry_budget` 通过（真实点击暂停 / 恢复按钮并更新状态与文案；排队任务可取消且点击后状态更新，运行中安装写入显示「不可取消」且禁用；R2-N1 预算文案与暂停语义可见）。
  - 相关既有 QML 测试（pacman 候选预览、AUR 委托面板、桌面更新源面板、五个详情 tab）全部通过。
  - 真实应用构建成功且无编译警告；`--self-test` 输出 `Unified task queue self-check passed`（其余既有环境相关 self-check 失败项与本项无关）；`ctest -R '^qtquick_inventory_contract$'` 通过；隔离 XDG 离屏真实应用启动加载 `Main.qml` 并完成只读扫描（1313 pacman 包、76 个桌面入口、0 errors、无 QML 报错）。
  - 未验证边界：未在真实 GUI 中触发一次真实的 AI Agent CLI 更新来观察入队 / 暂停 / 取消 / 重扫核验全链路（该链路依赖真实候选与可执行安装；由核心单测、模型 self-check 与 QML 夹具测试覆盖）；未把可信下载阶段接入真实下载器（预算逻辑已实现并测试，但当前应用没有独立下载阶段）；当前 CI 只覆盖 flatpak 核心，不编译 task_queue / desktop / GUI。
- **当时进度**：P2 第 1 项完成；P2 剩余故障恢复只读诊断增强、页面懒加载 / Main.qml 拆分 / 性能、无头 CLI 扩展、通知摘要 / 日报、B3 自动更新白名单、AppImage 安全替换。

### 2026-12-29 19:09 · P1-3 桌面入口更新源只读检查（提交 `0b65114`）

- **改动文件**
  - 新增 `src/core/desktop/CMakeLists.txt`、`src/core/desktop/desktop_update_source.hpp`、`src/core/desktop/desktop_update_source.cpp`、`src/core/desktop/desktop_update_source_tests.cpp`
  - 修改 `src/qtquick/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`
  - 修改 `tests/qtquick_test_main.cpp`、`tests/qml/tst_main_window_interactions.qml`
- **做了什么**
  - 新增核心模块 `desktop_update_source`（只读、fail-closed）：
    - AppImage 检测（扩展名 `.AppImage` 或 ELF 魔数 + `AI\x01`/`AI\x02`）；仅读取 ELF 头 / section 名称表 / `.upd_info` 段（支持 ELF64 与 ELF32 小端；拒绝大端、越界、超大、重复、非 `SHT_PROGBITS`、空段或含 NUL / 不可打印字符的 `.upd_info`）；从不执行 AppImage，也不读取载荷。
    - 解析 `.upd_info`：仅 `gh-releases-zsync|owner|repo|latest|pattern` 支持只读检查（owner / repo / tag / pattern 严格白名单校验）；指定 tag、`zsync` 直链、`bintray-zsync`、`pling-v1-zsync`、未知类型一律返回 unsupported + 明确原因。
    - GitHub Releases API：仅生成 `https://api.github.com/repos/<owner>/<repo>/releases/latest`；解析响应时拒绝 draft / prerelease、非法 JSON、缺 tag、超过 1 MiB 的响应；校验并记录匹配资产（glob `*`/`?`，仅 `https://` 下载地址，不下载）；tag 去掉前缀 `v` 后规范化版本，无法比较时返回空版本 + 说明。
    - 版本比较 `compare_desktop_versions`：数值段比较（`1.10 > 1.9`、`1.2 == 1.2.0`、支持 `v` 前缀与 `+build` 元数据、prerelease 按 semver 语义），无效输入返回 `unknown`。
  - 桌面入口扫描（`inspectManualDesktopApp`）扩展：检测 AppImage `.upd_info` 与 Electron `app-update.yml`（GitHub provider 需坐标安全校验；generic 地址标注暂不支持）；版本读取补充从 `app-update.yml` 所在目录读取 `package.json` / `app.asar`；桌面记录新增 `desktopUpdateKind/Target/AssetPattern/Detail/AppImagePath` 字段。
  - GUI 模型新增 `desktopUpdatePlan` / `desktopUpdateStatus` / `desktopUpdateRecords` / `desktopUpdateCheckBusy` 与 `selectDesktopUpdatePlanInstance`、`generateDesktopUpdatePlanForSelectedInstance`、`checkDesktopUpdateSourceForSelectedInstance`：计划只基于当前扫描记录生成；仅显式点击后发起一次 8 秒超时的只读 GET（`Accept: application/vnd.github+json`、`Cache-Control: no-cache`、手动重定向、不携带 cookie / auth、遵守既有 release proxy 设置）；结果区分 `candidate` / `up_to_date` / `installed_newer` / `unknown` / `timeout` / `rate_limited` / `not_found` / `invalid_release` / `error`，写入 `desktop-updates.json`（最多 50 条，含 `readOnly: true`）。
  - Main.qml 详情「更新计划」页为 `xdg-desktop` 新增「桌面入口更新源（只读检查）」面板：显示来源类型与已装版本、计划状态、精确 API 地址或阻断原因、资产模式、生成计划按钮、只读检查按钮、检查状态文本与只读边界声明（不下载资产、不替换文件、不执行 AppImage 或安装程序）；原通用「未检查更新」卡片不再覆盖桌面入口。
- **验证**
  - 新增 `desktop_update_source_tests`（合成 ELF64/ELF32 `.upd_info` 读取与各类失败、AppImage 检测、`.upd_info` 解析、GitHub 坐标 / URL、latest release JSON 解析、版本比较）全部通过；`ctest -R '^desktop_'` 1/1 通过。
  - 真实本机文件探针（只读）：3 个真实 AppImage 均识别为 AppImage；Krita 解析为 `zsync`（不支持，明确原因）；Safe Disk Cleaner 解析为 `gh-releases-zsync|cyb3rl00m|safe-disk-cleaner|latest|Safe_Disk_Cleaner-*-x86_64.AppImage.zsync`；Frpc Desktop `.upd_info` 为空（明确原因）。
  - 真实 GitHub API 只读验证（本地 `curl` GET，未认证）：`cyb3rl00m/safe-disk-cleaner` latest = `v1.1.3`，匹配资产 `Safe_Disk_Cleaner-1.1.3-x86_64.AppImage.zsync`（3200 字节），与已装 1.1.3 比较为 `up_to_date`；`adventdevinc/kudu`（本机 app-update.yml）latest = `v3.17.0`，探针用已装 3.15.0 比较为 `candidate`（3.15.0 由 Python 读取该机 `app.asar` 的 package.json 确认，GUI 侧由 `readManualAppVersion` 从 app-update.yml 同目录 app.asar 读取）。
  - 新增 QML 交互测试 `MainWindowInteractions::test_desktop_update_source_panel_is_read_only_and_requires_plan` 通过（阻断计划下检查按钮不可用；点击生成按钮不发起查询且保持选中；就绪后显示精确 API 地址与只读边界，点击检查后状态更新）；相关既有测试 `test_aur_delegated_plan_panel_requires_available_plan_and_delegates_to_helper`、`test_all_five_detail_tabs_receive_real_clicks`、`test_detail_panel_switches_to_full_page_without_losing_controls`、`test_home_row_actions_open_existing_detail_without_querying` 全部通过。
  - GUI 应用构建成功且无编译警告；隔离 XDG 的离屏真实应用启动加载 `Main.qml` 并完成只读扫描（1313 pacman 包、76 个桌面入口、0 errors、无 QML 报错）。
  - 未验证边界：未在真实 GUI 中实际点击按钮完成一次端到端网络检查（模型网络回调由核心解析 / 版本比较测试与本地真实 API 响应解析验证）；未在真机对 AppImage 执行替换或更新（本项仅只读检查，不做下载 / 替换 / 执行）；当前 GitHub CI 工作流只覆盖 flatpak 核心，不编译 desktop 模块。
- **当时进度**：P1 第 3 项完成，P1 剩余 P1-4（真实事务 GUI 输入框链路复测，需下次真实系统更新）；下一步进入 P2（统一任务队列等）。

### 2026-12-29 18:47 · P1-2 AUR 委托 yay/paru 更新（提交 `838179c`）

- **改动文件**
  - 新增 `src/core/pacman/aur_helper_update.hpp`、`src/core/pacman/aur_helper_update.cpp`、`src/core/pacman/aur_helper_update_tests.cpp`
  - 修改 `src/core/pacman/CMakeLists.txt`、`src/qtquick/main.cpp`、`src/qtquick/Main.qml`
  - 修改 `tests/qml/tst_main_window_interactions.qml`、`tests/qtquick_test_main.cpp`
- **做了什么**
  - 新增核心模块：检测受信任 AUR helper（`paru`、`yay`）与终端启动器（`foot`、`kitty`、`alacritty`、`ghostty`、`xterm`、`xdg-terminal-exec`）；校验委托请求（helper/终端白名单、包名白名单、必须为 `system` 范围且安装根为绝对路径、目标版本经 `alpm_pkg_vercmp` 严格高于已装版本、必须为精确 AUR RPC 来源证据 `source_name=aur`/`channel=aur`/`source_uri=https://aur.archlinux.org/packages/<pkg>`/当前查询依据/查询时间非空、候选未过期、Omarchy 路由覆盖时拒绝独立派发）；构造交互式 helper 命令 `yay|paru -S --aur <pkg>`（不带 `--noconfirm` 或预设答案，保留 PKGBUILD 审阅与确认）及终端启动参数（如 `foot -H /usr/bin/yay -S --aur <pkg>`）。
  - GUI 模型新增 `aurDelegatedUpdatePlan` / `aurDelegatedUpdateStatus` / `aurDelegationRecords` 与 `selectAurPlanInstance`、`generateAurDelegatedUpdatePlanForSelectedInstance`、`executeAurDelegatedUpdateForSelectedInstance`：基于当前 CoreSnapshot 与 AUR 候选证据生成计划；Omarchy 标准路由时标注「由 Omarchy 系统任务代执行」并阻止重复派发；pacman 数据库锁定或事务进行中时阻止；可用时以 `QProcess::startDetached` 打开终端运行 helper（GUI 不获取 root），记录写入 `aur-delegations.json`，下次扫描按实际已安装版本核验（达到目标版本记 `verified_by_rescan`，观察到其他版本记 `observed_other_version`，未变化保持 `delegated_launched`）。
  - Main.qml 在详情「更新计划」页为 pacman 实例新增 AUR 委托面板：显示状态、来源与查询时间、委托命令与终端启动命令、生成计划按钮、打开 AUR 页面按钮、显式执行按钮与状态文本；原通用「未检查更新」卡片不再覆盖 pacman 实例。
- **验证**
  - 新增 `pacman_aur_helper_update_tests` 通过；本地 `ctest -R '^pacman_'` 6/6 通过（inventory、broker、broker preflight、verification、history store、aur helper update）。
  - 新增 QML 交互测试 `MainWindowInteractions::test_aur_delegated_plan_panel_requires_available_plan_and_delegates_to_helper` 通过（真实鼠标点击生成按钮与执行按钮，阻断计划下执行按钮不可用，命令预览不含 `--noconfirm`，执行后状态更新）。
  - GUI 应用构建成功；隔离 XDG 的离屏真实应用启动加载 `Main.qml` 并完成只读扫描（1313 pacman 包、0 errors、无 QML 报错）。
  - 未在真机执行真实 AUR 构建/安装（不把系统更新当测试）；真实 GUI 面板的 helper 启动链路依赖单元测试与 QML 测试覆盖；当前 GitHub CI 工作流只覆盖 flatpak 核心，不编译 pacman 模块。
- **当时进度**：P1 第 2 项完成，下一步进入 P1-3 桌面入口更新源只读检查。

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
