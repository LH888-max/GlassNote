# GlassNote 性能契约、实测基线与测试矩阵（三合一单一真源 · 硬控 ≤ 8 KiB）

> 合并「硬预算 + 实测基线 + 反模式机审黑名单 + UX 不变量 + T1/T2/T3 测试计划」于一表，杜绝多文件重复与数值漂移。

## 1. 量化硬预算与最新实测基线（严禁编造，仅记真实机测）

| 指标 | 目标值 | 红线值 | 最新实测 (`v1.1.0` 正式版 · Win11 Release `dev`) | 验收手段 |
| --- | --- | --- | --- | --- |
| 空闲 CPU / 活跃定时器 | `0.0%` / `0` | `> 0.1%` / `> 0` | **`0` 活跃定时器**（1 窗 / 10 窗 / 200% DPI / 50 轮实测；`drawD2D` 0 失效重绘） | T3 `test_perf_*` + T2 静置断言 |
| 冷启动首帧 (`--profile-startup`) | `< 60 ms` | `> 150 ms` | **`58 ms`**（`Tier 1 DirectComposition` + `host_backdrop=1` + `blur_active=1`） | T3 `test_perf_cold_start` |
| 私有内存：1 窗 / 10 窗 | `< 12` / `< 22 MiB` | `> 15` / `> 25 MiB` | **1 窗 `7.17 MiB` / 10 窗 `18.57 MiB`**（共享单设备，0 空闲定时器） | T3 `test_perf_ten_windows` |
| 单帧绘制耗时 (200% DPI) | `< 1.5 ms` | `> 4.0 ms` | **200% 离屏 `p50 0.597 ms / p95 0.682 ms`**；600×560 实窗 `p50 2.199 ms / p95 3.777 ms` | T3 `test_perf_frame_time` |
| 真桌面毛玻璃方差衰减 (`0.72` 失焦) | `< 12%` / 光透 `> 38` | `> 25%` | **边缘方差 `1.9%`**（`17.55 → 0.34`）、真实桌面光透 **`luma = 78.8`**（零重影） | T3 `test_perf_live_blur` |
| 50 轮开合资源泄漏 (`GDI`/`USER`/`句柄`) | `0 / 0 / ≤ 2` | `> 2 / > 2 / > 4` | **`ΔGDI = 0 / ΔUSER = 0 / Δ句柄 = 2 / Δ私有内存 +0.48 MiB`** | T3 `test_perf_zero_leak` |
| Release 单文件体积 | `~2.0 MiB` | `> 5.0 MiB` | **`787.5 KiB`**（`0.769 MiB`，内嵌 7 尺寸 `.ico` + `VS_VERSION_INFO`，0 警告） | T3 `test_perf_cold_start` |
| 编辑防抖落盘合并 | `300 ms` | 禁逐键刷盘 | **100 次连写 → 1 次落盘**（`dev` 全量 + `ASan` T1/T2 100% 全绿） | T1 100 次连写 `≤ 2` 次落盘 |

> 历史版本实测演进随发版留存 Git 历史，本表仅保持最新基线快照。

## 2. 静态反模式与文档卫生黑名单（`tools/audit_perf_hotpaths.py` 自动机审）

| 规则 ID | 拦截内容 | 正确做法 |
| --- | --- | --- |
| `DOC_SIZE_EXCEEDED` | 核心 `.md` 超字节上限（`AGENTS`/`ITERATION_PLAN`/`ARCHITECTURE`/`DESIGN_SYSTEM` ≤ 6 KiB，`CODE_MAP`/`README` ≤ 4 KiB，本文件 ≤ 8 KiB） | 精炼内容、杜绝重复与截断 |
| `STRAY_DOC_FILE` | 根目录或 `docs/` 出现白名单外的过程草稿 `.md` | 仅留 8 份真源文档，过程稿禁入仓 |
| `STALE_QT_REFERENCE` | 源码/CMake 残留 `Qt6`/`QWidget`/`QML` | 坚持纯原生 C++20 + Win32 + DComp + D2D |
| `WIN32_HEADER_LEAK` | `src/` 或 `ui/` 出现 `<windows.h>`/`<d2d1*>`/`<dcomp.h>`/`<textserv.h>` | 全部收口入 `platform/` |
| `RAW_NEW_DELETE` | 生产代码出现裸 `delete` | 用 `std::unique_ptr`/`ComPtr`/RAII |
| `SYNC_FILE_IO_IN_UI` | `ui/` 调用 `std::ofstream`/`CreateFileW`/`WriteFile` | 走 `gn_app` → `gn_storage` 防抖原子写 |
| `HARDCODED_COLOR_IN_UI` | `ui/note|dock|tray|panels` 硬编码 `#RRGGBB` 或 `ColorF(0x...)` | 统一读 `ui/kit/theme_tokens.h` |
| `UNBOUNDED_POLLING_TIMER` | `platform/` 与 `ui/kit/` 外调用 `SetTimer` | 纯事件驱动，动画结束立即 `KillTimer` |
| `LOCAL_PATH_LEAK` | 源码或脚本硬编码绝对盘符/用户/`Program Files`/`AppData`/`Windows Kits` 路径 | 相对路径、KnownFolder API 或 `toolchain_env.psm1` 动态探测 |
| `NO_SLEEP_IN_UNIT_TESTS` | `tests/t1_core/` 或 `tests/t2_ui/` 调用 `Sleep()`/`sleep_for()` | 注入 `FakeClock` 瞬时推进，保证毫秒级耗时与 0 时序抖动 |

