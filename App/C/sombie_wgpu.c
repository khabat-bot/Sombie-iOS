#define _GNU_SOURCE
#include "sombie_internal.h"
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>

extern void *sombie_anative_get_layer(void *window);

static WGPUInstance sombie_wgpuCreateInstance(const WGPUInstanceDescriptor *descriptor) {
    sombie_log("[wgpu] wgpuCreateInstance(%p)", (const void *)descriptor);
    if (descriptor) {
        WGPUChainedStruct *node = descriptor->nextInChain;
        while (node) {
            if (node->sType == (WGPUSType)WGPUSType_InstanceExtras) {
                WGPUInstanceExtras *extras = (WGPUInstanceExtras *)node;
                WGPUInstanceBackend before = extras->backends;
                if (extras->backends == 0) {
                    extras->backends = WGPUInstanceBackend_Metal;
                } else {
                    extras->backends |= WGPUInstanceBackend_Metal;
                }
                sombie_log("[wgpu] instance backends 0x%llx -> 0x%llx (adding Metal)", (unsigned long long)before, (unsigned long long)extras->backends);
            }
            node = node->next;
        }
    }
    return wgpuCreateInstance(descriptor);
}

static WGPUSurface sombie_wgpuInstanceCreateSurface(WGPUInstance instance, const WGPUSurfaceDescriptor *descriptor) {
    if (descriptor && descriptor->nextInChain) {
        WGPUChainedStruct *node = descriptor->nextInChain;
        while (node) {
            if (node->sType == (WGPUSType)WGPUSType_SurfaceSourceAndroidNativeWindow) {
                WGPUSurfaceSourceAndroidNativeWindow *android = (WGPUSurfaceSourceAndroidNativeWindow *)node;
                void *layer = sombie_anative_get_layer(android->window);
                if (layer) {
                    WGPUSurfaceSourceMetalLayer metal;
                    memset(&metal, 0, sizeof(metal));
                    metal.chain.next = node->next;
                    metal.chain.sType = (WGPUSType)WGPUSType_SurfaceSourceMetalLayer;
                    metal.layer = layer;
                    WGPUSurfaceDescriptor copy = *descriptor;
                    copy.nextInChain = &metal.chain;
                    sombie_log("[wgpu] surface: AndroidNativeWindow %p -> MetalLayer %p", android->window, layer);
                    return wgpuInstanceCreateSurface(instance, &copy);
                }
                sombie_log("[wgpu] surface: AndroidNativeWindow %p has no Metal layer yet", android->window);
                return NULL;
            }
            node = node->next;
        }
        sombie_log("[wgpu] surface: passthrough sType=0x%x", (unsigned)descriptor->nextInChain->sType);
    }
    return wgpuInstanceCreateSurface(instance, descriptor);
}

