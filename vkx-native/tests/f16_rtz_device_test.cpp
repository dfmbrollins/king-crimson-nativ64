// f32 to f16 rounded toward zero on every Vulkan device present (v_cvt_pkrtz_f16_f32, the translator's
// pack_f16_rtz). The translator packs with PackHalf2x16 (nearest) and steps a half one unit toward zero when its
// widened value is larger in magnitude than the input. It used to widen with UnpackHalf2x16; NVIDIA's compiler folds
// UnpackHalf2x16(PackHalf2x16(v)) back to v, so the step never happened and finite inputs of 65520 and above packed
// to infinity (white lens flare around the sun on RTX 30 cards). tests/f16_rtz.comp runs both forms; the integer
// widening must match an exact CPU reference on every device. The old form's mismatches are only reported.
// 2026-12-17, driver 620.85.02: the RTX 3060 got the old form wrong on 1,003,768 of 1,047,839 inputs; the RTX 5090,
// RX 9070 XT (RADV), an Arrow Lake iGPU and llvmpipe got both forms right.
// With VK_DRIVER_FILES naming llvmpipe this runs on the CPU alone.
#include <vulkan/vulkan.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {
const std::vector<uint32_t> spirv = {
#include "f16_rtz_comp.inc"
};

void check(bool pass, const char* what) {
    if (!pass) {
        std::fprintf(stderr, "FAIL %s\n", what);
        std::exit(1);
    }
}
#define VK(call) check((call) == VK_SUCCESS, #call)

float as_f(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}

// Exact f32 -> f16 toward zero. f32 denormals come back as -1 (a device may flush them; any signed zero passes).
int64_t rtz_half(uint32_t x) {
    const uint32_t sign = (x >> 16) & 0x8000u, mag = x & 0x7fffffffu;
    if (mag > 0x7f800000u)
        return 0x10000; // NaN: any f16 NaN
    if (mag == 0x7f800000u)
        return sign | 0x7c00u;
    if (mag != 0 && mag < 0x00800000u)
        return -1;
    const double v = std::fabs(double(as_f(x)));
    if (v >= 65504.0)
        return sign | 0x7bffu;
    if (v < 0x1p-14)
        return sign | uint32_t(std::floor(v * 0x1p24));
    int e;
    const double frac = std::frexp(v, &e); // v = frac * 2^e, frac in [0.5, 1)
    const uint32_t mant = uint32_t(std::floor((frac * 2.0 - 1.0) * 1024.0));
    return sign | uint32_t((e - 1 + 15) << 10) | mant;
}

bool half_ok(int64_t want, uint32_t got) {
    if (want == 0x10000)
        return (got & 0x7fffu) > 0x7c00u;
    if (want < 0)
        return (got & 0x7fffu) == 0;
    return got == uint32_t(want);
}

std::vector<uint32_t> inputs() {
    std::vector<uint32_t> in;
    const float edges[] = {0.0f,     -0.0f,    1.0f,       1.5005f,  -1.5005f,   65504.0f,   65505.0f, 65519.0f,
                           65519.99f, 65520.0f, -65520.0f, 65536.0f, 100000.0f, -100000.0f, 3.0e38f,  0x1p-14f,
                           0x1p-15f, 0x1p-24f, 0x1.8p-25f, 0x1p-25f, 0x1p-30f,   1.0e-3f,    0.1f,     -0.333f};
    for (const float f : edges) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        in.push_back(u);
    }
    for (const uint32_t u : {0x7f800000u, 0xff800000u, 0x7fc00000u, 0xffc00001u, 0x00000001u, 0x807fffffu})
        in.push_back(u);
    for (uint64_t u = 0; u < (1ull << 32); u += 4099) // every exponent, both signs, scattered mantissas
        in.push_back(uint32_t(u));
    return in;
}

struct Counts {
    size_t old_bad = 0, new_bad = 0;
};

