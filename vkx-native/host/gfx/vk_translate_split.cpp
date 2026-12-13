// Split geometry (GFX_SPLIT_GEOMETRY, perf-frametime): a mesh draw whose pipeline has split twins (SplitTwin) is
// recorded as a copy-mesh draw in its place in the render pass, and its mesh program's body runs earlier, as batched
// compute, in a prologue command buffer submitted right before the segment's own (Recording::Segment::pre_cmd).
//
// A stretch starts at its first such draw: the segment is cut there (split_segment ends the render pass and every
// earlier command of the list stays in the previous segment), so the prologue runs after all of it and before the
// render pass resumes. The prologue, recorded when the stretch's render pass ends: a full barrier (all earlier writes,
// the indirect arguments included, visible to compute), indirect_batch_prep (per group of <= 256 draws: the exclusive
// prefix of their GPU-written group counts, the workgroup map, the compacted dispatch, and in split mode each draw's
// first record and the emitted count in its InstanceRecord), phase 1 (one compute dispatch per group), and a compute ->
// mesh barrier. The copy-mesh draws read their records with the original draws' own indirect arguments, in the
// original order, so the render pass's draw order is unchanged.
#include "gfx/vk_translate_internal.h"
#include "gfx/ab_toggle.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <algorithm>
#include <array>
#include <unordered_set>

namespace host::gfx::xlat_detail {

namespace {

// The counters (one root-table chunk, kept for the process): indirect_batch_prep's [0] runs that overflowed their index
// table, [1] the largest total of workgroups a run wanted, [2] runs prepared; phase 1's [4] groups that did not fit
// their stretch's pool, [5] the largest end offset a pool reached (words), [6] words recorded in all.
struct SplitCounters {
    std::atomic<uint32_t> chunk{UINT32_MAX};
    uint64_t gpu = 0;
    volatile uint32_t* cpu = nullptr;
    std::atomic<uint64_t> finishes{0};
    uint32_t last_overflow = 0;
};
SplitCounters g_split_ctr;

// A group's index table (and workgroup map): 64 workgroups a draw, at least 1024, at most 65535 (the map's 16 bits).
// 4 + 8 bytes an entry, so it is generous: a run past it draws its overflow with the program's own body (mode 3).
uint32_t split_index_entries(uint32_t draws) { return std::min(65535u, std::max(1024u, draws * 64u)); }

// A stretch's record pool, in data words, from a decaying high-water mark: phase 1 raises counter [5] to the largest
// end offset any pool reached; every 256 stretches the host reads it, clears it, and sizes pools at 1.5x the larger of
// the last two windows' (at least 4 MiB; GFX_SPLIT_POOL_MB, default 16, before the first window). A window that
// exceeds the current size grows it at once. A group that does not fit draws with its own body in place (exact).
uint32_t split_pool_words() {
    static const uint32_t start = [] {
        const char* e = std::getenv("GFX_SPLIT_POOL_MB");
        const long n = e ? std::strtol(e, nullptr, 10) : 0;
        return uint32_t(n >= 1 && n <= 1024 ? n : 16) << 18; // MiB -> words
    }();
    constexpr uint32_t kFloor = 4u << 18;
    static std::mutex mu;
    static uint32_t cur = 0, prev_window = 0, stretches = 0;
    std::lock_guard<std::mutex> lock(mu);
    if (!cur)
        cur = start;
    if (g_split_ctr.cpu) {
        const uint32_t seen = g_split_ctr.cpu[5];
        const uint64_t grow = (uint64_t(seen) * 3u + 1u) / 2u;
        if (grow > cur)
            cur = uint32_t(std::min<uint64_t>(grow, 1u << 28)); // a window past the size: grow now (1 GiB cap)
        if (++stretches % 256u == 0u) {
            g_split_ctr.cpu[5] = 0; // the next window starts (a racing phase-1 max is at worst lost for one window)
            const uint64_t want = (uint64_t(std::max(seen, prev_window)) * 3u + 1u) / 2u;
            prev_window = seen;
            cur = uint32_t(std::clamp<uint64_t>(want, kFloor, 1u << 28));
        }
    }
    return cur;
}

struct BatchPrepJob {
    uint64_t arg_bds_va;
    uint64_t inst_va;
    uint64_t wg_map_va;
    uint64_t out_ind_va;
    uint64_t res_heap_va;
    uint32_t count;
    uint32_t wave_groups;
    uint32_t max_wg;
    uint32_t compact_mode;
    uint32_t res_heap_bytes;
    uint32_t wave_size;
};
static_assert(sizeof(BatchPrepJob) == 64u);

} // namespace

// Stretches a recording may open (GFX_SPLIT_MAX_STRETCHES, default 6): past it the draws stay whole, so a list whose
// render pass restarts often cannot hold a root-table chunk and a segment per restart.
uint32_t split_max_stretches() {
    static const uint32_t v = [] {
        const char* e = std::getenv("GFX_SPLIT_MAX_STRETCHES");
        const long n = e ? std::strtol(e, nullptr, 10) : 0;
        return n >= 1 && n <= 64 ? uint32_t(n) : 6u;
    }();
    return v;
}
std::atomic<uint64_t> g_split_capped{0};

// ---- Async phase 1 (gate 28) ---------------------------------------------------------------------------------------
namespace {
// GFX_SPLIT_CUT_ONLY=1 (gate 31 diagnostic): phase B makes the same segment cuts (the learned culling cuts and a cut
// at each stretch's first eligible draw) but draws every draw whole: no prologue, phase 1, copy-mesh or records.
bool split_cut_only() { return Translator::split_cut_only_hook(); }
bool split_async_on() {
    static const bool on = [] {
        const char* e = std::getenv("GFX_SPLIT_ASYNC");
        return !(e && e[0] == '0');
    }();
    return on;
}
// Culling dispatches learned from stretches: (pass << 48) ^ program hash of the last dispatch before a recording's first
// stretch. Few (one or two); read on every dispatch of a split run, so a lock-free count guards the scan.
std::mutex g_cull_mu;
uint64_t g_cull_keys[8];
std::atomic<uint32_t> g_cull_n{0};
bool cull_learned(uint64_t key) {
    const uint32_t n = g_cull_n.load(std::memory_order_acquire);
    for (uint32_t i = 0; i < n; ++i)
        if (g_cull_keys[i] == key)
            return true;
    return false;
}
void cull_learn(uint64_t key) {
    if (!key || cull_learned(key))
        return;
    std::lock_guard<std::mutex> lock(g_cull_mu);
    const uint32_t n = g_cull_n.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < n; ++i)
        if (g_cull_keys[i] == key)
            return;
    if (n < 8) {
        g_cull_keys[n] = key;
        g_cull_n.store(n + 1, std::memory_order_release);
        std::fprintf(stderr, "[gfx] split geometry: learned culling dispatch pass %u program %012llx\n",
                     unsigned(key >> 48), static_cast<unsigned long long>(key & 0xffffffffffffull));
    }
}
std::atomic<uint32_t> g_fork_ids{0};
std::atomic<uint64_t> g_async_stretches{0}, g_inline_stretches{0}, g_dirty_stretches{0};
// What first marked an async window dirty (diagnostic): 0 a non-draw command, 1 a graphics root UAV set in the
// recording, 2 a draw whose pipeline's UAV tables are unknown / unbounded / bindless-indexed, 3 one with UAV table
// slots, 4 another dispatch after the cut.
std::atomic<uint64_t> g_dirty_why[5];
// The first marks by culprit (diagnostic): a command's name, or a pipeline's description with the reason.
std::mutex g_culprit_mu;
std::vector<std::pair<std::string, uint64_t>> g_culprits;
void note_culprit(const std::string& what) {
    std::lock_guard<std::mutex> lock(g_culprit_mu);
    for (auto& [k, n] : g_culprits)
        if (k == what) {
            ++n;
            return;
        }
    if (g_culprits.size() < 64)
        g_culprits.push_back({what, 1});
}
std::string top_culprits() {
    std::lock_guard<std::mutex> lock(g_culprit_mu);
    auto v = g_culprits;
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string out;
    for (size_t i = 0; i < v.size() && i < 6; ++i)
        out += "\n[gfx]   async blocker x" + std::to_string(v[i].second) + ": " + v[i].first;
    return out;
}
} // namespace

// ---- Nsight Perf per-dispatch ranges (gate 37 research) ----------------------------------------------------------------
namespace {
bool nvp_pass_wanted(uint32_t pass) {
    static const std::vector<uint32_t> passes = [] {
        std::vector<uint32_t> v;
        if (const char* e = std::getenv("GFX_NVPERF_DISPATCH_PASSES"))
            for (const char* q = e; *q;) {
                char* end = nullptr;
                const long n = std::strtol(q, &end, 10);
                if (end == q)
                    break;
                v.push_back(uint32_t(n));
                q = *end ? end + 1 : end;
            }
        return v;
    }();
    return std::find(passes.begin(), passes.end(), pass) != passes.end();
}
} // namespace

void Translator::nvp_dispatch_begin() {} // gate 38: ranges wrap the Vulkan dispatch itself (record_cmd)
void Translator::nvp_dispatch_end() {}

