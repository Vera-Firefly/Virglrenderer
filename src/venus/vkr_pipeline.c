/*
 * Copyright 2020 Google LLC
 * SPDX-License-Identifier: MIT
 */

#include "vkr_pipeline.h"

#include "vkr_pipeline_gen.h"

static void
vkr_dispatch_vkCreateShaderModule(struct vn_dispatch_context *dispatch,
                                  struct vn_command_vkCreateShaderModule *args)
{
   struct vkr_context *ctx = dispatch->data;

   /* Reject invalid codeSize.
    *
    * VkShaderModuleCreateInfo is unique in the Vulkan API (as of 2023-08-22).
    * Except in rare cases, (see the `altlen` attribute in vk.xml), for each
    * typed non-void array in Vulkan, the api specifies the array length as the
    * count of array elements. But VkShaderModuleCreateInfo has a typed array
    * (uint32_t *pCode) whose length (codeSize) is specified in bytes, not as
    * a count of uint32_t.
    *
    * Also, the Vulkan 1.3.261 spec seems confused about the size of `pCode`.
    * The spec says "codeSize is the size, in bytes, of the code pointed to by
    * pCode", and then later says "pCode must be a valid pointer to an array of
    * codeSize/4 uint32_t values".
    *
    * (FWIW, VkShaderCreateInfoEXT learned from this mistake and declared the
    * array to be typeless, `void *pCode`).
    *
    * The venus encoder/decoder believes the array size is `4 * (codeSize / 4)`
    * because the vk.xml says so. For example, if codeSize is 259, then venus
    * encodes/decodes only 256 bytes. But the native driver may try to read all
    * 259 bytes, leading to out-of-bound access. Prevent the oob access by
    * validating codeSize here.
    */
   if (args->pCreateInfo->codeSize % 4 != 0) {
      vkr_context_set_fatal(ctx);
      return;
   }

   vkr_shader_module_create_and_add(dispatch->data, args);
}

static void
vkr_dispatch_vkDestroyShaderModule(struct vn_dispatch_context *dispatch,
                                   struct vn_command_vkDestroyShaderModule *args)
{
   vkr_shader_module_destroy_and_remove(dispatch->data, args);
}

static void
vkr_dispatch_vkCreatePipelineLayout(struct vn_dispatch_context *dispatch,
                                    struct vn_command_vkCreatePipelineLayout *args)
{
   vkr_pipeline_layout_create_and_add(dispatch->data, args);
}

static void
vkr_dispatch_vkDestroyPipelineLayout(struct vn_dispatch_context *dispatch,
                                     struct vn_command_vkDestroyPipelineLayout *args)
{
   vkr_pipeline_layout_destroy_and_remove(dispatch->data, args);
}

static void
vkr_dispatch_vkCreatePipelineCache(struct vn_dispatch_context *dispatch,
                                   struct vn_command_vkCreatePipelineCache *args)
{
   vkr_pipeline_cache_create_and_add(dispatch->data, args);
}

static void
vkr_dispatch_vkDestroyPipelineCache(struct vn_dispatch_context *dispatch,
                                    struct vn_command_vkDestroyPipelineCache *args)
{
   vkr_pipeline_cache_destroy_and_remove(dispatch->data, args);
}

static void
vkr_dispatch_vkGetPipelineCacheData(UNUSED struct vn_dispatch_context *dispatch,
                                    struct vn_command_vkGetPipelineCacheData *args)
{
   TRACE_FUNC();
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct vn_device_proc_table *vk = &dev->proc_table;

   vn_replace_vkGetPipelineCacheData_args_handle(args);
   args->ret = vk->GetPipelineCacheData(args->device, args->pipelineCache,
                                        args->pDataSize, args->pData);
}

static void
vkr_dispatch_vkMergePipelineCaches(UNUSED struct vn_dispatch_context *dispatch,
                                   struct vn_command_vkMergePipelineCaches *args)
{
   TRACE_FUNC();
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct vn_device_proc_table *vk = &dev->proc_table;

   vn_replace_vkMergePipelineCaches_args_handle(args);
   args->ret = vk->MergePipelineCaches(args->device, args->dstCache, args->srcCacheCount,
                                       args->pSrcCaches);
}

