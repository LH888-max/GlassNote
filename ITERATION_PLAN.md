# GlassNote — 活跃迭代路线图（硬控 ≤ 6 KiB）

> 当前活跃里程碑：**`v1.1.0`（成熟度、真毛玻璃、交互式待办与发布交付）** · 上一发版：**`v1.0.0`**（历史见 `CHANGELOG.md` 与 Git Tag）· 顶层宪法：[AGENTS.md](AGENTS.md)
> 纪律：仅保留当前活跃里程碑，每 Batch 必须通过对应分级门禁并提交后再进入下一批。

## 1. SemVer 升位与推送规则
- `v1.0.0`：V1 核心架构、多窗液态玻璃、归档/设置/托盘与 T1/T2/T3 基线收官（已完成，Tag `v1.0.0`）。
- `v1.x.0`：向后兼容的新增特性、成熟度打磨与交付升级；`vX.Y.Z`：缺陷修复与安全加固。

## 2. `v1.1.0` 实施批次（真机实测缺陷根治 + 交互待办 + 安装器交付）

### Batch 6 · 真毛玻璃、高 DPI 编辑器、滚动条与像素级测试底座（P0 · 已完成）
- [x] **共享轻量 WARP + DWM 真 GPU 模糊架构**：实测 GPU UMD 驱动会将单窗私有内存推高至 `66.7 MiB`（vs WARP `6.6 MiB`），因此保持轻量前景交换链走 WARP（`--hw-d3d` 可选）而由 DWM 硬件 GPU 承担实时 `HostBackdropBrush` 模糊与高帧率合成。
- [x] **真 `HostBackdropBrush` 模糊根因修复**：查明 `v1.0.0` 向 `CLSID_D2D1Saturation` 传入 `>1.0` 导致 DWM 异步编译静默失败，改用 Rec.709 `CLSID_D2D1ColorMatrix` + `CLSID_D2D1GaussianBlur`，暴露 `hasActiveBlurEffect()` 并禁止未模糊原始 `hostBrush` 伪装成功（实测高频棋盘格边缘方差降至 `6.3%`）。
- [x] **高 DPI `WindowlessRichEdit` 坐标统一**：按 `dcDpi` 对齐 `TxDrawD2D`、`TxGetExtent` 与 `EM_SETZOOM(monitorDpi, dcDpi)`，在 100%/125%/150%/200% DPI 及 150% 实窗下排版宽占比均达 `99.0%–99.2%`，光标误差 `-1.3 dip`。
- [x] **顶部安全留白与细长玻璃滚动条**：顶部避让提升至 `42 dip`；接线 `TxShowScrollBar`/`TxSetScrollRange`/`TxSetScrollPos`/`TxGetVScroll`，超长正文自动渲染半透明玻璃滚动条与顶缘已滚提示线。
- [x] **像素级回归门禁**：落地 T2 多 DPI 像素回读、150% 实窗光标对齐、滚动溢出检测与 T3 真桌面高频棋盘格模糊方差 `test_perf_live_blur`。

### Batch 7 · 交互式勾选待办清单与全应用 UX/视觉精修（P0 · 已完成）
- [x] **交互式勾选待办清单**：每条事项左侧渲染可点击液态玻璃圆形复选框（`○` ↔ 强调色 `✓` + 删除线 + 降灰）；支持 `Enter` 续行、空行回车/行首退格退出、`[] ` 触发、`Ctrl+Shift+L` 切换；磁盘保持 `- [ ] ` / `- [x] ` 纯 Markdown 兼容且通过 `ITextDocument::BeginEditCollection()` 实现单步 `Ctrl+Z`/`Ctrl+Y` 原子撤销。
- [x] **全应用液态玻璃悬停提示（Tooltip）**：工具胶囊 8 按钮、6 色圆点、字号 `-/+`、归档箱/设置窗按钮补齐中文功能名 + 快捷键悬停浮标；`LayoutAuditBox` 强制 100% 图标按钮 Tooltip 覆盖，胶囊高度拉至 `30 dip`（垂直呼吸间距 `4 dip >= 3 dip`）。
- [x] **工具栏与光学材质升级**：分离“面板展开”与“已设独立字体”指示点；重绘调色盘三色滴矢量图标；接入 Win11 原生 `DWMWA_WINDOW_CORNER_PREFERENCE` 柔滑外投影并微调深色高光与通透度（WCAG ≥ 4.5:1 全绿）。
- [x] **补齐编辑器与面板交互短板**：新增窗内液态玻璃右键菜单（撤销/重做/剪切/复制/粘贴/全选/切换待办/归档）；归档搜索框接入中文 `WM_IME_COMPOSITION` 与 `Ctrl+V` 粘贴 + DirectWrite 省略裁切；设置面板全局快捷键支持交互录制改键（含 `WM_SYSKEYDOWN` `Alt` 组合键）。

### Batch 8 · 专属图标、标准 Windows 安装器、真机视觉巡检与 `v1.1.0` 发版（P1 · 已完成）
- [x] **专属多尺寸 `.ico` 与 PE 元数据**：生成 7 尺寸液态玻璃 `assets/GlassNote.ico`（16–256px）+ `cmake/GlassNote.rc.in`（`RT_GROUP_ICON` + `VS_VERSION_INFO` 同步 `VERSION.txt`），统一资源管理器/任务栏/Alt+Tab/托盘图标。
- [x] **标准 Windows 安装器与便携包双交付**：落地单文件原生 GUI 安装器 `GlassNoteSetup.exe`（`installer/` 模块化拆分 + 优雅关闭运行中实例 + 零 `cmd.exe` 自删卸载器，另附 `GlassNote.iss`），接入 `tools/package_release.ps1` 同版归档安装器与便携单文件并自动执行 `verify_pe.py` 与沙盒装卸回环验证。
- [x] **真机高 DPI 桌面视觉验收门禁**：落地 `tools/verify_visuals.ps1` / `verify_visuals.py` 自动抓取 6 组高 DPI 实景并完成 4 轮视觉 QA（`0 P0 / 0 P1`），同步启用 `DWMWA_USE_HOSTBACKDROPBRUSH` 与 `rootVisual` 恒 `1.0f` 防穿透、D2D 连续居中删除线。
- [x] **发版收官**：独立对抗审查（`0 P0 / 0 P1`）→ `gate.ps1 -IncludeAsan` 全绿 → 同步 `VERSION.txt`、`CHANGELOG.md` 与实测基线 → 打 Tag `v1.1.0` 推送远端 → `package_release.ps1` 归档 `Final_Releases/` 并清理中间产物。

## 3. V2 储备池（预留接口）
- 纯 `.md` 文件夹双写（兼容 Obsidian）· Spotlight 全局搜索（`Alt+F`）· 剪贴板图片内嵌 · 多屏工作区快照。
