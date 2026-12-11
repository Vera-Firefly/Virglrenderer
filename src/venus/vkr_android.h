/*
 * Copyright 2026 Google LLC
 * SPDX-License-Identifier: MIT
 */

#ifndef VKR_ANDROID_H
#define VKR_ANDROID_H

#include "vkr_common.h"

#ifdef __ANDROID__

void
vkr_ahb_acquire(struct AHardwareBuffer *ahb);

void
vkr_ahb_release(struct AHardwareBuffer *ahb);

VkResult
vkr_android_get_ahb_properties(const struct vkr_device *dev,
                               struct AHardwareBuffer *ahb,
                               VkMemoryRequirements *out_mem_reqs);

#else

static inline void
vkr_ahb_acquire(UNUSED struct AHardwareBuffer *ahb)
{
}

static inline void
vkr_ahb_release(UNUSED struct AHardwareBuffer *ahb)
{
}

static inline VkResult
vkr_android_get_ahb_properties(UNUSED const struct vkr_device *dev,
                               UNUSED struct AHardwareBuffer *ahb,
                               UNUSED VkMemoryRequirements *out_mem_reqs)
{
   return VK_ERROR_INVALID_EXTERNAL_HANDLE;
}

#endif /* __ANDROID__ */

#endif /* VKR_ANDROID_H */
