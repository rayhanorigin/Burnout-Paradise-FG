// Android port, Vulkan backend: ZeroFG frame generation glue (see gfx_vk_fg.h).
// The vendored ZeroFG 1.2.2 engine (third_party/zerofg, Apache-2.0) only records temporal interpolation into a command buffer.
// The host keeps everything else: a five-image ring of snapshots in the game window texture's format captures each real
// frame, a generated picture is written to one of eight A2B10G10R10_UNORM_PACK32 output images (one per present slot, the
// engine's native output), and every generated picture is presented by present_window (gfx_vk_present.c) before the real
// frame through the normal swapchain/overlay/FSR/rotation path. Copies and interpolations are recorded into the present
// command buffers themselves on the present thread, so submission order and the per-slot present fences order every
// dependency; no extra submission or fence is added.
//
// Rings: a snapshot is last read by the frame after the one that captured it (at the minimum 2x rate, its generated
// present and so at least eight presents before the snapshot is written again by the frame five behind); a generated
// output is written and read by one present and is written again eight presents later. Every present waits its slot's
// previous fence before recording, so the previous reader/writer of either image is complete before reuse. The engine's
// internal descriptor sets are copied per frame context and advance once per Interpolate call (frame_context_count 8),
// so the same argument holds for them: the copy a record writes was last used at least eight presents ago.
//
// Settings (environment, emitted by the launcher): DM_VK_FG=off|2|3|4|auto (default off), DM_VK_FG_MODE=balanced|quality
// (default balanced), DM_VK_FG_TIER=0|1|2 (default 1), DM_VK_FG_BACKEND=auto|compat|modern, DM_VK_FG_GUARD=0 (cost guard off).
#include "gfx_vk.h"
#include "gfx_vk_fg.h"
#include "gfx_vk_fg_zerofg.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <pthread.h>

double vk_refresh_ms(void);
void vk_present_fsr_forget_src(void);

#define FG_OUT_FMT VK_FORMAT_A2B10G10R10_UNORM_PACK32
enum { FG_SNAP_N = 5, FG_OUT_N = 8 };

typedef struct { VkImage img; VkDeviceMemory mem; VkImageView view; } fg_img_t;

static int g_inited, g_env_on, g_auto, g_want_mult, g_mode, g_tier, g_backend, g_guard;
static int g_ready;
static int g_failed;                 // a setup failure for (g_fail_w, g_fail_h, g_fail_fmt); retried if the texture changes
static uint32_t g_fail_w, g_fail_h; static VkFormat g_fail_fmt;
static uint32_t g_zero_opts, g_df_opts;
static void *g_eng;
static uint32_t g_w, g_h;
static VkFormat g_in_fmt;
static fg_img_t g_snap[FG_SNAP_N], g_out[FG_OUT_N];
static vkimg_t g_out_wrap[FG_OUT_N];
static uint64_t g_seq;
static int g_chain, g_pending_valid, g_frame_failed;
static uint64_t g_pending_seq;
static int g_limit;                  // cost guard's current maximum multiplier (2..4)
static int g_slow_frames, g_fast_frames, g_fail_frames;
static double g_dt;                  // EMA of the interval between real frames (s)
static uint64_t g_last_ns;
static pthread_mutex_t g_fg_mu = PTHREAD_MUTEX_INITIALIZER;   // init/configuration only; all frame state is on the present thread

static uint64_t mono_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }

static const char *status_name(int s) {
    switch (s) {
    case 0: return "kSuccess"; case 1: return "kInvalidArgument"; case 2: return "kUnsupported"; case 3: return "kOutOfMemory"; case 4: return "kVulkanError";
    default: return "?";
    }
}

