// The C ABI: version, build info and the host callbacks.
#include "vkx.h"
#include "vkx_host.h"
#include "build_stamp.h"
#include "xlat/translator.h"
#include "../host/gfx/code_patches/code_patch_table.h"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace {
std::atomic<const VkxHostCallbacks*> g_host{nullptr};
VkxHostCallbacks g_host_copy{};
// The 0.1 layout: struct_size, set_last_error, log_line.
constexpr size_t kHostV01 = offsetof(VkxHostCallbacks, adopt_thread);
} // namespace

namespace vkx {
const VkxHostCallbacks* host() {
    return g_host.load(std::memory_order_acquire);
}
} // namespace vkx

namespace host::win32 {
void set_last_error(uint32_t code) {
    const VkxHostCallbacks* h = vkx::host();
    if (h && h->set_last_error)
        h->set_last_error(code);
}
} // namespace host::win32

extern "C" uint32_t vkx_abi_version(void) {
    return (uint32_t{VKX_ABI_MAJOR} << 16) | VKX_ABI_MINOR;
}

extern "C" const char* vkx_build_info(void) {
#if VKX_HAVE_AMD_FG
    return "vkx-native " VKX_SOURCE_REVISION " amd-fg (no built-in shader overrides" VKX_NGX_NOTE ")";
#else
    return "vkx-native " VKX_SOURCE_REVISION " (no built-in shader overrides" VKX_NGX_NOTE ")";
#endif
}

// "xlat-<kVersion>-<digest>", the digest being the translator's sources' (as translation_provider_identity() starts
// with, host/app/translation.cpp), then the code patch table's digest when it has records
// (code_patches/code_patch_table.h, outside the sources' digest): 16 more hex digits, so a table edit still asks the
// launcher for a Prepare, which then only retranslates the programs the edit names.
extern "C" const char* vkx_translator_fingerprint(void) {
    static const std::string fp = [] {
        std::string s = "xlat-" + std::to_string(xlat::kVersion) + "-" HOST_TRANSLATOR_DIGEST_STR;
        if (const uint64_t t = vkx_code_patches::table_digest()) {
            char hex[17];
            std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(t));
            s += hex;
        }
        return s;
    }();
    return fp.c_str();
}

extern "C" int32_t vkx_init(const VkxHostCallbacks* host) {
    if (!host || host->struct_size < kHostV01 || !host->set_last_error)
        return -1;
    VkxHostCallbacks copy{};
    std::memcpy(&copy, host, host->struct_size < sizeof copy ? host->struct_size : sizeof copy);
    copy.struct_size = sizeof copy;
    g_host_copy = copy;
    g_host.store(&g_host_copy, std::memory_order_release);
    return 0;
}

extern "C" void vkx_shutdown(void) {
    g_host.store(nullptr, std::memory_order_release);
}
