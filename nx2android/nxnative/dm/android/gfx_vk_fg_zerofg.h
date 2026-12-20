// Android port: the thin C bridge between the host's framegen glue (gfx_vk_fg.c) and the vendored ZeroFG C++ engine
// (third_party/zerofg): create, resize and one interpolation record into the host's command buffer. Origin and license: see
// third_party/zerofg/NOTICE.md (Apache-2.0).
#pragma once
#include <vulkan/vulkan.h>
#include <stdint.h>

// Capability bits of fg_z_create_t.flags.
enum {
    FG_ZF_SYNC2 = 1u << 0,            // synchronization2 feature enabled on the device (the host keeps it off: legacy barriers always work)
    FG_ZF_STORAGE_EXT = 1u << 1,      // shaderStorageImageExtendedFormats enabled
    FG_ZF_FLOAT16 = 1u << 2,          // shaderFloat16 enabled
    FG_ZF_INT8 = 1u << 3,             // shaderInt8 enabled
    FG_ZF_INT16 = 1u << 4,            // shaderInt16 enabled
    FG_ZF_STORAGE16 = 1u << 5,        // storageBuffer16BitAccess enabled
    FG_ZF_SUBGROUP_SIZE_CONTROL = 1u << 6,
    FG_ZF_COMPUTE_FULL_SUBGROUPS = 1u << 7,
    FG_ZF_MAINT4 = 1u << 8,           // maintenance4 enabled
};

// ZeroFG::Mode values (zerofg/zerofg.h): 0 = kZero (quality engine), 1 = kReallyZero (economy engine).
enum { FG_ZF_MODE_ZERO = 0, FG_ZF_MODE_REALLY_ZERO = 1 };
// ZeroFG::Backend values: 0 auto, 1 compat, 2 modern, 3 qcom.
enum { FG_ZF_BACKEND_AUTO = 0, FG_ZF_BACKEND_COMPAT = 1, FG_ZF_BACKEND_MODERN = 2 };

typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical_device;
    VkDevice device;
    PFN_vkGetInstanceProcAddr get_instance_proc_addr;
    VkPipelineCache pipeline_cache;
    uint32_t effective_api_version;   // VkPhysicalDeviceProperties::apiVersion
    uint32_t flags;                   // FG_ZF_*
    uint32_t subgroup_size, subgroup_min, subgroup_max, max_workgroup_subgroups;
    uint32_t subgroup_stages, subgroup_ops;
    uint32_t mode;                    // FG_ZF_MODE_*
    uint32_t backend;                 // FG_ZF_BACKEND_*
    uint32_t frame_context_count;     // 1..8
    uint32_t zero_options;            // zerofg::ZeroOption bits (kZero)
    uint32_t df_options;              // zerofg::DfOption bits (kReallyZero)
} fg_z_create_t;

typedef struct {
    VkImage image;
    VkImageView view;
    uint32_t width, height;
    uint32_t format;   // VkFormat
    uint32_t usage;    // VkImageUsageFlags
    uint32_t layout;   // VkImageLayout (current layout; restored by the engine)
    uint64_t sequence;
} fg_z_img;

// The C host glue (gfx_vk_fg.c) calls these entry points with C linkage; without this guard the
// C++ bridge would export mangled names and libdmhost.so would carry undefined fg_z_* symbols.
#ifdef __cplusplus
extern "C" {
#endif

// Returns an opaque zerofg::Interpolator* (NULL on failure; *status receives zerofg::Status, 0 = success).
void *fg_z_create(const fg_z_create_t *info, int *status);
int fg_z_resize(void *h, uint32_t width, uint32_t height, uint32_t in_format, uint32_t out_format);
// Records one interpolation into cb using frame context index `context` (0..frame_context_count-1).
int fg_z_interpolate(void *h, VkCommandBuffer cb, uint32_t context, const fg_z_img *previous, const fg_z_img *current, float phase,
                     const fg_z_img *output);
void fg_z_destroy(void *h);

#ifdef __cplusplus
}
#endif
