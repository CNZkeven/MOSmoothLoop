# MOSmoothLoop 2.0 — 心灵终结 3.3.6（YR 1.001 UC）单机帧循环解耦与渲染态快照插值

针对《命令与征服：红色警戒 2 —— 尤里的复仇》引擎（`gamemd.exe`，CRC `0x1B499086`）及 **Mental Omega 3.3.6**（CnC-DDraw `4.4.5.0` + Syringe `0.7.3.0 mo` + Ares `3.0`）的深度诊断与修复方案。

通过**零侵入原始可执行文件**的方式（仅 4 个零冲突 Syringe 钩子 + 4 行 `ddraw.ini [gamemd]` 调优），在不改变任何游戏逻辑模拟速度、不破坏存档/触发器/Ares 1450+ 钩子、不触碰联机模式的前提下：

- **v1.0 主循环解耦与弹窗修复**：
  - 慢速档位 **GameSpeed=6（界面 0 最慢）** 滚屏画面变化率从 **`9.3 FPS` → `103.9 FPS`（11.2×）**，P95 间隔从 **`189.8 ms` → `20.9 ms`**；
  - 慢速档位 **GameSpeed=4（界面 2 慢）** 滚屏画面变化率从 **`14.3 FPS` → `94.7 FPS`（6.6×）**；
  - 默认档位 **GameSpeed=2（界面 4 快）** 滚屏画面变化率从 **`30.6 FPS` → `62.5 FPS`（2.0×）**；
  - 正常/不封顶档位消除单核争抢与卡顿尖峰：**`spd=1`** 从 `48.0 FPS`（最大卡顿 `444.5 ms`）升至 **`63.2 FPS`**（`v3 60 Hz`，最大卡顿 `35.1 ms`）；**`spd=0`** 从 `40.9 FPS`（最大卡顿 `611.1 ms`）升至 **`91.1–107.9 FPS`**（`p50=7.0 ms`，最大卡顿 **`21.0 ms`**）；
  - 修复打开 **Esc 选项菜单 / 存档 / 读档弹窗** 时的单核空转忙等 bug，CPU 占用从 **`151.6%` → `38.4–46.9%`**（对比 `singlecpu=true` 基线的 `99.7%` 同样大幅下降）。
- **v2.0 渲染态快照插值（新增）**：
  - 对单位、步兵、飞行器、弹道、粒子、独立动画与体素碎片进行**渲染期 `prev(N-1) → curr(N)` 位置与朝向（炮管/车身/炮塔）插值**，渲染完立刻还原精确模拟状态；
  - **静止镜头 `GameSpeed=6`（`sim=10.4 Hz`）** 下，`144 FPS` 紧裁剪实测战斗分块更新率从 **`10.4 FPS` → `47.9–54.0 FPS`（4.6×–5.2×）**，`p50` 间隔从 **`97.2 ms` → `14.0–14.2 ms`（-85%～-86%）**；
  - **静止镜头 `GameSpeed=4`（`sim=15.6 Hz`）** 下，热点分块更新率从 **`15.6 FPS` → `63.9 FPS`（4.1×）**、`8.0 FPS` → **`27.9 FPS`（3.5×）**，`p50` 从 **`69.1 ms` → `14.0–14.1 ms`（-80%）**；
  - 内部额外渲染耗时平均仅 **`2.66–4.27 ms`**（与未插值基本持平）。

> **安全声明**：本仓库不包含任何受版权保护的游戏文件（`gamemd.exe`、`Ares.dll`、`ddraw.dll`、存档等），也不包含任何个人隐私配置（`RA2MO.ini`、`spawn.ini`、`client.log` 等）。所有改动**仅作用于单机模式（战役 `SessionType=0` / 遭遇战 `SessionType=5`）**，联机模式 100% 原样透传。

---

## 一、目录结构