/* Whether the guest waits for the reply of the pipeline creation being
 * dispatched. Otherwise the Venus driver creates pipelines asynchronously: the
 * guest uses the handles before the host has created anything and never learns
 * about a failure.
 */
static bool
vkr_pipeline_guest_waits(struct vn_dispatch_context *dispatch)
{
   const struct vkr_cs_decoder *dec = (const struct vkr_cs_decoder *)dispatch->decoder;
   return dec->cmd_flags & VK_COMMAND_GENERATE_REPLY_BIT_EXT;
}

static bool
vkr_pipeline_libraries_use_placeholder(const VkPipelineLibraryCreateInfoKHR *libs)
{
   for (uint32_t i = 0; libs && i < libs->libraryCount; i++) {
      if (vkr_pipeline_is_placeholder(libs->pLibraries[i]))
         return true;
   }
   return false;
}

/* Whether a pipeline creation refers to a placeholder as its base pipeline or
 * as a pipeline library. The driver must not see the placeholder's
 * VK_NULL_HANDLE there, so such a creation fails without reaching the driver.
 */
static bool
vkr_graphics_pipelines_use_placeholder(const struct vn_command_vkCreateGraphicsPipelines *args)
{
   for (uint32_t i = 0; i < args->createInfoCount; i++) {
      const VkGraphicsPipelineCreateInfo *info = &args->pCreateInfos[i];
      if (vkr_pipeline_is_placeholder(info->basePipelineHandle) ||
          vkr_pipeline_libraries_use_placeholder(vkr_find_struct(
             info->pNext, VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR)))
         return true;
   }
   return false;
}

static bool
vkr_compute_pipelines_use_placeholder(const struct vn_command_vkCreateComputePipelines *args)
{
   for (uint32_t i = 0; i < args->createInfoCount; i++) {
      if (vkr_pipeline_is_placeholder(args->pCreateInfos[i].basePipelineHandle))
         return true;
   }
   return false;
}

static bool
vkr_ray_tracing_pipelines_use_placeholder(
   const struct vn_command_vkCreateRayTracingPipelinesKHR *args)
{
   for (uint32_t i = 0; i < args->createInfoCount; i++) {
      const VkRayTracingPipelineCreateInfoKHR *info = &args->pCreateInfos[i];
      if (vkr_pipeline_is_placeholder(info->basePipelineHandle) ||
          vkr_pipeline_libraries_use_placeholder(info->pLibraryInfo))
         return true;
   }
   return false;
}

/* Steal the vkr_pipelines from an object_array and add them to the device,
 * keeping the ones the driver created even if the creation as a whole failed.
 *
 * A pipeline the driver failed to create is still added, as a placeholder with
 * a VK_NULL_HANDLE driver handle, unless the guest waits for the reply, which
 * reports the failure with VK_NULL_HANDLE: an asynchronously created pipeline
 * is already in use in the guest, and a lookup failure on its id would kill the
 * whole context. Binding the placeholder is not passed to the driver and the
 * draws at its bind point are dropped (vkr_command_buffer.c); destroying it
 * passes VK_NULL_HANDLE to vkDestroyPipeline, which is allowed.
 */
static void
vkr_pipeline_add_placeholders(struct vkr_context *ctx,
                              struct vkr_device *dev,
                              struct object_array *arr,
                              VkPipeline *args_pipelines,
                              bool guest_waits)
{
   for (uint32_t i = 0; i < arr->count; i++) {
      struct vkr_pipeline *obj = arr->objects[i];

      obj->base.handle.pipeline = ((VkPipeline *)arr->handle_storage)[i];
      if (obj->base.handle.pipeline == VK_NULL_HANDLE) {
         args_pipelines[i] = VK_NULL_HANDLE;
         if (guest_waits) {
            free(obj);
            arr->objects[i] = NULL;
            continue;
         }
         vkr_log("pipeline %" PRIu64 " creation failed on the host; draws using it "
                 "will be dropped",
                 obj->base.id);
      }

      vkr_device_add_object(ctx, dev, &obj->base);
   }

   arr->objects_stolen = true;
   object_array_fini(arr);
}

