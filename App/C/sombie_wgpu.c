#define _GNU_SOURCE
#include "sombie_internal.h"
#include <webgpu/webgpu.h>
#include <webgpu/wgpu.h>
#include <time.h>

extern void *sombie_anative_get_layer(void *window);

static double g_perf_last_t = 0.0, g_perf_last_log = 0.0;
static int g_perf_frames = 0, g_perf_errors = 0, g_perf_gettex_count = 0;
static double g_perf_sum_frame = 0.0, g_perf_max_frame = 0.0;
static double g_perf_sum_present = 0.0, g_perf_max_present = 0.0;
static double g_perf_sum_gettex = 0.0, g_perf_max_gettex = 0.0;

static double sombie_perf_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void sombie_wgpuSurfaceGetCurrentTexture(WGPUSurface surface, WGPUSurfaceTexture *texture) {
    double t0 = sombie_perf_now();
    wgpuSurfaceGetCurrentTexture(surface, texture);
    double dt = (sombie_perf_now() - t0) * 1000.0;
    g_perf_gettex_count++;
    g_perf_sum_gettex += dt;
    if (dt > g_perf_max_gettex) g_perf_max_gettex = dt;
}

static WGPUStatus sombie_wgpuSurfacePresent(WGPUSurface surface) {
    double t0 = sombie_perf_now();
    WGPUStatus status = wgpuSurfacePresent(surface);
    double t1 = sombie_perf_now();
    double present_ms = (t1 - t0) * 1000.0;
    if (g_perf_last_t > 0.0) {
        double frame_ms = (t0 - g_perf_last_t) * 1000.0;
        if (frame_ms > 0.0) {
            g_perf_sum_frame += frame_ms;
            if (frame_ms > g_perf_max_frame) g_perf_max_frame = frame_ms;
        }
    }
    g_perf_last_t = t0;
    g_perf_sum_present += present_ms;
    if (present_ms > g_perf_max_present) g_perf_max_present = present_ms;
    g_perf_frames++;
    if (status != WGPUStatus_Success) g_perf_errors++;
    if (g_perf_last_log == 0.0) g_perf_last_log = t0;
    if (t0 - g_perf_last_log >= 5.0) {
        double elapsed = t0 - g_perf_last_log;
        int frames = g_perf_frames > 0 ? g_perf_frames : 1;
        int gets = g_perf_gettex_count > 0 ? g_perf_gettex_count : 1;
        sombie_log("[perf] %.1f fps | frame avg %.2f max %.2f ms | present avg %.2f max %.2f ms | getTexture avg %.2f max %.2f ms | errors %d",
                   (double)g_perf_frames / elapsed,
                   g_perf_frames > 1 ? g_perf_sum_frame / (double)(g_perf_frames - 1) : 0.0,
                   g_perf_max_frame,
                   g_perf_sum_present / (double)frames, g_perf_max_present,
                   g_perf_sum_gettex / (double)gets, g_perf_max_gettex,
                   g_perf_errors);
        g_perf_last_log = t0;
        g_perf_frames = 0; g_perf_errors = 0; g_perf_gettex_count = 0;
        g_perf_sum_frame = 0.0; g_perf_max_frame = 0.0;
        g_perf_sum_present = 0.0; g_perf_max_present = 0.0;
        g_perf_sum_gettex = 0.0; g_perf_max_gettex = 0.0;
    }
    return status;
}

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
    WG("wgpuSurfaceGetCurrentTexture", sombie_wgpuSurfaceGetCurrentTexture),
    WG("wgpuSurfacePresent", sombie_wgpuSurfacePresent),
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
