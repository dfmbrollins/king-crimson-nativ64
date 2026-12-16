// Memory type choice for vkx's buffers: only types the buffer's requirements allow.
//
// Public issue 30 (RTX 3090, NVIDIA 595.45.04): the ReBAR type was picked by property flags alone. On
// that driver the first DEVICE_LOCAL|HOST_VISIBLE|HOST_COHERENT type is not in a buffer's
// memoryTypeBits, so the frame arena's first placement stopped the game ("memtype_incompatible").

#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>

namespace host::gfx::memory {

// The first memory type in `allowed` (a memoryTypeBits mask) that has every flag in `want` and none in
// `forbid`. Types without any flag in `avoid` come first; with none of those, the first that has them.
// UINT32_MAX when nothing fits.
inline uint32_t pick_memory_type(const VkPhysicalDeviceMemoryProperties& props, uint32_t allowed,
                                 VkMemoryPropertyFlags want, VkMemoryPropertyFlags forbid = 0,
                                 VkMemoryPropertyFlags avoid = 0) {
    uint32_t second = UINT32_MAX;
    for (uint32_t t = 0; t < props.memoryTypeCount && t < 32; ++t) {
        if (!(allowed & (1u << t)))
            continue;
        const VkMemoryPropertyFlags f = props.memoryTypes[t].propertyFlags;
        if ((f & want) != want || (f & forbid))
            continue;
        if (!(f & avoid))
            return t;
        if (second == UINT32_MAX)
            second = t;
    }
    return second;
}

} // namespace host::gfx::memory
