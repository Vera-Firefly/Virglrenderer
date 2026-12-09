/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#ifndef PANTHOR_RENDERER_RESOURCE_H_
#define PANTHOR_RENDERER_RESOURCE_H_

#include "panthor_renderer.h"

bool
panthor_res_id_unused(struct panthor_context *pan_ctx, uint32_t res_id);

void *
panthor_renderer_resource_map(struct virgl_context *vctx,
                              struct virgl_resource *res, void *addr,
                              int32_t prot, int32_t flags);

void
panthor_renderer_attach_resource(struct virgl_context *vctx, struct virgl_resource *res);

enum virgl_resource_fd_type
panthor_renderer_export_opaque_handle(struct virgl_context *vctx,
                                       struct virgl_resource *res,
                                       int *out_fd);

int
panthor_renderer_get_blob(struct virgl_context *vctx, uint32_t res_id, uint64_t blob_id,
                           uint64_t blob_size, uint32_t blob_flags,
                           struct virgl_context_blob *blob);

#endif /* PANTHOR_RENDERER_RESOURCE_H_ */