```text
.
├── release/
│   ├── MOSmoothLoop.dll              # 预编译 32 位 x86 Syringe 插件（v2.0，静态 /MT CRT）
│   ├── MOSmoothLoop.dll.inj          # 4 个零冲突钩子声明表
│   └── MOSmoothLoop.ini              # 默认配置文件（DebugLog=0）
├── src/
│   ├── MOSmoothLoop.cpp              # 完整 C++ 源码（MSVC /W4 零错误零警告）
│   ├── MOSmoothLoop.dll.inj          # 钩子表源码副本
│   ├── MOSmoothLoop.ini              # 配置模板
│   └── build.bat                     # 自动定位 VS/BuildTools 的 x86 编译脚本
├── config/
│   ├── ddraw.ini.gamemd.snippet.ini  # [gamemd] 推荐配置片段
│   └── ddraw.ini.patch.diff          # 原始 ddraw.ini 的精确 4 行改动 diff
├── tools/
│   ├── apply_ddraw_patch.ps1         # 一键应用 / 回滚脚本（自动备份 ddraw.ini）
│   ├── probe.py                      # 只读进程内存遥测与显示器/抓屏上限校准
│   ├── run_bench.py                  # 基于 Win32 BitBlt 的自动化全档位基准测试脚本（支持 --min-frame）
│   ├── test_grid_ab.py               # 全屏 12×8 分块静态镜头插值热力图 A/B 脚本
│   ├── test_tile_144hz.py            # 热点分块 144 FPS 紧裁剪静态镜头平滑度 A/B 脚本
│   ├── test_unit_glide.py            # 全图移动单位追踪与镜头定位辅助脚本
│   └── results/                      # 全部 21 组脱敏原始基准 JSON 数据
└── docs/
    └── 方案.md                       # 初始只读诊断与交接文档（已脱敏本地用户名）
```

---

## 二、问题根因剖析（逆向与实测证据）

老游戏《尤里的复仇》在现代高刷显示器上“调慢速度就卡顿、正常速度也有掉帧和菜单发热”，本质上是 **5 个叠加的引擎与补丁缺陷**：

### 1. 单机主循环等待分支缺失输入/渲染泵（核心根因）
`gamemd.exe` 的等待函数 `0x55E160` 只有两处调用点：主循环 `0x55DE9A` 与暂停循环 `0x55D854`。
- **多人分支（`SessionType != 0 && != 5`，`0x55E1C2..0x55E2AF`）**：Westwood 当年**其实已经实现了解耦等待循环**——用 1 ms 精度的 `timeGetTime()` 等待，只要剩余时间 `> 10 ms`，就会循环调用 `Call_Back`（`0x48D080`）、`GScreenClass::Input`（`0x4F4320`）、`MainLoop_ProcessInput`（`0x55DEE0`）、`TacticalClass::Update`（`0x6D2540`，即 `[0x887324]->vtable+0x5C`）和 `GScreenClass::Render`（`0x4F4480`）。
- **单机分支（`SessionType == 0 || 5`，`0x55E2B4..0x55E339`）**：却只调用一次 `WaitForVerticalBlank`（`0x4A4830`），然后在 `Sleep(remaining_16ms_ticks)` 里死等，**完全不泵消息、不更新滚屏、不重绘画面**。

> 勘误说明：[docs/方案.md](docs/方案.md) 早期只读阶段曾将 `0x55DEA4` 调用的 `0x637270` 推断为主重绘函数；进一步反汇编证实：
> - `GScreenClass::Input` = `0x4F4320`
> - `GScreenClass::Render` = `0x4F4480`（在主循环 `0x55DBBE` 调用，`LogicClass::Update` `0x55DC9E` 之前；每次均依次调用 `TacticalClass::Render` `0x6D3D10` 的 Pass 0/1/2）
> - `TacticalClass::Instance` = `0x887324`（`vtable+0x5C = 0x6D2540`）
> - `TacticalClass::Scroll` = `0x6D8530`（待滚动偏移在 `+0xD74/+0xD78`，`CoordsToClient` `0x6D2140` 使用的视角基准在 `+0xB0/+0xB4`）

