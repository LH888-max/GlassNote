# GlassNote — 活跃迭代路线图（硬控 ≤ 6 KiB）

> 基线：**`v1.0.0`**（V1 全 6 批次闭环 + T1/T2/T3 全部实机门禁通过 + 独立对抗复审 `0 P0 / 0 P1` 正式发布）· 顶层宪法：[AGENTS.md](AGENTS.md)
> 纪律：仅保留当前活跃里程碑，已发版历史由 `CHANGELOG.md` 与 Git Tag 永久留档；每 Batch 必须绿灯提交后再进下一批。

## 1. SemVer 升位与推送规则
- `v0.x.0`：V1 开发期阶段性可运行里程碑（每完成 1 个关键可用闭环发版并推送 Tag）。
- `v1.0.0`：V1 全功能闭环 + T1/T2/T3 全部实测达标 + 独立对抗审查 `0 P0 / 0 P1` 正式版。
- `v1.x.0`：向后兼容的 V2 增量特性；`vX.Y.Z`：缺陷修复、视觉微调与安全加固。

## 2. V1 实施批次（`v0.1.0 → v1.0.0`）

### Batch 0 · 宪法、守卫与工程骨架（`v0.1.0` 已完成）
- [x] 定稿纯原生 C++20 + Win32 + `Windows.UI.Composition` + Direct2D (HLSL) + `MSFTEDIT` 栈，清理全部陈旧 Qt 依赖。
- [x] 落地 8 份零冗余文档、11 模块 CMake 骨架、`CMakePresets.json`、`GlassNote.manifest.in`、`arch_guards.cmake`（+ 自检）、`audit_perf_hotpaths.py`、`lint_diff.ps1`、`pre_commit_hook.ps1`、`dev.ps1`、`gate.ps1` 并全绿通过。

### Batch 1 · 无 UI 核心层与原子存储（`v0.2.0` 已完成）
- [x] `gn_domain`：`NoteModel`、`NoteTint`（6 色）、`DockEdge`、`ThemeMode`、`FontSpec`（单便签独立字体 + 全局默认字体）、`AppSettings`、`DisplayLayout` 负坐标/混 DPI 钳制与边界不变量。
- [x] `gn_storage`：静态引入 MIT `yyjson`（`src/third_party/yyjson/`）；实现 `AtomicJsonWriter`（`.tmp` → `_commit`/刷盘 → 原子替换 + 仅合法 schema 轮转 `.bak`）、`NoteRepository`、`ArchiveStore`、`DebouncedSaver`（300ms + `flushNow()`）、`CachedPreferences`。
- [x] `gn_app`：`NoteManager`（事务归档/恢复与二次确认强删）、`DockStateMachine`（≤16px 吸附 + 防误触默认 180ms + 焦点保护）、`PreferencesBus`（细粒度隔离 + RAII 退订）、`StartupProfiler`。
- [x] 验收：静态接入 `Catch2` v3.7.1，T1 全量单测与魔鬼边界（3,055 断言 / 18 用例，含断流写盘、坏 JSON 回退、Unicode 路径、负坐标多屏、500 便签/1MB 正文）在 `dev` 与 `asan` 100% 绿灯，独立对抗审查 `0 P0 / 0 P1`，推送 `v0.2.0`。

### Batch 2 · 原生 GPU 液态玻璃引擎与首张可编辑浮窗（`v0.3.0` 已完成）
- [x] `gn_platform`：`WinHandle` RAII、`ScreenBounds`（`PerMonitorV2` 多屏/负坐标/拔屏钳制）、`SystemPrefsObserver`（暗色/减透明/减动效）。
- [x] `gn_glass_gfx`：共享单设备 `D2DDeviceHub`、`DCompBackdrop`（`HostBackdropBrush` + 饱和度/模糊 + G2 超椭圆 20px，失焦不发灰）、编译期 HLSL 1px 菲涅尔内高光与光标微光泽、三级降级（含 `WARP`）。
- [x] `gn_glass_gfx`：`WindowlessRichEdit`（`MSFTEDIT` `TxDrawD2D` → 纯接口 `ITextSurface`），验证中文拼音 IME、Emoji、LF/CRLF、撤销/剪贴板。
- [x] 验收：首张真液态玻璃浮窗可原生零抖动拖动与打中文；1 窗私有内存 `6.64 MiB`（`< 15 MB`）、冷启动 `33 ms`（`< 100 ms`）、体积 `383 KiB`、`dev`+`ASan` 100% 绿灯、独立对抗复审 `0 P0 / 0 P1`，回填实测基线并推送 `v0.3.0`。

