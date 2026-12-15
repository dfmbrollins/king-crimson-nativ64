// A custom shader folder that has only some stages of a graphics pipeline: a native-v1 stage cannot link with a
// translated one ("GPL link of native-v1 and v1 shader libraries"), so the whole pipeline runs translated
// (DiagConfig::mixes_native_overrides). Builds recorded pipelines the way the first draw does. Uses the GPU and the
// title's own capture, so it is run by hand:
//
//   vkx_mixed_pack_pipeline_test PACK_DIR pipelines.capture STORE_DIR [--old]
//
// Every pipeline of the capture that mixes the two is built, then as many that do not (both kinds). --old turns the
// rule off: the process must stop at the first mixed one.
#include "gfx/d3d12_pipelines_internal.h"
#include "gfx/pipeline_capture.h"
#include "vkx.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

using namespace host::gfx;
using namespace host::gfx::pipeline_detail;

int main(int argc, char** argv) {
    if (argc < 4)
        return 2;
    const bool old = argc > 4 && !std::strcmp(argv[4], "--old");
    VkxHostCallbacks host{};
    host.struct_size = sizeof host;
    host.set_last_error = [](uint32_t) {};
    VkxMemConfig mem{};
    mem.struct_size = sizeof mem;
    mem.title_budget = "stock";
    if (vkx_init(&host) != 0 || vkx_mem_start(&mem) != 0)
        return 2;
    std::filesystem::create_directories(argv[3]);
    const std::string cache = std::string(argv[3]) + "/pipelines.bin";
    VkxStartConfig c{};
    c.struct_size = sizeof c;
    c.window_mode = VKX_WINDOW_HEADLESS;
    c.pipeline_cache_path = cache.c_str();
    c.shader_override_dir = argv[1];
    c.prebuild = 1;
    if (const int rc = vkx_start(&c); rc != 0) {
        std::fprintf(stderr, "vkx_start: %d\n", rc);
        return 2;
    }
    DiagConfig& diag = const_cast<DiagConfig&>(runtime_config().vk.diag);
    const DiagConfig rule = diag;
    if (old)
        diag.shader_native_overrides.clear();
    void* com = nullptr;
    D3D12XboxCreateDeviceParams params{};
    params.version = 0x20004u;
    params.ring_buffer_bytes = 0x100000u;
    host_D3D12XboxCreateDevice(nullptr, &params, nullptr, &com);
    auto* dev = static_cast<XsDevice*>(com);
    if (!dev)
        return 2;
    PipelineCaptureIndex cap;
    std::string why;
    if (!read_pipeline_capture_index(argv[2], "nativ64 6af783d4 0b06d000", cap, why)) {
        std::fprintf(stderr, "capture: %s\n", why.c_str());
        return 2;
    }
    std::printf("%zu pipelines, %zu native-v1 overrides\n", cap.pipelines.size(), rule.shader_native_overrides.size());
    size_t count[3] = {}, built[3] = {}, wrong = 0; // mixed, all from the pack, all translated
    constexpr size_t kControls = 12;
    for (int pass = 0; pass < 2; ++pass) // the mixed ones first
        for (size_t i = 0; i < cap.pipelines.size(); ++i) {
            CapturedPipelineHeader h{};
            if (!peek_captured_pipeline_header(cap, i, h))
                continue;
            std::array<uint64_t, 7> hashes{};
            bool native = false;
            for (int s = 0; s < 7; ++s)
                if (h.program_size[s])
                    hashes[s] = h.program_hash[s], native |= rule.shader_is_native_override(h.program_hash[s]);
            const int kind = rule.mixes_native_overrides(hashes) ? 0 : native ? 1 : 2;
            if ((kind == 0) != (pass == 0) || (kind && (count[kind] >= kControls || i % 997)))
                continue;
            CapturedPipeline cp;
            if (!decode_captured_pipeline(cap, i, cp))
                continue;
            GraphicsPipelineDesc d = cp.desc;
            bool ok = true;
            for (int s = 0; s < 7; ++s) {
                if (!cp.program_size[s])
                    continue;
                const auto it = cap.programs.find(cp.program_hash[s]);
                if (!(ok = ok && it != cap.programs.end()))
                    break;
                *stage_refs(d, s) = {it->second.data, cp.program_size[s], cp.program_hash[s]};
            }
            if (!ok)
                continue;
            ++count[kind];
            d.uses_mesh_pipeline = d.ms.present();
            map_graphics_pipeline_desc(d, 0);
            normalize_graphics_pipeline_padding(d);
            XsRootSignature rs{};
            rs.entry = std::make_shared<RootEntry>();
            d.raw_root_signature = &rs;
            std::fflush(stdout);
            const auto e = build_graphics(dev, d, 0, false);
            if (e && e->gfx_deferred && !e->ready.load())
                materialize_graphics(dev, *e);
            const bool made = e && e->pipeline;
            const bool is_native = made && dev->ctx->pipeline_is_native(e->pipeline);
            built[kind] += made;
            wrong += made && is_native != (kind == 1);
            if (kind == 0 || !made)
                std::printf("%s: %s%s%s\n", e ? e->identity.c_str() : "?", made ? "built" : "NOT built, ",
                            made ? (is_native ? ", native" : ", translated") : "", e ? e->refusal.c_str() : "");
        }
    const char* names[3] = {"mixed", "pack", "translated"};
    bool pass = !wrong && count[0];
    for (int k = 0; k < 3; ++k) {
        std::printf("%s: %zu of %zu built\n", names[k], built[k], count[k]);
        pass &= built[k] == count[k];
    }
    std::printf("%zu of the wrong kind\n%s\n", wrong, pass ? "PASS" : "FAIL");
    std::fflush(stdout);
    std::this_thread::sleep_for(std::chrono::seconds(std::getenv("GFX_SPLIT_GEOMETRY") ? 20 : 0)); // the twins' build
    std::_Exit(pass ? 0 : 1);
}
