/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <xf86drm.h>

#include "util/macros.h"

#include "u_math.h"

#include "drm_context.h"
#include "drm_util.h"

#include "panthor_object.h"
#include "panthor_proto.h"
#include "panthor_drm.h"

#define PANTHOR_PTR_TO_VAR(type, var_name, pointer) \
         struct drm_panthor_##type var_name = \
         (struct drm_panthor_##type *) (pointer)

#define PANTHOR_CHECK_REQ(hdr, req, count, stride, type) \
   (hdr->len < sizeof(*(req))|| stride < sizeof(struct drm_panthor_##type) || \
   (uint64_t)count * stride > hdr->len - sizeof(*(req)))

static int
get_bo_handle(struct drm_context *dctx, uint32_t res_id)
{
   struct drm_object *dobj =
      drm_context_get_object_from_res_id(dctx, res_id);
   if (!dobj) {
      drm_err("invalid res_id %u", res_id);
      return 0;
   }
   return dobj->handle;
}

static int
panthor_ccmd_ioctl_simple(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct panthor_ccmd_ioctl_simple_req *req = to_panthor_ccmd_ioctl_simple_req(hdr);
   uint32_t payload_len = _IOC_SIZE(req->cmd);
   size_t req_len = size_add(sizeof(*req), payload_len);

   if (hdr->len != req_len) {
      drm_err("%u != %zu", hdr->len, req_len);
      return -EINVAL;
   }

   /* Apply a reasonable upper bound on ioctl size: */
   if (payload_len > 128) {
      drm_err("invalid ioctl payload length: %u", payload_len);
      return -EINVAL;
   }

   struct panthor_ccmd_ioctl_simple_rsp *rsp;
   size_t rsp_len = sizeof(*rsp);

   if (req->cmd & IOC_OUT)
      rsp_len = size_add(rsp_len, payload_len);

   rsp = drm_context_rsp(dctx, hdr, rsp_len);
   if (!rsp)
      return -ENOMEM;

   /* Whitelist of supported ioctls: */
   switch (req->cmd) {
      case DRM_IOCTL_PANTHOR_BO_MMAP_OFFSET: {
         PANTHOR_PTR_TO_VAR(bo_query_info, *offset, req->payload);
         int handle = get_bo_handle(dctx, offset->handle);
         if (!handle) {
            rsp->ret = EINVAL;
            return 0;
         }

         offset->handle = handle;
         break;
      }
      case DRM_IOCTL_PANTHOR_BO_QUERY_INFO: {
         PANTHOR_PTR_TO_VAR(bo_query_info, *info, req->payload);
         int handle = get_bo_handle(dctx, info->handle);
         if (!handle) {
            rsp->ret = EINVAL;
            return 0;
         }

         info->handle = handle;
         break;
      }
      case DRM_IOCTL_PANTHOR_VM_GET_STATE:
      case DRM_IOCTL_PANTHOR_VM_CREATE:
      case DRM_IOCTL_PANTHOR_VM_DESTROY:
      case DRM_IOCTL_PANTHOR_GROUP_DESTROY:
      case DRM_IOCTL_PANTHOR_GROUP_GET_STATE:
      case DRM_IOCTL_PANTHOR_TILER_HEAP_DESTROY:
      case DRM_IOCTL_PANTHOR_TILER_HEAP_CREATE:
      case DRM_IOCTL_PANTHOR_SET_USER_MMIO_OFFSET:
         break;
      case DRM_IOCTL_PANTHOR_BO_SET_LABEL:
      case DRM_IOCTL_PANTHOR_BO_SYNC:
      case DRM_IOCTL_PANTHOR_DEV_QUERY:
      case DRM_IOCTL_PANTHOR_VM_BIND:
      case DRM_IOCTL_PANTHOR_GROUP_CREATE:
      case DRM_IOCTL_PANTHOR_GROUP_SUBMIT:
      default:
         drm_err("unsupported simple ioctl: 0x%" PRIx64, req->cmd);
         rsp->ret = -EINVAL;
         return 0;
   }

   rsp->ret = drmIoctl(dctx->fd, req->cmd, req->payload);

   if (req->cmd & IOC_OUT)
      memcpy(rsp->payload, req->payload, payload_len);

   return 0;
}

static int
panthor_take_in_sync(struct drm_context *dctx, uint32_t *in_sync)
{
   int ret, in_fence_fd;

   *in_sync = 0;
   in_fence_fd = virgl_context_take_in_fence_fd(&dctx->base);
   if (in_fence_fd < 0)
      return 0;

   ret = drmSyncobjCreate(dctx->fd, 0, in_sync);
   if (ret)
      return ret;

   ret = drmSyncobjImportSyncFile(dctx->fd, *in_sync, in_fence_fd);
   if (ret)
      return ret;

   close(in_fence_fd);
   return 0;
}

static inline void
panthor_make_sync_ops(struct drm_panthor_sync_op sync_ops[2], uint32_t out_sync,
                      uint32_t in_sync)
{
   sync_ops[0] = (struct drm_panthor_sync_op) {
      .handle = out_sync,
      .flags = DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_SYNCOBJ | DRM_PANTHOR_SYNC_OP_SIGNAL,
   };
   sync_ops[1] = (struct drm_panthor_sync_op) {
      .handle = in_sync,
      .flags = DRM_PANTHOR_SYNC_OP_HANDLE_TYPE_SYNCOBJ | DRM_PANTHOR_SYNC_OP_WAIT,
   };
}

static inline size_t
get_dev_query_payload_size(struct panthor_ccmd_dev_query_req *req)
{
   if (!req->size)
      return sizeof(uint32_t);
   else
      return MIN2(req->size, (1 << 14)); // 16KB. Reasonable, right?
}

static inline size_t
dev_query_rsp_size(size_t payload_size)
{
   size_t size = sizeof(struct panthor_ccmd_dev_query_rsp) + payload_size;
   return align(size, 8);
}

static int
panthor_ccmd_dev_query(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct panthor_ccmd_dev_query_req *req = to_panthor_ccmd_dev_query_req(hdr);
   size_t payload_size = get_dev_query_payload_size(req);
   size_t rsp_size = dev_query_rsp_size(payload_size);

   struct panthor_ccmd_dev_query_rsp *rsp = drm_context_rsp(dctx, hdr, rsp_size);
   if (!rsp)
      return -ENOMEM;

   struct drm_panthor_dev_query query = {
      .type = req->type,
      .size = payload_size,
      .pointer = req->size ? (__u64) &rsp->payload : (__u64) NULL
   };

   rsp->ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_DEV_QUERY, &query);
   rsp->payload_size = payload_size;

   if (!req->size)
      memcpy(rsp->payload, &query.size, sizeof(uint32_t));

   return 0;
}

static int
panthor_ccmd_vm_bind_async(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   /* Extract and validate fixed header */
   struct panthor_ccmd_vm_bind_req *req = to_panthor_ccmd_vm_bind_req(hdr);
   struct panthor_ccmd_vm_bind_rsp *rsp = drm_context_rsp(dctx, hdr, sizeof(*rsp));
   struct panthor_context *pan_ctx = to_panthor_context(dctx);
   int out_sync_fd, ret;
   uint32_t in_sync = 0;

   if (!rsp)
      return -ENOMEM;

   if (!req->ops_count) {
      /* Nothing to do */
      rsp->ret = 0;
      return 0;
   }

   if (PANTHOR_CHECK_REQ(hdr, req, req->ops_count, req->ops_stride, vm_bind_op)) {
      drm_err("invalid group_submit payload");
      return -EINVAL;
   }

   drm_dbg("vm_bind: vm_id=%u, flags=0x%X, ops_count=%u, ops_stride=%u, "
           "payload_size=%lu", req->vm_id, req->flags, req->ops_count,
           req->ops_stride, hdr->len - sizeof(*req));

   ret = panthor_renderer_init_timeline(pan_ctx, 0);
   if (ret)
      return ret;

   /* Calculate payload section offsets */
   uint8_t *ops_data = req->payload;
   struct drm_panthor_vm_bind vm_bind = {
      .vm_id = req->vm_id,
      .flags = req->flags,
      .ops = (struct drm_panthor_obj_array) {
         .array = (__u64) ops_data,
         .count = req->ops_count,
         .stride = req->ops_stride,
      },
   };

   ret = panthor_take_in_sync(dctx, &in_sync);
   if (ret)
      return ret;

   struct drm_panthor_sync_op sync_ops[2];
   panthor_make_sync_ops(sync_ops, pan_ctx->out_sync, in_sync);

   for (uint32_t i = 0; i < req->ops_count; i++) {
      /* Read op at stride offset (not sizeof!) */
      PANTHOR_PTR_TO_VAR(vm_bind_op, *op, ops_data + i * req->ops_stride);

      /* Convert bo_handle (res_id) to kernel handle */
      if (op->bo_handle) {
         if (!(op->bo_handle = get_bo_handle(dctx, op->bo_handle))) {
            goto return_error;
         }
      }

      op->syncs = (struct drm_panthor_obj_array) {
         .stride = sizeof(struct drm_panthor_sync_op),
         .count = in_sync ? 2 : 1,
         .array = (__u64)sync_ops
      };

      drm_dbg("    op[%u]: va=0x%llx, size=0x%llx, flags=0x%x, bo_handle=%u, syncs_count=%u",
              i, op->va, op->size, op->flags, op->bo_handle, op->syncs.count);
   }

   rsp->ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_VM_BIND, &vm_bind);
   if (rsp->ret) {
      drm_err("DRM_IOCTL_PANTHOR_VM_BIND failed: %d %s", errno, strerror(errno));
      return 0;
   }

   ret = drmSyncobjExportSyncFile(dctx->fd, pan_ctx->out_sync, &out_sync_fd);
   if (ret) {
      drm_err("drmSyncobjExportSyncFile failed: %d %s",errno, strerror(errno));
      return 0;
   }

   drm_timeline_set_last_fence_fd(&pan_ctx->timelines[0], out_sync_fd);

   return 0;

return_error:
   rsp->ret = -1;
   return 0;
}

