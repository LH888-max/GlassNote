# GlassNote — 全局宪法与工程规范（常驻精简版 · 硬控 ≤ 6 KiB）

> 定位：Windows 11 超轻量、高帧率、极低内存 **2026–2027 Apple Liquid Glass 风格**桌面浮动便签。纯本地、零遥测、零 Qt/WebView/Electron/WinUI3/.NET 开销。
>
> **按需查档（零重复，绝不猜测）**：
> [ITERATION_PLAN.md](ITERATION_PLAN.md)（当前 Batch）· [docs/CODE_MAP.md](docs/CODE_MAP.md)（模块/Target/测试速查）· [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)（渲染管线与数据流）· [docs/DESIGN_SYSTEM.md](docs/DESIGN_SYSTEM.md)（Liquid Glass 光学规范）· [docs/PERFORMANCE_AND_UX_CONTRACT.md](docs/PERFORMANCE_AND_UX_CONTRACT.md)（预算、实测基线、反模式与 T1/T2/T3 测试）· [README.md](README.md)（命令与预设）。

## 1. 不可违背红线

1. **性能、内存与体积硬预算**：空闲 CPU `0.0%`（禁常驻轮询 `WM_TIMER`）；冷启动 `< 100 ms`（红线 `150 ms`）；私有内存 1 窗 `< 15 MB`、10 窗 `< 25 MB`；单帧 `< 2.0 ms`（红线 `4.0 ms`，跑满 60–240 Hz）；Release 单文件 `~2 MB`（零外部运行时 DLL）。
2. **技术栈定稿（严禁偏离）**：`C++20` + `CMake/Ninja` + `MSVC 2022` + `Win32 (Win11 SDK 22621+)` + `Windows.UI.Composition`（`HostBackdropBrush` 失焦常驻通透 + G2 超椭圆）+ `Direct2D 1.3 / D3D11`（全局共享单设备）+ 编译期 `HLSL` + `DirectWrite` + 原生无窗口 `MSFTEDIT`（`TxDrawD2D`）+ 静态 MIT `yyjson` + `Catch2`。
3. **物理库隔离与卫生（`cmake/arch_guards.cmake` 构建期强拦）**：
   - 纵向：`gn_domain → gn_storage → gn_app` 纯标准 C++20，零 Win32 GUI/D2D/UI 依赖。
   - 平台独占：`<windows.h>` / `<d2d1*>` / `<dcomp.h>` / `<textserv.h>` 仅允许在 `platform/`。
   - 横向：`gn_ui_note` / `gn_ui_dock` / `gn_ui_tray` / `gn_ui_panels` 禁互 `#include` 或链接；共享视觉收口 `gn_ui_kit`，跨模块编排收口 `gn_shell`。
   - 规模与安全：`.cpp ≤ 600` 行、`.h ≤ 250` 行、`0` 裸 `new`/`delete`（强制 `unique_ptr`/`ComPtr`/RAII）、`0` 跳过测试（禁 `SKIP()`）、禁 UI 线程同步 I/O、禁硬编码色值与本机盘符路径。
4. **写盘四重不变量**：① `.tmp → FlushFileBuffers → MoveFileExW` 原子替换 + `.bak` 兜底；② UTF-8/Emoji/换行零篡改，拦截 `WM_QUERYENDSESSION` 同步强刷；③ 软删除进归档箱（彻底删除必二次确认且默认焦点「取消」）；④ 坏/截断/0 字节 JSON 零崩溃自动回退 `.bak`。
5. **编译、视觉与全维零硬编码底线**：MSVC `/W4 /we4062 /we4267 /we4834 /utf-8`，Release `/guard:cf /CETCOMPAT /Brepro /pathmap /PDBALTPATH:%_PDB%`；严禁硬编码——①路径/盘符/SDK 版本（走动态探测与 `GLASSNOTE_DATA_DIR`）、②版本号（唯一真源 `VERSION.txt`）、③色值/圆角/字体（唯一真源 `theme_tokens.h`）、④屏幕分辨率/DPI/任务栏高度（走 `ScreenBounds` 动态查询）、⑤交互阈值魔法数（收口 `AppSettings` 默认值）、⑥拿展示文案判等（强制 `enum class`）。全表面 100% Liquid Glass，零老旧 Win32 控件穿帮。
6. **文档预算与防杂稿红线**：工作树仅保留 8 份规范 `.md`（由 `audit_perf_hotpaths.py` 强控字节上限与白名单），严禁提交过程草稿/临时总结，历史归档交给 Git Tag。

## 2. Git 提交、版本推送与分级门禁

- **每次改动提交**：按单一职责小步提交（`feat:` / `fix:` / `refactor:` / `perf:` / `test:` / `docs:` / `chore:`），提交前必过对应分级门禁与 `lint_diff.ps1`；绝不提交 `_build/`、日志或本机配置。
- **每版迭代推送远程**：里程碑收官先做独立对抗审查（`0 P0 / 0 P1`）→ `gate.ps1 -IncludeAsan` 全绿 → 同步 `VERSION.txt`、`CHANGELOG.md`、`ITERATION_PLAN.md` 与 `docs/PERFORMANCE_AND_UX_CONTRACT.md` 实测基线 → 打 Annotated Tag `vX.Y.Z` → 推送远端代码与 Tag（`git push origin main --follow-tags`）。
- **归档可执行产物并清理中间目录**：每次推进迭代或发版收官后，必须执行 `pwsh -NoProfile -File tools/package_release.ps1` 将单文件 `GlassNote.exe`（配 `BUILD_INFO.txt`、`SHA256.txt`、`VERSION.txt` 及根目录 `LATEST.txt`）归档至独立目录 `Final_Releases/vX.Y.Z_<时间戳>/`（已入 `.gitignore`），并自动调用 `tools/clean.ps1` 清理全部中间构建与缓存产物（`_build/`、`build/`、`_install/`、`__pycache__/`、临时 `.tmp`/`.log`/`.dmp`），保持工作区干净。
- **高频命令**（全部 `.ps1` 用 `pwsh -NoProfile -File`）：
  - 秒检：`pwsh -NoProfile -File tools/lint_diff.ps1`
  - 增量编测：`pwsh -NoProfile -File tools/dev.ps1 -Preset dev`（ASan 加 `-Preset asan -Labels t1_core`）
  - 完整门禁：`pwsh -NoProfile -File tools/gate.ps1 -IncludeAsan`
  - 归档并清理：`pwsh -NoProfile -File tools/package_release.ps1`（单独清理：`tools/clean.ps1`）

| 改动类型 | 提交前必跑验证 |
| --- | --- |
| 纯文档 / `.gitignore` | `lint_diff.ps1` |
| 核心层（`src/`） | `dev.ps1 -Preset dev -Labels t1_core` + `dev.ps1 -Preset asan -Labels t1_core` + `lint_diff.ps1` |
| 平台 / 渲染 / UI（`platform/`、`ui/`） | `gate.ps1` + T2 WARP 契约 + 100%/150% DPI 浅深色实窗核验 |
| 版本迭代发版推送 | 独立对抗审查（`0 P0/0 P1`）→ `gate.ps1 -IncludeAsan` + T3 50 轮零泄漏/10 窗内存实测 → Tag + 推送远端 → `package_release.ps1` 归档 `Final_Releases/` 并清理中间产物 |