/* The generated vkr_*_pipeline_create_array drops every vkr_pipeline when the
 * creation as a whole fails, although the driver still creates the pipelines
 * it can, and vkr_pipeline_add_array drops the failed ones. The dispatchers
 * below add each pipeline with vkr_pipeline_add_placeholders instead. The
 * driver must report a failed pipeline as VK_NULL_HANDLE; the handles are
 * cleared first in case it does not.
 */
static void
vkr_dispatch_vkCreateGraphicsPipelines(struct vn_dispatch_context *dispatch,
                                       struct vn_command_vkCreateGraphicsPipelines *args)
{
   TRACE_FUNC();
   struct vkr_context *ctx = dispatch->data;
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct object_array arr;

   if (vkr_graphics_pipeline_init_array(ctx, args, &arr) != VK_SUCCESS)
      return;

   memset(arr.handle_storage, 0, sizeof(VkPipeline) * arr.count);
   if (vkr_graphics_pipelines_use_placeholder(args)) {
      vkr_log("vkCreateGraphicsPipelines refers to a pipeline whose creation failed");
      args->ret = VK_ERROR_UNKNOWN;
   } else {
      vkr_graphics_pipeline_create_driver_handles(ctx, args, &arr);
   }

   vkr_pipeline_add_placeholders(ctx, dev, &arr, args->pPipelines,
                                 vkr_pipeline_guest_waits(dispatch));
}

static void
vkr_dispatch_vkCreateComputePipelines(struct vn_dispatch_context *dispatch,
                                      struct vn_command_vkCreateComputePipelines *args)
{
   TRACE_FUNC();
   struct vkr_context *ctx = dispatch->data;
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct object_array arr;

   if (vkr_compute_pipeline_init_array(ctx, args, &arr) != VK_SUCCESS)
      return;

   memset(arr.handle_storage, 0, sizeof(VkPipeline) * arr.count);
   if (vkr_compute_pipelines_use_placeholder(args)) {
      vkr_log("vkCreateComputePipelines refers to a pipeline whose creation failed");
      args->ret = VK_ERROR_UNKNOWN;
   } else {
      vkr_compute_pipeline_create_driver_handles(ctx, args, &arr);
   }

   vkr_pipeline_add_placeholders(ctx, dev, &arr, args->pPipelines,
                                 vkr_pipeline_guest_waits(dispatch));
}

static void
vkr_dispatch_vkDestroyPipeline(struct vn_dispatch_context *dispatch,
                               struct vn_command_vkDestroyPipeline *args)
{
   /* a placeholder's driver handle is VK_NULL_HANDLE, which vkDestroyPipeline accepts */
   vkr_pipeline_destroy_and_remove(dispatch->data, args);
}

static void
vkr_dispatch_vkCreateRayTracingPipelinesKHR(
   struct vn_dispatch_context *dispatch,
   struct vn_command_vkCreateRayTracingPipelinesKHR *args)
{
   TRACE_FUNC();
   struct vkr_context *ctx = dispatch->data;
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct object_array arr;

   if (vkr_ray_tracing_pipeline_init_array(ctx, args, &arr) != VK_SUCCESS)
      return;

   memset(arr.handle_storage, 0, sizeof(VkPipeline) * arr.count);
   if (vkr_ray_tracing_pipelines_use_placeholder(args)) {
      vkr_log("vkCreateRayTracingPipelinesKHR refers to a pipeline whose creation failed");
      args->ret = VK_ERROR_UNKNOWN;
   } else {
      vkr_ray_tracing_pipeline_create_driver_handles(ctx, args, &arr);
   }

   vkr_pipeline_add_placeholders(ctx, dev, &arr, args->pPipelines,
                                 vkr_pipeline_guest_waits(dispatch));
}

static void
vkr_dispatch_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR(
   UNUSED struct vn_dispatch_context *dispatch,
   struct vn_command_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR *args)
{
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct vn_device_proc_table *vk = &dev->proc_table;

   if (vkr_pipeline_is_placeholder(args->pipeline)) {
      args->ret = VK_ERROR_UNKNOWN;
      return;
   }

   vn_replace_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR_args_handle(args);
   args->ret = vk->GetRayTracingCaptureReplayShaderGroupHandlesKHR(
      args->device, args->pipeline, args->firstGroup, args->groupCount, args->dataSize,
      args->pData);
}