### 2. CnC-DDraw 4.4.5.0 配置覆盖与单核争抢
`ddraw.ini` 按进程名 `[gamemd]` 覆盖全局 `[ddraw]`：
- `singlecpu=true` 在 DirectDraw 初始化时执行 `SetProcessAffinityMask(..., 1)`，晚于 Ares 的 `-AFFINITY:255`，把游戏主线程和 CnC-DDraw 渲染线程**强行挤在 CPU 0（`0x1`）上互抢**，直接导致 `spd=1` 下 `444.5 ms`、`spd=0` 下 `611.1 ms` 的长顿卡。
- `maxfps=60` 与 `144 Hz` 高刷屏异步失配；`minfps=-1` 即使画面完全静止也强制每轮 `Present()`。
- `renderer=auto` 实测选中 Direct3D9；显式测试 `renderer=opengl` 时 GDI `BitBlt` 抓取全黑/全 0。

### 3. 模态对话框无休眠忙等（Esc 菜单单核跑满）
全程序 31 处模态弹窗（含 `Esc` 选项菜单 `0x4E1D70`）循环调用 `0x623120`，在单机模式下仅执行 `PeekMessage + Call_Back` 而不做任何休眠等待，打开菜单即空转吃满 **`99.7%–151.6%` CPU**。

### 4. `16 ms` 整桶量化计时器抖动
`0x6C8C40` 使用 `timeGetTime() >> 4`，以 16 ms 粗糙粒度计算剩余时间，叠加上游 `WaitForVerticalBlank` 异步节拍，导致滚屏间隔出现明显双峰抖动（`spd=6` 基线 `p95=189.8 ms`）。

### 5. 增量滚动缓存陷阱（开发踩坑记录）
初版 PoC 在平滑滚动后调用了 `FlagToRedraw(gscreen, 1)`，结果破坏了 `TacticalClass` 的增量位块移位缓存，触发全屏 `1752×1080` 软件重绘，单帧渲染耗时从 **`3.9–5.3 ms`** 暴涨到 **`26–28 ms`**（把 `spd=1/0` 反拖慢到 `34 FPS`）。移除该强制重绘、严格模仿原生 `0x55DD2A..0x55DD96` 只调用 `TacticalClass::Scroll` 后，渲染耗时立即回落至 **`2.7–5.3 ms`**。

---

## 三、修复架构与核心实现（v2.0）

### 1. `ddraw.ini` `[gamemd]` 段最小改动（仅 4 个键）
见 [config/ddraw.ini.patch.diff](config/ddraw.ini.patch.diff)：

```diff
 [gamemd]
 noactivateapp=true
 tshack=true
-maxfps=60
-minfps=-1
+maxfps=-1
+minfps=0
 maintas=false
 boxing=false
+singlecpu=false
+renderer=direct3d9
```

### 2. `MOSmoothLoop.dll`（4 个零冲突 Syringe 钩子）
与 `Ares.dll.inj`（1450 个钩子）完全无地址冲突，加载后共 `1454 hooks added`：

| 钩子地址 | 导出函数 | 字节长度 | 作用与安全策略 |
|---|---|---|---|
| `0x55DE9A` | `Wait_MainLoop_Hook` | 5 | 拦截主循环 `call 0x55E160`。非单机模式直接返回 `0` 原样透传。单机模式下使用 `QueryPerformanceCounter` 精确维持 `GameSpeed * 16 ms` 逻辑节拍；仅当 `delayTicks >= 2` 时，按固定相位执行输入/滚屏、`Tactical::Update`、**写入插值态 → `GScreen::Render` → 立刻还原模拟态** |
| `0x55D854` | `Wait_PauseLoop_Hook` | 5 | 拦截暂停循环 `call 0x55E160`。使用 QPC + `MsgWaitForMultipleObjects(..., QS_ALLINPUT)` 低占用等待且即时响应输入 |
| `0x55DCA3` | `Skip_MainLoopScroll_Hook` | 5 | 位于 `LogicClass::Update`（`0x55DC9E`）结束后的第一条指令：先采样第 `N` 帧实体快照并记录时间戳 `g_simTickSec`；若平滑滚屏已由 DLL 接管则跳过原生滚屏（跳转 `0x55DD9B`） |
| `0x623120` | `ModalIdle_623120_Hook` | 5 | 单机模态弹窗空闲时执行 `ProcessMessages + Call_Back + MsgWaitForMultipleObjects(0, NULL, FALSE, 16, QS_ALLINPUT)`，消除 100% CPU 忙等且保持 0 ms 输入唤醒 |

