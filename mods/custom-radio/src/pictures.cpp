#include "pictures.hpp"
#include "logo.hpp"

#include <vise.h>
#include <vise/game_ui.hpp>

#include <cstddef>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <vector>

namespace fm {
namespace {

using GetGameUi = int (VISE_CALL*)(void* out_api, uint32_t api_size);

// VISE's core is the library that loaded this plugin; its game UI table is asked for by name.
GetGameUi find_get()
{
    static GetGameUi fn = nullptr;
    static bool looked = false;
    if (looked) return fn;
    looked = true;
    std::string path;
    dl_iterate_phdr([](dl_phdr_info* info, size_t, void* out) {
        const char* n = info->dlpi_name;
        if (n && strstr(n, "libvise_core.so")) { *static_cast<std::string*>(out) = n; return 1; }
        return 0;
    }, &path);
    void* core = path.empty() ? nullptr : dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD);
    if (!core) core = RTLD_DEFAULT;
    fn = reinterpret_cast<GetGameUi>(dlsym(core, "vise_core_get_gameui_api"));
    return fn;
}

} // namespace

PictureResult picture_upload(LogFn log, const std::string& name, const std::string& path, uint64_t* out_key)
{
    const GetGameUi get = find_get();
    if (!get) { log("pictures: this VISE has no game UI table; %s is not shown", path.c_str()); return PictureResult::Failed; }
    vise_gameui_api_v1 ui{};
    if (!get(&ui, sizeof ui) || !ui.ctx) return PictureResult::Retry;   // not published yet
    if (ui.size < offsetof(vise_gameui_api_v1, picture_rgba) + sizeof(void*) || !ui.picture_rgba) {
        log("pictures: this VISE cannot take pictures from a plugin; %s is not shown", path.c_str());
        return PictureResult::Failed;
    }
    std::vector<uint8_t> rgba;
    std::string error;
    if (!logo_load_rgba(path, rgba, error)) { log("pictures: %s: %s", path.c_str(), error.c_str()); return PictureResult::Failed; }
    uint64_t key = 0;
    const vise_status_t st = ui.picture_rgba(ui.ctx, name.c_str(), 256, 256, rgba.data(), rgba.size(), &key);
    if (st == VISE_ERR_UNAVAILABLE) return PictureResult::Retry;
    if (st != VISE_OK || !key) {
        log("pictures: VISE refused %s (%s)", path.c_str(), vise_status_name(st));
        return PictureResult::Failed;
    }
    log("pictures: %s is picture %016llX (\"%s\")", path.c_str(), (unsigned long long)key, name.c_str());
    *out_key = key;
    return PictureResult::Ok;
}

} // namespace fm
