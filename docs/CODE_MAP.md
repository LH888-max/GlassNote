# GlassNote 源码、Target 与测试速查地图（硬控 ≤ 4 KiB）

> 唯一模块索引真源：新会话 1 秒直达源码目录、CMake Target 与 `dev.ps1 -Labels` 过滤标签。

| 层级 | CMake Target | 目录 | 核心职责 | 测试目标 | CTest Label |
| --- | --- | --- | --- | --- | --- |
| 核心无 UI | `gn_domain` | `src/domain/` | `NoteModel`、`NoteTint`、`DockEdge`、`FontSpec`、`AppSettings`、不变量校验 | `test_domain` | `t1_core`, `core_domain` |
| 核心无 UI | `gn_storage` | `src/storage/` | `AtomicJsonWriter`、`NoteRepository`、`ArchiveStore`、`DebouncedSaver`、`CachedPreferences` | `test_storage` | `t1_core`, `core_storage` |
| 核心无 UI | `gn_app` | `src/app/` | `NoteManager`、`DockStateMachine`、`PreferencesBus`、`StartupProfiler` | `test_app` | `t1_core`, `core_app` |
| 第三方源码 | `gn_yyjson` | `src/third_party/yyjson/` | 静态纯源码 MIT `yyjson`（Batch 1 引入，0 预编译二进制） | 随 `test_storage` | `t1_core` |
| 平台独占 | `gn_platform` | `platform/win32/` | `WinHandle` RAII、`ScreenBounds`、`GlobalHotkey`、`SingleInstanceIpc`、`SystemPrefsObserver`、`SessionShutdownHook` | `test_platform` | `t1_core`, `platform` |
| GPU 渲染 | `gn_glass_gfx` | `platform/glass_gfx/` | 共享 `D2DDeviceHub`、`DCompBackdrop`、HLSL 着色器、`WindowlessRichEdit` (`TxDrawD2D`) | `test_glass_gfx` | `t2_ui`, `glass_gfx` |
| UI 底座 | `gn_ui_kit` | `ui/kit/` | `ThemeTokens`、`SquircleGeometry`、`SpringPhysics`、`GlassWindowBase`、6 原语与矢量图标 | `test_ui_kit` | `t2_ui`, `ui_kit` |
| UI 业务 | `gn_ui_note` | `ui/note/` | 浮动便签窗、静息/悬停胶囊栏、6 色/透明/独立字体弹出层、失焦淡化 | `test_ui_note` | `t2_ui`, `ui_note` |
| UI 业务 | `gn_ui_dock` | `ui/dock/` | 贴边吸附、7px 色光胶囊、防误触弹簧展开 | `test_ui_dock` | `t2_ui`, `ui_dock` |
| UI 业务 | `gn_ui_tray` | `ui/tray/` | 系统托盘图标与自绘液态玻璃右键菜单 | `test_ui_tray` | `t2_ui`, `ui_tray` |
| UI 业务 | `gn_ui_panels` | `ui/panels/` | 虚拟化归档箱与 macOS Unified Panel 设置窗 | `test_ui_panels` | `t2_ui`, `ui_panels` |
| 薄宿主 | `GlassNote` | `ui/shell/` | `main.cpp`、多窗口生命周期与跨模块装配、`GlassNote.manifest` | `test_perf_budgets` | `t3_perf`, `shell` |
| 测试底座 | `gn_test_support` | `tests/support/` | `ScopedDataSandbox` (`GLASSNOTE_DATA_DIR`)、WARP 离屏与布局/对比度审计 | 供全仓测试 | — |
