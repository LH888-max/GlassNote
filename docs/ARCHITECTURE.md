# GlassNote 架构与渲染管线设计（硬控 ≤ 6 KiB）

> 模块目录与 Target 索引见 [CODE_MAP.md](CODE_MAP.md)，本文件只承载依赖拓扑、四层 GPU 液态玻璃管线、三级降级与核心数据流。

## 1. 物理库隔离拓扑（`cmake/arch_guards.cmake` 构建期强拦）

```text
[1. 无 UI 纯 C++20 核心 src/ — A5 守卫禁连 platform/gfx/ui]
  gn_domain  →  gn_storage (+ yyjson)  →  gn_app

[2. Win32 与 GPU 独占区 platform/ — 全仓唯一允许系统/D2D/DComp/RichEdit 头文件]
  gn_platform  →  gn_glass_gfx（共享单一 D2DDeviceHub + DComp + HLSL + TxDrawD2D）

[3. 横向隔离 UI 层 ui/ — A6 守卫禁业务模块互 #include 或互连]
                    GlassNote (ui/shell 薄宿主 + Manifest)
         ┌──────────────┬──────────────┬──────────────┐
     gn_ui_note     gn_ui_dock     gn_ui_tray   gn_ui_panels
         └──────────────┴──────────────┴──────────────┘
                    gn_ui_kit（Apple Liquid Glass 视觉单一真源）
```

**关键架构决定**：
- **共享单 GPU 设备池（`D2DDeviceHub`）**：全进程维护 **1 套** `ID3D11Device` + `ID2D1Device` + `IDCompositionDesktopDevice` + `IDWriteFactory`，默认以轻量 WARP 绘静态前景交换链规避 ~60 MiB 显卡 UMD 堆开销（保留 `--hw-d3d` 选项），同时由 DWM 硬件 GPU 承担 `HostBackdropBrush` 实时模糊与 60–240Hz 拖动，10+ 浮窗单窗增量仅 ~1 MB。
- **低爆炸半径（单一变化轴 + 依赖反转）**：`gn_ui_kit` 与 4 个业务 UI 模块均为 100% 纯标准 C++20（零 Win32/D2D 依赖，通过纯数据 `UiDrawList` 描述视觉），由薄宿主 `ui/shell/glass_style_adapter` 桥接至 `gn_glass_gfx`（`GlassNoteWindow` / `ITextSurface`）。改配色只动 `ui/kit`、改存储/扩 `.md` 只动 `src/storage`、改 HLSL/模糊只动 `platform/glass_gfx`、新增 V2 面板只需新增隔离模块并在 `ui/shell` 装配。
- **纯逻辑下沉与零等待测试接缝（Seams）**：`DockStateMachine`、`PreferencesBus` 与 `DebouncedSaver` 通过 `IClock`（测试注入 `FakeClock`）、`IFileOps`（故障注入）和纯数据 `DisplayLayout` 解耦系统时钟/磁盘/多屏 API，实现微秒级、零抖动 T1 确定性单测；UI 层将布局/命中树与 `HWND` 宿主分离，支持 T2 `WARP` 离屏并发测试。
- **懒构建与确定回收**：归档箱/设置窗打开时懒建、关闭即释放图形表面；便签贴边收起为 `7px` 胶囊后收缩大尺寸绘制表面。

## 2. 四层 GPU 液态玻璃渲染管线与三级降级链

无边框浮窗使用 `WS_EX_NOREDIRECTIONBITMAP` 避免 GDI 双缓冲开销，按 4 层硬件合成：

1. **L0 实时折射基底（`Windows.UI.Composition`）**：`HostBackdropBrush` → Rec.709 `ColorMatrixEffect`（鲜活度微提亮，突破 D2D `Saturation` ≤1.0 限制）→ `GaussianBlurEffect` → `CompositionPathGeometry`（真 **G2 连续 Apple Squircle** 裁切）+ 柔滑外投影。**失焦状态仍保持实时模糊**；暴露 `hasActiveBlurEffect()` 严格校验，禁止未模糊原始 `hostBrush` 静默伪装成功。
2. **L1 自适应亮度安全底纱**：叠加低饱和莫兰迪色纱并维持可读性底线（任意桌面上正文 WCAG `≥ 4.5:1`）。
3. **L2 Direct2D + 编译期 HLSL 光学层**：物理 1px 定向菲涅尔内高光、外轮廓发丝边、光标掠过微光泽（移开即停绘，空闲 0 FPS）与微磨砂噪点。
4. **L3 排版、交互待办与编辑层**：DirectWrite + Win11 原生 `MSFTEDIT.DLL`（`ITextServices2::TxDrawD2D`，统一多 DPI 坐标系经 `ITextSurface` 隔离），直绘透明玻璃层并承载中文 IME、Emoji、撤销/剪贴板、左侧交互复选框沟槽与细长玻璃滚动条。

**三级材质降级（`BackdropTier`）**：
- `Tier 1 (DirectComposition)`：Win11 22H2+ 默认完整四层管线。
- `Tier 2 (FrostedFallback)`：Win10 或 DComp 受限时启用分层透明 + Direct2D 磨砂玻璃与 1px 高光。
- `Tier 3 (HighContrastSolid)`：系统开启「关闭透明效果」/ RDP / T2 `WARP` 离屏时切换高对比实体雾面卡片，保 100% 可读性与测试确定性。

## 3. 核心数据流与防丢保护

1. **编辑防抖与原子落盘**：`ITextSurface` 变更 → `NoteManager` → `DebouncedSaver (300ms)` → `AtomicJsonWriter`（`.tmp` → `FlushFileBuffers` → 原子替换 + `.bak`）。
2. **关机/退出同步强刷**：`TrayIconHost` 与 `GlassNoteWindow` 拦截 `WM_QUERYENDSESSION`/`WM_ENDSESSION` 或正常退出 → 立即调用 `DebouncedSaver::flushNow()` → 有序销毁窗口与 `D2DDeviceHub`。
3. **原生流畅拖动与贴边**：顶部热区走原生 `SC_MOVE` Move Loop（60–240Hz 零抖动）→ 结束由 `ScreenBounds`（支持负坐标与混 DPI）+ `DockStateMachine` 判定是否 `≤ 16 dip` 吸附 → 阻尼弹簧收起为胶囊。
4. **失焦淡化与悬停回亮**：`WA_INACTIVE` → 合成器平滑降至 `inactiveOpacity`（保留模糊）；鼠标移入 → 瞬间平滑回亮至 `activeOpacity` 并 `120ms` 淡入顶部胶囊栏。
5. **单实例与崩溃兜底**：二次启动经 `SingleInstanceIpc` 唤醒已有实例；启动读盘遇损坏 JSON 自动回退 `.bak` 并由 `ScreenBounds` 钳制离屏坐标。
