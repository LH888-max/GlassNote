# GlassNote — 活跃迭代路线图（硬控 ≤ 6 KiB）

> 当前活跃里程碑：**`v1.1.0`（成熟度、真毛玻璃、交互式待办与发布交付）** · 上一发版：**`v1.0.0`**（历史见 `CHANGELOG.md` 与 Git Tag）· 顶层宪法：[AGENTS.md](AGENTS.md)
> 纪律：仅保留当前活跃里程碑，每 Batch 必须通过对应分级门禁并提交后再进入下一批。

## 1. SemVer 升位与推送规则
- `v1.0.0`：V1 核心架构、多窗液态玻璃、归档/设置/托盘与 T1/T2/T3 基线收官（已完成，Tag `v1.0.0`）。
- `v1.x.0`：向后兼容的新增特性、成熟度打磨与交付升级；`vX.Y.Z`：缺陷修复与安全加固。

## 2. `v1.1.0` 实施批次（真机实测缺陷根治 + 交互待办 + 安装器交付）

### Batch 6 · 真毛玻璃、默认硬件渲染、高 DPI 编辑器与像素级测试底座（P0）
- [ ] **默认硬件 D3D11**：`ui/shell/main.cpp` 默认 `preferHardwareD3D = true`（保留 `--warp` 软渲染回退开关），禁止默认落回 CPU WARP。
- [ ] **真 `HostBackdropBrush` 模糊诊断与修复**：排查 `dcomp_effects.cpp` `CreateEffectFactory` / `IGraphicsEffectD2D1Interop` 静默回退根因；暴露 `hasActiveBlurEffect()`，严禁把未模糊的原始 `hostBrush` 伪装成模糊成功。
- [ ] **高 DPI `WindowlessRichEdit` 坐标统一**：彻底对齐 `100%/125%/150%/200%` DPI 下的 `TxDrawD2D`、`TxGetExtent`、`clientRect`、选区、光标与鼠标命中，根治 150% DPI 2/3 宽度提前折行、光标漂移与顶行被胶囊遮挡。
- [ ] **顶部安全留白与细长玻璃滚动条**：加大编辑区顶部避让，真实接线 `TxSetScrollRange`/`TxSetScrollPos` 与静息自动隐藏细长滚动条 + 顶/底微渐变，消除正文滚出视野却无提示的“空白假象”。
- [ ] **像素级回归门禁**：新增 T2 多 DPI（100/125/150/200%）像素回读契约（排版宽占比 ≥75%、首行避让胶囊、光标对齐误差 ≤6 dip）与 T3 真桌面高频模糊方差 + 硬件 D3D11 断言。

### Batch 7 · 交互式勾选待办清单与全应用 UX/视觉精修（P0）
- [ ] **交互式勾选待办清单**：每条事项左侧渲染可点击液态玻璃圆形复选框（`○` ↔ 强调色 `✓` + 删除线 + 降灰）；支持 `Enter` 续行、空行回车/行首退格退出、`[] ` 触发、`Ctrl+Shift+L` 切换；磁盘保持 `- [ ] ` / `- [x] ` 纯 Markdown 兼容且 `Ctrl+Z`/`Ctrl+Y` 撤销同步。
- [ ] **全应用液态玻璃悬停提示（Tooltip）**：工具胶囊全部按钮、6 色圆点、字号 `-/+`、归档箱/设置窗按钮补齐中文功能名 + 快捷键悬停浮标；`LayoutAuditEntry` 强制 100% 图标按钮 Tooltip 覆盖与父容器呼吸间距 `≥ 3 dip`。
- [ ] **工具栏与光学材质升级**：拉开胶囊高度与按钮呼吸间距；区分“面板展开”与“已设独立字体”指示态；重绘调色盘/贴边/归档清晰 SF 图标；补齐无边框柔滑外投影（Drop Shadow）与定向高光，优化深色通透度。
- [ ] **补齐编辑器与面板交互短板**：新增液态玻璃右键菜单（剪切/复制/粘贴/全选/撤销/切换待办/归档）；归档搜索框接入中文 IME 组合输入与 `Ctrl+V` 粘贴 + 真实 DirectWrite 省略裁切；设置面板全局快捷键支持交互录制改键。

### Batch 8 · 专属图标、标准 Windows 安装器、真机视觉巡检与 `v1.1.0` 发版（P1）
- [ ] **专属多尺寸 `.ico` 与 PE 元数据**：设计液态玻璃风格多尺寸 `GlassNote.ico`（16–256px）+ `GlassNote.rc`（`RT_GROUP_ICON` + `VS_VERSION_INFO` 同步 `VERSION.txt`），统一资源管理器/任务栏/Alt+Tab/托盘图标。
- [ ] **标准 Windows 安装器与便携包双交付**：新增标准安装器脚本并接入 `tools/package_release.ps1`，同版输出安装器 `GlassNote-Setup-vX.Y.Z.exe` 与便携单文件 `GlassNote.exe`，附 PE 图标/版本资源自动校验。
- [ ] **真机高 DPI 桌面视觉验收门禁**：新增 `tools/verify_visuals.ps1` 自动抓取 6 组核心实景（默认待办便签、悬停胶囊+Tooltip、配色/字体弹出层、右键菜单、归档与设置面板、贴边胶囊），逐图核验通过后由 `clean.ps1` 清理。
- [ ] **发版收官**：独立对抗审查（`0 P0 / 0 P1`）→ `gate.ps1 -IncludeAsan` 全绿 → 同步文档基线与 `CHANGELOG.md` → 打 Tag `v1.1.0` 推送远端 → `package_release.ps1` 归档 `Final_Releases/` 并清理中间产物。

## 3. V2 储备池（预留接口）
- 纯 `.md` 文件夹双写（兼容 Obsidian）· Spotlight 全局搜索（`Alt+F`）· 剪贴板图片内嵌 · 多屏工作区快照。
