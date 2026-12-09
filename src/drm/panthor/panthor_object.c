/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#include <xf86drm.h>

#include "panthor_object.h"

struct panthor_object *
panthor_object_create(uint32_t handle, uint32_t size,
                      uint64_t exclusive_vm_id, uint32_t flags)
{
   struct panthor_object *obj = calloc(1, sizeof(*obj));
   if (!obj)
      return NULL;

   obj->base.handle = handle;
   obj->base.size = size;
   obj->exclusive_vm_id = exclusive_vm_id;
   obj->flags = flags;

   return obj;
}

void
panthor_renderer_free_object(struct drm_context *dctx, struct drm_object *dobj)
{
   drmCloseBufferHandle(dctx->fd, dobj->handle);
   free(dobj);
}

struct panthor_object *
panthor_object_from_blob_id(struct panthor_context *pan_ctx, uint64_t blob_id)
{
   struct drm_object *dobj = drm_context_retrieve_object_from_blob_id(&pan_ctx->base, blob_id);
   if (!dobj)
      return NULL;

   return to_panthor_object(dobj);
}

struct panthor_object *
panthor_get_object_from_res_id(struct panthor_context *pan_ctx, uint32_t res_id)
{
   struct drm_object *dobj = drm_context_get_object_from_res_id(&pan_ctx->base, res_id);
   if (!dobj)
      return NULL;

   return to_panthor_object(dobj);
}

uint32_t
panthor_handle_from_res_id(struct panthor_context *pan_ctx, uint32_t res_id)
{
   struct panthor_object *obj = panthor_get_object_from_res_id(pan_ctx, res_id);
   if (!obj)
      return 0;    /* zero is an invalid GEM handle */
   return obj->base.handle;
}