static void
vkr_dispatch_vkGetRayTracingShaderGroupHandlesKHR(
   UNUSED struct vn_dispatch_context *dispatch,
   struct vn_command_vkGetRayTracingShaderGroupHandlesKHR *args)
{
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct vn_device_proc_table *vk = &dev->proc_table;

   if (vkr_pipeline_is_placeholder(args->pipeline)) {
      args->ret = VK_ERROR_UNKNOWN;
      return;
   }

   vn_replace_vkGetRayTracingShaderGroupHandlesKHR_args_handle(args);
   args->ret = vk->GetRayTracingShaderGroupHandlesKHR(args->device, args->pipeline,
                                                      args->firstGroup, args->groupCount,
                                                      args->dataSize, args->pData);
}

static void
vkr_dispatch_vkGetRayTracingShaderGroupStackSizeKHR(
   UNUSED struct vn_dispatch_context *dispatch,
   struct vn_command_vkGetRayTracingShaderGroupStackSizeKHR *args)
{
   struct vkr_device *dev = vkr_device_from_handle(args->device);
   struct vn_device_proc_table *vk = &dev->proc_table;

   if (vkr_pipeline_is_placeholder(args->pipeline)) {
      args->ret = 0;
      return;
   }

   vn_replace_vkGetRayTracingShaderGroupStackSizeKHR_args_handle(args);
   args->ret = vk->GetRayTracingShaderGroupStackSizeKHR(args->device, args->pipeline,
                                                        args->group, args->groupShader);
}

void
vkr_context_init_shader_module_dispatch(struct vkr_context *ctx)
{
   struct vn_dispatch_context *dispatch = &ctx->dispatch;

   dispatch->dispatch_vkCreateShaderModule = vkr_dispatch_vkCreateShaderModule;
   dispatch->dispatch_vkDestroyShaderModule = vkr_dispatch_vkDestroyShaderModule;
}

void
vkr_context_init_pipeline_layout_dispatch(struct vkr_context *ctx)
{
   struct vn_dispatch_context *dispatch = &ctx->dispatch;

   dispatch->dispatch_vkCreatePipelineLayout = vkr_dispatch_vkCreatePipelineLayout;
   dispatch->dispatch_vkDestroyPipelineLayout = vkr_dispatch_vkDestroyPipelineLayout;
}

void
vkr_context_init_pipeline_cache_dispatch(struct vkr_context *ctx)
{
   struct vn_dispatch_context *dispatch = &ctx->dispatch;

   dispatch->dispatch_vkCreatePipelineCache = vkr_dispatch_vkCreatePipelineCache;
   dispatch->dispatch_vkDestroyPipelineCache = vkr_dispatch_vkDestroyPipelineCache;
   dispatch->dispatch_vkGetPipelineCacheData = vkr_dispatch_vkGetPipelineCacheData;
   dispatch->dispatch_vkMergePipelineCaches = vkr_dispatch_vkMergePipelineCaches;
}

void
vkr_context_init_pipeline_dispatch(struct vkr_context *ctx)
{
   struct vn_dispatch_context *dispatch = &ctx->dispatch;

   dispatch->dispatch_vkCreateGraphicsPipelines = vkr_dispatch_vkCreateGraphicsPipelines;
   dispatch->dispatch_vkCreateComputePipelines = vkr_dispatch_vkCreateComputePipelines;
   dispatch->dispatch_vkDestroyPipeline = vkr_dispatch_vkDestroyPipeline;

   /* VK_KHR_ray_tracing_pipeline */
   dispatch->dispatch_vkCreateRayTracingPipelinesKHR =
      vkr_dispatch_vkCreateRayTracingPipelinesKHR;
   dispatch->dispatch_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR =
      vkr_dispatch_vkGetRayTracingCaptureReplayShaderGroupHandlesKHR;
   dispatch->dispatch_vkGetRayTracingShaderGroupHandlesKHR =
      vkr_dispatch_vkGetRayTracingShaderGroupHandlesKHR;
   dispatch->dispatch_vkGetRayTracingShaderGroupStackSizeKHR =
      vkr_dispatch_vkGetRayTracingShaderGroupStackSizeKHR;
}