void vk_fg_init(void) {
    pthread_mutex_lock(&g_fg_mu);
    if (g_inited) { pthread_mutex_unlock(&g_fg_mu); return; }
    g_inited = 1;
    g_limit = 4;
    const char *e = getenv("DM_VK_FG");
    if (!e || !*e || !strcmp(e, "off") || !strcmp(e, "0")) { pthread_mutex_unlock(&g_fg_mu); return; }
    if (!strcmp(e, "auto") || !strcmp(e, "on") || !strcmp(e, "1")) { g_auto = 1; g_want_mult = 4; }
    else {
        int v = atoi(e);
        if (v < 2 || v > 4) { LOG("[RED] [fg] DM_VK_FG=%s: expected off, 2, 3, 4 or auto; frame generation off", e); pthread_mutex_unlock(&g_fg_mu); return; }
        g_auto = 0; g_want_mult = v;
    }
    const char *m = getenv("DM_VK_FG_MODE");
    g_mode = m && (!strcmp(m, "quality") || !strcmp(m, "zero")) ? FG_ZF_MODE_ZERO : FG_ZF_MODE_REALLY_ZERO;
    const char *t = getenv("DM_VK_FG_TIER");
    g_tier = t && *t ? atoi(t) : 1;
    if (g_tier < 0) g_tier = 0;
    if (g_tier > 2) g_tier = 2;
    if (g_mode == FG_ZF_MODE_ZERO) {   // ZeroOption: kZeroLight=1, kZeroQuarterBase=2
        g_zero_opts = g_tier == 0 ? 0u : g_tier == 1 ? 1u : 3u;
        g_df_opts = 0;
    } else {                           // DfOption: kDfPlainColour=1, kDfCoarseFlow=2, kDfTwoSteps=4, kDfNoHalo=8, kDfFast=16
        g_zero_opts = 0;
        g_df_opts = g_tier == 0 ? 0u : g_tier == 1 ? 7u : 16u;
    }
    const char *b = getenv("DM_VK_FG_BACKEND");
    g_backend = b && !strcmp(b, "compat") ? FG_ZF_BACKEND_COMPAT : b && !strcmp(b, "modern") ? FG_ZF_BACKEND_MODERN : FG_ZF_BACKEND_AUTO;
    const char *gd = getenv("DM_VK_FG_GUARD");
    g_guard = !(gd && !atoi(gd));
    g_env_on = 1;
    LOG("[fg] requested: %s, %s engine, tier %d, backend %s", g_auto ? "auto" : (g_want_mult == 2 ? "2x" : g_want_mult == 3 ? "3x" : "4x"),
        g_mode == FG_ZF_MODE_ZERO ? "quality (Zero)" : "balanced (ReallyZero)", g_tier,
        g_backend == FG_ZF_BACKEND_COMPAT ? "compat" : g_backend == FG_ZF_BACKEND_MODERN ? "modern" : "auto");
    pthread_mutex_unlock(&g_fg_mu);
}

int vk_fg_on(void) { return g_env_on; }

void vk_fg_break_chain(void) {
    g_chain = 0;
    g_pending_valid = 0;
    g_frame_failed = 0;
    g_last_ns = 0;
    g_dt = 0;
    g_slow_frames = 0;
    g_fast_frames = 0;
}

static VkFormatFeatureFlags fmt_feats(VkFormat f) {
    if (!V.pd) return 0;
    VkFormatProperties p; memset(&p, 0, sizeof p);
    vkGetPhysicalDeviceFormatProperties(V.pd, f, &p);
    return p.optimalTilingFeatures;
}

static void drop_img(fg_img_t *i) {
    if (!i) return;
    if (i->view) vkDestroyImageView(V.dev, i->view, NULL);
    if (i->img) vkDestroyImage(V.dev, i->img, NULL);
    if (i->mem) vkFreeMemory(V.dev, i->mem, NULL);
    memset(i, 0, sizeof *i);
}
static void drop_images(void) {
    for (int i = 0; i < FG_SNAP_N; i++) drop_img(&g_snap[i]);
    for (int i = 0; i < FG_OUT_N; i++) { drop_img(&g_out[i]); memset(&g_out_wrap[i], 0, sizeof g_out_wrap[i]); }
    g_ready = 0;
}

