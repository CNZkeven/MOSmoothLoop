# MOSmoothLoop — 心灵终结 3.3.6（YR 1.001 UC）单机帧循环解耦与性能修复

针对《命令与征服：红色警戒 2 —— 尤里的复仇》引擎（`gamemd.exe`，CRC `0x1B499086`）及 **Mental Omega 3.3.6**（CnC-DDraw `4.4.5.0` + Syringe `0.7.3.0 mo` + Ares `3.0`）的深度诊断与修复方案。

通过**零侵入原始可执行文件**的方式（仅 4 个零冲突 Syringe 钩子 + 4 行 `ddraw.ini [gamemd]` 调优），在不改变任何游戏逻辑模拟速度、不触碰联机模式的前提下：

- 慢速档位 **GameSpeed=6（界面 0 最慢）** 滚屏画面变化率从 **`9.3 FPS` → `103.5 FPS`（11.1×）**，P95 间隔从 **`189.8 ms` → `20.8 ms`**；
- 慢速档位 **GameSpeed=4（界面 2 慢）** 滚屏画面变化率从 **`14.3 FPS` → `95.1 FPS`（6.7×）**；
- 默认档位 **GameSpeed=2（界面 4 快）** 滚屏画面变化率从 **`30.6 FPS` → `62.9 FPS`（2.1×）**；
- 正常/不封顶档位消除单核争抢与卡顿尖峰：**`spd=1`** 从 `48.0 FPS`（最大卡顿 `444.5 ms`）升至 **`63.2 FPS`**（`v3 60 Hz`，最大卡顿 `35.1 ms`）；**`spd=0`** 从 `40.9 FPS`（最大卡顿 `611.1 ms`）升至 **`92.5–109.5 FPS`**（`p50=7.0 ms`，最大卡顿 **`20.6 ms`**）；
- 修复打开 **Esc 选项菜单 / 存档 / 读档弹窗** 时的单核空转忙等 bug，CPU 占用从 **`151.6%` → `38.4–41.1%`**（对比 `singlecpu=true` 基线的 `99.7%` 同样大幅下降）。

> **安全声明**：本仓库不包含任何受版权保护的游戏文件（`gamemd.exe`、`Ares.dll`、`ddraw.dll`、存档等），也不包含任何个人隐私配置（`RA2MO.ini`、`spawn.ini`、`client.log` 等）。所有改动**仅作用于单机模式（战役 `SessionType=0` / 遭遇战 `SessionType=5`）**，联机模式 100% 原样透传。

---

## 一、目录结构

