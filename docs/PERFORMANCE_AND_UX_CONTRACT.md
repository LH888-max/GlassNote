# GlassNote 性能契约、实测基线与测试矩阵（三合一单一真源 · 硬控 ≤ 8 KiB）

> 合并「硬预算 + 实测基线 + 反模式机审黑名单 + UX 不变量 + T1/T2/T3 测试计划」于一表，杜绝多文件重复与数值漂移。

## 1. 量化硬预算与最新实测基线（严禁编造，仅记真实机测）

| 指标 | 目标值 | 红线值 | 最新实测 (`v0.3.0` Batch 2 · Win11 150% DPI) | 验收手段 |
| --- | --- | --- | --- | --- |
| 空闲 CPU / 活跃定时器 | `0.0%` / `0` | `> 0.1%` / `> 0` | **`0` 活跃定时器**（实窗静置 & T2 断言） | T3 静置断言 + 任务管理器 |
| 冷启动首帧 (`--profile-startup`) | `< 60 ms` | `> 150 ms` | **`33 ms`**（`core 0-1ms` / `gpu 13ms` / `win 27ms` / `frame 33ms`） | T3 冷启动探针 |
| 私有内存：1 窗 / 10 窗 | `< 12` / `< 22 MiB` | `> 15` / `> 25 MiB` | **1 窗 `6.64 MiB`**（`--solid 5.96 MiB`，`host_backdrop=1`）；10 窗待 Batch 5 | T3 `GetProcessMemoryInfo` |
| 单帧绘制耗时 (200% DPI) | `< 1.5 ms` | `> 4.0 ms` | 冷首帧 `2.50 ms`（150% 实窗）；200% 稳态待 Batch 5 T3 门禁 | T3 帧计时门禁 |
| 50 轮开合资源泄漏 (`GDI`/`USER`/`句柄`) | `0 / 0 / ≤ 2` | `> 2 / > 2 / > 4` | 单窗稳态 `GDI 12 / USER 17 / 句柄 230`；50 轮压测待 Batch 5 | T3 `test_perf_zero_leak` |
| Release 单文件体积 | `~2.0 MiB` | `> 5.0 MiB` | **`383 KiB`**（`392,192 B`，0 警告） | 构建产物大小核验 |
| 编辑防抖落盘合并 | `300 ms` | 禁逐键刷盘 | **100 次连写 → 1 次落盘**（T1+T2 `7/7` 绿，`dev`+`ASan` 100% 通过） | T1 100 次连写 `≤ 2` 次落盘 |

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
- **T2 WARP 离屏 UI 契约（`tests/t2_ui/`，`D3D_DRIVER_TYPE_WARP` 无显卡可跑）**：
  - Light/Dark × 6 色在白/灰/黑三底合成实测 WCAG **≥ 4.5:1**；Tier 3 减透明/减动效断言。
  - 静息隐藏 → 悬停 120ms 浮现 → 失焦淡化 → 悬停回亮；归档箱 1,000 条虚拟滚动 `O(visible)`；全控件布局审计（0 截断、0 重叠、0 越界、0 零尺寸）。
- **T3 实机性能、零泄漏与真 DPI 实窗（`tests/t3_perf/`）**：
  - 自动化断言 §1 全部硬预算（冷启动、200% DPI 帧耗时、静置 0 定时器、50 轮开合零泄漏、1/10 窗私有内存）。
  - 真机 `100% / 150%` DPI × 浅深色实窗巡检：G2 超椭圆无锯齿、1px 菲涅尔内高光清晰、失焦保持模糊、中文 IME 候选框对齐。
