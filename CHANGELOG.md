# Changelog

All notable changes to GlassNote will be documented in this file.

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
### Added
- **`gn_platform` 系统级集成（纯 C++20 外观，Win32 严限 `.cpp`）**：
  - `GlobalHotkeyHost`：支持 `Alt+N`（新建便签）、`Alt+S`（显隐全部）及导航/功能键解析与往返格式化，冲突可读报错与析构自动反注册。
  - `SingleInstanceIpc`：按 `GLASSNOTE_DATA_DIR` 哈希隔离的命名互斥量 + `HWND_MESSAGE` `WM_COPYDATA` 单实例唤醒（含 `AllowSetForegroundWindow` 与 500 ms 有界竞态重试）。
  - `StartupRegistration`：可注入 `IRegistryRunStore` 接缝（零宿主机注册表污染单测）+ `HKCU\...\Run` 静默开机自启（`--silent` 零闪窗启动）与外改同步/失败回滚。
  - `TrayIconHost`：程序化 32×32 ARGB 液态玻璃托盘图标（0 外部 `.ico`）、`TaskbarCreated` 自动重建、双击防尾随单击误隐藏与全生命周期 `WM_QUERYENDSESSION`/`WM_ENDSESSION` 同步强刷。
- **`gn_ui_tray` 自绘液态玻璃托盘菜单（零 Win32 `TrackPopupMenu`）**：
  - `TrayMenuController`：5 项中文玻璃菜单（新建便签、显隐全部、归档箱计数、偏好设置、退出 GlassNote），支持多屏/负坐标/高 DPI 工作区钳制、上下键/Enter/Esc 导航与失焦自动收起。
- **`gn_ui_panels` 虚拟化归档箱与极简设置窗（懒建即毁零残留）**：
  - `ArchivePanelController`：严格 `O(visible)` 虚拟滚动（1,200 条实测每帧仅绘 `≤ 7` 行）、UTF-8 码点安全实时搜索、单键恢复与二次确认永久清除浮层（默认焦点恒定「取消」，`Esc`/默认 `Enter`/捕获丢失均绝不误删）。
  - `SettingsPanelController`：macOS Unified Panel 三分栏极简设置窗（外观/贴边与交互/常规），全量采用 `domain::limits` 真源范围、`PreferencesBus` 实时全窗广播（含全局字体与贴边开关/延迟热更新）与滑块 180 ms 异步防抖落盘。
- **`gn_glass_gfx` / `gn_ui_kit` 与验收**：扩展 `GlassNoteWindow`（`enableRichEdit` 轻量面板模式、`WM_MOUSEWHEEL`、`WM_CHAR` 代理对解码、`onPointerCancel`、`SW_RESTORE`/`SetForegroundWindow`）与 `drawGlassButton` 图标+文字并排胶囊；新增 `test_platform` 系统集成、`test_ui_tray`、`test_ui_panels`；T1+T2 `12/12` 在 `dev` 与 `ASan` 100% 绿灯；Release `GlassNote.exe` **`674 KiB`**、冷启动 **`47 ms`**、1 窗私有内存 **`6.57 MiB`**、空闲定时器 **`0`**；独立对抗复审 **`0 P0 / 0 P1`**。

