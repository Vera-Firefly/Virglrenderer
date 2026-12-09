/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#ifndef PANTHOR_RENDERER_H_
#define PANTHOR_RENDERER_H_

#include "config.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "drm_context.h"
#include "drm_fence.h"
#include "drm_hw.h"

#define PANTHOR_MAX_RINGS 32
#define PANTHOR_RING_MASK (PANTHOR_MAX_RINGS - 1)

struct panthor_context {
   struct drm_context base;
   struct drm_timeline timelines[PANTHOR_MAX_RINGS];
   uint32_t out_sync;
   /* Userspace mapping of the LATEST_FLUSH_ID register page. */
   uint32_t *flush_id;
};
DEFINE_CAST(drm_context, panthor_context)

int
panthor_renderer_init_timeline(struct panthor_context *pan_ctx, uint32_t ring_idx);

int
panthor_renderer_probe(int fd, struct virgl_renderer_capset_drm *capset);

struct virgl_context *
panthor_renderer_create(int fd, size_t debug_len, const char *debug_name);

#endif /* PANTHOR_RENDERER_H_ */
