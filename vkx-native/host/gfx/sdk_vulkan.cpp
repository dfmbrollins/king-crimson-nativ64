#include "gfx/sdk_vulkan.h"
#include <vulkan/vulkan.h>
#include <cstring>
#include "gfx/desc/root_signature.h"
#include <mutex>
#include <array>

namespace {
// Use the header's full signature, including arguments on the Win64 stack. The
// loader dispatches on the actual first argument, not a cached device or ICD.
// Win64 allocation callbacks cannot be called by a SysV driver. Pair every
// allocation and free with Vulkan's own allocator instead.
template <class T> T native_arg(T value) { return value; }
const VkAllocationCallbacks* native_arg(const VkAllocationCallbacks*) { return nullptr; }

template <auto Fn> struct Bridge;
template <class R, class... A, R (*Fn)(A...)> struct Bridge<Fn> {
    static R __attribute__((ms_abi)) call(A... args) { return Fn(native_arg(args)...); }
};

// Intel queries adapter requirements through a temporary instance. Only
// instances made here may be destroyed through this interface. The renderer
// instance, queue and device remain owned by vkx.
std::mutex probe_lock;
std::array<VkInstance, 8> probes{};
VkResult __attribute__((ms_abi)) create_probe(const VkInstanceCreateInfo* info, const VkAllocationCallbacks*, VkInstance* out) {
    if (!info || !out || info->pNext || info->enabledLayerCount) return VK_ERROR_INITIALIZATION_FAILED;
    VkInstance instance{};
    const auto rc = vkCreateInstance(info, nullptr, &instance);
    if (rc != VK_SUCCESS) return rc;
    {
        std::lock_guard lock(probe_lock);
        for (auto& probe : probes) {
            if (probe) continue;
            *out = probe = instance;
            return VK_SUCCESS;
        }
    }
    vkDestroyInstance(instance, nullptr);
    return VK_ERROR_TOO_MANY_OBJECTS;
}
void __attribute__((ms_abi)) destroy_probe(VkInstance instance, const VkAllocationCallbacks*) {
    if (!instance) return;
    bool owned = false;
    {
        std::lock_guard lock(probe_lock);
        for (auto& probe : probes) {
            if (probe != instance) continue;
            probe = VK_NULL_HANDLE;
            owned = true;
            break;
        }
    }
    if (owned) vkDestroyInstance(instance, nullptr);
}

// xessVKInit uploads its model on the calling thread. Only the exact queue
// held exclusively by the host during initialization may submit these uploads.
// A cached function pointer is rechecked on every call, including after init.
thread_local VkQueue init_queue = VK_NULL_HANDLE;
thread_local std::mutex* init_lock = nullptr;
VkResult __attribute__((ms_abi)) init_submit(VkQueue queue, uint32_t count, const VkSubmitInfo* infos, VkFence fence) {
    if (!init_queue || queue != init_queue) return VK_ERROR_INITIALIZATION_FAILED;
    std::unique_lock<std::mutex> guard;
    if (init_lock) guard = std::unique_lock(*init_lock);
    return vkQueueSubmit(queue, count, infos, fence);
}
VkResult __attribute__((ms_abi)) init_submit2(VkQueue queue, uint32_t count, const VkSubmitInfo2* infos, VkFence fence) {
    if (!init_queue || queue != init_queue) return VK_ERROR_INITIALIZATION_FAILED;
    std::unique_lock<std::mutex> guard;
    if (init_lock) guard = std::unique_lock(*init_lock);
    return vkQueueSubmit2(queue, count, infos, fence);
}
VkResult __attribute__((ms_abi)) init_wait(VkQueue queue) {
    if (!init_queue || queue != init_queue) return VK_ERROR_INITIALIZATION_FAILED;
    std::unique_lock<std::mutex> guard;
    if (init_lock) guard = std::unique_lock(*init_lock);
    return vkQueueWaitIdle(queue);
}

// Native availability and the provider allowlist must both agree. A raw
// vkGet*ProcAddr would hand back SysV pointers to the guest on the second hop.
void* __attribute__((ms_abi)) device_proc(VkDevice device, const char* name) {
    if (!device || !name || !vkGetDeviceProcAddr(device, name))
        return nullptr;
    return vkx_sdk_vulkan_import(name);
}
void* __attribute__((ms_abi)) instance_proc(VkInstance instance, const char* name) {
    if (!name || !vkGetInstanceProcAddr(instance, name))
        return nullptr;
    return vkx_sdk_vulkan_import(name);
}
} // namespace

