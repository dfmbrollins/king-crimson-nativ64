// Exercise the real XMem budget check. Linux backs these frame IDs only on first touch.
#include "gfx/memory/game_budgets.h"
#include "gfx/memory/alias_page_history.h"
#include "gfx/memory/gpu_memory.h"
#include "gfx/rt_pool_plan.h"
#include "gfx/rt_manager_internal.h"
#include "mem/xmem.h"
#include "vkx.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
using namespace host::gfx::memory;
constexpr uint64_t MiB = 1ull << 20;
constexpr uint64_t GiB = 1ull << 30;
constexpr uint64_t page = host::mem::kPageSize;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "boot_pool_test: %s failed\n", what);
        std::exit(1);
    }
}

void set_last_error(uint32_t) {}

void reported_allocation() {
    // Issue #9: 16 GiB installed, less than 16 GiB visible to Linux. Use a representative
    // MemTotal that yields the logged title budget, not the test machine's RAM.
    VkxHostCallbacks host_callbacks{sizeof host_callbacks, set_last_error};
    check(vkx_init(&host_callbacks) == 0, "init");
    VkxMemConfig config{sizeof config, "11796", 0};
    check(vkx_mem_start(&config) == 0, "start XMem");
    VkxMemStats stats{sizeof stats};
    check(vkx_mem_stats(&stats) == 0 && stats.title_budget_bytes == host::mem::derive_title_budget_bytes(15892 * MiB),
          "auto title budget");
    using Alloc = int32_t(__attribute__((ms_abi)) *)(uint64_t, uint64_t*, uint64_t*);
    using Free = int32_t(__attribute__((ms_abi)) *)(uint64_t, const uint64_t*);
    auto alloc = reinterpret_cast<Alloc>(vkx_lookup_export("xmem.dll", "XMemAllocatePhysicalPages"));
    auto release = reinterpret_cast<Free>(vkx_lookup_export("xmem.dll", "XMemFreePhysicalPages"));
    check(alloc && release, "XMem exports");
    uint64_t used = 6471 * MiB / page;
    std::vector<uint64_t> prior(used);
    check(alloc(0x180, &used, prior.data()) && used == prior.size(), "prior allocations");
    const auto b = boot_budgets_for_card(16303 * MiB, 0, stats.title_budget_bytes).budgets;
    uint64_t count = b.page_pool / page;
    std::vector<uint64_t> pool(count);
    check(alloc(0x180, &count, pool.data()) && count == pool.size(), "admit entire streaming pool");
    check(b.page_pool == 4628 * MiB && b.main > kSeriesSBudgets.main && b.main < kSeriesXBudgets.main,
          "scale streaming categories with the pool");
    check(vkx_mem_stats(&stats) == 0 && stats.title_budget_bytes - stats.title_used_bytes == 697 * MiB,
          "remaining XMem budget");
    check(release(count, pool.data()) && release(used, prior.data()), "release frames");
    vkx_shutdown();
}