static int make_img(fg_img_t *o, VkFormat fmt, uint32_t w, uint32_t h, VkImageUsageFlags usage) {
    memset(o, 0, sizeof *o);
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, fmt, {w, h, 1}, 1, 1, VK_SAMPLE_COUNT_1_BIT,
        VK_IMAGE_TILING_OPTIMAL, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED};
    if (vkCreateImage(V.dev, &ci, NULL, &o->img) != VK_SUCCESS) return 0;
    VkMemoryRequirements rq; memset(&rq, 0, sizeof rq); vkGetImageMemoryRequirements(V.dev, o->img, &rq);
    uint32_t mt = vk_mem_type(rq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    if (mt == UINT32_MAX) mt = vk_mem_type(rq.memoryTypeBits, 0, 0);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, rq.size, mt};
    if (mt == UINT32_MAX || vkAllocateMemory(V.dev, &ai, NULL, &o->mem) != VK_SUCCESS) { drop_img(o); return 0; }
    if (vkBindImageMemory(V.dev, o->img, o->mem, 0) != VK_SUCCESS) { drop_img(o); return 0; }
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, o->img, VK_IMAGE_VIEW_TYPE_2D, fmt, {0}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (vkCreateImageView(V.dev, &vi, NULL, &o->view) != VK_SUCCESS) { drop_img(o); return 0; }
    return 1;
}

static void fail_mark(const vkimg_t *im) { g_failed = 1; g_fail_w = im->w; g_fail_h = im->h; g_fail_fmt = (VkFormat)im->fmt; }

static void fg_shutdown(void) {   // no GPU work may be in flight when called (or this waits for it)
    if (V.dev) vkDeviceWaitIdle(V.dev);
    if (V.dev) vk_present_fsr_forget_src();   // the FSR source cache holds views of the generated images
    drop_images();
    if (g_eng) { fg_z_destroy(g_eng); g_eng = NULL; }
    g_chain = 0; g_pending_valid = 0; g_frame_failed = 0;
}