static int
panthor_ccmd_vm_bind(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   /* Extract and validate fixed header */
   struct panthor_ccmd_vm_bind_req *req = to_panthor_ccmd_vm_bind_req(hdr);
   struct panthor_ccmd_vm_bind_rsp *rsp = drm_context_rsp(dctx, hdr, sizeof(*rsp));
   if (!rsp)
      return -ENOMEM;

   if (!req->ops_count) {
      /* Nothing to do */
      rsp->ret = 0;
      return 0;
   }

   uint32_t payload_size = hdr->len - sizeof(*req);
   if (PANTHOR_CHECK_REQ(hdr, req, req->ops_count, req->ops_stride, vm_bind_op)) {
      drm_err("invalid group_submit payload");
      return -EINVAL;
   }

   drm_dbg("vm_bind: vm_id=%u, flags=0x%X, ops_count=%u, ops_stride=%u, "
           "payload_size=%u", req->vm_id, req->flags, req->ops_count,
           req->ops_stride, payload_size);

   uint8_t *ops_data = req->payload;
   struct drm_panthor_vm_bind vm_bind = {
      .vm_id = req->vm_id,
      .flags = req->flags,
      .ops = (struct drm_panthor_obj_array) {
         .array = (__u64) ops_data,
         .count = req->ops_count,
         .stride = req->ops_stride,
      },
   };

   for (uint32_t i = 0; i < req->ops_count; i++) {
      /* Read op at stride offset (not sizeof!) */
      PANTHOR_PTR_TO_VAR(vm_bind_op, *op, ops_data + i * req->ops_stride);

      /* Convert bo_handle (res_id) to kernel handle */
      if (op->bo_handle) {
         if (!(op->bo_handle = get_bo_handle(dctx, op->bo_handle))) {
            goto return_error;
         }
      }

      if (op->syncs.count) {
         drm_err("vm_bind sync path does not accept syncs (op[%u] count=%u)",
                 i, op->syncs.count);
         goto return_error;
      }

      drm_dbg("    op[%u]: va=0x%llx, size=0x%llx, flags=0x%x, bo_handle=%u, syncs_count=%u",
              i, op->va, op->size, op->flags, op->bo_handle, op->syncs.count);
   }

   rsp->ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_VM_BIND, &vm_bind);

   if (rsp->ret)
      drm_err("DRM_IOCTL_PANTHOR_VM_BIND failed: %d %s", errno, strerror(errno));

   return 0;

