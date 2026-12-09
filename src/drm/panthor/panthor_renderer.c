/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#include <xf86drm.h>
#include <sys/mman.h>

#include "drm_context.h"
#include "drm_fence.h"
#include "drm_util.h"
#include "drm_hw.h"

#include "panthor_renderer.h"
#include "panthor_resource.h"
#include "panthor_object.h"
#include "panthor_ccmd.h"
#include "panthor_drm.h"

int
panthor_renderer_init_timeline(struct panthor_context *pan_ctx, uint32_t ring_idx)
{
   if (ring_idx >= PANTHOR_MAX_RINGS) {
      drm_err("invalid ring_idx: %u", ring_idx);
      return -EINVAL;
   }

   struct drm_timeline *timeline = &pan_ctx->timelines[ring_idx];
   if (timeline->vctx)
      return 0;

   drm_timeline_init(timeline, &pan_ctx->base.base, "panthor-sync", ring_idx,
                     drm_context_fence_retire);

   return 0;
}

/**
 * Probe capset params.
 */
int
panthor_renderer_probe(UNUSED int fd, struct virgl_renderer_capset_drm *capset)
{
   capset->wire_format_version = 0;

   drm_dbg("Panthor vdrm loaded");

   return 0;
}

static int
panthor_renderer_submit_fence(struct virgl_context *vctx, uint32_t flags,
                               uint32_t queue_id, uint64_t fence_id)
{
   struct drm_context *dctx = to_drm_context(vctx);
   struct panthor_context *pan_ctx = to_panthor_context(dctx);
   struct drm_timeline *timeline;

   queue_id = queue_id & PANTHOR_RING_MASK;

   timeline = &pan_ctx->timelines[queue_id];

   if (!timeline->vctx || timeline->last_fence_fd < 0) {
      vctx->fence_retire(vctx, queue_id, fence_id);
      return 0;
   }

   return drm_timeline_submit_fence(timeline, flags, fence_id);
}

static void
panthor_renderer_destroy(struct virgl_context *vctx)
{
   struct drm_context *dctx = to_drm_context(vctx);
   struct panthor_context *pan_ctx = to_panthor_context(dctx);

   for (uint32_t i = 0; i < PANTHOR_MAX_RINGS; i++) {
      if (pan_ctx->timelines[i].vctx)
         drm_timeline_fini(&pan_ctx->timelines[i]);
   }

   drmSyncobjDestroy(dctx->fd, pan_ctx->out_sync);
   munmap(pan_ctx->flush_id, getpagesize());
   drm_context_deinit(dctx);
   free(pan_ctx);
}

struct virgl_context *
panthor_renderer_create(int fd, UNUSED size_t debug_len, UNUSED const char *debug_name)
{
   struct panthor_context *pan_ctx;

   pan_ctx = calloc(1, sizeof(*pan_ctx));
   if (!pan_ctx)
      return NULL;

   if (!drm_context_init(&pan_ctx->base, fd, panthor_ccmd_dispatch, panthor_ccmd_dispatch_size))
      goto ctx_init_failure;

   if (drmSyncobjCreate(fd, 0, &pan_ctx->out_sync))
      goto syncobj_failure;

   pan_ctx->flush_id = mmap(0, getpagesize(), PROT_READ, MAP_SHARED, fd,
                            DRM_PANTHOR_USER_FLUSH_ID_MMIO_OFFSET);
   if (pan_ctx->flush_id == MAP_FAILED) {
      drm_err("failed to mmap the LATEST_FLUSH_ID register (err=%d)", errno);
      goto flush_id_mmap_failure;
   }

   pan_ctx->base.base.destroy = panthor_renderer_destroy;
   pan_ctx->base.base.attach_resource = panthor_renderer_attach_resource;
   pan_ctx->base.base.export_opaque_handle = panthor_renderer_export_opaque_handle;
   pan_ctx->base.base.resource_map = panthor_renderer_resource_map;
   pan_ctx->base.base.get_blob = panthor_renderer_get_blob;
   pan_ctx->base.base.submit_fence = panthor_renderer_submit_fence;
   pan_ctx->base.base.supports_fence_sharing = true;
   pan_ctx->base.free_object = panthor_renderer_free_object;
   pan_ctx->base.ccmd_alignment = 4;

   return &pan_ctx->base.base;

flush_id_mmap_failure:
   drmSyncobjDestroy(fd, pan_ctx->out_sync);
syncobj_failure:
   drm_context_deinit(&pan_ctx->base);
ctx_init_failure:
   free(pan_ctx);
   return NULL;
}
