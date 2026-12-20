// Android port: bridge from the host's framegen glue (gfx_vk_fg.c) to the vendored ZeroFG engine (third_party/zerofg), compiled
// as C++20. It only translates the C ABI structures and forwards to zerofg::Interpolator. The host owns all Vulkan submission,
// barriers, image lifetimes and presentation; ZeroFG only records compute work into the command buffer handed to it.
#include "gfx_vk_fg_zerofg.h"
#include "zerofg/zerofg.h"

static zerofg::Capabilities make_caps(const fg_z_create_t *in) {
    zerofg::Capabilities c;
    c.effective_api_version = in->effective_api_version;
    c.synchronization2_enabled = (in->flags & FG_ZF_SYNC2) != 0;
    c.shader_storage_image_extended_formats_enabled = (in->flags & FG_ZF_STORAGE_EXT) != 0;
    c.shader_float16_supported = c.shader_float16_enabled = (in->flags & FG_ZF_FLOAT16) != 0;
    c.shader_int8_supported = c.shader_int8_enabled = (in->flags & FG_ZF_INT8) != 0;
    c.shader_int16_supported = c.shader_int16_enabled = (in->flags & FG_ZF_INT16) != 0;
    c.storage_buffer_16bit_access_supported = c.storage_buffer_16bit_access_enabled = (in->flags & FG_ZF_STORAGE16) != 0;
    c.subgroup_size = in->subgroup_size;
    c.subgroup_min_size = in->subgroup_min;
    c.subgroup_max_size = in->subgroup_max;
    c.max_compute_workgroup_subgroups = in->max_workgroup_subgroups;
    c.subgroup_supported_stages = (VkShaderStageFlags)in->subgroup_stages;
    c.subgroup_supported_operations = (VkSubgroupFeatureFlags)in->subgroup_ops;
    c.subgroup_size_control_supported = c.subgroup_size_control_enabled = (in->flags & FG_ZF_SUBGROUP_SIZE_CONTROL) != 0;
    c.compute_full_subgroups_supported = c.compute_full_subgroups_enabled = (in->flags & FG_ZF_COMPUTE_FULL_SUBGROUPS) != 0;
    c.maintenance4_supported = c.maintenance4_enabled = (in->flags & FG_ZF_MAINT4) != 0;
    return c;
}

static zerofg::Image to_image(const fg_z_img *in) {
    zerofg::Image img;
    img.image = in->image;
    img.view = in->view;
    img.layout = (VkImageLayout)in->layout;
    img.format = (VkFormat)in->format;
    img.width = in->width;
    img.height = in->height;
    img.usage = (VkImageUsageFlags)in->usage;
    img.tiling = VK_IMAGE_TILING_OPTIMAL;
    img.create_flags = 0;
    img.view_type = VK_IMAGE_VIEW_TYPE_2D;
    img.creation_facts_known = true;
    img.active_rect = {};
    img.sequence = in->sequence;
    return img;
}

void *fg_z_create(const fg_z_create_t *in, int *status) {
    if (status) *status = (int)zerofg::Status::kInvalidArgument;
    if (!in) return nullptr;
    zerofg::CreateInfo ci;
    ci.vulkan.instance = in->instance;
    ci.vulkan.physical_device = in->physical_device;
    ci.vulkan.device = in->device;
    ci.vulkan.get_instance_proc_addr = in->get_instance_proc_addr;
    ci.vulkan.allocator = nullptr;
    ci.vulkan.pipeline_cache = in->pipeline_cache;
    ci.mode = in->mode == FG_ZF_MODE_ZERO ? zerofg::Mode::kZero : zerofg::Mode::kReallyZero;
    ci.backend = in->backend == FG_ZF_BACKEND_COMPAT ? zerofg::Backend::kCompat
              : in->backend == FG_ZF_BACKEND_MODERN ? zerofg::Backend::kModern
              : zerofg::Backend::kAuto;
    ci.capabilities = make_caps(in);
    ci.frame_context_count = in->frame_context_count;
    ci.zero_options = in->zero_options;
    ci.df_options = in->df_options;

    zerofg::Status st = zerofg::Status::kSuccess;
    std::unique_ptr<zerofg::Interpolator> it = zerofg::Interpolator::Create(ci, &st);
    if (!it && in->backend == FG_ZF_BACKEND_AUTO) {
        // The fast (Modern) forms first; the golden Compat forms when the driver refused them.
        ci.backend = zerofg::Backend::kCompat;
        zerofg::Status st2 = zerofg::Status::kSuccess;
        it = zerofg::Interpolator::Create(ci, &st2);
        if (it) st = st2;
        else if (st == zerofg::Status::kSuccess) st = st2;
    }
    if (status) *status = (int)st;
    return it.release();
}

int fg_z_resize(void *h, uint32_t width, uint32_t height, uint32_t in_format, uint32_t out_format) {
    auto *it = static_cast<zerofg::Interpolator *>(h);
    if (!it) return (int)zerofg::Status::kInvalidArgument;
    return (int)it->Resize(width, height, (VkFormat)in_format, (VkFormat)out_format);
}

int fg_z_interpolate(void *h, VkCommandBuffer cb, uint32_t context, const fg_z_img *previous, const fg_z_img *current, float phase,
                     const fg_z_img *output) {
    auto *it = static_cast<zerofg::Interpolator *>(h);
    if (!it || !previous || !current || !output) return (int)zerofg::Status::kInvalidArgument;
    const zerofg::Image a = to_image(previous), b = to_image(current), o = to_image(output);
    return (int)it->Interpolate(cb, context, a, b, phase, o);
}

void fg_z_destroy(void *h) {
    delete static_cast<zerofg::Interpolator *>(h);
}