### 3. v2.0 渲染态快照插值设计
- **单调时间线，无锯齿回跳**：主循环在 `0x55DBBE` 渲染 `N-1`，在 `0x55DC9E` 推进至 `N` 并采样快照，随后在等待期内按 `alpha ∈ (0, 1)` 从 `prev(N-1)` 向 `curr(N)` 线性/角度插值渲染，下一轮主循环 `0x55DBBE` 自然落地在 `N`（等效 `alpha = 1.0`）。
- **零侵入、零每帧堆分配**：预分配双缓冲快照（上限 `8192` 实体）与 `16384` 槽位开放寻址代际哈希表（`O(1)` 匹配）。按 `(ptr, vtable, uniqueId)` 三元组校验身份；带瞬移保护（地面 `768`、空军/粒子/动画/体素碎片 `1024`、弹道 `2048` leptons）与角度跳变保护（`> 135°` 不插值）。
- **严格隔离模拟逻辑**：`ProcessMessages`、`GScreen::Input`、`ProcessInput`、`ApplySmoothScroll`、`Tactical::Update`、存档、触发器、AI、碰撞与鼠标拾取全程只接触精确模拟坐标；只有 `Game_GScreenRender()` 执行瞬间可见插值态，返回后立即按逆序还原。
- **已验证数组与偏移**（均直接自 `gamemd.exe` 反汇编与实机验证）：

| 实体数组 | 全局地址 | 插值字段 | 备注 |
|---|---|---|---|
| `UnitClass::Array` | `0x008B4108` | `Location(+0x9C)`、`BarrelFacing(+0x370)`、`PrimaryFacing(+0x388)`、`SecondaryFacing(+0x3A0)` | `BarrelFacing` 经 `0x73B7EE` 核实 |
| `InfantryClass::Array` | `0x00A83DE8` | `Location(+0x9C)`、`PrimaryFacing(+0x388)` | |
| `AircraftClass::Array` | `0x00A8E390` | `Location(+0x9C)`、`PrimaryFacing(+0x388)`、`SecondaryFacing(+0x3A0)` | |
| `BuildingClass::Array` | `0x00A8EB40` | `PrimaryFacing(+0x388)` | 防御塔炮塔转动（不插值建筑位置），经 `0x43E089` 核实 |
| `BulletClass::Array` | `0x00A8ED40` | `Location(+0x9C)` | 炮弹/导弹/抛物线弹道（含 `Z` 高度与影子） |
| `ParticleClass::Array` | `0x00A83DC8` | `Location(+0x9C)` | 烟雾/火焰/粒子轨迹 |
| `AnimClass::Array` | `0x00A8E9A8` | `Location(+0x9C)` | 仅独立动画（`OwnerObject(+0xCC) == 0`）；挂载动画在 `0x424B50` 中存相对偏移，随宿主自动平滑 |
| `VoxelAnimClass::Array` | `0x00887388` | `Location(+0x9C)` | 飞散的体素碎片/残骸，经析构函数 `0x7499F0`（vtable `0x7F6318`）核实 |

> 活性过滤条件统一检查 `*(BYTE*)(ptr + 0x74) != 0 && *(BYTE*)(ptr + 0x81) == 0`（避免误滤未置位 `+0x14 bit 2` 的建筑与动画）；`FacingClass::GetCurrent`（`0x4C93D0`）在插值期临时置 `ROT=0` 返回插值角，渲染后完整还原 `0x18` 字节原结构体。
> 同时核查 `Ares.dll.inj` 确认 Ares 在 `UnitClass::DrawVXL` 内挂有 7 个钩子（`73B4A0`、`73B672`、`73B6E3`、`73B90E`、`73BCCD`、`73BD15`、`73BD6A`），因此 2.0 保持在边界钩子上以保证零冲突。

---

## 四、实测基准数据（`i7-7700 / GTX 1070 / 1920×1080 @ 144 Hz`）

