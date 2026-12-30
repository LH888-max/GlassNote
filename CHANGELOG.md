# Changelog

All notable changes to GlassNote will be documented in this file.

## [1.1.0] - 2026-12-30
### Fixed & Upgraded (Real-Desktop High-DPI Visuals & Liquid Glass Optics)
- **真 `HostBackdropBrush` 实时毛玻璃彻底生效**：启用 Win11 `DWMWA_USE_HOSTBACKDROPBRUSH (17)`，改用 Rec.709 `CLSID_D2D1ColorMatrix` + `CLSID_D2D1GaussianBlur`，锁定 `rootVisual` 不透明度恒为 `1.0f`（由 `foregroundVisual` 承接活/失焦淡化，彻底杜绝未模糊桌面重影穿透）；实测 `test_perf_live_blur` 棋盘格边缘方差压降至 **`1.9%`**（`17.55 → 0.34`，失焦 `0.72` 同样零重影），真实桌面光透射 **`luma = 78.8`**。
- **高 DPI `WindowlessRichEdit` 排版与滚动条重构**：统一 `dcDpi` + `EM_SETZOOM(monitorDpi, dcDpi)` 坐标，100%/125%/150%/175%/200% DPI 正文宽占比 **`98.9%–99.2%`**、光标误差 `-1.1 dip`；顶部安全避让抬至 `42 dip`；接入真实滚动状态，静息自动隐藏、悬停/滚动显露半透明细长玻璃滚动条与顶缘已滚提示线；恢复紧凑 1.1x 行距。

### Added
- **交互式勾选待办清单**：每条待办左侧渲染可点击液态玻璃圆形复选框（`○` ↔ 强调色 `✓` + 连续无断线 Direct2D 居中删除线 + 降灰），支持软折行全段划线、单步 `Ctrl+Z`/`Ctrl+Y` 原子撤销、`Enter` 续行、空行回车/行首退格退出、`[] ` 自动触发、`Ctrl+Shift+L` 切换及 `- [ ] `/` - [x] ` 纯 Markdown 磁盘保真；100% 只读 TOM 遍历保证 `WM_PAINT` 零重入（`0.0%` 空闲 CPU）。
- **全应用中文悬停提示与交互补全**：工具胶囊 8 按钮（垂直呼吸间距 `4 dip`）、6 色圆点、字号 `-/+`、归档/设置窗补齐中文 Tooltip（`LayoutAuditBox` 强制 100% 覆盖）；新增窗内 4 分组液态玻璃右键菜单（含双层柔影与不透字衬底）、归档搜索框中文 `WM_IME_COMPOSITION` + `Ctrl+V` 粘贴与 DirectWrite 省略裁切、设置窗全局快捷键交互录制（强制 `Ctrl`/`Alt` 组合并防冲突）、分离独立字体指示点并重绘三色滴调色盘图标。
- **专属多尺寸图标、原生 Windows 安装器与真机视觉门禁**：新增 7 尺寸液态玻璃 `assets/GlassNote.ico`（16–256px）与 PE `VS_VERSION_INFO`（同步 `VERSION.txt`），统一资源管理器/任务栏/Alt+Tab/托盘图标；新增单文件原生 GUI 安装器 `GlassNoteSetup.exe`（内嵌主程序与优雅关闭/零 `cmd.exe` 自清理卸载器，附 `installer/GlassNote.iss`）、`tools/verify_pe.py` PE 资源校验与 `tools/verify_visuals.ps1` 6 场景真机高 DPI 视觉巡检；双审（独立对抗审查 + 4 轮实窗视觉 QA）均达 **`0 P0 / 0 P1`**。