### Batch 3 · 交互闭环与贴边防误触胶囊（`v0.4.0` 已完成）
- [x] `gn_ui_kit`：`GlassPillBar`、`GlassButton`、`ToggleSwitch`、`GlassSlider`、`SegmentedPill`、`ToastPill`、1.5px SF 路径图标、`SpringPhysics` 与零缺陷布局审计器。
- [x] `gn_ui_note`：静息 0 按钮 → 悬停 120ms 浮现胶囊、双击置顶、6 色/双透明度/独立字体弹出层、失焦淡化、IME 安全 `Esc` 链、待办清单与等宽块。
- [x] `gn_ui_dock`：贴边吸附、7px 色光胶囊、可配延迟弹簧展开、焦点保护与移出自动收起。
- [x] 验收：T1+T2 `10/10` 契约全绿（`dev`+`ASan`，含 6 色 × 双主题 WCAG ≥ 4.5:1、0 截断重叠、高 DPI `OverlayRenderer` 像素对齐与防误触状态机）、冷启动 `41 ms` / 1 窗 `7.18 MiB` / 体积 `500 KiB` / 独立对抗复审 `0 P0 / 0 P1`，推送 `v0.4.0`。

### Batch 4 · 归档箱、极简设置、托盘玻璃菜单与系统集成（`v0.5.0` 已完成）
- [x] `gn_ui_panels`：虚拟化归档箱（1,200 条 `O(visible)` 滚动、UTF-8 搜索、恢复、二次确认清除默认「取消」）+ macOS Unified Panel 极简设置窗（防抖落盘与 `PreferencesBus` 实时广播）。
- [x] `gn_ui_tray`：自绘 32×32 玻璃托盘图标与液态玻璃右键菜单（零 Win32 老菜单穿帮，支持多屏钳制与键盘导航）。
- [x] `gn_platform` + `gn_shell`：`GlobalHotkey`（`Alt+N` / `Alt+S`）、`SingleInstanceIpc`、`WM_QUERYENDSESSION` 关机同步强刷、开机静默启动（`--silent` 零闪窗）与懒建即毁面板宿主。
- [x] 验收：T1+T2 `12/12` 全绿（`dev`+`ASan`）、冷启动 `47 ms` / 1 窗 `6.57 MiB` / 体积 `674 KiB` / `0` 空闲定时器 / 独立对抗复审 `0 P0 / 0 P1`，推送 `v0.5.0`。

### Batch 5 · 极限压测、零泄漏验收与正式发版（`v1.0.0` 已完成）
- [x] `tests/t3_perf/`（`gn_tests_t3_perf`：`test_perf_cold_start`、`test_perf_frame_time`、`test_perf_zero_leak`、`test_perf_ten_windows`，`RESOURCE_LOCK desktop_window` + `TIMEOUT 60`）：冷启动 `45 ms`、200% DPI 离屏 `p50 0.754 ms / p95 1.069 ms`（600×560 实窗 `p50 1.747 ms`）、空闲 `0` 定时器、50 轮开合 `GDI 0 / USER 0 / 句柄 0 / 私有内存 +0.30 MiB`、10 窗并发私有内存 `10.22 MiB`（`10/10 HostBackdrop`）全量自动门禁绿灯。
- [x] 全软件 100% 中文 UI 收口（含字体分段 SSOT 与面板高对比度 Tier 3 能力协商、`DCompBackdrop` `IClosable::Close()` 显式回收）+ 独立对抗复审（`0 P0 / 0 P1`）→ 发布单文件 `v1.0.0`（`676.0 KiB`）并推送远端与 Tag。

## 3. V2 储备池（V1 仅预留接口）
- 纯 `.md` 文件夹双写（兼容 Obsidian）· Spotlight 全局搜索（`Alt+F`）· 剪贴板图片内嵌 · 多屏工作区快照。