namespace host::gfx {
SdkInitQueue::SdkInitQueue(VkQueue queue, std::mutex* lock) : previous_(init_queue), previous_lock_(init_lock) { init_queue = queue; init_lock = lock; }
SdkInitQueue::~SdkInitQueue() { init_queue = previous_; init_lock = previous_lock_; }
} // namespace host::gfx

extern "C" void* vkx_sdk_vulkan_import(const char* name) {
    if (!name)
        return nullptr;
    if (!std::strcmp(name, "vkGetDeviceProcAddr"))
        return reinterpret_cast<void*>(&device_proc);
    if (!std::strcmp(name, "vkGetInstanceProcAddr"))
        return reinterpret_cast<void*>(&instance_proc);
    if (!std::strcmp(name, "vkCreateInstance")) return reinterpret_cast<void*>(&create_probe);
    if (!std::strcmp(name, "vkDestroyInstance")) return reinterpret_cast<void*>(&destroy_probe);
    if (init_queue) {
        if (!std::strcmp(name, "vkQueueSubmit")) return reinterpret_cast<void*>(&init_submit);
        if (!std::strcmp(name, "vkQueueSubmit2")) return reinterpret_cast<void*>(&init_submit2);
        if (!std::strcmp(name, "vkQueueWaitIdle")) return reinterpret_cast<void*>(&init_wait);
    }
    // Never expose a device-wide wait, a WSI call or the device lifetime.
#define SDK(fn) if (!std::strcmp(name, #fn)) return reinterpret_cast<void*>(&Bridge<fn>::call)
    SDK(vkEnumerateInstanceVersion);
    SDK(vkEnumerateInstanceLayerProperties);
    SDK(vkEnumerateInstanceExtensionProperties);
    SDK(vkEnumeratePhysicalDevices);
    SDK(vkEnumerateDeviceExtensionProperties);
    SDK(vkGetPhysicalDeviceQueueFamilyProperties);
    SDK(vkGetPhysicalDeviceProperties);
    SDK(vkGetPhysicalDeviceProperties2);
    SDK(vkGetPhysicalDeviceFeatures);
    SDK(vkGetPhysicalDeviceFeatures2);
    SDK(vkGetPhysicalDeviceMemoryProperties);
    SDK(vkGetPhysicalDeviceMemoryProperties2);
    SDK(vkGetPhysicalDeviceFormatProperties);
    SDK(vkGetPhysicalDeviceImageFormatProperties);
    SDK(vkGetDeviceQueue);
    SDK(vkGetDeviceQueue2);
    SDK(vkCreateFence);
    SDK(vkDestroyFence);
    SDK(vkResetFences);
    SDK(vkGetFenceStatus);
    SDK(vkWaitForFences);
    SDK(vkCreateEvent);
    SDK(vkDestroyEvent);
    SDK(vkCreateQueryPool);
    SDK(vkDestroyQueryPool);
    SDK(vkGetQueryPoolResults);
    SDK(vkCmdResetQueryPool);
    SDK(vkCmdWriteTimestamp);
    SDK(vkCmdWriteTimestamp2);
    SDK(vkGetBufferDeviceAddress);
    SDK(vkGetPhysicalDeviceQueueFamilyProperties2);
    SDK(vkGetPhysicalDeviceFormatProperties2);
    SDK(vkGetPhysicalDeviceImageFormatProperties2);
    SDK(vkBindBufferMemory2);
    SDK(vkBindImageMemory2);
    SDK(vkMergePipelineCaches);
    SDK(vkAllocateMemory);
    SDK(vkFreeMemory);
    SDK(vkMapMemory);
    SDK(vkUnmapMemory);
    SDK(vkFlushMappedMemoryRanges);
    SDK(vkInvalidateMappedMemoryRanges);
    SDK(vkBindBufferMemory);
    SDK(vkBindImageMemory);
    SDK(vkGetBufferMemoryRequirements);
    SDK(vkGetImageMemoryRequirements);
    SDK(vkGetBufferMemoryRequirements2);
    SDK(vkGetImageMemoryRequirements2);
    SDK(vkCreateBuffer);
    SDK(vkDestroyBuffer);
    SDK(vkCreateBufferView);
    SDK(vkDestroyBufferView);
    SDK(vkCreateImage);
    SDK(vkDestroyImage);
    SDK(vkCreateImageView);
    SDK(vkDestroyImageView);
    SDK(vkCreateSampler);
    SDK(vkDestroySampler);
    SDK(vkCreateShaderModule);
    SDK(vkDestroyShaderModule);
    SDK(vkCreatePipelineCache);
    SDK(vkDestroyPipelineCache);
    SDK(vkGetPipelineCacheData);
    SDK(vkCreatePipelineLayout);
    SDK(vkDestroyPipelineLayout);
    SDK(vkCreateComputePipelines);
    SDK(vkCreateGraphicsPipelines);
    SDK(vkDestroyPipeline);
    SDK(vkCreateDescriptorPool);
    SDK(vkDestroyDescriptorPool);
    SDK(vkResetDescriptorPool);
    SDK(vkCreateDescriptorSetLayout);
    SDK(vkDestroyDescriptorSetLayout);
    SDK(vkAllocateDescriptorSets);
    SDK(vkFreeDescriptorSets);
    SDK(vkUpdateDescriptorSets);
    SDK(vkCreateRenderPass);
    SDK(vkDestroyRenderPass);
    SDK(vkCreateFramebuffer);
    SDK(vkDestroyFramebuffer);
    SDK(vkCreateSemaphore);
    SDK(vkDestroySemaphore);
    SDK(vkGetSemaphoreCounterValue);
    SDK(vkCreateCommandPool);
    SDK(vkDestroyCommandPool);
    SDK(vkResetCommandPool);
    SDK(vkAllocateCommandBuffers);
    SDK(vkFreeCommandBuffers);
    SDK(vkBeginCommandBuffer);
    SDK(vkEndCommandBuffer);
    SDK(vkResetCommandBuffer);
    SDK(vkCmdBeginRenderPass);
    SDK(vkCmdEndRenderPass);
    SDK(vkCmdBindPipeline);
    SDK(vkCmdBindDescriptorSets);
    SDK(vkCmdSetScissor);
    SDK(vkCmdSetViewport);
    SDK(vkCmdDraw);
    SDK(vkCmdDispatch);
    SDK(vkCmdDispatchIndirect);
    SDK(vkCmdPipelineBarrier);
    SDK(vkCmdPipelineBarrier2);
    SDK(vkCmdClearColorImage);
    SDK(vkCmdCopyImage);
    SDK(vkCmdCopyBuffer);
    SDK(vkCmdCopyImageToBuffer);
    SDK(vkCmdCopyBufferToImage);
    SDK(vkCmdBlitImage);
    SDK(vkCmdFillBuffer);
    SDK(vkCmdUpdateBuffer);
    SDK(vkCmdPushConstants);
#undef SDK
    return nullptr;
}