bool Translator::nvp_range_begin() {
    if (!ctx_.nvperf().ranges() || !rec_ || !st_.pso || !nvp_pass_wanted(cur_pass_id_))
        return false;
    const uint64_t prog = pipeline_program_hash(st_.pso) & 0xffffffffffffull;
    // what the bound pipeline is: vkx's own bookkeeping (i), the game's program (d), or a variant of it (v: compute
    // instancing's batched pipeline, a specialised one)
    char kind = 'v';
    const char* what = nullptr;
    if (nvp_bound_ == ctx_.indirect_batch_prep_pipeline()) {
        kind = 'i';
        what = "batch_prep";
    } else if (nvp_bound_ == ctx_.indirect_args_prep_pipeline()) {
        kind = 'i';
        what = "args_prep";
    } else if (nvp_bound_ == pipeline_compute_info(st_.pso).pipeline) {
        kind = 'd';
    }
    const uint64_t key = (uint64_t(cur_pass_id_) << 48) ^ (uint64_t(uint8_t(kind)) << 40) ^
                         (what ? uint64_t(what[0]) * 0x9e3779b97f4a7c15ull : prog);
    static std::mutex mu;
    static uint64_t at_frame = ~uint64_t(0);
    static std::unordered_map<uint64_t, uint32_t> count;
    uint32_t n;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (rec_->closed_frame != at_frame) {
            count.clear();
            at_frame = rec_->closed_frame;
        }
        n = count[key]++;
    }
    char name[56];
    if (what)
        std::snprintf(name, sizeof name, "i%u.%s.%u", unsigned(cur_pass_id_), what, n);
    else
        std::snprintf(name, sizeof name, "%c%u.%012llx.%u", kind, unsigned(cur_pass_id_),
                      static_cast<unsigned long long>(prog), n);
    ctx_.nvperf().push_range(cmd_, name);
    return true;
}

void Translator::nvp_range_end() { ctx_.nvperf().pop_range(cmd_); }

// ---- Zero-cut split (gate 32) ---------------------------------------------------------------------------------------