## [0.4.0] - 2026-12-30
### Added
- **DPI 统一真源与核心加固**：将 `sanitizeDpiScale`/`dipToPx`/`pxToDip`/`computePhysicalNoteRect`/`clampNoteBounds` 收口于 `gn_domain`（修复跨混 DPI 接缝缩放与 `NoteManager` 200% DPI 钳制）；`DockStateMachine` 新增 DPI 缩放阈值与物理胶囊尺寸计算。
- **`gn_ui_kit` 液态玻璃原语与物理引擎**：纯 C++20 零平台依赖实现 `SpringPhysics`（二阶阻尼弹簧 `stiffness=380, damping=30` + `reduceMotion` 瞬切，稳态自动停表保证空闲 0 定时器）、`SquircleGeometry`（G2 超椭圆 + 同心圆角 + 0 截断/0 重叠/0 越界布局审计器）、13 款 `1.5px` SF 几何矢量路径图标与全 6 款液态玻璃原语（`GlassPillBar`、`GlassButton`、`ToggleSwitch`、`GlassSlider`、`SegmentedPill`、`ToastPill`）。
- **`gn_ui_note` 与 `gn_ui_dock` 横向隔离交互闭环**：
  - `gn_ui_note`：实现 `NoteChromeController`（静息 0 按钮 → 悬停 `120ms` 浮现控制胶囊、双击/按钮置顶、6 色/双透明度/失焦淡化弹出层、单便签独立字体与 `11–24 pt` 字号弹出层、IME 安全的 `Esc` 责任链与 `1.8s` 非阻塞 `ToastPill`）及 `note_text_helpers`（待办清单 `- [ ]`/`- [x]` 与等宽代码块切换，保真 LF/CRLF）。
  - `gn_ui_dock`：实现 `DockCapsuleController`（`≤16 dip` 外边缘吸附、跨屏共享接缝防误吸、防误触默认 `180ms` 弹簧展开、焦点编辑保护、移出自动收起为 `7×72 dip` 色光胶囊、拔屏自动重锚与拖离持久化）。
- **Direct2D 覆盖层渲染器与多窗薄宿主**：实现 `OverlayRenderer`（`D2D1_UNIT_MODE_PIXELS` 防高 DPI 双倍缩放 + DirectWrite 等宽数字 `tnum`）、扩展 `GlassNoteWindow`（交互命中/捕获/按需动画循环/任务栏主窗无缝交接）与 `NoteWindowHost`（共享单一 `D2DDeviceHub` 的多浮窗生命周期，退出/归档即时回收资源零泄漏）。
- **T2 契约扩展与全绿验收**：新增 `test_ui_kit`、`test_ui_note`、`test_ui_dock`（含 150% DPI `DIPS` vs `PIXELS` 像素一致回归、最小/默认/大窗 × 双主题 × 全弹层 0 缺陷布局审计、6 色胶囊与弹层 WARP 离屏实绘及全状态机防误触测试）；T1+T2 `10/10` 测试在 `dev` 与 `ASan` 100% 绿灯；Release `GlassNote.exe` **`500 KiB`**、冷启动 **`41 ms`**、单窗私有内存 **`7.18 MiB`**、空闲定时器 **`0`**；独立对抗复审 **`0 P0 / 0 P1`**。

## [0.3.0] - 2026-12-30
### Added
- **`gn_platform`**：实现 `WinHandle` RAII（含 `ScopedOleInit`）、`ScreenBounds`（`PerMonitorV2` 负坐标/混 DPI/拔屏钳制与 `clampNoteBoundsToDisplay`）、`SystemPrefsObserver`（暗色/减透明/减动效/高对比度无轮询事件响应）与 `ProcessMetricsSnapshot`。
- **`gn_glass_gfx`**：实现全局共享单设备 `D2DDeviceHub`（混合引擎：DWM 硬件 GPU `Windows.UI.Composition` `HostBackdropBrush` 实时背景模糊 + 轻量化 WARP 前景层，附 `--hw-d3d` 选项与设备丢失全窗安全重建）；编译期 `fxc` HLSL `liquid_glass.hlsl`（解析 G2 超椭圆 `k=4.4`、6 色莫兰迪染色与安全幕、1px 物理定向菲涅尔内高光、零空转光标微光泽与三级降级）；`DCompBackdrop`（`SaturationEffect` → DPI 缩放 `GaussianBlurEffect` + G2 超椭圆 `CompositionGeometricClip`，失焦不发灰）。
- **无窗口富文本与首张可编辑浮窗**：实现基于原生无窗口 `MSFTEDIT` (`TxDrawD2D`) 的 `WindowlessRichEdit`（纯 C++20 `ITextSurface` 契约，支持中文拼音 IME、Emoji、LF/CRLF 行尾保真、撤销/重做与剪贴板，空闲 0 定时器）；实现 `GlassNoteWindow`（原生无边框 `HTCAPTION` 零抖动拖动、双击置顶、`WM_QUERYENDSESSION` 同步强刷与 `+16ms` 重试防抖保存）与 `ui/kit/theme_tokens` 全 6 色浅深色光学令牌。
- **实测基线与全绿验收**：Release `GlassNote.exe` **`383 KiB`**；Win11 150% DPI 冷启动至首帧 **`33 ms`**；单窗私有内存 **`6.64 MiB`**（`--solid` `5.96 MiB`）；空闲定时器 **`0`**；T1+T2（含 6 色 × 浅深色 × 全 3 级 × 白灰黑底默认 `0.94` 不透明度 WCAG ≥ 4.5:1 与 `TxDrawD2D` 真实字形像素回读）在 `dev` 与 `ASan` 100% 绿灯，独立对抗复审 **`0 P0 / 0 P1`**。