Counts run(VkInstance instance, VkPhysicalDevice gpu, const std::vector<uint32_t>& in) {
    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qf(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nq, qf.data());
    uint32_t family = 0;
    while (family < nq && !(qf[family].queueFlags & VK_QUEUE_COMPUTE_BIT))
        ++family;
    check(family < nq, "compute queue");
    float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &qi;
    VkDevice dev;
    VK(vkCreateDevice(gpu, &dc, nullptr, &dev));
    VkQueue queue;
    vkGetDeviceQueue(dev, family, 0, &queue);

    const uint32_t n = uint32_t(in.size());
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = VkDeviceSize(n) * 12;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VkBuffer buf;
    VK(vkCreateBuffer(dev, &bi, nullptr, &buf));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, buf, &req);
    VkPhysicalDeviceMemoryProperties mem;
    vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ma.allocationSize = req.size;
    constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (; ma.memoryTypeIndex < mem.memoryTypeCount; ++ma.memoryTypeIndex)
        if ((req.memoryTypeBits & (1u << ma.memoryTypeIndex)) &&
            (mem.memoryTypes[ma.memoryTypeIndex].propertyFlags & host) == host)
            break;
    check(ma.memoryTypeIndex < mem.memoryTypeCount, "host-coherent memory");
    VkDeviceMemory memory;
    VK(vkAllocateMemory(dev, &ma, nullptr, &memory));
    VK(vkBindBufferMemory(dev, buf, memory, 0));
    void* map;
    VK(vkMapMemory(dev, memory, 0, VK_WHOLE_SIZE, 0, &map));
    auto* words = static_cast<uint32_t*>(map);
    std::memcpy(words, in.data(), in.size() * 4);
    std::memset(words + n, 0, size_t(n) * 8);

    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 1;
    dl.pBindings = &binding;
    VkDescriptorSetLayout layout;
    VK(vkCreateDescriptorSetLayout(dev, &dl, nullptr, &layout));
    VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT, 0, 8};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &layout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &push;
    VkPipelineLayout pipeline_layout;
    VK(vkCreatePipelineLayout(dev, &pl, nullptr, &pipeline_layout));
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = spirv.size() * 4;
    sm.pCode = spirv.data();
    VkShaderModule module;
    VK(vkCreateShaderModule(dev, &sm, nullptr, &module));
    VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    cp.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cp.stage.module = module;
    cp.stage.pName = "main";
    cp.layout = pipeline_layout;
    VkPipeline pipeline;
    VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cp, nullptr, &pipeline));

    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = 1;
    dp.poolSizeCount = 1;
    dp.pPoolSizes = &ps;
    VkDescriptorPool pool;
    VK(vkCreateDescriptorPool(dev, &dp, nullptr, &pool));
    VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    da.descriptorPool = pool;
    da.descriptorSetCount = 1;
    da.pSetLayouts = &layout;
    VkDescriptorSet set;
    VK(vkAllocateDescriptorSets(dev, &da, &set));
    VkDescriptorBufferInfo dbi{buf, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    wr.dstSet = set;
    wr.descriptorCount = 1;
    wr.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    wr.pBufferInfo = &dbi;
    vkUpdateDescriptorSets(dev, 1, &wr, 0, nullptr);

    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.queueFamilyIndex = family;
    VkCommandPool cmd_pool;
    VK(vkCreateCommandPool(dev, &cpi, nullptr, &cmd_pool));
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = cmd_pool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
    VkCommandBuffer cmd;
    VK(vkAllocateCommandBuffers(dev, &ca, &cmd));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK(vkBeginCommandBuffer(cmd, &begin));
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout, 0, 1, &set, 0, nullptr);
    const uint32_t pc[2] = {n, 0x3f800000u};
    vkCmdPushConstants(cmd, pipeline_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, pc);
    vkCmdDispatch(cmd, (n + 63) / 64, 1, 1);
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr,
                         0, nullptr);
    VK(vkEndCommandBuffer(cmd));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));

    Counts c;
    size_t shown = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const int64_t lo = rtz_half(in[i]), hi = rtz_half(in[n - 1 - i]);
        const uint32_t o = words[n + i], r = words[2 * n + i];
        const bool old_ok = half_ok(lo, o & 0xffffu) && half_ok(hi, o >> 16);
        const bool new_ok = half_ok(lo, r & 0xffffu) && half_ok(hi, r >> 16);
        c.old_bad += !old_ok;
        c.new_bad += !new_ok;
        if (!new_ok && shown++ < 8)
            std::fprintf(stderr, "  x=%08x,%08x (%g, %g): want %04llx,%04llx got %04x,%04x\n", in[i], in[n - 1 - i],
                         double(as_f(in[i])), double(as_f(in[n - 1 - i])), (long long)lo, (long long)hi, r & 0xffffu,
                         r >> 16);
    }
    vkDestroyCommandPool(dev, cmd_pool, nullptr);
    vkDestroyDescriptorPool(dev, pool, nullptr);
    vkDestroyPipeline(dev, pipeline, nullptr);
    vkDestroyShaderModule(dev, module, nullptr);
    vkDestroyPipelineLayout(dev, pipeline_layout, nullptr);
    vkDestroyDescriptorSetLayout(dev, layout, nullptr);
    vkUnmapMemory(dev, memory);
    vkFreeMemory(dev, memory, nullptr);
    vkDestroyBuffer(dev, buf, nullptr);
    vkDestroyDevice(dev, nullptr);
    (void)instance;
    return c;
}
} // namespace

int main() {
    // The CPU reference itself, on the values the lens-flare bug turned on.
    check(rtz_half(0x477ff000u) == 0x7bff, "reference: 65520 -> 0x7bff");
    check(rtz_half(0x47c35000u) == 0x7bff, "reference: 100000 -> 0x7bff");
    check(rtz_half(0x7f800000u) == 0x7c00, "reference: +Inf stays +Inf");
    check(rtz_half(0x3fc01062u) == 0x3e00, "reference: 1.5005 -> 0x3e00");
    check(rtz_half(0x33800000u) == 0x0001, "reference: 2^-24 -> smallest f16 denormal");
    check(rtz_half(0x80000000u) == 0x8000, "reference: -0 keeps its sign");

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VkInstance instance;
    VK(vkCreateInstance(&ci, nullptr, &instance));
    uint32_t count = 0;
    VK(vkEnumeratePhysicalDevices(instance, &count, nullptr));
    std::vector<VkPhysicalDevice> gpus(count);
    VK(vkEnumeratePhysicalDevices(instance, &count, gpus.data()));
    check(count > 0, "a Vulkan device");
    const std::vector<uint32_t> in = inputs();
    int failed = 0;
    for (VkPhysicalDevice gpu : gpus) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(gpu, &props);
        const Counts c = run(instance, gpu, in);
        std::printf("%-40s %zu inputs: integer widening %zu wrong, UnpackHalf2x16 form %zu wrong\n", props.deviceName,
                    in.size(), c.new_bad, c.old_bad);
        failed += c.new_bad != 0;
    }
    vkDestroyInstance(instance, nullptr);
    if (failed)
        std::fprintf(stderr, "FAIL integer-widened f16 RTZ differs from the reference\n");
    return failed ? 1 : 0;
}
