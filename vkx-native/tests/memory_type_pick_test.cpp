// Memory type choice honours the buffer's memoryTypeBits (public issue 30).
#include "gfx/memory/memory_type_pick.h"

#include <cstdio>
#include <cstdlib>

using host::gfx::memory::pick_memory_type;

static int failures = 0;
static void expect(bool ok, const char* what) {
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok)
        ++failures;
}

int main() {
    constexpr VkMemoryPropertyFlags DL = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    constexpr VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    constexpr VkMemoryPropertyFlags HC = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    constexpr VkMemoryPropertyFlags CA = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    VkPhysicalDeviceMemoryProperties p{};
    // 0: DL, 1: HV|HC, 2: HV|HC|CA, 3: DL|HV|HC|CA, 4: DL|HV|HC (images only), 5: DL|HV|HC
    const VkMemoryPropertyFlags types[] = {DL, HV | HC, HV | HC | CA, DL | HV | HC | CA, DL | HV | HC, DL | HV | HC};
    p.memoryTypeCount = 6;
    for (uint32_t i = 0; i < 6; ++i)
        p.memoryTypes[i].propertyFlags = types[i];
    const uint32_t all = 0x3f, buffers = 0x3f & ~(1u << 4);

    expect(pick_memory_type(p, all, DL | HV | HC, 0, CA) == 4, "without the mask the first uncached ReBAR type is 4");
    expect(pick_memory_type(p, buffers, DL | HV | HC, 0, CA) == 5, "a type buffers can't use is skipped (issue 30)");
    expect(pick_memory_type(p, buffers & ~(1u << 5), DL | HV | HC, 0, CA) == 3,
           "the cached ReBAR type when no uncached one is allowed");
    expect(pick_memory_type(p, 1u << 0, DL | HV | HC, 0, CA) == UINT32_MAX, "no ReBAR type allowed: none");
    expect(pick_memory_type(p, buffers, HV | HC | CA, DL) == 2, "cached system memory skips device-local types");
    expect(pick_memory_type(p, buffers & ~(1u << 2), HV | HC | CA, DL) == UINT32_MAX,
           "no cached system type allowed: none");
    expect(pick_memory_type(p, buffers, HV | HC) == 1, "plain host-visible fallback");
    p.memoryTypeCount = 0;
    expect(pick_memory_type(p, all, DL) == UINT32_MAX, "no types: none");
    std::printf("%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
