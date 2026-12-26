// Frayxel Vulkan 库的下一层分发表 shim：
// Frayxel 的 vk.cpp 直接调用全局 vk* 符号，在 implicit layer 内这些符号是 loader trampoline，
// 不认 layer 视角的 VkPhysicalDevice/VkDevice 句柄。此 shim 与 vk.cpp 同 so 链接，把调用
// 重定向到 layer 捕获的“下一层”GIPA/GDPA 函数，并使用 layer 视角句柄。
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <atomic>
#include <unordered_map>
#include <vector>

namespace {
struct Dispatch {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
    // 实例级（physical device）
    PFN_vkGetPhysicalDeviceProperties getProps = nullptr;
    PFN_vkGetPhysicalDeviceFeatures getFeatures = nullptr;
    PFN_vkGetPhysicalDeviceFormatProperties getFormatProps = nullptr;
    PFN_vkGetPhysicalDeviceFormatProperties2 getFormatProps2 = nullptr;
    PFN_vkEnumerateDeviceExtensionProperties enumerateDeviceExt = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties getMemProps = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties getQueueProps = nullptr;
    // 设备级
    PFN_vkAllocateDescriptorSets allocateDescriptorSets = nullptr;
    PFN_vkAllocateMemory allocateMemory = nullptr;
    PFN_vkBindBufferMemory bindBufferMemory = nullptr;
    PFN_vkBindImageMemory bindImageMemory = nullptr;
    PFN_vkCmdBindDescriptorSets cmdBindDescriptorSets = nullptr;
    PFN_vkCmdBindPipeline cmdBindPipeline = nullptr;
    PFN_vkCmdCopyImage cmdCopyImage = nullptr;
    PFN_vkCmdDispatch cmdDispatch = nullptr;
    PFN_vkCmdPipelineBarrier cmdPipelineBarrier = nullptr;
    PFN_vkCmdResetQueryPool cmdResetQueryPool = nullptr;
    PFN_vkCmdWriteTimestamp cmdWriteTimestamp = nullptr;
    PFN_vkCreateBuffer createBuffer = nullptr;
    PFN_vkCreateComputePipelines createComputePipelines = nullptr;
    PFN_vkCreateDescriptorPool createDescriptorPool = nullptr;
    PFN_vkCreateDescriptorSetLayout createDescriptorSetLayout = nullptr;
    PFN_vkCreateImage createImage = nullptr;
    PFN_vkCreateImageView createImageView = nullptr;
    PFN_vkCreatePipelineLayout createPipelineLayout = nullptr;
    PFN_vkCreateQueryPool createQueryPool = nullptr;
    PFN_vkCreateSampler createSampler = nullptr;
    PFN_vkCreateShaderModule createShaderModule = nullptr;
    PFN_vkDestroyBuffer destroyBuffer = nullptr;
    PFN_vkDestroyDescriptorPool destroyDescriptorPool = nullptr;
    PFN_vkDestroyDescriptorSetLayout destroyDescriptorSetLayout = nullptr;
    PFN_vkDestroyImage destroyImage = nullptr;
    PFN_vkDestroyImageView destroyImageView = nullptr;
    PFN_vkDestroyPipeline destroyPipeline = nullptr;
    PFN_vkDestroyPipelineLayout destroyPipelineLayout = nullptr;
    PFN_vkDestroyQueryPool destroyQueryPool = nullptr;
    PFN_vkDestroySampler destroySampler = nullptr;
    PFN_vkDestroyShaderModule destroyShaderModule = nullptr;
    PFN_vkFreeMemory freeMemory = nullptr;
    PFN_vkGetBufferMemoryRequirements getBufferMemoryRequirements = nullptr;
    PFN_vkGetFenceStatus getFenceStatus = nullptr;
    PFN_vkGetImageMemoryRequirements getImageMemoryRequirements = nullptr;
    PFN_vkGetImageMemoryRequirements2 getImageMemoryRequirements2 = nullptr;
    PFN_vkGetQueryPoolResults getQueryPoolResults = nullptr;
    PFN_vkMapMemory mapMemory = nullptr;
    PFN_vkUnmapMemory unmapMemory = nullptr;
    PFN_vkUpdateDescriptorSets updateDescriptorSets = nullptr;
};

std::mutex g_mtx;
std::unordered_map<VkPhysicalDevice, Dispatch*> g_phys;
std::unordered_map<VkDevice, Dispatch*> g_dev;
std::vector<Dispatch*> g_retired; // 已销毁设备的 Dispatch 延迟到进程退出，防止其他线程 thread_local g_last 悬空
thread_local Dispatch* g_last = nullptr;
std::atomic<unsigned long> g_cmdCalls{0};

Dispatch* byPhys(VkPhysicalDevice p) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_phys.find(p);
    return it == g_phys.end() ? nullptr : it->second;
}
Dispatch* byDev(VkDevice d) {
    std::lock_guard<std::mutex> lk(g_mtx);
    if (!d) return nullptr;
    auto it = g_dev.find(d);
    return it == g_dev.end() ? nullptr : it->second;
}
Dispatch* byCmd() {
    Dispatch* d = g_last;  // thread_local: 每个线程由 fxLayerShimBindThread() 绑定自己的 device dispatch
    g_cmdCalls.fetch_add(1, std::memory_order_relaxed);
    return d;
}
template <class T> T load(PFN_vkVoidFunction f) { return reinterpret_cast<T>(f); }