```text
.
├── release/
│   ├── MOSmoothLoop.dll              # 预编译 32 位 x86 Syringe 插件（静态 /MT CRT）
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
│   ├── run_bench.py                  # 基于 Win32 BitBlt 的自动化全档位基准测试脚本
│   └── results/                      # 全部 16 组脱敏原始基准 JSON 数据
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

> 勘误说明：[docs/方案.md](docs/方案.md) 早期只读阶段曾将 `0x55DEA4` 调用的 `0x637270` 推断为主重绘函数；进一步反汇编证实真正的主输入/重绘/地图单例入口为：
> - `GScreenClass::Input` = `0x4F4320`
> - `GScreenClass::Render` = `0x4F4480`
> - `TacticalClass::Instance` = `0x887324`（`vtable+0x5C = 0x6D2540`）
> - `TacticalClass::Scroll` = `0x6D8530`（待滚动偏移在 `+0xD74/+0xD78`，当前视角在 `+0xD64/+0xD68`）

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
初版 PoC 在平滑滚动后调用了 `FlagToRedraw(gscreen, 1)`，结果破坏了 `TacticalClass` 的增量位块移位缓存，触发全屏 `1752×1080` 软件重绘，单帧渲染耗时从 **`3.9–5.3 ms`** 暴涨到 **`26–28 ms`**（把 `spd=1/0` 反拖慢到 `34 FPS`）。移除该强制重绘、严格模仿原生 `0x55DD2A..0x55DD96` 只调用 `TacticalClass::Scroll` 后，渲染耗时立即回落至 **`3.8–5.3 ms`**。

---

## 三、修复架构与核心实现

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
| `0x55DE9A` | `Wait_MainLoop_Hook` | 5 | 拦截主循环 `call 0x55E160`。非单机模式直接返回 `0` 原样执行。单机模式下使用 `QueryPerformanceCounter` 累加器精确维持 `GameSpeed * 16 ms` 逻辑节拍；仅当 `delayTicks >= 2`（即模拟帧率低于 62.5 Hz）时，按跨主循环固定相位调度 `ProcessMessages → Call_Back → Input → ProcessInput → ApplySmoothScroll → TacticalClass::Update → GScreenClass::Render` |
| `0x55D854` | `Wait_PauseLoop_Hook` | 5 | 拦截暂停循环 `call 0x55E160`。使用 QPC + `MsgWaitForMultipleObjects(..., QS_ALLINPUT)` 低占用等待且即时响应输入 |
| `0x55DCA3` | `Skip_MainLoopScroll_Hook` | 5 | 当本轮平滑滚动已由 `MOSmoothLoop` 浮点累积器接管时跳过原主循环滚屏（跳转 `0x55DD9B`），防止双倍滚动 |
| `0x623120` | `ModalIdle_623120_Hook` | 5 | 单机模态弹窗空闲时执行 `ProcessMessages + Call_Back + MsgWaitForMultipleObjects(0, NULL, FALSE, 16, QS_ALLINPUT)`，消除 100% CPU 忙等且保持 0 ms 输入唤醒 |

---

## 四、实测基准数据（`i7-7700 / GTX 1070 / 1920×1080 @ 144 Hz`）

使用自研 Win32 `BitBlt` 抓取脚本 [tools/run_bench.py](tools/run_bench.py)（实测抓屏上限 `144.2 FPS`，比 `PIL.ImageGrab` 的 `36 FPS` 快 4 倍）并配合只读内存遥测（`CurrentFrame`、`TacticalPos`、`ProcessorAffinity`）。`GameSpeed` 为引擎内部值，界面显示数字为 `6 - GameSpeed`。

| 内部档位（界面） | 基线 `sim` / `scr` / `p50` / `max` | 仅 `ddraw.ini` 优化 | `MOSmoothLoop v3 (60 Hz)` | **最终 `v4.1 (120 Hz)`** |
|---|---|---|---|---|
| **6**（0 最慢） | `10.3` / `9.3 FPS` / `97.2 ms` / `194.6 ms` | `10.3` / `9.3 FPS` / `97.2 ms` / `194.6 ms` | `10.3` / `51.2 FPS` (`max=41.1 ms`) | **`10.5` / `103.5 FPS` (`p50=7.1 ms`, `p95=20.8 ms`, `max=28.2 ms`)** |
| **4**（2 慢） | `15.6` / `14.3 FPS` / `62.6 ms` / `132.0 ms` | `15.6` / `14.3 FPS` / `62.6 ms` / `132.0 ms` | `15.6` / `45.9 FPS` (`max=55.7 ms`) | **`15.7` / `95.1 FPS` (`p50=7.2 ms`, `p95=21.1 ms`)** |
| **2**（4 快，默认） | `31.3` / `30.6 FPS` / `34.4 ms` / `90.5 ms` | `31.3` / `30.6 FPS` / `34.4 ms` / `90.5 ms` | `31.3` / `31.7 FPS` (`p50=34.3 ms`) | **`31.5` / `62.9 FPS` (`p50=7.7 ms`, `p95=22.1 ms`)** |
| **1**（5 很快） | `62.2` / `48.0 FPS` / `20.5 ms` / `444.5 ms` | `62.2` / `57.9 FPS` / `13.9 ms` / `319.5 ms` | **`62.6` / `63.2 FPS` (`max=35.1 ms`)** | `62.4` / `50.4 FPS`（`p50=14.1 ms`, `max=41.2 ms`） |
| **0**（6 最快） | `112.3` / `40.9 FPS` / `20.7 ms` / `611.1 ms` | `121.1` / `93.2 FPS` / `7.0 ms` / `500.4 ms` | `119.5` / `107.9 FPS` (`p50=7.0 ms`) | **`123.0` / `92.5 FPS` (`p50=7.0 ms`, `p95=14.2 ms`, `max=20.6 ms`)** |
| **Esc 菜单 CPU** | `99.7%`（单核限制） | `151.6%`（多核放开） | **`38.4%`** | **`41.1%`** |

### DLL 内部遥测验证（`mo_smooth.log`）
- `spd=6`：`sim=10.4/s + extraRender=109.5/s = 119.9/s`（`scrollSteps=119.4/s`，单次渲染平均 `5.27–5.38 ms`）
- `spd=4`：`sim=15.6/s + extraRender=104.0/s = 119.6/s`（`scrollSteps=116.6/s`，单次渲染平均 `5.13 ms`）
- `spd=2`：`sim=31.2/s + extraRender=88.7/s = 119.9/s`（`scrollSteps=118.5/s`，单次渲染平均 `5.33 ms`）
- `spd=1`：`sim=62.4/s + extraRender=0.0/s`（零多余帧间渲染）
- `spd=0`：`sim=123.0/s + extraRender=0.0/s`

> **数据说明**：表内 `spd=1/0` 基线来自 `result_baseline_clean.json`，`spd=6/4/2` 对比基线来自跳过 `SROAD.sav` 开场镜头锁定后的实测数据（全部原始 JSON 均存于 [tools/results/](tools/results/)）。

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
   `MOSmoothLoop 1.0: Single-player render/input/scroll decoupling ready.`

> **提示**：Mental Omega 客户端在“保存显示选项”时会重写 `ddraw.dll` 和部分 `ddraw.ini` 窗口键，修改显示选项后请复查 `[gamemd]` 中的 `singlecpu=false`、`renderer=direct3d9`、`maxfps=-1`、`minfps=0` 是否仍在。

---

## 六、参数调优（`MOSmoothLoop.ini`）

```ini
[MOSmoothLoop]
Enabled=1              ; 1=启用，0=完全透传回原版逻辑
TargetRenderFPS=120    ; 帧间输入/滚屏/重绘目标帧率（30..240；60Hz 屏或低占用建议设为 60）
SmoothScroll=1         ; 1=启用按真实 dt 的平滑滚屏，0=关闭
ScrollSpeedScale=1.0   ; 滚屏速度倍率（1.0 等效原版 GameSpeed=2 / 31.25 Hz 手感）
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