## [0.2.0] - 2026-12-29
### Added
- **`gn_domain`**：实现 `NoteModel`、6 款莫兰迪 `NoteTint`、`DockEdge`、`ThemeMode`、`FontSpec`（全局默认 + 单便签独立覆盖）、`AppSettings`（含细粒度 `diffSettings`）、`IClock` 时间接缝与 `DisplayLayout`（64 位安全负坐标多屏/混 DPI/拔屏钳制）。
- **`gn_storage`**：静态源码引入 MIT `yyjson` v0.10.0；实现宽字符 Unicode `DataPaths`、64 MiB 分块有界读取 `LocalFileOps`（`_commit` 落盘 + 原子替换）、防 `.bak` 污染的 `AtomicJsonWriter`、严格整数饱和 `json_codec`、`JsonNoteRepository`、`JsonArchiveStore`、`DebouncedSaver`（300ms 防抖 + `maxDelayMs` + `flushNow()`）与零冗余写盘 `CachedPreferences`。
- **`gn_app`**：实现事务性归档/恢复与强制确认永久删除的 `NoteManager`、外边缘吸附/过边穿透兼容/防误触悬停与焦点保护的 `DockStateMachine`、UAF 安全的细粒度 `PreferencesBus` 与 `StartupProfiler`。
- **T1 自动化测试与守卫加固**：静态源码引入 `Catch2` v3.7.1，落地快链测试体 `gn_tests_t1_core`（`test_domain`/`test_storage`/`test_app`/`test_devil_boundaries`，共 18 用例 / 3,055 断言），覆盖断流写盘、坏 JSON 自动回退 `.bak`、Unicode 目录、负坐标多屏、500 便签与 1 MiB 正文字节往返；`dev` 与 `asan` 预设 100% 绿灯，独立对抗审查 `0 P0 / 0 P1`。

## [0.1.0] - 2026-12-29
### Added
- 定稿纯原生 **C++20 + Win32 + `Windows.UI.Composition` + Direct2D 1.3 (HLSL) + DirectWrite + `MSFTEDIT` (`TxDrawD2D`)** 架构（零 Qt / WebView2 / Electron / .NET 依赖）。
- 落地 8 份零冗余、防截断字节硬控规范文档与 Git 提交/推送纪律。
- 搭建 11 模块物理隔离 `CMakeLists.txt`、`CMakePresets.json`（`dev`/`real-window`/`asan`）、`cmake/arch_guards.cmake`（含自检）、`cmake/GlassNote.manifest.in`、`tools/audit_perf_hotpaths.py`、`tools/lint_diff.ps1`、`tools/pre_commit_hook.ps1`、`tools/dev.ps1`、`tools/gate.ps1` 与首条 T1 冒烟测试。