### 1. 静止镜头实体动画平滑度 A/B（v2.0 新增验证，`cam_moved=False`）
- **全屏 `12×8` 分块热力图**（[tools/test_grid_ab.py](tools/test_grid_ab.py)，`GameSpeed=6`、`sim=10.4 Hz`）：
  - `OFF`（`InterpolateEntities=0`）：最活跃的 12 个战斗分块仅 `24–25` 次更新（1.0×/模拟帧），全屏变化 `20.0 FPS`。
  - `ON`（`MOSmoothLoop 2.0`）：全部 12 个分块升至 `63–100` 次更新，全屏变化 **`40.7 FPS`**（打满当时全屏 `stride=4` 抓屏上限 `41.1 FPS`）。
- **`144 FPS` 紧裁剪分块对比**（[tools/test_tile_144hz.py](tools/test_tile_144hz.py) → [result_tile_144hz_ab.json](tools/results/result_tile_144hz_ab.json)，`cap=144.0 FPS`）：

| 速度档位 | 战斗分块 | `OFF`（`InterpolateEntities=0`） | `ON`（`MOSmoothLoop 2.0`） | 提升幅度 |
| :--- | :--- | :--- | :--- | :--- |
| **`GameSpeed=6`**（`sim=10.4 Hz`） | `tile_4_2` | `10.4 FPS`（`1.0/tick`，`p50=97.2 ms`） | **`54.0 FPS`**（`5.19/tick`，`p50=14.0 ms`） | **5.2×**（`p50` **-86%**） |
| **`GameSpeed=6`**（`sim=10.4 Hz`） | `tile_4_5` | `10.4 FPS`（`1.0/tick`，`p50=97.2 ms`） | **`47.9 FPS`**（`4.44/tick`，`p50=14.2 ms`） | **4.6×**（`p50` **-85%**） |
| **`GameSpeed=4`**（`sim=15.6 Hz`） | `tile_4_2` | `15.6 FPS`（`1.0/tick`，`p50=69.1 ms`） | **`63.9 FPS`**（`4.10/tick`，`p50=14.0 ms`） | **4.1×**（`p50` **-80%**） |
| **`GameSpeed=4`**（`sim=15.6 Hz`） | `tile_4_5` | `8.0 FPS`（`1.0/tick`，`p50=69.1 ms`） | **`27.9 FPS`**（`3.50/tick`，`p50=14.1 ms`） | **3.5×**（`p50` **-80%**） |

### 2. 全档位滚屏与交互回归（[tools/run_bench.py](tools/run_bench.py)，`cap=144.2 FPS`）
`GameSpeed` 为引擎内部值，界面显示数字为 `6 - GameSpeed`。

| 内部档位（界面） | 基线 `sim` / `scr` / `p50` / `max` | 仅 `ddraw.ini` 优化 | `v4.1 (120 Hz, 无插值)` | **`v2.0 (120 Hz, 含实体插值)`** |
|---|---|---|---|---|
| **6**（0 最慢） | `10.3` / `9.3 FPS` / `97.2 ms` / `194.6 ms` | `10.3` / `9.3 FPS` / `97.2 ms` / `194.6 ms` | `10.5` / `103.5 FPS` (`p50=7.1 ms`, `p95=20.8 ms`) | **`10.2` / `103.9 FPS` (`p50=7.2 ms`, `p95=20.9 ms`, `max=35.5 ms`)** |
| **4**（2 慢） | `15.6` / `14.3 FPS` / `62.6 ms` / `132.0 ms` | `15.6` / `14.3 FPS` / `62.6 ms` / `132.0 ms` | `15.7` / `95.1 FPS` (`p50=7.2 ms`, `p95=21.1 ms`) | **`15.5` / `94.7 FPS` (`p50=7.3 ms`, `p95=21.3 ms`)** |
| **2**（4 快，默认） | `31.3` / `30.6 FPS` / `34.4 ms` / `90.5 ms` | `31.3` / `30.6 FPS` / `34.4 ms` / `90.5 ms` | `31.5` / `62.9 FPS` (`p50=7.7 ms`, `p95=22.1 ms`) | **`31.2` / `62.5 FPS` (`p50=13.1 ms`, `p95=21.5 ms`)** |
| **1**（5 很快） | `62.2` / `48.0 FPS` / `20.5 ms` / `444.5 ms` | `62.2` / `57.9 FPS` / `13.9 ms` / `319.5 ms` | `62.4` / `50.4 FPS` (`p50=14.1 ms`, `max=41.2 ms`) | **`62.5` / `50.0 FPS` (`p50=14.1 ms`, `max=34.4 ms`)** |
| **0**（6 最快） | `112.3` / `40.9 FPS` / `20.7 ms` / `611.1 ms` | `121.1` / `93.2 FPS` / `7.0 ms` / `500.4 ms` | `123.0` / `92.5 FPS` (`p50=7.0 ms`, `p95=14.2 ms`) | **`121.6` / `91.1 FPS` (`p50=7.0 ms`, `p95=14.1 ms`, `max=21.0 ms`)** |
| **Esc 菜单 CPU** | `99.7%`（单核限制） | `151.6%`（多核放开） | `41.1%` | **`46.9%`**（另有 `v5` 单轮测得 `5.2%`） |