// XeSS imports these helpers lazily even with the Vulkan backend. No D3D
// device is needed. Reroute the unversioned v1.0 entry to the same serializer.
extern "C" GFX_MS_ABI int32_t vkx_sdk_serialize_root(const host::gfx::D3D12RootSignatureDesc* desc,
                                                    uint32_t version, void** blob, void** errors) {
    if (!desc || version != 1) {
        if (blob) *blob = nullptr;
        if (errors) *errors = nullptr;
        return int32_t(0x80070057u);
    }
    host::gfx::D3D12VersionedRootSignatureDesc full{};
    full.version = 1;
    full.desc_1_0 = *desc;
    return host::gfx::host_D3D12SerializeVersionedRootSignature(&full, blob, errors);
}

// Resolve the Intel model's shader descriptor tables against the verified
// Vulkan program layout. A static sampler uses the sentinel binding UINT32_MAX.
extern "C" int vkx_xefg_root(const uint8_t* data, size_t length, const uint32_t* bindings,
                              size_t count, uint32_t* slots, uint32_t* sampler) {
    host::gfx::RootLayout root;
    if (count > 17 || !host::gfx::decode_root_signature_blob(data, length, root)) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (bindings[i] == UINT32_MAX) {
            if (root.static_samplers.size() != 1) return 0;
            std::memcpy(sampler, &root.static_samplers[0], sizeof(root.static_samplers[0]));
            continue;
        }
        bool found = false;
        for (size_t table = 0; table < root.parameters.size(); ++table) {
            uint64_t offset = 0;
            for (const auto& range : root.parameters[table].ranges) {
                if (range.offset_in_descriptors_from_table_start != UINT32_MAX)
                    offset = range.offset_in_descriptors_from_table_start;
                uint64_t base = uint64_t(range.range_type) * 64 + range.base_shader_register;
                if (!range.register_space && bindings[i] >= base && bindings[i] - base < range.num_descriptors) {
                    const auto index = offset + bindings[i] - base;
                    if (index >= 65536 || table >= 16 || found) return 0;
                    slots[2*i] = uint32_t(table);
                    slots[2*i+1] = uint32_t(index);
                    found = true;
                }
                offset += range.num_descriptors;
            }
        }
        if (!found) return 0;
    }
    return 1;
}
