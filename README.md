# Frayxel-Layer

**Linux Vulkan 隐式层（implicit layer），使用 [Frayxel](https://github.com/shiquc/Frayxel-Frame-Generation) 实时光流进行插帧。**

Frayxel-Layer 拦截应用的 `vkCreateSwapchainKHR` / `vkQueuePresentKHR` 等 WSI 调用，在连续应用帧之间生成中间帧；生成与呈现由独立的异步 Vulkan 队列和 worker / presenter 线程完成，不阻塞应用的图形队列。它面向 Linux 桌面游戏（Wine/Proton + DXVK / vkd3d-proton、原生 Vulkan 应用），对应用透明、无需修改游戏。

> 图层本身是独立开源项目，与 Frayxel 运行时库分开许可（均为 MIT）。上游 Frayxel 负责光流与融合 shader/管线，本层负责交换链钩子、目标 FPS 调度、异步呈现节奏与 MangoHud 集成。

## 功能特性

- **任意倍率 2×～6×**：配合 Frayxel v0.7.3+ 五输出槽（V2 ABI）一次处理多个输出帧。
- **目标 FPS 相位调度**：`FRAYXEL_FPS` 使用 `fxRecordPhasesVulkan`（Frayxel v0.7.5+ `FXRT_CAP_PHASES`）在非整数倍率下生成任意时刻中间帧；也支持跨对内容时间网格、目标 FPS 成本预算与迟到反馈；无该能力时自动回退旧的整数倍率控制器。调度器带卡顿处理（间隔钳制到 `max(2.5×EMA, 50ms)`，≥250ms 暂停重置）和 98%/94% 源帧率直通滞回（接近目标时只更新历史、不插入偶发单帧，退出时不重新预热）。
- **故障恢复与最低帧率保护**：异步与同步路径在 Frayxel record 失败时都会立即清空历史并在下一帧预热；短时间内累计 2 次失败进入 30 帧冷却（异步冷却跳过 SDK、仅转发原帧；同步冷却直接透传原帧），`FXRT_DEVICE_LOST` 或 `submitted` 失败则在该 swapchain 生命周期内停用生成并保持原帧（不再调用损坏的 SDK stream）；`FRAYXEL_MIN_FPS=N` 在源帧率低于 N 时暂停生成，源间隔回落到 `0.9×floor` 以下（源帧率约 ≥ `N/0.9≈1.11×N`）才恢复；同步路径 acquire 使用有界分片等待与降级，`retire` 返回 `FXRT_OK` 前不会复用 slot。
- **异步队列与线程**：额外 compute 队列、三槽流、worker 录制与 presenter 呈现；支持 `FRAYXEL_ASYNC=0` 同步兼容路径。
- **动态 FIFO / FIFO_LATEST_READY / 自动 MAILBOX**：目标 FPS 且整除 `FRAYXEL_DISPLAY_HZ` 时按 deadline 网格呈现，并在 FIFO 与 FIFO_LATEST_READY 间动态切换；默认 `FRAYXEL_PRESENT_MODE=auto` 在层可正常启用、应用选择 FIFO/FIFO_RELAXED 且 surface 支持 MAILBOX 时自动改用 MAILBOX，避免补帧翻倍 present 在 FIFO 下挤掉真实帧（应用使用显式 present-mode 列表或层不可用时保持不动）；也可用 `keep`/`mailbox`/`latest` 固定策略（`mailbox`/`latest` 仅在可改写时生效）。非 FIFO / 固定倍率也有对应的 pacing 兜底。
- **present 链安全透传与回退**：识别并转发 `VkPresentIdKHR` / `VkPresentId2KHR` / present fence / present mode / present timing / LSFGVK 查询等结构；遇到未知 `sType`（包括 `PRESENT_REGIONS_KHR` 及带嵌套扩展的 `PresentTimingsInfo`）会停止异步路径并以同步内联 present 保留应用原始链，避免丢失扩展数据或使用调用期悬空指针；同步与异步路径共用公平 WSI 锁。
- **交换链图像与 Gamescope 兼容**：默认额外申请 `(multiplier-1)+2` 张交换链图像（可用 `FRAYXEL_EXTRA_IMAGES` 0..8 调整，总图像数上限 8）；`FRAYXEL_GAMESCOPE=1` 时额外图像默认 5 张，若层加载在 gamescope 进程本身则被动透传，让内部游戏进程使用。
- **BGRA8 直接输出**：交换链为 BGRA8 且 `FRAYXEL_DIRECT_OUTPUT=1/auto`（默认关闭）时，如 Frayxel 库声明 `FXRT_CAP_BGRA_OUTPUT`（上游 v0.9.x 已包含），层请求 `FXRT_BGRA_OUTPUT` 写入图像，省去每张生成帧的 RGBA8→BGRA8 blit；默认或旧版库没有该能力位时走 RGBA8/内部输出 + blit。
- **保守默认的直出/直入**：`FRAYXEL_DIRECT_INGEST=1` 默认把交换链图像直接作为 Frayxel 输入（省掉 current 拷贝）；`FRAYXEL_DIRECT_OUTPUT=0` 默认关闭直写交换链，生成帧先写内部图像再 blit，避免驱动因交换链带 STORAGE usage 而降低游戏自身渲染性能；需要最低延迟时可显式设 `FRAYXEL_DIRECT_OUTPUT=1`（`auto` 当前与 `1` 等价，按格式/usage 判断是否可用）。
- **显存按需分配**：直连输入时不分配 `current[3]`，直出时不分配内部输出图像，内部输出只按 `multiplier-1` 分配。
- **HDR**：支持 `scRGB` 与 `HDR10 (PQ)` 交换链（需 Frayxel 对应能力位），`FRAYXEL_HDR=auto` 除格式外还要求 HDR 色域（`EXTENDED_SRGB_LINEAR_EXT` / `HDR10_ST2084_EXT`），否则按 SDR 处理。
- **低延迟调度**：图像预算等待上限（`FRAYXEL_WAIT_BUDGET_MS`，异步路径）、零生成快路径（`FRAYXEL_FAST_PATH`，仅目标 FPS 模式且源帧率明显快于目标时生效）、slot/队列压力提前呈现、图像预算不足时按预算降级/强制 gen=0 继续（不再无限阻塞应用线程，参考 afmf-linux）、卡顿帧生成数上限按 EMA 基准（`min(schedNs, EMA)`）、deadline 网格落后超过 2T 时软对齐、GPU 成本预算（`FRAYXEL_COST_BUDGET`）；统计文件提供 `gpu_delay_ms`（异步 presenter 观察到的提交到 fence signaled 延迟 EMA，包含轮询调度误差）和 `gpu_gov_stage`，并可用实验性 `FRAYXEL_GPU_GOVERNOR=1`（仅异步路径）按延迟闭环降载。
- **真正的运行时开关**：即使通过 `VK_INSTANCE_LAYERS` 强制加载，`FRAYXEL_LAYER_ENABLE=0` / `FRAYXEL_DISABLE=1` 也会完全透传；默认 `FRAYXEL_LAYER_ENABLE=1` 时加载即启用。
- **MangoHud / lsfg-vk 协作协议**：实现 lsfg-vk 的 `LSFGVKCreateQuery` / `LSFGVKPresentQuery` / `LSFGVKPresentInfo` 结构交互，兼容 MangoHud classic，并提供统计脚本显示原始应用 FPS 与总呈现 FPS。
- **可移植默认路径**：层自动在自身所在目录寻找 `libfx_vk_shim.so`，并按同目录/上级目录顺序寻找 `libfrayxel_vk.so`，也可用 `FRAYXEL_LIB` / `FRAYXEL_SHIM` 显式覆盖。

## 目录结构

```
Frayxel-Layer/
├── src/
│   ├── frayxel_layer.cpp          # Vulkan 隐式层主体（WSI 钩子、调度、presenter）
│   └── fx_vk_shim.cpp             # 下一层分发表 shim（供 Frayxel 库的全局 vk* 符号使用）
├── compat/linux_compat.h          # g++ 编译 Frayxel Windows 风格头文件所需兼容定义
├── manifest/VkLayer_FRAYXEL_frame_generation.json.in  # Vulkan 隐式层 manifest 模板
├── scripts/frayxel_mh_*.sh        # MangoHud exec= 统计脚本
├── scripts/mangohud.conf.example  # MangoHud classic 配置片段
├── Makefile
├── LICENSE
└── THIRD_PARTY_NOTICES.md
```

## 依赖与构建

构建需要：

- Linux，C++17 的 `g++`（或 `clang++`），`make`
- Vulkan 开发头文件：`vulkan/vulkan.h`、`vulkan/vk_layer.h`（Arch: `vulkan-headers`；需支持 Vulkan 1.3 的 `present_id2`/`present_wait2`/`swapchain_maintenance1` 与 `FIFO_LATEST_READY` 定义，如 Ubuntu 24.04 的 `libvulkan-dev`/新版 `vulkan-headers`）
- Frayxel 源码的头文件（`native/frayxel_rt_vk.h` 等，MIT）

运行时需要：

- 包含 Vulkan 1.1+ 的显卡驱动
- Frayxel 共享库 `libfrayxel_vk.so`（由 Frayxel 仓库构建）

默认 Frayxel 源码目录为 `../Frayxel-Frame-Generation`。首次从源码构建时，先获取上游 Frayxel 头文件（编译层只需要头文件，运行需要其 `libfrayxel_vk.so`）：

```bash
git clone https://github.com/shiquc/Frayxel-Frame-Generation.git ../Frayxel-Frame-Generation
# 按 Frayxel 仓库的文档/CMake 完成 libfrayxel_vk.so 的构建
make
```

如果目录不同：

```bash
make FRAYXEL_DIR=/path/to/Frayxel-Frame-Generation
```

构建产物在 `build/`：`libfrayxel_layer.so` 与 `libfx_vk_shim.so`。

> **Frayxel 版本说明**
> - 当前针对上游 Frayxel **v0.9.2 / `668cb01`** 编译并验证（分档光流 / 栏杆校正 / HDR 边缘保护默认启用，标准、平衡、性能三档、SDR/HDR 与自定义相位均已通过 `fx_realtime` 回归）；CI 固定克隆该提交。上游 Vulkan 实时接口包含 `FXRT_CAP_PHASES`、`FXRT_CAP_BGRA_OUTPUT`、`FXRT_CAP_CACHED_FLOW` 等能力，本层在运行时按能力位启用；最低支持头文件版本以该提交为准。
> - 本层的 `libfx_vk_shim.so` 已转发 `vkGetPhysicalDeviceFormatProperties2` 与 `vkEnumerateDeviceExtensionProperties`，兼容上游 v0.8.4+ 通过 layer 查询能力的调用；更早的头文件/ABI V2 库未做完整兼容保证（部分新符号无编译/运行兜底，可能无法编译或缺少特性）。
> - 本层不使用 cached-flow split（评估数据见下方设计记录）。

如需自行构建 Frayxel 运行时库，请参考 Frayxel 仓库的文档/CMake 配置；本层只要求产物是一个可在 Linux dlopen 的 `libfrayxel_vk.so`，导出 `fxGetRealtimeApiVulkan`（以及可选的 `fxRecordPhasesVulkan`）。

## 构建与测试

```bash
# 普通构建
make -j4
# 地址/未定义行为 sanitizer 构建（需在运行 vkcube 等宿主时预加载运行时库）
make clean && make SANITIZE=1 -j4
```

仓库包含 `.github/workflows/build.yml`：在 Ubuntu 上拉取固定提交的上游 Frayxel 头文件，执行普通构建、`SANITIZE=1` 构建并检查 sanitizer 符号与 manifest JSON/脚本语法；CI 不运行实际 Vulkan 宿主，运行时回归仍需本地验证。本地已用 `SANITIZE=1` 层配合 `LD_PRELOAD=libasan.so:libubsan.so` 跑过 vkcube 默认生成、`FRAYXEL_BUDGET_MB=1` 失败冷却、`FRAYXEL_GPU_GOVERNOR=1` 过载降档，未报告 ASan/UBSan 错误。

## 安装

默认安装前缀 `~/.local`（`LIBDIR=~/.local/lib/frayxel`）：

```bash
# 只安装层与 shim；libfrayxel_vk.so 可用 FRAYXEL_LIB 指定或自行复制到 LIBDIR
make install

# 或者安装时一并复制 Frayxel 运行时库到 LIBDIR（推荐，默认路径自动可解析）
make install FRAYXEL_LIB_SO=/path/to/libfrayxel_vk.so

# 自定义前缀
make install PREFIX=$HOME/.local
```

安装会生成：

- `~/.local/lib/frayxel/libfrayxel_layer.so`
- `~/.local/lib/frayxel/libfx_vk_shim.so`
- `~/.local/lib/frayxel/libfrayxel_vk.so`（如果提供了 `FRAYXEL_LIB_SO`）
- `~/.local/share/vulkan/implicit_layer.d/VkLayer_FRAYXEL_frame_generation.json`
- `~/.local/bin/frayxel_mh_*.sh`

如果自定义 `PREFIX`，Vulkan loader 默认搜索 `$XDG_DATA_HOME/vulkan/implicit_layer.d`（即 `~/.local/share/vulkan/implicit_layer.d`）和系统目录；把 manifest 放到对应目录，或通过 `VK_ADD_LAYER_PATH` / `VK_IMPLICIT_LAYER_PATH` 指定位置。

卸载：

```bash
make uninstall
```

## 快速使用

安装后，层为隐式层，通过环境变量启用：

```bash
# 基础启用（固定 2×）
FRAYXEL_LAYER_ENABLE=1 vkcube

# 目标 FPS 模式：144Hz 显示器上 4× 上限，目标 144 FPS（按目标周期 deadline 呈现）
FRAYXEL_LAYER_ENABLE=1 FRAYXEL_FPS=144 FRAYXEL_DISPLAY_HZ=144 FRAYXEL_MULTIPLIER=4 vkcube

# 性能档 + 任意时刻相位（应用帧率低于目标时按相位的调度补到目标）
FRAYXEL_LAYER_ENABLE=1 FRAYXEL_FPS=120 FRAYXEL_MULTIPLIER=4 FRAYXEL_PERFORMANCE=1 vkcube
```

在游戏启动命令中（Wine/Proton 示例）：

```bash
FRAYXEL_LAYER_ENABLE=1 \
FRAYXEL_FPS=120 FRAYXEL_MULTIPLIER=4 FRAYXEL_PERFORMANCE=1 \
VK_INSTANCE_LAYERS=VK_LAYER_FRAYXEL_frame_generation \
DISABLE_LSFGVK=1 \
gamemoderun prime-run mangohud "$@" -dx12
```

说明：

- `VK_INSTANCE_LAYERS=VK_LAYER_FRAYXEL_frame_generation` 可与 MangoHud classic 配合并保持 `应用 → MangoHud → Frayxel → 驱动` 的层序；不使用 MangoHud 时也可省略，由隐式层和 `FRAYXEL_LAYER_ENABLE=1` 启用（层序变为 `应用 → Frayxel → 驱动`）。
- `FRAYXEL_FPS` 模式只是“低于目标时补帧/调整输出到目标”，不会把高于目标的应用帧率限到目标值；它优先使用 `FXRT_CAP_PHASES` 的任意时刻插帧。
- 目标 FPS 建议选显示器刷新率的整数分频（如 144Hz 用 144/72/48），否则即使生成节奏精确也会因 vblank 不均产生 judder；`FRAYXEL_DISPLAY_HZ=auto` 目前为实验性估计，建议显式指定显示器刷新率。
- 要固定倍率（非目标 FPS 模式），不要设置 `FRAYXEL_FPS`，仅设置 `FRAYXEL_MULTIPLIER=2..6`。

## 环境变量

| 变量 | 默认 | 说明 |
|---|---|---|
| `FRAYXEL_LAYER_ENABLE` | `1`（隐式加载需显式设置） | `1` 启用，`0` 运行时禁用（即使被 `VK_INSTANCE_LAYERS` 强制加载也完全透传）；隐式层 manifest 的 `enable_environment` 要求 `FRAYXEL_LAYER_ENABLE=1` 才会被 loader 加载（若用 `VK_INSTANCE_LAYERS` 强制加载且未设该变量，代码内默认启用） |
| `FRAYXEL_DISABLE` | — | 非 `0` 值运行时禁用，优先级最高；`0` 不强制启用；也是 manifest 的 disable 环境变量 |
| `FRAYXEL_ENABLE` | — | 旧别名，仅在层已被加载时 `1` 可显式启用（不能让未加载的隐式层被 loader 加载） |
| `FRAYXEL_MULTIPLIER` | `2` | 固定倍率/每对应用帧最大生成帧数，`2`～`6` |
| `FRAYXEL_MODE` | `standard` | `standard` / `balanced` / `performance`；优先于 `FRAYXEL_PERFORMANCE` |
| `FRAYXEL_PERFORMANCE` | `0` | `1` 启用性能档（4 候选 + 半分辨率光流，PERFORMANCE shader variant） |
| `FRAYXEL_BALANCED` | `0` | `1` 启用平衡档（全分辨率光流 + SDR UNORM8 双层亮度） |
| `FRAYXEL_HALF_FLOW` | — | `1` 强制半分辨率光流；平衡档会忽略它，性能档默认开启 |
| `FRAYXEL_HDR` | `off` | `off` / `auto` / `scrgb` / `hdr10`（`pq`）；`auto` 按交换链格式+HDR 色域推断（SDR 色域的 10-bit/RGBA16F 不启用 HDR） |
| `FRAYXEL_FPS` | 未设（固定倍率） | 目标呈现 FPS，`1`～`1000`；0/未设 = 固定倍率模式 |
| `FRAYXEL_FPS_MIN_MULT` | `0` | 自适应时每对应用帧最少生成帧数（`0`～`5`） |
| `FRAYXEL_FPS_MAX_MULT` | `0`（= `multiplier-1`） | 自适应时每对应用帧最多生成帧数（`1`～`5`，受 `multiplier-1` 约束） |
| `FRAYXEL_FPS_PHASES` | `1` | `0` 禁用任意时刻相位调度，强制旧的整数倍率控制器 |
| `FRAYXEL_FPS_DEBUG` | `0` | `1` 打印目标 FPS 计划/窗口调试日志（`fpsplan` / `fpswin`） |
| `FRAYXEL_MIN_FPS` | `0`（关闭） | 源帧率低于该值时暂停生成，恢复阈值与 afmf-linux 一致：源间隔 `≤0.9×floor`（源帧率约 `≥N/0.9`）才恢复（滞回）；`0`～`1000`，推荐 `30` |
| `FRAYXEL_TIMING` | `1` | `0` 关闭 Frayxel GPU timing 查询（省计时开销）；同时停用基于实测 `flowMs/fusionMs` 的 `FRAYXEL_COST_BUDGET` 自适应 |
| `FRAYXEL_GPU_GOVERNOR` | `0` | 实验性：**仅异步 presenter** 按观测到的 GPU fence 延迟闭环降载；比例基准是**实际应用帧间隔 EMA**（非目标帧周期），延迟 EMA `>1.5×帧周期` 连续 30 样本升一档，`<0.75×帧周期` 连续 15 样本降一档；stage1 每对生成数约减半、stage2 约减到 1/3（按累计余量比例分配，不整对跳过；默认关闭，建议实测后开启；同步路径不更新该指标/档位） |
| `FRAYXEL_DISPLAY_HZ` | 未设 | 显示器刷新率 `1`～`1000`；目标 FPS 整除时启用 presenter deadline 网格与动态 FIFO 切换；`auto` 为实验性自动估计 |
| `FRAYXEL_COST_BUDGET` | `0.85` | GPU 成本预算占应用帧间隔比例（`0`～`1`），`0` 关闭；依赖 `FRAYXEL_TIMING=1` 的实测 timing |
| `FRAYXEL_STATS_FILE` | `/tmp/frayxel_stats.txt` | 统计文件路径，约每秒原子更新；层失活/swapchain 销毁时写入 `active=0` |
| `FRAYXEL_STATS_MAX_AGE` | `5` | MangoHud exec 脚本读取统计文件的过期阈值（秒）；文件不存在、`active=0` 或超过该秒数未更新时显示 `?` |
| `FRAYXEL_ASYNC` | `1` | `0` 关闭异步 presenter 线程，走同步路径 |
| `FRAYXEL_PACING` | `1` | `0` 关闭 pacing 等待；开启时每对输出的均匀间隔 `hold = 钳制后的帧间隔/(genCount+1)`（参考 afmf-linux 的 `frame_ema/(companions+1)`，最小 0.5ms、最大 40ms） |
| `FRAYXEL_ARRIVAL_HOLD` | `0` | 实验性：`1` 时异步 presenter 按到达时刻 + 每输出 hold 均匀铺开本对 gen+real（不跨作业累计目标周期 T 网格）；下一真实帧作业到达时提前结束 hold；overdue 阈值按整对铺开时长 `hold*(genCount+1)` 判断；默认仍用兼容的 deadline 网格；同步路径不受影响 |
| `FRAYXEL_PRESENT_MODE` | `auto` | `auto`：层可用、应用选 FIFO/FIFO_RELAXED 且 surface 支持 MAILBOX 时改写为 MAILBOX，并在支持 `FIFO_LATEST_READY` 等前置条件满足时按目标 FPS/刷新率动态切换；`keep` 保持应用模式；`mailbox` 尝试改写为 MAILBOX；`latest`/`latest_ready` 尝试强制 `FIFO_LATEST_READY`。以上改写只在应用未使用显式 present-mode 列表且层可用时生效，否则保持应用原模式 |
| `FRAYXEL_FIFO_LATEST_READY` | 自动 | 兼容旧变量：未显式设 `FRAYXEL_PRESENT_MODE` 时，`1` 等价 `latest`、`0` 等价 `keep`；显式同时设 `PRESENT_MODE=auto` 时，`=1` 强制全程 latest，`=0` 禁用动态切换（当前实现允许 auto 的 MAILBOX 改写） |
| `FRAYXEL_DIRECT_INGEST` | `1` | `1`/`0`/`auto`；交换链图像可直接作输入时跳过 `current` 拷贝（`auto` 当前按启用处理，`0` 强制内部 current） |
| `FRAYXEL_DIRECT_OUTPUT` | `0` | `0`/`1`/`auto`；直写交换链图像省一次 blit，默认关闭以避免 STORAGE usage 影响游戏自身渲染性能；`auto` 当前与 `1` 等价；需驱动格式/usage 支持（BGRA8 直出也需开启此项） |
| `FRAYXEL_EXTRA_IMAGES` | `2` | 在 `multiplier-1` 之外额外申请图像数 `0`～`8`；总图像数上限 8；目标 FPS 下提高可减少图像不足导致的生成削减 |
| `FRAYXEL_GAMESCOPE` | `0` | `1` 启用 Gamescope 兼容：额外图像默认 5（未被 `FRAYXEL_EXTRA_IMAGES` 覆盖时），层加载在 `gamescope` 进程本身时被动透传，让内部游戏进程使用本层 |
| `FRAYXEL_SYNC_DEADLINE` | `0` | `1` 实验性：同步路径 FIFO 也启用 deadline（默认仅非 FIFO 同步路径启用） |
| `FRAYXEL_WAIT_BUDGET_MS` | `0.5` | **异步**目标 FPS 模式下 hook 等待图像预算的上限（ms，0～50）；超时把本帧生成数降到预算允许值（最小 0，不再无限等待 presenter）。同步路径使用基于源帧间隔的有界 acquire 预算（2..33ms）并降级 |
| `FRAYXEL_FAST_PATH` | `8` | 目标 FPS 模式且源帧率明显快于目标（源间隔 < 0.95×目标周期）、连续 N 帧无需生成时直接呈现原图走零生成快路径；`0` 关闭；固定倍率/过载导致 genCount=0 不触发 |
| `FRAYXEL_SYNC2` | `1` | `0` 关闭 synchronization2 屏障（默认在 Vulkan 1.3 特性可用时开启） |
| `FRAYXEL_BUDGET_MB` | `0`（自动 `heap budget / 6`） | Frayxel 显存预算 MB；`>0` 使用 `VK_EXT_memory_budget` 限制 |
| `FRAYXEL_GLOBAL_PRIORITY` | `1` | `0` 关闭异步队列高优先级 `VK_KHR_global_priority` |
| `FRAYXEL_PRESENT_WAIT` | `1` | `0` 关闭 `present_id2` / `present_wait2` 扩展启用与层对无自有 present id 帧的 id 补充（供外部/应用等待）；本层自身**不调用** `vkWaitForPresent*`，不是内部 pacing 开关 |
| `FRAYXEL_SWAPCHAIN_MAINTENANCE` | `1` | `0` 关闭 `swapchain_maintenance1` present fence 跟踪 |
| `FRAYXEL_MEMORY_PRIORITY` | `1` | `0` 关闭 `VK_EXT_memory_priority` 显存优先级 |
| `FRAYXEL_DEBUG_FRAME` | `0` | `1` 在每个生成帧顶部画彩条 + 左上角色块（原帧不画），用于确认插帧生效 |
| `FRAYXEL_LAYER_LOG` | `0` | `1` 输出 `[frayxel-layer]` 调试日志到 stderr |
| `FRAYXEL_TRACE` | `0` | `1` 输出 `[frayxel-trace]` 每帧 trace 日志 |
| `FRAYXEL_DIAG` | `0` | `1` 输出有限次 `[frayxel-diag]` 诊断日志（等待/获取/呈现卡点） |
| `FRAYXEL_LIB` | 自动查找 | `libfrayxel_vk.so` 路径；默认在层所在目录的同目录或上级目录查找 |
| `FRAYXEL_SHIM` | 自动查找 | `libfx_vk_shim.so` 路径；默认层所在目录的 `libfx_vk_shim.so` |

## MangoHud 集成

### 原始 FPS / 总 FPS 行（classic / exec）

`scripts/` 提供只读取 `FRAYXEL_STATS_FILE` 的 shell 脚本，供 MangoHud `exec=` 使用。安装后可在 `MangoHud.conf` 添加：

```ini
custom_text=RAW / TOT
exec=/home/你的用户名/.local/bin/frayxel_mh_raw.sh
exec=/home/你的用户名/.local/bin/frayxel_mh_total.sh
font_size_secondary=16
```

拆成 `custom_text` + 两个 `exec` 可避免长字符串右对齐溢出到相邻列；`font_size_secondary` 设置为与主字号一致。也提供合并为一段的 `frayxel_mh_rawtot.sh`（`x / y`）。

### lsfg-vk / MangoHud Next 协作协议

本层实现 lsfg-vk 层 API 的协作协议：响应 `LSFGVKCreateQuery`，在 present 链中回填 `LSFGVKPresentQuery` 的 `pPresents`，并为生成帧/原帧附加 `LSFGVKPresentInfo::presentIndex`；同时转发应用的 `VkPresentIdKHR` / `VkPresentId2KHR`、present fence、present mode 与 timing 链。使用经典 MangoHud 时建议保留 `VK_INSTANCE_LAYERS=VK_LAYER_FRAYXEL_frame_generation` 以维持 `MangoHud` 在 `Frayxel` 上层。

## 统计文件与诊断

层约每 1 秒将统计原子写入 `FRAYXEL_STATS_FILE`（默认 `/tmp/frayxel_stats.txt`），字段包括：

```
app_fps=...
total_fps=...
multiplier=...
active=...
updated_unix=...
hook_block_ms=...
latency_ms=...
queue_depth=...
queue_depth_max=...
late_slots=...
overdue=...
late_cuts=...
gpu_delay_ms=...
gpu_gov_stage=...
```

- `gpu_delay_ms`：**仅异步路径** worker 提交命令到 presenter 观察到 fence signaled 的延迟 EMA（含 presenter 轮询/调度误差，`FRAYXEL_TIMING=0` 且未开 governor 时无采样保持 0）；`gpu_gov_stage`：GPU 延迟 governor 当前档位（0/1/2，仅异步路径更新）。
- `app_fps` / `total_fps`：窗口内应用提交速率与计划总呈现帧率（异步 worker 后续因图像不足降级时该统计可能仍按计划计）；`multiplier` 为输出/应用比例（取整）；`active`：当前 swapchain 是否启用生成（层 inactive、失败冷却或 stream 损坏时为 0）。
- `updated_unix`：统计文件最近写入的 Unix 时间戳；`scripts/frayxel_mh_*.sh` 默认只显示 5 秒内更新且 `active!=0` 的统计，陈旧/失活/未启用时显示 `?`（可用 `FRAYXEL_STATS_MAX_AGE` 调整），避免层未插帧时 MangoHud 一直显示旧数值。
- `hook_block_ms`：应用 present hook 内被 drain/acquire 等阻塞的平均耗时；`latency_ms`：job 从入队到原帧呈现的平均延迟。
- `queue_depth(_max)`、`late_slots`、`overdue`、`late_cuts`：presenter 队列与 deadline 迟到/削减指标；`late_cuts` 仅统计相位调度 overdue/队列压力削减，不含成本预算/acquire/governor 削减。异步路径 `LSFGVKPresentQuery::pPresents` 是 hook 入队时计划值，worker 后因图像不足降级时无法回写该指针（同步路径会修正）。

常用诊断组合：

```bash
FRAYXEL_LAYER_ENABLE=1 FRAYXEL_LAYER_LOG=1 FRAYXEL_TRACE=1 FRAYXEL_FPS_DEBUG=1 \
FRAYXEL_STATS_FILE=/tmp/frayxel_stats.txt vkcube
```

- `FRAYXEL_DEBUG_FRAME=1` 可在生成帧上看到品红/黄/青色条带与左上角标记；原帧无标记。record 失败/回退帧沿用白色标记，不应把白色标记当作成功插帧证据。
- 关闭层对比：`FRAYXEL_LAYER_ENABLE=0`（即使 `VK_INSTANCE_LAYERS` 加载也完全透传）或 `FRAYXEL_DISABLE=1`；也可用 `VK_LOADER_LAYERS_DISABLE=VK_LAYER_FRAYXEL_frame_generation` 让 loader 不加载层面。

## 兼容性与已知限制

- 仅支持 Linux Vulkan（X11 / Wayland 的 WSI 交换链路径）；不适用于 D3D11/D3D12 或 OpenGL 应用。HDR 需要交换链格式、HDR 色域与 Frayxel 能力同时支持。
- 同步路径（`FRAYXEL_ASYNC=0` 或未知 sType 回退）不运行 GPU governor/auto displayHz 采样、fast path、cost budget 与 MangoHud timing 链；`FRAYXEL_PRESENT_WAIT` 只启用扩展/补全 present id，不提供层内 `vkWaitForPresent*` pacing。
- 需要应用正确使用 `VkSwapchainKHR`；不兼容显式绕过层函数的自绘 present。
- 目标 FPS 模式：每对应用帧最多 `FRAYXEL_MULTIPLIER-1` 张生成帧（最多 5），且 swapchain `maxImageCount` 通常被驱动限制（例如 8 张），在极高目标倍率或应用帧率过低时生成数会被预算/图像数量削减并可能产生迟到统计；请按 8 张图像限制合理设置目标（如 30fps→144Hz 建议 `FRAYXEL_FPS=72` 而非 144 或关闭游戏内 30 帧限制）。
- `FRAYXEL_DISPLAY_HZ=auto` 依赖 present fence 完成间隔估计刷新率，在部分驱动/场景不稳定；生产使用建议显式设置刷新率。
- 部分 NVIDIA 设备在驱动上不提供 `present_wait2` / `swapchain_maintenance1`，层会自动减少对应功能并保持兼容；不支持 `FIFO_LATEST_READY` 的 surface 上 `latest` 策略会回退保持应用 present mode。
- 默认关闭 `FRAYXEL_DIRECT_OUTPUT` 是性能保守选择（直写省一次 blit，但交换链 STORAGE usage 可能影响驱动压缩/游戏渲染）；如确认驱动/游戏无性能反效果可设 `FRAYXEL_DIRECT_OUTPUT=1`（`auto` 当前等价 `1`）。
- `FRAYXEL_EXTRA_IMAGES` 实际总图像数最多 8（受 `minImageCount` 赋值上限限制）；高倍率目标 FPS 若仍出现图像不足削减，可优先增加 `FRAYXEL_EXTRA_IMAGES`（0→2→5）而不是超过 8。
- 在 Xvfb 上测试时（非真实桌面）如遇 Mesa device select 层崩溃，可设置 `VK_LOADER_LAYERS_DISABLE=VK_LAYER_MESA_device_select`；该项只针对测试环境，不影响真实桌面。
- 本层与部分其他全局注入层（如多套插帧层同时启用）可能冲突；同一进程建议只启用一种插帧层，并按需设置 `DISABLE_LSFGVK=1` 等变量。

## 设计与评估记录

以下为我们实际评估后决定取舍的条目（供配置与后续开发参考）：

| 条目 | 评估结果 | 结论 |
|---|---|---|
| cached-flow split（`fxRecordFlowVulkan` + `fxRecordComposeVulkan`） | 1920×1080 standard，GTX 1650，14 轮均值：固定 4×（3 输出）批量 `record` 3.1776 ms（flow 1.6294 + fusion 1.5482）vs 拆分 3.4331 ms（flow 1.7540 + fusion 1.6791，约 +8%）；3 phases 批量 3.3212 ms vs 拆分 3.3811 ms（约 +1.8%）；`imageBytes` 23,349,760 vs 32,197,120（+8.85 MB，额外一张原帧快照） | 本层每对原帧在 worker 一次提交内生成全部相位，拆分需额外提交/快照且无 GPU 工作节省，**不采用**；保留批量 `record`/`recordPhases` 路径 |
| FIFO→MAILBOX 自动改写 | afmf-linux 实测与 Xvfb Wayland 验证：FIFO 下补帧翻倍 present 会挤掉真实帧；MAILBOX 可避免 | 默认 `FRAYXEL_PRESENT_MODE=auto` 自动改写；应用显式 present-mode 列表或 surface 不支持时保持原模式 |
| direct output 默认关闭 | 参考 afmf-linux：交换链带 STORAGE usage 可能影响驱动压缩/游戏自身渲染，直写仅省一次 blit | 默认 `FRAYXEL_DIRECT_OUTPUT=0`，保留 `=1/auto` 给需要最低延迟的场景 |
| GPU 延迟 governor | 指标在异步 presenter 观测（含轮询/调度误差）；在 1080p/目标 1000 FPS 合成过载测试中 stage 升到 2，但该延迟不等于纯 GPU 执行时间，真实游戏收益未实测 | 指标仅异步路径采集，闭环降载默认关闭需 `FRAYXEL_GPU_GOVERNOR=1` 显式启用；同步路径不生效 |

## 许可与致谢

本仓库代码采用 **MIT License**，详见 `LICENSE`。

- [Frayxel](https://github.com/shiquc/Frayxel-Frame-Generation)：实时插帧算法、shader 与 Vulkan 运行时库（MIT）。
- [lsfg-vk](https://git.lsfg-vk.dev/lsfg-vk/lsfg-vk) 的层协作 API（MIT，Copyright (c) 2026 PancakeTAS）：MangoHud / lsfg-vk 兼容结构定义来源。

详见 `THIRD_PARTY_NOTICES.md`。