### DLL 内部遥测（`mo_smooth.log`，`v2.0`）
- `spd=6`：`sim=10.4/s + extraRender=109.6/s`（`rAvg=2.69–4.27 ms`）；
- `spd=4`：`sim=15.6/s + extraRender=104.4–106.4/s`（`rAvg=2.69–3.98 ms`）；
- `spd=2`：`sim=31.2/s + extraRender=85.3–96.0/s`；
- `spd=1` / `spd=0`：`extraRender=0.0/s`（零多余帧间渲染与插值开销）；
- 稳定性：全部回归均无 `debug\except.txt`，`syringe.log` 仅记录进程退出时的 MSVC 线程命名通知（`0x406D1388`）。

> **数据说明**：表内 `v2.0` 回归来自 [result_v20_final_120hz_postintro.json](tools/results/result_v20_final_120hz_postintro.json)（使用 `--min-frame 700` 跳过 `SROAD.sav` 开场镜头锁定）；`spd=1/0` 基线来自 `result_baseline_clean.json`，`spd=6/4/2` 基线来自过场后实测。全部 21 组原始 JSON 均存于 [tools/results/](tools/results/)。

---

## 五、使用方法

### 适用范围
- 《心灵终结 Mental Omega》3.3.6 或使用 **`gamemd.exe`（YR 1.001 UC，时间戳 `0x3BDF544E`，CRC `0x1B499086`）+ Syringe + CnC-DDraw 4.4.5.0** 的环境。
- 不适用于其他 CRC 的 `gamemd.exe`（`SyringeHandshake` 会主动拒绝加载，不会强行注入）。

### 方式 1：一键脚本安装（推荐，自动备份 `ddraw.ini`）
```powershell
# 在本仓库根目录执行（默认 TargetRenderFPS=120；60 Hz 显示器或低功耗需求请传 -TargetRenderFPS 60）
.\tools\apply_ddraw_patch.ps1 -GameDir "D:\Games\Mental Omega" -TargetRenderFPS 120
```

### 方式 2：手动安装
1. 将 `release/` 下的三个文件复制到游戏根目录（与 `gamemd.exe`、`Syringe.exe` 同级）：
   - `MOSmoothLoop.dll`
   - `MOSmoothLoop.dll.inj`
   - `MOSmoothLoop.ini`
2. 参考 [config/ddraw.ini.gamemd.snippet.ini](config/ddraw.ini.gamemd.snippet.ini) 修改游戏根目录 `ddraw.ini` 的 `[gamemd]` 段（注意不是 `[ddraw]` 段！）。
3. 正常通过客户端或 `Syringe.exe "gamemd.exe" ...` 启动游戏；可在 `syringe.log` 中看到：
   `MOSmoothLoop 2.0: Single-player decouple + snapshot entity/turret/bullet interpolation ready.`

> **提示**：Mental Omega 客户端在“保存显示选项”时会重写 `ddraw.dll` 和部分 `ddraw.ini` 窗口键，修改显示选项后请复查 `[gamemd]` 中的 `singlecpu=false`、`renderer=direct3d9`、`maxfps=-1`、`minfps=0` 是否仍在。

---

## 六、参数调优（`MOSmoothLoop.ini`）