## [1.0.0] - 2026-12-30
### Added
- **T3 实机性能、零泄漏与多窗内存自动化门禁（`tests/t3_perf/` · `gn_tests_t3_perf`）**：
  - `test_perf_cold_start`：真实沙盒拉起 `GlassNote.exe`（`--profile-startup --exit-after-first-frame` 与 `--solid` Tier 3 回退，无死锁增量管道读取 + RAII 环境变量隔离），实测冷启动 **`45 ms`**、单窗私有内存 **`6.68 MiB`**、单文件体积 **`676.0 KiB`**、`0` 空闲定时器。
  - `test_perf_frame_time`：200% DPI（`600×560 px`）完整弹出层离屏 **`p50 0.754 ms / p95 1.069 ms`** + `600×560 px` 实窗（含 `DCompBackdrop` + `MSFTEDIT TxDrawD2D` + 覆盖层，逐帧断言 `renderedFrameCount()` 递增）**`p50 1.747 ms / p95 3.247 ms`**。
  - `test_perf_zero_leak`：50 轮便签/面板混合开合压测，实测 **`ΔGDI = 0 / ΔUSER = 0 / Δ句柄 = 0 / Δ私有内存 +0.30 MiB`**。
  - `test_perf_ten_windows`：10 窗并发共享单设备池（全 6 色莫兰迪 + 浅深色 + 完整覆盖层），实测私有内存 **`10.22 MiB`**（`10/10 HostBackdrop`、`0` 空闲定时器）。

### Fixed & Polished
- **全软件 100% 自然中文与 SSOT 收口**：便签外观/字体弹出层与设置窗字体分段统一读取 `kit::kFontPresets`（`标准`/`雅黑`/`等宽`），面板窗口标题全量中文化。
- **WinRT Composition 确定性回收与高对比度补齐**：`DCompBackdrop::shutdown()` 显式解绑 `put_Root(nullptr)` 并调用 `IClosable::Close()`；`PanelHostsManager` 接入 `resolveBackdropTier()` 与 `highContrastEnabled` 能力协商；新增 `GlassNoteWindow::paintNow()`/`renderedFrameCount()` 与 `GlassEventLoop::pumpPendingMessages()`。
- **V1 正式版验收**：`dev` 全量 **16/16** + `ASan` T1/T2 **12/12** 全绿，8 份规范文档同步最新架构与实测基线，独立对抗复审 **`0 P0 / 0 P1`**。

## [0.5.0] - 2026-12-30
- 新增 `gn_platform` 系统集成（`GlobalHotkeyHost`、`SingleInstanceIpc`、`StartupRegistration`、`TrayIconHost`）、`gn_ui_tray` 自绘液态玻璃托盘菜单与 `gn_ui_panels` 虚拟滚动归档箱/极简设置窗；T1+T2 `12/12`（`dev` & `ASan`）全绿，Release `674 KiB`、冷启动 `47 ms`。

## [0.4.0] - 2026-12-30
- 统一 `gn_domain` DPI 换算真源；新增 `gn_ui_kit`（弹簧物理、超椭圆与布局审计、矢量图标及 6 款玻璃原语）、`gn_ui_note`（悬停胶囊与外观/字体弹层）、`gn_ui_dock`（贴边色光胶囊）与 `OverlayRenderer`；T1+T2 `10/10` 全绿，Release `500 KiB`。

## [0.3.0] - 2026-12-30
- 落地 `gn_platform`（`ScreenBounds`/`SystemPrefsObserver`）、`gn_glass_gfx`（共享 `D2DDeviceHub`、编译期 HLSL `liquid_glass.hlsl`、`DCompBackdrop`、`WindowlessRichEdit` `TxDrawD2D` 与 `GlassNoteWindow`）及首张可编辑液态玻璃浮窗；WCAG ≥ 4.5:1 全绿，Release `383 KiB`。

## [0.2.0] - 2026-12-29
- 落地 `gn_domain`、`gn_storage`（MIT `yyjson`、原子落盘与 `.bak` 自愈、300 ms 防抖保存）、`gn_app`（事务归档/贴边状态机/`PreferencesBus`）及 `Catch2` T1 核验（18 用例 / 3,055 断言，`dev` & `ASan` 全绿）。

## [0.1.0] - 2026-12-29
- 定稿纯原生 C++20 + Win32 + `Windows.UI.Composition` + Direct2D 1.3 (HLSL) + `MSFTEDIT` 架构，搭建 11 模块物理隔离 CMake 工程、架构与文档字节硬控守卫及分级门禁工具链。