return_error:
   rsp->ret = -1;
   return 0;
}

static int
panthor_ccmd_bo_create(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct panthor_ccmd_bo_create_req *req = to_panthor_ccmd_bo_create_req(hdr);
   struct panthor_object *pan_obj = NULL;
   struct drm_panthor_bo_create bo_create = {
      .size = req->size,
      .flags = req->flags,
      .exclusive_vm_id = req->exclusive_vm_id
   };

   if (!drm_context_blob_id_valid(dctx, req->blob_id)) {
      drm_err("Invalid blob_id %u", req->blob_id);
      return -EINVAL;
   }

   drm_dbg("size=%lu, exclusive_vm_id=%u, flags=0x%X",
            req->size, req->exclusive_vm_id, req->flags);

   int ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_BO_CREATE, &bo_create);
   if (ret) {
      drm_err("DRM_IOCTL_PANTHOR_BO_CREATE failed: %d %s", errno, strerror(errno));
      return 0;
   }

   pan_obj = panthor_object_create(bo_create.handle, req->size,
                                   bo_create.exclusive_vm_id, req->flags);
   if (!pan_obj)
      return -ENOMEM;

   drm_context_object_set_blob_id(dctx, &pan_obj->base, req->blob_id);

   drm_dbg("obj=%p, blob_id=%u, handle=%u",
            (void*)pan_obj, pan_obj->base.blob_id, pan_obj->base.handle);

   return 0;
}

