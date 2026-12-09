/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#ifndef PANTHOR_RENDERER_OBJECT_H_
#define PANTHOR_RENDERER_OBJECT_H_

#include "panthor_renderer.h"

struct panthor_object {
   struct drm_object base;
   uint32_t flags;
   uint64_t exclusive_vm_id;
};
DEFINE_CAST(drm_object, panthor_object)

struct panthor_object *
panthor_object_create(uint32_t handle, uint32_t size,
                      uint64_t exclusive_vm_id, uint32_t flags);

void panthor_renderer_free_object(struct drm_context *dctx, struct drm_object *dobj);

struct panthor_object *
panthor_object_from_blob_id(struct panthor_context *pan_ctx, uint64_t blob_id);

struct panthor_object *
panthor_get_object_from_res_id(struct panthor_context *pan_ctx, uint32_t res_id);

uint32_t
panthor_handle_from_res_id(struct panthor_context *pan_ctx, uint32_t res_id);

#endif /* PANTHOR_RENDERER_OBJECT_H_ */
