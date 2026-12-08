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

#else

static inline void
vkr_ahb_acquire(UNUSED struct AHardwareBuffer *ahb)
{
}

static inline void
vkr_ahb_release(UNUSED struct AHardwareBuffer *ahb)
{
}

#endif /* __ANDROID__ */

#endif /* VKR_ANDROID_H */
