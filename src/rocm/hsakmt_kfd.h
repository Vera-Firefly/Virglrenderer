#ifndef HSAKMT_KFD_H
#define HSAKMT_KFD_H

#include "hsakmt_context.h"
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
#include "drm-uapi/kfd_ioctl.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

int vhsakmt_kfd_ioctl(struct vhsakmt_context *ctx, unsigned long request, void *args);
int vhsakmt_kfd_open(struct vhsakmt_context *ctx);
int vhsakmt_kfd_close(struct vhsakmt_context *ctx);
int vhsakmt_kfd_alloc(struct vhsakmt_context *ctx, uint32_t node_id, uint64_t size,
                      struct vhsakmt_kfd_bo *bo);
int vhsakmt_kfd_free(struct vhsakmt_context *ctx, struct vhsakmt_kfd_bo *bo);
int vhsakmt_kfd_sync_vm(struct vhsakmt_context *ctx, uint32_t node_id);
int vhsakmt_kfd_sync_pending(struct vhsakmt_context *ctx);
int vhsakmt_kfd_bo_create(struct vhsakmt_context *ctx, uint32_t node_id, uint64_t va,
                          uint64_t size, uint32_t flags, bool host_access,
                          struct vhsakmt_kfd_bo *bo);
int vhsakmt_kfd_bo_map(struct vhsakmt_context *ctx, struct vhsakmt_kfd_bo *bo);
int vhsakmt_kfd_bo_unmap(struct vhsakmt_context *ctx, struct vhsakmt_kfd_bo *bo);
int vhsakmt_kfd_bo_destroy(struct vhsakmt_context *ctx, struct vhsakmt_kfd_bo *bo);
int vhsakmt_kfd_bo_export(struct vhsakmt_context *ctx, struct vhsakmt_kfd_bo *bo,
                          int *fd);

#endif