static int
panthor_ccmd_group_create(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct drm_panthor_group_create group_create;
   struct panthor_ccmd_group_create_req *req;
   struct panthor_ccmd_group_create_rsp *rsp;

   req = to_panthor_ccmd_group_create_req(hdr);
   rsp = drm_context_rsp(dctx, hdr, sizeof(*rsp));
   if (!rsp)
      return -ENOMEM;

   group_create = (struct drm_panthor_group_create) {
      .max_compute_cores = req->max_compute_cores,
      .max_fragment_cores = req->max_fragment_cores,
      .max_tiler_cores = req->max_tiler_cores,
      .priority = req->priority,
      .compute_core_mask = req->compute_core_mask,
      .fragment_core_mask = req->fragment_core_mask,
      .tiler_core_mask = req->tiler_core_mask,
      .vm_id = req->vm_id,
      .queues = (struct drm_panthor_obj_array) {
         .array = (__u64) req->queues,
         .count = req->queue_count,
         .stride = req->queue_stride,
      },
   };

   drm_dbg("group_create: max_compute_cores=%d, max_fragment_cores=%d, max_tiler_cores=%d, priority=%d"
           ", compute_core_mask=%lu, fragment_core_mask=%lu, tiler_core_mask=%lu, vm_id=%d",
            req->max_compute_cores, req->max_fragment_cores, req->max_tiler_cores,
            req->priority, req->compute_core_mask, req->fragment_core_mask,
            req->tiler_core_mask, req->vm_id);

   PANTHOR_PTR_TO_VAR(queue_create, *group, group_create.queues.array);
   for (size_t i = 0; i < group_create.queues.count; i++)
      drm_dbg("    queue[%ld]: priority=%u, ringbuf_size=0x%X",
               i, group[i].priority, group[i].ringbuf_size);

   rsp->ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_GROUP_CREATE, &group_create);
   rsp->group_handle = group_create.group_handle;

   if (rsp->ret)
      drm_err("DRM_IOCTL_PANTHOR_GROUP_CREATE failed: %d %s", errno, strerror(errno));

   return 0;
}

