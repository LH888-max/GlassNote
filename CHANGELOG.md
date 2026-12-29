# Changelog

All notable changes to GlassNote will be documented in this file.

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