#define CHECK_DEV(dev, ret) \
    Dispatch* dd = byDev(dev); \
    if (!dd) { fprintf(stderr, "[frayxel-shim] no dispatch for %s\n", __func__); return ret; }
#define CHECK_PHYS(phys, ret) \
    Dispatch* dd = byPhys(phys); \
    if (!dd) { fprintf(stderr, "[frayxel-shim] no dispatch for %s\n", __func__); return ret; }
#define CHECK_CMD(ret) \
    Dispatch* dd = byCmd(); \
    if (!dd) { fprintf(stderr, "[frayxel-shim] no dispatch for %s\n", __func__); return ret; }
} // namespace

extern "C" {

__attribute__((visibility("default")))
void fxLayerShimRegister(VkInstance instance, VkPhysicalDevice phys, VkDevice device,
                         PFN_vkGetInstanceProcAddr gipa, PFN_vkGetDeviceProcAddr gdpa) {
    auto* dd = new Dispatch();
    dd->instance = instance; dd->phys = phys; dd->device = device;
    dd->gipa = gipa; dd->gdpa = gdpa;
    auto gip = [&](const char* n) { return gipa ? gipa(instance, n) : nullptr; };
    auto gdp = [&](const char* n) { return gdpa ? gdpa(device, n) : nullptr; };
    dd->getProps = load<PFN_vkGetPhysicalDeviceProperties>(gip("vkGetPhysicalDeviceProperties"));
    dd->getFeatures = load<PFN_vkGetPhysicalDeviceFeatures>(gip("vkGetPhysicalDeviceFeatures"));
    dd->getFormatProps = load<PFN_vkGetPhysicalDeviceFormatProperties>(gip("vkGetPhysicalDeviceFormatProperties"));
    dd->getFormatProps2 = load<PFN_vkGetPhysicalDeviceFormatProperties2>(gip("vkGetPhysicalDeviceFormatProperties2"));
    dd->enumerateDeviceExt = load<PFN_vkEnumerateDeviceExtensionProperties>(gip("vkEnumerateDeviceExtensionProperties"));
    dd->getMemProps = load<PFN_vkGetPhysicalDeviceMemoryProperties>(gip("vkGetPhysicalDeviceMemoryProperties"));
    dd->getQueueProps = load<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(gip("vkGetPhysicalDeviceQueueFamilyProperties"));
    dd->allocateDescriptorSets = load<PFN_vkAllocateDescriptorSets>(gdp("vkAllocateDescriptorSets"));
    dd->allocateMemory = load<PFN_vkAllocateMemory>(gdp("vkAllocateMemory"));
    dd->bindBufferMemory = load<PFN_vkBindBufferMemory>(gdp("vkBindBufferMemory"));
    dd->bindImageMemory = load<PFN_vkBindImageMemory>(gdp("vkBindImageMemory"));
    dd->cmdBindDescriptorSets = load<PFN_vkCmdBindDescriptorSets>(gdp("vkCmdBindDescriptorSets"));
    dd->cmdBindPipeline = load<PFN_vkCmdBindPipeline>(gdp("vkCmdBindPipeline"));
    dd->cmdCopyImage = load<PFN_vkCmdCopyImage>(gdp("vkCmdCopyImage"));
    dd->cmdDispatch = load<PFN_vkCmdDispatch>(gdp("vkCmdDispatch"));
    dd->cmdPipelineBarrier = load<PFN_vkCmdPipelineBarrier>(gdp("vkCmdPipelineBarrier"));
    dd->cmdResetQueryPool = load<PFN_vkCmdResetQueryPool>(gdp("vkCmdResetQueryPool"));
    dd->cmdWriteTimestamp = load<PFN_vkCmdWriteTimestamp>(gdp("vkCmdWriteTimestamp"));
    dd->createBuffer = load<PFN_vkCreateBuffer>(gdp("vkCreateBuffer"));
    dd->createComputePipelines = load<PFN_vkCreateComputePipelines>(gdp("vkCreateComputePipelines"));
    dd->createDescriptorPool = load<PFN_vkCreateDescriptorPool>(gdp("vkCreateDescriptorPool"));
    dd->createDescriptorSetLayout = load<PFN_vkCreateDescriptorSetLayout>(gdp("vkCreateDescriptorSetLayout"));
    dd->createImage = load<PFN_vkCreateImage>(gdp("vkCreateImage"));
    dd->createImageView = load<PFN_vkCreateImageView>(gdp("vkCreateImageView"));
    dd->createPipelineLayout = load<PFN_vkCreatePipelineLayout>(gdp("vkCreatePipelineLayout"));
    dd->createQueryPool = load<PFN_vkCreateQueryPool>(gdp("vkCreateQueryPool"));
    dd->createSampler = load<PFN_vkCreateSampler>(gdp("vkCreateSampler"));
    dd->createShaderModule = load<PFN_vkCreateShaderModule>(gdp("vkCreateShaderModule"));
    dd->destroyBuffer = load<PFN_vkDestroyBuffer>(gdp("vkDestroyBuffer"));
    dd->destroyDescriptorPool = load<PFN_vkDestroyDescriptorPool>(gdp("vkDestroyDescriptorPool"));
    dd->destroyDescriptorSetLayout = load<PFN_vkDestroyDescriptorSetLayout>(gdp("vkDestroyDescriptorSetLayout"));
    dd->destroyImage = load<PFN_vkDestroyImage>(gdp("vkDestroyImage"));
    dd->destroyImageView = load<PFN_vkDestroyImageView>(gdp("vkDestroyImageView"));
    dd->destroyPipeline = load<PFN_vkDestroyPipeline>(gdp("vkDestroyPipeline"));
    dd->destroyPipelineLayout = load<PFN_vkDestroyPipelineLayout>(gdp("vkDestroyPipelineLayout"));
    dd->destroyQueryPool = load<PFN_vkDestroyQueryPool>(gdp("vkDestroyQueryPool"));
    dd->destroySampler = load<PFN_vkDestroySampler>(gdp("vkDestroySampler"));
    dd->destroyShaderModule = load<PFN_vkDestroyShaderModule>(gdp("vkDestroyShaderModule"));
    dd->freeMemory = load<PFN_vkFreeMemory>(gdp("vkFreeMemory"));
    dd->getBufferMemoryRequirements = load<PFN_vkGetBufferMemoryRequirements>(gdp("vkGetBufferMemoryRequirements"));
    dd->getFenceStatus = load<PFN_vkGetFenceStatus>(gdp("vkGetFenceStatus"));
    dd->getImageMemoryRequirements = load<PFN_vkGetImageMemoryRequirements>(gdp("vkGetImageMemoryRequirements"));
    dd->getImageMemoryRequirements2 = load<PFN_vkGetImageMemoryRequirements2>(gdp("vkGetImageMemoryRequirements2"));
    dd->getQueryPoolResults = load<PFN_vkGetQueryPoolResults>(gdp("vkGetQueryPoolResults"));
    dd->mapMemory = load<PFN_vkMapMemory>(gdp("vkMapMemory"));
    dd->unmapMemory = load<PFN_vkUnmapMemory>(gdp("vkUnmapMemory"));
    dd->updateDescriptorSets = load<PFN_vkUpdateDescriptorSets>(gdp("vkUpdateDescriptorSets"));
    std::lock_guard<std::mutex> lk(g_mtx);
    auto existing = g_dev.find(device);
    if (existing != g_dev.end()) {
        // 同一 device 已注册（不应发生）：保留原映射，释放新 Dispatch
        delete dd;
        g_last = existing->second;
        return;
    }
    // 同一 physical device 多设备共享时，不让后注册者覆盖已有 g_phys（物理查询结果相同；保留首个）
    if (g_phys.find(phys) == g_phys.end()) g_phys[phys] = dd;
    g_dev[device] = dd;
    g_last = dd;  // 仅当前线程生效；其他线程需 fxLayerShimBindThread
}

__attribute__((visibility("default")))
void fxLayerShimBindThread(VkDevice device) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_dev.find(device);
    g_last = it == g_dev.end() ? nullptr : it->second;
}

