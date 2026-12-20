// Android port, Vulkan backend: ZeroFG frame generation (see gfx_vk_fg.c). The presenter's present path plans one real frame at a
// time: it copies the game's window image into a five-image snapshot ring, records ZeroFG interpolation between the last two
// snapshots into generated-frame command buffers (each of the eight presentation slots owns an A2B10G10R10 output image), and
// presents each generated picture before the real frame through the same present_window path (swapchain format, crop/fit, FSR,
// overlay, pre-rotation, pacing). Settings come from the launcher's env:
// DM_VK_FG=off|2|3|4|auto, DM_VK_FG_MODE=balanced|quality, DM_VK_FG_TIER=0|1|2, DM_VK_FG_BACKEND=auto|compat|modern,
// DM_VK_FG_GUARD=0.
#pragma once
#include "gfx_vk.h"

typedef struct fg_rec {
    int have_interp;                  // record ZeroFG Interpolate between prev and cur into the slot's output image
    const vkimg_t *fallback;          // the real image to show instead when interpolation fails (generated presents)
    VkFormat hint_fmt;                // the real frame's format: the swapchain format follows it, never the generated output's
    VkFormat in_fmt, out_fmt;
    uint32_t w, h;
    uint64_t prev_seq, cur_seq;
    float phase;
    VkImage prev_img, cur_img;
    VkImageView prev_view, cur_view;
    int capture;                      // copy cap_src into cap_dst first (the snapshot for cur_seq)
    VkImage cap_src, cap_dst;
    VkImageLayout cap_src_layout;
    VkFormat cap_fmt;
    uint32_t cap_w, cap_h;
} fg_rec_t;

typedef struct {
    int ngen;                         // generated frames to present before the real frame (0..3)
    double sub_period;                // the interval between consecutive presents (period / (ngen + 1))
    int real_capture;                 // the real frame's own present captures its picture (when ngen == 0)
    fg_rec_t real;                    // the real frame's record (capture-only, or empty when ngen > 0)
    fg_rec_t gen[3];                  // the generated frames' records, in presentation order
} fg_plan_t;

void vk_fg_init(void);                // parse DM_VK_FG* (once; called lazily)
int vk_fg_on(void);                   // the user asked for frame generation
void vk_fg_break_chain(void);         // no interpolation across a pause/redraw/reset gap
// Present thread, once per real frame (period > 0, a live window): fills plan and returns 1 when this frame captures (and,
// when possible, generates). 0 leaves plan empty (FG off or couldn't set up).
int vk_fg_plan_frame(const vkimg_t *im, double period, fg_plan_t *plan);
void vk_fg_frame_done(int captured);  // commit (capture submitted) or roll back the last plan
// Records the capture copy and/or ZeroFG interpolation into cb for one present; slot is the present slot (0..7, also the
// output image's index). Returns 1 when cb is ready to present rec's picture (out_im receives the generated output wrapper
// when have_interp), 0 when interpolation failed (the caller resets cb and presents rec->fallback).
int vk_fg_record(VkCommandBuffer cb, uint32_t slot, const fg_rec_t *rec, vkimg_t *out_im);
// The present slot's previous submission has completed (called after its fence is waited): engine descriptor-set owners
// that used it no longer need waiting for.
void vk_fg_slot_waited(uint32_t slot);
