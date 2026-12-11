/*
 * Copyright 2026 Google LLC
 * SPDX-License-Identifier: MIT
 */

#include "vkr_android.h"

#include <android/hardware_buffer.h>

#include "vkr_device.h"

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

VkResult
vkr_android_get_ahb_properties(const struct vkr_device *dev,
                               struct AHardwareBuffer *ahb,
                               VkMemoryRequirements *out_mem_reqs)
{
   assert(dev->GetAndroidHardwareBufferPropertiesANDROID && ahb);

   VkAndroidHardwareBufferPropertiesANDROID props = {
      .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID,
   };
   VkResult result = dev->GetAndroidHardwareBufferPropertiesANDROID(
      dev->base.handle.device, ahb, &props);
   if (result != VK_SUCCESS)
      return result;

   *out_mem_reqs = (VkMemoryRequirements){
      .size = props.allocationSize,
      .alignment = 1,
      .memoryTypeBits = props.memoryTypeBits,
   };
   return VK_SUCCESS;
}
