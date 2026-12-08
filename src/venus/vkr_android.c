/*
 * Copyright 2026 Google LLC
 * SPDX-License-Identifier: MIT
 */

#include "vkr_android.h"

#include <android/hardware_buffer.h>

void
vkr_ahb_acquire(struct AHardwareBuffer *ahb)
{
   AHardwareBuffer_acquire(ahb);
}

void
vkr_ahb_release(struct AHardwareBuffer *ahb)
{
   AHardwareBuffer_release(ahb);
}