typedef struct { const char *name; void *ptr; } wgpu_sym;
#define WG(ext, impl) { ext, (void *)(impl) }
static const wgpu_sym g_wgpu_syms[] = {
    WG("wgpuCreateInstance", sombie_wgpuCreateInstance),
    WG("wgpuInstanceCreateSurface", sombie_wgpuInstanceCreateSurface),
    WG("wgpuAdapterGetInfo", wgpuAdapterGetInfo),
    WG("wgpuAdapterGetLimits", wgpuAdapterGetLimits),
    WG("wgpuAdapterHasFeature", wgpuAdapterHasFeature),
    WG("wgpuAdapterInfoFreeMembers", wgpuAdapterInfoFreeMembers),
    WG("wgpuAdapterRelease", wgpuAdapterRelease),
    WG("wgpuAdapterRequestDevice", wgpuAdapterRequestDevice),
    WG("wgpuBindGroupAddRef", wgpuBindGroupAddRef),
    WG("wgpuBindGroupLayoutRelease", wgpuBindGroupLayoutRelease),
    WG("wgpuBindGroupRelease", wgpuBindGroupRelease),
    WG("wgpuBufferAddRef", wgpuBufferAddRef),
    WG("wgpuBufferDestroy", wgpuBufferDestroy),
    WG("wgpuBufferGetConstMappedRange", wgpuBufferGetConstMappedRange),
    WG("wgpuBufferGetSize", wgpuBufferGetSize),
    WG("wgpuBufferMapAsync", wgpuBufferMapAsync),
    WG("wgpuBufferRelease", wgpuBufferRelease),
    WG("wgpuBufferUnmap", wgpuBufferUnmap),
    WG("wgpuCommandBufferRelease", wgpuCommandBufferRelease),
    WG("wgpuCommandEncoderBeginComputePass", wgpuCommandEncoderBeginComputePass),
    WG("wgpuCommandEncoderBeginRenderPass", wgpuCommandEncoderBeginRenderPass),
    WG("wgpuCommandEncoderClearBuffer", wgpuCommandEncoderClearBuffer),
    WG("wgpuCommandEncoderCopyBufferToBuffer", wgpuCommandEncoderCopyBufferToBuffer),
    WG("wgpuCommandEncoderCopyTextureToBuffer", wgpuCommandEncoderCopyTextureToBuffer),
    WG("wgpuCommandEncoderCopyTextureToTexture", wgpuCommandEncoderCopyTextureToTexture),
    WG("wgpuCommandEncoderFinish", wgpuCommandEncoderFinish),
    WG("wgpuCommandEncoderPopDebugGroup", wgpuCommandEncoderPopDebugGroup),
    WG("wgpuCommandEncoderPushDebugGroup", wgpuCommandEncoderPushDebugGroup),
    WG("wgpuCommandEncoderRelease", wgpuCommandEncoderRelease),
    WG("wgpuCommandEncoderResolveQuerySet", wgpuCommandEncoderResolveQuerySet),
    WG("wgpuComputePassEncoderDispatchWorkgroups", wgpuComputePassEncoderDispatchWorkgroups),
    WG("wgpuComputePassEncoderEnd", wgpuComputePassEncoderEnd),
    WG("wgpuComputePassEncoderRelease", wgpuComputePassEncoderRelease),
    WG("wgpuComputePassEncoderSetBindGroup", wgpuComputePassEncoderSetBindGroup),
    WG("wgpuComputePassEncoderSetPipeline", wgpuComputePassEncoderSetPipeline),
    WG("wgpuComputePipelineAddRef", wgpuComputePipelineAddRef),
    WG("wgpuComputePipelineRelease", wgpuComputePipelineRelease),
    WG("wgpuDeviceCreateBindGroup", wgpuDeviceCreateBindGroup),
    WG("wgpuDeviceCreateBindGroupLayout", wgpuDeviceCreateBindGroupLayout),
    WG("wgpuDeviceCreateBuffer", wgpuDeviceCreateBuffer),
    WG("wgpuDeviceCreateCommandEncoder", wgpuDeviceCreateCommandEncoder),
    WG("wgpuDeviceCreateComputePipeline", wgpuDeviceCreateComputePipeline),
    WG("wgpuDeviceCreatePipelineLayout", wgpuDeviceCreatePipelineLayout),
    WG("wgpuDeviceCreateQuerySet", wgpuDeviceCreateQuerySet),
    WG("wgpuDeviceCreateRenderPipeline", wgpuDeviceCreateRenderPipeline),
    WG("wgpuDeviceCreateSampler", wgpuDeviceCreateSampler),
    WG("wgpuDeviceCreateShaderModule", wgpuDeviceCreateShaderModule),
    WG("wgpuDeviceCreateTexture", wgpuDeviceCreateTexture),
    WG("wgpuDeviceGetLimits", wgpuDeviceGetLimits),
    WG("wgpuDeviceGetQueue", wgpuDeviceGetQueue),
    WG("wgpuDeviceHasFeature", wgpuDeviceHasFeature),
    WG("wgpuDevicePoll", wgpuDevicePoll),
    WG("wgpuDevicePopErrorScope", wgpuDevicePopErrorScope),
    WG("wgpuDevicePushErrorScope", wgpuDevicePushErrorScope),
    WG("wgpuDeviceRelease", wgpuDeviceRelease),
    WG("wgpuInstanceProcessEvents", wgpuInstanceProcessEvents),
    WG("wgpuInstanceRelease", wgpuInstanceRelease),
    WG("wgpuInstanceRequestAdapter", wgpuInstanceRequestAdapter),
    WG("wgpuPipelineLayoutRelease", wgpuPipelineLayoutRelease),
    WG("wgpuQuerySetRelease", wgpuQuerySetRelease),
    WG("wgpuQueueGetTimestampPeriod", wgpuQueueGetTimestampPeriod),
    WG("wgpuQueueOnSubmittedWorkDone", wgpuQueueOnSubmittedWorkDone),
    WG("wgpuQueueRelease", wgpuQueueRelease),
    WG("wgpuQueueSubmit", wgpuQueueSubmit),
    WG("wgpuQueueWriteBuffer", wgpuQueueWriteBuffer),
    WG("wgpuQueueWriteTexture", wgpuQueueWriteTexture),
    WG("wgpuRenderPassEncoderDraw", wgpuRenderPassEncoderDraw),
    WG("wgpuRenderPassEncoderDrawIndexed", wgpuRenderPassEncoderDrawIndexed),
    WG("wgpuRenderPassEncoderEnd", wgpuRenderPassEncoderEnd),
    WG("wgpuRenderPassEncoderPopDebugGroup", wgpuRenderPassEncoderPopDebugGroup),
    WG("wgpuRenderPassEncoderPushDebugGroup", wgpuRenderPassEncoderPushDebugGroup),
    WG("wgpuRenderPassEncoderRelease", wgpuRenderPassEncoderRelease),
    WG("wgpuRenderPassEncoderSetBindGroup", wgpuRenderPassEncoderSetBindGroup),
    WG("wgpuRenderPassEncoderSetBlendConstant", wgpuRenderPassEncoderSetBlendConstant),
    WG("wgpuRenderPassEncoderSetIndexBuffer", wgpuRenderPassEncoderSetIndexBuffer),
    WG("wgpuRenderPassEncoderSetPipeline", wgpuRenderPassEncoderSetPipeline),
    WG("wgpuRenderPassEncoderSetScissorRect", wgpuRenderPassEncoderSetScissorRect),
    WG("wgpuRenderPassEncoderSetVertexBuffer", wgpuRenderPassEncoderSetVertexBuffer),
    WG("wgpuRenderPassEncoderSetViewport", wgpuRenderPassEncoderSetViewport),
    WG("wgpuRenderPipelineAddRef", wgpuRenderPipelineAddRef),
    WG("wgpuRenderPipelineGetBindGroupLayout", wgpuRenderPipelineGetBindGroupLayout),
    WG("wgpuRenderPipelineRelease", wgpuRenderPipelineRelease),
    WG("wgpuSamplerAddRef", wgpuSamplerAddRef),
    WG("wgpuSamplerRelease", wgpuSamplerRelease),
    WG("wgpuSetLogCallback", wgpuSetLogCallback),
    WG("wgpuSetLogLevel", wgpuSetLogLevel),
    WG("wgpuShaderModuleRelease", wgpuShaderModuleRelease),
    WG("wgpuSurfaceCapabilitiesFreeMembers", wgpuSurfaceCapabilitiesFreeMembers),
    WG("wgpuSurfaceConfigure", wgpuSurfaceConfigure),
    WG("wgpuSurfaceGetCapabilities", wgpuSurfaceGetCapabilities),
    WG("wgpuSurfaceGetCurrentTexture", wgpuSurfaceGetCurrentTexture),
    WG("wgpuSurfacePresent", wgpuSurfacePresent),
    WG("wgpuSurfaceRelease", wgpuSurfaceRelease),
    WG("wgpuTextureAddRef", wgpuTextureAddRef),
    WG("wgpuTextureCreateView", wgpuTextureCreateView),
    WG("wgpuTextureDestroy", wgpuTextureDestroy),
    WG("wgpuTextureGetFormat", wgpuTextureGetFormat),
    WG("wgpuTextureGetHeight", wgpuTextureGetHeight),
    WG("wgpuTextureGetMipLevelCount", wgpuTextureGetMipLevelCount),
    WG("wgpuTextureGetUsage", wgpuTextureGetUsage),
    WG("wgpuTextureGetWidth", wgpuTextureGetWidth),
    WG("wgpuTextureRelease", wgpuTextureRelease),
    WG("wgpuTextureViewAddRef", wgpuTextureViewAddRef),
    WG("wgpuTextureViewRelease", wgpuTextureViewRelease),
};

void *sombie_wgpu_lookup(const char *name, int *is_weak) {
    if (is_weak) *is_weak = 0;
    if (!name) return NULL;
    if (strcmp(name, "wgpuDeviceGetPipelineCacheData") == 0 || strcmp(name, "wgpuDeviceSetPipelineCacheData") == 0) {
        if (is_weak) *is_weak = 1;
        return NULL;
    }
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_wgpu_syms); i++) {
        if (strcmp(g_wgpu_syms[i].name, name) == 0) return g_wgpu_syms[i].ptr;
    }
    return NULL;
}