## 九、已知限制与说明

1. **单位精灵动画不插帧**：本修复解耦的是**输入、滚屏、界面/框选交互、菜单响应与帧节拍**；单位/弹道/炮塔本身的 2D 精灵动画仍按模拟帧率推进（刻意避免跨 Ares 1450+ 钩子做高风险实体位置插值，以保存档、触发器与视觉一致性）。
2. **`spd=6` 静止镜头光标采样波动**：自动化测试中 `spd=6`（10.5 FPS 逻辑帧）在静止镜头下抓屏测得的光标/框选像素变化率随地图位置在 `4.7–20.0 FPS` 间波动（同档滚屏已稳定 `103.5 FPS`；`spd=4/2/1/0` 光标与框选稳定 `61–69 FPS`），欢迎提交实机体验反馈或 PR。
3. **管理员权限提示**：部分玩家的 `Syringe.exe` / `gamemd.exe` 在 Windows 兼容性设置中勾选了 `RUNASADMIN`，需从桌面快捷方式正常启动游戏，或用管理员终端运行测试脚本。
4. **联机隔离**：源码严格判定 `SessionType == 0 || 5`（战役/遭遇战），联机时所有钩子均立即返回 `0` 原样透传。如需在联机平台游玩，仍建议仅在单机环境下启用或在 `MOSmoothLoop.ini` 中关闭。
5. **致谢与参考**：`CnCNet/cnc-ddraw`（`v4.4.5.0`）、`Syringe` 注入框架、`Ares 3.0` 与 `Mental Omega` 社区生态。
