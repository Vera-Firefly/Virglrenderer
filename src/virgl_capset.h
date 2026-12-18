/* SPDX-License-Identifier: MIT */
#ifndef VIRGL_CAPSET_H
#define VIRGL_CAPSET_H

/* Virtio GPU protocol IDs, independent of the host DRM ioctl interface. */
enum virgl_capset_id {
   VIRGL_CAPSET_VIRGL = 1,
   VIRGL_CAPSET_VIRGL2 = 2,
   VIRGL_CAPSET_GFXSTREAM_VULKAN = 3,
   VIRGL_CAPSET_VENUS = 4,
   VIRGL_CAPSET_CROSS_DOMAIN = 5,
   VIRGL_CAPSET_DRM = 6,
};

#endif
