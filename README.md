# GlassNote

面向 Windows 11 的超轻量、高帧率、极低内存 **2026–2027 Apple Liquid Glass 风格**桌面浮动便签。纯本地、零遥测、单文件原生 `.exe`（目标 `~2 MB`）。

## 为什么采用纯原生 GPU 方案

| 维度 | Electron | Tauri 2 (WebView2) | Qt 6 Widgets | **原生 C++20 + DComp + Direct2D** |
| --- | --- | --- | --- | --- |
| 10 窗私有内存 | 250–400 MB | 120–220 MB | 35–44 MB | **< 25 MB（共享单 D2D/D3D 设备）** |
| 冷启动首帧 | 800–1500 ms | 300–600 ms | ~140 ms | **< 50–100 ms** |
| 空闲 CPU | 0.5–2% | 0.1–0.5% | 0.0% | **0.0%** |
| 液态玻璃质感 | 模拟 | WebView 合成受限 | CPU 光栅 | **HostBackdropBrush + G2 超椭圆 + HLSL 内高光 + 失焦常驻通透** |
| 体积 | ~90 MB | ~5 MB (+WebView2) | ~22 MB (+Qt) | **~2 MB 单 `.exe`（零外部 DLL）** |

## 构建、测试与 Git 钩子

前置环境：`VS 2022 (v143)` + `Windows 11 SDK 10.0.22621+` + `CMake ≥ 3.25` + `Ninja` + `PowerShell 7 (pwsh)` + `Python 3`（无需 Qt/Node/Rust/.NET；本地路径可用 `tools/.toolchain.local.json` 覆盖）。

```powershell
# 静态审计 + 文档上限 + 守卫自检（< 0.5s）
pwsh -NoProfile -File tools/lint_diff.ps1

# 增量配置、架构守卫、编译与测试（预设：dev | real-window | asan）
pwsh -NoProfile -File tools/dev.ps1 -Preset dev
pwsh -NoProfile -File tools/dev.ps1 -Preset asan -Labels t1_core

# 完整提交/发版门禁
pwsh -NoProfile -File tools/gate.ps1 -IncludeAsan

# 归档单文件可执行程序至 Final_Releases/vX.Y.Z_<时间戳>/ 并自动清理中间产物
pwsh -NoProfile -File tools/package_release.ps1

# 仅清理中间构建产物，保持工作区干净（保留 Final_Releases/）
pwsh -NoProfile -File tools/clean.ps1

# 启用本地 Git pre-commit 钩子（初始化 Git 仓库后执行一次）
Set-Content -LiteralPath .git/hooks/pre-commit -Encoding ascii -Value "#!/bin/sh`npwsh -NoProfile -File tools/pre_commit_hook.ps1`nexit `$?`n"
```

## 文档导航（全仓仅保留 8 份单一真源，含本文）

1. [AGENTS.md](AGENTS.md) — 全局宪法、红线、Git 提交与推送规范
2. [ITERATION_PLAN.md](ITERATION_PLAN.md) — 当前活跃里程碑与 Batch 清单
3. [docs/CODE_MAP.md](docs/CODE_MAP.md) — 模块 ↔ CMake Target ↔ 源码 ↔ 测试速查
4. [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — 4 层 GPU 液态玻璃管线与核心数据流
5. [docs/DESIGN_SYSTEM.md](docs/DESIGN_SYSTEM.md) — 2026–2027 Liquid Glass 视觉与交互规范
6. [docs/PERFORMANCE_AND_UX_CONTRACT.md](docs/PERFORMANCE_AND_UX_CONTRACT.md) — 硬预算、实测基线、反模式黑名单与 T1/T2/T3 测试矩阵
7. [CHANGELOG.md](CHANGELOG.md) — 版本发版记录