static int fg_ensure(const vkimg_t *im) {
    if (g_ready && g_w == im->w && g_h == im->h && g_in_fmt == im->fmt) return 1;
    if (g_failed && im->w == g_fail_w && im->h == g_fail_h && (VkFormat)im->fmt == g_fail_fmt) return 0;
    if (im->w < 64 || im->h < 64 || im->w > 16384 || im->h > 16384) return 0;   // (transient: not marked failed)
    if (!V.inst || !V.pd || !V.dev) return 0;
    const VkFormat inf = (VkFormat)im->fmt;
    const VkFormatFeatureFlags need_in = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    const VkFormatFeatureFlags need_out = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT;
    const VkFormatFeatureFlags need_work = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    const VkFormatFeatureFlags need_sw = VK_FORMAT_FEATURE_BLIT_DST_BIT;
    const VkFormat swf = (inf == VK_FORMAT_R8G8B8A8_SRGB || inf == VK_FORMAT_B8G8R8A8_SRGB || inf == VK_FORMAT_A8B8G8R8_SRGB_PACK32) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    VkFormatFeatureFlags f_in = fmt_feats(inf), f_out = fmt_feats(FG_OUT_FMT), f_sw = fmt_feats(swf);
    VkFormatFeatureFlags f_rgba = fmt_feats(VK_FORMAT_R8G8B8A8_UNORM), f_r16 = fmt_feats(VK_FORMAT_R16_SFLOAT), f_rgba16 = fmt_feats(VK_FORMAT_R16G16B16A16_SFLOAT);
    int ok_in = (f_in & need_in) == need_in, ok_out = (f_out & need_out) == need_out, ok_sw = (f_sw & need_sw) == need_sw;
    int ok_work = (f_rgba & need_work) == need_work && V.has_ss_ext && V.props.apiVersion >= VK_API_VERSION_1_1;
    if (g_mode != FG_ZF_MODE_ZERO) ok_work = ok_work && (f_r16 & need_work) == need_work && (f_rgba16 & need_work) == need_work;
    if (!ok_in || !ok_out || !ok_sw || !ok_work) {
        LOG("[RED] [fg] device formats: input %d %s, A2B10G10R10 storage/sampled/linear/blit-src %s, swapchain %d blit-dst %s, engine working formats %s (extended storage image formats %s, Vulkan %u.%u); frame generation off",
            (int)inf, ok_in ? "ok" : "lacks sampled/linear", ok_out ? "ok" : "lacks storage/sampled/linear/blit",
            (int)swf, ok_sw ? "ok" : "lacks blit-dst", ok_work ? "ok" : "lacks storage/sampled/linear",
            V.has_ss_ext ? "yes" : "no", VK_API_VERSION_MAJOR(V.props.apiVersion), VK_API_VERSION_MINOR(V.props.apiVersion));
        fail_mark(im); return 0;
    }
    // A resize or retry replaces images and (possibly) the engine's working resources: nothing may still be in flight.
    vkDeviceWaitIdle(V.dev);
    if (g_ready) { vk_present_fsr_forget_src(); drop_images(); }   // forget FSR source views before their images go
    if (!g_eng) {
        fg_z_create_t ci; memset(&ci, 0, sizeof ci);
        ci.instance = V.inst; ci.physical_device = V.pd; ci.device = V.dev;
        ci.get_instance_proc_addr = vk_inst_proc(); ci.pipeline_cache = V.pcache;
        ci.effective_api_version = V.props.apiVersion;
        if (V.has_ss_ext) ci.flags |= FG_ZF_STORAGE_EXT;
        if (V.has_f16) ci.flags |= FG_ZF_FLOAT16;
        if (V.has_i8) ci.flags |= FG_ZF_INT8;
        if (V.has_i16) ci.flags |= FG_ZF_INT16;
        if (V.has_store16) ci.flags |= FG_ZF_STORAGE16;
        if (V.has_sg_ctl) ci.flags |= FG_ZF_SUBGROUP_SIZE_CONTROL;
        if (V.has_maint4) ci.flags |= FG_ZF_MAINT4;
        // synchronization2 is left off: the engine's Vulkan 1.1 legacy barrier translation is always valid.
        ci.subgroup_size = V.sg_size; ci.subgroup_min = V.sg_min; ci.subgroup_max = V.sg_max; ci.max_workgroup_subgroups = V.sg_maxwgs;
        ci.subgroup_stages = V.sg_stages; ci.subgroup_ops = V.sg_ops;
        ci.mode = (uint32_t)g_mode; ci.backend = (uint32_t)g_backend; ci.frame_context_count = 8;
        ci.zero_options = g_zero_opts; ci.df_options = g_df_opts;
        int st = 0;
        g_eng = fg_z_create(&ci, &st);
        if (!g_eng) {
            LOG("[RED] [fg] ZeroFG create failed (status %d %s); frame generation off", st, status_name(st));
            fail_mark(im); return 0;
        }
    }
    int made = 1;
    for (int i = 0; made && i < FG_SNAP_N; i++)
        made = make_img(&g_snap[i], inf, im->w, im->h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
    for (int i = 0; made && i < FG_OUT_N; i++)
        made = make_img(&g_out[i], FG_OUT_FMT, im->w, im->h, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    if (!made) {
        drop_images();
        LOG("[RED] [fg] snapshot/generated images (%ux%u) could not be created; frame generation off", im->w, im->h);
        fail_mark(im); return 0;
    }
    int st = fg_z_resize(g_eng, im->w, im->h, (uint32_t)inf, (uint32_t)FG_OUT_FMT);
    if (st != 0) {
        drop_images();
        fg_z_destroy(g_eng); g_eng = NULL;
        LOG("[RED] [fg] ZeroFG Resize %ux%u (%d -> %d) failed (status %d %s); frame generation off", im->w, im->h, (int)inf, (int)FG_OUT_FMT, st, status_name(st));
        fail_mark(im); return 0;
    }
    g_w = im->w; g_h = im->h; g_in_fmt = inf; g_ready = 1; g_failed = 0;
    g_chain = 0; g_seq = 0; g_pending_valid = 0; g_frame_failed = 0;
    LOG("[fg] ZeroFG ready: %ux%u, input format %d -> A2B10G10R10_UNORM_PACK32, %s engine, %s backend, tier %d, 8 frame contexts, %d snapshots + %d outputs",
        im->w, im->h, (int)inf, g_mode == FG_ZF_MODE_ZERO ? "Zero (quality)" : "ReallyZero (balanced)",
        g_backend == FG_ZF_BACKEND_COMPAT ? "compat" : g_backend == FG_ZF_BACKEND_MODERN ? "modern" : "auto", g_tier, FG_SNAP_N, FG_OUT_N);
    return 1;
}

static void guard_update(double period) {
    if (!g_guard || !(period > 0) || !(g_dt > 0)) return;
    double r = g_dt / period;
    if (g_limit > 2) {
        if (r > 1.35) {
            if (++g_slow_frames >= 30) {
                g_limit--; g_slow_frames = 0;
                LOG("[fg] cost guard: frames take %.1f ms against the %.1f ms period at %ux; lowering to %ux",
                    g_dt * 1e3, period * 1e3, g_limit + 1, g_limit);
            }
        } else g_slow_frames = 0;
    } else if (r > 1.6) {
        if (++g_slow_frames >= 90) {
            g_slow_frames = 0; g_failed = 0;
            LOG("[RED] [fg] cost guard: frames take %.1f ms against the %.1f ms period even at 2x; frame generation off", g_dt * 1e3, period * 1e3);
            g_env_on = 0;
            return;
        }
    } else g_slow_frames = 0;
    if (g_limit < 4 && g_auto && r < 1.12) {
        if (++g_fast_frames >= 180) { g_limit++; g_fast_frames = 0; g_slow_frames = 0; }
    } else if (r >= 1.12 || !g_auto) g_fast_frames = 0;
}

static int fg_mult(double period) {
    double base = g_dt > 0 ? g_dt : period;
    if (base > period * 1.5) base = period * 1.5;   // don't let a throttled game justify more generated frames
    double ref = vk_refresh_ms() / 1000.0;
    int m;
    if (g_auto) {
        m = 2;
        if (ref > 0 && period > 0) {
            m = (int)floor(base / ref * 1.02);
            if (m < 2) m = 2;
            if (m > 4) m = 4;
        }
    } else {
        m = g_want_mult;
        if (ref > 0 && period > 0) {
            int cap = (int)floor(base / ref * 1.02);
            if (cap < 1) cap = 1;
            if (m > cap) m = cap;
        }
    }
    if (m > g_limit) m = g_limit;
    return m;
}

static void fill_capture(fg_rec_t *r, const vkimg_t *im, int slot) {
    memset(r, 0, sizeof *r);
    r->capture = 1;
    r->cap_src = im->img;
    r->cap_dst = g_snap[slot].img;
    r->cap_src_layout = (VkImageLayout)im->layout;
    r->cap_fmt = (VkFormat)im->fmt;
    r->cap_w = im->w;
    r->cap_h = im->h;
}

int vk_fg_plan_frame(const vkimg_t *im, double period, fg_plan_t *plan) {
    vk_fg_init();
    if (!plan) return 0;
    memset(plan, 0, sizeof *plan);
    if (!g_env_on || !im || !im->img || !(period > 0)) return 0;
    if ((VkImageLayout)im->layout != VK_IMAGE_LAYOUT_GENERAL) return 0;
    if (g_failed && im->w == g_fail_w && im->h == g_fail_h && (VkFormat)im->fmt == g_fail_fmt) return 0;
    uint64_t now = mono_ns();
    if (g_last_ns && now > g_last_ns && now - g_last_ns < 1000000000ull) {
        double dt = (now - g_last_ns) / 1e9;
        g_dt = g_dt > 0 ? g_dt * 0.9 + dt * 0.1 : dt;
    }
    g_last_ns = now;
    guard_update(period);
    if (!g_env_on) { fg_shutdown(); return 0; }
    if (!fg_ensure(im)) return 0;
    int m = fg_mult(period);
    if (m < 1) m = 1;
    uint64_t next = g_seq + 1;
    int prev_slot = (int)(g_seq % FG_SNAP_N), cur_slot = (int)(next % FG_SNAP_N);
    int n = (m >= 2 && g_chain) ? m - 1 : 0;
    if (n > 3) n = 3;
    if (n > 0 && n > m - 1) n = m - 1;
    plan->ngen = n;
    plan->sub_period = period / (double)(n + 1);
    g_frame_failed = 0;
    if (n > 0) {
        plan->real_capture = 0;
        for (int i = 0; i < n; i++) {
            fg_rec_t *r = &plan->gen[i];
            r->have_interp = 1;
            r->fallback = im;
            r->hint_fmt = (VkFormat)im->fmt;
            r->in_fmt = (VkFormat)im->fmt; r->out_fmt = (VkFormat)FG_OUT_FMT;
            r->w = im->w; r->h = im->h;
            r->prev_seq = g_seq; r->cur_seq = next;
            r->phase = (float)(i + 1) / (float)m;
            r->prev_img = g_snap[prev_slot].img; r->prev_view = g_snap[prev_slot].view;
            r->cur_img = g_snap[cur_slot].img; r->cur_view = g_snap[cur_slot].view;
            if (i == 0) fill_capture(r, im, cur_slot);
        }
    } else {
        plan->real_capture = 1;
        fg_rec_t *r = &plan->real;
        fill_capture(r, im, cur_slot);
        r->have_interp = 0;
        r->fallback = im;
        r->hint_fmt = (VkFormat)im->fmt;
        r->in_fmt = (VkFormat)im->fmt; r->out_fmt = (VkFormat)FG_OUT_FMT;
        r->w = im->w; r->h = im->h;
        r->prev_seq = 0; r->cur_seq = next;
    }
    g_pending_valid = 1; g_pending_seq = next;
    return 1;
}

void vk_fg_frame_done(int captured) {
    if (!g_pending_valid) return;
    if (captured) { g_seq = g_pending_seq; g_chain = g_frame_failed ? 0 : 1; }
    else g_chain = 0;
    g_pending_valid = 0;
}

static void fg_transition(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
                          VkPipelineStageFlags ss, VkPipelineStageFlags ds) {
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, src, dst, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
        img, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    vkCmdPipelineBarrier(cb, ss, ds, 0, 0, NULL, 0, NULL, 1, &b);
}

int vk_fg_record(VkCommandBuffer cb, uint32_t slot, const fg_rec_t *rec, vkimg_t *out_im) {
    if (!rec) return 1;
    if (slot >= FG_OUT_N) return rec->have_interp ? 0 : 1;
    if (rec->capture) {
        if (!g_ready || !rec->cap_dst || !rec->cap_src) { if (rec->have_interp) g_frame_failed = 1; return rec->have_interp ? 0 : 1; }
        // The snapshot is overwritten in full: discard its old contents (the previous reader is complete, see the ring note).
        fg_transition(cb, rec->cap_dst, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkImageCopy c = {{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {rec->cap_w, rec->cap_h, 1}};
        vkCmdCopyImage(cb, rec->cap_src, VK_IMAGE_LAYOUT_GENERAL, rec->cap_dst, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
        fg_transition(cb, rec->cap_dst, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT,
                      VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
    }
    if (rec->have_interp) {
        if (!g_eng || !g_ready || !rec->prev_img || !rec->cur_img || !rec->prev_view || !rec->cur_view) {
            g_frame_failed = 1; g_chain = 0; return 0;
        }
        VkImage oimg = g_out[slot].img; VkImageView oview = g_out[slot].view;
        // The output image is fully overwritten by the engine: UNDEFINED -> GENERAL discards the previous picture.
        fg_transition(cb, oimg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_SHADER_WRITE_BIT,
                      VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        uint32_t in_usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        uint32_t out_usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        fg_z_img prev = {rec->prev_img, rec->prev_view, rec->w, rec->h, (uint32_t)rec->in_fmt, in_usage, (uint32_t)VK_IMAGE_LAYOUT_GENERAL, rec->prev_seq};
        fg_z_img cur = {rec->cur_img, rec->cur_view, rec->w, rec->h, (uint32_t)rec->in_fmt, in_usage, (uint32_t)VK_IMAGE_LAYOUT_GENERAL, rec->cur_seq};
        fg_z_img out = {oimg, oview, rec->w, rec->h, (uint32_t)rec->out_fmt, out_usage, (uint32_t)VK_IMAGE_LAYOUT_GENERAL, 0};
        int st = fg_z_interpolate(g_eng, cb, 0, &prev, &cur, rec->phase, &out);
        if (st != 0) {
            if (g_fail_frames++ < 3) LOG("[RED] [fg] ZeroFG Interpolate failed (status %d %s) at phase %.3f; showing the real frame", st, status_name(st), rec->phase);
            g_frame_failed = 1; g_chain = 0;
            return 0;
        }
        g_fail_frames = 0;
        fg_transition(cb, oimg, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_SHADER_WRITE_BIT,
                      VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT,
                      VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        if (out_im) {
            vkimg_t *w = &g_out_wrap[slot];
            memset(w, 0, sizeof *w);
            w->img = oimg; w->fmt = FG_OUT_FMT; w->w = rec->w; w->h = rec->h;
            w->layout = VK_IMAGE_LAYOUT_GENERAL; w->usage = out_usage; w->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
            *out_im = *w;
        }
    }
    return 1;
}

void vk_fg_slot_waited(uint32_t slot) { (void)slot; }   // the ring/fence ordering is described at the top of this file