static int
panthor_ccmd_group_submit(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct panthor_ccmd_group_submit_req *req = to_panthor_ccmd_group_submit_req(hdr);
   struct panthor_context *pan_ctx = to_panthor_context(dctx);
   uint32_t queue_idx, in_sync = 0;
   int ret, out_sync_fd;

   if (!req->queues_count)
      return 0;

   if (PANTHOR_CHECK_REQ(hdr, req, req->queues_count, req->queues_stride,
                         queue_submit)) {
      drm_err("invalid group_submit payload");
      return -EINVAL;
   }

   PANTHOR_PTR_TO_VAR(queue_submit, *first_queue, req->payload);
   queue_idx = first_queue->queue_index;
   queue_idx = queue_idx == PANTHOR_MAX_RINGS ? 1 : queue_idx + 1;

   ret = panthor_renderer_init_timeline(pan_ctx, queue_idx);
   if (ret)
      return ret;

   ret = panthor_take_in_sync(dctx, &in_sync);
   if (ret)
      return ret;

   struct drm_panthor_group_submit group_submit = {
      .group_handle = req->group_handle,
      .queue_submits = (struct drm_panthor_obj_array) {
         .array = (__u64) req->payload,
         .stride = req->queues_stride,
         .count = req->queues_count,
      }
   };

   drm_dbg("group_handle=%u, queues_count=%u, queues_stride=%u",
           group_submit.group_handle, req->queues_count, req->queues_stride);

   struct drm_panthor_sync_op sync_ops[2];
   panthor_make_sync_ops(sync_ops, pan_ctx->out_sync, in_sync);

   for (size_t i = 0; i < req->queues_count; i++) {
      PANTHOR_PTR_TO_VAR(queue_submit, *queue,
                         req->payload + i * req->queues_stride);

      if (queue->queue_index != first_queue->queue_index) {
         drm_err("group_submit queues must share a queue index");
         return -EINVAL;
      }

      queue->latest_flush = *(pan_ctx->flush_id);
      queue->syncs = (struct drm_panthor_obj_array) {
         .stride = sizeof(struct drm_panthor_sync_op),
         .count = in_sync ? 2 : 1,
         .array = (__u64)sync_ops
      };
      drm_dbg("   queue[%lu]: queue_index=%u, latest_flush=%u, stream_addr=%llu,"
              " stream_size=%u, sync_count=%d",
              i, queue->queue_index, queue->latest_flush, queue->stream_addr,
              queue->stream_size, queue->syncs.count);
   }

   ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_GROUP_SUBMIT, &group_submit);
   if (ret) {
      drm_err("DRM_IOCTL_PANTHOR_GROUP_SUBMIT failed: %d %s", errno, strerror(errno));
      return 0;
   }

   ret = drmSyncobjExportSyncFile(dctx->fd, pan_ctx->out_sync, &out_sync_fd);
   if (ret) {
      drm_err("drmSyncobjExportSyncFile failed: %d %s",errno, strerror(errno));
      return 0;
   }

   drm_timeline_set_last_fence_fd(&pan_ctx->timelines[queue_idx], out_sync_fd);

   return 0;
}

static int
panthor_ccmd_bo_set_label(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct panthor_ccmd_bo_set_label_req *req = to_panthor_ccmd_bo_set_label_req(hdr);

   int handle = get_bo_handle(dctx, req->res_id);
   if (!handle)
      return 0;

   struct drm_panthor_bo_set_label bo_set_label = {
      .handle = handle,
      .label = (__u64)req->label
   };
   drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_BO_SET_LABEL, &bo_set_label);

   return 0;
}

static int
panthor_ccmd_bo_sync(struct drm_context *dctx, struct vdrm_ccmd_req *hdr)
{
   struct panthor_ccmd_bo_sync_req *req = to_panthor_ccmd_bo_sync_req(hdr);
   struct panthor_ccmd_bo_sync_rsp *rsp = drm_context_rsp(dctx, hdr, sizeof(*rsp));
   if (!rsp)
      return -ENOMEM;

   if (!req->ops_count)
      return 0;

   if (PANTHOR_CHECK_REQ(hdr, req, req->ops_count, req->ops_stride, bo_sync_op)) {
      drm_err("invalid bo_sync payload");
      return -EINVAL;
   }

   // Getting the handles from the res_id(s) and replacing them inplace.
   for (size_t i = 0; i < req->ops_count; i++) {
      struct drm_panthor_bo_sync_op *op = &req->ops[i];
      if (!(op->handle = get_bo_handle(dctx, op->handle))) {
         rsp->ret = -1;
         return 0;
      }
   }

   struct drm_panthor_bo_sync bo_sync = {
      .ops = {
         .count = req->ops_count,
         .stride = req->ops_stride,
         .array = (__u64)req->ops
      }
   };

   rsp->ret = drmIoctl(dctx->fd, DRM_IOCTL_PANTHOR_BO_SYNC, &bo_sync);

   return 0;
}

const struct drm_ccmd panthor_ccmd_dispatch[] = {
#define HANDLER(N, n)                                                                    \
   [PANTHOR_CCMD_##N] = {#N, panthor_ccmd_##n, sizeof(struct panthor_ccmd_##n##_req)}
#define panthor_ccmd_vm_bind_async_req panthor_ccmd_vm_bind_req
   HANDLER(IOCTL_SIMPLE, ioctl_simple),
   HANDLER(DEV_QUERY, dev_query),
   HANDLER(VM_BIND, vm_bind),
   HANDLER(VM_BIND_ASYNC, vm_bind_async),
   HANDLER(BO_CREATE, bo_create),
   HANDLER(GROUP_CREATE, group_create),
   HANDLER(GROUP_SUBMIT, group_submit),
   HANDLER(BO_SET_LABEL, bo_set_label),
   HANDLER(BO_SYNC, bo_sync),
};

const unsigned int panthor_ccmd_dispatch_size = ARRAY_SIZE(panthor_ccmd_dispatch);
