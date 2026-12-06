/*
 * NativeAdrenoMetal — Metal Frontend for Adreno 750 on OnePlus 12 (waffle)
 * Implements MTLDevice, MTLCommandQueue, MTLTexture, MTLBuffer, MTLRenderPipeline, etc.
 * Translates Metal API to Vulkan via metal2vulkan-rt → Turnip → drm2kgsl → KGSL → Adreno 750
 * Based on Droid-VM/NativeMetal and OneiOS NativeAdrenoMetal
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOCommandPool.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <libkern/libkern.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <mach/mach_types.h>

// ─── Metal Types (simplified for kernel implementation) ──────────────────

typedef uint64_t MTLDeviceID;
typedef uint64_t MTLCommandQueueID;
typedef uint64_t MTLBufferID;
typedef uint64_t MTLTextureID;
typedef uint64_t MTLRenderPipelineID;
typedef uint64_t MTLComputePipelineID;
typedef uint64_t MTLDepthStencilID;
typedef uint64_t MTLSamplerID;
typedef uint64_t MTLArgumentEncoderID;
typedef uint64_t MTLHeapID;
typedef uint64_t MTLResourceID;
typedef uint64_t MTLCommandBufferID;
typedef uint64_t MTLRenderPassDescriptorID;
typedef uint64_t MTLRenderCommandEncoderID;
typedef uint64_t MTLComputeCommandEncoderID;
typedef uint64_t MTLBlitCommandEncoderID;
typedef uint64_t MTLFenceID;
typedef uint64_t MTLEventID;
typedef uint64_t MTLCounterSampleBufferID;
typedef uint64_t MTLCounterSetID;
typedef uint64_t MTLFunctionID;
typedef uint64_t MTLLibraryID;

// Pixel formats (subset)
enum MTLPixelFormat : uint32_t {
    MTLPixelFormatInvalid = 0,
    MTLPixelFormatA8Unorm = 1,
    MTLPixelFormatR8Unorm = 2,
    MTLPixelFormatR8Snorm = 3,
    MTLPixelFormatR8Uint = 4,
    MTLPixelFormatR8Sint = 5,
    MTLPixelFormatR16Unorm = 6,
    MTLPixelFormatR16Snorm = 7,
    MTLPixelFormatR16Uint = 8,
    MTLPixelFormatR16Sint = 9,
    MTLPixelFormatR16Float = 10,
    MTLPixelFormatRG8Unorm = 11,
    MTLPixelFormatRG8Snorm = 12,
    MTLPixelFormatRG8Uint = 13,
    MTLPixelFormatRG8Sint = 14,
    MTLPixelFormatB5G6R5Unorm = 15,
    MTLPixelFormatA1BGR5Unorm = 16,
    MTLPixelFormatABGR4Unorm = 17,
    MTLPixelFormatBGR5A1Unorm = 18,
    MTLPixelFormatR32Uint = 19,
    MTLPixelFormatR32Sint = 20,
    MTLPixelFormatR32Float = 21,
    MTLPixelFormatRG16Unorm = 22,
    MTLPixelFormatRG16Snorm = 23,
    MTLPixelFormatRG16Uint = 24,
    MTLPixelFormatRG16Sint = 25,
    MTLPixelFormatRG16Float = 26,
    MTLPixelFormatRGBA8Unorm = 27,
    MTLPixelFormatRGBA8Unorm_sRGB = 28,
    MTLPixelFormatRGBA8Snorm = 29,
    MTLPixelFormatRGBA8Uint = 30,
    MTLPixelFormatRGBA8Sint = 31,
    MTLPixelFormatBGRA8Unorm = 32,
    MTLPixelFormatBGRA8Unorm_sRGB = 33,
    MTLPixelFormatRGB10A2Unorm = 34,
    MTLPixelFormatRGB10A2Uint = 35,
    MTLPixelFormatRG11B10Float = 35,
    MTLPixelFormatRGB9E5Float = 36,
    MTLPixelFormatRG32Uint = 37,
    MTLPixelFormatRG32Sint = 38,
    MTLPixelFormatRG32Float = 39,
    MTLPixelFormatRGBA16Unorm = 40,
    MTLPixelFormatRGBA16Snorm = 41,
    MTLPixelFormatRGBA16Uint = 42,
    MTLPixelFormatRGBA16Sint = 43,
    MTLPixelFormatRGBA16Float = 44,
    MTLPixelFormatRGBA32Uint = 45,
    MTLPixelFormatRGBA32Sint = 46,
    MTLPixelFormatRGBA32Float = 47,
    MTLPixelFormatBC1_RGBA = 48,
    MTLPixelFormatBC1_RGBA_sRGB = 49,
    MTLPixelFormatBC2_RGBA = 50,
    MTLPixelFormatBC2_RGBA_sRGB = 51,
    MTLPixelFormatBC3_RGBA = 52,
    MTLPixelFormatBC3_RGBA_sRGB = 53,
    MTLPixelFormatBC4_RUnorm = 54,
    MTLPixelFormatBC4_RSnorm = 55,
    MTLPixelFormatBC5_RGUnorm = 56,
    MTLPixelFormatBC5_RGSnorm = 57,
    MTLPixelFormatBC6H_RGBFloat = 58,
    MTLPixelFormatBC6H_RGBUfloat = 59,
    MTLPixelFormatBC7_RGBAUnorm = 60,
    MTLPixelFormatBC7_RGBAUnorm_sRGB = 61,
    MTLPixelFormatPVRTC_RGB_2BPP = 62,
    MTLPixelFormatPVRTC_RGB_2BPP_sRGB = 63,
    MTLPixelFormatPVRTC_RGB_4BPP = 64,
    MTLPixelFormatPVRTC_RGB_4BPP_sRGB = 65,
    MTLPixelFormatPVRTC_RGBA_2BPP = 66,
    MTLPixelFormatPVRTC_RGBA_2BPP_sRGB = 67,
    MTLPixelFormatPVRTC_RGBA_4BPP = 68,
    MTLPixelFormatPVRTC_RGBA_4BPP_sRGB = 69,
    MTLPixelFormatEAC_R11Unorm = 70,
    MTLPixelFormatEAC_R11Snorm = 71,
    MTLPixelFormatEAC_RG11Unorm = 72,
    MTLPixelFormatEAC_RG11Snorm = 73,
    MTLPixelFormatEAC_RG11Snorm = 73,
    MTLPixelFormatETC2_RGB8 = 74,
    MTLPixelFormatETC2_RGB8_sRGB = 75,
    MTLPixelFormatETC2_RGBA8 = 76,
    MTLPixelFormatETC2_RGBA8_sRGB = 77,
    MTLPixelFormatETC2_RGB8A1 = 78,
    MTLPixelFormatETC2_RGB8A1_sRGB = 79,
    MTLPixelFormatASTC_4x4_sRGB = 80,
    MTLPixelFormatASTC_5x4_sRGB = 81,
    MTLPixelFormatASTC_5x5_sRGB = 82,
    MTLPixelFormatASTC_6x5_sRGB = 83,
    MTLPixelFormatASTC_6x6_sRGB = 84,
    MTLPixelFormatASTC_8x5_sRGB = 85,
    MTLPixelFormatASTC_8x6_sRGB = 86,
    MTLPixelFormatASTC_8x8_sRGB = 87,
    MTLPixelFormatASTC_10x5_sRGB = 88,
    MTLPixelFormatASTC_10x6_sRGB = 89,
    MTLPixelFormatASTC_10x8_sRGB = 90,
    MTLPixelFormatASTC_10x10_sRGB = 91,
    MTLPixelFormatASTC_12x10_sRGB = 92,
    MTLPixelFormatASTC_12x12_sRGB = 93,
    MTLPixelFormatASTC_4x4_LDR = 94,
    MTLPixelFormatASTC_5x4_LDR = 95,
    MTLPixelFormatASTC_5x5_LDR = 96,
    MTLPixelFormatASTC_6x5_LDR = 97,
    MTLPixelFormatASTC_6x6_LDR = 98,
    MTLPixelFormatASTC_8x5_LDR = 99,
    MTLPixelFormatASTC_8x6_LDR = 100,
    MTLPixelFormatASTC_8x8_LDR = 101,
    MTLPixelFormatASTC_10x5_LDR = 102,
    MTLPixelFormatASTC_10x6_LDR = 103,
    MTLPixelFormatASTC_10x8_LDR = 104,
    MTLPixelFormatASTC_10x10_LDR = 105,
    MTLPixelFormatASTC_12x10_LDR = 106,
    MTLPixelFormatASTC_12x12_LDR = 107,
    MTLPixelFormatGBGR422 = 108,
    MTLPixelFormatBGRG422 = 109,
    MTLPixelFormatDepth16Unorm = 110,
    MTLPixelFormatDepth32Float = 111,
    MTLPixelFormatStencil8 = 112,
    MTLPixelFormatDepth24Unorm_Stencil8 = 113,
    MTLPixelFormatDepth32Float_Stencil8 = 114,
    MTLPixelFormatX24_Stencil8 = 115,
    MTLPixelFormatX32_Stencil8 = 116,
};

// Resource options
enum MTLResourceOptions : uint32_t {
    MTLResourceCPUCacheModeDefaultCache = 0,
    MTLResourceCPUCacheModeWriteCombined = 1 << 0,
    MTLResourceStorageModeShared = 0 << 1,
    MTLResourceStorageModeManaged = 1 << 1,
    MTLResourceStorageModePrivate = 2 << 1,
    MTLResourceStorageModeMemoryless = 3 << 1,
    MTLResourceHazardTrackingModeDefault = 0 << 3,
    MTLResourceHazardTrackingModeUntracked = 1 << 3,
    MTLResourceHazardTrackingModeTracked = 2 << 3,
};

// ─── Metal Object Structures ────────────────────────────────────────────

struct NativeMetalDevice {
    MTLDeviceID id;
    char name[64];
    uint32_t max_threads_per_threadgroup;
    uint32_t max_threadgroup_memory_length;
    uint32_t max_buffer_length;
    uint32_t max_texture_dimension_1d;
    uint32_t max_texture_dimension_2d;
    uint32_t max_texture_dimension_3d;
    uint32_t max_texture_array_layers;
    bool supports_32bit_float_filtering;
    bool supports_32bit_float_msaa;
    bool supports_bc_texture_compression;
    bool supports_pvrtc_texture_compression;
    bool supports_etc_texture_compression;
    bool supports_astc_texture_compression;
    bool supports_depth24_stencil8;
    bool supports_depth32float_stencil8;
    bool supports_bgra8unorm;
    bool supports_bgra8unorm_srgb;
    bool supports_rgba8unorm;
    bool supports_rgba8unorm_srgb;
    bool supports_rgb10a2unorm;
    bool supports_rg11b10float;
    bool supports_rgb9e5float;
    bool supports_b5g6r5unorm;
    bool supports_a1bgr5unorm;
    bool supports_abgr4unorm;
    bool supports_bgr5a1unorm;
    uint32_t current_allocation_size;
    uint32_t max_allocation_size;
    bool low_power;
    bool headless;
    bool removable;
    bool integrated;
    uint32_t registry_id;
    char registry_path[256];
};

struct NativeMetalCommandQueue {
    MTLCommandQueueID id;
    MTLDeviceID device_id;
    uint32_t max_command_buffer_count;
    bool is_parallel;
    // Command buffer pool
    void *command_buffers;
    uint32_t command_buffer_count;
};

struct NativeMetalBuffer {
    MTLBufferID id;
    MTLDeviceID device_id;
    uint64_t length;
    MTLResourceOptions options;
    uint64_t gpu_address;
    void *cpu_address;
    uint32_t drm2kgsl_mem_id;
    bool is_coherent;
};

struct NativeMetalTexture {
    MTLTextureID id;
    MTLDeviceID device_id;
    MTLPixelFormat pixel_format;
    uint32_t width;
    uint32_t height;
    uint32_t depth;
    uint32_t mipmap_level_count;
    uint32_t sample_count;
    uint32_t array_length;
    MTLResourceOptions options;
    uint32_t usage;
    uint64_t gpu_address;
    uint32_t drm2kgsl_mem_id;
    uint32_t swizzle;
};

struct NativeMetalRenderPipeline {
    MTLRenderPipelineID id;
    MTLDeviceID device_id;
    // Pipeline state
    void *vertex_function;
    void *fragment_function;
    uint32_t vertex_descriptor_count;
    void *vertex_descriptors;
    uint32_t color_attachment_count;
    MTLPixelFormat color_attachments[8];
    MTLPixelFormat depth_attachment_pixel_format;
    MTLPixelFormat stencil_attachment_pixel_format;
    uint32_t sample_count;
    bool alpha_to_coverage_enabled;
    bool alpha_to_one_enabled;
    bool rasterization_enabled;
    uint32_t tessellation_factor_format;
    uint32_t tessellation_control_point_index_type;
    uint32_t tessellation_factor_step_function;
    uint32_t tessellation_output_winding;
    uint32_t tessellation_partition_mode;
};

struct NativeMetalComputePipeline {
    MTLComputePipelineID id;
    MTLDeviceID device_id;
    void *compute_function;
    uint32_t thread_group_size_is_multiple_of_thread_execution_width;
};

struct NativeMetalDepthStencil {
    MTLDepthStencilID id;
    MTLDeviceID device_id;
    // Depth/stencil state
    bool depth_compare_function;
    bool depth_write_enabled;
    uint32_t front_face_stencil;
    uint32_t back_face_stencil;
    int32_t stencil_read_mask;
    int32_t stencil_write_mask;
};

struct NativeMetalSampler {
    MTLSamplerID id;
    MTLDeviceID device_id;
    uint32_t min_filter;
    uint32_t mag_filter;
    uint32_t mip_filter;
    uint32_t s_address_mode;
    uint32_t t_address_mode;
    uint32_t r_address_mode;
    float lod_min_clamp;
    float lod_max_clamp;
    float lod_average;
    uint32_t max_anisotropy;
};

struct NativeMetalCommandBuffer {
    MTLCommandBufferID id;
    MTLCommandQueueID queue_id;
    MTLDeviceID device_id;
    uint32_t status;
    uint32_t error;
    uint64_t gpu_start_time;
    uint64_t gpu_end_time;
    // Command list
    void *commands;
    uint32_t command_count;
    uint32_t command_capacity;
    // Completion handler
    void (*completion_handler)(MTLCommandBufferID);
    // Encoders
    MTLRenderCommandEncoderID current_render_encoder;
    MTLComputeCommandEncoderID current_compute_encoder;
    MTLBlitCommandEncoderID current_blit_encoder;
};

struct NativeMetalRenderCommandEncoder {
    MTLRenderCommandEncoderID id;
    MTLCommandBufferID command_buffer_id;
    MTLRenderPassDescriptorID render_pass_id;
    // State
    MTLRenderPipelineID current_pipeline;
    uint32_t viewport_x, viewport_y, viewport_width, viewport_height;
    float viewport_min_depth, viewport_max_depth;
    uint32_t scissor_rect_x, scissor_rect_y, scissor_rect_width, scissor_rect_height;
    // Bindings
    MTLBufferID vertex_buffers[31];
    uint32_t vertex_buffer_offsets[31];
    MTLBufferID fragment_buffers[31];
    uint32_t fragment_buffer_offsets[31];
    MTLTextureID vertex_textures[31];
    MTLTextureID fragment_textures[31];
    MTLSamplerID vertex_samplers[31];
    MTLSamplerID fragment_samplers[31];
};

struct NativeMetalComputeCommandEncoder {
    MTLComputeCommandEncoderID id;
    MTLCommandBufferID command_buffer_id;
    MTLComputePipelineID current_pipeline;
    MTLBufferID buffers[31];
    uint32_t buffer_offsets[31];
    MTLTextureID textures[31];
    MTLSamplerID samplers[31];
    uint32_t threadgroup_size[3];
    uint32_t threadgroup_count[3];
};

struct NativeMetalBlitCommandEncoder {
    MTLBlitCommandEncoderID id;
    MTLCommandBufferID command_buffer_id;
};

struct NativeMetalFence {
    MTLFenceID id;
    MTLDeviceID device_id;
    uint64_t fence_value;
    bool signaled;
    IOCommandGate *cmd_gate;
};

struct NativeMetalEvent {
    MTLEventID id;
    MTLDeviceID device_id;
    uint64_t value;
    bool signaled;
    IOCommandGate *cmd_gate;
};

// ─── Global State ────────────────────────────────────────────────────────

struct NativeMetalState {
    // Devices
    NativeMetalDevice *devices;
    uint32_t device_count;
    uint32_t device_max;
    uint64_t next_device_id;
    
    // Command queues
    NativeMetalCommandQueue *command_queues;
    uint32_t command_queue_count;
    uint32_t command_queue_max;
    uint64_t next_command_queue_id;
    
    // Buffers
    NativeMetalBuffer *buffers;
    uint32_t buffer_count;
    uint32_t buffer_max;
    uint64_t next_buffer_id;
    
    // Textures
    NativeMetalTexture *textures;
    uint32_t texture_count;
    uint32_t texture_max;
    uint64_t next_texture_id;
    
    // Pipelines
    NativeMetalRenderPipeline *render_pipelines;
    uint32_t render_pipeline_count;
    uint32_t render_pipeline_max;
    uint64_t next_render_pipeline_id;
    
    NativeMetalComputePipeline *compute_pipelines;
    uint32_t compute_pipeline_count;
    uint32_t compute_pipeline_max;
    uint64_t next_compute_pipeline_id;
    
    // Depth stencil
    NativeMetalDepthStencil *depth_stencils;
    uint32_t depth_stencil_count;
    uint32_t depth_stencil_max;
    uint64_t next_depth_stencil_id;
    
    // Samplers
    NativeMetalSampler *samplers;
    uint32_t sampler_count;
    uint32_t sampler_max;
    uint64_t next_sampler_id;
    
    // Command buffers
    NativeMetalCommandBuffer *command_buffers;
    uint32_t command_buffer_count;
    uint32_t command_buffer_max;
    uint64_t next_command_buffer_id;
    
    // Encoders
    NativeMetalRenderCommandEncoder *render_encoders;
    uint32_t render_encoder_count;
    uint32_t render_encoder_max;
    uint64_t next_render_encoder_id;
    
    NativeMetalComputeCommandEncoder *compute_encoders;
    uint32_t compute_encoder_count;
    uint32_t compute_encoder_max;
    uint64_t next_compute_encoder_id;
    
    NativeMetalBlitCommandEncoder *blit_encoders;
    uint32_t blit_encoder_count;
    uint32_t blit_encoder_max;
    uint64_t next_blit_encoder_id;
    
    // Fences/Events
    NativeMetalFence *fences;
    uint32_t fence_count;
    uint32_t fence_max;
    uint64_t next_fence_id;
    
    NativeMetalEvent *events;
    uint32_t event_count;
    uint32_t event_max;
    uint64_t next_event_id;
    
    // Vulkan backend (metal2vulkan-rt → Turnip)
    bool vulkan_initialized;
    void *vulkan_instance;
    void *vulkan_device;
    void *vulkan_queue;
    uint32_t vulkan_queue_family;
    
    // drm2kgsl backend
    bool drm2kgsl_initialized;
    
    // Lock
    lck_mtx_t *lock;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    
    // Initialized
    bool initialized;
};

static NativeMetalState g_state = {};

// ─── Forward Declarations ────────────────────────────────────────────────

extern "C" void native_metal_init(void);
extern "C" void native_metal_shutdown(void);
extern "C" bool native_metal_is_initialized(void);
extern "C" MTLDeviceID native_metal_create_device(void);
extern "C" void native_metal_destroy_device(MTLDeviceID device_id);
extern "C" MTLCommandQueueID native_metal_create_command_queue(MTLDeviceID device_id);
extern "C" void native_metal_destroy_command_queue(MTLCommandQueueID queue_id);
extern "C" MTLBufferID native_metal_create_buffer(MTLDeviceID device_id, uint64_t length, MTLResourceOptions options);
extern "C" void native_metal_destroy_buffer(MTLBufferID buffer_id);
extern "C" MTLTextureID native_metal_create_texture(MTLDeviceID device_id, MTLPixelFormat format, uint32_t width, uint32_t height, uint32_t depth, uint32_t mipmap_levels, uint32_t sample_count, uint32_t array_length, MTLResourceOptions options, uint32_t usage);
extern "C" void native_metal_destroy_texture(MTLTextureID texture_id);
extern "C" MTLRenderPipelineID native_metal_create_render_pipeline(MTLDeviceID device_id, void *desc);
extern "C" void native_metal_destroy_render_pipeline(MTLRenderPipelineID pipeline_id);
extern "C" MTLComputePipelineID native_metal_create_compute_pipeline(MTLDeviceID device_id, void *compute_function);
extern "C" void native_metal_destroy_compute_pipeline(MTLComputePipelineID pipeline_id);
extern "C" MTLDepthStencilID native_metal_create_depth_stencil(MTLDeviceID device_id, void *desc);
extern "C" void native_metal_destroy_depth_stencil(MTLDepthStencilID depth_stencil_id);
extern "C" MTLSamplerID native_metal_create_sampler(MTLDeviceID device_id, void *desc);
extern "C" void native_metal_destroy_sampler(MTLSamplerID sampler_id);
extern "C" MTLCommandBufferID native_metal_create_command_buffer(MTLCommandQueueID queue_id);
extern "C" void native_metal_commit_command_buffer(MTLCommandBufferID buffer_id);
extern "C" void native_metal_wait_command_buffer(MTLCommandBufferID buffer_id);
extern "C" MTLRenderCommandEncoderID native_metal_create_render_encoder(MTLCommandBufferID buffer_id, MTLRenderPassDescriptorID render_pass_id);
extern "C" void native_metal_end_render_encoder(MTLRenderCommandEncoderID encoder_id);
extern "C" MTLComputeCommandEncoderID native_metal_create_compute_encoder(MTLCommandBufferID buffer_id);
extern "C" void native_metal_end_compute_encoder(MTLComputeCommandEncoderID encoder_id);
extern "C" MTLBlitCommandEncoderID native_metal_create_blit_encoder(MTLCommandBufferID buffer_id);
extern "C" void native_metal_end_blit_encoder(MTLBlitCommandEncoderID encoder_id);
extern "C" MTLFenceID native_metal_create_fence(MTLDeviceID device_id);
extern "C" void native_metal_wait_fence(MTLFenceID fence_id);
extern "C" void native_metal_signal_fence(MTLFenceID fence_id);
extern "C" MTLEventID native_metal_create_event(MTLDeviceID device_id);
extern "C" void native_metal_wait_event(MTLEventID event_id);
extern "C" void native_metal_signal_event(MTLEventID event_id);

// ─── Helpers ────────────────────────────────────────────────────────────

static inline void native_metal_lock(void) {
    lck_mtx_lock(g_state.lock);
}

static inline void native_metal_unlock(void) {
    lck_mtx_unlock(g_state.lock);
}

static NativeMetalDevice *find_device(MTLDeviceID id) {
    for (uint32_t i = 0; i < g_state.device_count; i++) {
        if (g_state.devices[i].id == id) return &g_state.devices[i];
    }
    return nullptr;
}

static NativeMetalCommandQueue *find_command_queue(MTLCommandQueueID id) {
    for (uint32_t i = 0; i < g_state.command_queue_count; i++) {
        if (g_state.command_queues[i].id == id) return &g_state.command_queues[i];
    }
    return nullptr;
}

static NativeMetalBuffer *find_buffer(MTLBufferID id) {
    for (uint32_t i = 0; i < g_state.buffer_count; i++) {
        if (g_state.buffers[i].id == id) return &g_state.buffers[i];
    }
    return nullptr;
}

static NativeMetalTexture *find_texture(MTLTextureID id) {
    for (uint32_t i = 0; i < g_state.texture_count; i++) {
        if (g_state.textures[i].id == id) return &g_state.textures[i];
    }
    return nullptr;
}

static NativeMetalRenderPipeline *find_render_pipeline(MTLRenderPipelineID id) {
    for (uint32_t i = 0; i < g_state.render_pipeline_count; i++) {
        if (g_state.render_pipelines[i].id == id) return &g_state.render_pipelines[i];
    }
    return nullptr;
}

static NativeMetalComputePipeline *find_compute_pipeline(MTLComputePipelineID id) {
    for (uint32_t i = 0; i < g_state.compute_pipeline_count; i++) {
        if (g_state.compute_pipelines[i].id == id) return &g_state.compute_pipelines[i];
    }
    return nullptr;
}

static NativeMetalDepthStencil *find_depth_stencil(MTLDepthStencilID id) {
    for (uint32_t i = 0; i < g_state.depth_stencil_count; i++) {
        if (g_state.depth_stencils[i].id == id) return &g_state.depth_stencils[i];
    }
    return nullptr;
}

static NativeMetalSampler *find_sampler(MTLSamplerID id) {
    for (uint32_t i = 0; i < g_state.sampler_count; i++) {
        if (g_state.samplers[i].id == id) return &g_state.samplers[i];
    }
    return nullptr;
}

static NativeMetalCommandBuffer *find_command_buffer(MTLCommandBufferID id) {
    for (uint32_t i = 0; i < g_state.command_buffer_count; i++) {
        if (g_state.command_buffers[i].id == id) return &g_state.command_buffers[i];
    }
    return nullptr;
}

static NativeMetalRenderCommandEncoder *find_render_encoder(MTLRenderCommandEncoderID id) {
    for (uint32_t i = 0; i < g_state.render_encoder_count; i++) {
        if (g_state.render_encoders[i].id == id) return &g_state.render_encoders[i];
    }
    return nullptr;
}

static NativeMetalComputeCommandEncoder *find_compute_encoder(MTLComputeCommandEncoderID id) {
    for (uint32_t i = 0; i < g_state.compute_encoder_count; i++) {
        if (g_state.compute_encoders[i].id == id) return &g_state.compute_encoders[i];
    }
    return nullptr;
}

static NativeMetalBlitCommandEncoder *find_blit_encoder(MTLBlitCommandEncoderID id) {
    for (uint32_t i = 0; i < g_state.blit_encoder_count; i++) {
        if (g_state.blit_encoders[i].id == id) return &g_state.blit_encoders[i];
    }
    return nullptr;
}

static NativeMetalFence *find_fence(MTLFenceID id) {
    for (uint32_t i = 0; i < g_state.fence_count; i++) {
        if (g_state.fences[i].id == id) return &g_state.fences[i];
    }
    return nullptr;
}

static NativeMetalEvent *find_event(MTLEventID id) {
    for (uint32_t i = 0; i < g_state.event_count; i++) {
        if (g_state.events[i].id == id) return &g_state.events[i];
    }
    return nullptr;
}

// ─── Vulkan Backend Initialization ──────────────────────────────────────

static bool native_metal_init_vulkan(void) {
    // TODO: Initialize Vulkan instance, device, queue via metal2vulkan-rt
    // This would:
    // 1. Create VkInstance with required extensions (VK_KHR_surface, VK_KHR_swapchain, etc.)
    // 2. Select physical device (Adreno 750 via Turnip)
    // 3. Create VkDevice with required features
    // 4. Get queue family and queue
    // 5. Initialize metal2vulkan-rt context
    
    g_state.vulkan_initialized = true;
    return true;
}

static bool native_metal_init_drm2kgsl(void) {
    // Initialize drm2kgsl for KGSL communication
    extern "C" void drm2kgsl_init(void);
    drm2kgsl_init();
    
    g_state.drm2kgsl_initialized = true;
    return true;
}

// ─── Device Management ──────────────────────────────────────────────────

extern "C" MTLDeviceID native_metal_create_device(void) {
    native_metal_lock();
    
    if (!g_state.initialized) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.device_count >= g_state.device_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalDevice *dev = &g_state.devices[g_state.device_count++];
    dev->id = g_state.next_device_id++;
    
    // Initialize device properties for Adreno 750
    strncpy(dev->name, "Adreno 750", sizeof(dev->name));
    dev->max_threads_per_threadgroup = 1024;
    dev->max_threadgroup_memory_length = 32768;
    dev->max_buffer_length = 256 * 1024 * 1024;  // 256 MiB
    dev->max_texture_dimension_1d = 16384;
    dev->max_texture_dimension_2d = 16384;
    dev->max_texture_dimension_3d = 2048;
    dev->max_texture_array_layers = 2048;
    dev->supports_32bit_float_filtering = true;
    dev->supports_32bit_float_msaa = true;
    dev->supports_bc_texture_compression = true;
    dev->supports_pvrtc_texture_compression = false;
    dev->supports_etc_texture_compression = true;
    dev->supports_astc_texture_compression = true;
    dev->supports_depth24_stencil8 = true;
    dev->supports_depth32float_stencil8 = true;
    dev->supports_bgra8unorm = true;
    dev->supports_bgra8unorm_srgb = true;
    dev->supports_rgba8unorm = true;
    dev->supports_rgba8unorm_srgb = true;
    dev->supports_rgb10a2unorm = true;
    dev->supports_rg11b10float = true;
    dev->supports_rgb9e5float = true;
    dev->supports_b5g6r5unorm = true;
    dev->supports_a1bgr5unorm = true;
    dev->supports_abgr4unorm = true;
    dev->supports_bgr5a1unorm = true;
    dev->current_allocation_size = 0;
    dev->max_allocation_size = 256 * 1024 * 1024;
    dev->low_power = false;
    dev->headless = false;
    dev->removable = false;
    dev->integrated = true;
    dev->registry_id = 0;
    
    MTLDeviceID id = dev->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_device(MTLDeviceID device_id) {
    native_metal_lock();
    
    NativeMetalDevice *dev = find_device(device_id);
    if (dev) {
        // Remove from array
        // TODO: implement removal
    }
    
    native_metal_unlock();
}

// ─── Command Queue ──────────────────────────────────────────────────────

extern "C" MTLCommandQueueID native_metal_create_command_queue(MTLDeviceID device_id) {
    native_metal_lock();
    
    NativeMetalDevice *dev = find_device(device_id);
    if (!dev) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.command_queue_count >= g_state.command_queue_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalCommandQueue *queue = &g_state.command_queues[g_state.command_queue_count++];
    queue->id = g_state.next_command_queue_id++;
    queue->device_id = device_id;
    queue->max_command_buffer_count = 10;
    queue->is_parallel = false;
    queue->command_buffers = nullptr;
    queue->command_buffer_count = 0;
    
    MTLCommandQueueID id = queue->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_command_queue(MTLCommandQueueID queue_id) {
    native_metal_lock();
    // TODO: remove from array
    native_metal_unlock();
}

// ─── Buffer Management ──────────────────────────────────────────────────

extern "C" MTLBufferID native_metal_create_buffer(MTLDeviceID device_id, uint64_t length, MTLResourceOptions options) {
    native_metal_lock();
    
    NativeMetalDevice *dev = find_device(device_id);
    if (!dev) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.buffer_count >= g_state.buffer_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalBuffer *buf = &g_state.buffers[g_state.buffer_count++];
    buf->id = g_state.next_buffer_id++;
    buf->device_id = device_id;
    buf->length = length;
    buf->options = options;
    
    // Allocate via drm2kgsl
    struct kgsl_gpumem_alloc alloc = {
        .size = length,
        .flags = 0,
        .gpuaddr = 0,
        .fd = -1,
        .offset = 0,
        .priv = 0,
        .align = 4096
    };
    
    extern "C" int drm2kgsl_ioctl(uint32_t cmd, void *data, size_t size);
    int ret = drm2kgsl_ioctl(KGSL_IOCTL_GPUMEM_ALLOC, &alloc, sizeof(alloc));
    if (ret != 0) {
        g_state.buffer_count--;
        native_metal_unlock();
        return 0;
    }
    
    buf->gpu_address = alloc.gpuaddr;
    buf->drm2kgsl_mem_id = alloc.gpuaddr;
    buf->cpu_address = nullptr;  // Would be mapped for CPU access if needed
    buf->is_coherent = (options & MTLResourceStorageModeShared) != 0;
    
    MTLBufferID id = buf->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_buffer(MTLBufferID buffer_id) {
    native_metal_lock();
    
    NativeMetalBuffer *buf = find_buffer(buffer_id);
    if (buf) {
        // Free via drm2kgsl
        struct kgsl_gpumem_free free_req = { .gpuaddr = buf->drm2kgsl_mem_id };
        extern "C" int drm2kgsl_ioctl(uint32_t cmd, void *data, size_t size);
        drm2kgsl_ioctl(KGSL_IOCTL_GPUMEM_FREE, &free_req, sizeof(free_req));
        
        // Remove from array
        // TODO: implement removal
    }
    
    native_metal_unlock();
}

// ─── Texture Management ─────────────────────────────────────────────────

extern "C" MTLTextureID native_metal_create_texture(
    MTLDeviceID device_id, MTLPixelFormat format, uint32_t width, uint32_t height,
    uint32_t depth, uint32_t mipmap_levels, uint32_t sample_count, uint32_t array_length,
    MTLResourceOptions options, uint32_t usage
) {
    native_metal_lock();
    
    NativeMetalDevice *dev = find_device(device_id);
    if (!dev) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.texture_count >= g_state.texture_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalTexture *tex = &g_state.textures[g_state.texture_count++];
    tex->id = g_state.next_texture_id++;
    tex->device_id = device_id;
    tex->pixel_format = format;
    tex->width = width;
    tex->height = height;
    tex->depth = depth;
    tex->mipmap_level_count = mipmap_levels;
    tex->sample_count = sample_count;
    tex->array_length = array_length;
    tex->options = options;
    tex->usage = usage;
    
    // Calculate size (simplified)
    uint64_t size = width * height * depth * array_length * 4;  // Assuming 4 bytes/pixel
    for (uint32_t level = 1; level < mipmap_levels; level++) {
        uint32_t w = MAX(1, width >> level);
        uint32_t h = MAX(1, height >> level);
        uint32_t d = MAX(1, depth >> level);
        size += w * h * d * array_length * 4;
    }
    
    // Allocate via drm2kgsl
    struct kgsl_gpumem_alloc alloc = {
        .size = size,
        .flags = 0,
        .gpuaddr = 0,
        .fd = -1,
        .offset = 0,
        .priv = 0,
        .align = 4096
    };
    
    extern "C" int drm2kgsl_ioctl(uint32_t cmd, void *data, size_t size);
    int ret = drm2kgsl_ioctl(KGSL_IOCTL_GPUMEM_ALLOC, &alloc, sizeof(alloc));
    if (ret != 0) {
        g_state.texture_count--;
        native_metal_unlock();
        return 0;
    }
    
    tex->gpu_address = alloc.gpuaddr;
    tex->drm2kgsl_mem_id = alloc.gpuaddr;
    tex->swizzle = 0;  // Default swizzle
    
    MTLTextureID id = tex->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_texture(MTLTextureID texture_id) {
    native_metal_lock();
    
    NativeMetalTexture *tex = find_texture(texture_id);
    if (tex) {
        struct kgsl_gpumem_free free_req = { .gpuaddr = tex->drm2kgsl_mem_id };
        extern "C" int drm2kgsl_ioctl(uint32_t cmd, void *data, size_t size);
        drm2kgsl_ioctl(KGSL_IOCTL_GPUMEM_FREE, &free_req, sizeof(free_req));
        
        // TODO: remove from array
    }
    
    native_metal_unlock();
}

// ─── Pipeline State Objects ─────────────────────────────────────────────

extern "C" MTLRenderPipelineID native_metal_create_render_pipeline(MTLDeviceID device_id, void *desc) {
    native_metal_lock();
    
    if (g_state.render_pipeline_count >= g_state.render_pipeline_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalRenderPipeline *pipe = &g_state.render_pipelines[g_state.render_pipeline_count++];
    pipe->id = g_state.next_render_pipeline_id++;
    pipe->device_id = device_id;
    
    // TODO: Parse desc and initialize pipeline state
    // This would compile shaders via metal2vulkan-rt → SPIR-V → Vulkan pipeline
    
    MTLRenderPipelineID id = pipe->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_render_pipeline(MTLRenderPipelineID pipeline_id) {
    native_metal_lock();
    // TODO: remove
    native_metal_unlock();
}

extern "C" MTLComputePipelineID native_metal_create_compute_pipeline(MTLDeviceID device_id, void *compute_function) {
    native_metal_lock();
    
    if (g_state.compute_pipeline_count >= g_state.compute_pipeline_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalComputePipeline *pipe = &g_state.compute_pipelines[g_state.compute_pipeline_count++];
    pipe->id = g_state.next_compute_pipeline_id++;
    pipe->device_id = device_id;
    pipe->compute_function = compute_function;
    pipe->thread_group_size_is_multiple_of_thread_execution_width = false;
    
    // TODO: Compile compute shader via metal2vulkan-rt
    
    MTLComputePipelineID id = pipe->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_compute_pipeline(MTLComputePipelineID pipeline_id) {
    native_metal_lock();
    // TODO: remove
    native_metal_unlock();
}

// ─── Depth Stencil / Sampler ────────────────────────────────────────────

extern "C" MTLDepthStencilID native_metal_create_depth_stencil(MTLDeviceID device_id, void *desc) {
    native_metal_lock();
    
    if (g_state.depth_stencil_count >= g_state.depth_stencil_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalDepthStencil *ds = &g_state.depth_stencils[g_state.depth_stencil_count++];
    ds->id = g_state.next_depth_stencil_id++;
    ds->device_id = device_id;
    
    // TODO: Parse desc
    
    MTLDepthStencilID id = ds->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_depth_stencil(MTLDepthStencilID depth_stencil_id) {
    native_metal_lock();
    native_metal_unlock();
}

extern "C" MTLSamplerID native_metal_create_sampler(MTLDeviceID device_id, void *desc) {
    native_metal_lock();
    
    if (g_state.sampler_count >= g_state.sampler_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalSampler *sampler = &g_state.samplers[g_state.sampler_count++];
    sampler->id = g_state.next_sampler_id++;
    sampler->device_id = device_id;
    
    // TODO: Parse desc
    
    MTLSamplerID id = sampler->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_destroy_sampler(MTLSamplerID sampler_id) {
    native_metal_lock();
    native_metal_unlock();
}

// ─── Command Buffers ────────────────────────────────────────────────────

extern "C" MTLCommandBufferID native_metal_create_command_buffer(MTLCommandQueueID queue_id) {
    native_metal_lock();
    
    NativeMetalCommandQueue *queue = find_command_queue(queue_id);
    if (!queue) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.command_buffer_count >= g_state.command_buffer_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalCommandBuffer *cb = &g_state.command_buffers[g_state.command_buffer_count++];
    cb->id = g_state.next_command_buffer_id++;
    cb->queue_id = queue_id;
    cb->device_id = queue->device_id;
    cb->status = 0;
    cb->error = 0;
    cb->gpu_start_time = 0;
    cb->gpu_end_time = 0;
    cb->commands = nullptr;
    cb->command_count = 0;
    cb->command_capacity = 0;
    cb->completion_handler = nullptr;
    cb->current_render_encoder = 0;
    cb->current_compute_encoder = 0;
    cb->current_blit_encoder = 0;
    
    MTLCommandBufferID id = cb->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_commit_command_buffer(MTLCommandBufferID buffer_id) {
    native_metal_lock();
    
    NativeMetalCommandBuffer *cb = find_command_buffer(buffer_id);
    if (!cb) {
        native_metal_unlock();
        return;
    }
    
    // Submit to GPU via drm2kgsl → Adreno750
    // This would convert the command list to Vulkan command buffers
    // and submit via drm2kgsl_submit_commands
    
    cb->status = 1;  // Committed
    
    // Simulate async completion
    // TODO: Actual GPU submission and completion callback
    
    native_metal_unlock();
}

extern "C" void native_metal_wait_command_buffer(MTLCommandBufferID buffer_id) {
    native_metal_lock();
    
    NativeMetalCommandBuffer *cb = find_command_buffer(buffer_id);
    if (!cb) {
        native_metal_unlock();
        return;
    }
    
    // Wait for GPU completion
    // TODO: Wait on fence
    
    cb->status = 2;  // Completed
    
    if (cb->completion_handler) {
        cb->completion_handler(buffer_id);
    }
    
    native_metal_unlock();
}

// ─── Encoders ───────────────────────────────────────────────────────────

extern "C" MTLRenderCommandEncoderID native_metal_create_render_encoder(MTLCommandBufferID buffer_id, MTLRenderPassDescriptorID render_pass_id) {
    native_metal_lock();
    
    NativeMetalCommandBuffer *cb = find_command_buffer(buffer_id);
    if (!cb) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.render_encoder_count >= g_state.render_encoder_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalRenderCommandEncoder *enc = &g_state.render_encoders[g_state.render_encoder_count++];
    enc->id = g_state.next_render_encoder_id++;
    enc->command_buffer_id = buffer_id;
    enc->render_pass_id = render_pass_id;
    enc->current_pipeline = 0;
    enc->viewport_x = 0;
    enc->viewport_y = 0;
    enc->viewport_width = 0;
    enc->viewport_height = 0;
    enc->viewport_min_depth = 0.0f;
    enc->viewport_max_depth = 1.0f;
    enc->scissor_rect_x = 0;
    enc->scissor_rect_y = 0;
    enc->scissor_rect_width = 0;
    enc->scissor_rect_height = 0;
    
    cb->current_render_encoder = enc->id;
    
    MTLRenderCommandEncoderID id = enc->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_end_render_encoder(MTLRenderCommandEncoderID encoder_id) {
    native_metal_lock();
    
    NativeMetalRenderCommandEncoder *enc = find_render_encoder(encoder_id);
    if (enc) {
        NativeMetalCommandBuffer *cb = find_command_buffer(enc->command_buffer_id);
        if (cb) cb->current_render_encoder = 0;
        
        // Add draw commands to command buffer
        // TODO: Finalize render pass
    }
    
    native_metal_unlock();
}

extern "C" MTLComputeCommandEncoderID native_metal_create_compute_encoder(MTLCommandBufferID buffer_id) {
    native_metal_lock();
    
    NativeMetalCommandBuffer *cb = find_command_buffer(buffer_id);
    if (!cb) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.compute_encoder_count >= g_state.compute_encoder_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalComputeCommandEncoder *enc = &g_state.compute_encoders[g_state.compute_encoder_count++];
    enc->id = g_state.next_compute_encoder_id++;
    enc->command_buffer_id = buffer_id;
    enc->current_pipeline = 0;
    enc->threadgroup_size[0] = 1;
    enc->threadgroup_size[1] = 1;
    enc->threadgroup_size[2] = 1;
    enc->threadgroup_count[0] = 1;
    enc->threadgroup_count[1] = 1;
    enc->threadgroup_count[2] = 1;
    
    cb->current_compute_encoder = enc->id;
    
    MTLComputeCommandEncoderID id = enc->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_end_compute_encoder(MTLComputeCommandEncoderID encoder_id) {
    native_metal_lock();
    
    NativeMetalComputeCommandEncoder *enc = find_compute_encoder(encoder_id);
    if (enc) {
        NativeMetalCommandBuffer *cb = find_command_buffer(enc->command_buffer_id);
        if (cb) cb->current_compute_encoder = 0;
        
        // Add dispatch commands to command buffer
    }
    
    native_metal_unlock();
}

extern "C" MTLBlitCommandEncoderID native_metal_create_blit_encoder(MTLCommandBufferID buffer_id) {
    native_metal_lock();
    
    NativeMetalCommandBuffer *cb = find_command_buffer(buffer_id);
    if (!cb) {
        native_metal_unlock();
        return 0;
    }
    
    if (g_state.blit_encoder_count >= g_state.blit_encoder_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalBlitCommandEncoder *enc = &g_state.blit_encoders[g_state.blit_encoder_count++];
    enc->id = g_state.next_blit_encoder_id++;
    enc->command_buffer_id = buffer_id;
    
    cb->current_blit_encoder = enc->id;
    
    MTLBlitCommandEncoderID id = enc->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_end_blit_encoder(MTLBlitCommandEncoderID encoder_id) {
    native_metal_lock();
    
    NativeMetalBlitCommandEncoder *enc = find_blit_encoder(encoder_id);
    if (enc) {
        NativeMetalCommandBuffer *cb = find_command_buffer(enc->command_buffer_id);
        if (cb) cb->current_blit_encoder = 0;
        
        // Add blit commands to command buffer
    }
    
    native_metal_unlock();
}

// ─── Synchronization ────────────────────────────────────────────────────

extern "C" MTLFenceID native_metal_create_fence(MTLDeviceID device_id) {
    native_metal_lock();
    
    if (g_state.fence_count >= g_state.fence_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalFence *fence = &g_state.fences[g_state.fence_count++];
    fence->id = g_state.next_fence_id++;
    fence->device_id = device_id;
    fence->fence_value = 0;
    fence->signaled = false;
    fence->cmd_gate = nullptr;  // TODO: create command gate
    
    MTLFenceID id = fence->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_wait_fence(MTLFenceID fence_id) {
    native_metal_lock();
    
    NativeMetalFence *fence = find_fence(fence_id);
    if (!fence) {
        native_metal_unlock();
        return;
    }
    
    // Wait for fence to be signaled
    // TODO: Use command gate to wait
    
    native_metal_unlock();
}

extern "C" void native_metal_signal_fence(MTLFenceID fence_id) {
    native_metal_lock();
    
    NativeMetalFence *fence = find_fence(fence_id);
    if (fence) {
        fence->signaled = true;
        fence->fence_value++;
        // Wake up waiters
        // TODO: command gate signal
    }
    
    native_metal_unlock();
}

extern "C" MTLEventID native_metal_create_event(MTLDeviceID device_id) {
    native_metal_lock();
    
    if (g_state.event_count >= g_state.event_max) {
        native_metal_unlock();
        return 0;
    }
    
    NativeMetalEvent *event = &g_state.events[g_state.event_count++];
    event->id = g_state.next_event_id++;
    event->device_id = device_id;
    event->value = 0;
    event->signaled = false;
    event->cmd_gate = nullptr;
    
    MTLEventID id = event->id;
    native_metal_unlock();
    return id;
}

extern "C" void native_metal_wait_event(MTLEventID event_id) {
    native_metal_lock();
    
    NativeMetalEvent *event = find_event(event_id);
    if (!event) {
        native_metal_unlock();
        return;
    }
    
    // Wait for event
    // TODO: Use command gate
    
    native_metal_unlock();
}

extern "C" void native_metal_signal_event(MTLEventID event_id) {
    native_metal_lock();
    
    NativeMetalEvent *event = find_event(event_id);
    if (event) {
        event->signaled = true;
        event->value++;
        // Wake up waiters
    }
    
    native_metal_unlock();
}

// ─── Initialization ──────────────────────────────────────────────────────

extern "C" void native_metal_init(void) {
    IOLog("NativeAdrenoMetal: Initializing Metal frontend for Adreno 750\n");
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("native_metal", LCK_GRP_ATTR_NULL);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_state.lock = lck_mtx_alloc_init(grp, &attr);
    lck_mtx_attr_free(&attr);
    lck_grp_free(grp);
    
    // Create workloop
    g_state.workloop = IOWorkLoop::workLoop();
    g_state.cmd_gate = IOCommandGate::commandGate(g_state.workloop);
    
    // Allocate arrays
    g_state.device_max = 4;
    g_state.devices = (NativeMetalDevice*)IOMalloc(g_state.device_max * sizeof(NativeMetalDevice));
    g_state.device_count = 0;
    g_state.next_device_id = 1;
    
    g_state.command_queue_max = 16;
    g_state.command_queues = (NativeMetalCommandQueue*)IOMalloc(g_state.command_queue_max * sizeof(NativeMetalCommandQueue));
    g_state.command_queue_count = 0;
    g_state.next_command_queue_id = 1;
    
    g_state.buffer_max = 1024;
    g_state.buffers = (NativeMetalBuffer*)IOMalloc(g_state.buffer_max * sizeof(NativeMetalBuffer));
    g_state.buffer_count = 0;
    g_state.next_buffer_id = 1;
    
    g_state.texture_max = 1024;
    g_state.textures = (NativeMetalTexture*)IOMalloc(g_state.texture_max * sizeof(NativeMetalTexture));
    g_state.texture_count = 0;
    g_state.next_texture_id = 1;
    
    g_state.render_pipeline_max = 256;
    g_state.render_pipelines = (NativeMetalRenderPipeline*)IOMalloc(g_state.render_pipeline_max * sizeof(NativeMetalRenderPipeline));
    g_state.render_pipeline_count = 0;
    g_state.next_render_pipeline_id = 1;
    
    g_state.compute_pipeline_max = 256;
    g_state.compute_pipelines = (NativeMetalComputePipeline*)IOMalloc(g_state.compute_pipeline_max * sizeof(NativeMetalComputePipeline));
    g_state.compute_pipeline_count = 0;
    g_state.next_compute_pipeline_id = 1;
    
    g_state.depth_stencil_max = 64;
    g_state.depth_stencils = (NativeMetalDepthStencil*)IOMalloc(g_state.depth_stencil_max * sizeof(NativeMetalDepthStencil));
    g_state.depth_stencil_count = 0;
    g_state.next_depth_stencil_id = 1;
    
    g_state.sampler_max = 256;
    g_state.samplers = (NativeMetalSampler*)IOMalloc(g_state.sampler_max * sizeof(NativeMetalSampler));
    g_state.sampler_count = 0;
    g_state.next_sampler_id = 1;
    
    g_state.command_buffer_max = 256;
    g_state.command_buffers = (NativeMetalCommandBuffer*)IOMalloc(g_state.command_buffer_max * sizeof(NativeMetalCommandBuffer));
    g_state.command_buffer_count = 0;
    g_state.next_command_buffer_id = 1;
    
    g_state.render_encoder_max = 256;
    g_state.render_encoders = (NativeMetalRenderCommandEncoder*)IOMalloc(g_state.render_encoder_max * sizeof(NativeMetalRenderCommandEncoder));
    g_state.render_encoder_count = 0;
    g_state.next_render_encoder_id = 1;
    
    g_state.compute_encoder_max = 256;
    g_state.compute_encoders = (NativeMetalComputeCommandEncoder*)IOMalloc(g_state.compute_encoder_max * sizeof(NativeMetalComputeCommandEncoder));
    g_state.compute_encoder_count = 0;
    g_state.next_compute_encoder_id = 1;
    
    g_state.blit_encoder_max = 64;
    g_state.blit_encoders = (NativeMetalBlitCommandEncoder*)IOMalloc(g_state.blit_encoder_max * sizeof(NativeMetalBlitCommandEncoder));
    g_state.blit_encoder_count = 0;
    g_state.next_blit_encoder_id = 1;
    
    g_state.fence_max = 256;
    g_state.fences = (NativeMetalFence*)IOMalloc(g_state.fence_max * sizeof(NativeMetalFence));
    g_state.fence_count = 0;
    g_state.next_fence_id = 1;
    
    g_state.event_max = 256;
    g_state.events = (NativeMetalEvent*)IOMalloc(g_state.event_max * sizeof(NativeMetalEvent));
    g_state.event_count = 0;
    g_state.next_event_id = 1;
    
    // Initialize backends
    native_metal_init_vulkan();
    native_metal_init_drm2kgsl();
    
    g_state.initialized = true;
    IOLog("NativeAdrenoMetal: Initialized\n");
}

// ─── Shutdown ────────────────────────────────────────────────────────────

extern "C" void native_metal_shutdown(void) {
    if (!g_state.initialized) return;
    
    // Free arrays
    if (g_state.devices) IOFree(g_state.devices, g_state.device_max * sizeof(NativeMetalDevice));
    if (g_state.command_queues) IOFree(g_state.command_queues, g_state.command_queue_max * sizeof(NativeMetalCommandQueue));
    if (g_state.buffers) IOFree(g_state.buffers, g_state.buffer_max * sizeof(NativeMetalBuffer));
    if (g_state.textures) IOFree(g_state.textures, g_state.texture_max * sizeof(NativeMetalTexture));
    if (g_state.render_pipelines) IOFree(g_state.render_pipelines, g_state.render_pipeline_max * sizeof(NativeMetalRenderPipeline));
    if (g_state.compute_pipelines) IOFree(g_state.compute_pipelines, g_state.compute_pipeline_max * sizeof(NativeMetalComputePipeline));
    if (g_state.depth_stencils) IOFree(g_state.depth_stencils, g_state.depth_stencil_max * sizeof(NativeMetalDepthStencil));
    if (g_state.samplers) IOFree(g_state.samplers, g_state.sampler_max * sizeof(NativeMetalSampler));
    if (g_state.command_buffers) IOFree(g_state.command_buffers, g_state.command_buffer_max * sizeof(NativeMetalCommandBuffer));
    if (g_state.render_encoders) IOFree(g_state.render_encoders, g_state.render_encoder_max * sizeof(NativeMetalRenderCommandEncoder));
    if (g_state.compute_encoders) IOFree(g_state.compute_encoders, g_state.compute_encoder_max * sizeof(NativeMetalComputeCommandEncoder));
    if (g_state.blit_encoders) IOFree(g_state.blit_encoders, g_state.blit_encoder_max * sizeof(NativeMetalBlitCommandEncoder));
    if (g_state.fences) IOFree(g_state.fences, g_state.fence_max * sizeof(NativeMetalFence));
    if (g_state.events) IOFree(g_state.events, g_state.event_max * sizeof(NativeMetalEvent));
    
    if (g_state.lock) {
        lck_mtx_free(g_state.lock);
        g_state.lock = nullptr;
    }
    
    if (g_state.cmd_gate) {
        g_state.cmd_gate->release();
        g_state.cmd_gate = nullptr;
    }
    if (g_state.workloop) {
        g_state.workloop->release();
        g_state.workloop = nullptr;
    }
    
    g_state.initialized = false;
    IOLog("NativeAdrenoMetal: Shutdown complete\n");
}

extern "C" bool native_metal_is_initialized(void) {
    return g_state.initialized;
}