```ini
[MOSmoothLoop]
Enabled=1              ; 1=启用，0=完全透传回原版逻辑
TargetRenderFPS=120    ; 帧间输入/滚屏/插值重绘目标帧率（30..240；60Hz 屏或低占用建议设为 60）
SmoothScroll=1         ; 1=启用按真实 dt 的平滑滚屏，0=关闭
ScrollSpeedScale=1.0   ; 滚屏速度倍率（1.0 等效原版 GameSpeed=2 / 31.25 Hz 手感）
InterpolateEntities=1  ; 1=启用单位/步兵/飞机/炮塔/弹道/粒子/独立动画/体素碎片渲染态插值
InterpolateFacing=1    ; 1=启用炮管/车身/炮塔朝向插值
FixModalIdleCPU=1      ; 1=消除 Esc/存档/读档弹窗 100% CPU 忙等
ExactFramePacing=1     ; 1=使用 QPC 高精度固定步长节拍
DebugLog=0             ; 1=向游戏目录输出 mo_smooth.log 遥测日志
```

---

## 七、回滚方式

```powershell
# 若通过脚本安装，一条命令完整还原
.\tools\apply_ddraw_patch.ps1 -GameDir "D:\Games\Mental Omega" -Revert
```

手动回滚只需删除游戏根目录的 `MOSmoothLoop.dll`、`MOSmoothLoop.dll.inj`、`MOSmoothLoop.ini`（或在 `.ini` 中设 `Enabled=0`），并还原 `ddraw.ini` 的 `[gamemd]` 段。

---

## 八、从源码编译

环境要求：Windows + Visual Studio 2022 / Build Tools（勾选 **MSVC x86 生成工具** 与 Windows 10/11 SDK）。无需任何第三方依赖库，使用静态 `/MT` CRT。

```cmd
src\build.bat
```

编译产物会直接输出到 `release\MOSmoothLoop.dll`。

---

## 九、已知限制与后续方向

1. **2D `.SHP` 离散手绘精灵帧动画不合成中间像素**：火焰、旋转雷达、步兵迈腿等 `.SHP` 帧序列（`Stage`）运行在 16 位 `RGB565` 色键软件表面（无 Alpha 通道，仅 25%/50%/75% 固定查表半透明），强行做帧间混合只会产生像素残影，因此不插值帧号。
2. **体素（`.VXL`）旋转仍受 32 方向缓存量化**：`UnitClass::DrawVXL`（`0x73B76A`/`0x73B7FA`/`0x73BA7E`/`0x73BAAB`）与 `BuildingClass::Draw`（`0x43E097`）均按 `((raw >> 10) + 1) >> 1 & 0x1F` 将朝向离散为 32 格（11.25°/格）。v2.0 的朝向插值已把跳变均匀分散到子帧时刻，消除 10 Hz 批量顿挫；但若要做到连续 360° 无级旋转，需在 Ares 密集钩子区（7 个钩子）内绕过量化与缓存，本轮刻意未冒险改动。
3. **瞬时激光/闪电/波纹特效暂未插值淡出进度**：已定位 `LaserDrawClass::Array (0x00ABC878)`、`EBolt::Array (0x008A0E88)`、`RadBeam::Array (0x00B04A60)`、`WaveClass::Array (0x00ABCB78)`，可在后续版本按需扩展。
4. **`spd=6` 静止镜头光标采样波动**：`SROAD.sav` 初始 `spd=6`（10.5 Hz 逻辑帧）下测得光标/框选像素变化率随地图位置在 `4.3–20.0 FPS` 间波动（与 v1.0 现象一致，非 v2.0 回归；同档滚屏已稳定 `103.9 FPS`，`spd=4/2/1/0` 光标与框选稳定 `61–68 FPS`）。
5. **管理员权限与联机隔离**：部分玩家的 `Syringe.exe`/`gamemd.exe` 勾选了 `RUNASADMIN`，请通过正常快捷方式启动游戏；联机时（`SessionType != 0 && != 5`）所有钩子立即返回 `0` 原样透传。
6. **致谢与参考**：`CnCNet/cnc-ddraw`（`v4.4.5.0`）、`Syringe` 注入框架、`Ares 3.0` 与 `Mental Omega` 社区生态。