void tiers() {
    constexpr uint64_t tight = 11796 * MiB;
    constexpr uint64_t stock = host::mem::kSeriesXTitleBytes;
    const auto pool = [](uint64_t vram, uint64_t title) {
        return boot_budgets_for_card(vram, 0, title).budgets.page_pool;
    };
    check(pool(10 * GiB - 1, tight) == kSeriesSBudgets.page_pool, "small card floor");
    check(pool(10 * GiB, tight + page - 1) == 4628 * MiB, "10 GiB boundary and page alignment");
    check(pool(16 * GiB, 11 * GiB) == kSeriesSBudgets.page_pool, "low title budget floor");
    check(pool(16 * GiB, stock) == kSeriesXBudgets.page_pool, "stock title budget");
    check(pool(20 * GiB, tight) == 4628 * MiB, "large card with low RAM");
    check(pool(32 * GiB, 24 * GiB) == 10 * GiB, "large card with ample RAM");
    check(boot_budgets_for_card(0, 16 * GiB, tight).budgets.page_pool == 4628 * MiB, "unknown VRAM");
    const auto fallback = static_budgets_for_card(16 * GiB, 0, tight);
    check(fallback.budgets.page_pool == 4628 * MiB && fallback.budgets.main == kSeriesSBudgets.main,
          "static fallback caps the pool but keeps static categories");
    check(static_budgets_for_card(16 * GiB, 0, stock).budgets.page_pool == kSeriesXBudgets.page_pool,
          "static stock budget");
    check(static_budgets_for_card(8 * GiB, 0, tight).budgets.page_pool == kSeriesSBudgets.page_pool,
          "static small card floor");
}
void alias_history() {
    check(!Options{}.alias_history, "normal play does not allocate page history");
    constexpr uint64_t page = 0x40000;
    auto normal = alias_page_details(page, 2, 0, 7, nullptr);
    check(normal.find("history=off") != std::string::npos && normal.find("bind_submit_seq") == std::string::npos,
          "disabled history never reports invented events");
    AliasPageHistory h;
    check(alias_page_details(page, 0, 0, 1, &h).find("history=never_bound") != std::string::npos, "never mapped");
    h.record(0, 42, 5000000000ull);
    h.record(42, 42, 5000000001ull);
    h.record(42, 0, 5000000002ull);
    check(alias_page_details(page, 2, 0, 7, &h) ==
          "page=0x40000 bind_gen=2 current_frame=0 unmap_seq=7 history=unbind last_frame=42 "
          "bind_submit_seq=5000000000 clear_submit_seq=5000000002", "last bind and unbind, including 64-bit sequence");
    h.record(0, 71, 5000000003ull);
    h.record(71, 72, 5000000004ull);
    check(h.last == AliasPageHistory::Event::Replace && h.last_frame == 72 && h.clear_submit == h.bind_submit,
          "in-place replacement");
    h.record(72, 0, 5000000004ull, AliasPageHistory::Event::Rollback);
    check(alias_page_details(page, 5, 0, 8, &h).find("history=rollback last_frame=72") != std::string::npos,
          "failed map is not an ordinary unmap");
}
} // namespace

int main() {
    alias_history();
    auto supports = [](uint64_t mib, bool host_twin, bool placed = true, bool fd = true) {
        return host::gfx::memory::GpuMemory::check_discrete_requirements(
            "fixture", placed, mib << 20, 12ull << 30, fd, true, host_twin).empty();
    };
    check(!supports(246, false) && supports(246, true) && supports(12288, false), "small BAR requires host twin");
    check(!supports(246, true, false) && !supports(246, true, true, false) && !supports(0, true) &&
          !supports(64, true), "small BAR requires placement, FD and space for renderer tables");
    using host::gfx::rt_detail::blas_vk_build_flags;
    for (bool fetch : {false, true}) {
        const auto initial = blas_vk_build_flags(3, fetch, true);
        check(initial == blas_vk_build_flags(3 | 0x20, fetch, true), "BLAS initial build and update agree");
        check((initial & VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR) &&
              !(initial & VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR), "guarded dynamic BLAS");
        check(blas_vk_build_flags(3, fetch) == (initial | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR),
              "ordinary BLAS still compact");
        check(blas_vk_build_flags(2, fetch, true) == blas_vk_build_flags(2, fetch), "static BLAS unchanged");
    }
    {
        using namespace host::gfx;
        const RtPlanInput items[] = {{1, false, true, 6, 6, 4096, 256, 1}, {2, false, true, 8, 8, 4096, 256, 1}};
        const RtPlanAsyncOverlapWindow base[] = {{8, 8, 10}}, extended[] = {{8, 8, 10, 6}};
        auto a = plan_rt_pool(items, 1, 1, {}, base);
        auto b = plan_rt_pool(items, 1, 1, {}, extended);
        check(verify_rt_pool_plan(items, a, 1, nullptr, {}, base) && a.total_planned_bytes == 4096, "forward reuse");
        check(!verify_rt_pool_plan(items, a, 1, nullptr, {}, extended), "backward conflict is rejected");
        check(verify_rt_pool_plan(items, b, 1, nullptr, {}, extended) && b.total_planned_bytes == 8192, "extended separation");
    }
    reported_allocation();
    tiers();
    std::puts("boot_pool_test: ok");
}