__attribute__((visibility("default")))
unsigned long fxLayerShimCmdCalls(void) { return g_cmdCalls.load(); }

__attribute__((visibility("default")))
void fxLayerShimUnregister(VkDevice device) {
    std::lock_guard<std::mutex> lk(g_mtx);
    auto it = g_dev.find(device);
    if (it == g_dev.end()) return;
    Dispatch* dd = it->second;
    auto ip = g_phys.find(dd->phys);
    if (ip != g_phys.end() && ip->second == dd) {
        // 若同物理设备还有其它未销毁 Dispatch，转交给它；否则移除
        Dispatch* replacement = nullptr;
        for (auto& kv : g_dev) {
            if (kv.first != device && kv.second && kv.second->phys == dd->phys) { replacement = kv.second; break; }
        }
        if (replacement) ip->second = replacement; else g_phys.erase(ip);
    }
    g_dev.erase(it);
    // 不用 delete：其他线程的 thread_local g_last 可能仍指向 dd（主线程/驱动线程）；延迟释放避免 UAF。
    g_retired.push_back(dd);
    if (g_last == dd) g_last = nullptr;
}

// ---- Physical device level ----
void vkGetPhysicalDeviceProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties) {
    CHECK_PHYS(physicalDevice, );
    if (dd->getProps) dd->getProps(physicalDevice, pProperties);
}
void vkGetPhysicalDeviceFeatures(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures) {
    CHECK_PHYS(physicalDevice, );
    if (dd->getFeatures) dd->getFeatures(physicalDevice, pFeatures);
}
void vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties) {
    CHECK_PHYS(physicalDevice, );
    if (dd->getFormatProps) dd->getFormatProps(physicalDevice, format, pFormatProperties);
}
void vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties) {
    CHECK_PHYS(physicalDevice, );
    if (dd->getFormatProps2) dd->getFormatProps2(physicalDevice, format, pFormatProperties);
}
VkResult vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice, const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties) {
    CHECK_PHYS(physicalDevice, VK_ERROR_EXTENSION_NOT_PRESENT);
    return dd->enumerateDeviceExt ? dd->enumerateDeviceExt(physicalDevice, pLayerName, pPropertyCount, pProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
}
void vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties) {
    CHECK_PHYS(physicalDevice, );
    if (dd->getMemProps) dd->getMemProps(physicalDevice, pMemoryProperties);
}
void vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties) {
    CHECK_PHYS(physicalDevice, );
    if (dd->getQueueProps) dd->getQueueProps(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
}

// ---- Device level ----
VkResult vkAllocateDescriptorSets(VkDevice device, const VkDescriptorSetAllocateInfo* pAllocateInfo, VkDescriptorSet* pDescriptorSets) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->allocateDescriptorSets ? dd->allocateDescriptorSets(device, pAllocateInfo, pDescriptorSets) : VK_ERROR_DEVICE_LOST;
}
VkResult vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo* pAllocateInfo, const VkAllocationCallbacks* pAllocator, VkDeviceMemory* pMemory) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->allocateMemory ? dd->allocateMemory(device, pAllocateInfo, pAllocator, pMemory) : VK_ERROR_DEVICE_LOST;
}
VkResult vkBindBufferMemory(VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->bindBufferMemory ? dd->bindBufferMemory(device, buffer, memory, memoryOffset) : VK_ERROR_DEVICE_LOST;
}
VkResult vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->bindImageMemory ? dd->bindImageMemory(device, image, memory, memoryOffset) : VK_ERROR_DEVICE_LOST;
}
void vkCmdBindDescriptorSets(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets, uint32_t dynamicOffsetCount, const uint32_t* pDynamicOffsets) {
    CHECK_CMD();
    if (dd->cmdBindDescriptorSets) dd->cmdBindDescriptorSets(commandBuffer, pipelineBindPoint, layout, firstSet, descriptorSetCount, pDescriptorSets, dynamicOffsetCount, pDynamicOffsets);
}
void vkCmdBindPipeline(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline) {
    CHECK_CMD();
    if (dd->cmdBindPipeline) dd->cmdBindPipeline(commandBuffer, pipelineBindPoint, pipeline);
}
void vkCmdCopyImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageCopy* pRegions) {
    CHECK_CMD();
    if (dd->cmdCopyImage) dd->cmdCopyImage(commandBuffer, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
}
void vkCmdDispatch(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) {
    CHECK_CMD();
    if (dd->cmdDispatch) dd->cmdDispatch(commandBuffer, groupCountX, groupCountY, groupCountZ);
}
void vkCmdPipelineBarrier(VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers) {
    CHECK_CMD();
    if (dd->cmdPipelineBarrier) dd->cmdPipelineBarrier(commandBuffer, srcStageMask, dstStageMask, dependencyFlags, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
}
void vkCmdResetQueryPool(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount) {
    CHECK_CMD();
    if (dd->cmdResetQueryPool) dd->cmdResetQueryPool(commandBuffer, queryPool, firstQuery, queryCount);
}
void vkCmdWriteTimestamp(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkQueryPool queryPool, uint32_t query) {
    CHECK_CMD();
    if (dd->cmdWriteTimestamp) dd->cmdWriteTimestamp(commandBuffer, pipelineStage, queryPool, query);
}
VkResult vkCreateBuffer(VkDevice device, const VkBufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBuffer* pBuffer) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createBuffer ? dd->createBuffer(device, pCreateInfo, pAllocator, pBuffer) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateComputePipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkComputePipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createComputePipelines ? dd->createComputePipelines(device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorPool* pDescriptorPool) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createDescriptorPool ? dd->createDescriptorPool(device, pCreateInfo, pAllocator, pDescriptorPool) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateDescriptorSetLayout(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorSetLayout* pSetLayout) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createDescriptorSetLayout ? dd->createDescriptorSetLayout(device, pCreateInfo, pAllocator, pSetLayout) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateImage(VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createImage ? dd->createImage(device, pCreateInfo, pAllocator, pImage) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateImageView(VkDevice device, const VkImageViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImageView* pView) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createImageView ? dd->createImageView(device, pCreateInfo, pAllocator, pView) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreatePipelineLayout(VkDevice device, const VkPipelineLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineLayout* pPipelineLayout) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createPipelineLayout ? dd->createPipelineLayout(device, pCreateInfo, pAllocator, pPipelineLayout) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateQueryPool(VkDevice device, const VkQueryPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkQueryPool* pQueryPool) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createQueryPool ? dd->createQueryPool(device, pCreateInfo, pAllocator, pQueryPool) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateSampler(VkDevice device, const VkSamplerCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSampler* pSampler) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createSampler ? dd->createSampler(device, pCreateInfo, pAllocator, pSampler) : VK_ERROR_DEVICE_LOST;
}
VkResult vkCreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->createShaderModule ? dd->createShaderModule(device, pCreateInfo, pAllocator, pShaderModule) : VK_ERROR_DEVICE_LOST;
}
void vkDestroyBuffer(VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyBuffer) dd->destroyBuffer(device, buffer, pAllocator);
}
void vkDestroyDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyDescriptorPool) dd->destroyDescriptorPool(device, descriptorPool, pAllocator);
}
void vkDestroyDescriptorSetLayout(VkDevice device, VkDescriptorSetLayout descriptorSetLayout, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyDescriptorSetLayout) dd->destroyDescriptorSetLayout(device, descriptorSetLayout, pAllocator);
}
void vkDestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyImage) dd->destroyImage(device, image, pAllocator);
}
void vkDestroyImageView(VkDevice device, VkImageView imageView, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyImageView) dd->destroyImageView(device, imageView, pAllocator);
}
void vkDestroyPipeline(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyPipeline) dd->destroyPipeline(device, pipeline, pAllocator);
}
void vkDestroyPipelineLayout(VkDevice device, VkPipelineLayout pipelineLayout, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyPipelineLayout) dd->destroyPipelineLayout(device, pipelineLayout, pAllocator);
}
void vkDestroyQueryPool(VkDevice device, VkQueryPool queryPool, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyQueryPool) dd->destroyQueryPool(device, queryPool, pAllocator);
}
void vkDestroySampler(VkDevice device, VkSampler sampler, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroySampler) dd->destroySampler(device, sampler, pAllocator);
}
void vkDestroyShaderModule(VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->destroyShaderModule) dd->destroyShaderModule(device, shaderModule, pAllocator);
}
void vkFreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* pAllocator) {
    CHECK_DEV(device, );
    if (dd->freeMemory) dd->freeMemory(device, memory, pAllocator);
}
void vkGetBufferMemoryRequirements(VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements) {
    CHECK_DEV(device, );
    if (dd->getBufferMemoryRequirements) dd->getBufferMemoryRequirements(device, buffer, pMemoryRequirements);
}
VkResult vkGetFenceStatus(VkDevice device, VkFence fence) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->getFenceStatus ? dd->getFenceStatus(device, fence) : VK_ERROR_DEVICE_LOST;
}
void vkGetImageMemoryRequirements(VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements) {
    CHECK_DEV(device, );
    if (dd->getImageMemoryRequirements) dd->getImageMemoryRequirements(device, image, pMemoryRequirements);
}
void vkGetImageMemoryRequirements2(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements) {
    CHECK_DEV(device, );
    if (dd->getImageMemoryRequirements2) dd->getImageMemoryRequirements2(device, pInfo, pMemoryRequirements);
}
VkResult vkGetQueryPoolResults(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, size_t dataSize, void* pData, VkDeviceSize stride, VkQueryResultFlags flags) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->getQueryPoolResults ? dd->getQueryPoolResults(device, queryPool, firstQuery, queryCount, dataSize, pData, stride, flags) : VK_ERROR_DEVICE_LOST;
}
VkResult vkMapMemory(VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void** ppData) {
    CHECK_DEV(device, VK_ERROR_DEVICE_LOST);
    return dd->mapMemory ? dd->mapMemory(device, memory, offset, size, flags, ppData) : VK_ERROR_DEVICE_LOST;
}
void vkUnmapMemory(VkDevice device, VkDeviceMemory memory) {
    CHECK_DEV(device, );
    if (dd->unmapMemory) dd->unmapMemory(device, memory);
}
void vkUpdateDescriptorSets(VkDevice device, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites, uint32_t descriptorCopyCount, const VkCopyDescriptorSet* pDescriptorCopies) {
    CHECK_DEV(device, );
    if (dd->updateDescriptorSets) dd->updateDescriptorSets(device, descriptorWriteCount, pDescriptorWrites, descriptorCopyCount, pDescriptorCopies);
}

} // extern "C"