## 3. 交互心流与安全不变量

1. **拖动与全屏**：顶部热区原生 `SC_MOVE` 无抖动拖动；双击切置顶；全屏写代码时置顶浮层稳稳可见不抢焦点。
2. **防误触贴边**：贴边胶囊停留 `≥ hoverDelayMs`（默认 `180ms`）才展开，移出防抖收起。
3. **IME 与 `Esc` 责任链**：拼音组合态不被单键快捷键打断；`Esc` 按 `子弹出层 → 搜索框 → 失焦回退` 单链处理。
4. **三级反馈与人话**：常规提示用 `1.8s` 非阻塞 `ToastPill`；仅彻底删除用二次确认且默认焦点「取消」；全软件 100% 自然中文，出错给「原因 + 下一步操作」。
5. **多屏与关机**：拔屏重启自动钳制回当前工作区；`WM_QUERYENDSESSION` 同步落盘零丢字。

## 4. T1 / T2 / T3 分层测试与边界验收矩阵

所有测试经 `gn_test_support`（`ScopedDataSandbox` + `FakeClock`）隔离，**0 宿主机污染**、**0 `SKIP()`**、**0 真实等待**。为避免链接时间膨胀，按层级聚合成 3 个快链测试可执行体（`gn_tests_t1_core` / `gn_tests_t2_ui` / `gn_tests_t3_perf`）；T1/T2 满并发运行，T3 实窗绑定 `RESOURCE_LOCK desktop_window` 串行隔离；日常迭代可用 `dev.ps1 -Affected` 自动按改动范围最小化编译与回归。

- **T1 无头核心（`tests/t1_core/`，Catch2 + `dev` & `asan` 预设，秒级）**：
  - `test_domain`：透明度/尺寸钳制、6 色与独立字体往返、UTF-8/Emoji/CRLF 零篡改。
  - `test_storage`：断流原子写（原文件完好 + 0 孤立 `.tmp`）、截断/0 字节/非法 JSON 自动回退 `.bak`、100 次连写防抖合并 `≤ 2` 次 + `flushNow()`、归档/恢复/二次删除。
  - `test_platform` / `test_app`：负坐标副屏（`x=-1920`）、混 DPI、拔屏钳制；`DockStateMachine`（`≤16px` 吸附、`100ms` 不弹/`180ms` 展开）；`PreferencesBus` 信号隔离。
  - `test_devil_boundaries`：500 便签全量加载、1 MiB 单正文、100 轮新建/归档/恢复（ASan 全绿）。
- **T2 WARP 离屏 UI 与像素回读契约（`tests/t2_ui/`，`D3D_DRIVER_TYPE_WARP` 无显卡可跑）**：
  - Light/Dark × 6 色在白/灰/黑三底合成实测 WCAG **≥ 4.5:1**；Tier 3 减透明/减动效断言。
  - **多 DPI（100%/125%/150%/200%）像素回读**：真实 `TxDrawD2D` 渲染像素验证正文宽占比 `≥ 75%`、首行像素避让顶部胶囊（零遮挡）、光标像素与末字右缘误差 `≤ 6 dip`、待办勾选切换渲染强调色 `✓` 与删除线降灰态。
  - **交互与布局完备性**：全图标按钮 100% 非空中文 Tooltip + 快捷键断言、按钮与父胶囊垂直呼吸间距 `≥ 3 dip`、0 截断/0 重叠/0 越界；待办点击/回车续行/空行退出/撤销同步、编辑器右键菜单、滚动条同步、归档箱 1,000 条虚拟滚动与 IME/粘贴。
- **T3 实机性能、真毛玻璃、零泄漏与视觉交付门禁（`tests/t3_perf/` + `tools/verify_visuals.ps1`）**：
  - 自动化断言 §1 硬预算（冷启动、200% DPI 帧耗时、静置 0 定时器、50 轮开合零泄漏、1/10 窗私有内存）与 **真桌面背景高频模糊方差下降断言**（`test_perf_live_blur`，禁止未模糊原始 `hostBrush` 静默通过）。
  - 发版前必跑 `tools/verify_visuals.ps1` 抓取高 DPI 桌面 6 组核心实景图人工视觉验收 + `package_release.ps1` PE 资源校验（多尺寸 `RT_GROUP_ICON`、`VS_VERSION_INFO` 对齐 `VERSION.txt` 与安装器完整性）。