namespace {
// Store-free programs (GFX_SPLIT_STOREFREE=<file of hex hashes>: translated graphics programs, and their pack
// versions, with no OpStore to memory, OpImageWrite or memory atomic; bench/g32/storefree.txt from the census).
const std::unordered_set<uint64_t>& storefree_set() {
    static const std::unordered_set<uint64_t> s = [] {
        std::unordered_set<uint64_t> out;
        if (const char* path = std::getenv("GFX_SPLIT_STOREFREE"))
            if (FILE* f = std::fopen(path, "r")) {
                char line[64];
                while (std::fgets(line, sizeof line, f))
                    if (std::strlen(line) >= 16)
                        out.insert(std::strtoull(std::string(line, 16).c_str(), nullptr, 16));
                std::fclose(f);
            }
        std::fprintf(stderr, "[gfx] split geometry: %zu store-free programs\n", out.size());
        return out;
    }();
    return s;
}
// Programs with no buffer stores and no atomics, image writes allowed (GFX_SPLIT_NOBUFWRITE=<file>): a draw of these
// cannot write what a phase 1 that reads no image reads.
const std::unordered_set<uint64_t>& nobufwrite_set() {
    static const std::unordered_set<uint64_t> s = [] {
        std::unordered_set<uint64_t> out;
        if (const char* path = std::getenv("GFX_SPLIT_NOBUFWRITE"))
            if (FILE* f = std::fopen(path, "r")) {
                char line[64];
                while (std::fgets(line, sizeof line, f))
                    if (std::strlen(line) >= 16)
                        out.insert(std::strtoull(std::string(line, 16).c_str(), nullptr, 16));
                std::fclose(f);
            }
        std::fprintf(stderr, "[gfx] split geometry: %zu programs without buffer writes\n", out.size());
        return out;
    }();
    return s;
}
// Twins seen in split-eligible draws (pre-recorded slots go to these).
std::mutex g_twin_mu;
std::vector<const SplitTwin*> g_twins;
// one twin per phase-1 layout (p1_key): twins with equal phase-1 translations share its slots and pipeline
std::unordered_map<uint64_t, uint32_t> g_layout_peak; // draws one prologue gave a layout, at most (slot sizing)
void note_twin(const SplitTwin* t) {
    std::lock_guard<std::mutex> lock(g_twin_mu);
    for (const SplitTwin* x : g_twins)
        if (x->p1_key == t->p1_key)
            return;
    if (g_twins.size() < 16)
        g_twins.push_back(t);
}
// Positions: the dispatch-history signature (zc_sig_) right after the last dispatch before a stretch whose draws had no
// prologue; a prologue is pre-recorded after a dispatch whose signature is one of them (so only in the recording, and
// at the place, that had split draws there).
// Positions are per command list (the signature is seeded with the list's recorder) and the game cycles through many
// lists, so the table is a set of up to 8192 (gate 37: a 64-entry list filled and starved the other lists).
std::mutex g_pos_mu;
std::unordered_set<uint64_t> g_pos;
bool pos_armed(uint64_t p) {
    std::lock_guard<std::mutex> lock(g_pos_mu);
    return g_pos.count(p) != 0;
}
void pos_learn(uint64_t p, uint32_t pass) {
    std::lock_guard<std::mutex> lock(g_pos_mu);
    if (!g_pos.count(p) && g_pos.size() < 8192) {
        g_pos.insert(p);
        if (g_pos.size() <= 64u || g_pos.size() % 256u == 0u)
            std::fprintf(stderr, "[gfx] split geometry (zero-cut): learned prologue position %016llx (pass %u, %zu known)\n",
                         static_cast<unsigned long long>(p), pass, g_pos.size());
    }
}
// Accounting (64-bit, sampled from the 32-bit GPU counters often enough that a delta never wraps).
std::mutex g_acc_mu;
uint64_t g_acc_nv = 0, g_acc_np = 0, g_acc_pool_refused = 0;
uint32_t g_acc_last_nv = 0, g_acc_last_np = 0;
uint64_t g_acc_words = 0, g_acc_groups = 0, g_acc_pool_bytes = 0, g_acc_draws = 0, g_acc_prologues = 0,
         g_acc_used_prologues = 0, g_acc_whole = 0;
uint32_t g_acc_last_w = 0, g_acc_last_g = 0, g_acc_first_frame = 0, g_acc_frame = 0;
void acc_sample(uint32_t frame) {
    if (!g_split_ctr.cpu)
        return;
    std::lock_guard<std::mutex> lock(g_acc_mu);
    const uint32_t w = g_split_ctr.cpu[6], g = g_split_ctr.cpu[3];
    g_acc_words += uint32_t(w - g_acc_last_w);
    g_acc_groups += uint32_t(g - g_acc_last_g);
    g_acc_last_w = w;
    g_acc_last_g = g;
    const uint32_t nv = g_split_ctr.cpu[7], np = g_split_ctr.cpu[8];
    g_acc_nv += uint32_t(nv - g_acc_last_nv);
    g_acc_np += uint32_t(np - g_acc_last_np);
    g_acc_last_nv = nv;
    g_acc_last_np = np;
    if (!g_acc_first_frame)
        g_acc_first_frame = frame;
    g_acc_frame = frame;
}
constexpr uint32_t kZcMaxSlots = 24;
// Per position: prologues that took draws / took none; a position whose prologues never take a draw is retired.
std::unordered_map<uint64_t, std::pair<uint32_t, uint32_t>> g_pos_use;
// First-draw positions (gate 42): keyed by the list's first draw's pipeline and pass, so a list the game does not reuse
// still finds its position next frame. Held to a stricter use rate; a retired one is never learned again.
std::unordered_set<uint64_t> g_fd_pos, g_fd_banned;
uint64_t g_fd_prologues = 0, g_fd_used = 0;
// Per split mesh program: draws split / left whole (coverage).
std::mutex g_cov_mu;
std::unordered_map<uint64_t, std::pair<uint64_t, uint64_t>> g_cov, g_cov_ph[2]; // [phase]: gate 47, per A/B phase
// Per split mesh program, why a draw stayed whole: [0] no prologue in the list, [1] the window was dirty, [2] the draw's
// graphics block differs from the prologue's, [3] no slot of its phase-1 layout, [4] its layout's slots were full.
std::unordered_map<uint64_t, std::array<uint64_t, 5>> g_whole_why;
void cov_note(uint64_t ms, bool split, bool phase_b) {
    std::lock_guard<std::mutex> lock(g_cov_mu);
    auto& c = g_cov[ms];
    (split ? c.first : c.second)++;
    auto& p = g_cov_ph[phase_b ? 1 : 0][ms];
    (split ? p.first : p.second)++;
}
std::string cov_phase_text(int ph) {
    std::lock_guard<std::mutex> lock(g_cov_mu);
    std::string out;
    char b[96];
    for (const auto& [ms, c] : g_cov_ph[ph]) {
        std::snprintf(b, sizeof b, " %08llx %.1f%% (%llu/%llu)", static_cast<unsigned long long>(ms >> 32),
                      100.0 * c.first / std::max<uint64_t>(1, c.first + c.second), static_cast<unsigned long long>(c.first),
                      static_cast<unsigned long long>(c.first + c.second));
        out += b;
    }
    return out;
}
// Gate 47: per-position pool size classes. Each prologue's phase 1 counts into its own 64-byte block at the end of its
// jobs chunk (kZcCtrOff; batch prep's words 0-3, phase 1's 4-8); when the recording resets (GPU done) the block is
// folded into the global counters and the position's class set from the exact end its prologues reached (+1/16), as
// the larger of its last two windows of 32 prologues (a single larger one raises it at once). An overflow (its end is
// truncated, so not measured) raises the class one step and makes that class the position's floor, so each boundary
// overflows at most once. A position not measured yet: 16 MiB (gate 47b).
constexpr size_t kZcCtrOff = RootTableArena::kChunkBytes - 64u, kZcMetaOff = RootTableArena::kChunkBytes - 128u;
struct ZcMeta {
    uint64_t pos;
    uint32_t cls, phase_b;
    uint32_t frame; // gate 47c (passive): the recording frame it was lent in
};
// Gate 47c passive histogram (no behavior change). Steady state = recorded at least kZcSteadyAfter frames after the first
// prologue. Bytes written per used prologue (non-overflowing; bins <4, 4-8, 8-16, 16-24, 24-32, 32-40, 40-48, 48-64
// MiB) warm-up / steady; prologues that overflowed; frames a used prologue's slab is held (recording frame at reset less
// the frame it was lent: 0..5+); per position its steady-state peak.
constexpr uint32_t kZcSteadyAfter = 1500;
std::atomic<uint64_t> g_hb[2][8], g_hb_ovf[2], g_hold[6];
std::atomic<uint32_t> g_zc_first_frame{0};
std::unordered_map<uint64_t, uint32_t> g_pos_steady_peak; // under g_size_mu
std::atomic<uint32_t> g_steady_max_words{0}; // the largest steady-state end (words) any used prologue reached
int zc_mib_bin(uint64_t bytes) {
    const uint64_t m = bytes >> 20;
    return m < 4 ? 0 : m < 8 ? 1 : m < 16 ? 2 : m < 24 ? 3 : m < 32 ? 4 : m < 40 ? 5 : m < 48 ? 6 : 7;
}
std::mutex g_size_mu;
struct ZcPosSize {
    uint8_t cls = 2, floor = 0;
    uint16_t n = 0;
    uint32_t win_peak = 0, prev_peak = 0;
};
std::unordered_map<uint64_t, ZcPosSize> g_pos_class;
uint64_t g_size_promotions = 0, g_size_demotions = 0, g_size_overflow_steps = 0;
constexpr uint32_t kZcDefaultClass = 2;
// per phase: [0] prologues recorded, [1] used, [2] refused (cap), [3] overflow index runs, [4] overflow pool groups,
// [5] pool bytes lent, [6] prologues folded
std::atomic<uint64_t> g_ph[2][7];
uint32_t zc_class_of(uint64_t bytes) {
    uint32_t c = 0;
    while (c + 1u < VkDeviceContext::kPersistentClasses && VkDeviceContext::persistent_class_bytes(c) < bytes)
        ++c;
    return c;
}
void zc_fold(const uint8_t* chunk) {
    uint32_t w[16];
    for (int i = 0; i < 16; ++i)
        w[i] = reinterpret_cast<const volatile uint32_t*>(chunk + kZcCtrOff)[i];
    ZcMeta m;
    std::memcpy(&m, chunk + kZcMetaOff, sizeof m);
    if (g_split_ctr.cpu) {
        auto* g = const_cast<uint32_t*>(reinterpret_cast<const volatile uint32_t*>(g_split_ctr.cpu));
        for (int i : {0, 2, 3, 4, 6, 7, 8})
            if (w[i])
                __atomic_fetch_add(&g[i], w[i], __ATOMIC_RELAXED);
        for (int i : {1, 5}) {
            uint32_t cur = __atomic_load_n(&g[i], __ATOMIC_RELAXED);
            while (w[i] > cur && !__atomic_compare_exchange_n(&g[i], &cur, w[i], true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
            }
        }
    }
    const int ph = m.phase_b ? 1 : 0;
    {   // gate 47c passive histogram
        const uint32_t first = g_zc_first_frame.load(std::memory_order_relaxed);
        const int st = (first && m.frame >= first + kZcSteadyAfter) ? 1 : 0;
        if (w[3]) { // a used prologue (groups emitted)
            if (w[4])
                g_hb_ovf[st].fetch_add(1, std::memory_order_relaxed);
            else
                g_hb[st][zc_mib_bin(uint64_t(w[5]) * 4u)].fetch_add(1, std::memory_order_relaxed);
            const uint32_t now = g_acc_frame;
            g_hold[std::min<uint32_t>(now > m.frame ? now - m.frame : 0u, 5u)].fetch_add(1, std::memory_order_relaxed);
            if (st && !w[4] && m.pos) {
                std::lock_guard<std::mutex> lock(g_size_mu);
                uint32_t& pk = g_pos_steady_peak[m.pos];
                pk = std::max(pk, w[5]);
                if (w[5] > g_steady_max_words.load(std::memory_order_relaxed))
                    g_steady_max_words.store(w[5], std::memory_order_relaxed);
            }
        }
    }
    g_ph[ph][3].fetch_add(w[0], std::memory_order_relaxed);
    g_ph[ph][4].fetch_add(w[4], std::memory_order_relaxed);
    g_ph[ph][6].fetch_add(1, std::memory_order_relaxed);
    if (!m.pos || m.cls >= VkDeviceContext::kPersistentClasses)
        return;
    auto class_for = [](uint32_t words) {
        return zc_class_of(std::min<uint64_t>(64u + uint64_t(words) * 4u + uint64_t(words) / 4u, // +1/16
                                              VkDeviceContext::kPersistentSlabBytes));
    };
    std::lock_guard<std::mutex> lock(g_size_mu);
    ZcPosSize& p = g_pos_class[m.pos];
    if (w[4]) { // overflowed at class m.cls: one step up, and never below that again
        const uint8_t up = uint8_t(std::min(VkDeviceContext::kPersistentClasses - 1u, m.cls + 1u));
        p.floor = std::max(p.floor, up);
        if (up > p.cls) {
            p.cls = up;
            ++g_size_overflow_steps;
        }
        return;
    }
    p.win_peak = std::max(p.win_peak, w[5]);
    uint8_t c;
    if (++p.n >= 32u) {
        const uint32_t pk = std::max(p.win_peak, p.prev_peak);
        p.prev_peak = p.win_peak;
        p.win_peak = 0;
        p.n = 0;
        c = uint8_t(std::max<uint32_t>(class_for(pk), p.floor));
    } else
        c = uint8_t(std::max<uint32_t>(std::max<uint32_t>(class_for(w[5]), p.cls), p.floor)); // within a window: only up
    if (c > p.cls)
        ++g_size_promotions;
    else if (c < p.cls)
        ++g_size_demotions;
    p.cls = c;
}
std::string cov_text() {
    std::lock_guard<std::mutex> lock(g_cov_mu);
    std::string out;
    char b[96];
    for (const auto& [ms, c] : g_cov) {
        std::snprintf(b, sizeof b, " %08llx %.1f%% (%llu/%llu)", static_cast<unsigned long long>(ms >> 32),
                      100.0 * c.first / std::max<uint64_t>(1, c.first + c.second), static_cast<unsigned long long>(c.first),
                      static_cast<unsigned long long>(c.first + c.second));
        out += b;
        const auto w = g_whole_why[ms];
        std::snprintf(b, sizeof b, " [whole: none %llu dirty %llu block %llu layout %llu full %llu]",
                      static_cast<unsigned long long>(w[0]), static_cast<unsigned long long>(w[1]),
                      static_cast<unsigned long long>(w[2]), static_cast<unsigned long long>(w[3]),
                      static_cast<unsigned long long>(w[4]));
        out += b;
    }
    return out;
}
} // namespace

void Translator::zc_retire() {
    if (!zc_.active)
        return;
    if (!zc_.used_draws && zc_.pool_buf) // no draw: the prologue never writes its pool, the slab can go back now
        ctx_.persistent_scratch_return_early(zc_.pool_buf);
    {
        std::unordered_map<uint64_t, uint32_t> n;
        for (const ZcSlot& s : zc_.slots)
            n[s.twin->p1_key] += s.n;
        std::lock_guard<std::mutex> lock(g_twin_mu);
        for (const auto& [k, v] : n)
            g_layout_peak[k] = std::max(g_layout_peak[k], v);
    }
    if (zc_.used_draws)
        g_ph[zc_.phase_b ? 1 : 0][1].fetch_add(1, std::memory_order_relaxed);
    if (!zc_.pos)
        return;
    std::lock_guard<std::mutex> lock(g_pos_mu);
    auto& u = g_pos_use[zc_.pos];
    (zc_.used_draws ? u.first : u.second)++;
    const bool fd = g_fd_pos.count(zc_.pos) != 0;
    if (fd) {
        ++g_fd_prologues;
        g_fd_used += zc_.used_draws ? 1u : 0u;
    }
    if (fd && u.first + u.second >= 16 && u.first * 2 < u.second) { // a first-draw position used under half the time
        g_pos.erase(zc_.pos);
        g_fd_pos.erase(zc_.pos);
        g_fd_banned.insert(zc_.pos);
        g_pos_use.erase(zc_.pos);
        return;
    }
    if (u.first == 0 && u.second >= 16) { // never used: stop recording prologues there
        g_pos.erase(zc_.pos);
        std::fprintf(stderr, "[gfx] split geometry (zero-cut): retired prologue position %016llx (16 prologues, no draw)\n",
                     static_cast<unsigned long long>(zc_.pos));
        g_pos_use.erase(zc_.pos);
    }
}

void Translator::split_note_barrier() {
    if (zc_.active && !split_cull_dirty_ && zc_img_written_) { // an image-writing draw, then a barrier: ordered now
        split_cull_dirty_ = true;
        g_dirty_why[0].fetch_add(1, std::memory_order_relaxed);
        note_culprit("barrier after an image-writing draw (phase 1 reads images)");
    }
}

int Translator::zc_store_free(const void* pso) {
    if (pso == zc_sf_pso_)
        return zc_sf_level_;
    zc_sf_pso_ = pso;
    const std::string d = describe_pipeline(pso); // "PS 0x... (n bytes), MS 0x... (n bytes) root key ..."
    const auto& sf = storefree_set();
    const auto& nb = nobufwrite_set();
    bool any = false, all_sf = true, all_nb = true;
    for (size_t i = 0; (i = d.find(" 0x", i)) != std::string::npos; i += 3) {
        if (i < 2 || d[i - 1] != 'S' || std::string_view("VPMGHDA").find(d[i - 2]) == std::string_view::npos)
            continue; // only a stage's program ("VS 0x", "PS 0x", ...), not the pipeline's own hash or root key
        any = true;
        const uint64_t h = std::strtoull(d.c_str() + i + 3, nullptr, 16);
        if (!sf.count(h))
            all_sf = false;
        if (!sf.count(h) && !nb.count(h))
            all_nb = false;
    }
    zc_sf_level_ = !any ? 0 : all_sf ? 2 : all_nb ? 1 : 0;
    return zc_sf_level_;
}

// Right after a dispatch, at a position that preceded a stretch: phase 1 for the stretch to come,
// pre-recorded in line (no new segment) with its jobs filled as the stretch's draws are recorded.
void Translator::zc_record_prologue(uint64_t pos) {
    if (!binder_ || !rec_) // gate 39: a list-start prologue before the list bound any root state
        return;
    flush_cs_run_if_active(); // the writer dispatch itself in the buffer first (a held / batched dispatch)
    if (rendering_ || compute_family_)
        return;
    std::vector<const SplitTwin*> twins;
    {
        std::lock_guard<std::mutex> lock(g_twin_mu);
        twins = g_twins;
    }
    if (twins.empty())
        return;
    if (g_split_ctr.chunk.load(std::memory_order_acquire) == UINT32_MAX) {
        static std::mutex mu;
        std::lock_guard<std::mutex> lock(mu);
        if (g_split_ctr.chunk.load(std::memory_order_relaxed) == UINT32_MAX) {
            RootTableArena& arena = ctx_.root_tables();
            const uint32_t ch = arena.take();
            std::memset(arena.cpu(ch), 0, 64);
            g_split_ctr.gpu = arena.gpu(ch);
            g_split_ctr.cpu = reinterpret_cast<volatile uint32_t*>(arena.cpu(ch));
            g_split_ctr.chunk.store(ch, std::memory_order_release);
        }
    }
    {   // gate 45: phase 1 dereferences the block's global words (range word at 120, zero span at 128); a graphics block
        // not yet prepared in this recording has them zero (the first-draw fault, Xid 31 reading 0x0): no prologue
        alignas(8) uint8_t ref[kPushDataBytes];
        std::memcpy(ref, binder_->push_block_data(false), sizeof ref);
        uint64_t bases[2];
        std::memcpy(bases, ref, 16);
        if (!bases[0] && !bases[1])
            std::memcpy(ref + 120, static_cast<const uint8_t*>(binder_->push_block_data(true)) + 120, kPushDataBytes - 120);
        uint64_t words[2];
        std::memcpy(words, ref + 120, 16);
        if (!words[0] || !words[1]) {
            static std::atomic<uint64_t> refused{0};
            const uint64_t n = refused.fetch_add(1, std::memory_order_relaxed);
            if (n < 4 || (n & (n - 1)) == 0)
                std::fprintf(stderr, "[gfx] split geometry (zero-cut): no prologue, the push block's global words are not "
                                     "set yet (%llu so far)\n", static_cast<unsigned long long>(n + 1));
            return;
        }
    }
    acc_sample(rec_->closed_frame);
    ensure_cb_open();
    RootTableArena& arena = ctx_.root_tables();
    zc_retire();
    zc_ = {};
    zc_img_written_ = false;
    zc_.pos = pos;
    zc_.phase_b = ab_phase_b(rec_->closed_frame);
    const int ph = zc_.phase_b ? 1 : 0;
    // the pool: one persistent slab of the position's size class (gate 47; a position not yet measured: the class of the
    // global high-water mark); no slab under the cap: no prologue, the draws stay whole
    (void)split_pool_words(); // the global high-water mark (log, the cut path)
    uint32_t cls = kZcDefaultClass;
    if (pos) {
        std::lock_guard<std::mutex> lock(g_size_mu);
        const auto it = g_pos_class.find(pos);
        if (it != g_pos_class.end())
            cls = it->second.cls;
    }
    uint64_t pool_off = 0, pool_cap = 0;
    const VkBuffer pool_buf = ctx_.recording_persistent_scratch(*rec_, VkDeviceContext::persistent_class_bytes(cls),
                                                                pool_off, zc_.pool_bda, &pool_cap);
    if (!pool_buf) {
        zc_ = {};
        g_ph[ph][2].fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(g_acc_mu);
        ++g_acc_pool_refused;
        return;
    }
    const uint32_t pool_words = uint32_t((pool_cap - 64u) / 4u);
    g_ph[ph][0].fetch_add(1, std::memory_order_relaxed);
    g_ph[ph][5].fetch_add(pool_cap, std::memory_order_relaxed);
    const uint32_t jobs_chunk = arena.take();
    zc_.jobs_cpu = arena.cpu(jobs_chunk);
    {   // gate 47: the prologue's own counter block and its position (folded when the recording resets)
        std::memset(zc_.jobs_cpu + kZcMetaOff, 0, 128);
        const uint32_t fr = rec_->closed_frame;
        uint32_t expect = 0;
        g_zc_first_frame.compare_exchange_strong(expect, fr ? fr : 1u, std::memory_order_relaxed);
        const ZcMeta m{pos, zc_class_of(pool_cap), zc_.phase_b ? 1u : 0u, fr};
        std::memcpy(zc_.jobs_cpu + kZcMetaOff, &m, sizeof m);
    }
    rec_->on_reset.push_back([&arena, jobs_chunk] {
        zc_fold(arena.cpu(jobs_chunk));
        arena.give_back(jobs_chunk);
    });
    const uint64_t jobs_bda = arena.gpu(jobs_chunk);
    const uint32_t max_wg = split_index_entries(256);
    struct SlotCmd {
        VkBuffer map_buf;
        uint64_t map_off;
    };
    std::vector<SlotCmd> cmds;
    uint32_t pair_chunk = 0;
    std::vector<uint32_t> per(twins.size(), 1u);
    {
        std::lock_guard<std::mutex> lock(g_twin_mu);
        for (size_t t = 0; t < twins.size(); ++t) // room for 1.25x the most draws a prologue gave this layout
            per[t] = std::clamp<uint32_t>((g_layout_peak[twins[t]->p1_key] * 5u / 4u + 255u) / 256u, 1u, 6u);
    }
    for (size_t ti = 0; ti < twins.size(); ++ti)
        for (uint32_t k = 0; k < per[ti] && zc_.slots.size() < kZcMaxSlots; ++k) {
            const SplitTwin* t = twins[ti];
            ZcSlot s{};
            s.twin = t;
            const uint32_t i = uint32_t(zc_.slots.size());
            if (i % 2u == 0u) { // two slots a chunk: 256 InstanceRecords (32 KiB) each
                pair_chunk = arena.take();
                rec_->on_reset.push_back([&arena, ch = pair_chunk] { arena.give_back(ch); });
            }
            s.inst_cpu = arena.cpu(pair_chunk) + size_t(i % 2u) * 32768u;
            s.inst_bda = arena.gpu(pair_chunk) + uint64_t(i % 2u) * 32768u;
            s.args_cpu = reinterpret_cast<uint64_t*>(zc_.jobs_cpu + 4096 + size_t(i) * 2048);
            s.args_bda = jobs_bda + 4096 + uint64_t(i) * 2048;
            uint64_t idx_off = 0, map_off = 0;
            ctx_.recording_indirect_scratch(*rec_, uint64_t(max_wg) * 4u, idx_off, s.idx_bda);
            const VkBuffer map_buf = ctx_.recording_indirect_scratch(*rec_, 256u + uint64_t(max_wg) * 8u, map_off, s.map_bda);
            if (!map_buf || !s.idx_bda || !pool_buf)
                stop_close("split geometry (zero-cut): no scratch for a slot");
            const BatchPrepJob job{s.args_bda, s.inst_bda, s.map_bda + 256u, s.map_bda, jobs_bda + kZcCtrOff, 0u, 1u,
                                   max_wg, 2u, pool_words, 0u};
            std::memcpy(zc_.jobs_cpu + size_t(i) * sizeof(BatchPrepJob), &job, sizeof job);
            cmds.push_back({map_buf, map_off});
            zc_.slots.push_back(s);
        }
    std::memcpy(zc_.push_ref, binder_->push_block_data(false), sizeof zc_.push_ref);
    {   // no graphics block yet in this recording: the heap bases and global words of the writer dispatch's block
        uint64_t bases[2];
        std::memcpy(bases, zc_.push_ref, 16);
        if (!bases[0] && !bases[1]) {
            const uint8_t* cb = static_cast<const uint8_t*>(binder_->push_block_data(true));
            std::memcpy(zc_.push_ref, cb, 16);
            std::memcpy(zc_.push_ref + 120, cb + 120, kPushDataBytes - 120);
        }
    }
    auto barrier = [&](VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = ss;
        mb.srcAccessMask = sa;
        mb.dstStageMask = ds;
        mb.dstAccessMask = da;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &mb;
        record_cmd(vkCmdPipelineBarrier2, &dep);
    };
    uint32_t prof_q = UINT32_MAX;
    if (__builtin_expect(profile_lists_, 0)) {
        prof_q = profile_alloc_pair().second;
        vkCmdWriteTimestamp2(cmd_, kProfileStamp, rec_->profile_ts_pools[prof_q / Recording::kProfileTsPerPool],
                             prof_q % Recording::kProfileTsPerPool);
    }
    // the writer's results and every earlier write (phase 1 reads earlier than the original mesh program would)
    // visible to compute; the pool header written
    // (every earlier command on this queue, in earlier lists too, before phase 1 reads its inputs; the pool header is
    // reset by the bookkeeping job the host flags at the first draw, so a prologue without draws never writes the pool)
    barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    ctx_.descriptor_heaps().bind(cmd_);
    struct {
        uint64_t jobs_va;
        uint32_t num_jobs, pad;
    } prep_push{jobs_bda, uint32_t(zc_.slots.size()), 0u};
    record_cmd(vkCmdBindPipeline, VK_PIPELINE_BIND_POINT_COMPUTE, ctx_.indirect_batch_prep_pipeline());
    VkPushDataInfoEXT pd{VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT};
    pd.offset = 0;
    pd.data = {&prep_push, sizeof prep_push};
    record_cmd(ctx_.cmd_push_data(), &pd);
    record_cmd(vkCmdDispatch, uint32_t(zc_.slots.size()), 1u, 1u);
    barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
    uint32_t prof_mid = UINT32_MAX; // sub-spans: 0x5918 header + prep + barriers, 0x5919 phase 1 + its barrier
    if (prof_q != UINT32_MAX) {
        prof_mid = profile_alloc_pair().second;
        vkCmdWriteTimestamp2(cmd_, kProfileStamp, rec_->profile_ts_pools[prof_mid / Recording::kProfileTsPerPool],
                             prof_mid % Recording::kProfileTsPerPool);
    }
    VkPipeline bound = VK_NULL_HANDLE;
    alignas(8) uint8_t push[kPushDataBytes];
    for (size_t i = 0; i < zc_.slots.size(); ++i) {
        const ZcSlot& s = zc_.slots[i];
        if (s.twin->phase1 != bound) {
            record_cmd(vkCmdBindPipeline, VK_PIPELINE_BIND_POINT_COMPUTE, s.twin->phase1);
            bound = s.twin->phase1;
        }
        std::memcpy(push, zc_.push_ref, sizeof push);
        const uint64_t words[3] = {s.inst_bda, s.map_bda + 256u, s.idx_bda};
        std::memcpy(push + 16, words, sizeof words);
        pd.data = {push, sizeof push};
        record_cmd(ctx_.cmd_push_data(), &pd);
        record_cmd(vkCmdDispatchIndirect, cmds[i].map_buf, VkDeviceSize(cmds[i].map_off));
    }
    barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
            VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    if (prof_q != UINT32_MAX) {
        const uint32_t q1 = prof_q + 1;
        vkCmdWriteTimestamp2(cmd_, kProfileStamp, rec_->profile_ts_pools[q1 / Recording::kProfileTsPerPool],
                             q1 % Recording::kProfileTsPerPool);
        Recording::ProfileOp op{};
        op.kind = Recording::kProfileList;
        op.dim0 = seg_idx_;
        op.dim1 = (wait_ab() && !ab_phase_b(rec_->closed_frame)) ? 0x5916 : 0x5917; // the split prologue (GFX_WAIT_AB: A tagged apart)
        op.ts_begin = prof_q;
        op.ts_end = q1;
        op.pass_id = cur_pass_id_;
        rec_->profile_ops.push_back(op);
        if (prof_mid != UINT32_MAX) { // the two parts (0x5918: header, prep, barriers; 0x5919: phase 1, last barrier)
            op.dim1 = 0x5918;
            op.ts_begin = prof_q;
            op.ts_end = prof_mid;
            rec_->profile_ops.push_back(op);
            op.dim1 = 0x5919;
            op.ts_begin = prof_mid;
            op.ts_end = q1;
            rec_->profile_ops.push_back(op);
        }
    }
    // the prologue's binds and pushes replaced vkx's: rebind and re-push next time
    bound_compute_ = VK_NULL_HANDLE;
    std::memset(dispatch_block_, 0, sizeof(dispatch_block_));
    known_push_bytes_ = 0;
    binder_->invalidate_pushed();
    zc_.pool_buf = pool_buf;
    (void)pool_off;
    zc_.active = true;
    split_cull_dirty_ = false;
    split_cull_seg_ = 0; // a window is open (the hazard tracking's "since the cut")
    uint64_t p_allocs = 0, p_bytes = 0, p_refusals = 0, p_early = 0;
    uint32_t p_in_use = 0;
    ctx_.persistent_scratch_stats(p_allocs, p_bytes, p_in_use, p_refusals, p_early);
    std::lock_guard<std::mutex> lock(g_acc_mu);
    g_acc_pool_bytes += 64u + uint64_t(pool_words) * 4u;
    if (++g_acc_prologues % 300u == 0u || g_acc_prologues == 1u) {
        const double frames = std::max(1u, g_acc_frame - g_acc_first_frame) / 2.0; // phase B frames (half)
        std::fprintf(stderr, "[gfx] split geometry (zero-cut): frame %u prologues %llu (used %llu), split draws %llu, "
                             "whole (no slot / hazard) %llu; per phase-B frame: records %.2f MiB, groups %.0f (index "
                             "%.3f MiB, map %.3f MiB), InstanceRecord updates %.3f MiB, pool space allocated %.1f MiB; "
                             "overflow: index runs %u, pool groups %u; pool %.1f MiB; coverage %.1f%%, mean vertices "
                             "%.1f primitives %.1f a meshlet (%.2f KiB a record); persistent slabs %llu (%.0f MiB), in "
                             "use %u, refused (cap) %llu, returned early %llu; prologues per phase-B frame %.2f\n",
                     g_acc_frame, static_cast<unsigned long long>(g_acc_prologues),
                     static_cast<unsigned long long>(g_acc_used_prologues), static_cast<unsigned long long>(g_acc_draws),
                     static_cast<unsigned long long>(g_acc_whole), g_acc_words * 4.0 / 1048576.0 / frames,
                     g_acc_groups / frames, g_acc_groups * 4.0 / 1048576.0 / frames, g_acc_groups * 8.0 / 1048576.0 / frames,
                     g_acc_draws * 8.0 / 1048576.0 / frames, g_acc_pool_bytes / 1048576.0 / frames,
                     g_split_ctr.cpu ? g_split_ctr.cpu[0] : 0u, g_split_ctr.cpu ? g_split_ctr.cpu[4] : 0u,
                     pool_words / 262144.0, 100.0 * g_acc_draws / std::max<uint64_t>(1, g_acc_draws + g_acc_whole),
                     double(g_acc_nv) / std::max<uint64_t>(1, g_acc_groups), double(g_acc_np) / std::max<uint64_t>(1, g_acc_groups),
                     g_acc_words * 4.0 / 1024.0 / std::max<uint64_t>(1, g_acc_groups), static_cast<unsigned long long>(p_allocs),
                     p_bytes / 1048576.0, p_in_use, static_cast<unsigned long long>(p_refusals),
                     static_cast<unsigned long long>(p_early), g_acc_prologues / frames);
        std::fprintf(stderr, "[gfx] split geometry: async blockers by first mark:%s\n", top_culprits().c_str());
        std::lock_guard<std::mutex> l(g_pos_mu);
        std::fprintf(stderr, "[gfx] split geometry (zero-cut): coverage by mesh program:%s; positions known %zu "
                     "(first-draw %zu, retired %zu; first-draw prologues %llu, used %llu)\n",
                     cov_text().c_str(), g_pos.size(), g_fd_pos.size(), g_fd_banned.size(),
                     static_cast<unsigned long long>(g_fd_prologues), static_cast<unsigned long long>(g_fd_used));
        if (g_acc_prologues % 3000u != 0u) // the per-phase, slab and histogram lines (cumulative): every 3000 prologues
            return;
        uint32_t cc[6], cu[6];
        uint64_t trims = 0;
        ctx_.persistent_scratch_classes(cc, cu, &trims);
        size_t sized;
        uint64_t promos, demos, ovsteps;
        uint32_t pc[6] = {};
        {
            std::lock_guard<std::mutex> l2(g_size_mu);
            sized = g_pos_class.size();
            promos = g_size_promotions;
            demos = g_size_demotions;
            ovsteps = g_size_overflow_steps;
            for (const auto& [k, v] : g_pos_class)
                ++pc[std::min<uint32_t>(v.cls, 5u)];
        }
        auto L = [](int p, int i) { return static_cast<unsigned long long>(g_ph[p][i].load(std::memory_order_relaxed)); };
        std::fprintf(stderr, "[gfx] split geometry (zero-cut) by phase: frame %u; A: prologues %llu used %llu refused (cap) "
                             "%llu folded %llu overflow index %llu groups %llu lent %.0f MiB; B: prologues %llu used %llu "
                             "refused (cap) %llu folded %llu overflow index %llu groups %llu lent %.0f MiB; slabs by class "
                             "4/8/16/32/44/64 MiB: %u(%u) %u(%u) %u(%u) %u(%u) %u(%u) %u(%u); positions sized %zu (by class %u "
                             "%u %u %u %u %u), promotions %llu demotions %llu overflow steps %llu; slabs trimmed under cap pressure %llu\n",
                     g_acc_frame, L(0, 0), L(0, 1), L(0, 2), L(0, 6), L(0, 3), L(0, 4), L(0, 5) / 1048576.0, L(1, 0), L(1, 1),
                     L(1, 2), L(1, 6), L(1, 3), L(1, 4), L(1, 5) / 1048576.0, cc[0], cu[0], cc[1], cu[1], cc[2], cu[2],
                     cc[3], cu[3], cc[4], cu[4], cc[5], cu[5], sized, pc[0], pc[1], pc[2], pc[3], pc[4], pc[5],
                     static_cast<unsigned long long>(promos), static_cast<unsigned long long>(demos),
                     static_cast<unsigned long long>(ovsteps), static_cast<unsigned long long>(trims));
        {   // gate 47c passive histogram
            auto H = [](int st, int b) { return static_cast<unsigned long long>(g_hb[st][b].load(std::memory_order_relaxed)); };
            auto D = [](int b) { return static_cast<unsigned long long>(g_hold[b].load(std::memory_order_relaxed)); };
            uint32_t pp[8] = {}, pinned = 0, steady_pos = 0;
            {
                std::lock_guard<std::mutex> l3(g_size_mu);
                for (const auto& [k, pk] : g_pos_steady_peak) {
                    ++steady_pos;
                    ++pp[zc_mib_bin(uint64_t(pk) * 4u)];
                    const auto it = g_pos_class.find(k);
                    const uint32_t need = zc_class_of(64u + uint64_t(pk) * 4u);
                    if (it != g_pos_class.end() && it->second.cls > need && it->second.floor >= it->second.cls)
                        ++pinned; // held above its steady need by an overflow floor
                }
            }
            std::fprintf(stderr, "[gfx] split geometry (zero-cut) peak histogram: frame %u (steady from %u); bytes per used "
                                 "prologue <4/4-8/8-16/16-24/24-32/32-40/40-48/48-64 MiB: warm-up %llu %llu %llu %llu %llu "
                                 "%llu %llu %llu ovf %llu; steady %llu %llu %llu %llu %llu %llu %llu %llu ovf %llu; slab held "
                                 "frames 0/1/2/3/4/5+: %llu %llu %llu %llu %llu %llu; positions' steady peaks (%u): %u %u %u "
                                 "%u %u %u %u %u; floor-pinned above steady need %u; steady raw max %.2f MiB\n",
                         g_acc_frame, g_zc_first_frame.load() + kZcSteadyAfter, H(0, 0), H(0, 1), H(0, 2), H(0, 3),
                         H(0, 4), H(0, 5), H(0, 6), H(0, 7), static_cast<unsigned long long>(g_hb_ovf[0].load()), H(1, 0),
                         H(1, 1), H(1, 2), H(1, 3), H(1, 4), H(1, 5), H(1, 6), H(1, 7),
                         static_cast<unsigned long long>(g_hb_ovf[1].load()), D(0), D(1), D(2), D(3), D(4), D(5),
                         steady_pos, pp[0], pp[1], pp[2], pp[3], pp[4], pp[5], pp[6], pp[7], pinned,
                         g_steady_max_words.load() * 4.0 / 1048576.0);
        }
        std::fprintf(stderr, "[gfx] split geometry (zero-cut) coverage phase A:%s\n", cov_phase_text(0).c_str());
        std::fprintf(stderr, "[gfx] split geometry (zero-cut) coverage phase B:%s\n", cov_phase_text(1).c_str());
    }
}

// A split draw takes a pre-recorded slot of its twin with room, if the prologue is clean and the draw sees the
// graphics block the prologue pushed (heap bases, safe word, zero span, witness).
bool Translator::zc_take(const SplitTwin& twin) {
    if (!zc_.active || split_cull_dirty_)
        return false;
    const uint8_t* blk = static_cast<const uint8_t*>(binder_->push_block_data(false));
    if (std::memcmp(blk, zc_.push_ref, 16) != 0 || std::memcmp(blk + 120, zc_.push_ref + 120, kPushDataBytes - 120) != 0)
        return false;
    for (const ZcSlot& s : zc_.slots)
        if (s.twin->p1_key == twin.p1_key && s.n < 256u)
            return true;
    return false;
}

void Translator::zc_add_draw(const SplitTwin& twin, uint64_t ind_bda, uint64_t out_push[2]) {
    for (size_t i = 0; i < zc_.slots.size(); ++i) {
        ZcSlot& s = zc_.slots[i];
        if (s.twin->p1_key != twin.p1_key || s.n >= 256u)
            continue;
        batched_cs::InstanceRecord r{};
        uint64_t tables[5];
        uint32_t heap_off[4];
        uint32_t args[kMaxRootArgumentDwords] = {};
        binder_->snapshot_graphics_registers([&](uint64_t a) { return cached_span(rv_span_, a, 4).device_address; },
                                             r.res_base, r.smp_base, args, tables, heap_off);
        std::memcpy(r.args, args, sizeof r.args);
        std::memcpy(&r.reserved[2], &zc_.pool_bda, 8); // +104 the pool
        std::memcpy(&r.reserved[4], &s.idx_bda, 8);    // +112 the slot's index table
        std::memcpy(s.inst_cpu + size_t(s.n) * sizeof r, &r, sizeof r);
        s.args_cpu[s.n] = ind_bda;
        ++s.n;
        const uint32_t count = s.n; // the job's count (BatchPrepJob +40), read by the GPU after submit
        std::memcpy(zc_.jobs_cpu + i * sizeof(BatchPrepJob) + 40, &count, 4);
        if (!zc_.reset_flagged) { // this job resets the pool header (BatchPrepJob +60 wave_size = 1, split mode)
            const uint32_t one = 1u;
            std::memcpy(zc_.jobs_cpu + i * sizeof(BatchPrepJob) + 60, &one, 4);
            zc_.reset_flagged = true;
        }
        out_push[0] = s.inst_bda + uint64_t(s.n - 1) * sizeof r;
        out_push[1] = 0;
        cov_note(twin.ms_hash, true, zc_.phase_b);
        if (zc_.used_draws++ == 0) {
            std::lock_guard<std::mutex> lock(g_acc_mu);
            ++g_acc_used_prologues;
        }
        std::lock_guard<std::mutex> lock(g_acc_mu);
        ++g_acc_draws;
        return;
    }
    stop_close("split geometry (zero-cut): zc_add_draw without a slot");
}

// Before every recorded command (DirectRecorder): a cut owed by a learned dispatch happens here, so that dispatch (and
// the barriers after it) end their segment; then whatever may write memory marks the window since the cut dirty.
void Translator::split_before_op(int kind, const char* what) {
    if (split_cut_pending_ && rec_ && !compute_family_)
        split_cull_cut();
    if (zc_pending_) { // an armed cluster of dispatches: the prologue goes in at the first command that is not one
        if (kind != 1 && binder_) { // (at a list's start the root binder may not exist yet: stay pending until it does)
            zc_pending_ = false;
            zc_record_prologue(zc_pending_sig_);
        }
    }
    if (kind == 0 && zc_first_op_) { // the list's first draw: a first-draw position if no dispatch came before it
        zc_first_op_ = false;
        // on by default (GFX_SPLIT_FIRSTDRAW=0: off). Gate 42's MMU fault (Xid 31 reading 0x0) was a graphics block not
        // yet prepared; gate 45 fixed it (bind_arguments before the prologue, and the prologue's fail-closed guard)
        static const bool firstdraw = [] {
            const char* e = std::getenv("GFX_SPLIT_FIRSTDRAW");
            return !(e && *e == '0');
        }();
        if (firstdraw && split_zerocut_mode() && rec_ && st_.pso && binder_ && !compute_family_ && !rendering_ && zc_keys_.empty() &&
            !zc_.active && !zc_pending_) {
            zc_fd_key_ = ((uint64_t(reinterpret_cast<uintptr_t>(st_.pso)) * 0x9e3779b97f4a7c15ull) ^
                          (uint64_t(cur_pass_id_) * 0xbf58476d1ce4e5b9ull) ^ 0xfd00000000000000ull) | 1u;
            // armed: the prologue goes in inside the draw's own handling, after prepare_work_op settled the segment
            // (a split owed after DLSS, an RT op or a signal; deferred barriers): zc_first_draw_prologue
            zc_fd_fire_ = split_phase_on(rec_->closed_frame) && pos_armed(zc_fd_key_);
        }
    } else if (zc_fd_fire_) {
        zc_fd_fire_ = false; // the first draw was not a mesh ExecuteIndirect: no first-draw prologue in this list
    }
    if (split_cull_seg_ == UINT32_MAX || split_cull_dirty_)
        return;
    if (kind == 2) {
        split_cull_dirty_ = true;
        g_dirty_why[0].fetch_add(1, std::memory_order_relaxed);
        note_culprit(std::string("command ") + (what ? what : "?"));
    } else if (kind == 0 && split_gfx_root_uav_) {
        split_cull_dirty_ = true;
        g_dirty_why[1].fetch_add(1, std::memory_order_relaxed);
        note_culprit(std::string("graphics root UAV set in the recording; draw (") + (what ? what : "?") + ") under " +
                     describe_pipeline(st_.pso));
    } else if (kind == 0 && st_.pso && split_zerocut_mode()) {
        const int level = zc_store_free(st_.pso);
        bool images = false; // a level-1 draw (image writes only) is safe while no active phase 1 reads an image
        for (const ZcSlot& sl : zc_.slots)
            images |= sl.twin->reads_images;
        if (level == 1 && images)
            zc_img_written_ = true; // allowed until a barrier orders those writes (split_note_barrier)
        if (level == 0) { // a draw whose programs may store to buffers phase 1 reads
            split_cull_dirty_ = true;
            g_dirty_why[2].fetch_add(1, std::memory_order_relaxed);
            note_culprit("draw, a program not proven store-free: " + describe_pipeline(st_.pso));
        }
    } else if (kind == 0 && st_.pso) {
        if (st_.pso != split_uav_pso_) { // a draw whose pipeline writes UAVs may write what phase 1 reads
            bool unbounded = false, directly_indexed = false;
            const auto slots = pipeline_graphics_uav_slots(st_.pso, unbounded, directly_indexed);
            split_uav_pso_ = st_.pso;
            split_uav_pso_why_ = (unbounded || directly_indexed || !slots.known || slots.overflow) ? 2 : slots.runs ? 3 : 0;
            split_uav_pso_writes_ = split_uav_pso_why_ != 0;
        }
        if (split_uav_pso_writes_) {
            split_cull_dirty_ = true;
            g_dirty_why[split_uav_pso_why_].fetch_add(1, std::memory_order_relaxed);
            note_culprit(std::string(split_uav_pso_why_ == 2 ? "draw, UAV tables unknown/unbounded/bindless: "
                                                             : "draw, UAV table slots: ") +
                         describe_pipeline(st_.pso));
        }
    }
}

// An ExecuteIndirect that dispatches compute: its signature's one argument is a dispatch (2, or 0x69), or, for a
// signature with more arguments, the bound pipeline is a compute one (neither mesh nor a primitive topology).
bool Translator::split_ei_is_dispatch(const CmdExecuteIndirect& c) const {
    uint32_t type = 0, stride = 0;
    if (command_signature_single_arg(c.signature, type, stride))
        return type == 2u || type == 0x69u;
    if (!st_.pso)
        return false;
    const PipelineDrawInfo di = pipeline_draw_info(st_.pso);
    return !di.mesh && di.topology_type == 0u;
}

void Translator::split_after_dispatch() {
    if (!rec_ || compute_family_ || !st_.pso)
        return;
    const uint64_t key = (uint64_t(cur_pass_id_) << 48) ^ (pipeline_program_hash(st_.pso) & 0xffffffffffffull);
    split_last_disp_key_ = key;
    if (split_zerocut_mode()) {
        // the dispatch history: the set of distinct dispatches recorded so far (order and repeats do not count), so a
        // stretch behind interleaved, repeated dispatches has one position every frame
        if (std::find(zc_keys_.begin(), zc_keys_.end(), key) == zc_keys_.end()) {
            zc_keys_.push_back(key);
            zc_sig_ ^= (key * 0x9e3779b97f4a7c15ull) ^ ((key >> 29) * 0xbf58476d1ce4e5b9ull);
        }
        zc_run_key_ = key;
        zc_last_disp_sig_ = zc_sig_;
        if (!split_phase_on(rec_->closed_frame))
            return;
        if (zc_pending_) { // a cluster of dispatches after an armed position: the prologue goes in after the last of them
            zc_pending_ = pos_armed(zc_sig_) || zc_pending_sig_ == zc_sig_;
            if (zc_pending_)
                zc_pending_sig_ = zc_sig_;
            return;
        }
        if (pos_armed(zc_sig_)) {
            zc_pending_ = true;
            zc_pending_sig_ = zc_sig_;
            return;
        }
        if (zc_.active && !split_cull_dirty_) { // a dispatch after the prologue may write what it read
            split_cull_dirty_ = true;
            g_dirty_why[4].fetch_add(1, std::memory_order_relaxed);
            note_culprit("dispatch after the prologue: " + describe_pipeline(st_.pso));
        }
        return;
    }
    if (split_async_on() && ab_phase_b(rec_->closed_frame) && cull_learned(key))
        split_cut_pending_ = true; // cut before the next command: the culling ends its segment
    else if (split_cull_seg_ != UINT32_MAX && !split_cull_dirty_) {
        split_cull_dirty_ = true; // another dispatch since the cut
        g_dirty_why[4].fetch_add(1, std::memory_order_relaxed);
        note_culprit("dispatch after the cut: " + describe_pipeline(st_.pso));
    }
}

void Translator::split_cull_cut() {
    split_cut_pending_ = false;
    if (!(cb_open_ || rendering_))
        return;
    const uint32_t closed = seg_idx_;
    split_segment(true);
    ensure_cb_open();
    rec_->segments[closed].split_fork_id = g_fork_ids.fetch_add(1, std::memory_order_relaxed) + 1u;
    split_cull_seg_ = closed;
    split_cull_dirty_ = false;
}

// Zero-cut: whether this split-eligible draw takes a slot; if not, it stays whole and the position of the last learned
// writer before it is learned (a prologue goes there from the next frames).
// The list's first draw, a mesh ExecuteIndirect at an armed first-draw position: its prologue, recorded after the draw's
// prepare_work_op and before the draw opens a render pass (gate 42).
void Translator::zc_first_draw_prologue() {
    zc_fd_fire_ = false;
    if (rendering_ || zc_.active || compute_family_ || !rec_)
        return;
    bind_arguments(false); // gate 45: the graphics block prepared (global words, heap bases) before the prologue reads it
    zc_record_prologue(zc_fd_key_);
}

bool Translator::zc_draw(const CmdExecuteIndirect* c, uint32_t stride) {
    if (!(info_.split && info_.mesh && c->max_count == 1u && !c->count_address && stride >= 12u && !capturing_ &&
          !sentinel_on_ && statistics_queries_ == 0 && !compute_family_ && rec_ != nullptr))
        return false;
    if (!split_phase_on(rec_->closed_frame))
        return false;
    note_twin(info_.split);
    if (zc_take(*info_.split))
        return true;
    cov_note(info_.split->ms_hash, false, ab_phase_b(rec_->closed_frame));
    {
        int why = 0;
        if (zc_.active) {
            const uint8_t* blk = static_cast<const uint8_t*>(binder_->push_block_data(false));
            bool layout = false, room = false;
            for (const ZcSlot& sl : zc_.slots)
                if (sl.twin->p1_key == info_.split->p1_key) {
                    layout = true;
                    room |= sl.n < 256u;
                }
            why = split_cull_dirty_ ? 1
                  : (std::memcmp(blk, zc_.push_ref, 16) != 0 ||
                     std::memcmp(blk + 120, zc_.push_ref + 120, kPushDataBytes - 120) != 0)
                      ? 2
                  : !layout ? 3
                  : !room   ? 4
                            : 1;
        }
        std::lock_guard<std::mutex> lock(g_cov_mu);
        ++g_whole_why[info_.split->ms_hash][why];
    }
    if (zc_last_disp_sig_ && (!zc_.active || split_cull_dirty_)) // no clean prologue: one after the last dispatch next time
        pos_learn(zc_last_disp_sig_, cur_pass_id_);
    else if (!zc_last_disp_sig_ && zc_fd_key_ && !zc_.active) { // no dispatch in the list: one at its first draw
        bool learn;
        {
            std::lock_guard<std::mutex> lock(g_pos_mu);
            learn = !g_fd_banned.count(zc_fd_key_);
            if (learn)
                g_fd_pos.insert(zc_fd_key_);
        }
        if (learn)
            pos_learn(zc_fd_key_, cur_pass_id_);
    }
    std::lock_guard<std::mutex> lock(g_acc_mu);
    ++g_acc_whole;
    return false;
}

bool Translator::split_eligible(const CmdExecuteIndirect* c, uint32_t stride) const {
    if (!(info_.split && info_.mesh && c->max_count == 1u && !c->count_address && stride >= 12u && !capturing_ &&
          !sentinel_on_ && statistics_queries_ == 0 && !compute_family_ && rec_ != nullptr))
        return false;
    if (!ab_phase_b(rec_->closed_frame)) // GFX_AB_TOGGLE: phase A frames draw whole
        return false;
    if (!(split_open_ && split_seg_ == seg_idx_) && split_stretches_ >= split_max_stretches()) {
        g_split_capped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    return true;
}

// Before the stretch's first draw binds anything: cut the segment (unless nothing is recorded in it yet) and open the
// prologue of the segment that will hold the render pass.
void Translator::split_open_stretch() {
    if (split_zerocut_mode()) // zero-cut never cuts: its prologues are pre-recorded (zc_record_prologue)
        return;
    if (split_open_ && split_seg_ == seg_idx_)
        return;
    if (split_open_)
        split_finish(); // a prologue of an earlier segment still open (not expected): close it first
    if (split_stretches_ == 0)
        cull_learn(split_last_disp_key_); // the recording's last dispatch before its first stretch
    if (split_cut_only()) { // the cut alone: the stretch's draws stay whole
        if (cb_open_ || rendering_)
            split_segment(true);
        ensure_cb_open();
        split_open_ = true;
        split_async_cur_ = false;
        split_pre_ = VK_NULL_HANDLE;
        ++split_stretches_;
        split_seg_ = seg_idx_;
        split_pass_ = cur_pass_id_;
        split_groups_.clear();
        split_prof_q_ = UINT32_MAX;
        split_range_ = false;
        g_inline_stretches.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    // Async: a learned culling cut this recording, nothing that may write memory since, and a compute queue.
    const bool async = split_async_on() && split_cull_seg_ != UINT32_MAX && !split_cull_dirty_ &&
                       ctx_.dedicated_compute() && !compute_family_;
    if (split_async_on() && split_cull_seg_ != UINT32_MAX && split_cull_dirty_)
        g_dirty_stretches.fetch_add(1, std::memory_order_relaxed);
    (async ? g_async_stretches : g_inline_stretches).fetch_add(1, std::memory_order_relaxed);
    if (cb_open_ || rendering_)
        split_segment(true);
    ensure_cb_open(); // the new segment's buffer: this op records into it right away (as other mid-op splits do)
    VkCommandBuffer pre = acquire_segment_cb(async);
    if (!pre)
        stop_close("split geometry: acquire_command_buffer (prologue) failed");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
    if (vkBeginCommandBuffer(pre, &bi) != VK_SUCCESS)
        stop_close("split geometry: vkBeginCommandBuffer (prologue) failed");
    rec_->segments[seg_idx_].pre_cmd = pre;
    rec_->segments[seg_idx_].pre_async = async;
    rec_->segments[seg_idx_].pre_fork_id = async ? rec_->segments[split_cull_seg_].split_fork_id : 0u;
    split_async_cur_ = async;
    split_pre_ = pre;
    split_open_ = true;
    ++split_stretches_;
    split_seg_ = seg_idx_;
    split_pass_ = cur_pass_id_;
    split_groups_.clear();
    split_prof_q_ = UINT32_MAX;
    split_range_ = false;
    if (__builtin_expect(ctx_.nvperf().ranges(), 0) && !async) { // counters: the prologue as its own range s<pass>#<n>
        char name[24];
        std::snprintf(name, sizeof name, "s%u#%u", unsigned(split_pass_), split_stretches_);
        ctx_.nvperf().push_range(pre, name);
        split_range_ = true;
    }
    if (__builtin_expect(profile_lists_, 0)) {
        split_prof_q_ = profile_alloc_pair().second;
        vkCmdWriteTimestamp2(pre, kProfileStamp, rec_->profile_ts_pools[split_prof_q_ / Recording::kProfileTsPerPool],
                             split_prof_q_ % Recording::kProfileTsPerPool);
    }
    if (g_split_ctr.chunk.load(std::memory_order_acquire) == UINT32_MAX) {
        static std::mutex mu;
        std::lock_guard<std::mutex> lock(mu);
        if (g_split_ctr.chunk.load(std::memory_order_relaxed) == UINT32_MAX) {
            RootTableArena& arena = ctx_.root_tables();
            const uint32_t ch = arena.take();
            std::memset(arena.cpu(ch), 0, 64);
            g_split_ctr.gpu = arena.gpu(ch);
            g_split_ctr.cpu = reinterpret_cast<volatile uint32_t*>(arena.cpu(ch));
            g_split_ctr.chunk.store(ch, std::memory_order_release);
        }
    }
}

// One draw of the stretch: its InstanceRecord (root arguments as the draw sees them), its indirect argument address,
// and the push words the copy-mesh reads (byte 64: the record's address; the group's records are written into each
// InstanceRecord at +104 when the stretch ends and their size is known). Draws group by twin (each pixel program's
// pipeline its own), up to 256 a group (indirect_batch_prep's workgroup).
void Translator::split_add_draw(const SplitTwin& twin, uint64_t ind_bda, uint64_t out_push[2]) {
    SplitGroup* g = nullptr;
    for (SplitGroup& sg : split_groups_)
        if (sg.twin == &twin && sg.n < 256u)
            g = &sg;
    if (!g) {
        SplitGroup ng{};
        ng.twin = &twin;
        RootTableArena& arena = ctx_.root_tables();
        ng.chunk = arena.take();
        rec_->on_reset.push_back([&arena, ch = ng.chunk] { arena.give_back(ch); });
        ng.inst_cpu = arena.cpu(ng.chunk);
        ng.inst_bda = arena.gpu(ng.chunk);
        std::memcpy(ng.push, binder_->push_block_data(false), sizeof ng.push);
        split_groups_.push_back(std::move(ng));
        g = &split_groups_.back();
    }
    batched_cs::InstanceRecord r{};
    uint64_t tables[5];
    uint32_t heap_off[4];
    uint32_t args[kMaxRootArgumentDwords] = {};
    binder_->snapshot_graphics_registers([&](uint64_t a) { return cached_span(rv_span_, a, 4).device_address; },
                                         r.res_base, r.smp_base, args, tables, heap_off);
    std::memcpy(r.args, args, sizeof r.args);
    std::memcpy(g->inst_cpu + size_t(g->n) * sizeof r, &r, sizeof r);
    g->arg_bdas.push_back(ind_bda);
    out_push[0] = g->inst_bda + uint64_t(g->n) * sizeof r;
    out_push[1] = 0;
    ++g->n;
}

// The stretch's render pass ended (or its segment closes): record the prologue and close it.
void Translator::split_finish() {
    if (!split_open_)
        return;
    split_open_ = false;
    if (split_cut_only()) { // nothing was recorded for the stretch but its cut
        const uint64_t n = g_split_ctr.finishes.fetch_add(1, std::memory_order_relaxed) + 1;
        if (n == 1u || n % 1800u == 0u)
            std::fprintf(stderr, "[gfx] split geometry (cut only): stretches %llu, learned culling cuts active: %s\n",
                         static_cast<unsigned long long>(n), g_cull_n.load() ? "yes" : "no");
        return;
    }
    VkCommandBuffer pre = split_pre_;
    split_pre_ = VK_NULL_HANDLE;
    auto barrier = [&](VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = ss;
        mb.srcAccessMask = sa;
        mb.dstStageMask = ds;
        mb.dstAccessMask = da;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(pre, &dep);
    };
    if (!split_groups_.empty()) {
        // Everything submitted before (the culling that wrote the indirect arguments, the inputs) visible to compute.
        barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
        ctx_.descriptor_heaps().bind(pre);
        std::vector<BatchPrepJob> jobs;
        jobs.reserve(split_groups_.size());
        // The stretch's record pool (compact records, bump-allocated by phase 1; header reset by job 0's prep).
        const uint32_t pool_words = split_pool_words();
        uint64_t pool_off = 0, pool_bda = 0;
        ctx_.recording_indirect_scratch(*rec_, 64u + uint64_t(pool_words) * 4u, pool_off, pool_bda);
        if (!pool_bda)
            stop_close("split geometry: no scratch for the record pool (%u words)", pool_words);
        split_pool_words_last_ = pool_words;
        for (SplitGroup& g : split_groups_) {
            // Sized now that the group's draws are known: InstanceRecord +104 the pool, +112 the group's index table.
            g.max_wg = split_index_entries(g.n);
            uint64_t off = 0;
            ctx_.recording_indirect_scratch(*rec_, uint64_t(g.max_wg) * 4u, off, g.rec_bda); // the index table
            g.map_buf = ctx_.recording_indirect_scratch(*rec_, 256u + uint64_t(g.max_wg) * 8u, g.map_off, g.map_bda);
            if (!g.map_buf || !g.rec_bda)
                stop_close("split geometry: no scratch for the index (%u workgroups)", g.max_wg);
            for (uint32_t i = 0; i < g.n; ++i) {
                uint8_t* r = g.inst_cpu + size_t(i) * sizeof(batched_cs::InstanceRecord);
                std::memcpy(r + 104, &pool_bda, 8);
                std::memcpy(r + 112, &g.rec_bda, 8);
            }
            const uint64_t arg_bds = place_root_table(reinterpret_cast<const uint8_t*>(g.arg_bdas.data()),
                                                      uint32_t(g.arg_bdas.size() * sizeof(uint64_t)));
            jobs.push_back({arg_bds, g.inst_bda, g.map_bda + 256u, g.map_bda, g_split_ctr.gpu, g.n, 1u, g.max_wg, 2u,
                            pool_words, 0u});
        }
        const uint64_t jobs_bda =
            place_root_table(reinterpret_cast<const uint8_t*>(jobs.data()), uint32_t(jobs.size() * sizeof jobs[0]));
        struct {
            uint64_t jobs_va;
            uint32_t num_jobs, pad;
        } prep_push{jobs_bda, uint32_t(jobs.size()), 0u};
        vkCmdBindPipeline(pre, VK_PIPELINE_BIND_POINT_COMPUTE, ctx_.indirect_batch_prep_pipeline());
        VkPushDataInfoEXT pd{VK_STRUCTURE_TYPE_PUSH_DATA_INFO_EXT};
        pd.offset = 0;
        pd.data = {&prep_push, sizeof prep_push};
        ctx_.cmd_push_data()(pre, &pd);
        vkCmdDispatch(pre, uint32_t(jobs.size()), 1, 1);
        barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
        VkPipeline bound = VK_NULL_HANDLE;
        for (SplitGroup& g : split_groups_) {
            if (g.twin->phase1 != bound) {
                vkCmdBindPipeline(pre, VK_PIPELINE_BIND_POINT_COMPUTE, g.twin->phase1);
                bound = g.twin->phase1;
            }
            // The graphics block the stretch's first draw saw (res/smp bases, safe word, zero span), with the root
            // argument dwords 0-5 as phase 1's instance table, workgroup map and records.
            const uint64_t words[3] = {g.inst_bda, g.map_bda + 256u, g.rec_bda};
            std::memcpy(g.push + 16, words, sizeof words);
            pd.data = {g.push, sizeof g.push};
            ctx_.cmd_push_data()(pre, &pd);
            vkCmdDispatchIndirect(pre, g.map_buf, g.map_off);
        }
        if (!split_async_cur_) // async: on the compute queue, where the join's semaphore wait orders the mesh reads
            barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
    }
    if (split_prof_q_ != UINT32_MAX) {
        const uint32_t q1 = split_prof_q_ + 1;
        vkCmdWriteTimestamp2(pre, kProfileStamp, rec_->profile_ts_pools[q1 / Recording::kProfileTsPerPool],
                             q1 % Recording::kProfileTsPerPool);
        Recording::ProfileOp op{};
        op.kind = Recording::kProfileList;
        op.dim0 = split_seg_;
        op.dim1 = 0x5917; // marks the split prologue (vs the segment's own LIST span)
        op.ts_begin = split_prof_q_;
        op.ts_end = q1;
        op.pass_id = split_pass_;
        rec_->profile_ops.push_back(op);
        split_prof_q_ = UINT32_MAX;
    }
    if (split_range_)
        ctx_.nvperf().pop_range(pre);
    if (vkEndCommandBuffer(pre) != VK_SUCCESS)
        stop_close("split geometry: vkEndCommandBuffer (prologue) failed");
    // Overflow report: the counters as earlier prologues left them (read from the CPU, lagging a frame or two).
    if (g_split_ctr.cpu) {
        const uint64_t n = g_split_ctr.finishes.fetch_add(1, std::memory_order_relaxed) + 1;
        const uint32_t ov = g_split_ctr.cpu[0] + g_split_ctr.cpu[4];
        if (n == 1u || ov != g_split_ctr.last_overflow || n % 1800u == 0u) {
            g_split_ctr.last_overflow = ov;
            std::fprintf(stderr, "[gfx] split geometry: frame %u prologues %llu, runs prepared %u, largest run %u "
                                 "workgroups; index-overflowed runs %u, pool-overflowed groups %u (drawn with the body in "
                                 "place); pool %.1f MiB, largest fill %.1f MiB, recorded %.1f MiB in all\n",
                         rec_->closed_frame, static_cast<unsigned long long>(n), g_split_ctr.cpu[2], g_split_ctr.cpu[1],
                         g_split_ctr.cpu[0], g_split_ctr.cpu[4], split_pool_words_last_ / 262144.0,
                         g_split_ctr.cpu[5] / 262144.0, g_split_ctr.cpu[6] / 262144.0);
            std::fprintf(stderr, "[gfx] split geometry: stretches async %llu, inline %llu (of those, written-to since the "
                                 "cut %llu; first marks: command %llu, root UAV %llu, UAV-unknown draw %llu, UAV-table "
                                 "draw %llu, dispatch %llu)\n",
                         static_cast<unsigned long long>(g_async_stretches.load(std::memory_order_relaxed)),
                         static_cast<unsigned long long>(g_inline_stretches.load(std::memory_order_relaxed)),
                         static_cast<unsigned long long>(g_dirty_stretches.load(std::memory_order_relaxed)),
                         static_cast<unsigned long long>(g_dirty_why[0].load()),
                         static_cast<unsigned long long>(g_dirty_why[1].load()),
                         static_cast<unsigned long long>(g_dirty_why[2].load()),
                         static_cast<unsigned long long>(g_dirty_why[3].load()),
                         static_cast<unsigned long long>(g_dirty_why[4].load()));
            std::fprintf(stderr, "[gfx] split geometry: async blockers by first mark:%s\n", top_culprits().c_str());
        }
    }
    split_groups_.clear();
}

} // namespace host::gfx::xlat_detail
