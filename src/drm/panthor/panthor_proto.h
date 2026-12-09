/*
 * Copyright 2025 Collabora Limited
 * SPDX-License-Identifier: MIT
 */

#ifndef PANTHOR_VIRTIO_PROTO_H_
#define PANTHOR_VIRTIO_PROTO_H_

#include <stdint.h>

#include "drm_hw.h"
#include "drm-uapi/panthor_drm.h"

#define PANTHOR_STATIC_ASSERT_SIZE(t) \
   static_assert(sizeof(struct t) % 8 == 0, "sizeof(struct " #t ") not multiple of 8"); \
   static_assert(alignof(struct t) <= 8, "alignof(struct " #t ") too large");

enum {
    PANTHOR_CCMD_IOCTL_SIMPLE = 1,
    PANTHOR_CCMD_DEV_QUERY,
    PANTHOR_CCMD_VM_BIND,
    PANTHOR_CCMD_VM_BIND_ASYNC,
    PANTHOR_CCMD_BO_CREATE,
    PANTHOR_CCMD_GROUP_CREATE,
    PANTHOR_CCMD_GROUP_SUBMIT,
    PANTHOR_CCMD_BO_SET_LABEL,
    PANTHOR_CCMD_BO_SYNC,
};

/*
 * PANTHOR_CCMD_IOCTL_SIMPLE
 */
struct panthor_ccmd_ioctl_simple_req {
   struct vdrm_ccmd_req hdr;

   uint64_t cmd;
   uint32_t pad;
   uint8_t payload[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_ioctl_simple_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_ioctl_simple_req)

struct panthor_ccmd_ioctl_simple_rsp {
   struct vdrm_ccmd_rsp hdr;

   int32_t ret;
   uint8_t payload[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_ioctl_simple_rsp)

/*
 * PANTHOR_CCMD_DEV_QUERY
 */
struct panthor_ccmd_dev_query_req {
   struct vdrm_ccmd_req hdr;

   uint32_t type;
   uint32_t size;
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_dev_query_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_dev_query_req)

struct panthor_ccmd_dev_query_rsp {
   struct vdrm_ccmd_rsp hdr;

   int32_t ret;
   uint64_t payload_size;
   uint8_t  payload[];
};

/*
 * PANTHOR_CCMD_VM_BIND
 *
 * Payload layout (sequential):
 *  - ops_stride * ops_count bytes: array of vm_bind_op structures
 *  - remaining: concatenated arrays of sync operations
 *
 * For versioning tolerance, syncs_stride field in each op must be set
 * to the size of the sync_op structure known by the sender.
 */
struct panthor_ccmd_vm_bind_req {
   struct vdrm_ccmd_req hdr;

   uint32_t vm_id;
   uint32_t flags;
   uint32_t ops_stride;
   uint32_t ops_count;
   uint8_t  payload[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_vm_bind_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_vm_bind_req)

struct panthor_ccmd_vm_bind_rsp {
   struct vdrm_ccmd_rsp hdr;

   int32_t ret;
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_vm_bind_rsp)

/*
 * PANTHOR_CCMD_BO_CREATE
 */
struct panthor_ccmd_bo_create_req {
   struct vdrm_ccmd_req hdr;

   uint32_t blob_id;
   uint32_t __pad;
   uint64_t size;
   uint32_t flags;
   uint32_t exclusive_vm_id;
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_bo_create_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_bo_create_req)

/*
 * PANTHOR_CCMD_GROUP_CREATE
 */
struct panthor_ccmd_group_create_req {
   struct vdrm_ccmd_req hdr;

   uint8_t max_compute_cores;
   uint8_t max_fragment_cores;
   uint8_t max_tiler_cores;
   uint8_t priority;
   uint32_t __pad;
   uint64_t compute_core_mask;
   uint64_t fragment_core_mask;
   uint64_t tiler_core_mask;
   uint32_t vm_id;
   uint32_t queue_stride;
   uint32_t queue_count;
   struct drm_panthor_queue_create queues[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_group_create_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_group_create_req)

struct panthor_ccmd_group_create_rsp {
   struct vdrm_ccmd_rsp hdr;

   int32_t ret;
   uint32_t group_handle;
   uint32_t __pad;
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_group_create_rsp)

/*
 * PANTHOR_CCMD_GROUP_SUBMIT
 */
struct panthor_ccmd_group_submit_req {
   struct vdrm_ccmd_req hdr;

   uint32_t group_handle;
   uint32_t queues_stride;
   uint32_t queues_count;
   uint32_t __pad;
   uint8_t  payload[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_group_submit_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_group_submit_req)

/*
 * PANTHOR_CCMD_BO_SET_LABEL
 */
struct panthor_ccmd_bo_set_label_req {
   struct vdrm_ccmd_req hdr;

	uint32_t res_id;
	uint32_t __pad;
	uint8_t  label[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_bo_set_label_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_bo_set_label_req)

/*
 * PANTHOR_CCMD_BO_SYNC
 */
struct panthor_ccmd_bo_sync_req {
   struct vdrm_ccmd_req hdr;

   uint32_t ops_stride;
   uint32_t ops_count;
   struct drm_panthor_bo_sync_op ops[];
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_bo_sync_req)
DEFINE_CAST(vdrm_ccmd_req, panthor_ccmd_bo_sync_req)

struct panthor_ccmd_bo_sync_rsp {
   struct vdrm_ccmd_rsp hdr;

   int32_t ret;
};
PANTHOR_STATIC_ASSERT_SIZE(panthor_ccmd_bo_sync_rsp)

#endif /* PANTHOR_VIRTIO_PROTO_H_ */
