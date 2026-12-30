// Frayxel Linux Vulkan implicit layer
// 拦截 vkCreateSwapchainKHR / vkQueuePresentKHR，用 Frayxel Vulkan 实时光流在应用帧之间插入生成帧。
// 配置（环境变量）：
//   FRAYXEL_LAYER_ENABLE=1|0       （真正的运行时开关：0 时即使被 VK_INSTANCE_LAYERS 强制加载也完全透传；manifest enable_environment=1）
//   FRAYXEL_MULTIPLIER=2|3|4|5|6   （默认 2；v0.7.3 V2 起支持到 6×）
//   FRAYXEL_PERFORMANCE=1          （性能档 = 4 候选 + 半分辨率光流，使用 PERFORMANCE shader variant）
//   FRAYXEL_BALANCED=1             （v0.8.0 平衡档：全分辨率光流 + SDR UNORM8 双层亮度，约 1.17x 标准性能）
//   FRAYXEL_MODE=standard|balanced|performance（v0.8.0 三档显式选择，优先于 FRAYXEL_PERFORMANCE）
//   FRAYXEL_HALF_FLOW=1            （半分辨率光流；平衡档下忽略，性能档默认开启）
//   FRAYXEL_DISABLE=1|0            （运行时禁用，优先级最高；0 不表示强制启用；同时是 manifest disable_environment）
//   FRAYXEL_LIB=...                （libfrayxel_vk.so 路径，默认在 layer 所在目录查找 libfrayxel_vk.so 或 ../libfrayxel_vk.so）
//   FRAYXEL_SHIM=...               （libfx_vk_shim.so 路径，默认 layer 同目录下的 libfx_vk_shim.so）
//   FRAYXEL_LAYER_LOG=1            （stderr 调试日志）
//   FRAYXEL_DEBUG_FRAME=1          （调试标记：在每个生成帧顶部画彩条 + 左上角色块；原帧不画）
//   FRAYXEL_FPS=目标FPS            （目标呈现帧率；Frayxel 库支持 FXRT_CAP_PHASES 时用任意时刻相位调度，否则回退整数倍率控制器；0/未设=固定倍率）
//   FRAYXEL_FPS_MIN_MULT=G         （自适应时每对应用帧最少生成 G 张，默认 0）
//   FRAYXEL_FPS_MAX_MULT=G         （自适应时每对应用帧最多生成 G 张，默认 maxMult-1）
//   FRAYXEL_FPS_PHASES=0           （禁用任意时刻相位调度，强制使用旧的整数倍率爬山控制器）
//   FRAYXEL_FPS_DEBUG=1            （打印目标 FPS 计划/窗口调试日志）
//   FRAYXEL_MIN_FPS=N              （源帧率低于 N 时暂停生成，恢复阈值 0.9×N 滞回；0=关闭，默认 0；推荐 30）
//   FRAYXEL_TIMING=0               （关闭 Frayxel GPU timing 查询以省计时开销；同时停用基于实测 flow/fusion 的成本预算）
//   FRAYXEL_GPU_GOVERNOR=1         （实验性：按 GPU fence 提交->ready 延迟闭环降载；默认关闭；>1.5×帧周期连续30样本升档、<0.75连续15样本降档，stage1 每2对生成、stage2 每3对生成）
//   FRAYXEL_DISPLAY_HZ=N           （可选显示器刷新率；目标 FPS 整除 N 时启用 presenter deadline 呈现网格，生成帧按目标周期呈现）
//   FRAYXEL_DISPLAY_HZ=auto        （实验性：由 present fence 完成间隔自动估计刷新率；可能不稳定，建议显式指定 N）
//   FRAYXEL_COST_BUDGET=R          （GPU 成本预算上限占应用帧间隔比例，默认 0.85；0=关闭）
//   FRAYXEL_STATS_FILE=...         （统计文件路径，默认 /tmp/frayxel_stats.txt）
//   FRAYXEL_HDR=off|auto|scrgb|hdr10（HDR 编码；off 默认，auto 按交换链格式推断：RGBA16F→scRGB、RGB10→HDR10 PQ）
//   FRAYXEL_SYNC2=0                （关闭 synchronization2 屏障）
//   FRAYXEL_PRESENT_MODE=auto|keep|mailbox|latest|latest_ready
//                                  （present 模式策略，默认 auto：FIFO 且 surface 支持 MAILBOX 时自动用 MAILBOX 避免补帧在 FIFO 丢真实帧；
//                                   支持 FIFO_LATEST_READY 时按目标 FPS/刷新率动态切换；mailbox 强制、keep 保持应用模式、latest 强制 LATEST_READY）
//   FRAYXEL_FIFO_LATEST_READY=1|0  （兼容旧变量：未显式设置 PRESENT_MODE 时 =1 等价 latest，=0 等价 keep；否则在 auto 下控制动态切换）
//   FRAYXEL_DIRECT_INGEST=1|0|auto （默认 1：交换链图像可直接作 Frayxel 输入时跳过 current 拷贝；0=总是走内部 current）
//   FRAYXEL_DIRECT_OUTPUT=1|0|auto （默认 0：保守关闭，生成帧写入内部输出并 blit；=1/auto 且格式/usage 支持时直接写入交换链省 blit，但 STORAGE usage 可能降低游戏自身渲染性能）
//   FRAYXEL_EXTRA_IMAGES=N         （额外交换链图像 0..8，默认 2；总图像数不超过 8，避免超过部分游戏/驱动的图像数上限）
//   FRAYXEL_GAMESCOPE=1            （兼容 Gamescope：额外图像默认 5；当层被加载在 gamescope 进程本身时自动被动透传，内部游戏进程仍可使用）
//   FRAYXEL_MULTIPLIER...
//   FRAYXEL_BUDGET_MB=N            （Frayxel 显存预算 MB；0=自动 heap budget/6）
//   FRAYXEL_GLOBAL_PRIORITY=0      （关闭异步队列高优先级 VK_KHR_global_priority）
//   FRAYXEL_PRESENT_WAIT=0         （关闭 present_id2/present_wait2 扩展启用与层对无自有 id 帧的 present id 补充；层自身不调用 vkWaitForPresent*）
//   FRAYXEL_SWAPCHAIN_MAINTENANCE=0（关闭 swapchain_maintenance1 present fence）
//   FRAYXEL_MEMORY_PRIORITY=0      （关闭 VK_EXT_memory_priority 显存优先级）
//   FRAYXEL_ASYNC=0                （关闭异步 presenter 线程，回退同步路径）
//   FRAYXEL_PACING=0               （关闭半帧 pacing 等待）
//   FRAYXEL_SYNC_DEADLINE=1        （实验性：同步路径 FIFO 也启用 deadline；默认仅非 FIFO 同步路径启用）
//   FRAYXEL_WAIT_BUDGET_MS=N       （FPS 目标模式下等待图像预算的短暂上限，默认 0.5ms；超时把本帧生成数降到预算允许值）
//   FRAYXEL_FAST_PATH=N            （连续 N 帧无需生成时直接呈现原图并走零生成快路径，默认 8；0=关闭）

#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <condition_variable>
#include <deque>
#include <array>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <sys/syscall.h>
#include <unistd.h>

#include <frayxel_rt_vk.h>

// 兼容尚未包含 BGRA8 直出扩展的 Frayxel 上游头文件（v0.8.3）；
// 运行时仍需库通过 FXRT_CAP_BGRA_OUTPUT 声明支持后才会启用。
#ifndef FXRT_BGRA_OUTPUT
#define FXRT_BGRA_OUTPUT 64u
#endif
#ifndef FXRT_CAP_BGRA_OUTPUT
#define FXRT_CAP_BGRA_OUTPUT 4096u
#endif

// 默认从 layer 自身所在目录解析同目录 shim 与相邻的 Frayxel 库，避免硬编码用户路径。
static std::string fxSelfDir() {
    static std::string dir = [] {
        Dl_info info{};
        if (dladdr(reinterpret_cast<void*>(&fxSelfDir), &info) && info.dli_fname) {
            std::string p(info.dli_fname);
            std::error_code ec;
            auto canonical = std::filesystem::weakly_canonical(std::filesystem::path(p), ec);
            auto parent = (ec ? std::filesystem::path(p).parent_path() : canonical.parent_path());
            if (!parent.empty()) return parent.string();
        }
        return std::string();
    }();
    return dir;
}
static std::string fxDefaultLibPath() {
    static std::string path = [] {
        std::string dir = fxSelfDir();
        if (!dir.empty()) {
            for (const char* rel : {"/libfrayxel_vk.so", "/../libfrayxel_vk.so"}) {
                std::string cand = dir + rel;
                if (access(cand.c_str(), R_OK) == 0) return cand;
            }
            // 与常见部署布局 <prefix>/layer/libfrayxel_layer.so + <prefix>/libfrayxel_vk.so 一致
            return dir + "/../libfrayxel_vk.so";
        }
        return std::string("libfrayxel_vk.so");
    }();
    return path;
}

// ---- lsfg-vk 协作协议（MIT，lsfg-vk-layer/include/lsfg-vk-layer/api.h） ----
static constexpr uint32_t FX_LSFGVK_TYPE_CREATE_QUERY = 0x4C530000u;
static constexpr uint32_t FX_LSFGVK_TYPE_CREATE_INFO = 0x4C530001u;
static constexpr uint32_t FX_LSFGVK_TYPE_PRESENT_QUERY = 0x4C530002u;
static constexpr uint32_t FX_LSFGVK_TYPE_PRESENT_INFO = 0x4C530003u;
struct FxLSFGVKMangoHudInfo { bool isPresent; bool requiresVsync; };
struct FxLSFGVKCreateQuery { uint32_t sType; void* pNext; FxLSFGVKMangoHudInfo* mangohud_info; };
struct FxLSFGVKCreateInfo { uint32_t sType; const void* pNext; const FxLSFGVKMangoHudInfo* mangohud_info; };
struct FxLSFGVKPresentQuery {
    uint32_t sType; void* pNext;
    uint32_t presentCount; uint32_t* pPresents;
    void* mangohud_present_query;
};
struct FxLSFGVKPresentInfo {
    uint32_t sType; const void* pNext;
    uint32_t presentIndexCount; uint32_t* pPresentIndex;
};
struct FxLSFGVKMangoHudPresentQuery {
    uint32_t presentTimeCount; uint64_t* pTimeDomainIds; uint32_t* pPresentStages;
};

static bool fxDebug() {
    static bool on = [] { const char* e = getenv("FRAYXEL_LAYER_LOG"); return e && *e && strcmp(e, "0") != 0; }();
    return on;
}
#define FXLOG(...) do { if (fxDebug()) { fprintf(stderr, "[frayxel-layer] " __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } } while (0)
static bool fxTrace() {
    static bool on = [] { const char* e = getenv("FRAYXEL_TRACE"); return e && *e && strcmp(e, "0") != 0; }();
    return on;
}

#define FXTRACE(...) do { if (fxTrace()) { static std::atomic<uint64_t> _t{0}; fprintf(stderr, "[frayxel-trace %llu] ", (unsigned long long)++_t); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } } while (0)
// 可选诊断日志（FRAYXEL_DIAG=1 时生效，有限次数输出）
static bool fxDiag() { static int v = -1; if (v < 0) { const char* e = getenv("FRAYXEL_DIAG"); v = (e && *e && strcmp(e, "0") != 0) ? 1 : 0; } return v != 0; }
static std::atomic<uint64_t> g_diagSq{0};
#define FXDIAG(...) do { if (fxDiag()) { uint64_t _n = g_diagSq.fetch_add(1, std::memory_order_relaxed); if (_n < 64 || (_n % 1024) == 0) { fprintf(stderr, "[frayxel-diag %llu] ", (unsigned long long)_n); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } } } while (0)

enum FxPresentModePolicy {
    FX_PM_KEEP = 0,     // 保留应用的 present mode
    FX_PM_AUTO = 1,     // FIFO -> FIFO_LATEST_READY（目标模式适用时）或 MAILBOX（surface 支持时）
    FX_PM_MAILBOX = 2,  // 尽量把 FIFO/FIFO_RELAXED 改为 MAILBOX
    FX_PM_LATEST = 3,   // 尽量使用 FIFO_LATEST_READY
};

// 0=off, 1=on, 2=auto；非法/未设置返回 def。
static int fxEnvTriState(const char* name, int def) {
    const char* e = getenv(name);
    if (!e || !*e) return def;
    if (!strcmp(e, "1") || !strcmp(e, "on") || !strcmp(e, "true")) return 1;
    if (!strcmp(e, "0") || !strcmp(e, "off") || !strcmp(e, "false")) return 0;
    if (!strcmp(e, "auto")) return 2;
    return def;
}

// 仅当当前进程本身就是 gamescope 时可执行 AFMF 式“外层透传、内层游戏补帧”策略。
static bool fxProcessIsGamescope() {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return false;
    exe[n] = '\0';
    const char* slash = strrchr(exe, '/');
    const char* base = slash ? slash + 1 : exe;
    return strcmp(base, "gamescope") == 0;
}

struct FxLayerConfig {
    int multiplier = 2;
    bool performance = false;
    bool balanced = false;
    bool halfFlow = false;
    int directIngest = 1;     // FRAYXEL_DIRECT_INGEST：0 关闭 / 1 开启（默认）/ 2 auto；交换链图像 SAMPLED 直读输入
    int directOutput = 0;     // FRAYXEL_DIRECT_OUTPUT：0 关闭（默认，避免 STORAGE 影响游戏渲染）/ 1 开启 / 2 auto
    int extraImages = 2;      // FRAYXEL_EXTRA_IMAGES：在 multiplier-1 之外的额外交换链图像数（0..8，默认 2；gamescope 默认 5）
    bool extraImagesSet = false;
    bool gamescope = false;   // FRAYXEL_GAMESCOPE=1：gamescope 进程透传，游戏进程默认多留 5 张图
    bool gamescopePassive = false; // 当前进程是 gamescope 且启用 FRAYXEL_GAMESCOPE
    int presentModePolicy = FX_PM_AUTO; // FRAYXEL_PRESENT_MODE：keep / auto / mailbox / latest
    bool presentModePolicySet = false;
    bool debugFrame = false;
    bool enabled = false;
    int fpsTarget = 0;        // FRAYXEL_FPS：目标呈现 FPS（0=关闭，按固定倍率）
    int fpsMinMult = 0;       // FRAYXEL_FPS_MIN_MULT：自适应补帧时每对应用帧最少生成帧数（0..mult-1）
    int fpsMaxMult = 0;       // FRAYXEL_FPS_MAX_MULT：自适应补帧时每对应用帧最多生成帧数（0=mult）
    bool fpsPhases = true;    // FRAYXEL_FPS_PHASES=0 禁用任意时刻相位调度（即使库支持也走旧整数控制器）
    bool fpsDebug = false;    // FRAYXEL_FPS_DEBUG=1
    double minFps = 0.0;      // FRAYXEL_MIN_FPS：源帧率低于该值时暂停生成（0=关闭；恢复阈值间隔 <=0.9×floor，即源帧率>=N/0.9）
    bool timing = true;       // FRAYXEL_TIMING=0 关闭 GPU timing 查询（同时停用基于实测的 costBudget）
    bool gpuGovernor = false; // FRAYXEL_GPU_GOVERNOR=1：基于 fence 延迟的闭环降载（默认关闭，需实测后开启）
    bool arrivalHold = false; // FRAYXEL_ARRIVAL_HOLD=1：按到达时刻均匀铺开本 pair 输出（afmf-linux 式 pacing，默认关）
    std::string statsFile = "/tmp/frayxel_stats.txt"; // FRAYXEL_STATS_FILE
    int displayHz = 0;        // FRAYXEL_DISPLAY_HZ：可选显示器刷新率（节拍兼容提示；整除目标时启用 presenter deadline）
    bool displayHzAuto = false; // FRAYXEL_DISPLAY_HZ=auto：由 present fence 完成间隔自动估计刷新率（实验性）
    bool syncDeadlineForce = false; // FRAYXEL_SYNC_DEADLINE=1：同步 FIFO 也启用 deadline（默认只在非 FIFO 同步路径启用）
    double waitBudgetMs = 0.5; // FRAYXEL_WAIT_BUDGET_MS：FPS 目标模式 drain 短暂等待上限（ms），超时降级生成
    int fastPathFrames = 8;    // FRAYXEL_FAST_PATH：连续 genCount==0 帧达到该数量后直接呈现原图（0=关闭）
    double costBudget = 0.85; // FRAYXEL_COST_BUDGET：GPU 成本预算占应用帧间隔比例（0=关闭）
    bool async = true;        // FRAYXEL_ASYNC=0 关闭异步 presenter（回退同步版本）
    bool pacing = true;       // FRAYXEL_PACING=0 关闭半帧 pacing
    bool sync2 = true;        // FRAYXEL_SYNC2=0 关闭同步屏障 2（默认开启，Vulkan 1.3 特性可用时）
    bool fifoLatest = false;  // FRAYXEL_FIFO_LATEST_READY=1 强制换成 FIFO_LATEST_READY（0 禁用自动 VSync 适配）
    bool fifoLatestSet = false; // FRAYXEL_FIFO_LATEST_READY 是否显式设置
    bool globalPriority = true;  // FRAYXEL_GLOBAL_PRIORITY=0 关闭异步队列高优先级（VK_KHR_global_priority）
    bool presentWait = true;     // FRAYXEL_PRESENT_WAIT=0 关闭 present_id2/present_wait2 扩展与补 id（层自身不作 wait pacing）
    bool swapchainMaint = true;  // FRAYXEL_SWAPCHAIN_MAINTENANCE=0 关闭换图 present fence 跟踪
    bool memoryPriority = true;  // FRAYXEL_MEMORY_PRIORITY=0 关闭显存优先级（VK_EXT_memory_priority）
    int64_t budgetMB = 0;     // FRAYXEL_BUDGET_MB：>0 时通过 VK_EXT_memory_budget 限制 Frayxel 显存预算；0=自动（1/6 heap budget）
    int color = 0;            // FRAYXEL_HDR：0=off(SDR 默认) 1=scRGB 2=HDR10 PQ 3=auto(按交换链格式推断)
    std::string libPath;
    static FxLayerConfig load() {
        FxLayerConfig c;
        c.libPath = fxDefaultLibPath();
        if (const char* e = getenv("FRAYXEL_MULTIPLIER")) { int v = atoi(e); if (v >= 2 && v <= 6) c.multiplier = v; }
        if (const char* e = getenv("FRAYXEL_PERFORMANCE")) c.performance = e && *e && strcmp(e, "0") != 0;
        if (const char* e = getenv("FRAYXEL_BALANCED")) c.balanced = e && *e && strcmp(e, "0") != 0;
        if (const char* e = getenv("FRAYXEL_MODE")) {
            if (!strcmp(e, "balanced")) { c.balanced = true; c.performance = false; }
            else if (!strcmp(e, "performance")) { c.balanced = false; c.performance = true; }
            else if (!strcmp(e, "standard")) { c.balanced = false; c.performance = false; }
        }
        if (const char* e = getenv("FRAYXEL_HALF_FLOW")) c.halfFlow = e && *e && strcmp(e, "0") != 0;
        if (const char* e = getenv("FRAYXEL_DEBUG_FRAME")) c.debugFrame = e && *e && strcmp(e, "0") != 0;
        if (const char* e = getenv("FRAYXEL_FPS")) { int v = atoi(e); if (v >= 1 && v <= 1000) c.fpsTarget = v; }
        if (const char* e = getenv("FRAYXEL_FPS_MIN_MULT")) { int v = atoi(e); if (v >= 0 && v <= 5) c.fpsMinMult = v; }
        if (const char* e = getenv("FRAYXEL_FPS_MAX_MULT")) { int v = atoi(e); if (v >= 1 && v <= 5) c.fpsMaxMult = v; }
        if (const char* e = getenv("FRAYXEL_FPS_PHASES")) c.fpsPhases = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_FPS_DEBUG")) c.fpsDebug = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_MIN_FPS")) { double v = atof(e); if (v >= 0.0 && v <= 1000.0) c.minFps = v; }
        if (const char* e = getenv("FRAYXEL_TIMING")) c.timing = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_GPU_GOVERNOR"))
            c.gpuGovernor = e && *e && strcmp(e, "0") != 0 && strcmp(e, "false") != 0 && strcmp(e, "off") != 0;
        if (const char* e = getenv("FRAYXEL_STATS_FILE")) if (*e) c.statsFile = e;
        if (const char* e = getenv("FRAYXEL_DISPLAY_HZ")) {
            if (e[0] == 'a' || e[0] == 'A') c.displayHzAuto = true;
            else { int v = atoi(e); if (v >= 1 && v <= 1000) c.displayHz = v; }
        }
        if (const char* e = getenv("FRAYXEL_COST_BUDGET")) { double v = atof(e); if (v >= 0.0 && v <= 1.0) c.costBudget = v; }
        if (const char* e = getenv("FRAYXEL_SYNC_DEADLINE")) c.syncDeadlineForce = e && *e && strcmp(e, "0") != 0;
        if (const char* e = getenv("FRAYXEL_WAIT_BUDGET_MS")) { double v = atof(e); if (v >= 0.0 && v <= 50.0) c.waitBudgetMs = v; }
        if (const char* e = getenv("FRAYXEL_FAST_PATH")) { int v = atoi(e); if (v >= 0 && v <= 1000) c.fastPathFrames = v; }
        // 上游 v0.8.0 约定：性能档 = 4 候选 + 半分辨率光流（若未显式设置 FRAYXEL_HALF_FLOW 则随性能档开启）；
        // 平衡档要求全分辨率且禁止 HALF_FLOW（忽略显式 HALF_FLOW，避免 configure 拒绝）；两档互斥，平衡优先。
        if (c.balanced) { c.performance = false; c.halfFlow = false; }
        else if (c.performance && !getenv("FRAYXEL_HALF_FLOW")) c.halfFlow = true;
        if (const char* e = getenv("FRAYXEL_ASYNC")) c.async = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_PACING")) c.pacing = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_ARRIVAL_HOLD"))
            c.arrivalHold = e && *e && strcmp(e, "0") != 0 && strcmp(e, "false") != 0 && strcmp(e, "off") != 0;
        if (const char* e = getenv("FRAYXEL_SYNC2")) c.sync2 = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_FIFO_LATEST_READY")) {
            c.fifoLatest = !(e && *e && strcmp(e, "0") == 0);
            c.fifoLatestSet = true;
        }
        if (const char* e = getenv("FRAYXEL_GLOBAL_PRIORITY")) c.globalPriority = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_PRESENT_WAIT")) c.presentWait = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_SWAPCHAIN_MAINTENANCE")) c.swapchainMaint = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_MEMORY_PRIORITY")) c.memoryPriority = !(e && *e && strcmp(e, "0") == 0);
        if (const char* e = getenv("FRAYXEL_BUDGET_MB")) { long long v = atoll(e); if (v >= 0) c.budgetMB = v; }
        if (const char* e = getenv("FRAYXEL_HDR")) {
            if (!strcmp(e, "scrgb") || !strcmp(e, "1")) c.color = 1;
            else if (!strcmp(e, "hdr10") || !strcmp(e, "pq")) c.color = 2;
            else if (!strcmp(e, "auto")) c.color = 3;
            else c.color = 0;
        }
        if (const char* e = getenv("FRAYXEL_LIB")) if (*e) c.libPath = e;
        c.directIngest = fxEnvTriState("FRAYXEL_DIRECT_INGEST", 1);
        c.directOutput = fxEnvTriState("FRAYXEL_DIRECT_OUTPUT", 0);
        if (const char* e = getenv("FRAYXEL_EXTRA_IMAGES")) {
            int v = atoi(e);
            if (v >= 0 && v <= 8) { c.extraImages = v; c.extraImagesSet = true; }
        }
        if (const char* e = getenv("FRAYXEL_GAMESCOPE")) {
            c.gamescope = e && *e && strcmp(e, "0") != 0 && strcmp(e, "false") != 0 && strcmp(e, "off") != 0;
        }
        if (const char* e = getenv("FRAYXEL_PRESENT_MODE")) {
            c.presentModePolicySet = true;
            if (!strcmp(e, "keep")) c.presentModePolicy = FX_PM_KEEP;
            else if (!strcmp(e, "mailbox")) c.presentModePolicy = FX_PM_MAILBOX;
            else if (!strcmp(e, "latest") || !strcmp(e, "latest_ready")) c.presentModePolicy = FX_PM_LATEST;
            else c.presentModePolicy = FX_PM_AUTO;
        }
        if (!c.presentModePolicySet && c.fifoLatestSet) {
            c.presentModePolicy = c.fifoLatest ? FX_PM_LATEST : FX_PM_KEEP;
        }
        if (c.gamescope) {
            if (!c.extraImagesSet) c.extraImages = 5;
            if (fxProcessIsGamescope()) { c.gamescopePassive = true; c.enabled = false; }
        }
        // 真正的运行时开关（即使被 VK_INSTANCE_LAYERS 强制加载也生效）：
        // 默认加载即启用（保留显式 VK_INSTANCE_LAYERS 且未设置 ENABLE 时可用）；
        // FRAYXEL_LAYER_ENABLE=0 或 FRAYXEL_DISABLE=1/任意非 0 值关闭（禁用优先级最高）；
        // FRAYXEL_ENABLE=1 保留为旧别名，可显式启用。
        c.enabled = true;
        if (const char* e = getenv("FRAYXEL_LAYER_ENABLE")) c.enabled = e && *e && strcmp(e, "0") != 0;
        if (const char* e = getenv("FRAYXEL_ENABLE")) if (e && *e && strcmp(e, "0") != 0) c.enabled = true;
        if (const char* e = getenv("FRAYXEL_DISABLE")) if (e && *e && strcmp(e, "0") != 0) c.enabled = false;
        if (c.gamescopePassive) c.enabled = false; // gamescope 自身进程完全透传，内层游戏才补帧
        return c;
    }
};

// VSync/FIFO 适配：FRAYXEL_FPS 目标整除 FRAYXEL_DISPLAY_HZ 时，异步路径启用运行时可切换的
// FIFO / FIFO_LATEST_READY；仅在 deadline 节奏激活的作业用 FIFO_LATEST_READY（绕过 FIFO 半刷新排队），
// 未启用 deadline 的作业仍用 FIFO 让驱动限速。显式 FRAYXEL_FIFO_LATEST_READY=1 强制全程转换，=0 关闭。
static bool fxFifoLatestWanted(const FxLayerConfig& c) {
    if (c.presentModePolicy == FX_PM_KEEP || c.presentModePolicy == FX_PM_MAILBOX) return false;
    if (c.presentModePolicy == FX_PM_LATEST) return true;
    if (c.fifoLatestSet) return c.fifoLatest;
    return c.fpsTarget > 0 && ((c.displayHz > 0 && c.displayHz % c.fpsTarget == 0) || c.displayHzAuto);
}
static bool fxIsFifoMode(VkPresentModeKHR m) {
    return m == VK_PRESENT_MODE_FIFO_KHR || m == VK_PRESENT_MODE_FIFO_RELAXED_KHR ||
           m == VK_PRESENT_MODE_FIFO_LATEST_READY_KHR;
}

struct FxApi {
    FxRtApiVk api{};
    FxRtRecordPhasesVkFn recordPhases = nullptr; // v0.7.5 可选导出 fxRecordPhasesVulkan（dlsym，可能为空）
    void* lib = nullptr;
    bool ok = false;
    bool load(const std::string& path) {
        if (ok) return true;
        lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!lib) { FXLOG("dlopen %s failed: %s", path.c_str(), dlerror()); return false; }
        auto fn = reinterpret_cast<int32_t (*)(uint32_t, FxRtApiVk*)>(dlsym(lib, "fxGetRealtimeApiVulkan"));
        if (!fn) { FXLOG("fxGetRealtimeApiVulkan missing"); return false; }
        api = FxRtApiVk{};
        api.structSize = sizeof(api);
        int32_t r = fn(FXRT_ABI_V2, &api);
        if (r != FXRT_OK) { FXLOG("fxGetRealtimeApiVulkan failed: %d", r); return false; }
        recordPhases = reinterpret_cast<FxRtRecordPhasesVkFn>(dlsym(lib, "fxRecordPhasesVulkan"));
        ok = true;
        FXLOG("Frayxel API loaded from %s (fxRecordPhasesVulkan=%p)", path.c_str(), (void*)recordPhases);
        return true;
    }
};
static FxApi g_fx;
typedef void (*FxShimRegisterFn)(VkInstance, VkPhysicalDevice, VkDevice, PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr);
typedef void (*FxShimUnregisterFn)(VkDevice);
typedef void (*FxShimBindThreadFn)(VkDevice);
static FxShimRegisterFn g_shimRegister = nullptr;
static FxShimUnregisterFn g_shimUnregister = nullptr;
static FxShimBindThreadFn g_shimBindThread = nullptr;
static void fxLayerShimRegister(VkInstance i, VkPhysicalDevice p, VkDevice d, PFN_vkGetInstanceProcAddr gipa, PFN_vkGetDeviceProcAddr gdpa) {
    if (g_shimRegister) g_shimRegister(i, p, d, gipa, gdpa);
}
static void fxLayerShimUnregister(VkDevice d) {
    if (g_shimUnregister) g_shimUnregister(d);
}

struct FxLayerGlobal;
static FxLayerGlobal* g_global = nullptr;

struct FxDevice {
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkInstance instance = VK_NULL_HANDLE;
    uint32_t queueFamily = UINT32_MAX;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t apiVersion = VK_API_VERSION_1_1;
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    PFN_vkDestroyDevice destroyDevice = nullptr;
    PFN_vkCreateSwapchainKHR createSwapchain = nullptr;
    PFN_vkDestroySwapchainKHR destroySwapchain = nullptr;
    PFN_vkQueuePresentKHR presentKHR = nullptr;
    PFN_vkGetSwapchainImagesKHR getSwapchainImages = nullptr;
    PFN_vkAcquireNextImageKHR acquireNextImage = nullptr;
    PFN_vkAcquireNextImage2KHR acquireNextImage2 = nullptr;
    PFN_vkCreateCommandPool createCommandPool = nullptr;
    PFN_vkDestroyCommandPool destroyCommandPool = nullptr;
    PFN_vkAllocateCommandBuffers allocateCommandBuffers = nullptr;
    PFN_vkCreateFence createFence = nullptr;
    PFN_vkDestroyFence destroyFence = nullptr;
    PFN_vkWaitForFences waitForFences = nullptr;
    PFN_vkCreateSemaphore createSemaphore = nullptr;
    PFN_vkDestroySemaphore destroySemaphore = nullptr;
    PFN_vkCreateImage createImage = nullptr;
    PFN_vkDestroyImage destroyImage = nullptr;
    PFN_vkGetImageMemoryRequirements getImageMemoryRequirements = nullptr;
    PFN_vkAllocateMemory allocateMemory = nullptr;
    PFN_vkFreeMemory freeMemory = nullptr;
    PFN_vkBindImageMemory bindImageMemory = nullptr;
    PFN_vkGetBufferMemoryRequirements getBufferMemoryRequirements = nullptr;
    PFN_vkCreateBuffer createBuffer = nullptr;
    PFN_vkDestroyBuffer destroyBuffer = nullptr;
    PFN_vkBindBufferMemory bindBufferMemory = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties getMemoryProperties = nullptr;
    PFN_vkQueueSubmit queueSubmit = nullptr;
    PFN_vkQueueSubmit2 queueSubmit2 = nullptr;
    PFN_vkCmdPipelineBarrier cmdPipelineBarrier = nullptr;
    PFN_vkCmdPipelineBarrier2 cmdPipelineBarrier2 = nullptr;
    bool sync2 = false;          // Vulkan 1.3 synchronization2 已启用且函数可用
    PFN_vkCmdCopyImage cmdCopyImage = nullptr;
    PFN_vkCmdBlitImage cmdBlitImage = nullptr;
    PFN_vkCmdClearColorImage cmdClearColorImage = nullptr;
    PFN_vkBeginCommandBuffer beginCommandBuffer = nullptr;
    PFN_vkEndCommandBuffer endCommandBuffer = nullptr;
    PFN_vkDeviceWaitIdle deviceWaitIdle = nullptr;
    PFN_vkQueueWaitIdle queueWaitIdle = nullptr;
    PFN_vkResetCommandPool resetCommandPool = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties getQueueFamilyProps = nullptr;
    PFN_vkResetFences resetFences = nullptr;
    PFN_vkGetDeviceQueue getDeviceQueue = nullptr;
    PFN_vkAcquireNextImageKHR acquireNextImageH = nullptr;
    // 异步 presenter（AFMF 风格）：独立的 present/compute 队列与 loader callback
    VkQueue asyncQueue = VK_NULL_HANDLE;
    uint32_t asyncFamily = UINT32_MAX;
    uint32_t asyncIndex = 0;
    bool asyncShared = false;
    std::vector<uint32_t> appFamilies;   // 应用请求过的队列族（用于 CONCURRENT 共享）
    PFN_vkSetDeviceLoaderData setLoaderData = nullptr;
    bool hasFifoLatestReady = false;
    bool hasMemBudget = false;
    bool hasGlobalPriority = false;
    bool hasMemoryPriority = false;
    bool hasPresentWait2 = false;
    bool hasSwapchainMaint = false;
    bool props2Available = false; // 实例 API>=1.1 或启用了 VK_KHR_get_physical_device_properties2
    bool instanceApi11 = false;   // 实例 API>=1.1（决定能否调用核心 Features2/MemProps2 还是 KHR 变体）
    bool hasSurfaceCaps2Ext = false;
    bool hasSurfaceMaint1Ext = false;
    std::unordered_map<VkQueue, uint32_t> queueFamilies; // 应用队列句柄 -> 队列族 index
    std::mutex asyncLock;      // 保护 asyncQueue 上的 submit/present（共享队列时也保护应用队列）
};


// fx_vk_shim.cpp 导出的线程绑定函数（弱符号：旧版 shim 没有时退回全局行为）。
// Frayxel 库里的 vkCmd*/vk* 调用经 shim 转发；shim 用 thread_local 的 dispatch 指针，
// 多 device / 多线程（游戏同时创建 NVIDIA + Intel device，异步 worker/presenter 并发）
// 时必须把线程绑定到它正在操作的 device。
static void fxShimBindDevice(FxDevice* d) {
    if (d && g_shimBindThread) g_shimBindThread(d->device);
}

struct FxStream {
    FxRtStreamVk* stream = nullptr;
    uint32_t width = 0, height = 0;
    VkFormat format = VK_FORMAT_UNDEFINED; // Frayxel 输入格式（UNORM/SRGB10 等，已归一）
    int multiplier = 2;
    VkCommandPool pool[FXRT_SLOT_COUNT]{};
    VkCommandBuffer cmd[FXRT_SLOT_COUNT]{};
    VkFence fence[FXRT_SLOT_COUNT]{};
    VkSemaphore presentSem[FXRT_SLOT_COUNT][FX_MAX_OUTPUTS + 1]{};
    VkSemaphore genAcquireSem[FXRT_SLOT_COUNT][FX_MAX_OUTPUTS]{};
    uint32_t slotIdx = 0;
    uint64_t frameId = 0;
    VkImage current[FXRT_SLOT_COUNT]{};
    VkDeviceMemory currentMem[FXRT_SLOT_COUNT]{};
    VkImage out[FXRT_SLOT_COUNT][FX_MAX_OUTPUTS]{};
    VkDeviceMemory outMem[FXRT_SLOT_COUNT][FX_MAX_OUTPUTS]{};
    bool valid = false;
    // 异步：应用 wait semaphore 的转接信号量（每 slot 一个）
    VkSemaphore appSem[FXRT_SLOT_COUNT]{};
    // 跟踪各图像的布局是否已初始化
    bool outputLayout[FXRT_SLOT_COUNT][FX_MAX_OUTPUTS]{};
    bool currentInit[FXRT_SLOT_COUNT]{};
    bool blitIn = false;
    bool blitOut = false;
    int hdrColor = 0;      // 0=SDR, 1=scRGB, 2=HDR10 PQ
    bool hasPhases = false; // FXRT_CAP_PHASES 且 fxRecordPhasesVulkan 可用
    VkImage dbgImg = VK_NULL_HANDLE;
    VkDeviceMemory dbgMem = VK_NULL_HANDLE;
    bool dbgInit = false;
};

struct FxSwapchain {
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    FxDevice* d = nullptr;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D extent{};
    std::vector<VkImage> images;
    std::vector<VkImageLayout> layouts;
    FxStream stream;
    bool active = false;
    bool directCurrent = false;
    bool directOutput = false;
    VkPresentModeKHR origPresentMode = VK_PRESENT_MODE_FIFO_KHR;
    VkPresentModeKHR usedPresentMode = VK_PRESENT_MODE_FIFO_KHR;
    bool fifoLatestReady = false;
    bool fifoLatestDynamic = false; // 运行时可在 FIFO 与 FIFO_LATEST_READY 间切换（deadline 作业用最新帧）
    bool fifoToMailbox = false;     // 应用请求 FIFO/FIFO_RELAXED，层改写为 MAILBOX（避免翻倍 present 在 FIFO 丢真实帧）
    bool presentWaitActive = false;   // present_id2/present_wait2 精确 pacing 可用
    bool swapchainMaintActive = false; // 每图 present fence 可用
    uint64_t presentIdSeq = 0;        // 递增 present id
    std::vector<VkFence> presentFences; // 每张 swapchain 图像的 present 完成 fence（swapchain_maintenance1）
    std::mutex mtx;
    std::mutex sdkMutex;          // 串行化 Frayxel stream 上的所有 SDK 调用（host 契约：Serialize calls）
    bool syncPendingRetire[FXRT_SLOT_COUNT]{}; // 同步路径：已 submitted、等待 retire 的 slot
    int syncRetireGen[FXRT_SLOT_COUNT]{};      // 同步路径：对应 retire 的生成帧数（timing 用）

    // ---- 异步 presenter（参考 afmf-linux 的 worker + presenter 线程模型） ----
    bool async = false;         // 是否走异步路径
    bool threadsStarted = false;
    // WSI 交替锁：worker 的 acquire 与 presenter 的 present 之间互斥，且用时间片让出避免永久阻塞
    std::mutex wsiLock;
    std::mutex wsiTurnMutex;
    bool wsiTurn = false;
    void wsiTake() {
        uint64_t spins = 0;
        for (;;) {
            { std::lock_guard<std::mutex> tl(wsiTurnMutex);
              if (!wsiTurn) { wsiLock.lock(); wsiTurn = true; return; } }
            if (++spins == 2000000ull) FXDIAG("wsiTake spinning (turn held by other thread) sc=%p", (void*)sc);
            std::this_thread::yield();
        }
    }
    void wsiGive() { { std::lock_guard<std::mutex> tl(wsiTurnMutex); wsiTurn = false; } wsiLock.unlock(); }

    struct Job {
        uint32_t realIndex = 0;
        int genCount = 0;
        int rate = 2;
        uint32_t outMask = 0;
        uint32_t genIndices[FX_MAX_OUTPUTS]{};
        uint32_t slot = 0;
        uint64_t frameId = 0;
        std::chrono::steady_clock::time_point arrival{};
        double holdNs = 0.0;          // 原帧呈现前的 pacing 等待 / arrival-hold 的每输出间隔
        double plannedHoldNs = 0.0;   // plan 的 hold（governor 前）
        int plannedN = 0;             // plan 的 genCount（governor 前）
        uint64_t timestampNs = 0;
        bool genOk = false;
        bool fail = false;            // worker 提交失败，presenter 跳过
        bool timingValid = false;     // MangoHud 的 present timing 请求
        uint64_t timeDomain = 0;
        uint32_t timingStage = 0;
        bool usePhases = false;       // 本帧走 fxRecordPhasesVulkan（任意时刻相位）
        float phaseTimes[FX_MAX_OUTPUTS]{};
        bool deadline = false;        // presenter 按 deadlineNs 周期呈现（目标 FPS 网格，或固定倍率的非 FIFO 节奏）
        double deadlineNs = 0.0;      // 本作业的呈现间隔（ns）；deadline==true 时有效
        // 应用原始 present pNext 链里需要转发给下层驱动的数据（深拷贝；应用调用返回后原指针可能失效）
        bool appPresentId1Valid = false;   // VkPresentIdKHR
        uint64_t appPresentId1 = 0;
        bool appPresentId2Valid = false;   // VkPresentId2KHR
        uint64_t appPresentId2 = 0;
        bool appPresentFenceValid = false; // VkSwapchainPresentFenceInfoKHR（swapchain maintenance1）
        VkFence appPresentFence = VK_NULL_HANDLE;
        bool appPresentModeValid = false;  // VkSwapchainPresentModeInfoKHR（swapchain maintenance1）
        VkPresentModeKHR appPresentMode = VK_PRESENT_MODE_FIFO_KHR;
        bool appTimingValid = false;       // VkPresentTimingsInfoEXT（present timing）
        VkPresentTimingInfoEXT appTimingInfo{};
        bool resetBefore = false;          // 零生成快路径恢复后首帧：以 FXRT_RESET_BEFORE 重建 Frayxel 历史
        bool skipFrayxel = false;          // Frayxel 连续失败冷却期间：跳过 SDK 记录，只消费 app semaphore
        bool frayxelAccepted = false;      // worker 已向 SDK submitted 成功：presenter 才调用 retire
        bool presentSemValid = true;       // false：fail-safe submit 失败，presenter 直接等待 appSem 呈现真实帧
        bool useAcquireSemForGen = false;  // fail-safe submit 失败时，生成图直接等 genAcquireSem 呈现归还（不泄漏）
        int reservedCost = 0;              // hook 预定的图像预算（genCount+1）；worker 降级时同步调整
        double intervalSnapNs = 0.0;       // 入队时的应用帧间隔 EMA 快照（presenter 对齐网格用）
        double acqBudgetNs = 6'000'000.0;  // worker 获取生成帧图像的时间预算（ns；按 1ms 片等待驱动释放图像）
    };
    std::mutex workLock;              // 保护 workQ/slotPending
    std::condition_variable workCond;
    std::condition_variable workDrainCond;
    std::deque<std::shared_ptr<Job>> workQ;
    std::mutex jobLock;               // 保护 jobs/inFlight/presenter 状态
    std::condition_variable jobCond;
    std::condition_variable drainCond;
    std::deque<std::shared_ptr<Job>> jobs;
    int inFlight = 0;
    int inFlightCost = 0; // 在途作业占用的 swapchain 图像预算总和（每 job = genCount + 1）
    bool slotBusy[FXRT_SLOT_COUNT]{}; // 由 jobLock 保护：该 slot 是否还有未 retire 的帧
    std::deque<uint32_t> retireQ;     // 由 presenter 线程独占访问：待 retire 的 slot
    std::atomic<int> retirePending{0}; // retireQ 中待 retire 数量（drain 判断用，随 push/erase 更新）
    int retireGen[FXRT_SLOT_COUNT]{}; // 由 presenter 线程独占访问：对应 retireQ 的帧 job.genCount
    std::atomic<int> suspendGenFrames{0};        // Frayxel record 连续失败后暂停生成帧数（hook 递减）
    std::atomic<bool> streamBroken{false};       // submitted 失败 / DEVICE_LOST：SDK stream 不再可用，跳过 SDK 直到交换链销毁
    std::atomic<bool> workerDone{false};         // worker 线程已退出（fxStopThreads 清理顺序判断用）
    int syncFailCount = 0;                       // 同步路径 record 失败累计（sc->mtx 保护）
    int syncSuccessStreak = 0;                   // 同步路径连续成功数（60 次清零失败累计）
    std::atomic<bool> syncStreamBroken{false};   // 同步路径 submitted 失败/DEVICE_LOST：不再调用 SDK，仅透传
    // GPU fence 延迟测量（worker 写 submitNs/递增 seq；presenter 轮询 fence 并更新 EMA/governor）
    std::atomic<uint64_t> gpuSlotSubmitNs[FXRT_SLOT_COUNT]{};
    std::atomic<uint64_t> gpuSlotSeq[FXRT_SLOT_COUNT]{};
    double gpuDelayEmaNs = 0.0;         // presenter 线程独占（fxPollGpuLatency 更新）
    int64_t gpuDelaySamples = 0;
    int gpuGovLateStreak = 0;           // 连续 >1.5×frame 样本数（presenter 线程独占）
    int gpuGovEarlyStreak = 0;          // 连续 <0.75×frame 样本数（presenter 线程独占）
    std::atomic<int> gpuGovStage{0};    // 0=正常, 1=生成约减半, 2=生成约 1/3（hook 读取）
    std::atomic<uint64_t> gpuGovPair{0};// hook 递增生成对计数（保留）
    double govAcc = 0.0;                // governor 生成数比例分配的累计余量（hook 线程独占）
    std::atomic<double> gpuDelayMs{0.0};// 最近 GPU fence 延迟 EMA（ms，stats 读取）
    std::atomic<double> gpuFrameNs{16'666'667.0}; // 当前调度帧周期（ns，hook 更新，presenter 读）
    std::atomic<double> timingFlowMs{0.0};      // 最近一次 timing flow 耗时（ms）
    std::atomic<double> timingFusionPerMs{0.0}; // 每张生成帧 fusion 耗时（ms，已除以 genCount）
    VkResult deferredResult = VK_SUCCESS;
    std::thread worker, presenter;
    std::atomic<bool> stop{false};
    std::chrono::steady_clock::time_point lastArrival{};
    double intervalNs = 0.0;
    uint64_t lastTimestampNs = 0;
    // FRAYXEL_FPS 任意时刻相位调度状态（由 phaseMtx 保护；hook 线程推进）
    std::mutex phaseMtx;
    bool phaseInit = false;
    uint64_t phasePrevEntryNs = 0; // 上一次 present hook 进入时的 steady ns
    double phasePrevHookBlockNs = 0.0; // 上一次 hook 中 drain/acquire/workQ 阻塞耗时（ns），下次 dt 扣除
    uint64_t phaseContentNs = 0;   // 累计内容时间（扣除非正常 hook 阻塞）
    double phaseNextGridNs = 0.0;  // 内容时间轴上的下一个输出网格点
    double phaseAcc = 0.0;         // 累计应补的生成帧数（整数部分为本对生成张数，小数部分为相位余量）
    double phaseEmaNs = 0.0;       // 应用帧间隔 EMA（用于生成数上限的抗抖动基准）
    int phaseEmaSamples = 0;
    bool phasePassthrough = false; // 98%/94% 源帧率直通滞回（保留历史更新，不生成）
    bool minFpsBlocked = false;    // FRAYXEL_MIN_FPS 滞回门控（phaseMtx 保护）
    double phaseTargetNs = 0.0;    // 当前目标周期 1e9/fpsTarget
    uint64_t phaseDropped = 0;     // 因超出上限、抖动/成本预算丢弃的生成帧数（调试）
    uint64_t phaseGridHits = 0;    // 采用连续内容网格时刻的 pair 数（调试）
    uint64_t phaseGridFallbacks = 0; // 回退均匀时刻的 pair 数（调试）
    bool displayWarned = false;
    uint64_t phaseOverdueSeen = 0; // 上一次 plan 见到的 presentOverdue（phaseMtx 保护）
    uint64_t phaseLateDrops = 0;   // 因呈现严重滞后被削减的生成帧数（诊断）
    // presenter 线程独占：deadline 呈现网格（不丢已 acquire 的帧，只对齐 due 时间）
    double presentDueNextNs = 0.0;
    bool presentDueInit = false;
    std::atomic<uint64_t> presentLateSlots{0}; // deadline 网格因迟到跳过的空槽计数（诊断）
    uint64_t presentSoftSkip = 0;       // 落后>2T 时软对齐吸收的槽位（presenter 线程，避免积累大跳）
    uint64_t softAlignCount = 0;        // 软对齐次数（presenter 线程，trace 限频）
    double arrivalHoldNextNs = 0.0;     // arrival-relative 模式的下一输出 due（presenter 线程）
    std::atomic<uint64_t> presentOverdue{0};   // 已排定时刻晚于目标周期 >1.1T 才呈现的帧数（真实呈现滞后反馈）
    double syncDueNextNs = 0.0;    // 同步路径 deadline 网格（由 sc->mtx 保护）
    bool syncDueInit = false;
    double measuredDisplayNs = 0.0; // present fence 完成间隔 EMA（presenter 线程独占，当前只用于 auto displayHz）
    double presentFencePollLastNs = 0.0;
    uint32_t displaySamples = 0;
    std::atomic<int> autoDisplayHz{0};
    int candidateDisplayHz = 0;      // 自动刷新率切换候选（迟滞：需连续多个稳定样本）
    int candidateDisplaySamples = 0;
    bool autoDisplayWarned = false;  // auto 估计不可用提示（仅一次）
    std::vector<char> presentFenceSeen;
    std::atomic<uint32_t> pendingDepth{0}; // presenter pending 队列帧数（提前过载反馈）
    std::atomic<bool> slotPressure{false}; // hook 等不到空闲 Frayxel slot：让 presenter 优先提前呈现以释放 slot
    // 每统计窗口累计的延迟指标（fxUpdateStats 每秒读取并清零，写入 stats 文件）
    std::atomic<uint64_t> latHookBlockSumNs{0}; // hook 内阻塞等待总和（drain/acquire/deadline/present 等）
    std::atomic<uint64_t> latHookFrames{0};     // 已计入延迟指标的 hook 次数
    std::atomic<uint64_t> latJobLatSumNs{0};    // 应用 present 入队到原图呈现的延迟总和
    std::atomic<uint64_t> latJobCount{0};       // 已完成的作业数
    std::atomic<uint64_t> latMaxPending{0};     // 窗口内 presenter pending 队列最大深度
    VkQueue appQueue = VK_NULL_HANDLE;
    // 零生成快路径状态（hook 线程独占；worker 只读取 job.resetBefore）
    int zeroGenStreak = 0;
    bool historyResetPending = false;

};

struct FxLayerGlobal {
    std::shared_mutex mutex;
    // Frayxel 生成的统计：原始/应用帧率与总呈现帧率（供 MangoHud custom_text/exec 或外部脚本读取）
    std::string statsFile;
    // FRAYXEL_LAYER_ENABLE=0 / FRAYXEL_DISABLE=1 时的纯透传映射（不拦截/不创建 Frayxel 资源）
    std::unordered_map<VkInstance, PFN_vkGetInstanceProcAddr> disabledInstGipa;
    std::unordered_map<VkPhysicalDevice, VkInstance> disabledPhysInst;
    std::unordered_map<VkDevice, PFN_vkGetDeviceProcAddr> disabledDevGdpa;
    std::unordered_map<VkInstance, PFN_vkGetInstanceProcAddr> instanceGipa;
    std::unordered_map<VkInstance, bool> instanceProps2;
    std::unordered_map<VkInstance, bool> instanceApi11;
    std::unordered_map<VkInstance, std::vector<std::string>> instanceExtensions;
    std::unordered_map<VkInstance, VkPhysicalDevice> dummyPhys;
    std::unordered_map<VkPhysicalDevice, VkInstance> physInstance;
    std::unordered_map<VkInstance, std::vector<VkPhysicalDevice>> instancePhysList;
    std::unordered_map<VkDevice, FxDevice*> devices;
    std::unordered_map<VkQueue, FxDevice*> queues; // 精确匹配应用/异步队列所属设备（避免无匹配时错用首设备）
    std::unordered_map<VkSwapchainKHR, FxSwapchain*> swapchains;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR layerSurfaceSupport = nullptr;
    std::mutex statsMtx;
    std::chrono::steady_clock::time_point statLast{};
    uint32_t statApp = 0, statOut = 0;
    double statAppFps = 0, statOutFps = 0;
    // 目标 FPS 调度状态（应用帧间隔 EMA）
    std::chrono::steady_clock::time_point fpsLast{};
    int fpsDesiredG = 0;       // 目标 FPS 动态生成数（整数 G，0..maxMult-1）
    int fpsBestG = 0;          // 已验证的最佳 G
    bool fpsInit = false;      // 首个窗口是否已建立基准
    bool fpsLocked = false;    // 到达收益上限（再加生成不提升输出）后锁定
    bool fpsMeasuring = false; // 是否正等待“加一档后”的窗口结果
    double fpsPrevOut = 0.0;   // 测量比较基准（加档前的输出帧率）
    int fpsMultiplier = 0;      // 最近一次选择的实际呈现倍率（1..maxMult）
    uint32_t fpsGenCount = 0;   // 最近一次实际生成的帧数
    FxLayerConfig cfg;
};

static FxDevice* fxLookupQueueDevice(VkQueue q) {
    if (!g_global || !q) return nullptr;
    std::shared_lock<std::shared_mutex> lock(g_global->mutex);
    auto it = g_global->queues.find(q);
    return it == g_global->queues.end() ? nullptr : it->second;
}

static void fxStopThreads(FxSwapchain* sc);
static void fxStartThreads(FxSwapchain* sc);

// ---- FRAYXEL_FPS 帧计划（任意时刻相位调度 / 旧整数控制器 / 固定倍率） ----
// 相位调度（v0.7.5 fxRecordPhasesVulkan）：维护应补帧欠账 phaseAcc += dt/T - 1（T=1e9/targetFps），
// 整数部分 floor(phaseAcc) 作为本对应用帧要插入的生成帧数（每对最多 gmax 张，小数部分作为相位余量留到
// 下一对，因此长期平均生成率正好是 target - app，输出总帧率收敛到目标）；每对内部用均匀时刻
// times[i]=(i+1)/(n+1)（对等分时刻 v0.7.5 会自动复用原固定路径），且一次只算一次光流。
static int fxDisplayHz(const FxSwapchain* sc);

// presenter pending 队列的正常上限：两作业允许的帧数；超过时提前呈现/削减生成数，避免积压与 slot 压力。
static int fxPendingQueueLimit(const FxSwapchain* sc) {
    const FxLayerConfig& c = g_global->cfg;
    const int maxMult = (sc && sc->stream.valid) ? sc->stream.multiplier : c.multiplier;
    const int maxOut = (int)FX_MAX_OUTPUTS;
    const int gmin = std::clamp(c.fpsMinMult, 0, std::min(maxMult - 1, maxOut));
    int gmax = (c.fpsMaxMult > 0) ? std::min(c.fpsMaxMult, maxMult - 1) : (maxMult - 1);
    gmax = std::clamp(gmax, gmin, maxOut);
    return std::max(4, 2 * (gmax + 1));
}

// 源帧间隔 EMA（同步/异步共用）：系统性卡顿钳制到 max(2.5×EMA, 50ms)，>250ms 暂停重置，
// 避免单帧卡顿污染 pacing/hold/min-fps 判断；EMA alpha=0.2 与 Magpie AdaptiveFrameScheduler 一致。
static void fxUpdateSourceInterval(FxSwapchain* sc, const std::chrono::steady_clock::time_point& nowT) {
    if (!sc) return;
    if (sc->lastArrival.time_since_epoch().count() != 0) {
        const double dt = std::chrono::duration<double, std::nano>(nowT - sc->lastArrival).count();
        if (dt > 250'000'000.0) {
            sc->intervalNs = 0.0; // 暂停/长卡顿：重新学习
        } else if (dt > 1000.0 && dt < 1'000'000'000.0) {
            const double ema = sc->intervalNs;
            double sample = dt;
            if (ema > 0.0) sample = std::min(sample, std::max(ema * 2.5, 50'000'000.0));
            sc->intervalNs = (ema <= 0.0) ? dt : (ema * 0.8 + sample * 0.2);
        }
    }
    sc->lastArrival = nowT;
    // GPU governor 的参考帧周期取实际应用帧间隔 EMA（afmf-linux 的 frame_ms_ema），
    // 目标 FPS 模式下它可能远小于实际间隔（如目标 144 / 实际 40-53 fps），固定用目标周期会高估 delay 比例。
    const double tf = sc->intervalNs > 0.0 ? std::clamp(sc->intervalNs, 4'000'000.0, 100'000'000.0)
        : (g_global->cfg.fpsTarget > 0 ? (1e9 / (double)g_global->cfg.fpsTarget) : 16'666'667.0);
    sc->gpuFrameNs.store(tf, std::memory_order_relaxed);
}

struct FxFramePlan {
    int genCount = 0;
    int rate = 2;
    uint32_t outMask = 0;
    bool usePhases = false;
    double holdNs = 0.0;   // schedNs/(genCount+1)：afmf-linux 式均匀铺开间隔（arrival-hold/deadline 用）
    float times[FX_MAX_OUTPUTS] = {};
};
static FxFramePlan fxPlanFrame(FxSwapchain* sc, const std::chrono::steady_clock::time_point& nowT) {
    FxFramePlan p;
    const FxLayerConfig& c = g_global->cfg;
    bool minBlocked = false;
    if (c.minFps > 0.0) {
        std::lock_guard<std::mutex> pl(sc->phaseMtx);
        const double floorPeriod = 1e9 / c.minFps;
        // 与 afmf-linux 对齐：源间隔 <= 0.9*floor（源帧率 >= N/0.9≈1.11N）才解除暂停。
        const double recoverPeriod = floorPeriod * 0.9;
        if (sc->intervalNs > 0.0) {
            if (!sc->minFpsBlocked && sc->intervalNs > floorPeriod) {
                sc->minFpsBlocked = true;
                static std::atomic<uint64_t> mflog{0};
                uint64_t mn = ++mflog;
                if (mn <= 3 || (mn % 240) == 0)
                    FXLOG("FRAYXEL_MIN_FPS=%.1f: source %.2fms > floor %.2fms; pausing generation", c.minFps, sc->intervalNs / 1e6, floorPeriod / 1e6);
            } else if (sc->minFpsBlocked && sc->intervalNs < recoverPeriod) {
                sc->minFpsBlocked = false;
                FXLOG("FRAYXEL_MIN_FPS=%.1f: source %.2fms < recover %.2fms (source >= %.2fx floor); resuming generation",
                      c.minFps, sc->intervalNs / 1e6, recoverPeriod / 1e6, 100.0 * floorPeriod / recoverPeriod);
            }
        }
        minBlocked = sc->minFpsBlocked;
    }
    const int maxMult = sc->stream.valid ? sc->stream.multiplier : c.multiplier;
    if (c.fpsTarget <= 0) {
        if (minBlocked) {
            p.genCount = 0; p.rate = 2; p.outMask = 0u;
            g_global->fpsGenCount = 0; g_global->fpsMultiplier = 1;
            return p;
        }
        p.genCount = maxMult - 1;
        p.rate = p.genCount + 1; if (p.rate < 2) p.rate = 2;
        p.outMask = (p.genCount > 0) ? ((1u << p.genCount) - 1u) : 0u;
        g_global->fpsGenCount = (uint32_t)p.genCount;
        g_global->fpsMultiplier = maxMult;
        return p;
    }
    const int maxOut = (int)FX_MAX_OUTPUTS;
    const int gmin = std::clamp(c.fpsMinMult, 0, std::min(maxMult - 1, maxOut));
    int gmax = (c.fpsMaxMult > 0) ? std::min(c.fpsMaxMult, maxMult - 1) : (maxMult - 1);
    gmax = std::clamp(gmax, gmin, maxOut);
    const bool phases = sc->stream.valid && sc->stream.hasPhases && c.fpsPhases;
    if (!phases) {
        // 旧库/显式禁用：整数倍率控制器选择的 G（0..maxMult-1）
        if (minBlocked) {
            p.genCount = 0; p.rate = 2; p.outMask = 0u;
            g_global->fpsGenCount = 0; g_global->fpsMultiplier = 1;
            return p;
        }
        int g = std::clamp(g_global->fpsDesiredG, gmin, gmax);
        p.genCount = g;
        p.rate = g + 1; if (p.rate < 2) p.rate = 2;
        p.outMask = (g > 0) ? ((1u << g) - 1u) : 0u;
        g_global->fpsGenCount = (uint32_t)g;
        g_global->fpsMultiplier = g + 1;
        return p;
    }
    const uint64_t nowNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(nowT.time_since_epoch()).count();
    const double targetNs = 1e9 / (double)c.fpsTarget;
    double planSchedNs = 0.0;   // 钳制后的本帧调度间隔（跨作用域供 hold 计算）
    int n = 0;
    float chosen[FX_MAX_OUTPUTS] = {};
    double dbgRaw = 0.0, dbgBlock = 0.0, dbgAcc = 0.0;
    uint64_t dbgHits = 0, dbgFallbacks = 0;
    uint32_t dbgQueue = 0;
    bool dbgPass = false;
    {
        std::lock_guard<std::mutex> pl(sc->phaseMtx);
        sc->phaseTargetNs = targetNs;
        const int liveDisplayHz = fxDisplayHz(sc);
        if (!sc->displayWarned && liveDisplayHz > 0) {
            sc->displayWarned = true;
            const int dh = liveDisplayHz, tf = c.fpsTarget;
            if (tf > dh) {
                FXLOG("display %d Hz: FRAYXEL_FPS=%d exceeds display refresh; extra frames will queue/drop", dh, tf);
            } else if (dh % tf != 0) {
                int best = dh, best2 = dh;
                double bestD = 1e30, best2D = 1e30;
                for (int k = 1; k <= dh; ++k) {
                    if (dh % k) continue;
                    int f = dh / k;
                    double dd = (f >= tf) ? (double)(f - tf) : (double)(tf - f);
                    if (dd < bestD) { best2 = best; best2D = bestD; best = f; bestD = dd; }
                    else if (dd < best2D) { best2 = f; best2D = dd; }
                }
                if (best2 == best)
                    FXLOG("display %d Hz: FRAYXEL_FPS=%d does not divide display rate; uniform cadence prefers FRAYXEL_FPS=%d Hz", dh, tf, best);
                else
                    FXLOG("display %d Hz: FRAYXEL_FPS=%d divides display rate unevenly; uniform cadence prefers FRAYXEL_FPS=%d or %d Hz", dh, tf, best, best2);
            }
        }
        if (!sc->phaseInit) {
            sc->phaseInit = true;
            sc->phasePrevEntryNs = nowNs;
            sc->phasePrevHookBlockNs = 0.0;
            sc->phaseContentNs = 0;
            sc->phaseNextGridNs = targetNs;
            sc->phaseAcc = 0.0;
            n = 0;
        } else {
            const uint64_t prevEntry = sc->phasePrevEntryNs;
            const double rawNs = (prevEntry && nowNs > prevEntry) ? (double)(nowNs - prevEntry) : 0.0;
            sc->phasePrevEntryNs = nowNs;
            dbgRaw = rawNs;
            dbgBlock = sc->phasePrevHookBlockNs;
            double renderNs = rawNs - sc->phasePrevHookBlockNs;
            sc->phasePrevHookBlockNs = 0.0;
            if (renderNs < 0.0) renderNs = 0.0;
            // 卡顿处理（参考 Magpie AdaptiveFrameScheduler）：
            // 1) 单次间隔 > max(2.5×EMA, 50ms) 时钳制调度用间隔，避免卡顿后一次性爆发补多帧；
            // 2) 暂停/长间隔 > 250ms 时重置欠账/网格/EMA，等下一张原帧重新开始。
            const double emaBefore = sc->phaseEmaSamples >= 8 ? sc->phaseEmaNs : 0.0;
            const double hitchLimitNs = emaBefore > 0.0 ? std::max(emaBefore * 2.5, 50'000'000.0) : 0.0;
            const bool pause = renderNs > 250'000'000.0;
            const bool hitch = !pause && hitchLimitNs > 0.0 && renderNs > hitchLimitNs;
            double schedNs = hitch ? hitchLimitNs : renderNs;
            planSchedNs = schedNs;
            if (hitch) {
                static std::atomic<uint64_t> hlog{0};
                uint64_t hn = ++hlog;
                if (hn <= 3 || (hn % 240) == 0)
                    FXLOG("scheduler hitch clamp: interval %.2fms -> %.2fms (EMA %.2fms)", renderNs / 1e6, schedNs / 1e6, emaBefore / 1e6);
            }
            const double prevContent = (double)sc->phaseContentNs;
            const double contentNow = prevContent + schedNs;
            const bool reset = (renderNs <= 0.0) || pause || (renderNs > 1'000'000'000.0);
            if (reset) {
                // 暂停/时间跳变：重置欠账与内容网格，不补爆发；同时消费已有 overdue 计数避免陈旧削减
                sc->phaseAcc = 0.0;
                sc->phaseContentNs = (uint64_t)contentNow;
                sc->phaseNextGridNs = contentNow + targetNs;
                sc->phaseOverdueSeen = sc->presentOverdue.load(std::memory_order_relaxed);
                sc->phasePassthrough = false;
                if (pause || renderNs > 1'000'000'000.0) {
                    sc->phaseEmaNs = 0.0;
                    sc->phaseEmaSamples = 0;
                }
                n = 0;
            } else {
                // 应用帧间隔 EMA：只做生成数上限的稳健基准，不参与欠账计算。卡顿帧用钳制后的间隔。
                if (sc->phaseEmaSamples <= 0) sc->phaseEmaNs = schedNs;
                else sc->phaseEmaNs = sc->phaseEmaNs * 0.8 + schedNs * 0.2;
                if (sc->phaseEmaSamples < 1000000) sc->phaseEmaSamples++;
                // 98% / 94% 直通滞回：源帧率接近目标时不再插入偶发生成帧（避免 1/n 拍抖动），
                // 仍按零生成作业更新 Frayxel 历史，退出直通时不会重新预热。gmin>0 时尊重显式下限。
                if (gmin == 0) {
                    if (sc->phasePassthrough) {
                        if (schedNs >= targetNs / 0.94) {
                            sc->phasePassthrough = false;
                            static std::atomic<uint64_t> ptxlog{0};
                            uint64_t pn = ++ptxlog;
                            if (pn <= 3 || (pn % 240) == 0)
                                FXLOG("scheduler passthrough exit: source interval %.2fms >= %.2fms (source < 94%% target)", schedNs / 1e6, targetNs / 0.94 / 1e6);
                        }
                    } else if (schedNs <= targetNs / 0.98) {
                        sc->phasePassthrough = true;
                        static std::atomic<uint64_t> ptnlog{0};
                        uint64_t pn = ++ptnlog;
                        if (pn <= 3 || (pn % 240) == 0)
                            FXLOG("scheduler passthrough enter: source interval %.2fms <= %.2fms (source >= 98%% target); history-only", schedNs / 1e6, targetNs / 0.98 / 1e6);
                    }
                } else {
                    sc->phasePassthrough = false;
                }
                if (sc->phasePassthrough) {
                    sc->phaseAcc = 0.0;
                    sc->phaseContentNs = (uint64_t)contentNow;
                    sc->phaseNextGridNs = contentNow + targetNs;
                    n = 0;
                } else {
                sc->phaseAcc += schedNs / targetNs - 1.0;
                if (sc->phaseAcc < -1.0) sc->phaseAcc = -1.0;
                if (sc->phaseAcc > (double)gmax + 2.0) {
                    const double excess = sc->phaseAcc - (double)gmax;
                    const double drop = std::floor(excess);
                    sc->phaseDropped += (uint64_t)drop;
                    sc->phaseAcc -= drop;
                }
                n = (sc->phaseAcc >= 1.0) ? (int)std::floor(sc->phaseAcc) : 0;
                if (n > gmax) { sc->phaseDropped += (uint64_t)(n - gmax); n = gmax; }
                sc->phaseAcc -= n;
                if (sc->phaseAcc >= 1.0) sc->phaseAcc = 0.999999;

                // 连续内容网格：相位跨 pair 携带；提前收集 (prevContent, contentNow) 内的网格点
                // 容忍有限源帧抖动：FluxScale 的 ON_FRAME_STEPS 为 0.05T 且会重定时源帧，本层不延迟源帧，放宽到 0.15T
                const double eps = targetNs * 0.15;
                double p = sc->phaseNextGridNs;
                double pts[8] = {};
                int cnt = 0;
                bool tooMany = false;
                while (p <= prevContent + eps) p += targetNs; // 真实帧 A 占据其所在网格点
                while (p < contentNow - eps) {
                    if (cnt < (int)(sizeof(pts) / sizeof(pts[0]))) { pts[cnt++] = p; p += targetNs; }
                    else {
                        tooMany = true;
                        double steps = std::floor((contentNow - eps - p) / targetNs) + 1.0;
                        if (steps < 1.0) steps = 1.0;
                        p += steps * targetNs;
                        break;
                    }
                }
                const bool onFrame = (p <= contentNow + eps);
                if (onFrame) p += targetNs;
                sc->phaseNextGridNs = p;
                sc->phaseContentNs = (uint64_t)contentNow;

                // GPU 成本预算（实测 flow + n * 每帧 fusion），超预算时优先丢掉最早的生成帧
                if (c.costBudget > 0.0) {
                    const double flow = sc->timingFlowMs.load(std::memory_order_relaxed);
                    const double fper = sc->timingFusionPerMs.load(std::memory_order_relaxed);
                    if (flow > 0.0 && fper > 0.0) {
                        const double budgetMs = c.costBudget * std::max(schedNs, targetNs) / 1e6;
                        int nBudget = (int)std::floor(std::max(0.0, budgetMs - flow) / fper + 1e-9);
                        if (nBudget < gmin) nBudget = gmin;
                        if (nBudget < n) { sc->phaseDropped += (uint64_t)(n - nBudget); n = nBudget; }
                    }
                }

                // 真实呈现滞后反馈：presenter 呈现已到期的 timed 帧时若晚于 due > 1.1T 才计一次 overdue；
                // 计划器据此削减本轮生成数，避免过载或呈现阻塞时继续超量生成；正常的稀疏输出不计入。
                const uint64_t overdueNow = sc->presentOverdue.load(std::memory_order_relaxed);
                const uint64_t overdueDelta = overdueNow >= sc->phaseOverdueSeen ? (overdueNow - sc->phaseOverdueSeen) : 0;
                sc->phaseOverdueSeen = overdueNow;
                if (overdueDelta > 0 && n > gmin) {
                    const int cut = (int)std::min<uint64_t>(overdueDelta, (uint64_t)(n - gmin));
                    n -= cut;
                    sc->phaseLateDrops += (uint64_t)cut;
                }
                // 提前过载反馈：presenter 待呈现队列深度超过正常两作业阈值时先削减本轮生成数，
                // 避免等到真实呈现滞后 >1.1T 才开始降载（提前减少排队延迟与图像/slot 压力）。
                const uint32_t qDepth = sc->pendingDepth.load(std::memory_order_relaxed);
                const int qLimit = fxPendingQueueLimit(sc);
                if ((int)qDepth > qLimit && n > gmin) {
                    const int cut = std::min(n - gmin, 1 + ((int)qDepth - qLimit - 1) / 4);
                    n -= cut;
                    sc->phaseLateDrops += (uint64_t)cut;
                }

                // 单次应用间隔内最多合理容纳 floor(帧间隔 / 目标周期) 个输出槽；生成帧数不能超过该值
                // （例如 30fps→144fps 时帧间隔 33.3ms 仅 4.8 个槽，n≤4）。否则偶发抖动把 n 推到 5 时，
                // 作业占用 6 张图像（images-1=7 预算下只剩 1 张），下一对应用帧到达（早于该作业 real 呈现）
                // 会被迫削减生成数到 0，反而丢失整对生成帧。
                // 上限基准用 min(renderNs, EMA 间隔)，但 EMA 需积累足够样本且与当前帧同一量级才生效：
                // 避免启动/卡顿恢复阶段的偏小 EMA 把正常帧误判为短间隔而削减生成，同时也能压住
                // 单帧抖动放大出的 n+1（如 30fps→144fps 抖动到 36ms 时 floor(36/6.94)=5 的多余帧）。
                // 卡顿帧 schedNs 被钳到 50ms 时若仍以 schedNs 为准，intervalCap 会放宽到 5 以上，
                // 造成一次生成 5 张并耗尽图像预算；EMA 样本足够后始终用 min(schedNs, EMA) 作为基准。
                double capBasis = schedNs;
                if (sc->phaseEmaSamples >= 16 && sc->phaseEmaNs > 0.0)
                    capBasis = std::min(schedNs, sc->phaseEmaNs);
                const int intervalCap = (int)std::floor(capBasis / targetNs + 1e-6);
                const int cap = std::max(gmin, intervalCap);
                if (n > cap) {
                    sc->phaseDropped += (uint64_t)(n - cap);
                    n = cap;
                }

                const bool gridUsable = (!tooMany && cnt >= n && n > 0);
                if (n > 0) { if (gridUsable) sc->phaseGridHits++; else sc->phaseGridFallbacks++; }
                if (gridUsable) {
                    bool strictly = true;
                    const int off = cnt - n;
                    for (int i = 0; i < n; ++i) {
                        double t = (pts[off + i] - prevContent) / schedNs;
                        if (t <= 1e-6) t = 1e-6;
                        if (t >= 1.0 - 1e-6) t = 1.0 - 1e-6;
                        if (i && t <= chosen[i - 1] + 1e-6) strictly = false;
                        chosen[i] = (float)t;
                    }
                    if (!strictly) for (int i = 0; i < n; ++i) chosen[i] = (float)(i + 1) / (float)(n + 1);
                } else for (int i = 0; i < n; ++i) chosen[i] = (float)(i + 1) / (float)(n + 1);
                } // !phasePassthrough
            }
        }
        dbgQueue = sc->pendingDepth.load(std::memory_order_relaxed);
        if (n < gmin) {
            // 下限约束（FRAYXEL_FPS_MIN_MULT）：用均匀时刻补足到 gmin
            n = std::min(gmin, maxOut);
            for (int i = 0; i < n; ++i) chosen[i] = (float)(i + 1) / (float)(n + 1);
            sc->phaseNextGridNs = (double)sc->phaseContentNs + targetNs;
        }
        if (minBlocked) {
            n = 0;
            sc->phaseAcc = 0.0;
            sc->phaseNextGridNs = (double)sc->phaseContentNs + targetNs;
        }
        dbgPass = sc->phasePassthrough;
    }
    for (int i = 0; i < n && i < FX_MAX_OUTPUTS; ++i) p.times[i] = chosen[i];
    dbgAcc = sc->phaseAcc;
    dbgHits = sc->phaseGridHits;
    dbgFallbacks = sc->phaseGridFallbacks;
    static std::atomic<uint64_t> planDbg{0};
    uint64_t pd = ++planDbg;
    if (g_global->cfg.fpsDebug && (pd <= 10 || pd % 120 == 0)) {
        FXLOG("fpsplan n=%d raw=%.2fms block=%.2fms render=%.2fms acc=%.3f grid=%llu/%llu lateCuts=%llu queue=%u pass=%d minfps=%d", n, dbgRaw / 1e6, dbgBlock / 1e6, (dbgRaw - dbgBlock) / 1e6, dbgAcc,
              (unsigned long long)dbgHits, (unsigned long long)(dbgHits + dbgFallbacks), (unsigned long long)sc->phaseLateDrops, dbgQueue,
              (int)dbgPass, (int)minBlocked);
    }
    p.genCount = n;
    p.usePhases = true;
    p.rate = 2; // 仅占位：phases 调用必须把 input.multiplier/outputMask 置 0
    p.outMask = (n > 0) ? ((1u << n) - 1u) : 0u;
    if (c.pacing) {
        double h = 0.0;
        double baseNs = planSchedNs; // 钳制后的调度间隔（卡顿帧用 hitchLimit，不放大 hold）
        if (baseNs <= 0.0 && c.fpsTarget > 0) baseNs = 1e9 / (double)c.fpsTarget;
        if (baseNs > 0.0) h = baseNs / (double)(n + 1);
        if (h > 0.0) p.holdNs = std::clamp(h, 500'000.0, 40'000'000.0);
    }
    g_global->fpsGenCount = (uint32_t)n;
    g_global->fpsMultiplier = n + 1;
    return p;
}

// FRAYXEL_GPU_GOVERNOR：按 GPU fence 延迟闭环降载（参考 afmf-linux governor）。
// stage0 正常；stage1 每对生成数约减半、stage2 约减到 1/3；按累计余量分配，避免整对跳过造成生成节奏大幅抖动。
// 显式 FRAYXEL_FPS_MIN_MULT 下限优先（genCount<=gmin 不跳过）。
static void fxApplyGpuGovernor(FxSwapchain* sc, FxFramePlan& p) {
    const FxLayerConfig& c = g_global->cfg;
    if (!c.gpuGovernor || !sc || p.genCount <= 0) return;
    const int stage = sc->gpuGovStage.load(std::memory_order_relaxed);
    if (stage <= 0) return;
    const int maxMult = sc->stream.valid ? sc->stream.multiplier : c.multiplier;
    const int gmin = std::clamp(c.fpsMinMult, 0, std::min(maxMult - 1, (int)FX_MAX_OUTPUTS));
    if (p.genCount <= gmin) return;
    sc->gpuGovPair.fetch_add(1, std::memory_order_relaxed);
    const double factor = (stage >= 2) ? (1.0 / 3.0) : 0.5;
    sc->govAcc += (double)p.genCount * factor;
    int newGen = (int)std::floor(sc->govAcc + 1e-6);
    if (newGen < gmin) newGen = gmin;
    if (newGen > p.genCount) newGen = p.genCount;
    sc->govAcc -= (double)std::max(newGen, 0);
    if (sc->govAcc < -2.0) sc->govAcc = -2.0;
    if (newGen >= p.genCount) return;
    p.genCount = newGen;
    p.outMask = (newGen > 0) ? ((1u << newGen) - 1u) : 0u;
    p.rate = newGen + 1; if (p.rate < 2) p.rate = 2;
    if (p.usePhases && newGen > 0) {
        for (int i = 0; i < newGen; ++i) p.times[i] = (float)(i + 1) / (float)(newGen + 1);
    }
    if (newGen == 0) { g_global->fpsGenCount = 0; g_global->fpsMultiplier = 1; }
}

// 记录本次 present hook 中非正常的内部阻塞耗时（drain/acquire/workQ 等待），
// 下次 dt 扣除它以避免“阻塞越快生成以求补帧 -> 生成越多越阻塞”的正反馈，同时保留正常 hook 开销以正确追踪目标 FPS。
static void fxRecordHookBlock(FxSwapchain* sc, double blockNs) {
    if (!sc) return;
    std::lock_guard<std::mutex> pl(sc->phaseMtx);
    sc->phasePrevHookBlockNs = blockNs > 0.0 ? blockNs : 0.0;
}
struct FxHookBlockGuard {
    FxSwapchain* sc;
    double* blockNs;
    FxHookBlockGuard(FxSwapchain* s, double* b) : sc(s), blockNs(b) {}
    ~FxHookBlockGuard() { fxRecordHookBlock(sc, *blockNs); }
};

// 延迟指标累计：hook 阻塞耗时按帧累计；present 作业延迟在呈现原图时累计。
static void fxNoteHookMetrics(FxSwapchain* sc, double blockNs) {
    if (!sc) return;
    if (blockNs > 0.0 && blockNs < 5e8) sc->latHookBlockSumNs.fetch_add((uint64_t)blockNs, std::memory_order_relaxed);
    sc->latHookFrames.fetch_add(1, std::memory_order_relaxed);
}
static void fxNoteJobLatency(FxSwapchain* sc, double latNs) {
    if (!sc || !(latNs > 0.0) || latNs > 5e9) return;
    sc->latJobLatSumNs.fetch_add((uint64_t)latNs, std::memory_order_relaxed);
    sc->latJobCount.fetch_add(1, std::memory_order_relaxed);
}
static void fxSetPendingDepth(FxSwapchain* sc, uint32_t depth) {
    if (!sc) return;
    sc->pendingDepth.store(depth, std::memory_order_relaxed);
    uint64_t mx = sc->latMaxPending.load(std::memory_order_relaxed);
    while ((uint64_t)depth > mx && !sc->latMaxPending.compare_exchange_weak(mx, (uint64_t)depth, std::memory_order_relaxed)) {}
}

// 用 Frayxel 实测 timing 更新 GPU 成本估算（flowMs 一对一次；fusionMs 除以该 job 生成帧数）
static void fxNoteTiming(FxSwapchain* sc, int genCount, const FxRtTiming& tm) {
    if (!sc || genCount <= 0 || !tm.validMask) return;
    if (!(tm.flowMs > 0.0 && tm.flowMs < 1000.0) || !(tm.fusionMs >= 0.0 && tm.fusionMs < 1000.0)) return;
    const double flow = tm.flowMs;
    const double fper = tm.fusionMs / (double)genCount;
    const double oldF = sc->timingFlowMs.load(std::memory_order_relaxed);
    const double oldP = sc->timingFusionPerMs.load(std::memory_order_relaxed);
    if (oldF > 0.0 && oldP > 0.0) {
        sc->timingFlowMs.store(oldF * 0.8 + flow * 0.2, std::memory_order_relaxed);
        sc->timingFusionPerMs.store(oldP * 0.8 + fper * 0.2, std::memory_order_relaxed);
    } else {
        sc->timingFlowMs.store(flow, std::memory_order_relaxed);
        sc->timingFusionPerMs.store(fper, std::memory_order_relaxed);
    }
}

static void fxBarrier(FxDevice* d, VkCommandBuffer cmd, VkImage img,
    VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
    VkPipelineStageFlags sf, VkPipelineStageFlags df) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.image = img; b.oldLayout = from; b.newLayout = to;
    b.srcAccessMask = src; b.dstAccessMask = dst;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    d->cmdPipelineBarrier(cmd, sf, df, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// 同步屏障 2（Vulkan 1.3）：旧枚举映射到 VkPipelineStageFlagBits2 / VkAccessFlagBits2（数值兼容，
// 但要把 2 的新增 stage/access 位用同一调用传入；SF2/DF2 可用 VK_PIPELINE_STAGE_2_* / VK_ACCESS_2_*）。
static void fxBarrier2(FxDevice* d, VkCommandBuffer cmd, VkImage img,
    VkImageLayout from, VkImageLayout to, VkAccessFlags2 src, VkAccessFlags2 dst,
    VkPipelineStageFlags2 sf, VkPipelineStageFlags2 df) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = sf; b.dstStageMask = df;
    b.srcAccessMask = src; b.dstAccessMask = dst;
    b.oldLayout = from; b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1; dep.pImageMemoryBarriers = &b;
    d->cmdPipelineBarrier2(cmd, &dep);
}

// 图像屏障统一入口：d->sync2 为真时走 vkCmdPipelineBarrier2，否则旧式 vkCmdPipelineBarrier。
// 传入的旧式 stage/access 枚举（数值与 2 的对应位一致）直接使用；undefined 布局转换用 TOP_OF_PIPE / 0 访问。
static inline void fxImgBarrier(FxDevice* d, VkCommandBuffer cmd, VkImage img,
    VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
    VkPipelineStageFlags sf, VkPipelineStageFlags df) {
    if (d->sync2 && d->cmdPipelineBarrier2) {
        fxBarrier2(d, cmd, img, from, to, (VkAccessFlags2)src, (VkAccessFlags2)dst,
                   (VkPipelineStageFlags2)sf, (VkPipelineStageFlags2)df);
    } else {
        fxBarrier(d, cmd, img, from, to, src, dst, sf, df);
    }
}

// vkQueueSubmit2 封装：等待 sem 信号量在 waitStage 执行；signal sem；可选 fence。
static inline VkResult fxSubmit2(FxDevice* d, VkQueue q, VkCommandBuffer cmd,
    const VkSemaphore* waits, const VkPipelineStageFlags* waitStages, uint32_t waitCount,
    const VkSemaphore* signals, uint32_t signalCount, VkFence fence) {
    if (d->sync2 && d->queueSubmit2) {
        std::vector<VkSemaphoreSubmitInfo> wi(waitCount);
        for (uint32_t i = 0; i < waitCount; ++i) {
            wi[i].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            wi[i].semaphore = waits[i];
            wi[i].stageMask = (VkPipelineStageFlags2)waitStages[i];
        }
        std::vector<VkSemaphoreSubmitInfo> si2(signalCount);
        for (uint32_t i = 0; i < signalCount; ++i) {
            si2[i].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            si2[i].semaphore = signals[i];
            si2[i].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        }
        VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        ci.commandBuffer = cmd;
        VkSubmitInfo2 s2{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        s2.waitSemaphoreInfoCount = waitCount; s2.pWaitSemaphoreInfos = wi.data();
        s2.commandBufferInfoCount = (cmd != VK_NULL_HANDLE) ? 1 : 0;
        s2.pCommandBufferInfos = (cmd != VK_NULL_HANDLE) ? &ci : nullptr;
        s2.signalSemaphoreInfoCount = signalCount; s2.pSignalSemaphoreInfos = si2.data();
        return d->queueSubmit2(q, 1, &s2, fence);
    }
    std::vector<VkSemaphore> w;
    std::vector<VkPipelineStageFlags> ws;
    std::vector<VkSemaphore> sg;
    if (waitCount && waits) w.assign(waits, waits + waitCount);
    if (waitCount && waitStages) ws.assign(waitStages, waitStages + waitCount);
    if (signalCount && signals) sg.assign(signals, signals + signalCount);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    if (cmd != VK_NULL_HANDLE) { si.commandBufferCount = 1; si.pCommandBuffers = &cmd; }
    si.waitSemaphoreCount = waitCount; si.pWaitSemaphores = w.data(); si.pWaitDstStageMask = ws.data();
    si.signalSemaphoreCount = signalCount; si.pSignalSemaphores = sg.data();
    return d->queueSubmit(q, 1, &si, fence);
}

static VkDeviceMemory fxAllocMem(FxDevice* d, VkMemoryRequirements req, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp{};
    d->getMemoryProperties(d->phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
        if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) {
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize = req.size; ai.memoryTypeIndex = i;
            VkMemoryPriorityAllocateInfoEXT pri{VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT};
            pri.priority = (want & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ? 0.75f : 0.5f;
            if (d->hasMemoryPriority) ai.pNext = &pri;
            VkDeviceMemory m = VK_NULL_HANDLE;
            if (d->allocateMemory(d->device, &ai, nullptr, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
            return m;
        }
    }
    return VK_NULL_HANDLE;
}

static VkImage fxMakeImage(FxDevice* d, VkFormat fmt, uint32_t w, uint32_t h, VkImageUsageFlags usage, VkDeviceMemory& mem) {
    VkImageCreateInfo ic{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ic.imageType = VK_IMAGE_TYPE_2D; ic.format = fmt; ic.extent = {w, h, 1};
    ic.mipLevels = 1; ic.arrayLayers = 1; ic.samples = VK_SAMPLE_COUNT_1_BIT;
    ic.tiling = VK_IMAGE_TILING_OPTIMAL; ic.usage = usage;
    VkImage img = VK_NULL_HANDLE;
    if (d->createImage(d->device, &ic, nullptr, &img) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkMemoryRequirements req{}; d->getImageMemoryRequirements(d->device, img, &req);
    mem = fxAllocMem(d, req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!mem) { d->destroyImage(d->device, img, nullptr); return VK_NULL_HANDLE; }
    if (!d->bindImageMemory || d->bindImageMemory(d->device, img, mem, 0) != VK_SUCCESS) {
        FXLOG("bindImageMemory failed");
        d->destroyImage(d->device, img, nullptr);
        if (d->freeMemory) d->freeMemory(d->device, mem, nullptr);
        mem = VK_NULL_HANDLE;
        return VK_NULL_HANDLE;
    }
    return img;
}

static void fxDestroyStream(FxDevice* d, FxSwapchain* sc) {
    if (!d || !sc) return;
    FxStream& s = sc->stream;
    // 即使 s.valid 仍为 false（fxCreateStream 中途失败），只要已经创建了 Frayxel 流或任何 Vulkan 资源就要清理，
    // 否则 api.create 成功后的部分失败会把 FxRtStreamVk*/图像/信号量全部泄漏。
    if (!s.valid && !s.stream) {
        // 此时也可能已创建部分非流对象（例如 createCommandPool 之前失败不会创建；api.create 成功后才有对象），
        // 但保险起见仍清理下面非空句柄。
    }
    if (s.stream || s.valid) {
        if (d->deviceWaitIdle) d->deviceWaitIdle(d->device);
        fxShimBindDevice(d);
        if (g_fx.ok && s.stream) {
            if (sc) { std::lock_guard<std::mutex> sl(sc->sdkMutex); g_fx.api.destroy(s.stream); }
            else g_fx.api.destroy(s.stream);
        }
    }
    s.stream = nullptr;
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i) {
        if (s.current[i] && d->destroyImage) d->destroyImage(d->device, s.current[i], nullptr);
        if (s.currentMem[i] && d->freeMemory) d->freeMemory(d->device, s.currentMem[i], nullptr);
        s.current[i] = VK_NULL_HANDLE; s.currentMem[i] = VK_NULL_HANDLE;
        s.currentInit[i] = false;
        for (int j = 0; j < FX_MAX_OUTPUTS; ++j) {
            if (s.out[i][j] && d->destroyImage) d->destroyImage(d->device, s.out[i][j], nullptr);
            if (s.outMem[i][j] && d->freeMemory) d->freeMemory(d->device, s.outMem[i][j], nullptr);
            s.out[i][j] = VK_NULL_HANDLE; s.outMem[i][j] = VK_NULL_HANDLE;
            s.outputLayout[i][j] = false;
        }
    }
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i) {
        if (s.pool[i] && d->destroyCommandPool) d->destroyCommandPool(d->device, s.pool[i], nullptr);
        s.pool[i] = VK_NULL_HANDLE; s.cmd[i] = VK_NULL_HANDLE;
        if (s.fence[i] && d->destroyFence) d->destroyFence(d->device, s.fence[i], nullptr);
        s.fence[i] = VK_NULL_HANDLE;
    }
    if (s.dbgImg && d->destroyImage) { d->destroyImage(d->device, s.dbgImg, nullptr); s.dbgImg = VK_NULL_HANDLE; }
    if (s.dbgMem && d->freeMemory) { d->freeMemory(d->device, s.dbgMem, nullptr); s.dbgMem = VK_NULL_HANDLE; }
    s.dbgInit = false;
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i) {
        if (s.appSem[i] && d->destroySemaphore) { d->destroySemaphore(d->device, s.appSem[i], nullptr); s.appSem[i] = VK_NULL_HANDLE; }
    }
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
        for (int j = 0; j < FX_MAX_OUTPUTS + 1; ++j) {
            if (s.presentSem[i][j] && d->destroySemaphore) { d->destroySemaphore(d->device, s.presentSem[i][j], nullptr); s.presentSem[i][j] = VK_NULL_HANDLE; }
        }
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
        for (int j = 0; j < FX_MAX_OUTPUTS; ++j) {
            if (s.genAcquireSem[i][j] && d->destroySemaphore) { d->destroySemaphore(d->device, s.genAcquireSem[i][j], nullptr); s.genAcquireSem[i][j] = VK_NULL_HANDLE; }
        }
    s.valid = false;
    s.blitIn = s.blitOut = false;
    s.hdrColor = 0;
    s.multiplier = 2;
    s.width = s.height = 0;
    s.format = VK_FORMAT_UNDEFINED;
}

static bool fxCreateStream(FxDevice* d, FxSwapchain* sc) {
    FxStream& s = sc->stream;
    if (s.valid) return true;
    auto failStream = [&]() -> bool { fxDestroyStream(d, sc); return false; };
    if (!g_fx.ok && !g_fx.load(g_global->cfg.libPath)) return failStream();
    if (sc->extent.width < 32 || sc->extent.height < 32 || sc->extent.width > 16384 || sc->extent.height > 16384) {
        FXLOG("unsupported extent %ux%u", sc->extent.width, sc->extent.height);
        return failStream();
    }
    VkFormat fxFmt = sc->format;
    switch (sc->format) {
        case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
        case VK_FORMAT_R16G16B16A16_UNORM: case VK_FORMAT_R16G16B16A16_SFLOAT: break;
        case VK_FORMAT_A2R10G10B10_UNORM_PACK32: fxFmt = VK_FORMAT_A2B10G10R10_UNORM_PACK32; break;
        case VK_FORMAT_R8G8B8A8_SRGB: fxFmt = VK_FORMAT_R8G8B8A8_UNORM; break;
        case VK_FORMAT_B8G8R8A8_SRGB: fxFmt = VK_FORMAT_B8G8R8A8_UNORM; break;
        default:
            FXLOG("unsupported swapchain format %d; layer inactive for this swapchain", (int)sc->format);
            return failStream();
    }
    // BGRA8 交换链在库支持且 swapchain 具备 STORAGE 时直接输出 BGRA8（省掉每张生成帧的 RGBA8→BGRA8 blit 与内部 RGBA8 图）
    const bool bgraOut = sc->directOutput && fxFmt == VK_FORMAT_B8G8R8A8_UNORM;
    VkFormat outFmt = bgraOut ? VK_FORMAT_B8G8R8A8_UNORM
                              : (fxFmt == VK_FORMAT_B8G8R8A8_UNORM ? VK_FORMAT_R8G8B8A8_UNORM : fxFmt);
    s.blitIn = (fxFmt != sc->format);
    s.blitOut = (outFmt != sc->format);

    // HDR 编码：v0.7.4 起纯光流支持 scRGB（RGBA16F 线性）与 HDR10 PQ（A2B10G10R10）。
    // 交换链格式与 Frayxel 要求的编码格式一致（或经 blit 转换）时启用；不满足则回退 SDR。
    int colorMode = 0;
    {
        int want = g_global->cfg.color;
        if (want == 3) { // auto：按交换链颜色空间推断（SDR 的 10-bit/RGBA16F 不会被误判为 HDR）
#ifdef VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT
            if (sc->colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT &&
                fxFmt == VK_FORMAT_R16G16B16A16_SFLOAT) want = 1;
            else
#endif
#ifdef VK_COLOR_SPACE_HDR10_ST2084_EXT
            if (sc->colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT &&
                fxFmt == VK_FORMAT_A2B10G10R10_UNORM_PACK32) want = 2;
            else
#endif
                want = 0;
        }
        if (want == 1 && fxFmt != VK_FORMAT_R16G16B16A16_SFLOAT) { FXLOG("HDR scRGB requires RGBA16F swapchain format (%d)", (int)fxFmt); want = 0; }
        if (want == 2 && fxFmt != VK_FORMAT_A2B10G10R10_UNORM_PACK32) { FXLOG("HDR10 PQ requires A2B10G10R10 swapchain format (%d)", (int)fxFmt); want = 0; }
        if (want) {
            FxRtCaps caps{}; caps.structSize = sizeof(caps);
            int cr = -1;
            if (g_fx.api.getCaps) cr = g_fx.api.getCaps(d->phys, d->device, d->queueFamily, &caps);
            uint32_t need = (want == 1) ? FXRT_CAP_SCRGB : FXRT_CAP_HDR10_PQ;
            if (cr != FXRT_OK || !(caps.flags & need)) {
                FXLOG("HDR encoding %d not supported by device (caps=0x%x err=%d)", want, (unsigned)caps.flags, cr);
                want = 0;
            }
        }
        if (want) FXLOG("HDR encoding enabled: %s", want == 1 ? "scRGB (RGBA16F)" : "HDR10 PQ (A2B10G10R10)");
        colorMode = want;
        s.hdrColor = colorMode;
    }

    FxRtConfig cfg{};
    cfg.structSize = sizeof(cfg);
    cfg.algorithm = FXRT_FLOW;
    cfg.shaderVariant = g_global->cfg.performance ? FXRT_PERFORMANCE
                      : (g_global->cfg.balanced ? FXRT_BALANCED : FXRT_STANDARD);
    cfg.options = (g_global->cfg.timing ? FXRT_TIMING : 0) | (g_global->cfg.halfFlow ? FXRT_HALF_FLOW : 0) |
                  (colorMode == 1 ? FXRT_SCRGB : 0) | (colorMode == 2 ? FXRT_HDR10_PQ : 0) |
                  (bgraOut ? FXRT_BGRA_OUTPUT : 0);
    // 显存预算：FRAYXEL_BUDGET_MB>0 时直接使用；否则自动取 VK_EXT_memory_budget 的 heap0 budget 的 1/6（限制 Frayxel 图像预算）。
    uint64_t budgetBytes = 0;
    if (g_global->cfg.budgetMB > 0) budgetBytes = (uint64_t)g_global->cfg.budgetMB * 1024ull * 1024ull;
    else if (d->hasMemBudget && d->props2Available) {
        PFN_vkGetPhysicalDeviceMemoryProperties2 gp2 = nullptr;
        if (d->instanceApi11) gp2 = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(
            d->gipa(d->instance, "vkGetPhysicalDeviceMemoryProperties2"));
        if (!gp2) gp2 = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(
            d->gipa(d->instance, "vkGetPhysicalDeviceMemoryProperties2KHR"));
        if (!gp2 && !d->instanceApi11) gp2 = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties2>(
            d->gipa(d->instance, "vkGetPhysicalDeviceMemoryProperties2"));
        if (gp2) {
            VkPhysicalDeviceMemoryBudgetPropertiesEXT mb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
            VkPhysicalDeviceMemoryProperties2 mp2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            mp2.pNext = &mb;
            gp2(d->phys, &mp2);
            uint64_t best = 0;
            for (uint32_t i = 0; i < mp2.memoryProperties.memoryHeapCount; ++i)
                if (mp2.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                    best = std::max(best, (uint64_t)mb.heapBudget[i]);
            if (best) budgetBytes = best / 6;
        }
    }
    fxShimBindDevice(d);
    int r = g_fx.api.create(d->phys, d->device, d->queueFamily, &cfg, budgetBytes, &s.stream);
    if (budgetBytes) FXLOG("frayxel image budget = %.1f MB", (double)budgetBytes / (1024.0 * 1024.0));
    if (r != FXRT_OK && cfg.shaderVariant == FXRT_BALANCED) {
        // 上游指引：设备不支持平衡档（如缺 R8G8_UNORM 读写）时回退标准档，不直接禁用插帧
        FXLOG("balanced mode unavailable (%d: %s); falling back to standard", r, g_fx.api.lastError());
        cfg.shaderVariant = FXRT_STANDARD;
        cfg.options &= ~(uint32_t)FXRT_HALF_FLOW;
        r = g_fx.api.create(d->phys, d->device, d->queueFamily, &cfg, budgetBytes, &s.stream);
    }
    if (r != FXRT_OK) {
        FXLOG("api.create failed: %d (%s)", r, g_fx.api.lastError());
        s.stream = nullptr;
        return failStream();
    }
    if (s.hdrColor) {
        uint32_t flags = 0, outFlagsH = 0;
        int qr = g_fx.api.queryFormat ? g_fx.api.queryFormat(s.stream, (uint32_t)fxFmt, &flags) : FXRT_UNSUPPORTED;
        int qro = g_fx.api.queryFormat ? g_fx.api.queryFormat(s.stream, (uint32_t)outFmt, &outFlagsH) : FXRT_UNSUPPORTED;
        if (qr != FXRT_OK || !(flags & FX_FORMAT_INPUT) || qro != FXRT_OK || !(outFlagsH & FX_FORMAT_OUTPUT)) {
            FXLOG("HDR format %d rejected by stream (query=%d flags=0x%x, out query=%d flags=0x%x); fallback SDR", (int)fxFmt, qr, flags, qro, outFlagsH);
            g_fx.api.destroy(s.stream); s.stream = nullptr;
            // 回退 SDR 重建
            cfg.options &= ~(uint32_t)(FXRT_SCRGB | FXRT_HDR10_PQ);
            s.hdrColor = 0;
            r = g_fx.api.create(d->phys, d->device, d->queueFamily, &cfg, budgetBytes, &s.stream);
            if (r != FXRT_OK) { FXLOG("api.create retry failed: %d (%s)", r, g_fx.api.lastError()); s.stream = nullptr; return failStream(); }
        }
    }
    if (!s.hdrColor && g_fx.api.queryFormat) {
        // 输入格式与内部输出格式可能不同：BGRA8 交换链在未启用 BGRA_OUTPUT 时，Frayxel 输入为 BGRA8（只需 INPUT），
        // 输出为 RGBA8（需要 INPUT|OUTPUT）。分别查询，避免把 BGRA8 输出能力误套到内部 RGBA8 输出上。
        uint32_t inFlags = 0, outFlags = 0;
        int qrIn = g_fx.api.queryFormat(s.stream, (uint32_t)fxFmt, &inFlags);
        int qrOut = g_fx.api.queryFormat(s.stream, (uint32_t)outFmt, &outFlags);
        const bool inOk = qrIn == FXRT_OK && (inFlags & FX_FORMAT_INPUT);
        const bool outOk = qrOut == FXRT_OK && (outFlags & FX_FORMAT_OUTPUT);
        if (!inOk || !outOk) {
            FXLOG("SDR format %d rejected by stream (in query=%d flags=0x%x, out format %d query=%d flags=0x%x); layer inactive for this swapchain",
                  (int)fxFmt, qrIn, inFlags, (int)outFmt, qrOut, outFlags);
            return failStream();
        }
    }
    s.width = sc->extent.width; s.height = sc->extent.height;
    s.format = fxFmt; s.multiplier = g_global->cfg.multiplier;

    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = d->queueFamily;
    VkCommandBufferAllocateInfo cbai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cbai.commandBufferCount = 1; cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i) {
        if (d->createCommandPool(d->device, &cpci, nullptr, &s.pool[i]) != VK_SUCCESS) return failStream();
        cbai.commandPool = s.pool[i];
        if (d->allocateCommandBuffers(d->device, &cbai, &s.cmd[i]) != VK_SUCCESS) return failStream();
    }
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
        if (d->createFence(d->device, &fci, nullptr, &s.fence[i]) != VK_SUCCESS) return failStream();
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
        if (d->createSemaphore(d->device, &sci, nullptr, &s.appSem[i]) != VK_SUCCESS) return failStream();
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
        for (int j = 0; j < FX_MAX_OUTPUTS + 1; ++j) {
            if (d->createSemaphore(d->device, &sci, nullptr, &s.presentSem[i][j]) != VK_SUCCESS) return failStream();
        }
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
        for (int j = 0; j < FX_MAX_OUTPUTS; ++j) {
            if (d->createSemaphore(d->device, &sci, nullptr, &s.genAcquireSem[i][j]) != VK_SUCCESS) return failStream();
        }

    // 按需分配内部图像，避免无用显存：
    //  - directIn 时 Frayxel 直接读取 swapchain 图像作为输入，不使用 current[]
    //  - directOutput 可用且倍率>1 时生成帧直写 swapchain 图像，不需要内部 out[][]
    //  - 内部 out 只按实际最大输出数 multiplier-1 分配，而不是固定 FX_MAX_OUTPUTS 张
    const bool directInStream = sc->directCurrent && !s.blitIn;
    const bool directOutStream = sc->directOutput && s.multiplier > 1;
    const int outSlots = directOutStream ? 0 : std::min(s.multiplier - 1, (int)FX_MAX_OUTPUTS);
    FXLOG("stream images: current=%s out=%d/slot (%s)", directInStream ? "skip(direct)" : "alloc", outSlots,
          directOutStream ? "direct output" : (s.blitOut ? "internal+blit" : "internal"));
    for (int i = 0; i < FXRT_SLOT_COUNT; ++i) {
        if (!directInStream) {
            s.current[i] = fxMakeImage(d, fxFmt, s.width, s.height,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                s.currentMem[i]);
            if (!s.current[i]) { FXLOG("create current image failed"); return failStream(); }
        }
        for (int j = 0; j < outSlots; ++j) {
            s.out[i][j] = fxMakeImage(d, outFmt, s.width, s.height,
                VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                s.outMem[i][j]);
            if (!s.out[i][j]) { FXLOG("create output image failed"); return failStream(); }
        }
    }
    if (g_global->cfg.debugFrame) {
        auto gpfp = reinterpret_cast<PFN_vkGetPhysicalDeviceFormatProperties>(d->gipa(d->instance, "vkGetPhysicalDeviceFormatProperties"));
        VkFormatProperties fp{};
        if (gpfp) gpfp(d->phys, sc->format, &fp);
        const VkFormatFeatureFlags needDbg = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        if ((fp.optimalTilingFeatures & needDbg) == needDbg && d->cmdClearColorImage) {
            s.dbgImg = fxMakeImage(d, sc->format, 16, 16,
                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, s.dbgMem);
            FXLOG("debug frame marker enabled (color strip + corner square on generated frames)");
        } else {
            FXLOG("debug frame marker unsupported for swapchain format %d", (int)sc->format);
        }
    }
    // v0.7.5 任意时刻插帧能力：caps 带 FXRT_CAP_PHASES 且独立导出 fxRecordPhasesVulkan 可解析
    {
        bool phases = false;
        FxRtCaps pc{}; pc.structSize = sizeof(pc);
        int cr = -1;
        if (g_fx.api.getCaps) cr = g_fx.api.getCaps(d->phys, d->device, d->queueFamily, &pc);
        phases = (cr == FXRT_OK) && (pc.flags & FXRT_CAP_PHASES) && g_fx.recordPhases != nullptr;
        s.hasPhases = phases;
        FXLOG("phase scheduling: caps=0x%x (PHASES=%d BALANCED=%d BGRA=%d) fxRecordPhasesVulkan=%p -> %s",
              (unsigned)pc.flags, (int)((cr == FXRT_OK) && (pc.flags & FXRT_CAP_PHASES)),
              (int)((cr == FXRT_OK) && (pc.flags & FXRT_CAP_BALANCED)), (int)((cr == FXRT_OK) && (pc.flags & FXRT_CAP_BGRA_OUTPUT)),
              (void*)g_fx.recordPhases,
              phases ? "enabled" : "unavailable (integer multiplier controller)");
    }
    s.valid = true;
    FXLOG("stream created %ux%u fmt=%d mult=%d mode=%s perf=%d half=%d hdr=%d phases=%d bgraOut=%d budget=%llu MB imageBytes=%llu",
          s.width, s.height, (int)fxFmt, s.multiplier,
          cfg.shaderVariant == FXRT_BALANCED ? "balanced" : (cfg.shaderVariant == FXRT_PERFORMANCE ? "performance" : "standard"),
          g_global->cfg.performance, g_global->cfg.halfFlow, s.hdrColor,
          (int)s.hasPhases, (int)bgraOut,
          (unsigned long long)(budgetBytes / (1024ull * 1024ull)),
          (unsigned long long)g_fx.api.imageBytes(s.stream));
    return true;
}

// ---- Loader chain hooks ----
static VkResult myCreateInstance(const VkInstanceCreateInfo* info, const VkAllocationCallbacks* alloc, VkInstance* instance);
static VkResult myCreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo* info, const VkAllocationCallbacks* alloc, VkDevice* device);
static void fxPublishInactiveStats();
static VkResult myCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* info, const VkAllocationCallbacks* alloc, VkSwapchainKHR* sc);
static void myDestroySwapchainKHR(VkDevice device, VkSwapchainKHR sc, const VkAllocationCallbacks* alloc);
static VkResult myGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice phys, uint32_t qf, VkSurfaceKHR surf, VkBool32* supported);

static VkResult myCreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo* info, const VkAllocationCallbacks* alloc, VkDevice* device);
static VkResult myCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* info, const VkAllocationCallbacks* alloc, VkSwapchainKHR* sc);
static void myDestroySwapchainKHR(VkDevice device, VkSwapchainKHR sc, const VkAllocationCallbacks* alloc);
static VkResult myQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* info);
static VkResult myAcquireNextImageKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex);
static VkResult myAcquireNextImage2KHR(VkDevice device, const VkAcquireNextImageInfoKHR* pAcquireInfo, uint32_t* pImageIndex);
static VkResult myGetSwapchainImagesKHR(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages);
static VkResult myDeviceWaitIdle(VkDevice device);
static VkResult myQueueWaitIdle(VkQueue queue);
static void myDestroyDevice(VkDevice device, const VkAllocationCallbacks* alloc);
static void myDestroyInstance(VkInstance instance, const VkAllocationCallbacks* alloc);
static PFN_vkVoidFunction myGetInstanceProcAddr(VkInstance instance, const char* name);
static PFN_vkVoidFunction myGetDeviceProcAddr(VkDevice device, const char* name);

static PFN_vkVoidFunction myGetInstanceProcAddr(VkInstance instance, const char* name) {
    if (!name) return nullptr;
    std::string_view n{name};
    if (n == "vkGetInstanceProcAddr") return reinterpret_cast<PFN_vkVoidFunction>(myGetInstanceProcAddr);
    if (n == "vkCreateInstance") return reinterpret_cast<PFN_vkVoidFunction>(myCreateInstance);
    if (!instance) return nullptr;
    const bool enabled = g_global && g_global->cfg.enabled;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    if (!enabled) {
        {
            std::shared_lock<std::shared_mutex> lock(g_global->mutex);
            auto it = g_global->disabledInstGipa.find(instance);
            if (it == g_global->disabledInstGipa.end()) return nullptr;
            gipa = it->second;
        }
        if (n == "vkDestroyInstance") return reinterpret_cast<PFN_vkVoidFunction>(myDestroyInstance);
        if (n == "vkCreateDevice") return reinterpret_cast<PFN_vkVoidFunction>(myCreateDevice);
        if (n == "vkGetDeviceProcAddr") return reinterpret_cast<PFN_vkVoidFunction>(myGetDeviceProcAddr);
        return gipa ? gipa(instance, name) : nullptr;
    }
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->instanceGipa.find(instance);
        if (it == g_global->instanceGipa.end()) return nullptr;
        gipa = it->second;
    }
    if (n == "vkDestroyInstance") return reinterpret_cast<PFN_vkVoidFunction>(myDestroyInstance);
    if (n == "vkCreateDevice") return reinterpret_cast<PFN_vkVoidFunction>(myCreateDevice);
    if (n == "vkGetDeviceProcAddr") return reinterpret_cast<PFN_vkVoidFunction>(myGetDeviceProcAddr);
    if (n == "vkGetPhysicalDeviceSurfaceSupportKHR") return reinterpret_cast<PFN_vkVoidFunction>(myGetPhysicalDeviceSurfaceSupportKHR);
    return gipa ? gipa(instance, name) : nullptr;
}

static PFN_vkVoidFunction myGetDeviceProcAddr(VkDevice device, const char* name) {
    if (!name || !device) return nullptr;
    std::string_view n{name};
    if (n == "vkGetDeviceProcAddr") return reinterpret_cast<PFN_vkVoidFunction>(myGetDeviceProcAddr);
    const bool enabled = g_global && g_global->cfg.enabled;
    if (!enabled) {
        PFN_vkGetDeviceProcAddr gdpa = nullptr;
        {
            std::shared_lock<std::shared_mutex> lock(g_global->mutex);
            auto it = g_global->disabledDevGdpa.find(device);
            if (it != g_global->disabledDevGdpa.end()) gdpa = it->second;
        }
        return gdpa ? gdpa(device, name) : nullptr;
    }
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
    FxDevice* devEntry = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it == g_global->devices.end()) return nullptr;
        gdpa = it->second->gdpa;
        devEntry = it->second;
    }
    if (n == "vkDestroyDevice") return reinterpret_cast<PFN_vkVoidFunction>(myDestroyDevice);
    if (devEntry && !devEntry->createSwapchain) return gdpa ? gdpa(device, name) : nullptr;
    if (n == "vkCreateSwapchainKHR") return reinterpret_cast<PFN_vkVoidFunction>(myCreateSwapchainKHR);
    if (n == "vkDestroySwapchainKHR") return reinterpret_cast<PFN_vkVoidFunction>(myDestroySwapchainKHR);
    if (n == "vkQueuePresentKHR") return reinterpret_cast<PFN_vkVoidFunction>(myQueuePresentKHR);
    if (n == "vkAcquireNextImageKHR") return reinterpret_cast<PFN_vkVoidFunction>(myAcquireNextImageKHR);
    if (n == "vkAcquireNextImage2KHR") return reinterpret_cast<PFN_vkVoidFunction>(myAcquireNextImage2KHR);
    if (n == "vkGetSwapchainImagesKHR") return reinterpret_cast<PFN_vkVoidFunction>(myGetSwapchainImagesKHR);
    if (n == "vkDeviceWaitIdle") return reinterpret_cast<PFN_vkVoidFunction>(myDeviceWaitIdle);
    if (n == "vkQueueWaitIdle") return reinterpret_cast<PFN_vkVoidFunction>(myQueueWaitIdle);
    return gdpa ? gdpa(device, name) : nullptr;
}

static bool fxHasDeviceExtension(const VkDeviceCreateInfo* info, const char* ext) {
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i)
        if (info->ppEnabledExtensionNames && info->ppEnabledExtensionNames[i] && strcmp(info->ppEnabledExtensionNames[i], ext) == 0) return true;
    return false;
}

static VkResult myCreateInstance(const VkInstanceCreateInfo* origInfo, const VkAllocationCallbacks* alloc, VkInstance* instance) {
    const auto* chain = static_cast<const VkLayerInstanceCreateInfo*>(origInfo->pNext);
    while (chain && (chain->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO || chain->function != VK_LAYER_LINK_INFO))
        chain = static_cast<const VkLayerInstanceCreateInfo*>(chain->pNext);
    if (!chain) return VK_ERROR_INITIALIZATION_FAILED;
    VkLayerInstanceLink* layerInfo = chain->u.pLayerInfo;
    if (!layerInfo || !layerInfo->pfnNextGetInstanceProcAddr) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetInstanceProcAddr gipa = layerInfo->pfnNextGetInstanceProcAddr;
    const_cast<VkLayerInstanceCreateInfo*>(chain)->u.pLayerInfo = layerInfo->pNext;

    if (!g_global || !g_global->cfg.enabled) {
        auto nextCreate = reinterpret_cast<PFN_vkCreateInstance>(gipa(VK_NULL_HANDLE, "vkCreateInstance"));
        if (!nextCreate) return VK_ERROR_INITIALIZATION_FAILED;
        VkResult r = nextCreate(origInfo, alloc, instance);
        if (r == VK_SUCCESS && instance && *instance) {
            uint32_t pdCount = 0;
            auto enumPd = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(*instance, "vkEnumeratePhysicalDevices"));
            if (enumPd) {
                VkResult er = enumPd(*instance, &pdCount, nullptr);
                if ((er == VK_SUCCESS || er == VK_INCOMPLETE) && pdCount > 0) {
                    std::vector<VkPhysicalDevice> pds(pdCount);
                    er = enumPd(*instance, &pdCount, pds.data());
                    if (er == VK_SUCCESS || er == VK_INCOMPLETE) {
                        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
                        for (uint32_t i = 0; i < pdCount && i < pds.size(); ++i)
                            g_global->disabledPhysInst[pds[i]] = *instance;
                    }
                }
            }
            std::unique_lock<std::shared_mutex> lock(g_global->mutex);
            g_global->disabledInstGipa[*instance] = gipa;
        }
        return r;
    }

    // 注意：绝不能把本层自己的 VK_LAYER_LINK_INFO 节点从 pNext 链里摘掉或改写 pNext。
    // 这棵树及 VkLayerInstanceCreateInfo 链属于 loader，上一层的 VkLayerInstanceLink 也通过
    // pNext 串成链；现在我们把 chain->u.pLayerInfo 前进到了下一层，必须把 chain 原样留给下一层
    // （如位于我们下方的 MangoHud 等 layer）继续查找并使用。曾经为兼容"全局 vk* trampoline"
    // 摘掉链节点，导致 MangoHud 的 get_instance_chain_info 断言 !"instance chain info not found"。
    // 返回给应用的句柄由 loader 创建：我们拿到的是下一层视角的句柄，传递给下一层 gipa 即可。

    auto* createInstance = reinterpret_cast<PFN_vkCreateInstance>(gipa(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!createInstance) return VK_ERROR_INITIALIZATION_FAILED;

    // 应答 LSFGVKCreateQuery（mangohud-next 握手）；只有应用/上层真的放入查询时才附加 CreateInfo，
    // 避免向不支持该私有协议的实例 pNext 链注入未知结构（Validation VUID-VkInstanceCreateInfo-pNext-pNext）。
    VkInstanceCreateInfo info = *origInfo;
    FxLSFGVKMangoHudInfo mangohudInfo{VK_TRUE, VK_TRUE};
    bool sawPresentQuery = false;
    for (const void* p = info.pNext; p; ) {
        uint32_t st = *reinterpret_cast<const uint32_t*>(p);
        if (st == FX_LSFGVK_TYPE_CREATE_QUERY) {
            sawPresentQuery = true;
            auto* q = const_cast<FxLSFGVKCreateQuery*>(static_cast<const FxLSFGVKCreateQuery*>(p));
            if (q->mangohud_info) *q->mangohud_info = mangohudInfo;
            FXLOG("answered LSFGVKCreateQuery isPresent=1 requiresVsync=1");
        }
        p = *reinterpret_cast<const void* const*>(reinterpret_cast<const char*>(p) + sizeof(void*));
    }
    FxLSFGVKCreateInfo createInfo{};
    if (sawPresentQuery) {
        void* savedNext2 = const_cast<void*>(info.pNext);
        createInfo.sType = FX_LSFGVK_TYPE_CREATE_INFO;
        createInfo.pNext = savedNext2;
        createInfo.mangohud_info = &mangohudInfo;
        info.pNext = &createInfo;
    }

    VkResult res = createInstance(&info, alloc, instance);
    if (res != VK_SUCCESS) return res;

    // 记录 instance 信息
    PFN_vkEnumeratePhysicalDevices enumPhys = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(*instance, "vkEnumeratePhysicalDevices"));
    std::vector<VkPhysicalDevice> physList;
    if (enumPhys) {
        uint32_t n = 0;
        if (enumPhys(*instance, &n, nullptr) == VK_SUCCESS) {
            physList.resize(n);
            if (enumPhys(*instance, &n, physList.data()) != VK_SUCCESS) physList.clear();
        }
    }
    std::vector<std::string> instExts;
    bool api11 = origInfo->pApplicationInfo && origInfo->pApplicationInfo->apiVersion >= VK_API_VERSION_1_1;
    bool props2 = api11;
    for (uint32_t i = 0; i < origInfo->enabledExtensionCount; ++i) {
        if (origInfo->ppEnabledExtensionNames && origInfo->ppEnabledExtensionNames[i]) {
            instExts.emplace_back(origInfo->ppEnabledExtensionNames[i]);
            if (!strcmp(origInfo->ppEnabledExtensionNames[i], VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME)) props2 = true;
        }
    }
    {
        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
        g_global->instanceGipa[*instance] = gipa;
        g_global->instanceProps2[*instance] = props2;
        g_global->instanceApi11[*instance] = api11;
        g_global->instanceExtensions[*instance] = std::move(instExts);
        g_global->layerSurfaceSupport = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(gipa(*instance, "vkGetPhysicalDeviceSurfaceSupportKHR"));
        for (auto pd : physList) g_global->physInstance[pd] = *instance;
        g_global->instancePhysList[*instance] = physList;
    }
    return VK_SUCCESS;
}

static void myDestroyInstance(VkInstance instance, const VkAllocationCallbacks* alloc) {
    if (g_global && !g_global->cfg.enabled) {
        PFN_vkGetInstanceProcAddr gipa = nullptr;
        {
            std::unique_lock<std::shared_mutex> lock(g_global->mutex);
            auto it = g_global->disabledInstGipa.find(instance);
            if (it != g_global->disabledInstGipa.end()) gipa = it->second;
            g_global->disabledInstGipa.erase(instance);
            for (auto it2 = g_global->disabledPhysInst.begin(); it2 != g_global->disabledPhysInst.end(); ) {
                if (it2->second == instance) it2 = g_global->disabledPhysInst.erase(it2); else ++it2;
            }
        }
        auto destroy = gipa ? reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance")) : nullptr;
        if (destroy) destroy(instance, alloc);
        return;
    }
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    {
        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->instanceGipa.find(instance);
        if (it == g_global->instanceGipa.end()) return;
        gipa = it->second;
        for (auto pd : g_global->instancePhysList[instance]) g_global->physInstance.erase(pd);
        g_global->instancePhysList.erase(instance);
        g_global->instanceProps2.erase(instance);
        g_global->instanceApi11.erase(instance);
        g_global->instanceExtensions.erase(instance);
        g_global->instanceGipa.erase(it);
    }
    auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
    if (destroy) destroy(instance, alloc);
}

static VkResult myGetPhysicalDeviceSurfaceSupportKHR(VkPhysicalDevice phys, uint32_t qf, VkSurfaceKHR surf, VkBool32* supported) {
    // 按物理设备所属 instance 精确查询下一层的函数指针（多实例下不能用单一全局 layerSurfaceSupport）
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    VkInstance inst = VK_NULL_HANDLE;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->physInstance.find(phys);
        if (it != g_global->physInstance.end()) {
            inst = it->second;
            auto it2 = g_global->instanceGipa.find(inst);
            if (it2 != g_global->instanceGipa.end()) gipa = it2->second;
        }
    }
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR fn = nullptr;
    if (gipa && inst) fn = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(gipa(inst, "vkGetPhysicalDeviceSurfaceSupportKHR"));
    if (!fn) fn = g_global->layerSurfaceSupport;
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    // 直接返回真正的 surface 支持结果；旧实现会用 graphics 队列位覆盖结果，会错误拒绝非 graphics 但有 present 能力的队列。
    return fn(phys, qf, surf, supported);
}


static VkResult myCreateDevice(VkPhysicalDevice phys, const VkDeviceCreateInfo* origInfo, const VkAllocationCallbacks* alloc, VkDevice* device) {
    const auto* chain = static_cast<const VkLayerDeviceCreateInfo*>(origInfo->pNext);
    while (chain && (chain->sType != VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO || chain->function != VK_LAYER_LINK_INFO))
        chain = static_cast<const VkLayerDeviceCreateInfo*>(chain->pNext);
    if (!chain) return VK_ERROR_INITIALIZATION_FAILED;
    VkLayerDeviceLink* layerInfo = chain->u.pLayerInfo;
    if (!layerInfo || !layerInfo->pfnNextGetDeviceProcAddr) return VK_ERROR_INITIALIZATION_FAILED;
    PFN_vkGetDeviceProcAddr gdpa = layerInfo->pfnNextGetDeviceProcAddr;
    VkLayerDeviceLink* nextLink = layerInfo->pNext;
    const_cast<VkLayerDeviceCreateInfo*>(chain)->u.pLayerInfo = nextLink;

    if (g_global && !g_global->cfg.enabled) {
        VkInstance inst = VK_NULL_HANDLE;
        PFN_vkGetInstanceProcAddr instGipa = nullptr;
        {
            std::shared_lock<std::shared_mutex> lock(g_global->mutex);
            auto itp = g_global->disabledPhysInst.find(phys);
            if (itp != g_global->disabledPhysInst.end()) inst = itp->second;
            if (inst) {
                auto itg = g_global->disabledInstGipa.find(inst);
                if (itg != g_global->disabledInstGipa.end()) instGipa = itg->second;
            }
        }
        auto nextCreate = instGipa ? reinterpret_cast<PFN_vkCreateDevice>(instGipa(inst, "vkCreateDevice")) : nullptr;
        if (!nextCreate) return VK_ERROR_INITIALIZATION_FAILED;
        VkResult r = nextCreate(phys, origInfo, alloc, device);
        if (r == VK_SUCCESS && device && *device) {
            std::unique_lock<std::shared_mutex> lock(g_global->mutex);
            g_global->disabledDevGdpa[*device] = gdpa;
        }
        return r;
    }

    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr instGipa = nullptr;
    bool instanceProps2 = false;
    bool instanceApi11 = false;
    std::vector<std::string> instanceExts;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->physInstance.find(phys);
        if (it != g_global->physInstance.end()) {
            instance = it->second;
            auto it2 = g_global->instanceGipa.find(instance);
            if (it2 != g_global->instanceGipa.end()) instGipa = it2->second;
            auto it3 = g_global->instanceProps2.find(instance);
            if (it3 != g_global->instanceProps2.end()) instanceProps2 = it3->second;
            auto itApi = g_global->instanceApi11.find(instance);
            if (itApi != g_global->instanceApi11.end()) instanceApi11 = itApi->second;
            auto it4 = g_global->instanceExtensions.find(instance);
            if (it4 != g_global->instanceExtensions.end()) instanceExts = it4->second;
        }
    }
    if (!instGipa) return VK_ERROR_INITIALIZATION_FAILED;
    auto createDevice = reinterpret_cast<PFN_vkCreateDevice>(instGipa(instance, "vkCreateDevice"));
    if (!createDevice) return VK_ERROR_INITIALIZATION_FAILED;

    // 给 Frayxel 用的 apiVersion：按物理设备支持的最高版本，但不超过 1.3（必须通过 instance 的 GIPA 调用，不能用全局符号）
    auto getProps = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(instGipa(instance, "vkGetPhysicalDeviceProperties"));
    VkPhysicalDeviceProperties pp{};
    if (getProps) getProps(phys, &pp);
    bool props2Ok = instanceProps2;
    auto instHasExt = [&](const char* e) -> bool {
        for (const auto& x : instanceExts) if (!strcmp(x.c_str(), e)) return true;
        return false;
    };
    PFN_vkGetPhysicalDeviceFeatures2 getF2 = nullptr;
    if (props2Ok) {
        // API 1.0 实例即使启用了 VK_KHR_get_physical_device_properties2，也只能调用 KHR 变体；
        // 直接调用核心 1.1 接口会触发校验错误（UNASSIGNED-API-Version-Violation）。
        if (instanceApi11) {
            getF2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(instGipa(instance, "vkGetPhysicalDeviceFeatures2"));
            if (!getF2) getF2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(instGipa(instance, "vkGetPhysicalDeviceFeatures2KHR"));
        } else {
            getF2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(instGipa(instance, "vkGetPhysicalDeviceFeatures2KHR"));
        }
        if (!getF2) props2Ok = false;
    }
    VkPhysicalDeviceFeatures supportedFeatures{};
    if (getF2) {
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        getF2(phys, &f2);
        supportedFeatures = f2.features;
    } else {
        auto getF = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures>(instGipa(instance, "vkGetPhysicalDeviceFeatures"));
        if (getF) getF(phys, &supportedFeatures);
    }
    bool hasStorageWrite = supportedFeatures.shaderStorageImageWriteWithoutFormat == VK_TRUE;
    bool hasStorageExtended = supportedFeatures.shaderStorageImageExtendedFormats == VK_TRUE;
    // Frayxel 的 storage image 写入依赖 shaderStorageImageWriteWithoutFormat；BGRA8/RGBA16F 等格式还需
    // shaderStorageImageExtendedFormats。把支持的特性位合入应用已有的 Features2 或 pEnabledFeatures，
    // 不能在 Features2 存在时再设置 pEnabledFeatures（Vulkan 规范禁止同时使用）。
    VkPhysicalDeviceFeatures2* appFeatures2 = nullptr;
    for (const VkBaseInStructure* b = reinterpret_cast<const VkBaseInStructure*>(origInfo->pNext); b; b = b->pNext) {
        if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) {
            appFeatures2 = const_cast<VkPhysicalDeviceFeatures2*>(reinterpret_cast<const VkPhysicalDeviceFeatures2*>(b));
            break;
        }
    }
    VkPhysicalDeviceFeatures patchedBaseFeatures{};
    VkPhysicalDeviceFeatures2 ownBaseFeatures2{};
    bool usePatchedBaseFeatures = false;
    bool useOwnBaseFeatures2 = false;
    if (appFeatures2) {
        // 应用已有 Features2：原位补位（Frayxel 必需）；不设置 pEnabledFeatures。
        if (hasStorageWrite) appFeatures2->features.shaderStorageImageWriteWithoutFormat = VK_TRUE;
        if (hasStorageExtended) appFeatures2->features.shaderStorageImageExtendedFormats = VK_TRUE;
    } else if (props2Ok) {
        // 避免 pEnabledFeatures 与 pNext 中的特性结构（Vulkan11/12/13Features、扩展 Features 结构）
        // 同时出现触发 VUID；统一改用自有 VkPhysicalDeviceFeatures2 放在 pNext 链头部。
        ownBaseFeatures2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        ownBaseFeatures2.features = origInfo->pEnabledFeatures ? *origInfo->pEnabledFeatures : VkPhysicalDeviceFeatures{};
        if (hasStorageWrite) ownBaseFeatures2.features.shaderStorageImageWriteWithoutFormat = VK_TRUE;
        if (hasStorageExtended) ownBaseFeatures2.features.shaderStorageImageExtendedFormats = VK_TRUE;
        useOwnBaseFeatures2 = true;
    } else {
        patchedBaseFeatures = origInfo->pEnabledFeatures ? *origInfo->pEnabledFeatures : VkPhysicalDeviceFeatures{};
        if (hasStorageWrite) patchedBaseFeatures.shaderStorageImageWriteWithoutFormat = VK_TRUE;
        if (hasStorageExtended) patchedBaseFeatures.shaderStorageImageExtendedFormats = VK_TRUE;
        usePatchedBaseFeatures = true;
    }
    FXLOG("about to createDevice phys=%p name=%s hasStorageWrite=%d hasStorageExtended=%d props2=%d",
          (void*)phys, pp.deviceName, (int)hasStorageWrite, (int)hasStorageExtended, (int)props2Ok);

    // 异步队列探测：按 AFMF 的做法为 layer 额外请求 1 条 compute 队列（优先 compute-only family；否则带 compute 的
    // family 且应用请求数 < queueCount）。若不可能则稍后回退到 "共享应用队列 + 全局锁" 模式。
    PFN_vkSetDeviceLoaderData setLoaderData = nullptr;
    for (const VkBaseInStructure* b = reinterpret_cast<const VkBaseInStructure*>(origInfo->pNext); b; b = b->pNext) {
        if (b->sType == VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO) {
            auto* lc = reinterpret_cast<const VkLayerDeviceCreateInfo*>(b);
            if (lc->function == VK_LOADER_DATA_CALLBACK) { setLoaderData = lc->u.pfnSetDeviceLoaderData; break; }
        }
    }
    auto qfp = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(instGipa(instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
    uint32_t qfCount = 0; if (!qfp) return VK_ERROR_INITIALIZATION_FAILED;
    qfp(phys, &qfCount, nullptr);
    std::vector<VkQueueFamilyProperties> qfProps(qfCount);
    qfp(phys, &qfCount, qfProps.data());
    struct QReq { uint32_t family; uint32_t count; float priority; };
    std::vector<QReq> appReqs;
    for (uint32_t i = 0; i < origInfo->queueCreateInfoCount && origInfo->pQueueCreateInfos; ++i) {
        const VkDeviceQueueCreateInfo& q = origInfo->pQueueCreateInfos[i];
        float pr = (q.pQueuePriorities && q.queueCount) ? q.pQueuePriorities[0] : 0.0f;
        appReqs.push_back({q.queueFamilyIndex, q.queueCount, pr});
    }
    uint32_t asyncFam = UINT32_MAX;
    uint32_t asyncIdx = 0;
    bool asyncShared = false;
    std::vector<uint32_t> appFamilies;
    for (auto& r : appReqs) if (std::find(appFamilies.begin(), appFamilies.end(), r.family) == appFamilies.end()) appFamilies.push_back(r.family);
    // 异步队列选择：只在应用自己请求过的 graphics+compute 队列族中选择，避免跨队列族共享 swapchain 图像
    // 或选到不能 present 到 surface 的 family。只有该族恰好一个非 protected entry 且还有空余 queue 时
    // 才追加 1 条专属队列（不能改变其他 entry 的 queue 索引）；否则共享应用该族最后一条非 protected queue。
    if (setLoaderData && g_global->cfg.async) {
        uint32_t appGfxFam = UINT32_MAX;
        for (uint32_t fam : appFamilies) {
            if (fam >= qfCount) continue;
            if ((qfProps[fam].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
                (qfProps[fam].queueFlags & VK_QUEUE_COMPUTE_BIT)) { appGfxFam = fam; break; }
        }
        if (appGfxFam != UINT32_MAX) {
            uint32_t requested = 0, unprotected = 0, entries = 0;
            for (auto& r : appReqs) if (r.family == appGfxFam) requested += r.count;
            for (uint32_t k = 0; k < origInfo->queueCreateInfoCount && origInfo->pQueueCreateInfos; ++k) {
                const VkDeviceQueueCreateInfo& q = origInfo->pQueueCreateInfos[k];
                if (q.queueFamilyIndex != appGfxFam) continue;
                ++entries;
                if (!(q.flags & VK_DEVICE_QUEUE_CREATE_PROTECTED_BIT)) unprotected += q.queueCount;
            }
            if (entries == 1 && unprotected > 0 && unprotected == requested &&
                requested < qfProps[appGfxFam].queueCount) {
                asyncFam = appGfxFam;
                asyncIdx = unprotected; // 追加在唯一 entry 的末尾
                asyncShared = false;
            } else if (unprotected > 0) {
                asyncFam = appGfxFam;
                asyncIdx = unprotected - 1;
                asyncShared = true;
            }
        }
    }

    // ---- 查询本机设备支持的可选特性（不改动应用已有扩展/特性，只在缺失时追加） ----
    auto enumExt = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(instGipa(instance, "vkEnumerateDeviceExtensionProperties"));
    bool devHasSync2 = false, devHasFifoLatestKhr = false, devHasFifoLatestExt = false, devHasMemBudget = false;
    bool devHasGlobalPrioKhr = false, devHasMemPrio = false, devHasPresentId2 = false, devHasPresentWait2Ext = false;
    bool devHasSwapMaintKhr = false, devHasSwapMaintExt = false, devHasSwapMaintenance = false;
    if (enumExt) {
        uint32_t ec = 0;
        if (enumExt(phys, nullptr, &ec, nullptr) == VK_SUCCESS && ec) {
            std::vector<VkExtensionProperties> eps(ec);
            if (enumExt(phys, nullptr, &ec, eps.data()) == VK_SUCCESS) {
                for (auto& e : eps) {
                    if (!strcmp(e.extensionName, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME)) devHasSync2 = true;
                    if (!strcmp(e.extensionName, VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME)) devHasFifoLatestKhr = true;
                    if (!strcmp(e.extensionName, VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME)) devHasFifoLatestExt = true;
                    if (!strcmp(e.extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) devHasMemBudget = true;
                    if (!strcmp(e.extensionName, VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME)) devHasGlobalPrioKhr = true;
                    if (!strcmp(e.extensionName, VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME)) devHasMemPrio = true;
                    if (!strcmp(e.extensionName, VK_KHR_PRESENT_ID_2_EXTENSION_NAME)) devHasPresentId2 = true;
                    if (!strcmp(e.extensionName, VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME)) devHasPresentWait2Ext = true;
                    if (!strcmp(e.extensionName, VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) devHasSwapMaintKhr = true;
                    if (!strcmp(e.extensionName, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) devHasSwapMaintExt = true;
                }
            }
        }
    }
    devHasSwapMaintenance = devHasSwapMaintKhr || devHasSwapMaintExt;
    // 追加扩展（若应用未启用）
    std::vector<const char*> extList;
    for (uint32_t i = 0; i < origInfo->enabledExtensionCount; ++i)
        if (origInfo->ppEnabledExtensionNames && origInfo->ppEnabledExtensionNames[i])
            extList.push_back(origInfo->ppEnabledExtensionNames[i]);
    auto addExt = [&](const char* e) {
        if (!e) return;
        for (auto* x : extList) if (!strcmp(x, e)) return;
        extList.push_back(e);
    };
    const bool canProps2Ext = props2Ok && getF2 != nullptr;
    const bool haveSurfaceCaps2 = instHasExt(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
    const bool haveSurfaceMaint1 = instHasExt(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    // 追加设备扩展时必须满足 Vulkan 前置条件：特性结构需要 properties2 可用；present_id2/present_wait2
    // 需要实例启用 VK_KHR_get_surface_capabilities2；swapchain_maintenance1 需要 VK_KHR_surface_maintenance1。
    // 缺失前置条件时跳过我们自己的扩展，而不是产生 VUID-vkCreateDevice-ppEnabledExtensionNames-01387。
    if (canProps2Ext && devHasSync2 && !fxHasDeviceExtension(origInfo, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME))
        addExt(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME);
    if (canProps2Ext && !fxHasDeviceExtension(origInfo, VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) &&
        !fxHasDeviceExtension(origInfo, VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME)) {
        if (devHasFifoLatestKhr) addExt(VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME);
        else if (devHasFifoLatestExt) addExt(VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME);
    }
    if (canProps2Ext && devHasMemBudget && !fxHasDeviceExtension(origInfo, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME))
        addExt(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (canProps2Ext && g_global->cfg.memoryPriority && devHasMemPrio && !fxHasDeviceExtension(origInfo, VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME))
        addExt(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME);
    if (canProps2Ext && g_global->cfg.globalPriority && devHasGlobalPrioKhr &&
        !fxHasDeviceExtension(origInfo, VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME) &&
        !fxHasDeviceExtension(origInfo, VK_EXT_GLOBAL_PRIORITY_EXTENSION_NAME))
        addExt(VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME);
    if (canProps2Ext && haveSurfaceCaps2 && g_global->cfg.presentWait && devHasPresentId2 && !fxHasDeviceExtension(origInfo, VK_KHR_PRESENT_ID_2_EXTENSION_NAME))
        addExt(VK_KHR_PRESENT_ID_2_EXTENSION_NAME);
    if (canProps2Ext && haveSurfaceCaps2 && g_global->cfg.presentWait && devHasPresentWait2Ext && !fxHasDeviceExtension(origInfo, VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME))
        addExt(VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME);
    if (canProps2Ext && haveSurfaceMaint1 && g_global->cfg.swapchainMaint && devHasSwapMaintenance &&
        !fxHasDeviceExtension(origInfo, VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME) &&
        !fxHasDeviceExtension(origInfo, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) {
        if (devHasSwapMaintKhr) addExt(VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
        else if (devHasSwapMaintExt) addExt(VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME);
    }

    // 扫描 pNext 链：已有对应特性结构则沿用（Vulkan13Features 与独立结构不能同时出现）
    auto hasExt = [&](const char* e) {
        for (auto* x : extList) if (!strcmp(x, e)) return true;
        return false;
    };
    bool sync2StructPresent = false, sync2StructValue = false;
    bool fifoStructPresent = false, fifoStructValue = false;
    // 应用可能自己已经启用了这些特性（vkd3d-proton 等）：此时不能重复添加同 sType 的特性结构（非法 pNext 链），
    // 而是沿用应用的取值。
    bool memPrioStructPresent = false, memPrioStructValue = false;
    bool globalPrioStructPresent = false, globalPrioStructValue = false;
    bool presentId2StructPresent = false, presentId2StructValue = false;
    bool presentWait2StructPresent = false, presentWait2StructValue = false;
    bool swapMaintStructPresent = false, swapMaintStructValue = false;
    for (const VkBaseInStructure* b = reinterpret_cast<const VkBaseInStructure*>(origInfo->pNext); b; b = b->pNext) {
        if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES) {
            auto* f = reinterpret_cast<const VkPhysicalDeviceVulkan13Features*>(b);
            sync2StructPresent = true; sync2StructValue = f->synchronization2 == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES ||
                   b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES_KHR) {
            auto* f = reinterpret_cast<const VkPhysicalDeviceSynchronization2Features*>(b);
            sync2StructPresent = true; sync2StructValue = f->synchronization2 == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_MODE_FIFO_LATEST_READY_FEATURES_KHR) {
            auto* f = reinterpret_cast<const VkPhysicalDevicePresentModeFifoLatestReadyFeaturesKHR*>(b);
            fifoStructPresent = true; fifoStructValue = f->presentModeFifoLatestReady == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT) {
            auto* f = reinterpret_cast<const VkPhysicalDeviceMemoryPriorityFeaturesEXT*>(b);
            memPrioStructPresent = true; memPrioStructValue = f->memoryPriority == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GLOBAL_PRIORITY_QUERY_FEATURES) {
            auto* f = reinterpret_cast<const VkPhysicalDeviceGlobalPriorityQueryFeaturesKHR*>(b);
            globalPrioStructPresent = true; globalPrioStructValue = f->globalPriorityQuery == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR) {
            auto* f = reinterpret_cast<const VkPhysicalDevicePresentId2FeaturesKHR*>(b);
            presentId2StructPresent = true; presentId2StructValue = f->presentId2 == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR) {
            auto* f = reinterpret_cast<const VkPhysicalDevicePresentWait2FeaturesKHR*>(b);
            presentWait2StructPresent = true; presentWait2StructValue = f->presentWait2 == VK_TRUE;
        } else if (b->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR) {
            auto* f = reinterpret_cast<const VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR*>(b);
            swapMaintStructPresent = true; swapMaintStructValue = f->swapchainMaintenance1 == VK_TRUE;
        }
    }
    // 查询设备特性支持（用于决定是否把新特性加入 pNext 链）；getF2 仅在 properties2 可用时非空
    PFN_vkGetPhysicalDeviceFeatures2 gpdp2 = getF2;
    VkPhysicalDeviceMemoryPriorityFeaturesEXT qMemPrio{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT};
    VkPhysicalDeviceGlobalPriorityQueryFeaturesKHR qGlobalPrio{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GLOBAL_PRIORITY_QUERY_FEATURES_KHR};
    VkPhysicalDevicePresentId2FeaturesKHR qPresentId2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR};
    VkPhysicalDevicePresentWait2FeaturesKHR qPresentWait2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR};
    VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR qSwapMaint{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR};
    bool supMemPrio = false, supGlobalPrio = false, supPresentId2 = false, supPresentWait2 = false, supSwapMaint = false;
    if (gpdp2) {
        qMemPrio.pNext = &qGlobalPrio; qGlobalPrio.pNext = &qPresentId2; qPresentId2.pNext = &qPresentWait2; qPresentWait2.pNext = &qSwapMaint;
        VkPhysicalDeviceFeatures2 f2q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2}; f2q.pNext = &qMemPrio;
        gpdp2(phys, &f2q);
        supMemPrio = qMemPrio.memoryPriority == VK_TRUE;
        supGlobalPrio = qGlobalPrio.globalPriorityQuery == VK_TRUE;
        supPresentId2 = qPresentId2.presentId2 == VK_TRUE;
        supPresentWait2 = qPresentWait2.presentWait2 == VK_TRUE;
        supSwapMaint = qSwapMaint.swapchainMaintenance1 == VK_TRUE;
    }
    VkPhysicalDeviceMemoryPriorityFeaturesEXT ownMemPrio{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT};
    ownMemPrio.memoryPriority = VK_TRUE;
    VkPhysicalDeviceGlobalPriorityQueryFeaturesKHR ownGlobalPrio{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GLOBAL_PRIORITY_QUERY_FEATURES_KHR};
    ownGlobalPrio.globalPriorityQuery = VK_TRUE;
    VkPhysicalDevicePresentId2FeaturesKHR ownPresentId2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_2_FEATURES_KHR};
    ownPresentId2.presentId2 = VK_TRUE;
    VkPhysicalDevicePresentWait2FeaturesKHR ownPresentWait2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR};
    ownPresentWait2.presentWait2 = VK_TRUE;
    VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR ownSwapMaint{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR};
    ownSwapMaint.swapchainMaintenance1 = VK_TRUE;
    bool useMemPrio = false, useGlobalPrio = false, usePresentId2 = false, usePresentWait2 = false, useSwapMaint = false;
    VkPhysicalDeviceSynchronization2Features ownSync2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES};
    ownSync2.synchronization2 = VK_TRUE;
    VkPhysicalDevicePresentModeFifoLatestReadyFeaturesKHR ownFifo{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_MODE_FIFO_LATEST_READY_FEATURES_KHR};
    ownFifo.presentModeFifoLatestReady = VK_TRUE;
    void* featureChain = const_cast<void*>(origInfo->pNext);
    bool useSync2 = false, useFifo = false;
    if (g_global->cfg.sync2 && devHasSync2 && hasExt(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME)) {
        if (sync2StructPresent) { useSync2 = sync2StructValue; }
        else { ownSync2.pNext = featureChain; featureChain = &ownSync2; useSync2 = true; }
    }
    if (fxFifoLatestWanted(g_global->cfg)) {
        bool fifoExtOn = (hasExt(VK_KHR_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) && devHasFifoLatestKhr) ||
                         (hasExt(VK_EXT_PRESENT_MODE_FIFO_LATEST_READY_EXTENSION_NAME) && devHasFifoLatestExt);
        if (fifoExtOn) {
            if (fifoStructPresent) { useFifo = fifoStructValue; }
            else { ownFifo.pNext = featureChain; featureChain = &ownFifo; useFifo = true; }
        }
    }
    if (g_global->cfg.memoryPriority && devHasMemPrio && hasExt(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME) && supMemPrio) {
        if (memPrioStructPresent) { useMemPrio = memPrioStructValue; }
        else { ownMemPrio.pNext = featureChain; featureChain = &ownMemPrio; useMemPrio = true; }
    }
    if (g_global->cfg.globalPriority && devHasGlobalPrioKhr && hasExt(VK_KHR_GLOBAL_PRIORITY_EXTENSION_NAME) && supGlobalPrio) {
        if (globalPrioStructPresent) { useGlobalPrio = globalPrioStructValue; }
        else { ownGlobalPrio.pNext = featureChain; featureChain = &ownGlobalPrio; useGlobalPrio = true; }
    }
    if (g_global->cfg.swapchainMaint && devHasSwapMaintenance &&
        (hasExt(VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME) || hasExt(VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME)) && supSwapMaint) {
        if (swapMaintStructPresent) { useSwapMaint = swapMaintStructValue; }
        else { ownSwapMaint.pNext = featureChain; featureChain = &ownSwapMaint; useSwapMaint = true; }
    }
    if (g_global->cfg.presentWait && devHasPresentId2 && hasExt(VK_KHR_PRESENT_ID_2_EXTENSION_NAME) && supPresentId2) {
        if (presentId2StructPresent) { usePresentId2 = presentId2StructValue; }
        else { ownPresentId2.pNext = featureChain; featureChain = &ownPresentId2; usePresentId2 = true; }
    }
    if (g_global->cfg.presentWait && devHasPresentWait2Ext && hasExt(VK_KHR_PRESENT_WAIT_2_EXTENSION_NAME) && supPresentWait2) {
        if (presentWait2StructPresent) { usePresentWait2 = presentWait2StructValue; }
        else { ownPresentWait2.pNext = featureChain; featureChain = &ownPresentWait2; usePresentWait2 = true; }
    }

    // 构造带额外队列的 VkDeviceCreateInfo（若需追加）
    std::vector<VkDeviceQueueCreateInfo> qcis;
    std::vector<std::vector<float>> qprios;
    if (useOwnBaseFeatures2) {
        ownBaseFeatures2.pNext = featureChain;
        featureChain = &ownBaseFeatures2;
    }
    VkDeviceCreateInfo patchedInfo = *origInfo;
    if (usePatchedBaseFeatures) patchedInfo.pEnabledFeatures = &patchedBaseFeatures;
    VkDeviceQueueGlobalPriorityCreateInfoKHR qgprio{};
    int qgprioEntry = -1;
    if (extList.size() != origInfo->enabledExtensionCount) {
        patchedInfo.enabledExtensionCount = (uint32_t)extList.size();
        patchedInfo.ppEnabledExtensionNames = extList.data();
    }
    if (featureChain != origInfo->pNext) patchedInfo.pNext = featureChain;
    if (asyncFam != UINT32_MAX && !asyncShared && setLoaderData) {
        qcis.reserve(origInfo->queueCreateInfoCount + 1);
        qprios.resize(origInfo->queueCreateInfoCount + 1);
        bool merged = false;
        for (uint32_t i = 0; i < origInfo->queueCreateInfoCount; ++i) {
            const VkDeviceQueueCreateInfo& q = origInfo->pQueueCreateInfos[i];
            qcis.push_back(q);
            // 保留应用原有的 pQueuePriorities；不能覆盖应用优先级
            if (q.pQueuePriorities && q.queueCount) qprios[i].assign(q.pQueuePriorities, q.pQueuePriorities + q.queueCount);
            else qprios[i].assign(q.queueCount, 1.0f);
            if (q.queueFamilyIndex == asyncFam && !(q.flags & VK_DEVICE_QUEUE_CREATE_PROTECTED_BIT) && !merged) {
                // 同一 family 至多一个非 protected entry：把我们的 queue 并入应用的 entry（AFMF 的 afmf_queues_with_extra）
                asyncIdx = q.queueCount;
                qprios[i].push_back(1.0f); // 仅新增队列优先级为 1.0
                qcis.back().queueCount = q.queueCount + 1;
                merged = true;
            }
            qcis.back().pQueuePriorities = qprios[i].data();
        }
        if (!merged) {
            VkDeviceQueueCreateInfo nq{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
            nq.queueFamilyIndex = asyncFam;
            nq.queueCount = 1;
            asyncIdx = 0;
            qprios[origInfo->queueCreateInfoCount].assign(1, 1.0f);
            nq.pQueuePriorities = qprios[origInfo->queueCreateInfoCount].data();
            qcis.push_back(nq);
        }
        // 高优先级队列（VK_KHR_global_priority）：仅对独立的额外队列 entry（未合并进应用 entry 时）设置，
        // 避免改变应用自身队列的优先级；合并时驱动会以 entry 的 pNext 对所有 queue 生效，可能影响应用，
        // 所以仅在新建的 entry 上设置。注意该结构需在 createDevice 期间保持存活（qgprio 在外层声明）。
        if (useGlobalPrio && !merged) {
            qgprio.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO_KHR;
            qgprio.globalPriority = VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR;
            if (qcis.size() >= 1) { qcis.back().pNext = &qgprio; qgprioEntry = (int)qcis.size() - 1; }
        }
        patchedInfo.queueCreateInfoCount = (uint32_t)qcis.size();
        patchedInfo.pQueueCreateInfos = qcis.data();
    }

    bool usedPatchedExtensionList = (patchedInfo.ppEnabledExtensionNames != origInfo->ppEnabledExtensionNames);
    VkResult res = createDevice(phys, &patchedInfo, alloc, device);
    if (res != VK_SUCCESS && patchedInfo.pNext != origInfo->pNext) {
        // 先去掉我们追加的特性结构重试（保留额外队列）；同时清除仅属于该特性结构的 qgprio 指针，
        // 避免在特性被关闭后仍对额外队列请求 VK_QUEUE_GLOBAL_PRIORITY_HIGH_KHR。
        patchedInfo.pNext = origInfo->pNext;
        if (qgprioEntry >= 0 && qgprioEntry < (int)qcis.size()) qcis[qgprioEntry].pNext = nullptr;
        useSync2 = false; useFifo = false; useMemPrio = false; useGlobalPrio = false; usePresentId2 = false; usePresentWait2 = false; useSwapMaint = false;
        res = createDevice(phys, &patchedInfo, alloc, device);
    }
    if (res != VK_SUCCESS) {
        // 任何 patch（扩展列表/特性结构/额外队列）都失败：最后用应用原始请求重试，退回共享/同步/仅应用扩展。
        const_cast<VkLayerDeviceCreateInfo*>(chain)->u.pLayerInfo = nextLink;
        asyncFam = UINT32_MAX; asyncIdx = 0; asyncShared = false;
        useSync2 = false; useFifo = false; useMemPrio = false; useGlobalPrio = false; usePresentId2 = false; usePresentWait2 = false; useSwapMaint = false;
        usedPatchedExtensionList = false;
        res = createDevice(phys, origInfo, alloc, device);
    }
    if (res != VK_SUCCESS) return res;

    if (fxHasDeviceExtension(origInfo, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        auto* d = new FxDevice();
        d->device = *device; d->phys = phys; d->instance = instance;
        d->gipa = instGipa; d->gdpa = gdpa;
        auto gpd = [&](const char* n) { return gdpa(*device, n); };
        d->destroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(gpd("vkDestroyDevice"));
        d->createSwapchain = reinterpret_cast<PFN_vkCreateSwapchainKHR>(gpd("vkCreateSwapchainKHR"));
        d->destroySwapchain = reinterpret_cast<PFN_vkDestroySwapchainKHR>(gpd("vkDestroySwapchainKHR"));
        d->presentKHR = reinterpret_cast<PFN_vkQueuePresentKHR>(gpd("vkQueuePresentKHR"));
        d->getSwapchainImages = reinterpret_cast<PFN_vkGetSwapchainImagesKHR>(gpd("vkGetSwapchainImagesKHR"));
        d->acquireNextImage = reinterpret_cast<PFN_vkAcquireNextImageKHR>(gpd("vkAcquireNextImageKHR"));
        d->acquireNextImage2 = reinterpret_cast<PFN_vkAcquireNextImage2KHR>(gpd("vkAcquireNextImage2KHR"));
        d->createCommandPool = reinterpret_cast<PFN_vkCreateCommandPool>(gpd("vkCreateCommandPool"));
        d->destroyCommandPool = reinterpret_cast<PFN_vkDestroyCommandPool>(gpd("vkDestroyCommandPool"));
        d->allocateCommandBuffers = reinterpret_cast<PFN_vkAllocateCommandBuffers>(gpd("vkAllocateCommandBuffers"));
        d->createFence = reinterpret_cast<PFN_vkCreateFence>(gpd("vkCreateFence"));
        d->destroyFence = reinterpret_cast<PFN_vkDestroyFence>(gpd("vkDestroyFence"));
        d->waitForFences = reinterpret_cast<PFN_vkWaitForFences>(gpd("vkWaitForFences"));
        d->createSemaphore = reinterpret_cast<PFN_vkCreateSemaphore>(gpd("vkCreateSemaphore"));
        d->destroySemaphore = reinterpret_cast<PFN_vkDestroySemaphore>(gpd("vkDestroySemaphore"));
        d->createImage = reinterpret_cast<PFN_vkCreateImage>(gpd("vkCreateImage"));
        d->destroyImage = reinterpret_cast<PFN_vkDestroyImage>(gpd("vkDestroyImage"));
        d->getImageMemoryRequirements = reinterpret_cast<PFN_vkGetImageMemoryRequirements>(gpd("vkGetImageMemoryRequirements"));
        d->allocateMemory = reinterpret_cast<PFN_vkAllocateMemory>(gpd("vkAllocateMemory"));
        d->freeMemory = reinterpret_cast<PFN_vkFreeMemory>(gpd("vkFreeMemory"));
        d->bindImageMemory = reinterpret_cast<PFN_vkBindImageMemory>(gpd("vkBindImageMemory"));
        d->getBufferMemoryRequirements = reinterpret_cast<PFN_vkGetBufferMemoryRequirements>(gpd("vkGetBufferMemoryRequirements"));
        d->createBuffer = reinterpret_cast<PFN_vkCreateBuffer>(gpd("vkCreateBuffer"));
        d->destroyBuffer = reinterpret_cast<PFN_vkDestroyBuffer>(gpd("vkDestroyBuffer"));
        d->bindBufferMemory = reinterpret_cast<PFN_vkBindBufferMemory>(gpd("vkBindBufferMemory"));
        d->queueSubmit = reinterpret_cast<PFN_vkQueueSubmit>(gpd("vkQueueSubmit"));
        d->cmdPipelineBarrier = reinterpret_cast<PFN_vkCmdPipelineBarrier>(gpd("vkCmdPipelineBarrier"));
        d->queueSubmit2 = reinterpret_cast<PFN_vkQueueSubmit2>(gpd("vkQueueSubmit2"));
        d->cmdPipelineBarrier2 = reinterpret_cast<PFN_vkCmdPipelineBarrier2>(gpd("vkCmdPipelineBarrier2"));
        d->sync2 = useSync2 && d->queueSubmit2 && d->cmdPipelineBarrier2;
        d->props2Available = props2Ok;
        d->instanceApi11 = instanceApi11;
        d->hasSurfaceCaps2Ext = haveSurfaceCaps2;
        d->hasSurfaceMaint1Ext = haveSurfaceMaint1;
        d->hasFifoLatestReady = useFifo;
        d->hasMemBudget = devHasMemBudget && (usedPatchedExtensionList ? hasExt(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)
                                                                      : fxHasDeviceExtension(origInfo, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME));
        d->hasMemoryPriority = useMemPrio && (hasExt(VK_EXT_MEMORY_PRIORITY_EXTENSION_NAME));
        d->hasGlobalPriority = useGlobalPrio;
        d->hasPresentWait2 = usePresentId2 && usePresentWait2;
        d->hasSwapchainMaint = useSwapMaint;
        FXLOG("device features: sync2=%d fifoLatestReady=%d memoryBudget=%d memoryPriority=%d globalPriority=%d presentWait2=%d swapMaint=%d (%s)",
              (int)d->sync2, (int)d->hasFifoLatestReady, (int)d->hasMemBudget, (int)d->hasMemoryPriority,
              (int)d->hasGlobalPriority, (int)d->hasPresentWait2, (int)d->hasSwapchainMaint, pp.deviceName);
        d->cmdCopyImage = reinterpret_cast<PFN_vkCmdCopyImage>(gpd("vkCmdCopyImage"));
        d->cmdBlitImage = reinterpret_cast<PFN_vkCmdBlitImage>(gpd("vkCmdBlitImage"));
        d->cmdClearColorImage = reinterpret_cast<PFN_vkCmdClearColorImage>(gpd("vkCmdClearColorImage"));
        d->beginCommandBuffer = reinterpret_cast<PFN_vkBeginCommandBuffer>(gpd("vkBeginCommandBuffer"));
        d->endCommandBuffer = reinterpret_cast<PFN_vkEndCommandBuffer>(gpd("vkEndCommandBuffer"));
        d->deviceWaitIdle = reinterpret_cast<PFN_vkDeviceWaitIdle>(gpd("vkDeviceWaitIdle"));
        d->resetCommandPool = reinterpret_cast<PFN_vkResetCommandPool>(gpd("vkResetCommandPool"));
        d->queueWaitIdle = reinterpret_cast<PFN_vkQueueWaitIdle>(gpd("vkQueueWaitIdle"));
        d->resetFences = reinterpret_cast<PFN_vkResetFences>(gpd("vkResetFences"));
        d->getDeviceQueue = reinterpret_cast<PFN_vkGetDeviceQueue>(gpd("vkGetDeviceQueue"));
        d->setLoaderData = setLoaderData;
        auto getMemProps = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(instGipa(instance, "vkGetPhysicalDeviceMemoryProperties"));
        d->getMemoryProperties = getMemProps;
        auto getQfp = reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(instGipa(instance, "vkGetPhysicalDeviceQueueFamilyProperties"));
        d->getQueueFamilyProps = getQfp;
        d->getQueueFamilyProps = getQfp;
        // 找 graphics+compute 队列族：优先应用请求过的族，尽量与应用的呈现队列同族
        uint32_t n = 0; getQfp(phys, &n, nullptr);
        std::vector<VkQueueFamilyProperties> qfs(n);
        getQfp(phys, &n, qfs.data());
        for (auto& fam : appFamilies) {
            if (fam < n && (qfs[fam].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qfs[fam].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
                d->queueFamily = fam; break;
            }
        }
        if (d->queueFamily == UINT32_MAX) {
            for (uint32_t i = 0; i < n; ++i) {
                if (qfs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                    if (qfs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { d->queueFamily = i; break; }
                    if (d->queueFamily == UINT32_MAX) d->queueFamily = i;
                }
            }
        }
        // 异步队列：额外请求的 queue 在 family 中的 index = asyncIdx；shared 时是应用最后一条 queue
        d->asyncFamily = asyncFam;
        d->asyncIndex = asyncIdx;
        d->asyncShared = asyncShared;
        d->appFamilies = appFamilies;
        if (asyncFam != UINT32_MAX && d->getDeviceQueue) {
            uint32_t qi = asyncShared ? (asyncIdx) : asyncIdx;
            d->getDeviceQueue(d->device, asyncFam, qi, &d->asyncQueue);
            if (!d->asyncQueue) { d->asyncShared = true; }
        }
        if (asyncFam != UINT32_MAX && setLoaderData && d->asyncQueue) {
            if (setLoaderData(d->device, d->asyncQueue) != VK_SUCCESS) d->asyncQueue = VK_NULL_HANDLE;
        }
        FXLOG("async queue: family=%u index=%u queue=%p shared=%d setLoaderData=%d (app family=%u)",
              d->asyncFamily, d->asyncIndex, (void*)d->asyncQueue, (int)d->asyncShared, (int)(setLoaderData != nullptr), d->queueFamily);
        // 注意：默认把 Frayxel 的 record/queue 使用的 family 设为 asyncFamily（若可用），
        // 方便命令缓冲和队列一致；当 asyncShared 时同应用 family。
        if (asyncFam != UINT32_MAX) d->queueFamily = asyncFam;
        // shim 注册提前到设备创建时（一次设备一次注册），使 swapchain 创建前即可使用物理设备级查询（如 getCaps）；
        // 旧的重复注册在每次 fxCreateStream 都分配新 Dispatch，这里一并消除。
        std::vector<VkQueue> appQs;
        if (d->getDeviceQueue && origInfo->pQueueCreateInfos) {
            for (uint32_t qi = 0; qi < origInfo->queueCreateInfoCount; ++qi) {
                const VkDeviceQueueCreateInfo& qci = origInfo->pQueueCreateInfos[qi];
                for (uint32_t k = 0; k < qci.queueCount; ++k) {
                    VkQueue q = VK_NULL_HANDLE;
                    d->getDeviceQueue(d->device, qci.queueFamilyIndex, k, &q);
                    if (q) { appQs.push_back(q); d->queueFamilies[q] = qci.queueFamilyIndex; if (!d->queue) d->queue = q; }
                }
            }
        }
        if (d->asyncQueue && asyncFam != UINT32_MAX) d->queueFamilies[d->asyncQueue] = asyncFam;
        fxLayerShimRegister(d->instance, d->phys, d->device, d->gipa, d->gdpa);
        {
            std::unique_lock<std::shared_mutex> lock(g_global->mutex);
            g_global->devices[*device] = d;
            for (auto q : appQs) if (q) g_global->queues[q] = d;
            if (d->asyncQueue) g_global->queues[d->asyncQueue] = d;
        }
        FXLOG("hooked device phys=%p name=%s api=%u.%u.%u", (void*)phys, pp.deviceName, VK_VERSION_MAJOR(pp.apiVersion), VK_VERSION_MINOR(pp.apiVersion), VK_VERSION_PATCH(pp.apiVersion));
        FXLOG("hooked device, using queue family %u", d->queueFamily);
    } else {
        FXLOG("device without VK_KHR_swapchain; passthrough");
        // 仍然记录以便 destroy/Idle 及队列映射（该设备不拦截 swapchain/present 命令）
        auto* d = new FxDevice();
        d->device = *device; d->phys = phys; d->instance = instance;
        d->gipa = instGipa; d->gdpa = gdpa;
        d->destroyDevice = reinterpret_cast<PFN_vkDestroyDevice>(gdpa(*device, "vkDestroyDevice"));
        d->getDeviceQueue = reinterpret_cast<PFN_vkGetDeviceQueue>(gdpa(*device, "vkGetDeviceQueue"));
        d->queueWaitIdle = reinterpret_cast<PFN_vkQueueWaitIdle>(gdpa(*device, "vkQueueWaitIdle"));
        d->deviceWaitIdle = reinterpret_cast<PFN_vkDeviceWaitIdle>(gdpa(*device, "vkDeviceWaitIdle"));
        d->queueFamily = UINT32_MAX;
        std::vector<VkQueue> appQs;
        if (d->getDeviceQueue && origInfo->pQueueCreateInfos) {
            for (uint32_t qi = 0; qi < origInfo->queueCreateInfoCount; ++qi) {
                const VkDeviceQueueCreateInfo& qci = origInfo->pQueueCreateInfos[qi];
                for (uint32_t k = 0; k < qci.queueCount; ++k) {
                    VkQueue q = VK_NULL_HANDLE;
                    d->getDeviceQueue(d->device, qci.queueFamilyIndex, k, &q);
                    if (q) { appQs.push_back(q); d->queueFamilies[q] = qci.queueFamilyIndex; if (!d->queue) d->queue = q; }
                }
            }
        }
        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
        g_global->devices[*device] = d;
        for (auto q : appQs) if (q) g_global->queues[q] = d;
    }
    return VK_SUCCESS;
}

static void myDestroyDevice(VkDevice device, const VkAllocationCallbacks* alloc) {
    FxDevice* d = nullptr;
    std::vector<FxSwapchain*> staleSwapchains;
    {
        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it == g_global->devices.end()) return;
        d = it->second;
        g_global->devices.erase(it);
        for (auto qt = g_global->queues.begin(); qt != g_global->queues.end(); ) {
            if (qt->second == d) qt = g_global->queues.erase(qt); else ++qt;
        }
        // 兜底清理未显式销毁的 swapchain，避免 map 中留下指向即将 delete 的 FxDevice 的悬空指针
        for (auto sit = g_global->swapchains.begin(); sit != g_global->swapchains.end(); ) {
            if (sit->second && sit->second->d == d) { staleSwapchains.push_back(sit->second); sit = g_global->swapchains.erase(sit); }
            else ++sit;
        }
    }
    for (FxSwapchain* sc : staleSwapchains) {
        fxStopThreads(sc);
        fxDestroyStream(d, sc);
        if (d && d->destroyFence) for (auto& f : sc->presentFences) if (f) d->destroyFence(d->device, f, nullptr);
        delete sc;
    }
    fxLayerShimUnregister(device);
    if (d && d->destroyDevice) d->destroyDevice(device, alloc);
    delete d;
}

static bool fxSurfaceOffersPresentMode(const FxDevice* d, VkSurfaceKHR surface, VkPresentModeKHR want) {
    if (!d || !d->instance || !d->gipa) return false;
    auto gpModes = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(
        d->gipa(d->instance, "vkGetPhysicalDeviceSurfacePresentModesKHR"));
    if (!gpModes) return false;
    uint32_t mc = 0;
    if (gpModes(d->phys, surface, &mc, nullptr) != VK_SUCCESS || mc == 0) return false;
    std::vector<VkPresentModeKHR> modes(mc);
    if (gpModes(d->phys, surface, &mc, modes.data()) != VK_SUCCESS) return false;
    for (auto m : modes) if (m == want) return true;
    return false;
}

static VkResult myCreateSwapchainKHR(VkDevice device, const VkSwapchainCreateInfoKHR* origInfo, const VkAllocationCallbacks* alloc, VkSwapchainKHR* scOut) {
    FxDevice* d = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it != g_global->devices.end()) d = it->second;
    }
    if (!d || !d->createSwapchain) return VK_ERROR_INITIALIZATION_FAILED;
    fxShimBindDevice(d);
    FXLOG("createSwapchainKHR d=%p phys=%p dev=%p", (void*)d, (void*)d->phys, (void*)d->device);

    VkSwapchainCreateInfoKHR info = *origInfo;
    VkSurfaceCapabilitiesKHR caps{};
    bool haveCaps = false;
    if (d->instance) {
        auto gpd = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(
            d->gipa(d->instance, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"));
        if (gpd) haveCaps = (gpd(d->phys, info.surface, &caps) == VK_SUCCESS);
    }
    // 增加 TRANSFER_SRC/DST；SAMPLED 直读输入与 STORAGE 直写输出分开按需请求。
    // 参考 afmf-linux：STORAGE usage 可能影响游戏自身渲染（驱动放弃压缩），direct output 默认关闭；
    // direct ingest 默认开启，但也可用 FRAYXEL_DIRECT_INGEST=0 关闭。
    const uint32_t origImageUsage = info.imageUsage;
    bool swapchainUnsupported = false;
    {
        const uint32_t needTransfer = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!haveCaps || (caps.supportedUsageFlags & needTransfer) == needTransfer) {
            info.imageUsage |= needTransfer;
        } else {
            swapchainUnsupported = true;
            FXLOG("surface does not support TRANSFER_SRC|TRANSFER_DST usage; layer inactive for this swapchain");
        }
    }
    bool directInUsable = false;
    bool directOutUsable = false;
    {
        VkFormat f = info.imageFormat;
        const bool directFmt = (f == VK_FORMAT_B8G8R8A8_UNORM || f == VK_FORMAT_R8G8B8A8_UNORM ||
                                f == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
                                f == VK_FORMAT_R16G16B16A16_UNORM || f == VK_FORMAT_R16G16B16A16_SFLOAT);
        // BGRA8 直写输出需要库支持（上游能力位 FXRT_CAP_BGRA_OUTPUT / FXRT_BGRA_OUTPUT）
        bool bgraOutCap = false;
        if (f == VK_FORMAT_B8G8R8A8_UNORM && g_fx.api.getCaps) {
            FxRtCaps fc{}; fc.structSize = sizeof(fc);
            if (g_fx.api.getCaps(d->phys, d->device, d->queueFamily, &fc) == FXRT_OK &&
                (fc.flags & FXRT_CAP_BGRA_OUTPUT)) bgraOutCap = true;
        }
        const bool directOutFmt = directFmt && (f != VK_FORMAT_B8G8R8A8_UNORM || bgraOutCap);
        const bool wantIn = directFmt && g_global->cfg.directIngest != 0;
        const bool wantOut = directOutFmt && g_global->cfg.directOutput != 0;
        if (wantIn || wantOut) {
            VkFormatProperties fp{};
            auto gpfp = reinterpret_cast<PFN_vkGetPhysicalDeviceFormatProperties>(d->gipa(d->instance, "vkGetPhysicalDeviceFormatProperties"));
            if (gpfp) gpfp(d->phys, f, &fp);
            const uint32_t supportedUsages = haveCaps ? caps.supportedUsageFlags
                : (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
            const uint32_t inFeatures = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
            const uint32_t inUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            if (wantIn && (fp.optimalTilingFeatures & inFeatures) == inFeatures &&
                (supportedUsages & inUsage) == inUsage) {
                info.imageUsage |= VK_IMAGE_USAGE_SAMPLED_BIT;
                directInUsable = true;
            } else if (wantIn) {
                FXLOG("direct ingest unavailable for format %d on this surface; using copy input", (int)f);
            }
            if (wantOut && (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) &&
                (supportedUsages & VK_IMAGE_USAGE_STORAGE_BIT)) {
                info.imageUsage |= VK_IMAGE_USAGE_STORAGE_BIT;
                directOutUsable = true;
            } else if (wantOut) {
                FXLOG("direct output unavailable for format %d on this surface; using internal output+copy", (int)f);
            }
        }
    }
    uint32_t mult = (uint32_t)g_global->cfg.multiplier;
    const uint32_t origMinImageCount = info.minImageCount;
    const uint32_t extraImages = (uint32_t)std::max(0, g_global->cfg.extraImages);
    const uint32_t wantImages = (uint32_t)std::min<uint64_t>(
        (uint64_t)origMinImageCount + (uint64_t)(mult - 1) + extraImages, 8u);
    info.minImageCount = wantImages;
    if (haveCaps && caps.maxImageCount) info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    // 不能因为我们的 cap/追加请求把应用原始要求的 minImageCount 压低（否则应用可能收到少于请求的图像）
    if (info.minImageCount < origMinImageCount) info.minImageCount = origMinImageCount;

    // 层可用性预检：不可用（不支持 transfer/格式/尺寸/库加载失败）时不要改写应用的 present mode。
    bool formatSupported = false;
    switch (info.imageFormat) {
        case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
        case VK_FORMAT_R16G16B16A16_UNORM: case VK_FORMAT_R16G16B16A16_SFLOAT: formatSupported = true; break;
        default: break;
    }
    const bool extentOk = info.imageExtent.width >= 32 && info.imageExtent.height >= 32 &&
                          info.imageExtent.width <= 16384 && info.imageExtent.height <= 16384;
    bool layerUsable = !swapchainUnsupported && extentOk && formatSupported;
    if (layerUsable && !g_fx.ok && !g_fx.load(g_global->cfg.libPath)) layerUsable = false;

    // FIFO_LATEST_READY：把应用显式选择的 FIFO/FIFO_RELAXED 改为 FIFO_LATEST_READY（若设备与 surface 支持），
    // 驱动/合成器会在垂直同步点直接取最新帧，降低补帧与呈现排队的延迟。应用用了显式列表结构则保持不动。
    VkPresentModeKHR origMode = info.presentMode;
    VkPresentModeKHR usedMode = origMode;
    bool fifoLatest = false;
    bool fifoDynamic = false;
    bool hasExplicitPresentModes = false;
    for (const VkBaseInStructure* b = reinterpret_cast<const VkBaseInStructure*>(info.pNext); b; b = b->pNext) {
        if (b->sType == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_EXT ||
            b->sType == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_KHR) hasExplicitPresentModes = true;
    }
    const bool wantsFifo = (origMode == VK_PRESENT_MODE_FIFO_KHR || origMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR);
    bool latestSupported = false;
    if (d->hasFifoLatestReady && wantsFifo && !hasExplicitPresentModes) {
        auto gpModes = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(
            d->gipa(d->instance, "vkGetPhysicalDeviceSurfacePresentModesKHR"));
        if (gpModes) {
            uint32_t mc = 0;
            if (gpModes(d->phys, info.surface, &mc, nullptr) == VK_SUCCESS && mc) {
                std::vector<VkPresentModeKHR> modes(mc);
                if (gpModes(d->phys, info.surface, &mc, modes.data()) == VK_SUCCESS) {
                    for (auto m : modes) {
                        if (m == VK_PRESENT_MODE_FIFO_LATEST_READY_KHR) { latestSupported = true; break; }
                    }
                }
            }
        }
    }
    const bool wantsLatest = fxFifoLatestWanted(g_global->cfg);
    // 动态列表必须遵守 VkSurfacePresentModeCompatibilityKHR：先查询 origMode 的兼容模式是否包含 FIFO_LATEST_READY。
    // 查询需要实例启用 VK_KHR_get_surface_capabilities2 与 VK_KHR_surface_maintenance1，以及设备的 swapchain_maintenance1。
    bool latestCompatible = false;
    if (latestSupported && d->hasSurfaceCaps2Ext && d->hasSurfaceMaint1Ext) {
        auto gsc2 = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR>(
            d->gipa(d->instance, "vkGetPhysicalDeviceSurfaceCapabilities2KHR"));
        if (gsc2) {
            VkPresentModeKHR compatModes[16] = {};
            VkSurfacePresentModeCompatibilityKHR compat{VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_COMPATIBILITY_KHR};
            compat.presentModeCount = (uint32_t)(sizeof(compatModes) / sizeof(compatModes[0]));
            compat.pPresentModes = compatModes;
            VkSurfacePresentModeKHR spm{VK_STRUCTURE_TYPE_SURFACE_PRESENT_MODE_KHR};
            spm.presentMode = origMode;
            VkPhysicalDeviceSurfaceInfo2KHR si{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR};
            si.surface = info.surface; si.pNext = &spm;
            VkSurfaceCapabilities2KHR sc2{VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR};
            sc2.pNext = &compat;
            if (gsc2(d->phys, &si, &sc2) == VK_SUCCESS) {
                for (uint32_t i = 0; i < compat.presentModeCount && i < (uint32_t)(sizeof(compatModes) / sizeof(compatModes[0])); ++i)
                    if (compatModes[i] == VK_PRESENT_MODE_FIFO_LATEST_READY_KHR) { latestCompatible = true; break; }
            }
        }
    }
    VkPresentModeKHR dynModes[2] = {origMode, VK_PRESENT_MODE_FIFO_LATEST_READY_KHR};
    VkSwapchainPresentModesCreateInfoKHR dynModesCi{};
    const void* origPresentPNext = info.pNext;
    bool fifoToMailbox = false;
    const bool policyLatest = g_global->cfg.presentModePolicy == FX_PM_LATEST;
    const bool policyAuto = g_global->cfg.presentModePolicy == FX_PM_AUTO;
    const bool policyMailbox = g_global->cfg.presentModePolicy == FX_PM_MAILBOX;
    const bool forceLatest = policyLatest ||
        (policyAuto && g_global->cfg.fifoLatestSet && g_global->cfg.fifoLatest);
    if (wantsLatest && wantsFifo && latestSupported && layerUsable && !hasExplicitPresentModes) {
        if (forceLatest) {
            // 显式强制：全程使用 FIFO_LATEST_READY（与旧行为一致）
            info.presentMode = VK_PRESENT_MODE_FIFO_LATEST_READY_KHR;
            usedMode = info.presentMode;
            fifoLatest = true;
        } else if (policyAuto && !g_global->cfg.fifoLatestSet && g_global->cfg.async && d->asyncQueue != VK_NULL_HANDLE &&
                   !d->asyncShared && g_global->cfg.swapchainMaint && d->hasSwapchainMaint && latestCompatible) {
            // 自动 VSync 适配：创建时同时登记 FIFO 与 FIFO_LATEST_READY，present 时按需选择
            dynModesCi.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_KHR;
            dynModesCi.pNext = info.pNext;
            dynModesCi.presentModeCount = 2;
            dynModesCi.pPresentModes = dynModes;
            info.pNext = &dynModesCi;
            fifoDynamic = true;
        } else if (policyAuto && !g_global->cfg.fifoLatestSet && g_global->cfg.async && d->asyncQueue != VK_NULL_HANDLE &&
                   !d->asyncShared && g_global->cfg.swapchainMaint && d->hasSwapchainMaint) {
            FXLOG("FIFO_LATEST_READY runtime mode disabled: surface present mode compatibility/instance extensions missing");
        }
    } else if (policyLatest && wantsFifo) {
        if (hasExplicitPresentModes)
            FXLOG("FRAYXEL_PRESENT_MODE=latest skipped: app uses explicit present-mode list; keeping app present mode");
        else if (!latestSupported || !layerUsable)
            FXLOG("FRAYXEL_PRESENT_MODE=latest requested but FIFO_LATEST_READY unavailable or layer inactive; keeping app present mode");
    }
    // FIFO -> MAILBOX（afmf-linux 的 AFMF_PRESENT_MODE=auto 策略）：FIFO 下每次 present 占一个
    // vblank，层补帧翻倍 present 后高源帧率会挤掉真实帧；MAILBOX 只保留最新帧，避免丢真实帧。
    // 应用使用显式 present-mode 列表时保持不动，避免违反 VkSurfacePresentModeCompatibilityKHR 约束。
    const bool mailboxAllowedByPolicy = policyMailbox || (policyAuto && !(g_global->cfg.fifoLatestSet && g_global->cfg.fifoLatest));
    if (!fifoLatest && !fifoDynamic && wantsFifo && !hasExplicitPresentModes && mailboxAllowedByPolicy && layerUsable &&
        fxSurfaceOffersPresentMode(d, info.surface, VK_PRESENT_MODE_MAILBOX_KHR)) {
        info.presentMode = VK_PRESENT_MODE_MAILBOX_KHR;
        usedMode = info.presentMode;
        fifoToMailbox = true;
    } else if (policyMailbox && wantsFifo && !hasExplicitPresentModes) {
        FXLOG("FRAYXEL_PRESENT_MODE=mailbox requested but surface does not offer MAILBOX (or explicit present modes in use); keeping %d", (int)origMode);
    }

    VkResult r = d->createSwapchain(device, &info, alloc, scOut);
    if (r != VK_SUCCESS && fifoDynamic) {
        FXLOG("createSwapchainKHR with runtime FIFO modes failed %d; retry FIFO-only", (int)r);
        fifoDynamic = false;
        info.pNext = origPresentPNext;
        r = d->createSwapchain(device, &info, alloc, scOut);
    }
    if (r != VK_SUCCESS && fifoToMailbox) {
        FXLOG("createSwapchainKHR with MAILBOX failed %d; retry with app present mode %d", (int)r, (int)origMode);
        fifoToMailbox = false;
        info.presentMode = origMode;
        usedMode = origMode;
        r = d->createSwapchain(device, &info, alloc, scOut);
    }
    bool fallbackOriginal = false;
    if (r != VK_SUCCESS && (fifoDynamic || fifoLatest || fifoToMailbox ||
                            info.imageUsage != origImageUsage || info.minImageCount != origMinImageCount ||
                            info.presentMode != origMode || info.pNext != origPresentPNext)) {
        FXLOG("createSwapchainKHR with layer-modified usage/images/present modes failed %d; retry original app request", (int)r);
        fifoDynamic = false; fifoLatest = false; fifoToMailbox = false;
        info.imageUsage = origImageUsage;
        info.minImageCount = origMinImageCount;
        info.presentMode = origMode;
        info.pNext = origPresentPNext;
        usedMode = origMode;
        r = d->createSwapchain(device, &info, alloc, scOut);
        if (r == VK_SUCCESS) { fallbackOriginal = true; layerUsable = false; }
    }
    if (r != VK_SUCCESS) { FXLOG("createSwapchainKHR failed %d", (int)r); return r; }

    auto* sc = new FxSwapchain();
    sc->sc = *scOut; sc->d = d; sc->format = info.imageFormat; sc->colorSpace = info.imageColorSpace; sc->extent = info.imageExtent;
    sc->origPresentMode = origMode; sc->usedPresentMode = usedMode; sc->fifoLatestReady = fifoLatest;
    sc->fifoLatestDynamic = fifoDynamic;
    sc->fifoToMailbox = fifoToMailbox;
    if (fifoLatest) FXLOG("present mode FIFO -> FIFO_LATEST_READY (forced)");
    else if (fifoDynamic) FXLOG("present mode FIFO/FIFO_LATEST_READY runtime (deadline+VSync adaptive)");
    else if (fifoToMailbox) FXLOG("present mode FIFO -> MAILBOX (app asked %d; high-rate FIFO present preservation)", (int)origMode);
    sc->directCurrent = directInUsable && ((info.imageUsage & VK_IMAGE_USAGE_SAMPLED_BIT) != 0);
    sc->directOutput = directOutUsable;
    uint32_t n = 0;
    VkResult gir = d->getSwapchainImages(device, *scOut, &n, nullptr);
    if ((gir != VK_SUCCESS && gir != VK_INCOMPLETE) || n == 0) {
        FXLOG("getSwapchainImages count failed %d n=%u", (int)gir, n);
        if (d->destroySwapchain) d->destroySwapchain(device, *scOut, alloc);
        delete sc;
        return (gir != VK_SUCCESS) ? gir : VK_ERROR_INITIALIZATION_FAILED;
    }
    std::vector<VkImage> imgs(n);
    VkResult gir2 = d->getSwapchainImages(device, *scOut, &n, imgs.data());
    if ((gir2 != VK_SUCCESS && gir2 != VK_INCOMPLETE) || n == 0 || n > imgs.size()) {
        FXLOG("getSwapchainImages failed %d n=%u", (int)gir2, n);
        if (d->destroySwapchain) d->destroySwapchain(device, *scOut, alloc);
        delete sc;
        return (gir2 != VK_SUCCESS) ? gir2 : VK_ERROR_INITIALIZATION_FAILED;
    }
    imgs.resize(n);
    sc->images = std::move(imgs);
    sc->layouts.assign(n, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    sc->presentWaitActive = d->hasPresentWait2;
    sc->swapchainMaintActive = d->hasSwapchainMaint;
    if (sc->swapchainMaintActive && n > 0) {
        VkFenceCreateInfo pfci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        pfci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        sc->presentFences.resize(n, VK_NULL_HANDLE);
        bool ok = true;
        for (uint32_t i = 0; i < n; ++i)
            if (d->createFence(d->device, &pfci, nullptr, &sc->presentFences[i]) != VK_SUCCESS) { ok = false; break; }
        sc->swapchainMaintActive = ok;
        FXLOG("swapchain maintenance1 present fences=%s", ok ? "on" : "off");
    }
    FXLOG("swapchain created %ux%u fmt=%d images=%u origImages=%u extra=%u directIn=%d directOut=%d presentWait2=%d", sc->extent.width, sc->extent.height, (int)sc->format, n, origMinImageCount, extraImages, (int)sc->directCurrent, (int)sc->directOutput, (int)sc->presentWaitActive);
    bool asyncPresentSupported = false;
    if (d->asyncFamily != UINT32_MAX && d->gipa && d->instance) {
        auto gss = reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(
            d->gipa(d->instance, "vkGetPhysicalDeviceSurfaceSupportKHR"));
        VkBool32 sup = VK_FALSE;
        if (gss && gss(d->phys, d->asyncFamily, info.surface, &sup) == VK_SUCCESS) asyncPresentSupported = (sup == VK_TRUE);
    }
    sc->async = g_global->cfg.async && d->asyncQueue != VK_NULL_HANDLE && !d->asyncShared && asyncPresentSupported;
    if (layerUsable && !fallbackOriginal && fxCreateStream(d, sc)) {
        sc->active = true;
        if (sc->async) FXLOG("async presenter enabled for swapchain (queue family=%u idx=%u)", d->asyncFamily, d->asyncIndex);
    } else if (fallbackOriginal) {
        sc->active = false;
        fxPublishInactiveStats();
        FXLOG("swapchain recreated with original app usage/images/present mode; layer passthrough for this swapchain");
    } else if (!layerUsable) {
        sc->active = false;
        fxPublishInactiveStats();
        FXLOG("layer inactive for this swapchain (preflight failed or unsupported usage/format/extent); passthrough");
    } else {
        sc->active = false;
        fxPublishInactiveStats();
        FXLOG("stream creation failed; attempting restore original app swapchain request");
        const bool modeChanged = info.presentMode != origInfo->presentMode || fifoDynamic || fifoLatest || fifoToMailbox ||
                                 info.imageUsage != origInfo->imageUsage || info.minImageCount != origInfo->minImageCount;
        if (modeChanged) {
            // 层在 stream 创建前改写过交换链参数：失败时重建应用原始请求，避免应用拿到被改写但无插帧的交换链
            // （例如 FIFO 被改成 MAILBOX 而层实际 inactive）。
            if (d->destroyFence) for (auto& f : sc->presentFences) if (f) d->destroyFence(d->device, f, nullptr);
            if (d->destroySwapchain) d->destroySwapchain(device, *scOut, alloc);
            delete sc; sc = nullptr;
            VkResult rr = d->createSwapchain(device, origInfo, alloc, scOut);
            if (rr != VK_SUCCESS) { FXLOG("original swapchain retry failed %d; suppressing layer for this swapchain", (int)rr); return rr; }
            auto* sc2 = new FxSwapchain();
            sc2->sc = *scOut; sc2->d = d; sc2->format = origInfo->imageFormat;
            sc2->colorSpace = origInfo->imageColorSpace; sc2->extent = origInfo->imageExtent;
            sc2->origPresentMode = origInfo->presentMode; sc2->usedPresentMode = origInfo->presentMode;
            uint32_t n2 = 0;
            VkResult g1 = d->getSwapchainImages(device, *scOut, &n2, nullptr);
            if ((g1 != VK_SUCCESS && g1 != VK_INCOMPLETE) || n2 == 0) {
                if (d->destroySwapchain) d->destroySwapchain(device, *scOut, alloc);
                delete sc2;
                return (g1 != VK_SUCCESS && g1 != VK_INCOMPLETE) ? g1 : VK_ERROR_INITIALIZATION_FAILED;
            }
            std::vector<VkImage> v2(n2);
            VkResult g2 = d->getSwapchainImages(device, *scOut, &n2, v2.data());
            if ((g2 != VK_SUCCESS && g2 != VK_INCOMPLETE) || n2 == 0 || n2 > v2.size()) {
                if (d->destroySwapchain) d->destroySwapchain(device, *scOut, alloc);
                delete sc2;
                return (g2 != VK_SUCCESS && g2 != VK_INCOMPLETE) ? g2 : VK_ERROR_INITIALIZATION_FAILED;
            }
            v2.resize(n2);
            sc2->images = std::move(v2);
            sc2->layouts.assign(n2, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            sc2->active = false; sc2->presentWaitActive = false; sc2->swapchainMaintActive = false; sc2->async = false;
            FXLOG("swapchain recreated with original app request (presentMode=%d usage=0x%x images=%u); passthrough",
                  (int)sc2->usedPresentMode, (unsigned)origInfo->imageUsage, n2);
            sc = sc2;
        } else {
            sc->active = false;
            FXLOG("stream creation failed; swapchain passthrough");
        }
    }
    {
        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
        g_global->swapchains[*scOut] = sc;
    }
    return VK_SUCCESS;
}

static void myDestroySwapchainKHR(VkDevice device, VkSwapchainKHR sc, const VkAllocationCallbacks* alloc) {
    FxSwapchain* s = nullptr;
    {
        std::unique_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->swapchains.find(sc);
        if (it == g_global->swapchains.end()) return;
        s = it->second;
        g_global->swapchains.erase(it);
    }
    FxDevice* d = s->d;
    const bool wasActive = s->active;
    fxStopThreads(s);
    if (d) fxDestroyStream(d, s);
    if (d && d->deviceWaitIdle) d->deviceWaitIdle(d->device);
    if (d && d->destroyFence) for (auto& f : s->presentFences) if (f) d->destroyFence(d->device, f, nullptr);
    if (d && d->destroySwapchain) d->destroySwapchain(device, sc, alloc);
    if (wasActive) fxPublishInactiveStats();
    delete s;
}

struct FxLatencyMetrics {
    double hookBlockMs = 0.0;   // 窗口内平均每帧 hook 阻塞耗时
    double latencyMs = 0.0;     // 窗口内平均应用 present -> 原图呈现延迟（异步为入队到呈现）
    uint32_t queueDepth = 0;    // 当前 presenter pending 队列帧数
    uint32_t queueDepthMax = 0; // 窗口内 pending 队列最大帧数
    uint64_t lateSlots = 0;     // 累计 deadline 快进跳过的空槽数
    uint64_t overdue = 0;       // 累计迟到超过 1.1T 的帧数
    uint64_t lateCuts = 0;      // 累计因过载/呈现滞后削减的生成帧数
    double gpuDelayMs = 0.0;    // 最近 GPU fence 完成延迟 EMA（ms，提交到 fence signaled）
    int gpuGovStage = 0;        // GPU 延迟 governor 当前档位（0=正常，1=每2对，2=每3对）
};

static void fxWriteStats(const char* path, double appFps, double outFps, int mult, bool active,
                         const FxLatencyMetrics* lm = nullptr) {
    if (!path || !*path) return;
    static std::mutex writeMtx;
    std::lock_guard<std::mutex> wlk(writeMtx);
    char buf[512];
    int n = snprintf(buf, sizeof(buf),
                     "app_fps=%.2f\ntotal_fps=%.2f\nmultiplier=%d\nactive=%d\nupdated_unix=%lld\n",
                     appFps, outFps, mult, (int)active, (long long)time(nullptr));
    if (lm && n >= 0 && (size_t)n < sizeof(buf)) {
        int m = snprintf(buf + n, sizeof(buf) - (size_t)n,
                         "hook_block_ms=%.3f\nlatency_ms=%.3f\nqueue_depth=%u\nqueue_depth_max=%u\n"
                         "late_slots=%llu\noverdue=%llu\nlate_cuts=%llu\n"
                         "gpu_delay_ms=%.3f\ngpu_gov_stage=%d\n",
                         lm->hookBlockMs, lm->latencyMs, lm->queueDepth, lm->queueDepthMax,
                         (unsigned long long)lm->lateSlots, (unsigned long long)lm->overdue,
                         (unsigned long long)lm->lateCuts, lm->gpuDelayMs, lm->gpuGovStage);
        if (m > 0) n = std::min((size_t)n + (size_t)m, sizeof(buf) - 1);
    }
    if (n <= 0) return;
    if ((size_t)n >= sizeof(buf)) n = (int)sizeof(buf) - 1;
    std::string tmp = std::string(path) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return;
    fwrite(buf, 1, (size_t)n, f);
    fclose(f);
    rename(tmp.c_str(), path);
}
// 异步 presenter 线程代写统计文件，避免应用 present hook 做文件 I/O（rename）造成抖动。
struct FxStatsWritePending {
    std::mutex mtx;
    std::atomic<bool> hasPending{false};
    bool pending = false;
    std::string path;
    double appFps = 0.0;
    double outFps = 0.0;
    int mult = 1;
    bool active = true;
    FxLatencyMetrics lm{};
};
static FxStatsWritePending g_statsWrite;

static void fxPublishInactiveStats() {
    if (!g_global) return;
    std::string path = g_global->cfg.statsFile;
    if (path.empty()) return;
    FxLatencyMetrics zero{};
    fxWriteStats(path.c_str(), 0.0, 0.0, 0, false, &zero);
}

static void fxQueueStatsWrite(const char* path, double appFps, double outFps, int mult, bool active,
                              const FxLatencyMetrics& lm) {
    std::lock_guard<std::mutex> lk(g_statsWrite.mtx);
    g_statsWrite.path = path;
    g_statsWrite.appFps = appFps;
    g_statsWrite.outFps = outFps;
    g_statsWrite.mult = mult;
    g_statsWrite.active = active;
    g_statsWrite.lm = lm;
    g_statsWrite.pending = true;
    g_statsWrite.hasPending.store(true, std::memory_order_release);
}

static void fxFlushStatsWrite() {
    if (!g_statsWrite.hasPending.load(std::memory_order_acquire)) return;
    std::string path;
    double appFps = 0.0, outFps = 0.0;
    int mult = 1;
    bool active = true;
    FxLatencyMetrics lm{};
    {
        std::lock_guard<std::mutex> lk(g_statsWrite.mtx);
        if (!g_statsWrite.pending) return;
        g_statsWrite.pending = false;
        g_statsWrite.hasPending.store(false, std::memory_order_release);
        path = g_statsWrite.path;
        appFps = g_statsWrite.appFps;
        outFps = g_statsWrite.outFps;
        mult = g_statsWrite.mult;
        active = g_statsWrite.active;
        lm = g_statsWrite.lm;
    }
    fxWriteStats(path.c_str(), appFps, outFps, mult, active, &lm);
}

// ---- Debug frame marker ----
// 在每个生成帧（非原帧）顶部画一条彩色条 + 左上角色块，颜色按生成帧序号变化：
//   gen 0 = 品红 (1,0,1)，gen 1 = 黄 (1,1,0)，gen 2 = 青 (0,1,1)；WARMUP/回退帧 = 白 (1,1,1)。
// 原帧不打标记，因此在游戏中会以应用帧率闪烁，用于确认 layer 是否真正插帧。
static void fxDebugMark(FxDevice* d, VkCommandBuffer cmd, FxStream& s, VkImage dst, uint32_t w, uint32_t h, int genIdx, bool generated) {
    if (!s.dbgImg || !d->cmdClearColorImage || !d->cmdBlitImage) return;
    VkClearColorValue col{};
    if (!generated) {
        col.float32[0] = 1.0f; col.float32[1] = 1.0f; col.float32[2] = 1.0f; col.float32[3] = 1.0f;
    } else {
        switch (genIdx % 3) {
            case 0: col.float32[0] = 1.0f; col.float32[1] = 0.0f; col.float32[2] = 1.0f; break; // 品红
            case 1: col.float32[0] = 1.0f; col.float32[1] = 1.0f; col.float32[2] = 0.0f; break; // 黄
            default: col.float32[0] = 0.0f; col.float32[1] = 1.0f; col.float32[2] = 1.0f; break; // 青
        }
        col.float32[3] = 1.0f;
    }
    fxImgBarrier(d, cmd, s.dbgImg,
        s.dbgInit ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        s.dbgInit ? VK_ACCESS_TRANSFER_READ_BIT : 0, VK_ACCESS_TRANSFER_WRITE_BIT,
        s.dbgInit ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    d->cmdClearColorImage(cmd, s.dbgImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &col, 1, &range);
    fxImgBarrier(d, cmd, s.dbgImg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    s.dbgInit = true;

    // 条带/色块用与 swapchain 图像相同的格式 blit，避免格式转换影响
    uint32_t barH = std::min<uint32_t>(std::max<uint32_t>(4, h / 120), 10);
    uint32_t sq = std::min<uint32_t>(std::max<uint32_t>(8, h / 16), 64);
    uint32_t pad = std::max<uint32_t>(2, barH);
    VkImageBlit blits[2]{};
    for (auto& b : blits) {
        b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[0] = {0, 0, 0}; b.srcOffsets[1] = {16, 16, 1};
    }
    blits[0].dstOffsets[0] = {0, 0, 0}; blits[0].dstOffsets[1] = {(int32_t)w, (int32_t)barH, 1};
    blits[1].dstOffsets[0] = {(int32_t)pad, (int32_t)(pad + barH), 0};
    blits[1].dstOffsets[1] = {(int32_t)(pad + sq), (int32_t)(pad + barH + sq), 1};
    d->cmdBlitImage(cmd, s.dbgImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 2, blits, VK_FILTER_NEAREST);
}

// ---- Async presenter engine (AFMF-style worker + presenter threads) ----
static bool fxTimesUniform(const float* t, int n) {
    if (n <= 0) return true;
    for (int i = 0; i < n; ++i) {
        float e = (float)(i + 1) / (float)(n + 1);
        float d = t[i] - e;
        if (d > 1e-6f || d < -1e-6f) return false;
    }
    return true;
}

static bool fxRecordJob(FxSwapchain* sc, const FxSwapchain::Job& job, const uint32_t* genIndices,
                        VkSemaphore appWait, VkResult* outSubmit, bool* outFenceReady = nullptr,
                        bool* outRecordFailed = nullptr, bool* outRecordAccepted = nullptr,
                        int* outRecordStatus = nullptr, bool* outSubmittedFailed = nullptr,
                        uint64_t* outSubmitNs = nullptr) {
    FxDevice* d = sc->d;
    FxStream& s = sc->stream;
    const uint32_t curSlot = job.slot;
    const int genCount = job.genCount;
    const int rate = job.rate;
    const uint32_t outMask = job.outMask;
    const uint32_t curSwIdx = job.realIndex;
    VkImage appImage = sc->images[curSwIdx];
    *outSubmit = VK_SUCCESS;
    if (outFenceReady) *outFenceReady = false;
    if (outRecordFailed) *outRecordFailed = false;
    if (outRecordAccepted) *outRecordAccepted = false;
    if (outRecordStatus) *outRecordStatus = FXRT_FAILED;
    if (outSubmittedFailed) *outSubmittedFailed = false;
    if (outSubmitNs) *outSubmitNs = 0;

    auto failEarly = [&](int code) {
        if (outRecordFailed) *outRecordFailed = true;
        if (outRecordStatus) *outRecordStatus = code;
        return false;
    };
    VkResult wf = d->waitForFences(d->device, 1, &s.fence[curSlot], VK_TRUE, 5'000'000'000ull);
    if (wf != VK_SUCCESS) {
        FXLOG("async record wait fence failed %d; dropping job", (int)wf);
        *outSubmit = wf;
        return failEarly(FXRT_FAILED);
    }
    if (d->resetFences) {
        VkResult rr = d->resetFences(d->device, 1, &s.fence[curSlot]);
        if (rr != VK_SUCCESS) {
            FXLOG("async record reset fence failed %d", (int)rr);
            *outSubmit = rr;
            return failEarly(FXRT_FAILED);
        }
    }
    if (outFenceReady) *outFenceReady = true;
    if (d->resetCommandPool) d->resetCommandPool(d->device, s.pool[curSlot], 0);

    VkCommandBuffer cmd = s.cmd[curSlot];
    VkCommandBufferBeginInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (d->beginCommandBuffer(cmd, &cbi) != VK_SUCCESS) return failEarly(FXRT_FAILED);

    const bool directOut = sc->directOutput && genCount > 0;
    const bool directIn = sc->directCurrent && !s.blitIn;
    bool firstUse = !s.currentInit[curSlot];

    if (directIn) {
        // 失败回退会在 TRANSFER 阶段读取 appImage，因此目标阶段/访问必须同时覆盖 COMPUTE 与 TRANSFER。
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
    } else {
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        fxImgBarrier(d, cmd, s.current[curSlot],
            firstUse ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageCopy copy{};
        copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {s.width, s.height, 1};
        if (s.blitIn) {
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.srcOffsets[0] = {0, 0, 0}; blit.srcOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
            blit.dstOffsets[0] = {0, 0, 0}; blit.dstOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
            d->cmdBlitImage(cmd, appImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.current[curSlot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
        } else {
            d->cmdCopyImage(cmd, appImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.current[curSlot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        }
        s.currentInit[curSlot] = true;
        fxImgBarrier(d, cmd, s.current[curSlot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }

    if (directOut) {
        for (int j = 0; j < genCount; ++j) {
            VkImage dst = sc->images[genIndices[j]];
            fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                0, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
        }
    } else {
        for (int j = 0; j < genCount; ++j) {
            bool initialized = s.outputLayout[curSlot][j];
            fxImgBarrier(d, cmd, s.out[curSlot][j],
                initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_GENERAL, initialized ? VK_ACCESS_SHADER_WRITE_BIT : 0, VK_ACCESS_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
    }

    FxRtInputVk in{};
    in.structSize = sizeof(in);
    if (job.resetBefore) in.flags |= FXRT_RESET_BEFORE;
    in.multiplier = (uint32_t)rate;
    in.outputMask = outMask;
    in.frameId = job.frameId;
    in.timestampNs = job.timestampNs;
    in.slot = curSlot; in.width = s.width; in.height = s.height; in.format = s.format;
    in.commands = cmd;
    in.current = directIn ? appImage : s.current[curSlot];
    for (int j = 0; j < genCount; ++j) in.outputs[j] = directOut ? sc->images[genIndices[j]] : s.out[curSlot][j];
    FxRtResult res{}; res.structSize = sizeof(res);
    int rr;
    if (job.usePhases && g_fx.recordPhases) {
        // v0.7.5 任意时刻相位入口：input.multiplier / outputMask 必须为 0，由 phases 决定
        FxRtPhases ph{};
        ph.count = (uint32_t)genCount;
        for (int i = 0; i < genCount && i < FX_MAX_OUTPUTS; ++i) ph.times[i] = job.phaseTimes[i];
        in.multiplier = 0;
        in.outputMask = 0;
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); rr = g_fx.recordPhases(s.stream, &in, &ph, &res); }
        static std::atomic<uint64_t> pcnt{0};
        uint64_t n = ++pcnt;
        if (n <= 2 || (n % 240) == 0)
            FXLOG("recordPhases count=%d times=%s (total=%llu)", (int)ph.count,
                  ph.count > 0 ? (fxTimesUniform(ph.times, (int)ph.count) ? "uniform" : "custom") : "history-only", (unsigned long long)n);
    } else {
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); rr = g_fx.api.record(s.stream, &in, &res); }
    }
    bool genOk = (rr == FXRT_OK);
    bool recordAccepted = (rr == FXRT_OK || rr == FXRT_WARMUP || rr == FXRT_HISTORY_ONLY);
    auto cancelRecorded = [&]() {
        if (recordAccepted && g_fx.api.cancel) {
            int cr;
            { std::lock_guard<std::mutex> sl(sc->sdkMutex); cr = g_fx.api.cancel(s.stream, curSlot); }
            if (cr != FXRT_OK) FXLOG("frayxel cancel failed %d: %s", cr, g_fx.api.lastError());
        }
        recordAccepted = false;
    };
    if (outRecordStatus) *outRecordStatus = rr;
    if (rr != FXRT_OK && rr != FXRT_WARMUP && rr != FXRT_HISTORY_ONLY) {
        FXLOG("frayxel %s failed %d: %s", job.usePhases ? "recordPhases" : "record", rr, g_fx.api.lastError());
        if (outRecordFailed) *outRecordFailed = true;
    }

    if (directOut) {
        for (int j = 0; j < genCount; ++j) {
            VkImage dst = sc->images[genIndices[j]];
            if (genOk) {
                if (g_global->cfg.debugFrame && s.dbgImg) {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    fxDebugMark(d, cmd, s, dst, s.width, s.height, j, true);
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                } else {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                }
            } else {
                VkImageLayout appLayout = directIn ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                VkImageBlit blit{};
                blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.srcOffsets[0] = {0, 0, 0}; blit.srcOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                blit.dstOffsets[0] = {0, 0, 0}; blit.dstOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                d->cmdBlitImage(cmd, appImage, appLayout, dst, VK_IMAGE_LAYOUT_GENERAL, 1, &blit, VK_FILTER_NEAREST);
                if (g_global->cfg.debugFrame && s.dbgImg) {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    fxDebugMark(d, cmd, s, dst, s.width, s.height, j, false);
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                } else {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                }
            }
        }
        s.currentInit[curSlot] = true;
    } else {
        VkImageCopy copy{};
        copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {s.width, s.height, 1};
        for (int j = 0; j < genCount; ++j) {
            fxImgBarrier(d, cmd, s.out[curSlot][j], VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            s.outputLayout[curSlot][j] = true;
            if (s.out[curSlot][j] && genIndices[j] < sc->images.size()) {
                VkImage dst = sc->images[genIndices[j]];
                VkImage src = genOk ? s.out[curSlot][j] : appImage;
                VkImageLayout srcLayout = genOk ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                                : (directIn ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
                fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                if (s.blitOut || !genOk) {
                    VkImageBlit blit{};
                    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    blit.srcOffsets[0] = {0, 0, 0}; blit.srcOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                    blit.dstOffsets[0] = {0, 0, 0}; blit.dstOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                    d->cmdBlitImage(cmd, src, srcLayout, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
                } else {
                    d->cmdCopyImage(cmd, src, srcLayout, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                }
                if (g_global->cfg.debugFrame && s.dbgImg) {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    fxDebugMark(d, cmd, s, dst, s.width, s.height, j, genOk);
                }
                fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
            }
            fxImgBarrier(d, cmd, s.out[curSlot][j], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
    }
    if (directIn) {
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }

    if (d->endCommandBuffer(cmd) != VK_SUCCESS) {
        cancelRecorded();
        return failEarly(FXRT_FAILED);
    }

    std::vector<VkSemaphore> waits;
    std::vector<VkPipelineStageFlags> stages;
    if (appWait) { waits.push_back(appWait); stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT); }
    for (int j = 0; j < genCount; ++j) {
        waits.push_back(s.genAcquireSem[curSlot][j]);
        // directOutput 下生成图首次由 compute storage 写入，非 directOutput 时由 transfer 写入；
        // 统一等到 ALL_COMMANDS 避免 compute 阶段越过图像可用性信号量。
        stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    }
    VkSemaphore signalSems[FX_MAX_OUTPUTS + 1] = {};
    for (int k = 0; k < genCount + 1; ++k) signalSems[k] = s.presentSem[curSlot][k];
    VkResult sr;
    if (outSubmitNs) {
        *outSubmitNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
    }
    { std::lock_guard<std::mutex> al(d->asyncLock);
      sr = fxSubmit2(d, d->asyncQueue, cmd, waits.data(), stages.data(), (uint32_t)waits.size(),
                     signalSems, (uint32_t)(genCount + 1), s.fence[curSlot]); }
    *outSubmit = sr;
    if (sr != VK_SUCCESS) { FXLOG("queueSubmit failed %d", (int)sr); cancelRecorded(); return failEarly(FXRT_FAILED); }
    if (recordAccepted) {
        int rsub;
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); rsub = g_fx.api.submitted(s.stream, curSlot, s.fence[curSlot]); }
        if (rsub != FXRT_OK) {
            // 契约：禁止把确认失败当作未执行；不 cancel/reset 已提交命令，保留 stream 状态并停用该 stream。
            FXLOG("frayxel submitted failed %d: %s; disabling SDK stream for this swapchain", rsub, g_fx.api.lastError());
            if (outRecordFailed) *outRecordFailed = true;
            if (outSubmittedFailed) *outSubmittedFailed = true;
            if (outRecordStatus) *outRecordStatus = rsub;
            recordAccepted = false;
        }
    }
    if (outRecordAccepted) *outRecordAccepted = recordAccepted;
    return true;
}

static double fxSteadyNs();

static void fxWorkerMain(FxSwapchain* sc) {
    FxDevice* d = sc->d;
    FxStream& s = sc->stream;
    fxShimBindDevice(d);
    int failCount = 0;        // 滑动窗口内累计的 record 失败次数（60 次连续成功才清零）
    int successStreak = 0;
    for (;;) {
        std::shared_ptr<FxSwapchain::Job> job;
        {
            std::unique_lock<std::mutex> wl(sc->workLock);
            sc->workCond.wait(wl, [&] { return sc->stop.load() || !sc->workQ.empty(); });
            if (sc->stop.load() && sc->workQ.empty()) {
                sc->workerDone.store(true, std::memory_order_release);
                break;
            }
            job = sc->workQ.front(); sc->workQ.pop_front();
            sc->workDrainCond.notify_all();
        }
        const uint32_t curSlot = job->slot;
        bool fenceReady = false;
        if (sc->streamBroken.load(std::memory_order_acquire)) job->skipFrayxel = true;
        FXDIAG("worker job slot=%u gen=%d fail=%d skip=%d", curSlot, job->genCount, (int)job->fail, (int)job->skipFrayxel);
        FXTRACE("worker job slot=%u gen=%d fail=%d skip=%d", curSlot, job->genCount, (int)job->fail, (int)job->skipFrayxel);
        if (!job->fail && job->skipFrayxel) {
            // Frayxel 失败冷却/stream 停用期：不碰 SDK，只消费 appSem 并转发原图呈现信号量，保证应用帧正常呈现。
            VkPipelineStageFlags st = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            VkResult sr;
            { std::lock_guard<std::mutex> al(d->asyncLock);
              sr = fxSubmit2(d, d->asyncQueue, VK_NULL_HANDLE, &s.appSem[curSlot], &st, 1,
                             &s.presentSem[curSlot][0], 1, VK_NULL_HANDLE); }
            if (sr != VK_SUCCESS) {
                FXLOG("skip-Frayxel fail-safe submit failed %d (slot=%u); presenter will wait appSem directly", (int)sr, curSlot);
                job->presentSemValid = false;
            } else {
                job->presentSemValid = true;
            }
            job->fail = false;
            job->useAcquireSemForGen = false;
            job->genCount = 0;
            job->usePhases = false;
            job->frayxelAccepted = false;
            failCount = 0;
            successStreak = 0;
            FXTRACE("worker skip Frayxel slot=%u -> %d", curSlot, (int)sr);
        } else if (!job->fail) {
            // 生成帧图像 acquire 在 worker 线程执行（不再占用应用 present hook）：
            // 整帧获取预算（钳制 2..33ms）按 1ms 片等待驱动释放图像；拿不全时降级，避免阻塞渲染/输入线程。
            if (job->genCount > 0) {
                const int origGen = job->genCount;
                const uint64_t acqBudgetNs = (uint64_t)std::clamp<double>(job->acqBudgetNs, 2'000'000.0, 33'000'000.0);
                const auto acqStart = std::chrono::steady_clock::now();
                int got = 0;
                bool hardFail = false;
                VkResult hardRes = VK_SUCCESS;
                for (int j = 0; j < origGen; ++j) {
                    bool ok = false;
                    for (;;) {
                        if (sc->stop.load(std::memory_order_acquire)) break;
                        const uint64_t elapsedNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now() - acqStart).count();
                        if (elapsedNs >= acqBudgetNs) break;
                        const uint64_t slice = std::min<uint64_t>(acqBudgetNs - elapsedNs, 1'000'000ull);
                        const auto callStart = std::chrono::steady_clock::now();
                        sc->wsiTake();
                        VkResult ar = d->acquireNextImage(d->device, sc->sc, slice, s.genAcquireSem[curSlot][j], VK_NULL_HANDLE, &job->genIndices[j]);
                        sc->wsiGive();
                        if (ar == VK_SUCCESS || ar == VK_SUBOPTIMAL_KHR) {
                            ok = true;
                            FXTRACE("worker acquired gen %d -> idx=%u", j, job->genIndices[j]);
                            break;
                        }
                        if (ar != VK_TIMEOUT && ar != VK_NOT_READY) {
                            hardFail = true; hardRes = ar;
                            FXLOG("worker acquire gen %d failed %d", j, (int)ar);
                            break;
                        }
                        const uint64_t callNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now() - callStart).count();
                        if (callNs < 50'000ull)
                            std::this_thread::sleep_for(std::chrono::microseconds(50));
                    }
                    if (!ok) break;
                    ++got;
                }
                if (got != origGen) {
                    FXLOG("worker acquire reduced generation %d -> %d (image availability%s)",
                          origGen, got, hardFail ? ", hard failure" : "");
                    if (job->usePhases && got > 0) {
                        for (int i = 0; i < got; ++i) job->phaseTimes[i] = job->phaseTimes[i + (origGen - got)];
                    }
                    const int oldCost = job->reservedCost > 0 ? job->reservedCost : (origGen + 1);
                    const int newCost = got + 1;
                    job->genCount = got;
                    job->rate = std::max(2, got + 1);
                    job->outMask = (got > 0) ? ((1u << got) - 1u) : 0u;
                    job->reservedCost = newCost;
                    {
                        std::lock_guard<std::mutex> jl(sc->jobLock);
                        sc->inFlightCost += (newCost - oldCost);
                        if (sc->inFlightCost < 0) sc->inFlightCost = 0;
                        sc->drainCond.notify_all();
                    }
                }
                (void)hardRes;
            }
            VkResult sr = VK_SUCCESS;
            fenceReady = false;
            bool recordFailed = false;
            bool accepted = false;
            bool submittedFailed = false;
            uint64_t submitNs = 0;
            int recordStatus = FXRT_FAILED;
            const bool recOk = fxRecordJob(sc, *job, job->genIndices, s.appSem[curSlot], &sr,
                                           &fenceReady, &recordFailed, &accepted, &recordStatus,
                                           &submittedFailed, &submitNs);
            if (!recOk) {
                job->frayxelAccepted = false;
                const int gen = job->genCount;
                // 失败兜底提交：必须消费 appSem 与已 acquire 的全部 genAcquireSem，并 signal presentSem[0..gen]；
                // 生成图会被 presenter 作为原帧副本/旧内容呈现归还交换链，避免图像与信号量泄漏。
                std::vector<VkSemaphore> waits;
                std::vector<VkPipelineStageFlags> stages;
                waits.reserve(1 + gen); stages.reserve(1 + gen);
                waits.push_back(s.appSem[curSlot]); stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
                for (int j = 0; j < gen; ++j) {
                    waits.push_back(s.genAcquireSem[curSlot][j]);
                    stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
                }
                VkSemaphore sig[FX_MAX_OUTPUTS + 1] = {};
                for (int k = 0; k <= gen; ++k) sig[k] = s.presentSem[curSlot][k];
                VkFence failFence = fenceReady ? s.fence[curSlot] : VK_NULL_HANDLE;
                VkResult fr;
                { std::lock_guard<std::mutex> al(d->asyncLock);
                  fr = fxSubmit2(d, d->asyncQueue, VK_NULL_HANDLE, waits.data(), stages.data(),
                                 (uint32_t)waits.size(), sig, (uint32_t)(gen + 1), failFence); }
                if (fr == VK_SUCCESS) {
                    job->fail = false;                 // 让 presenter 呈现 gen 个已 acquire 图（原内容副本）+ 原帧
                    job->presentSemValid = true;
                    job->useAcquireSemForGen = false;
                    FXLOG("record failed; fail-safe submit OK (slot=%u gen=%d fence=%p)", curSlot, gen, (void*)failFence);
                } else {
                    FXLOG("record failed; fail-safe submit %d (slot=%u gen=%d fence=%p); presenter waits appSem/genAcquireSem directly",
                          (int)fr, curSlot, gen, (void*)failFence);
                    job->fail = false;
                    job->presentSemValid = false;
                    job->useAcquireSemForGen = (gen > 0);
                }
                ++failCount; successStreak = 0;
            } else {
                job->frayxelAccepted = accepted;
                if (recordFailed) {
                    ++failCount; successStreak = 0;
                    if (submittedFailed || recordStatus == FXRT_DEVICE_LOST) {
                        sc->streamBroken.store(true, std::memory_order_release);
                        FXLOG("Frayxel stream disabled for this swapchain (%s, status=%d); skipping SDK until swapchain destroyed",
                              submittedFailed ? "submitted failed" : "DEVICE_LOST", recordStatus);
                    }
                } else if (failCount > 0) {
                    ++successStreak;
                    if (successStreak >= 60) {
                        FXLOG("Frayxel record stable after %d failure(s)", failCount);
                        failCount = 0; successStreak = 0;
                    }
                }
                FXTRACE("worker record ok slot=%u gen=%d accepted=%d failed=%d failCount=%d",
                        curSlot, job->genCount, (int)accepted, (int)recordFailed, failCount);
            }
            const bool failedThisJob = recordFailed || !recOk || (failCount > 0 && successStreak == 0);
            if (failedThisJob) {
                const bool broken = sc->streamBroken.load(std::memory_order_acquire) ||
                                    submittedFailed || recordStatus == FXRT_DEVICE_LOST;
                if (!broken && g_fx.api.reset) {
                    int rr;
                    { std::lock_guard<std::mutex> sl(sc->sdkMutex); rr = g_fx.api.reset(s.stream); }
                    if (rr != FXRT_OK) FXLOG("Frayxel reset after failure returned %d: %s", rr, g_fx.api.lastError());
                }
                if (broken) {
                    // submitted 失败/DEVICE_LOST：stream 状态保留但不再调用，等交换链销毁时释放。
                    failCount = 0; successStreak = 0;
                } else if (failCount >= 2) {
                    int prev = sc->suspendGenFrames.exchange(30, std::memory_order_acq_rel);
                    if (prev == 0)
                        FXLOG("Frayxel record failures x%d (%s); 30-frame generation cooldown", failCount, g_fx.api.lastError());
                    failCount = 0; successStreak = 0;
                }
            }
            if (!job->fail && !job->skipFrayxel && fenceReady && job->frayxelAccepted && submitNs != 0 &&
                (g_global->cfg.timing || g_global->cfg.gpuGovernor)) {
                sc->gpuSlotSubmitNs[curSlot].store(submitNs, std::memory_order_relaxed);
                sc->gpuSlotSeq[curSlot].fetch_add(1, std::memory_order_release);
            }
        } else {
            // acquire/录制前置失败（旧兜底分支）：等 appSem 信号被消费，避免挂起。
            VkPipelineStageFlags st = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
            VkResult sr;
            { std::lock_guard<std::mutex> al(d->asyncLock);
              sr = fxSubmit2(d, d->asyncQueue, VK_NULL_HANDLE, &s.appSem[curSlot], &st, 1,
                             &s.presentSem[curSlot][0], 1, VK_NULL_HANDLE); }
            job->presentSemValid = (sr == VK_SUCCESS);
            if (sr == VK_SUCCESS) FXLOG("async fallback submitted (slot %u gen=%d fail)", curSlot, job->genCount);
            else FXLOG("async fallback submit failed %d (slot %u); presenter waits appSem", (int)sr, curSlot);
        }
        {
            std::lock_guard<std::mutex> jl(sc->jobLock);
            sc->jobs.push_back(job);
            sc->jobCond.notify_one();
            FXTRACE("worker pushed job slot=%u gen=%d fail=%d", curSlot, job->genCount, (int)job->fail);
        }
    }
}

static void fxPresenterRetire(FxSwapchain* sc, FxStream& s) {
    for (auto it = sc->retireQ.begin(); it != sc->retireQ.end(); ) {
        uint32_t slot = *it;
        int ret;
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); ret = g_fx.api.retire(s.stream, slot); }
        if (ret == FXRT_OK) {
            if (g_global->cfg.timing && g_fx.api.pollTiming) {
                for (;;) {
                    FxRtTiming tm{}; tm.structSize = sizeof(tm);
                    int pr;
                    { std::lock_guard<std::mutex> sl(sc->sdkMutex); pr = g_fx.api.pollTiming(s.stream, &tm); }
                    if (pr != FXRT_OK) break;
                    if (tm.validMask) {
                        { static std::atomic<uint64_t> tlog{0}; uint64_t tn = ++tlog; if (tn <= 2 || (tn % 240) == 0) FXLOG("timing flow=%.3fms fusion=%.3fms", tm.flowMs, tm.fusionMs); }
                        fxNoteTiming(sc, slot < FXRT_SLOT_COUNT ? sc->retireGen[slot] : 0, tm);
                    }
                }
            }
            FXDIAG("retire slot=%u OK", slot);
            std::lock_guard<std::mutex> jl(sc->jobLock);
            if (slot < FXRT_SLOT_COUNT) sc->slotBusy[slot] = false;
            sc->retirePending.fetch_sub(1, std::memory_order_release);
            sc->drainCond.notify_all();
            it = sc->retireQ.erase(it);
        } else if (ret != FXRT_NOT_READY) {
            FXLOG("async retire returned %d", ret);
            std::lock_guard<std::mutex> jl(sc->jobLock);
            if (slot < FXRT_SLOT_COUNT) sc->slotBusy[slot] = false;
            sc->retirePending.fetch_sub(1, std::memory_order_release);
            sc->drainCond.notify_all();
            it = sc->retireQ.erase(it);
        } else {
            ++it;
        }
    }
}

static double fxSteadyNs() {
    return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// presenter 线程轮询各 slot 提交后的 GPU fence：测量 submit -> fence signaled 延迟 EMA，
// 并在 FRAYXEL_GPU_GOVERNOR=1 时更新闭环降载档位（>1.5×frame 连续30样本升档，<0.75×frame 连续15样本降档）。
static void fxPollGpuLatency(FxSwapchain* sc, FxDevice* d, FxStream& s, uint64_t* polledSeq) {
    if (!sc || !d || !d->waitForFences) return;
    const FxLayerConfig& c = g_global->cfg;
    if (!(c.timing || c.gpuGovernor)) return;
    const double nowNs = fxSteadyNs();
    for (uint32_t i = 0; i < FXRT_SLOT_COUNT; ++i) {
        const uint64_t seq = sc->gpuSlotSeq[i].load(std::memory_order_acquire);
        if (seq == 0 || seq == polledSeq[i]) continue;
        VkFence f = s.fence[i];
        if (f == VK_NULL_HANDLE) continue;
        VkResult r = d->waitForFences(d->device, 1, &f, VK_TRUE, 0);
        if (r == VK_TIMEOUT) continue;
        polledSeq[i] = seq;
        if (r != VK_SUCCESS) continue;
        const uint64_t submitNs = sc->gpuSlotSubmitNs[i].load(std::memory_order_relaxed);
        const double delayNs = nowNs - (double)submitNs;
        if (!(delayNs > 0.0) || delayNs > 500'000'000.0) continue;
        sc->gpuDelayEmaNs = sc->gpuDelayEmaNs <= 0.0 ? delayNs : (sc->gpuDelayEmaNs * 0.8 + delayNs * 0.2);
        sc->gpuDelaySamples++;
        sc->gpuDelayMs.store(sc->gpuDelayEmaNs / 1e6, std::memory_order_relaxed);
        if (!c.gpuGovernor) continue;
        const double frameNs = sc->gpuFrameNs.load(std::memory_order_relaxed);
        const double ratio = frameNs > 0.0 ? sc->gpuDelayEmaNs / frameNs : 0.0;
        if (ratio > 1.5) { sc->gpuGovLateStreak++; sc->gpuGovEarlyStreak = 0; }
        else if (ratio < 0.75) { sc->gpuGovEarlyStreak++; sc->gpuGovLateStreak = 0; }
        else { sc->gpuGovLateStreak = 0; sc->gpuGovEarlyStreak = 0; }
        int stage = sc->gpuGovStage.load(std::memory_order_relaxed);
        if (sc->gpuGovLateStreak >= 30 && stage < 2) {
            stage++;
            sc->gpuGovStage.store(stage, std::memory_order_relaxed);
            sc->gpuGovLateStreak = 0; sc->gpuGovEarlyStreak = 0;
            FXLOG("GPU latency governor: stage %d (delay %.2fms / frame %.2fms = %.2fx, samples=%lld)",
                  stage, sc->gpuDelayEmaNs / 1e6, frameNs / 1e6, ratio, (long long)sc->gpuDelaySamples);
        } else if (sc->gpuGovEarlyStreak >= 15 && stage > 0) {
            stage--;
            sc->gpuGovStage.store(stage, std::memory_order_relaxed);
            sc->gpuGovLateStreak = 0; sc->gpuGovEarlyStreak = 0;
            FXLOG("GPU latency governor: restore stage %d (delay %.2fms / frame %.2fms = %.2fx, samples=%lld)",
                  stage, sc->gpuDelayEmaNs / 1e6, frameNs / 1e6, ratio, (long long)sc->gpuDelaySamples);
        }
    }
}

static double fxSyncWaitUntil(FxSwapchain* sc, double dueNs) {
    const double startNs = fxSteadyNs();
    for (;;) {
        if (sc->stop.load()) break;
        double remain = dueNs - fxSteadyNs();
        if (remain <= 0.0) break;
        double slice = std::min(remain, 1'000'000.0);
        std::this_thread::sleep_for(std::chrono::nanoseconds((int64_t)slice));
    }
    return fxSteadyNs() - startNs;
}

static int fxDisplayHz(const FxSwapchain* sc) {
    if (g_global->cfg.displayHz > 0) return g_global->cfg.displayHz;
    if (g_global->cfg.displayHzAuto) return sc->autoDisplayHz.load(std::memory_order_relaxed);
    return 0;
}

static void fxPollPresentFences(FxSwapchain* sc, FxDevice* d) {
    if (!g_global->cfg.displayHzAuto) return;
    if (!d || !d->waitForFences || sc->presentFences.empty()) {
        if (!sc->autoDisplayWarned) {
            sc->autoDisplayWarned = true;
            FXLOG("FRAYXEL_DISPLAY_HZ=auto: present fences unavailable (swapchain_maintenance1 not enabled); use explicit FRAYXEL_DISPLAY_HZ=N");
        }
        return;
    }
    if (sc->presentFenceSeen.size() != sc->presentFences.size())
        sc->presentFenceSeen.assign(sc->presentFences.size(), 0);
    const double nowNs = fxSteadyNs();
    bool any = false;
    for (size_t i = 0; i < sc->presentFences.size(); ++i) {
        VkFence f = sc->presentFences[i];
        if (!f) continue;
        VkResult r = d->waitForFences(d->device, 1, &f, VK_TRUE, 0);
        if (r == VK_SUCCESS) {
            if (!sc->presentFenceSeen[i]) {
                sc->presentFenceSeen[i] = 1;
                any = true;
                if (sc->presentFencePollLastNs > 0.0) {
                    double dt = nowNs - sc->presentFencePollLastNs;
                    if (dt > 1'000'000.0 && dt < 50'000'000.0) {
                        sc->measuredDisplayNs = sc->measuredDisplayNs <= 0.0 ? dt
                            : (sc->measuredDisplayNs * 0.95 + dt * 0.05);
                        sc->displaySamples++;
                    }
                }
                sc->presentFencePollLastNs = nowNs;
            }
        } else if (r == VK_TIMEOUT && sc->presentFenceSeen[i]) {
            sc->presentFenceSeen[i] = 0;
        }
    }
    (void)any;
    if (g_global->cfg.displayHzAuto && sc->displaySamples >= 16 && sc->measuredDisplayNs > 0.0) {
        static const int rates[] = {24, 30, 48, 50, 60, 72, 75, 90, 100, 120, 144, 165, 180, 240};
        const double est = 1e9 / sc->measuredDisplayNs;
        int best = 0; double bestDiff = 1e30;
        for (int r : rates) {
            double diff = std::fabs((double)r - est);
            if (diff < bestDiff) { bestDiff = diff; best = r; }
        }
        // 迟滞稳定：只在估算稳定落入某个标准刷新率时切换，并且候选需连续出现 8 个样本才提交，
        // 避免 auto 在 48/50/60/72/75 等值间来回抖动导致 deadline/动态 FIFO 行为反复切换。
        if (best > 0 && bestDiff <= std::max(2.0, est * 0.025)) {
            if (best == sc->autoDisplayHz.load(std::memory_order_relaxed)) {
                sc->candidateDisplayHz = 0;
                sc->candidateDisplaySamples = 0;
            } else if (best == sc->candidateDisplayHz) {
                sc->candidateDisplaySamples++;
                if (sc->candidateDisplaySamples >= 8) {
                    sc->autoDisplayHz.store(best, std::memory_order_relaxed);
                    sc->candidateDisplayHz = 0;
                    sc->candidateDisplaySamples = 0;
                    FXLOG("auto display estimate: %.2f ms -> %d Hz", sc->measuredDisplayNs / 1e6, best);
                }
            } else {
                sc->candidateDisplayHz = best;
                sc->candidateDisplaySamples = 1;
            }
        } else {
            sc->candidateDisplayHz = 0;
            sc->candidateDisplaySamples = 0;
        }
    }
}

static bool fxPrepareOwnPresentFence(FxDevice* d, VkFence f, VkFence& out) {
    out = VK_NULL_HANDLE;
    if (!d || !f || !d->waitForFences || !d->resetFences) return false;
    VkResult wr = d->waitForFences(d->device, 1, &f, VK_TRUE, 2'000'000ull);
    if (wr != VK_SUCCESS) {
        static std::atomic<uint64_t> pflog{0};
        uint64_t pn = ++pflog;
        if (pn <= 2 || (pn % 240) == 0)
            FXTRACE("present fence wait failed %d; skip attaching own fence", (int)wr);
        return false;
    }
    VkResult rr = d->resetFences(d->device, 1, &f);
    if (rr != VK_SUCCESS) {
        static std::atomic<uint64_t> rflog{0};
        uint64_t rn = ++rflog;
        if (rn <= 2 || (rn % 240) == 0)
            FXTRACE("present fence reset failed %d; skip attaching own fence", (int)rr);
        return false;
    }
    out = f;
    return true;
}

static void fxPresentGenItem(FxSwapchain* sc, FxStream& s, const FxSwapchain::Job& job, int j) {
    FxDevice* d = sc->d;
    const uint32_t curSlot = job.slot;
    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.swapchainCount = 1;
    pi.pSwapchains = &sc->sc;
    uint32_t idx = 0;
    pi.pImageIndices = &idx;
    const bool appHasOwnId = job.appPresentId1Valid || job.appPresentId2Valid;
                idx = job.genIndices[j];
                VkSemaphore ws = job.useAcquireSemForGen ? s.genAcquireSem[curSlot][j] : s.presentSem[curSlot][j];
                pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &ws;
                VkPresentInfoKHR genPi = pi;
                VkPresentId2KHR pid{};
                uint64_t pidVal = 0;
                if (sc->presentWaitActive && !appHasOwnId) {
                    pidVal = ++sc->presentIdSeq;
                    pid.sType = VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR;
                    pid.pNext = genPi.pNext;
                    pid.swapchainCount = 1;
                    pid.pPresentIds = &pidVal;
                    genPi.pNext = &pid;
                }
                VkSwapchainPresentFenceInfoKHR pfInfo{};
                VkFence pfence = VK_NULL_HANDLE;
                if (sc->swapchainMaintActive && idx < sc->presentFences.size()) {
                    VkFence candidate = sc->presentFences[idx];
                    if (candidate && fxPrepareOwnPresentFence(d, candidate, pfence)) {
                        pfInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR;
                        pfInfo.pNext = genPi.pNext;
                        pfInfo.swapchainCount = 1;
                        pfInfo.pFences = &pfence;
                        genPi.pNext = &pfInfo;
                    }
                }
                VkSwapchainPresentModeInfoKHR genModeInfo{};
                VkPresentModeKHR genMode = job.appPresentModeValid ? job.appPresentMode : sc->usedPresentMode;
                if (sc->fifoLatestDynamic && !job.appPresentModeValid) {
                    // 动态模式在 present 之间是持久的：deadline 作业用 LATEST_READY，
                    // 非 deadline 作业必须显式写回 orig FIFO/FIFO_RELAXED，否则会一直保持不限速。
                    genMode = job.deadline ? VK_PRESENT_MODE_FIFO_LATEST_READY_KHR : sc->origPresentMode;
                }
                const bool genAttachMode = job.appPresentModeValid || sc->fifoLatestDynamic;
                if (genAttachMode) {
                    genModeInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR;
                    genModeInfo.pNext = genPi.pNext;
                    genModeInfo.swapchainCount = 1;
                    genModeInfo.pPresentModes = &genMode;
                    genPi.pNext = &genModeInfo;
                }
                uint32_t genPresentIndex = (uint32_t)j;
                FxLSFGVKPresentInfo genApiInfo{FX_LSFGVK_TYPE_PRESENT_INFO, genPi.pNext, 1, &genPresentIndex};
                if (job.timingValid) {
                    genApiInfo.pNext = genPi.pNext;
                    genPi.pNext = &genApiInfo;
                }
                VkPresentTimingInfoEXT tiMh{};
                VkPresentTimingsInfoEXT tsiMh{};
                if (job.timingValid) {
                    tiMh.sType = VK_STRUCTURE_TYPE_PRESENT_TIMING_INFO_EXT;
                    tiMh.timeDomainId = job.timeDomain;
                    tiMh.presentStageQueries = job.timingStage;
                    tsiMh.sType = VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT;
                    tsiMh.pNext = genPi.pNext;
                    tsiMh.swapchainCount = 1;
                    tsiMh.pTimingInfos = &tiMh;
                    genPi.pNext = &tsiMh;
                }
                VkResult pr;
                {
                    sc->wsiTake();
                    std::lock_guard<std::mutex> al(d->asyncLock);
                    pr = d->presentKHR(d->asyncQueue, &genPi);
                    sc->wsiGive();
                }
                FXTRACE("async present gen %d idx=%u id=%llu fence=%d -> %d", j, idx, (unsigned long long)pidVal, (int)(pfence != VK_NULL_HANDLE), (int)pr);
                if (pr != VK_SUCCESS && pr != VK_SUBOPTIMAL_KHR) {
                    { std::lock_guard<std::mutex> jl(sc->jobLock); if (sc->deferredResult == VK_SUCCESS || pr == VK_ERROR_OUT_OF_DATE_KHR) sc->deferredResult = pr; }
                    FXLOG("async present gen %d failed %d", j, (int)pr);
                }
}

static void fxPresentRealItem(FxSwapchain* sc, FxStream& s, const FxSwapchain::Job& job) {
    FxDevice* d = sc->d;
    const uint32_t curSlot = job.slot;
    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.swapchainCount = 1;
    pi.pSwapchains = &sc->sc;
    uint32_t idx = 0;
    pi.pImageIndices = &idx;
            idx = job.realIndex;
            VkSemaphore ws = job.presentSemValid ? s.presentSem[curSlot][job.fail ? 0 : job.genCount] : s.appSem[curSlot];
            pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &ws;
            VkPresentInfoKHR realPi = pi;
            VkPresentId2KHR pid{};
            VkPresentIdKHR pid1{};
            uint64_t pidVal = 0;
            if (job.appPresentId2Valid) {
                // 转发应用自己的 VkPresentId2KHR（vkd3d-proton 的 vkWaitForPresent2KHR 依赖它）
                pid.sType = VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR;
                pid.pNext = realPi.pNext;
                pid.swapchainCount = 1;
                pid.pPresentIds = &job.appPresentId2;
                realPi.pNext = &pid;
            } else if (job.appPresentId1Valid) {
                // 转发应用自己的 VkPresentIdKHR（VK_KHR_present_id / present_wait）
                pid1.sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR;
                pid1.pNext = realPi.pNext;
                pid1.swapchainCount = 1;
                pid1.pPresentIds = &job.appPresentId1;
                realPi.pNext = &pid1;
            } else if (sc->presentWaitActive) {
                pidVal = ++sc->presentIdSeq;
                pid.sType = VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR;
                pid.pNext = realPi.pNext;
                pid.swapchainCount = 1;
                pid.pPresentIds = &pidVal;
                realPi.pNext = &pid;
            }
            VkSwapchainPresentFenceInfoKHR pfInfo{};
            VkFence pfence = VK_NULL_HANDLE;
            if (job.appPresentFenceValid) {
                // 转发应用的 present fence（交换链维护1）；不再使用本层自己的 presentFences[idx]，
                // 避免等一个未挂到 present 上、永远不会被 signal 的 fence。
                pfInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR;
                pfInfo.pNext = realPi.pNext;
                pfInfo.swapchainCount = 1;
                pfInfo.pFences = &job.appPresentFence;
                realPi.pNext = &pfInfo;
            } else if (sc->swapchainMaintActive && idx < sc->presentFences.size()) {
                VkFence candidate = sc->presentFences[idx];
                if (candidate && fxPrepareOwnPresentFence(d, candidate, pfence)) {
                    pfInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR;
                    pfInfo.pNext = realPi.pNext;
                    pfInfo.swapchainCount = 1;
                    pfInfo.pFences = &pfence;
                    realPi.pNext = &pfInfo;
                }
            }
            VkSwapchainPresentModeInfoKHR realModeInfo{};
            VkPresentModeKHR realMode = job.appPresentModeValid ? job.appPresentMode : sc->usedPresentMode;
            if (sc->fifoLatestDynamic && !job.appPresentModeValid) {
                // 与生成帧一致：非 deadline 作业显式写回 orig FIFO/FIFO_RELAXED，恢复驱动限速。
                realMode = job.deadline ? VK_PRESENT_MODE_FIFO_LATEST_READY_KHR : sc->origPresentMode;
            }
            const bool realAttachMode = job.appPresentModeValid || sc->fifoLatestDynamic;
            if (realAttachMode) {
                realModeInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR;
                realModeInfo.pNext = realPi.pNext;
                realModeInfo.swapchainCount = 1;
                realModeInfo.pPresentModes = &realMode;
                realPi.pNext = &realModeInfo;
            }
            uint32_t realPresentIndex = (uint32_t)(job.fail ? 0 : job.genCount);
            FxLSFGVKPresentInfo realApiInfo{FX_LSFGVK_TYPE_PRESENT_INFO, realPi.pNext, 1, &realPresentIndex};
            if (job.timingValid) {
                realApiInfo.pNext = realPi.pNext;
                realPi.pNext = &realApiInfo;
            }
            VkPresentTimingInfoEXT tiMh{};
            VkPresentTimingsInfoEXT tsiMh{};
            VkPresentTimingsInfoEXT appTsi{};
            VkPresentTimingInfoEXT appTi{};
            if (job.appTimingValid) {
                // 转发应用自己的 present timing 请求（present timing EXT）。
                // 若同帧携带 MangoHud Next 的 LSFGVKPresentQuery（job.timingValid），按其协议要求
                // 用查询提供的 timeDomainId/presentStageQueries 覆盖该请求字段，MangoHud 才能取到
                // 本层的呈现 timing；应用其余字段（flags/targetTime/targetTimeDomainPresentStage）保持不变。
                appTi = job.appTimingInfo;
                if (job.timingValid) {
                    appTi.timeDomainId = job.timeDomain;
                    appTi.presentStageQueries = job.timingStage;
                }
                appTsi.sType = VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT;
                appTsi.pNext = realPi.pNext;
                appTsi.swapchainCount = 1;
                appTsi.pTimingInfos = &appTi;
                realPi.pNext = &appTsi;
            } else if (job.timingValid) {
                tiMh.sType = VK_STRUCTURE_TYPE_PRESENT_TIMING_INFO_EXT;
                tiMh.timeDomainId = job.timeDomain;
                tiMh.presentStageQueries = job.timingStage;
                tsiMh.sType = VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT;
                tsiMh.pNext = realPi.pNext;
                tsiMh.swapchainCount = 1;
                tsiMh.pTimingInfos = &tiMh;
                realPi.pNext = &tsiMh;
            }
            VkResult pr;
            {
                sc->wsiTake();
                std::lock_guard<std::mutex> al(d->asyncLock);
                pr = d->presentKHR(d->asyncQueue, &realPi);
                sc->wsiGive();
            }
            FXTRACE("async present real idx=%u id=%llu fence=%d -> %d", idx, (unsigned long long)pidVal, (int)(pfence != VK_NULL_HANDLE), (int)pr);
            if (pr != VK_SUCCESS && pr != VK_SUBOPTIMAL_KHR) {
                { std::lock_guard<std::mutex> jl(sc->jobLock); if (sc->deferredResult == VK_SUCCESS || pr == VK_ERROR_OUT_OF_DATE_KHR) sc->deferredResult = pr; }
                FXLOG("async present real failed %d", (int)pr);
            }
        }

struct FxPresentItem {
    std::shared_ptr<FxSwapchain::Job> job;
    int frameJ = 0;
    bool real = false;
    double dueNs = 0.0;
    bool timed = false;
};

static void fxPresenterMain(FxSwapchain* sc) {
    FxDevice* d = sc->d;
    FxStream& s = sc->stream;
    fxShimBindDevice(d);
    std::deque<FxPresentItem> pending;
    uint64_t gpuPolledSeq[FXRT_SLOT_COUNT]{};
    const bool fifoMode = (sc->usedPresentMode == VK_PRESENT_MODE_FIFO_KHR ||
                           sc->usedPresentMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR ||
                           sc->usedPresentMode == VK_PRESENT_MODE_FIFO_LATEST_READY_KHR);
    for (;;) {
        fxFlushStatsWrite();
        fxPresenterRetire(sc, s);
        fxPollPresentFences(sc, d);
        fxPollGpuLatency(sc, d, s, gpuPolledSeq);
        {
            std::unique_lock<std::mutex> jl(sc->jobLock);
            while (!sc->jobs.empty()) {
                auto job = sc->jobs.front();
                sc->jobs.pop_front();
                const bool timedJob = job->deadline && job->deadlineNs > 0.0;
                const double targetNs = timedJob ? job->deadlineNs : 0.0;
                if (timedJob) {
                    const double nowNs = fxSteadyNs();
                    if (!sc->presentDueInit) {
                        sc->presentDueInit = true;
                        sc->presentDueNextNs = (double)job->timestampNs;
                    }
                    if (g_global->cfg.arrivalHold) {
                        // afmf-linux 式 arrival-relative：每对从到达时刻重新锚定，不累计跨 job 全局网格
                        sc->arrivalHoldNextNs = std::max((double)job->timestampNs, nowNs - targetNs);
                    } else if (sc->presentDueNextNs < nowNs - targetNs) {
                        double missed = std::floor((nowNs - targetNs - sc->presentDueNextNs) / targetNs) + 1.0;
                        if (missed < 1.0) missed = 1.0;
                        if (missed > 2.0) {
                            // 落后超过两个周期：软对齐到当前时刻，吸收空槽计入诊断，避免之后一次性大跳
                            sc->presentDueNextNs = nowNs - targetNs;
                            uint64_t soft = sc->presentSoftSkip + (uint64_t)missed;
                            sc->presentSoftSkip = soft;
                            ++sc->softAlignCount;
                            if ((sc->softAlignCount % 64) == 0)
                                FXTRACE("deadline soft align %.2f ms slots=%llu total=%llu",
                                        missed * targetNs / 1e6, (unsigned long long)missed, (unsigned long long)soft);
                        } else {
                            sc->presentDueNextNs += missed * targetNs;
                            const uint64_t lateTotal = sc->presentLateSlots.fetch_add((uint64_t)missed, std::memory_order_relaxed) + (uint64_t)missed;
                            FXTRACE("deadline skip %.2f ms slots=%llu total=%llu", missed * targetNs / 1e6,
                                    (unsigned long long)missed, (unsigned long long)lateTotal);
                        }
                    }
                    // 限制网格超前量：连续 deadline 网格按整数槽消费 (n+1)T，而真实应用间隔可能是
                    // 非整数槽（30fps→144fps: 4.8 槽）；n=4 作业会每次多消耗 0.2 槽，累计正偏置使
                    // real 帧 due 越过下一应用帧到达，触发图像预算削减。这里将网格起点钳在到达后
                    // 0.5T 内，保持连续网格节拍同时消除正漂移；处理顺序仍由 pending FIFO 保证。
                    // 根据本作业生成数和应用帧间隔快照，给 real 帧留出到达下一应用帧前的预算余量：
                    // maxAhead + genCount*T <= 0.95*intervalSnapNs，同时最多超前 0.5T。
                    double aheadLimit = targetNs * 0.5;
                    if (job->intervalSnapNs > 0.0) {
                        const double byN = job->intervalSnapNs * 0.95 - (double)job->genCount * targetNs;
                        aheadLimit = std::clamp(byN, 0.0, targetNs * 0.5);
                    }
                    const double maxAhead = (double)job->timestampNs + aheadLimit;
                    if (!g_global->cfg.arrivalHold && sc->presentDueNextNs > maxAhead) {
                        const double shift = sc->presentDueNextNs - maxAhead;
                        sc->presentDueNextNs = maxAhead;
                        static std::atomic<uint64_t> alog{0};
                        uint64_t an = ++alog;
                        if (an <= 2 || (an % 240) == 0)
                            FXTRACE("deadline align -%.2f ms (grid ahead of arrival, limit=%.2f ms)", shift / 1e6, aheadLimit / 1e6);
                    }
                }
                auto addItem = [&](int frameJ, bool isReal, double dueNs, bool timed) {
                    FxPresentItem it;
                    it.job = job;
                    it.frameJ = frameJ;
                    it.real = isReal;
                    it.dueNs = dueNs;
                    it.timed = timed;
                    pending.push_back(std::move(it));
                };
                const bool arrivalTimed = timedJob && g_global->cfg.arrivalHold;
                if (arrivalTimed && sc->arrivalHoldNextNs < fxSteadyNs() - targetNs)
                    sc->arrivalHoldNextNs = fxSteadyNs() - targetNs;
                auto nextDue = [&]() -> double {
                    if (arrivalTimed) {
                        // arrival-relative 均匀铺开：每个输出间隔 job.holdNs（= 到达间隔/(n+1)）
                        const double h = std::clamp(job->holdNs > 0.0 ? job->holdNs : targetNs, 500'000.0, 40'000'000.0);
                        const double due = sc->arrivalHoldNextNs;
                        sc->arrivalHoldNextNs = due + h;
                        return due;
                    }
                    const double due = sc->presentDueNextNs;
                    sc->presentDueNextNs += targetNs;
                    return due;
                };
                if (!job->fail && job->genCount > 0 && (job->presentSemValid || job->useAcquireSemForGen)) {
                    for (int j = 0; j < job->genCount; ++j) {
                        if (timedJob) addItem(j, false, nextDue(), true);
                        else addItem(j, false, 0.0, false);
                    }
                }
                double realDue = 0.0;
                bool realTimed = false;
                if (timedJob) {
                    realDue = nextDue();
                    realTimed = true;
                } else if (!fifoMode && g_global->cfg.pacing && job->holdNs > 0.0) {
                    realDue = fxSteadyNs() + job->holdNs;
                    realTimed = true;
                }
                addItem(job->genCount, true, realDue, realTimed);
            }
            fxSetPendingDepth(sc, (uint32_t)pending.size());
        }
        if (pending.empty()) {
            fxSetPendingDepth(sc, 0);
            std::unique_lock<std::mutex> jl(sc->jobLock);
            if (sc->jobs.empty()) {
                // 必须等 worker 真正退出后再结束：worker 可能已从 workQ 取出作业、尚未 push 到 jobs；
                // 仅按 jobs.empty() 退出会丢弃该作业、泄漏已 acquire 图像与未 retire 槽。
                if (sc->stop.load() && sc->retireQ.empty() && sc->workerDone.load(std::memory_order_acquire)) break;
                if (sc->stop.load()) {
                    jl.unlock();
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                } else {
                    sc->jobCond.wait_for(jl, std::chrono::milliseconds(1), [&] { return sc->stop.load() || !sc->jobs.empty(); });
                }
            }
            continue;
        }
        // 注意：不能在等待 due 之前 move 出 pending.front() 的 shared_ptr，否则 continue 后
        // pending.front().job 为空，到期真正呈现时会解引用空指针崩溃。
        {
            const FxPresentItem& front = pending.front();
            if (front.timed && !sc->stop.load()) {
                const double nowNs = fxSteadyNs();
                if (nowNs < front.dueNs) {
                    // 应用线程正在等待 Frayxel slot 时，不再为了保持未来 deadline 而睡到 due：
                    // 立即呈现队首帧，让最早作业尽快走到 real 帧并 retire，释放 slot 解除应用阻塞。
                    const bool slotPress = sc->slotPressure.load(std::memory_order_relaxed);
                    const bool queuePress = pending.size() > (size_t)fxPendingQueueLimit(sc);
                    if (slotPress || queuePress) {
                        static std::atomic<uint64_t> splog{0};
                        uint64_t sn = ++splog;
                        if (sn <= 2 || (sn % 240) == 0)
                            FXTRACE("presenter skip due wait under %s pressure (remain=%.2f ms pending=%zu)",
                                    slotPress ? "slot" : "queue", (front.dueNs - nowNs) / 1e6, pending.size());
                    } else {
                        const double remain = front.dueNs - nowNs;
                        constexpr double kSpinNs = 80'000.0; // 最后 80us 精确自旋/让出，消除 1ms 条件变量轮询的提交抖动
                        if (remain > kSpinNs) {
                            const double waitNs = std::min(remain - kSpinNs, 1'000'000.0);
                            const auto wakeTp = std::chrono::steady_clock::now() + std::chrono::nanoseconds((int64_t)waitNs);
                            std::unique_lock<std::mutex> jl(sc->jobLock);
                            const size_t jobsBeforeWait = sc->jobs.size();
                            const bool woken = sc->jobCond.wait_until(jl, wakeTp, [&] {
                                return sc->stop.load() || sc->jobs.size() > jobsBeforeWait;
                            });
                            if (woken && !sc->stop.load() && sc->jobs.size() > jobsBeforeWait &&
                                g_global->cfg.arrivalHold) {
                                // 下一对真实帧已到达：结束当前 hold，立即呈现所有已排定输出（参考 afmf job_count>=2 提前结束 hold）
                                const double cutNow = fxSteadyNs();
                                for (auto& it : pending) {
                                    if (it.timed && it.dueNs > cutNow) it.dueNs = cutNow;
                                }
                            }
                        } else {
                            while (!sc->stop.load(std::memory_order_relaxed) && fxSteadyNs() < front.dueNs)
                                std::this_thread::yield();
                        }
                        continue;
                    }
                }
            }
        }
        // 统计真实呈现滞后（已到期且晚于目标一个周期以上才轮到呈现），供计划器限流；
        // 稀疏输出/网格快进导致的首项晚 <T 不计入，避免削减生成后的自激螺旋。
        if (pending.front().timed && pending.front().job && pending.front().job->deadlineNs > 0.0 &&
            g_global->cfg.fpsTarget > 0) {
            const double tTargetNs = pending.front().job->deadlineNs;
            const double lateNs = fxSteadyNs() - pending.front().dueNs;
            // arrival-hold 的 deadlineNs 是每输出 hold（不是目标周期 T）：按整对时长 = hold*(n+1) 作为滞后阈值，
            // 避免把正常均匀铺开的帧误报 overdue 并触发过度削减生成。
            const double overdueLimit = g_global->cfg.arrivalHold
                ? tTargetNs * (double)(pending.front().job->genCount + 1) * 1.1 : tTargetNs * 1.1;
            if (lateNs > overdueLimit) {
                const uint64_t overdueTotal = sc->presentOverdue.fetch_add(1, std::memory_order_relaxed) + 1;
                static std::atomic<uint64_t> olog{0};
                uint64_t on = ++olog;
                if (on <= 10 || (on % 240) == 0)
                    FXTRACE("present overdue %.2f ms (> %.2f ms) total=%llu", lateNs / 1e6, tTargetNs * 1.1 / 1e6,
                            (unsigned long long)overdueTotal);
            }
        }
        FxPresentItem item = std::move(pending.front());
        pending.pop_front();
        fxSetPendingDepth(sc, (uint32_t)pending.size());
        if (item.real) {
            fxPresentRealItem(sc, s, *item.job);
            {
                double latNs = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - item.job->arrival).count();
                fxNoteJobLatency(sc, latNs);
            }
            const uint32_t curSlot = item.job->slot;
            FXDIAG("presenter job done slot=%u gen=%d fail=%d accepted=%d", curSlot, item.job->genCount, (int)item.job->fail, (int)item.job->frayxelAccepted);
            {
                std::lock_guard<std::mutex> jl(sc->jobLock);
                if (item.job->frayxelAccepted) {
                    sc->retireGen[curSlot] = item.job->fail ? 0 : item.job->genCount;
                    sc->retireQ.push_back(curSlot);
                    sc->retirePending.fetch_add(1, std::memory_order_release);
                } else {
                    // 未向 SDK submitted（record 被拒、冷却跳过、失败回退）的 slot 不调用 retire，
                    // 直接释放 slotBusy；命令缓冲 fence 由该 slot 下一次 worker 录制前 wait/reset。
                    if (curSlot < FXRT_SLOT_COUNT) sc->slotBusy[curSlot] = false;
                }
                sc->inFlight--;
                sc->inFlightCost -= (item.job->reservedCost > 0 ? item.job->reservedCost : (item.job->genCount + 1));
                if (sc->inFlightCost < 0) sc->inFlightCost = 0;
                sc->drainCond.notify_all();
            }
        } else {
            fxPresentGenItem(sc, s, *item.job, item.frameJ);
        }
    }
}

static void fxStartThreads(FxSwapchain* sc) {
    if (sc->threadsStarted) return;
    sc->stop.store(false);
    sc->workerDone.store(false, std::memory_order_release);
    for (uint32_t i = 0; i < FXRT_SLOT_COUNT; ++i) {
        sc->gpuSlotSeq[i].store(0, std::memory_order_release);
        sc->gpuSlotSubmitNs[i].store(0, std::memory_order_relaxed);
    }
    sc->presenter = std::thread(fxPresenterMain, sc);
    sc->worker = std::thread(fxWorkerMain, sc);
    sc->threadsStarted = true;
    FXLOG("async threads started (asyncQueue=%p family=%u shared=%d)",
          (void*)sc->d->asyncQueue, sc->d->asyncFamily, (int)sc->d->asyncShared);
}

static void fxStopThreads(FxSwapchain* sc) {
    if (!sc->threadsStarted) return;
    sc->stop.store(true);
    {
        std::lock_guard<std::mutex> wl(sc->workLock);
        sc->workCond.notify_all();
    }
    {
        std::lock_guard<std::mutex> jl(sc->jobLock);
        sc->jobCond.notify_all();
        sc->drainCond.notify_all();
    }
    if (sc->worker.joinable()) sc->worker.join();
    if (sc->presenter.joinable()) sc->presenter.join();
    // 双线程都已结束后清理同步状态，防止 DeviceWaitIdle 后重启线程时处理残留作业/计数；正常退出时队列本应为空。
    {
        std::lock_guard<std::mutex> jl(sc->jobLock);
        sc->jobs.clear();
        sc->retireQ.clear();
        sc->retirePending.store(0, std::memory_order_release);
        sc->inFlight = 0;
        sc->inFlightCost = 0;
        for (int i = 0; i < FXRT_SLOT_COUNT; ++i) sc->slotBusy[i] = false;
    }
    {
        std::lock_guard<std::mutex> wl(sc->workLock);
        sc->workQ.clear();
    }
    sc->presentDueInit = false;
    sc->presentDueNextNs = 0.0;
    sc->presentSoftSkip = 0;
    sc->softAlignCount = 0;
    sc->arrivalHoldNextNs = 0.0;
    fxSetPendingDepth(sc, 0);
    sc->slotPressure.store(false, std::memory_order_relaxed);
    sc->syncDueInit = false;
    sc->syncDueNextNs = 0.0;
    for (uint32_t i = 0; i < FXRT_SLOT_COUNT; ++i) {
        sc->gpuSlotSeq[i].store(0, std::memory_order_release);
        sc->gpuSlotSubmitNs[i].store(0, std::memory_order_relaxed);
    }
    sc->workerDone.store(false, std::memory_order_release);
    fxFlushStatsWrite();
    sc->threadsStarted = false;
    FXLOG("async threads stopped");
}


// 目标 FPS 控制器窗口逻辑（两种调度共用）：
// phase 模式：欠账调度自调节输出到目标帧率（见 fxPlanFrame），窗口仅记录（目标不可达时 dropped 累计丢弃的生成帧数）；
// 旧路径（库无 PHASES 或 FRAYXEL_FPS_PHASES=0）：整数 G 爬山 + 无收益锁定。
static void fxFpsWindow(FxSwapchain* sc, double appFps, double outFps, const FxLatencyMetrics& lm) {
    const FxLayerConfig& cfg = g_global->cfg;
    if (cfg.fpsTarget <= 0 || appFps <= 0.1) return;
    const int mm = sc->stream.valid ? sc->stream.multiplier : cfg.multiplier;
    const int maxOut = (int)FX_MAX_OUTPUTS;
    const int gmin = std::clamp(cfg.fpsMinMult, 0, std::min(mm - 1, maxOut));
    int gmax = (cfg.fpsMaxMult > 0) ? std::min(cfg.fpsMaxMult, mm - 1) : (mm - 1);
    gmax = std::clamp(gmax, gmin, maxOut);
    const double target = (double)cfg.fpsTarget;
    const bool phases = sc->stream.valid && sc->stream.hasPhases && cfg.fpsPhases;
    if (phases) {
        uint64_t dropped = 0;
        { std::lock_guard<std::mutex> pl(sc->phaseMtx); dropped = sc->phaseDropped; }
        if (cfg.fpsDebug)
            FXLOG("fpswin app=%.1f out=%.1f target=%d phases=1 gmax=%d dropped=%llu pending=%u/%u hook=%.2fms lat=%.2fms lateSlots=%llu overdue=%llu lateCuts=%llu",
                  appFps, outFps, cfg.fpsTarget, gmax, (unsigned long long)dropped,
                  lm.queueDepth, lm.queueDepthMax, lm.hookBlockMs, lm.latencyMs,
                  (unsigned long long)lm.lateSlots, (unsigned long long)lm.overdue,
                  (unsigned long long)lm.lateCuts);
        return;
    }
    bool minBlocked = false;
    { std::lock_guard<std::mutex> pl(sc->phaseMtx); minBlocked = sc->minFpsBlocked; }
    if (minBlocked) {
        // MIN_FPS 暂停期间 app 帧率 = 输出帧率，不能驱动旧爬山控制器（否则会误判输出不足、锁死错误 G）。
        g_global->fpsMeasuring = false;
        if (cfg.fpsDebug)
            FXLOG("fpswin app=%.1f out=%.1f target=%d minfps=paused (skip legacy controller)",
                  appFps, outFps, cfg.fpsTarget);
        return;
    }
    if (!g_global->fpsInit) {
        g_global->fpsInit = true;
        g_global->fpsDesiredG = gmin;
        g_global->fpsBestG = gmin;
        g_global->fpsPrevOut = outFps;
    } else if (!g_global->fpsLocked) {
        double ratio = target / std::max(outFps, 1.0);
        if (g_global->fpsMeasuring) {
            if (outFps > g_global->fpsPrevOut * 1.02) {
                g_global->fpsBestG = g_global->fpsDesiredG;
                g_global->fpsPrevOut = outFps;
            } else {
                g_global->fpsDesiredG = g_global->fpsBestG;
                g_global->fpsLocked = true;
            }
            g_global->fpsMeasuring = false;
        }
        if (!g_global->fpsLocked) {
            if (ratio > 1.05) {
                if (g_global->fpsDesiredG < gmax) {
                    g_global->fpsDesiredG++;
                    g_global->fpsMeasuring = true;
                } else {
                    g_global->fpsLocked = true;
                }
            } else if (ratio < 0.95) {
                if (g_global->fpsDesiredG > gmin) {
                    g_global->fpsDesiredG--;
                    g_global->fpsBestG = g_global->fpsDesiredG;
                    g_global->fpsPrevOut = outFps;
                }
            }
        }
    }
    if (cfg.fpsDebug)
        FXLOG("fpswin app=%.1f out=%.1f target=%d G=%d best=%d locked=%d measuring=%d pending=%u/%u hook=%.2fms lat=%.2fms",
              appFps, outFps, cfg.fpsTarget, g_global->fpsDesiredG, g_global->fpsBestG,
              (int)g_global->fpsLocked, (int)g_global->fpsMeasuring, lm.queueDepth, lm.queueDepthMax,
              lm.hookBlockMs, lm.latencyMs);
}

static void fxUpdateStats(FxSwapchain* sc, int genCount) {
    std::lock_guard<std::mutex> slk(g_global->statsMtx);
    auto now = std::chrono::steady_clock::now();
    if (g_global->statLast.time_since_epoch().count() == 0) { g_global->statLast = now; g_global->statApp = 0; g_global->statOut = 0; }
    g_global->statApp++; g_global->statOut += (uint32_t)(genCount + 1);
    double dt = std::chrono::duration<double>(now - g_global->statLast).count();
    if (dt >= 1.0) {
        double appFps = g_global->statApp / dt;
        double outFps = g_global->statOut / dt;
        FxLatencyMetrics lm{};
        {
            uint64_t frames = sc->latHookFrames.exchange(0, std::memory_order_relaxed);
            uint64_t blockSum = sc->latHookBlockSumNs.exchange(0, std::memory_order_relaxed);
            uint64_t jobs = sc->latJobCount.exchange(0, std::memory_order_relaxed);
            uint64_t latSum = sc->latJobLatSumNs.exchange(0, std::memory_order_relaxed);
            lm.hookBlockMs = frames > 0 ? (double)blockSum / (double)frames / 1e6 : 0.0;
            lm.latencyMs = jobs > 0 ? (double)latSum / (double)jobs / 1e6 : 0.0;
            lm.queueDepth = sc->pendingDepth.load(std::memory_order_relaxed);
            lm.queueDepthMax = (uint32_t)sc->latMaxPending.exchange(0, std::memory_order_relaxed);
            lm.lateSlots = sc->presentLateSlots.load(std::memory_order_relaxed);
            lm.overdue = sc->presentOverdue.load(std::memory_order_relaxed);
            { std::lock_guard<std::mutex> pl(sc->phaseMtx); lm.lateCuts = sc->phaseLateDrops; }
            lm.gpuDelayMs = sc->gpuDelayMs.load(std::memory_order_relaxed);
            lm.gpuGovStage = sc->gpuGovStage.load(std::memory_order_relaxed);
        }
        fxFpsWindow(sc, appFps, outFps, lm);
        int avgMult = (g_global->statApp > 0)
            ? (int)std::lround((double)g_global->statOut / (double)g_global->statApp) : (genCount + 1);
        g_global->statApp = 0; g_global->statOut = 0; g_global->statLast = now;
        g_global->statAppFps = appFps; g_global->statOutFps = outFps;
        const char* sf = g_global->cfg.statsFile.c_str();
        const bool activeNow = sc->active && sc->stream.valid &&
                               !sc->streamBroken.load(std::memory_order_acquire) &&
                               !sc->syncStreamBroken.load(std::memory_order_acquire) &&
                               sc->suspendGenFrames.load(std::memory_order_acquire) == 0;
        if (sc->threadsStarted) fxQueueStatsWrite(sf, appFps, outFps, avgMult, activeNow, lm);
        else fxWriteStats(sf, appFps, outFps, avgMult, activeNow, &lm);
    }
}

// ---- Present hook ----
// 重写链上 LSFGVK PresentQuery 的 pPresents（acquire 超时降级生成帧数后同步更新）
static void fxSetPresentQueryCount(const VkPresentInfoKHR* info, uint32_t reported) {
    if (!info) return;
    for (const void* p = info->pNext; p; ) {
        uint32_t st = *reinterpret_cast<const uint32_t*>(p);
        if (st == FX_LSFGVK_TYPE_PRESENT_QUERY) {
            auto* q = const_cast<FxLSFGVKPresentQuery*>(static_cast<const FxLSFGVKPresentQuery*>(p));
            if (q->pPresents) for (uint32_t i = 0; i < q->presentCount; ++i) q->pPresents[i] = reported;
        }
        p = *reinterpret_cast<const void* const*>(reinterpret_cast<const char*>(p) + sizeof(void*));
    }
}
// 异步 presenter 无法保存应用 present pNext 中任意未知结构的调用期指针；遇到未知 sType 时
// 必须停止异步路径并回退到同步内联 present（保留应用原始链），而不是静默丢弃扩展数据。
// 同步路径：轮询 retrieve timing（调用者不持有 sdkMutex；内部逐次加锁）
static void fxSyncPollTiming(FxSwapchain* sc, FxStream& s, uint32_t slot, int genCount) {
    if (!sc || !g_global->cfg.timing || !g_fx.api.pollTiming) return;
    for (;;) {
        FxRtTiming tm{}; tm.structSize = sizeof(tm);
        int pr;
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); pr = g_fx.api.pollTiming(s.stream, &tm); }
        if (pr != FXRT_OK) break;
        if (tm.validMask) {
            { static std::atomic<uint64_t> tlog{0}; uint64_t tn = ++tlog;
              if (tn <= 2 || (tn % 240) == 0) FXLOG("timing flow=%.3fms fusion=%.3fms (sync slot=%u)", tm.flowMs, tm.fusionMs, slot); }
            fxNoteTiming(sc, genCount, tm);
        }
    }
}

// 同步路径：只有 submitted 成功且 retire 返回 OK 后才能清理 pending；NOT_READY 保留到下次复用/轮询。
// 返回 false 表示仍 NOT_READY（调用者不得复用该 slot / fence）。
static bool fxSyncRetireSlot(FxSwapchain* sc, FxStream& s, uint32_t slot) {
    if (!sc || slot >= FXRT_SLOT_COUNT || !sc->syncPendingRetire[slot]) return true;
    int ret;
    { std::lock_guard<std::mutex> sl(sc->sdkMutex); ret = g_fx.api.retire ? g_fx.api.retire(s.stream, slot) : FXRT_OK; }
    if (ret == FXRT_OK) {
        int gen = sc->syncRetireGen[slot];
        sc->syncPendingRetire[slot] = false;
        sc->syncRetireGen[slot] = 0;
        FXDIAG("sync retire slot=%u OK gen=%d", slot, gen);
        fxSyncPollTiming(sc, s, slot, gen);
        return true;
    }
    if (ret != FXRT_NOT_READY) {
        FXLOG("sync retire slot=%u returned %d; dropping pending", slot, ret);
        sc->syncPendingRetire[slot] = false;
        sc->syncRetireGen[slot] = 0;
        return true;
    }
    return false;
}

static bool fxPresentChainAsyncSupported(const VkPresentInfoKHR* info, uint32_t* outBadType) {
    const void* p = info ? info->pNext : nullptr;
    for (int depth = 0; p && depth < 64; ++depth) {
        const uint32_t st = *reinterpret_cast<const uint32_t*>(p);
        bool known = false;
        switch (st) {
            case FX_LSFGVK_TYPE_PRESENT_QUERY:
            case VK_STRUCTURE_TYPE_PRESENT_ID_KHR:
            case VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR:
            case VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR:
            case VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR:
                // 这些结构类型只是白名单放行，绝不能按 VkPresentTimingsInfoEXT 解释其字段；
                // 之前把 PRESENT_TIMINGS_INFO_EXT 与它们合并进同一 case 块，导致含 LSFGVK 查询
                // （MangoHud）的 present pNext 被误读 swapchainCount/pTimingInfos 而崩溃。
                known = true;
                break;
            case VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT: {
                // 我们只深拷贝 pTimingInfos[0] 且清空其 pNext；嵌套扩展无法安全异步转发 -> 回退同步原链。
                auto* pt = static_cast<const VkPresentTimingsInfoEXT*>(p);
                bool nestedUnknown = false;
                if (pt->pTimingInfos) {
                    for (uint32_t i = 0; i < pt->swapchainCount; ++i) {
                        if (pt->pTimingInfos[i].pNext) {
                            nestedUnknown = true;
                            if (outBadType) *outBadType = *reinterpret_cast<const uint32_t*>(pt->pTimingInfos[i].pNext);
                            break;
                        }
                    }
                }
                if (nestedUnknown) return false;
                known = true;
                break;
            }
            // PRESENT_REGIONS_KHR 等按未知处理：停止异步并回退同步内联 present，保留应用原始 pNext 链。

            default:
                break;
        }
        if (!known) {
            if (outBadType) *outBadType = st;
            return false;
        }
        const void* next = *reinterpret_cast<const void* const*>(
            reinterpret_cast<const char*>(p) + sizeof(void*));
        if (next == p) break;
        p = next;
    }
    return true;
}

static VkResult myQueuePresentKHR_Sync(VkQueue queue, const VkPresentInfoKHR* info) {
    if (!info) return VK_ERROR_INITIALIZATION_FAILED;
    if (info->swapchainCount == 0) {
        FxDevice* dq = fxLookupQueueDevice(queue);
        return (dq && dq->presentKHR) ? dq->presentKHR(queue, info) : VK_ERROR_INITIALIZATION_FAILED;
    }
    // 单 swapchain 场景（绝大多数应用）；多 swapchain 仅 passthrough 支持
    if (info->swapchainCount != 1) {
        FxDevice* dq = fxLookupQueueDevice(queue);
        if (!dq && info->pSwapchains && info->pSwapchains[0]) {
            std::shared_lock<std::shared_mutex> lock(g_global->mutex);
            auto it = g_global->swapchains.find(info->pSwapchains[0]);
            if (it != g_global->swapchains.end() && it->second) dq = it->second->d;
        }
        return (dq && dq->presentKHR) ? dq->presentKHR(queue, info) : VK_ERROR_INITIALIZATION_FAILED;
    }
    FxSwapchain* sc = nullptr;
    FxDevice* d = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->swapchains.find(info->pSwapchains[0]);
        if (it != g_global->swapchains.end()) sc = it->second;
    }
    if (!sc) {
        FxDevice* dq = fxLookupQueueDevice(queue);
        return (dq && dq->presentKHR) ? dq->presentKHR(queue, info) : VK_ERROR_INITIALIZATION_FAILED;
    }
    d = sc->d;
    if (!d || !d->presentKHR) return VK_ERROR_INITIALIZATION_FAILED;
    if (!d->queueFamilies.empty()) {
        auto qit = d->queueFamilies.find(queue);
        if (qit != d->queueFamilies.end() && qit->second != d->queueFamily) {
            static std::atomic<uint64_t> qfamLog{0};
            uint64_t qn = qfamLog.fetch_add(1, std::memory_order_relaxed);
            if (qn == 0 || (qn % 240) == 0)
                FXLOG("present queue family %u != layer queue family %u; passthrough", qit->second, d->queueFamily);
            return d->presentKHR(queue, info);
        }
    }

    std::lock_guard<std::mutex> lk(sc->mtx);
    // 同步路径在应用线程直接调用 Frayxel API；多设备/多线程场景必须绑定线程分发表。
    fxShimBindDevice(d);
    double hookBlockNs = 0.0;
    FxHookBlockGuard hookBlock(sc, &hookBlockNs);

    // 计算本帧的生成计划（目标 FPS 相位调度 / 固定倍率；FRAYXEL_FPS=0 时为固定倍率 maxMult）。
    const auto nowT = std::chrono::steady_clock::now();
    int maxMult = sc->stream.valid ? sc->stream.multiplier : g_global->cfg.multiplier;
    int genCount = 0; // 本帧要生成的中间帧数
    int rate = 2;     // 传给 Frayxel 的 multiplier（= 生成数 + 1）
    uint32_t outMask = 0;
    bool usePhases = false;
    float phaseTimes[FX_MAX_OUTPUTS]{};
    bool syncDeadline = false;
    double syncTargetNs = 0.0;
    bool syncCooldown = false;
    if (sc->active && sc->stream.valid && maxMult >= 2) {
        fxUpdateSourceInterval(sc, nowT);
        FxFramePlan fp = fxPlanFrame(sc, nowT);
        fxApplyGpuGovernor(sc, fp);
        genCount = fp.genCount; rate = fp.rate; outMask = fp.outMask; usePhases = fp.usePhases;
        std::memcpy(phaseTimes, fp.times, sizeof(phaseTimes));
        int sf = sc->suspendGenFrames.load(std::memory_order_acquire);
        if (sc->syncStreamBroken.load(std::memory_order_acquire)) {
            syncCooldown = true;
            genCount = 0; rate = 2; outMask = 0; usePhases = false;
        } else if (sf > 0) {
            syncCooldown = true;
            int nf = sf - 1;
            if (nf <= 0) {
                sc->suspendGenFrames.store(0, std::memory_order_release);
                FXLOG("Frayxel failure cooldown finished; resuming generation");
            } else {
                sc->suspendGenFrames.store(nf, std::memory_order_release);
            }
            genCount = 0; rate = 2; outMask = 0; usePhases = false;
        }
        const bool syncFifo = (sc->usedPresentMode == VK_PRESENT_MODE_FIFO_KHR ||
                               sc->usedPresentMode == VK_PRESENT_MODE_FIFO_RELAXED_KHR ||
                               sc->usedPresentMode == VK_PRESENT_MODE_FIFO_LATEST_READY_KHR);
        const int dh = fxDisplayHz(sc);
        // 同步路径非 FIFO（MAILBOX/IMMEDIATE 等）必须由 layer 自己排节拍，否则生成帧 burst 会被丢弃/错序：
        //   - 目标 FPS 相位模式：按目标周期逐帧排列；
        //   - 固定倍率模式：按应用帧间隔 / (genCount+1) 逐帧排列。
        if (!syncFifo && g_global->cfg.pacing && genCount > 0) {
            // 与异步路径一致：非 FIFO 目标 FPS 模式一律由层按目标周期节拍呈现（不依赖是否启用 PHASES/displayHz 是否已知），
            // 否则 MAILBOX/IMMEDIATE 下生成帧会 burst 提交被覆盖。
            if (g_global->cfg.fpsTarget > 0) {
                syncDeadline = true;
                syncTargetNs = 1e9 / (double)g_global->cfg.fpsTarget;
            } else if (sc->intervalNs > 0.0) {
                syncDeadline = true;
                syncTargetNs = std::clamp(sc->intervalNs / (double)(genCount + 1), 500'000.0, 40'000'000.0);
            }
        }
        // 同步 FIFO 默认交给驱动硬件节拍；仅 FRAYXEL_SYNC_DEADLINE=1 显式强制（保持原行为）。
        if (syncFifo && g_global->cfg.syncDeadlineForce && usePhases && g_global->cfg.pacing && genCount > 0 &&
            g_global->cfg.fpsTarget > 0 && dh > 0 && dh % g_global->cfg.fpsTarget == 0) {
            const double tns = 1e9 / (double)g_global->cfg.fpsTarget;
            if (sc->intervalNs > tns * 1.5) { syncDeadline = true; syncTargetNs = tns; }
        }
    }

    // 回填 LSFGVKPresentQuery（兼容 mangohud-next）：按本帧实际呈现的总帧数（genCount+1）
    const VkPresentInfoKHR* origInfo = info;
    const uint32_t reported = (sc->active && sc->stream.valid && maxMult >= 2) ? (uint32_t)(genCount + 1) : 1u;
    for (const void* p = info->pNext; p; ) {
        uint32_t st = *reinterpret_cast<const uint32_t*>(p);
        if (st == FX_LSFGVK_TYPE_PRESENT_QUERY) {
            auto* q = const_cast<FxLSFGVKPresentQuery*>(static_cast<const FxLSFGVKPresentQuery*>(p));
            if (q->pPresents) {
                for (uint32_t i = 0; i < q->presentCount; ++i) q->pPresents[i] = reported;
            }
            static std::atomic<uint64_t> pqCount{0};
            uint64_t n = ++pqCount;
            if (n <= 2 || (n % 240) == 0) FXLOG("answered LSFGVKPresentQuery count=%u (total=%llu, active=%d)", q->presentCount, (unsigned long long)n, (int)(sc->active && sc->stream.valid));
        }
        p = *reinterpret_cast<const void* const*>(reinterpret_cast<const char*>(p) + sizeof(void*));
    }

    if (!sc->active || !sc->stream.valid || maxMult < 2) {
        return d->presentKHR(queue, info);
    }

    const uint32_t swapchainIdx = (info->pImageIndices ? info->pImageIndices[0] : 0);
    if (swapchainIdx >= sc->images.size()) {
        FXLOG("invalid swapchain image index %u", swapchainIdx);
        return d->presentKHR(queue, info);
    }
    FxStream& s = sc->stream;
    const uint32_t curSlot = s.slotIdx;
    VkImage appImage = sc->images[swapchainIdx];

    // 等待上一个使用该 slot 的生成工作（简单串行：present 线程同步）
    // 每帧只使用当前 slot，上一帧的 fence 已在下面 wait
    auto tStart = std::chrono::steady_clock::now();

    // 1) 录制：copy appImage -> current[curSlot]，record，copy outputs -> 各 acquired swapchain images
    //    前提：应用对 appImage 的渲染已完成（present 的 wait semaphores 保证；我们在该 queue 上顺序提交）
    //    为拿到要呈现的 swapchain 图像，先 acquire mult-1 张。acquire 是阻塞原语，必须在录制前。
    std::vector<uint32_t> genIndices;
    genIndices.resize(genCount, 0);
    VkResult lastRes = VK_SUCCESS;
    // 同步路径早期失败（未提交任何 GPU 工作、未使用生成帧）时：恢复 LSFGVK 计数为 1 并计入统计，
    // 避免统计窗口少算这一原始帧/MangoHud 误以为已呈现 genCount+1 帧。
    auto syncEarlyPassthrough = [&]() -> VkResult {
        fxSetPresentQueryCount(info, 1u);
        fxNoteHookMetrics(sc, hookBlockNs);
        fxUpdateStats(sc, 0);
        return d->presentKHR(queue, info);
    };
    if (syncCooldown) return syncEarlyPassthrough();

    // 同步路径流程：acquire 生成帧目标图（每图一个 genAcquireSem）→ 录制（应用输出拷贝/直连输入 +
    // Frayxel record/recordPhases + 输出拷贝/布局转换）→ 在应用同一 queue 提交一次（等待应用
    // waitSemaphores 与各 genAcquireSem，signal presentSem[slot][0..genCount]）→ 逐张 present 生成帧，
    // 最后 present 原图。presentSem 的消费由同一 queue 上的提交顺序与 present wait 保证。
    VkResult acqRes = VK_SUCCESS;
    // 先回收其他已完成槽的挂起 retire（非阻塞；NOT_READY 留待复用前）
    for (uint32_t i = 0; i < FXRT_SLOT_COUNT; ++i)
        if (i != curSlot && sc->syncPendingRetire[i]) (void)fxSyncRetireSlot(sc, s, i);
    // 先确保上一帧该 slot 的 fence 完成；超时不能复用其 command pool/fence
    auto fw0 = std::chrono::steady_clock::now();
    VkResult wf = d->waitForFences(d->device, 1, &s.fence[curSlot], VK_TRUE, 2'000'000'000ull);
    double fwNs = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - fw0).count();
    if (fwNs > 1'000'000.0) hookBlockNs += fwNs;
    if (wf != VK_SUCCESS) {
        FXLOG("sync wait fence failed %d; passthrough", (int)wf);
        return syncEarlyPassthrough();
    }
    // fence 已 signaled：回收该 slot 上一帧的 Frayxel 槽（同时可取回 timing）。未 OK 前不得复用 fence/slot。
    if (sc->syncPendingRetire[curSlot] && !fxSyncRetireSlot(sc, s, curSlot)) {
        FXLOG("sync slot %u retire still NOT_READY after fence signaled; passthrough", curSlot);
        return syncEarlyPassthrough();
    }
    // 录制命令（上一帧该 slot 已通过 fence 完成，可安全重置 pool / 开始录制）
    if (d->resetCommandPool) d->resetCommandPool(d->device, s.pool[curSlot], 0);
    VkCommandBuffer cmd = s.cmd[curSlot];
    VkCommandBufferBeginInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (d->beginCommandBuffer(cmd, &cbi) != VK_SUCCESS) {
        FXLOG("sync beginCommandBuffer failed; passthrough");
        return syncEarlyPassthrough();
    }

    // 尝试 acquire genCount 张目标图；若全部失败（OUT_OF_DATE）就把原始 present 转发。
    // 若只成功部分，则把本帧生成数降级为已 acquire 的张数，避免已 acquire 的 swapchain 图像泄漏。
    std::vector<VkSemaphore> localAcq;
    localAcq.resize(genCount, VK_NULL_HANDLE);
    if (genCount > 0) {
        int acquired = 0;
        const auto acq0 = std::chrono::steady_clock::now();
        // 整帧获取预算（最多约一个应用帧间隔，钳制 2..33ms）：不得无限阻塞应用 present 线程；
        // 预算内拿不全则按已 acquire 数量降级，0 张则透传原帧。
        const uint64_t acqBudgetNs = (uint64_t)std::clamp<double>(sc->intervalNs > 0.0 ? sc->intervalNs : 6'000'000.0, 2'000'000.0, 33'000'000.0);
        for (int j = 0; j < genCount; ++j) {
            localAcq[j] = s.genAcquireSem[curSlot][j];
            acqRes = VK_TIMEOUT;
            bool needSem = true;
            for (;;) {
                const uint64_t elapsedNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - acq0).count();
                if (elapsedNs >= acqBudgetNs) break;
                const uint64_t slice = std::min<uint64_t>(acqBudgetNs - elapsedNs, 1'000'000ull);
                const auto callStart = std::chrono::steady_clock::now();
                acqRes = d->acquireNextImage(d->device, sc->sc, slice, localAcq[j], VK_NULL_HANDLE, &genIndices[j]);
                needSem = false; // 超时/失败时不消费 semaphore；成功时 acquire 已使用它
                if (acqRes == VK_SUCCESS || acqRes == VK_SUBOPTIMAL_KHR) break;
                if (acqRes != VK_TIMEOUT && acqRes != VK_NOT_READY) break;
                const uint64_t callNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - callStart).count();
                if (callNs < 50'000ull)
                    std::this_thread::sleep_for(std::chrono::microseconds(50));
            }
            if (needSem) acqRes = VK_TIMEOUT;
            FXTRACE("acquire gen %d -> res=%d idx=%u", j, (int)acqRes, genIndices[j]);
            if (acqRes != VK_SUCCESS && acqRes != VK_SUBOPTIMAL_KHR) break;
            ++acquired;
        }
        double acqNs = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - acq0).count();
        if (acqNs > 1'000'000.0) hookBlockNs += acqNs;
        if (acquired == 0) {
            if (d->endCommandBuffer) d->endCommandBuffer(cmd);
            FXLOG("sync acquire 0 images (image availability, res=%d); passthrough", (int)acqRes);
            return syncEarlyPassthrough();
        }
        if (acquired < genCount) {
            FXLOG("sync acquire reduced generation %d -> %d (image availability, res=%d)", genCount, acquired, (int)acqRes);
            if (usePhases) for (int i = 0; i < acquired; ++i) phaseTimes[i] = phaseTimes[i + (genCount - acquired)];
            genCount = acquired;
            rate = genCount + 1;
            outMask = (genCount > 0) ? ((1u << genCount) - 1u) : 0u;
            genIndices.resize(genCount);
            localAcq.resize(genCount);
            fxSetPresentQueryCount(info, (uint32_t)(genCount + 1));
        }
    }
    VkResult submitRes = VK_SUCCESS;

    // 使用直接路径的条件：非 BGRA/格式转换、非 first-use 特殊处理，且 swapchain 图像支持 SAMPLED/STORAGE
    // 直接路径下 appImage 本身作为 Frayxel 输入（省 current 拷贝），生成帧直接写入已 acquire 的 swapchain 图像（省输出拷贝）。
    const bool directOut = sc->directOutput && genCount > 0;
    const bool directIn = sc->directCurrent && !s.blitIn;
    bool firstUse = !s.currentInit[curSlot];

    // a. 输入：appImage 从 PRESENT_SRC 转 SHADER_READ_ONLY（或旧路径 copy 到 current）
    if (directIn) {
        // 失败回退会在 TRANSFER 阶段读取 appImage，因此目标阶段/访问必须同时覆盖 COMPUTE 与 TRANSFER。
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
    } else {
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT,
            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        fxImgBarrier(d, cmd, s.current[curSlot],
            firstUse ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageCopy copy{};
        copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {s.width, s.height, 1};
        if (s.blitIn) {
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            blit.srcOffsets[0] = {0, 0, 0}; blit.srcOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
            blit.dstOffsets[0] = {0, 0, 0}; blit.dstOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
            d->cmdBlitImage(cmd, appImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.current[curSlot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
        } else {
            d->cmdCopyImage(cmd, appImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.current[curSlot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        }
        s.currentInit[curSlot] = true;
        fxImgBarrier(d, cmd, s.current[curSlot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }

    // b. 输出：directOut 时直接写 swapchain 目标图像（先转 GENERAL）；否则内部 out 转 GENERAL
    if (directOut) {
        for (int j = 0; j < genCount; ++j) {
            VkImage dst = sc->images[genIndices[j]];
            fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                0, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
        }
    } else {
        for (int j = 0; j < genCount; ++j) {
            bool initialized = s.outputLayout[curSlot][j];
            fxImgBarrier(d, cmd, s.out[curSlot][j],
                initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_GENERAL, initialized ? VK_ACCESS_SHADER_WRITE_BIT : 0, VK_ACCESS_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
    }

    // c. Frayxel record（相位模式走 fxRecordPhasesVulkan：input.multiplier/outputMask 必须为 0）
    FxRtInputVk in{};
    in.structSize = sizeof(in);
    in.multiplier = (uint32_t)rate;
    in.outputMask = outMask;
    in.frameId = s.frameId; in.timestampNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(tStart.time_since_epoch()).count();
    in.slot = curSlot; in.width = s.width; in.height = s.height; in.format = s.format;
    in.commands = cmd;
    if (directIn) in.current = appImage;
    else in.current = s.current[curSlot];
    for (int j = 0; j < genCount; ++j) in.outputs[j] = directOut ? sc->images[genIndices[j]] : s.out[curSlot][j];
    FxRtResult res{};
    res.structSize = sizeof(res);
    int rr;
    if (usePhases && g_fx.recordPhases) {
        FxRtPhases ph{};
        ph.count = (uint32_t)genCount;
        for (int i = 0; i < genCount && i < FX_MAX_OUTPUTS; ++i) ph.times[i] = phaseTimes[i];
        in.multiplier = 0;
        in.outputMask = 0;
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); rr = g_fx.recordPhases(s.stream, &in, &ph, &res); }
        static std::atomic<uint64_t> pcnts{0};
        uint64_t n = ++pcnts;
        if (n <= 2 || (n % 240) == 0)
            FXLOG("recordPhases(sync) count=%d times=%s (total=%llu)", (int)ph.count,
                  ph.count > 0 ? (fxTimesUniform(ph.times, (int)ph.count) ? "uniform" : "custom") : "history-only", (unsigned long long)n);
    } else {
        rr = g_fx.api.record(s.stream, &in, &res);
    }
    bool genOk = (rr == FXRT_OK);
    bool recordAccepted = (rr == FXRT_OK || rr == FXRT_WARMUP || rr == FXRT_HISTORY_ONLY);
    auto cancelSyncRecord = [&]() {
        if (recordAccepted && g_fx.api.cancel) {
            int cr;
            { std::lock_guard<std::mutex> sl(sc->sdkMutex); cr = g_fx.api.cancel(s.stream, curSlot); }
            if (cr != FXRT_OK) FXLOG("frayxel sync cancel failed %d: %s", cr, g_fx.api.lastError());
        }
        recordAccepted = false;
    };
    if (rr != FXRT_OK && rr != FXRT_WARMUP && rr != FXRT_HISTORY_ONLY) {
        FXLOG("frayxel %s failed %d: %s", usePhases ? "recordPhases" : "record", rr, g_fx.api.lastError());
        genOk = false;
        sc->syncFailCount++; sc->syncSuccessStreak = 0;
        if (rr == FXRT_DEVICE_LOST) {
            sc->syncStreamBroken.store(true, std::memory_order_release);
            FXLOG("Frayxel DEVICE_LOST; disabling generation for this swapchain for the rest of its lifetime");
            sc->syncFailCount = 0; sc->syncSuccessStreak = 0;
        } else {
            if (g_fx.api.reset) {
                int r2;
                { std::lock_guard<std::mutex> sl(sc->sdkMutex); r2 = g_fx.api.reset(s.stream); }
                if (r2 != FXRT_OK) FXLOG("Frayxel reset after failure returned %d: %s", r2, g_fx.api.lastError());
            }
            if (sc->syncFailCount >= 2) {
                int prev = sc->suspendGenFrames.exchange(30, std::memory_order_acq_rel);
                if (prev == 0)
                    FXLOG("Frayxel record failures x%d (%s); 30-frame generation cooldown", sc->syncFailCount, g_fx.api.lastError());
                sc->syncFailCount = 0; sc->syncSuccessStreak = 0;
            }
        }
    } else if (recordAccepted && sc->syncFailCount > 0) {
        if (++sc->syncSuccessStreak >= 60) {
            FXLOG("Frayxel record stable after %d failure(s)", sc->syncFailCount);
            sc->syncFailCount = 0; sc->syncSuccessStreak = 0;
        }
    }

    // d. 输出收尾
    if (directOut) {
        for (int j = 0; j < genCount; ++j) {
            VkImage dst = sc->images[genIndices[j]];
            if (genOk) {
                if (g_global->cfg.debugFrame && s.dbgImg) {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    fxDebugMark(d, cmd, s, dst, s.width, s.height, j, true);
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                } else {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                }
            } else {
                // 失败回退：用 appImage 覆盖（blit 到 dst）
                VkImageLayout appLayout = directIn ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                VkImageBlit blit{};
                blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                blit.srcOffsets[0] = {0, 0, 0}; blit.srcOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                blit.dstOffsets[0] = {0, 0, 0}; blit.dstOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                d->cmdBlitImage(cmd, appImage, appLayout, dst, VK_IMAGE_LAYOUT_GENERAL, 1, &blit, VK_FILTER_NEAREST);
                if (g_global->cfg.debugFrame && s.dbgImg) {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    fxDebugMark(d, cmd, s, dst, s.width, s.height, j, false);
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                } else {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
                }
            }
        }
        if (!firstUse) (void)0;
        s.currentInit[curSlot] = true;
    } else {
        VkImageCopy copy{};
        copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {s.width, s.height, 1};
        for (int j = 0; j < genCount; ++j) {
            fxImgBarrier(d, cmd, s.out[curSlot][j], VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            s.outputLayout[curSlot][j] = true;
            if (s.out[curSlot][j] && genIndices[j] < sc->images.size()) {
                VkImage dst = sc->images[genIndices[j]];
                VkImage src = genOk ? s.out[curSlot][j] : appImage;
                VkImageLayout srcLayout = genOk ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                                 : (directIn ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
                fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                if (s.blitOut || !genOk) {
                    VkImageBlit blit{};
                    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                    blit.srcOffsets[0] = {0, 0, 0}; blit.srcOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                    blit.dstOffsets[0] = {0, 0, 0}; blit.dstOffsets[1] = {(int32_t)s.width, (int32_t)s.height, 1};
                    d->cmdBlitImage(cmd, src, srcLayout, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
                } else {
                    d->cmdCopyImage(cmd, src, srcLayout, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
                }
                if (g_global->cfg.debugFrame && s.dbgImg) {
                    fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
                    fxDebugMark(d, cmd, s, dst, s.width, s.height, j, genOk);
                }
                fxImgBarrier(d, cmd, dst, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
            }
            fxImgBarrier(d, cmd, s.out[curSlot][j], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        }
        // appImage 在非 directIn 路径已恢复 PRESENT_SRC（前面）；directIn 稍后恢复
    }
    if (directIn) {
        // 原帧最后呈现前恢复 PRESENT_SRC；若不呈现（失败）也恢复。失败回退路径 blit 会在 TRANSFER 阶段读取 appImage。
        fxImgBarrier(d, cmd, appImage, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT,
            VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }

    // e. 原帧 appImage 已经是 PRESENT_SRC（前面恢复），最后一张 present

    {
        VkResult er = d->endCommandBuffer(cmd);
        if (er != VK_SUCCESS) {
            FXLOG("sync endCommandBuffer failed %d; disable layer for this swapchain", (int)er);
            cancelSyncRecord();
            sc->active = false;
            if (info->pResults) for (uint32_t i = 0; i < info->swapchainCount; ++i) info->pResults[i] = er;
            return er;
        }
    }

    // f. submit: 等待应用 waitSemaphores + genAcquireSem；signal presentSem[curSlot][0..genCount]
    std::vector<VkSemaphore> waits;
    std::vector<VkPipelineStageFlags> stages;
    for (uint32_t i = 0; i < info->waitSemaphoreCount; ++i) {
        waits.push_back(info->pWaitSemaphores[i]);
        stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    }
    for (auto se : localAcq) { waits.push_back(se); stages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT); }
    VkSemaphore signalSems[FX_MAX_OUTPUTS + 1] = {};
    for (int k = 0; k < genCount + 1; ++k) signalSems[k] = s.presentSem[curSlot][k];
    if (d->resetFences) {
        VkResult rrf = d->resetFences(d->device, 1, &s.fence[curSlot]);
        if (rrf != VK_SUCCESS) {
            FXLOG("sync reset fence failed %d; disable layer for this swapchain", (int)rrf);
            cancelSyncRecord();
            sc->active = false;
            if (info->pResults) for (uint32_t i = 0; i < info->swapchainCount; ++i) info->pResults[i] = rrf;
            return rrf;
        }
    }
    submitRes = fxSubmit2(d, queue, cmd, waits.data(), stages.data(), (uint32_t)waits.size(),
                          signalSems, (uint32_t)(genCount + 1), s.fence[curSlot]);
    if (submitRes != VK_SUCCESS) {
        FXLOG("queueSubmit failed %d; disable layer for this swapchain", (int)submitRes);
        cancelSyncRecord();
        sc->active = false; // 避免 fence 处于未信号状态时后续帧继续等待/复用
        if (info->pResults) for (uint32_t i = 0; i < info->swapchainCount; ++i) info->pResults[i] = submitRes;
        return submitRes;
    }
    if (recordAccepted) {
        int sr;
        { std::lock_guard<std::mutex> sl(sc->sdkMutex); sr = g_fx.api.submitted(s.stream, curSlot, s.fence[curSlot]); }
        if (sr == FXRT_OK) {
            sc->syncPendingRetire[curSlot] = true;
            sc->syncRetireGen[curSlot] = genCount;
        } else {
            // 契约：禁止把 submitted 确认失败当作未执行；不得 reset/cancel 已提交命令，也不得在损坏的 stream 上继续 record。
            FXLOG("frayxel sync submitted failed %d: %s; disabling generation for this swapchain (stream state preserved)", sr, g_fx.api.lastError());
            recordAccepted = false;
            sc->syncFailCount++; sc->syncSuccessStreak = 0;
            sc->syncStreamBroken.store(true, std::memory_order_release);
        }
    } else {
        FXTRACE("sync record not accepted; skipping submitted/retire");
    }

    // g. 呈现生成帧（每个 acquired swapchain 图像一次 present）
    if (syncDeadline) {
        const double nowNs = fxSteadyNs();
        if (!sc->syncDueInit) {
            sc->syncDueInit = true;
            sc->syncDueNextNs = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(nowT.time_since_epoch()).count();
        }
        if (sc->syncDueNextNs < nowNs - syncTargetNs) {
            double missed = std::floor((nowNs - syncTargetNs - sc->syncDueNextNs) / syncTargetNs) + 1.0;
            if (missed < 1.0) missed = 1.0;
            sc->syncDueNextNs += missed * syncTargetNs;
            FXTRACE("sync deadline skip %.2f ms slots=%llu", missed * syncTargetNs / 1e6, (unsigned long long)missed);
        }
    }
    VkPresentInfoKHR pi{};
    pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.swapchainCount = 1;
    pi.pSwapchains = info->pSwapchains;
    uint32_t idxStorage = 0;
    pi.pImageIndices = &idxStorage;
    // 注意：pNext 保留原始 info->pNext（可能含 mangohud 查询等）——但我们已回填，保留原 pNext 可能导致
    // MangoHud 收到它自己的 PresentQuery 再次？它自己放入的 query 只会读取一次；保留无害。
    // 生成帧是 layer 自己构造的 present，不携带应用原始 pNext 链（应用 PresentId/Fence/Mode/Timing
    // 只能附加到原帧一次；重复附加到生成帧会导致相同 presentId/fence/query 多次提交）。
    pi.pNext = nullptr;
    VkResult genPresentRes = VK_SUCCESS;

    for (uint32_t j = 0; j < (uint32_t)genCount; ++j) {
        if (syncDeadline) {
            double waited = fxSyncWaitUntil(sc, sc->syncDueNextNs);
            if (waited > 1'000'000.0) hookBlockNs += waited;
            sc->syncDueNextNs += syncTargetNs;
        }
        idxStorage = genIndices[j];
        VkSemaphore waitSem = s.presentSem[curSlot][j];
        pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &waitSem;
        uint32_t presentIndex = j;
        FxLSFGVKPresentInfo apiPresentInfo{FX_LSFGVK_TYPE_PRESENT_INFO, nullptr, 1, &presentIndex};
        pi.pNext = &apiPresentInfo;
        FXTRACE("present gen %u idx=%u", j, idxStorage);
        VkResult pr = d->presentKHR(queue, &pi);
        FXTRACE("present gen %u -> %d", j, (int)pr);
        pi.pNext = nullptr;
        if (pr != VK_SUCCESS && pr != VK_SUBOPTIMAL_KHR) {
            FXLOG("present gen %u failed %d", j, (int)pr);
            if (genPresentRes == VK_SUCCESS || pr == VK_ERROR_OUT_OF_DATE_KHR) genPresentRes = pr;
        }
    }
    // 最后呈现原图（保留应用原始 pNext；只能在这里附加一次）
    {
        if (syncDeadline) {
            double waited = fxSyncWaitUntil(sc, sc->syncDueNextNs);
            if (waited > 1'000'000.0) hookBlockNs += waited;
            sc->syncDueNextNs += syncTargetNs;
        }
        VkPresentInfoKHR orig = *origInfo;
        VkSemaphore waitSem = s.presentSem[curSlot][genCount];
        orig.waitSemaphoreCount = 1; orig.pWaitSemaphores = &waitSem;
        uint32_t realIndex = (uint32_t)genCount;
        FxLSFGVKPresentInfo apiPresentInfo{FX_LSFGVK_TYPE_PRESENT_INFO, orig.pNext, 1, &realIndex};
        orig.pNext = &apiPresentInfo;
        FXTRACE("present orig idx=%u", (uint32_t)orig.pImageIndices[0]);
        VkResult pr = d->presentKHR(queue, &orig);
        {
            double latNs = (double)std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - nowT).count();
            fxNoteJobLatency(sc, latNs);
        }
        FXTRACE("present orig -> %d", (int)pr);
        if (pr != VK_SUCCESS && pr != VK_SUBOPTIMAL_KHR) FXLOG("present orig failed %d", (int)pr);
        lastRes = pr;
        if (lastRes == VK_SUCCESS && genPresentRes != VK_SUCCESS) lastRes = genPresentRes;
        if (info->pResults) for (uint32_t i = 0; i < info->swapchainCount; ++i) info->pResults[i] = lastRes;
    }

    // h. 非阻塞 retire：present 返回时 fence 通常尚未 signal，NOT_READY 保留到下次槽复用前重试；
    //    不再对未 submitted 的帧调用 retire。
    if (sc->syncPendingRetire[curSlot]) (void)fxSyncRetireSlot(sc, s, curSlot);
    for (uint32_t i = 0; i < FXRT_SLOT_COUNT; ++i)
        if (i != curSlot && sc->syncPendingRetire[i]) (void)fxSyncRetireSlot(sc, s, i);

    fxNoteHookMetrics(sc, hookBlockNs);
    fxUpdateStats(sc, genCount);

    s.frameId++;
    s.slotIdx = (s.slotIdx + 1) % FXRT_SLOT_COUNT;

    return lastRes;
}

// ---- Async present hook & device wait/acquire hooks ----
static VkResult myQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR* info) {
    if (!info) return VK_ERROR_INITIALIZATION_FAILED;
    if (info->swapchainCount == 0) {
        FxDevice* dq = fxLookupQueueDevice(queue);
        return (dq && dq->presentKHR) ? dq->presentKHR(queue, info) : VK_ERROR_INITIALIZATION_FAILED;
    }
    if (info->swapchainCount != 1) {
        FxDevice* dq = fxLookupQueueDevice(queue);
        if (!dq && info->pSwapchains && info->pSwapchains[0]) {
            std::shared_lock<std::shared_mutex> lock(g_global->mutex);
            auto it = g_global->swapchains.find(info->pSwapchains[0]);
            if (it != g_global->swapchains.end() && it->second) dq = it->second->d;
        }
        return (dq && dq->presentKHR) ? dq->presentKHR(queue, info) : VK_ERROR_INITIALIZATION_FAILED;
    }
    FxSwapchain* sc = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->swapchains.find(info->pSwapchains[0]);
        if (it != g_global->swapchains.end()) sc = it->second;
    }
    if (!sc) {
        FxDevice* dq = fxLookupQueueDevice(queue);
        return (dq && dq->presentKHR) ? dq->presentKHR(queue, info) : VK_ERROR_INITIALIZATION_FAILED;
    }
    FxDevice* d = sc->d;
    if (!d->presentKHR) return VK_ERROR_INITIALIZATION_FAILED;
    if (!d->queueFamilies.empty()) {
        auto qit = d->queueFamilies.find(queue);
        if (qit != d->queueFamilies.end() && qit->second != d->queueFamily) {
            static std::atomic<uint64_t> qfamLog{0};
            uint64_t qn = qfamLog.fetch_add(1, std::memory_order_relaxed);
            if (qn == 0 || (qn % 240) == 0)
                FXLOG("present queue family %u != layer queue family %u; passthrough", qit->second, d->queueFamily);
            return d->presentKHR(queue, info);
        }
    }
    if (!g_global->cfg.async || !d->asyncQueue || d->asyncShared || !sc->async || !sc->active || !sc->stream.valid) {
        return myQueuePresentKHR_Sync(queue, info);
    }

    {
        uint32_t badType = 0;
        if (!fxPresentChainAsyncSupported(info, &badType)) {
            static std::atomic<uint64_t> unkLog{0};
            uint64_t un = ++unkLog;
            if (un <= 3 || (un % 240) == 0)
                FXLOG("present pNext has unsupported sType=%u; draining async and falling back to inline present (count=%llu)",
                      badType, (unsigned long long)un);
            if (sc->threadsStarted) fxStopThreads(sc);
            sc->stop.store(false, std::memory_order_release);
            return myQueuePresentKHR_Sync(queue, info);
        }
    }

    double hookBlockNs = 0.0;
    FxHookBlockGuard hookBlock(sc, &hookBlockNs);

    // 计算帧计划（同同步版：相位调度或固定倍率）
    const auto nowT = std::chrono::steady_clock::now();
    int genCount = 0, rate = 2;
    uint32_t outMask = 0;
    bool usePhases = false;
    float phaseTimes[FX_MAX_OUTPUTS]{};
    double plannedHoldNs = 0.0;
    int plannedN = 0;
    fxUpdateSourceInterval(sc, nowT);
    {
        FxFramePlan fp = fxPlanFrame(sc, nowT);
        plannedHoldNs = fp.holdNs;
        plannedN = fp.genCount;
        fxApplyGpuGovernor(sc, fp);
        genCount = fp.genCount; rate = fp.rate; outMask = fp.outMask; usePhases = fp.usePhases;
        std::memcpy(phaseTimes, fp.times, sizeof(phaseTimes));
    }
    bool cooldown = false;
    if (sc->streamBroken.load(std::memory_order_acquire)) {
        cooldown = true;
        genCount = 0; rate = 2; outMask = 0; usePhases = false;
    } else {
        int sf = sc->suspendGenFrames.load(std::memory_order_acquire);
        if (sf > 0) {
            cooldown = true;
            int nf = sf - 1;
            if (nf <= 0) {
                sc->suspendGenFrames.store(0, std::memory_order_release);
                FXLOG("Frayxel failure cooldown finished; resuming generation");
            } else {
                sc->suspendGenFrames.store(nf, std::memory_order_release);
            }
            genCount = 0; rate = 2; outMask = 0; usePhases = false;
        }
    }
    const uint32_t reported = (uint32_t)(genCount + 1);

    // 回填 LSFGVKPresentQuery / PresentTiming（MangoHud Next），必须在本 hook 返回前写入（这些指针在返回后失效）
    auto jobPtr = std::make_shared<FxSwapchain::Job>();
    FxSwapchain::Job& job = *jobPtr;
    job.timingValid = false;
    for (const void* p = info->pNext; p; ) {
        uint32_t st = *reinterpret_cast<const uint32_t*>(p);
        if (st == FX_LSFGVK_TYPE_PRESENT_QUERY) {
            auto* q = const_cast<FxLSFGVKPresentQuery*>(static_cast<const FxLSFGVKPresentQuery*>(p));
            if (q->pPresents) {
                for (uint32_t i = 0; i < q->presentCount; ++i) q->pPresents[i] = reported;
            }
            if (q->mangohud_present_query) {
                auto* mq = static_cast<FxLSFGVKMangoHudPresentQuery*>(q->mangohud_present_query);
                if (mq->presentTimeCount >= 1 && mq->pTimeDomainIds && mq->pPresentStages) {
                    job.timingValid = true;
                    job.timeDomain = *mq->pTimeDomainIds;
                    job.timingStage = *mq->pPresentStages;
                    // 补丁链中已有的 VkPresentTimingsInfoEXT 的 timing 信息（MangoHud 构造的）
                    for (const void* p2 = q->pNext; p2; ) {
                        uint32_t st2 = *reinterpret_cast<const uint32_t*>(p2);
                        if (st2 == VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT) {
                            auto* ti = const_cast<VkPresentTimingsInfoEXT*>(static_cast<const VkPresentTimingsInfoEXT*>(p2));
                            if (ti->swapchainCount >= 1 && ti->pTimingInfos) {
                                auto& info0 = *const_cast<VkPresentTimingInfoEXT*>(&ti->pTimingInfos[0]);
                                info0.timeDomainId = job.timeDomain;
                                info0.presentStageQueries = job.timingStage;
                            }
                            break;
                        }
                        p2 = *reinterpret_cast<const void* const*>(reinterpret_cast<const char*>(p2) + sizeof(void*));
                    }
                }
            }
            static std::atomic<uint64_t> pqCount{0};
            uint64_t n = ++pqCount;
            if (n <= 2 || (n % 240) == 0) FXLOG("answered LSFGVKPresentQuery count=%u (total=%llu, active=1)", q->presentCount, (unsigned long long)n);
        } else if (st == VK_STRUCTURE_TYPE_PRESENT_ID_KHR) {
            auto* pid = static_cast<const VkPresentIdKHR*>(p);
            if (pid->swapchainCount >= 1 && pid->pPresentIds && !job.appPresentId1Valid) {
                job.appPresentId1Valid = true; job.appPresentId1 = pid->pPresentIds[0];
            }
        } else if (st == VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR) {
            auto* pid = static_cast<const VkPresentId2KHR*>(p);
            if (pid->swapchainCount >= 1 && pid->pPresentIds && !job.appPresentId2Valid) {
                job.appPresentId2Valid = true; job.appPresentId2 = pid->pPresentIds[0];
            }
        } else if (st == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR) {
            auto* pf = static_cast<const VkSwapchainPresentFenceInfoKHR*>(p);
            if (pf->swapchainCount >= 1 && pf->pFences && !job.appPresentFenceValid) {
                job.appPresentFenceValid = true; job.appPresentFence = pf->pFences[0];
            }
        } else if (st == VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_KHR) {
            auto* pm = static_cast<const VkSwapchainPresentModeInfoKHR*>(p);
            if (pm->swapchainCount >= 1 && pm->pPresentModes && !job.appPresentModeValid) {
                job.appPresentModeValid = true; job.appPresentMode = pm->pPresentModes[0];
            }
        } else if (st == VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT) {
            auto* pt = static_cast<const VkPresentTimingsInfoEXT*>(p);
            if (pt->swapchainCount >= 1 && pt->pTimingInfos && !job.appTimingValid) {
                job.appTimingValid = true;
                job.appTimingInfo = pt->pTimingInfos[0];
                job.appTimingInfo.pNext = nullptr;
            }
        }
        p = *reinterpret_cast<const void* const*>(reinterpret_cast<const char*>(p) + sizeof(void*));
    }

    if (sc->fifoToMailbox && job.appPresentModeValid) {
        // 层创建时已改写为 MAILBOX；应用的 per-present mode 若附带 FIFO，继续强制 MAILBOX。
        job.appPresentMode = VK_PRESENT_MODE_MAILBOX_KHR;
    }

    const uint32_t swapchainIdx = (info->pImageIndices ? info->pImageIndices[0] : 0);
    if (swapchainIdx >= sc->images.size()) {
        FXLOG("invalid swapchain image index %u", swapchainIdx);
        return d->presentKHR(queue, info);
    }

    FxStream& s = sc->stream;
    if (sc->appQueue == VK_NULL_HANDLE) sc->appQueue = queue;
    if (genCount == 0) ++sc->zeroGenStreak; else sc->zeroGenStreak = 0;

    // 零生成帧快路径：应用帧率明显高于目标 FPS（intervalNs < 0.95*目标周期）且连续 N 帧
    // genCount==0 时不再经过 worker/presenter/asyncQueue 全流程，直接在应用队列呈现原图，
    // 降低高频场景的延迟与 CPU 开销。必须确认应用真的快于目标：否则过载/阻塞导致的 n=0
    // 也会误走快路径，从而跳过历史更新并在之后反复 warmup。
    const int fastPathFrames = g_global->cfg.fastPathFrames;
    const double fastTargetNs = g_global->cfg.fpsTarget > 0 ? (1e9 / (double)g_global->cfg.fpsTarget) : 0.0;
    const bool appClearlyFaster = fastTargetNs > 0.0 && sc->intervalNs > 0.0 &&
                                  sc->intervalNs < fastTargetNs * 0.95;
    if (genCount == 0 && appClearlyFaster && fastPathFrames > 0 && sc->zeroGenStreak >= fastPathFrames &&
        !sc->stop.load(std::memory_order_acquire)) {
        // 等已有（仅历史更新/上一组生成帧）作业最多 ~2ms 排空，避免直接呈现越过较早的排队帧；
        // 超时也继续快路径（旧作业已无生成帧，最多残留历史帧，不能为了排队再阻塞应用线程）。
        {
            std::unique_lock<std::mutex> jl(sc->jobLock);
            if (sc->inFlight > 0) {
                auto fw0 = std::chrono::steady_clock::now();
                auto pred = [&]() { return sc->inFlight == 0 || sc->stop.load(std::memory_order_acquire); };
                sc->drainCond.wait_for(jl, std::chrono::milliseconds(2), pred);
                hookBlockNs += (double)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - fw0).count();
            }
        }
        VkResult deferred = VK_SUCCESS;
        {
            std::lock_guard<std::mutex> jl(sc->jobLock);
            deferred = sc->deferredResult;
            sc->deferredResult = VK_SUCCESS;
        }
        sc->wsiTake();
        VkResult fr = d->presentKHR(queue, info);
        sc->wsiGive();
        sc->historyResetPending = true;
        VkResult fastRes = fr;
        if (fastRes == VK_SUCCESS && deferred != VK_SUCCESS) fastRes = deferred;
        if (info->pResults) {
            for (uint32_t i = 0; i < info->swapchainCount; ++i) info->pResults[i] = fastRes;
        }
        fxNoteHookMetrics(sc, hookBlockNs);
        fxUpdateStats(sc, 0);
        s.frameId++;
        static std::atomic<uint64_t> fplog{0};
        uint64_t fn = ++fplog;
        if (fn <= 2 || (fn % 240) == 0)
            FXTRACE("hook zero-gen fast path idx=%u -> %d (frame=%llu total=%llu)",
                    swapchainIdx, (int)fastRes, (unsigned long long)(s.frameId - 1), (unsigned long long)fn);
        return fastRes;
    }

    bool resetBefore = false;
    if (sc->historyResetPending && genCount > 0) {
        // 快路径期间跳过了 Frayxel 历史更新；恢复生成的第一帧先做 history-only 预热（带 FXRT_RESET_BEFORE），
        // 避免立刻生成时输出重复/陈旧帧；只延迟一对应用帧，不产生错序。
        resetBefore = true;
        sc->historyResetPending = false;
        genCount = 0;
        outMask = 0;
        rate = 2;
        fxSetPresentQueryCount(info, 1u);
        FXTRACE("hook history reset warmup slot=%u", s.slotIdx);
    }

    fxShimBindDevice(d);
    uint32_t curSlot = s.slotIdx;
    FXDIAG("present hook enter dev=%p sc=%p queue=%p slot=%u gen=%d waits=%u frame=%llu", (void*)d->device, (void*)sc->sc, (void*)queue, curSlot, genCount, info->waitSemaphoreCount, (unsigned long long)s.frameId);
    if (!sc->threadsStarted) fxStartThreads(sc);
    job.realIndex = swapchainIdx;
    job.genCount = genCount;
    job.rate = rate;
    job.outMask = outMask;
    job.usePhases = usePhases;
    std::memcpy(job.phaseTimes, phaseTimes, sizeof(job.phaseTimes));
    job.slot = curSlot;
    job.frameId = s.frameId;
    job.arrival = nowT;
    job.timestampNs = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(nowT.time_since_epoch()).count();
    job.resetBefore = resetBefore;
    job.skipFrayxel = cooldown;
    job.plannedHoldNs = plannedHoldNs;
    job.plannedN = plannedN;
    job.intervalSnapNs = sc->intervalNs;
    job.acqBudgetNs = std::clamp<double>((sc->intervalNs > 0.0 ? sc->intervalNs : 6'000'000.0), 2'000'000.0, 33'000'000.0);
    job.deadline = false;
    job.deadlineNs = 0.0;
    const int liveDisplayHz = fxDisplayHz(sc);
    const bool displayDivisible = g_global->cfg.fpsTarget > 0 && liveDisplayHz > 0 &&
                                 liveDisplayHz % g_global->cfg.fpsTarget == 0;
    const bool usedFifo = fxIsFifoMode(sc->usedPresentMode);
    if (g_global->cfg.pacing && genCount > 0) {
        if (g_global->cfg.fpsTarget > 0 && ((usePhases && displayDivisible) || !usedFifo)) {
            // FIFO 且刷新率可整除时按目标网格（硬件 vblank 节拍）；非 FIFO（MAILBOX/IMMEDIATE）没有
            // 驱动队列限速，必须由 presenter 按目标周期逐帧节拍呈现，否则连发生成帧会被 mailbox 丢弃。
            job.deadline = true;
            job.deadlineNs = 1e9 / (double)g_global->cfg.fpsTarget;
        } else if (g_global->cfg.fpsTarget <= 0 && !usedFifo && sc->intervalNs > 0.0) {
            // 固定倍率 + 非 FIFO：按估计的应用帧间隔 / (genCount+1) 逐帧节拍（例如把 4× 的
            // 3 张生成帧+原图均匀铺开），避免一次 burst 被 mailbox 丢弃；FIFO 固定倍率仍交给驱动限速。
            job.deadline = true;
            job.deadlineNs = std::clamp(sc->intervalNs / (double)(genCount + 1), 500'000.0, 40'000'000.0);
        }
    }
    job.holdNs = 0.0;
    if (g_global->cfg.pacing) {
        if (plannedHoldNs > 0.0 && genCount > 0) {
            // afmf-linux 式均匀 hold = 总铺开时长/(genCount+1)。governor 可能把旧 n 降为 genCount，
            // 总时长 = plannedHoldNs*(plannedN+1) 保持不变，分摊到新的输出数上。
            const double total = plannedHoldNs * (double)(plannedN + 1);
            job.holdNs = std::clamp(total / (double)(genCount + 1), 500'000.0, 40'000'000.0);
        } else if (usePhases) {
            // 回退：相位调度 pacing 等待用目标周期的一半（旧行为）
            double tn = 0.0;
            { std::lock_guard<std::mutex> pl(sc->phaseMtx); tn = sc->phaseTargetNs; }
            job.holdNs = std::clamp(tn * 0.5, 500'000.0, 40'000'000.0);
        } else if (sc->intervalNs > 0.0) {
            // 固定倍率/无 phase 计划：均匀铺开一组输出（与 afmf-linux hold=frame/(n+1) 一致）
            job.holdNs = std::clamp(sc->intervalNs / (double)(genCount + 1), 500'000.0, 40'000'000.0);
        }
    }
    if (g_global->cfg.arrivalHold && g_global->cfg.pacing && genCount > 0) {
        // arrival-hold 模式：timedJob 为真，但 deadlineNs 设为每输出 hold；presenter 按 job.holdNs 在到达后均匀排程。
        double h = job.holdNs;
        if (h <= 0.0) {
            if (sc->intervalNs > 0.0) h = sc->intervalNs / (double)(genCount + 1);
            else if (g_global->cfg.fpsTarget > 0) h = (1e9 / (double)g_global->cfg.fpsTarget) / (double)(genCount + 1);
        }
        if (h > 0.0) {
            h = std::clamp(h, 500'000.0, 40'000'000.0);
            job.deadline = true;
            job.deadlineNs = h;
            if (job.holdNs <= 0.0) job.holdNs = h;
        }
    }

    FXDIAG("hook pre-drain inFlight=%d slotBusy=%d gen=%d", sc->inFlight, (int)(curSlot < FXRT_SLOT_COUNT ? sc->slotBusy[curSlot] : false), genCount);
    // in-flight 上限 + slot 空闲等待：Frayxel 的 slot 在 retire 前不能复用。
    // 等待默认限制为 waitBudgetMs（1.5ms），超时改为选择空闲 slot / 降低本帧生成数，
    // 而不是无限阻塞应用线程。图像预算按所有在途作业实际 reservedCost 求和。
    int jobCost = genCount + 1;
    bool setSlotPressure = false;
    auto clearSlotPressure = [&]() {
        if (setSlotPressure) { sc->slotPressure.store(false, std::memory_order_relaxed); setSlotPressure = false; }
    };
    {
        std::unique_lock<std::mutex> jl(sc->jobLock);
        const int imgBudget = std::max(0, (int)sc->images.size() - 1);
        auto findFreeSlot = [&]() -> int {
            for (int i = 0; i < FXRT_SLOT_COUNT; ++i)
                if ((uint32_t)i != curSlot && !sc->slotBusy[i]) return i;
            return -1;
        };
        if (sc->slotBusy[curSlot]) {
            int fs = findFreeSlot();
            if (fs >= 0) {
                FXTRACE("hook slot rebase %u -> %d", curSlot, fs);
                curSlot = (uint32_t)fs;
                job.slot = curSlot;
            }
        }
        auto noRoom = [&]() {
            return sc->inFlight > 0 && (sc->inFlightCost + jobCost > imgBudget);
        };
        bool waitDrain = (noRoom() || sc->slotBusy[curSlot]);
        if (waitDrain && !sc->stop.load(std::memory_order_acquire)) {
            FXTRACE("hook wait drain inFlight=%d cost=%d jobCost=%d slotBusy[%u]=%d", sc->inFlight, sc->inFlightCost, jobCost, curSlot, (int)sc->slotBusy[curSlot]);
            if (sc->slotBusy[curSlot] && !setSlotPressure) {
                sc->slotPressure.store(true, std::memory_order_relaxed);
                setSlotPressure = true;
            }
            auto ws0 = std::chrono::steady_clock::now();
            if (!sc->slotBusy[curSlot] && noRoom() && g_global->cfg.fpsTarget > 0) {
                // FPS 目标模式：图像预算暂时不够时，先短暂等待（waitBudgetMs），
                // 仍不足则把本帧生成数降到预算允许值（保留最后生成帧的时间轴相位），
                // 而不是让应用 present 线程阻塞数毫秒。
                auto pred = [&]() { return !noRoom() || sc->stop.load(std::memory_order_acquire); };
                const auto wake = ws0 + std::chrono::nanoseconds((int64_t)(g_global->cfg.waitBudgetMs * 1e6));
                bool gotRoom = sc->drainCond.wait_until(jl, wake, pred);
                if (!gotRoom && !sc->stop.load(std::memory_order_acquire) && noRoom()) {
                    const int maxGen = imgBudget - sc->inFlightCost - 1;
                    if (maxGen >= g_global->cfg.fpsMinMult && maxGen < genCount) {
                        const int newGen = maxGen;
                        FXTRACE("hook drain timeout: reduce generation %d -> %d (image budget)", genCount, newGen);
                        if (job.usePhases && newGen > 0) {
                            for (int i = 0; i < newGen; ++i) job.phaseTimes[i] = job.phaseTimes[i + (genCount - newGen)];
                        }
                        genCount = newGen;
                        job.genCount = newGen;
                        job.rate = std::max(2, newGen + 1);
                        job.outMask = (newGen > 0) ? ((1u << newGen) - 1u) : 0u;
                        fxSetPresentQueryCount(info, (uint32_t)(newGen + 1));
                        jobCost = newGen + 1;
                    }
                }
                if (noRoom() && !sc->stop.load(std::memory_order_acquire)) {
                    // 预算仍不足：直接降为 0 生成并继续，不让应用线程无限等待
                    // （参考 afmf-linux：没有空闲图像就不生成，应用不阻塞）。
                    const int maxGen = imgBudget - sc->inFlightCost - 1;
                    const int newGen = std::max(0, std::min(maxGen, genCount));
                    FXTRACE("hook image budget fallback: reduce generation %d -> %d (inFlight=%d cost=%d jobCost=%d budget=%d)",
                            genCount, newGen, sc->inFlight, sc->inFlightCost, jobCost, imgBudget);
                    if (job.usePhases && newGen > 0) {
                        for (int i = 0; i < newGen; ++i) job.phaseTimes[i] = job.phaseTimes[i + (genCount - newGen)];
                    }
                    genCount = newGen;
                    job.genCount = newGen;
                    job.rate = std::max(2, newGen + 1);
                    job.outMask = (newGen > 0) ? ((1u << newGen) - 1u) : 0u;
                    fxSetPresentQueryCount(info, (uint32_t)(newGen + 1));
                    jobCost = newGen + 1;
                }
            } else {
                // slot 轮转/固定倍率等无法通过降级解决的等待：保持原有逻辑，直接等待直到可用。
                while ((noRoom() || sc->slotBusy[curSlot]) && !sc->stop.load(std::memory_order_acquire)) sc->drainCond.wait(jl);
            }
            double wms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ws0).count();
            hookBlockNs += wms * 1e6;
            FXTRACE("hook drain released after %.2f ms inFlight=%d cost=%d slotBusy[%u]=%d", wms, sc->inFlight, sc->inFlightCost, curSlot, (int)sc->slotBusy[curSlot]);
        }
        clearSlotPressure();
        if (sc->stop.load(std::memory_order_acquire)) {
            jl.unlock();
            FXLOG("async hook aborted (presenter stopping); passthrough original frame");
            fxSetPresentQueryCount(info, 1u);
            return d->presentKHR(queue, info);
        }
        sc->inFlight++;
        sc->inFlightCost += jobCost;
        sc->slotBusy[curSlot] = true;
        job.reservedCost = jobCost;
    }

    // 生成帧图像全部交给 worker 线程在后台 acquire（参考 afmf-linux 的 hook 最小化策略）：
    // 应用 present 线程这里不再做任何 acquire 轮询，只消费应用信号量并把 job 入队，避免拖慢游戏线程。

    // 关键：在 hook 返回前用 asyncQueue 提交一个空 submit 消费应用的 wait semaphores，并 signal s.appSem[curSlot]
    // 这样应用立即返回，后续 worker 再等 s.appSem[curSlot]。动态分配 wait stage，避免 >6 个 wait semaphore 时
    // 回退同步路径与正在运行的异步 worker/presenter 争用同一 slot/stream。
    std::vector<VkPipelineStageFlags> waitStages(info->waitSemaphoreCount, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    VkResult ar;
    {
        std::lock_guard<std::mutex> al(d->asyncLock);
        ar = fxSubmit2(d, d->asyncQueue, VK_NULL_HANDLE,
                       info->pWaitSemaphores, waitStages.data(), info->waitSemaphoreCount,
                       &s.appSem[curSlot], 1, VK_NULL_HANDLE);
    }
    FXTRACE("hook adapter submit waits=%u -> %d", info->waitSemaphoreCount, (int)ar);
    if (ar != VK_SUCCESS) {
        FXLOG("async adapter submit failed %d; passthrough", (int)ar);
        {
            std::lock_guard<std::mutex> jl(sc->jobLock);
            sc->inFlight--;
            sc->inFlightCost -= jobCost;
            if (sc->inFlightCost < 0) sc->inFlightCost = 0;
            sc->slotBusy[curSlot] = false;
            sc->drainCond.notify_all();
        }
        return d->presentKHR(queue, info);
    }

    // 把 job 交给 worker
    {
        std::unique_lock<std::mutex> wl(sc->workLock);
        if (sc->workQ.size() >= 16 && !sc->stop.load(std::memory_order_acquire)) {
            auto wq0 = std::chrono::steady_clock::now();
            while (sc->workQ.size() >= 16 && !sc->stop.load(std::memory_order_acquire)) sc->workDrainCond.wait(wl);
            hookBlockNs += (double)std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - wq0).count();
        }
        sc->workQ.push_back(jobPtr);
        sc->workCond.notify_one();
        FXTRACE("hook job pushed slot=%u gen=%d qsize=%zu", curSlot, genCount, sc->workQ.size());
    }

    VkResult res = VK_SUCCESS;
    {
        std::lock_guard<std::mutex> jl(sc->jobLock);
        res = sc->deferredResult;
        sc->deferredResult = VK_SUCCESS;
    }
    if (info->pResults) for (uint32_t i = 0; i < info->swapchainCount; ++i) info->pResults[i] = res;
    fxNoteHookMetrics(sc, hookBlockNs);
    fxUpdateStats(sc, genCount);
    s.frameId++;
    s.slotIdx = (s.slotIdx + 1) % FXRT_SLOT_COUNT;
    FXDIAG("present hook exit slot=%u -> %d (now frame=%llu)", curSlot, (int)res, (unsigned long long)(s.frameId - 1));
    return res;
}

static void fxDrainSwapchainsForDevice(FxDevice* d, bool stopThreads) {
    std::vector<FxSwapchain*> list;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        for (auto& kv : g_global->swapchains) if (kv.second->d == d) list.push_back(kv.second);
    }
    for (FxSwapchain* sc : list) {
        if (stopThreads) {
            fxStopThreads(sc);
        } else {
            std::unique_lock<std::mutex> jl(sc->jobLock);
            sc->drainCond.wait(jl, [&] {
                std::lock_guard<std::mutex> wl(sc->workLock);
                return sc->inFlight == 0 && sc->jobs.empty() && sc->workQ.empty() &&
                       sc->retirePending.load(std::memory_order_acquire) == 0;
            });
        }
    }
}

static VkResult myDeviceWaitIdle(VkDevice device) {
    FxDevice* d = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it != g_global->devices.end()) d = it->second;
    }
    if (!d || !d->deviceWaitIdle) return VK_ERROR_INITIALIZATION_FAILED;
    fxDrainSwapchainsForDevice(d, true);
    return d->deviceWaitIdle(device);
}

static VkResult myQueueWaitIdle(VkQueue queue) {
    FxDevice* d = fxLookupQueueDevice(queue);
    if (!d) return VK_ERROR_INITIALIZATION_FAILED;
    fxDrainSwapchainsForDevice(d, false);
    VkResult r = d->queueWaitIdle ? d->queueWaitIdle(queue) : VK_SUCCESS;
    // 层在 asyncQueue 上的提交也必须完成/回收，vkQueueWaitIdle 才算真正 idle。
    if (d->queueWaitIdle && d->asyncQueue && d->asyncQueue != queue) {
        std::lock_guard<std::mutex> al(d->asyncLock);
        d->queueWaitIdle(d->asyncQueue);
    }
    return r;
}

static VkResult myAcquireNextImageKHR(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex) {
    FxDevice* d = nullptr;
    FxSwapchain* sc = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it != g_global->devices.end()) d = it->second;
        auto it2 = g_global->swapchains.find(swapchain);
        if (it2 != g_global->swapchains.end()) sc = it2->second;
    }
    if (!d || !d->acquireNextImage) return VK_ERROR_INITIALIZATION_FAILED;
    if (!sc || !sc->async || !sc->threadsStarted) {
        return d->acquireNextImage(device, swapchain, timeout, semaphore, fence, pImageIndex);
    }
    FXDIAG("acquire hook enter dev=%p sc=%p timeout=%llu", (void*)device, (void*)swapchain, (unsigned long long)timeout);
    // 与 presenter/worker 的 WSI 互斥锁分片取得：每次最多等待 1ms 由驱动阻塞，超时后释放
    // wsiLock 让 presenter 有机会呈现并释放交换链图像，避免 50us 自旋与饿死 presenter。
    uint64_t left = timeout;
    uint64_t slices = 0;
    for (;;) {
        const uint64_t slice = (left == UINT64_MAX) ? 1'000'000ull : std::min<uint64_t>(left, 1'000'000ull);
        sc->wsiTake();
        VkResult r = d->acquireNextImage(device, swapchain, slice, semaphore, fence, pImageIndex);
        sc->wsiGive();
        if (r != VK_TIMEOUT && r != VK_NOT_READY) {
            FXDIAG("acquire hook -> %d idx=%u slices=%llu", (int)r, pImageIndex ? *pImageIndex : 0u, (unsigned long long)slices);
            return r;
        }
        if (++slices == 1000) FXDIAG("acquire hook still VK_TIMEOUT after 1000 slices sc=%p", (void*)swapchain);
        if (left == UINT64_MAX) continue;
        if (left <= slice) return r;
        left -= slice;
    }
}

static VkResult myAcquireNextImage2KHR(VkDevice device, const VkAcquireNextImageInfoKHR* pAcquireInfo, uint32_t* pImageIndex) {
    if (!pAcquireInfo) return VK_ERROR_INITIALIZATION_FAILED;
    FxDevice* d = nullptr;
    FxSwapchain* sc = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it != g_global->devices.end()) d = it->second;
        auto it2 = g_global->swapchains.find(pAcquireInfo->swapchain);
        if (it2 != g_global->swapchains.end()) sc = it2->second;
    }
    if (!d || !d->acquireNextImage2) {
        // 旧驱动/旧 header 无 vkAcquireNextImage2KHR 时退回普通路径（保留 timeout/semaphore/fence）。
        return myAcquireNextImageKHR(device, pAcquireInfo->swapchain, pAcquireInfo->timeout,
                                     pAcquireInfo->semaphore, pAcquireInfo->fence, pImageIndex);
    }
    if (!sc || !sc->async || !sc->threadsStarted) {
        return d->acquireNextImage2(device, pAcquireInfo, pImageIndex);
    }
    VkAcquireNextImageInfoKHR ai = *pAcquireInfo;
    uint64_t left = ai.timeout;
    for (;;) {
        const uint64_t slice = (left == UINT64_MAX) ? 1'000'000ull : std::min<uint64_t>(left, 1'000'000ull);
        ai.timeout = slice;
        sc->wsiTake();
        VkResult r = d->acquireNextImage2(device, &ai, pImageIndex);
        sc->wsiGive();
        if (r != VK_TIMEOUT && r != VK_NOT_READY) return r;
        if (left == UINT64_MAX) continue;
        if (left <= slice) return r;
        left -= slice;
    }
}

static VkResult myGetSwapchainImagesKHR(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages) {
    FxDevice* d = nullptr;
    FxSwapchain* sc = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(g_global->mutex);
        auto it = g_global->devices.find(device);
        if (it != g_global->devices.end()) d = it->second;
        auto it2 = g_global->swapchains.find(swapchain);
        if (it2 != g_global->swapchains.end()) sc = it2->second;
    }
    if (!d || !d->getSwapchainImages) return VK_ERROR_INITIALIZATION_FAILED;
    // 异步线程运行期间，presenter/worker 也通过 WSI 锁访问同一 swapchain；图像查询同样需要串行化
    // （参考 afmf-linux：vkGetSwapchainImagesKHR 与 acquire/present 共用 wsi_lock）。
    const bool lockWsi = sc && sc->async && sc->threadsStarted;
    if (lockWsi) sc->wsiTake();
    VkResult r = d->getSwapchainImages(device, swapchain, pSwapchainImageCount, pSwapchainImages);
    if (lockWsi) sc->wsiGive();
    return r;
}

// ---- Layer entrypoint ----
extern "C" __attribute__((visibility("default")))
VkResult vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* pVersionStruct) {
    if (!pVersionStruct || pVersionStruct->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT ||
        pVersionStruct->loaderLayerInterfaceVersion < 2)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (!g_global) {
        g_global = new FxLayerGlobal();
        g_global->cfg = FxLayerConfig::load();
        if (!g_global->cfg.enabled) {
            fxPublishInactiveStats();
            if (g_global->cfg.gamescopePassive)
                FXLOG("layer negotiated: disabled inside gamescope process (FRAYXEL_GAMESCOPE=1 passive; inner game gets the layer)");
            else
                FXLOG("layer negotiated: disabled by FRAYXEL_LAYER_ENABLE=0 / FRAYXEL_DISABLE=1 (pure passthrough)");
        } else {
        FXLOG("layer negotiated: mult=%d perf=%d balanced=%d half=%d lib=%s",
              g_global->cfg.multiplier, g_global->cfg.performance, g_global->cfg.balanced, g_global->cfg.halfFlow, g_global->cfg.libPath.c_str());
        // 先以 RTLD_GLOBAL 加载 Vulkan 符号 shim，使随后 dlopen 的 libfrayxel_vk.so 将 vk* 调用绑定到本层分发表
        {
            const char* shim = getenv("FRAYXEL_SHIM");
            std::string shimDefault;
            if (!shim) {
                std::string dir = fxSelfDir();
                shimDefault = (dir.empty() ? std::string("libfx_vk_shim.so") : dir + "/libfx_vk_shim.so");
                shim = shimDefault.c_str();
            }
            void* sh = dlopen(shim, RTLD_NOW | RTLD_GLOBAL);
            if (!sh) FXLOG("shim dlopen failed: %s", dlerror());
            else {
                FXLOG("shim loaded: %s", shim);
                g_shimRegister = reinterpret_cast<FxShimRegisterFn>(dlsym(sh, "fxLayerShimRegister"));
                g_shimUnregister = reinterpret_cast<FxShimUnregisterFn>(dlsym(sh, "fxLayerShimUnregister"));
                g_shimBindThread = reinterpret_cast<FxShimBindThreadFn>(dlsym(sh, "fxLayerShimBindThread"));
                FXLOG("shim symbols: register=%p unregister=%p bind=%p",
                      (void*)g_shimRegister, (void*)g_shimUnregister, (void*)g_shimBindThread);
            }
        }
        g_fx.load(g_global->cfg.libPath);
        }
    }
    pVersionStruct->loaderLayerInterfaceVersion = 2;
    pVersionStruct->pfnGetPhysicalDeviceProcAddr = nullptr;
    pVersionStruct->pfnGetDeviceProcAddr = myGetDeviceProcAddr;
    pVersionStruct->pfnGetInstanceProcAddr = myGetInstanceProcAddr;
    return VK_SUCCESS;
}
