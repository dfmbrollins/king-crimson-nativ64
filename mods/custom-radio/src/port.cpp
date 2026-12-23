#include "port.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <string>

namespace fmport {
namespace {

std::atomic<uint8_t*> g_base{nullptr};

// Permissions of the mapping that holds [p, p+n): bit 0 read, 1 write, 2 exec; -1 if not in one mapping.
int perms(const void* p, size_t n)
{
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return -1;
    const uintptr_t a = (uintptr_t)p;
    char line[512];
    int found = -1;
    uintptr_t need = a;   // adjacent mappings with the same answer are followed
    int acc = 7;
    while (fgets(line, sizeof line, f)) {
        uint64_t lo = 0, hi = 0;
        char pr[8] = {};
        if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &lo, &hi, pr) != 3) continue;
        if (need < lo || need >= hi) continue;
        acc &= (pr[0] == 'r' ? 1 : 0) | (pr[1] == 'w' ? 2 : 0) | (pr[2] == 'x' ? 4 : 0);
        if (a + n <= hi) { found = acc; break; }
        need = hi;
    }
    fclose(f);
    return found;
}

} // namespace

uint8_t* find_game_base() { return g_base.load(); }
void port_set_game_base(uint8_t* base) { g_base = base; }

std::vector<std::pair<uint64_t, uint32_t>>& shared_index(int which)
{
    static std::vector<std::pair<uint64_t, uint32_t>> index[2];
    return index[which ? 1 : 0];
}

bool port_preload_index(const char* path, int which)
{
    // The format of upstream's load_index: "LSIX", 1, the count, then the count's 12-byte records (key, value).
    static const char kMagic[8] = {'L', 'S', 'I', 'X', 1, 0, 0, 0};
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    char hdr[12] = {};
    uint32_t n = 0;
    std::vector<uint8_t> raw;
    bool ok = fread(hdr, 1, sizeof hdr, f) == sizeof hdr && memcmp(hdr, kMagic, sizeof kMagic) == 0;
    if (ok) {
        memcpy(&n, hdr + 8, 4);
        // The count must be the file's own, so that a damaged one cannot ask for gigabytes.
        ok = n > 0 && fseek(f, 0, SEEK_END) == 0 && (uint64_t)ftell(f) >= 12 + (uint64_t)n * 12 && fseek(f, 12, SEEK_SET) == 0;
    }
    if (ok) {
        raw.resize((size_t)n * 12);
        ok = fread(raw.data(), 1, raw.size(), f) == raw.size();
    }
    fclose(f);
    if (!ok) return false;
    std::vector<std::pair<uint64_t, uint32_t>> index(n);
    for (size_t i = 0; i < n; ++i) {
        memcpy(&index[i].first, &raw[i * 12], 8);
        memcpy(&index[i].second, &raw[i * 12 + 8], 4);
    }
    if (!std::is_sorted(index.begin(), index.end())) std::sort(index.begin(), index.end());
    shared_index(which).swap(index);
    return true;
}

bool port_mapped(const void* p, size_t n, bool exec)
{
    if (!p) return false;
    const int pr = perms(p, n);
    return pr >= 0 && (pr & 1) && (!exec || (pr & 4));
}

bool port_swap_pointer(void** slot, void* fn, void** old)
{
    const int pr = perms(slot, sizeof(void*));
    if (pr < 0) return false;
    const long page = sysconf(_SC_PAGESIZE);
    void* start = (void*)((uintptr_t)slot & ~(uintptr_t)(page - 1));
    const size_t len = ((uintptr_t)slot + sizeof(void*) - (uintptr_t)start + page - 1) & ~(size_t)(page - 1);
    const int prot = ((pr & 1) ? PROT_READ : 0) | ((pr & 2) ? PROT_WRITE : 0) | ((pr & 4) ? PROT_EXEC : 0);
    if (!(pr & 2) && mprotect(start, len, prot | PROT_WRITE) != 0) return false;
    *old = __atomic_exchange_n(slot, fn, __ATOMIC_SEQ_CST);
    if (!(pr & 2)) mprotect(start, len, prot);
    return true;
}

} // namespace fmport
