/*
 * Copyright 2020 Google LLC
 * SPDX-License-Identifier: MIT
 */

#ifndef VKR_PHYSICAL_DEVICE_H
#define VKR_PHYSICAL_DEVICE_H

#include "vkr_common.h"

#include "vn_protocol_renderer_util.h"

struct vkr_physical_device {
   struct vkr_object base;

   struct vn_physical_device_proc_table proc_table;

   VkPhysicalDeviceProperties properties;
   uint32_t api_version;

   VkExtensionProperties *extensions;
   uint32_t extension_count;

   bool KHR_external_memory_fd;
   bool EXT_external_memory_dma_buf;
   bool KHR_portability_subset;

   bool KHR_external_fence_fd;
   bool KHR_external_semaphore_fd;

   bool EXT_external_memory_host;

   VkPhysicalDeviceMemoryProperties memory_properties;
   bool mem_type_spoof;
   VkPhysicalDeviceIDProperties id_properties;
   VkPhysicalDeviceExternalMemoryHostPropertiesEXT host_ptr_props;
   bool is_dma_buf_fd_export_supported;
   bool is_opaque_fd_export_supported;
   void *gbm_device;
   int udmabuf_dev_fd;

   VkQueueFamilyProperties *queue_family_properties;
   uint32_t queue_family_property_count;

   struct list_head devices;
};
VKR_DEFINE_OBJECT_CAST(physical_device, VK_OBJECT_TYPE_PHYSICAL_DEVICE, VkPhysicalDevice)

void
vkr_context_init_physical_device_dispatch(struct vkr_context *ctx);

void
vkr_physical_device_destroy(struct vkr_context *ctx,
                            struct vkr_physical_device *physical_dev);

static inline void
vkr_physical_device_mem_type_spoof(const struct vkr_physical_device *physical_dev,
                                   uint32_t *mem_type_bits)
{
   if (physical_dev->mem_type_spoof)
      *mem_type_bits = (*mem_type_bits << 1) | (*mem_type_bits & 1u);
}

/* Whether vkr_fix_mappable_info imports host visible memory as a host
 * pointer: neither udmabuf nor gbm is in use, and the driver can't export
 * the memory or VKR_DEBUG=host_ptr forces the import.
 */
static inline bool
vkr_physical_device_uses_host_ptr_import(const struct vkr_physical_device *physical_dev)
{
   const bool support_export = physical_dev->is_dma_buf_fd_export_supported ||
                               physical_dev->is_opaque_fd_export_supported;
   return physical_dev->EXT_external_memory_host && !physical_dev->gbm_device &&
          physical_dev->udmabuf_dev_fd < 0 && (!support_export || VKR_DEBUG(HOST_PTR));
}

/* Host visible memory imported as a host pointer has no driver heap, and a
 * driver that places tiled images in heaps of its own (kosmickrisp) can't
 * bind one to it. Where vkr imports host visible memory and spoofs a device
 * local type at index 0, offer tiled images only the types that aren't host
 * visible. The spoofed type isn't host visible, so an image the driver allows
 * its type 0 keeps it; an image allowed only host visible types keeps those.
 */
static inline void
vkr_physical_device_mem_type_spoof_tiled(const struct vkr_physical_device *physical_dev,
                                         uint32_t *mem_type_bits)
{
   if (!physical_dev->mem_type_spoof ||
       !vkr_physical_device_uses_host_ptr_import(physical_dev))
      return;

   /* memory_properties and the bits are both in the guest's indices */
   const VkPhysicalDeviceMemoryProperties *p = &physical_dev->memory_properties;
   uint32_t bits = *mem_type_bits;
   for (uint32_t i = 0; i < p->memoryTypeCount; i++) {
      if (p->memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
         bits &= ~(1u << i);
   }
   if (bits)
      *mem_type_bits = bits;
}

#endif /* VKR_PHYSICAL_DEVICE_H */
